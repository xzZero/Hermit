// P5 W3 (first-run guest work waits for a quiet guest) and W4 (one re-launch of an app that shows
// no window), both L-20, F2 (only windows QEMU changed are cropped) and D2 (the guest watcher
// backs off), both TD-27/TD-30: the pure rules the window streamer follows.
#include "wsm/stream_dirty.hpp"

#include <climits>
#include <iostream>
#include <string>

#define CHECK(cond) do { \
    if (!(cond)) { \
        std::cerr << "CHECK FAILED at line " << __LINE__ << ": " #cond "\n"; \
        return 1; \
    } \
} while (0)

using namespace wsm::runtime;

int main() {
    // window_needs_crop (plan F2, TD-27): a presented window is cropped again only when QEMU's
    // dirty area (half-open) touches it, its geometry changed, or it waits for a settled redo.
    const PxRect nothing{INT_MAX, INT_MAX, 0, 0};   // the capture loop's "no change" rect
    CHECK(!window_needs_crop({0, 0, 100, 100}, {200, 200, 300, 300}, false, false, false));
    CHECK(window_needs_crop({0, 0, 100, 100}, {99, 99, 300, 300}, false, false, false));
    CHECK(!window_needs_crop({0, 0, 100, 100}, {100, 0, 200, 100}, false, false, false));   // touching
    CHECK(!window_needs_crop({0, 0, 100, 100}, {0, 100, 100, 200}, false, false, false));
    CHECK(!window_needs_crop({0, 0, 100, 100}, nothing, false, false, false));
    CHECK(window_needs_crop({0, 0, 100, 100}, nothing, true, false, false));    // moved or resized
    CHECK(window_needs_crop({0, 0, 100, 100}, nothing, false, true, false));    // never presented
    CHECK(window_needs_crop({0, 0, 100, 100}, nothing, false, false, true));    // redo once settled
    CHECK(window_needs_crop({10, 10, 20, 20}, {0, 0, 1920, 1080}, false, false, false));   // full refresh

    // first_run_work_waits_for_load (plan W3 Step 2).
    CHECK(first_run_work_may_start(2.0, false, 0));
    CHECK(!first_run_work_may_start(24.0, false, 0));
    CHECK(!first_run_work_may_start(2.0, true, 0));
    CHECK(first_run_work_may_start(24.0, true, 600000));
    CHECK(!first_run_work_may_start(4.0, false, 599999));   // 4.0 is not below 4.0

    // sysctl -n vm.loadavg on macOS: "{ 1m 5m 15m }".
    CHECK(parse_loadavg("{ 2.10 1.50 1.20 }\n") == 2.10);
    CHECK(parse_loadavg("{ 24.38 20.01 9.75 }") == 24.38);
    CHECK(!parse_loadavg(""));
    CHECK(!parse_loadavg("sysctl: unknown oid"));
    CHECK(!parse_loadavg("{ }"));
    CHECK(!parse_loadavg("{ -1.0 0 0 }"));

    // A user launch holds first-run work for up to 120 s.
    CHECK(user_launch_pending({{"com.apple.Terminal", 1000}}, 120999));
    CHECK(!user_launch_pending({{"com.apple.Terminal", 1000}}, 121000));
    CHECK(!user_launch_pending({}, 5000));

    // should_relaunch (plan W4 Step 1, L-20): once, 45 s after the request, only without a window.
    CHECK(!should_relaunch(0, 44999, false, 0));
    CHECK(should_relaunch(0, 45000, false, 0));
    CHECK(!should_relaunch(0, 90000, true, 0));
    CHECK(!should_relaunch(0, 90000, false, 1));

    // watcher_backs_off (plan D2, TD-30): 50 ms passes for 2 s after a list change, 250 ms
    // otherwise; the pasteboard check and the "W" resend are timed, not counted in passes.
    // P5 frame-poll fix: also 50 ms for 2 s after a key, click or scroll in the guest, so
    // menus, popovers and panels opened by input are listed without the idle 250 ms wait.
    const std::string script = kWindowScript;
    CHECK(script.find("delay(now - changed < 2000 || sinceInput() < 2 ? 0.05 : 0.25)") != std::string::npos);
    CHECK(script.find("CGEventSourceSecondsSinceLastEventType(0, t)") != std::string::npos);
    CHECK(script.find("[10, 1, 3, 25, 22]") != std::string::npos);   // keyDown, l/r/other mouseDown, scroll
    CHECK(script.find("delay(0.05)") == std::string::npos);   // no fixed 50 ms pass left
    CHECK(script.find("Date.now()") != std::string::npos);
    CHECK(script.find("now - pbAt >= 300") != std::string::npos);
    CHECK(script.find("now - lastW >= 4000") != std::string::npos);
    CHECK(script.find("% 6") == std::string::npos && script.find("% 80") == std::string::npos);
    for (const char* line : {"out(\"S \"", "out(\"W \"", "out(\"K\")", "out(\"C \"", "out(\"A \""})
        CHECK(script.find(line) != std::string::npos);

    std::cout << "hermit_stream_dirty_tests passed\n";
    return 0;
}
