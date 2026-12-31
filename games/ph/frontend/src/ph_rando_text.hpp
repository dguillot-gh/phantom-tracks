// The randomizer's item messages (Phantom Hourglass; USA). The game says "You got ..." with the message its table gives
// the item (0x020FFB84: the message file's group << 16 | the message in it), and has only a few message files in memory:
// the hammer's words are in the file of the temple it belongs to. Anywhere else the message is not found, and the
// scene ends at once, without words. Here that file is put into the game's empty record for it, from the player's own ROM
// and in the game's language, just before the item's message is looked up. It lies in port memory, not the game's heap,
// and its record is of a kind (kKind) the game never frees; a file the game itself loads later takes the record over.
// Pure: tests/test_rando_text.cpp. The hook: ph_dialogue.cpp, hooks.txt.
#pragma once

#include <cstdint>
#include <cstring>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace ph::rando_text {

constexpr uint32_t kItemMessages = 0x020FFB84u;  // a word an item
constexpr uint32_t kItemCount = 134;             // (code follows the table)
constexpr uint32_t kMessages = 0x027E0C68u;      // the MessageManager: +0x14 -> BMGGroups (+0 the records, +4 how many)
constexpr uint32_t kRecordSize = 0x1C;           // BMGFileInfo: file, INF1, FLW1, FLI1, DAT1's data, file, s16 kind, s16 group
constexpr uint32_t kKind = 0x7F;
constexpr int kFields = 5;

// Where a message file's sections are, for a record; group -1: not a message file.
struct Layout {
    int group = -1;
    uint32_t at[kFields] = {};  // (0: it has none; the first is the file itself)
};
inline Layout layout(std::span<const uint8_t> f) {
    const auto u32 = [&](size_t a) {
        return a + 4 <= f.size() ? uint32_t(f[a] | f[a + 1] << 8 | f[a + 2] << 16) | uint32_t(f[a + 3]) << 24 : 0u;
    };
    Layout l;
    if (f.size() < 32 || std::memcmp(f.data(), "MESGbmg1", 8) != 0) return l;
    size_t a = 32;
    for (uint32_t i = 0, n = u32(12); i < n && i < 16; i++) {
        const uint32_t tag = u32(a), size = u32(a + 4);
        // (Most of the game's files leave out the end of the last section's padding, up to 32 bytes.)
        const size_t left = f.size() - a;
        if (size < 8 || size > left + (i + 1 == n ? 31 : 0)) return {};
        if (tag == 0x31464E49u && size >= 16) l.at[1] = uint32_t(a), l.group = int(u32(a + 12) & 0xFFFF);  // "INF1"
        else if (tag == 0x31574C46u) l.at[2] = uint32_t(a);                                                // "FLW1"
        else if (tag == 0x31494C46u) l.at[3] = uint32_t(a);                                                // "FLI1"
        else if (tag == 0x31544144u) l.at[4] = uint32_t(a) + 8;                                            // "DAT1"
        a += size;
        if (a >= f.size() && i + 1 < n) return {};
    }
    if (!l.at[1] || !l.at[4]) return {};
    return l;
}

// The ROM's message files by language and group.
struct Texts {
    std::map<std::string, std::map<int, std::vector<uint8_t>>> by_language;

    void add(const std::string& language, std::vector<uint8_t> file) {
        const Layout l = layout(file);
        if (l.group >= 0) by_language[language][l.group] = std::move(file);
    }
    // The language in use: the one whose system file (group 0) is what the game has in memory. `same(file)`.
    template <class Same>
    const std::map<int, std::vector<uint8_t>>* language_of(const Same& same) const {
        for (const auto& [name, files] : by_language)
            if (const auto it = files.find(0); it != files.end() && same(it->second)) return &files;
        return nullptr;
    }
};

}  // namespace ph::rando_text

struct NtrCpu;
extern "C" void ph_rando_item_text(NtrCpu* c);  // (before) an item's message is shown: r0 the item

namespace ph::rando_text {
// Only while the randomizer changes items (for now a test's switch, PH_RANDO_CHEST).
bool wanted();
void set_texts(Texts texts);  // once, before the game starts
}  // namespace ph::rando_text
