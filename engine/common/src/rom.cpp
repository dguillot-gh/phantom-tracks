#include "ntr/rom.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>

namespace ntr {

namespace {
constexpr uint32_t kNitroCode0 = 0xDEC00621;  // bytes 21 06 C0 DE
constexpr uint32_t kNitroCode1 = 0x2106C0DE;  // bytes DE C0 06 21
constexpr uint32_t kMaxRomSize = 512u * 1024 * 1024;

std::string fixed_string(const uint8_t* p, size_t n) {
    std::string s(reinterpret_cast<const char*>(p), n);
    s.erase(s.find_last_not_of('\0') + 1);
    return s;
}

uint32_t rd32(std::span<const uint8_t> b, size_t off) {
    uint32_t v;
    std::memcpy(&v, b.data() + off, 4);
    return v;
}
}  // namespace

Rom Rom::open(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) throw RomError("cannot open " + path.string());
    auto size = static_cast<uint64_t>(f.tellg());
    if (size < 0x200 || size > kMaxRomSize) throw RomError("file size is not plausible for a DS ROM");
    std::vector<uint8_t> bytes(size);
    f.seekg(0);
    f.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));
    if (!f) throw RomError("failed to read " + path.string());
    return from_bytes(std::move(bytes));
}

Rom Rom::from_bytes(std::vector<uint8_t> bytes) {
    Rom rom;
    rom.data_ = std::move(bytes);
    rom.parse();
    return rom;
}

uint32_t Rom::u32(uint32_t off) const {
    if (uint64_t(off) + 4 > data_.size()) throw RomError("read past end of ROM");
    return rd32(data_, off);
}

uint16_t Rom::u16(uint32_t off) const {
    if (uint64_t(off) + 2 > data_.size()) throw RomError("read past end of ROM");
    return uint16_t(data_[off] | (data_[off + 1] << 8));
}

std::span<const uint8_t> Rom::slice(uint32_t off, uint32_t size) const {
    if (uint64_t(off) + size > data_.size()) throw RomError("region past end of ROM");
    return std::span<const uint8_t>(data_).subspan(off, size);
}

void Rom::parse() {
    if (data_.size() < 0x200) throw RomError("not a DS ROM (too small)");
    const uint8_t* h = data_.data();
    if (u16(0x15C) != 0xCF56) throw RomError("not a DS ROM (Nintendo logo checksum missing)");

    header_.title = fixed_string(h, 12);
    header_.game_code = fixed_string(h + 0x0C, 4);
    header_.maker_code = fixed_string(h + 0x10, 2);
    header_.unit_code = h[0x12];
    header_.device_capacity = h[0x14];
    header_.rom_version = h[0x1E];
    header_.arm9_rom_offset = u32(0x20);
    header_.arm9_entry = u32(0x24);
    header_.arm9_ram_addr = u32(0x28);
    header_.arm9_size = u32(0x2C);
    header_.arm7_rom_offset = u32(0x30);
    header_.arm7_entry = u32(0x34);
    header_.arm7_ram_addr = u32(0x38);
    header_.arm7_size = u32(0x3C);
    header_.fnt_offset = u32(0x40);
    header_.fnt_size = u32(0x44);
    header_.fat_offset = u32(0x48);
    header_.fat_size = u32(0x4C);
    header_.ovt9_offset = u32(0x50);
    header_.ovt9_size = u32(0x54);
    header_.ovt7_offset = u32(0x58);
    header_.ovt7_size = u32(0x5C);
    header_.banner_offset = u32(0x68);
    header_.rom_used_size = u32(0x80);
    header_.header_crc = u16(0x15E);

    for (uint32_t i = 0; i < header_.ovt9_size / 32; i++) {
        uint32_t o = header_.ovt9_offset + i * 32;
        OverlayEntry e;
        e.id = u32(o);
        e.ram_addr = u32(o + 4);
        e.ram_size = u32(o + 8);
        e.bss_size = u32(o + 12);
        e.sinit_start = u32(o + 16);
        e.sinit_end = u32(o + 20);
        e.file_id = u32(o + 24);
        e.flags = u32(o + 28);
        overlays9_.push_back(e);
    }

    if (header_.fnt_size) parse_fnt(0xF000, "", 0);
}

