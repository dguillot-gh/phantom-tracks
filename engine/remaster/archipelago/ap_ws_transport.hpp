// Portable WebSocket/TLS transport interface and RFC 6455 framing helpers.
// Supports native WinHTTP WebSockets on Windows, POSIX/OpenSSL on Linux/Android,
// explicit CA bundle paths for Android arm64, and injectable mock transports for tests.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace ntr::ap {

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

struct WsFrame {
    bool fin = true;
    WsOpcode opcode = WsOpcode::Text;
    std::vector<uint8_t> payload;
};

// Encodes an RFC 6455 frame (clients must set masked=true with a 4-byte masking key).
std::vector<uint8_t> ws_encode_frame(WsOpcode opcode, const uint8_t* data, size_t len,
                                     bool masked, const uint8_t mask_key[4]);

// Decodes a single RFC 6455 frame from a stream buffer.
// Returns true if a complete frame was decoded and consumes bytes_consumed.
bool ws_decode_frame(const uint8_t* data, size_t len, WsFrame& out, size_t& bytes_consumed);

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

    // Receives up to one frame if available within timeout_ms. Returns false on fatal error/close.
    virtual bool poll_receive(int timeout_ms) = 0;

    // Gracefully closes the connection.
    virtual void close(int code = 1000, const std::string& reason = "") = 0;

    virtual bool is_open() const = 0;
};

// Creates the default platform WebSocket/TLS transport:
// - Windows: WinHTTP WebSocket (supports wss:// via Schannel OS trust store)
// - Linux/Android: POSIX socket transport with optional OpenSSL/mbedTLS TLS (configurable CA bundle)
std::unique_ptr<IWebSocketTransport> create_default_ws_transport();

}  // namespace ntr::ap
