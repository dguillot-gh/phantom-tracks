// What RetroAchievements puts on the screen (retro_achievements.hpp): the toast when one is earned, and the PC's
// sign-in form over the menu (the phone has its own: GameMenu.java).
#pragma once

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <string>

#include "gl_present.hpp"
#include "retro_achievements.hpp"
#include "tr.hpp"
#include "ui_text.hpp"

namespace ntr {

// At the top, in the middle; slides in and out.
inline void draw_retro_toast(GlPresenter& gl, const RetroToast& t, int win_w, float ui) {
    const float in = std::min(1.0f, t.shown / 0.06f), out = std::min(1.0f, (1.0f - t.shown) / 0.07f);
    const float k = 1.0f - std::clamp(std::min(in, out), 0.0f, 1.0f), slide = 1.0f - k * k * k;
    const std::string head = t.points ? tr("ACHIEVEMENT  +", "LOGRO  +") + std::to_string(t.points) : "RETROACHIEVEMENTS";
    const float room = float(win_w) - 64 * ui;
    const auto fits = [&](float px, const std::string& s) {  // (the size `s` fits the window at)
        const float w = ui_text_width(px, s);
        return w > room ? px * room / w : px;
    };
    const float a = 11 * ui, b = fits(17 * ui, t.title), c = fits(12 * ui, t.description);
    const float w = 32 * ui + std::max({ui_text_width(a, head), ui_text_width(b, t.title), ui_text_width(c, t.description)});
    const float h = 72 * ui, x = (float(win_w) - w) / 2, y = -h + (h + 14 * ui) * slide;
    gl.round_rect({x, y, w, h}, 10 * ui, 0xF0161822u);
    gl.round_rect({x, y, w, h}, 10 * ui, 0xFFF5C542u, 2 * ui);
    gl.ui_text(x + w / 2, y + 16 * ui, a, head, 0xFFF5C542u, 1);
    gl.ui_text(x + w / 2, y + 36 * ui, b, t.title, 0xFFFFFFFFu, 1);
    gl.ui_text(x + w / 2, y + 56 * ui, c, t.description, 0xFFB8C0D0u, 1);
}

// The sign-in form's drawing: what is in it, with the password already made dots.
struct RetroFormView {
    bool open = false;
    int focus = 0;
    std::string user, dots;
};

// The sign-in form: a name and a password, typed or pasted. It has every key, button and click while it is open. The
// main thread's; the game thread draws a view().
class RetroForm {
public:
    enum Focus { User, Password, SignIn, Cancel, kCount };
    enum class Did { Nothing, Changed, Send, Closed };  // Nothing: the event is not the form's

    bool is_open() const { return open_; }
    void open(SDL_Window* window) {
        clear();
        open_ = true;
        SDL_StartTextInput(window);  // (the on-screen keyboard too, where the system has one: a Steam Deck)
    }
    void close(SDL_Window* window) {
        if (!open_) return;
        clear();
        SDL_StopTextInput(window);
    }
    const std::string& user() const { return user_; }
    const std::string& password() const { return password_; }
    RetroFormView view() const {
        RetroFormView v{open_, focus_, user_, {}};
        for (const char c : password_)
            if ((uint8_t(c) & 0xC0) != 0x80) v.dots += '*';
        return v;
    }

    // `x`, `y`: a mouse event's place in window pixels.
    Did event(const SDL_Event& e, float x, float y, float win_w, float win_h, float ui) {
        if (!open_) return Did::Nothing;
        switch (e.type) {
            case SDL_EVENT_TEXT_INPUT: type(e.text.text); return Did::Changed;
            case SDL_EVENT_KEY_DOWN: return key(e.key);
            case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
                switch (e.gbutton.button) {
                    case SDL_GAMEPAD_BUTTON_DPAD_UP: return move(-1);
                    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return move(1);
                    case SDL_GAMEPAD_BUTTON_SOUTH: return choose();
                    case SDL_GAMEPAD_BUTTON_EAST: return Did::Closed;
                    default: return Did::Changed;
                }
            case SDL_EVENT_MOUSE_BUTTON_DOWN: {
                if (e.button.button != SDL_BUTTON_LEFT) return Did::Changed;
                const Boxes b = boxes(win_w, win_h, ui);
                for (int i = 0; i < kCount; i++)
                    if (b.at[size_t(i)].contains(x, y)) {
                        focus_ = i;
                        return i >= SignIn ? choose() : Did::Changed;
                    }
                return Did::Changed;
            }
            case SDL_EVENT_MOUSE_MOTION:
            case SDL_EVENT_MOUSE_WHEEL: return Did::Changed;  // (the menu behind stays as it is)
            default: return Did::Nothing;
        }
    }

