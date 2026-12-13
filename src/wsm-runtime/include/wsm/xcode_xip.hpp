#pragma once
// 0.3.2: "Install Xcode for iOS development" (setup wizard and Settings > Developer). Hermit checks
// an Xcode .xip the user downloaded from Apple before it copies anything: a xar archive (a .xip
// starts with "xar!"), an Xcode that still runs on Intel Macs (Xcode 27 and later are Apple
// silicon only), and room for it on the drive that holds the macOS runtime. No Apple ID: Hermit
// never downloads Xcode itself.
#include "wsm/guest_app_path.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace wsm::runtime {

struct XcodeXipCheck {
    bool ok = false;
    std::string version;      // from Apple's file name, e.g. "26.6" for Xcode_26.6_Universal.xip
    uint64_t need_bytes = 0;  // free space the install needs
    std::string error;        // user-facing when !ok
};

// The first Xcode that runs only on Apple silicon Macs.
inline constexpr int kXcodeFirstAppleSiliconOnly = 27;

// shortcut: an estimate, not a measurement: the .xip copied into macOS, Xcode unpacked (about 4x
// the archive) and copied once more into /Applications, plus about 10 GB for the iOS platform.
// Revisit with a measured T2 peak (qcow2 growth on the host drive).
inline uint64_t xcode_need_bytes(uint64_t xip_bytes) { return xip_bytes * 9 + 10'000'000'000ull; }

// file_name: the last path component; head: the file's first bytes (at least 4); free_bytes: free
// space on the runtime's drive.
inline XcodeXipCheck check_xcode_xip(const std::string& file_name, const std::string& head, uint64_t size, uint64_t free_bytes) {
    XcodeXipCheck r;
    const auto lower = [](std::string s) {
        for (auto& c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        return s;
    };
    const std::string name = lower(file_name);
    if (name.size() < 5 || name.compare(name.size() - 4, 4, ".xip") != 0) {
        r.error = "Choose Apple's Xcode .xip file, for example Xcode_26.6_Universal.xip.";
        return r;
    }
    if (head.compare(0, 4, "xar!") != 0) {
        r.error = file_name + " is not a complete .xip archive. Download Xcode again from developer.apple.com.";
        return r;
    }
    // Apple's names: Xcode_26.6_Universal.xip, Xcode_16.4.xip, Xcode_26_beta_3.xip.
    size_t at = name.rfind("xcode", 0) == 0 ? 5 : std::string::npos;
    if (at != std::string::npos && at < name.size() && (name[at] == '_' || name[at] == '-' || name[at] == ' ')) ++at;
    while (at != std::string::npos && at < name.size() && ((name[at] >= '0' && name[at] <= '9') ||
           (name[at] == '.' && !r.version.empty() && at + 1 < name.size() && name[at + 1] >= '0' && name[at + 1] <= '9')))
        r.version += name[at++];
    if (r.version.empty() || r.version.size() > 12) {
        r.version.clear();
        r.error = "Hermit reads the Xcode version from the file name. Keep Apple's name, for example Xcode_26.6_Universal.xip.";
        return r;
    }
    if (std::stoi(r.version.substr(0, r.version.find('.'))) >= kXcodeFirstAppleSiliconOnly) {
        r.error = "Xcode " + r.version + " runs only on Apple silicon Macs, and macOS in Hermit runs on an Intel processor. "
                  "Choose Xcode 26 or earlier.";
        return r;
    }
    r.need_bytes = xcode_need_bytes(size);
    if (free_bytes < r.need_bytes) {
        const auto gb = [](uint64_t b) { return std::to_string((b + 500'000'000ull) / 1'000'000'000ull) + " GB"; };
        r.error = "Installing Xcode " + r.version + " needs about " + gb(r.need_bytes) + " free on the Hermit drive, and " +
                  gb(free_bytes) + " is free. Free some space and try again.";
        return r;
    }
    r.ok = true;
    return r;
}

// Red test commit: not implemented yet.
inline bool is_unc_path(const std::string&) { return false; }
struct XcodeFileCheck : XcodeXipCheck {
    uint64_t free_bytes = 0;
};
inline XcodeFileCheck check_xcode_file(const std::string&, const std::string&) { return {}; }
inline std::string xcode_root_command(const std::string&, const std::vector<std::string>&) { return {}; }

// An Xcode chosen in the setup wizard waits in this file (its UTF-8 path) until macOS is set up;
// hermitd then starts its install. config_dir: the instance's config folder.
inline std::filesystem::path xcode_pending_file(const std::filesystem::path& config_dir) { return config_dir / "xcode-pending"; }

// The waiting .xip's path, and the file removed (one start per choice); empty when none waits.
inline std::string take_pending_xcode(const std::filesystem::path& config_dir) {
    const auto f = xcode_pending_file(config_dir);
    std::string path;
    { std::ifstream in(f, std::ios::binary); std::getline(in, path); }
    std::error_code ec;
    std::filesystem::remove(f, ec);
    return path;
}

} // namespace wsm::runtime
