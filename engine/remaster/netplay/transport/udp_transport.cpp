#include "udp_transport.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#if defined(_MSC_VER)
#pragma comment(lib, "ws2_32.lib")
#endif
using NativeSocket = SOCKET;
using SocketLen = int;
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using NativeSocket = int;
using SocketLen = socklen_t;
#endif

namespace ntr::netplay {

namespace {

inline NativeSocket to_native_socket(uint64_t s) { return static_cast<NativeSocket>(s); }

#if defined(_WIN32)
bool ensure_winsock() {
    static bool initialized = false;
    if (initialized) return true;
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;
    initialized = true;
    return true;
}

void close_native_socket(uint64_t s) { closesocket(to_native_socket(s)); }

bool set_nonblocking(uint64_t s) {
    u_long mode = 1;
    return ioctlsocket(to_native_socket(s), FIONBIO, &mode) == 0;
}

bool is_would_block() {
    const int err = WSAGetLastError();
    return err == WSAEWOULDBLOCK || err == WSAECONNRESET;
}
#else
bool ensure_winsock() { return true; }

void close_native_socket(uint64_t s) { close(to_native_socket(s)); }

bool set_nonblocking(uint64_t s) {
    const int fd = to_native_socket(s);
    const int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return false;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

bool is_would_block() { return errno == EAGAIN || errno == EWOULDBLOCK; }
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

std::string peer_key(const Endpoint& ep, uint32_t nonce) {
    return ep.to_string() + "#" + std::to_string(nonce);
}

constexpr uint64_t kRelayHeartbeatMs = 3000;
constexpr uint8_t kFlagNeedsAck = 0x01;
constexpr size_t kMaxReorderDepth = 128;
constexpr size_t kMaxInFlightAssemblies = 8;

}  // namespace

UdpTransport::UdpTransport() : local_nonce_(secure_random_u32_nonzero()) {}

UdpTransport::~UdpTransport() { close(); }

bool UdpTransport::resolve_ipv4(const std::string& host, std::string& out_ip, std::string& error) {
    if (host.empty()) {
        error = "empty host address";
        return false;
    }
    if (!ensure_winsock()) {
        error = "failed to initialize socket stack";
        return false;
    }
    in_addr direct{};
    if (inet_pton(AF_INET, host.c_str(), &direct) == 1) {
        out_ip = host;
        return true;
    }

    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    addrinfo* res = nullptr;
    const int rc = getaddrinfo(host.c_str(), nullptr, &hints, &res);
    if (rc != 0 || !res) {
        error = "could not resolve host: " + host;
        return false;
    }
    char buf[INET_ADDRSTRLEN] = {};
    const auto* sin = reinterpret_cast<const sockaddr_in*>(res->ai_addr);
    const bool ok = inet_ntop(AF_INET, &sin->sin_addr, buf, sizeof(buf)) != nullptr;
    freeaddrinfo(res);
    if (!ok) {
        error = "failed to format resolved address for: " + host;
        return false;
    }
    out_ip = buf;
    return true;
}

bool UdpTransport::bind_socket(const std::string& local_ip, uint16_t port, std::string& error) {
    close();
    if (!ensure_winsock()) {
        error = "failed to initialize UDP socket stack";
        return false;
    }
    local_nonce_ = secure_random_u32_nonzero();

#if defined(_WIN32)
    SOCKET fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd == INVALID_SOCKET) {
        error = "socket() failed";
        return false;
    }
    sock_ = static_cast<uint64_t>(fd);
#else
    int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd < 0) {
        error = "socket() failed";
        return false;
    }
    sock_ = static_cast<uint64_t>(fd);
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

