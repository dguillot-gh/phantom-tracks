#include "netplay_session.hpp"

#include "ds_wireless/wireless_jitter_buffer.hpp"

namespace ntr::netplay {

NetplaySession::NetplaySession() {
    transport_.set_packet_callback([this](const ReceivedPacket& pkt) { on_packet(pkt); });
}

void NetplaySession::configure(const NetplayConfig& cfg, const RomIdentity& local_rom) {
    config_ = cfg;
    local_rom_ = local_rom;
    state_sync_.set_rules(cfg.coop_rules);
}

void NetplaySession::attach_wireless_bridge(IDsWirelessBridge* bridge) {
    wireless_bridge_ = bridge;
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
    transport_.send(PacketType::Hello, Channel::ReliableOrdered, payload.data(), payload.size(), now_ms);
    hello_pending_ = false;
}

void NetplaySession::send_to_peers(PacketType type, Channel channel, const uint8_t* payload, size_t len,
                                   uint64_t now_ms, uint8_t exclude_player_id) {
    if (transport_.using_relay() || !is_host_) {
        transport_.send(type, channel, payload, len, now_ms);
        return;
    }
    for (const auto& [pid, ep] : peer_endpoints_) {
        if (pid == exclude_player_id) continue;
        transport_.send(type, channel, payload, len, now_ms, &ep);
    }
}

bool NetplaySession::host(uint64_t now_ms, std::string& error) {
    if (!config_.enabled || config_.mode == NetplayMode::Off) {
        error = "netplay is disabled";
        return false;
    }
    is_host_ = true;
    hello_pending_ = false;
    state_sync_.set_host(true);
    transport_.set_local_player_id(1);
    players_.clear();
    peer_endpoints_.clear();
    rom_mismatch_ = false;

    bool ok = false;
    if (config_.method == ConnectMethod::RoomCode) {
        ok = transport_.host_via_relay(config_.relay_host, config_.relay_port, now_ms, error);
    } else {
        ok = transport_.host_direct(config_.direct_port, error);
    }
    if (ok && config_.mode == NetplayMode::DsBattle && wireless_bridge_) {
        wireless_bridge_->EnableVirtualWifi(true);
    }
    return ok;
}

bool NetplaySession::join(uint64_t now_ms, std::string& error) {
    if (!config_.enabled || config_.mode == NetplayMode::Off) {
        error = "netplay is disabled";
        return false;
    }
    is_host_ = false;
    state_sync_.set_host(false);
    players_.clear();
    peer_endpoints_.clear();
    rom_mismatch_ = false;

    bool ok = false;
    if (config_.method == ConnectMethod::RoomCode) {
        ok = transport_.join_via_relay(config_.relay_host, config_.relay_port, config_.room_code, now_ms, error);
        if (ok) {
            // Defer Hello until RelayJoined confirms room membership.
            hello_pending_ = true;
        }
    } else {
        ok = transport_.connect_direct(config_.direct_host, config_.direct_port, error);
        if (ok) {
            send_hello(now_ms);
        }
    }
    if (ok && config_.mode == NetplayMode::DsBattle && wireless_bridge_) {
        wireless_bridge_->EnableVirtualWifi(true);
    }
    return ok;
}

void NetplaySession::disconnect(uint64_t now_ms) {
    transport_.disconnect(now_ms);
    if (wireless_bridge_) {
        wireless_bridge_->EnableVirtualWifi(false);
    }
    puppets_.clear();
    players_.clear();
    peer_endpoints_.clear();
    hello_pending_ = false;
    rom_mismatch_ = false;
}

bool NetplaySession::is_connected() const {
    const auto st = transport_.state();
    return st == ConnectionState::Connected || st == ConnectionState::Hosting;
}

void NetplaySession::tick(uint64_t now_ms, uint32_t local_scene_id, uint16_t local_room_id) {
    last_now_ms_ = now_ms;
    transport_.poll(now_ms);
    if (hello_pending_ && transport_.state() == ConnectionState::Connected) {
        send_hello(now_ms);
    }
    if (wireless_bridge_ && config_.mode == NetplayMode::DsBattle) {
        wireless_bridge_->Pump(now_ms);
    }
    (void)local_scene_id;
    (void)local_room_id;
}

void NetplaySession::broadcast_delta(const StateDeltaEvent& delta, uint64_t now_ms) {
    if (!is_connected()) return;
    std::vector<uint8_t> payload;
    delta.encode(payload);
    send_to_peers(PacketType::CoopStateDelta, Channel::ReliableOrdered, payload.data(), payload.size(), now_ms);
}

void NetplaySession::broadcast_local_transform(const PlayerTransformPacket& pkt, uint64_t now_ms) {
    if (!is_connected() || config_.mode != NetplayMode::StoryCoop) return;
    if (!puppets_.should_send(now_ms)) return;
    PlayerTransformPacket out_pkt = pkt;
    out_pkt.player_id = transport_.local_player_id();
    out_pkt.tunic_color = config_.tunic_color;
    out_pkt.seq = local_transform_seq_++;
    out_pkt.timestamp_ms = now_ms;

    std::vector<uint8_t> payload;
    out_pkt.encode(payload);
    send_to_peers(PacketType::PlayerTransform, Channel::UnreliableSequenced, payload.data(), payload.size(), now_ms);
    puppets_.mark_sent(now_ms);
}

void NetplaySession::broadcast_death_link(uint32_t scene_id, uint64_t now_ms) {
    if (!is_connected() || !state_sync_.rules().death_link) return;
    DeathLinkEvent ev;
    ev.victim_player_id = transport_.local_player_id();
    ev.victim_name = config_.nickname;
    ev.scene_id = scene_id;
    std::vector<uint8_t> payload;
    ev.encode(payload);
    send_to_peers(PacketType::CoopDeathEvent, Channel::ReliableOrdered, payload.data(), payload.size(), now_ms);
}

NetplayHudSnapshot NetplaySession::hud_snapshot(uint64_t now_ms, uint32_t local_scene_id,
                                                uint16_t local_room_id) const {
    NetplayHudSnapshot snap;
    snap.connected = is_connected();
    snap.rom_mismatch_warning = rom_mismatch_;
    snap.ra_hardcore_paused = !ra_hardcore_allowed();
    snap.mode = config_.mode;
    snap.room_code = transport_.room_code();
    snap.ping_ms = transport_.stats().ping_ms;
    snap.jitter_ms = transport_.stats().jitter_ms;

    if (snap.connected && config_.mode == NetplayMode::StoryCoop) {
        const auto sampled = puppets_.sample_all(now_ms, local_scene_id, local_room_id);
        for (const auto& p : sampled) {
            if (!p.visible_in_scene && !p.stale) {
                snap.remote_presence_lines.push_back(p.presence_label);
            }
        }
    }
    return snap;
}

void NetplaySession::on_packet(const ReceivedPacket& pkt) {
    switch (pkt.header.type) {
        case PacketType::Hello: {
            if (!is_host_) return;
            HelloPacket hello;
            if (!HelloPacket::decode(pkt.payload.data(), pkt.payload.size(), hello)) return;
            const bool mismatch = !local_rom_.matches(hello.player.rom);
            if (mismatch) rom_mismatch_ = true;

            WelcomePacket welcome;
            welcome.assigned_player_id = static_cast<uint8_t>(players_.size() + 2);
            welcome.accepted = (players_.size() + 1) < kMaxPlayers;
            welcome.rom_mismatch = mismatch;
            welcome.message = mismatch ? "ROM hash mismatch warning" : "Connected";
            if (welcome.accepted) {
                hello.player.id = welcome.assigned_player_id;
                players_.push_back(hello.player);
                if (!transport_.using_relay()) {
                    peer_endpoints_[hello.player.id] = pkt.from;
                }
                puppets_.set_player_name(hello.player.id, hello.player.nickname);
            }
            welcome.players = players_;

            std::vector<uint8_t> out;
            welcome.encode(out);
            transport_.send(PacketType::Welcome, Channel::ReliableOrdered, out.data(), out.size(), last_now_ms_,
                            &pkt.from);

            if (welcome.accepted) {
                // Send initial rules & full world snapshot to late joiner.
                std::vector<uint8_t> rules_buf;
                state_sync_.rules().encode(rules_buf);
                transport_.send(PacketType::CoopRulesSync, Channel::ReliableOrdered, rules_buf.data(), rules_buf.size(),
                                last_now_ms_, &pkt.from);

                std::vector<uint8_t> snap_buf;
                state_sync_.encode_snapshot(snap_buf);
                transport_.send(PacketType::CoopStateSnapshot, Channel::ReliableOrdered, snap_buf.data(),
                                snap_buf.size(), last_now_ms_, &pkt.from);
            }
            break;
        }
        case PacketType::Welcome: {
            WelcomePacket welcome;
            if (!WelcomePacket::decode(pkt.payload.data(), pkt.payload.size(), welcome)) return;
            if (welcome.accepted) {
                transport_.set_local_player_id(welcome.assigned_player_id);
                transport_.set_state(ConnectionState::Connected);
                rom_mismatch_ = welcome.rom_mismatch;
                players_ = welcome.players;
                for (const auto& p : players_) {
                    if (p.id != welcome.assigned_player_id) {
                        puppets_.set_player_name(p.id, p.nickname);
                    }
                }
            }
            break;
        }
        case PacketType::CoopRulesSync: {
            CoopRules r;
            if (CoopRules::decode(pkt.payload.data(), pkt.payload.size(), r)) {
                state_sync_.set_rules(r);
            }
            break;
        }
        case PacketType::CoopStateSnapshot: {
            state_sync_.decode_snapshot(pkt.payload.data(), pkt.payload.size());
            break;
        }
        case PacketType::CoopStateDelta: {
            StateDeltaEvent d;
            if (!StateDeltaEvent::decode(pkt.payload.data(), pkt.payload.size(), d)) return;
            StateDeltaEvent auth;
            const bool changed = state_sync_.apply_delta(d, false, &auth);
            if (changed && is_host_) {
                if (d.op == DeltaOp::BossHpDelta) {
                    broadcast_delta(auth, last_now_ms_);
                } else if (!transport_.using_relay()) {
                    send_to_peers(PacketType::CoopStateDelta, Channel::ReliableOrdered, pkt.payload.data(),
                                  pkt.payload.size(), last_now_ms_, pkt.header.sender_id);
                }
            }
            break;
        }
        case PacketType::CoopDeathEvent: {
            if (!state_sync_.rules().death_link) return;
            DeathLinkEvent ev;
            if (!DeathLinkEvent::decode(pkt.payload.data(), pkt.payload.size(), ev)) return;
            if (ev.victim_player_id != transport_.local_player_id() && on_death_link_) {
                on_death_link_(ev);
            }
            if (is_host_ && !transport_.using_relay()) {
                send_to_peers(PacketType::CoopDeathEvent, Channel::ReliableOrdered, pkt.payload.data(),
                              pkt.payload.size(), last_now_ms_, pkt.header.sender_id);
            }
            break;
        }
        case PacketType::PlayerTransform: {
            PlayerTransformPacket t;
            if (PlayerTransformPacket::decode(pkt.payload.data(), pkt.payload.size(), t)) {
                if (t.player_id != transport_.local_player_id()) {
                    puppets_.push_remote(t, last_now_ms_);
                }
                if (is_host_ && !transport_.using_relay()) {
                    send_to_peers(PacketType::PlayerTransform, Channel::UnreliableSequenced, pkt.payload.data(),
                                  pkt.payload.size(), last_now_ms_, pkt.header.sender_id);
                }
            }
            break;
        }
        case PacketType::DsWifiBatch: {
            if (!wireless_bridge_) return;
            std::vector<BufferedWifiFrame> frames;
            if (WirelessJitterBuffer::decode_batch(pkt.payload.data(), pkt.payload.size(), frames)) {
                for (const auto& f : frames) {
                    wireless_bridge_->EnqueueRemoteWifiFrame(f.bytes.data(), f.bytes.size(), f.meta, last_now_ms_);
                }
            }
            if (is_host_ && !transport_.using_relay()) {
                send_to_peers(PacketType::DsWifiBatch, Channel::UnreliableSequenced, pkt.payload.data(),
                              pkt.payload.size(), last_now_ms_, pkt.header.sender_id);
            }
            break;
        }
        case PacketType::Disconnect: {
            puppets_.remove_player(pkt.header.sender_id);
            peer_endpoints_.erase(pkt.header.sender_id);
            break;
        }
        default:
            break;
    }
}

}  // namespace ntr::netplay
