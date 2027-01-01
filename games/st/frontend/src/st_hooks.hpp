// Spirit Tracks's own code that the recompiled game calls: the hooks of frontend/config/<code>/hooks.txt.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace st {

// The game's own addresses the frontend uses, per release (zeldaret/st config/usa, eur, eur1).
struct Addresses {
    uint32_t os_irq_table;                  // OS_IRQTable (DTCM): the literal OS_IrqHandler loads
    uint32_t os_irq_handler_thread_switch;  // OS_IrqHandler_ThreadSwitch (ITCM): the LR OS_IrqHandler sets
    uint32_t oam_mgr_a, oam_mgr_b;          // the two OAM managers func_02009b18 is called with (st_text.cpp)
    uint32_t input_ptr;                     // the game's input (no longer read: the hooks take the player's buttons)
    uint32_t camera_yaw;                    // UnkStruct_027e09bc_0C::func_ov000_02078698 (st_stick.cpp)
    uint32_t camera_planes;                 // func_ov000_020764c0: the camera's view planes (st_camera_planes)
    // The native D-pad controls (st_pad.cpp): the return addresses of the calls they act at, and functions they call.
    uint32_t pad_move_ret;                  // func_ov017_020be44c's call of func_ov000_02096af4 (Link stops)
    uint32_t pad_action_ret;                // ov000 0x020888F0's call of 0x02088834 (a slash under way)
    uint32_t pad_by_ret;                    // func_ov017_020bcde8's call of func_ov102_0218323c
    uint32_t pad_by_fn;                     // func_ov102_0218323c
    uint32_t pad_a_hold_fn;                 // ov000 0x02070128 (stylus held, for an object)
    uint32_t pad_world_to_screen;           // UnkStruct_027e09bc_0C::func_01ffd43c (ITCM)
    uint32_t pad_touch_update;              // TouchControl::UpdateFlags
    uint32_t overlay_manager;               // gOverlayManager: the overlays loaded (st_actions.hpp, screen_of)
    uint32_t train_speed_preset;            // func_ov026_02102924: a TrainSpeedPreset by index (st_train_speed)
    // The developer inspector (st_dev.cpp; read only).
    uint32_t misc_adv_manager;              // gpMiscAdvManager (ov024): letters +0x54, stamps +0x68, songs +0x8C
    uint32_t warp_request;                  // func_ov000_02070a9c(EntranceInfo*): a scene change asked for (logged)
    // The controller's pointer (main.cpp, in_cutscene): Link's PlayerDemo states (overlay 113), by their vtable
    // pointers - 1 and 2 an event in the scene, 3 and 4 a talk (zeldaret/st UnkStruct_ov000_020b2cec.hpp) - and his
    // PlayerSceneChange and PlayerSceneChange2 states (overlay 112: walked out of the scene, to the next).
    uint32_t player_demo[4];
    uint32_t player_scene_change[2];
    // The developer warp's "Go now" (st_warp.hpp): the warp handler a door calls, func_ov000_02071000 (zeldaret/st
    // config/<release>/arm9/overlays/ov000/symbols.txt).
    uint32_t warp_handler;
    // The item in hand on the HUD (st_showcase.hpp, icon_writes): gpUICounterManager (ov024) and the vtable pointer its
    // UICounter_Items holds (_ZTV15UICounter_Items + 8, ov031; symbols.txt of each release).
    uint32_t ui_counters, ui_items_vtable;
    // Fast travel (st_fast_travel.hpp; ov026): the train's trigger events, func_ov026_020dea78, and its state "into a
    // gate". 0: not known (Europe, where the adventure menu, the only way to it, is not offered).
    uint32_t train_event, train_into_gate;
    // ... and what gives a camera shot's settings by its number (r0), its length among them. 0 as above.
    uint32_t camera_shot;
    // gSaveManager (ov000): the rabbits caught (st_showcase.hpp).
    uint32_t save_manager;
    // Link's state while he stands or walks, by its vtable (data_ov000_020b2f64): Lock-on turns him then.
    uint32_t link_walk_state;
};

