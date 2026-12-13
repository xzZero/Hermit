#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include "wsm/guest_app_path.hpp"

namespace wsm::runtime {
// BSD ps etime: mm:ss, hh:mm:ss, or days-hh:mm:ss.
inline int64_t desktop_elapsed_seconds(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\r' || text.back() == '\n')) text.remove_suffix(1);
    int64_t days = 0, total = 0, value = 0;
    int colons = 0; bool digits = false, has_days = false;
    for (char c : text) {
        if (c >= '0' && c <= '9') {
            value = value * 10 + c - '0'; digits = true;
            if (value > 1000000) return -1;
        } else if (c == '-' && digits && !has_days && colons == 0) {
            days = value; value = 0; digits = false; has_days = true;
        } else if (c == ':' && digits && colons < 2) {
            total = (total + value) * 60; value = 0; digits = false; ++colons;
        } else return -1;
    }
    if (!digits || colons == 0 || (has_days && colons != 2) || value >= 60) return -1;
    return days * 86400 + total + value;
}
// This watchdog only runs after runtime-ready, outside provisioning. Do not
// repeat the first-install migration deadline on every completed-runtime boot.
inline bool account_recovery_due(int64_t seconds) { return seconds >= 30; }
inline bool window_watcher_timed_out(int64_t quiet_ms, bool received_output) {
    return quiet_ms >= (received_output ? 15000 : 120000);
}
inline const char* desktop_probe_command() {
    return "P=$(pgrep -x UserAccountUpdater | head -n 1); "
           "if [ -n \"$P\" ]; then printf 'UAU %s ' \"$P\"; ps -p \"$P\" -o etime=; "
           "elif [ \"$(stat -f %Su /dev/console)\" = wsm ]; then "
           "pgrep -x Dock >/dev/null || launchctl kickstart gui/$(id -u)/com.apple.Dock.agent 2>/dev/null; "
           "pgrep -x Finder >/dev/null || launchctl kickstart gui/$(id -u)/com.apple.Finder 2>/dev/null; "
           "if pgrep -x Dock >/dev/null && pgrep -x Finder >/dev/null; then echo READY; else echo BOOTING; fi; "
           // The login window after a logout (automatic login only happens at boot: after a
           // logout the runtime sat at "Your password is required to log in" for good). Only
           // when wsm had a console session since this boot (last(1) lists newest first): before
           // the first automatic login, a slow boot sat there over 120 s and was restarted.
           "elif [ \"$(stat -f %Su /dev/console)\" = root ] && L=$(pgrep -x loginwindow | tail -n 1) && [ -n \"$L\" ] && "
           "last 2>/dev/null | sed '/^reboot /q' | grep -q '^wsm  *console'; then "
           "printf 'LOGIN '; ps -p \"$L\" -o etime=; "
           "else echo BOOTING; fi";
}
// Root commands (launchctl asuser and the recovery need root): WindowStreamer::quick_root/root_exec
// run them over Hermit's privileged login (0.3.2), never through the macOS user's sudo.
inline std::string gui_open_command(const std::string& app, const std::string& flags = "") {
    const char* option = app.find('/') != std::string::npos ? "" : app.find('.') != std::string::npos ? "-b " : "-a ";
    return "/bin/launchctl asuser $(id -u wsm) /usr/bin/sudo -n -u wsm /usr/bin/open " + flags +
           std::string(option) + guest_shell_quote(app);
}
// Stacked windows: hmt-raise (hermit-guest-setup.sh builds it) brings window wid of pid to the
// front through Accessibility. Opened by LaunchServices, so macOS keeps that permission for
// hmt-raise itself, not for ssh; -W waits until it quits, -g keeps it in the background. Prints
// "hmt-raise: <nonce> <answer>" (parse_guest_raise); an old answer is removed first. nonce: hex,
// new per request, echoed by hmt-raise so an older run's answer is never taken for this one. close
// (L-604): it then presses that window's close button.
// Runs as root (quick_root). L-4.1/L-9.1: the request goes into /var/run/hermit, root:wheel 755,
// written whole and renamed, so no process of the macOS user can forge one; hmt-raise refuses a
// request folder or file that is not root's or is writable by others. raise.out stays in the
// user's cache folder and is touched only as wsm (root would follow the user's links there).
inline std::string guest_raise_command(uint32_t pid, uint32_t wid, const std::string& nonce, bool close = false) {
    return "r=/var/run/hermit; o=/Users/wsm/Library/Caches/Hermit/raise.out; "
           "mkdir -p \"$r\" && chown root:wheel \"$r\" && chmod 755 \"$r\" && "
           "/usr/bin/sudo -n -u wsm /bin/rm -f \"$o\" && echo '" + std::to_string(pid) + " " +
           std::to_string(wid) + " " + nonce + (close ? " close" : "") + "' > \"$r/raise.req.new\" && "
           "chmod 644 \"$r/raise.req.new\" && mv -f \"$r/raise.req.new\" \"$r/raise.req\" && " +
           gui_open_command("/usr/local/hermit/libexec/hmt-raise.app", "-W -g ") +
           "; echo \"hmt-raise: $(/usr/bin/sudo -n -u wsm /usr/bin/head -n 1 \"$o\" 2>/dev/null)\"";
}
inline std::string recover_runtime_account_command(uint32_t pid) {
    const auto p = std::to_string(pid);
    const std::string identity = "[ \"$(ps -p " + p + " -o comm=)\" = /System/Library/CoreServices/UserAccountUpdater ]";
    // Same bounded recovery used by provisioning, also needed on later boots.
    // Validate the live executable, and record one attempt per process per boot.
    return identity + " || exit 1; M=/private/var/run/wsm-uau-" + p + ".recovered; "
           "[ ! -e \"$M\" ] || exit 0; touch \"$M\" || exit 1; "
           "pkill -TERM -x IndexSettings 2>/dev/null; "
           "pkill -TERM -x languageassetd 2>/dev/null; "
           "kill -TERM " + p + "; sleep 2; " + identity + " && kill -KILL " + p + "; true";
}
}
