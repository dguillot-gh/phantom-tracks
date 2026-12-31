// The pad editor's button map (frontend/src/button_map.cpp): defaults, presets, rebinding, the settings file.
#include <cstdio>

#include "button_map.hpp"
#include "ntr/runtime.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using namespace ntr;

static void test_defaults() {
    // The default is the Xbox layout (by label: the bottom face button is the DS's A).
    CHECK(default_button_map() == xbox_button_map());
    CHECK(pad_layout(default_button_map()) == PadLayout::Xbox);
    const ButtonMap m = nintendo_button_map();
    // The Nintendo layout, by position: the right face button is the DS's A, the bottom one its B.
    CHECK(pad_bits(m, kPadEast) == ntr::KeyA);
    CHECK(pad_bits(m, kPadSouth) == ntr::KeyB);
    CHECK(pad_bits(m, kPadNorth) == ntr::KeyX);
    CHECK(pad_bits(m, kPadWest) == ntr::KeyY);
    CHECK(pad_bits(m, kPadStart) == ntr::KeyStart);
    CHECK(pad_bits(m, kPadBack) == ntr::KeySelect);
    CHECK(pad_bits(m, kPadUp) == ntr::KeyUp);
    CHECK(pad_bits(m, kPadLeftStick) == 0);
    CHECK(pad_layout(m) == PadLayout::Nintendo);
    // The keyboard as before: X = A, Z = B, Right Shift and Backspace = Select.
    CHECK(key_bits(m, 27) == ntr::KeyA);
    CHECK(key_bits(m, 29) == ntr::KeyB);
    CHECK(key_bits(m, 229) == ntr::KeySelect);
    CHECK(key_bits(m, 42) == ntr::KeySelect);
    CHECK(key_bits(m, 0) == 0);
}

static void test_xbox() {
    const ButtonMap m = xbox_button_map();
    CHECK(pad_bits(m, kPadSouth) == ntr::KeyA);  // the button labeled A on an Xbox pad
    CHECK(pad_bits(m, kPadEast) == ntr::KeyB);
    CHECK(pad_bits(m, kPadWest) == ntr::KeyX);
    CHECK(pad_bits(m, kPadNorth) == ntr::KeyY);
    CHECK(pad_layout(m) == PadLayout::Xbox);
    CHECK(m.key == default_button_map().key);  // (the keyboard isn't part of the preset)
    CHECK(ds_of_pad(m, kPadSouth) == kDsA);
}

static void test_bind_swaps() {
    ButtonMap m = nintendo_button_map();
    // A onto the bottom button: B (which had it) gets A's old right button. Nothing is lost.
    CHECK(bind_pad(m, kDsA, kPadSouth));
    CHECK(m.pad[kDsA] == kPadSouth);
    CHECK(m.pad[kDsB] == kPadEast);
    CHECK(pad_bits(m, kPadSouth) == ntr::KeyA);
    CHECK(pad_bits(m, kPadEast) == ntr::KeyB);
    CHECK(pad_layout(m) == PadLayout::Custom);  // (X and Y are still by position)
    // Same for keys.
    CHECK(bind_key(m, kDsA, 29));
    CHECK(m.key[kDsA] == 29 && m.key[kDsB] == 27);
    // Reserved buttons and bad DS buttons change nothing.
    const ButtonMap before = m;
    CHECK(!bind_pad(m, kDsX, kPadGuide));
    CHECK(!bind_pad(m, kPadSlots, kPadSouth));
    CHECK(!bind_pad(m, -1, kPadSouth));
    CHECK(!bind_pad(m, kDsX, 99));
    CHECK(m == before);
    // Unbinding.
    CHECK(bind_pad(m, kDsY, kPadNone));
    CHECK(m.pad[kDsY] == kPadNone && pad_bits(m, kPadWest) == 0);
    // Rebinding Select drops its second key (Backspace).
    CHECK(bind_key(m, kDsSelect, 225));
    CHECK(m.select_key2 == 0 && key_bits(m, 42) == 0 && key_bits(m, 225) == ntr::KeySelect);
    // A key taken from the second Select key.
    ButtonMap n = default_button_map();
    CHECK(bind_key(n, kDsA, 42));
    CHECK(n.select_key2 == 0 && key_bits(n, 42) == ntr::KeyA);
}

