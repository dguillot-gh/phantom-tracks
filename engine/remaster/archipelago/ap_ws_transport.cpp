#include "ap_ws_transport.hpp"
#include "ap_async_dns.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <random>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef NTR_AP_USE_OPENSSL
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>
#endif
#ifdef NTR_AP_USE_MBEDTLS
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/error.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#endif
#endif

namespace ntr::ap {

namespace {

// Self-contained SHA-1 (RFC 3174) for RFC 6455 Sec-WebSocket-Accept validation.
inline uint32_t sha1_rotl(uint32_t v, int n) {
    return (v << n) | (v >> (32 - n));
}

std::array<uint8_t, 20> sha1_digest(const std::string& input) {
    uint32_t h0 = 0x67452301u;
    uint32_t h1 = 0xEFCDAB89u;
    uint32_t h2 = 0x98BADCFEu;
    uint32_t h3 = 0x10325476u;
    uint32_t h4 = 0xC3D2E1F0u;

    std::vector<uint8_t> msg(input.begin(), input.end());
    const uint64_t bit_len = static_cast<uint64_t>(msg.size()) * 8u;
    msg.push_back(0x80u);
    while ((msg.size() % 64u) != 56u) msg.push_back(0x00u);
    for (int i = 56; i >= 0; i -= 8) {
        msg.push_back(static_cast<uint8_t>((bit_len >> i) & 0xFFu));
    }

    uint32_t w[80];
    for (size_t off = 0; off < msg.size(); off += 64) {
        for (int i = 0; i < 16; ++i) {
            w[i] = (static_cast<uint32_t>(msg[off + i * 4 + 0]) << 24) |
                   (static_cast<uint32_t>(msg[off + i * 4 + 1]) << 16) |
                   (static_cast<uint32_t>(msg[off + i * 4 + 2]) << 8) |
                   (static_cast<uint32_t>(msg[off + i * 4 + 3]));
        }
        for (int i = 16; i < 80; ++i) {
            w[i] = sha1_rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        }

        uint32_t a = h0, b = h1, c = h2, d = h3, e = h4;
        for (int i = 0; i < 80; ++i) {
            uint32_t f = 0, k = 0;
            if (i < 20) {
                f = (b & c) | ((~b) & d);
                k = 0x5A827999u;
            } else if (i < 40) {
                f = b ^ c ^ d;
                k = 0x6ED9EBA1u;
            } else if (i < 60) {
                f = (b & c) | (b & d) | (c & d);
                k = 0x8F1BBCDCu;
            } else {
                f = b ^ c ^ d;
                k = 0xCA62C1D6u;
            }
            uint32_t temp = sha1_rotl(a, 5) + f + e + k + w[i];
            e = d;
            d = c;
            c = sha1_rotl(b, 30);
            b = a;
            a = temp;
        }
        h0 += a;
        h1 += b;
        h2 += c;
        h3 += d;
        h4 += e;
    }

    std::array<uint8_t, 20> out{};
    const uint32_t hs[5] = {h0, h1, h2, h3, h4};
    for (int i = 0; i < 5; ++i) {
        out[i * 4 + 0] = static_cast<uint8_t>((hs[i] >> 24) & 0xFFu);
        out[i * 4 + 1] = static_cast<uint8_t>((hs[i] >> 16) & 0xFFu);
        out[i * 4 + 2] = static_cast<uint8_t>((hs[i] >> 8) & 0xFFu);
        out[i * 4 + 3] = static_cast<uint8_t>(hs[i] & 0xFFu);
    }
    return out;
}

std::string base64_encode(const uint8_t* data, size_t len) {
    static const char kTab[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((len + 2) / 3) * 4);
    size_t i = 0;
    while (i + 2 < len) {
        uint32_t n = (static_cast<uint32_t>(data[i]) << 16) |
                     (static_cast<uint32_t>(data[i + 1]) << 8) |
                     static_cast<uint32_t>(data[i + 2]);
        out.push_back(kTab[(n >> 18) & 63]);
        out.push_back(kTab[(n >> 12) & 63]);
        out.push_back(kTab[(n >> 6) & 63]);
        out.push_back(kTab[n & 63]);
        i += 3;
    }
    if (i < len) {
        uint32_t n = static_cast<uint32_t>(data[i]) << 16;
        if (i + 1 < len) n |= static_cast<uint32_t>(data[i + 1]) << 8;
        out.push_back(kTab[(n >> 18) & 63]);
        out.push_back(kTab[(n >> 12) & 63]);
        out.push_back(i + 1 < len ? kTab[(n >> 6) & 63] : '=');
        out.push_back('=');
    }
    return out;
}

std::string ascii_lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string trim_ascii(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r')) ++a;
    size_t b = s.size();
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) --b;
    return s.substr(a, b - a);
}

void fill_random_bytes(uint8_t* dst, size_t len) {
    std::random_device rd;
    for (size_t i = 0; i < len; ++i) {
        dst[i] = static_cast<uint8_t>(rd() & 0xFFu);
    }
}

bool is_control_opcode(WsOpcode op) {
    return (static_cast<uint8_t>(op) & 0x08u) != 0;
}

bool is_valid_opcode(WsOpcode op) {
    switch (op) {
        case WsOpcode::Continuation:
        case WsOpcode::Text:
        case WsOpcode::Binary:
        case WsOpcode::Close:
        case WsOpcode::Ping:
        case WsOpcode::Pong:
            return true;
    }
    return false;
}

}  // namespace

std::string ws_generate_nonce_key() {
    uint8_t nonce[16];
    fill_random_bytes(nonce, sizeof(nonce));
    return base64_encode(nonce, sizeof(nonce));
}

std::string ws_compute_accept_key(const std::string& client_key) {
    static const char kGuid[] = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    auto digest = sha1_digest(trim_ascii(client_key) + kGuid);
    return base64_encode(digest.data(), digest.size());
}

bool ws_validate_upgrade_response(const std::string& header_block,
                                  const std::string& expected_accept,
                                  std::string& err_out) {
    size_t line_end = header_block.find("\r\n");
    if (line_end == std::string::npos) {
        err_out = "Malformed HTTP upgrade response (no status line)";
        return false;
    }
    std::string status = header_block.substr(0, line_end);
    const bool ok_11 = status.rfind("HTTP/1.1 101", 0) == 0 &&
                       (status.size() == 12 || status[12] == ' ');
    const bool ok_10 = status.rfind("HTTP/1.0 101", 0) == 0 &&
                       (status.size() == 12 || status[12] == ' ');
    if (!ok_11 && !ok_10) {
        err_out = "Server rejected WebSocket upgrade: " + status;
        return false;
    }

    bool got_upgrade = false;
    bool got_connection = false;
    bool got_accept = false;
    size_t pos = line_end + 2;
    while (pos < header_block.size()) {
        size_t next = header_block.find("\r\n", pos);
        if (next == std::string::npos) next = header_block.size();
        if (next == pos) break;
        std::string line = header_block.substr(pos, next - pos);
        pos = next + 2;
        size_t colon = line.find(':');
        if (colon == std::string::npos) continue;
        std::string name = ascii_lower(trim_ascii(line.substr(0, colon)));
        std::string value = trim_ascii(line.substr(colon + 1));
        if (name == "upgrade" && ascii_lower(value) == "websocket") {
            got_upgrade = true;
        } else if (name == "connection" &&
                   ascii_lower(value).find("upgrade") != std::string::npos) {
            got_connection = true;
        } else if (name == "sec-websocket-accept" && value == expected_accept) {
            got_accept = true;
        }
    }

    if (!got_upgrade || !got_connection) {
        err_out = "HTTP 101 response missing required Upgrade/Connection headers";
        return false;
    }
    if (!got_accept) {
        err_out = "HTTP 101 response failed Sec-WebSocket-Accept verification";
        return false;
    }
    return true;
}

