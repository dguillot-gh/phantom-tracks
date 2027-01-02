// The logo strip, a trial (Launcher options > Play the openings): part of pc_launcher.cpp, kept apart from it. Nothing is
// drawn by us but plain areas and letters: the scene, the logos and the theme are the player's ROM's.
namespace {
constexpr uint32_t kPaper = 0xF6EDD4, kBark = 0x2B2016, kBarkHot = 0x46382A, kBrick = 0xB8452F, kPaperDim = 0x7D6C54, kDots = 0xB7A482;
const char* const kFlatNames[kFlatTabs] = {"Picture", "Sound", "Controls", "Game", "Files"};
double strip_fade(uint64_t since) { return std::min(1.0, double(SDL_GetTicks() - since) / 350.0); }
SDL_FRect cover_source(float iw, float ih, const SDL_FRect& r, float fx, float fy) {  // the part of a picture that fills `r`
    const float s = std::max(r.w / iw, r.h / ih), w = r.w / s, h = r.h / s;
    return {(iw - w) * fx, (ih - h) * fy, w, h};
}
}  // namespace
std::vector<int> Window::flat_options(const View& view) const {
    std::vector<int> rows;
    for (size_t i = 0; i < view.options.size(); i++) {
        const Option& o = view.options[i];
        const int tab = o.category == int(Category::Display) || o.category == int(Category::Graphics)       ? 0
                        : o.category == int(Category::Audio)                                                ? 1
                        : o.category == int(Category::Controls)                                             ? 2
                        : o.category == int(Category::Game) || o.category == int(Category::Accessibility)   ? 3 : -1;
        if (tab == flat_tab_ && o.kind != Option::Kind::Action && o.kind != Option::Kind::Text && !o.choices.empty()) rows.push_back(int(i));
    }
    return rows;
}
void Window::flat_open(bool open) {
    page_ = open ? 7 : 0;
    flat_row_ = flat_first_ = 0;
}
void Window::layout_strip(const View& view, std::vector<Stop>& stops) const {
    const auto add = [&](SDL_FRect at, int ui, int arg = 0) { Stop s; s.at = at; s.ui = ui; s.ui_arg = arg; stops.push_back(s); };
    const GameEntry& g = view.games[size_t(std::clamp(view.selected_game, 0, 1))];
    const float W = float(sbs_width(view));
    const StripPage p = strip_page(g.installed && !g.resume_time.empty(), view.boss_rush != nullptr, W);
    for (int i = 0; i < 2; i++) add({0, float(p.bar[i].y), float(kStripW), float(p.bar[i].h)}, kUiSelect, i);
    if (p.foot[0].w > 0) add(frect(p.foot[0]), kUiBossRush);
    add(frect(p.foot[1]), kUiSettings);
    add(frect(p.foot[2]), kUiQuit);
    if (page_ == 7) {
        float x = float(kFlatX + kFlatPad);
        for (int i = 0; i < kFlatTabs; i++) add({x + 133.0f * i, 112, 125, 42}, kUiFlatTab, i);
        const auto rows = flat_options(view);
        for (int i = 0; i < kFlatRows && flat_first_ + i < int(rows.size()); i++)
            add({x - 8, float(kFlatTop + kFlatRow * i), W - 40 - x + 8, float(kFlatRow)}, kUiFlatRow, flat_first_ + i);
        for (int i = 0; i < 3; i++) add({x + 190.0f * i, 654, 182, 36}, kUiFlatLink, i);
        return;
    }
    if (view.update_available || view.update_ready) add({W - 304, 30, 264, 38}, kUiUpdate);
    add(frect(p.play), kUiPlay);
    if (p.resume.w > 0) add(frect(p.resume), kUiContinue);
    add(frect(p.details), kUiDetails);
}
Action Window::flat_change(View& view, int option, int delta) {
    Option& o = view.options[size_t(option)];
    if (o.kind == Option::Kind::Slider) {
        const int to = std::clamp(o.chosen + delta, 0, int(o.choices.size()) - 1);
        if (to == o.chosen) return Action::None;
        o.chosen = to, changed_option = option;
        return Action::Changed;
    }
    Stop s;
    s.option = option, s.option_delta = delta, s.action = Action::Changed;
    return activate(view, {s}, 0);
}
Action Window::strip_key(View& view, int code) {
    const int sel = std::clamp(view.selected_game, 0, 1);
    const GameEntry& g = view.games[size_t(sel)];
    const bool resume = g.installed && !g.resume_time.empty();
    const auto pick = [&](int game) { return game == sel ? Action::None : (view.selected_game = game, Action::SelectGame); };
    const auto boss_rush = [&] {
#ifdef NTR_SUITE_BUILD
        if (!view.boss_rush) return;
        page_ = 6, scroll_y_ = 0, focus_ = 0;
        const auto on_page = layout(view);
        for (size_t i = 0; i < on_page.size(); i++)
            if (on_page[i].ui == kUiBrLaunch) focus_ = int(i);
#endif
    };
    if (code == kInMusic) return Action::ToggleMusic;
    if (code == kInQuit) return Action::Quit;
    if (page_ == 7) {
        const auto rows = flat_options(view);
        const int n = int(rows.size()), all = n + 3;
        const auto turn = [&](int by) { flat_tab_ = (flat_tab_ + by + kFlatTabs) % kFlatTabs, flat_first_ = 0; };
        if (code == kInCancel || code == kInSettings) flat_open(false);
        else if (code == kInFlip) turn(1), flat_row_ = 0;
        else if (code == kInUp || code == kInDown) {
            flat_row_ = std::clamp(flat_row_ + (code == kInDown ? 1 : -1), -1, all - 1);
            flat_first_ = flat_scroll(flat_first_, flat_row_, n);
        } else if (flat_row_ < 0) {
            if (code == kInLeft || code == kInRight) turn(code == kInLeft ? -1 : 1);
            else if (code == kInConfirm) flat_row_ = 0;
        } else if (flat_row_ < n) {
            if (code == kInLeft || code == kInRight || code == kInConfirm) return flat_change(view, rows[size_t(flat_row_)], code == kInLeft ? -1 : 1);
        } else if (code == kInConfirm) {
            const int link = flat_row_ - n;
            if (link == 2) return Action::ToggleMusic;
            flat_open(false);
            if (link == 0) nav_side(1), scroll_y_ = 0;
            else nav_options();
        } else if (code == kInLeft || code == kInRight) {
            flat_row_ = std::clamp(flat_row_ + (code == kInLeft ? -1 : 1), n, all - 1);
        }
        return Action::None;
    }
    const auto press = [&](int row) {
        switch (row) {
            case 0: return Action::Continue;
            case 1: return g.installed ? Action::Play : Action::Install;
            case 2: nav_game(), game_row_ = 0; break;
            case 3: boss_rush(); break;
            case 4: flat_open(true); break;
            case 5: return Action::Quit;
        }
        return Action::None;
    };
    const int first = resume ? 0 : 1, foot = view.boss_rush ? 3 : 4;
    strip_row_ = std::clamp(strip_row_, first, 5);
    if (strip_row_ == 3 && foot == 4) strip_row_ = 4;
    switch (code) {
        case kInUp:  // the strip from top to bottom: the two logos, then its foot
            if (strip_row_ > foot) { strip_row_--; break; }
            if (strip_row_ == foot) { strip_row_ = first; break; }
            return pick(0);
        case kInDown:
            if (strip_row_ >= 3) { strip_row_ = std::min(5, strip_row_ + 1); break; }
            if (sel == 0) return pick(1);
            strip_row_ = foot;
            break;
        case kInLeft: strip_row_ = strip_row_ >= 3 ? strip_row_ : std::max(first, strip_row_ - 1); break;
        case kInRight: strip_row_ = strip_row_ >= 3 ? first : std::min(2, strip_row_ + 1); break;
        case kInFlip: return pick(1 - sel);
        case kInConfirm: return press(strip_row_);
        case kInDetails: return press(2);
        case kInSettings: return press(4);
        case kInOptions: nav_options(); break;
        case kInBossRush: boss_rush(); break;
        case kInContinue: return resume ? Action::Continue : Action::None;
        case kInChangeRom: return g.installed ? Action::ChangeRom : Action::None;
        case kInUpdate:
            if ((view.update_available || view.update_ready) && !view.update_downloading)
                return view.update_ready ? Action::ApplyUpdate : Action::DownloadUpdate;
            break;
    }
    return Action::None;
}
SDL_Texture* Window::grey_logo(const std::shared_ptr<const ArtPixels>& p, int game) {
    Grey& g = greys_[game];
    if (g.of != p) {
        auto out = std::make_shared<ArtPixels>(*p);
        for (uint32_t& c : out->argb) {
            const uint32_t l = ((c >> 16 & 255) * 77 + (c >> 8 & 255) * 150 + (c & 255) * 29) >> 8;
            c = (c & 0xFF000000u) | l << 16 | l << 8 | l;
        }
        g.of = p, g.grey = out;
    }
    return art_texture(g.grey);
}
void Window::draw_strip_scene(const View& view, int game, double alpha, bool fresh_only) {
    if (alpha <= 0) return;
    const SDL_FRect r{float(kStripW), 0, float(sbs_width(view) - kStripW), 720};
    const auto put = [&](SDL_Texture* t, float w, float h, float fx, float fy, double a) {
        if (!t || w <= 0 || h <= 0 || a <= 0) return;
        const SDL_FRect src = cover_source(w, h, r, fx, fy);
        SDL_SetTextureAlphaMod(t, Uint8(a255(a)));
        SDL_RenderTexture(renderer_, t, &src, &r);
        SDL_SetTextureAlphaMod(t, 255);
    };
    const GameEntry& g = view.games[size_t(game)];
    int iw = 0, ih = 0;
    if (SDL_Texture* mine = g.background.empty() ? nullptr : ensure_file_texture(g.background, &iw, &ih, true)) {
        put(mine, float(iw), float(ih), .5f, .5f, alpha);
        return;
    }
    const OpeningShown shown = view.opening ? view.opening(game) : OpeningShown{};
    const bool usable = fresh_only ? shown.fresh : shown.frame || shown.expected;  // (not one that failed)
    SDL_Texture* video = usable ? video_texture(shown, game) : nullptr;
    double in = 0;
    if (!video) video_since_[game] = 0;
    else {
        const uint64_t now = SDL_GetTicks();
        if (!video_since_[game]) video_since_[game] = alpha < 1 || fresh_only ? 1 : std::max<uint64_t>(now, 1);
        in = view.splash_fade ? 1 : std::min(1.0, double(now - video_since_[game]) / 450.0);
        art_fading_ = art_fading_ || in < 1;
    }
    if (in < 1) {  // the ROM's painting until there is a video, our plain picture until there is that
        const ArtNow now = art_now(view, game);
        const auto art = [&](const std::shared_ptr<const ArtPixels>& p, double a, float fx, float fy) {
            if (p && a > 0) put(art_texture(p), float(p->w), float(p->h), fx, fy, a * alpha);
        };
        if (now.in < 1) art(plain(game), 1, launcher_plain::kFocusX, launcher_plain::kFocusY);
        if (now.fine < 1) art(now.art.plain, now.in, now.art.focus_x, now.art.focus_y);
        art(now.art.fine, now.in * now.fine, now.art.focus_x, now.art.focus_y);
    }
    if (video) put(video, float(videos_[game].w), float(videos_[game].h), .5f, .5f, alpha * smooth(in));
}
void Window::draw_strip(const View& view, const std::vector<Stop>& stops) {
    const int sel = std::clamp(view.selected_game, 0, 1);
    const float W = float(sbs_width(view));
    const uint64_t now = SDL_GetTicks();
    // The scene stays until the picked game's opening has its first picture, then fades to it. (None to come: to its painting.)
    if (strip_on_ < 0) strip_on_ = strip_pick_ = sel, strip_pick_at_ = now;
    if (sel != strip_pick_) strip_pick_ = sel, strip_pick_at_ = now;
    if (strip_to_ >= 0 && sel != strip_to_) {  // picked back in the middle of it: the other way round
        const double k = strip_fade(strip_fade_at_);
        std::swap(strip_on_, strip_to_);
        strip_fade_at_ = now - uint64_t((1 - k) * 350);
    }
    if (strip_to_ < 0 && sel != strip_on_) {
        const OpeningShown s = view.opening ? view.opening(sel) : OpeningShown{};
        const uint64_t waited = now - strip_pick_at_;
        if (s.fresh || (!s.expected && waited > 250) || waited > 2500) strip_to_ = sel, strip_fade_at_ = now;
        else art_fading_ = true;
    }
    if (strip_to_ >= 0 && (view.splash_fade || strip_fade(strip_fade_at_) >= 1)) {
        VideoTex& old = videos_[strip_on_];  // one video at a time, in the video memory too
        if (old.tex) SDL_DestroyTexture(old.tex);
        old = {nullptr, 0, 0, 0, old.failed};
        video_since_[strip_on_] = 0;
        strip_on_ = std::exchange(strip_to_, -1);
    }
    draw_strip_scene(view, strip_on_, 1, false);
    if (strip_to_ >= 0) {
        art_fading_ = true;
        draw_strip_scene(view, strip_to_, smooth(strip_fade(strip_fade_at_)), true);
    }
    flat_letters(view, true);
    const GameEntry& g = view.games[size_t(sel)];
    const bool resume = g.installed && !g.resume_time.empty();
    const StripPage p = strip_page(resume, view.boss_rush != nullptr, W);
    const auto hot = [&](int ui, int arg, int row) {
        for (size_t i = 0; i < stops.size(); i++)
            if (stops[i].ui == ui && stops[i].ui_arg == arg && int(i) == hover_ && !keys_) return true;
        return keys_ && page_ == 0 && row >= 0 && std::max(strip_row_, resume ? 0 : 1) == row;
    };
    const auto middle = [&](const SDL_FRect& r, const std::string& s, int size, uint32_t c) {
        const std::string t = fit(s, size, r.w - 8);
        text(r.x + (r.w - text_width(t, size)) / 2, bl(r.y + r.h / 2 + kSizes[size] * .36f, size), t, size, c);
    };
    // the strip
    round_rect({0, 0, float(kStripW), 720}, 0, kBark, 255);
    round_rect(frect(p.bar[sel]), 0, kPaper, 255);
    for (int i = 0; i < 2; i++) {
        const ArtNow a = art_now(view, i);
        const auto& logo = a.art.fine_logo ? a.art.fine_logo : a.art.plain_logo ? a.art.plain_logo : name_art(i);
        if (!logo || logo->w <= 0) continue;
        SDL_Texture* t = i == sel ? art_texture(logo) : grey_logo(logo, i);
        if (!t) continue;
        const SDL_FRect dst = frect(contain_rect(logo->w, logo->h, p.logo[i]));
        const Uint8 l = i == sel || hot(kUiSelect, i, -1) ? 255 : 185;
        SDL_SetTextureColorMod(t, l, l, l);
        SDL_SetTextureAlphaMod(t, 255);
        SDL_RenderTexture(renderer_, t, nullptr, &dst);
        SDL_SetTextureColorMod(t, 255, 255, 255);
    }
    const char* const foot[3] = {"Boss Rush", "Settings", "Quit"};
    const int foot_ui[3] = {kUiBossRush, kUiSettings, kUiQuit};
    for (int i = 0; i < 3; i++) {
        if (p.foot[i].w <= 0) continue;
        if (hot(foot_ui[i], 0, 3 + i)) round_rect(frect(p.foot[i]), 0, kBarkHot, 255);
        middle(frect(p.foot[i]), foot[i], kButton, kPaper);
    }
    const OpeningShown shown = view.opening ? view.opening(sel) : OpeningShown{};
    if (page_ == 7) draw_flat_settings(view, stops);
    else {
        const std::string line = !g.installed ? "Bring your own dump, or drop a .nds ROM here." : resume ? "Last played " + g.resume_time : "";
        if (!line.empty()) {
            const float tw = std::min(text_width(line, kButton) + 24, W - float(kStripW) - 80);
            const SDL_FRect r{W - 40 - tw, float(p.line.y), tw, float(p.line.h)};
            round_rect(r, 0, kBark, 255);
            middle({r.x, r.y, r.w + 8, r.h}, line, kButton, kPaper);
        }
        const auto button = [&](const RectD& r, const std::string& s, int ui, int row, bool light) {
            const bool h = hot(ui, 0, row);
            round_rect(frect(r), 0, light ? (h ? 0xFFFFFF : kPaper) : h ? kBarkHot : kBark, 255);
            if (keys_ && h) round_rect({float(r.x), float(r.y + r.h) + 3, float(r.w), 3}, 0, kPaper, 255);
            middle(frect(r), s, r.w < 200 && s.size() > 9 ? kF20 : kF26, light ? kBark : kPaper);
        };
        if (resume) button(p.resume, "Continue", kUiContinue, 0, true);
        button(p.play, play_label(g.installed, g.old_build), kUiPlay, 1, !resume);
        button(p.details, "Details", kUiDetails, 2, false);
        if (shown.making) {
            const std::string s = "Making the opening from your game...";
            round_rect({float(kStripW) + 24, 644, text_width(s, kBody) + 24, 36}, 0, kBark, 235);
            text(float(kStripW) + 36, bl(667, kBody), s, kBody, kPaper);
        }
        if (view.update_available || view.update_ready) {
            const SDL_FRect r{W - 304, 30, 264, 38};
            round_rect(r, 0, hot(kUiUpdate, 0, -1) ? kBarkHot : kBark, 255);
            middle(r, update_label(view), kButton, kPaper);
        }
        if (!note_.empty()) {
            const float w = std::min(W - float(kStripW) - 80, text_width(note_, kButton) + 32);
            round_rect({float(kStripW) + 24, 30, w, 38}, 0, kBark, 250);
            text(float(kStripW) + 40, bl(55, kButton), fit(note_, kButton, w - 32), kButton, kPaper);
        }
    }
    flat_letters(view, false);
}
// Its settings: the rows are the launcher's own (every change is the same as on the old page); what is not a plain choice
// is still there, behind "All settings".
void Window::draw_flat_settings(const View& view, const std::vector<Stop>& stops) {
    const float W = float(sbs_width(view)), x = float(kFlatX + kFlatPad), right = W - 47;
    const auto rows = flat_options(view);
    const int n = int(rows.size());
    const auto hover = [&](int ui, int arg) {
        return !keys_ && hover_ >= 0 && size_t(hover_) < stops.size() && stops[size_t(hover_)].ui == ui && stops[size_t(hover_)].ui_arg == arg;
    };
    round_rect({float(kFlatX), 0, W - float(kFlatX), 720}, 0, kPaper, 255);
    text(x, bl(84, kTitle), "Settings", kTitle, kBark);
    const std::string who = view.settings_scope > 0 && size_t(view.settings_scope - 1) < view.games.size()
                                ? view.games[size_t(view.settings_scope - 1)].title : "for both games";
    text(right - text_width(who, kBody), bl(84, kBody), who, kBody, kPaperDim);
    for (int i = 0; i < kFlatTabs; i++) {
        const float tx = x + 133.0f * i;
        const bool on = i == flat_tab_;
        text(tx, bl(141, kF20), kFlatNames[i], kF20, hover(kUiFlatTab, i) || (on && keys_ && flat_row_ < 0) ? kBrick : kBark);
        if (on) round_rect({tx, 149, text_width(kFlatNames[i], kF20), 3}, 0, kBrick, 255);
    }
    int about = -1;
    for (int i = 0; i < kFlatRows && flat_first_ + i < n; i++) {
        const int at = flat_first_ + i;
        const Option& o = view.options[size_t(rows[size_t(at)])];
        const bool on = keys_ ? at == flat_row_ : hover(kUiFlatRow, at);
        if (on) about = rows[size_t(at)];
        const uint32_t c = on ? kBrick : kBark;
        const float base = float(kFlatTop + kFlatRow * i) + 34;
        const std::string value = fit(o.choices[size_t(std::clamp(o.chosen, 0, int(o.choices.size()) - 1))], kF20, 250);
        const float vx = right - text_width(value, kF20);
        const std::string label = fit(o.label + (o.badge.empty() ? "" : " (" + o.badge + ")"), kF20, vx - x - 40);
        text(x, bl(base, kF20), label, kF20, c);
        text(vx, bl(base, kF20), value, kF20, c);
        for (float dx = x + text_width(label, kF20) + 12; dx < vx - 12; dx += 4) round_rect({dx, base - 1, 2, 2}, 0, kDots, 255);
    }
    if (n > kFlatRows) {
        const float h = float(kFlatRow * kFlatRows), k = h * float(kFlatRows) / float(n);
        round_rect({W - 24, float(kFlatTop) + (h - k) * float(flat_first_) / float(n - kFlatRows), 4, k}, 0, kDots, 255);
    }
    if (!n) text(x, bl(float(kFlatTop) + 34, kButton), "Not on this page yet: see All settings below.", kButton, kPaperDim);
    if (about >= 0) text_lines(x, 574, view.options[size_t(about)].sublabel, kButton, kPaperDim, right - x, 24, 3);
    const int music = view.music_hint ? view.music_hint() : 0;
    const char* const links[3] = {"All settings", "Launcher options", music == 2 ? "Unmute music" : "Mute music"};
    for (int i = 0; i < 3; i++) {
        const float lx = x + 190.0f * i;
        const bool on = hover(kUiFlatLink, i) || (keys_ && flat_row_ == n + i);
        text(lx, bl(678, kButton), links[i], kButton, on ? kBrick : kBark);
        round_rect({lx, 684, text_width(links[i], kButton), 1.5f}, 0, on ? kBrick : kDots, 255);
    }
}
