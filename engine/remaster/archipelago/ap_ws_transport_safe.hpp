#pragma once

#include "ap_async_dns.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace ntr::ap {

#ifdef _WIN32
using NativeSocket = SOCKET;
inline constexpr NativeSocket kInvalidNativeSocket = INVALID_SOCKET;
#else
using NativeSocket = int;
inline constexpr NativeSocket kInvalidNativeSocket = -1;
#endif

struct ApWsConfig {
    std::string host;
    std::string port;
    std::string path = "/";
    bool use_tls = true;
    // Optional PEM CA bundle for server verification (used by tests & custom roots).
    std::string ca_pem;
    // For local loopback tests only; default false (verify peer).
    bool skip_tls_verify = false;
    // Optional custom DNS resolver (for tests). Null uses system getaddrinfo.
    DnsResolverFn dns_resolver = nullptr;
};

struct ApWsCallbacks {
    std::function<void()> on_open;
    std::function<void(std::string)> on_text_message;
    std::function<void(std::string)> on_error;
    std::function<void()> on_close;
};

// Thread-safe WebSocket transport:
//  - ONLY the worker thread touches the mbedTLS session and `rx_buf_`.
//  - `close()` sets `stop_requested_`, cancels any pending async DNS wait,
//    calls `shutdown()` on `active_sock_` under `sock_mtx_` to wake any blocked
//    SSL_connect / SSL_read / SSL_write, joins the worker thread, and returns.
//  - After TLS cleanup (or on any error when `use_tls == true`), nothing can
//    ever fall through to a plaintext socket read/write.
class ApWsTransport {
public:
    ApWsTransport();
    ~ApWsTransport();

    ApWsTransport(const ApWsTransport&) = delete;
    ApWsTransport& operator=(const ApWsTransport&) = delete;

    // Starts the connection asynchronously on the worker thread.
    bool connect(ApWsConfig config, ApWsCallbacks callbacks);

    // Enqueues a UTF-8 WebSocket text frame to be sent by the worker thread.
    // Thread-safe; returns false if stopped or not started.
    bool send_text(std::string payload);

    // Safe to call from any thread (including game thread) and safe to call
    // multiple times. Never touches TLS state or rx_buf_ on the caller's thread.
    // Never blocks on a slow getaddrinfo().
    void close();

    bool is_connected() const {
        return connected_.load(std::memory_order_acquire);
    }

private:
    struct TlsSession;  // Defined in .cpp; exclusively owned by worker thread.

    void worker_main(ApWsConfig config, ApWsCallbacks callbacks);

    // Worker-only I/O helpers. `use_tls` is immutable per connection so a TLS
    // connection can NEVER fall through to plain recv/send.
    int transport_read_worker(bool use_tls,
                              TlsSession* tls,
                              NativeSocket sock,
                              uint8_t* buf,
                              size_t len);
    int transport_write_all_worker(bool use_tls,
                                   TlsSession* tls,
                                   NativeSocket sock,
                                   const uint8_t* data,
                                   size_t len);

    bool perform_ws_handshake_worker(const ApWsConfig& config,
                                     TlsSession* tls,
                                     NativeSocket sock);
    bool flush_tx_queue_worker(bool use_tls,
                               TlsSession* tls,
                               NativeSocket sock);
    bool send_ws_frame_worker(bool use_tls,
                              TlsSession* tls,
                              NativeSocket sock,
                              uint8_t opcode,
                              const uint8_t* payload,
                              size_t len);

    // Socket lifecycle helpers synchronized via sock_mtx_.
    void publish_active_socket(NativeSocket sock);
    void shutdown_active_socket();
    void close_active_socket_worker();

    std::atomic<bool> stop_requested_{false};
    std::atomic<bool> connected_{false};

    std::mutex dns_mtx_;
    std::shared_ptr<DnsLookupState> active_dns_;

    std::mutex sock_mtx_;
    NativeSocket active_sock_ = kInvalidNativeSocket;

    std::mutex tx_mtx_;
    std::deque<std::string> tx_queue_;

    // Exclusively owned and cleared by the worker thread!
    std::vector<uint8_t> rx_buf_;

    std::mutex lifecycle_mtx_;
    std::thread worker_;
};

}  // namespace ntr::ap
