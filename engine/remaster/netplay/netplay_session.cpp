#include "netplay_session.hpp"

#include <algorithm>

namespace ntr::netplay {

NetplaySession::NetplaySession() {
    policies_[PacketType::StateSnapshot] = SenderPolicy::HostOnly;
    policies_[PacketType::AuthoritativeState] = SenderPolicy::HostOnly;
    policies_[PacketType::ClientInput] = SenderPolicy::ClientOnly;
    policies_[PacketType::StateDelta] = SenderPolicy::Either;
    policies_[PacketType::UnreliableUpdate] = SenderPolicy::Either;
    policies_[PacketType::Disconnect] = SenderPolicy::Either;

    transport_.set_packet_callback([this](const ReceivedPacket& pkt) { on_packet(pkt); });
    transport_.set_peer_failed_callback(
        [this](const Endpoint& ep, uint32_t target_nonce) { on_peer_failed(ep, target_nonce); });
}

void NetplaySession::configure(const NetplayConfig& cfg, const RomIdentity& local_rom) {
    config_ = cfg;
    local_rom_ = local_rom;
}

void NetplaySession::set_message_policy(PacketType type, SenderPolicy policy) { policies_[type] = policy; }

SenderPolicy NetplaySession::message_policy(PacketType type) const {
    auto it = policies_.find(type);
    if (it != policies_.end()) return it->second;
    return SenderPolicy::Either;
}

bool NetplaySession::is_sender_allowed(PacketType type, bool sender_is_host) const {
    const SenderPolicy p = message_policy(type);
    if (p == SenderPolicy::HostOnly) return sender_is_host;
    if (p == SenderPolicy::ClientOnly) return !sender_is_host;
    return true;
}

uint8_t NetplaySession::allocate_player_id() const {
    for (uint8_t id = 2; id <= kMaxPlayers; ++id) {
        if (peers_.find(id) == peers_.end()) return id;
    }
    return 0;
}

void NetplaySession::remove_peer(uint8_t player_id) {
    auto it = peers_.find(player_id);
    if (it == peers_.end()) return;
    transport_.forget_peer(it->second.endpoint, it->second.nonce);
    peers_.erase(it);
}

void NetplaySession::send_hello(uint64_t now_ms) {
    HelloPacket hello;
    hello.mode = config_.mode;
    hello.player.id = 0;
    hello.player.nickname = config_.nickname;
    hello.player.tunic = config_.tunic_color;
    hello.player.rom = local_rom_;
    std::vector<uint8_t> payload;
    hello.encode(payload);
    transport_.send(PacketType::Hello, Channel::ReliableOrdered, payload.data(), payload.size(), now_ms, nullptr, 0, 0);
    hello_pending_ = false;
}

void NetplaySession::send_to_peer(const PeerRecord& peer, PacketType type, Channel channel, const uint8_t* payload,
                                  size_t len, uint64_t now_ms) {
    const Endpoint& dest = transport_.using_relay() ? transport_.relay_endpoint() : peer.endpoint;
    transport_.send(type, channel, payload, len, now_ms, &dest, peer.nonce, peer.token);
}

void NetplaySession::broadcast_from_host(PacketType type, Channel channel, const uint8_t* payload, size_t len,
                                         uint64_t now_ms, uint8_t exclude_player_id) {
    // Always address each client individually by (endpoint, peer.nonce, peer.token)
    // so every peer has its own reliable sequence stream, ACK, and token authentication.
    for (const auto& [pid, peer] : peers_) {
        if (pid == exclude_player_id) continue;
        send_to_peer(peer, type, channel, payload, len, now_ms);
    }
}

bool NetplaySession::host(uint64_t now_ms, std::string& error) {
    if (!config_.enabled || config_.mode == NetplayMode::Off) {
        error = "netplay is disabled";
        last_error_ = error;
        return false;
    }
    is_host_ = true;
    hello_pending_ = false;
    client_authenticated_ = false;
    last_error_.clear();
    last_now_ms_ = now_ms;
    transport_.set_local_player_id(1);
    peers_.clear();
    rom_mismatch_ = false;

    bool ok = false;
    if (config_.method == ConnectMethod::RoomCode) {
        ok = transport_.host_via_relay(config_.relay_host, config_.relay_port, now_ms, error);
    } else {
        ok = transport_.host_direct(config_.direct_port, error);
    }
    if (!ok) last_error_ = error;
    return ok;
}

bool NetplaySession::join(uint64_t now_ms, std::string& error) {
    if (!config_.enabled || config_.mode == NetplayMode::Off) {
        error = "netplay is disabled";
        last_error_ = error;
        return false;
    }
    is_host_ = false;
    client_authenticated_ = false;
    last_error_.clear();
    last_now_ms_ = now_ms;
    host_endpoint_ = {};
    host_nonce_ = 0;
    local_token_ = 0;
    last_host_recv_ms_ = now_ms;
    last_host_ping_ms_ = now_ms;
    peers_.clear();
    rom_mismatch_ = false;
    transport_.set_local_player_id(0);

    bool ok = false;
    if (config_.method == ConnectMethod::RoomCode) {
        ok = transport_.join_via_relay(config_.relay_host, config_.relay_port, config_.room_code, now_ms, error);
        if (ok) {
            hello_pending_ = true;
        }
    } else {
        ok = transport_.connect_direct(config_.direct_host, config_.direct_port, error);
        if (ok) {
            host_endpoint_ = transport_.peer_endpoint();
            send_hello(now_ms);
        }
    }
    if (!ok) last_error_ = error;
    return ok;
}

void NetplaySession::disconnect(uint64_t now_ms) {
    if (is_host_) {
        broadcast_from_host(PacketType::Disconnect, Channel::UnreliableSequenced, nullptr, 0, now_ms);
        transport_.close();
    } else if (client_authenticated_) {
        transport_.disconnect(now_ms, host_nonce_, local_token_);
    } else {
        transport_.close();
    }
    peers_.clear();
    hello_pending_ = false;
    client_authenticated_ = false;
    host_nonce_ = 0;
    local_token_ = 0;
    rom_mismatch_ = false;
}

bool NetplaySession::is_connected() const {
    if (is_host_) {
        return transport_.state() == ConnectionState::Hosting;
    }
    return client_authenticated_ && transport_.state() == ConnectionState::Connected;
}

bool NetplaySession::send_message(PacketType type, Channel channel, const uint8_t* payload, size_t len,
                                  uint64_t now_ms) {
    if (!is_connected()) return false;
    if (!is_sender_allowed(type, is_host_)) {
        rejected_policy_++;
        return false;
    }
    if (is_host_) {
        broadcast_from_host(type, channel, payload, len, now_ms);
        return true;
    }
    return transport_.send(type, channel, payload, len, now_ms, nullptr, host_nonce_, local_token_);
}

void NetplaySession::tick(uint64_t now_ms) {
    last_now_ms_ = now_ms;
    transport_.poll(now_ms);

    if (!transport_.last_relay_error().empty() && last_error_.empty()) {
        last_error_ = transport_.last_relay_error();
    }

    // Deferred Hello once relay confirms room membership.
    if (!is_host_ && hello_pending_ && transport_.state() == ConnectionState::Connected) {
        host_endpoint_ = transport_.relay_endpoint();
        last_host_recv_ms_ = now_ms;
        last_host_ping_ms_ = now_ms;
        send_hello(now_ms);
    }

    if (is_host_ && transport_.state() == ConnectionState::Hosting) {
        std::vector<uint8_t> timed_out;
        for (auto& [pid, peer] : peers_) {
            if (config_.timeout_ms > 0 && now_ms >= peer.last_recv_ms + config_.timeout_ms) {
                timed_out.push_back(pid);
                continue;
            }
            if (config_.ping_interval_ms > 0 && now_ms >= peer.last_ping_ms + config_.ping_interval_ms) {
                peer.last_ping_ms = now_ms;
                std::vector<uint8_t> pbuf;
                ByteWriter w(pbuf);
                w.write_u64(now_ms);
                send_to_peer(peer, PacketType::Ping, Channel::UnreliableSequenced, pbuf.data(), pbuf.size(), now_ms);
            }
        }
        for (uint8_t pid : timed_out) {
            remove_peer(pid);
        }
    } else if (!is_host_ && client_authenticated_) {
        if (config_.timeout_ms > 0 && now_ms >= last_host_recv_ms_ + config_.timeout_ms) {
            last_error_ = "host timed out";
            client_authenticated_ = false;
            transport_.close();
            return;
        }
        if (config_.ping_interval_ms > 0 && now_ms >= last_host_ping_ms_ + config_.ping_interval_ms) {
            last_host_ping_ms_ = now_ms;
            std::vector<uint8_t> pbuf;
            ByteWriter w(pbuf);
            w.write_u64(now_ms);
            transport_.send(PacketType::Ping, Channel::UnreliableSequenced, pbuf.data(), pbuf.size(), now_ms, nullptr,
                            host_nonce_, local_token_);
        }
    }
}

void NetplaySession::on_peer_failed(const Endpoint& ep, uint32_t target_nonce) {
    if (is_host_) {
        for (auto it = peers_.begin(); it != peers_.end(); ++it) {
            if (it->second.nonce == target_nonce &&
                (transport_.using_relay() || it->second.endpoint == ep)) {
                remove_peer(it->first);
                break;
            }
        }
    } else {
        last_error_ = "reliable delivery failed";
        client_authenticated_ = false;
        hello_pending_ = false;
        transport_.close();
    }
}

void NetplaySession::on_packet(const ReceivedPacket& pkt) {
    // 1. Host handling incoming newcomer Hello.
    if (pkt.header.type == PacketType::Hello) {
        if (!is_host_ || transport_.state() != ConnectionState::Hosting) return;
        if (transport_.using_relay() && !(pkt.from == transport_.relay_endpoint())) {
            rejected_unauthenticated_++;
            return;
        }
        HelloPacket hello;
        if (!HelloPacket::decode(pkt.payload.data(), pkt.payload.size(), hello)) return;

        // If this nonce is already registered (retransmitted Hello), ignore.
        for (const auto& [pid, peer] : peers_) {
            (void)pid;
            if (peer.nonce == pkt.header.sender_nonce) return;
        }

        const uint8_t assigned_id = allocate_player_id();
        WelcomePacket welcome;
        welcome.target_nonce = pkt.header.sender_nonce;
        welcome.host_nonce = transport_.local_nonce();

        if (assigned_id == 0) {
            welcome.accepted = false;
            welcome.assigned_player_id = 0;
            welcome.session_token = 0;
            welcome.message = "room full";
            std::vector<uint8_t> out;
            welcome.encode(out);
            const Endpoint& dest = transport_.using_relay() ? transport_.relay_endpoint() : pkt.from;
            transport_.send(PacketType::Welcome, Channel::ReliableOrdered, out.data(), out.size(), last_now_ms_, &dest,
                            pkt.header.sender_nonce, 0);
            return;
        }

        const bool mismatch = !local_rom_.matches(hello.player.rom);
        if (mismatch) rom_mismatch_ = true;

        uint64_t token = secure_random_u64();
        if (token == 0) token = 1;

        PeerRecord rec;
        rec.info = hello.player;
        rec.info.id = assigned_id;
        rec.endpoint = pkt.from;
        rec.nonce = pkt.header.sender_nonce;
        rec.token = token;
        rec.last_recv_ms = last_now_ms_;
        rec.last_ping_ms = last_now_ms_;
        peers_[assigned_id] = rec;

        welcome.assigned_player_id = assigned_id;
        welcome.accepted = true;
        welcome.rom_mismatch = mismatch;
        welcome.session_token = token;
        welcome.message = mismatch ? "ROM hash mismatch warning" : "Connected";
        for (const auto& [pid, peer] : peers_) {
            (void)pid;
            welcome.players.push_back(peer.info);
        }

        std::vector<uint8_t> out;
        welcome.encode(out);
        send_to_peer(rec, PacketType::Welcome, Channel::ReliableOrdered, out.data(), out.size(), last_now_ms_);

        if (snapshot_provider_) {
            const std::vector<uint8_t> snap = snapshot_provider_();
            if (!snap.empty()) {
                send_to_peer(rec, PacketType::StateSnapshot, Channel::ReliableOrdered, snap.data(), snap.size(),
                             last_now_ms_);
            }
        }
        return;
    }

    // 2. Client handling Welcome.
    if (pkt.header.type == PacketType::Welcome) {
        if (is_host_ || client_authenticated_) return;
        const Endpoint expected = transport_.using_relay() ? transport_.relay_endpoint() : host_endpoint_;
        if (!(pkt.from == expected)) {
            rejected_unauthenticated_++;
            return;
        }
        WelcomePacket welcome;
        if (!WelcomePacket::decode(pkt.payload.data(), pkt.payload.size(), welcome)) return;
        if (welcome.target_nonce != transport_.local_nonce()) return;

        if (!welcome.accepted) {
            last_error_ = welcome.message.empty() ? "connection rejected" : welcome.message;
            client_authenticated_ = false;
            transport_.close();
            return;
        }

        transport_.set_local_player_id(welcome.assigned_player_id);
        transport_.set_state(ConnectionState::Connected);
        host_nonce_ = welcome.host_nonce;
        local_token_ = welcome.session_token;
        rom_mismatch_ = welcome.rom_mismatch;
        last_host_recv_ms_ = last_now_ms_;
        transport_.promote_peer_tx_nonce(expected, host_nonce_);
        client_authenticated_ = true;
        return;
    }

    // 3. All other packets require strict authentication (Fault 3).
    if (is_host_) {
        auto it = peers_.find(pkt.header.sender_id);
        if (it == peers_.end()) {
            rejected_unauthenticated_++;
            return;
        }
        const PeerRecord& peer = it->second;
        const Endpoint expected_from = transport_.using_relay() ? transport_.relay_endpoint() : peer.endpoint;
        if (!(pkt.from == expected_from) || pkt.header.sender_nonce != peer.nonce ||
            pkt.header.session_token != peer.token || peer.token == 0) {
            rejected_unauthenticated_++;
            return;
        }
        it->second.last_recv_ms = last_now_ms_;

        if (pkt.header.type == PacketType::Ping || pkt.header.type == PacketType::Pong) {
            return;
        }

        if (pkt.header.type == PacketType::Disconnect) {
            remove_peer(pkt.header.sender_id);
            return;
        }

        // Fault 4: enforce per-message-type sender rule (sender is a client -> sender_is_host = false).
        if (!is_sender_allowed(pkt.header.type, false)) {
            rejected_policy_++;
            return;
        }

        if (on_message_) {
            on_message_(pkt.header.sender_id, pkt.header.type, pkt.payload);
        }

        // Rebroadcast allowed client updates to other connected clients (star topology).
        if (pkt.header.type == PacketType::StateDelta || pkt.header.type == PacketType::UnreliableUpdate) {
            broadcast_from_host(pkt.header.type, pkt.header.channel, pkt.payload.data(), pkt.payload.size(),
                                last_now_ms_, pkt.header.sender_id);
        }
        return;
    }

    // Client-side post-handshake packet authentication.
    if (!client_authenticated_) {
        rejected_unauthenticated_++;
        return;
    }
    const Endpoint expected_from = transport_.using_relay() ? transport_.relay_endpoint() : host_endpoint_;
    if (!(pkt.from == expected_from) || pkt.header.sender_id != 1 || pkt.header.sender_nonce != host_nonce_ ||
        pkt.header.session_token != local_token_ || local_token_ == 0) {
        rejected_unauthenticated_++;
        return;
    }
    last_host_recv_ms_ = last_now_ms_;

    if (pkt.header.type == PacketType::Ping || pkt.header.type == PacketType::Pong) {
        return;
    }

    if (pkt.header.type == PacketType::Disconnect) {
        last_error_ = "host disconnected";
        client_authenticated_ = false;
        transport_.close();
        return;
    }

    if (!is_sender_allowed(pkt.header.type, true)) {
        rejected_policy_++;
        return;
    }

    if (pkt.header.type == PacketType::StateSnapshot) {
        if (on_snapshot_) on_snapshot_(pkt.payload);
        return;
    }

    if (on_message_) {
        on_message_(pkt.header.sender_id, pkt.header.type, pkt.payload);
    }
}

}  // namespace ntr::netplay