bool parse_ws_endpoint(const std::string& address, bool default_tls, WsEndpoint& out) {
    if (address.empty()) return false;
    std::string rest = address;
    out.use_tls = default_tls;
    out.port = 38281;
    out.path = "/";

    if (rest.rfind("wss://", 0) == 0) {
        out.use_tls = true;
        rest = rest.substr(6);
    } else if (rest.rfind("ws://", 0) == 0) {
        out.use_tls = false;
        rest = rest.substr(5);
    }

    size_t slash = rest.find('/');
    if (slash != std::string::npos) {
        out.path = rest.substr(slash);
        rest = rest.substr(0, slash);
    }
    if (rest.empty()) return false;

    if (rest.front() == '[') {
        size_t close_b = rest.find(']');
        if (close_b == std::string::npos) return false;
        out.host = rest.substr(1, close_b - 1);
        if (close_b + 1 < rest.size() && rest[close_b + 1] == ':') {
            int p = std::atoi(rest.substr(close_b + 2).c_str());
            if (p <= 0 || p > 65535) return false;
            out.port = static_cast<uint16_t>(p);
        }
    } else {
        size_t colon = rest.rfind(':');
        if (colon != std::string::npos) {
            out.host = rest.substr(0, colon);
            std::string port_str = rest.substr(colon + 1);
            if (port_str.empty() || !std::all_of(port_str.begin(), port_str.end(),
                                                 [](unsigned char c) { return std::isdigit(c) != 0; })) {
                return false;
            }
            int p = std::atoi(port_str.c_str());
            if (p <= 0 || p > 65535) return false;
            out.port = static_cast<uint16_t>(p);
        } else {
            out.host = rest;
        }
    }
    return !out.host.empty();
}

std::vector<uint8_t> ws_encode_frame(WsOpcode opcode, const uint8_t* data, size_t len,
                                     bool masked, const uint8_t mask_key[4]) {
    std::vector<uint8_t> frame;
    frame.reserve(len + 14);
    frame.push_back(static_cast<uint8_t>(0x80 | static_cast<uint8_t>(opcode)));

    const uint8_t mask_bit = masked ? 0x80 : 0x00;
    if (len < 126) {
        frame.push_back(static_cast<uint8_t>(mask_bit | len));
    } else if (len <= 0xFFFF) {
        frame.push_back(static_cast<uint8_t>(mask_bit | 126));
        frame.push_back(static_cast<uint8_t>((len >> 8) & 0xFF));
        frame.push_back(static_cast<uint8_t>(len & 0xFF));
    } else {
        frame.push_back(static_cast<uint8_t>(mask_bit | 127));
        for (int shift = 56; shift >= 0; shift -= 8) {
            frame.push_back(static_cast<uint8_t>((static_cast<uint64_t>(len) >> shift) & 0xFF));
        }
    }

    if (masked) {
        for (int i = 0; i < 4; ++i) frame.push_back(mask_key[i]);
        for (size_t i = 0; i < len; ++i) {
            frame.push_back(static_cast<uint8_t>(data[i] ^ mask_key[i & 3]));
        }
    } else if (data && len > 0) {
        frame.insert(frame.end(), data, data + len);
    }
    return frame;
}

WsDecodeStatus ws_decode_frame_status(const uint8_t* data, size_t len,
                                      WsFrame& out, size_t& bytes_consumed) {
    bytes_consumed = 0;
    if (len < 2) return WsDecodeStatus::Incomplete;

    const uint8_t b0 = data[0];
    const uint8_t b1 = data[1];
    out.fin = (b0 & 0x80) != 0;
    out.opcode = static_cast<WsOpcode>(b0 & 0x0F);
    if (!is_valid_opcode(out.opcode)) return WsDecodeStatus::Error;

    const bool masked = (b1 & 0x80) != 0;
    uint64_t payload_len = b1 & 0x7F;
    size_t offset = 2;

    if (payload_len == 126) {
        if (len < offset + 2) return WsDecodeStatus::Incomplete;
        payload_len = (static_cast<uint64_t>(data[offset]) << 8) | data[offset + 1];
        offset += 2;
    } else if (payload_len == 127) {
        if (len < offset + 8) return WsDecodeStatus::Incomplete;
        if ((data[offset] & 0x80) != 0) return WsDecodeStatus::Error;  // MSB must be 0 per RFC 6455
        payload_len = 0;
        for (int i = 0; i < 8; ++i) {
            payload_len = (payload_len << 8) | data[offset + i];
        }
        offset += 8;
    }

    if (is_control_opcode(out.opcode) && (!out.fin || payload_len > 125)) {
        return WsDecodeStatus::Error;
    }
    if (payload_len > kMaxWsFrameBytes) {
        return WsDecodeStatus::Error;
    }

    uint8_t mask_key[4] = {0, 0, 0, 0};
    if (masked) {
        if (len < offset + 4) return WsDecodeStatus::Incomplete;
        std::memcpy(mask_key, data + offset, 4);
        offset += 4;
    }

    if (len < offset + static_cast<size_t>(payload_len)) return WsDecodeStatus::Incomplete;

    out.payload.resize(static_cast<size_t>(payload_len));
    for (size_t i = 0; i < static_cast<size_t>(payload_len); ++i) {
        out.payload[i] = masked ? static_cast<uint8_t>(data[offset + i] ^ mask_key[i & 3])
                                : data[offset + i];
    }
    bytes_consumed = offset + static_cast<size_t>(payload_len);
    return WsDecodeStatus::Ok;
}

bool ws_decode_frame(const uint8_t* data, size_t len, WsFrame& out, size_t& bytes_consumed) {
    return ws_decode_frame_status(data, len, out, bytes_consumed) == WsDecodeStatus::Ok;
}

std::string detect_system_ca_bundle() {
#ifndef _WIN32
    static const char* kCandidates[] = {
        "/etc/ssl/certs/ca-certificates.crt",   // Debian / Ubuntu / Linux
        "/etc/pki/tls/certs/ca-bundle.crt",     // Fedora / RHEL
        "/etc/ssl/cert.pem",                    // Alpine / macOS
        "/system/etc/security/cacerts",         // Android system trust store dir
    };
    struct stat st {};
    for (const char* path : kCandidates) {
        if (stat(path, &st) == 0) return path;
    }
#endif
    return {};
}

#ifdef _WIN32

// WinHTTP WebSocket transport using WINHTTP_FLAG_ASYNC so connect(), handshake,
// receive, and close() are ALL 100% cancellable with zero handle-close deadlocks.
class WinHttpWsTransport final : public IWebSocketTransport {
public:
    ~WinHttpWsTransport() override { close(1000, ""); }

