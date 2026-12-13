// P6 input mapping (TD-26): wheel notches with fractions kept (N1) and Windows virtual keys to
// QEMU key codes (N3). KB-1: the [keyboard] presets, per-key overrides and translateShortcuts,
// and the setup and Recovery typing path that keeps its own fixed mapping (L-18, L-19).
#include "wsm/input_map.hpp"
#include "wsm/qmp_unix.hpp"

#include <windows.h>

#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

#define CHECK(cond) do { \
    if (!(cond)) { \
        std::cerr << "CHECK FAILED at line " << __LINE__ << ": " #cond "\n"; \
        return 1; \
    } \
} while (0)

using namespace wsm::runtime;

static int wheel() {
    float rx = 0, ry = 0;
    auto s = wheel_steps(rx, ry, 0.4f, 0.4f);  CHECK(s.x == 0 && s.y == 0);
    s = wheel_steps(rx, ry, 0.7f, -1.5f);      CHECK(s.x == 1 && s.y == -1);
    CHECK(std::abs(rx - 0.1f) < 1e-4 && std::abs(ry + 0.1f) < 1e-4);
    s = wheel_steps(rx, ry, -3.6f, 2.6f);      CHECK(s.x == -3 && s.y == 2);   // several notches, both signs
    CHECK(std::abs(rx + 0.5f) < 1e-4 && std::abs(ry - 0.5f) < 1e-4);
    return 0;
}

// B-6 [input] scrollDirection: the QEMU wheel button per notch sign. Windows positive y = wheel
// away from the user. macOS's natural scrolling reverses the usb-tablet's vertical wheel, so
// windows mode sends the opposite button; natural keeps today's.
static int scroll_direction() {
    auto b = [](int n, bool natural) { return std::string(wheel_button(n, natural)); };
    CHECK(b(1, false) == "wheel-down" && b(-3, false) == "wheel-up");     // windows (default)
    CHECK(b(1, true) == "wheel-up" && b(-3, true) == "wheel-down");       // natural: as before B-6
    return 0;
}

// L-601: the usb-tablet drops wheel-left/right, so a horizontal notch goes as Shift plus the
// vertical wheel (macOS scrolls sideways). Tilt right acts as wheel down does (Windows: Shift +
// wheel down scrolls right), so it follows B-6 like the vertical wheel. Shift is released in the
// same message; a Shift the user already holds is left alone.
static std::string notches(const char* b, int n) {
    std::string w = "W";
    for (int i = 0; i < n; ++i)
        w += std::string(i ? "," : "") + "{\"type\":\"btn\",\"data\":{\"down\":true,\"button\":\"" + b +
             "\"}},{\"type\":\"btn\",\"data\":{\"down\":false,\"button\":\"" + b + "\"}}";
    return w;
}
static int horizontal_wheel() {
    const std::string sd = "E{\"type\":\"key\",\"data\":{\"down\":true,\"key\":{\"type\":\"qcode\",\"data\":\"shift\"}}}";
    const std::string su = "E{\"type\":\"key\",\"data\":{\"down\":false,\"key\":{\"type\":\"qcode\",\"data\":\"shift\"}}}";
    using V = std::vector<std::string>;
    CHECK(wheel_items({0, 0}, false, false).empty());
    CHECK(wheel_items({0, 1}, false, false) == V{notches("wheel-down", 1)});              // vertical unchanged
    CHECK(wheel_items({2, 0}, false, false) == (V{sd, notches("wheel-up", 2), su}));      // tilt right, windows
    CHECK(wheel_items({-1, 0}, false, false) == (V{sd, notches("wheel-down", 1), su}));   // tilt left, windows
    CHECK(wheel_items({2, 0}, true, false) == (V{sd, notches("wheel-down", 2), su}));     // tilt right, natural
    CHECK(wheel_items({-1, 0}, true, false) == (V{sd, notches("wheel-up", 1), su}));      // tilt left, natural
    CHECK(wheel_items({2, 0}, false, true) == V{notches("wheel-up", 2)});                 // user holds Shift
    CHECK(wheel_items({1, -1}, false, false) == (V{notches("wheel-up", 1), sd, notches("wheel-up", 1), su}));
    return 0;
}

