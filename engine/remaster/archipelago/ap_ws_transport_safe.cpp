#include "ap_ws_transport_safe.hpp"

#ifdef NTR_AP_USE_MBEDTLS
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/error.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <random>

#ifdef _WIN32
#  include <winsock2.h>
#  include <ws2tcpip.h>
#else
#  include <cerrno>
#  include <fcntl.h>
#  include <poll.h>
#  include <sys/socket.h>
#  include <unistd.h>
#endif

namespace ntr::ap {

namespace {

void close_native_socket(NativeSocket s) {
    if (s == kInvalidNativeSocket) return;
#ifdef _WIN32
    ::closesocket(s);
#else
    ::close(s);
#endif
}

void shutdown_native_socket(NativeSocket s) {
    if (s == kInvalidNativeSocket) return;
#ifdef _WIN32
    ::shutdown(s, SD_BOTH);
#else
    ::shutdown(s, SHUT_RDWR);
#endif
}

bool set_socket_timeouts(NativeSocket s, int timeout_ms) {
#ifdef _WIN32
    DWORD tv = static_cast<DWORD>(timeout_ms);
    return ::setsockopt(s, SOL_SOCKET, SO_RCVTIMEO,
                        reinterpret_cast<const char*>(&tv), sizeof(tv)) == 0 &&
           ::setsockopt(s, SOL_SOCKET, SO_SNDTIMEO,
                        reinterpret_cast<const char*>(&tv), sizeof(tv)) == 0;
#else
    struct timeval tv{};
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    return ::setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) == 0 &&
           ::setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv)) == 0;
#endif
}

#ifdef NTR_AP_USE_MBEDTLS
// Custom mbedTLS BIO callbacks operating on the worker-owned NativeSocket.
// Using raw socket BIO instead of mbedtls_net_context avoids double-closing the
// descriptor and lets our sock_mtx_-synchronized shutdown() cleanly unblock I/O.
int mbedtls_bio_send(void* ctx, const unsigned char* buf, size_t len) {
    const auto sock = *static_cast<const NativeSocket*>(ctx);
    if (sock == kInvalidNativeSocket) {
        return MBEDTLS_ERR_NET_INVALID_CONTEXT;
    }
#ifdef _WIN32
    const int rc = ::send(sock, reinterpret_cast<const char*>(buf),
                          static_cast<int>(len), 0);
    if (rc < 0) {
        const int err = WSAGetLastError();
        if (err == WSAEWOULDBLOCK || err == WSAETIMEDOUT) {
            return MBEDTLS_ERR_SSL_WANT_WRITE;
        }
        return MBEDTLS_ERR_NET_SEND_FAILED;
    }
    return rc;
#else
    int flags = 0;
#  ifdef MSG_NOSIGNAL
    flags |= MSG_NOSIGNAL;
#  endif
    const ssize_t rc = ::send(sock, buf, len, flags);
    if (rc < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
            return MBEDTLS_ERR_SSL_WANT_WRITE;
        }
        return MBEDTLS_ERR_NET_SEND_FAILED;
    }
    return static_cast<int>(rc);
#endif
}

int mbedtls_bio_recv(void* ctx, unsigned char* buf, size_t len) {
    const auto sock = *static_cast<const NativeSocket*>(ctx);
    if (sock == kInvalidNativeSocket) {
        return MBEDTLS_ERR_NET_INVALID_CONTEXT;
    }
#ifdef _WIN32
    const int rc = ::recv(sock, reinterpret_cast<char*>(buf),
                          static_cast<int>(len), 0);
    if (rc == 0) {
        return 0;
    }
    if (rc < 0) {
        const int err = WSAGetLastError();
        if (err == WSAEWOULDBLOCK || err == WSAETIMEDOUT) {
            return MBEDTLS_ERR_SSL_WANT_READ;
        }
        return MBEDTLS_ERR_NET_RECV_FAILED;
    }
    return rc;
#else
    const ssize_t rc = ::recv(sock, buf, len, 0);
    if (rc == 0) {
        return 0;
    }
    if (rc < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
            return MBEDTLS_ERR_SSL_WANT_READ;
        }
        return MBEDTLS_ERR_NET_RECV_FAILED;
    }
    return static_cast<int>(rc);
#endif
}
#endif  // NTR_AP_USE_MBEDTLS