// Dizziness off (the "Dizziness" setting; after LinkFarore's ST-PC-Recomp, commit 039f0f44, assist_st.c st_no_dizzy).
// Link's state object, at *0x027E066C, keeps a meter (+0x30; what filled it at +0x2C: 0 spins, 1 rolls): each roll or
// spin adds 2, and at 7 he is dizzy. The Swordsman's Scroll reads it too: a spin begun at 3 or more is the great spin
// (the state, +0x68, 38 or 39), which adds 5 as it ends. So rolls are kept at 0, spins at 4 (the next still makes 6),
// and a great spin under way at 0 (it ends at 5). The object is known by its two pointers, so anything else there (a
// scene without Link) is left alone.
constexpr uint32_t kDizzy = 0x027E066C;
inline void no_dizziness(const std::function<uint32_t(uint32_t)>& peek, const std::function<bool(uint32_t, uint32_t)>& poke) {
    const uint32_t o = peek(kDizzy);
    if (o < 0x02000000u || o >= 0x02400000u || (o & 3) || peek(o + 4) != 0x027E0478u || peek(o + 8) != 0x027E05CCu) return;
    const uint32_t state = peek(o + 0x68);
    const int most = peek(o + 0x2C) == 0 && state != 38 && state != 39 ? 4 : 0;
    const uint32_t w = peek(o + 0x30);
    if (int16_t(w & 0xFFFF) > most) poke(o + 0x30, (w & 0xFFFF0000u) | uint32_t(most));
}

// The same in every release (DTCM; zeldaret/st include/Unknown): pointers to the game's state, for the inspector.
constexpr uint32_t kSceneState = 0x027E09A4;   // data_027e09a4: the current EntranceInfo at +0 (scene, room, spawn)
constexpr uint32_t kCourseList = 0x027E09A0;   // data_027e09a0: the course table
constexpr uint32_t kAdventure = 0x027E09B8;    // data_027e09b8: the adventure (story) flags, u32[32] at +0x14
constexpr uint32_t kPlayerLink = 0x027E0D34;   // data_027e0d34: PlayerLinkActor* +0, PlayerLinkActor_A0* +4 (its
                                               // LinkStateBase* +0x80: Link's state now)
constexpr uint32_t kPlayerState = 0x027E0CE0;  // data_027e0ce0: health +0, max +1; ItemManager* +0x28 (the
                                               // scene-init/course twin) and +0x2C (the adventure/gameplay one);
                                               // train +0x38; land +0x40 (each null when not in use)
const Addresses& addresses();

// The game's mode, for the Single screen layout (main.cpp), per release (zeldaret/st config/usa, eur, eur1
// arm9/symbols.txt): gGame (+0 the current GameModeBase*), and the vtable pointer each mode's object holds at +0
// (_ZTV19GameModeTitleScreen, _ZTV18GameModeFileSelect, _ZTV17GameModeAdventure, each + 8); and data_0204a088 (its
// name has the Europe address; USA's is 0x0204A068), a pointer to the touch-screen UI state, +0 the UI shown (an index
// into the game's 23 touch-screen overlays: 1 the field, 2 the map view, 9 the flute; -1 while one changes;
// PH-PC-Recomp gamestate.c). `hand`: the save's handedness (data_0204a110 + 0, which the options screen writes and a
// loaded save sets): 0 right-handed, 1 left-handed.
struct ModeAddresses {
    uint32_t game, vt_title, vt_file_select, vt_adventure, ui, hand;
};
const ModeAddresses& mode_addresses();
// 1 the adventure (in play), 0 the title or the file select, -1 anything else (a mode changing, the start-up).
int game_mode_playing(const std::function<uint32_t(uint32_t)>& peek32);
// The title (GameModeTitleScreen, its attract scenes too).
bool game_mode_title(const std::function<uint32_t(uint32_t)>& peek32);
// The title's own clock (GameModeTitleScreen + 0x31C: a step every other frame from the opening flight's start), -1
// outside it. It is never set back: the title left alone goes round the train's scenes, the flight and the logo in
// kTitleRound steps.
int title_clock(const std::function<uint32_t(uint32_t)>& peek32);
constexpr int kTitleRound = 1798;
// The logo is about to be there: it begins to fade in at step 1395 of a round, some 30 frames before the banner's sprites
// are up (SingleScene::Title from then on).
constexpr bool title_logo_soon(int clock) { return clock >= 1389 && (clock - 1389) % kTitleRound < 30; }
// The file select's GameMode is up (its vtable, ModeAddresses::vt_file_select): the Single layout's file select board.
bool game_mode_file_select(const std::function<uint32_t(uint32_t)>& peek32);
// The touch-screen UI shown (ModeAddresses::ui), or -2 when its state is not there.
int ui_mode(const std::function<uint32_t(uint32_t)>& peek32);
// The save in play is left-handed: the game's Menu button and close arrow are at the left.
bool left_handed(const std::function<uint32_t(uint32_t)>& peek32);

// Picks the addresses for the release with this game code and ROM revision ("BKIE": USA; "BKIP" rev 0 or 1:
// Europe). False for any other.
bool select_release(const std::string& game_code, int revision = 0);

