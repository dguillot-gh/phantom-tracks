// Unit tests for the local offline Achievements system (RetroAchievements set #14323).
// Verifies catalog integrity (67 achievements), RAM evaluation across items, collectibles,
// bosses, challenges, TotOK, Bellum 1/2/3, minigames, toast queueing, persistence, and reset.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "achievements.hpp"
#include "gl_present.hpp"
#include "ntr/runtime.hpp"
#include "tr.hpp"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            std::exit(1);                                                        \
        }                                                                        \
    } while (0)

// Minimal GlPresenter stubs so achievements.cpp links headlessly without SDL/GL.
namespace ntr {
void GlPresenter::fill(const Rect&, uint32_t) {}
float GlPresenter::ui_text(float, float, float, const std::string&, uint32_t, int) { return 0.0f; }
float GlPresenter::text(float, float, float, const std::string&, uint32_t) { return 0.0f; }
}  // namespace ntr

namespace {

class MockRuntime final : public ntr::Runtime {
public:
    std::vector<uint8_t> ram = std::vector<uint8_t>(4 * 1024 * 1024, 0);
    std::vector<uint8_t> dtcm = std::vector<uint8_t>(16 * 1024, 0);

    int run() override { return 0; }
    void set_buttons(uint32_t, uint32_t) override {}
    void touch(int, int) override {}
    void release_touch() override {}
    void set_video(const ntr::VideoSettings&) override {}
    ntr::VideoSettings video() const override { return {}; }
    void set_fast_cart(bool) override {}
    void set_cpu_speed(int) override {}
    void set_clock(int) override {}
    unsigned render_between(double) override { return 0; }
    unsigned render_dual(double) override { return 0; }
    unsigned render_shown() override { return 0; }
    void request_save_state() override {}
    void request_load_state(std::vector<uint8_t>) override {}
    void set_state_flags(uint32_t) override {}

    uint8_t* ptr(uint32_t addr) {
        if (addr >= 0x02000000u && addr < 0x02400000u) return ram.data() + (addr - 0x02000000u);
        if (addr >= 0x027E0000u && addr < 0x027E4000u) return dtcm.data() + (addr - 0x027E0000u);
        return nullptr;
    }
    const uint8_t* ptr(uint32_t addr) const {
        if (addr >= 0x02000000u && addr < 0x02400000u) return ram.data() + (addr - 0x02000000u);
        if (addr >= 0x027E0000u && addr < 0x027E4000u) return dtcm.data() + (addr - 0x027E0000u);
        return nullptr;
    }

    uint32_t peek32(uint32_t addr) const override {
        addr &= ~3u;
        const uint8_t* p = ptr(addr);
        if (!p) return 0;
        uint32_t v = 0;
        std::memcpy(&v, p, 4);
        return v;
    }

