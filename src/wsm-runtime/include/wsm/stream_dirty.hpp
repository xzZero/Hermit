#pragma once
// Pure rules for the window streamer's guest work (P5), host-tested in hermit_stream_dirty_tests.
#include <cstdint>
#include <cstdlib>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace wsm::runtime {

// The guest window watcher (JXA, window_streamer.cpp), run over SSH while Hermit streams.
extern const char* kWindowScript;

// A rectangle in frame pixels, half-open. x0 >= x1 (or y0 >= y1) is empty.
struct PxRect { int x0, y0, x1, y1; };

// P5 F2 (TD-27): the capture loop crops a window from QEMU's VNC frame only when the frame's
// changed area touches it, its geometry changed, it was never presented, or it was shown while
// the window stack was unsettled and must be cropped again now that it settled.
inline bool window_needs_crop(PxRect window, PxRect dirty, bool geometry_changed, bool never_presented, bool redo) {
    return geometry_changed || never_presented || redo ||
           (dirty.x0 < window.x1 && window.x0 < dirty.x1 && dirty.y0 < window.y1 && window.y0 < dirty.y1);
}

// P5 W3 (L-20): Hermit's own first-run work in the guest (prewarm, system icons, the leftover
// cleanup) starts only on a quiet guest: 1-minute load below 4.0 and no user launch waiting for
// its window. After 10 minutes of waiting it starts anyway.
inline bool first_run_work_may_start(double guest_load_1min, bool user_launch_pending, int64_t waited_ms) {
    return (guest_load_1min < 4.0 && !user_launch_pending) || waited_ms >= 600000;
}

// The 1-minute load from macOS's "sysctl -n vm.loadavg" ("{ 2.10 1.50 1.20 }"); nullopt otherwise.
inline std::optional<double> parse_loadavg(std::string_view out) {
    const auto brace = out.find('{');
    if (brace == std::string_view::npos) return std::nullopt;
    const std::string rest(out.substr(brace + 1));
    char* end = nullptr;
    const double load = std::strtod(rest.c_str(), &end);
    if (end == rest.c_str() || load < 0) return std::nullopt;
    return load;
}

// A user launch (app -> when it was asked for, steady ms) holds first-run work until its window
// shows (the streamer then drops it) or for at most 120 s.
inline bool user_launch_pending(const std::map<std::string, int64_t>& launches, int64_t now_ms) {
    for (const auto& [app, asked_ms] : launches)
        if (now_ms - asked_ms < 120000) return true;
    return false;
}

// P5 W4 (L-20): an app asked for at requested_ms that still has no window 45 s later is opened
// once more (attempts counts earlier re-launches of that request).
inline bool should_relaunch(int64_t requested_ms, int64_t now_ms, bool has_window, int attempts) {
    return !has_window && attempts == 0 && now_ms - requested_ms >= 45000;
}

} // namespace wsm::runtime
