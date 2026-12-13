#include "wsm/app_installer.hpp"
#include "wsm/guest_app_path.hpp"
#include "wsm/guest_setup.hpp"
#include "wsm/shell_integration.hpp"
#include "wsm/ssh_tools.hpp"
#include "wsm/updater.hpp"   // sha256_handle
#include "wsm/xcode_xip.hpp"

#include <windows.h>

#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace wsm::runtime {

namespace fs = std::filesystem;

namespace {

std::string jesc(const std::string& s) {
    std::string o;
    for (char c : s) {
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\r': break;
            case '\t': o += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) break;
                o += c;
        }
    }
    return o;
}

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// A file name that's safe on the remote command line; keeps compound extensions (.tar.gz).
std::string safe_remote_name(const std::string& name) {
    std::string o;
    for (char c : name) o += (std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == '_') ? c : '_';
    return o.empty() ? std::string("package") : o;
}

std::vector<std::string> split(const std::string& s, char d) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == d) { out.push_back(cur); cur.clear(); }
        else cur += c;
    }
    out.push_back(cur);
    return out;
}

// Paths arrive as UTF-8 (HTTP body from the manager, Explorer handler, file picker). The narrow
// std::filesystem / CreateProcessA APIs read them in the ANSI code page instead, so any non-ASCII
// character (a Chinese, Cyrillic or accented folder name) made a present file "not found" (#123).
std::wstring widen(const std::string& s, UINT cp) {
    if (s.empty()) return {};
    const DWORD flags = cp == CP_UTF8 ? MB_ERR_INVALID_CHARS : 0;
    int n = MultiByteToWideChar(cp, flags, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(cp, flags, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::string narrow_utf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n > 0 ? n : 0), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

// The file as Windows knows it: UTF-8 first, then the ANSI code page (older callers).
fs::path resolve_local(const std::string& utf8) {
    std::error_code ec;
    fs::path p(widen(utf8, CP_UTF8));
    if (!p.empty() && fs::exists(p, ec)) return p;
    fs::path a(widen(utf8, CP_ACP));
    if (!a.empty() && fs::exists(a, ec)) return a;
    return p.empty() ? a : p;
}

// Last path component of a UTF-8 path, without converting through the ANSI code page.
std::string utf8_filename(const std::string& path) {
    std::string p = path;
    while (!p.empty() && (p.back() == '\\' || p.back() == '/')) p.pop_back();
    const auto cut = p.find_last_of("\\/");
    return cut == std::string::npos ? p : p.substr(cut + 1);
}

std::string utf8_stem(const std::string& path) {
    std::string n = utf8_filename(path);
    const auto dot = n.find_last_of('.');
    return dot == std::string::npos || dot == 0 ? n : n.substr(0, dot);
}

bool ascii_only(const std::wstring& w) {
    for (wchar_t c : w) if (c > 126 || c < 32) return false;
    return true;
}

int run_hidden_w(std::wstring cmdline, DWORD timeout_ms) {
    STARTUPINFOW si{}; si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmdline.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return -1;
    if (WaitForSingleObject(pi.hProcess, timeout_ms) != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 255);
    DWORD code = 255;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return static_cast<int>(code);
}

const char* const kCancelled = "The install was cancelled.";

} // namespace

std::string install_failure_reason(int rc, const std::string& last_error) {
    if (rc == kGuestScriptTimedOut)   // ssh is cut, but the install in macOS (ditto, xip) goes on
        return "the install took longer than " + std::to_string(kAppInstallTimeoutMs / 3600000) +
               " hours, so Hermit stopped waiting. It may still be running in macOS. For Xcode, once /Applications/Xcode.app is "
               "complete, finish it in a macOS Terminal: sudo xcodebuild -license accept && sudo xcodebuild -runFirstLaunch && "
               "sudo DevToolsSecurity -enable, and for the iOS platform xcodebuild -downloadPlatform iOS -architectureVariant universal "
               "(or install the .xip again, which repeats the whole install)";
    return last_error.empty() ? "the installer stopped unexpectedly" : last_error;
}

bool png_to_ico(const std::string& png_path, const std::string& ico_path) {
    std::ifstream in(png_path, std::ios::binary);
    if (!in) return false;
    std::string png((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (png.size() < 24 || png.compare(1, 3, "PNG") != 0) return false;
    auto u32 = [](uint32_t v, std::string& o) { for (int i = 0; i < 4; ++i) o += static_cast<char>((v >> (8 * i)) & 0xFF); };
    auto u16 = [](uint16_t v, std::string& o) { o += static_cast<char>(v & 0xFF); o += static_cast<char>(v >> 8); };
    std::string ico;
    u16(0, ico); u16(1, ico); u16(1, ico);               // ICONDIR: reserved, type=icon, count
    ico += '\0'; ico += '\0'; ico += '\0'; ico += '\0';  // 256x256 (0 = 256), no palette, reserved
    u16(1, ico); u16(32, ico);                           // planes, bpp
    u32(static_cast<uint32_t>(png.size()), ico);
    u32(22, ico);                                        // data offset
    ico += png;
    fs::create_directories(fs::path(ico_path).parent_path());
    std::ofstream out(ico_path, std::ios::binary | std::ios::trunc);
    out.write(ico.data(), static_cast<std::streamsize>(ico.size()));
    return static_cast<bool>(out);
}

AppInstaller::AppInstaller(std::string wsm_root, RuntimeHost& runtime, WindowStreamer& streamer,
                           AppRegistry& registry, std::mutex& registry_mu)
    : root_(std::move(wsm_root)), runtime_(runtime), streamer_(streamer), registry_(registry), registry_mu_(registry_mu) {}

AppInstaller::~AppInstaller() {
    if (worker_.joinable()) worker_.join();
}

uint64_t AppInstaller::start(const std::string& raw, bool open_after, bool accept_xcode_license, bool ios_platform) {
    if (busy_.exchange(true)) return 0;
    std::string path = raw;
    while (!path.empty() && (path.back() == '\r' || path.back() == '\n' || path.back() == ' ' || path.back() == '"')) path.pop_back();
    while (!path.empty() && (path.front() == '"' || path.front() == ' ')) path.erase(0, 1);
    uint64_t job = next_job_.fetch_add(1);
    cancel_.store(false);
    {
        std::lock_guard<std::mutex> lk(mu_);
        st_ = InstallStatus{};
        st_.job = job;
        st_.running = true;
        st_.file = utf8_filename(path);
        st_.stage = "Getting ready";
        st_.opens = open_after;
        st_.accept_xcode_license = accept_xcode_license;
        st_.ios_platform = ios_platform;
    }
    if (worker_.joinable()) worker_.join();
    worker_ = std::thread(&AppInstaller::run, this, job, path, open_after, false, accept_xcode_license, ios_platform);
    return job;
}

uint64_t AppInstaller::start_builtin(const std::string& a, bool open_after) {
    if (!is_guest_app_path(a) || busy_.exchange(true)) return 0;
    uint64_t job = next_job_.fetch_add(1);
    {
        std::lock_guard<std::mutex> lk(mu_);
        st_ = InstallStatus{};
        st_.job = job;
        st_.running = true;
        st_.file = guest_app_name(a);
        st_.stage = "Getting ready";
        st_.opens = open_after;
    }
    if (worker_.joinable()) worker_.join();
    worker_ = std::thread(&AppInstaller::run, this, job, a, open_after, true, true, false);
    return job;
}

bool AppInstaller::cancel() {
    if (!busy_.load() || cancel_.exchange(true)) return busy_.load();
    const std::string job = std::to_string(status().job);
    set(status().percent, "Cancelling");
    // wsm-install.sh ignores a closed ssh session (P7-S1), so stop this job's long steps in macOS;
    // each then fails and cleans up. L-28.2: only this job's processes: root's xip by the inbox
    // name, its signature check and xcodebuild by the stage folder (killed as root, through the same
    // root command as the install), the iOS platform download by its PID. [x] keeps pkill off its
    // own shell.
    std::thread([this, job] {
        const std::string cache = streamer_.guest_cache();
        streamer_.guest_exec("kill \"$(cat ~/" + cache + "/xcode-" + job + ".pid 2>/dev/null)\" 2>/dev/null; " +
                             xcode_root_command("pkill -f '/inbo[x]/" + job + "-|/xcode-stag[e]/" + job + "/'; true", {}) + "; true",
                             nullptr, 30000);
    }).detach();
    return true;
}

InstallStatus AppInstaller::status() const {
    std::lock_guard<std::mutex> lk(mu_);
    return st_;
}

std::string AppInstaller::status_json() const {
    InstallStatus s = status();
    std::ostringstream o;
    o << "{\"job\":" << s.job << ",\"running\":" << (s.running ? "true" : "false")
      << ",\"done\":" << (s.done ? "true" : "false") << ",\"ok\":" << (s.ok ? "true" : "false")
      << ",\"percent\":" << s.percent << ",\"stage\":\"" << jesc(s.stage) << "\",\"error\":\"" << jesc(s.error)
      << "\",\"file\":\"" << jesc(s.file) << "\",\"opens\":" << (s.opens ? "true" : "false")
      << ",\"accept_xcode_license\":" << (s.accept_xcode_license ? "true" : "false")
      << ",\"ios_platform\":" << (s.ios_platform ? "true" : "false") << ",\"apps\":[";
    for (size_t i = 0; i < s.app_ids.size(); ++i)
        o << (i ? "," : "") << "{\"id\":\"" << jesc(s.app_ids[i]) << "\",\"name\":\"" << jesc(s.app_names[i]) << "\"}";
    o << "]}";
    return o.str();
}

void AppInstaller::set(int percent, const std::string& stage) {
    std::lock_guard<std::mutex> lk(mu_);
    st_.percent = percent;
    st_.stage = stage;
}

void AppInstaller::fail(const std::string& error) {
    std::lock_guard<std::mutex> lk(mu_);
    st_.running = false;
    st_.done = true;
    st_.ok = false;
    st_.error = error;
}

void AppInstaller::run(uint64_t job, std::string path, bool open_after, bool builtin, bool xcode_license, bool ios_platform) {
    struct Release { std::atomic<bool>& b; ~Release() { b.store(false); } } release{busy_};
    std::error_code ec;
    fs::path source;
    if (!builtin) {
        source = path.empty() ? fs::path() : resolve_local(path);
        if (source.empty() || !fs::exists(source, ec)) { fail("That file couldn't be found. It may have been moved."); return; }
    }

    // 1. Runtime awake and reachable.
    set(5, "Starting the macOS runtime");
    std::string err;
    const bool was_running = runtime_.status().state == RtState::Running;
    if (!runtime_.ensure_running(err)) { fail("The macOS runtime couldn't start: " + err); return; }
    if (!was_running || !streamer_.watching()) streamer_.kick();
    bool up = false;
    for (int i = 0; i < 120 && !up && !cancel_.load(); ++i) {
        up = streamer_.guest_exec("true", nullptr, 15000) == 0;
        if (!up) Sleep(2000);
    }
    if (cancel_.load()) { fail(kCancelled); return; }
    if (!up) { fail("The macOS runtime didn't respond. Try again in a minute."); return; }

    // Hermit 0.3.0: ~/Library/Caches/Hermit (made here on an older guest), else Hermit's folder.
    const std::string cache = streamer_.guest_cache();
    const std::string inbox = cache + "/inbox";
    streamer_.guest_exec("mkdir -p ~/" + inbox + " ~/" + cache + "/icons", nullptr, 20000);
    // 0.3.3 (review H-27.1): wsm-install.sh runs as root, sent on stdin (never from the user's
    // folders); its arguments go first ("set --"). Paths are absolute: root's HOME is its own.
    const std::string home = "/Users/wsm/" + cache;
    std::string install_cmd, remove_after, xip_in_guest;
    if (builtin) {
        // Ships with macOS: nothing to copy, the script only reports it (path vetted in start_builtin).
        set(45, "Adding " + guest_app_name(path));
        // On stdin, so Unicode app names arrive unchanged (ssh is started through the ANSI API).
        install_cmd = "set -- --builtin " + guest_shell_quote(path) + " " + guest_shell_quote(home + "/icons") + "\n";
    } else {
    // 2. Copy in. A folder (.app on Windows) is packed first; it can't be copied as one file.
    const std::string display_name = utf8_filename(path);
    set(20, "Copying " + display_name);
    std::string local, remote_name;
    std::string tmp_pack;     // removed after the copy
    const std::wstring staging_dir = widen(root_, CP_ACP) + L"\\cache\\tmp\\wsm-import";
    fs::create_directories(staging_dir, ec);
    if (fs::is_directory(source, ec)) {
        // tar runs with the wide command line, so the source folder may have any name.
        const std::wstring pack = staging_dir + L"\\wsm-pack-" + std::to_wstring(GetTickCount64()) + L".tar";
        std::wstring cmd = L"\"" + system_tool(L"tar.exe") + L"\" -cf \"" + pack + L"\" -C \"" +
                           source.parent_path().wstring() + L"\" \"" + source.filename().wstring() + L"\"";
        if (run_hidden_w(cmd, 10 * 60 * 1000) != 0) { fail("The app folder couldn't be packed for copying."); return; }
        tmp_pack = narrow_utf8(pack);
        local = fs::path(pack).string();
        remote_name = std::to_string(job) + "-" + safe_remote_name(display_name) + ".tar";
    } else if (ascii_only(source.wstring())) {
        local = source.string();
        remote_name = std::to_string(job) + "-" + safe_remote_name(display_name);
    } else {
        // scp gets an ANSI command line: hand it an ASCII name for the same file. A hard link
        // costs nothing on the same volume; elsewhere the file is copied once.
        const std::wstring ext = source.extension().wstring();
        const std::wstring staged = staging_dir + L"\\import-" + std::to_wstring(GetTickCount64()) +
                                    (ascii_only(ext) ? ext : std::wstring());
        if (!CreateHardLinkW(staged.c_str(), source.c_str(), nullptr) &&
            !CopyFileExW(source.c_str(), staged.c_str(), nullptr, nullptr, nullptr, 0)) {
            fail("The file couldn't be prepared for copying. Check that there is free space on the Hermit drive."); return;
        }
        tmp_pack = narrow_utf8(staged);
        local = fs::path(staged).string();
        remote_name = std::to_string(job) + "-" + safe_remote_name(display_name);
    }
    // Review M-27.5: macOS installs only root's copy of the file, and only with this SHA-256.
    std::string sha;
    LARGE_INTEGER size{};
    {
        HANDLE h = CreateFileA(local.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        const bool hashed = h != INVALID_HANDLE_VALUE && GetFileSizeEx(h, &size) && sha256_handle(h, sha);
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        if (!hashed) {
            if (!tmp_pack.empty()) fs::remove(fs::path(widen(tmp_pack, CP_UTF8)), ec);
            fail("The file couldn't be read."); return;
        }
    }
    bool copied = streamer_.copy_to_guest(local, inbox + "/" + remote_name);
    if (!tmp_pack.empty()) fs::remove(fs::path(widen(tmp_pack, CP_UTF8)), ec);
    if (!copied) { fail("The file couldn't be copied into the macOS runtime."); return; }
    if (cancel_.load()) {
        streamer_.guest_exec("rm -f ~/" + inbox + "/" + remote_name, nullptr, 20000);
        fail(kCancelled); return;
    }

    // 3. Install inside macOS.
    set(45, "Installing");
    // P4 X1: the Xcode licence consent travels as environment (wsm-install.sh's xcode_first_launch).
    install_cmd = "export HERMIT_INSTALL_SHA256=" + sha + "\nexport HERMIT_INSTALL_SIZE=" + std::to_string(size.QuadPart) + "\n" +
                  std::string(xcode_license ? "export WSM_XCODE_LICENSE=accept\n" : "") +
                  (xcode_license && ios_platform ? "export WSM_XCODE_IOS=1\n" : "") +
                  "set -- " + guest_shell_quote(home + "/inbox/" + remote_name) + " " + guest_shell_quote(home + "/icons") + "\n";
    remove_after = "rm -f ~/" + inbox + "/" + guest_shell_quote(remote_name);   // as the user, its own file
    // M-28.1, M-28.5: a .xip (Apple's Xcode archive) never goes through wsm-install.sh: root
    // unpacks, checks and installs it with hermit-xcode-root.sh (below).
    if (lower(remote_name).size() > 4 && lower(remote_name).compare(remote_name.size() - 4, 4, ".xip") == 0)
        xip_in_guest = guest_shell_quote(home + "/inbox/" + remote_name);
    }
    struct Found { std::string id, name, ver, app, png; };
    std::vector<Found> found;
    std::string last_error, xcode_src;
    int percent = 60;
    const auto on_line = [&](const std::string& line) {
        if (line.rfind("STAGE ", 0) == 0) set(percent, line.substr(6));
        else if (line.rfind("ERROR ", 0) == 0) last_error = line.substr(6);
        else if (line.rfind("XCODE ", 0) == 0) xcode_src = line.substr(6);
        else if (line.rfind("APP ", 0) == 0) {
            auto f = split(line.substr(4), '\t');
            if (f.size() >= 5 && !f[0].empty()) found.push_back({f[0], f[1], f[2], f[3], f[4]});
        }
    };
    // Xcode: unpacking a .xip, ditto and its first-launch setup
    const auto run_guest = [&](const std::string& cmd) { return streamer_.guest_exec(cmd, nullptr, kAppInstallTimeoutMs, on_line); };
    // 0.3.2: as root, over Hermit's privileged login; the script runs its user steps as the macOS user.
    const auto run_install = [&](const std::string& prelude) {
        return streamer_.root_script("wsm-install.sh", prelude, nullptr, kAppInstallTimeoutMs, on_line);
    };
    int rc = 0;
    if (xip_in_guest.empty()) rc = run_install(install_cmd);
    else {
        // As root, under env -i, from a script sent inline: unpack into a root-only stage, check
        // Apple's signature of the whole bundle there, run xcodebuild only from there, then move
        // Xcode into /Applications. It prints "XCODE /Applications/<name>.app".
        std::string script;
        {
            std::ifstream in(root_ + "\\src\\wsm-guest\\agent\\hermit-xcode-root.sh", std::ios::binary);
            script.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        }
        if (script.empty()) { last_error = "hermit-xcode-root.sh is missing from this Hermit install"; rc = 1; }
        else {
            rc = run_guest(xcode_root_command(script, {}) + " " + xip_in_guest + " " + std::to_string(job) +
                           " \"$(/usr/bin/id -un)\" " + (xcode_license ? "accept" : "no"));
        }
        if (rc == 0 && xcode_src.empty()) { last_error = "Xcode was not reported as installed"; rc = 1; }
        if (rc == 0 && !cancel_.load() && xcode_license && ios_platform) {
            // As the user, like before; its PID lets cancel() stop only this download.
            percent = 80;
            set(percent, "Downloading the iOS platform for Xcode (several GB)");
            const std::string pid = "~/" + streamer_.guest_cache() + "/xcode-" + std::to_string(job) + ".pid";
            if (run_guest("xcodebuild -downloadPlatform iOS -architectureVariant universal >/dev/null 2>&1 & echo $! > " + pid +
                          "; wait $!; rc=$?; rm -f " + pid + "; exit $rc") != 0 && !cancel_.load())
                set(percent, "The iOS platform download failed; run: xcodebuild -downloadPlatform iOS -architectureVariant universal");
        }
        if (rc == 0 && !cancel_.load())   // its icon and APP line, as for an app that ships with macOS
            rc = run_install("set -- --builtin " + guest_shell_quote(xcode_src) + " " + guest_shell_quote(home + "/icons") + "\n");
    }
    if (!remove_after.empty()) streamer_.guest_exec(remove_after, nullptr, 20000);
    if (cancel_.load()) { fail(kCancelled); return; }   // a finished Xcode joins the library by the app sync
    if (rc != 0 || found.empty()) {
        const std::string why = install_failure_reason(rc, last_error);
        fail(std::string(builtin ? "Couldn't add " : "Couldn't install ") +
             (builtin ? guest_app_name(path) : utf8_stem(path)) + ": " + why + ".");
        return;
    }

    // 4. Icons, registry, shortcuts.
    set(85, "Adding to Start menu and Desktop");
    std::vector<std::string> ids, names;
    for (auto& a : found) {
        const std::string png = app_icon_file(root_, a.id, ".png"), ico = app_icon_file(root_, a.id, ".ico");
        fs::create_directories(root_ + "\\runtime\\apps\\icons", ec);
        // No icon for a bundle id that is not safe as a file name (empty paths).
        if (!png.empty() && streamer_.copy_from_guest(a.png, png)) png_to_ico(png, ico);

        AppBundleInfo info;
        info.id = a.id;
        info.name = a.name;
        info.version = a.ver;
        info.bundle_path = a.app;                         // path inside the runtime
        info.executable_path = a.app;
        info.icon_path = fs::exists(png, ec) ? png : std::string();
        info.arch = BinaryArch::Universal;
        {
            std::lock_guard<std::mutex> lk(registry_mu_);
            registry_.upsert(info);
            registry_.save();
        }
        std::string lnk;
        create_app_start_menu_shortcut(a.name, a.id, fs::exists(ico, ec) ? ico : std::string(), lnk);
        ids.push_back(a.id);
        names.push_back(a.name);
    }
    {
        std::lock_guard<std::mutex> lk(mu_);
        st_.app_ids = ids;
        st_.app_names = names;
    }

    // 5. Open it.
    if (open_after) {
        set(95, "Opening " + names.front());
        std::string lerr;
        streamer_.launch_app(ids.front(), lerr);
    }
    std::lock_guard<std::mutex> lk(mu_);
    st_.percent = 100;
    st_.stage = names.size() == 1 ? (names.front() + (builtin ? " is ready" : " is installed")) : (std::to_string(names.size()) + " apps installed");
    st_.running = false;
    st_.done = true;
    st_.ok = true;
}

} // namespace wsm::runtime
