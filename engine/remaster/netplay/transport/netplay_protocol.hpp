#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ntr::netplay {

inline constexpr uint32_t kProtocolMagic = 0x50544E50u;  // "PTNP"
inline constexpr uint16_t kProtocolVersion = 2;
inline constexpr size_t kMaxPacketSize = 1400;         // Safe below standard Ethernet MTU
inline constexpr size_t kMaxFragmentPayload = 1024;    // Per-fragment payload budget
inline constexpr size_t kMaxMessageSize = 256 * 1024;  // Max reassembled reliable message (256 KiB)
inline constexpr size_t kRoomCodeLength = 6;
inline constexpr size_t kMaxNicknameLength = 24;
inline constexpr uint8_t kMaxPlayers = 4;

enum class NetplayMode : uint8_t {
    Off = 0,
    StoryCoop = 1,
    DsBattle = 2,
};

enum class Channel : uint8_t {
    ReliableOrdered = 0,
    UnreliableSequenced = 1,
};

enum class PacketType : uint8_t {
    // Control / Transport
    Ping = 1,
    Pong = 2,
    Ack = 3,
    Disconnect = 4,
    Fragment = 5,

    // Lobby / Handshake
    Hello = 10,
    Welcome = 11,
    PlayerJoin = 12,
    PlayerLeave = 13,
    RomMismatchWarning = 14,

    // Relay signaling
    RelayCreateRoom = 20,
    RelayRoomCreated = 21,
    RelayJoinRoom = 22,
    RelayJoined = 23,
    RelayError = 24,
    RelayForward = 25,
    RelayHeartbeat = 26,
    RelayChallenge = 27,

    // Generic authenticated session messages (with per-type sender rules)
    StateSnapshot = 40,       // HostOnly (supports fragmentation > 1400 bytes)
    StateDelta = 41,          // Either
    AuthoritativeState = 42,  // HostOnly (clients cannot overrule host)
    ClientInput = 43,         // ClientOnly
    UnreliableUpdate = 50,    // Either
};

enum class SenderPolicy : uint8_t {
    HostOnly = 0,
    ClientOnly = 1,
    Either = 2,
};

enum class TunicColor : uint8_t {
    Green = 0,
    Red = 1,
    Blue = 2,
    Purple = 3,
    Gold = 4,
    Shadow = 5,
};

struct ColorRgb {
    float r;
    float g;
    float b;
};

ColorRgb tunic_rgb(TunicColor color);

// OS-backed cryptographically secure random bytes (BCryptGenRandom / getrandom / /dev/urandom).
bool fill_secure_random(uint8_t* dst, size_t len);
uint64_t secure_random_u64();
uint32_t secure_random_u32_nonzero();

// Safe little-endian binary reader/writer for wire framing.
class ByteWriter {
public:
    explicit ByteWriter(std::vector<uint8_t>& out) : out_(out) {}

    void write_u8(uint8_t v);
    void write_u16(uint16_t v);
    void write_u32(uint32_t v);
    void write_u64(uint64_t v);
    void write_f32(float v);
    void write_bytes(const uint8_t* data, size_t len);
    void write_string(const std::string& s, size_t max_len);

private:
    std::vector<uint8_t>& out_;
};

class ByteReader {
public:
    ByteReader(const uint8_t* data, size_t size) : data_(data), size_(size) {}

    bool read_u8(uint8_t& v);
    bool read_u16(uint16_t& v);
    bool read_u32(uint32_t& v);
    bool read_u64(uint64_t& v);
    bool read_f32(float& v);
    bool read_bytes(uint8_t* dst, size_t len);
    bool read_string(std::string& s, size_t max_len);

    size_t remaining() const { return size_ - pos_; }
    const uint8_t* cursor() const { return data_ + pos_; }
    size_t offset() const { return pos_; }

private:
    const uint8_t* data_;
    size_t size_;
    size_t pos_ = 0;
};

struct PacketHeader {
    uint32_t magic = kProtocolMagic;
    uint16_t version = kProtocolVersion;
    PacketType type = PacketType::Ping;
    Channel channel = Channel::ReliableOrdered;
    uint8_t sender_id = 0;       // 0 = unassigned newcomer, 1 = host, 2..4 = clients
    uint8_t flags = 0;           // bit 0: needs_ack
    uint16_t payload_len = 0;
    uint32_t seq = 0;            // 0 for Ack and stateless relay control
    uint32_t sender_nonce = 0;   // Random per-instance ID (disambiguates peers behind relay)
    uint32_t target_nonce = 0;   // 0 = any/broadcast, else specific recipient instance ID
    uint64_t session_token = 0;  // Random 64-bit token assigned by host in Welcome

    static constexpr size_t kEncodedSize = 32;

    void encode(std::vector<uint8_t>& out) const;
    static bool decode(const uint8_t* data, size_t size, PacketHeader& out);
};

struct RomIdentity {
    char game_code[5] = {'\0', '\0', '\0', '\0', '\0'};  // e.g. "AZEE", "BKIE"
    uint32_t crc32 = 0;
    uint8_t sha1_prefix[8] = {};

    bool matches(const RomIdentity& other) const;
    void encode(ByteWriter& w) const;
    bool decode(ByteReader& r);
};

struct PlayerInfo {
    uint8_t id = 0;
    std::string nickname;
    TunicColor tunic = TunicColor::Green;
    uint32_t ping_ms = 0;
    uint32_t jitter_ms = 0;
    RomIdentity rom;

    void encode(ByteWriter& w) const;
    bool decode(ByteReader& r);
};

struct HelloPacket {
    NetplayMode mode = NetplayMode::Off;
    PlayerInfo player;

    void encode(std::vector<uint8_t>& out) const;
    static bool decode(const uint8_t* data, size_t size, HelloPacket& out);
};

struct WelcomePacket {
    uint8_t assigned_player_id = 0;
    bool accepted = false;
    bool rom_mismatch = false;
    uint32_t target_nonce = 0;
    uint32_t host_nonce = 0;
    uint64_t session_token = 0;
    std::string message;
    std::vector<PlayerInfo> players;

    void encode(std::vector<uint8_t>& out) const;
    static bool decode(const uint8_t* data, size_t size, WelcomePacket& out);
};

bool is_valid_room_code(const std::string& code);
std::string normalize_room_code(const std::string& code);
std::string generate_secure_room_code();

}  // namespace ntr::netplay
