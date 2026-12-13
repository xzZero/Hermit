#pragma once
// Windows input to the guest's QEMU input events (TD-26).
#include <windows.h>

#pragma comment(lib, "Normaliz.lib")   // NormalizeString (compose_dead)

#include "wsm/qmp_unix.hpp"

#include <array>
#include <bitset>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wsm::runtime {

// Whole wheel notches to send; the fractions stay in rem_x and rem_y for the next message
// (high-resolution wheels and touchpads send fractions of a notch). Positive x = right,
// positive y = up, as WM_MOUSEHWHEEL and WM_MOUSEWHEEL report them.
struct WheelSteps { int x = 0, y = 0; };
inline WheelSteps wheel_steps(float& rem_x, float& rem_y, float dx, float dy) {
    rem_x += dx;
    rem_y += dy;
    const WheelSteps s{static_cast<int>(rem_x), static_cast<int>(rem_y)};
    rem_x -= static_cast<float>(s.x);
    rem_y -= static_cast<float>(s.y);
    return s;
}

// B-6 [input] scrollDirection: the QEMU vertical wheel button for n whole notches (n != 0).
// QEMU's usb-tablet reports wheel-up as a positive HID wheel, and macOS's natural scrolling (its
// default) reverses that, so the default windows mode sends the opposite button and the wheel
// scrolls as on Windows.
inline const char* wheel_button(int n, bool natural) {
    return (n > 0) == natural ? "wheel-up" : "wheel-down";
}

// The input-queue items for one scroll message: 'W' wheel notches, 'E' key events.
// L-601: the usb-tablet drops wheel-left/right (hw/input/hid.c, no AC Pan in its report), so a
// horizontal notch goes as Shift plus the vertical wheel, which macOS scrolls sideways. Tilt
// right acts as wheel down (Windows: Shift + wheel down scrolls right), so it follows B-6 like
// the vertical wheel. Shift is let go in the same message, never left down; a Shift the user
// already holds is left alone.
inline std::vector<std::string> wheel_items(WheelSteps s, bool natural, bool shift_held) {
    auto notches = [natural](int n) {
        const std::string b = wheel_button(n, natural);
        std::string w = "W";
        for (int i = 0; i < std::abs(n); ++i)
            w += std::string(i ? "," : "") + "{\"type\":\"btn\",\"data\":{\"down\":true,\"button\":\"" + b +
                 "\"}},{\"type\":\"btn\",\"data\":{\"down\":false,\"button\":\"" + b + "\"}}";
        return w;
    };
    auto shift = [](bool down) {
        return std::string("E{\"type\":\"key\",\"data\":{\"down\":") + (down ? "true" : "false") +
               ",\"key\":{\"type\":\"qcode\",\"data\":\"shift\"}}}";
    };
    std::vector<std::string> items;
    if (s.y) items.push_back(notches(s.y));
    if (s.x) {
        if (!shift_held) items.push_back(shift(true));
        items.push_back(notches(-s.x));
        if (!shift_held) items.push_back(shift(false));
    }
    return items;
}

