#include "relay_server.hpp"

#include <algorithm>

namespace ntr::netplay {

namespace {
constexpr uint64_t kCookieBucketMs = 15000;
constexpr size_t kMaxRateEntries = 4096;

uint64_t mix64(uint64_t x) {
    x ^= x >> 30;
    x *= 0xBF58476D1CE4E5B9ULL;
    x ^= x >> 27;
    x *= 0x94D049BB133111EBULL;
    x ^= x >> 31;
    return x;
}
}  // namespace

RelayServer::RelayServer() { fill_secure_random(cookie_secret_.data(), cookie_secret_.size()); }

bool RelayServer::start(const std::string& bind_ip, uint16_t port, std::string& error) {
    fill_secure_random(cookie_secret_.data(), cookie_secret_.size());
    return transport_.bind_socket(bind_ip, port, error);
}

void RelayServer::stop() {
    rooms_.clear();
    request_to_room_.clear();
    rate_windows_.clear();
    transport_.close();
}

uint64_t RelayServer::compute_cookie(const Endpoint& ep, uint64_t bucket) const {
    uint64_t h = 0x9E3779B97F4A7C15ULL;
    for (uint8_t b : cookie_secret_) {
        h = mix64(h ^ b);
    }
    for (unsigned char c : ep.ip) {
        h = mix64(h ^ c);
    }
    h = mix64(h ^ ep.port);
    h = mix64(h ^ bucket);
    return h == 0 ? 1ULL : h;
}

bool RelayServer::verify_cookie(const Endpoint& ep, uint64_t cookie, uint64_t now_ms) const {
    if (cookie == 0) return false;
    const uint64_t bucket = now_ms / kCookieBucketMs;
    if (cookie == compute_cookie(ep, bucket)) return true;
    if (bucket > 0 && cookie == compute_cookie(ep, bucket - 1)) return true;
    return false;
}

bool RelayServer::allow_request(const std::string& ip, uint64_t now_ms) {
    if (rate_windows_.size() > kMaxRateEntries) {
        rate_windows_.clear();
    }
    auto& w = rate_windows_[ip];
    if (w.window_start_ms == 0 || now_ms >= w.window_start_ms + 1000) {
        w.window_start_ms = now_ms;
        w.count = 1;
        return true;
    }
    if (w.count >= limits_.max_requests_per_sec) {
        rate_limited_count_++;
        return false;
    }
    w.count++;
    return true;
}

size_t RelayServer::rooms_for_ip(const std::string& ip) const {
    size_t count = 0;
    for (const auto& [code, room] : rooms_) {
        (void)code;
        if (room.owner_ip == ip) count++;
    }
    return count;
}

void RelayServer::send_control(const Endpoint& to, PacketType type, const uint8_t* payload, size_t len) {
    PacketHeader hdr;
    hdr.type = type;
    hdr.channel = Channel::ReliableOrdered;
    hdr.sender_id = 0;
    hdr.seq = 0;
    hdr.sender_nonce = 0;
    hdr.target_nonce = 0;
    hdr.session_token = 0;
    hdr.payload_len = static_cast<uint16_t>(len);

    std::vector<uint8_t> wire;
    wire.reserve(PacketHeader::kEncodedSize + len);
    hdr.encode(wire);
    if (payload && len > 0) wire.insert(wire.end(), payload, payload + len);
    transport_.send_raw(to, wire.data(), wire.size());
}

void RelayServer::handle_datagram(const std::vector<uint8_t>& raw, const Endpoint& from, uint64_t now_ms) {
    PacketHeader hdr;
    if (!PacketHeader::decode(raw.data(), raw.size(), hdr)) return;
    const uint8_t* payload = raw.data() + PacketHeader::kEncodedSize;
    const size_t len = hdr.payload_len;

    if (hdr.type == PacketType::RelayCreateRoom) {
        if (!allow_request(from.ip, now_ms)) return;

        uint64_t req_id = 0;
        uint64_t cookie = 0;
        ByteReader r(payload, len);
        if (!r.read_u64(req_id) || !r.read_u64(cookie)) {
            req_id = 0;
            cookie = 0;
        }

        // Fault 5 fix: stateless address-proof challenge before allocating any room.
        if (!verify_cookie(from, cookie, now_ms)) {
            std::vector<uint8_t> ch;
            ByteWriter w(ch);
            w.write_u64(req_id);
            w.write_u64(compute_cookie(from, now_ms / kCookieBucketMs));
            send_control(from, PacketType::RelayChallenge, ch.data(), ch.size());
            return;
        }

        // Fault 8 fix: idempotent create for (endpoint, request_id) so slow relays keep the same room code.
        const std::string req_key = from.to_string() + "#" + std::to_string(req_id);
        if (req_id != 0) {
            auto prev = request_to_room_.find(req_key);
            if (prev != request_to_room_.end()) {
                auto rit = rooms_.find(prev->second);
                if (rit != rooms_.end()) {
                    rit->second.last_activity_ms = now_ms;
                    send_control(from, PacketType::RelayRoomCreated,
                                 reinterpret_cast<const uint8_t*>(rit->second.code.data()), rit->second.code.size());
                    return;
                }
                request_to_room_.erase(prev);
            }
        }

        // Fault 6 fix: enforce per-IP and total room limits.
        if (rooms_.size() >= limits_.max_total_rooms || rooms_for_ip(from.ip) >= limits_.max_rooms_per_ip) {
            const std::string err = "room limit reached";
            send_control(from, PacketType::RelayError, reinterpret_cast<const uint8_t*>(err.data()), err.size());
            return;
        }

        std::string code;
        for (int tries = 0; tries < 16; ++tries) {
            code = generate_secure_room_code();
            if (rooms_.count(code) == 0) break;
        }
        if (rooms_.count(code) != 0) {
            const std::string err = "failed to allocate room code";
            send_control(from, PacketType::RelayError, reinterpret_cast<const uint8_t*>(err.data()), err.size());
            return;
        }

        Room room;
        room.code = code;
        room.owner_ip = from.ip;
        room.creator_request_key = (req_id != 0) ? req_key : std::string();
        room.members.push_back(from);
        room.last_activity_ms = now_ms;
        rooms_[code] = std::move(room);
        if (req_id != 0) {
            request_to_room_[req_key] = code;
        }

        send_control(from, PacketType::RelayRoomCreated, reinterpret_cast<const uint8_t*>(code.data()), code.size());
        return;
    }

    if (hdr.type == PacketType::RelayJoinRoom) {
        if (!allow_request(from.ip, now_ms)) return;
        if (len < kRoomCodeLength) {
            const std::string err = "invalid room code";
            send_control(from, PacketType::RelayError, reinterpret_cast<const uint8_t*>(err.data()), err.size());
            return;
        }
        const std::string code =
            normalize_room_code(std::string(reinterpret_cast<const char*>(payload), kRoomCodeLength));
        uint64_t cookie = 0;
        if (len >= kRoomCodeLength + sizeof(uint64_t)) {
            ByteReader r(payload + kRoomCodeLength, len - kRoomCodeLength);
            r.read_u64(cookie);
        }

        // Fault 5 fix: require address proof before adding to room.
        if (!verify_cookie(from, cookie, now_ms)) {
            std::vector<uint8_t> ch;
            ByteWriter w(ch);
            w.write_u64(0);
            w.write_u64(compute_cookie(from, now_ms / kCookieBucketMs));
            send_control(from, PacketType::RelayChallenge, ch.data(), ch.size());
            return;
        }

        auto it = rooms_.find(code);
        if (it == rooms_.end()) {
            const std::string err = "room not found";
            send_control(from, PacketType::RelayError, reinterpret_cast<const uint8_t*>(err.data()), err.size());
            return;
        }
        if (std::find(it->second.members.begin(), it->second.members.end(), from) == it->second.members.end()) {
            if (it->second.members.size() >= kMaxPlayers) {
                const std::string err = "room full";
                send_control(from, PacketType::RelayError, reinterpret_cast<const uint8_t*>(err.data()), err.size());
                return;
            }
            it->second.members.push_back(from);
        }
        it->second.last_activity_ms = now_ms;
        send_control(from, PacketType::RelayJoined, reinterpret_cast<const uint8_t*>(code.data()), code.size());
        return;
    }

    if (hdr.type == PacketType::RelayHeartbeat && len >= kRoomCodeLength) {
        const std::string code =
            normalize_room_code(std::string(reinterpret_cast<const char*>(payload), kRoomCodeLength));
        auto it = rooms_.find(code);
        if (it != rooms_.end() &&
            std::find(it->second.members.begin(), it->second.members.end(), from) != it->second.members.end()) {
            it->second.last_activity_ms = now_ms;
        }
        return;
    }

    if (hdr.type == PacketType::RelayForward && len > kRoomCodeLength) {
        const std::string code =
            normalize_room_code(std::string(reinterpret_cast<const char*>(payload), kRoomCodeLength));
        auto it = rooms_.find(code);
        if (it == rooms_.end()) return;

        // Fault 5 fix: only verified members of this room may forward traffic.
        if (std::find(it->second.members.begin(), it->second.members.end(), from) == it->second.members.end()) {
            rejected_non_members_++;
            return;
        }

        it->second.last_activity_ms = now_ms;
        for (const auto& member : it->second.members) {
            if (!(member == from)) {
                transport_.send_raw(member, raw.data(), raw.size());
            }
        }
    }
}

size_t RelayServer::poll(uint64_t now_ms) {
    if (!transport_.is_open()) return 0;
    size_t count = 0;
    std::vector<uint8_t> buf;
    Endpoint from;
    while (count < kMaxPacketsPerPoll && transport_.recv_raw(buf, from)) {
        handle_datagram(buf, from, now_ms);
        count++;
    }
    return count;
}

void RelayServer::prune_expired(uint64_t now_ms, uint64_t timeout_ms) {
    for (auto it = rooms_.begin(); it != rooms_.end();) {
        if (now_ms > it->second.last_activity_ms && (now_ms - it->second.last_activity_ms) >= timeout_ms) {
            if (!it->second.creator_request_key.empty()) {
                request_to_room_.erase(it->second.creator_request_key);
            }
            it = rooms_.erase(it);
        } else {
            ++it;
        }
    }
}

}  // namespace ntr::netplay