    void set_callbacks(MessageCallback on_message,
                       CloseCallback on_close,
                       ErrorCallback on_error) override {
        std::lock_guard<std::mutex> lk(mu_);
        on_message_ = std::move(on_message);
        on_close_ = std::move(on_close);
        on_error_ = std::move(on_error);
    }

    void set_ca_bundle_path(const std::string& path) override {
        std::lock_guard<std::mutex> lk(mu_);
        ca_bundle_ = path;
    }

    bool connect(const WsEndpoint& endpoint, std::string& err_out) override {
        close(1000, "");
        auto ctx = std::make_shared<AsyncCtx>();
        {
            std::lock_guard<std::mutex> lk(ctx_mu_);
            ctx_ = ctx;
        }

        const std::wstring whost(endpoint.host.begin(), endpoint.host.end());
        const std::wstring wpath(endpoint.path.begin(), endpoint.path.end());

        HINTERNET session = WinHttpOpen(L"PhantomTracks-AP/1.0",
                                        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                        WINHTTP_NO_PROXY_NAME,
                                        WINHTTP_NO_PROXY_BYPASS,
                                        WINHTTP_FLAG_ASYNC);
        if (!session) {
            err_out = "WinHttpOpen failed";
            close(1006, "");
            return false;
        }
        WinHttpSetTimeouts(session, 5000, 5000, 5000, 5000);
        WinHttpSetStatusCallback(session, &WinHttpWsTransport::status_callback,
                                 WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS, 0);

        HINTERNET conn = WinHttpConnect(session, whost.c_str(), endpoint.port, 0);
        if (!conn) {
            WinHttpCloseHandle(session);
            err_out = "WinHttpConnect failed";
            close(1006, "");
            return false;
        }

        DWORD flags = endpoint.use_tls ? WINHTTP_FLAG_SECURE : 0;
        HINTERNET req = WinHttpOpenRequest(conn, L"GET", wpath.c_str(), nullptr,
                                           WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
        if (!req) {
            WinHttpCloseHandle(conn);
            WinHttpCloseHandle(session);
            err_out = "WinHttpOpenRequest failed";
            close(1006, "");
            return false;
        }
        if (!WinHttpSetOption(req, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0)) {
            WinHttpCloseHandle(req);
            WinHttpCloseHandle(conn);
            WinHttpCloseHandle(session);
            err_out = "WinHttpSetOption(UPGRADE_TO_WEB_SOCKET) failed";
            close(1006, "");
            return false;
        }

        {
            std::lock_guard<std::mutex> lk(handle_mu_);
            if (ctx->cancelled.load()) {
                WinHttpCloseHandle(req);
                WinHttpCloseHandle(conn);
                WinHttpCloseHandle(session);
                err_out = "Connection cancelled";
                return false;
            }
            session_ = session;
            conn_ = conn;
            req_ = req;
        }

        // Send upgrade request asynchronously.
        ctx->reset_op();
        if (!WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                WINHTTP_NO_REQUEST_DATA, 0, 0,
                                reinterpret_cast<DWORD_PTR>(ctx.get()))) {
            if (GetLastError() != ERROR_IO_PENDING) {
                err_out = "WinHttpSendRequest failed";
                close(1006, "");
                return false;
            }
        }
        if (!ctx->wait_op(5000)) {
            err_out = ctx->cancelled.load() ? "Connection cancelled" : "WebSocket send request failed/timed out";
            close(1006, "");
            return false;
        }

        // Receive HTTP 101 response asynchronously (cancellable at any moment).
        ctx->reset_op();
        if (!WinHttpReceiveResponse(req, nullptr)) {
            if (GetLastError() != ERROR_IO_PENDING) {
                err_out = "WinHttpReceiveResponse failed";
                close(1006, "");
                return false;
            }
        }
        if (!ctx->wait_op(5000)) {
            err_out = ctx->cancelled.load() ? "Connection cancelled" : "WebSocket handshake failed/timed out";
            close(1006, "");
            return false;
        }

        HINTERNET ws = WinHttpWebSocketCompleteUpgrade(req, reinterpret_cast<DWORD_PTR>(ctx.get()));
        {
            std::lock_guard<std::mutex> lk(handle_mu_);
            if (req_) {
                WinHttpCloseHandle(req_);
                req_ = nullptr;
            }
            if (!ws || ctx->cancelled.load()) {
                if (ws) WinHttpCloseHandle(ws);
                ws = nullptr;
            } else {
                ws_ = ws;
            }
        }
        if (!ws) {
            err_out = ctx->cancelled.load() ? "Connection cancelled"
                                            : "WinHttpWebSocketCompleteUpgrade failed";
            close(1006, "");
            return false;
        }

        open_.store(true);
        start_async_receive(ws, ctx);
        return true;
    }

    bool send_text(const std::string& text, std::string& err_out) override {
        HINTERNET ws = nullptr;
        {
            std::lock_guard<std::mutex> lk(handle_mu_);
            ws = ws_;
        }
        if (!open_.load() || !ws) {
            err_out = "WebSocket not connected";
            return false;
        }
        std::lock_guard<std::mutex> send_lk(send_mu_);
        DWORD err = WinHttpWebSocketSend(ws, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE,
                                         const_cast<char*>(text.data()),
                                         static_cast<DWORD>(text.size()));
        if (err != NO_ERROR && err != ERROR_IO_PENDING) {
            err_out = "WinHttpWebSocketSend failed: " + std::to_string(err);
            return false;
        }
        return true;
    }

    bool poll_receive(int timeout_ms) override {
        std::shared_ptr<AsyncCtx> ctx;
        {
            std::lock_guard<std::mutex> lk(ctx_mu_);
            ctx = ctx_;
        }
        if (!ctx) return false;
        if (!open_.load() && ctx->rx_empty()) return false;

        std::deque<InboundItem> batch;
        {
            std::unique_lock<std::mutex> lk(ctx->mu);
            if (ctx->rx_queue.empty() && open_.load() && !ctx->cancelled.load()) {
                ctx->cv.wait_for(lk, std::chrono::milliseconds(std::max(1, timeout_ms)),
                                 [&] { return !ctx->rx_queue.empty() || !open_.load() || ctx->cancelled.load(); });
            }
            batch.swap(ctx->rx_queue);
        }

        bool alive = open_.load();
        for (const auto& item : batch) {
            if (item.kind == InboundKind::Message) {
                MessageCallback cb;
                { std::lock_guard<std::mutex> lk(mu_); cb = on_message_; }
                if (cb) cb(item.text);
            } else if (item.kind == InboundKind::Close) {
                alive = false;
                CloseCallback cb;
                { std::lock_guard<std::mutex> lk(mu_); cb = on_close_; }
                if (cb) cb(item.code, item.text);
            } else if (item.kind == InboundKind::Error) {
                alive = false;
                ErrorCallback cb;
                { std::lock_guard<std::mutex> lk(mu_); cb = on_error_; }
                if (cb) cb(item.text);
            }
        }
        return alive;
    }

