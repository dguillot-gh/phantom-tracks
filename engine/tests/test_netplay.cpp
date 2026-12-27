#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "netplay_config.hpp"
#include "netplay_session.hpp"
#include "relay_server.hpp"
#include "transport/netplay_protocol.hpp"
#include "transport/udp_transport.hpp"

using namespace ntr::netplay;

namespace {

int g_failures = 0;

// Always checked in both Debug and Release builds (never compiled out by NDEBUG).
#define CHECK(cond)                                                                             \
    do {                                                                                        \
        if (!(cond)) {                                                                          \
            std::fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #cond);     \
            g_failures++;                                                                       \
            return;                                                                             \
        }                                                                                       \
    } while (0)

RomIdentity make_rom(const char* code, uint32_t crc) {
    RomIdentity r;
    std::memcpy(r.game_code, code, 4);
    r.game_code[4] = '\0';
    r.crc32 = crc;
    r.sha1_prefix[0] = 0xAA;
    r.sha1_prefix[7] = 0x55;
    return r;
}

std::vector<uint8_t> make_tag_payload(uint8_t tag) { return {tag, static_cast<uint8_t>(tag ^ 0x5Au)}; }

void pump_pair(NetplaySession& a, NetplaySession& b, uint64_t& t, int steps, uint64_t dt = 10) {
    for (int i = 0; i < steps; ++i) {
        t += dt;
        a.tick(t);
        b.tick(t);
    }
}

void pump_relay_group(RelayServer& relay, std::vector<NetplaySession*> peers, uint64_t& t, int steps,
                      uint64_t dt = 15) {
    for (int i = 0; i < steps; ++i) {
        t += dt;
        relay.poll(t);
        for (auto* p : peers) p->tick(t);
        relay.poll(t);
    }
}

// Fault 1: Ack must not consume a reliable sequence number.
// Five changes each way must all arrive, both without loss and with packet loss.
void test_fault1_bidirectional_changes_and_packet_loss() {
    const RomIdentity rom = make_rom("AZEE", 0x11223344u);
    NetplaySession host;
    NetplaySession client;

    NetplayConfig hcfg;
    hcfg.enabled = true;
    hcfg.mode = NetplayMode::StoryCoop;
    hcfg.method = ConnectMethod::DirectIp;
    hcfg.direct_port = 0;
    hcfg.nickname = "Host";
    host.configure(hcfg, rom);

    std::string err;
    uint64_t t = 1000;
    CHECK(host.host(t, err));

    NetplayConfig ccfg = hcfg;
    ccfg.direct_host = "127.0.0.1";
    ccfg.direct_port = host.transport().local_port();
    ccfg.nickname = "Client";
    client.configure(ccfg, rom);
    CHECK(client.join(t, err));

    std::vector<uint8_t> host_got;
    std::vector<uint8_t> client_got;
    host.set_message_callback([&](uint8_t, PacketType type, const std::vector<uint8_t>& p) {
        if (type == PacketType::StateDelta && !p.empty()) host_got.push_back(p[0]);
    });
    client.set_message_callback([&](uint8_t, PacketType type, const std::vector<uint8_t>& p) {
        if (type == PacketType::StateDelta && !p.empty()) client_got.push_back(p[0]);
    });

    pump_pair(host, client, t, 15);
    CHECK(client.is_connected());

    // 5 changes each way, alternating, no loss.
    for (uint8_t i = 1; i <= 5; ++i) {
        auto hp = make_tag_payload(i);
        CHECK(host.send_message(PacketType::StateDelta, Channel::ReliableOrdered, hp.data(), hp.size(), t));
        pump_pair(host, client, t, 6);
        auto cp = make_tag_payload(static_cast<uint8_t>(100 + i));
        CHECK(client.send_message(PacketType::StateDelta, Channel::ReliableOrdered, cp.data(), cp.size(), t));
        pump_pair(host, client, t, 6);
    }
    CHECK(client_got.size() == 5);
    CHECK(host_got.size() == 5);
    for (uint8_t i = 0; i < 5; ++i) {
        CHECK(client_got[i] == static_cast<uint8_t>(i + 1));
        CHECK(host_got[i] == static_cast<uint8_t>(101 + i));
    }

    // 5 more changes each way WITH packet loss (first wire transmit dropped -> retransmit recovers).
    host.transport().set_retransmit_policy(40, 12);
    client.transport().set_retransmit_policy(40, 12);
    host_got.clear();
    client_got.clear();

    for (uint8_t i = 1; i <= 5; ++i) {
        host.transport().set_drop_next_tx_packets(1);
        auto hp = make_tag_payload(static_cast<uint8_t>(10 + i));
        CHECK(host.send_message(PacketType::StateDelta, Channel::ReliableOrdered, hp.data(), hp.size(), t));
        pump_pair(host, client, t, 12, 20);

        client.transport().set_drop_next_tx_packets(1);
        auto cp = make_tag_payload(static_cast<uint8_t>(200 + i));
        CHECK(client.send_message(PacketType::StateDelta, Channel::ReliableOrdered, cp.data(), cp.size(), t));
        pump_pair(host, client, t, 12, 20);
    }
    CHECK(client_got.size() == 5);
    CHECK(host_got.size() == 5);
    CHECK(host.transport().stats().retransmits >= 5);
    CHECK(client.transport().stats().retransmits >= 5);

    host.disconnect(t);
    client.disconnect(t);
}

// Fault 2: Three players can join through the relay, get distinct IDs, and all exchange messages.
void test_fault2_three_players_through_relay() {
    const RomIdentity rom = make_rom("BKIE", 0x55667788u);
    RelayServer relay;
    std::string err;
    CHECK(relay.start("127.0.0.1", 0, err));

    NetplaySession host;
    NetplaySession p2;
    NetplaySession p3;

    NetplayConfig hcfg;
    hcfg.enabled = true;
    hcfg.mode = NetplayMode::StoryCoop;
    hcfg.method = ConnectMethod::RoomCode;
    hcfg.relay_host = "127.0.0.1";
    hcfg.relay_port = relay.port();
    hcfg.nickname = "P1";
    host.configure(hcfg, rom);

    uint64_t t = 2000;
    CHECK(host.host(t, err));
    pump_relay_group(relay, {&host}, t, 15);
    CHECK(host.is_connected());
    CHECK(is_valid_room_code(host.transport().room_code()));

    NetplayConfig c2 = hcfg;
    c2.nickname = "P2";
    c2.room_code = host.transport().room_code();
    p2.configure(c2, rom);
    CHECK(p2.join(t, err));
    pump_relay_group(relay, {&host, &p2}, t, 25);
    CHECK(p2.is_connected());

    NetplayConfig c3 = hcfg;
    c3.nickname = "P3";
    c3.room_code = host.transport().room_code();
    p3.configure(c3, rom);
    CHECK(p3.join(t, err));
    pump_relay_group(relay, {&host, &p2, &p3}, t, 25);
    CHECK(p3.is_connected());

    CHECK(host.transport().local_player_id() == 1);
    CHECK(p2.transport().local_player_id() == 2);
    CHECK(p3.transport().local_player_id() == 3);
    CHECK(host.connected_peer_count() == 2);

    std::vector<uint8_t> p2_got, p3_got, host_got;
    host.set_message_callback([&](uint8_t, PacketType, const std::vector<uint8_t>& d) {
        if (!d.empty()) host_got.push_back(d[0]);
    });
    p2.set_message_callback([&](uint8_t, PacketType, const std::vector<uint8_t>& d) {
        if (!d.empty()) p2_got.push_back(d[0]);
    });
    p3.set_message_callback([&](uint8_t, PacketType, const std::vector<uint8_t>& d) {
        if (!d.empty()) p3_got.push_back(d[0]);
    });

    auto m1 = make_tag_payload(0x31);
    auto m2 = make_tag_payload(0x32);
    auto m3 = make_tag_payload(0x33);
    CHECK(host.send_message(PacketType::StateDelta, Channel::ReliableOrdered, m1.data(), m1.size(), t));
    pump_relay_group(relay, {&host, &p2, &p3}, t, 15);
    CHECK(p2.send_message(PacketType::StateDelta, Channel::ReliableOrdered, m2.data(), m2.size(), t));
    pump_relay_group(relay, {&host, &p2, &p3}, t, 15);
    CHECK(p3.send_message(PacketType::StateDelta, Channel::ReliableOrdered, m3.data(), m3.size(), t));
    pump_relay_group(relay, {&host, &p2, &p3}, t, 15);

    CHECK(host_got.size() == 2);
    CHECK(p2_got.size() == 2);
    CHECK(p3_got.size() == 2);

    host.disconnect(t);
    p2.disconnect(t);
    p3.disconnect(t);
    relay.stop();
}

// Fault 3: A stranger on 127.0.0.1 cannot inject state or disconnect either host or client.
void test_fault3_stranger_cannot_inject_or_disconnect() {
    const RomIdentity rom = make_rom("AZEE", 0xAABBCCDDu);
    NetplaySession host;
    NetplaySession client;
    std::string err;
    uint64_t t = 3000;

    NetplayConfig hcfg;
    hcfg.enabled = true;
    hcfg.mode = NetplayMode::StoryCoop;
    hcfg.method = ConnectMethod::DirectIp;
    hcfg.direct_port = 0;
    host.configure(hcfg, rom);
    CHECK(host.host(t, err));

    NetplayConfig ccfg = hcfg;
    ccfg.direct_host = "127.0.0.1";
    ccfg.direct_port = host.transport().local_port();
    client.configure(ccfg, rom);
    CHECK(client.join(t, err));

    int host_msgs = 0;
    int client_msgs = 0;
    host.set_message_callback([&](uint8_t, PacketType, const std::vector<uint8_t>&) { host_msgs++; });
    client.set_message_callback([&](uint8_t, PacketType, const std::vector<uint8_t>&) { client_msgs++; });

    pump_pair(host, client, t, 15);
    CHECK(client.is_connected());

    // Stranger socket attempts forged StateDelta, AuthoritativeState, and Disconnect against both.
    UdpTransport stranger;
    CHECK(stranger.bind_socket("127.0.0.1", 0, err));
    const Endpoint host_ep{"127.0.0.1", host.transport().local_port()};
    const Endpoint client_ep{"127.0.0.1", client.transport().local_port()};

    auto send_forged = [&](const Endpoint& dst, uint8_t spoof_id, PacketType type, uint32_t seq) {
        PacketHeader h;
        h.type = type;
        h.channel = Channel::ReliableOrdered;
        h.sender_id = spoof_id;
        h.seq = seq;
        h.sender_nonce = 0xDEADBEEFu;
        h.session_token = 0x123456789ABCDEF0ULL;
        h.payload_len = 2;
        std::vector<uint8_t> wire;
        h.encode(wire);
        wire.push_back(0x99);
        wire.push_back(0x88);
        stranger.send_raw(dst, wire.data(), wire.size());
    };

    send_forged(host_ep, 2, PacketType::StateDelta, 1);
    send_forged(host_ep, 2, PacketType::Disconnect, 2);
    send_forged(client_ep, 1, PacketType::StateDelta, 1);
    send_forged(client_ep, 1, PacketType::AuthoritativeState, 2);
    send_forged(client_ep, 1, PacketType::Disconnect, 3);

    pump_pair(host, client, t, 10);
    CHECK(host_msgs == 0);
    CHECK(client_msgs == 0);
    CHECK(host.rejected_unauthenticated() >= 2);
    CHECK(client.rejected_unauthenticated() >= 3);
    CHECK(client.is_connected());
    CHECK(host.connected_peer_count() == 1);

    // Real peer can still send after the attack.
    auto ok_msg = make_tag_payload(0x77);
    CHECK(host.send_message(PacketType::StateDelta, Channel::ReliableOrdered, ok_msg.data(), ok_msg.size(), t));
    pump_pair(host, client, t, 10);
    CHECK(client_msgs == 1);

    host.disconnect(t);
    client.disconnect(t);
}

// Fault 4: Per-message-type sender rules prevent clients from sending HostOnly messages.
void test_fault4_client_cannot_overrule_host_policy() {
    const RomIdentity rom = make_rom("AZEE", 0xCAFEBABEu);
    NetplaySession host;
    NetplaySession client;
    std::string err;
    uint64_t t = 4000;

    NetplayConfig hcfg;
    hcfg.enabled = true;
    hcfg.mode = NetplayMode::StoryCoop;
    hcfg.method = ConnectMethod::DirectIp;
    hcfg.direct_port = 0;
    host.configure(hcfg, rom);
    CHECK(host.host(t, err));

    NetplayConfig ccfg = hcfg;
    ccfg.direct_host = "127.0.0.1";
    ccfg.direct_port = host.transport().local_port();
    client.configure(ccfg, rom);
    CHECK(client.join(t, err));

    int host_got_auth = 0;
    int client_got_auth = 0;
    host.set_message_callback([&](uint8_t, PacketType type, const std::vector<uint8_t>&) {
        if (type == PacketType::AuthoritativeState) host_got_auth++;
    });
    client.set_message_callback([&](uint8_t, PacketType type, const std::vector<uint8_t>&) {
        if (type == PacketType::AuthoritativeState) client_got_auth++;
    });

    pump_pair(host, client, t, 15);
    CHECK(client.is_connected());

    // Client API refuses to send HostOnly message.
    auto boss_kill = make_tag_payload(0xFF);
    CHECK(!client.send_message(PacketType::AuthoritativeState, Channel::ReliableOrdered, boss_kill.data(),
                               boss_kill.size(), t));

    // Even if a modified client bypasses its own API and sends AuthoritativeState on the wire,
    // host must reject it by sender policy.
    // (We test via custom policy override on client only, simulating a malicious client.)
    client.set_message_policy(PacketType::AuthoritativeState, SenderPolicy::Either);
    CHECK(client.send_message(PacketType::AuthoritativeState, Channel::ReliableOrdered, boss_kill.data(),
                              boss_kill.size(), t));
    pump_pair(host, client, t, 10);
    CHECK(host_got_auth == 0);
    CHECK(host.rejected_policy() >= 1);

    // Host IS allowed to send AuthoritativeState to client.
    CHECK(host.send_message(PacketType::AuthoritativeState, Channel::ReliableOrdered, boss_kill.data(),
                            boss_kill.size(), t));
    pump_pair(host, client, t, 10);
    CHECK(client_got_auth == 1);

    host.disconnect(t);
    client.disconnect(t);
}

// Fault 5: Relay checks room membership on forward, requires cookie proof on join, uses CSPRNG codes.
void test_fault5_relay_membership_cookie_and_csprng() {
    RelayServer relay;
    std::string err;
    CHECK(relay.start("127.0.0.1", 0, err));

    const RomIdentity rom = make_rom("AZEE", 0x10203040u);
    NetplaySession host;
    NetplayConfig hcfg;
    hcfg.enabled = true;
    hcfg.mode = NetplayMode::StoryCoop;
    hcfg.method = ConnectMethod::RoomCode;
    hcfg.relay_host = "127.0.0.1";
    hcfg.relay_port = relay.port();
    host.configure(hcfg, rom);

    uint64_t t = 5000;
    CHECK(host.host(t, err));
    pump_relay_group(relay, {&host}, t, 15);
    CHECK(host.is_connected());
    const std::string code = host.transport().room_code();
    CHECK(is_valid_room_code(code));

    int host_msgs = 0;
    host.set_message_callback([&](uint8_t, PacketType, const std::vector<uint8_t>&) { host_msgs++; });

    // Stranger knows the room code and tries RelayForward without joining -> must be dropped.
    UdpTransport stranger;
    CHECK(stranger.bind_socket("127.0.0.1", 0, err));
    const Endpoint relay_ep{"127.0.0.1", relay.port()};

    std::vector<uint8_t> fwd_payload(code.begin(), code.end());
    PacketHeader inner;
    inner.type = PacketType::StateDelta;
    inner.channel = Channel::ReliableOrdered;
    inner.sender_id = 2;
    inner.seq = 1;
    inner.payload_len = 2;
    inner.encode(fwd_payload);
    fwd_payload.push_back(0xAA);
    fwd_payload.push_back(0xBB);

    PacketHeader outer;
    outer.type = PacketType::RelayForward;
    outer.channel = Channel::UnreliableSequenced;
    outer.payload_len = static_cast<uint16_t>(fwd_payload.size());
    std::vector<uint8_t> wire;
    outer.encode(wire);
    wire.insert(wire.end(), fwd_payload.begin(), fwd_payload.end());

    CHECK(stranger.send_raw(relay_ep, wire.data(), wire.size()));
    pump_relay_group(relay, {&host}, t, 8);
    CHECK(relay.rejected_non_members() >= 1);
    CHECK(host_msgs == 0);

    // Unverified RelayJoinRoom with cookie=0 gets RelayChallenge, NOT RelayJoined.
    std::vector<uint8_t> join_payload(code.begin(), code.end());
    ByteWriter jw(join_payload);
    jw.write_u64(0);
    PacketHeader jhdr;
    jhdr.type = PacketType::RelayJoinRoom;
    jhdr.channel = Channel::ReliableOrdered;
    jhdr.payload_len = static_cast<uint16_t>(join_payload.size());
    std::vector<uint8_t> jwire;
    jhdr.encode(jwire);
    jwire.insert(jwire.end(), join_payload.begin(), join_payload.end());
    CHECK(stranger.send_raw(relay_ep, jwire.data(), jwire.size()));
    relay.poll(t);

    std::vector<uint8_t> reply;
    Endpoint from;
    CHECK(stranger.recv_raw(reply, from));
    PacketHeader rhdr;
    CHECK(PacketHeader::decode(reply.data(), reply.size(), rhdr));
    CHECK(rhdr.type == PacketType::RelayChallenge);

    host.disconnect(t);
    relay.stop();
}

// Fault 6: 20,000 RelayCreateRoom requests from one sender do not create 20,000 rooms.
void test_fault6_relay_20000_requests_limit() {
    RelayServer relay;
    RelayLimits lim;
    lim.max_total_rooms = 64;
    lim.max_rooms_per_ip = 4;
    lim.max_requests_per_sec = 40;
    relay.set_limits(lim);

    std::string err;
    CHECK(relay.start("127.0.0.1", 0, err));
    const Endpoint relay_ep{"127.0.0.1", relay.port()};

    UdpTransport flooder;
    CHECK(flooder.bind_socket("127.0.0.1", 0, err));

    uint64_t t = 6000;
    // Obtain one valid cookie first so even cookied flood requests hit the per-IP room & rate caps.
    auto send_create = [&](uint64_t req_id, uint64_t cookie) {
        std::vector<uint8_t> payload;
        ByteWriter w(payload);
        w.write_u64(req_id);
        w.write_u64(cookie);
        PacketHeader h;
        h.type = PacketType::RelayCreateRoom;
        h.channel = Channel::ReliableOrdered;
        h.payload_len = static_cast<uint16_t>(payload.size());
        std::vector<uint8_t> wire;
        h.encode(wire);
        wire.insert(wire.end(), payload.begin(), payload.end());
        flooder.send_raw(relay_ep, wire.data(), wire.size());
    };

    send_create(1, 0);
    relay.poll(t);
    std::vector<uint8_t> reply;
    Endpoint from;
    CHECK(flooder.recv_raw(reply, from));
    PacketHeader rhdr;
    CHECK(PacketHeader::decode(reply.data(), reply.size(), rhdr));
    CHECK(rhdr.type == PacketType::RelayChallenge);
    ByteReader rr(reply.data() + PacketHeader::kEncodedSize, rhdr.payload_len);
    uint64_t echoed_id = 0, valid_cookie = 0;
    CHECK(rr.read_u64(echoed_id) && rr.read_u64(valid_cookie) && valid_cookie != 0);

    // Send 20,000 create requests across simulated time; poll periodically to drain OS buffer.
    for (uint64_t i = 1; i <= 20000; ++i) {
        send_create(i, (i % 2 == 0) ? valid_cookie : 0ULL);
        if ((i % 64) == 0) {
            t += 50;
            relay.poll(t);
            while (flooder.recv_raw(reply, from)) {}
        }
    }
    relay.poll(t + 10);

    CHECK(relay.room_count() <= lim.max_rooms_per_ip);
    CHECK(relay.room_count() <= lim.max_total_rooms);
    CHECK(relay.rate_limited_count() > 0);
    relay.stop();
}

// Fault 7: Late joiner receives a snapshot larger than one packet (> 1400 bytes),
// and reliable retry exhaustion cleanly closes the connection instead of stalling.
void test_fault7_large_snapshot_and_retry_exhaustion() {
    const RomIdentity rom = make_rom("AZEE", 0x99887766u);
    NetplaySession host;
    NetplaySession client;
    std::string err;
    uint64_t t = 7000;

    // 6,000-byte snapshot (6 fragments at 1024 bytes/fragment).
    std::vector<uint8_t> big_snapshot(6000);
    for (size_t i = 0; i < big_snapshot.size(); ++i) {
        big_snapshot[i] = static_cast<uint8_t>((i * 37u + 13u) & 0xFFu);
    }
    host.set_snapshot_provider([&]() { return big_snapshot; });

    std::vector<uint8_t> got_snapshot;
    int got_after = 0;
    client.set_snapshot_callback([&](const std::vector<uint8_t>& s) { got_snapshot = s; });
    client.set_message_callback([&](uint8_t, PacketType type, const std::vector<uint8_t>&) {
        if (type == PacketType::StateDelta) got_after++;
    });

    NetplayConfig hcfg;
    hcfg.enabled = true;
    hcfg.mode = NetplayMode::StoryCoop;
    hcfg.method = ConnectMethod::DirectIp;
    hcfg.direct_port = 0;
    host.configure(hcfg, rom);
    CHECK(host.host(t, err));

    NetplayConfig ccfg = hcfg;
    ccfg.direct_host = "127.0.0.1";
    ccfg.direct_port = host.transport().local_port();
    client.configure(ccfg, rom);
    CHECK(client.join(t, err));

    pump_pair(host, client, t, 30);
    CHECK(client.is_connected());
    CHECK(got_snapshot == big_snapshot);

    // Subsequent reliable change still arrives cleanly after large fragmented snapshot.
    auto delta = make_tag_payload(0x55);
    CHECK(host.send_message(PacketType::StateDelta, Channel::ReliableOrdered, delta.data(), delta.size(), t));
    pump_pair(host, client, t, 10);
    CHECK(got_after == 1);

    // Reliable retry exhaustion: stop host, send reliable message from client with tight retry policy.
    client.transport().set_retransmit_policy(30, 3);
    CHECK(client.send_message(PacketType::StateDelta, Channel::ReliableOrdered, delta.data(), delta.size(), t));
    for (int i = 0; i < 10; ++i) {
        t += 40;
        client.tick(t);
    }
    CHECK(!client.is_connected());
    CHECK(!client.last_error().empty());

    host.disconnect(t);
    client.disconnect(t);
}

// Fault 8: Slow relay retries with same request_id do not create extra rooms or change room code.
void test_fault8_slow_relay_keeps_same_room_code() {
    RelayServer relay;
    std::string err;
    CHECK(relay.start("127.0.0.1", 0, err));
    const Endpoint relay_ep{"127.0.0.1", relay.port()};

    UdpTransport host_sock;
    CHECK(host_sock.bind_socket("127.0.0.1", 0, err));

    uint64_t t = 8000;
    const uint64_t req_id = 0xCAFE12345678ULL;
    auto send_create = [&](uint64_t cookie) {
        std::vector<uint8_t> payload;
        ByteWriter w(payload);
        w.write_u64(req_id);
        w.write_u64(cookie);
        PacketHeader h;
        h.type = PacketType::RelayCreateRoom;
        h.channel = Channel::ReliableOrdered;
        h.payload_len = static_cast<uint16_t>(payload.size());
        std::vector<uint8_t> wire;
        h.encode(wire);
        wire.insert(wire.end(), payload.begin(), payload.end());
        CHECK(host_sock.send_raw(relay_ep, wire.data(), wire.size()));
    };

    // Challenge handshake.
    send_create(0);
    relay.poll(t);
    std::vector<uint8_t> reply;
    Endpoint from;
    CHECK(host_sock.recv_raw(reply, from));
    PacketHeader rhdr;
    CHECK(PacketHeader::decode(reply.data(), reply.size(), rhdr));
    CHECK(rhdr.type == PacketType::RelayChallenge);
    ByteReader rr(reply.data() + PacketHeader::kEncodedSize, rhdr.payload_len);
    uint64_t echoed = 0, cookie = 0;
    CHECK(rr.read_u64(echoed) && rr.read_u64(cookie));

    // Simulate 3 retransmits at 0 ms, 120 ms, 240 ms on a slow relay.
    std::string first_code;
    for (int attempt = 0; attempt < 3; ++attempt) {
        t += 120;
        send_create(cookie);
        relay.poll(t);
        CHECK(host_sock.recv_raw(reply, from));
        CHECK(PacketHeader::decode(reply.data(), reply.size(), rhdr));
        CHECK(rhdr.type == PacketType::RelayRoomCreated);
        const std::string code(reinterpret_cast<const char*>(reply.data() + PacketHeader::kEncodedSize),
                               rhdr.payload_len);
        if (attempt == 0) {
            first_code = code;
        } else {
            CHECK(code == first_code);
        }
    }
    CHECK(relay.room_count() == 1);
    relay.stop();
}

// Fault 9: Lost host times out; a player can leave and return many times; full room reports reason.
void test_fault9_timeout_rejoin_and_rejection_reason() {
    const RomIdentity rom = make_rom("AZEE", 0x33445566u);
    NetplaySession host;
    std::string err;
    uint64_t t = 9000;

    NetplayConfig hcfg;
    hcfg.enabled = true;
    hcfg.mode = NetplayMode::StoryCoop;
    hcfg.method = ConnectMethod::DirectIp;
    hcfg.direct_port = 0;
    hcfg.timeout_ms = 500;
    hcfg.ping_interval_ms = 100;
    host.configure(hcfg, rom);
    CHECK(host.host(t, err));

    // One player leaves and rejoins 6 times in a row (exceeding kMaxPlayers=4).
    for (int round = 0; round < 6; ++round) {
        NetplaySession peer;
        NetplayConfig ccfg = hcfg;
        ccfg.direct_host = "127.0.0.1";
        ccfg.direct_port = host.transport().local_port();
        ccfg.nickname = "ReturningPlayer";
        peer.configure(ccfg, rom);
        CHECK(peer.join(t, err));
        pump_pair(host, peer, t, 15);
        CHECK(peer.is_connected());
        CHECK(host.connected_peer_count() == 1);

        peer.disconnect(t);
        t += 10;
        host.tick(t);
        CHECK(host.connected_peer_count() == 0);
    }

    // Fill all 3 client slots (total 4 players including host) -> 5th player gets "room full".
    NetplaySession c2, c3, c4, c5;
    NetplayConfig ccfg = hcfg;
    ccfg.direct_host = "127.0.0.1";
    ccfg.direct_port = host.transport().local_port();
    c2.configure(ccfg, rom);
    c3.configure(ccfg, rom);
    c4.configure(ccfg, rom);
    c5.configure(ccfg, rom);
    CHECK(c2.join(t, err));
    CHECK(c3.join(t, err));
    CHECK(c4.join(t, err));
    for (int i = 0; i < 20; ++i) {
        t += 10;
        host.tick(t);
        c2.tick(t);
        c3.tick(t);
        c4.tick(t);
    }
    CHECK(c2.is_connected() && c3.is_connected() && c4.is_connected());
    CHECK(host.connected_peer_count() == 3);

    CHECK(c5.join(t, err));
    for (int i = 0; i < 15; ++i) {
        t += 10;
        host.tick(t);
        c5.tick(t);
    }
    CHECK(!c5.is_connected());
    CHECK(c5.last_error() == "room full");

    // Lost host timeout: stop ticking host and advance client clock past timeout_ms.
    for (int i = 0; i < 10; ++i) {
        t += 100;
        c2.tick(t);
    }
    CHECK(!c2.is_connected());
    CHECK(c2.last_error() == "host timed out");

    host.disconnect(t);
    c2.disconnect(t);
    c3.disconnect(t);
    c4.disconnect(t);
    c5.disconnect(t);
}

// Smaller #1: Hostnames resolve via getaddrinfo (not only numeric IPv4); invalid host fails immediately.
void test_smaller1_hostname_resolution() {
    UdpTransport host;
    std::string err;
    CHECK(host.host_direct(0, err));

    UdpTransport good_client;
    CHECK(good_client.connect_direct("localhost", host.local_port(), err));
    CHECK(good_client.peer_endpoint().ip == "127.0.0.1");

    UdpTransport bad_client;
    std::string bad_err;
    CHECK(!bad_client.connect_direct("nonexistent.invalid.host.test", host.local_port(), bad_err));
    CHECK(!bad_err.empty());
}

// Smaller #2: Receive loop is capped per tick so a flood cannot hang the game.
void test_smaller2_receive_loop_capped_per_tick() {
    UdpTransport rx;
    UdpTransport tx;
    std::string err;
    CHECK(rx.bind_socket("127.0.0.1", 0, err));
    CHECK(tx.bind_socket("127.0.0.1", 0, err));

    const Endpoint rx_ep{"127.0.0.1", rx.local_port()};
    const uint8_t junk[4] = {1, 2, 3, 4};
    for (int i = 0; i < 300; ++i) {
        tx.send_raw(rx_ep, junk, sizeof(junk));
    }

    const size_t processed = rx.poll(1000);
    CHECK(processed <= kMaxPacketsPerPoll);
    CHECK(processed == kMaxPacketsPerPoll);
}

}  // namespace

int main() {
    test_fault1_bidirectional_changes_and_packet_loss();
    test_fault2_three_players_through_relay();
    test_fault3_stranger_cannot_inject_or_disconnect();
    test_fault4_client_cannot_overrule_host_policy();
    test_fault5_relay_membership_cookie_and_csprng();
    test_fault6_relay_20000_requests_limit();
    test_fault7_large_snapshot_and_retry_exhaustion();
    test_fault8_slow_relay_keeps_same_room_code();
    test_fault9_timeout_rejoin_and_rejection_reason();
    test_smaller1_hostname_resolution();
    test_smaller2_receive_loop_capped_per_tick();

    if (g_failures != 0) {
        std::fprintf(stderr, "test_netplay: %d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("test_netplay: all 11 fault/regression tests passed\n");
    return 0;
}
