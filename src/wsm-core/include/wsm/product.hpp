#pragma once
// Every externally visible identifier of Hermit. Hermit installs and runs beside WSM and beside
// other WSM forks, so nothing here may equal their values (ports, names, window classes, registry
// values, update feed); tests/fork_hygiene_check.ps1 lists the values that are taken.
#include <cstdint>

namespace wsm::product {

inline constexpr uint16_t kApiPort = 17621;
inline constexpr uint16_t kWebDavPort = 17622;
inline constexpr int kSshDefaultPort = 2422;
inline constexpr int kSshRangeFirst = 53322;
inline constexpr int kSshRangeLast = 53421;

inline constexpr const char* kVmName = "hermit-default";

inline constexpr const wchar_t* kRootEnvVar = L"HERMIT_ROOT";
inline constexpr const wchar_t* kDataDirName = L"Hermit";   // %LOCALAPPDATA%\Hermit
inline constexpr const wchar_t* kFallbackRoot = L"C:\\Hermit";

inline constexpr const wchar_t* kRunValueName = L"Hermit";
inline constexpr const wchar_t* kProgIdPrefix = L"Hermit.";
inline constexpr const wchar_t* kAumidPrefix = L"Hermit.App.";
inline constexpr const char* kAumidPrefixUtf8 = "Hermit.App.";

inline constexpr const wchar_t* kManagerWindowClass = L"HermitNativeManagerWindow";
inline constexpr const wchar_t* kTrayWindowClass = L"Hermit.Runtime.Tray";
inline constexpr const wchar_t* kSessionWatcherClass = L"HermitSessionWatcher";
inline constexpr const wchar_t* kRootlessWindowClass = L"HermitRootlessWindowClass";

inline constexpr const wchar_t* kDaemonMutex = L"Local\\Hermit.hermitd";
inline constexpr const wchar_t* kManagerMutex = L"Local\\Hermit.HermitManager";
// L-326: exists from a Quit request until hermitd exits, so a Manager started meanwhile waits.
inline constexpr const wchar_t* kQuittingEvent = L"Local\\Hermit.Quitting";
inline constexpr const char* kGuestHostKeyAlias = "hermit-guest";

// src/wsm-runtime/CMakeLists.txt sets the same output names.
inline constexpr const wchar_t* kDaemonExe = L"hermitd.exe";
inline constexpr const wchar_t* kManagerExe = L"HermitManager.exe";
inline constexpr const wchar_t* kLauncherExe = L"hermitlaunch.exe";
inline constexpr const wchar_t* kCliExe = L"hermitdbg.exe";
// The user CLI (P2). src/hermit-cli/CMakeLists.txt reads its output name from this line.
// Never "hermit.exe": Cash App's hermit CLI owns that command name.
inline constexpr const wchar_t* kUserCliExe = L"hmt.exe";
inline constexpr const char* kPathToolName = "hmtpath";

// The host's scratch folder in the guest, relative to $HOME (made before each use: scp needs it).
inline constexpr const char* kGuestCacheDir = "Library/Caches/Hermit";

inline constexpr const wchar_t* kUpdateRepo = L"/repos/xzZero/Hermit/releases/latest";
inline constexpr const char* kWingetId = "xzZero.Hermit";
inline constexpr bool kUpdaterEnabled = false;  // P0: updates are disabled, no network call is made.
// Installers are downloaded only from here (review item 3).
inline constexpr const char* kReleaseDownloadPrefix = "https://github.com/xzZero/Hermit/releases/download/";
// The Authenticode signer (certificate subject name) an installer must carry. Not decided yet:
// while empty, no update installs (the check fails closed). Set it with code signing (P8).
inline constexpr const wchar_t* kUpdatePublisher = L"";

} // namespace wsm::product