// The screen swap (L3) and the blow (R3): buttons of the pad editor too.
static void test_swap_and_blow() {
    ButtonMap m = default_button_map();
    CHECK(slot_pad(m, kSlotSwap) == kPadLeftStick && slot_pad(m, kSlotBlow) == kPadRightStick);
    CHECK(slot_of_pad(m, kPadRightStick) == kSlotBlow && ds_of_pad(m, kPadRightStick) == -1);
    CHECK(pad_bits(m, kPadLeftStick) == 0);
    CHECK(pad_map_string(m) == "south,east,west,north,lb,rb,start,back,up,down,left,right");  // (as before them)
    // Blow onto Y's button: Y gets R3. A DS button on L3: the swap gets its old one.
    CHECK(bind_pad(m, kSlotBlow, kPadNorth));
    CHECK(m.blow_pad == kPadNorth && m.pad[kDsY] == kPadRightStick && pad_bits(m, kPadRightStick) == ntr::KeyY);
    CHECK(bind_pad(m, kDsL, kPadLeftStick));
    CHECK(m.swap_pad == kPadLeftShoulder);
    CHECK(pad_layout(m) == PadLayout::Custom);
    ButtonMap back = default_button_map();
    parse_pad_map(pad_map_string(m), back);
    CHECK(back == m);
    // The two between themselves.
    ButtonMap two = default_button_map();
    CHECK(bind_pad(two, kSlotSwap, kPadRightStick));
    CHECK(two.swap_pad == kPadRightStick && two.blow_pad == kPadLeftStick && two.pad == default_button_map().pad);
    CHECK(pad_layout(two) == PadLayout::Custom);
    // Never a trigger: a DS button that leaves one for L3 leaves the swap with none, which can be bound again.
    CHECK(!bind_pad(two, kSlotBlow, kPadLeftTrigger) && !bind_pad(two, kSlotBlow, kPadGuide));
    ButtonMap trig = default_button_map();
    CHECK(bind_pad(trig, kDsL, kPadLeftTrigger) && bind_pad(trig, kDsL, kPadLeftStick));
    CHECK(trig.swap_pad == kPadNone && slot_of_pad(trig, kPadNone) == -1);
    ButtonMap trig_back = default_button_map();
    parse_pad_map(pad_map_string(trig), trig_back);
    CHECK(trig_back == trig);
    CHECK(bind_pad(trig, kSlotSwap, kPadLeftShoulder) && trig.swap_pad == kPadLeftShoulder);
    // A preset puts them back; an older file (12 entries) has them where they were.
    apply_pad_layout(two, PadLayout::Nintendo);
    CHECK(pad_layout(two) == PadLayout::Nintendo && two.swap_pad == kPadLeftStick);
    parse_pad_map("east,south,north,west,lb,rb,start,back,up,down,left,right", m);
    CHECK(m.swap_pad == kPadLeftStick && m.blow_pad == kPadRightStick && pad_layout(m) == PadLayout::Nintendo);
    // By hand: a trigger is not taken, one button twice stays with the first.
    parse_pad_map("south,east,west,north,lb,rb,start,back,up,down,left,right,lt,south", m);
    CHECK(m.swap_pad == kPadLeftStick && m.blow_pad == kPadNone && m.pad[kDsA] == kPadSouth);
}

