#include "st_flute_buttons.hpp"

#include <algorithm>
#include <cctype>

#ifndef __ANDROID__
#include "menu_model.hpp"
#endif

namespace st::flute_buttons {
namespace {

bool is_face_button(int pad) {
    return pad == ntr::kPadSouth || pad == ntr::kPadEast || pad == ntr::kPadWest || pad == ntr::kPadNorth;
}

// Physical preset mode: Nintendo (A=E,B=S,X=N,Y=W), Xbox (A=S,B=E,X=W,Y=N), or A/B-only swap (A=S,B=E,X=N,Y=W)
// keeps the 3 flute face pipes on Left/Top/Right and bottom face (kPadSouth) as Back so the player always has a clean exit.
// Any custom remapping of face buttons (e.g. moving Y to LB) is followed directly.
bool uses_preset_face_positions(const ntr::ButtonMap& map) {
    const int a = map.pad[ntr::kDsA], b = map.pad[ntr::kDsB], x = map.pad[ntr::kDsX], y = map.pad[ntr::kDsY];
    const bool nint = (a == ntr::kPadEast && b == ntr::kPadSouth && x == ntr::kPadNorth && y == ntr::kPadWest);
    const bool xbox = (a == ntr::kPadSouth && b == ntr::kPadEast && x == ntr::kPadWest && y == ntr::kPadNorth);
    const bool ab_swap = (a == ntr::kPadSouth && b == ntr::kPadEast && x == ntr::kPadNorth && y == ntr::kPadWest);
    return nint || xbox || ab_swap;
}

std::string fallback_key_name(int scancode) {
    if (scancode >= 30 && scancode <= 38) return std::string(1, char('1' + (scancode - 30)));
    if (scancode == 39) return "0";
    if (scancode >= 4 && scancode <= 29) return std::string(1, char('A' + (scancode - 4)));
#ifndef __ANDROID__
    if (ntr::menu_key_name) return ntr::menu_key_name(scancode);
#endif
    return "Key " + std::to_string(scancode);
}

int face_label_for_pad(int pad_button, const std::array<int, 4>& pad_face) {
    if (pad_button >= ntr::kPadSouth && pad_button <= ntr::kPadNorth) return pad_face[size_t(pad_button)];
    return 0;
}

bool table_uses_pad(int pad_button, const PipeTable& table) {
    for (const PipeBinding& row : table) {
        if (row.pad_button == pad_button) return true;
    }
    return false;
}

}  // namespace

bool parse_setting(const std::string& value) {
    std::string lower;
    lower.reserve(value.size());
    for (unsigned char c : value) {
        if (!std::isspace(c)) lower.push_back(char(std::tolower(c)));
    }
    return lower == "1" || lower == "true" || lower == "on";
}

bool flute_hooks_available(const std::string& game_code, int /*revision*/) {
    // Only BKIE (USA) has the 5 Spirit Flute / duet hooks in config/bkie/hooks.txt.
    // BKIP and BKIP1 (Europe) currently lack them.
    return game_code == "BKIE";
}

const PipeBinding* find_pipe_row(int pipe, const PipeTable& table) {
    for (const PipeBinding& row : table) {
        if (row.pipe == pipe) return &row;
    }
    return nullptr;
}

int resolve_pipe_pad(int pipe, const ntr::ButtonMap& map, const PipeTable& table) {
    const PipeBinding* row = find_pipe_row(pipe, table);
    if (!row) return ntr::kPadNone;
    // On standard presets (Nintendo, Xbox, or A/B swap), face-button pipes stay on their physical positions
    // (Left/Top/Right face buttons on every controller) and D-pad pipes stay on D-pad Left/Up/Right.
    if (uses_preset_face_positions(map)) {
        if (!is_face_button(row->pad_button) && row->ds_button >= 0 && row->ds_button < ntr::kDsButtons) {
            const int mapped = map.pad[size_t(row->ds_button)];
            if (mapped != ntr::kPadNone) return mapped;
        }
        return row->pad_button;
    }
    // Custom remapping: follow the player's ButtonMap for the canonical DS button.
    if (row->ds_button >= 0 && row->ds_button < ntr::kDsButtons) {
        const int mapped = map.pad[size_t(row->ds_button)];
        if (mapped != ntr::kPadNone) return mapped;
    }
    return row->pad_button;
}

int resolve_back_pad(const ntr::ButtonMap& map, const PipeTable& table) {
    auto used_by_pipe = [&](int candidate) {
        if (candidate == ntr::kPadNone) return true;
        for (int p = 0; p < kPipeCount; p++) {
            if (resolve_pipe_pad(p, map, table) == candidate) return true;
        }
        return false;
    };
    if (uses_preset_face_positions(map) && !table_uses_pad(ntr::kPadSouth, table) && !used_by_pipe(ntr::kPadSouth)) {
        return ntr::kPadSouth;
    }
    const int ds_b = map.pad[ntr::kDsB];
    if (!used_by_pipe(ds_b)) return ds_b;
    // Never leave the player without a way out: if all face buttons are pipes (e.g. kAltShoulderFaceLayout),
    // fall back to Start/Menu, then any free face or D-pad button.
    for (int cand : {ntr::kPadSouth, ntr::kPadStart, ntr::kPadEast, ntr::kPadWest, ntr::kPadNorth, ntr::kPadDown}) {
        if (!used_by_pipe(cand)) return cand;
    }
    return ntr::kPadStart;
}

uint32_t flute_pad_bits(int pad, uint32_t bits, const ntr::ButtonMap& map, const PipeTable& table) {
    if (pad < 0 || pad >= ntr::kPadCount) return bits;
    if (pad == resolve_back_pad(map, table)) return ntr::KeyB;
    return pipe_from_pad_mask(1u << uint32_t(pad), map, true, true, table) >= 0 ? 0u : bits;
}

int resolve_pipe_key(int pipe, const ntr::ButtonMap& /*map*/, const PipeTable& table) {
    const PipeBinding* row = find_pipe_row(pipe, table);
    return row ? row->scancode : 0;
}

int pipe_from_pad_mask(uint32_t pad_down_mask, const ntr::ButtonMap& map, bool setting_on, bool flute_out,
                       const PipeTable& table, bool text_box_open) {
    if (!setting_on || !flute_out || text_box_open || pad_down_mask == 0) return -1;
    const int back = resolve_back_pad(map, table);
    for (const PipeBinding& row : table) {
        const int pad = resolve_pipe_pad(row.pipe, map, table);
        if (pad < 0 || pad >= ntr::kPadCount || pad == back) continue;
        if (pad_down_mask & (1u << uint32_t(pad))) return row.pipe;
    }
    return -1;
}

int pipe_from_keys(const std::function<bool(int scancode)>& key_down, const ntr::ButtonMap& map, bool flute_out,
                   const PipeTable& table, bool text_box_open) {
    if (!flute_out || text_box_open || !key_down) return -1;
    for (const PipeBinding& row : table) {
        const int sc = resolve_pipe_key(row.pipe, map, table);
        if (sc > 0 && key_down(sc)) return row.pipe;
    }
    return -1;
}

int DuetNoteGate::step(int pipe, bool in_duet) {
    if (!in_duet) {
        held_pipe_ = pipe;
        held_frames_ = pipe >= 0 ? 1 : 0;
        return pipe;
    }
    if (pipe < 0) {
        held_pipe_ = -1;
        held_frames_ = 0;
        return -1;
    }
    if (pipe != held_pipe_) {
        held_pipe_ = pipe;
        held_frames_ = 1;
        return pipe;
    }
    if (held_frames_ < kDuetNoteFrames) {
        held_frames_++;
        return pipe;
    }
    // Still held past one short duet note: silence until released or another pipe is pressed.
    return -1;
}

void DuetNoteGate::reset() {
    held_pipe_ = -1;
    held_frames_ = 0;
}

std::string pipe_label(int pipe, InputDevice device, ntr::icons::Family family, const std::array<int, 4>& pad_face,
                       const ntr::ButtonMap& map, bool use_icons, const PipeTable& table) {
    const PipeBinding* row = find_pipe_row(pipe, table);
    if (!row) return "";
    if (device == InputDevice::Touch) return std::to_string(pipe + 1);
    if (device == InputDevice::Keyboard) {
        const int sc = resolve_pipe_key(pipe, map, table);
        if (use_icons) {
            if (const std::string ic = ntr::icons::key_icon(sc); !ic.empty()) return ic;
        }
        return fallback_key_name(sc);
    }
    const int pad = resolve_pipe_pad(pipe, map, table);
    if (pad == ntr::kPadNone) return "";
    if (use_icons) {
        const int face = face_label_for_pad(pad, pad_face);
        if (const std::string ic = ntr::icons::button_icon(family, pad, face); !ic.empty()) return ic;
    }
#ifdef __ANDROID__
    if (pad == ntr::kPadLeft) return "Left";
    if (pad == ntr::kPadUp) return "Up";
    if (pad == ntr::kPadRight) return "Right";
    if (pad == ntr::kPadDown) return "Down";
    if (pad == ntr::kPadLeftShoulder) return "LB";
    if (pad == ntr::kPadRightShoulder) return "RB";
    if (pad == ntr::kPadStart) return "Start";
    if (pad == ntr::kPadBack) return "Back";
    if (is_face_button(pad)) return std::to_string(pipe + 1);
    return "";
#else
    return ntr::pad_label(pad_face, pad);
#endif
}

int probe_staff_diamond_pipe(const ntr::ObjRect& /*obj*/, int /*screen*/, NoteState& out_state) {
    // Needs measuring: OAM tile numbers and palette indices for the 6 coloured diamond notes in ov063 / Collection.
    out_state = NoteState::Normal;
    return -1;
}

std::vector<StaffNote> collect_staff_notes(const std::vector<ntr::ObjRect>& objs, int screen,
                                           const DiamondProbe& probe) {
    std::vector<StaffNote> notes;
    if (!probe) return notes;
    for (size_t i = 0; i < objs.size(); i++) {
        const ntr::ObjRect& o = objs[i];
        NoteState st = NoteState::Normal;
        const int pipe = probe(o, screen, st);
        if (pipe < 0 || pipe >= kPipeCount) continue;
        StaffNote n;
        n.ds_x = (o.x0 + o.x1) * 0.5f;
        n.ds_y = (o.y0 + o.y1) * 0.5f;
        n.ds_size = std::max(o.w(), o.h());
        n.pipe = pipe;
        n.oam_index = int(i);
        n.screen = screen;
        n.state = st;
        notes.push_back(n);
    }
    return notes;
}

int probe_song_stone_song(const Peek32& /*peek*/) {
    // Needs measuring: song stone actor fourcc/vtable and song index field (0..4 matching kFluteSongs).
    return -1;
}

bool probe_song_stone_note_start(const Peek32& /*peek*/, int& out_pipe, uint32_t& out_seq) {
    // Needs measuring: hook/state where a singing song stone starts a note (pipe 0..5 + sequence counter).
    out_pipe = -1;
    out_seq = 0;
    return false;
}

int probe_song_stone_bubbles(const Peek32& /*peek*/, const st::prompt::Matrices& /*cam*/, StoneBubble* /*out*/,
                             int /*max_count*/) {
    // Needs measuring: 3D bubble particle positions + pipe colours projected via cam.
    return 0;
}

void SongStoneTracker::reset() {
    at_stone_ = false;
    flute_was_out_ = false;
    show_row_ = false;
    known_song_ = -1;
    last_note_seq_ = 0;
    has_note_seq_ = false;
    row_notes_.clear();
    bubbles_.clear();
}

void SongStoneTracker::update(bool listening, bool flute_active, uint32_t scene_id, bool song_completed,
                              const Peek32& peek, const st::prompt::Matrices* cam, const SongStoneProbes& probes) {
    // Leaving the area clears all stone state immediately.
    if (has_scene_ && scene_id != last_scene_) {
        reset();
    }
    last_scene_ = scene_id;
    has_scene_ = true;

    // Song completed or flute put away after being taken out at the stone clears the row.
    if (song_completed || (flute_was_out_ && !flute_active)) {
        reset();
        return;
    }

    bubbles_.clear();
    if (listening) {
        at_stone_ = true;
        // 1. Check if the stone's song is known directly (fills whole row at once).
        if (probes.song && peek) {
            const int song = probes.song(peek);
            if (song >= 0 && song < st::actions::Flute::kSongCount && song != known_song_) {
                known_song_ = song;
                row_notes_.clear();
                int len = 0;
                if (const int* notes = st::actions::song_notes(song, len)) {
                    for (int i = 0; i < len && i < kMaxRowNotes; i++) row_notes_.push_back(notes[i]);
                }
            }
        }
        // 2. Check if the stone started a note (fills row note-by-note if song wasn't known directly).
        if (known_song_ < 0 && probes.note_start && peek) {
            int pipe = -1;
            uint32_t seq = 0;
            if (probes.note_start(peek, pipe, seq) && pipe >= 0 && pipe < kPipeCount) {
                if (!has_note_seq_ || seq != last_note_seq_) {
                    has_note_seq_ = true;
                    last_note_seq_ = seq;
                    if (int(row_notes_.size()) < kMaxRowNotes) row_notes_.push_back(pipe);
                }
            }
        }
        // 3. Collect projected 3D light bubbles while listening (hidden once flute is out).
        if (!flute_active && probes.bubbles && peek && cam) {
            StoneBubble buf[16];
            const int n = std::clamp(probes.bubbles(peek, *cam, buf, 16), 0, 16);
            for (int i = 0; i < n; i++) {
                if (buf[i].pipe >= 0 && buf[i].pipe < kPipeCount) bubbles_.push_back(buf[i]);
            }
        }
    }

    if (flute_active) {
        if (at_stone_) {
            flute_was_out_ = true;
            show_row_ = !row_notes_.empty();
        } else {
            // Away from a stone: never show a song row.
            show_row_ = false;
            row_notes_.clear();
        }
    } else {
        // While listening with no bubbles available, show the row as it fills in; once not listening, hide it.
        show_row_ = listening && bubbles_.empty() && !row_notes_.empty();
        if (!listening) {
            at_stone_ = false;
            known_song_ = -1;
            has_note_seq_ = false;
            row_notes_.clear();
        }
    }
}

std::array<PipeSpot, kPipeCount> find_upper_pipe_spots(const std::vector<ntr::ObjRect>& top_objs,
                                                       float badge_y_offset, float badge_radius) {
    std::array<PipeSpot, kPipeCount> out{};
    for (int i = 0; i < kPipeCount; i++) out[size_t(i)].pipe = i;
    const float min_x = badge_radius;
    const float max_x = 256.0f - badge_radius;
    const float min_y = badge_radius;
    const float max_y = 192.0f - badge_radius;
    for (const ntr::ObjRect& o : top_objs) {
        const int tile = int(o.a2 & 0x3FFu);
        if (tile != 0 || o.palette < 2 || o.palette > 7) continue;
        if (std::abs(o.w() - 64.0f) > 1.0f || std::abs(o.h() - 64.0f) > 1.0f) continue;
        const int pipe = o.palette - 2;
        const float cx = (o.x0 + o.x1) * 0.5f;
        const float cy = o.y0 + badge_y_offset;
        const bool in_bounds = cx >= min_x && cx <= max_x && cy >= min_y && cy <= max_y;
        out[size_t(pipe)] = {pipe, cx, cy, in_bounds};
    }
    return out;
}

int find_mouthpiece_pipe(const std::vector<ntr::ObjRect>& top_objs) {
    for (const ntr::ObjRect& o : top_objs) {
        const int tile = int(o.a2 & 0x3FFu);
        if (tile != 64 && tile != 68 && tile != 72) continue;
        if (o.palette < 2 || o.palette > 7) continue;
        if (o.x0 >= 116.0f && o.x0 <= 132.0f) return o.palette - 2;
    }
    return -1;
}

std::array<PipeSpot, kPipeCount> find_touch_pipe_spots(const std::vector<ntr::ObjRect>& touch_objs,
                                                       float badge_y_offset, float badge_radius) {
    std::array<PipeSpot, kPipeCount> out{};
    for (int i = 0; i < kPipeCount; i++) out[size_t(i)].pipe = i;
    const float min_x = badge_radius, max_x = 256.0f - badge_radius;
    // (below the coloured rims, which a duet's notes are told by)
    const float min_y = float(ntr::kFluteCropY) + 13.0f + badge_radius, max_y = 192.0f - badge_radius;
    for (const ntr::ObjRect& o : touch_objs) {
        if (int(o.a2 & 0x3FFu) != 40 || o.palette < 2 || o.palette > 7) continue;
        if (std::abs(o.w() - 64.0f) > 1.0f || std::abs(o.h() - 64.0f) > 1.0f) continue;
        const int pipe = o.palette - 2;
        const float cx = (o.x0 + o.x1) * 0.5f;
        out[size_t(pipe)] = {pipe, cx, std::clamp(o.y0 + badge_y_offset, min_y, max_y), cx >= min_x && cx <= max_x};
    }
    return out;
}

bool any_pipe_visible(const std::array<PipeSpot, kPipeCount>& spots) {
    for (const PipeSpot& s : spots) {
        if (s.visible) return true;
    }
    return false;
}

bool has_pipe_sprites(const std::vector<ntr::ObjRect>& top_objs, const std::vector<ntr::ObjRect>& touch_objs) {
    if (any_pipe_visible(find_upper_pipe_spots(top_objs))) return true;
    return any_pipe_visible(find_touch_pipe_spots(touch_objs));
}

std::array<PipeSpot, kPipeCount> compute_pipe_spots(int slide_raw, const PipeSlideParams& params) {
    std::array<PipeSpot, kPipeCount> out{};
    const float dx = (float(slide_raw) - params.slide_center) * params.px_per_unit;
    const float min_x = params.badge_radius;
    const float max_x = 256.0f - params.badge_radius;
    const float min_y = float(ntr::kFluteCropY) + params.badge_radius;
    const float max_y = 192.0f - params.badge_radius;
    for (int i = 0; i < kPipeCount; i++) {
        const float x = params.base_x[size_t(i)] + dx;
        const float y = params.badge_y;
        const bool in_bounds = x >= min_x && x <= max_x && y >= min_y && y <= max_y;
        out[size_t(i)] = {i, x, y, in_bounds};
    }
    return out;
}

WindowPoint ds_to_window(const ntr::Views& views, int screen_layer, float ds_x, float ds_y, int wide_extra,
                         int wide_layer, bool flute_cropped) {
    WindowPoint out;
    const bool is_top = screen_layer == 0;
    const bool shown = is_top ? views.top_shown : views.bottom_shown;
    const ntr::Rect& r = is_top ? views.top : views.bottom;
    if (!shown || r.w <= 0.0f || r.h <= 0.0f) return out;
    if (ds_x < 0.0f || ds_x >= 256.0f || ds_y < 0.0f || ds_y >= 192.0f) return out;

    const int extra = is_top ? (wide_layer != 1 ? wide_extra : 0) : (wide_layer != 0 ? wide_extra : 0);
    const float total_w = 256.0f + 2.0f * float(extra);
    out.scale_x = r.w / total_w;
    out.x = r.x + (ds_x + float(extra)) * out.scale_x;

    if (!is_top && flute_cropped) {
        if (ds_y < float(ntr::kFluteCropY)) return out;
        const float span = 192.0f - float(ntr::kFluteCropY);
        out.scale_y = r.h / span;
        out.y = r.y + (ds_y - float(ntr::kFluteCropY)) * out.scale_y;
    } else {
        out.scale_y = r.h / 192.0f;
        out.y = r.y + ds_y * out.scale_y;
    }
    out.visible = out.x >= r.x && out.x <= r.x + r.w && out.y >= r.y && out.y <= r.y + r.h;
    return out;
}

}  // namespace st::flute_buttons
