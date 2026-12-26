#include "udp_transport.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
using SocketLen = int;
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using SocketLen = socklen_t;
#endif

namespace ntr::netplay {

namespace {

#if defined(_WIN32)
bool ensure_winsock() {
    static bool initialized = false;
    if (initialized) return true;
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;
    initialized = true;
    return true;
}

void close_native_socket(intptr_t s) {
    closesocket(static_cast<SOCKET>(s));
}

bool set_nonblocking(intptr_t s) {
    u_long mode = 1;
    return ioctlsocket(static_cast<SOCKET>(s), FIONBIO, &mode) == 0;
}

bool is_would_block() {
    const int err = WSAGetLastError();
    return err == WSAEWOULDBLOCK || err == WSAECONNRESET;
}
#else
bool ensure_winsock() { return true; }

void close_native_socket(intptr_t s) {
    close(static_cast<int>(s));
}

bool set_nonblocking(intptr_t s) {
    const int fd = static_cast<int>(s);
    const int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return false;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

bool is_would_block() {
    return errno == EAGAIN || errno == EWOULDBLOCK;
}
#endif

bool endpoint_to_sockaddr(const Endpoint& ep, sockaddr_in& addr) {
    std::memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(ep.port);
    return inet_pton(AF_INET, ep.ip.c_str(), &addr.sin_addr) == 1;
}

Endpoint sockaddr_to_endpoint(const sockaddr_in& addr) {
    char ip_buf[INET_ADDRSTRLEN] = {};
    inet_ntop(AF_INET, &addr.sin_addr, ip_buf, sizeof(ip_buf));
    Endpoint ep;
    ep.ip = ip_buf;
    ep.port = ntohs(addr.sin_port);
    return ep;
}

constexpr uint64_t kRetransmitIntervalMs = 120;
constexpr uint32_t kMaxRetries = 12;
constexpr uint64_t kPingIntervalMs = 1000;
constexpr uint64_t kRelayHeartbeatMs = 3000;
constexpr uint8_t kFlagNeedsAck = 0x01;

}  // namespace

UdpTransport::UdpTransport() = default;

UdpTransport::~UdpTransport() { close(); }

bool UdpTransport::bind_socket(const std::string& local_ip, uint16_t port, std::string& error) {
    close();
    if (!ensure_winsock()) {
        error = "failed to initialize UDP socket stack";
        return false;
    }

#if defined(_WIN32)
    SOCKET fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd == INVALID_SOCKET) {
        error = "socket() failed";
        return false;
    }
    sock_ = static_cast<intptr_t>(fd);
#else
    int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd < 0) {
        error = "socket() failed";
        return false;
    }
    sock_ = static_cast<intptr_t>(fd);
#endif

