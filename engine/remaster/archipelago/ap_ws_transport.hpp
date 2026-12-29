// Portable WebSocket/TLS transport interface and RFC 6455 framing helpers.
// Supports native WinHTTP WebSockets on Windows, POSIX + OpenSSL/mbedTLS on Linux/Android,
// explicit CA bundle paths for Android arm64, and injectable mock transports for tests.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace ntr::ap {

constexpr uint64_t kMaxWsFrameBytes = 16ull << 20;  // 16 MiB hard safety cap

// Parsed WebSocket endpoint components.
struct WsEndpoint {
    bool use_tls = true;
    std::string host;
    uint16_t port = 38281;
    std::string path = "/";
};

// Parses "wss://host:port/path", "ws://host:port", or bare "host:port" (defaults to wss://).
bool parse_ws_endpoint(const std::string& address, bool default_tls, WsEndpoint& out);

// RFC 6455 frame opcodes.
enum class WsOpcode : uint8_t {
    Continuation = 0x0,
    Text = 0x1,
    Binary = 0x2,
    Close = 0x8,
    Ping = 0x9,
    Pong = 0xA,
};

enum class WsDecodeStatus : uint8_t {
    Ok,
    Incomplete,
    Error,
};

struct WsFrame {
    bool fin = true;
    WsOpcode opcode = WsOpcode::Text;
    std::vector<uint8_t> payload;
};

// Encodes an RFC 6455 frame (clients must set masked=true with a 4-byte masking key).
std::vector<uint8_t> ws_encode_frame(WsOpcode opcode, const uint8_t* data, size_t len,
                                     bool masked, const uint8_t mask_key[4]);

// Strict 3-state RFC 6455 frame decoder. Returns Error immediately on oversized frames
// (> kMaxWsFrameBytes), reserved opcodes, or invalid/fragmented control frames.
WsDecodeStatus ws_decode_frame_status(const uint8_t* data, size_t len,
                                      WsFrame& out, size_t& bytes_consumed);

// Compatibility helper returning true only when status == Ok.
bool ws_decode_frame(const uint8_t* data, size_t len, WsFrame& out, size_t& bytes_consumed);

// RFC 6455 handshake helpers.
std::string ws_generate_nonce_key();
std::string ws_compute_accept_key(const std::string& client_key);
bool ws_validate_upgrade_response(const std::string& header_block,
                                  const std::string& expected_accept,
                                  std::string& err_out);

// Discovers the default system PEM CA bundle path (Android system certs, Linux certs).
std::string detect_system_ca_bundle();

// Abstract non-blocking/thread-safe WebSocket transport used by APClient.
class IWebSocketTransport {
public:
    using MessageCallback = std::function<void(const std::string& json_text)>;
    using CloseCallback = std::function<void(int code, const std::string& reason)>;
    using ErrorCallback = std::function<void(const std::string& error)>;

    virtual ~IWebSocketTransport() = default;

    virtual void set_callbacks(MessageCallback on_message,
                               CloseCallback on_close,
                               ErrorCallback on_error) = 0;

    virtual void set_ca_bundle_path(const std::string& path) = 0;

    // Establishes the WebSocket connection (called on APClient's worker thread).
    virtual bool connect(const WsEndpoint& endpoint, std::string& err_out) = 0;

    // Sends a single UTF-8 text frame.
    virtual bool send_text(const std::string& text, std::string& err_out) = 0;

    // Waits up to timeout_ms for inbound frames and dispatches callbacks.
    // Returns false on fatal error or close; returns true on timeout or message.
    virtual bool poll_receive(int timeout_ms) = 0;

    // Gracefully closes the connection and cancels any in-flight connect/handshake/read.
    virtual void close(int code = 1000, const std::string& reason = "") = 0;

    virtual bool is_open() const = 0;
};

// Creates the default platform WebSocket/TLS transport:
// - Windows: WinHTTP WebSocket with async reader thread (supports wss:// via Schannel OS trust store)
// - Linux/Android: POSIX non-blocking socket with OpenSSL or mbedTLS TLS verification
std::unique_ptr<IWebSocketTransport> create_default_ws_transport();

}  // namespace ntr::ap
