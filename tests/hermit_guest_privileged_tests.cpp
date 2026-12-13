// 0.3.2 (security review L-4.1/L-9.1): Hermit's privileged login. Root commands, the login that
// carries them (the macOS user until hermitd has checked _hermit), the stdin of
// hermit-privileged.sh, and the guest commands that used to call sudo as the macOS user.
#include "wsm/file_access.hpp"
#include "wsm/guest_clock.hpp"
#include "wsm/guest_privileged.hpp"
#include "wsm/guest_ssh.hpp"
#include "wsm/runtime_desktop.hpp"

#include <windows.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

#define CHECK(cond) do { \
    if (!(cond)) { \
        std::cerr << "CHECK FAILED at line " << __LINE__ << ": " #cond "\n"; \
        return 1; \
    } \
} while (0)

namespace fs = std::filesystem;
using namespace wsm::runtime;

namespace {
bool rejected(const std::string& key) {
    try { privileged_setup_stdin("S\n", key, std::nullopt); } catch (const std::invalid_argument&) { return true; }
    return false;
}
bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }
}

int main() {
    // Root: through sudo, in a clean environment with root's HOME and zsh -f, so no file of the
    // macOS user (~/.zshenv, ZDOTDIR) is read (review H-27.1). HERMIT_USER/HERMIT_HOME name the user.
    const std::string env = "sudo -n /usr/bin/env -i PATH=/usr/bin:/bin:/usr/sbin:/sbin HOME=/var/root LANG=en_US.UTF-8 "
                            "HERMIT_USER=wsm HERMIT_HOME=/Users/wsm SUDO_USER=$(/usr/bin/id -un) /bin/zsh -f -c ";
    CHECK(root_command("id") == env + "'id'");
    CHECK(root_command("echo 'a'") == env + "'echo '\\''a'\\'''");
    CHECK(root_command("x").find(" HOME=/Users/wsm") == std::string::npos);   // HERMIT_HOME names it; HOME is root's
    // A root script comes on stdin, read whole before it runs: never a file the user can write.
    CHECK(root_script_command("/bin/zsh -f", "wsm-trim.sh") == "/bin/zsh -f -c \"$(/bin/cat)\" wsm-trim.sh");
    // The root part of /api/apps/remove: only a plain /Applications bundle, quoted (review I-27.4).
    CHECK(app_remove_command("/Applications/Foo Bar.app") ==
          std::optional<std::string>("pkill -f '/Applications/Foo Bar.app/Contents/MacOS/'; rm -rf '/Applications/Foo Bar.app'"));
    CHECK(app_remove_command("/Applications/It's.app")->find("'/Applications/It'\\''s.app'") != std::string::npos);
    CHECK(!app_remove_command("/Applications/A.app\nrm -rf /"));
    CHECK(!app_remove_command("/Applications/A\r.app") && !app_remove_command(std::string("/Applications/A\0.app", 20)));
    CHECK(!app_remove_command("/Applications/../etc.app") && !app_remove_command("/Users/wsm/A.app") && !app_remove_command("/Applications/"));

    // The login: the macOS user until the marker exists, then _hermit; a new disk forgets it.
    const fs::path root = fs::temp_directory_path() / ("hermit-priv-" + std::to_string(GetCurrentProcessId()));
    std::error_code ec;
    fs::remove_all(root, ec);
    const std::string r = root.string();
    CHECK(!privileged_login_ready(r));
    CHECK(root_login(r) == "wsm@127.0.0.1");
    fs::create_directories(privileged_login_marker(r).parent_path());
    std::ofstream(privileged_login_marker(r)) << "_hermit\n";
    CHECK(privileged_login_ready(r));
    CHECK(root_login(r) == "_hermit@127.0.0.1");
    const GuestSsh g = guest_root_ssh_for_root(r);
    CHECK(g.as_root && g.login == L"_hermit@127.0.0.1");
    CHECK(guest_ssh_for_root(r).login == L"wsm@127.0.0.1" && !guest_ssh_for_root(r).as_root);
    forget_guest_host_key(r);
    CHECK(!privileged_login_ready(r));
    fs::remove_all(root, ec);

    // hermit-privileged.sh's stdin: one ssh-ed25519 line (its newline dropped), and the rule's state.
    const std::string key = "ssh-ed25519 AAAAC3Nz wsm-runtime";
    CHECK(privileged_setup_stdin("S\n", key + "\r\n", std::nullopt) ==
          "HERMIT_PRIV_KEY='" + key + "'\nHERMIT_WSM_SUDO=''\nS\n");
    CHECK(privileged_setup_stdin("S\n", "", true) == "HERMIT_PRIV_KEY=''\nHERMIT_WSM_SUDO='on'\nS\n");
    CHECK(privileged_setup_stdin("S\n", "", false) == "HERMIT_PRIV_KEY=''\nHERMIT_WSM_SUDO='off'\nS\n");
    CHECK(rejected("ssh-rsa AAAA x"));
    CHECK(rejected(key + "\nssh-ed25519 BBBB y"));
    CHECK(rejected("ssh-ed25519 AAAA 'x"));

    // Commands hermitd sends to root no longer call sudo as the macOS user: they name that user
    // themselves (id -u wsm, sudo -u wsm from root) and go through root_command.
    CHECK(clock_fix_command(1767225600, 1767225590) == std::string("/bin/date -u 010100002026.00"));
    const std::string open = gui_open_command("com.apple.Safari");
    CHECK(open.rfind("/bin/launchctl asuser $(id -u wsm) /usr/bin/sudo -n -u wsm /usr/bin/open -b 'com.apple.Safari'", 0) == 0);
    CHECK(!has(open, "$(id -u)") && !has(open, "$(id -un)"));
    const std::string fa = file_access_open_command();
    CHECK(fa.rfind("/bin/launchctl asuser $(id -u wsm) /usr/bin/sudo -n -u wsm /usr/bin/open ", 0) == 0);
    CHECK(!has(fa, "sudo -n /bin/launchctl"));
    const std::string uau = recover_runtime_account_command(42);
    CHECK(!has(uau, "sudo") && has(uau, "kill -TERM 42") && has(uau, "touch \"$M\""));

    // L-4.1/L-9.1: hmt-raise's request is written by root, over the root channel, into a folder
    // only root can write; hmt-raise itself still runs as the macOS user (launchctl asuser).
    const std::string raise = root_command(guest_raise_command(2518, 57, "0123456789abcdef0123456789abcdef", true));
    CHECK(raise.rfind("sudo -n /usr/bin/env -i PATH=/usr/bin:/bin:/usr/sbin:/sbin HOME=/var/root ", 0) == 0);
    CHECK(has(raise, "/bin/zsh -f -c '"));
    CHECK(has(raise, "chown root:wheel \"$r\" && chmod 755 \"$r\""));
    CHECK(has(raise, "2518 57 0123456789abcdef0123456789abcdef close'\\'' > \"$r/raise.req.new\""));
    CHECK(has(raise, "/bin/launchctl asuser $(id -u wsm) /usr/bin/sudo -n -u wsm /usr/bin/open -W -g "));
    CHECK(!has(raise, "sudo -n /bin/launchctl"));

    std::cout << "hermit_guest_privileged_tests passed\n";
    return 0;
}