    void close(int /*code*/, const std::string& /*reason*/) override {
        open_.store(false);
        std::shared_ptr<AsyncCtx> ctx;
        {
            std::lock_guard<std::mutex> lk(ctx_mu_);
            ctx = ctx_;
        }
        if (ctx) {
            ctx->cancelled.store(true);
            ctx->cv.notify_all();
        }
        HINTERNET ws = nullptr;
        HINTERNET req = nullptr;
        HINTERNET conn = nullptr;
        HINTERNET session = nullptr;
        {
            std::lock_guard<std::mutex> lk(handle_mu_);
            ws = ws_;
            req = req_;
            conn = conn_;
            session = session_;
            ws_ = nullptr;
            req_ = nullptr;
            conn_ = nullptr;
            session_ = nullptr;
        }
        if (ws) WinHttpCloseHandle(ws);
        if (req) WinHttpCloseHandle(req);
        if (conn) WinHttpCloseHandle(conn);
        if (session) WinHttpCloseHandle(session);
        if (ctx) {
            ctx->cv.notify_all();
            std::lock_guard<std::mutex> lk(ctx_mu_);
            if (ctx_ == ctx) ctx_.reset();
        }
    }

    bool is_open() const override { return open_.load(); }

private:
    enum class InboundKind : uint8_t { Message, Close, Error };
    struct InboundItem {
        InboundKind kind = InboundKind::Message;
        int code = 1000;
        std::string text;
    };

    struct AsyncCtx {
        std::mutex mu;
        std::condition_variable cv;
        std::atomic<bool> cancelled{false};
        bool op_done = false;
        bool op_ok = false;
        std::deque<InboundItem> rx_queue;
        std::string msg_acc;
        char recv_buf[8192]{};
        WinHttpWsTransport* owner = nullptr;
        HINTERNET ws_handle = nullptr;

        void reset_op() {
            std::lock_guard<std::mutex> lk(mu);
            op_done = false;
            op_ok = false;
        }
        void complete_op(bool ok) {
            {
                std::lock_guard<std::mutex> lk(mu);
                op_done = true;
                op_ok = ok;
            }
            cv.notify_all();
        }
        bool wait_op(int timeout_ms) {
            std::unique_lock<std::mutex> lk(mu);
            cv.wait_for(lk, std::chrono::milliseconds(timeout_ms),
                        [&] { return op_done || cancelled.load(); });
            return op_done && op_ok && !cancelled.load();
        }
        void push_rx(InboundItem item) {
            {
                std::lock_guard<std::mutex> lk(mu);
                rx_queue.push_back(std::move(item));
            }
            cv.notify_one();
        }
        bool rx_empty() {
            std::lock_guard<std::mutex> lk(mu);
            return rx_queue.empty();
        }
    };

    void start_async_receive(HINTERNET ws, const std::shared_ptr<AsyncCtx>& ctx) {
        if (!open_.load() || ctx->cancelled.load()) return;
        ctx->owner = this;
        ctx->ws_handle = ws;
        DWORD err = WinHttpWebSocketReceive(ws, ctx->recv_buf, sizeof(ctx->recv_buf), nullptr, nullptr);
        if (err != ERROR_IO_PENDING && err != NO_ERROR) {
            open_.store(false);
            ctx->push_rx({InboundKind::Error, 1006, "WinHttpWebSocketReceive failed: " + std::to_string(err)});
        }
    }

    static void CALLBACK status_callback(HINTERNET /*hInternet*/,
                                         DWORD_PTR dwContext,
                                         DWORD dwInternetStatus,
                                         LPVOID lpvStatusInformation,
                                         DWORD /*dwStatusInformationLength*/) {
        auto* ctx = reinterpret_cast<AsyncCtx*>(dwContext);
        if (!ctx) return;

        switch (dwInternetStatus) {
            case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
            case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE:
                ctx->complete_op(true);
                break;
            case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR:
                ctx->complete_op(false);
                if (ctx->owner && !ctx->cancelled.load()) {
                    ctx->owner->open_.store(false);
                    ctx->push_rx({InboundKind::Error, 1006, "WinHTTP async request error"});
                }
                break;
            case WINHTTP_CALLBACK_STATUS_READ_COMPLETE: {
                if (ctx->cancelled.load() || !ctx->owner) break;
                auto* status = static_cast<WINHTTP_WEB_SOCKET_STATUS*>(lpvStatusInformation);
                if (!status) break;
                if (status->eBufferType == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) {
                    ctx->owner->open_.store(false);
                    ctx->push_rx({InboundKind::Close, 1000, "Server closed connection"});
                    break;
                }
                if (status->dwBytesTransferred > 0) {
                    if (ctx->msg_acc.size() + status->dwBytesTransferred > kMaxWsFrameBytes) {
                        ctx->owner->open_.store(false);
                        ctx->push_rx({InboundKind::Error, 1009, "WebSocket message exceeded 16 MiB limit"});
                        break;
                    }
                    ctx->msg_acc.append(ctx->recv_buf, status->dwBytesTransferred);
                }
                if (status->eBufferType == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE ||
                    status->eBufferType == WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE) {
                    if (!ctx->msg_acc.empty()) {
                        ctx->push_rx({InboundKind::Message, 0, std::move(ctx->msg_acc)});
                        ctx->msg_acc.clear();
                    }
                }
                if (!ctx->cancelled.load() && ctx->owner->open_.load()) {
                    ctx->owner->start_async_receive(ctx->ws_handle,
                        std::shared_ptr<AsyncCtx>(ctx, [](AsyncCtx*) {}));
                }
                break;
            }
            default:
                break;
        }
    }

    std::mutex handle_mu_;
    std::mutex send_mu_;
    HINTERNET session_ = nullptr;
    HINTERNET conn_ = nullptr;
    HINTERNET req_ = nullptr;
    HINTERNET ws_ = nullptr;

    std::atomic<bool> open_{false};
    std::mutex ctx_mu_;
    std::shared_ptr<AsyncCtx> ctx_;

    std::mutex mu_;
    std::string ca_bundle_;
    MessageCallback on_message_;
    CloseCallback on_close_;
    ErrorCallback on_error_;
};

std::unique_ptr<IWebSocketTransport> create_default_ws_transport() {
    return std::make_unique<WinHttpWsTransport>();
}

#else

// POSIX non-blocking WebSocket transport with:
// - OpenSSL (Linux) or mbedTLS (Android) TLS 1.2+ with certificate & hostname verification
// - Never falls back from wss:// to plaintext ws://
// - Non-blocking connect/handshake/read with immediate cancel support on close()
// - Preserves bytes received after the HTTP 101 header terminator
// - MSG_NOSIGNAL + partial-send loop
// - Strict frame size cap and multi-frame message reassembly
class PosixWsTransport final : public IWebSocketTransport {
public:
    ~PosixWsTransport() override { close(1000, ""); }

    void set_callbacks(MessageCallback on_message,
                       CloseCallback on_close,
                       ErrorCallback on_error) override {
        std::lock_guard<std::mutex> lk(mu_);
        on_message_ = std::move(on_message);
        on_close_ = std::move(on_close);
        on_error_ = std::move(on_error);
    }

    void set_ca_bundle_path(const std::string& path) override {
        std::lock_guard<std::mutex> lk(mu_);
        ca_bundle_ = path;
    }