static void test_settings_file() {
    ButtonMap m = xbox_button_map();
    bind_pad(m, kDsL, kPadNone);
    bind_key(m, kDsStart, 44);
    const std::string pads = pad_map_string(m), keys = key_map_string(m);
    CHECK(pads == "south,east,west,north,none,rb,start,back,up,down,left,right");
    ButtonMap back = default_button_map();
    parse_pad_map(pads, back);
    // Triggers (LT/RT) bind, swap, and round-trip through pad_map_string.
    ButtonMap trig = default_button_map();
    CHECK(bind_pad(trig, kDsL, kPadLeftTrigger));
    CHECK(bind_pad(trig, kDsR, kPadRightTrigger));
    CHECK(pad_bits(trig, kPadLeftTrigger) == ntr::KeyL);
    CHECK(pad_bits(trig, kPadRightTrigger) == ntr::KeyR);
    // SDL's own buttons at the triggers' numbers (Share, a back paddle) and after them are none.
    CHECK(pad_of_sdl(0) == kPadSouth && pad_of_sdl(14) == kPadRight && pad_of_sdl(15) == kPadNone && pad_of_sdl(16) == ntr::kPadPaddle1 && pad_of_sdl(19) == ntr::kPadPaddle4 &&
          pad_of_sdl(20) == kPadNone && pad_of_sdl(-1) == kPadNone);
    for (int sdl = 0; sdl < 26; sdl++)
        if (const int pad = pad_of_sdl(sdl); pad != kPadNone) CHECK(ntr::sdl_of_pad(pad) == sdl && !ntr::pad_is_trigger(pad));
    CHECK(ntr::sdl_of_pad(kPadLeftTrigger) == -1 && ntr::sdl_of_pad(kPadRightTrigger) == -1 && ntr::sdl_of_pad(kPadNone) == -1);

    // The mouse cursor's button and key: none at first, on lines of their own (an old file has neither, and its pad_map
    // reads as before).
    {
        ButtonMap c = default_button_map();
        CHECK(c.cursor_pad == kPadNone && c.cursor_key == 0);
        const std::string before = pad_map_string(c);
        CHECK(!bind_pad(c, ntr::kSlotCursor, kPadSouth) && !bind_pad(c, ntr::kSlotCursor, kPadUp) && !bind_pad(c, ntr::kSlotCursor, kPadStart));
        CHECK(!bind_pad(c, ntr::kSlotCursor, kPadLeftTrigger) && c == default_button_map());
        CHECK(bind_pad(c, ntr::kSlotCursor, ntr::kPadPaddle2) && c.cursor_pad == ntr::kPadPaddle2);
        CHECK(pad_map_string(c) == before && pad_layout(c) == pad_layout(default_button_map()));
        apply_pad_layout(c, PadLayout::Nintendo);
        CHECK(c.cursor_pad == ntr::kPadPaddle2);
        CHECK(bind_pad(c, ntr::kSlotCursor, ntr::kPadPaddle2) && c.cursor_pad == kPadNone);  // (its own again: none)
        CHECK(bind_pad(c, ntr::kSlotCursor, kPadRightStick) && c.blow_pad == kPadNone);
        CHECK(bind_pad(c, ntr::kSlotBlow, kPadRightStick) && c.cursor_pad == kPadNone);
        ButtonMap read = default_button_map();
        ntr::parse_optional_pad(ntr::kSlotCursor, "paddle3", read), ntr::parse_cursor_key("60", read);
        CHECK(read.cursor_pad == ntr::kPadPaddle3 && read.cursor_key == 60);
        ntr::parse_optional_pad(ntr::kSlotCursor, "south", read), ntr::parse_cursor_key("27", read);  // (a DS button has them)
        CHECK(read.cursor_pad == kPadNone && read.cursor_key == 0);
        ntr::parse_optional_pad(ntr::kSlotCursor, "", read), ntr::parse_cursor_key("", read);
        CHECK(read == default_button_map());
        CHECK(ntr::bind_extra_key(read.cursor_key, read, 27) && read.cursor_key == 27 && read.key[ntr::kDsA] == 0);
        CHECK(bind_key(read, ntr::kDsA, 27) && read.cursor_key == 0 && read == default_button_map());
        CHECK(ntr::bind_extra_key(read.cursor_key, read, 60) && ntr::bind_extra_key(read.cursor_key, read, 60) && read.cursor_key == 0);
    }
    // Save state, Load state, the lid and Shout: the same, each with a line of its own.
    for (int slot = ntr::kSlotSave; slot < ntr::kPadSlots; slot++) {
        ButtonMap c = default_button_map();
        CHECK(ntr::slot_optional(slot) && slot_pad(c, slot) == kPadNone && ntr::optional_slot(ntr::optional_pad_id(slot)) == slot);
        CHECK(!bind_pad(c, slot, kPadSouth) && !bind_pad(c, slot, kPadUp) && !bind_pad(c, slot, kPadLeftTrigger) && c == default_button_map());
        CHECK(bind_pad(c, slot, ntr::kPadPaddle1) && ntr::slot_of_pad(c, ntr::kPadPaddle1) == slot);
        CHECK(pad_map_string(c) == pad_map_string(default_button_map()));
        ButtonMap read = default_button_map();
        ntr::parse_optional_pad(slot, "paddle1", read);
        CHECK(read == c);
        // (one taken from another optional one: that one has none, or what this one had)
        CHECK(bind_pad(c, ntr::kSlotCursor, ntr::kPadPaddle1) && slot_pad(c, slot) == kPadNone && c.cursor_pad == ntr::kPadPaddle1);
        CHECK(bind_pad(c, slot, ntr::kPadRightStick) && c.blow_pad == kPadNone);
        apply_pad_layout(c, PadLayout::Xbox);
        CHECK(slot_pad(c, slot) == kPadNone && c.blow_pad == kPadRightStick && c.cursor_pad == ntr::kPadPaddle1);
        ntr::parse_optional_pad(slot, "paddle1", c);  // (in use: not taken)
        CHECK(slot_pad(c, slot) == kPadNone);
    }
    CHECK(ntr::optional_slot("pad_map") == -1 && !ntr::slot_optional(ntr::kSlotBlow) && !ntr::slot_optional(ntr::kPadSlots));
    ButtonMap trig_back = default_button_map();
    parse_pad_map(pad_map_string(trig), trig_back);
    CHECK(trig_back == trig);
    parse_key_map(keys, back);
    CHECK(back == m);
    // The default round-trips, its second Select key included.
    const ButtonMap d = default_button_map();
    ButtonMap d2 = default_button_map();
    parse_pad_map(pad_map_string(d), d2);
    parse_key_map(key_map_string(d), d2);
    CHECK(d2 == d);
    // Bad entries keep the default; reserved and doubled buttons are not taken.
    ButtonMap bad = nintendo_button_map();
    parse_pad_map("bogus,guide,east", bad);
    CHECK(bad.pad[kDsA] == kPadEast && bad.pad[kDsB] == kPadSouth);
    CHECK(bad.pad[kDsX] == kPadNone);  // (east twice: the second is unbound)
    // Short or empty strings change only what they name.
    ButtonMap e = default_button_map();
    parse_pad_map("", e);
    CHECK(e.pad == default_button_map().pad);
}