// The QEMU key code for a Windows virtual key; empty for keys the guest does not get.
inline std::string vk_to_qcode(uint32_t vk) {
    if (vk >= 'A' && vk <= 'Z') return std::string(1, static_cast<char>(vk - 'A' + 'a'));
    if (vk >= '0' && vk <= '9') return std::string(1, static_cast<char>(vk));
    if (vk >= VK_F1 && vk <= VK_F24) return "f" + std::to_string(vk - VK_F1 + 1);   // F13-F24: P6 N3
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return "kp_" + std::to_string(vk - VK_NUMPAD0);
    switch (vk) {
        case VK_RETURN: return "ret";       case VK_TAB: return "tab";
        case VK_SPACE: return "spc";        case VK_BACK: return "backspace";
        case VK_ESCAPE: return "esc";       case VK_DELETE: return "delete";
        case VK_INSERT: return "insert";    case VK_HOME: return "home";
        case VK_END: return "end";          case VK_PRIOR: return "pgup";
        case VK_NEXT: return "pgdn";        case VK_LEFT: return "left";
        case VK_RIGHT: return "right";      case VK_UP: return "up";
        case VK_DOWN: return "down";        case VK_CAPITAL: return "caps_lock";
        // Windows Ctrl acts as Command and the Windows key as Control, so the usual
        // shortcuts (Ctrl+C, Ctrl+S, Ctrl+Z ...) do what a Windows user expects.
        case VK_CONTROL: case VK_LCONTROL: return "meta_l";
        case VK_RCONTROL: return "meta_r";
        case VK_LWIN: return "ctrl";        case VK_RWIN: return "ctrl_r";
        case VK_SHIFT: case VK_LSHIFT: return "shift";
        case VK_RSHIFT: return "shift_r";
        case VK_MENU: case VK_LMENU: return "alt";
        case VK_RMENU: return "alt_r";
        case VK_OEM_1: return "semicolon";  case VK_OEM_PLUS: return "equal";
        case VK_OEM_COMMA: return "comma";  case VK_OEM_MINUS: return "minus";
        case VK_OEM_PERIOD: return "dot";   case VK_OEM_2: return "slash";
        case VK_OEM_3: return "grave_accent"; case VK_OEM_4: return "bracket_left";
        case VK_OEM_5: return "backslash";  case VK_OEM_6: return "bracket_right";
        case VK_OEM_7: return "apostrophe"; case VK_OEM_102: return "less";
        case VK_MULTIPLY: return "kp_multiply"; case VK_ADD: return "kp_add";
        case VK_SUBTRACT: return "kp_subtract"; case VK_DECIMAL: return "kp_decimal";
        case VK_DIVIDE: return "kp_divide";
        // P6 N3: media, menu and lock keys.
        case VK_VOLUME_MUTE: return "audiomute";       case VK_VOLUME_DOWN: return "volumedown";
        case VK_VOLUME_UP: return "volumeup";          case VK_MEDIA_PLAY_PAUSE: return "audioplay";
        case VK_MEDIA_NEXT_TRACK: return "audionext";  case VK_MEDIA_PREV_TRACK: return "audioprev";
        case VK_APPS: return "compose";                case VK_SNAPSHOT: return "print";   // L-601: Application key
        case VK_SCROLL: return "scroll_lock";          case VK_PAUSE: return "pause";
        case VK_NUMLOCK: return "num_lock";
        default: return {};
    }
}

// KB-1 [keyboard] in .hermitconfig: what the Ctrl, Windows, Alt and Caps Lock keys send to macOS.
// windows-style (the default) is vk_to_qcode above; mac-style is a Mac keyboard's layout.
enum class MacKey : uint8_t { Preset, Command, Control, Option, CapsLock, Escape, None };

// The keys with a setting, in this order: KeyboardMap::keys and keyboard_target use the index.
inline constexpr const char* kKeyboardKeys[7] = {"leftCtrl", "rightCtrl", "leftWin", "rightWin", "leftAlt", "rightAlt", "capsLock"};

struct KeyboardMap {
    bool mac_style = false;                // preset: false = windows-style, true = mac-style
    std::array<MacKey, 7> keys{};          // per-key overrides; Preset = the preset's choice
    bool translate_shortcuts = false;      // Ctrl (sending Control) plus C V X Z A S F W T N Q sends Command
    bool capture_system_keys = false;      // the compositor's hook takes Alt+Tab, Win+... from Windows
};

// Index of a key name in kKeyboardKeys (case as written there); -1 for any other name.
inline int keyboard_key_index(std::string_view name) {
    for (int i = 0; i < 7; ++i)
        if (name == kKeyboardKeys[i]) return i;
    return -1;
}

// "default" (or empty) is Preset; nullopt for anything else unknown.
inline std::optional<MacKey> mac_key_from_name(std::string_view v) {
    if (v.empty() || v == "default") return MacKey::Preset;
    if (v == "command") return MacKey::Command;
    if (v == "control") return MacKey::Control;
    if (v == "option") return MacKey::Option;
    if (v == "capsLock") return MacKey::CapsLock;
    if (v == "escape") return MacKey::Escape;
    if (v == "none") return MacKey::None;
    return std::nullopt;
}

inline const char* mac_key_name(MacKey k) {
    switch (k) {
        case MacKey::Command: return "command";   case MacKey::Control: return "control";
        case MacKey::Option: return "option";     case MacKey::CapsLock: return "capsLock";
        case MacKey::Escape: return "escape";     case MacKey::None: return "none";
        default: return "default";
    }
}

