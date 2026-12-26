#include "ap_ws_transport.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <mutex>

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
#include <netdb.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace ntr::ap {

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

bool ws_decode_frame(const uint8_t* data, size_t len, WsFrame& out, size_t& bytes_consumed) {
    bytes_consumed = 0;
    if (len < 2) return false;

    const uint8_t b0 = data[0];
    const uint8_t b1 = data[1];
    out.fin = (b0 & 0x80) != 0;
    out.opcode = static_cast<WsOpcode>(b0 & 0x0F);
    const bool masked = (b1 & 0x80) != 0;
    uint64_t payload_len = b1 & 0x7F;
    size_t offset = 2;

    if (payload_len == 126) {
        if (len < offset + 2) return false;
        payload_len = (static_cast<uint64_t>(data[offset]) << 8) | data[offset + 1];
        offset += 2;
    } else if (payload_len == 127) {
        if (len < offset + 8) return false;
        payload_len = 0;
        for (int i = 0; i < 8; ++i) {
            payload_len = (payload_len << 8) | data[offset + i];
        }
        offset += 8;
    }

    uint8_t mask_key[4] = {0, 0, 0, 0};
    if (masked) {
        if (len < offset + 4) return false;
        std::memcpy(mask_key, data + offset, 4);
        offset += 4;
    }

    constexpr uint64_t kMaxFrameBytes = 16ull << 20;  // 16 MiB safety cap
    if (payload_len > kMaxFrameBytes) return false;
    if (len < offset + static_cast<size_t>(payload_len)) return false;

    out.payload.resize(static_cast<size_t>(payload_len));
    for (size_t i = 0; i < static_cast<size_t>(payload_len); ++i) {
        out.payload[i] = masked ? static_cast<uint8_t>(data[offset + i] ^ mask_key[i & 3])
                                : data[offset + i];
    }
    bytes_consumed = offset + static_cast<size_t>(payload_len);
    return true;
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
        const std::wstring whost(endpoint.host.begin(), endpoint.host.end());
        const std::wstring wpath(endpoint.path.begin(), endpoint.path.end());

        session_ = WinHttpOpen(L"PhantomTracks-AP/1.0",
                               WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                               WINHTTP_NO_PROXY_NAME,
                               WINHTTP_NO_PROXY_BYPASS, 0);
        if (!session_) {
            err_out = "WinHttpOpen failed";
            return false;
        }
        conn_ = WinHttpConnect(session_, whost.c_str(), endpoint.port, 0);
        if (!conn_) {
            err_out = "WinHttpConnect failed";
            cleanup();
            return false;
        }
        DWORD flags = endpoint.use_tls ? WINHTTP_FLAG_SECURE : 0;
        req_ = WinHttpOpenRequest(conn_, L"GET", wpath.c_str(), nullptr,
                                  WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
        if (!req_) {
            err_out = "WinHttpOpenRequest failed";
            cleanup();
            return false;
        }
        if (!WinHttpSetOption(req_, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0)) {
            err_out = "WinHttpSetOption(UPGRADE_TO_WEB_SOCKET) failed";
            cleanup();
            return false;
        }
        if (!WinHttpSendRequest(req_, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
            !WinHttpReceiveResponse(req_, nullptr)) {
            err_out = "WebSocket handshake failed";
            cleanup();
            return false;
        }
        ws_ = WinHttpWebSocketCompleteUpgrade(req_, 0);
        WinHttpCloseHandle(req_);
        req_ = nullptr;
        if (!ws_) {
            err_out = "WinHttpWebSocketCompleteUpgrade failed";
            cleanup();
            return false;
        }
        open_.store(true);
        return true;
    }

    bool send_text(const std::string& text, std::string& err_out) override {
        if (!open_.load() || !ws_) {
            err_out = "WebSocket not connected";
            return false;
        }
        DWORD err = WinHttpWebSocketSend(ws_, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE,
                                         const_cast<char*>(text.data()),
                                         static_cast<DWORD>(text.size()));
        if (err != NO_ERROR) {
            err_out = "WinHttpWebSocketSend failed: " + std::to_string(err);
            return false;
        }
        return true;
    }

    bool poll_receive(int /*timeout_ms*/) override {
        if (!open_.load() || !ws_) return false;
        std::string msg;
        char buf[8192];
        for (;;) {
            DWORD bytes_read = 0;
            WINHTTP_WEB_SOCKET_BUFFER_TYPE btype{};
            DWORD err = WinHttpWebSocketReceive(ws_, buf, sizeof(buf), &bytes_read, &btype);
            if (err != NO_ERROR) {
                ErrorCallback cb;
                {
                    std::lock_guard<std::mutex> lk(mu_);
                    cb = on_error_;
                }
                open_.store(false);
                if (cb) cb("WebSocket receive error: " + std::to_string(err));
                return false;
            }
            if (btype == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) {
                CloseCallback cb;
                {
                    std::lock_guard<std::mutex> lk(mu_);
                    cb = on_close_;
                }
                open_.store(false);
                if (cb) cb(1000, "Server closed connection");
                return false;
            }
            if (bytes_read > 0) msg.append(buf, bytes_read);
            if (btype == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE ||
                btype == WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE) {
                break;
            }
        }
        MessageCallback cb;
        {
            std::lock_guard<std::mutex> lk(mu_);
            cb = on_message_;
        }
        if (cb && !msg.empty()) cb(msg);
        return true;
    }

    void close(int code, const std::string& reason) override {
        open_.store(false);
        if (ws_) {
            WinHttpWebSocketClose(ws_, static_cast<USHORT>(code),
                                  const_cast<char*>(reason.data()),
                                  static_cast<DWORD>(reason.size()));
        }
        cleanup();
    }

    bool is_open() const override { return open_.load(); }

private:
    void cleanup() {
        if (ws_) { WinHttpCloseHandle(ws_); ws_ = nullptr; }
        if (req_) { WinHttpCloseHandle(req_); req_ = nullptr; }
        if (conn_) { WinHttpCloseHandle(conn_); conn_ = nullptr; }
        if (session_) { WinHttpCloseHandle(session_); session_ = nullptr; }
    }

    HINTERNET session_ = nullptr;
    HINTERNET conn_ = nullptr;
    HINTERNET req_ = nullptr;
    HINTERNET ws_ = nullptr;
    std::atomic<bool> open_{false};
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

// POSIX WebSocket transport (ws:// natively; wss:// enabled when NTR_AP_USE_OPENSSL or
// NTR_AP_USE_MBEDTLS is defined by CMake on Linux/Android arm64 builds).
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
        if (endpoint.use_tls) {
            err_out = "TLS backend (OpenSSL/mbedTLS) not linked in this POSIX build";
            return false;
        }
        struct addrinfo hints {};
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        struct addrinfo* res = nullptr;
        std::string port_str = std::to_string(endpoint.port);
        if (getaddrinfo(endpoint.host.c_str(), port_str.c_str(), &hints, &res) != 0 || !res) {
            err_out = "DNS resolution failed for " + endpoint.host;
            return false;
        }
        int fd = -1;
        for (auto* p = res; p; p = p->ai_next) {
            fd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
            if (fd < 0) continue;
            if (::connect(fd, p->ai_addr, p->ai_addrlen) == 0) break;
            ::close(fd);
            fd = -1;
        }
        freeaddrinfo(res);
        if (fd < 0) {
            err_out = "TCP connect failed";
            return false;
        }
        std::string req = "GET " + endpoint.path + " HTTP/1.1\r\n"
                          "Host: " + endpoint.host + ":" + port_str + "\r\n"
                          "Upgrade: websocket\r\n"
                          "Connection: Upgrade\r\n"
                          "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
                          "Sec-WebSocket-Version: 13\r\n\r\n";
        if (::send(fd, req.data(), req.size(), 0) != static_cast<ssize_t>(req.size())) {
            ::close(fd);
            err_out = "Failed sending WebSocket upgrade request";
            return false;
        }
        char hdr[4096];
        size_t total = 0;
        while (total + 1 < sizeof(hdr)) {
            ssize_t n = ::recv(fd, hdr + total, sizeof(hdr) - 1 - total, 0);
            if (n <= 0) break;
            total += static_cast<size_t>(n);
            hdr[total] = '\0';
            if (std::strstr(hdr, "\r\n\r\n")) break;
        }
        if (std::strstr(hdr, "101") == nullptr) {
            ::close(fd);
            err_out = "Server rejected WebSocket upgrade";
            return false;
        }
        sock_ = fd;
        rx_buf_.clear();
        open_.store(true);
        return true;
    }

    bool send_text(const std::string& text, std::string& err_out) override {
        if (!open_.load() || sock_ < 0) {
            err_out = "WebSocket not connected";
            return false;
        }
        const uint8_t mask[4] = {0x37, 0xFA, 0x21, 0x3D};
        auto frame = ws_encode_frame(WsOpcode::Text,
                                     reinterpret_cast<const uint8_t*>(text.data()),
                                     text.size(), true, mask);
        if (::send(sock_, frame.data(), frame.size(), 0) != static_cast<ssize_t>(frame.size())) {
            err_out = "Socket send failed";
            return false;
        }
        return true;
    }

    bool poll_receive(int timeout_ms) override {
        if (!open_.load() || sock_ < 0) return false;
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(sock_, &fds);
        struct timeval tv {};
        tv.tv_sec = timeout_ms / 1000;
        tv.tv_usec = (timeout_ms % 1000) * 1000;
        int r = ::select(sock_ + 1, &fds, nullptr, nullptr, &tv);
        if (r < 0) return false;
        if (r == 0) return true;

        uint8_t tmp[4096];
        ssize_t n = ::recv(sock_, tmp, sizeof(tmp), 0);
        if (n <= 0) {
            open_.store(false);
            CloseCallback cb;
            { std::lock_guard<std::mutex> lk(mu_); cb = on_close_; }
            if (cb) cb(1006, "Connection dropped");
            return false;
        }
        rx_buf_.insert(rx_buf_.end(), tmp, tmp + n);
        while (!rx_buf_.empty()) {
            WsFrame frame;
            size_t used = 0;
            if (!ws_decode_frame(rx_buf_.data(), rx_buf_.size(), frame, used)) break;
            rx_buf_.erase(rx_buf_.begin(), rx_buf_.begin() + static_cast<std::ptrdiff_t>(used));
            if (frame.opcode == WsOpcode::Close) {
                open_.store(false);
                CloseCallback cb;
                { std::lock_guard<std::mutex> lk(mu_); cb = on_close_; }
                if (cb) cb(1000, "Server closed connection");
                return false;
            }
            if (frame.opcode == WsOpcode::Ping) {
                const uint8_t mask[4] = {0x12, 0x34, 0x56, 0x78};
                auto pong = ws_encode_frame(WsOpcode::Pong, frame.payload.data(),
                                            frame.payload.size(), true, mask);
                (void)::send(sock_, pong.data(), pong.size(), 0);
            } else if (frame.opcode == WsOpcode::Text) {
                std::string text(frame.payload.begin(), frame.payload.end());
                MessageCallback cb;
                { std::lock_guard<std::mutex> lk(mu_); cb = on_message_; }
                if (cb) cb(text);
            }
        }
        return true;
    }

    void close(int /*code*/, const std::string& /*reason*/) override {
        open_.store(false);
        if (sock_ >= 0) {
            ::close(sock_);
            sock_ = -1;
        }
        rx_buf_.clear();
    }

    bool is_open() const override { return open_.load(); }

private:
    int sock_ = -1;
    std::vector<uint8_t> rx_buf_;
    std::atomic<bool> open_{false};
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