static void test_keyboard_presets_and_extra_keys() {
    ButtonMap m = default_button_map();
    CHECK(key_layout(m) == KeyLayout::Default);
    apply_wasd_keys(m);
    CHECK(key_layout(m) == KeyLayout::Wasd);
    CHECK(key_bits(m, 26) == ntr::KeyUp);    // W
    CHECK(key_bits(m, 22) == ntr::KeyDown);  // S
    CHECK(key_bits(m, 4) == ntr::KeyLeft);   // A
    CHECK(key_bits(m, 7) == ntr::KeyRight);  // D
    CHECK(bind_extra_key(m.blow_key, m, 26));  // Blow onto W -> swaps W with Blow's old M (16)
    CHECK(m.blow_key == 26);
    CHECK(m.key[kDsUp] == 16);
    CHECK(key_layout(m) == KeyLayout::Custom);
    apply_default_keys(m);
    CHECK(key_layout(m) == KeyLayout::Default);
    CHECK(m.blow_key == 16 && m.lid_key == 6);
}

static void test_mouse_buttons() {
    // Choosing & naming
    CHECK(mouse_key_of_sdl_button(2) == kKeyMouseMiddle);
    CHECK(mouse_key_of_sdl_button(4) == kKeyMouseX1);
    CHECK(mouse_key_of_sdl_button(5) == kKeyMouseX2);
    CHECK(std::string(mouse_key_name(kKeyMouseMiddle)) == "Middle mouse");
    CHECK(std::string(mouse_key_name(kKeyMouseX1)) == "Mouse 4");
    CHECK(std::string(mouse_key_name(kKeyMouseX2)) == "Mouse 5");
    // Refusing left (1) and right (3)
    CHECK(mouse_key_of_sdl_button(1) == 0);
    CHECK(mouse_key_of_sdl_button(3) == 0);
    CHECK(mouse_key_name(1) == nullptr && mouse_key_name(999) == nullptr);
    // Binding & swapping on DS buttons and extra keys
    ButtonMap m = default_button_map();
    CHECK(bind_key(m, kDsA, kKeyMouseMiddle));
    CHECK(m.key[kDsA] == kKeyMouseMiddle && key_bits(m, kKeyMouseMiddle) == ntr::KeyA);
    CHECK(bind_extra_key(m.blow_key, m, kKeyMouseMiddle));  // swaps with A
    CHECK(m.blow_key == kKeyMouseMiddle && m.key[kDsA] == 16);
    CHECK(bind_extra_key(m.lid_key, m, kKeyMouseX1));
    CHECK(bind_extra_key(m.zelda_key, m, kKeyMouseX2));
    CHECK(bind_extra_key(m.cursor_key, m, kKeyMouseX1));  // swaps with lid
    CHECK(m.cursor_key == kKeyMouseX1 && m.lid_key == 0);
    // Round-trip through settings string
    ButtonMap back = default_button_map();
    parse_key_map(key_map_string(m), back);
    CHECK(back.key == m.key);
    // Old settings load unchanged
    ButtonMap old = default_button_map();
    parse_key_map("27,29,22,4,20,26,40,229,82,81,80,79+42", old);
    CHECK(old == default_button_map());
    // Unknown numbers ignored, never crash or corrupt
    const ButtonMap before = m;
    CHECK(!bind_key(m, kDsA, 999));
    CHECK(!bind_key(m, kDsA, 515));
    CHECK(!bind_key(m, kDsA, -5));
    CHECK(!bind_extra_key(m.blow_key, m, 999));
    CHECK(!bind_extra_key(m.blow_key, m, -1));
    CHECK(key_bits(m, 999) == 0 && key_bits(m, -1) == 0 && key_bits(m, 515) == 0);
    CHECK(m == before);
    ButtonMap parsed = default_button_map();
    parse_key_map("999,29,515,4,20,26,40,229,82,81,80,79+999", parsed);
    CHECK(parsed.key[kDsA] == 27 && parsed.key[kDsX] == 22 && parsed.select_key2 == 0);
    parse_cursor_key("999", parsed);
    CHECK(parsed.cursor_key == 0);
    // Release on lost focus and when a menu opens
    MouseKeyState ms;
    ms.set_button(2, true);
    ms.set_button(4, true);
    ms.set_button(1, true);  // ignored
    CHECK(ms.is_down(kKeyMouseMiddle) && ms.is_down(kKeyMouseX1) && !ms.is_down(kKeyMouseX2));
    ms.on_focus_lost();
    CHECK(!ms.is_down(kKeyMouseMiddle) && !ms.is_down(kKeyMouseX1));
    ms.set_button(5, true);
    CHECK(ms.is_down(kKeyMouseX2));
    ms.on_menu_open(true);
    CHECK(!ms.is_down(kKeyMouseX2));
    ms.set_button(2, true);
    ms.set_button(2, false);
    CHECK(!ms.is_down(kKeyMouseMiddle));
}

