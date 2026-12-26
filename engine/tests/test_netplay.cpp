#undef NDEBUG  // (a Release test must still run the assertions)
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "ds_wireless/wireless_jitter_buffer.hpp"
#include "melon_ds_wireless_bridge.hpp"
#include "netplay_config.hpp"
#include "netplay_hud.hpp"
#include "netplay_session.hpp"
#include "relay_server.hpp"
#include "story_coop/coop_puppet.hpp"
#include "story_coop/coop_state_sync.hpp"
#include "story_coop/puppet_renderer.hpp"
#include "transport/netplay_protocol.hpp"
#include "transport/udp_transport.hpp"

using namespace ntr::netplay;

namespace {

RomIdentity make_rom(const char* code, uint32_t crc) {
    RomIdentity r;
    std::memcpy(r.game_code, code, 4);
    r.game_code[4] = '\0';
    r.crc32 = crc;
    r.sha1_prefix[0] = 0xAA;
    r.sha1_prefix[7] = 0x55;
    return r;
}

void test_protocol_and_serialization() {
    const std::string code = generate_room_code(123456789ULL);
    assert(code.size() == kRoomCodeLength);
    assert(is_valid_room_code(code));
    assert(normalize_room_code("ab-12 cd") == "AB12CD");

    HelloPacket hello;
    hello.mode = NetplayMode::StoryCoop;
    hello.player.id = 2;
    hello.player.nickname = "Tetra";
    hello.player.tunic = TunicColor::Blue;
    hello.player.rom = make_rom("AZEE", 0x12345678u);
    std::vector<uint8_t> buf;
    hello.encode(buf);
    HelloPacket decoded_hello;
    assert(HelloPacket::decode(buf.data(), buf.size(), decoded_hello));
    assert(decoded_hello.mode == NetplayMode::StoryCoop);
    assert(decoded_hello.player.nickname == "Tetra");
    assert(decoded_hello.player.tunic == TunicColor::Blue);
    assert(decoded_hello.player.rom.matches(hello.player.rom));

    PlayerTransformPacket tp;
    tp.player_id = 2;
    tp.scene_id = 7;
    tp.room_id = 3;
    tp.x = 12.5f;
    tp.y = 1.0f;
    tp.z = -4.25f;
    tp.yaw = 1.5f;
    tp.anim_state = 4;
    tp.held_item = 9;
    tp.tunic_color = TunicColor::Red;
    tp.hp = 12;
    tp.seq = 42;
    tp.timestamp_ms = 9999;
    buf.clear();
    tp.encode(buf);
    PlayerTransformPacket tp2;
    assert(PlayerTransformPacket::decode(buf.data(), buf.size(), tp2));
    assert(tp2.scene_id == 7 && tp2.room_id == 3);
    assert(std::fabs(tp2.x - 12.5f) < 1e-4f);
    assert(tp2.tunic_color == TunicColor::Red);
    assert(tp2.seq == 42 && tp2.timestamp_ms == 9999);
}

void test_reliable_ordering_and_dedup() {
    UdpTransport rx;
    UdpTransport tx;
    std::string err;
    assert(rx.bind_socket("127.0.0.1", 0, err));
    assert(tx.bind_socket("127.0.0.1", 0, err));

    std::vector<uint32_t> delivered_seqs;
    rx.set_packet_callback([&](const ReceivedPacket& pkt) {
        if (pkt.header.type == PacketType::CoopStateDelta) {
            delivered_seqs.push_back(pkt.header.seq);
        }
    });

    const Endpoint rx_ep{"127.0.0.1", rx.local_port()};
    auto send_with_seq = [&](uint32_t seq) {
        PacketHeader h;
        h.type = PacketType::CoopStateDelta;
        h.channel = Channel::ReliableOrdered;
        h.sender_id = 2;
        h.flags = 0x01;
        h.seq = seq;
        h.payload_len = 1;
        std::vector<uint8_t> wire;
        h.encode(wire);
        wire.push_back(static_cast<uint8_t>(seq));
        assert(tx.send_raw(rx_ep, wire.data(), wire.size()));
    };

    // Send out-of-order + duplicate: 1, 3, 2, 2 (dup) -> must deliver strictly [1, 2, 3].
    send_with_seq(1);
    send_with_seq(3);
    send_with_seq(2);
    send_with_seq(2);

    for (uint64_t t = 10; t < 60; t += 10) {
        rx.poll(t);
        tx.poll(t);
    }
    assert(delivered_seqs.size() == 3);
    assert(delivered_seqs[0] == 1 && delivered_seqs[1] == 2 && delivered_seqs[2] == 3);
    assert(rx.stats().duplicates_dropped == 1);
}

void test_coop_state_convergence_and_rules() {
    CoopStateSync host(true);
    CoopStateSync client(false);

    // DeathLink MUST default OFF.
    assert(!host.rules().death_link);
    assert(!client.rules().death_link);

    host.register_boss(1, 10, 100);
    client.register_boss(1, 10, 100);

    StateDeltaEvent d;
    assert(host.mark_item_obtained(1ULL << 2, d));
    assert(client.apply_delta(d, false));
    assert(client.state().items_mask == (1ULL << 2));

    assert(host.add_rupees(50, d));
    assert(client.apply_delta(d, false));
    assert(client.state().shared_rupees == 50);

    // Individual wallet ignores shared rupee deltas.
    CoopRules ind = client.rules();
    ind.shared_wallet = false;
    client.set_rules(ind);
    assert(host.add_rupees(25, d));
    assert(!client.apply_delta(d, false));
    assert(client.state().shared_rupees == 50);

    // Chests, switches, doors, keys.
    assert(host.open_chest(5, 2, 11, d));
    assert(client.apply_delta(d, false));
    assert(client.state().opened_chests.count({5, 2, 11}) == 1);

    assert(host.press_switch(5, 2, 7, d));
    assert(client.apply_delta(d, false));
    assert(client.state().pressed_switches.count({5, 2, 7}) == 1);

    assert(host.unlock_door(5, 2, 3, d));
    assert(client.apply_delta(d, false));
    assert(client.state().unlocked_doors.count({5, 2, 3}) == 1);

    assert(host.set_small_keys(1, 2, d));
    assert(client.apply_delta(d, false));
    assert(client.state().small_keys.at(1) == 2);

    assert(host.unlock_boss_key(1, d));
    assert(client.apply_delta(d, false));
    assert(client.state().boss_keys.count(1) == 1);

    // Host-authoritative boss HP reconciliation.
    StateDeltaEvent hit;
    hit.op = DeltaOp::BossHpDelta;
    hit.a = 1;
    hit.value = 35;
    StateDeltaEvent auth;
    assert(host.apply_delta(hit, false, &auth));
    assert(host.state().bosses.at(1).hp == 65);
    assert(auth.op == DeltaOp::BossHpSet && auth.value == 65);
    assert(client.apply_delta(auth, false));
    assert(client.state().bosses.at(1).hp == 65);

    // Full snapshot round-trip for late joiners.
    std::vector<uint8_t> snap;
    host.encode_snapshot(snap);
    CoopStateSync late_joiner(false);
    assert(late_joiner.decode_snapshot(snap.data(), snap.size()));
    assert(late_joiner.state().opened_chests.count({5, 2, 11}) == 1);
    assert(late_joiner.state().boss_keys.count(1) == 1);
    assert(late_joiner.state().bosses.at(1).hp == 65);
}

void test_puppet_interpolation_and_renderer() {
    CoopPuppetManager mgr(25, 75);
    mgr.set_player_name(2, "Player2");
    mgr.set_scene_name_resolver([](uint32_t s, uint16_t r) {
        if (s == 12 && r == 1) return std::string("Temple of Fire B1");
        return std::string("Overworld");
    });

    PlayerTransformPacket p1{2, 12, 1, 0.0f, 0.0f, 0.0f, 0.0f, 1, 0, TunicColor::Purple, 12, 1, 100};
    PlayerTransformPacket p2{2, 12, 1, 10.0f, 0.0f, 0.0f, 0.0f, 1, 0, TunicColor::Purple, 12, 2, 200};
    mgr.push_remote(p1, 100);
    mgr.push_remote(p2, 200);

    // At render_time = 225, target_ms = 225 - 75 = 150 -> halfway between x=0 and x=10.
    InterpolatedPuppet out;
    assert(mgr.sample_player(2, 225, 12, 1, out));
    assert(out.visible_in_scene);
    assert(std::fabs(out.x - 5.0f) < 0.01f);

    // Off-room presence indicator.
    InterpolatedPuppet away;
    assert(mgr.sample_player(2, 225, 99, 0, away));
    assert(!away.visible_in_scene);
    assert(away.presence_label == "Player2: Temple of Fire B1");

    // Orthographic VP covering [-20, 20] in X and Y projects puppet at (5, 0, 0) cleanly on-screen.
    const float ortho_vp[16] = {
        0.05f, 0,     0,    0,
        0,     0.05f, 0,    0,
        0,     0,     1.0f, 0,
        0,     0,     0,    1.0f,
    };
    PuppetRenderer renderer;
    renderer.build_frame({out}, ortho_vp, 1280, 720);
    assert(renderer.instances().size() == 1);
    assert(renderer.nametags().size() == 1);
    assert(renderer.nametags()[0].nickname == "Player2");
    assert(renderer.nametags()[0].screen_x > 640.0f && renderer.nametags()[0].screen_x < 1280.0f);

    // Off-screen puppet (x=100 -> ndc_x=5.0) emits draw instance but no on-screen nametag.
    InterpolatedPuppet offscreen = out;
    offscreen.x = 100.0f;
    renderer.build_frame({offscreen}, ortho_vp, 1280, 720);
    assert(renderer.instances().size() == 1);
    assert(renderer.nametags().empty());

    assert(PuppetRenderer::vertex_shader_source(false) != nullptr);
    assert(PuppetRenderer::fragment_shader_source(true) != nullptr);
}

void test_ds_wireless_bridge_and_jitter_buffer() {
    MelonDsWirelessBridge bridge;
    bridge.EnableVirtualWifi(true);
    const std::array<uint8_t, 6> mac{0x00, 0x09, 0xBF, 0x22, 0x33, 0x44};
    bridge.SetMacAddress(mac);
    assert(bridge.mac_address() == mac);

    const uint8_t frame_data[4] = {0xDE, 0xAD, 0xBE, 0xEF};
    assert(bridge.MP_SendPacket(frame_data, 4, 1000) == 4);

    // Enqueue via jitter buffer and verify playout after 24 ms delay via Pump().
    DsWifiFrameMeta meta{DsWifiFrameKind::RawPacket, 1000, 0, 2};
    bridge.EnqueueRemoteWifiFrame(frame_data, 4, meta, 100);
    bridge.Pump(110);
    uint8_t rx_buf[16] = {};
    uint64_t rx_ts = 0;
    assert(bridge.MP_RecvPacket(rx_buf, &rx_ts) == 0);  // Still buffered

    bridge.Pump(130);
    assert(bridge.MP_RecvPacket(rx_buf, &rx_ts) == 4);
    assert(rx_buf[0] == 0xDE && rx_buf[3] == 0xEF && rx_ts == 1000);

    // Batch encode/decode round-trip.
    BufferedWifiFrame bf;
    bf.meta = meta;
    bf.bytes.assign(frame_data, frame_data + 4);
    std::vector<uint8_t> batch;
    assert(WirelessJitterBuffer::encode_batch({bf}, batch));
    std::vector<BufferedWifiFrame> decoded;
    assert(WirelessJitterBuffer::decode_batch(batch.data(), batch.size(), decoded));
    assert(decoded.size() == 1 && decoded[0].bytes[3] == 0xEF);
}

void test_loopback_direct_star_relay_and_ra_gating() {
    const RomIdentity rom = make_rom("AZEE", 0xABCD1234u);

    // Offline RA Hardcore is allowed.
    assert(retro_achievements_hardcore_allowed(false));

    // Direct UDP loopback 3-peer (Host + Client2 + Client3) Story Co-op star topology.
    NetplaySession host;
    NetplaySession client2;
    NetplaySession client3;

    NetplayConfig hcfg;
    hcfg.enabled = true;
    hcfg.mode = NetplayMode::StoryCoop;
    hcfg.method = ConnectMethod::DirectIp;
    hcfg.direct_port = 0;  // Ephemeral port
    hcfg.nickname = "HostLink";
    hcfg.coop_rules.death_link = true;
    host.configure(hcfg, rom);

    std::string err;
    assert(host.host(1000, err));
    assert(!host.ra_hardcore_allowed());  // Auto-disabled while hosting

    NetplayConfig c2cfg;
    c2cfg.enabled = true;
    c2cfg.mode = NetplayMode::StoryCoop;
    c2cfg.method = ConnectMethod::DirectIp;
    c2cfg.direct_host = "127.0.0.1";
    c2cfg.direct_port = host.transport().local_port();
    c2cfg.nickname = "Client2";
    c2cfg.tunic_color = TunicColor::Blue;
    client2.configure(c2cfg, rom);
    assert(client2.join(1000, err));

    NetplayConfig c3cfg = c2cfg;
    c3cfg.nickname = "Client3";
    c3cfg.tunic_color = TunicColor::Red;
    client3.configure(c3cfg, rom);
    assert(client3.join(1000, err));

    int client3_death_links = 0;
    client3.set_death_link_callback([&](const DeathLinkEvent& ev) {
        if (ev.victim_name == "Client2") client3_death_links++;
    });

    for (uint64_t t = 1010; t < 1200; t += 10) {
        host.tick(t, 1, 0);
        client2.tick(t, 1, 0);
        client3.tick(t, 1, 0);
    }
    assert(client2.is_connected());
    assert(client3.is_connected());
    assert(!client2.ra_hardcore_allowed());
    assert(client2.transport().local_player_id() != client3.transport().local_player_id());

    // Host opens a chest -> both clients converge.
    StateDeltaEvent chest;
    assert(host.state_sync().open_chest(9, 4, 2, chest));
    host.broadcast_delta(chest, 1210);

    // Client2 triggers DeathLink -> host rebroadcasts -> Client3 receives callback.
    client2.broadcast_death_link(9, 1215);

    for (uint64_t t = 1220; t < 1350; t += 10) {
        host.tick(t, 9, 4);
        client2.tick(t, 9, 4);
        client3.tick(t, 9, 4);
    }
    assert(client2.state_sync().state().opened_chests.count({9, 4, 2}) == 1);
    assert(client3.state_sync().state().opened_chests.count({9, 4, 2}) == 1);
    assert(client3_death_links == 1);

    // Full NetplaySession over RelayServer with 6-char room code (and zero ghost rooms).
    RelayServer relay;
    assert(relay.start("127.0.0.1", 0, err));

    NetplaySession rhost;
    NetplaySession rclient;
    NetplayConfig rhcfg;
    rhcfg.enabled = true;
    rhcfg.mode = NetplayMode::StoryCoop;
    rhcfg.method = ConnectMethod::RoomCode;
    rhcfg.relay_host = "127.0.0.1";
    rhcfg.relay_port = relay.port();
    rhcfg.nickname = "RelayHost";
    rhost.configure(rhcfg, rom);
    assert(rhost.host(2000, err));

    for (uint64_t t = 2010; t < 2300; t += 20) {
        relay.poll(t);
        rhost.tick(t, 1, 0);
    }
    assert(is_valid_room_code(rhost.transport().room_code()));
    assert(relay.room_count() == 1);  // No ghost rooms created by spurious retransmits

    NetplayConfig rccfg = rhcfg;
    rccfg.nickname = "RelayClient";
    rccfg.room_code = rhost.transport().room_code();
    rclient.configure(rccfg, rom);
    assert(rclient.join(2310, err));

    for (uint64_t t = 2320; t < 2600; t += 20) {
        relay.poll(t);
        rhost.tick(t, 1, 0);
        rclient.tick(t, 1, 0);
    }
    assert(rclient.is_connected());
    assert(rclient.transport().local_player_id() == 2);

    StateDeltaEvent sw;
    assert(rhost.state_sync().press_switch(3, 1, 8, sw));
    rhost.broadcast_delta(sw, 2610);
    for (uint64_t t = 2620; t < 2800; t += 20) {
        relay.poll(t);
        rhost.tick(t, 3, 1);
        rclient.tick(t, 3, 1);
    }
    assert(rclient.state_sync().state().pressed_switches.count({3, 1, 8}) == 1);

    const auto hud = rclient.hud_snapshot(2810, 3, 1);
    assert(hud.connected && hud.ra_hardcore_paused);
    assert(!NetplayHud::format_overlay_lines(hud).empty());

    host.disconnect(3000);
    client2.disconnect(3000);
    client3.disconnect(3000);
    rhost.disconnect(3000);
    rclient.disconnect(3000);
    relay.stop();
}

}  // namespace

int main() {
    test_protocol_and_serialization();
    test_reliable_ordering_and_dedup();
    test_coop_state_convergence_and_rules();
    test_puppet_interpolation_and_renderer();
    test_ds_wireless_bridge_and_jitter_buffer();
    test_loopback_direct_star_relay_and_ra_gating();
    std::printf("test_netplay: all checks passed\n");
    return 0;
}