std::string base64_encode(const uint8_t* data, size_t len) {
    static constexpr char kTable[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((len + 2) / 3) * 4);
    for (size_t i = 0; i < len; i += 3) {
        const uint32_t v =
            (static_cast<uint32_t>(data[i]) << 16) |
            ((i + 1 < len) ? (static_cast<uint32_t>(data[i + 1]) << 8) : 0u) |
            ((i + 2 < len) ? static_cast<uint32_t>(data[i + 2]) : 0u);
        out.push_back(kTable[(v >> 18) & 0x3Fu]);
        out.push_back(kTable[(v >> 12) & 0x3Fu]);
        out.push_back((i + 1 < len) ? kTable[(v >> 6) & 0x3Fu] : '=');
        out.push_back((i + 2 < len) ? kTable[v & 0x3Fu] : '=');
    }
    return out;
}

}  // namespace

// Exclusively created, used, and destroyed on the worker thread.
struct ApWsTransport::TlsSession {
#ifdef NTR_AP_USE_MBEDTLS
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
    mbedtls_ctr_drbg_context ctr_drbg;
    mbedtls_entropy_context entropy;
    mbedtls_x509_crt cacert;
    NativeSocket sock_copy = kInvalidNativeSocket;
    bool handshake_done = false;

    TlsSession() {
        mbedtls_ssl_init(&ssl);
        mbedtls_ssl_config_init(&conf);
        mbedtls_ctr_drbg_init(&ctr_drbg);
        mbedtls_entropy_init(&entropy);
        mbedtls_x509_crt_init(&cacert);
    }

    ~TlsSession() {
        handshake_done = false;
        sock_copy = kInvalidNativeSocket;
        mbedtls_ssl_free(&ssl);
        mbedtls_ssl_config_free(&conf);
        mbedtls_ctr_drbg_free(&ctr_drbg);
        mbedtls_entropy_free(&entropy);
        mbedtls_x509_crt_free(&cacert);
    }

    TlsSession(const TlsSession&) = delete;
    TlsSession& operator=(const TlsSession&) = delete;

    bool init_and_handshake(NativeSocket sock,
                            const ApWsConfig& config,
                            const std::atomic<bool>& stop_requested,
                            std::string& err_out) {
        sock_copy = sock;
        static constexpr const char* kPers = "phantom_tracks_ap_ws";
        int rc = mbedtls_ctr_drbg_seed(
            &ctr_drbg, mbedtls_entropy_func, &entropy,
            reinterpret_cast<const unsigned char*>(kPers), std::strlen(kPers));
        if (rc != 0) {
            err_out = "mbedtls_ctr_drbg_seed failed";
            return false;
        }

        rc = mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT,
                                         MBEDTLS_SSL_TRANSPORT_STREAM,
                                         MBEDTLS_SSL_PRESET_DEFAULT);
        if (rc != 0) {
            err_out = "mbedtls_ssl_config_defaults failed";
            return false;
        }

        if (!config.ca_pem.empty()) {
            rc = mbedtls_x509_crt_parse(
                &cacert,
                reinterpret_cast<const unsigned char*>(config.ca_pem.c_str()),
                config.ca_pem.size() + 1);
            if (rc < 0) {
                err_out = "mbedtls_x509_crt_parse failed";
                return false;
            }
            mbedtls_ssl_conf_ca_chain(&conf, &cacert, nullptr);
        }

        mbedtls_ssl_conf_authmode(&conf, config.skip_tls_verify
                                             ? MBEDTLS_SSL_VERIFY_NONE
                                             : MBEDTLS_SSL_VERIFY_REQUIRED);
        mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &ctr_drbg);

        rc = mbedtls_ssl_setup(&ssl, &conf);
        if (rc != 0) {
            err_out = "mbedtls_ssl_setup failed";
            return false;
        }

        if (!config.host.empty()) {
            mbedtls_ssl_set_hostname(&ssl, config.host.c_str());
        }

        mbedtls_ssl_set_bio(&ssl, &sock_copy, mbedtls_bio_send,
                            mbedtls_bio_recv, nullptr);

        while (!stop_requested.load(std::memory_order_acquire)) {
            rc = mbedtls_ssl_handshake(&ssl);
            if (rc == 0) {
                handshake_done = true;
                return true;
            }
            if (rc != MBEDTLS_ERR_SSL_WANT_READ &&
                rc != MBEDTLS_ERR_SSL_WANT_WRITE) {
                err_out = "TLS handshake failed";
                return false;
            }
        }
        err_out = "TLS handshake aborted on close";
        return false;
    }
