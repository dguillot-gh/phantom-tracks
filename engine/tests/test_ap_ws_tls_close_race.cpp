// Stress test for Item 2:
// Connects 200 times to an in-process local mbedTLS WebSocket server, starts
// bidirectional traffic, and calls close() at a random moment (including during
// handshake and active reads/writes). Also verifies no plaintext HTTP bytes
// ever hit the TLS listener.
// Run under Linux ASan+UBSan and TSan in addition to Windows/Linux standard CI.

#ifdef NDEBUG
#undef NDEBUG
#endif

#include "ap_ws_transport_safe.hpp"

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/pk.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>

#include <atomic>
#include <cassert>
#include <chrono>
#include <cstring>
#include <iostream>
#include <random>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#  include <winsock2.h>
#  include <ws2tcpip.h>
#else
#  include <arpa/inet.h>
#  include <netinet/in.h>
#  include <sys/socket.h>
#  include <unistd.h>
#endif

using namespace ntr::ap;

namespace {

// Self-signed ECDSA P-256 loopback test certificate & key for 127.0.0.1 / localhost.
// Test-only fixture; never used in production.
constexpr const char* kTestCertPem = R"PEM(
-----BEGIN CERTIFICATE-----
MIIBmTCCAT+gAwIBAgIUHD4mYBtnhjGAbRAiEk08udzvf1MwCgYIKoZIzj0EAwIw
FDESMBAGA1UEAwwJMTI3LjAuMC4xMB4XDTI2MTIyOTAzNTY1MloXDTM2MTIyNjAz
NTY1MlowFDESMBAGA1UEAwwJMTI3LjAuMC4xMFkwEwYHKoZIzj0CAQYIKoZIzj0D
AQcDQgAEWIRPAFljd7xennLdTOHMLzSVvcWwY/G5hey6sP+FVEMkMBEXhZf38MkN
pcij/SZ7Qr4G+RxMGzQzSN5W3PMLkKNvMG0wHQYDVR0OBBYEFJq0dvTQtGSW9qZs
+tjRFJ6dOEUcMB8GA1UdIwQYMBaAFJq0dvTQtGSW9qZs+tjRFJ6dOEUcMA8GA1Ud
EwEB/wQFMAMBAf8wGgYDVR0RBBMwEYcEfwAAAYIJbG9jYWxob3N0MAoGCCqGSM49
BAMCA0gAMEUCICm6LcudWqTYAi8Q6TOXVE6rG/yastzGSs+sS5cHKZEiAiEA3wzD
zAZGvnUavA2+fE9ez7AhmH1nC3BVOR0aDNLEMog=
-----END CERTIFICATE-----
)PEM";

constexpr const char* kTestKeyPem = R"PEM(
-----BEGIN PRIVATE KEY-----
MIGHAgEAMBMGByqGSM49AgEGCCqGSM49AwEHBG0wawIBAQQgqFsoArqATl9Wmosa
Ut9OZ5X1g9eU6Gx78ms2aIJhItyhRANCAARYhE8AWWN3vF6ect1M4cwvNJW9xbBj
8bmF7Lqw/4VUQyQwEReFl/fwyQ2lyKP9JntCvgb5HEwbNDNI3lbc8wuQ
-----END PRIVATE KEY-----
)PEM";

int bio_send_srv(void* ctx, const unsigned char* buf, size_t len) {
    const auto sock = *static_cast<const NativeSocket*>(ctx);
#ifdef _WIN32
    int rc = ::send(sock, reinterpret_cast<const char*>(buf), static_cast<int>(len), 0);
    return (rc < 0) ? MBEDTLS_ERR_NET_SEND_FAILED : rc;
#else
    int flags = 0;
#  ifdef MSG_NOSIGNAL
    flags |= MSG_NOSIGNAL;
#  endif
    ssize_t rc = ::send(sock, buf, len, flags);
    return (rc < 0) ? MBEDTLS_ERR_NET_SEND_FAILED : static_cast<int>(rc);
#endif
}

