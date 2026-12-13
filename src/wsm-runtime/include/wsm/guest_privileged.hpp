#pragma once
// Hermit's privileged login (0.3.2, security review L-4.1/L-9.1). Every command hermitd runs as
// root goes over the hidden account _hermit: key-only SSH from this PC (the private key never
// enters the guest) and passwordless sudo for that account alone. So no Hermit feature needs the
// macOS user's own passwordless sudo, and [user] passwordlessSudo can turn it off: then no app the
// user runs in macOS can become root without the account password.
//
// A runtime made by an older Hermit has no _hermit yet. hermitd makes it at the next start, over
// the old way in (the macOS user's sudo), checks that it works, and only then writes the marker
// below. Until then root commands still go over the macOS user and its sudo, and the setting
// cannot be turned off ("needs one repair": a repair gives the user's sudo back, so the next
// start can make the login).
#include "wsm/guest_app_path.hpp"
#include "wsm/ssh_tools.hpp"

#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>

namespace wsm::runtime {

inline constexpr const char* kPrivilegedUser = "_hermit";
inline constexpr const char* kRuntimeUser = "wsm";

// A command run as root, through sudo, in a clean environment: env -i with a fixed PATH, root's
// own HOME and zsh -f, so no file of the macOS user is read (~/.zshenv, ZDOTDIR; review H-27.1).
// HERMIT_USER and HERMIT_HOME name that user for the guest scripts' steps that act on its files:
// those run as the user (as_user), never as root. SUDO_USER is the SSH login (expanded by the login
// shell before sudo; env -i drops sudo's own): hermit-privileged.sh's lock-out guard reads it.
inline std::string root_command(const std::string& command) {
    return "sudo -n /usr/bin/env -i PATH=/usr/bin:/bin:/usr/sbin:/sbin HOME=/var/root LANG=en_US.UTF-8 "
           "HERMIT_USER=wsm HERMIT_HOME=/Users/wsm SUDO_USER=$(/usr/bin/id -un) /bin/zsh -f -c " + guest_shell_quote(command);
}

// A root script sent on stdin and read whole before it runs ($0 = name), so root never runs a file
// the macOS user can write, and the script's own commands never read the rest of it as input.
// Arguments and variables go in front of the script text (set -- ...; export ...).
inline std::string root_script_command(const std::string& shell, const std::string& name) {
    return shell + " -c \"$(/bin/cat)\" " + name;
}

// The root part of removing an app Hermit installed: a plain /Applications/<...>.app path with no
// "..", no control character, quoted (review I-27.4). nullopt for anything else.
inline std::optional<std::string> app_remove_command(const std::string& bundle) {
    if (bundle.rfind("/Applications/", 0) != 0 || bundle.size() <= 18 || bundle.find("..") != std::string::npos)
        return std::nullopt;
    for (unsigned char c : bundle)
        if (c < 32 || c == 127) return std::nullopt;
    return "pkill -f " + guest_shell_quote(bundle + "/Contents/MacOS/") + "; rm -rf " + guest_shell_quote(bundle);
}

// True when hermitd has checked this instance's privileged login (privileged_login_marker).
inline bool privileged_login_ready(const std::string& root) {
    std::error_code ec;
    return std::filesystem::exists(privileged_login_marker(root), ec);
}

// The SSH login for root commands: _hermit when ready, else the macOS user (its sudo).
inline std::string root_login(const std::string& root) {
    return std::string(privileged_login_ready(root) ? kPrivilegedUser : kRuntimeUser) + "@127.0.0.1";
}

// The stdin for hermit-privileged.sh (run as root with "sh -s"): public_key (one "ssh-ed25519 ..."
// line; "" skips the account step) and wsm_sudo ("on", "off", nullopt leaves the rule as it is).
// Throws std::invalid_argument for any other key text.
inline std::string privileged_setup_stdin(const std::string& script, std::string public_key,
                                          std::optional<bool> wsm_sudo) {
    while (!public_key.empty() && (public_key.back() == '\n' || public_key.back() == '\r' || public_key.back() == ' '))
        public_key.pop_back();
    if (!public_key.empty()) {
        if (public_key.rfind("ssh-ed25519 ", 0) != 0) throw std::invalid_argument("public key is not an ssh-ed25519 key");
        for (unsigned char c : public_key)
            if (c < 32 || c == 127 || c == '\'') throw std::invalid_argument("public key has a control character or quote");
    }
    return "HERMIT_PRIV_KEY=" + guest_shell_quote(public_key) + "\nHERMIT_WSM_SUDO=" +
           guest_shell_quote(!wsm_sudo ? "" : *wsm_sudo ? "on" : "off") + "\n" + script;
}

} // namespace wsm::runtime
