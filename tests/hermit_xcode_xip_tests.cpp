// 0.3.2 "Install Xcode for iOS development": the host-side check of a chosen Xcode .xip and the
// file that keeps the setup wizard's choice until macOS is set up.
#include "wsm/xcode_xip.hpp"

#include <windows.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#define CHECK(cond) do { \
    if (!(cond)) { std::cerr << "CHECK FAILED at line " << __LINE__ << ": " #cond "\n"; return 1; } \
} while (0)

using wsm::runtime::check_xcode_xip;

int main() {
    constexpr uint64_t kGB = 1'000'000'000ull;
    const std::string xar = std::string("xar!") + '\0' + '\x1c';
    const uint64_t size = 2'965'708'631ull;   // Xcode_26.6_Universal.xip
    {   // intel_capable_xcode_is_accepted
        const auto r = check_xcode_xip("Xcode_26.6_Universal.xip", xar, size, 500 * kGB);
        CHECK(r.ok && r.error.empty());
        CHECK(r.version == "26.6");
        CHECK(r.need_bytes == wsm::runtime::xcode_need_bytes(size) && r.need_bytes > size);
        CHECK(check_xcode_xip("Xcode_16.4.xip", xar, size, 500 * kGB).version == "16.4");
        CHECK(check_xcode_xip("Xcode_26_beta_3.xip", xar, size, 500 * kGB).version == "26");
        CHECK(check_xcode_xip("XCODE_26.6_UNIVERSAL.XIP", xar, size, 500 * kGB).ok);   // Windows names ignore case
    }
    {   // apple_silicon_only_xcode_is_refused (Xcode 27 and later)
        for (const char* name : {"Xcode_27.2.xip", "Xcode_27.3_Release_Candidate.xip", "Xcode_28.xip"}) {
            const auto r = check_xcode_xip(name, xar, size, 500 * kGB);
            CHECK(!r.ok);
            CHECK(r.error.find("only on Apple silicon") != std::string::npos);
            CHECK(r.error.find("Choose Xcode 26 or earlier") != std::string::npos);
        }
    }
    {   // not_a_xip_is_refused
        CHECK(check_xcode_xip("Xcode_26.6.dmg", xar, size, 500 * kGB).error.find(".xip file") != std::string::npos);
        CHECK(check_xcode_xip("Xcode_26.6.xip.part", xar, size, 500 * kGB).error.find(".xip file") != std::string::npos);
        const auto broken = check_xcode_xip("Xcode_26.6_Universal.xip", "<htm", size, 500 * kGB);   // a saved web page
        CHECK(!broken.ok && broken.error.find("not a complete .xip archive") != std::string::npos);
        CHECK(!check_xcode_xip("Xcode_26.6_Universal.xip", "", 0, 500 * kGB).ok);   // empty file
    }
    {   // version_must_be_readable_from_the_name
        for (const char* name : {"Xcode.xip", "MyXcode_26.6.xip", "Xcode_beta.xip", "Xcode_.xip"}) {
            const auto r = check_xcode_xip(name, xar, size, 500 * kGB);
            CHECK(!r.ok && r.error.find("Keep Apple's name") != std::string::npos);
        }
    }
    {   // too_little_free_space_is_refused
        const uint64_t need = wsm::runtime::xcode_need_bytes(size);
        const auto r = check_xcode_xip("Xcode_26.6_Universal.xip", xar, size, need - 1);
        CHECK(!r.ok && r.error.find("free on the Hermit drive") != std::string::npos);
        CHECK(check_xcode_xip("Xcode_26.6_Universal.xip", xar, size, need).ok);
    }
    {   // pending_choice_is_taken_once
        wchar_t tmp[MAX_PATH]{};
        GetTempPathW(MAX_PATH, tmp);
        const auto dir = std::filesystem::path(tmp) / ("hermit-xcode-xip-" + std::to_string(GetCurrentProcessId()));
        std::filesystem::create_directories(dir);
        CHECK(wsm::runtime::take_pending_xcode(dir).empty());
        std::ofstream(wsm::runtime::xcode_pending_file(dir), std::ios::binary) << "H:\\Downloads\\Xcode_26.6_Universal.xip\n";
        CHECK(wsm::runtime::take_pending_xcode(dir) == "H:\\Downloads\\Xcode_26.6_Universal.xip");
        CHECK(!std::filesystem::exists(wsm::runtime::xcode_pending_file(dir)));
        CHECK(wsm::runtime::take_pending_xcode(dir).empty());
        std::filesystem::remove_all(dir);
    }
    {   // I-28.3: a .xip on another computer is refused before Windows opens it (NTLM)
        for (const char* p : {"\\\\nas\\share\\Xcode_26.6_Universal.xip", "//nas/share/Xcode_26.6_Universal.xip",
                              "\\\\?\\UNC\\nas\\share\\Xcode_26.6_Universal.xip"}) {
            CHECK(wsm::runtime::is_unc_path(p));
            const auto r = wsm::runtime::check_xcode_file(p, "C:\\");
            CHECK(!r.ok && r.error.find("on another computer") != std::string::npos);
        }
        CHECK(!wsm::runtime::is_unc_path("C:\\Downloads\\Xcode_26.6_Universal.xip"));
    }
    {   // check_xcode_file on a local file (also used again when a waiting choice starts, I-28.4)
        wchar_t tmp[MAX_PATH]{};
        GetTempPathW(MAX_PATH, tmp);
        const auto dir = std::filesystem::path(tmp) / ("hermit-xcode-file-" + std::to_string(GetCurrentProcessId()));
        std::filesystem::create_directories(dir);
        const auto f = dir / "Xcode_26.6_Universal.xip";
        std::ofstream(f, std::ios::binary) << "xar!" << std::string(60, 'x');
        auto r = wsm::runtime::check_xcode_file(f.string(), dir.string());
        CHECK(r.ok && r.version == "26.6" && r.free_bytes > 0);
        std::ofstream(f, std::ios::binary | std::ios::trunc) << "<html>";   // replaced after the wizard
        r = wsm::runtime::check_xcode_file(f.string(), dir.string());
        CHECK(!r.ok && r.error.find("not a complete .xip") != std::string::npos);
        CHECK(!wsm::runtime::check_xcode_file((dir / "gone.xip").string(), dir.string()).ok);
        std::filesystem::remove_all(dir);
    }
    {   // M-28.1: root runs hermit-xcode-root.sh inline, under env -i with a system PATH, never a
        // file or a shell start-up file of the macOS user; arguments are quoted.
        const auto cmd = wsm::runtime::xcode_root_command("echo hi\n", {"/Users/wsm/x y/Xcode.app", "7"});
        CHECK(cmd.rfind("sudo -n /usr/bin/env -i PATH=/usr/bin:/bin:/usr/sbin:/sbin /bin/sh -c ", 0) == 0);
        CHECK(cmd.find("| /usr/bin/base64 -D | /bin/sh -s -- ") != std::string::npos);
        CHECK(cmd.find(" " + wsm::runtime::guest_command_base64("echo hi\n") + " '/Users/wsm/x y/Xcode.app' '7'") != std::string::npos);
        CHECK(cmd.find("zsh") == std::string::npos && cmd.find("HOME=") == std::string::npos && cmd.find("echo hi") == std::string::npos);
    }
    std::cout << "hermit_xcode_xip_tests: all passed\n";
    return 0;
}