    static void draw(GlPresenter& gl, const RetroFormView& v, float win_w, float win_h, float ui) {
        if (!v.open) return;
        constexpr uint32_t kGold = 0xFFF5C542u, kText = 0xFFFFFFFFu, kMuted = 0xFFB8C0D0u, kField = 0xFF24323Fu, kInk = 0xFF161822u;
        const Boxes b = boxes(win_w, win_h, ui);
        const float s = b.scale;
        gl.fill({0, 0, win_w, win_h}, 0xA0000000u);
        gl.round_rect(b.panel, 12 * s, 0xFF161822u);
        gl.round_rect(b.panel, 12 * s, kGold, 2 * s);
        const float x = b.at[User].x;
        gl.ui_text(x, b.panel.y + 28 * s, 20 * s, "RetroAchievements", kGold);
        const std::array<std::string, 2> label{tr("User name", "Usuario"), tr("Password", "Contraseña")}, text{v.user, v.dots};
        for (int i = 0; i < 2; i++) {
            const Rect& r = b.at[size_t(i)];
            gl.ui_text(x, r.y - 11 * s, 13 * s, label[size_t(i)], kMuted);
            gl.round_rect(r, 6 * s, kField);
            if (v.focus == i) gl.round_rect(r, 6 * s, kGold, 2 * s);
            // (its end is what shows when it is too long)
            std::string t = text[size_t(i)] + (v.focus == i ? "|" : "");
            while (ui_text_width(16 * s, t) > r.w - 20 * s) {
                size_t n = 1;
                while (n < t.size() && (uint8_t(t[n]) & 0xC0) == 0x80) n++;
                t.erase(0, n);
            }
            gl.ui_text(r.x + 10 * s, r.y + r.h / 2, 16 * s, t, kText);
        }
        const std::array<std::string, 2> verb{tr("Sign in", "Iniciar sesión"), tr("Cancel", "Cancelar")};
        for (int i = SignIn; i < kCount; i++) {
            const Rect& r = b.at[size_t(i)];
            const bool on = v.focus == i;
            gl.round_rect(r, 6 * s, on ? kGold : kField);
            gl.ui_text(r.x + r.w / 2, r.y + r.h / 2, 15 * s, verb[size_t(i - SignIn)], on ? kInk : kText, 1);
        }
        float y = b.at[SignIn].y + b.at[SignIn].h + 20 * s;
        for (const std::string& line : ui_wrap(12 * s, b.panel.w - 48 * s,
                                               tr("Your password is only sent to retroachievements.org to sign in, and is not kept.",
                                                  "Tu contraseña solo se envía a retroachievements.org para iniciar sesión, y no se guarda.")))
            gl.ui_text(x, y, 12 * s, line, kMuted), y += 16 * s;
    }

private:
    static constexpr size_t kMost = 128;  // (bytes in a field)
    struct Boxes {
        float scale = 1;
        Rect panel;
        std::array<Rect, kCount> at;
    };
    static Boxes boxes(float win_w, float win_h, float ui) {
        Boxes b;
        const float s = b.scale = std::min({ui, win_w / 440, win_h / 310});
        const float w = 420 * s, h = 290 * s, x = (win_w - w) / 2, y = (win_h - h) / 2, in = 24 * s, half = (w - 2 * in - 12 * s) / 2;
        b.panel = {x, y, w, h};
        b.at = {Rect{x + in, y + 72 * s, w - 2 * in, 36 * s}, Rect{x + in, y + 134 * s, w - 2 * in, 36 * s},
                Rect{x + in, y + 188 * s, half, 38 * s}, Rect{x + in + half + 12 * s, y + 188 * s, half, 38 * s}};
        return b;
    }

    void clear() {
        std::fill(password_.begin(), password_.end(), '\0');
        password_.clear(), user_.clear();
        focus_ = User, open_ = false;
    }
    std::string* field() { return focus_ == User ? &user_ : focus_ == Password ? &password_ : nullptr; }
    void type(const char* text) {
        std::string* f = field();
        if (!f || !text) return;
        std::string t;
        for (const char* c = text; *c; c++)
            if (uint8_t(*c) >= 0x20 && *c != 0x7F) t += *c;  // (a pasted line's end)
        if (f->size() + t.size() <= kMost) *f += t;
        std::fill(t.begin(), t.end(), '\0');
    }
    Did move(int by) {
        focus_ = (focus_ + by + kCount) % kCount;
        return Did::Changed;
    }
    Did choose() {
        if (focus_ == Cancel) return Did::Closed;
        if (focus_ == User) return move(1);
        if (user_.empty()) focus_ = User;
        else if (password_.empty()) focus_ = Password;
        else return Did::Send;
        return Did::Changed;
    }
    Did key(const SDL_KeyboardEvent& k) {
        std::string* f = field();
        switch (k.scancode) {
            case SDL_SCANCODE_ESCAPE: return k.repeat ? Did::Changed : Did::Closed;
            case SDL_SCANCODE_RETURN:
            case SDL_SCANCODE_KP_ENTER: return k.repeat ? Did::Changed : choose();
            case SDL_SCANCODE_TAB: return move((k.mod & SDL_KMOD_SHIFT) ? -1 : 1);
            case SDL_SCANCODE_DOWN: return move(1);
            case SDL_SCANCODE_UP: return move(-1);
            case SDL_SCANCODE_LEFT:
            case SDL_SCANCODE_RIGHT:
                if (!f) focus_ = focus_ == SignIn ? Cancel : SignIn;
                return Did::Changed;
            case SDL_SCANCODE_BACKSPACE:
                while (f && !f->empty()) {
                    const bool rest = (uint8_t(f->back()) & 0xC0) == 0x80;  // (a letter of more than one byte)
                    f->pop_back();
                    if (!rest) break;
                }
                return Did::Changed;
            default: break;
        }
        if (k.key == SDLK_V && (k.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) && !k.repeat)
            if (char* clip = SDL_GetClipboardText()) type(clip), SDL_free(clip);
        return Did::Changed;
    }

    bool open_ = false;
    int focus_ = User;
    std::string user_, password_;
};

}  // namespace ntr