    void w8(uint32_t a, uint8_t v) { if (auto* p = ptr(a)) *p = v; }
    void w16(uint32_t a, uint16_t v) { if (auto* p = ptr(a & ~1u)) std::memcpy(p, &v, 2); }
    void w32(uint32_t a, uint32_t v) { if (auto* p = ptr(a & ~3u)) std::memcpy(p, &v, 4); }
};

// Use PH-Recomp's real -0x40 heap layout to verify all relative offsets against gAdventureFlags!
constexpr uint32_t kImBase    = 0x021BA4DCu;
constexpr uint32_t kPmBase    = 0x021BA348u;
constexpr uint32_t kAfBase    = 0x021B553Cu;
constexpr uint32_t kStageAddr = kAfBase - 0x26E8u;
constexpr uint32_t kRoomAddr  = kAfBase - 0x26D6u;
constexpr uint32_t kHgCurAddr = kAfBase + 0x2D4CCu;
constexpr uint32_t kIslUnch   = kAfBase - 0x08B0u;
constexpr uint32_t kIslHarrow = kAfBase - 0x0838u;
constexpr uint32_t kIslDeeEss = kAfBase - 0x0810u;
constexpr uint32_t kIslMaze   = kAfBase - 0x0798u;
constexpr uint32_t kAmmoBase  = 0x021BA678u;
constexpr uint32_t kEquipArr  = 0x021BA6C0u;
constexpr uint32_t kSwordObj  = 0x021BA700u;

void setup_adventure(MockRuntime& rt) {
    rt.w32(0x027E0618u, 2u);        // GameModeId_Adventure
    rt.w32(0x027E0FB4u, kImBase);   // gItemManager
    rt.w32(0x027E0FBCu, kPmBase);   // gPlayerManager
    rt.w32(0x027E0F74u, kAfBase);   // gAdventureFlags
    rt.w32(0x027E0F90u, 0x021B0000u);  // gPlayer (Link)
    rt.w32(kImBase + 0x0ACu, kEquipArr);
    rt.w32(kEquipArr, kSwordObj);
    rt.w32(kImBase + 0x0B0u, kAmmoBase);
    rt.w32(kImBase + 0x010u, 0xFFFFFFFFu);  // FairyId_None
    rt.w16(kPmBase + 0x00u, 12u);   // 3 hearts max
    rt.w16(kPmBase + 0x02u, 12u);   // 3 hearts cur
    rt.w16(kPmBase + 0x06u, 8u);    // ship health
    rt.w16(kPmBase + 0x08u, 5u);    // salvage arm health
    rt.w16(kAmmoBase + 5u * 2u, 20u);  // 20 arrows
}

bool is_unlocked(const ph::Achievements& ach, const char* id) {
    for (const auto& a : ach.snapshot().items)
        if (a.id == id) return a.unlocked;
    return false;
}

}  // namespace