#else
    bool handshake_done = false;
    bool init_and_handshake(NativeSocket,
                            const ApWsConfig&,
                            const std::atomic<bool>&,
                            std::string& err_out) {
        err_out = "mbedTLS backend not enabled in this build";
        return false;
    }
#endif
};

ApWsTransport::ApWsTransport() = default;

ApWsTransport::~ApWsTransport() {
    close();
}

bool ApWsTransport::connect(ApWsConfig config, ApWsCallbacks callbacks) {
    close();

    std::lock_guard<std::mutex> lk(lifecycle_mtx_);
    stop_requested_.store(false, std::memory_order_release);
    connected_.store(false, std::memory_order_release);
    {
        std::lock_guard<std::mutex> txlk(tx_mtx_);
        tx_queue_.clear();
    }
    worker_ = std::thread(&ApWsTransport::worker_main, this,
                          std::move(config), std::move(callbacks));
    return true;
}

bool ApWsTransport::send_text(std::string payload) {
    if (stop_requested_.load(std::memory_order_acquire)) {
        return false;
    }
    std::lock_guard<std::mutex> lk(tx_mtx_);
    tx_queue_.push_back(std::move(payload));
    return true;
}

void ApWsTransport::close() {
    // 1. Signal worker to stop.
    stop_requested_.store(true, std::memory_order_release);

    // 2. Wake any worker waiting on async DNS (never waits for getaddrinfo).
    {
        std::lock_guard<std::mutex> dlk(dns_mtx_);
        if (active_dns_) {
            active_dns_->cancel();
        }
    }

    // 3. Wake any worker blocked in connect/SSL_connect/SSL_read/SSL_write.
    shutdown_active_socket();

    // 4. Wait for worker to finish and free its own TLS session and rx_buf_.
    std::thread to_join;
    {
        std::lock_guard<std::mutex> lk(lifecycle_mtx_);
        if (worker_.joinable() &&
            worker_.get_id() != std::this_thread::get_id()) {
            to_join = std::move(worker_);
        }
    }
    if (to_join.joinable()) {
        to_join.join();
    }

    // 5. Clear shared tx queue after worker has exited.
    {
        std::lock_guard<std::mutex> txlk(tx_mtx_);
        tx_queue_.clear();
    }
    connected_.store(false, std::memory_order_release);
}

void ApWsTransport::publish_active_socket(NativeSocket sock) {
    std::lock_guard<std::mutex> lk(sock_mtx_);
    active_sock_ = sock;
    // If close() already raced ahead before we published, shut it down right now.
    if (stop_requested_.load(std::memory_order_acquire) &&
        active_sock_ != kInvalidNativeSocket) {
        shutdown_native_socket(active_sock_);
    }
}

void ApWsTransport::shutdown_active_socket() {
    std::lock_guard<std::mutex> lk(sock_mtx_);
    if (active_sock_ != kInvalidNativeSocket) {
        shutdown_native_socket(active_sock_);
    }
}

void ApWsTransport::close_active_socket_worker() {
    NativeSocket s = kInvalidNativeSocket;
    {
        std::lock_guard<std::mutex> lk(sock_mtx_);
        s = active_sock_;
        active_sock_ = kInvalidNativeSocket;
    }
    close_native_socket(s);
}

int ApWsTransport::transport_read_worker(bool use_tls,
                                         TlsSession* tls,
                                         NativeSocket sock,
                                         uint8_t* buf,
                                         size_t len) {
    if (stop_requested_.load(std::memory_order_acquire)) {
        return -1;
    }

    // STRICT INVARIANT: when use_tls is true, NEVER fall through to plain recv().
    if (use_tls) {
#ifdef NTR_AP_USE_MBEDTLS
        if (tls == nullptr || !tls->handshake_done) {
            return -1;
        }
        const int rc = mbedtls_ssl_read(&tls->ssl, buf, len);
        if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) {
            return -2;  // Retryable timeout/would-block
        }
        if (rc == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || rc == 0) {
            return 0;   // Clean EOF
        }
        return (rc > 0) ? rc : -1;
#else
        (void)tls;
        (void)buf;
        (void)len;
        return -1;
#endif
    }

    // Plaintext path reachable ONLY when use_tls == false (ws://).
    if (sock == kInvalidNativeSocket) {
        return -1;
    }
