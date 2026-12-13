#pragma once
// 0.3.2: "Install Xcode for iOS development" (setup wizard and Settings > Developer). Hermit checks
// an Xcode .xip the user downloaded from Apple before it copies anything: a xar archive (a .xip
// starts with "xar!"), an Xcode that still runs on Intel Macs (Xcode 27 and later are Apple
// silicon only), and room for it on the drive that holds the macOS runtime. No Apple ID: Hermit
// never downloads Xcode itself.
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>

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
inline XcodeXipCheck check_xcode_xip(const std::string&, const std::string&, uint64_t, uint64_t) {
    return {};   // red test commit: not implemented yet
}

// An Xcode chosen in the setup wizard waits in this file (its UTF-8 path) until macOS is set up;
// hermitd then starts its install. config_dir: the instance's config folder.
inline std::filesystem::path xcode_pending_file(const std::filesystem::path& config_dir) { return config_dir / "xcode-pending"; }

// The waiting .xip's path, and the file removed (one start per choice); empty when none waits.
inline std::string take_pending_xcode(const std::filesystem::path& config_dir) {
    (void)config_dir;
    return {};   // red test commit: not implemented yet
}

} // namespace wsm::runtime