void Rom::parse_fnt(uint32_t dir_id, const std::string& prefix, int depth) {
    if (depth > 32) throw RomError("NitroFS: directory nesting too deep");
    uint32_t base = header_.fnt_offset + (dir_id & 0xFFF) * 8;
    uint32_t pos = header_.fnt_offset + u32(base);
    uint16_t file_id = u16(base + 4);
    const uint32_t fnt_end = header_.fnt_offset + header_.fnt_size;

    while (pos < fnt_end) {
        uint8_t type = data_[pos++];
        if (type == 0) break;
        uint32_t len = type & 0x7F;
        std::string name(reinterpret_cast<const char*>(slice(pos, len).data()), len);
        pos += len;
        if (type & 0x80) {
            uint16_t sub = u16(pos);
            pos += 2;
            parse_fnt(sub, prefix + name + "/", depth + 1);
        } else {
            uint32_t start = u32(header_.fat_offset + file_id * 8);
            uint32_t end = u32(header_.fat_offset + file_id * 8 + 4);
            files_.push_back({prefix + name, file_id, start, end - start});
            file_id++;
        }
    }
}

Sha1Digest Rom::sha1() const { return ntr::sha1(data_); }

std::span<const uint8_t> Rom::fat_file(uint32_t id) const {
    if (id >= fat_count()) throw RomError("FAT id out of range");
    uint32_t start = u32(header_.fat_offset + id * 8);
    uint32_t end = u32(header_.fat_offset + id * 8 + 4);
    if (end < start) throw RomError("FAT entry has negative size");
    return slice(start, end - start);
}

std::optional<NitroFile> Rom::find_file(std::string_view path) const {
    for (const NitroFile& f : files_)
        if (f.path == path) return f;
    return std::nullopt;
}

namespace {
constexpr uint32_t kDecryptedMark = 0xE7FFDEFF;  // twice at the start of a decrypted secure area
// SoftReset, WaitByLoop, IntrWait, VBlankIntrWait, Halt, Div, Mod, CpuSet, CpuFastSet, Sqrt, GetCRC16, IsDebugger,
// BitUnPack, LZ77 (8 bit), LZ77 (callback, 16 bit), Huffman (callback), RL (8 bit), RL (callback, 16 bit)
constexpr std::array<uint8_t, 18> kSecureAreaSwi = {0x00, 0x03, 0x04, 0x05, 0x06, 0x09, 0x09, 0x0B, 0x0C,
                                                    0x0D, 0x0E, 0x0F, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15};
constexpr size_t kIntrWait = 2, kVBlankIntrWait = 3, kMod = 6;
}  // namespace

bool secure_area_encrypted(std::span<const uint8_t> rom) {
    if (rom.size() < 0x200) return false;
    const uint32_t at = rd32(rom, 0x20);  // the ARM9 program
    if (at < 0x4000 || at >= 0x8000 || rom.size() < at + kSecureAreaSize) return false;
    return rd32(rom, at) != kDecryptedMark || rd32(rom, at + 4) != kDecryptedMark;
}