#ifdef _WIN32
    const int rc = ::recv(sock, reinterpret_cast<char*>(buf),
                          static_cast<int>(len), 0);
    if (rc < 0) {
        const int err = WSAGetLastError();
        if (err == WSAEWOULDBLOCK || err == WSAETIMEDOUT) return -2;
        return -1;
    }
    return rc;
#else
    const ssize_t rc = ::recv(sock, buf, len, 0);
    if (rc < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return -2;
        return -1;
    }
    return static_cast<int>(rc);
#endif
}

int ApWsTransport::transport_write_all_worker(bool use_tls,
                                              TlsSession* tls,
                                              NativeSocket sock,
                                              const uint8_t* data,
                                              size_t len) {
    size_t sent = 0;
    while (sent < len) {
        if (stop_requested_.load(std::memory_order_acquire)) {
            return -1;
        }
        // STRICT INVARIANT: when use_tls is true, NEVER fall through to plain send().
        if (use_tls) {
#ifdef NTR_AP_USE_MBEDTLS
            if (tls == nullptr || !tls->handshake_done) {
                return -1;
            }
            const int rc = mbedtls_ssl_write(&tls->ssl, data + sent, len - sent);
            if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) {
                continue;
            }
            if (rc <= 0) {
                return -1;
            }
            sent += static_cast<size_t>(rc);
#else
            (void)tls;
            return -1;
#endif
        } else {
            if (sock == kInvalidNativeSocket) {
                return -1;
            }
#ifdef _WIN32
            const int rc = ::send(sock, reinterpret_cast<const char*>(data + sent),
                                  static_cast<int>(len - sent), 0);
            if (rc < 0) {
                const int err = WSAGetLastError();
                if (err == WSAEWOULDBLOCK || err == WSAETIMEDOUT) continue;
                return -1;
            }
            if (rc == 0) return -1;
            sent += static_cast<size_t>(rc);
#else
            int flags = 0;
#  ifdef MSG_NOSIGNAL
            flags |= MSG_NOSIGNAL;
#  endif
            const ssize_t rc = ::send(sock, data + sent, len - sent, flags);
            if (rc < 0) {
                if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) continue;
                return -1;
            }
            if (rc == 0) return -1;
            sent += static_cast<size_t>(rc);
#endif
        }
    }
    return 0;
}

bool ApWsTransport::perform_ws_handshake_worker(const ApWsConfig& config,
                                                TlsSession* tls,
                                                NativeSocket sock) {
    std::array<uint8_t, 16> nonce{};
    std::random_device rd;
    for (auto& b : nonce) {
        b = static_cast<uint8_t>(rd() & 0xFFu);
    }
    const std::string ws_key = base64_encode(nonce.data(), nonce.size());
    const std::string req =
        "GET " + (config.path.empty() ? std::string("/") : config.path) + " HTTP/1.1\r\n" +
        "Host: " + config.host + ":" + config.port + "\r\n" +
        "Upgrade: websocket\r\n" +
        "Connection: Upgrade\r\n" +
        "Sec-WebSocket-Key: " + ws_key + "\r\n" +
        "Sec-WebSocket-Version: 13\r\n\r\n";

    if (transport_write_all_worker(config.use_tls, tls, sock,
                                   reinterpret_cast<const uint8_t*>(req.data()),
                                   req.size()) != 0) {
        return false;
    }

    std::string header_buf;
    header_buf.reserve(512);
    uint8_t chunk[256];
    while (!stop_requested_.load(std::memory_order_acquire)) {
        const int n = transport_read_worker(config.use_tls, tls, sock,
                                            chunk, sizeof(chunk));
        if (n == -2) continue;
        if (n <= 0) return false;
        header_buf.append(reinterpret_cast<const char*>(chunk),
                          static_cast<size_t>(n));
        const size_t end_pos = header_buf.find("\r\n\r\n");
        if (end_pos != std::string::npos) {
            if (header_buf.find(" 101 ") == std::string::npos) {
                return false;
            }
            // Carry over any post-handshake bytes into worker-owned rx_buf_.
            const size_t body_start = end_pos + 4;
            if (body_start < header_buf.size()) {
                rx_buf_.insert(rx_buf_.end(),
                               header_buf.begin() + static_cast<std::ptrdiff_t>(body_start),
                               header_buf.end());
            }
            return true;
        }
        if (header_buf.size() > 16384) {
            return false;
        }
    }
    return false;
}