static void test_item_keys() {
    ButtonMap m = default_button_map();
    for (int i = 0; i < kMaxItemKeys; i++) CHECK(m.item_key[size_t(i)] == 0);
    // Bind item 0 to keyboard key F (9) and item 1 to Middle mouse (512)
    CHECK(bind_extra_key(m.item_key[0], m, 9));
    CHECK(bind_extra_key(m.item_key[1], m, kKeyMouseMiddle));
    CHECK(has_item_key(m, 9) && has_item_key(m, kKeyMouseMiddle) && !has_item_key(m, 10));
    // Swapping with another item key
    CHECK(bind_extra_key(m.item_key[2], m, 9));
    CHECK(m.item_key[2] == 9 && m.item_key[0] == 0);
    // Swapping with a DS button (A = 27)
    CHECK(bind_extra_key(m.item_key[0], m, 27));
    CHECK(m.item_key[0] == 27 && m.key[kDsA] == 0);
    // Swapping back from DS button to item key
    CHECK(bind_key(m, kDsA, 27));
    CHECK(m.key[kDsA] == 27 && m.item_key[0] == 0);
    // Round-trip through settings string; unknown numbers ignored
    ButtonMap back = default_button_map();
    parse_item_keys(item_keys_string(m), back);
    CHECK(back.item_key == m.item_key);
    parse_item_keys("999,515,27,512,513,514,9", back);
    CHECK(back.item_key[0] == 0 && back.item_key[1] == 0 && back.item_key[2] == 0);  // 27 used by DS A
    CHECK(back.item_key[3] == kKeyMouseMiddle && back.item_key[4] == kKeyMouseX1 && back.item_key[5] == kKeyMouseX2);
    CHECK(back.item_key[6] == 9);
    // The launcher's Items page: free keys only, its own key again takes it away, another item's swaps
    ButtonMap p = default_button_map();
    CHECK(!bind_item_key(p, 0, 30) && !bind_item_key(p, 1, kKeyMouseX1) && p.item_key[0] == 30 && p.item_key[1] == kKeyMouseX1);
    CHECK(!bind_item_key(p, 1, 30) && p.item_key[1] == 30 && p.item_key[0] == kKeyMouseX1);
    CHECK(!bind_item_key(p, 1, 30) && p.item_key[1] == 0);
    const ButtonMap was = p;
    for (const int taken : {27, p.select_key2, p.blow_key, p.lid_key, p.zelda_key, 41, 43, 53, 58, 65, 69, 17, 0, 999})
        CHECK(bind_item_key(p, 2, taken) && p == was);
    CHECK(bind_item_key(p, -1, 31) && bind_item_key(p, kMaxItemKeys, 31) && p == was);
    // Recenter mouse: a key of its own, no other's; its own again takes it away
    ButtonMap r = default_button_map();
    CHECK(r.center_pad == kPadNone && r.center_key == 0 && ntr::optional_slot("center_pad") == ntr::kSlotCenter);
    CHECK(bind_extra_key(r.center_key, r, 60) && r.center_key == 60 && bind_item_key(r, 0, 60));
    CHECK(bind_extra_key(r.cursor_key, r, 60) && r.cursor_key == 60 && r.center_key == 0);
    parse_center_key("60", r);
    CHECK(r.center_key == 0);  // (the cursor's)
    parse_center_key("61", r);
    CHECK(r.center_key == 61 && bind_extra_key(r.center_key, r, 61) && r.center_key == 0);
    // Reset clears item keys
    apply_default_keys(m);
    for (int i = 0; i < kMaxItemKeys; i++) CHECK(m.item_key[size_t(i)] == 0);
}

int main() {
    test_defaults();
    test_xbox();
    test_bind_swaps();
    test_swap_and_blow();
    test_settings_file();
    test_keyboard_presets_and_extra_keys();
    test_mouse_buttons();
    test_item_keys();
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    else std::printf("button map: all checks passed\n");
    return failures ? 1 : 0;
}
