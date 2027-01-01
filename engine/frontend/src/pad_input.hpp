// Input from an on-screen pad (the Android app's controls, frontend/android): set from any thread, read by the frontend.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "layout.hpp"

namespace ntr::pad {

extern std::atomic<uint32_t> held;  // DS buttons held on the pad (ntr::Key bits)
extern std::atomic<uint32_t> pressed;  // DS buttons pressed on the pad since the frontend last took them
extern std::atomic<bool> blow;      // the Mic button: the microphone hears a shout
extern std::atomic<bool> blow_sample; // the Blow button: the microphone hears the bundled blow sample
extern std::atomic<bool> lid;       // the Lid button: the DS is closed
extern std::atomic<int> show;       // a screen layout asked for (0 touch screen, 1 top screen, 2 both); -1: none
extern std::atomic<int> smooth;     // the picture filter asked for (0 sharp pixels, 1 smooth); -1: none
extern std::atomic<int> stretch;    // picture size asked for (0 Fit, 1 Stretch); -1: none
extern std::atomic<int> screen_filter;    // post-processing ScreenFilter (0 None..10 DsColour); -1: none
extern std::atomic<int> filter_strength;  // filter strength 0..100%; -1: none
extern std::atomic<int> upscaler;         // spatial Upscaler (0 Off, 1 FSR, 2 GSR); -1: none
extern std::atomic<int> upscaler_sharpness; // upscaler sharpness 0..100%; -1: none
extern std::atomic<int> link_outfit;      // Spirit Tracks: Link's outfit (0 story, 1 green, 2 uniform); -1: no change
extern std::atomic<bool> link_outfit_ok;  // Spirit Tracks: release has verified HasRecruitUniform() addresses
extern std::atomic<int> mix_volumes;      // music, effects << 8, low health beep << 16, each 0..100%; -1: none
extern std::atomic<int> master_volume;    // master volume 0..100%; -1: none
extern std::atomic<int> audio_mode;       // enhanced audio: 0 Off, 1 Stereo, 2 Headphones, 3 5.1, 4 7.1; -1: none
extern std::atomic<int> audio_quality;    // ...its rate: 0 48 kHz, 1 96 kHz; -1: none
extern std::atomic<int> music;            // 0 the game's, 1 enhanced, 2 the player's files; -1: none
extern std::atomic<int> music_made, music_all;  // how many of the enhanced songs are there
extern std::atomic<bool> fps;       // the FPS counter is shown
extern std::atomic<int> fps_corner; // where, on the picture: 0 top left, 1 top right, 2 bottom left, 3 bottom right
extern std::atomic<int> game_fps10; // the game's frames per second over the last second, x10 (for the menu)
extern std::atomic<int> picture_fps10; // the pictures a second given to the display, x10 (those between frames too)
extern std::atomic<int64_t> panel_at;    // the panel's refresh, from Java (panel_clock.hpp)
extern std::atomic<double> panel_every;
extern std::atomic<int> state_save;  // save a state to this slot (1-12; 0: none)
extern std::atomic<int> state_load;  // load the state in this slot
extern std::atomic<int> video;       // a renderer asked for: (GPU ? 1 : 0) << 8 | internal resolution; -1: none
extern std::atomic<bool> gpu_failed; // the GPU renderer could not start (software only)
extern std::atomic<bool> resume_request;  // write the resume state now (the app is about to quit)
extern std::atomic<bool> resume_done;     // the resume state asked for is written (or could not be)
extern std::atomic<int> stick_x, stick_y;  // the on-screen analog stick, -1000..1000 (y down); 0, 0 at rest
extern std::atomic<int> stick_mode;        // the analog stick moves Link (1) or the D-pad does (0); -1: no change
extern std::atomic<int> textures;          // 3D texture filter (0 off, 1 smooth, 2..4 xBR 2x..4x, 5..7 HQ2x..4x); -1: no change
extern std::atomic<int> link_clothes;      // Link's clothes (0 original, 1 red, 2 blue, 3 purple); -1: no change
extern std::atomic<bool> link_clothes_ok;  // the ROM had the costume textures (published at startup for Android menu)
extern std::atomic<int> compute;           // the compute renderer asked for (1) or the OpenGL one (0); -1: no change
extern std::atomic<bool> compute_failed;   // the compute renderer cannot run on this phone (the OpenGL one does)
extern std::atomic<int> interpolate;       // the 3D at 60 fps asked for (1 on, 0 off); -1: no change
extern std::atomic<int> autosave_minutes;  // minutes of play between autosaves (0: off); -1: no change
extern std::atomic<int> frame_rate;        // 3D frame rate (0 off, 1 60, 2 120, 3 144, 4 165, 5 240); -1: no change
extern std::atomic<int> smooth_cuts;       // smooth camera cuts (0 off, 1 on); -1: no change
extern std::atomic<int> cinema_bars;       // cinema bars (0 off, 1 cutscenes, 2 always); -1: no change
extern std::atomic<int> cinema_dof;        // depth of field (0 off, 1 cutscenes, 2 always); -1: no change
extern std::atomic<int> rt_light;          // real-time lighting (0 off, 1 on); -1: no change
extern std::atomic<int> contact_shadows;   // contact shadows (0 off, 1 soft, 2 strong); -1: no change
extern std::atomic<int> glow;              // glow / bloom (0 off, 1 soft, 2 strong); -1: no change
extern std::atomic<int> fixes;             // the 3D fixes asked for (bits: 1 fewer seams, 2 stable textures); -1: no change
extern std::atomic<int> wide_mode;         // widescreen asked for (0 off, 1 16:9, 2 21:9, 3 16:10); -1: no change
extern std::atomic<int> hd_text;           // HD vector dialogue text (0 off, 1 on); -1: no change
extern std::atomic<int> subtitles;         // top text on touch (0 off, 1 on); -1: no change
extern std::atomic<int> minimap;           // the phone's Minimap switch, for the Single layout's (0 off, 1 on); -1: no change
extern std::atomic<int> minimap_told;      // ...and back: switched in the picture ("Hide"), for the phone's menu; -1: nothing new
extern std::atomic<int> minimap_hints;     // the hints beside the Single minimap (0 off, 1 on); -1: no change
extern std::atomic<int> vehicle_hints;     // the buttons' names on the ship and the train (0 off, 1 on); -1: no change
extern std::atomic<int> trophy_popups;     // the banner as an achievement is unlocked (0 off, 1 on); -1: no change
extern std::atomic<int> one_camera;        // boss fights over both screens (0 two halves, 1 one camera); -1: no change
extern std::atomic<int> single_one_camera; // ...every such scene in the Single layout
extern std::atomic<int> dual_boss;         // two displays: boss fights / two-screen scenes (0 Separate, 1 One picture); -1: no change
extern std::atomic<int> pad_mode;          // the controls (0 Auto, 1 Controller, 2 Touch); -1: no change
extern std::atomic<int> train_opts;        // Spirit Tracks' Train controls (bits: 1 on, 2 reverse detent, 4 queued switches), or Phantom Hourglass's Ship controls (bit 1 on); -1: no change
extern std::atomic<int> pad_play;          // Button actions (0 off, 1 on); -1: no change
// The vehicle controls on the touch screen (touch_zones.hpp). The game sets the mode (ntr::VehicleMode, 0 none) every
// frame; DsPad.java asks for it (nativeVehicleMode) and steps aside while it is set, so every finger is the game's.
extern std::atomic<int> vehicle_mode;
extern std::atomic<bool> ship_left;       // Phantom Hourglass's lever is at the left edge (its Hand Setting: Left-handed); Spirit Tracks' too
extern std::atomic<int> vehicle_scale;    // the drawn controls' size, percent (100 normal)
extern std::atomic<int> vehicle_opacity;  // and how solid, percent
extern std::atomic<int> vehicle_flags;    // bits: 1 the touch zones on, 2 classic stylus, 4 the throttle on the left (3: no drawn train controls)
extern std::atomic<bool> vehicle_zones_on;  // the zones are actually up (DsPad follows this, not mode alone)
extern std::atomic<int> aim_mode;  // Item aiming (0 Item-aware, 1 Classic pointer, 2 Targets, 3 One button); -1: no change
extern std::atomic<int> aim_speed;  // Aim speed (0..4); -1: no change
extern std::atomic<int> item_hold;  // Item hold (0 Hold, 1 Toggle); -1: no change
extern std::atomic<int> bombchu_mode;  // Bombchu (Phantom Hourglass: 0 Draw a route, 1 Drive it); -1: no change
extern std::atomic<int> text_speed;  // Text speed (0 as on the DS, 1 Fast, 2 Faster); -1: no change
extern std::atomic<int> dizziness;   // Dizziness (0 off, 1 as on the DS); -1: no change
extern std::atomic<int> hero_mode;   // Hero Mode (0 off, 1 on); -1: no change
extern std::atomic<int> cannon_assist;  // Cannon aim assist (0 / 1); -1: no change
extern std::atomic<int> lock_on;      // Lock-on (0 off, 1 on); -1: no change
extern std::atomic<int> quick_cycle;  // D-pad quick-cycle (0 off, 1 on); -1: no change
// Phantom Hourglass Phase 0 enhancement settings (-1: no change):
extern std::atomic<int> sail_speed;      // 0 Normal, 1 1.5x, 2 2x
extern std::atomic<int> sea_cam_invert;  // 0 off, 1 on
extern std::atomic<int> fishing_assist;  // 0 off, 1 on
extern std::atomic<int> auto_hourglass;  // 0 off, 1 on
extern std::atomic<int> auto_puzzles;  // 0 off, 1 on
extern std::atomic<int> goron_direct;  // 0 off, 1 on (gongoron_ph.hpp)
extern std::atomic<int> free_sailing;    // 0 off, 1 on (ph_sailing.hpp; USA only)
extern std::atomic<int> sailing_calls;   // 0 off, 1 on (ph_sea_calls.hpp)
extern std::atomic<int> free_cam;        // 0 off, 1 on
extern std::atomic<int> first_person_aim;  // 0 off, 1 over-shoulder bow aim (ST USA); -1: no change
extern std::atomic<int> adventure_menu;  // 0 off, 1 on
// A menu the game draws over itself is open (Phantom Hourglass's adventure menu): the phone's Back closes it
// (overlay_back, taken by the game thread) instead of asking to quit.
extern std::atomic<bool> overlay_open;
extern std::atomic<bool> overlay_back;
extern std::atomic<int> rumble;          // 0 off, 1 on
extern std::atomic<int> button_text;     // both games: button names in text (0 off, 1 on); -1: no change
extern std::atomic<bool> button_text_rules;  // the game has rules for it (set by the game; the phone shows the row)
extern std::atomic<int> button_icons;    // both games: buttons shown as icons (0 off, 1 on); -1: no change
extern std::atomic<int> action_prompt;   // 0 off, 1 on
extern std::atomic<int> prompt_style;    // its look (prompt::Style, action_prompt.hpp); -1: no change
extern std::atomic<int> pointer_speed;  // Pointer speed (0 Slow, 1 Normal, 2 Fast); -1: no change
extern std::atomic<int> virtual_stylus; // Virtual stylus (0 Off, 1 Fallback, 2 Always); -1: no change
extern std::atomic<int> choice_select;  // Choices with D-pad (0 off, 1 on); -1: no change
extern std::atomic<int> start_hold;     // Hold Start for menu (0 off, 1 on); -1: no change
extern std::atomic<bool> menu_chord;     // Android's menu took Select + Start: neither is the game's (menu_chord.hpp)
extern std::atomic<bool> start_menu_request;  // StartHold (start_hold.hpp) asked Android to open the menu
extern std::atomic<int> clock_hour;     // DS clock (-1 Real, 0..23 hour); -3: no change
extern std::atomic<int> clock_days;     // and its days after today, set before the hour
// The game waits between frames while this is set: the menu is open with Pause in this menu on (the phone's menu sets
// it through android_bridge.cpp; the PC's, the game's main thread).
extern std::atomic<bool> menu_hold;
// Spirit Tracks: Phantom Zelda (st_zelda.hpp). The setting (0 Drawn path, 1 Free move; -1: no change), the phone's
// ZELDA button held, and what the game says the key does now, for the button (0 she is not there, else 1 + the
// steering: 1 Link has the stick, 2 Zelda, 3 Drawn path, 4 drawing, 5 aboard her shield).
extern std::atomic<int> zelda_move;
extern std::atomic<bool> zelda_key;
extern std::atomic<int> zelda_hud;
// The phone's pad editor: its gamepad map ("pad_map" as in settings.ini), new when pad_map_new is set.
extern std::mutex pad_map_mutex;
extern std::string pad_map_text;
extern std::atomic<bool> pad_map_new;
// The screen swap's button (the phone's activity takes it) is an action of the vehicle driven now, not the swap.
extern std::atomic<bool> swap_taken;
// The vehicles' buttons from the phone's menu ("train_map", "boat_map" as in settings.ini; index: ntr::VehicleSet),
// new when vehicle_map_new is set (under pad_map_mutex too).
extern std::string vehicle_map_text[3];
extern std::atomic<bool> vehicle_map_new[3];
extern std::atomic<bool> unpaced;          // developer option (testing only): no 60 fps limit, no sound; not saved
// The minimap (Android, landscape): the screen not shown, drawn small in this rectangle of the window (pixels; w 0: off).
// DsPad.java places it (the bottom-left corner by default) and swaps the screens when it is tapped.
extern std::atomic<int> map_x, map_y, map_w, map_h;
extern std::atomic<int> left_clear;  // the phone's own buttons at the upper left reach this far in (pixels; 0: none shown)
extern std::atomic<int> top_clear;   // ...and those of the row along the top, at its left end
extern std::atomic<int> map_dy;      // the minimap is drawn this far up from its place (pixels): a text box is under it
// The game's own file list as drawn in the Single layout (window pixels; w 0: not up): DsPad's buttons over it step aside.
extern std::atomic<int> list_x, list_y, list_w, list_h;
// The phone's own buttons as shown over the picture (DsPad; window pixels): the Single minimap keeps off them.
void set_shown_boxes(std::vector<Rect> boxes);
std::vector<Rect> shown_boxes();
extern std::atomic<bool> map_hidden;  // the game shows no HUD now (a cutscene): the minimap is not drawn
extern std::atomic<bool> stylus_screen;  // a menu, a map or a conversation: the stylus does everything there (DsPad, Hide in menus)
extern std::atomic<bool> walking;    // Link walks (no scene, conversation, map, vehicle, or item held ready): the phone's
                                     // floating joystick may start over the picture (DsPad.java); the game sets it
extern std::atomic<int> map_hot;      // PC: its frame lit (0 idle, 1 the mouse over it or dragging, 2 the edit mode)

// Spirit Flute accessibility & single-screen duet layout.
extern std::atomic<bool> flute_active;  // the game is on the Spirit Flute / Duet screen
extern std::atomic<int> flute_pipe;     // held pipe button 0..5 (-1: none)
extern std::atomic<int> flute_song;     // one-shot song auto-play request 0..4 (-1: none)
extern std::atomic<int> flute_single;   // 1: single-screen flute/duet layout on, 0: off
extern std::atomic<bool> flute_auto_duet;  // optional Lokomo duet auto-pass (default off)
extern std::atomic<bool> flute_auto_blow;   // holding the flute's pipes blows by itself (default on)
extern std::atomic<bool> flute_buttons;     // per-pipe flute buttons & visual prompts (default off)
extern std::atomic<bool> flute_buttons_ok;  // true on releases with flute hooks
// Where the pipes' buttons are drawn on the touch screen, for a finger on them: x << 16 | y in window pixels, 0 none.
extern std::array<std::atomic<uint32_t>, 6> flute_spots;
extern std::atomic<int> flute_spot_reach;  // how far from a button's middle a finger still hits it (window pixels)
// The pipe whose button is at x, y (the nearest within reach), -1: none.
int flute_pipe_at(float x, float y);

// Physical keyboard map ("key_map" as in settings.ini), new when key_map_new is set.
extern std::mutex key_map_mutex;
extern std::string key_map_text;
extern std::atomic<bool> key_map_new;

// In-game Dev Menu bridge (Android JNI -> PH / ST frontend).
extern std::atomic<bool> dev_enabled;
extern std::atomic<bool> debug_overlay_state;
extern std::atomic<int> debug_overlay_req;   // -1: none, 0: off, 1: on
extern std::atomic<int> debug_speed_state;   // 0..3 (1x, 2x, 4x, 8x or 0=1x)
extern std::atomic<int> debug_speed_req;     // -1: none, >=0: speed index
extern std::atomic<bool> debug_hold_state;
extern std::atomic<int> debug_hold_req;      // -1: none, 0: run, 1: hold/pause
extern std::atomic<int> debug_step_req;      // >0: step N frames
extern std::atomic<bool> debug_save_req;
extern std::atomic<bool> debug_load_req;
// The dev sandbox (save_sink.hpp): on or not, whether there is a dev save to start it on, and what the menu asks for.
extern std::atomic<bool> sandbox_state;
extern std::atomic<bool> sandbox_available;
extern std::atomic<int> sandbox_req;         // 0: none, 1: on (the dev save afresh), 2: off (the player's save)
// Dev states (dev_states.hpp): how many are kept, and what the menu asks for.
extern std::atomic<int> dev_states_count;
extern std::atomic<int> dev_state_req;       // 0: none, 1: quick save, 2: quick load

extern std::mutex dev_data_mutex;
extern std::vector<std::string> test_states_list;
extern std::string load_test_state_req;
extern std::vector<std::string> sandbox_saves_list;  // the story saves (dev/saves/, dev_save.hpp): their labels
extern int load_sandbox_save_req;                     // -1: none; else the story save to start the dev sandbox on
extern std::vector<std::string> warp_courses_list;
extern std::string warp_where_text;
extern std::string warp_armed_text;
extern std::atomic<int> warp_arm_course_req;  // -1: none
extern std::atomic<int> warp_arm_exit_req;    // -1: none
extern std::atomic<bool> warp_cancel_req;
extern std::atomic<bool> warp_now_req;        // set with warp_arm_*_req: go there at once (the phone's "Go now")
extern std::atomic<bool> warp_now_supported;  // the game can (ntr::dev::Adapter::can_warp_now; set by the game)

}  // namespace ntr::pad
