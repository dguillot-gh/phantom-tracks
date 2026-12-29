// Unit tests for the Sound Test feature:
// 1. Track lists for PH (45) and ST (75): no duplicate sequence numbers, every number exists
//    in a synthetic SDAT archive built in the test (and missing numbers are caught).
// 2. Player state machine: play, stop, next wrapping at the end of the list, prev wrapping at 0,
//    switching to Enhanced while it is still being made (Original keeps playing), and leaving
//    the page while Enhanced is still being made (late completion ignored).
// 3. Favourites: saved, read back, unknown numbers and duplicates ignored, toggle behaviour.
// 4. Plain song labels ("Song 23") and seamless Original <-> Enhanced seek mapping.
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "launcher_tracks.hpp"
#include "launcher_ux_logic.hpp"
#include "music/sound_archive.h"
#include "sound_test_logic.hpp"

namespace {

void put_u16(std::vector<uint8_t>& b, size_t at, uint16_t v) {
    b[at] = uint8_t(v & 0xFF);
    b[at + 1] = uint8_t((v >> 8) & 0xFF);
}

void put_u32(std::vector<uint8_t>& b, size_t at, uint32_t v) {
    b[at] = uint8_t(v & 0xFF);
    b[at + 1] = uint8_t((v >> 8) & 0xFF);
    b[at + 2] = uint8_t((v >> 16) & 0xFF);
    b[at + 3] = uint8_t((v >> 24) & 0xFF);
}

// Builds a minimal valid NDS ROM containing an SDAT sound archive whose Sequence table
// holds records for every sequence number in `present_seqs` (with valid SSEQ payloads).
std::vector<uint8_t> make_synthetic_sdat_rom(const std::vector<int>& present_seqs, const char code[4]) {
    int max_seq = 0;
    for (int n : present_seqs) max_seq = std::max(max_seq, n);
    const uint32_t seq_count = uint32_t(max_seq + 1);

    // Build INFO block:
    //   0x00..0x07: "INFO" + size
    //   0x08..0x27: 8 record-list offsets (kind 0 = Sequence at 0x08)
    //   0x28: sequence list: count (4 bytes) + seq_count * 4-byte offsets
    //   then 12-byte sequence records (file_id u16, flags u16, bank u16, volume u8, ...)
    const uint32_t seq_list_off = 0x28;
    const uint32_t records_off = seq_list_off + 4 + seq_count * 4;
    const uint32_t info_size = records_off + uint32_t(present_seqs.size()) * 12;
    std::vector<uint8_t> info(info_size, 0);
    std::memcpy(info.data(), "INFO", 4);
    put_u32(info, 4, info_size);
    put_u32(info, 8, seq_list_off);
    put_u32(info, seq_list_off, seq_count);
    for (size_t i = 0; i < present_seqs.size(); i++) {
        const uint32_t rec_off = records_off + uint32_t(i) * 12;
        put_u32(info, seq_list_off + 4 + uint32_t(present_seqs[i]) * 4, rec_off);
        put_u16(info, rec_off, uint16_t(i));  // file id = i
        info[rec_off + 6] = 100;              // volume
    }

    // Build FAT block inside SDAT: 12-byte header + N * 16-byte entries
    const uint32_t sdat_header_size = 0x40;
    const uint32_t info_off = sdat_header_size;
    const uint32_t fat_off = info_off + info_size;
    const uint32_t fat_size = 12 + uint32_t(present_seqs.size()) * 16;
    const uint32_t file_data_off = fat_off + fat_size;
    const uint32_t sseq_size = 0x20;  // minimal SSEQ header + 0xFF end
    const uint32_t sdat_size = file_data_off + uint32_t(present_seqs.size()) * sseq_size;

    std::vector<uint8_t> sdat(sdat_size, 0);
    std::memcpy(sdat.data(), "SDAT", 4);
    put_u32(sdat, 0x18, info_off);
    put_u32(sdat, 0x1C, info_size);
    put_u32(sdat, 0x20, fat_off);
    put_u32(sdat, 0x24, fat_size);
    std::memcpy(sdat.data() + info_off, info.data(), info.size());
    std::memcpy(sdat.data() + fat_off, "FAT ", 4);
    put_u32(sdat, fat_off + 4, fat_size);
    put_u32(sdat, fat_off + 8, uint32_t(present_seqs.size()));
    for (size_t i = 0; i < present_seqs.size(); i++) {
        const uint32_t f_off = file_data_off + uint32_t(i) * sseq_size;
        put_u32(sdat, fat_off + 12 + uint32_t(i) * 16, f_off);
        put_u32(sdat, fat_off + 12 + uint32_t(i) * 16 + 4, sseq_size);
        std::memcpy(sdat.data() + f_off, "SSEQ", 4);
        put_u32(sdat, f_off + 8, sseq_size);
        put_u32(sdat, f_off + 0x18, 0x1C);
        sdat[f_off + 0x1C] = 0xFF;  // end of track
    }

    // Wrap SDAT inside a minimal NDS ROM (header 0x160 bytes, 1-entry FAT at 0x160, SDAT at 0x200).
    const uint32_t rom_fat_off = 0x160;
    const uint32_t sdat_rom_off = 0x200;
    std::vector<uint8_t> rom(sdat_rom_off + sdat_size, 0);
    std::memcpy(rom.data() + 0x0C, code, 4);
    put_u32(rom, 0x48, rom_fat_off);
    put_u32(rom, 0x4C, 8);
    put_u32(rom, rom_fat_off, sdat_rom_off);
    put_u32(rom, rom_fat_off + 4, sdat_rom_off + sdat_size);
    std::memcpy(rom.data() + sdat_rom_off, sdat.data(), sdat.size());
    return rom;
}

void test_track_lists_and_synthetic_archive() {
    using namespace ntr::sound_test;
    using pt::remaster::audio::SoundArchive;

    const auto& ph = ntr::launcher_tracks::tracks("ph");
    const auto& st = ntr::launcher_tracks::tracks("st");
    assert(ph.size() == 45);
    assert(st.size() == 75);

    // Complete synthetic archives for PH and ST: no duplicates, every number exists in SDAT.
    {
        const auto rom_ph = make_synthetic_sdat_rom(ph, "AZEE");
        const SoundArchive arch_ph(rom_ph);
        assert(validate_track_list(ph, [&](uint32_t n) {
            return !arch_ph.record(SoundArchive::Sequence, n).empty() &&
                   !arch_ph.file(SoundArchive::Sequence, n).empty();
        }));

        const auto rom_st = make_synthetic_sdat_rom(st, "BKIE");
        const SoundArchive arch_st(rom_st);
        assert(validate_track_list(st, [&](uint32_t n) {
            return !arch_st.record(SoundArchive::Sequence, n).empty() &&
                   !arch_st.file(SoundArchive::Sequence, n).empty();
        }));
    }

    // Synthetic archive missing one sequence must fail validation.
    {
        std::vector<int> missing_one(ph.begin(), ph.end() - 1);
        const auto rom_bad = make_synthetic_sdat_rom(missing_one, "AZEE");
        const SoundArchive arch_bad(rom_bad);
        assert(!validate_track_list(ph, [&](uint32_t n) {
            return !arch_bad.record(SoundArchive::Sequence, n).empty();
        }));
    }

    // Duplicate sequence number in a list must fail validation.
    {
        std::vector<int> dup = {1, 9, 9};
        assert(!validate_track_list(dup, [](uint32_t) { return true; }));
    }
}

void test_player_state_machine() {
    using namespace ntr::sound_test;
    State s;
    const int n = 3;

    // Initial state
    assert(!s.playing);
    assert(s.mode == Mode::Original);
    assert(s.loop);

    // Play and stop
    const uint64_t g1 = s.play(0, n, false);
    assert(s.playing && s.playing_index == 0 && s.selected == 0);
    assert(s.actual_mode == Mode::Original);
    s.stop();
    assert(!s.playing && s.playing_index == -1 && s.generation > g1);

    // Next at the end of the list wraps to 0 (and keeps playing if playing)
    s.play(n - 1, n, false);
    assert(s.selected == n - 1 && s.playing_index == n - 1);
    s.next(n, false);
    assert(s.selected == 0 && s.playing && s.playing_index == 0);

    // Prev at 0 wraps to n - 1
    s.prev(n, false);
    assert(s.selected == n - 1 && s.playing && s.playing_index == n - 1);

    // Switching to Enhanced while it is still being made:
    // Original keeps playing (`actual_mode == Original`) while `enhanced_status == Making`.
    const uint64_t make_gen = s.set_mode(Mode::Enhanced, /*enhanced_ready_now=*/false);
    assert(s.playing);
    assert(s.mode == Mode::Enhanced);
    assert(s.actual_mode == Mode::Original);
    assert(s.enhanced_status == EnhancedStatus::Making);

    // When the background build finishes for the active generation, it swaps to Enhanced.
    assert(s.on_enhanced_ready(make_gen, true));
    assert(s.actual_mode == Mode::Enhanced);
    assert(s.enhanced_status == EnhancedStatus::Ready);

    // Switching back to Original while playing works immediately.
    s.set_mode(Mode::Original, true);
    assert(s.playing && s.mode == Mode::Original && s.actual_mode == Mode::Original);

    // Leaving the page while Enhanced is still being made:
    const uint64_t stale_gen = s.set_mode(Mode::Enhanced, /*enhanced_ready_now=*/false);
    assert(s.enhanced_status == EnhancedStatus::Making && s.actual_mode == Mode::Original);
    s.leave_page();
    assert(!s.playing);
    assert(s.enhanced_status == EnhancedStatus::Idle);
    assert(s.generation > stale_gen);
    // Late completion from the abandoned build is ignored and never resurrects playback.
    assert(!s.on_enhanced_ready(stale_gen, true));
    assert(!s.playing);

    // Loop toggle and volume clamping
    s.toggle_loop();
    assert(!s.loop);
    s.set_volume(99);
    assert(s.volume == 10);
    s.set_volume(-5);
    assert(s.volume == 0);
}

void test_favourites_and_labels() {
    using namespace ntr::sound_test;
    const auto& st = ntr::launcher_tracks::tracks("st");

    // Plain song labels: never invented names
    assert(song_label(23) == "Song 23");
    assert(song_label(160) == "Song 160");

    // Save, read back, ignore unknown numbers & duplicates
    std::vector<int> favs;
    assert(toggle_favourite(favs, 23, st));
    assert(toggle_favourite(favs, 160, st));
    assert(!toggle_favourite(favs, 9999, st));  // unknown sequence ignored
    assert(is_favourite(favs, 23) && is_favourite(favs, 160) && !is_favourite(favs, 9999));

    const std::string saved = format_favourites(favs);
    assert(saved == "23,160");

    const auto loaded = parse_favourites("160, 9999, abc, -5, 23, 23, 23", st);
    assert(loaded.size() == 2 && loaded[0] == 23 && loaded[1] == 160);

    // Toggle off removes it
    assert(!toggle_favourite(favs, 23, st));
    assert(!is_favourite(favs, 23) && is_favourite(favs, 160));
}

void test_seek_and_page_nav() {
    using namespace ntr::sound_test;
    // 10 seconds in at 32 kHz -> 10 seconds in at 32 kHz (320,000 frames)
    assert(seek_frame_for_switch(320000, 32000, 1000000, 32000, 64000, true) == 320000);
    // Past end with loop on wraps into [loop_start, frames)
    const size_t wrapped = seek_frame_for_switch(1000000, 32000, 640000, 32000, 160000, true);
    assert(wrapped >= 160000 && wrapped < 640000);
    // Past end with loop off clamps to last frame
    assert(seek_frame_for_switch(1000000, 32000, 640000, 32000, 160000, false) == 639999);

    // PageNav: Launcher options -> Sound test -> Back returns to Launcher options -> Home
    ntr::launcher_ux::PageNav nav;
    nav.options();
    assert(nav.page == 5);
    nav.sound_test();
    assert(nav.page == 6);
    nav.back();
    assert(nav.page == 5);
    nav.back();
    assert(nav.page == 0);
}

}  // namespace

int main() {
    test_track_lists_and_synthetic_archive();
    test_player_state_machine();
    test_favourites_and_labels();
    test_seek_and_page_nav();
    std::printf("test_sound_test: all assertions passed\n");
    return 0;
}
