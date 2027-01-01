// The on-screen pad's shared state (pad_input.hpp): the Android app writes it, the frontend reads it.
#include "pad_input.hpp"

#include <cmath>
#include <utility>

namespace ntr::pad {
std::atomic<uint32_t> held{0};
std::atomic<uint32_t> pressed{0};
std::atomic<bool> blow{false};
std::atomic<bool> blow_sample{false};
std::atomic<bool> lid{false};
std::atomic<int> show{-1};
std::atomic<int> smooth{-1};
std::atomic<int> stretch{-1};
std::atomic<int> screen_filter{-1};
std::atomic<int> filter_strength{-1};
std::atomic<int> upscaler{-1};
std::atomic<int> upscaler_sharpness{-1};
std::atomic<int> link_outfit{-1};
std::atomic<bool> link_outfit_ok{false};
std::atomic<int> master_volume{-1};
std::atomic<int> mix_volumes{-1};
std::atomic<int> audio_mode{-1};
std::atomic<int> audio_quality{-1};
std::atomic<int> music{-1};
std::atomic<int> music_made{0}, music_all{0};
std::atomic<bool> fps{false};
std::atomic<int> fps_corner{1};
std::atomic<int> game_fps10{0};
std::atomic<int> picture_fps10{0};
std::atomic<int64_t> panel_at{0};
std::atomic<double> panel_every{0};
std::atomic<int> state_save{0};
std::atomic<int> state_load{0};
std::atomic<int> video{-1};
std::atomic<bool> gpu_failed{false};
std::atomic<bool> resume_request{false};
std::atomic<int> stick_x{0}, stick_y{0};
std::atomic<int> stick_mode{-1};
std::atomic<int> textures{-1};
std::atomic<int> link_clothes{-1};
std::atomic<bool> link_clothes_ok{false};
std::atomic<int> fixes{-1};
std::atomic<int> interpolate{-1};
std::atomic<int> frame_rate{-1};
std::atomic<int> autosave_minutes{-1};
std::atomic<int> smooth_cuts{-1};
std::atomic<int> cinema_bars{-1};
std::atomic<int> cinema_dof{-1};
std::atomic<int> rt_light{-1};
std::atomic<int> contact_shadows{-1};
std::atomic<int> glow{-1};
std::atomic<int> compute{-1};
std::atomic<bool> compute_failed{false};
std::atomic<bool> resume_done{false};
std::atomic<int> wide_mode{-1};
std::atomic<int> hd_text{-1};
std::atomic<int> subtitles{-1};
std::atomic<int> minimap{-1};
std::atomic<int> minimap_told{-1};
std::atomic<int> minimap_hints{-1};
std::atomic<int> vehicle_hints{-1};
std::atomic<int> trophy_popups{-1};
std::atomic<int> one_camera{-1};
std::atomic<int> single_one_camera{-1};
std::atomic<int> dual_boss{-1};
std::atomic<int> pad_play{-1};
std::atomic<int> train_opts{-1};
std::atomic<int> vehicle_mode{0};
std::atomic<bool> ship_left{false};
std::atomic<int> vehicle_scale{100};
std::atomic<int> vehicle_opacity{60};
std::atomic<int> vehicle_flags{3};
std::atomic<bool> vehicle_zones_on{false};
std::atomic<int> pad_mode{-1};
std::atomic<int> aim_mode{-1};
std::atomic<int> aim_speed{-1};
std::atomic<int> pointer_speed{-1};
std::atomic<int> virtual_stylus{-1};
std::atomic<int> choice_select{-1};
std::atomic<int> start_hold{-1};
std::atomic<bool> menu_chord{false};
std::atomic<bool> start_menu_request{false};
std::atomic<int> clock_hour{-3}, clock_days{0};
std::atomic<bool> menu_hold{false};
std::atomic<int> item_hold{-1};
std::atomic<int> bombchu_mode{-1};
std::atomic<int> text_speed{-1};
std::atomic<int> dizziness{-1};
std::atomic<int> hero_mode{-1};
std::atomic<int> cannon_assist{-1};
std::atomic<int> lock_on{-1};
std::atomic<int> quick_cycle{-1};
std::atomic<int> sail_speed{-1};
std::atomic<int> sea_cam_invert{-1};
std::atomic<int> fishing_assist{-1};
std::atomic<int> auto_hourglass{-1};
std::atomic<int> auto_puzzles{-1};
std::atomic<int> goron_direct{-1};
std::atomic<int> free_sailing{-1};
std::atomic<int> sailing_calls{-1};
std::atomic<int> free_cam{-1};
std::atomic<int> first_person_aim{-1};
std::atomic<int> adventure_menu{-1};
std::atomic<bool> overlay_open{false};
std::atomic<bool> overlay_back{false};
std::atomic<int> rumble{-1};
std::atomic<int> action_prompt{-1};
std::atomic<int> prompt_style{-1};
std::atomic<int> zelda_move{-1};
std::atomic<bool> zelda_key{false};
std::atomic<int> zelda_hud{0};
std::atomic<int> button_text{-1};
std::atomic<int> button_icons{-1};
std::atomic<bool> button_text_rules{true};
std::mutex pad_map_mutex;
std::string pad_map_text;
std::atomic<bool> pad_map_new{false};
std::atomic<bool> swap_taken{false};
std::string vehicle_map_text[3];
std::atomic<bool> vehicle_map_new[3] = {false, false, false};
std::atomic<bool> unpaced{false};  // developer option (testing only): no frame limit
std::atomic<int> map_x{0}, map_y{0}, map_w{0}, map_h{0};
std::atomic<int> list_x{0}, list_y{0}, list_w{0}, list_h{0};
static std::mutex boxes_mutex;
static std::vector<Rect> boxes;
void set_shown_boxes(std::vector<Rect> b) {
    std::lock_guard<std::mutex> lock(boxes_mutex);
    boxes = std::move(b);
}
std::vector<Rect> shown_boxes() {
    std::lock_guard<std::mutex> lock(boxes_mutex);
    return boxes;
}
std::atomic<bool> map_hidden{false};
std::atomic<int> left_clear{0}, top_clear{0};
std::atomic<int> map_dy{0};
std::atomic<bool> walking{false};
std::atomic<bool> stylus_screen{false};
std::atomic<int> map_hot{0};
std::atomic<bool> flute_active{false};
std::atomic<int> flute_pipe{-1};
std::atomic<int> flute_song{-1};
std::atomic<int> flute_single{1};
std::atomic<bool> flute_auto_duet{false};
std::atomic<bool> flute_auto_blow{true};
std::atomic<bool> flute_buttons{false};
std::atomic<bool> flute_buttons_ok{true};
std::array<std::atomic<uint32_t>, 6> flute_spots{};
std::atomic<int> flute_spot_reach{0};
int flute_pipe_at(float x, float y) {
    const float reach = float(flute_spot_reach.load());
    int best = -1;
    float best_dx = reach;
    for (int i = 0; i < 6; i++) {
        const uint32_t s = flute_spots[size_t(i)].load();
        if (!s) continue;
        const float dx = std::abs(x - float(s >> 16)), dy = std::abs(y - float(s & 0xFFFFu));
        if (dy <= reach && dx <= best_dx) best = i, best_dx = dx;
    }
    return best;
}

std::mutex key_map_mutex;
std::string key_map_text;
std::atomic<bool> key_map_new{false};

std::atomic<bool> dev_enabled{false};
std::atomic<bool> debug_overlay_state{false};
std::atomic<int> debug_overlay_req{-1};
std::atomic<int> debug_speed_state{0};
std::atomic<int> debug_speed_req{-1};
std::atomic<bool> debug_hold_state{false};
std::atomic<int> debug_hold_req{-1};
std::atomic<int> debug_step_req{0};
std::atomic<bool> debug_save_req{false};
std::atomic<bool> debug_load_req{false};
std::atomic<bool> sandbox_state{false};
std::atomic<bool> sandbox_available{false};
std::atomic<int> sandbox_req{0};
std::atomic<int> dev_states_count{0};
std::atomic<int> dev_state_req{0};

std::mutex dev_data_mutex;
std::vector<std::string> test_states_list;
std::string load_test_state_req;
std::vector<std::string> sandbox_saves_list;
int load_sandbox_save_req = -1;
std::vector<std::string> warp_courses_list;
std::string warp_where_text;
std::string warp_armed_text;
std::atomic<int> warp_arm_course_req{-1};
std::atomic<int> warp_arm_exit_req{-1};
std::atomic<bool> warp_cancel_req{false};
std::atomic<bool> warp_now_req{false};
std::atomic<bool> warp_now_supported{false};
}  // namespace ntr::pad