static int keys() {
    // Unchanged mappings (Ctrl acts as Command, the Windows key as Control).
    CHECK(vk_to_qcode(VK_RETURN) == "ret");
    CHECK(vk_to_qcode(VK_LCONTROL) == "meta_l");
    CHECK(vk_to_qcode(VK_LWIN) == "ctrl");
    CHECK(vk_to_qcode('A') == "a" && vk_to_qcode('7') == "7" && vk_to_qcode(VK_F12) == "f12");
    CHECK(vk_to_qcode(VK_OEM_3) == "grave_accent" && vk_to_qcode(VK_NUMPAD5) == "kp_5");
    // N3: F13-F24, media, menu and lock keys.
    CHECK(vk_to_qcode(VK_F13) == "f13" && vk_to_qcode(VK_F18) == "f18" && vk_to_qcode(VK_F24) == "f24");
    CHECK(vk_to_qcode(VK_VOLUME_MUTE) == "audiomute");
    CHECK(vk_to_qcode(VK_VOLUME_DOWN) == "volumedown");
    CHECK(vk_to_qcode(VK_VOLUME_UP) == "volumeup");
    CHECK(vk_to_qcode(VK_MEDIA_PLAY_PAUSE) == "audioplay");
    CHECK(vk_to_qcode(VK_MEDIA_NEXT_TRACK) == "audionext");
    CHECK(vk_to_qcode(VK_MEDIA_PREV_TRACK) == "audioprev");
    CHECK(vk_to_qcode(VK_APPS) == "compose");   // L-601: the PC Application key (KEY_COMPOSE)
    CHECK(vk_to_qcode(VK_SNAPSHOT) == "print");
    CHECK(vk_to_qcode(VK_SCROLL) == "scroll_lock");
    CHECK(vk_to_qcode(VK_PAUSE) == "pause");
    CHECK(vk_to_qcode(VK_NUMLOCK) == "num_lock");
    CHECK(vk_to_qcode(VK_BROWSER_BACK).empty());   // still unmapped
    return 0;
}

// The QEMU events as "+q" (down) and "-q" (up), for compact table checks.
static std::string events(const std::vector<QKey>& ev) {
    std::string out;
    for (const auto& e : ev) out += (out.empty() ? "" : " ") + std::string(e.down ? "+" : "-") + e.qcode;
    return out;
}

static int presets() {
    // windows-style (the default) is the mapping before KB: every key as vk_to_qcode has it.
    const KeyboardMap win;
    CHECK(!win.mac_style && !win.translate_shortcuts && !win.capture_system_keys);
    for (uint32_t vk = 0; vk < 256; ++vk) CHECK(map_vk_to_qcode(win, vk) == vk_to_qcode(vk));
    CHECK(map_vk_to_qcode(win, VK_LCONTROL) == "meta_l" && map_vk_to_qcode(win, VK_RCONTROL) == "meta_r");
    CHECK(map_vk_to_qcode(win, VK_LWIN) == "ctrl" && map_vk_to_qcode(win, VK_RWIN) == "ctrl_r");
    CHECK(map_vk_to_qcode(win, VK_LMENU) == "alt" && map_vk_to_qcode(win, VK_RMENU) == "alt_r");
    CHECK(map_vk_to_qcode(win, VK_CAPITAL) == "caps_lock");
    // mac-style: a Mac layout, Ctrl is Control, the Windows key is Command, Alt is Option.
    KeyboardMap mac;
    mac.mac_style = true;
    CHECK(map_vk_to_qcode(mac, VK_LCONTROL) == "ctrl" && map_vk_to_qcode(mac, VK_CONTROL) == "ctrl");
    CHECK(map_vk_to_qcode(mac, VK_RCONTROL) == "ctrl_r");
    CHECK(map_vk_to_qcode(mac, VK_LWIN) == "meta_l" && map_vk_to_qcode(mac, VK_RWIN) == "meta_r");
    CHECK(map_vk_to_qcode(mac, VK_LMENU) == "alt" && map_vk_to_qcode(mac, VK_MENU) == "alt" && map_vk_to_qcode(mac, VK_RMENU) == "alt_r");
    CHECK(map_vk_to_qcode(mac, VK_CAPITAL) == "caps_lock");
    CHECK(map_vk_to_qcode(mac, 'C') == "c" && map_vk_to_qcode(mac, VK_RETURN) == "ret" && map_vk_to_qcode(mac, VK_LSHIFT) == "shift");
    // No translation in a preset: Ctrl+C is Control+C on mac-style.
    const auto none_held = [](uint32_t) { return false; };
    const auto ctrl_held = [](uint32_t vk) { return vk == VK_LCONTROL || vk == VK_CONTROL; };
    KeyMapper km;
    km.map = mac;
    CHECK(events(km.key('C', true, ctrl_held)) == "+c");
    CHECK(events(km.key(VK_LCONTROL, true, none_held)) == "+ctrl");
    km.map = win;
    CHECK(events(km.key(VK_LCONTROL, false, none_held)) == "-meta_l");
    CHECK(events(km.key(VK_BROWSER_BACK, true, none_held)).empty());
    km.map.keys[5] = MacKey::None;
    CHECK(events(km.key(VK_RMENU, true, none_held)).empty());   // a key set to none sends nothing
    return 0;
}