// A hook of hooks.txt by name, for the game module; null if there is none of that name.
void* find_hook(const char* name);

// Widescreen: the 3D drawn `extra` DS pixels wider on each side (0: 4:3). Set with the runtime's
// VideoSettings::wide_extra (the GPU and Compute renderers).
void set_wide_extra(int extra);

// The native D-pad controls (st_pad.cpp): on (Button actions, and the pointer not shown) or off (the game's own code).
void set_pad_active(bool on);
// The Button actions setting (the train's overdrive, st_train_speed: on also while the pointer is shown).
void set_pad_play(bool on);
// Lock-on (st_lock.hpp), every frame: the way from Link to the enemy (radians, 0 towards +z) and how far; null: none. `face`:
// he looks at it as he stands and walks (not while an item is held ready: that turns him itself).
struct Locked {
    float angle = 0, distance = 0;
    bool face = true;
};
void set_lock(const Locked* to);
// This frame Link, aiming by hand with the bow not drawn yet, turns towards `angle` (radians, 0 towards +z): the
// over-shoulder aim's (shoulder_aim.hpp). The game itself turns him only once it is drawn.
void set_aim_face(float angle);
uint32_t lock_pace(uint32_t distance, uint32_t angle);  // a stylus distance (fx32 pixels) this way: locked on, no run round it or away
uint32_t lock_way(uint32_t angle);                      // the way he walks: a stroke begun locked on goes at the enemy, whatever the stick says
// The game was built from a D-pad patched ROM that Button actions take over from (main.cpp: st_actions.hpp's
// patch_takes_over): while they are on, the clean code runs at the patch's places (st_pad.cpp).
void set_pad_patched(bool on);
// The player's buttons this frame (DS bits; set_stick's direction is added to them), before Layout takes the face buttons and
// the D-pad from the game (st_actions.hpp): the hooks read these. pad_held(): held (st_stick.cpp).
void set_buttons(uint32_t held, uint32_t pressed);
// The stylus rubbed to get Link free (frozen, something stuck on him, a Like Like, held by an enemy): rub_asked() while the game
// asks for it (its one test of it, st_pad_action, ran in the last few frames). Each frame, before set_buttons: `press`
// is A or B going down, and a mashed one answers that the stylus rubs.
bool rub_asked();
void set_rub(bool press);
uint32_t pad_held();
// Link is on his way to what A was for, pressed with the stick pushed (act_commit.hpp): the stick waits.
bool stick_waits();
// Presses Link has not acted on yet are forgotten (A's wait, a kept slash or roll): the stick went to Zelda or came back.
void drop_presses();
// Link on the touch screen (DS pixels) as last seen on the field (st_pad_a_tap): where an item's pointer starts.
bool link_on_screen(int& x, int& y);
// The way Link faced on the touch screen then (a unit vector, y down; st_pad_a_tap); false: not known yet.
bool link_facing(float& x, float& y);
// Whether the player could move Link in the frame just run (st_pad_field); call once a frame, before the next runs.
bool link_free_frame();
// The pad's debug log (the pointer on / off, the blow): ST_PAD_DEBUG, or pad-debug.txt in the data folder.
void set_pad_debug(bool on);
bool pad_debug();

// Spirit Flute accessibility (st_hooks.cpp): exact pipe (0..5, -1 none) + blow override, and optional duet auto-pass.
void set_flute_override(int pipe, bool blow);
void set_flute_auto_duet(bool on);
// Auto Blow: while the stylus holds the flute's pipes, the flute hears a blow, once the pipe under Link's mouth has
// stayed put a few frames (sliding past a pipe does not sound it).
// The blow buttons: the pipe the flute is held at sounds at once. Held: any pipe, also while sliding. Tail: the button is
// let go and the tap's note plays on, only on the pipe it started on.
enum class Breath { None, Held, Tail };
void set_flute_breath(Breath breath);
int flute_pipe();   // the pipe the slide has under Link's mouth (0..5)
int flute_slide();  // raw slide value at r0 + 0x2B8 in st_flute_screen
bool in_duet();     // true while a Lokomo duet update is active
// What touches the flute's screen: the stick's own stylus, or a finger, the mouse or another touch.
enum class Pen { Up, Stick, Touch };
void set_flute_pen(Pen pen);
void set_flute_auto_blow(bool on);
void clear_duet_override();
// Once a frame: the duet's override lapses a second after the duet's update stops running (the duet ended).
void duet_frame();
// Once a frame: true while the Spirit Flute is out (its update ran in the last few frames).
bool flute_frame();

}  // namespace st
