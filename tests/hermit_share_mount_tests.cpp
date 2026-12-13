// mount_share's guest commands (review H1): mounting never unmounts, and off unmounts once.
#include "wsm/window_streamer.hpp"

#include <iostream>
#include <string>

#define CHECK(cond) do { \
    if (!(cond)) { \
        std::cerr << "CHECK FAILED at line " << __LINE__ << ": " #cond "\n"; \
        return 1; \
    } \
} while (0)

int main() {
    const std::string url = "http://10.0.2.2:17622/0123456789abcdef/";
    const auto on = wsm::runtime::share_mount_commands(true, true, url, "$HOME/Windows/Hermit-share/Desktop", "", "");
    CHECK(on.size() == 3 && on[0].find("mount_webdav") != std::string::npos && on[0].find(url) != std::string::npos);
    for (const auto& c : on) CHECK(c.find("umount") == std::string::npos && c.find("/Volumes") == std::string::npos);   // /Volumes: C2 setup only
    for (const bool setup_ok : {true, false}) {   // off unmounts even when guest setup failed
        const auto off = wsm::runtime::share_mount_commands(false, setup_ok, url, "", "", "");
        CHECK(off.size() == 1 && off[0].find("umount ~/Windows") != std::string::npos && off[0].find("mount_webdav") == std::string::npos &&
              off[0].find("/Volumes") == std::string::npos);
    }
    // L3 (GL2): guest setup failed, so an older Hermit's PAC may still be set: no mount, and no
    // unmount of a working share either; the next connect retries.
    CHECK(wsm::runtime::share_mount_commands(true, false, url, "$HOME/Windows/Hermit-share/Desktop", "", "").empty());

    // L-110 drops: inside a share opened in place (files and folders), outside copied to
    // ~/Downloads/WSM under a safe name first; a folder outside every share is skipped.
    using wsm::runtime::plan_drop;
    const auto in_share = plan_drop("$HOME/Windows/Hermit-share/a b.txt", "a b.txt", false);
    CHECK(in_share && in_share->open_path == "$HOME/Windows/Hermit-share/a b.txt" && in_share->copy_name.empty());
    const auto dir_in_share = plan_drop("$HOME/Windows/Hermit-share/dir", "dir", true);
    CHECK(dir_in_share && dir_in_share->open_path == "$HOME/Windows/Hermit-share/dir" && dir_in_share->copy_name.empty());
    const auto outside = plan_drop("", "a b;$(x)\xc3\xa9.txt", false);
    CHECK(outside && outside->copy_name == "a_b___x___.txt" && outside->open_path == "$HOME/Downloads/WSM/a_b___x___.txt");
    CHECK(!plan_drop("", "dir", true));
    CHECK(!plan_drop("", "", false));
    CHECK(!plan_drop("", "..", false) && !plan_drop("", "...", false));   // never a name that leaves Downloads/WSM
    // Finder reveals the items, another app opens them, a bad bundle id falls back to the default app.
    using wsm::runtime::drop_open_command;
    CHECK(drop_open_command("com.apple.finder", " \"x\"") == "open -R \"x\"");
    CHECK(drop_open_command("com.example.App", " \"x\"") == "open -b com.example.App \"x\"");
    CHECK(drop_open_command("bad;id", " \"x\"") == "open \"x\"");
    CHECK(drop_open_command("", " \"x\"") == "open \"x\"");
    std::cout << "hermit_share_mount_tests passed\n";
    return 0;
}