void write_secure_area(std::span<uint8_t> area, const SecureAreaCalls& calls) {
    if (area.size() < kSecureAreaSize) return;
    const auto put16 = [&](size_t at, uint16_t v) {
        if (at + 2 <= kSecureAreaSize) area[at] = uint8_t(v), area[at + 1] = uint8_t(v >> 8);
    };
    for (size_t at = 0; at < kSecureAreaSize; at += 2) put16(at, 0xDEFF);  // (undefined: nothing runs it)
    put16(2, 0xE7FF), put16(6, 0xE7FF);
    for (size_t i = 0; i < calls.swi.size(); i++) {
        size_t at = calls.swi[i];
        if (i == kIntrWait || i == kVBlankIntrWait) put16(at - 2, 0x2200);  // movs r2, #0
        put16(at, uint16_t(0xDF00 | kSecureAreaSwi[i]));                    // swi n
        if (i == kMod) put16(at += 2, 0x1C08);                              // adds r0, r1, #0 (Div's remainder)
        put16(at + 2, 0x4770);                                              // bx lr
    }
}

bool rebuild_secure_area(std::span<uint8_t> rom) {
    if (!secure_area_encrypted(rom)) return false;
    const KnownRom* known = find_known_rom(std::span<const uint8_t>(rom));
    if (!known || !known->secure_calls) return false;
    write_secure_area(rom.subspan(rd32(rom, 0x20), kSecureAreaSize), *known->secure_calls);
    return true;
}

Arm9Image Rom::load_arm9() const {
    return load_static(header_.arm9_rom_offset, header_.arm9_size, header_.arm9_ram_addr, header_.arm9_entry, "ARM9");
}

Arm9Image Rom::load_arm7() const {
    return load_static(header_.arm7_rom_offset, header_.arm7_size, header_.arm7_ram_addr, header_.arm7_entry, "ARM7");
}

namespace {

// NitroSDK's ARM7 startup code has the same module params (autoload list, its end, autoload data, bss start and end) but
// no "nitrocode" pair after them, so they are found by what they must describe: a list of whole 12-byte entries inside
// the image, right after the data the entries add up to. Returns the offset, or 0.
size_t find_plain_params(std::span<const uint8_t> raw, uint32_t ram_addr) {
    const uint64_t end = uint64_t(ram_addr) + raw.size();
    auto inside = [&](uint32_t a) { return a >= ram_addr && a <= end && !(a & 3); };
    for (size_t off = 4; off + 0x14 <= std::min<size_t>(raw.size(), 0x1000); off += 4) {
        const uint32_t list = rd32(raw, off), list_end = rd32(raw, off + 4), start = rd32(raw, off + 8);
        if (!inside(list) || !inside(list_end) || !inside(start) || start >= list || list_end <= list) continue;
        if ((list_end - list) % 12 || rd32(raw, off + 0x0C) > rd32(raw, off + 0x10)) continue;
        uint64_t total = 0;
        bool ok = true;
        for (uint32_t e = list; e < list_end && ok; e += 12) {
            const uint32_t run = rd32(raw, e - ram_addr);
            ok = run >= 0x02000000u && run < 0x04000000u;
            total += rd32(raw, e - ram_addr + 4);
        }
        if (ok && start + total == list) return off;
    }
    return 0;
}

}  // namespace

