#include "netplay_protocol.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <random>

#if defined(_WIN32)
#include <windows.h>
#include <bcrypt.h>
#if defined(_MSC_VER)
#pragma comment(lib, "bcrypt.lib")
#endif
#elif defined(__linux__) || defined(__ANDROID__)
#include <fcntl.h>
#include <sys/random.h>
#include <unistd.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace ntr::netplay {

ColorRgb tunic_rgb(TunicColor color) {
    switch (color) {
        case TunicColor::Green: return {0.22f, 0.72f, 0.28f};
        case TunicColor::Red: return {0.86f, 0.24f, 0.22f};
        case TunicColor::Blue: return {0.22f, 0.48f, 0.90f};
        case TunicColor::Purple: return {0.62f, 0.28f, 0.84f};
        case TunicColor::Gold: return {0.92f, 0.76f, 0.20f};
        case TunicColor::Shadow: return {0.18f, 0.20f, 0.24f};
    }
    return {0.22f, 0.72f, 0.28f};
}

bool fill_secure_random(uint8_t* dst, size_t len) {
    if (!dst || len == 0) return false;
#if defined(_WIN32)
    if (BCryptGenRandom(nullptr, dst, static_cast<ULONG>(len), BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0) {
        return true;
    }
#elif defined(__linux__) || defined(__ANDROID__)
    size_t got = 0;
    while (got < len) {
        const ssize_t n = getrandom(dst + got, len - got, 0);
        if (n > 0) {
            got += static_cast<size_t>(n);
        } else {
            break;
        }
    }
    if (got == len) return true;
    int fd = open("/dev/urandom", O_RDONLY);
    if (fd >= 0) {
        got = 0;
        while (got < len) {
            const ssize_t n = read(fd, dst + got, len - got);
            if (n <= 0) break;
            got += static_cast<size_t>(n);
        }
        close(fd);
        if (got == len) return true;
    }
#else
    int fd = open("/dev/urandom", O_RDONLY);
    if (fd >= 0) {
        size_t got = 0;
        while (got < len) {
            const ssize_t n = read(fd, dst + got, len - got);
            if (n <= 0) break;
            got += static_cast<size_t>(n);
        }
        close(fd);
        if (got == len) return true;
    }
#endif
    std::random_device rd;
    for (size_t i = 0; i < len; ++i) {
        dst[i] = static_cast<uint8_t>(rd() & 0xFFu);
    }
    return true;
}

uint64_t secure_random_u64() {
    uint64_t v = 0;
    fill_secure_random(reinterpret_cast<uint8_t*>(&v), sizeof(v));
    return v;
}

uint32_t secure_random_u32_nonzero() {
    uint32_t v = 0;
    while (v == 0) {
        fill_secure_random(reinterpret_cast<uint8_t*>(&v), sizeof(v));
    }
    return v;
}

void ByteWriter::write_u8(uint8_t v) { out_.push_back(v); }

void ByteWriter::write_u16(uint16_t v) {
    out_.push_back(static_cast<uint8_t>(v & 0xFFu));
    out_.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
}

void ByteWriter::write_u32(uint32_t v) {
    out_.push_back(static_cast<uint8_t>(v & 0xFFu));
    out_.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    out_.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    out_.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
}

void ByteWriter::write_u64(uint64_t v) {
    for (int i = 0; i < 8; ++i) {
        out_.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xFFu));
    }
}

void ByteWriter::write_f32(float v) {
    uint32_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    write_u32(bits);
}

void ByteWriter::write_bytes(const uint8_t* data, size_t len) {
    if (len == 0 || !data) return;
    out_.insert(out_.end(), data, data + len);
}

void ByteWriter::write_string(const std::string& s, size_t max_len) {
    const size_t n = std::min(s.size(), max_len);
    write_u8(static_cast<uint8_t>(n));
    write_bytes(reinterpret_cast<const uint8_t*>(s.data()), n);
}

bool ByteReader::read_u8(uint8_t& v) {
    if (remaining() < 1) return false;
    v = data_[pos_++];
    return true;
}