static int overrides() {
    // Names in .hermitconfig: the keys and what they send.
    CHECK(keyboard_key_index("leftCtrl") == 0 && keyboard_key_index("rightCtrl") == 1);
    CHECK(keyboard_key_index("leftWin") == 2 && keyboard_key_index("rightWin") == 3);
    CHECK(keyboard_key_index("leftAlt") == 4 && keyboard_key_index("rightAlt") == 5 && keyboard_key_index("capsLock") == 6);
    CHECK(keyboard_key_index("LeftCtrl") == -1 && keyboard_key_index("shift") == -1 && keyboard_key_index("") == -1);
    CHECK(mac_key_from_name("command") == MacKey::Command && mac_key_from_name("control") == MacKey::Control);
    CHECK(mac_key_from_name("option") == MacKey::Option && mac_key_from_name("capsLock") == MacKey::CapsLock);
    CHECK(mac_key_from_name("escape") == MacKey::Escape && mac_key_from_name("none") == MacKey::None);
    CHECK(mac_key_from_name("default") == MacKey::Preset && mac_key_from_name("") == MacKey::Preset);
    CHECK(!mac_key_from_name("cmd") && !mac_key_from_name("Command") && !mac_key_from_name("shift"));
    for (const char* n : {"command", "control", "option", "capsLock", "escape", "none", "default"})
        CHECK(mac_key_name(*mac_key_from_name(n)) == std::string(n));

    // Each key's override wins over the preset, on its own side.
    KeyboardMap m;
    m.keys[0] = MacKey::Control;    // left Ctrl
    m.keys[3] = MacKey::Command;    // right Win
    m.keys[5] = MacKey::None;       // right Alt sends nothing
    m.keys[6] = MacKey::Escape;     // Caps Lock is Escape
    CHECK(map_vk_to_qcode(m, VK_LCONTROL) == "ctrl" && map_vk_to_qcode(m, VK_CONTROL) == "ctrl");
    CHECK(map_vk_to_qcode(m, VK_RCONTROL) == "meta_r");   // preset
    CHECK(map_vk_to_qcode(m, VK_LWIN) == "ctrl" && map_vk_to_qcode(m, VK_RWIN) == "meta_r");
    CHECK(map_vk_to_qcode(m, VK_LMENU) == "alt" && map_vk_to_qcode(m, VK_RMENU).empty());
    CHECK(map_vk_to_qcode(m, VK_CAPITAL) == "esc");
    CHECK(keyboard_target(m, 0) == MacKey::Control && keyboard_target(m, 1) == MacKey::Command);
    m.keys[6] = MacKey::Option;
    CHECK(map_vk_to_qcode(m, VK_CAPITAL) == "alt");       // the left-hand key of the target
    m.keys[1] = MacKey::CapsLock;
    CHECK(map_vk_to_qcode(m, VK_RCONTROL) == "caps_lock");
    KeyboardMap mac;
    mac.mac_style = true;
    mac.keys[4] = MacKey::Command;  // Alt as Command, Windows key as Option: the Mac key order
    mac.keys[2] = MacKey::Option;
    CHECK(map_vk_to_qcode(mac, VK_LMENU) == "meta_l" && map_vk_to_qcode(mac, VK_LWIN) == "alt");

    // The mapping must leave a Command key.
    CHECK(keyboard_has_command(KeyboardMap{}));
    KeyboardMap no_cmd;
    no_cmd.keys[0] = no_cmd.keys[1] = MacKey::Control;
    CHECK(!keyboard_has_command(no_cmd));
    no_cmd.keys[6] = MacKey::Command;   // Caps Lock as Command is enough
    CHECK(keyboard_has_command(no_cmd));
    KeyboardMap mac_no_cmd;
    mac_no_cmd.mac_style = true;
    mac_no_cmd.keys[2] = MacKey::None;
    CHECK(keyboard_has_command(mac_no_cmd));   // right Win is still Command
    mac_no_cmd.keys[3] = MacKey::Option;
    CHECK(!keyboard_has_command(mac_no_cmd));
    return 0;
}