    bool connect(const WsEndpoint& endpoint, std::string& err_out) override {
        close(1000, "");
        cancel_requested_.store(false, std::memory_order_release);

        WorkerIoGuard io_guard(this);

        if (endpoint.use_tls) {
#if !defined(NTR_AP_USE_OPENSSL) && !defined(NTR_AP_USE_MBEDTLS)
            err_out = "TLS backend not available; refusing unencrypted fallback";
            return false;
#endif
        }

        int fd = connect_tcp_with_timeout(endpoint.host, endpoint.port, 10000, err_out);
        if (fd < 0) return false;
        {
            std::lock_guard<std::mutex> lk(sock_mu_);
            if (cancel_requested_.load(std::memory_order_acquire)) {
                ::close(fd);
                err_out = "Connection cancelled";
                return false;
            }
            sock_ = fd;
        }

        use_tls_ = endpoint.use_tls;
        if (use_tls_ && !tls_handshake(fd, endpoint.host, err_out)) {
            io_guard.finish_and_cleanup();
            return false;
        }

        const std::string ws_key = ws_generate_nonce_key();
        const std::string expected_accept = ws_compute_accept_key(ws_key);
        const std::string req =
            "GET " + endpoint.path + " HTTP/1.1\r\n"
            "Host: " + endpoint.host + ":" + std::to_string(endpoint.port) + "\r\n"
            "Upgrade: websocket\r\n"
            "Connection: Upgrade\r\n"
            "Sec-WebSocket-Key: " + ws_key + "\r\n"
            "Sec-WebSocket-Version: 13\r\n\r\n";

        if (!send_all(reinterpret_cast<const uint8_t*>(req.data()), req.size(), 10000, err_out)) {
            io_guard.finish_and_cleanup();
            return false;
        }

        // Read HTTP upgrade response without discarding bytes received after \r\n\r\n.
        std::string resp;
        size_t hdr_end = std::string::npos;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(10000);
        uint8_t tmp[4096];
        while (hdr_end == std::string::npos) {
            if (cancel_requested_.load(std::memory_order_acquire)) {
                err_out = "Connection cancelled";
                io_guard.finish_and_cleanup();
                return false;
            }
            if (std::chrono::steady_clock::now() >= deadline) {
                err_out = "WebSocket handshake timed out";
                io_guard.finish_and_cleanup();
                return false;
            }
            ssize_t n = recv_some(tmp, sizeof(tmp), 50);
            if (n < 0) {
                err_out = "Connection closed during WebSocket handshake";
                io_guard.finish_and_cleanup();
                return false;
            }
            if (n > 0) {
                resp.append(reinterpret_cast<const char*>(tmp), static_cast<size_t>(n));
                if (resp.size() > 65536) {
                    err_out = "HTTP upgrade response header too large";
                    io_guard.finish_and_cleanup();
                    return false;
                }
                hdr_end = resp.find("\r\n\r\n");
            }
        }

        const std::string header_block = resp.substr(0, hdr_end + 4);
        if (!ws_validate_upgrade_response(header_block, expected_accept, err_out)) {
            io_guard.finish_and_cleanup();
            return false;
        }

        rx_buf_.clear();
        frag_buf_.clear();
        frag_active_ = false;
        const size_t body_off = hdr_end + 4;
        if (body_off < resp.size()) {
            rx_buf_.insert(rx_buf_.end(),
                           reinterpret_cast<const uint8_t*>(resp.data() + body_off),
                           reinterpret_cast<const uint8_t*>(resp.data() + resp.size()));
        }

        if (cancel_requested_.load(std::memory_order_acquire)) {
            io_guard.finish_and_cleanup();
            err_out = "Connection cancelled";
            return false;
        }
        open_.store(true, std::memory_order_release);
        return true;
    }

    bool send_text(const std::string& text, std::string& err_out) override {
        if (!open_.load(std::memory_order_acquire) ||
            cancel_requested_.load(std::memory_order_acquire)) {
            err_out = "WebSocket not connected";
            return false;
        }
        WorkerIoGuard io_guard(this);
        if (!open_.load(std::memory_order_acquire) ||
            cancel_requested_.load(std::memory_order_acquire)) {
            err_out = "WebSocket not connected";
            return false;
        }
        uint8_t mask[4];
        fill_random_bytes(mask, sizeof(mask));
        auto frame = ws_encode_frame(WsOpcode::Text,
                                     reinterpret_cast<const uint8_t*>(text.data()),
                                     text.size(), true, mask);
        return send_all(frame.data(), frame.size(), 10000, err_out);
    }

    bool poll_receive(int timeout_ms) override {
        if (!open_.load(std::memory_order_acquire) ||
            cancel_requested_.load(std::memory_order_acquire)) {
            return false;
        }
        WorkerIoGuard io_guard(this);
        if (!open_.load(std::memory_order_acquire) ||
            cancel_requested_.load(std::memory_order_acquire)) {
            return false;
        }

        // First drain any complete frames already buffered (e.g. RoomInfo sent with HTTP 101).
        if (!drain_rx_frames()) return false;
        if (!open_.load(std::memory_order_acquire)) return false;

        uint8_t tmp[4096];
        ssize_t n = recv_some(tmp, sizeof(tmp), timeout_ms);
        if (n < 0) {
            open_.store(false, std::memory_order_release);
            CloseCallback cb;
            { std::lock_guard<std::mutex> lk(mu_); cb = on_close_; }
            if (cb && !cancel_requested_.load(std::memory_order_acquire)) cb(1006, "Connection dropped");
            return false;
        }
        if (n == 0) return true;

        if (rx_buf_.size() + static_cast<size_t>(n) > kMaxWsFrameBytes + 1024) {
            open_.store(false, std::memory_order_release);
            ErrorCallback cb;
            { std::lock_guard<std::mutex> lk(mu_); cb = on_error_; }
            if (cb) cb("WebSocket receive buffer exceeded 16 MiB limit");
            return false;
        }
        rx_buf_.insert(rx_buf_.end(), tmp, tmp + n);
        return drain_rx_frames();
    }

    void close(int /*code*/, const std::string& /*reason*/) override {
        // 1. Signal worker to stop.
        cancel_requested_.store(true, std::memory_order_release);
        open_.store(false, std::memory_order_release);

        // 2. Cancel any in-flight async DNS wait (never waits for getaddrinfo).
        {
            std::lock_guard<std::mutex> dlk(dns_mu_);
            if (active_dns_) {
                active_dns_->cancel();
            }
        }

        // 3. Shut down active socket under sock_mu_ to wake connect/SSL_connect/SSL_read/SSL_write.
        {
            std::lock_guard<std::mutex> lk(sock_mu_);
            if (sock_ >= 0) {
                ::shutdown(sock_, SHUT_RDWR);
            }
        }

        // 4. Wait for any in-flight worker I/O to exit (and never touch TLS/rx_buf_ while active).
        //    Only clean up TLS/buffers/fd directly when no worker call is active on another thread.
        bool can_cleanup_here = false;
        {
            std::unique_lock<std::mutex> lk(io_mu_);
            if (io_depth_ > 0 && io_owner_ != std::this_thread::get_id()) {
                io_cv_.wait(lk, [&] { return io_depth_ == 0; });
            }
            if (io_depth_ == 0) {
                can_cleanup_here = true;
            }
        }
        if (can_cleanup_here) {
            cleanup_worker_state();
        }
    }