bool ByteReader::read_u16(uint16_t& v) {
    if (remaining() < 2) return false;
    v = static_cast<uint16_t>(data_[pos_]) | (static_cast<uint16_t>(data_[pos_ + 1]) << 8);
    pos_ += 2;
    return true;
}

bool ByteReader::read_u32(uint32_t& v) {
    if (remaining() < 4) return false;
    v = static_cast<uint32_t>(data_[pos_]) | (static_cast<uint32_t>(data_[pos_ + 1]) << 8) |
        (static_cast<uint32_t>(data_[pos_ + 2]) << 16) | (static_cast<uint32_t>(data_[pos_ + 3]) << 24);
    pos_ += 4;
    return true;
}

bool ByteReader::read_u64(uint64_t& v) {
    if (remaining() < 8) return false;
    v = 0;
    for (int i = 0; i < 8; ++i) {
        v |= static_cast<uint64_t>(data_[pos_ + i]) << (i * 8);
    }
    pos_ += 8;
    return true;
}

bool ByteReader::read_f32(float& v) {
    uint32_t bits = 0;
    if (!read_u32(bits)) return false;
    std::memcpy(&v, &bits, sizeof(v));
    return true;
}

bool ByteReader::read_bytes(uint8_t* dst, size_t len) {
    if (remaining() < len) return false;
    if (len > 0 && dst) {
        std::memcpy(dst, data_ + pos_, len);
    }
    pos_ += len;
    return true;
}

bool ByteReader::read_string(std::string& s, size_t max_len) {
    uint8_t n = 0;
    if (!read_u8(n)) return false;
    if (n > max_len || remaining() < n) return false;
    s.assign(reinterpret_cast<const char*>(data_ + pos_), n);
    pos_ += n;
    return true;
}

void PacketHeader::encode(std::vector<uint8_t>& out) const {
    ByteWriter w(out);
    w.write_u32(magic);
    w.write_u16(version);
    w.write_u8(static_cast<uint8_t>(type));
    w.write_u8(static_cast<uint8_t>(channel));
    w.write_u8(sender_id);
    w.write_u8(flags);
    w.write_u16(payload_len);
    w.write_u32(seq);
    w.write_u32(sender_nonce);
    w.write_u32(target_nonce);
    w.write_u64(session_token);
}

bool PacketHeader::decode(const uint8_t* data, size_t size, PacketHeader& out) {
    if (!data || size < kEncodedSize) return false;
    ByteReader r(data, size);
    uint8_t type_raw = 0;
    uint8_t ch_raw = 0;
    if (!r.read_u32(out.magic) || out.magic != kProtocolMagic) return false;
    if (!r.read_u16(out.version) || out.version != kProtocolVersion) return false;
    if (!r.read_u8(type_raw)) return false;
    if (!r.read_u8(ch_raw)) return false;
    if (!r.read_u8(out.sender_id)) return false;
    if (!r.read_u8(out.flags)) return false;
    if (!r.read_u16(out.payload_len)) return false;
    if (!r.read_u32(out.seq)) return false;
    if (!r.read_u32(out.sender_nonce)) return false;
    if (!r.read_u32(out.target_nonce)) return false;
    if (!r.read_u64(out.session_token)) return false;
    if (kEncodedSize + out.payload_len > size) return false;
    out.type = static_cast<PacketType>(type_raw);
    out.channel = static_cast<Channel>(ch_raw);
    return true;
}

bool RomIdentity::matches(const RomIdentity& other) const {
    return std::strncmp(game_code, other.game_code, 4) == 0 && crc32 == other.crc32 &&
           std::memcmp(sha1_prefix, other.sha1_prefix, sizeof(sha1_prefix)) == 0;
}

void RomIdentity::encode(ByteWriter& w) const {
    w.write_bytes(reinterpret_cast<const uint8_t*>(game_code), 4);
    w.write_u32(crc32);
    w.write_bytes(sha1_prefix, sizeof(sha1_prefix));
}

bool RomIdentity::decode(ByteReader& r) {
    if (!r.read_bytes(reinterpret_cast<uint8_t*>(game_code), 4)) return false;
    game_code[4] = '\0';
    if (!r.read_u32(crc32)) return false;
    if (!r.read_bytes(sha1_prefix, sizeof(sha1_prefix))) return false;
    return true;
}