static int translate() {
    // translateShortcuts on mac-style: Ctrl plus C V X Z A S F W T N Q sends Command instead.
    KeyMapper km;
    km.map.mac_style = true;
    km.map.translate_shortcuts = true;
    bool lctrl = true, rctrl = false, ralt = false, lwin = false;
    const auto held = [&](uint32_t vk) {
        return ((vk == VK_LCONTROL || vk == VK_CONTROL) && lctrl) || (vk == VK_RCONTROL && rctrl) || (vk == VK_RMENU && ralt) ||
               (vk == VK_LWIN && lwin);
    };
    for (char k : std::string("CVXZASFWTNQ")) {
        const std::string q(1, static_cast<char>(k - 'A' + 'a'));
        CHECK(events(km.key(k, true, held)) == "-ctrl +meta_l +" + q);
        CHECK(events(km.key(k, false, held)) == "-" + q + " -meta_l +ctrl");   // Ctrl still held: Control again
    }
    CHECK(events(km.key('B', true, held)) == "+b");          // not a shortcut key: Control+B
    CHECK(events(km.key('B', false, held)) == "-b");
    CHECK(events(km.key(VK_LEFT, true, held)) == "+left");   // Ctrl+arrow stays Control (Spaces)
    lctrl = false;
    CHECK(events(km.key('C', true, held)) == "+c");          // no Ctrl: a plain C, and a plain release
    CHECK(events(km.key('C', false, held)) == "-c");
    lctrl = true;
    CHECK(events(km.key('X', true, held)) == "-ctrl +meta_l +x");
    lctrl = false;                                           // Ctrl let go first: Command goes up with the X
    CHECK(events(km.key(VK_LCONTROL, false, held)) == "-ctrl");
    CHECK(events(km.key('X', false, held)) == "-x -meta_l");
    rctrl = true;
    CHECK(events(km.key('V', true, held)) == "-ctrl_r +meta_l +v");
    CHECK(events(km.key('V', false, held)) == "-v -meta_l +ctrl_r");
    rctrl = false;
    ralt = true;   // AltGr is Right Alt plus a fake Left Ctrl: AltGr+Q (@ on German) is no shortcut
    lctrl = true;
    CHECK(events(km.key('Q', true, held)) == "+q");
    CHECK(events(km.key('Q', false, held)) == "-q");
    ralt = false;
    CHECK(events(km.key('C', true, held)) == "-ctrl +meta_l +c");
    lwin = true;   // the real Command key went down meanwhile: Command stays down after the shortcut
    CHECK(events(km.key('C', false, held)) == "-c +ctrl");
    lwin = false;
    CHECK(events(km.key('A', true, held)) == "-ctrl +meta_l +a");
    km.reset();    // focus lost: the runtime let every key go; nothing is left translated
    CHECK(events(km.key('A', false, held)) == "-a");
    // Off: no translation.
    km.map.translate_shortcuts = false;
    CHECK(events(km.key('C', true, held)) == "+c");
    CHECK(events(km.key('C', false, held)) == "-c");
    // On, but Ctrl already sends Command (windows-style) or was overridden to Option: nothing to translate.
    KeyMapper w;
    w.map.translate_shortcuts = true;
    CHECK(events(w.key('C', true, held)) == "+c");
    km.map.translate_shortcuts = true;
    km.map.keys[0] = MacKey::Option;
    CHECK(events(km.key('C', true, held)) == "+c");
    // An override that makes left Ctrl Control on windows-style: translated too.
    w.map.keys[0] = MacKey::Control;
    CHECK(events(w.key('S', true, held)) == "-ctrl +meta_l +s");
    return 0;
}