// What key i sends after the preset and its override.
inline MacKey keyboard_target(const KeyboardMap& m, int i) {
    static constexpr MacKey win[7] = {MacKey::Command, MacKey::Command, MacKey::Control, MacKey::Control,
                                      MacKey::Option, MacKey::Option, MacKey::CapsLock};
    static constexpr MacKey mac[7] = {MacKey::Control, MacKey::Control, MacKey::Command, MacKey::Command,
                                      MacKey::Option, MacKey::Option, MacKey::CapsLock};
    if (i < 0 || i >= 7) return MacKey::None;
    return m.keys[i] != MacKey::Preset ? m.keys[i] : (m.mac_style ? mac : win)[i];
}

// A mapping must leave a key that sends Command (macOS is unusable without one).
inline bool keyboard_has_command(const KeyboardMap& m) {
    for (int i = 0; i < 7; ++i)
        if (keyboard_target(m, i) == MacKey::Command) return true;
    return false;
}

// The key with a setting for a Windows virtual key; -1 for every other key. The compositor gives
// left and right Ctrl and Alt apart; plain VK_CONTROL and VK_MENU count as the left key.
inline int keyboard_key_of_vk(uint32_t vk) {
    switch (vk) {
        case VK_CONTROL: case VK_LCONTROL: return 0;
        case VK_RCONTROL: return 1;
        case VK_LWIN: return 2;
        case VK_RWIN: return 3;
        case VK_MENU: case VK_LMENU: return 4;
        case VK_RMENU: return 5;
        case VK_CAPITAL: return 6;
        default: return -1;
    }
}

// The QEMU key code for vk with this mapping; empty for keys macOS does not get. Right-hand keys
// send the right-hand Mac key (Caps Lock counts as left).
inline std::string map_vk_to_qcode(const KeyboardMap& m, uint32_t vk) {
    const int i = keyboard_key_of_vk(vk);
    if (i < 0) return vk_to_qcode(vk);
    const bool right = i % 2 == 1 && i < 6;
    switch (keyboard_target(m, i)) {
        case MacKey::Command: return right ? "meta_r" : "meta_l";
        case MacKey::Control: return right ? "ctrl_r" : "ctrl";
        case MacKey::Option: return right ? "alt_r" : "alt";
        case MacKey::CapsLock: return "caps_lock";
        case MacKey::Escape: return "esc";
        default: return {};
    }
}

// L-602: the combining mark for a dead key's own character; 0 for none.
inline wchar_t dead_combining(wchar_t d) {
    switch (d) {
        case L'`': return 0x0300;     case 0x00B4: case L'\'': return 0x0301;
        case L'^': return 0x0302;     case L'~': return 0x0303;
        case 0x00AF: return 0x0304;   case 0x02D8: return 0x0306;
        case 0x02D9: return 0x0307;   case 0x00A8: case L'"': return 0x0308;
        case 0x00B0: case 0x02DA: return 0x030A;
        case 0x02DD: return 0x030B;   case 0x02C7: return 0x030C;
        case 0x00B8: return 0x0327;   case 0x02DB: return 0x0328;
        default: return 0;
    }
}

// The one character Windows types for dead key d then c: the dead key's own character for a
// space, else c with d's mark composed (NFC); 0 when they do not compose (both are typed).
inline wchar_t compose_dead(wchar_t d, wchar_t c) {
    if (c == L' ') return d;
    const wchar_t mark = dead_combining(d);
    if (!mark) return 0;
    const wchar_t in[2] = {c, mark};
    wchar_t out[4] = {};
    return NormalizeString(NormalizationC, in, 2, out, 4) == 1 ? out[0] : 0;
}

// L-602: the guest's `defaults read com.apple.HIToolbox AppleCurrentKeyboardLayoutInputSourceID`
// output names Unicode Hex Input.
inline bool unicode_hex_source(std::string_view out) {
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == ' ')) out.remove_suffix(1);
    return out == "com.apple.keylayout.UnicodeHexInput";
}

// One QEMU key event; vk is the Windows key whose release ends it (the runtime's held-key check).
struct QKey { std::string qcode; bool down; uint32_t vk = 0; };

// One Windows key event to the QEMU key events macOS gets, with translateShortcuts: a shortcut
// key pressed while a Ctrl key that sends Control is held goes as Command plus the key (Control
// up first), and its release puts the held Ctrl back. Remembers which presses it translated, so
// only their releases release Command. Not thread-safe; the runtime calls it under its key lock.
class KeyMapper {
public:
    KeyboardMap map;
    bool unicode_hex = false;   // L-602: macOS's current input source is Unicode Hex Input