// The ARM9 and ARM7 binaries share the SDK's layout: module params (found by the "nitrocode" pair where there is one),
// an optional BLZ-compressed static part, and autoload blocks copied to their run addresses by the startup code.
Arm9Image Rom::load_static(uint32_t rom_offset, uint32_t size, uint32_t ram_addr, uint32_t entry, const char* what) const {
    Arm9Image img;
    img.ram_addr = ram_addr;
    img.entry = entry;
    auto raw = slice(rom_offset, size);
    std::vector<uint8_t> rebuilt;  // (the ARM9 program with its secure area written anew)
    if (rom_offset == header_.arm9_rom_offset && raw.size() >= kSecureAreaSize && secure_area_encrypted(data_))
        if (const KnownRom* known = find_known_rom(std::span<const uint8_t>(data_)); known && known->secure_calls) {
            rebuilt.assign(raw.begin(), raw.end());
            write_secure_area(rebuilt, *known->secure_calls);
            raw = rebuilt;
        }

    // Locate the module params by the "nitrocode" pair that follows them.
    const size_t search_end = std::min<size_t>(raw.size(), 0x4000);
    size_t found = 0;
    for (size_t off = 0x1C; off + 8 <= search_end; off += 4) {
        if (rd32(raw, off) == kNitroCode0 && rd32(raw, off + 4) == kNitroCode1) {
            found = off - 0x1C;
            break;
        }
    }
    const bool plain = !found && (found = find_plain_params(raw, ram_addr)) != 0;
    if (!found) throw RomError(std::string(what) + " module params not found");
    Arm9ModuleParams& p = img.params;
    p.offset = uint32_t(found);
    p.autoload_list = rd32(raw, found + 0x00);
    p.autoload_list_end = rd32(raw, found + 0x04);
    p.autoload_start = rd32(raw, found + 0x08);
    p.bss_start = rd32(raw, found + 0x0C);
    p.bss_end = rd32(raw, found + 0x10);
    if (!plain) {  // (the short form ends at the bss)
        p.compressed_static_end = rd32(raw, found + 0x14);
        p.sdk_version = rd32(raw, found + 0x18);
    }

    if (p.compressed_static_end) {
        uint32_t clen = p.compressed_static_end - img.ram_addr;
        if (clen > raw.size()) throw RomError(std::string(what) + " compressed size exceeds binary");
        img.static_image = blz_decompress(raw.first(clen));
        img.static_image.insert(img.static_image.end(), raw.begin() + clen, raw.end());
    } else {
        img.static_image.assign(raw.begin(), raw.end());
    }

    auto in_image = [&](uint32_t addr, uint32_t sz) {
        return addr >= img.ram_addr && uint64_t(addr - img.ram_addr) + sz <= img.static_image.size();
    };
    if (!in_image(p.autoload_list, p.autoload_list_end - p.autoload_list))
        throw RomError(std::string(what) + " autoload list outside image");

    // TWL SDK (DSi-enhanced/exclusive titles, header unit code bit 1) lists autoloads as 16-byte entries
    // {run address, size, static initialiser list, bss size}; NitroSDK as 12-byte {run address, size, bss size}.
    const bool twl = (header_.unit_code & 0x02) != 0;
    const uint32_t entry_size = twl ? 16 : 12;
    uint32_t data_addr = p.autoload_start;
    for (uint32_t e = p.autoload_list; e < p.autoload_list_end; e += entry_size) {
        uint32_t off = e - img.ram_addr;
        Autoload a;
        a.run_addr = rd32(img.static_image, off);
        a.size = rd32(img.static_image, off + 4);
        a.bss_size = rd32(img.static_image, off + (twl ? 12 : 8));
        if (!in_image(data_addr, a.size)) throw RomError(std::string(what) + " autoload data outside image");
        auto src = img.static_image.begin() + (data_addr - img.ram_addr);
        a.data.assign(src, src + a.size);
        data_addr += a.size;
        img.autoloads.push_back(std::move(a));
    }
    return img;
}

Overlay Rom::load_overlay9(uint32_t index) const {
    if (index >= overlays9_.size()) throw RomError("overlay index out of range");
    Overlay ov;
    ov.entry = overlays9_[index];
    auto raw = fat_file(ov.entry.file_id);
    if (ov.entry.compressed()) {
        uint32_t clen = ov.entry.flags & 0xFFFFFF;
        if (clen > raw.size()) throw RomError("overlay compressed size exceeds file");
        ov.data = blz_decompress(raw.first(clen));
    } else {
        ov.data.assign(raw.begin(), raw.end());
    }
    if (ov.data.size() < ov.entry.ram_size) throw RomError("overlay smaller than its declared size");
    ov.data.resize(ov.entry.ram_size);
    return ov;
}

std::span<const uint8_t> Rom::arm7_binary() const {
    return slice(header_.arm7_rom_offset, header_.arm7_size);
}

}  // namespace ntr