// L-602: AltGr (Right Alt sending Option) plus a key that types an ASCII character on the Windows
// layout reaches macOS as the U.S. key for that character, not as Option plus the key.
static int altgr_text() {
    bool ralt = true, lshift = false;
    const auto held = [&](uint32_t vk) { return (vk == VK_RMENU && ralt) || (vk == VK_LSHIFT && lshift); };
    for (bool mac : {false, true}) {
        KeyMapper km;
        km.map.mac_style = mac;
        CHECK(events(km.key('Q', true, held, L'@')) == "-alt_r +shift +2 -2 -shift +alt_r");   // de-DE AltGr+Q
        CHECK(events(km.key('Q', true, held, L'@')).empty());                                   // auto-repeat: one @
        CHECK(events(km.key('Q', false, held, L'@')).empty());
        CHECK(events(km.key(VK_OEM_4, true, held, L'\\')) == "-alt_r +backslash -backslash +alt_r");   // AltGr+sharp s
        ralt = false;                                                                            // AltGr let go first
        CHECK(events(km.key(VK_OEM_4, false, held)).empty());
        ralt = true;
        lshift = true;   // Shift held for a character without Shift: Shift goes up around it
        CHECK(events(km.key('8', true, held, L'[')) == "-alt_r -shift +bracket_left -bracket_left +shift +alt_r");
        CHECK(events(km.key('8', false, held, L'[')).empty());
        CHECK(events(km.key('8', true, held, L'{')) == "-alt_r +bracket_left -bracket_left +alt_r");   // Shift already down
        CHECK(events(km.key('8', false, held)).empty());
        lshift = false;
        // Not ASCII (AltGr+E is the euro sign) while macOS uses the U.S. source, or no AltGr
        // character (U.S. layout): Option plus the key.
        CHECK(events(km.key('E', true, held, L'\x20AC')) == "+e");
        CHECK(events(km.key('E', false, held)) == "-e");
        CHECK(events(km.key('Q', true, held)) == "+q");
        CHECK(events(km.key('Q', false, held)) == "-q");
        km.key('Q', true, held, L'@');
        km.reset();   // focus lost: the next press types again
        CHECK(events(km.key('Q', true, held, L'@')) == "-alt_r +shift +2 -2 -shift +alt_r");
        ralt = false;   // Right Alt not held: never text
        CHECK(events(km.key('W', true, held, L'w')) == "+w");   // its plain character: the key itself
        ralt = true;
    }
    KeyMapper cmd;   // Right Alt set to Command: AltGr+Q stays Command+Q
    cmd.map.keys[5] = MacKey::Command;
    CHECK(events(cmd.key('Q', true, held, L'@')) == "+q");
    return 0;
}

