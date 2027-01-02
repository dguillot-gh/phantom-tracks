// Unit tests for Spirit Tracks Link's outfit rule, setting parsing, release tables, and hook (st_outfit.hpp).
#include "st_outfit.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ntr/recomp.h"

extern "C" void st_outfit_has_uniform(NtrCpu* c, const uint32_t* args);

// The game's memory: the players' files at 0x02264800, Link's green one and his uniform.
namespace {
uint32_t g_green = 0, g_uniform = 0;
}
extern "C" uint32_t ntr_read32_slow(NtrCpu*, uint32_t a) {
    switch (a) {
        case 0x027E0CE0: return 0x02264700;
        case 0x0226471C: return 0x02264800;
        case 0x02264814: return g_green;
        case 0x02264818: return g_uniform;
        default: return 0;
    }
}

namespace {
int g_failures = 0;
#define CHECK(cond)                                                                                      \
    do {                                                                                                 \
        if (!(cond)) {                                                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                         \
            ++g_failures;                                                                                \
        }                                                                                                \
    } while (0)

void test_rule_matrix() {
    using namespace st::outfit;
    const Caller all_callers[] = {
        Caller::Unknown,     Caller::FileChoice,  Caller::PlayerModel,     Caller::PlayerLandIcon,
        Caller::TrainDriver, Caller::InventoryUi, Caller::DialogueOrEvent,
    };
    const Mode all_modes[] = {Mode::Story, Mode::Green, Mode::Uniform};

    for (Mode m : all_modes) {
        for (bool game_ans : {false, true}) {
            for (Caller c : all_callers) {
                const bool is_visual =
                    (c == Caller::FileChoice || c == Caller::PlayerModel || c == Caller::PlayerLandIcon || c == Caller::TrainDriver);
                // "As in the story", and dialogue, inventory UI, storyboard/event and unknown callers in every mode:
                // the game's own answer.
                CHECK(resolve(m, game_ans, c) == (m == Mode::Story || !is_visual ? game_ans : m == Mode::Green));
            }
        }
    }
}

// Which scenes load both outfits: the main player's two files, on foot, with room for them.
void test_load_both() {
    using namespace st::outfit;
    const uint32_t room = kRoomForBoth, village = 47;
    CHECK(load_both(village, 0, 3, 1, 1, room) && load_both(village, 0, 4, 1, 1, room));
    CHECK(!load_both(village, 0, 2, 1, 1, room) && !load_both(village, 0, 5, 1, 1, room));  // his other files
    CHECK(!load_both(village, 1, 3, 1, 1, room));                                           // the second player
    CHECK(!load_both(village, 0, 3, 0, 1, room));                                           // the second pass
    CHECK(!load_both(village, 0, 3, 1, 0, room) && !load_both(village, 0, 3, 1, 4, room));  // not used here, a battle
    CHECK(!load_both(village, 0, 3, 1, 1, room - 1));
    // The Tower, the temples and the bosses have no texture memory left for a second outfit: on the Demon Train's roof
    // (36) Zelda's Phantom was black with it. The castle (40) comes right after them.
    for (uint32_t scene = 19; scene <= 39; ++scene) {
        CHECK(!load_both(scene, 0, 3, 1, 1, room) && !load_both(scene, 0, 4, 1, 1, room));
    }
    CHECK(load_both(18, 0, 3, 1, 1, room) && load_both(40, 0, 3, 1, 1, room) && load_both(40, 0, 4, 1, 1, room));
}

// A new setting asks for the change once; the same one again does not.
void test_change_wanted() {
    using namespace st::outfit;
    set_mode(Mode::Story);
    want_change(false);
    set_mode(Mode::Story);
    CHECK(!change_wanted());
    set_mode(Mode::Green);
    CHECK(change_wanted());
    want_change(false);
    set_mode(Mode::Green);
    CHECK(!change_wanted());
    set_mode(Mode::Story);
    CHECK(change_wanted());
    want_change(false);
}

void test_setting_parsing_and_roundtrip() {
    using namespace st::outfit;
    // Missing / empty / unknown words default to Story.
    CHECK(parse_setting("") == Mode::Story);
    CHECK(parse_setting("unknown") == Mode::Story);
    CHECK(parse_setting("red") == Mode::Story);
    CHECK(parse_setting("GREEN") == Mode::Story);
    CHECK(parse_setting("99") == Mode::Story);

    // Valid words and numeric compatibility.
    CHECK(parse_setting("story") == Mode::Story);
    CHECK(parse_setting("green") == Mode::Green);
    CHECK(parse_setting("uniform") == Mode::Uniform);
    CHECK(parse_setting("0") == Mode::Story);
    CHECK(parse_setting("1") == Mode::Green);
    CHECK(parse_setting("2") == Mode::Uniform);

    // Round-trip save -> read back.
    for (Mode m : {Mode::Story, Mode::Green, Mode::Uniform}) {
        const std::string saved = setting_name(m);
        CHECK(parse_setting(saved) == m);
        CHECK(from_index(to_index(m)) == m);
    }
    CHECK(from_index(-1) == Mode::Story);
    CHECK(from_index(3) == Mode::Story);
}

void test_releases_and_hook() {
    using namespace st::outfit;
    CHECK(usable("BKIE", 0));
    CHECK(usable("BKIP", 0));
    CHECK(usable("BKIP", 1));
    CHECK(!usable("BKIJ", 0));
    CHECK(!usable("BKIP", 2));
    CHECK(!usable("AZEE", 0));

    // USA (BKIE) caller classification & hook behavior.
    CHECK(set_release("BKIE", 0));
    CHECK(classify_lr(0x0208EA6Cu | 1u) == Caller::PlayerModel);     // Thumb BLX to HasRecruitUniform
    CHECK(classify_lr(0x020BF756u | 1u) == Caller::TrainDriver);     // UnkStruct_027e0d00::func_ov001_020bf768
    CHECK(classify_lr(0x020DC61Cu) == Caller::TrainDriver);          // UnkStruct_027e0ce0_38 ctor (ARM)
    CHECK(classify_lr(0x020DCCAAu | 1u) == Caller::PlayerLandIcon);  // PlayerLinkActor::func_ov031_020dccbc
    CHECK(classify_lr(0x020B80E2u | 1u) == Caller::InventoryUi);     // ov002 Collect
    CHECK(classify_lr(0x021585B8u) == Caller::DialogueOrEvent);      // ov062 Niko
    CHECK(classify_lr(0x0216AD04u) == Caller::DialogueOrEvent);      // ov088 DMCH
    CHECK(classify_lr(0x02000004u) == Caller::Unknown);

    NtrCpu cpu{};
    static uint8_t* pages[1u << (32 - NTR_PAGE_SHIFT)] = {};  // (no page there: every read goes to ntr_read32_slow above)
    cpu.read_pages = pages;
    const uint32_t args[4] = {0, 0, 0, 0};

    // Story mode: never modifies r[0].
    set_mode(Mode::Story);
    cpu.r[0] = 0;
    cpu.r[14] = 0x0208EA6Cu | 1u;
    st_outfit_has_uniform(&cpu, args);
    CHECK(cpu.r[0] == 0);
    cpu.r[0] = 1;
    st_outfit_has_uniform(&cpu, args);
    CHECK(cpu.r[0] == 1);

    // Green mode: overrides visual callers to 1, leaves Niko/Collect untouched.
    set_mode(Mode::Green);
    cpu.r[0] = 0;
    cpu.r[14] = 0x0208EA6Cu | 1u;
    st_outfit_has_uniform(&cpu, args);
    CHECK(cpu.r[0] == 1);

    cpu.r[0] = 0;
    cpu.r[14] = 0x020BF756u | 1u;  // Train driver
    st_outfit_has_uniform(&cpu, args);
    CHECK(cpu.r[0] == 1);

    cpu.r[0] = 0;
    cpu.r[14] = 0x021585B8u;  // Niko dialogue -> keeps true answer (0)
    st_outfit_has_uniform(&cpu, args);
    CHECK(cpu.r[0] == 0);

    cpu.r[0] = 0;
    cpu.r[14] = 0x020B80E2u | 1u;  // Collection screen -> keeps true answer (0)
    st_outfit_has_uniform(&cpu, args);
    CHECK(cpu.r[0] == 0);

    // Uniform mode: overrides visual callers to 0, leaves Niko/Collect untouched.
    set_mode(Mode::Uniform);
    cpu.r[0] = 1;
    cpu.r[14] = 0x0208EA6Cu | 1u;
    st_outfit_has_uniform(&cpu, args);
    CHECK(cpu.r[0] == 0);

    cpu.r[0] = 1;
    cpu.r[14] = 0x021585B8u;  // Niko dialogue -> keeps true answer (1)
    st_outfit_has_uniform(&cpu, args);
    CHECK(cpu.r[0] == 1);

    // Only one of the files is there (a dungeon): Link's model and icon are that one's whatever is set, and the choice of
    // the next scene's file, the train and the conversations are not touched by it.
    const auto ask = [&](Mode m, uint32_t game, uint32_t lr) {
        set_mode(m), cpu.r[0] = game, cpu.r[14] = lr;
        st_outfit_has_uniform(&cpu, args);
        return cpu.r[0];
    };
    constexpr uint32_t kModel = 0x0208EA6Cu | 1u, kIcon = 0x020DCCAAu | 1u, kChoice = 0x0208E844u | 1u;
    g_green = 0x0231086C, g_uniform = 0;
    CHECK(ask(Mode::Uniform, 1, kModel) == 1 && ask(Mode::Uniform, 1, kIcon) == 1 && ask(Mode::Story, 0, kModel) == 1);
    CHECK(ask(Mode::Uniform, 1, kChoice) == 0 && ask(Mode::Uniform, 1, 0x020BF756u | 1u) == 0);
    CHECK(ask(Mode::Uniform, 0, 0x021585B8u) == 0);
    g_green = 0, g_uniform = 0x02317868;
    CHECK(ask(Mode::Green, 0, kModel) == 0 && ask(Mode::Story, 1, kModel) == 0 && ask(Mode::Green, 0, kChoice) == 1);
    g_green = 0x0231086C;  // (both: as set)
    CHECK(ask(Mode::Green, 0, kModel) == 1 && ask(Mode::Uniform, 1, kModel) == 0 && ask(Mode::Story, 1, kModel) == 1);
    g_green = g_uniform = 0;

    // Europe Rev 0 & Rev 1 tables.
    CHECK(release() == Release::Usa);
    CHECK(set_release("BKIP", 0));
    CHECK(release() == Release::Eur);
    CHECK(classify_lr(0x0208EA8Cu | 1u) == Caller::PlayerModel);
    CHECK(classify_lr(0x020BF776u | 1u) == Caller::TrainDriver);
    CHECK(set_release("BKIP", 1));
    CHECK(release() == Release::Eur1);
    CHECK(classify_lr(0x0208EAE0u | 1u) == Caller::PlayerModel);
    CHECK(classify_lr(0x020BF7B6u | 1u) == Caller::TrainDriver);

    // Unsupported release: pass-through even in Green/Uniform mode.
    CHECK(!set_release("BKIJ", 0));
    CHECK(release() == Release::None);
    set_mode(Mode::Green);
    cpu.r[0] = 0;
    cpu.r[14] = 0x0208EA6Cu | 1u;
    st_outfit_has_uniform(&cpu, args);
    CHECK(cpu.r[0] == 0);

    // Reset mode back to default.
    set_mode(Mode::Story);
}

}  // namespace

int main() {
    test_rule_matrix();
    test_load_both();
    test_change_wanted();
    test_setting_parsing_and_roundtrip();
    test_releases_and_hook();
    if (g_failures == 0) {
        std::printf("test_st_outfit: OK\n");
        return 0;
    }
    std::fprintf(stderr, "test_st_outfit: %d failure(s)\n", g_failures);
    return 1;
}