    bool is_open() const override { return open_.load(); }

private:
    static bool set_nonblocking(int fd) {
        int flags = ::fcntl(fd, F_GETFL, 0);
        if (flags < 0) return false;
        return ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
    }

    static bool wait_fd(int fd, bool for_write, int timeout_ms) {
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(fd, &fds);
        struct timeval tv {};
        tv.tv_sec = timeout_ms / 1000;
        tv.tv_usec = (timeout_ms % 1000) * 1000;
        int r = ::select(fd + 1, for_write ? nullptr : &fds, for_write ? &fds : nullptr, nullptr, &tv);
        return r > 0;
    }

    int connect_tcp_with_timeout(const std::string& host, uint16_t port,
                                 int timeout_ms, std::string& err_out) {
        // Non-blocking DNS lookup: detached thread owns DnsLookupState so close()
        // never stalls waiting for getaddrinfo().
        auto dns = start_async_dns_lookup(host, std::to_string(port), nullptr);
        {
            std::lock_guard<std::mutex> dlk(dns_mu_);
            active_dns_ = dns;
        }
        DnsLookupResult dns_res = wait_for_dns_lookup(dns, cancel_requested_);
        {
            std::lock_guard<std::mutex> dlk(dns_mu_);
            if (active_dns_ == dns) {
                active_dns_.reset();
            }
        }
        if (dns_res.cancelled || cancel_requested_.load(std::memory_order_acquire)) {
            err_out = "Connection cancelled";
            return -1;
        }
        if (dns_res.gai_error != 0 || dns_res.endpoints.empty()) {
            err_out = "DNS resolution failed for " + host;
            return -1;
        }

        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
        int connected_fd = -1;
        for (const auto& ep : dns_res.endpoints) {
            if (cancel_requested_.load(std::memory_order_acquire)) break;
            int fd = ::socket(ep.family, ep.socktype, ep.protocol);
            if (fd < 0) continue;
#ifdef SO_NOSIGPIPE
            int one = 1;
            ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
            set_nonblocking(fd);
            int r = ::connect(fd, reinterpret_cast<const struct sockaddr*>(&ep.addr), ep.addr_len);
            if (r == 0) {
                connected_fd = fd;
                break;
            }
            if (errno == EINPROGRESS) {
                while (!cancel_requested_.load(std::memory_order_acquire)) {
                    auto now = std::chrono::steady_clock::now();
                    if (now >= deadline) break;
                    int slice = static_cast<int>(std::min<int64_t>(
                        50, std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count()));
                    if (slice <= 0) slice = 1;
                    if (wait_fd(fd, true, slice)) {
                        int so_err = 0;
                        socklen_t len = sizeof(so_err);
                        if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_err, &len) == 0 && so_err == 0) {
                            connected_fd = fd;
                        }
                        break;
                    }
                }
                if (connected_fd >= 0) break;
            }
            ::close(fd);
        }
        if (connected_fd < 0) {
            err_out = cancel_requested_.load(std::memory_order_acquire)
                          ? "Connection cancelled"
                          : "TCP connect failed or timed out";
        }
        return connected_fd;
    }

    bool tls_handshake(int fd, const std::string& host, std::string& err_out) {
        std::string ca_path;
        {
            std::lock_guard<std::mutex> lk(mu_);
            ca_path = ca_bundle_.empty() ? detect_system_ca_bundle() : ca_bundle_;
        }
#if defined(NTR_AP_USE_OPENSSL)
        ssl_ctx_ = SSL_CTX_new(TLS_client_method());
        if (!ssl_ctx_) {
            err_out = "SSL_CTX_new failed";
            return false;
        }
        SSL_CTX_set_min_proto_version(ssl_ctx_, TLS1_2_VERSION);
        SSL_CTX_set_verify(ssl_ctx_, SSL_VERIFY_PEER, nullptr);
        if (!ca_path.empty()) {
            struct stat st {};
            if (stat(ca_path.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
                SSL_CTX_load_verify_locations(ssl_ctx_, nullptr, ca_path.c_str());
            } else {
                SSL_CTX_load_verify_locations(ssl_ctx_, ca_path.c_str(), nullptr);
            }
        } else {
            SSL_CTX_set_default_verify_paths(ssl_ctx_);
        }

        ssl_ = SSL_new(ssl_ctx_);
        if (!ssl_) {
            err_out = "SSL_new failed";
            return false;
        }
        SSL_set_tlsext_host_name(ssl_, host.c_str());
        struct in_addr ipv4 {};
        struct in6_addr ipv6 {};
        if (::inet_pton(AF_INET, host.c_str(), &ipv4) == 1 ||
            ::inet_pton(AF_INET6, host.c_str(), &ipv6) == 1) {
            X509_VERIFY_PARAM* param = SSL_get0_param(ssl_);
            X509_VERIFY_PARAM_set1_ip_asc(param, host.c_str());
        } else {
            SSL_set1_host(ssl_, host.c_str());
        }
        SSL_set_fd(ssl_, fd);

        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(10000);
        for (;;) {
            if (cancel_requested_.load()) {
                err_out = "TLS handshake cancelled";
                return false;
            }
            if (std::chrono::steady_clock::now() >= deadline) {
                err_out = "TLS handshake timed out";
                return false;
            }
            int r = SSL_connect(ssl_);
            if (r == 1) return true;
            int err = SSL_get_error(ssl_, r);
            if (err == SSL_ERROR_WANT_READ) {
                wait_fd(fd, false, 50);
            } else if (err == SSL_ERROR_WANT_WRITE) {
                wait_fd(fd, true, 50);
            } else {
                err_out = "TLS handshake/certificate verification failed";
                return false;
            }
        }
#elif defined(NTR_AP_USE_MBEDTLS)
        mbedtls_ssl_init(&m_ssl_);
        mbedtls_ssl_config_init(&m_conf_);
        mbedtls_x509_crt_init(&m_ca_);
        mbedtls_ctr_drbg_init(&m_drbg_);
        mbedtls_entropy_init(&m_entropy_);
        m_init_ = true;

        const char* pers = "phantomtracks_ap";
        if (mbedtls_ctr_drbg_seed(&m_drbg_, mbedtls_entropy_func, &m_entropy_,
                                  reinterpret_cast<const unsigned char*>(pers), std::strlen(pers)) != 0) {
            err_out = "mbedTLS RNG init failed";
            return false;
        }
        int cert_rc = -1;
        if (!ca_path.empty()) {
            struct stat st {};
            if (stat(ca_path.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
                cert_rc = mbedtls_x509_crt_parse_path(&m_ca_, ca_path.c_str());
            } else {
                cert_rc = mbedtls_x509_crt_parse_file(&m_ca_, ca_path.c_str());
            }
        }
        if (cert_rc < 0) {
            err_out = "Failed to load CA certificates for TLS verification";
            return false;
        }
        if (mbedtls_ssl_config_defaults(&m_conf_, MBEDTLS_SSL_IS_CLIENT,
                                        MBEDTLS_SSL_TRANSPORT_STREAM,
                                        MBEDTLS_SSL_PRESET_DEFAULT) != 0) {
            err_out = "mbedTLS config failed";
            return false;
        }
        mbedtls_ssl_conf_authmode(&m_conf_, MBEDTLS_SSL_VERIFY_REQUIRED);
        mbedtls_ssl_conf_ca_chain(&m_conf_, &m_ca_, nullptr);
        mbedtls_ssl_conf_rng(&m_conf_, mbedtls_ctr_drbg_random, &m_drbg_);
        if (mbedtls_ssl_setup(&m_ssl_, &m_conf_) != 0) {
            err_out = "mbedTLS ssl_setup failed";
            return false;
        }
        if (mbedtls_ssl_set_hostname(&m_ssl_, host.c_str()) != 0) {
            err_out = "mbedTLS set_hostname failed";
            return false;
        }
        mbedtls_ssl_set_bio(&m_ssl_, this, &PosixWsTransport::mbed_send, &PosixWsTransport::mbed_recv, nullptr);

        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(10000);
        for (;;) {
            if (cancel_requested_.load()) {
                err_out = "TLS handshake cancelled";
                return false;
            }
            if (std::chrono::steady_clock::now() >= deadline) {
                err_out = "TLS handshake timed out";
                return false;
            }
            int r = mbedtls_ssl_handshake(&m_ssl_);
            if (r == 0) {
                uint32_t flags = mbedtls_ssl_get_verify_result(&m_ssl_);
                if (flags != 0) {
                    err_out = "TLS certificate/hostname verification failed";
                    return false;
                }
                return true;
            }
            if (r == MBEDTLS_ERR_SSL_WANT_READ) {
                wait_fd(fd, false, 50);
            } else if (r == MBEDTLS_ERR_SSL_WANT_WRITE) {
                wait_fd(fd, true, 50);
            } else {
                err_out = "TLS handshake failed";
                return false;
            }
        }
#else
        (void)fd;
        (void)host;
        err_out = "TLS backend not available; refusing unencrypted fallback";
        return false;
#endif
    }

    void tls_cleanup() {
#if defined(NTR_AP_USE_OPENSSL)
        if (ssl_) {
            SSL_shutdown(ssl_);
            SSL_free(ssl_);
            ssl_ = nullptr;
        }
        if (ssl_ctx_) {
            SSL_CTX_free(ssl_ctx_);
            ssl_ctx_ = nullptr;
        }
#elif defined(NTR_AP_USE_MBEDTLS)
        if (m_init_) {
            mbedtls_ssl_free(&m_ssl_);
            mbedtls_ssl_config_free(&m_conf_);
            mbedtls_x509_crt_free(&m_ca_);
            mbedtls_ctr_drbg_free(&m_drbg_);
            mbedtls_entropy_free(&m_entropy_);
            m_init_ = false;
        }
#endif
    }

    void cleanup_worker_state() {
        tls_cleanup();
        rx_buf_.clear();
        frag_buf_.clear();
        frag_active_ = false;
        int fd = -1;
        {
            std::lock_guard<std::mutex> lk(sock_mu_);
            fd = sock_;
            sock_ = -1;
        }
        if (fd >= 0) {
            ::shutdown(fd, SHUT_RDWR);
            ::close(fd);
        }
    }

    struct WorkerIoGuard {
        PosixWsTransport* self;
        bool active = true;
        explicit WorkerIoGuard(PosixWsTransport* s) : self(s) {
            std::lock_guard<std::mutex> lk(self->io_mu_);
            self->io_owner_ = std::this_thread::get_id();
            ++self->io_depth_;
        }
        void finish_and_cleanup() {
            if (!active) return;
            self->open_.store(false, std::memory_order_release);
            self->cleanup_worker_state();
        }
        ~WorkerIoGuard() {
            bool notify = false;
            {
                std::lock_guard<std::mutex> lk(self->io_mu_);
                if (self->io_depth_ == 1 &&
                    self->cancel_requested_.load(std::memory_order_acquire)) {
                    self->cleanup_worker_state();
                }
                if (--self->io_depth_ == 0) {
                    self->io_owner_ = std::thread::id{};
                    notify = true;
                }
            }
            if (notify) {
                self->io_cv_.notify_all();
            }
        }
    };

    bool send_all(const uint8_t* data, size_t len, int timeout_ms, std::string& err_out) {
        size_t sent = 0;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
        while (sent < len) {
            if (cancel_requested_.load(std::memory_order_acquire)) {
                err_out = "Send cancelled";
                return false;
            }
            int fd = -1;
            { std::lock_guard<std::mutex> lk(sock_mu_); fd = sock_; }
            if (fd < 0) {
                err_out = "Socket closed";
                return false;
            }
            if (std::chrono::steady_clock::now() >= deadline) {
                err_out = "Send timed out";
                return false;
            }
            ssize_t n = 0;
            // STRICT INVARIANT: when use_tls_ is true, NEVER fall through to plain send().
            if (use_tls_) {
#if defined(NTR_AP_USE_OPENSSL)
                if (!ssl_) {
                    err_out = "TLS session not active";
                    return false;
                }
                int r = SSL_write(ssl_, data + sent, static_cast<int>(len - sent));
                if (r > 0) {
                    n = r;
                } else {
                    int err = SSL_get_error(ssl_, r);
                    if (err == SSL_ERROR_WANT_WRITE) { wait_fd(fd, true, 50); continue; }
                    if (err == SSL_ERROR_WANT_READ) { wait_fd(fd, false, 50); continue; }
                    err_out = "TLS write failed";
                    return false;
                }
#elif defined(NTR_AP_USE_MBEDTLS)
                if (!m_init_) {
                    err_out = "TLS session not active";
                    return false;
                }
                int r = mbedtls_ssl_write(&m_ssl_, data + sent, len - sent);
                if (r > 0) {
                    n = r;
                } else if (r == MBEDTLS_ERR_SSL_WANT_WRITE) {
                    wait_fd(fd, true, 50);
                    continue;
                } else if (r == MBEDTLS_ERR_SSL_WANT_READ) {
                    wait_fd(fd, false, 50);
                    continue;
                } else {
                    err_out = "TLS write failed";
                    return false;
                }
#else
                err_out = "TLS backend not available; refusing plaintext send";
                return false;
#endif
            } else {
#ifdef MSG_NOSIGNAL
                n = ::send(fd, data + sent, len - sent, MSG_NOSIGNAL);
#else
                n = ::send(fd, data + sent, len - sent, 0);
#endif
                if (n < 0) {
                    if (errno == EINTR) continue;
                    if (errno == EAGAIN || errno == EWOULDBLOCK) {
                        wait_fd(fd, true, 50);
                        continue;
                    }
                    err_out = "Socket send failed";
                    return false;
                }
                if (n == 0) {
                    err_out = "Peer closed connection";
                    return false;
                }
            }
            sent += static_cast<size_t>(n);
        }
        return true;
    }

    // Returns >0 bytes read, 0 on timeout, -1 on EOF/error.
    ssize_t recv_some(uint8_t* dst, size_t cap, int timeout_ms) {
        int fd = -1;
        { std::lock_guard<std::mutex> lk(sock_mu_); fd = sock_; }
        if (fd < 0 || cancel_requested_.load(std::memory_order_acquire)) return -1;

        if (use_tls_) {
#if defined(NTR_AP_USE_OPENSSL)
            if (!ssl_) return -1;
            if (SSL_pending(ssl_) > 0) {
                int r = SSL_read(ssl_, dst, static_cast<int>(cap));
                return r > 0 ? r : -1;
            }
#elif defined(NTR_AP_USE_MBEDTLS)
            if (!m_init_) return -1;
#else
            return -1;
#endif
        }
        if (!wait_fd(fd, false, std::max(1, timeout_ms))) {
            return cancel_requested_.load(std::memory_order_acquire) ? -1 : 0;
        }
        if (cancel_requested_.load(std::memory_order_acquire)) return -1;

        // STRICT INVARIANT: when use_tls_ is true, NEVER fall through to plain recv().
        if (use_tls_) {
#if defined(NTR_AP_USE_OPENSSL)
            if (!ssl_) return -1;
            int r = SSL_read(ssl_, dst, static_cast<int>(cap));
            if (r > 0) return r;
            int err = SSL_get_error(ssl_, r);
            if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE) return 0;
            return -1;
#elif defined(NTR_AP_USE_MBEDTLS)
            if (!m_init_) return -1;
            int r = mbedtls_ssl_read(&m_ssl_, dst, cap);
            if (r > 0) return r;
            if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) return 0;
            return -1;
#else
            return -1;
#endif
        }
        ssize_t n = ::recv(fd, dst, cap, 0);
        if (n < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) return 0;
            return -1;
        }
        return n == 0 ? -1 : n;
    }

    bool drain_rx_frames() {
        while (!rx_buf_.empty()) {
            WsFrame frame;
            size_t used = 0;
            WsDecodeStatus st = ws_decode_frame_status(rx_buf_.data(), rx_buf_.size(), frame, used);
            if (st == WsDecodeStatus::Incomplete) break;
            if (st == WsDecodeStatus::Error) {
                open_.store(false);
                ErrorCallback cb;
                { std::lock_guard<std::mutex> lk(mu_); cb = on_error_; }
                if (cb) cb("Malformed or oversized WebSocket frame");
                return false;
            }
            rx_buf_.erase(rx_buf_.begin(), rx_buf_.begin() + static_cast<std::ptrdiff_t>(used));

            if (frame.opcode == WsOpcode::Close) {
                open_.store(false);
                CloseCallback cb;
                { std::lock_guard<std::mutex> lk(mu_); cb = on_close_; }
                if (cb) cb(1000, "Server closed connection");
                return false;
            }
            if (frame.opcode == WsOpcode::Ping) {
                uint8_t mask[4];
                fill_random_bytes(mask, sizeof(mask));
                auto pong = ws_encode_frame(WsOpcode::Pong, frame.payload.data(),
                                            frame.payload.size(), true, mask);
                std::string dummy;
                (void)send_all(pong.data(), pong.size(), 2000, dummy);
                continue;
            }
            if (frame.opcode == WsOpcode::Pong) continue;

            if (frame.opcode == WsOpcode::Text || frame.opcode == WsOpcode::Binary) {
                if (frame.fin) {
                    if (frame.opcode == WsOpcode::Text) {
                        std::string text(frame.payload.begin(), frame.payload.end());
                        MessageCallback cb;
                        { std::lock_guard<std::mutex> lk(mu_); cb = on_message_; }
                        if (cb) cb(text);
                    }
                } else {
                    frag_active_ = (frame.opcode == WsOpcode::Text);
                    frag_buf_.assign(frame.payload.begin(), frame.payload.end());
                }
            } else if (frame.opcode == WsOpcode::Continuation && frag_active_) {
                if (frag_buf_.size() + frame.payload.size() > kMaxWsFrameBytes) {
                    open_.store(false);
                    ErrorCallback cb;
                    { std::lock_guard<std::mutex> lk(mu_); cb = on_error_; }
                    if (cb) cb("Fragmented WebSocket message exceeded 16 MiB limit");
                    return false;
                }
                frag_buf_.insert(frag_buf_.end(), frame.payload.begin(), frame.payload.end());
                if (frame.fin) {
                    std::string text(frag_buf_.begin(), frag_buf_.end());
                    frag_buf_.clear();
                    frag_active_ = false;
                    MessageCallback cb;
                    { std::lock_guard<std::mutex> lk(mu_); cb = on_message_; }
                    if (cb) cb(text);
                }
            }
        }
        return true;
    }