// L-602: the character the Windows layout types goes to macOS (Unicode Hex Input source): as the
// U.S. key when it is ASCII and the key's own U.S. character differs, else as Option + 4 hex digits.
// Dead keys wait for the next key and combine with it as Windows does.
static int layout_text() {
    std::set<uint32_t> down;
    const auto held = [&](uint32_t vk) { return down.count(vk) != 0; };
    // Only while macOS's current input source is Unicode Hex Input (read from the guest): with the
    // U.S. source (the default) everything stays as before, AltGr ASCII characters included.
    CHECK(unicode_hex_source("com.apple.keylayout.UnicodeHexInput\n"));
    CHECK(unicode_hex_source("com.apple.keylayout.UnicodeHexInput"));
    CHECK(!unicode_hex_source("com.apple.keylayout.US\n") && !unicode_hex_source("") &&
          !unicode_hex_source("com.apple.keylayout.UnicodeHexInputX"));
    KeyMapper us;
    CHECK(!us.unicode_hex);
    CHECK(events(us.key(VK_OEM_3, true, held, L'\x00F6')) == "+grave_accent");
    CHECK(events(us.key(VK_OEM_3, false, held)) == "-grave_accent");
    CHECK(events(us.key(VK_OEM_6, true, held, L'\x00B4', true)) == "+bracket_right");   // dead key: as before
    CHECK(events(us.key(VK_OEM_6, false, held)) == "-bracket_right");
    CHECK(events(us.key('E', true, held, L'e')) == "+e");
    CHECK(events(us.key('E', false, held)) == "-e");
    down = {VK_LSHIFT};
    CHECK(events(us.key('7', true, held, L'/')) == "+7");
    CHECK(events(us.key('7', false, held)) == "-7");
    down = {};
    KeyMapper km;
    km.unicode_hex = true;
    CHECK(events(km.key('A', true, held, L'a')) == "+a");                 // same as the U.S. key: unchanged
    CHECK(events(km.key('A', false, held, L'a')) == "-a");
    CHECK(events(km.key('Z', true, held, L'z')) == "+z");                 // German Z: the Windows key's letter
    CHECK(events(km.key('Z', false, held)) == "-z");
    CHECK(events(km.key(VK_OEM_MINUS, true, held, L'-')) == "+minus");    // same character: macOS repeats it
    CHECK(events(km.key(VK_OEM_MINUS, false, held)) == "-minus");
    down = {VK_LSHIFT};
    CHECK(events(km.key('7', true, held, L'/')) == "-shift +slash -slash +shift");   // German Shift+7
    CHECK(events(km.key('7', false, held)).empty());
    CHECK(events(km.key(VK_OEM_3, true, held, L'\x00D6')) == "-shift +alt +0 -0 +0 -0 +d -d +6 -6 -alt +shift");   // O umlaut
    CHECK(events(km.key(VK_OEM_3, false, held)).empty());
    down = {};
    CHECK(events(km.key(VK_OEM_3, true, held, L'\x00F6')) == "+alt +0 -0 +0 -0 +f -f +6 -6 -alt");
    CHECK(events(km.key(VK_OEM_3, true, held, L'\x00F6')).empty());     // auto-repeat: one character
    CHECK(events(km.key(VK_OEM_3, false, held)).empty());
    // Dead keys: acute then e is e-acute; then space is the accent itself; ^ then q is both.
    CHECK(events(km.key(VK_OEM_6, true, held, L'\x00B4', true)).empty());
    CHECK(events(km.key(VK_OEM_6, false, held)).empty());
    CHECK(events(km.key('E', true, held, L'e')) == "+alt +0 -0 +0 -0 +e -e +9 -9 -alt");
    CHECK(events(km.key('E', false, held)).empty());
    CHECK(events(km.key(VK_OEM_6, true, held, L'\x00B4', true)).empty());
    CHECK(events(km.key(VK_OEM_6, false, held)).empty());
    CHECK(events(km.key(VK_SPACE, true, held, L' ')) == "+alt +0 -0 +0 -0 +b -b +4 -4 -alt");
    CHECK(events(km.key(VK_SPACE, false, held)).empty());
    CHECK(events(km.key(VK_OEM_5, true, held, L'^', true)).empty());
    CHECK(events(km.key(VK_OEM_5, false, held)).empty());
    CHECK(events(km.key('Q', true, held, L'q')) == "+shift +6 -6 -shift +q -q");
    CHECK(events(km.key('Q', false, held)).empty());
    down = {VK_LSHIFT};                                                    // dead acute then Shift+A
    CHECK(events(km.key(VK_OEM_6, true, held, L'\x00B4', true)).empty());
    CHECK(events(km.key(VK_OEM_6, false, held)).empty());
    CHECK(events(km.key('A', true, held, L'A')) == "-shift +alt +0 -0 +0 -0 +c -c +1 -1 -alt +shift");
    CHECK(events(km.key('A', false, held)).empty());
    down = {};
    CHECK(events(km.key(VK_OEM_6, true, held, L'\x00B4', true)).empty());   // a key without text drops it
    CHECK(events(km.key(VK_OEM_6, false, held)).empty());
    CHECK(events(km.key(VK_LEFT, true, held)) == "+left");
    CHECK(events(km.key(VK_LEFT, false, held)) == "-left");
    CHECK(events(km.key('E', true, held, L'e')) == "+e");
    CHECK(events(km.key('E', false, held)) == "-e");
    // Shortcuts keep the key: Ctrl (Command), the Windows key (Control) or Left Alt (Option) held.
    for (uint32_t m : {static_cast<uint32_t>(VK_LCONTROL), static_cast<uint32_t>(VK_LWIN), static_cast<uint32_t>(VK_LMENU)}) {
        down = {m};
        CHECK(events(km.key(VK_OEM_3, true, held, L'\x00F6')) == "+grave_accent");
        CHECK(events(km.key(VK_OEM_3, false, held)) == "-grave_accent");
    }
    down = {};
    CHECK(events(km.key(VK_NUMPAD5, true, held, L'5')) == "+kp_5");      // the keypad stays the keypad
    CHECK(events(km.key(VK_NUMPAD5, false, held)) == "-kp_5");
    CHECK(events(km.key(VK_OEM_3, true, held, L'\x00F6')) == "+alt +0 -0 +0 -0 +f -f +6 -6 -alt");
    km.reset();                                                            // focus lost mid-press
    CHECK(events(km.key(VK_OEM_6, true, held, L'\x00B4', true)).empty());
    km.reset();                                                            // and a pending dead key is gone
    CHECK(events(km.key('E', true, held, L'e')) == "+e");
    CHECK(events(km.key('E', false, held)) == "-e");
    down = {VK_RMENU};                                                     // AltGr+E: the euro sign
    CHECK(events(km.key('E', true, held, L'\x20AC')) == "-alt_r +alt +2 -2 +0 -0 +a -a +c -c -alt +alt_r");
    CHECK(events(km.key('E', false, held)).empty());
    down = {};
    return 0;
}