void PlayerInfo::encode(ByteWriter& w) const {
    w.write_u8(id);
    w.write_string(nickname, kMaxNicknameLength);
    w.write_u8(static_cast<uint8_t>(tunic));
    w.write_u32(ping_ms);
    w.write_u32(jitter_ms);
    rom.encode(w);
}

bool PlayerInfo::decode(ByteReader& r) {
    uint8_t tunic_raw = 0;
    if (!r.read_u8(id)) return false;
    if (!r.read_string(nickname, kMaxNicknameLength)) return false;
    if (!r.read_u8(tunic_raw)) return false;
    if (!r.read_u32(ping_ms)) return false;
    if (!r.read_u32(jitter_ms)) return false;
    if (!rom.decode(r)) return false;
    tunic = static_cast<TunicColor>(tunic_raw);
    return true;
}

void HelloPacket::encode(std::vector<uint8_t>& out) const {
    ByteWriter w(out);
    w.write_u8(static_cast<uint8_t>(mode));
    player.encode(w);
}

bool HelloPacket::decode(const uint8_t* data, size_t size, HelloPacket& out) {
    ByteReader r(data, size);
    uint8_t mode_raw = 0;
    if (!r.read_u8(mode_raw)) return false;
    out.mode = static_cast<NetplayMode>(mode_raw);
    return out.player.decode(r);
}

void WelcomePacket::encode(std::vector<uint8_t>& out) const {
    ByteWriter w(out);
    w.write_u8(assigned_player_id);
    w.write_u8(accepted ? 1 : 0);
    w.write_u8(rom_mismatch ? 1 : 0);
    w.write_u32(target_nonce);
    w.write_u32(host_nonce);
    w.write_u64(session_token);
    w.write_string(message, 128);
    const uint8_t count = static_cast<uint8_t>(std::min<size_t>(players.size(), kMaxPlayers));
    w.write_u8(count);
    for (size_t i = 0; i < count; ++i) {
        players[i].encode(w);
    }
}

bool WelcomePacket::decode(const uint8_t* data, size_t size, WelcomePacket& out) {
    ByteReader r(data, size);
    uint8_t accepted_raw = 0;
    uint8_t mismatch_raw = 0;
    uint8_t count = 0;
    if (!r.read_u8(out.assigned_player_id)) return false;
    if (!r.read_u8(accepted_raw)) return false;
    if (!r.read_u8(mismatch_raw)) return false;
    if (!r.read_u32(out.target_nonce)) return false;
    if (!r.read_u32(out.host_nonce)) return false;
    if (!r.read_u64(out.session_token)) return false;
    if (!r.read_string(out.message, 128)) return false;
    if (!r.read_u8(count) || count > kMaxPlayers) return false;
    out.accepted = accepted_raw != 0;
    out.rom_mismatch = mismatch_raw != 0;
    out.players.clear();
    out.players.reserve(count);
    for (uint8_t i = 0; i < count; ++i) {
        PlayerInfo p;
        if (!p.decode(r)) return false;
        out.players.push_back(std::move(p));
    }
    return true;
}

bool is_valid_room_code(const std::string& code) {
    if (code.size() != kRoomCodeLength) return false;
    for (unsigned char c : code) {
        if (!std::isalnum(c)) return false;
    }
    return true;
}

std::string normalize_room_code(const std::string& code) {
    std::string out;
    out.reserve(kRoomCodeLength);
    for (unsigned char c : code) {
        if (std::isalnum(c)) {
            out.push_back(static_cast<char>(std::toupper(c)));
            if (out.size() == kRoomCodeLength) break;
        }
    }
    return out;
}

std::string generate_secure_room_code() {
    static constexpr char kAlphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";  // 32 symbols, no 0/O/1/I
    uint8_t raw[kRoomCodeLength] = {};
    fill_secure_random(raw, sizeof(raw));
    std::string out;
    out.reserve(kRoomCodeLength);
    for (size_t i = 0; i < kRoomCodeLength; ++i) {
        out.push_back(kAlphabet[raw[i] & 31u]);  // Uniform across 32 symbols (no modulo bias)
    }
    return out;
}

}  // namespace ntr::netplay
