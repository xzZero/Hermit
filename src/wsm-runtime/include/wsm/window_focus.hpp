#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace wsm::runtime {
struct FocusBounds { int x, y, w, h, z; uint32_t pid = 0; };   // pid: normal app windows (layer 0) only, 0 for panels, menus and popups
// L-608: macOS's front app owns the topmost app window (no app windows: nothing to raise).
inline bool app_in_front(uint32_t pid, const std::vector<FocusBounds>& windows) {
    const FocusBounds* top = nullptr;
    for (const auto& w : windows) if (w.pid && (!top || w.z > top->z)) top = &w;
    return !top || top->pid == pid;
}
// L-608 v2: a press on a window whose app is behind in macOS is held until macOS shows that app
// in front (Deliver). On give_up (timeout or a newer press on another app) it is sent anyway, as
// 0.2.0 sent every press: input is never dropped, so a slow raise is never worse than 0.2.0.
enum class HeldClick { Wait, Deliver };
inline HeldClick held_click(uint32_t pid, const std::vector<FocusBounds>& windows, bool give_up) {
    return give_up || app_in_front(pid, windows) ? HeldClick::Deliver : HeldClick::Wait;
}
// One guest raise (`open -b`) at a time, newest target wins: a request made while one runs
// replaces any older waiting one, so the last app asked for is the last one raised. The caller
// holds a lock; request() true means start a worker, which calls next() until it is empty.
template <class T = std::string>
struct RaiseQueue {
    T pending{};
    bool busy = false;
    bool request(T target) {
        pending = std::move(target);
        if (busy) return false;
        return busy = true;
    }
    std::optional<T> next() {
        if (pending == T{}) { busy = false; return std::nullopt; }
        return std::exchange(pending, {});
    }
};
// A raise of the app (wid 0: `open -b`), or of one of its windows through the guest helper
// hmt-raise (stacked windows: no title spot to click); close: hmt-raise also closes that window.
struct RaiseRequest {
    std::string bundle;
    uint32_t pid = 0, wid = 0;
    bool close = false;
    bool operator==(const RaiseRequest&) const = default;
};
// Raises within 300 ms of the last one are skipped for the same window only (a second title click
// there would be a double click); another window of the same app is raised at once.
inline bool raise_gate_skips(uint32_t last_wid, int64_t last_ms, uint32_t wid, int64_t now) {
    return last_wid == wid && now - last_ms < 300;
}
// hmt-raise's answer, the last "hmt-raise: <nonce> <word>" line of the command's output: ok, noperm
// (Accessibility is off for hmt-raise in macOS), or anything else (missed, error, no helper). An
// answer without this request's nonce (an older run's) is a failure.
enum class GuestRaise { Raised, NoPermission, Failed };
inline GuestRaise parse_guest_raise(const std::string& out, const std::string& nonce) {
    const std::string tag = "hmt-raise: " + nonce + " ";
    const auto at = out.rfind("hmt-raise: ");
    if (nonce.empty() || at == std::string::npos || out.compare(at, tag.size(), tag) != 0) return GuestRaise::Failed;
    std::string word = out.substr(at + tag.size());
    word = word.substr(0, word.find_first_of("\r\n"));
    return word == "ok" ? GuestRaise::Raised : word == "noperm" ? GuestRaise::NoPermission : GuestRaise::Failed;
}
// After hmt-raise: without a raise the app is raised as before (`open -b`); the first "no
// permission" also shows the Accessibility hint (hint_shown keeps it to once).
struct RaiseFollowUp { bool open_app = false, hint = false; };
// After "no permission" (at noperm_ms; 0: never) hmt-raise is not started again for 5 min: the app
// is raised at once instead of after a 1-3 s helper start. Then it is asked again, in case the user
// allowed it meanwhile.
inline bool helper_due(int64_t noperm_ms, int64_t now) { return noperm_ms == 0 || now - noperm_ms >= 300000; }
inline RaiseFollowUp raise_follow_up(GuestRaise r, bool& hint_shown) {
    if (r == GuestRaise::Raised) return {};
    const bool hint = r == GuestRaise::NoPermission && !std::exchange(hint_shown, true);
    return {true, hint};
}
inline bool guest_point_covered(int x, int y, int z, const std::vector<FocusBounds>& windows) {
    for (const auto& w : windows)
        if (w.z > z && x >= w.x && y >= w.y && x < w.x + w.w && y < w.y + w.h) return true;
    return false;
}
// accept: also required of the point (L-604: plain title bar, not a control on it).
inline std::optional<std::pair<int,int>> visible_title_point(const FocusBounds& w,
    const std::vector<FocusBounds>& windows, int screen_w, int screen_h,
    const std::function<bool(int, int)>& accept = {}) {
    const int y = w.y + 8;
    if (w.h < 24 || y < 0 || y >= screen_h) return {};
    // 8 points clear of any window above: macOS's resize band reaches past a window's frame, and a
    // click 1 point beside TextEdit's edge activated TextEdit (gate 7 T2, Tahoe).
    const auto clear = [&](int px, int py) { return !guest_point_covered(px, py, w.z, windows); };
    const auto usable = [&](int x) {
        return x >= 0 && x < screen_w && clear(x, y) && clear(x - 8, y) && clear(x + 8, y) && clear(x, y + 6) &&
               (!accept || accept(x, y));
    };
    const int center = w.x + w.w / 2;
    if (usable(center)) return std::pair{center,y};
    // Avoid the traffic lights and the outer rounded edge (at 8 points down, Tahoe's 24-point
    // corner lies 6 points in). L-604: a cascade on Tahoe left only the last 28 points visible.
    for (int x = w.x + std::min(110, w.w / 2); x < w.x + w.w - 12; x += 8)
        if (usable(x)) return std::pair{x,y};
    return {};
}
// A held press (L-608) still covered in macOS when it is sent would operate the covering window:
// the window is raised by its visible title first (as focus_guest_window), else the press is
// dropped (0.2.0 consumed such a click too).
struct CoveredPress { bool deliver = true; std::optional<std::pair<int, int>> title; };
inline CoveredPress covered_press_plan(const FocusBounds& w, int x, int y, const std::vector<FocusBounds>& windows,
                                       int screen_w, int screen_h, const std::function<bool(int, int)>& accept = {}) {
    if (!guest_point_covered(x, y, w.z, windows)) return {};
    if (auto t = visible_title_point(w, windows, screen_w, screen_h, accept)) return {true, t};
    return {false, std::nullopt};
}
// Gate 7 H1: the title click that raises a covered window goes as two commands, press then
// release (each its own HID sync), never in one with the real press: QEMU syncs HID state once
// per command, so a press and release in one collapse and the window was not raised.
inline std::vector<std::string> title_click_batches(const std::string& abs) {
    const std::string b = "{\"type\":\"btn\",\"data\":{\"down\":";
    return {abs + "," + b + "true,\"button\":\"left\"}}", b + "false,\"button\":\"left\"}}"};
}
// A button the runtime holds down for its own drag (drag_place). A user press meanwhile releases
// it first and stops the drag; start/step/finish/user_press say what the caller sends (mu held).
struct SyntheticDrag {
    bool down = false, aborted = false;
    bool start() { if (aborted) return false; down = true; return true; }   // true: send the press
    bool step() const { return down && !aborted; }                         // true: send this move
    bool finish() { const bool d = down; down = false; return d; }        // true: send the release
    bool user_press() { aborted = true; return finish(); }                 // true: release before the user's press
};
// L-610: where the Mac window goes after its Windows window was moved to hx,hy: the same place,
// kept on the guest screen below the menu bar (top). A Windows window on another monitor keeps
// the difference in the app's offset.
inline std::pair<int, int> follow_host_move(int hx, int hy, int w, int h, int screen_w, int screen_h, int top) {
    return {std::clamp(hx, 0, std::max(0, screen_w - w)), std::clamp(hy, top, std::max(top, screen_h - h))};
}
// L-325: where the pointer rests before an edge drag (drag_place) presses at s on its way to e:
// 1 point beside s, away from e, so macOS sees a move onto the edge and shows the resize cursor.
// At the screen's edge from the inside: clamped, it was s itself, and a press on a left edge at
// x 0 without that move missed the edge (Tahoe T2).
inline int edge_hover(int s, int e, int size) {
    const int d = s > e ? 1 : s < e ? -1 : 0;
    return s + d >= 0 && s + d < size ? s + d : s - d;
}
// L-325: how a runtime edge drag ended. Stopped: the frame changed, then stayed still 400 ms (the
// app stopped it short: whole text rows, a minimum size, Tahoe's 3-point screen margin); waiting
// the full 1.5 s for each of those made a fullscreen restore take over 8 s. Missed: no change.
enum class DragEnd { Wait, Reached, Stopped, Missed };
inline DragEnd drag_end(bool reached, bool changed, int64_t still_ms, int64_t waited_ms) {
    if (reached) return DragEnd::Reached;
    if (changed && still_ms >= 400) return DragEnd::Stopped;
    if (waited_ms >= 1500) return changed ? DragEnd::Stopped : DragEnd::Missed;
    return DragEnd::Wait;
}
// L-325: the end point of one more drag for an edge (press coordinates) left at now, short of
// target, or nullopt. Up to 40 points short: 3 points past the target (Terminal sizes in whole
// text rows and stayed one row taller after a 15-point drag; the overshoot is rounded off to the
// row, and a minimum size or the screen's edge stops it anyway). Further short: only a missed
// drag is repeated (a press on a left edge at x 0); one that stopped there met a minimum size.
inline std::optional<int> edge_retry(DragEnd end, int now, int target, int size) {
    if (end != DragEnd::Stopped && end != DragEnd::Missed) return std::nullopt;
    const int d = target - now;
    if (std::abs(d) > 40) return end == DragEnd::Missed ? std::optional<int>(target) : std::nullopt;
    if (std::abs(d) < 8) return std::nullopt;   // Tahoe's 3-point side and 7-point top margins, not a row
    const int e = target + (d > 0 ? 3 : -3);
    return e >= 0 && e < size ? std::optional<int>(e) : std::nullopt;
}
// A held press as on_mouse_button queues it (L-608): "H<pid> <x> <y> <wid> <press ms>\t<events>".
struct HeldPress { uint32_t pid = 0, wid = 0; int x = 0, y = 0; int64_t ms = 0; std::string events; };
inline std::optional<HeldPress> parse_held_press(const std::string& item) {
    const auto tab = item.find('\t');
    HeldPress h;
    long long ms = 0;
    if (item.empty() || item[0] != 'H' || tab == std::string::npos ||
        sscanf_s(item.substr(1, tab - 1).c_str(), "%u %d %d %u %lld", &h.pid, &h.x, &h.y, &h.wid, &ms) != 5)
        return std::nullopt;
    h.ms = ms;
    h.events = item.substr(tab + 1);
    return h;
}
// Gate 7 L1: a later press ends a held press's wait (the user is not waiting), but not the second
// press of a double-click (same window, within the double-click time): it waits with the first
// and follows it at once; ended, the two reached macOS as two single clicks.
inline bool ends_hold(const HeldPress& held, const HeldPress& later, int64_t double_click_ms) {
    return later.wid != held.wid || later.ms - held.ms > double_click_ms;
}
}