    if (bind(to_native_socket(sock_), reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0) {
        error = "bind() failed on port " + std::to_string(port);
        close();
        return false;
    }

    sockaddr_in bound{};
    SocketLen len = sizeof(bound);
    if (getsockname(to_native_socket(sock_), reinterpret_cast<sockaddr*>(&bound), &len) == 0) {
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
        sock_ = 0;
    }
    local_port_ = 0;
    state_ = ConnectionState::Disconnected;
    pending_acks_.clear();
    peer_seqs_.clear();
    peer_tx_seqs_.clear();
    relay_cookie_ = 0;
}

void UdpTransport::forget_peer(const Endpoint& ep, uint32_t peer_nonce) {
    const std::string key = peer_key(ep, peer_nonce);
    peer_seqs_.erase(key);
    peer_tx_seqs_.erase(key);
    const std::string ep_str = ep.to_string();
    for (auto it = pending_acks_.begin(); it != pending_acks_.end();) {
        if (std::get<0>(it->first) == ep_str && std::get<1>(it->first) == peer_nonce) {
            it = pending_acks_.erase(it);
        } else {
            ++it;
        }
    }
}

void UdpTransport::promote_peer_tx_nonce(const Endpoint& ep, uint32_t new_target_nonce) {
    if (new_target_nonce == 0) return;
    const std::string old_key = peer_key(ep, 0);
    auto it = peer_tx_seqs_.find(old_key);
    if (it == peer_tx_seqs_.end()) return;
    const std::string new_key = peer_key(ep, new_target_nonce);
    auto& dst = peer_tx_seqs_[new_key];
    dst.next_reliable_seq = std::max(dst.next_reliable_seq, it->second.next_reliable_seq);
    dst.next_unreliable_seq = std::max(dst.next_unreliable_seq, it->second.next_unreliable_seq);
    peer_tx_seqs_.erase(it);
}

bool UdpTransport::host_direct(uint16_t port, std::string& error) {
    using_relay_ = false;
    relay_hosting_ = false;
    remote_ep_ = {};
    room_code_.clear();
    last_relay_error_.clear();
    if (!bind_socket("0.0.0.0", port, error)) return false;
    state_ = ConnectionState::Hosting;
    return true;
}

bool UdpTransport::connect_direct(const std::string& host_or_ip, uint16_t port, std::string& error) {
    if (port == 0) {
        error = "invalid port 0";
        return false;
    }
    std::string resolved_ip;
    if (!resolve_ipv4(host_or_ip, resolved_ip, error)) return false;
    using_relay_ = false;
    relay_hosting_ = false;
    remote_ep_ = {resolved_ip, port};
    room_code_.clear();
    last_relay_error_.clear();
    if (!bind_socket("0.0.0.0", 0, error)) return false;
    state_ = ConnectionState::Connecting;
    return true;
}

void UdpTransport::send_relay_create(uint64_t now_ms, uint64_t cookie) {
    clear_pending_by_type(PacketType::RelayCreateRoom);
    std::vector<uint8_t> payload;
    ByteWriter w(payload);
    w.write_u64(create_request_id_);
    w.write_u64(cookie);
    send_single(PacketType::RelayCreateRoom, Channel::ReliableOrdered, payload.data(), payload.size(), now_ms,
                relay_ep_, 0, 0);
}

void UdpTransport::send_relay_join(uint64_t now_ms, uint64_t cookie) {
    clear_pending_by_type(PacketType::RelayJoinRoom);
    std::vector<uint8_t> payload;
    ByteWriter w(payload);
    w.write_bytes(reinterpret_cast<const uint8_t*>(room_code_.data()), kRoomCodeLength);
    w.write_u64(cookie);
    send_single(PacketType::RelayJoinRoom, Channel::ReliableOrdered, payload.data(), payload.size(), now_ms, relay_ep_,
                0, 0);
}

bool UdpTransport::host_via_relay(const std::string& relay_host, uint16_t relay_port, uint64_t now_ms,
                                  std::string& error) {
    if (relay_port == 0) {
        error = "invalid relay port 0";
        return false;
    }
    std::string resolved_ip;
    if (!resolve_ipv4(relay_host, resolved_ip, error)) return false;
    using_relay_ = true;
    relay_hosting_ = true;
    relay_ep_ = {resolved_ip, relay_port};
    remote_ep_ = relay_ep_;
    room_code_.clear();
    last_relay_error_.clear();
    create_request_id_ = secure_random_u64();
    if (create_request_id_ == 0) create_request_id_ = 1;
    relay_cookie_ = 0;
    if (!bind_socket("0.0.0.0", 0, error)) return false;
    state_ = ConnectionState::Connecting;
    send_relay_create(now_ms, 0);
    return true;
}

bool UdpTransport::join_via_relay(const std::string& relay_host, uint16_t relay_port, const std::string& room_code,
                                  uint64_t now_ms, std::string& error) {
    if (relay_port == 0) {
        error = "invalid relay port 0";
        return false;
    }
    const std::string norm = normalize_room_code(room_code);
    if (!is_valid_room_code(norm)) {
        error = "room code must be 6 alphanumeric characters";
        return false;
    }
    std::string resolved_ip;
    if (!resolve_ipv4(relay_host, resolved_ip, error)) return false;
    using_relay_ = true;
    relay_hosting_ = false;
    relay_ep_ = {resolved_ip, relay_port};
    remote_ep_ = relay_ep_;
    room_code_ = norm;
    last_relay_error_.clear();
    relay_cookie_ = 0;
    if (!bind_socket("0.0.0.0", 0, error)) return false;
    state_ = ConnectionState::Connecting;
    send_relay_join(now_ms, 0);
    return true;
}

bool UdpTransport::send_raw(const Endpoint& to, const uint8_t* data, size_t len) {
    if (!sock_valid_ || !to.valid() || !data || len == 0 || len > kMaxPacketSize) return false;
    if (drop_next_tx_packets_ > 0) {
        drop_next_tx_packets_--;
        return true;  // Simulated loss on wire
    }
    sockaddr_in addr{};
    if (!endpoint_to_sockaddr(to, addr)) return false;
    const auto sent = sendto(to_native_socket(sock_), reinterpret_cast<const char*>(data),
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
    const auto n = recvfrom(to_native_socket(sock_), reinterpret_cast<char*>(out.data()),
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
                        const Endpoint* target_override, uint32_t target_nonce, uint64_t session_token) {
    const Endpoint& target = target_override ? *target_override : (using_relay_ ? relay_ep_ : remote_ep_);
    if (!target.valid()) return false;

    if (len > kMaxMessageSize) return false;

    if (channel == Channel::ReliableOrdered && len > kMaxFragmentPayload) {
        // Automatic fragmentation for large reliable messages (e.g., late-joiner state snapshots).
        const uint32_t msg_id = next_frag_msg_id_++;
        const uint16_t frag_count =
            static_cast<uint16_t>((len + kMaxFragmentPayload - 1) / kMaxFragmentPayload);
        for (uint16_t i = 0; i < frag_count; ++i) {
            const size_t offset = static_cast<size_t>(i) * kMaxFragmentPayload;
            const size_t chunk = std::min(kMaxFragmentPayload, len - offset);
            std::vector<uint8_t> frag;
            frag.reserve(9 + chunk);
            ByteWriter w(frag);
            w.write_u32(msg_id);
            w.write_u8(static_cast<uint8_t>(type));
            w.write_u16(i);
            w.write_u16(frag_count);
            w.write_bytes(payload + offset, chunk);
            if (!send_single(PacketType::Fragment, Channel::ReliableOrdered, frag.data(), frag.size(), now_ms, target,
                             target_nonce, session_token)) {
                return false;
            }
        }
        return true;
    }

    return send_single(type, channel, payload, len, now_ms, target, target_nonce, session_token);
}

bool UdpTransport::send_single(PacketType type, Channel channel, const uint8_t* payload, size_t len, uint64_t now_ms,
                               const Endpoint& target, uint32_t target_nonce, uint64_t session_token) {
    const bool is_relay_ctrl = (type == PacketType::RelayCreateRoom || type == PacketType::RelayJoinRoom ||
                                type == PacketType::RelayHeartbeat || type == PacketType::RelayForward);
    const bool reliable = (channel == Channel::ReliableOrdered) && (type != PacketType::Ack) &&
                          (type != PacketType::Ping) && (type != PacketType::Pong) &&
                          (type != PacketType::RelayHeartbeat);

    const bool wrap_relay = using_relay_ && !room_code_.empty() && !is_relay_ctrl;

    const std::string tx_key = peer_key(target, target_nonce);
    auto& tx_seq = peer_tx_seqs_[tx_key];

    PacketHeader hdr;
    hdr.type = type;
    hdr.channel = channel;
    hdr.sender_id = local_player_id_;
    hdr.flags = reliable ? kFlagNeedsAck : 0;
    hdr.payload_len = static_cast<uint16_t>(len);
    hdr.sender_nonce = local_nonce_;
    hdr.target_nonce = target_nonce;
    hdr.session_token = session_token;

    // Fault 1 fix: Ack and stateless relay control never consume reliable sequence numbers.
    if (type == PacketType::Ack || is_relay_ctrl) {
        hdr.seq = 0;
    } else if (channel == Channel::ReliableOrdered) {
        hdr.seq = tx_seq.next_reliable_seq++;
    } else {
        hdr.seq = tx_seq.next_unreliable_seq++;
    }

    std::vector<uint8_t> wire;
    if (wrap_relay) {
        std::vector<uint8_t> inner_bytes;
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
        outer.sender_nonce = local_nonce_;
        outer.target_nonce = 0;
        outer.seq = 0;
        outer.payload_len = static_cast<uint16_t>(relay_payload.size());

        wire.reserve(PacketHeader::kEncodedSize + relay_payload.size());
        outer.encode(wire);
        wire.insert(wire.end(), relay_payload.begin(), relay_payload.end());
    } else {
        wire.reserve(PacketHeader::kEncodedSize + len);
        hdr.encode(wire);
        if (payload && len > 0) {
            wire.insert(wire.end(), payload, payload + len);
        }
    }

    if (wire.size() > kMaxPacketSize) return false;

    if (reliable) {
        const PendingKey pkey{target.to_string(), target_nonce, hdr.seq};
        pending_acks_[pkey] = PendingReliable{hdr.seq, type, target_nonce, wire, target, now_ms, 0};
    }
    return send_raw(target, wire.data(), wire.size());
}

void UdpTransport::send_ack(const Endpoint& to, uint32_t target_nonce, uint32_t seq, uint64_t session_token) {
    // Fault 1 fix: Ack uses UnreliableSequenced and seq = 0, never advancing reliable sequence numbers.
    std::vector<uint8_t> payload;
    ByteWriter w(payload);
    w.write_u32(seq);
    send_single(PacketType::Ack, Channel::UnreliableSequenced, payload.data(), payload.size(), 0, to, target_nonce,
                session_token);
}

void UdpTransport::clear_pending_by_type(PacketType type) {
    for (auto it = pending_acks_.begin(); it != pending_acks_.end();) {
        if (it->second.type == type) {
            it = pending_acks_.erase(it);
        } else {
            ++it;
        }
    }
}

void UdpTransport::update_rtt(uint32_t sample_ms) {
    if (smoothed_rtt_ms_ == 0) {
        smoothed_rtt_ms_ = sample_ms;
        rtt_dev_ms_ = sample_ms / 2;
    } else {
        const int diff = static_cast<int>(sample_ms) - static_cast<int>(smoothed_rtt_ms_);
        rtt_dev_ms_ = static_cast<uint32_t>((3 * static_cast<int>(rtt_dev_ms_) + std::abs(diff)) / 4);
        smoothed_rtt_ms_ =
            static_cast<uint32_t>((7 * static_cast<int>(smoothed_rtt_ms_) + static_cast<int>(sample_ms)) / 8);
    }
    stats_.ping_ms = smoothed_rtt_ms_;
    stats_.jitter_ms = rtt_dev_ms_;
}

void UdpTransport::deliver_or_reassemble(const ReceivedPacket& pkt, PeerSeqState& seq_state) {
    if (pkt.header.type != PacketType::Fragment) {
        if (on_packet_) on_packet_(pkt);
        return;
    }

    ByteReader r(pkt.payload.data(), pkt.payload.size());
    uint32_t msg_id = 0;
    uint8_t orig_type_raw = 0;
    uint16_t frag_idx = 0;
    uint16_t frag_count = 0;
    if (!r.read_u32(msg_id) || !r.read_u8(orig_type_raw) || !r.read_u16(frag_idx) || !r.read_u16(frag_count)) {
        return;
    }
    if (frag_count == 0 || frag_idx >= frag_count) return;
    const size_t chunk_len = r.remaining();

    auto it = seq_state.assemblies.find(msg_id);
    if (it == seq_state.assemblies.end()) {
        if (seq_state.assemblies.size() >= kMaxInFlightAssemblies) {
            seq_state.assemblies.erase(seq_state.assemblies.begin());
        }
        FragmentAssembly fa;
        fa.orig_type = static_cast<PacketType>(orig_type_raw);
        fa.frag_count = frag_count;
        fa.parts.resize(frag_count);
        it = seq_state.assemblies.emplace(msg_id, std::move(fa)).first;
    }

    auto& fa = it->second;
    if (fa.frag_count != frag_count) return;
    if (fa.parts[frag_idx].empty()) {
        if (fa.total_bytes + chunk_len > kMaxMessageSize) {
            seq_state.assemblies.erase(it);
            return;
        }
        fa.parts[frag_idx].assign(r.cursor(), r.cursor() + chunk_len);
        fa.total_bytes += chunk_len;
        fa.received_count++;
    }

    if (fa.received_count == fa.frag_count) {
        ReceivedPacket assembled;
        assembled.header = pkt.header;
        assembled.header.type = fa.orig_type;
        assembled.from = pkt.from;
        assembled.payload.reserve(fa.total_bytes);
        for (const auto& part : fa.parts) {
            assembled.payload.insert(assembled.payload.end(), part.begin(), part.end());
        }
        seq_state.assemblies.erase(it);
        if (on_packet_) on_packet_(assembled);
    }
}

void UdpTransport::dispatch_datagram(const std::vector<uint8_t>& raw, const Endpoint& from, uint64_t now_ms) {
    PacketHeader hdr;
    if (!PacketHeader::decode(raw.data(), raw.size(), hdr)) return;

    const uint8_t* payload_ptr = raw.data() + PacketHeader::kEncodedSize;
    const size_t payload_len = hdr.payload_len;

    if (hdr.type == PacketType::RelayForward && payload_len > kRoomCodeLength) {
        std::vector<uint8_t> inner(payload_ptr + kRoomCodeLength, payload_ptr + payload_len);
        dispatch_datagram(inner, from, now_ms);
        return;
    }

    // Ignore packets explicitly addressed to another peer's nonce (critical behind relay).
    if (hdr.target_nonce != 0 && hdr.target_nonce != local_nonce_) {
        return;
    }

    // Ignore our own packets if echoed back.
    if (hdr.sender_nonce != 0 && hdr.sender_nonce == local_nonce_) {
        return;
    }

    if (hdr.type == PacketType::RelayChallenge && from == relay_ep_) {
        ByteReader r(payload_ptr, payload_len);
        uint64_t req_id = 0;
        uint64_t cookie = 0;
        if (r.read_u64(req_id) && r.read_u64(cookie) && cookie != 0) {
            relay_cookie_ = cookie;
            if (relay_hosting_ && state_ == ConnectionState::Connecting && req_id == create_request_id_) {
                send_relay_create(now_ms, cookie);
            } else if (!relay_hosting_ && state_ == ConnectionState::Connecting && !room_code_.empty()) {
                send_relay_join(now_ms, cookie);
            }
        }
        return;
    }

    if (hdr.type == PacketType::RelayRoomCreated && from == relay_ep_ && payload_len == kRoomCodeLength) {
        clear_pending_by_type(PacketType::RelayCreateRoom);
        room_code_.assign(reinterpret_cast<const char*>(payload_ptr), kRoomCodeLength);
        state_ = ConnectionState::Hosting;
    } else if (hdr.type == PacketType::RelayJoined && from == relay_ep_ && payload_len >= kRoomCodeLength) {
        clear_pending_by_type(PacketType::RelayJoinRoom);
        room_code_.assign(reinterpret_cast<const char*>(payload_ptr), kRoomCodeLength);
        state_ = ConnectionState::Connected;
    } else if (hdr.type == PacketType::RelayError && from == relay_ep_) {
        clear_pending_by_type(PacketType::RelayCreateRoom);
        clear_pending_by_type(PacketType::RelayJoinRoom);
        last_relay_error_.assign(reinterpret_cast<const char*>(payload_ptr), payload_len);
        state_ = ConnectionState::Disconnected;
    }

    if (hdr.type == PacketType::Ack) {
        ByteReader r(payload_ptr, payload_len);
        uint32_t ack_seq = 0;
        if (r.read_u32(ack_seq)) {
            const std::string ep_str = from.to_string();
            const PendingKey exact{ep_str, hdr.sender_nonce, ack_seq};
            if (pending_acks_.erase(exact) == 0) {
                // Fallback for initial Hello sent with target_nonce == 0 before knowing host_nonce.
                pending_acks_.erase(PendingKey{ep_str, 0u, ack_seq});
            }
        }
        return;
    }

    if (hdr.type == PacketType::Ping) {
        send_single(PacketType::Pong, Channel::UnreliableSequenced, payload_ptr, payload_len, now_ms, from,
                    hdr.sender_nonce, hdr.session_token);
        // Also deliver Ping to session so keepalive timestamps advance.
        ReceivedPacket pkt;
        pkt.header = hdr;
        pkt.from = from;
        pkt.payload.assign(payload_ptr, payload_ptr + payload_len);
        if (on_packet_) on_packet_(pkt);
        return;
    }

    if (hdr.type == PacketType::Pong) {
        ByteReader r(payload_ptr, payload_len);
        uint64_t sent_ms = 0;
        if (r.read_u64(sent_ms) && now_ms >= sent_ms) {
            update_rtt(static_cast<uint32_t>(now_ms - sent_ms));
        }
        ReceivedPacket pkt;
        pkt.header = hdr;
        pkt.from = from;
        pkt.payload.assign(payload_ptr, payload_ptr + payload_len);
        if (on_packet_) on_packet_(pkt);
        return;
    }

    if (hdr.flags & kFlagNeedsAck) {
        send_ack(from, hdr.sender_nonce, hdr.seq, hdr.session_token);
    }

    auto& seq_state = peer_seqs_[peer_key(from, hdr.sender_nonce)];

    if (hdr.channel == Channel::UnreliableSequenced) {
        if (hdr.seq != 0 && hdr.seq <= seq_state.last_unreliable_recv_seq) {
            stats_.duplicates_dropped++;
            return;
        }
        if (hdr.seq != 0) seq_state.last_unreliable_recv_seq = hdr.seq;
        ReceivedPacket pkt;
        pkt.header = hdr;
        pkt.from = from;
        pkt.payload.assign(payload_ptr, payload_ptr + payload_len);
        if (on_packet_) on_packet_(pkt);
        return;
    }

    // ReliableOrdered channel: deduplicate and deliver strictly in sequence order per peer nonce.
    ReceivedPacket pkt;
    pkt.header = hdr;
    pkt.from = from;
    pkt.payload.assign(payload_ptr, payload_ptr + payload_len);

    if (hdr.seq == 0) {
        if (on_packet_) on_packet_(pkt);
        return;
    }

    if (seq_state.last_reliable_recv_seq == 0) {
        if (hdr.seq == 1) {
            seq_state.last_reliable_recv_seq = 1;
            deliver_or_reassemble(pkt, seq_state);
        } else {
            // Out-of-order arrival before seq 1: buffer until seq 1 arrives.
            if (seq_state.reorder_buffer.size() < kMaxReorderDepth) {
                seq_state.reorder_buffer.emplace(hdr.seq, std::move(pkt));
            }
            return;
        }
    } else if (hdr.seq <= seq_state.last_reliable_recv_seq) {
        stats_.duplicates_dropped++;
        return;
    } else if (hdr.seq == seq_state.last_reliable_recv_seq + 1) {
        seq_state.last_reliable_recv_seq = hdr.seq;
        deliver_or_reassemble(pkt, seq_state);
    } else {
        if (seq_state.reorder_buffer.size() < kMaxReorderDepth) {
            seq_state.reorder_buffer.emplace(hdr.seq, std::move(pkt));
        }
        return;
    }

    // Drain any buffered consecutive packets now unblocked.
    while (true) {
        auto next_it = seq_state.reorder_buffer.find(seq_state.last_reliable_recv_seq + 1);
        if (next_it == seq_state.reorder_buffer.end()) break;
        ReceivedPacket ready = std::move(next_it->second);
        seq_state.reorder_buffer.erase(next_it);
        seq_state.last_reliable_recv_seq = ready.header.seq;
        deliver_or_reassemble(ready, seq_state);
    }
}

void UdpTransport::disconnect(uint64_t now_ms, uint32_t target_nonce, uint64_t session_token) {
    if (sock_valid_ && (remote_ep_.valid() || relay_ep_.valid())) {
        send(PacketType::Disconnect, Channel::UnreliableSequenced, nullptr, 0, now_ms, nullptr, target_nonce,
             session_token);
    }
    close();
}

size_t UdpTransport::poll(uint64_t now_ms) {
    if (!sock_valid_) return 0;

    // Smaller #2 fix: cap received packets processed per tick so a flood cannot hang the game loop.
    size_t dispatched = 0;
    std::vector<uint8_t> buf;
    Endpoint from;
    while (dispatched < kMaxPacketsPerPoll && recv_raw(buf, from)) {
        dispatch_datagram(buf, from, now_ms);
        dispatched++;
    }

    // Retransmit unacknowledged reliable packets; notify failure on retry exhaustion (Fault 7 fix).
    std::vector<std::pair<Endpoint, uint32_t>> failed_peers;
    for (auto it = pending_acks_.begin(); it != pending_acks_.end();) {
        if (now_ms >= it->second.last_sent_ms + retransmit_interval_ms_) {
            if (it->second.retries >= max_retries_) {
                failed_peers.emplace_back(it->second.target, it->second.target_nonce);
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

    for (const auto& [ep, nonce] : failed_peers) {
        if (on_peer_failed_) on_peer_failed_(ep, nonce);
    }

    // Relay keep-alive heartbeat.
    if (using_relay_ && !room_code_.empty() &&
        (state_ == ConnectionState::Hosting || state_ == ConnectionState::Connected) &&
        now_ms >= last_heartbeat_ms_ + kRelayHeartbeatMs) {
        last_heartbeat_ms_ = now_ms;
        send_single(PacketType::RelayHeartbeat, Channel::UnreliableSequenced,
                    reinterpret_cast<const uint8_t*>(room_code_.data()), room_code_.size(), now_ms, relay_ep_, 0, 0);
    }

    return dispatched;
}

}  // namespace ntr::netplay