bool ApWsTransport::send_ws_frame_worker(bool use_tls,
                                         TlsSession* tls,
                                         NativeSocket sock,
                                         uint8_t opcode,
                                         const uint8_t* payload,
                                         size_t len) {
    std::vector<uint8_t> frame;
    frame.reserve(14 + len);
    frame.push_back(static_cast<uint8_t>(0x80u | (opcode & 0x0Fu)));

    if (len < 126) {
        frame.push_back(static_cast<uint8_t>(0x80u | len));
    } else if (len <= 0xFFFFu) {
        frame.push_back(0x80u | 126u);
        frame.push_back(static_cast<uint8_t>((len >> 8) & 0xFFu));
        frame.push_back(static_cast<uint8_t>(len & 0xFFu));
    } else {
        frame.push_back(0x80u | 127u);
        for (int shift = 56; shift >= 0; shift -= 8) {
            frame.push_back(static_cast<uint8_t>((static_cast<uint64_t>(len) >> shift) & 0xFFu));
        }
    }

    uint8_t mask[4];
    std::random_device rd;
    for (int i = 0; i < 4; ++i) {
        mask[i] = static_cast<uint8_t>(rd() & 0xFFu);
        frame.push_back(mask[i]);
    }
    for (size_t i = 0; i < len; ++i) {
        frame.push_back(static_cast<uint8_t>(payload[i] ^ mask[i & 3u]));
    }

    return transport_write_all_worker(use_tls, tls, sock,
                                      frame.data(), frame.size()) == 0;
}

bool ApWsTransport::flush_tx_queue_worker(bool use_tls,
                                          TlsSession* tls,
                                          NativeSocket sock) {
    std::deque<std::string> batch;
    {
        std::lock_guard<std::mutex> lk(tx_mtx_);
        batch.swap(tx_queue_);
    }
    for (const auto& msg : batch) {
        if (!send_ws_frame_worker(use_tls, tls, sock, 0x1u,
                                  reinterpret_cast<const uint8_t*>(msg.data()),
                                  msg.size())) {
            return false;
        }
    }
    return true;
}

