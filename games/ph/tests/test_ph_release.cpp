// PH game codes and runtime eligibility, without a ROM.
#include <cstdio>
#include <map>

#include "ntr/rom.hpp"
#include "ph_freecam.hpp"
#include "ph_hook_addresses.hpp"
#include "ph_game_memory.hpp"
#include "ph_sea_calls.hpp"
#include "ph_shop.hpp"
#include "ph_sphere.hpp"

using ph::Release;

static_assert(ph::release_for("AZEE") == Release::Usa);
static_assert(ph::release_for("AZEP") == Release::Europe);
static_assert(ph::release_for("AZEK") == Release::Korea);
static_assert(ph::release_for("AZEJ") == Release::Unknown);
static_assert(ph::release_for("") == Release::Unknown);
static_assert(ph::supports_release(Release::Usa) && ph::supports_release(Release::Europe));
static_assert(ph::supports_release(Release::Korea) && !ph::supports_release(Release::Unknown));
namespace hooks = ph::hook_addresses;
static_assert(hooks::for_runtime(Release::Usa) == &hooks::kUsa);
static_assert(hooks::for_runtime(Release::Europe) == &hooks::kEur);
static_assert(hooks::for_runtime(Release::Korea) == &hooks::kKorea && !hooks::for_runtime(Release::Unknown));
static_assert(!hooks::for_release(Release::Unknown));
static_assert(hooks::kUsa.world_to_screen == 0x01FFE468 && hooks::kEur.world_to_screen == 0x01FFE468);
static_assert(hooks::kUsa.keys == 0x027E05F8 && hooks::kEur.keys == 0x027E05F8);
static_assert(hooks::kUsa.single_engine_flag == 0x027E0C54 && hooks::kEur.single_engine_flag == 0x027E0C54);
static_assert(hooks::kUsa.oam_mgr == 0x02063DEC && hooks::kEur.oam_mgr == 0x02063E4C);
constexpr auto korea = hooks::for_release(Release::Korea);
static_assert(hooks::kUsa.text_step == 0x0203B220 && hooks::kEur.text_step == 0x0203B264);
static_assert(korea->text_step == 0x0203B640);
static_assert(korea && korea->world_to_screen == 0x01FFE52C && korea->keys == 0x027E05F4);
static_assert(korea->single_engine_flag == 0x027E0C50 && korea->oam_mgr == 0x02064918);
static_assert(korea->oam_mgr + hooks::kOamMgrStep == 0x02066BEC);
static_assert(hooks::kIrqTable == 0x027E0014 && hooks::kIrqThreadSwitch == 0x01FFA4E4);
static_assert(ph::sphere::addresses_for(Release::Usa).ui == 0x0217A40Cu);
static_assert(ph::sphere::addresses_for(Release::Europe).ui == 0x0217A4ACu);
static_assert(ph::sphere::addresses_for(Release::Korea).ui == 0x0217B9ACu);
static_assert(ph::freecam::camera_table(Release::Korea) == 0x02057868u);

static bool check_memory() {
    using namespace ph::game_memory;
    constexpr auto kor = for_release(Release::Korea);
    static_assert(kor.game_mode == 0x027E0614 && kor.touch_mode == 0x027E0778 && kor.messages == 0x027E0C64);
    static_assert(kor.game_screen == 0x027E0704 && kor.room == 0x027E09A0 && kor.title_object == 0x027E0E20 && kor.title_class == 0x0218AE78);
    static_assert(!has_western_layout(Release::Korea) && !has_western_layout(Release::Unknown));
    for (auto release : {Release::Usa, Release::Europe}) {
        const auto a = for_release(release);
        if (!has_western_layout(release) || a.game_mode != 0x027E0618 || a.touch_mode != 0x027E077C ||
            a.messages != 0x027E0C68 || a.room != 0x027E09A4 || a.game_screen != 0x027E0708) return false;
        const uint32_t cls = release == Release::Usa ? 0x021897D8u : 0x02189858u;
        std::map<uint32_t, uint32_t> ram{{0x027E0E20, 0x02200000}, {0x02200000, cls}, {0x02200014, 1}};
        if (!title_up(a, [&](uint32_t p) { return ram[p]; })) return false;
    }

    {
        std::map<uint32_t, uint32_t> ram{{0x027E0E20, 0x021CB070}, {0x021CB070, 0x0218AE78}, {0x021CB084, 4}};
        const auto peek = [&](uint32_t p) { return ram[p]; };
        if (!title_up(kor, peek)) return false;
        ram[0x021CB084] = 0;  // (the opening still plays)
        if (title_up(kor, peek)) return false;
    }

    const int where[] = {12, 3, 1};
    for (auto release : {Release::Europe, Release::Korea, Release::Unknown}) {
        int accesses = 0;
        auto peek = [&](uint32_t) { ++accesses; return 0u; };
        auto poke = [&](uint32_t, uint32_t) { ++accesses; };
        if (load_record(release) || apply_load_to(release, 5, where, peek, poke)) return false;
        if (release != Release::Europe &&
            (title_up(for_release(Release::Unknown), peek) || (release == Release::Unknown && ph::shop::refused_for(release, peek)) ||
             ph::freecam::active_camera(peek, ph::freecam::camera_table(Release::Unknown)))) return false;
        if (accesses) return false;
    }
    std::map<uint32_t, uint32_t> ram{{0x021B2E54, 7}, {0x021B2E60, 0xFFFFFFFE}};
    auto peek = [&](uint32_t p) { return ram.at(p); };
    auto poke = [&](uint32_t p, uint32_t v) { ram[p] = v; };
    if (apply_load_to(Release::Usa, 7, where, peek, poke)) return false;
    return apply_load_to(Release::Usa, 5, where, peek, poke) && ram.size() == 3 &&
           ram.at(0x021B2E54) == 12 && ram.at(0x021B2E58) == 3 && ram.at(0x021B2E60) == 1;
}

int main() {
    if (!check_memory()) {
        std::fprintf(stderr, "Incorrect regional memory access\n");
        return 1;
    }
    for (const auto& rom : ntr::known_roms()) {
        const auto release = ph::release_for(rom.game_code);
        if (rom.supported && !ph::supports_release(release)) {
            std::fprintf(stderr, "Missing runtime support for %s\n", rom.game_code);
            return 1;
        }
    }
    for (auto release : {Release::Korea, Release::Unknown}) {
        int reads = 0;
        const auto peek = [&](uint32_t) { ++reads; return 0u; };
        const auto view = ph::sphere::read(peek, ph::sphere::kBellum, ph::sphere::addresses_for(Release::Unknown));
        if (reads || view.here || ph::freecam::camera_table(Release::Unknown) || ph::shop::manager_address(Release::Unknown) ||
            ph::seacalls::left_out(true, Release::Unknown, false)) {
            std::fprintf(stderr, "Unexpected use of unverified regional addresses\n");
            return 1;
        }
    }
    return 0;
}