#ifdef NTR_AP_USE_MBEDTLS
    static int mbed_send(void* ctx, const unsigned char* buf, size_t len) {
        auto* self = static_cast<PosixWsTransport*>(ctx);
        int fd = -1;
        { std::lock_guard<std::mutex> lk(self->sock_mu_); fd = self->sock_; }
        if (fd < 0) return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
#ifdef MSG_NOSIGNAL
        ssize_t n = ::send(fd, buf, len, MSG_NOSIGNAL);
#else
        ssize_t n = ::send(fd, buf, len, 0);
#endif
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) return MBEDTLS_ERR_SSL_WANT_WRITE;
            return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
        }
        return static_cast<int>(n);
    }

    static int mbed_recv(void* ctx, unsigned char* buf, size_t len) {
        auto* self = static_cast<PosixWsTransport*>(ctx);
        int fd = -1;
        { std::lock_guard<std::mutex> lk(self->sock_mu_); fd = self->sock_; }
        if (fd < 0) return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
        ssize_t n = ::recv(fd, buf, len, 0);
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) return MBEDTLS_ERR_SSL_WANT_READ;
            return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
        }
        return n == 0 ? MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY : static_cast<int>(n);
    }
#endif

    std::mutex dns_mu_;
    std::shared_ptr<DnsLookupState> active_dns_;
    std::mutex io_mu_;
    std::condition_variable io_cv_;
    std::thread::id io_owner_{};
    int io_depth_ = 0;
    std::mutex sock_mu_;
    int sock_ = -1;
    bool use_tls_ = false;
#if defined(NTR_AP_USE_OPENSSL)
    SSL_CTX* ssl_ctx_ = nullptr;
    SSL* ssl_ = nullptr;
#elif defined(NTR_AP_USE_MBEDTLS)
    mbedtls_ssl_context m_ssl_{};
    mbedtls_ssl_config m_conf_{};
    mbedtls_x509_crt m_ca_{};
    mbedtls_ctr_drbg_context m_drbg_{};
    mbedtls_entropy_context m_entropy_{};
    bool m_init_ = false;
#endif
    std::vector<uint8_t> rx_buf_;
    std::vector<uint8_t> frag_buf_;
    bool frag_active_ = false;
    std::atomic<bool> open_{false};
    std::atomic<bool> cancel_requested_{false};
    std::mutex mu_;
    std::string ca_bundle_;
    MessageCallback on_message_;
    CloseCallback on_close_;
    ErrorCallback on_error_;
};

std::unique_ptr<IWebSocketTransport> create_default_ws_transport() {
    return std::make_unique<PosixWsTransport>();
}

#endif

}  // namespace ntr::ap