// L-18, L-19: setup and Recovery type with their own fixed mapping (ascii_to_qmp_key and literal
// Command+R / Command+Shift+T in the provisioner). [keyboard] never reaches that path.
static int setup_path_fixed() {
    struct Pin { char c; bool shift; const char* q; };
    for (const Pin& p : {Pin{'a', false, "a"}, Pin{'Z', true, "z"}, Pin{'7', false, "7"}, Pin{'\n', false, "ret"},
                         Pin{'\t', false, "tab"}, Pin{' ', false, "spc"}, Pin{'|', true, "backslash"}, Pin{':', true, "semicolon"},
                         Pin{'@', true, "2"}, Pin{'-', false, "minus"}, Pin{'"', true, "apostrophe"}}) {
        wsm::core::QmpKeySpec spec{};
        CHECK(wsm::core::ascii_to_qmp_key(p.c, spec) && spec.shift == p.shift && std::string(spec.qcode) == p.q);
    }
    // No character types a Control, Command or Option key, whatever the [keyboard] settings are.
    for (int c = 0; c < 128; ++c) {
        wsm::core::QmpKeySpec spec{};
        if (!wsm::core::ascii_to_qmp_key(static_cast<char>(c), spec)) continue;
        const std::string q = spec.qcode;
        CHECK(q.find("ctrl") == std::string::npos && q.find("meta") == std::string::npos && q.find("alt") == std::string::npos);
    }
    const auto read = [](const char* rel) {
        std::ifstream in(std::string(WSM_SOURCE_DIR) + "/" + rel, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    };
    const std::string prov = read("src/wsm-runtime/src/provisioner.cpp"), qmp = read("src/wsm-core/src/qmp_unix.cpp");
    CHECK(!prov.empty() && !qmp.empty());
    for (const std::string* src : {&prov, &qmp})
        for (const char* banned : {"input_map", "KeyboardMap", "KeyMapper", "map_vk_to_qcode", "vk_to_qcode", "keyboard."})
            CHECK(src->find(banned) == std::string::npos);
    CHECK(prov.find("key_events(true, {\"meta_l\", \"r\"})") != std::string::npos);        // Recovery: Command+R (L-19)
    CHECK(prov.find("send_key_combo({\"shift\", \"meta_l\", \"t\"}, 100)") != std::string::npos);   // Recovery Terminal
    return 0;
}

int main() {
    if (wheel()) return 1;
    if (scroll_direction()) return 1;
    if (horizontal_wheel()) return 1;
    if (keys()) return 1;
    if (presets()) return 1;
    if (overrides()) return 1;
    if (translate()) return 1;
    if (altgr_text()) return 1;
    if (layout_text()) return 1;
    if (setup_path_fixed()) return 1;
    std::cout << "hermit_input_map_tests passed\n";
    return 0;
}
