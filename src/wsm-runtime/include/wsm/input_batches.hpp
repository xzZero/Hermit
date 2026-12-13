#pragma once
#include <algorithm>
#include <deque>
#include <string>
#include <vector>
#include <utility>
#include <set>
#include <cstdint>

namespace wsm::runtime {
inline std::string input_key_code(const std::string& events) {
    auto type = events.find("\"qcode\"");
    if (type == std::string::npos) return {};
    auto data = events.find("\"data\":\"", type);
    if (data == std::string::npos) return {};
    data += 8;
    const auto end = events.find('"', data);
    return end == std::string::npos ? std::string{} : events.substr(data, end - data);
}
inline std::string released_input_events(const std::set<std::string>& held_keys) {
    std::string out;
    for (auto button : {"left","right","middle"}) {
        if (!out.empty()) out += ',';
        out += "{\"type\":\"btn\",\"data\":{\"down\":false,\"button\":\"" + std::string(button) + "\"}}";
    }
    std::set<std::string> keys = held_keys;
    for (auto key : {"shift","shift_r","ctrl","ctrl_r","meta_l","meta_r","alt","alt_r"}) keys.insert(key);
    for (const auto& key : keys) out += ",{\"type\":\"key\",\"data\":{\"down\":false,\"key\":{\"type\":\"qcode\",\"data\":\"" + key + "\"}}}";
    return out;
}
// A release QEMU did not take is sent again later: lost, it leaves the key or button down in macOS
// (L-601's own Shift around a sideways scroll stayed down). Wheel notches (press and release) not.
inline bool lost_release_retry(const std::string& events) {
    return events.find("\"down\":false") != std::string::npos && events.find("\"down\":true") == std::string::npos;
}
// Gate 7 L1: retries of a command while the drain has time left (budget_end): 12 for a release,
// 2 for anything else; none once it is spent, so a hung QEMU cannot stall all input for minutes.
inline int release_retries(const std::string& events, int64_t now, int64_t budget_end) {
    if (now >= budget_end) return 0;   // Low 2: the drain's time is spent (PendingReleases keeps a release)
    return lost_release_retry(events) ? 12 : 2;
}
// 0.2.1 re-review Low 2: one drain of the input queue stalls at most this long in all, every
// command's first attempt and retries included (QEMU's main loop hung), not 10 s per command.
inline constexpr int64_t kInputDrainBudgetMs = 10000;
// How long one attempt waits for QEMU's acknowledgement: 3 s, cut to what is left of the drain
// (drain_end); 0 = the drain's time is spent, do not try now.
inline int64_t input_attempt_ms(int64_t now, int64_t drain_end) {
    return now >= drain_end ? 0 : std::min<int64_t>(3000, drain_end - now);
}
// 0.2.1 re-review Low 1: releases QEMU did not take in a drain. They are sent first in the next
// drain (the next input, or the releases queued on focus loss) until delivered, so a lost Cmd-up is never dropped. A newer release of the same single
// key or button replaces the older one; presses are never kept.
class PendingReleases {
public:
    void keep(const std::string& events) {
        if (!lost_release_retry(events)) return;
        const auto id = identity(events);
        q_.erase(std::remove_if(q_.begin(), q_.end(), [&](const std::string& e) { return identity(e) == id; }), q_.end());
        q_.push_back(events);
    }
    std::vector<std::string> take() { std::vector<std::string> out; out.swap(q_); return out; }
    bool empty() const { return q_.empty(); }
private:
    // One event: its key or button; several (the focus-loss releases): the whole text.
    static std::string identity(const std::string& events) {
        size_t n = 0;
        for (size_t at = events.find("\"data\":{"); at != std::string::npos; at = events.find("\"data\":{", at + 1)) ++n;
        if (n != 1) return events;
        if (auto key = input_key_code(events); !key.empty()) return "key:" + key;
        const auto b = events.find("\"button\":\"");
        return b == std::string::npos ? events : "btn:" + events.substr(b + 10, events.find('"', b + 10) - (b + 10));
    }
    std::vector<std::string> q_;
};
// Pace only a burst which can overrun USB HID's 10 ms polling queue. Human
// input already spaced in time must not pay a sleep after every transition.
struct InputCadence {
    int64_t keyboard_due = 0, pointer_due = 0, wheel_due = 0;
    static bool wheel(const std::string& events) {
        return events.find("\"wheel-") != std::string::npos && events.find("\"left\"") == std::string::npos &&
               events.find("\"right\"") == std::string::npos && events.find("\"middle\"") == std::string::npos;
    }
    static int interval(const std::string& events) {
        const auto key = input_key_code(events);
        if (!key.empty()) {
            // Extended PC scancodes occupy two entries in QEMU's HID queue.
            static const std::set<std::string> extended = {"ctrl_r", "alt_r", "meta_l", "meta_r",
                "insert", "delete", "home", "end", "pgup", "pgdn", "left", "right", "up", "down", "kp_divide",
                "audiomute", "volumedown", "volumeup", "audioplay", "audionext", "audioprev", "compose", "print"};   // P6 N3
            // The keyboard is polled every 1 ms (WSM's QEMU, usb-kbd bInterval 4) and QEMU passes
            // one key change per poll: 2 ms keeps each change in a poll of its own.
            return extended.count(key) ? 3 : 2;
        }
        // Wheel notches are merged into one HID report per batch (see synchronized_input_batches):
        // a short gap keeps QEMU's report queue from overflowing during a fast scroll.
        if (wheel(events)) return 4;
        // Buttons go through the USB tablet, which macOS polls every 1 ms (high-speed endpoint,
        // bInterval 4): 3 ms keeps a press and its release in separate reports. (The keyboard
        // is polled every 1 ms too, hence 2 ms above.)
        return events.find("\"down\"") != std::string::npos ? 3 : 0;
    }
    int64_t wait_ms(const std::string& events, int64_t now) const {
        if (!interval(events)) return 0;
        // L-601: a key and a wheel report wait for each other, so a Shift sent around wheel
        // notches (Shift + wheel scrolls sideways) reaches macOS before and after them.
        const auto due = !input_key_code(events).empty() ? std::max(keyboard_due, wheel_due)
                         : wheel(events)                 ? std::max(pointer_due, keyboard_due)
                                                         : pointer_due;
        return due > now ? due - now : 0;
    }
    void delivered(const std::string& events, int64_t now) {
        const auto gap = interval(events);
        if (!gap) return;
        (input_key_code(events).empty() ? pointer_due : keyboard_due) = now + gap;
        if (wheel(events)) wheel_due = now + gap;
    }
};
// QEMU synchronizes HID state once per input-send-event command. A press and
// release in one command can collapse to no click. Coalesce pointer moves, and wheel notches
// ('W' events): QEMU adds every wheel press of one command to the same report's wheel delta,
// so a fast scroll arrives as a few large reports instead of one 10 ms-paced report per notch
// (scrolling lagged hundreds of milliseconds behind the mouse wheel).
inline std::vector<std::string> synchronized_input_batches(const std::deque<std::string>& events) {
    std::vector<std::string> batches;
    std::string movement;
    int wheel_batch = -1, wheel_notches = 0;
    bool wheel_up = false;
    constexpr int kMaxNotchesPerReport = 12;
    for (const auto& event : events) {
        if (event.empty()) continue;
        if (event[0] == 'M') { movement = event.substr(1); continue; }
        if (event[0] == 'W') {
            const bool up = event.find("wheel-up") != std::string::npos;
            int notches = 0;
            for (size_t at = event.find("\"down\":true"); at != std::string::npos; at = event.find("\"down\":true", at + 1)) ++notches;
            if (wheel_batch >= 0 && wheel_batch + 1 == static_cast<int>(batches.size()) && up == wheel_up &&
                wheel_notches + notches <= kMaxNotchesPerReport) {
                std::string& merged = batches[static_cast<size_t>(wheel_batch)];
                if (!movement.empty()) { merged += ','; merged += movement; movement.clear(); }
                merged += ',';
                merged += event.substr(1);
                wheel_notches += notches;
                continue;
            }
            std::string batch = std::move(movement); movement.clear();
            if (!batch.empty()) batch += ',';
            batch += event.substr(1);
            batches.push_back(std::move(batch));
            wheel_batch = static_cast<int>(batches.size()) - 1;
            wheel_notches = notches;
            wheel_up = up;
            continue;
        }
        wheel_batch = -1;
        if (event[0] == 'H') {   // a held press (L-608): its own batch, after the moves before it
            if (!movement.empty()) batches.push_back(std::move(movement));
            movement.clear();
            batches.push_back(event);
            continue;
        }
        std::string batch = std::move(movement); movement.clear();
        if (!batch.empty()) batch += ',';
        batch += event[0] == 'E' ? event.substr(1) : event;
        batches.push_back(std::move(batch));
    }
    if (!movement.empty()) batches.push_back(std::move(movement));
    return batches;
}
}