int main() {
    // 1. Catalog sanity: 67 unique entries, valid titles/descriptions/points
    const auto& cat = ph::Achievements::catalog();
    CHECK(int(cat.size()) == ph::Achievements::kCount);
    CHECK(ph::Achievements::kCount == 67);
    std::set<std::string> ids;
    int pts = 0;
    for (int i = 0; i < 67; i++) {
        CHECK(cat[size_t(i)].number == i + 1);
        CHECK(ids.insert(cat[size_t(i)].id).second);
        CHECK(cat[size_t(i)].points > 0);
        pts += cat[size_t(i)].points;
    }
    CHECK(pts == ph::Achievements::total_points());
    CHECK(pts > 400);

    const auto tmp_dir = std::filesystem::temp_directory_path() / "ph_test_achievements";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    const auto save_file = tmp_dir / "achievements.txt";

    // AZEK: taking the stairs after hearing Astrid is not a rescue. Check the
    // saved record too, since the next game session shares these achievements.
    {
        constexpr uint32_t mode = ph::game_memory::kKorea.game_mode;
        const auto record = tmp_dir / "astrid.txt";
        MockRuntime ember;
        setup_adventure(ember);
        ember.w32(0x027E0618u, 0u);
        ember.w32(mode, 2u);
        ember.w32(kStageAddr, 13u);
        ph::Achievements local;
        local.load(record, false);
        auto visit = [&](uint8_t room, uint8_t flags, uint64_t time) {
            ember.w8(kRoomAddr, room);
            ember.w8(kAfBase + 8u, flags);
            local.tick(ember, time, ph::game_memory::kKorea);
        };
        visit(20, 0x11, 84);  // prime the previous-frame tracker
        visit(20, 0x11, 100);
        visit(10, 0x11, 116);
        CHECK(!is_unlocked(local, "a_vision_of_darkness"));
        local.load(record, false);
        CHECK(!is_unlocked(local, "a_vision_of_darkness"));
        visit(20, 0x19, 132);
        visit(20, 0x3B, 148);
        visit(10, 0x3B, 164);
        CHECK(is_unlocked(local, "a_vision_of_darkness"));
        local.load(record, true);
        CHECK(is_unlocked(local, "a_vision_of_darkness"));

        // The sand left in the temple is not where the Western releases keep it (196 is what AZEK has there).
        ph::Achievements temple;
        constexpr uint32_t sand = kAfBase + uint32_t(ph::game_memory::kKorea.temple_sand);
        auto enter = [&](uint8_t room, uint32_t left, uint64_t time) {
            ember.w32(kStageAddr, 37u);
            ember.w8(kRoomAddr, room);
            ember.w32(kImBase + 0x00Cu, 90000u);
            ember.w32(kHgCurAddr, 196u);
            ember.w32(sand, left);
            temple.tick(ember, time, ph::game_memory::kKorea);
        };
        enter(16, 90000u, 200);
        enter(17, 80000u, 216);
        CHECK(!is_unlocked(temple, "pristine_path"));
        CHECK(temple.progress().sand_left == 80000u);
        enter(16, 90000u, 232);
        enter(17, 90000u, 248);
        CHECK(is_unlocked(temple, "pristine_path"));
        enter(0, 90000u, 264);
        enter(1, 60000u, 280);
        enter(1, 70000u, 296);  // sand picked up
        enter(17, 70000u, 312);
        CHECK(!is_unlocked(temple, "eroding_will"));
        enter(0, 90000u, 328);
        enter(1, 60000u, 344);
        enter(17, 50000u, 360);
        CHECK(is_unlocked(temple, "eroding_will"));
    }

    MockRuntime rt;
    ph::Achievements ach;
    ach.load(save_file, false);

    // 2. Title screen (game_mode == 1) must NEVER unlock anything
    rt.w32(0x027E0618u, 1u);
    ach.tick(rt, 100);
    CHECK(ach.snapshot().unlocked_count == 0);

    // 3. Enter Adventure mode & test Permission Shmermission (must NOT unlock inside Sword Cave 0x0B13!)
    setup_adventure(rt);
    rt.w32(kStageAddr, 11u);       // Mercay Island
    rt.w8(kRoomAddr, 0x13u);       // Sword Cave (0x0B13)
    rt.w8(kAfBase + 0u, 0x22u);    // Opened chest in cave, tutorial NOT done yet
    rt.w32(kImBase + 0x128u, 1u);  // Oshus's Sword acquired in cave
    uint64_t t = 1000;
    ach.tick(rt, t);
    t += 16; ach.tick(rt, t);
    CHECK(!is_unlocked(ach, "permission_shmermission"));
    CHECK(!is_unlocked(ach, "world_explorer"));

    // Exit cave to Mercay SW (0x0B00): still locked until Oshus finishes swordplay tutorial (sets adv[0] bit)
    rt.w8(kRoomAddr, 0x00u);
    t += 16; ach.tick(rt, t);
    CHECK(!is_unlocked(ach, "permission_shmermission"));
    rt.w8(kAfBase + 0u, 0x22u | 0x40u);  // Tutorial bit rises!
    t += 16; ach.tick(rt, t);
    CHECK(is_unlocked(ach, "permission_shmermission"));

    // Collect 10 Power Gems, 6 Treasures, 3 Treasure Maps, 6 Golden Frogs, 5 Fish, 13 Heart Containers, 4 Uncharted Islands
    rt.w8(kImBase + 0x024u + 1u, 10u);  // Power Gems = 10
    for (int i = 0; i < 6; i++) rt.w8(kImBase + 0x090u + uint32_t(i), 1u);
    rt.w32(kImBase + 0x128u + 3u * 4u, 0x07u);  // 3 treasure maps
    rt.w8(kAfBase + 38u, 0x80u);        // Mercay Frog
    rt.w8(kAfBase + 39u, 0x1Fu);        // Remaining 5 Frogs
    for (int i = 0; i < 5; i++) rt.w8(kImBase + 0x098u + uint32_t(i), 1u);
    rt.w16(kPmBase + 0x00u, 64u);       // 16 hearts (13 Heart Containers)
    rt.w16(kPmBase + 0x02u, 64u);
    rt.w8(kIslUnch, 1u);                // Uncharted
    rt.w8(kIslHarrow, 1u);              // Harrow
    rt.w8(kIslDeeEss, 1u);              // Dee Ess
    rt.w8(kIslMaze, 1u);                // Maze
    rt.w16(kImBase + 0x0B4u, 2u);       // Quiver max
    rt.w16(kImBase + 0x0B6u, 2u);       // Bomb bag max
    rt.w16(kImBase + 0x0B8u, 2u);       // Bombchu bag max
    rt.w32(kImBase + 0x00Cu, 90000u);   // 25:00 sand
    rt.w32(kImBase + 0x128u + 1u * 4u, (1u << 4));  // NE Sea Chart (without bombchu/grapple -> Two in a Row!)

    t += 16;
    ach.tick(rt, t);
    CHECK(is_unlocked(ach, "seeker_of_power"));
    CHECK(!is_unlocked(ach, "omnipotence"));
    CHECK(is_unlocked(ach, "treasure_hunter"));
    CHECK(is_unlocked(ach, "rookie_cartographer"));
    CHECK(!is_unlocked(ach, "regular_cartographer"));
    CHECK(is_unlocked(ach, "gale_treader"));
    CHECK(is_unlocked(ach, "renowned_angler"));
    CHECK(is_unlocked(ach, "heartthrob"));
    CHECK(is_unlocked(ach, "world_explorer"));
    CHECK(is_unlocked(ach, "armed_to_the_teeth"));
    CHECK(is_unlocked(ach, "the_sands_of_time"));
    CHECK(is_unlocked(ach, "caecias"));
    CHECK(is_unlocked(ach, "two_in_a_row"));

    // Verify toast queue is active
    ph::AchievementToast toast;
    CHECK(ach.active_toast(t, toast));
    CHECK(toast.points > 0);

    // 4. Boss challenge: Blaaz without healing (fail when healed, succeed on clean run)
    rt.w32(kStageAddr, 43u);  // Blaaz
    t += 16; ach.tick(rt, t);
    rt.w16(kPmBase + 0x02u, 60u);  // took damage
    t += 16; ach.tick(rt, t);
    rt.w16(kPmBase + 0x02u, 64u);  // healed!
    t += 16; ach.tick(rt, t);
    rt.w8(kAfBase + 3u, 0x20u);    // Blaaz defeated -> healed so Scorching Earth must NOT unlock
    t += 16; ach.tick(rt, t);
    CHECK(is_unlocked(ach, "a_vision_of_darkness"));  // rescue inferred from Blaaz's defeat
    CHECK(!is_unlocked(ach, "scorching_earth"));

    // Retry Blaaz without healing:
    rt.w32(kStageAddr, 13u);  // leave room
    rt.w8(kAfBase + 3u, 0x00u);
    t += 16; ach.tick(rt, t);
    rt.w32(kStageAddr, 43u);  // enter Blaaz
    t += 16; ach.tick(rt, t);
    rt.w16(kPmBase + 0x02u, 56u);  // took damage, did NOT heal
    t += 16; ach.tick(rt, t);
    rt.w8(kAfBase + 3u, 0x20u);    // Blaaz defeated!
    t += 16; ach.tick(rt, t);
    CHECK(is_unlocked(ach, "scorching_earth"));

    // 5. Boss challenge: Crayk with <= 1 arrow
    rt.w32(kStageAddr, 44u);  // Crayk
    t += 16; ach.tick(rt, t);
    rt.w16(kAmmoBase + 5u * 2u, 19u);  // 1 arrow shot
    t += 16; ach.tick(rt, t);
    rt.w8(kAfBase + 3u, 0x20u | 0x80u);  // Crayk defeated!
    t += 16; ach.tick(rt, t);
    CHECK(is_unlocked(ach, "minimalist"));
    CHECK(!ach.progress().in_totok);

    // 6. TotOK: Pristine Path (25:00 remaining) & Eroding Will (<= 5:30, no sand refill)
    rt.w32(kStageAddr, 37u);  // TotOK
    rt.w8(kRoomAddr, 0x00u);  // 1F (0x2500)
    rt.w32(kHgCurAddr, 90000u);
    t += 16; ach.tick(rt, t);
    CHECK(ach.progress().in_totok);
    rt.w8(kRoomAddr, 0x01u);  // B1 (0x2501) -> starts Eroding Will timer
    t += 16; ach.tick(rt, t);
    rt.w8(kRoomAddr, 0x11u);  // B13 (0x2511) with 25:00 left and no refill!
    t += 16; ach.tick(rt, t);
    CHECK(is_unlocked(ach, "pristine_path"));
    CHECK(is_unlocked(ach, "eroding_will"));

    // 6b. Be the Crane: the flag rises at sea, after the salvage stage is left
    auto salvage = [&](uint16_t arm, uint32_t flags) {
        rt.w32(kStageAddr, 3u);
        rt.w16(kPmBase + 0x08u, 5u);
        t += 16; ach.tick(rt, t);
        rt.w32(kStageAddr, 0u);
        rt.w16(kPmBase + 0x08u, arm);  // (written on the way out)
        for (int i = 0; i < 3; i++) t += 16, ach.tick(rt, t);
        CHECK(!is_unlocked(ach, "be_the_crane"));
        rt.w32(kImBase + 0x138u, flags);
        t += 16; ach.tick(rt, t);
    };
    salvage(3u, 1u);  // the arm was hit
    CHECK(!is_unlocked(ach, "be_the_crane"));
    salvage(5u, 1u);  // came up with nothing, then went ashore: a later flag is not this dive's
    rt.w32(kStageAddr, 11u);
    t += 16; ach.tick(rt, t);
    rt.w32(kImBase + 0x138u, 3u);
    t += 16; ach.tick(rt, t);
    CHECK(!is_unlocked(ach, "be_the_crane"));
    salvage(5u, 7u);
    CHECK(is_unlocked(ach, "be_the_crane"));

    // 7. Bellum 1, 2, 3 + Credits (Leech Killer, Green Baron, Defender of the Seas, A Wish for Freedom)
    rt.w32(kStageAddr, 49u);  // Bellum 1
    rt.w16(kPmBase + 0x02u, 52u);  // 3 hearts below max: failed
    t += 16; ach.tick(rt, t);
    for (uint32_t s : {4u, 55u, 50u}) rt.w32(kStageAddr, s), t += 16, ach.tick(rt, t);
    CHECK(!is_unlocked(ach, "leech_killer"));
    rt.w32(kStageAddr, 49u);
    rt.w16(kPmBase + 0x02u, 60u);  // 1 heart below max (< 3 hearts)
    t += 16; ach.tick(rt, t);
    rt.w32(kStageAddr, 37u);  // turned back up the stairs: not a win
    t += 16; ach.tick(rt, t);
    rt.w32(kStageAddr, 50u);
    t += 16; ach.tick(rt, t);
    CHECK(!is_unlocked(ach, "leech_killer"));
    rt.w32(kStageAddr, 49u);
    t += 16; ach.tick(rt, t);
    for (uint32_t s : {4u, 55u}) rt.w32(kStageAddr, s), t += 16, ach.tick(rt, t);  // the ship, then a scene
    CHECK(!is_unlocked(ach, "leech_killer"));
    rt.w32(kStageAddr, 50u);  // Bellum 2
    rt.w16(kPmBase + 0x06u, 8u);
    t += 16; ach.tick(rt, t);
    CHECK(is_unlocked(ach, "leech_killer"));
    rt.w16(kPmBase + 0x06u, 6u);   // 1 hit (<= 6)
    t += 16; ach.tick(rt, t);
    rt.w32(kStageAddr, 51u);  // Bellum 3 (Bellumbeck), FairyId_None (-1)
    t += 16; ach.tick(rt, t);
    CHECK(is_unlocked(ach, "the_green_baron"));
    rt.w16(kPmBase + 0x02u, 52u);  // took 8 quarters = 2 hearts (< 3 hearts)
    t += 16; ach.tick(rt, t);
    rt.w32(kStageAddr, 54u);  // Credits!
    t += 16; ach.tick(rt, t);
    CHECK(is_unlocked(ach, "defender_of_the_seas"));
    CHECK(is_unlocked(ach, "a_wish_for_freedom"));

    // 7a. The minigames, from the records of their own objects, in each release
    for (const auto* release : {&ph::game_memory::kUsa, &ph::game_memory::kEurope, &ph::game_memory::kKorea}) {
        const auto& at = release->minigames;
        constexpr uint32_t object = 0x02250000u, actors = 0x02240000u, table = 0x02241000u;
        MockRuntime game;
        setup_adventure(game);
        game.w32(release->game_mode, 2u);
        ph::Achievements mg;
        uint64_t now = 0;
        auto tick = [&] { now += 16; mg.tick(game, now, *release); };
        auto fresh = [&](uint32_t stage) {  // nothing unlocked, nothing remembered
            mg.load("", true);
            game.w32(kStageAddr, 11u);
            tick();
            game.w32(kStageAddr, stage);
        };

        // Rollin', Rollin', Rollin': the goal reached with 30.00 s or less on the clock
        auto goron = [&](uint16_t ticks, uint32_t targets, uint32_t over, uint32_t cls) {
            fresh(27u);
            game.w32(at.goron, object);
            game.w32(object, cls);
            game.w32(object + 0x10u, 0u);
            game.w16(at.goron + 4u, ticks);
            game.w32(at.goron_targets, 1u);
            tick();
            CHECK(!is_unlocked(mg, "rollin_rollin_rollin"));
            game.w32(at.goron_targets, targets);
            tick();
            CHECK(!is_unlocked(mg, "rollin_rollin_rollin"));
            game.w32(object + 0x10u, over);
            tick();
            return is_unlocked(mg, "rollin_rollin_rollin");
        };
        CHECK(goron(900, 0, 0x000100u, at.goron_class));
        CHECK(!goron(901, 0, 0x000100u, at.goron_class));
        CHECK(!goron(900, 1, 0x000100u, at.goron_class));
        CHECK(!goron(900, 0, 0x000101u, at.goron_class));  // time up
        CHECK(!goron(900, 0, 0x010100u, at.goron_class));  // given up
        CHECK(!goron(900, 0, 0x000100u, at.goron_class + 4u));
        fresh(27u);  // a state loaded after the goal
        game.w32(object, at.goron_class);
        for (int i = 0; i < 3; i++) tick();
        CHECK(!is_unlocked(mg, "rollin_rollin_rollin"));

        fresh(27u);  // a state loaded just before it
        game.w32(object + 0x10u, 0u);
        mg.on_state_loaded();
        tick();
        game.w32(object + 0x10u, 0x000100u);
        tick();
        CHECK(is_unlocked(mg, "rollin_rollin_rollin"));

        // Action Port: the score coming to 2640, not one left from the last game
        auto cannon = [&](uint16_t before, uint16_t after, uint32_t cls) {
            fresh(1u);
            game.w32(at.cannon, 0u);
            game.w16(at.cannon + 4u, 3000u);
            tick();
            game.w32(at.cannon, object);
            game.w32(object, cls);
            game.w16(at.cannon + 4u, before);
            tick();
            CHECK(!is_unlocked(mg, "action_port"));
            game.w16(at.cannon + 4u, after);
            tick();
            return is_unlocked(mg, "action_port");
        };
        CHECK(cannon(2620, 2640, at.cannon_class));
        CHECK(cannon(2600, 2700, at.cannon_class));
        CHECK(!cannon(2600, 2630, at.cannon_class));
        CHECK(!cannon(2700, 2750, at.cannon_class));
        CHECK(!cannon(0, 12292, at.cannon_class));
        CHECK(!cannon(2620, 2640, at.cannon_class + 4u));

        // Second Intention, Double Hero: the hits of the training, and those since Link was last hit
        game.w32(0x027E0FE4u, actors);
        game.w32(actors, 2u);
        game.w32(actors + 4u, 1u);
        game.w32(actors + 0x10u, table);
        game.w32(table + 4u, object);
        auto trainer = [&](uint32_t cls) {
            game.w32(object, cls);
            game.w32(object + 4u, 0x464C4E4Bu);
            game.w32(object + 0x474u, at.trainer_states);
            game.w32(object + 0x480u, 5u);
            game.w16(object + 0x4DCu, 0u);
            game.w8(object + 0x4E2u, 0u);
            game.w8(object + 0x4E3u, 4u);
            fresh(7u);
            tick();
        };
        auto hits = [&](uint16_t from, uint16_t to) {
            for (uint32_t n = from; n <= to; n++) game.w16(object + 0x4DCu, uint16_t(n)), tick();
        };
        trainer(at.trainer_class);
        hits(1, 89);
        CHECK(!is_unlocked(mg, "second_intention"));
        hits(90, 90);
        CHECK(is_unlocked(mg, "second_intention"));
        hits(91, 200);
        CHECK(!is_unlocked(mg, "double_hero"));
        hits(201, 201);
        CHECK(is_unlocked(mg, "double_hero"));
        trainer(at.trainer_class);
        hits(1, 50);
        game.w8(object + 0x4E2u, 1u);  // hit: the row starts over, the total does not
        tick();
        hits(51, 139);
        CHECK(!is_unlocked(mg, "second_intention"));
        hits(140, 140);
        CHECK(is_unlocked(mg, "second_intention"));
        trainer(at.trainer_class);
        hits(1, 200);
        mg.load("", true);
        tick();
        game.w8(object + 0x4E2u, 1u);  // hit in the frame of the 201st: the total still counts, the row does not
        hits(201, 201);
        CHECK(is_unlocked(mg, "double_hero") && !is_unlocked(mg, "second_intention"));
        trainer(at.trainer_class);
        game.w8(object + 0x4E3u, 3u);  // a lesson
        hits(1, 210);
        CHECK(!is_unlocked(mg, "second_intention") && !is_unlocked(mg, "double_hero"));
        trainer(at.trainer_class + 4u);
        hits(1, 210);
        CHECK(!is_unlocked(mg, "second_intention") && !is_unlocked(mg, "double_hero"));

        // Sharpshooter: 25 in a row
        uint16_t score = 0, worth = 0;
        uint32_t left = 0;
        auto shoot = [&](int count) {
            for (int i = 0; i < count; i++) {
                worth = uint16_t(worth < 50 ? worth + 10 : 50);
                score = uint16_t(score + worth);
                game.w16(object + 0x58u, score);
                game.w16(object + 0x5Au, worth);
                for (int f = 0; f < 3; f++) game.w32(object + 0x5Cu, --left), tick();
            }
        };
        auto range = [&](uint32_t cls) {
            score = worth = 0;
            left = 2100;
            game.w32(at.range, object);
            game.w32(object, cls);
            game.w16(object + 0x58u, 0u);
            game.w16(object + 0x5Au, 0u);
            game.w32(object + 0x5Cu, left);
            game.w32(object + 0x64u, 1u);
            fresh(12u);
            tick();
        };
        range(at.range_class);
        shoot(24);
        CHECK(!is_unlocked(mg, "sharpshooter"));
        shoot(1);
        CHECK(is_unlocked(mg, "sharpshooter"));
        range(at.range_class);
        shoot(24);
        game.w16(object + 0x5Au, worth = 0);  // missed
        tick();
        shoot(24);
        CHECK(!is_unlocked(mg, "sharpshooter"));
        shoot(1);
        CHECK(is_unlocked(mg, "sharpshooter"));
        range(at.range_class);
        shoot(24);
        game.w16(object + 0x58u, score = uint16_t(score - 50));  // a red target
        game.w16(object + 0x5Au, worth = 0);
        tick();
        shoot(1);
        CHECK(!is_unlocked(mg, "sharpshooter"));
        range(at.range_class);
        shoot(1);
        game.w16(object + 0x58u, score = 20);  // one arrow missed and another hit in the same frame: worth 10 again
        tick();
        shoot(23);
        CHECK(!is_unlocked(mg, "sharpshooter"));
        shoot(1);
        CHECK(is_unlocked(mg, "sharpshooter"));
        range(at.range_class);
        shoot(23);
        game.w16(object + 0x58u, score = uint16_t(score + 100));  // two arrows hit in the same frame
        tick();
        CHECK(is_unlocked(mg, "sharpshooter"));
        range(at.range_class + 4u);
        shoot(30);
        CHECK(!is_unlocked(mg, "sharpshooter"));
    }

    // 7b. Spanish UI & achievements (English by default, valid Latin-1 UTF-8, distinct titles)
    CHECK(!ntr::ui_spanish());
    const auto english = ach.snapshot();
    ntr::set_ui_spanish(true);
    CHECK(ntr::ui_spanish());
    const auto spanish = ach.snapshot();
    CHECK(english.items.size() == size_t(ph::Achievements::kCount) && spanish.items.size() == english.items.size());
    auto check_latin1_utf8 = [](const std::string& s) {
        for (size_t i = 0; i < s.size(); i++) {
            const unsigned char b0 = static_cast<unsigned char>(s[i]);
            if (b0 < 0x80u) continue;
            CHECK((b0 & 0xE0u) == 0xC0u && i + 1 < s.size());
            const unsigned char b1 = static_cast<unsigned char>(s[++i]);
            CHECK((b1 & 0xC0u) == 0x80u);
            const uint32_t cp = ((b0 & 0x1Fu) << 6) | (b1 & 0x3Fu);
            CHECK(cp >= 0xA0u && cp <= 0xFFu);
        }
    };
    std::set<std::string> titles;
    for (size_t i = 0; i < spanish.items.size(); i++) {
        const auto& en = english.items[i];
        const auto& es = spanish.items[i];
        CHECK(es.id == en.id && es.unlocked == en.unlocked);
        CHECK(!es.title.empty() && !es.description.empty() && es.description != en.description);
        check_latin1_utf8(es.title);
        check_latin1_utf8(es.description);
        CHECK(es.description.back() == '.');
        titles.insert(es.title);
    }
    CHECK(titles.size() == spanish.items.size());
    ntr::set_ui_language(ntr::UiLanguage::Korean);
    const auto korean = ach.snapshot();
    CHECK(korean.items.size() == english.items.size());
    titles.clear();
    for (size_t i = 0; i < korean.items.size(); ++i) {
        const auto& ko = korean.items[i];
        const auto& en = english.items[i];
        CHECK(!ko.title.empty() && ko.title != en.title);
        CHECK(!ko.description.empty() && ko.description != en.description);
        CHECK(ko.points == en.points && ko.unlocked == en.unlocked);
        CHECK(titles.insert(ko.title).second);
    }
    ntr::set_ui_spanish(false);
    CHECK(!ntr::ui_spanish());
    CHECK(ach.snapshot().items[0].title == english.items[0].title);

    // 8. Persistence round-trip & reset
    const int count_before = ach.snapshot().unlocked_count;
    CHECK(count_before >= 18);
    ph::Achievements ach2;
    ach2.load(save_file, false);
    CHECK(ach2.snapshot().unlocked_count == count_before);
    CHECK(is_unlocked(ach2, "defender_of_the_seas"));

    ach2.reset_all();
    CHECK(ach2.snapshot().unlocked_count == 0);
    ph::Achievements ach3;
    ach3.load(save_file, false);
    CHECK(ach3.snapshot().unlocked_count == 0);

    std::filesystem::remove_all(tmp_dir, ec);
    std::printf("achievements: all tests passed (%d achievements, %d total pts)\n",
                ph::Achievements::kCount, ph::Achievements::total_points());
    return 0;
}