    // held(vk): is this Windows key down now (GetAsyncKeyState in the runtime). ch: the
    // character the Windows layout types for this press (layout_char), 0 for none; dead: ch is
    // a dead key's own character.
    std::vector<QKey> key(uint32_t vk, bool down, const std::function<bool(uint32_t)>& held, wchar_t ch = 0,
                          bool dead = false) {
        if (vk < 256 && text_[vk]) {   // a press sent as text: its repeats and release send nothing
            if (!down) text_[vk] = false;
            return {};
        }
        // L-602: AltGr ASCII characters go as their U.S. key (only while Right Alt sends Option).
        // With macOS's Unicode Hex Input source (unicode_hex: U.S. keys, plus Option + 4 hex
        // digits for any character) also every other character the Windows layout types goes as
        // text: non-ASCII AltGr characters, and the plain keys of the layout whose character is
        // not their U.S. one, unless Ctrl, Windows or Left Alt is held for a shortcut. Dead keys
        // then wait for the next key and combine with it as Windows does. With the U.S. source
        // Option + hex would type Option characters, so the rest stays as before.
        const bool altgr = keyboard_target(map, 5) == MacKey::Option && held(VK_RMENU);
        bool shortcut_mod = false;
        for (uint32_t k : {VK_LCONTROL, VK_RCONTROL, VK_LWIN, VK_RWIN, VK_LMENU, VK_RMENU})
            if (held(k)) shortcut_mod = true;
        const bool layout_key = vk == VK_SPACE || (vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z') ||
                                (vk >= VK_OEM_1 && vk <= VK_OEM_3) || (vk >= VK_OEM_4 && vk <= VK_OEM_8) || vk == VK_OEM_102;
        const bool texty = down && vk < 256 && ch >= 0x20 && ch != 0x7f &&
                           (unicode_hex ? altgr || (!shortcut_mod && layout_key) : altgr && ch < 0x80 && !dead);
        if (down && dead_ && !texty && !modifier_vk(vk)) dead_ = 0;   // a key without text drops the dead key
        if (texty) {
            std::wstring text;
            if (dead_) {
                const wchar_t c = dead ? 0 : compose_dead(dead_, ch);
                text = c ? std::wstring(1, c) : std::wstring{dead_, ch};
                dead_ = 0;
            } else if (dead) {
                dead_ = ch;
                text_[vk] = true;
                return {};
            } else {
                text.assign(1, ch);
            }
            if (altgr || text.size() > 1 || !same_as_us_key(vk, text[0], held(VK_LSHIFT) || held(VK_RSHIFT))) {
                text_[vk] = true;
                return type_text(text, vk, altgr, held);
            }
        }
        const std::string q = map_vk_to_qcode(map, vk);
        if (q.empty()) return {};
        const bool shortcut = vk < 256 && std::string_view("CVXZASFWTNQ").find(static_cast<char>(vk)) != std::string_view::npos;
        if (!shortcut) return {{q, down, vk}};
        std::vector<QKey> ctrls;   // the held Ctrl keys that send Control now
        const uint32_t ctrl_vk[2] = {VK_LCONTROL, VK_RCONTROL};
        for (int i = 0; i < 2; ++i)
            if (keyboard_target(map, i) == MacKey::Control && held(ctrl_vk[i])) ctrls.push_back({i ? "ctrl_r" : "ctrl", true, ctrl_vk[i]});
        if (down) {
            // AltGr is Right Alt plus a fake Left Ctrl: AltGr+Q types @ on a German layout.
            translated_[vk] = map.translate_shortcuts && !ctrls.empty() && !held(VK_RMENU);
            if (!translated_[vk]) return {{q, true, vk}};
            std::vector<QKey> out;
            for (const auto& c : ctrls) out.push_back({c.qcode, false, c.vk});
            out.push_back({"meta_l", true, vk});
            out.push_back({q, true, vk});
            return out;
        }
        if (!translated_[vk]) return {{q, false, vk}};
        translated_[vk] = false;
        std::vector<QKey> out{{q, false, vk}};
        bool command_held = false;   // a real Command key went down meanwhile: it keeps Command down
        for (uint32_t k : {VK_LCONTROL, VK_RCONTROL, VK_LWIN, VK_RWIN, VK_LMENU, VK_RMENU, VK_CAPITAL})
            if (keyboard_target(map, keyboard_key_of_vk(k)) == MacKey::Command && held(k)) command_held = true;
        if (!command_held) out.push_back({"meta_l", false, vk});
        out.insert(out.end(), ctrls.begin(), ctrls.end());
        return out;
    }
    // Every key went up (focus lost): nothing is translated any more.
    void reset() { translated_.reset(); text_.reset(); dead_ = 0; }

private:
    static bool modifier_vk(uint32_t vk) {
        switch (vk) {
            case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT: case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL:
            case VK_MENU: case VK_LMENU: case VK_RMENU: case VK_LWIN: case VK_RWIN: case VK_CAPITAL: return true;
            default: return false;
        }
    }
    // The key's own U.S. character is c (letters in either case: macOS's Caps Lock and Shift decide).
    static bool same_as_us_key(uint32_t vk, wchar_t c, bool shift) {
        wsm::core::QmpKeySpec t{};
        if (c >= 0x80 || !wsm::core::ascii_to_qmp_key(static_cast<char>(c), t) || vk_to_qcode(vk) != t.qcode) return false;
        return (vk >= 'A' && vk <= 'Z') || t.shift == shift;
    }
    // Text as macOS keys: ASCII as its U.S. key (Shift as it needs), anything else as Option + its
    // 4 hex digits. Shift keys and AltGr's Right Option are let go around it and pressed again.
    static std::vector<QKey> type_text(const std::wstring& text, uint32_t vk, bool altgr,
                                       const std::function<bool(uint32_t)>& held) {
        std::vector<QKey> out;
        if (altgr) out.push_back({"alt_r", false, VK_RMENU});
        const bool lshift = held(VK_LSHIFT), rshift = held(VK_RSHIFT);
        for (wchar_t c : text) {
            wsm::core::QmpKeySpec t{};
            const bool ascii = c < 0x80 && wsm::core::ascii_to_qmp_key(static_cast<char>(c), t);
            std::vector<QKey> shifts;   // changed around this character, as pressed
            if (ascii && t.shift && !lshift && !rshift) shifts.push_back({"shift", true, VK_LSHIFT});
            if (!ascii || !t.shift) {
                if (lshift) shifts.push_back({"shift", false, VK_LSHIFT});
                if (rshift) shifts.push_back({"shift_r", false, VK_RSHIFT});
            }
            out.insert(out.end(), shifts.begin(), shifts.end());
            if (ascii) {
                out.push_back({t.qcode, true, vk});
                out.push_back({t.qcode, false, vk});
            } else {
                static const char* hex = "0123456789abcdef";
                out.push_back({"alt", true, vk});
                for (int i = 12; i >= 0; i -= 4) {
                    const std::string d(1, hex[(c >> i) & 0xf]);
                    out.push_back({d, true, vk});
                    out.push_back({d, false, vk});
                }
                out.push_back({"alt", false, vk});
            }
            for (auto it = shifts.rbegin(); it != shifts.rend(); ++it) out.push_back({it->qcode, !it->down, it->vk});
        }
        if (altgr) out.push_back({"alt_r", true, VK_RMENU});
        return out;
    }

    std::bitset<256> translated_;
    std::bitset<256> text_;   // pressed keys sent as text: their repeats and release send nothing
    wchar_t dead_ = 0;        // a dead key's character waiting for the next key
};

// The character hkl's layout types for vk with shift, AltGr (Ctrl+Alt) and Caps Lock as given;
// 0 for none or more than one character. dead: it is a dead key (its own character is returned).
// Leaves the layout's dead-key state alone (flag 4, Windows 10 1607+).
inline wchar_t layout_char(uint32_t vk, bool shift, bool altgr, bool caps, HKL hkl, bool& dead) {
    BYTE state[256] = {};
    if (altgr) state[VK_CONTROL] = state[VK_LCONTROL] = state[VK_MENU] = state[VK_RMENU] = 0x80;
    if (shift) state[VK_SHIFT] = state[VK_LSHIFT] = 0x80;
    if (caps) state[VK_CAPITAL] = 0x01;
    wchar_t buf[4] = {};
    const UINT sc = MapVirtualKeyExW(vk, MAPVK_VK_TO_VSC, hkl);
    const int n = ToUnicodeEx(vk, sc, state, buf, 4, 4, hkl);
    dead = n < 0;
    return n == 1 || n < 0 ? buf[0] : 0;
}

}