void ApWsTransport::worker_main(ApWsConfig config, ApWsCallbacks callbacks) {
    // RAII guard ensures rx_buf_ is always cleared on the worker thread and
    // socket/TLS cleanup always happens in the strict order:
    //   1. Destroy TlsSession (worker thread only)
    //   2. Clear rx_buf_ (worker thread only)
    //   3. Close native socket (after clearing active_sock_ under sock_mtx_)
    struct WorkerCleanup {
        ApWsTransport* self;
        std::unique_ptr<TlsSession>& tls;
        ~WorkerCleanup() {
            tls.reset();
            self->rx_buf_.clear();
            self->rx_buf_.shrink_to_fit();
            self->close_active_socket_worker();
            self->connected_.store(false, std::memory_order_release);
        }
    };

    std::unique_ptr<TlsSession> tls;
    WorkerCleanup cleanup{this, tls};

    rx_buf_.clear();

    // 1. Non-blocking DNS lookup (detached thread owns DnsLookupState).
    auto dns = start_async_dns_lookup(config.host, config.port, config.dns_resolver);
    {
        std::lock_guard<std::mutex> dlk(dns_mtx_);
        active_dns_ = dns;
    }
    DnsLookupResult dns_res = wait_for_dns_lookup(dns, stop_requested_);
    {
        std::lock_guard<std::mutex> dlk(dns_mtx_);
        if (active_dns_ == dns) {
            active_dns_.reset();
        }
    }

    if (dns_res.cancelled || stop_requested_.load(std::memory_order_acquire)) {
        if (callbacks.on_close) callbacks.on_close();
        return;
    }
    if (dns_res.gai_error != 0 || dns_res.endpoints.empty()) {
        if (callbacks.on_error) callbacks.on_error("DNS lookup failed");
        if (callbacks.on_close) callbacks.on_close();
        return;
    }

    // 2. TCP connect across resolved endpoints.
    NativeSocket sock = kInvalidNativeSocket;
    for (const auto& ep : dns_res.endpoints) {
        if (stop_requested_.load(std::memory_order_acquire)) break;
        NativeSocket candidate = ::socket(ep.family, ep.socktype, ep.protocol);
        if (candidate == kInvalidNativeSocket) continue;
        set_socket_timeouts(candidate, 50);
        publish_active_socket(candidate);
        if (::connect(candidate,
                      reinterpret_cast<const sockaddr*>(&ep.addr),
                      ep.addr_len) == 0) {
            sock = candidate;
            break;
        }
        close_active_socket_worker();
    }

    if (sock == kInvalidNativeSocket ||
        stop_requested_.load(std::memory_order_acquire)) {
        if (!stop_requested_.load(std::memory_order_acquire) && callbacks.on_error) {
            callbacks.on_error("TCP connect failed");
        }
        if (callbacks.on_close) callbacks.on_close();
        return;
    }

    // 3. TLS handshake (strictly worker-owned).
    if (config.use_tls) {
        tls = std::make_unique<TlsSession>();
        std::string tls_err;
        if (!tls->init_and_handshake(sock, config, stop_requested_, tls_err)) {
            if (!stop_requested_.load(std::memory_order_acquire) && callbacks.on_error) {
                callbacks.on_error(tls_err);
            }
            if (callbacks.on_close) callbacks.on_close();
            return;
        }
    }

    // 4. WebSocket HTTP Upgrade handshake.
    if (!perform_ws_handshake_worker(config, tls.get(), sock)) {
        if (!stop_requested_.load(std::memory_order_acquire) && callbacks.on_error) {
            callbacks.on_error("WebSocket upgrade failed");
        }
        if (callbacks.on_close) callbacks.on_close();
        return;
    }

    connected_.store(true, std::memory_order_release);
    if (callbacks.on_open) callbacks.on_open();

    // 5. Main worker I/O loop.
    uint8_t io_buf[4096];
    while (!stop_requested_.load(std::memory_order_acquire)) {
        if (!flush_tx_queue_worker(config.use_tls, tls.get(), sock)) {
            break;
        }

        const int n = transport_read_worker(config.use_tls, tls.get(), sock,
                                            io_buf, sizeof(io_buf));
        if (n == -2) {
            continue;  // Timeout / would-block; re-check stop_requested_ & tx_queue_.
        }
        if (n <= 0) {
            break;
        }
        rx_buf_.insert(rx_buf_.end(), io_buf, io_buf + n);

        // Parse complete unmasked server-to-client WebSocket frames from rx_buf_.
        while (rx_buf_.size() >= 2) {
            const uint8_t b0 = rx_buf_[0];
            const uint8_t b1 = rx_buf_[1];
            const uint8_t opcode = b0 & 0x0Fu;
            const bool masked = (b1 & 0x80u) != 0;
            uint64_t payload_len = b1 & 0x7Fu;
            size_t hdr_len = 2;
            if (payload_len == 126) {
                if (rx_buf_.size() < 4) break;
                payload_len = (static_cast<uint64_t>(rx_buf_[2]) << 8) | rx_buf_[3];
                hdr_len = 4;
            } else if (payload_len == 127) {
                if (rx_buf_.size() < 10) break;
                payload_len = 0;
                for (int i = 0; i < 8; ++i) {
                    payload_len = (payload_len << 8) | rx_buf_[2 + i];
                }
                hdr_len = 10;
            }
            if (masked) hdr_len += 4;
            if (rx_buf_.size() < hdr_len + payload_len) break;

            std::string payload(
                reinterpret_cast<const char*>(rx_buf_.data() + hdr_len),
                static_cast<size_t>(payload_len));
            if (masked) {
                const uint8_t* m = rx_buf_.data() + hdr_len - 4;
                for (size_t i = 0; i < payload.size(); ++i) {
                    payload[i] = static_cast<char>(static_cast<uint8_t>(payload[i]) ^ m[i & 3u]);
                }
            }
            rx_buf_.erase(rx_buf_.begin(),
                          rx_buf_.begin() + static_cast<std::ptrdiff_t>(hdr_len + payload_len));

            if (opcode == 0x8u) {  // Close frame
                stop_requested_.store(true, std::memory_order_release);
                break;
            } else if (opcode == 0x9u) {  // Ping -> Pong
                send_ws_frame_worker(config.use_tls, tls.get(), sock, 0xAu,
                                     reinterpret_cast<const uint8_t*>(payload.data()),
                                     payload.size());
            } else if (opcode == 0x1u && callbacks.on_text_message) {
                callbacks.on_text_message(std::move(payload));
            }
        }
    }

    // Note: WorkerCleanup destructor runs right after this line to destroy
    // `tls` and clear `rx_buf_` BEFORE closing the socket.
    if (callbacks.on_close) callbacks.on_close();
}

}  // namespace ntr::ap
