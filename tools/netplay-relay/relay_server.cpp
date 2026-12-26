#include "relay_server.hpp"

#include <algorithm>

namespace ntr::netplay {

RelayServer::RelayServer() = default;

bool RelayServer::start(const std::string& bind_ip, uint16_t port, std::string& error) {
    return transport_.bind_socket(bind_ip, port, error);
}

void RelayServer::stop() {
    rooms_.clear();
    transport_.close();
}

void RelayServer::send_control(const Endpoint& to, PacketType type, const uint8_t* payload, size_t len) {
    PacketHeader hdr;
    hdr.type = type;
    hdr.channel = Channel::ReliableOrdered;
    hdr.sender_id = 0;
    hdr.seq = 0;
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
        std::string code;
        do {
            code = generate_room_code(now_ms + (seed_counter_++ * 7919ULL));
        } while (rooms_.count(code) != 0);

        Room room;
        room.code = code;
        room.members.push_back(from);
        room.last_activity_ms = now_ms;
        rooms_[code] = std::move(room);

        send_control(from, PacketType::RelayRoomCreated,
                     reinterpret_cast<const uint8_t*>(code.data()), code.size());
        return;
    }

    if (hdr.type == PacketType::RelayJoinRoom) {
        if (len < kRoomCodeLength) {
            const std::string err = "invalid room code";
            send_control(from, PacketType::RelayError, reinterpret_cast<const uint8_t*>(err.data()), err.size());
            return;
        }
        const std::string code = normalize_room_code(std::string(reinterpret_cast<const char*>(payload), kRoomCodeLength));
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
        const std::string code = normalize_room_code(std::string(reinterpret_cast<const char*>(payload), kRoomCodeLength));
        auto it = rooms_.find(code);
        if (it != rooms_.end()) {
            it->second.last_activity_ms = now_ms;
        }
        return;
    }

    if (hdr.type == PacketType::RelayForward && len > kRoomCodeLength) {
        const std::string code = normalize_room_code(std::string(reinterpret_cast<const char*>(payload), kRoomCodeLength));
        auto it = rooms_.find(code);
        if (it == rooms_.end()) return;
        it->second.last_activity_ms = now_ms;
        // Forward verbatim to all other members of the room.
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
    while (transport_.recv_raw(buf, from)) {
        handle_datagram(buf, from, now_ms);
        count++;
    }
    return count;
}

void RelayServer::prune_expired(uint64_t now_ms, uint64_t timeout_ms) {
    for (auto it = rooms_.begin(); it != rooms_.end();) {
        if (now_ms > it->second.last_activity_ms && (now_ms - it->second.last_activity_ms) >= timeout_ms) {
            it = rooms_.erase(it);
        } else {
            ++it;
        }
    }
}

}  // namespace ntr::netplay