int bio_recv_srv(void* ctx, unsigned char* buf, size_t len) {
    const auto sock = *static_cast<const NativeSocket*>(ctx);
#ifdef _WIN32
    int rc = ::recv(sock, reinterpret_cast<char*>(buf), static_cast<int>(len), 0);
    return (rc < 0) ? MBEDTLS_ERR_NET_RECV_FAILED : rc;
#else
    ssize_t rc = ::recv(sock, buf, len, 0);
    return (rc < 0) ? MBEDTLS_ERR_NET_RECV_FAILED : static_cast<int>(rc);
#endif
}

void close_sock(NativeSocket s) {
    if (s == kInvalidNativeSocket) return;
#ifdef _WIN32
    ::closesocket(s);
#else
    ::close(s);
#endif
}

class LocalTlsWsServer {
public:
    bool start(const std::string& cert_pem, const std::string& key_pem) {
        mbedtls_x509_crt_init(&cert_);
        mbedtls_pk_init(&pkey_);
        mbedtls_entropy_init(&entropy_);
        mbedtls_ctr_drbg_init(&ctr_drbg_);
        mbedtls_ssl_config_init(&conf_);

        const char* pers = "ap_test_srv";
        if (mbedtls_ctr_drbg_seed(&ctr_drbg_, mbedtls_entropy_func, &entropy_,
                                  reinterpret_cast<const unsigned char*>(pers),
                                  std::strlen(pers)) != 0) {
            return false;
        }
        if (mbedtls_x509_crt_parse(&cert_,
                                   reinterpret_cast<const unsigned char*>(cert_pem.c_str()),
                                   cert_pem.size() + 1) != 0) {
            return false;
        }
        if (mbedtls_pk_parse_key(&pkey_,
                                 reinterpret_cast<const unsigned char*>(key_pem.c_str()),
                                 key_pem.size() + 1, nullptr, 0,
                                 mbedtls_ctr_drbg_random, &ctr_drbg_) != 0) {
            return false;
        }
        if (mbedtls_ssl_config_defaults(&conf_, MBEDTLS_SSL_IS_SERVER,
                                        MBEDTLS_SSL_TRANSPORT_STREAM,
                                        MBEDTLS_SSL_PRESET_DEFAULT) != 0) {
            return false;
        }
        mbedtls_ssl_conf_rng(&conf_, mbedtls_ctr_drbg_random, &ctr_drbg_);
        mbedtls_ssl_conf_own_cert(&conf_, &cert_, &pkey_);

        listen_sock_ = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listen_sock_ == kInvalidNativeSocket) return false;
        int opt = 1;
        ::setsockopt(listen_sock_, SOL_SOCKET, SO_REUSEADDR,
                     reinterpret_cast<const char*>(&opt), sizeof(opt));

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        if (::bind(listen_sock_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
            return false;
        }
        socklen_t alen = sizeof(addr);
        if (::getsockname(listen_sock_, reinterpret_cast<sockaddr*>(&addr), &alen) != 0) {
            return false;
        }
        port_ = ntohs(addr.sin_port);
        if (::listen(listen_sock_, 16) != 0) return false;

        stop_.store(false);
        thread_ = std::thread(&LocalTlsWsServer::accept_loop, this);
        return true;
    }

    void stop() {
        stop_.store(true);
        if (listen_sock_ != kInvalidNativeSocket) {
#ifdef _WIN32
            ::shutdown(listen_sock_, SD_BOTH);
#else
            ::shutdown(listen_sock_, SHUT_RDWR);
#endif
            close_sock(listen_sock_);
            listen_sock_ = kInvalidNativeSocket;
        }
        if (thread_.joinable()) thread_.join();
        mbedtls_ssl_config_free(&conf_);
        mbedtls_ctr_drbg_free(&ctr_drbg_);
        mbedtls_entropy_free(&entropy_);
        mbedtls_pk_free(&pkey_);
        mbedtls_x509_crt_free(&cert_);
    }

