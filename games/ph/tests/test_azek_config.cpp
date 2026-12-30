// Check the Korean ARM9 configuration with the real parser, without requiring a ROM.
#include "recomp/recomp.hpp"
#include "ph_hook_addresses.hpp"

#include <cstdio>
#include <filesystem>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>

using namespace recomp;

static void check(bool ok, const std::string& message) {
    if (!ok) throw std::runtime_error(message);
}

static void check_runtime_addresses(const Config& cfg) {
    constexpr auto& a = *ph::hook_addresses::for_release(ph::Release::Korea);
    const auto entry = [&](int module, uint32_t addr, bool thumb = false) {
        for (const auto& f : cfg.functions)
            if (f.module == module && f.addr == addr && f.thumb == thumb) return;
        throw std::runtime_error("Missing runtime function at " + std::to_string(addr));
    };
    entry(kModMain, a.touch_on_point);
    entry(kModMain, a.touch_on_button);
    entry(kModItcm, a.world_to_screen);
    entry(kModOverlayBase, a.camera_get);
    entry(kModOverlayBase, a.map_act);
    entry(kModOverlayBase + 14, a.item_picture, true);
    entry(kModOverlayBase + 31, a.seller_get);

    // The pad hooks replay a BL. Check the original destination where hooks.txt guards the word.
    const auto call = [&](const char* name, int overlay, uint32_t site, uint32_t target) {
        entry(kModOverlayBase, target);
        for (const auto& h : cfg.hooks) {
            if (h.module != kModOverlayBase + overlay || h.replacement != name) continue;
            check(h.at && h.addr == site, std::string("Wrong call site for ") + name);
            if (h.expect) {
                const uint32_t bl = 0xEB000000u | (((target - site - 8u) >> 2) & 0x00FFFFFFu);
                check(h.expect_op == bl, std::string("Wrong BL target for ") + name);
            }
            return;
        }
        throw std::runtime_error(std::string("Missing pad hook ") + name);
    };
    call("ph_pad_move", 0, a.move_site, a.init_touch_movement);
    call("ph_pad_roll", 0, a.roll_site, a.roll_check);
    call("ph_pad_push", 5, a.push_site, a.push_check);
    call("ph_pad_push_hold", 5, a.hold_site, a.not_touching);
    call("ph_pad_lever", 5, a.lever_site, a.push_check);
    call("ph_pad_lever_hold", 5, a.lever_hold_site, a.not_touching);
}

