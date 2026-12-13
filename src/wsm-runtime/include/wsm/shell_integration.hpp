#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace wsm::runtime {

// Extracts the highest-resolution PNG chunk (ic10/ic09/ic08/ic07) from an Apple .icns file
// and writes a valid Windows .ico file (PNG-in-ICO format supported since Windows Vista).
bool convert_icns_to_ico(const std::string& icns_path, const std::string& ico_out_path);

// Adds an installed Mac app to the Start menu (top level) and the Desktop with its own icon and
// taskbar identity. The shortcuts run hermitlaunch.exe <bundle_id>, which wakes the runtime if needed.
bool create_app_start_menu_shortcut(const std::string& app_name,
                                    const std::string& bundle_id,
                                    const std::string& ico_path,
                                    std::string& out_lnk_path);

// Registers HKCU\Software\Classes file associations for .dmg, .pkg, and .app
// so double-clicking them in Windows Explorer invokes `hermitlaunch.exe --install "%1"` (no admin required).
bool register_windows_shell_associations(const std::string& wsm_exe_path, std::string& err);

// The ProgId to give an extension back at uninstall, saved as "HermitPrevious" in Hermit's ProgId
// key: what the extension had before Hermit took it (current, when not Hermit's own), else the one
// saved earlier. The uninstaller restores it (packaging/wsm-setup.iss RemoveOwnRegistrations).
inline std::string previous_file_type_owner(const std::string& current, const std::string& ours, const std::string& saved) {
    return current.empty() || current == ours ? saved : current;
}

// Removes the Start menu and Desktop shortcuts of an app.
void remove_app_shortcuts(const std::string& app_name, const std::string& bundle_id);


} // namespace wsm::runtime