    uint16_t port() const { return port_; }
    bool saw_plaintext_fallthrough() const { return saw_plaintext_.load(); }

private:
    void accept_loop() {
        while (!stop_.load()) {
            NativeSocket client = ::accept(listen_sock_, nullptr, nullptr);
            if (client == kInvalidNativeSocket) break;

            // Peek first wire byte: for TLS it MUST be 0x16 (ClientHello), never 'G' (HTTP GET).
            uint8_t first = 0;
            const int peeked = ::recv(client, reinterpret_cast<char*>(&first), 1, MSG_PEEK);
            if (peeked == 1 && first != 0x16) {
                saw_plaintext_.store(true);
                close_sock(client);
                continue;
            }

            mbedtls_ssl_context ssl;
            mbedtls_ssl_init(&ssl);
            if (mbedtls_ssl_setup(&ssl, &conf_) == 0) {
                mbedtls_ssl_set_bio(&ssl, &client, bio_send_srv, bio_recv_srv, nullptr);
                if (mbedtls_ssl_handshake(&ssl) == 0) {
                    // Read HTTP upgrade request and send minimal 101 Switching Protocols.
                    unsigned char buf[1024];
                    int n = mbedtls_ssl_read(&ssl, buf, sizeof(buf));
                    if (n > 0) {
                        const char* resp =
                            "HTTP/1.1 101 Switching Protocols\r\n"
                            "Upgrade: websocket\r\n"
                            "Connection: Upgrade\r\n"
                            "Sec-WebSocket-Accept: dGhlIHNhbXBsZSBub25jZQ==\r\n\r\n";
                        mbedtls_ssl_write(&ssl, reinterpret_cast<const unsigned char*>(resp),
                                          std::strlen(resp));
                        // Push a few small unmasked server text frames while client reads/closes.
                        const uint8_t frame[] = {0x81, 0x04, 'p', 'i', 'n', 'g'};
                        for (int k = 0; k < 4 && !stop_.load(); ++k) {
                            if (mbedtls_ssl_write(&ssl, frame, sizeof(frame)) <= 0) break;
                            std::this_thread::sleep_for(std::chrono::milliseconds(1));
                        }
                    }
                }
            }
            mbedtls_ssl_free(&ssl);
            close_sock(client);
        }
    }

    mbedtls_x509_crt cert_{};
    mbedtls_pk_context pkey_{};
    mbedtls_entropy_context entropy_{};
    mbedtls_ctr_drbg_context ctr_drbg_{};
    mbedtls_ssl_config conf_{};
    NativeSocket listen_sock_ = kInvalidNativeSocket;
    uint16_t port_ = 0;
    std::atomic<bool> stop_{false};
    std::atomic<bool> saw_plaintext_{false};
    std::thread thread_;
};

}  // namespace

int main() {
    const std::string cert_pem = kTestCertPem;
    const std::string key_pem = kTestKeyPem;
#ifdef _WIN32
    WSADATA wsa{};
    WSAStartup(MAKEWORD(2, 2), &wsa);
#endif

    LocalTlsWsServer srv;
    assert(srv.start(cert_pem, key_pem));

    std::mt19937 rng(0x459459u);
    std::uniform_int_distribution<int> delay_us(0, 15000);

    for (int i = 0; i < 200; ++i) {
        ApWsTransport transport;
        ApWsConfig cfg;
        cfg.host = "127.0.0.1";
        cfg.port = std::to_string(srv.port());
        cfg.use_tls = true;
        cfg.skip_tls_verify = true;

        ApWsCallbacks cb;
        cb.on_open = [&]() {
            transport.send_text("{\"cmd\":\"Bounce\"}");
        };
        cb.on_text_message = [](std::string) {};

        assert(transport.connect(cfg, cb));
        transport.send_text("{\"cmd\":\"EarlyTraffic\"}");
        std::this_thread::sleep_for(std::chrono::microseconds(delay_us(rng)));
        transport.close();
        assert(!transport.is_connected());
    }

    assert(!srv.saw_plaintext_fallthrough());
    srv.stop();

#ifdef _WIN32
    WSACleanup();
#endif
    std::cout << "PASS: test_ap_ws_tls_close_race (200 iterations)\n";
    return 0;
}