    if (!set_nonblocking(sock_)) {
        error = "failed to set non-blocking mode";
        close();
        return false;
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (local_ip.empty() || local_ip == "0.0.0.0") {
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
    } else if (inet_pton(AF_INET, local_ip.c_str(), &addr.sin_addr) != 1) {
        error = "invalid local IP address: " + local_ip;
        close();
        return false;
    }

    if (bind(static_cast<int>(sock_), reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0) {
        error = "bind() failed on port " + std::to_string(port);
        close();
        return false;
    }

    sockaddr_in bound{};
    SocketLen len = sizeof(bound);
    if (getsockname(static_cast<int>(sock_), reinterpret_cast<sockaddr*>(&bound), &len) == 0) {
        local_port_ = ntohs(bound.sin_port);
    } else {
        local_port_ = port;
    }

    sock_valid_ = true;
    return true;
}

void UdpTransport::close() {
    if (sock_valid_) {
        close_native_socket(sock_);
        sock_valid_ = false;
        sock_ = -1;
    }
    local_port_ = 0;
    state_ = ConnectionState::Disconnected;
    pending_acks_.clear();
    reorder_buffer_.clear();
}

bool UdpTransport::host_direct(uint16_t port, std::string& error) {
    using_relay_ = false;
    if (!bind_socket("0.0.0.0", port, error)) return false;
    state_ = ConnectionState::Hosting;
    return true;
}

bool UdpTransport::connect_direct(const std::string& host_ip, uint16_t port, std::string& error) {
    using_relay_ = false;
    remote_ep_ = {host_ip, port};
    if (!bind_socket("0.0.0.0", 0, error)) return false;
    state_ = ConnectionState::Connecting;
    return true;
}

bool UdpTransport::host_via_relay(const std::string& relay_ip, uint16_t relay_port, uint64_t now_ms,
                                  std::string& error) {
    using_relay_ = true;
    relay_ep_ = {relay_ip, relay_port};
    remote_ep_ = relay_ep_;
    if (!bind_socket("0.0.0.0", 0, error)) return false;
    state_ = ConnectionState::Connecting;
    return send(PacketType::RelayCreateRoom, Channel::ReliableOrdered, nullptr, 0, now_ms, &relay_ep_);
}

bool UdpTransport::join_via_relay(const std::string& relay_ip, uint16_t relay_port, const std::string& room_code,
                                  uint64_t now_ms, std::string& error) {
    const std::string norm = normalize_room_code(room_code);
    if (!is_valid_room_code(norm)) {
        error = "room code must be 6 alphanumeric characters";
        return false;
    }
    using_relay_ = true;
    relay_ep_ = {relay_ip, relay_port};
    remote_ep_ = relay_ep_;
    room_code_ = norm;
    if (!bind_socket("0.0.0.0", 0, error)) return false;
    state_ = ConnectionState::Connecting;
    return send(PacketType::RelayJoinRoom, Channel::ReliableOrdered,
                reinterpret_cast<const uint8_t*>(room_code_.data()), room_code_.size(), now_ms, &relay_ep_);
}

bool UdpTransport::send_raw(const Endpoint& to, const uint8_t* data, size_t len) {
    if (!sock_valid_ || !to.valid() || !data || len == 0 || len > kMaxPacketSize) return false;
    sockaddr_in addr{};
    if (!endpoint_to_sockaddr(to, addr)) return false;
    const auto sent = sendto(static_cast<int>(sock_), reinterpret_cast<const char*>(data),
#if defined(_WIN32)
                             static_cast<int>(len),
#else
                             len,
#endif
                             0, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));
    if (sent < 0) return false;
    stats_.bytes_sent += static_cast<uint64_t>(sent);
    stats_.packets_sent++;
    return true;
}

bool UdpTransport::recv_raw(std::vector<uint8_t>& out, Endpoint& from) {
    if (!sock_valid_) return false;
    out.resize(kMaxPacketSize);
    sockaddr_in addr{};
    SocketLen len = sizeof(addr);
    const auto n = recvfrom(static_cast<int>(sock_), reinterpret_cast<char*>(out.data()),
#if defined(_WIN32)
                            static_cast<int>(out.size()),
#else
                            out.size(),
#endif
                            0, reinterpret_cast<sockaddr*>(&addr), &len);
    if (n <= 0) {
        if (n < 0 && is_would_block()) {
            out.clear();
            return false;
        }
        out.clear();
        return false;
    }
    out.resize(static_cast<size_t>(n));
    from = sockaddr_to_endpoint(addr);
    stats_.bytes_received += static_cast<uint64_t>(n);
    stats_.packets_received++;
    return true;
}

bool UdpTransport::send(PacketType type, Channel channel, const uint8_t* payload, size_t len, uint64_t now_ms,
                        const Endpoint* target_override) {
    const Endpoint& target = target_override ? *target_override : (using_relay_ ? relay_ep_ : remote_ep_);
    if (!target.valid()) return false;

    const bool reliable = (channel == Channel::ReliableOrdered) && (type != PacketType::Ack) &&
                          (type != PacketType::Ping) && (type != PacketType::Pong) &&
                          (type != PacketType::RelayHeartbeat);

    // Wrap payload inside RelayForward envelope when routing gameplay/lobby packets through relay.
    const bool wrap_relay = using_relay_ && !room_code_.empty() &&
                            type != PacketType::RelayCreateRoom && type != PacketType::RelayJoinRoom &&
                            type != PacketType::RelayHeartbeat && type != PacketType::RelayForward;

    std::vector<uint8_t> inner_bytes;
    const uint8_t* final_payload = payload;
    size_t final_len = len;
    PacketType final_type = type;

    PacketHeader hdr;
    hdr.type = type;
    hdr.channel = channel;
    hdr.sender_id = local_player_id_;
    hdr.flags = reliable ? kFlagNeedsAck : 0;
    hdr.seq = (channel == Channel::ReliableOrdered) ? next_reliable_seq_++ : next_unreliable_seq_++;
    hdr.payload_len = static_cast<uint16_t>(len);

    if (wrap_relay) {
        inner_bytes.reserve(PacketHeader::kEncodedSize + len);
        hdr.encode(inner_bytes);
        if (payload && len > 0) inner_bytes.insert(inner_bytes.end(), payload, payload + len);

        std::vector<uint8_t> relay_payload;
        relay_payload.reserve(kRoomCodeLength + inner_bytes.size());
        relay_payload.insert(relay_payload.end(), room_code_.begin(), room_code_.end());
        relay_payload.insert(relay_payload.end(), inner_bytes.begin(), inner_bytes.end());

        PacketHeader outer;
        outer.type = PacketType::RelayForward;
        outer.channel = Channel::UnreliableSequenced;
        outer.sender_id = local_player_id_;
        outer.seq = next_unreliable_seq_++;
        outer.payload_len = static_cast<uint16_t>(relay_payload.size());

        std::vector<uint8_t> wire;
        wire.reserve(PacketHeader::kEncodedSize + relay_payload.size());
        outer.encode(wire);
        wire.insert(wire.end(), relay_payload.begin(), relay_payload.end());

        if (reliable) {
            pending_acks_[hdr.seq] = PendingReliable{hdr.seq, wire, target, now_ms, 0};
        }
        return send_raw(target, wire.data(), wire.size());
    }

    std::vector<uint8_t> wire;
    wire.reserve(PacketHeader::kEncodedSize + final_len);
    hdr.type = final_type;
    hdr.encode(wire);
    if (final_payload && final_len > 0) {
        wire.insert(wire.end(), final_payload, final_payload + final_len);
    }

    if (reliable) {
        pending_acks_[hdr.seq] = PendingReliable{hdr.seq, wire, target, now_ms, 0};
    }
    return send_raw(target, wire.data(), wire.size());
}

void UdpTransport::send_ack(const Endpoint& to, uint32_t seq, uint64_t now_ms) {
    std::vector<uint8_t> payload;
    ByteWriter w(payload);
    w.write_u32(seq);
    send(PacketType::Ack, Channel::ReliableOrdered, payload.data(), payload.size(), now_ms, &to);
}

void UdpTransport::update_rtt(uint32_t sample_ms) {
    if (smoothed_rtt_ms_ == 0) {
        smoothed_rtt_ms_ = sample_ms;
        rtt_dev_ms_ = sample_ms / 2;
    } else {
        const int diff = static_cast<int>(sample_ms) - static_cast<int>(smoothed_rtt_ms_);
        rtt_dev_ms_ = static_cast<uint32_t>((3 * static_cast<int>(rtt_dev_ms_) + std::abs(diff)) / 4);
        smoothed_rtt_ms_ = static_cast<uint32_t>((7 * static_cast<int>(smoothed_rtt_ms_) + static_cast<int>(sample_ms)) / 8);
    }
    stats_.ping_ms = smoothed_rtt_ms_;
    stats_.jitter_ms = rtt_dev_ms_;
}

void UdpTransport::dispatch_datagram(const std::vector<uint8_t>& raw, const Endpoint& from, uint64_t now_ms) {
    PacketHeader hdr;
    if (!PacketHeader::decode(raw.data(), raw.size(), hdr)) return;
    last_recv_ms_ = now_ms;

    const uint8_t* payload_ptr = raw.data() + PacketHeader::kEncodedSize;
    const size_t payload_len = hdr.payload_len;

    if (hdr.type == PacketType::RelayForward && payload_len > kRoomCodeLength) {
        std::vector<uint8_t> inner(payload_ptr + kRoomCodeLength, payload_ptr + payload_len);
        dispatch_datagram(inner, from, now_ms);
        return;
    }

    if (hdr.type == PacketType::RelayRoomCreated && payload_len == kRoomCodeLength) {
        room_code_.assign(reinterpret_cast<const char*>(payload_ptr), kRoomCodeLength);
        state_ = ConnectionState::Hosting;
    } else if (hdr.type == PacketType::RelayJoined && payload_len >= kRoomCodeLength) {
        room_code_.assign(reinterpret_cast<const char*>(payload_ptr), kRoomCodeLength);
        state_ = ConnectionState::Connected;
    }

    if (hdr.type == PacketType::Ack) {
        ByteReader r(payload_ptr, payload_len);
        uint32_t ack_seq = 0;
        if (r.read_u32(ack_seq)) {
            pending_acks_.erase(ack_seq);
        }
        return;
    }

    if (hdr.type == PacketType::Ping) {
        send(PacketType::Pong, Channel::UnreliableSequenced, payload_ptr, payload_len, now_ms, &from);
        return;
    }

    if (hdr.type == PacketType::Pong) {
        ByteReader r(payload_ptr, payload_len);
        uint64_t sent_ms = 0;
        if (r.read_u64(sent_ms) && now_ms >= sent_ms) {
            update_rtt(static_cast<uint32_t>(now_ms - sent_ms));
        }
        return;
    }

    if (hdr.flags & kFlagNeedsAck) {
        send_ack(from, hdr.seq, now_ms);
    }

    if (hdr.channel == Channel::UnreliableSequenced) {
        if (hdr.seq != 0 && hdr.seq < last_unreliable_recv_seq_) {
            return;  // Drop stale out-of-order datagram
        }
        last_unreliable_recv_seq_ = hdr.seq;
    }

    ReceivedPacket pkt;
    pkt.header = hdr;
    pkt.from = from;
    pkt.payload.assign(payload_ptr, payload_ptr + payload_len);
    if (on_packet_) on_packet_(pkt);
}

void UdpTransport::disconnect(uint64_t now_ms) {
    if (sock_valid_ && (remote_ep_.valid() || relay_ep_.valid())) {
        send(PacketType::Disconnect, Channel::UnreliableSequenced, nullptr, 0, now_ms);
    }
    close();
}

bool UdpTransport::attempt_reconnect(uint64_t now_ms) {
    if (!sock_valid_) return false;
    state_ = ConnectionState::Reconnecting;
    if (using_relay_ && relay_ep_.valid() && !room_code_.empty()) {
        return send(PacketType::RelayJoinRoom, Channel::ReliableOrdered,
                    reinterpret_cast<const uint8_t*>(room_code_.data()), room_code_.size(), now_ms, &relay_ep_);
    }
    if (remote_ep_.valid()) {
        std::vector<uint8_t> payload;
        ByteWriter w(payload);
        w.write_u64(now_ms);
        return send(PacketType::Ping, Channel::UnreliableSequenced, payload.data(), payload.size(), now_ms,
                    &remote_ep_);
    }
    return false;
}

size_t UdpTransport::poll(uint64_t now_ms) {
    if (!sock_valid_) return 0;

    size_t dispatched = 0;
    std::vector<uint8_t> buf;
    Endpoint from;
    while (recv_raw(buf, from)) {
        dispatch_datagram(buf, from, now_ms);
        dispatched++;
    }

    // Retransmit unacknowledged reliable packets.
    for (auto it = pending_acks_.begin(); it != pending_acks_.end();) {
        if (now_ms - it->second.last_sent_ms >= kRetransmitIntervalMs) {
            if (it->second.retries >= kMaxRetries) {
                it = pending_acks_.erase(it);
                continue;
            }
            send_raw(it->second.target, it->second.wire_bytes.data(), it->second.wire_bytes.size());
            it->second.last_sent_ms = now_ms;
            it->second.retries++;
            stats_.retransmits++;
        }
        ++it;
    }

    // Periodic ping for RTT/jitter readout.
    if (state_ == ConnectionState::Connected && remote_ep_.valid() &&
        now_ms - last_ping_sent_ms_ >= kPingIntervalMs) {
        last_ping_sent_ms_ = now_ms;
        std::vector<uint8_t> payload;
        ByteWriter w(payload);
        w.write_u64(now_ms);
        send(PacketType::Ping, Channel::UnreliableSequenced, payload.data(), payload.size(), now_ms);
    }

    // Relay keep-alive heartbeat.
    if (using_relay_ && !room_code_.empty() && now_ms - last_heartbeat_ms_ >= kRelayHeartbeatMs) {
        last_heartbeat_ms_ = now_ms;
        send(PacketType::RelayHeartbeat, Channel::UnreliableSequenced,
             reinterpret_cast<const uint8_t*>(room_code_.data()), room_code_.size(), now_ms, &relay_ep_);
    }

    return dispatched;
}

}  // namespace ntr::netplay