static void check_config(const std::filesystem::path& dir) {
    // The parser treats missing hooks and regions as empty files.
    for (const char* file : {"functions.txt", "hooks.txt", "regions.txt"})
        check(std::filesystem::is_regular_file(dir / file), std::string("Missing ") + file);

    Program program;
    program.game_code = "AZEK";
    const auto add_module = [&](int id, const char* name) {
        auto& module = program.modules.emplace_back();
        module.id = id;
        module.name = name;
    };
    add_module(kModMain, "main");
    add_module(kModItcm, "itcm");
    add_module(kModDtcm, "dtcm");
    for (int i = 0; i < 62; ++i) {
        char name[8];
        std::snprintf(name, sizeof name, "ov%03d", i);
        add_module(kModOverlayBase + i, name);
    }
    load_regions(program, dir);
    check(program.modules.size() == 65, "Unexpected extra code region");
    const Config cfg = load_config(program, dir);
    check(cfg.functions.size() == 24634, "Unexpected AZEK function count");
    check(cfg.hooks.size() == 80, "Unexpected AZEK hook count");
    check_runtime_addresses(cfg);

    // Overlays can share addresses. Check ordering and ownership within each module.
    std::map<int, uint64_t> ends;
    for (const auto& f : cfg.functions) {
        const unsigned width = f.thumb ? 2 : 4;
        check(f.size && !(f.addr % width) && !(f.size % width) && f.addr >= ends[f.module],
              "Misaligned, empty or overlapping function in " + program.find_module(f.module)->name);
        ends[f.module] = uint64_t(f.addr) + f.size;
    }
    for (const auto& m : program.modules)
        check(ends.contains(m.id) == (m.id != kModDtcm), "Unexpected function coverage in " + m.name);

    // Four BL words differ from the other releases because the branch distances changed.
    std::map<std::string, uint32_t> guards = {
        {"ph_rub_frozen", 0xe1d602f4}, {"ph_pad_push", 0xebfe9540}, {"ph_pad_push_hold", 0xebfe95a7},
        {"ph_pad_lever", 0xebfe9287}, {"ph_pad_lever_hold", 0xebfe92eb}, {"ph_text_sea_draw", 0xe92d4078},
    };
    // The routines whose first instruction each guard of the free camera's, the adventure menu's, the fog's and the sailing calls' hooks stands on.
    const std::map<std::pair<int, uint32_t>, uint32_t> starts = {
        {{0, 0x02087a2c}, 0xe92d4038}, {{0, 0x02087d24}, 0xe92d4008}, {{0, 0x020887fc}, 0xe92d40f8},
        {{0, 0x02088340}, 0xe92d47f0}, {{0, 0x020884d4}, 0xe92d47f0}, {{0, 0x020b15fc}, 0xe92d43f8},
        {{0, 0x020b1b20}, 0xe59d1038}, {{0, 0x020b1b68}, 0xe1d6e0f0}, {{5, 0x0210ff18}, 0xe1a00800},
        {{15, 0x02150c8c}, 0xe92d4ff8}, {{15, 0x02186e64}, 0xe92d4038}, {{15, 0x0217f9fc}, 0xe92d4070}, {{15, 0x021800a0}, 0xe584801c}, {{0, 0x020b8a90}, 0xe1d052f6},
        {{kModMain - kModOverlayBase, 0x0202ba84}, 0xe1d002f6}, {{kModMain - kModOverlayBase, 0x0202ba94}, 0xe1d002f6},
    };
    std::set<std::tuple<int, uint32_t, bool>> sites;  // (one address may have a hook before it and one after)
    std::set<std::string> handlers;
    unsigned at = 0, before = 0, instead = 0, after = 0, seen = 0;
    for (const auto& h : cfg.hooks) {
        check(sites.emplace(h.module, h.addr, h.after).second, "Duplicate hook site for " + h.replacement);
        handlers.insert(h.replacement);
        at += h.at;
        before += h.before;
        instead += h.instead;
        after += h.after;
        if (h.expect) {
            const auto guard = guards.find(h.replacement);
            const auto start = starts.find({h.module - kModOverlayBase, h.addr});
            unsigned rn = 0, rd = 0;
            if (guard != guards.end()) {
                check(h.expect_op == guard->second, "Wrong opcode guard for " + h.replacement);
                guards.erase(guard);
            } else if (start != starts.end()) {
                check(h.expect_op == start->second, "Wrong opcode guard for " + h.replacement);
                ++seen;
            } else {
                // ph_freecam_angle_<n>_<d>: ldrsh r<d>, [r<n>, #0x26]
                check(std::sscanf(h.replacement.c_str(), "ph_freecam_angle_%u_%u", &rn, &rd) == 2 &&
                          h.expect_op == (0xe1d002f6u | rn << 16 | rd << 12),
                      "Wrong opcode guard for " + h.replacement);
            }
        }
        bool found = false;
        for (const auto& f : cfg.functions) {
            if (f.module != h.module || h.addr < f.addr || h.addr - f.addr >= f.size) continue;
            // (an "at" hook may stand on a routine's first instruction, to run before it; the others only there)
            found = (h.at || h.addr == f.addr) && h.addr % (f.thumb ? 2 : 4) == 0;
            break;
        }
        check(found, "Invalid hook position for " + h.replacement);
    }
    char counts[96];
    std::snprintf(counts, sizeof counts, " (%zu handlers, at %u, before %u, instead %u, after %u, starts %u)",
                  handlers.size(), at, before, instead, after, seen);
    check(guards.empty() && seen == starts.size() && handlers.size() == 58 && at == 44 && before == 20 && instead == 8 && after == 4, std::string("Unexpected AZEK hook set") + counts);
}

int main(int argc, char** argv) {
    try {
        check(argc == 2, "Expected the AZEK config directory");
        check_config(argv[1]);
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "AZEK config: %s\n", e.what());
        return 1;
    }
}
