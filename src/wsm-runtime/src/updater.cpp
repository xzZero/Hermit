#include "wsm/updater.hpp"
#include "wsm/product.hpp"
#include "wsm/release_key.hpp"
#include "wsm/version.hpp"

#include "wsm/ssh_private_key.hpp"

#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <wincrypt.h>

extern "C" {
#include "tweetnacl.h"
}

#pragma comment(lib, "crypt32.lib")

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>

namespace fs = std::filesystem;

namespace wsm::runtime {
namespace {

int64_t unix_now() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n > 0 ? n : 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

bool is_digits(std::string_view s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; });
}

// HTTPS GET with redirects (release assets redirect to GitHub's object storage). Writes the
// body to `file` when `body` is null. Only https is followed. Sends only a User-Agent.
bool https_get(const std::string& url_utf8, std::string* body, const fs::path& file, uint64_t max_bytes, std::string& error) {
    const std::wstring url = widen(url_utf8);
    URL_COMPONENTS uc{}; uc.dwStructSize = sizeof(uc);
    wchar_t host[256] = {}, path[4096] = {};
    uc.lpszHostName = host; uc.dwHostNameLength = 255;
    uc.lpszUrlPath = path; uc.dwUrlPathLength = 4095;
    wchar_t extra[2048] = {};
    uc.lpszExtraInfo = extra; uc.dwExtraInfoLength = 2047;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &uc) || uc.nScheme != INTERNET_SCHEME_HTTPS) { error = "Bad update address."; return false; }
    const std::wstring agent = L"Hermit/" + widen(kWsmVersion);
    HINTERNET session = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) { error = "Windows' HTTP client isn't available."; return false; }
    WinHttpSetTimeouts(session, 10000, 15000, 30000, 60000);
    HINTERNET connect = WinHttpConnect(session, host, uc.nPort, 0);
    std::wstring object = std::wstring(path) + extra;
    HINTERNET request = connect ? WinHttpOpenRequest(connect, L"GET", object.c_str(), nullptr, WINHTTP_NO_REFERER,
                                                     WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : nullptr;
    bool ok = false;
    if (request) {
        DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
        WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy));
        const wchar_t* headers = L"Accept: application/vnd.github+json, application/octet-stream\r\n";
        if (WinHttpSendRequest(request, headers, static_cast<DWORD>(-1L), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(request, nullptr)) {
            DWORD status = 0, len = sizeof(status);
            WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                                &status, &len, WINHTTP_NO_HEADER_INDEX);
            if (status == 200) {
                std::ofstream out;
                if (!body) out.open(file, std::ios::binary | std::ios::trunc);
                uint64_t total = 0;
                ok = body || static_cast<bool>(out);
                for (DWORD avail = 0; ok && WinHttpQueryDataAvailable(request, &avail) && avail;) {
                    std::vector<char> buf(avail);
                    DWORD got = 0;
                    if (!WinHttpReadData(request, buf.data(), avail, &got)) { ok = false; break; }
                    total += got;
                    if (total > max_bytes) { ok = false; error = "The download is larger than expected."; break; }
                    if (body) body->append(buf.data(), got);
                    else out.write(buf.data(), got);
                }
                if (!body) { out.close(); ok = ok && static_cast<bool>(out); }
                if (!ok && error.empty()) error = "The download was interrupted.";
            } else {
                error = "GitHub answered with HTTP " + std::to_string(status) + ".";
            }
        } else {
            error = "Hermit couldn't reach GitHub. Check the internet connection.";
        }
    } else {
        error = "Hermit couldn't reach GitHub.";
    }
    if (request) WinHttpCloseHandle(request);
    if (connect) WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);
    return ok;
}

// The installer, started directly (no shell, so nothing in its path is expanded): it outlives
// hermitd (the installer closes it), so no handle inheritance and outside hermitd's job.
// `cmdline` starts with the quoted full path of the program. Returns its process handle.
void* launch_detached(const std::wstring& cmdline) {
    STARTUPINFOW si{}; si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring cl = cmdline;
    BOOL ok = CreateProcessW(nullptr, cl.data(), nullptr, nullptr, FALSE,
                             CREATE_BREAKAWAY_FROM_JOB | CREATE_NEW_PROCESS_GROUP, nullptr, nullptr, &si, &pi);
    if (!ok) ok = CreateProcessW(nullptr, cl.data(), nullptr, nullptr, FALSE, CREATE_NEW_PROCESS_GROUP, nullptr, nullptr, &si, &pi);
    if (!ok) return nullptr;
    CloseHandle(pi.hThread);
    return pi.hProcess;
}

fs::path temp_dir() {
    wchar_t tmp[MAX_PATH + 1] = {};
    const DWORD n = GetTempPathW(MAX_PATH + 1, tmp);
    return n && n <= MAX_PATH ? fs::path(std::wstring(tmp, n)) : fs::path();
}

struct SemVer {
    unsigned long long core[3] = {0, 0, 0};
    std::vector<std::string> pre;
};

SemVer parse_semver(std::string_view v) {
    SemVer s;
    if (!v.empty() && v[0] == 'v') v.remove_prefix(1);
    v = v.substr(0, v.find('+'));
    const size_t dash = v.find('-');
    std::string_view core = v.substr(0, dash);
    for (int i = 0; i < 3 && !core.empty(); ++i) {
        const size_t dot = core.find('.');
        const std::string_view part = core.substr(0, dot);
        for (char c : part.substr(0, 18)) if (c >= '0' && c <= '9') s.core[i] = s.core[i] * 10 + static_cast<unsigned>(c - '0');
        core = dot == std::string_view::npos ? std::string_view() : core.substr(dot + 1);
    }
    if (dash != std::string_view::npos) {
        std::string_view pre = v.substr(dash + 1);
        for (;;) {
            const size_t dot = pre.find('.');
            s.pre.emplace_back(pre.substr(0, dot));
            if (dot == std::string_view::npos) break;
            pre.remove_prefix(dot + 1);
        }
    }
    return s;
}

int compare_identifier(const std::string& a, const std::string& b) {
    const bool na = is_digits(a), nb = is_digits(b);
    if (na && nb) {
        const std::string x = a.substr(std::min(a.find_first_not_of('0'), a.size() - 1));
        const std::string y = b.substr(std::min(b.find_first_not_of('0'), b.size() - 1));
        if (x.size() != y.size()) return x.size() < y.size() ? -1 : 1;
        return x == y ? 0 : (x < y ? -1 : 1);
    }
    if (na != nb) return na ? -1 : 1;   // numeric identifiers sort first
    return a == b ? 0 : (a < b ? -1 : 1);
}

} // namespace

int compare_versions(const std::string& a, const std::string& b) {
    const SemVer x = parse_semver(a), y = parse_semver(b);
    for (int i = 0; i < 3; ++i)
        if (x.core[i] != y.core[i]) return x.core[i] < y.core[i] ? -1 : 1;
    if (x.pre.empty() || y.pre.empty()) return x.pre.empty() == y.pre.empty() ? 0 : (x.pre.empty() ? 1 : -1);
    for (size_t i = 0; i < std::min(x.pre.size(), y.pre.size()); ++i)
        if (const int c = compare_identifier(x.pre[i], y.pre[i])) return c;
    return x.pre.size() == y.pre.size() ? 0 : (x.pre.size() < y.pre.size() ? -1 : 1);
}

bool valid_release_tag(std::string_view tag) {
    if (tag.size() > 64 || tag.empty() || tag[0] != 'v') return false;
    size_t i = 1;
    for (int group = 0; group < 3; ++group) {
        if (group > 0) {
            if (i >= tag.size() || tag[i] != '.') return false;
            ++i;
        }
        const size_t start = i;
        while (i < tag.size() && std::isdigit(static_cast<unsigned char>(tag[i]))) ++i;
        if (i == start || i - start > 6) return false;
    }
    if (i == tag.size()) return true;
    if (tag[i] != '-') return false;
    // Pre-release: dot-separated, non-empty [0-9A-Za-z-] identifiers.
    for (size_t len = 0; ++i <= tag.size();) {
        const char c = i < tag.size() ? tag[i] : '.';
        if (c == '.') { if (len == 0) return false; len = 0; continue; }
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-') return false;
        ++len;
    }
    return true;
}

std::optional<ReleaseInfo> pick_update(std::string_view releases_json, const std::string& current,
                                       bool include_prereleases, const std::string& skipped, std::string& error) {
    using nlohmann::json;
    const json j = json::parse(releases_json, nullptr, false);
    if (j.is_discarded() || !j.is_array()) { error = "GitHub's release list couldn't be read."; return std::nullopt; }
    const auto text = [](const json& o, const char* key) {
        const auto v = o.find(key);
        return v != o.end() && v->is_string() ? v->get<std::string>() : std::string();
    };
    const auto flag = [](const json& o, const char* key) {
        const auto v = o.find(key);
        return v != o.end() && v->is_boolean() && v->get<bool>();
    };
    std::optional<ReleaseInfo> best;
    for (const auto& r : j) {
        if (!r.is_object() || flag(r, "draft")) continue;
        ReleaseInfo info;
        info.tag = text(r, "tag_name");
        if (!valid_release_tag(info.tag)) continue;
        info.version = info.tag.substr(1);
        if (!include_prereleases && (flag(r, "prerelease") || info.version.find('-') != std::string::npos)) continue;
        if (compare_versions(info.version, current) <= 0) continue;
        if (best && compare_versions(info.version, best->version) <= 0) continue;
        // Both files, from exactly this release of Hermit's own repository.
        const std::string base = std::string(wsm::product::kReleaseDownloadPrefix) + info.tag + "/";
        const std::string setup = "Hermit-Setup-" + info.version + ".exe", sums = "SHA256SUMS-" + info.version + ".txt";
        const std::string sig = sums + ".sig";
        const auto assets = r.find("assets");
        if (assets == r.end() || !assets->is_array()) continue;
        for (const auto& a : *assets) {
            if (!a.is_object()) continue;
            const std::string name = text(a, "name"), url = text(a, "browser_download_url");
            if (name == setup && url == base + setup) info.installer_url = url;
            if (name == sums && url == base + sums) info.sums_url = url;
            if (name == sig && url == base + sig) info.sig_url = url;
        }
        // Unsigned releases are never offered: they could not be installed.
        if (!info.installer_url.empty() && !info.sums_url.empty() && !info.sig_url.empty()) best = info;
    }
    if (best && !skipped.empty() && compare_versions(best->version, skipped) <= 0) return std::nullopt;
    return best;
}

std::string sha256_from_sums(std::string_view sums, const std::string& file_name) {
    while (!sums.empty()) {
        const size_t nl = sums.find('\n');
        std::string_view line = sums.substr(0, nl);
        sums = nl == std::string_view::npos ? std::string_view() : sums.substr(nl + 1);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (line.size() < 67 || line[64] != ' ' || (line[65] != ' ' && line[65] != '*') || line.substr(66) != file_name) continue;
        std::string hex(line.substr(0, 64));
        if (hex.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) continue;
        for (char& c : hex) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return hex;
    }
    return {};
}

bool verify_sums_signature(std::string_view sums, std::string_view sig_text, std::string_view key_hex) {
    unsigned char key[32] = {};
    if (key_hex.size() != 64 || key_hex.find_first_not_of("0123456789abcdef") != std::string_view::npos) return false;
    for (size_t i = 0; i < 32; ++i) key[i] = static_cast<unsigned char>(std::stoi(std::string(key_hex.substr(i * 2, 2)), nullptr, 16));
    while (!sig_text.empty() && std::isspace(static_cast<unsigned char>(sig_text.back()))) sig_text.remove_suffix(1);
    if (sig_text.empty() || sig_text.size() > 100) return false;
    // Exactly one base64 line holding the 64-byte signature.
    unsigned char sig[64] = {};
    DWORD size = sizeof(sig), skipped = 0, flags = 0;
    if (sig_text.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=") != std::string_view::npos ||
        !CryptStringToBinaryA(sig_text.data(), static_cast<DWORD>(sig_text.size()), CRYPT_STRING_BASE64, sig, &size, &skipped, &flags) ||
        size != sizeof(sig))
        return false;
    std::vector<unsigned char> signed_message(sizeof(sig) + sums.size()), message(signed_message.size());
    std::copy(sig, sig + sizeof(sig), signed_message.begin());
    std::copy(sums.begin(), sums.end(), signed_message.begin() + sizeof(sig));
    unsigned long long length = 0;
    return crypto_sign_open(message.data(), &length, signed_message.data(), signed_message.size(), key) == 0;
}

bool check_due(int64_t now, int64_t last_checked) {
    return last_checked > now || now - last_checked >= 24 * 3600;
}

UpdaterIo default_updater_io() {
    return {https_get, launch_detached, wsm::kReleaseKeyHex};
}

std::string Updater::config(const char* name) const {
    return root_ + "\\runtime\\config\\" + name;
}

Updater::Updater(std::string wsm_root, UpdaterIo io) : root_(std::move(wsm_root)), io_(std::move(io)) {
    std::error_code ec;
    st_.current = kWsmVersion;
    st_.auto_check = !fs::exists(config("update-check-off"), ec);
    // Since 1.0.0 pre-releases are opt-in: only "update-prereleases-on" turns them on. A leftover
    // "update-prereleases-off" from 0.3.x means off, which is the default now, so it is ignored.
    st_.prereleases = fs::exists(config("update-prereleases-on"), ec);
    std::string skipped;
    std::ifstream(config("update-skip")) >> skipped;
    if (valid_release_tag("v" + skipped)) st_.skipped = skipped;
    std::ifstream(config("update-checked")) >> st_.checked_at;
    std::ifstream cached(config("update-releases.json"), std::ios::binary);
    releases_.assign(std::istreambuf_iterator<char>(cached), {});
    evaluate_locked();
    // An installer that ended hermitd leaves its download behind (hermitd can't wait for it).
    try {
        for (const auto& d : fs::directory_iterator(temp_dir(), ec))
            if (d.path().filename().wstring().rfind(L"Hermit-Update-", 0) == 0 && d.is_directory(ec)) fs::remove_all(d.path(), ec);
    } catch (const fs::filesystem_error&) {
    }
}

Updater::~Updater() {
    wait();
}

void Updater::wait() {
    if (worker_.joinable()) worker_.join();
    if (cleanup_.joinable()) cleanup_.join();
}

void Updater::evaluate_locked() {
    std::string error;
    const auto offer = releases_.empty() ? std::nullopt : pick_update(releases_, st_.current, st_.prereleases, st_.skipped, error);
    offer_ = offer.value_or(ReleaseInfo{});
    st_.available = offer.has_value();
    st_.latest = offer_.version;
    st_.tag = offer_.tag;
}

void Updater::log(const std::string& line) {
    std::error_code ec;
    fs::create_directories(root_ + "\\logs", ec);
    std::ofstream(root_ + "\\logs\\updater.log", std::ios::app) << unix_now() << " " << line << "\n";
}

UpdateState Updater::state() const {
    std::lock_guard<std::mutex> l(mu_);
    return st_;
}

std::string Updater::state_json() const {
    const UpdateState s = state();
    return nlohmann::json{{"current", s.current}, {"latest", s.latest}, {"tag", s.tag}, {"available", s.available},
                          {"checking", s.checking}, {"installing", s.installing}, {"auto_check", s.auto_check},
                          {"prereleases", s.prereleases}, {"skipped", s.skipped}, {"error", s.error},
                          {"checked_at", s.checked_at}}.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

void Updater::set_notifier(std::function<void(const std::string&)> notify) {
    std::lock_guard<std::mutex> l(mu_);
    notify_ = std::move(notify);
}

bool Updater::set_auto_check(bool on) {
    std::error_code ec;
    const std::string marker = config("update-check-off");
    fs::create_directories(root_ + "\\runtime\\config", ec);
    const bool ok = on ? (fs::remove(marker, ec), !fs::exists(marker, ec)) : static_cast<bool>(std::ofstream(marker) << "off\n");
    if (ok) { std::lock_guard<std::mutex> l(mu_); st_.auto_check = on; }
    return ok;
}

bool Updater::set_prereleases(bool on) {
    std::error_code ec;
    const std::string marker = config("update-prereleases-on");
    fs::create_directories(root_ + "\\runtime\\config", ec);
    const bool ok = on ? static_cast<bool>(std::ofstream(marker) << "on\n") : (fs::remove(marker, ec), !fs::exists(marker, ec));
    if (ok) { std::lock_guard<std::mutex> l(mu_); st_.prereleases = on; evaluate_locked(); }
    return ok;
}

bool Updater::skip(const std::string& version) {
    if (!valid_release_tag("v" + version)) return false;
    std::error_code ec;
    fs::create_directories(root_ + "\\runtime\\config", ec);
    if (!(std::ofstream(config("update-skip")) << version << "\n")) return false;
    std::lock_guard<std::mutex> l(mu_);
    st_.skipped = version;
    evaluate_locked();
    return true;
}

void Updater::tick() {
    const UpdateState s = state();
    if (s.auto_check && !s.checking && !s.installing && check_due(unix_now(), s.checked_at)) check_async(false);
}

void Updater::check_async(bool manual) {
    if (busy_.exchange(true)) return;
    if (worker_.joinable()) worker_.join();
    { std::lock_guard<std::mutex> l(mu_); st_.checking = true; if (manual) st_.error.clear(); }
    worker_ = std::thread([this, manual] { check_now(manual); busy_ = false; });
}

void Updater::check_now(bool manual) {
    std::string body, error;
    bool ok = io_.get(std::string("https://api.github.com") + wsm::product::kUpdateFeed, &body, {}, 8u << 20, error);
    if (ok) {
        std::string parse_error;
        if (!pick_update(body, kWsmVersion, true, "", parse_error) && !parse_error.empty()) { ok = false; error = parse_error; }
    }
    const int64_t now = unix_now();
    std::ofstream(config("update-checked")) << now << "\n";
    if (!ok) log("check failed: " + error);
    std::string announce;
    std::function<void(const std::string&)> notify;
    {
        std::lock_guard<std::mutex> l(mu_);
        st_.checking = false;
        st_.checked_at = now;
        // Automatic checks stay silent without network or on an API error (log only).
        st_.error = ok || !manual ? std::string() : error;
        if (ok) {
            releases_ = body;
            std::ofstream(config("update-releases.json"), std::ios::binary | std::ios::trunc) << body;
            evaluate_locked();
            std::string told;
            std::ifstream(config("update-notified")) >> told;
            if (st_.available && told != st_.latest) {
                announce = st_.latest;
                notify = notify_;
                std::ofstream(config("update-notified")) << announce << "\n";
            }
        }
    }
    if (ok) log(announce.empty() ? "checked: no new version" : "found Hermit " + announce);
    if (!announce.empty() && notify) notify(announce);
}

fs::path make_private_update_dir(std::string& error) {
    unsigned char random[16] = {};
    if (BCryptGenRandom(nullptr, random, sizeof(random), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
        error = "Hermit couldn't create a folder for the update.";
        return {};
    }
    wchar_t name[40] = {};
    for (int i = 0; i < 16; ++i) swprintf(name + i * 2, 3, L"%02x", random[i]);
    wchar_t tmp[MAX_PATH + 1] = {};
    const DWORD n = GetTempPathW(MAX_PATH + 1, tmp);
    const fs::path dir = fs::path(std::wstring(tmp, n)) / (std::wstring(L"Hermit-Update-") + name);
    // A new folder (never an existing one someone prepared), then this account only.
    if (!n || !CreateDirectoryW(dir.c_str(), nullptr) || !restrict_to_current_account(dir, true)) {
        std::error_code ec;
        fs::remove(dir, ec);
        error = "Hermit couldn't create a private folder for the update.";
        return {};
    }
    return dir;
}

bool sha256_handle(void* file, std::string& hex) {
    HANDLE h = static_cast<HANDLE>(file);
    LARGE_INTEGER zero{};
    if (!SetFilePointerEx(h, zero, nullptr, FILE_BEGIN)) return false;
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return false;
    bool ok = BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) == 0;
    std::vector<unsigned char> buf(1 << 20);
    for (DWORD got = 0; ok;) {
        if (!ReadFile(h, buf.data(), static_cast<DWORD>(buf.size()), &got, nullptr)) { ok = false; break; }
        if (got == 0) break;
        ok = BCryptHashData(hash, buf.data(), got, 0) == 0;
    }
    unsigned char digest[32] = {};
    ok = ok && BCryptFinishHash(hash, digest, sizeof(digest), 0) == 0;
    if (hash) BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(alg, 0);
    if (!ok) return false;
    char text[65] = {};
    for (int i = 0; i < 32; ++i) snprintf(text + i * 2, 3, "%02x", digest[i]);
    hex = text;
    return true;
}

bool Updater::install(std::string& error) {
    ReleaseInfo r;
    {
        // Check and claim together: two requests never both install.
        std::lock_guard<std::mutex> l(mu_);
        if (!st_.available) { error = "Hermit is up to date."; return false; }
        if (st_.installing) { error = "The update is already being installed."; return false; }
        st_.installing = true;
        st_.error.clear();
        r = offer_;
    }
    if (cleanup_.joinable()) cleanup_.join();   // an earlier installer has exited (installing was false)
    fs::path dir;
    HANDLE file = INVALID_HANDLE_VALUE;
    const auto fail = [&](const std::string& message) {
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        std::error_code ec;
        if (!dir.empty()) fs::remove_all(dir, ec);
        log("install failed: " + message);
        std::lock_guard<std::mutex> l(mu_);
        st_.installing = false;
        st_.error = error = message;
        return false;
    };
    if (io_.release_key.empty())
        return fail("This Hermit build has no release signing key, so it can't check updates and the installer was not run. "
                    "Download new versions from https://github.com/xzZero/Hermit/releases.");
    std::string e, sums, sig;
    dir = make_private_update_dir(e);
    if (dir.empty()) return fail(e);
    if (!io_.get(r.sums_url, &sums, {}, 64u << 10, e))
        return fail("Hermit couldn't download the checksum file of Hermit " + r.version + ". " + e + " The installer was not run.");
    // The checksum file comes from the same release as the installer, so only its signature by
    // the release key (made outside the build, see release.yml) shows it is Hermit's.
    if (!io_.get(r.sig_url, &sig, {}, 1024, e))
        return fail("Hermit couldn't download the signature of Hermit " + r.version + "'s checksum file. " + e +
                    " The update was refused and the installer was not run.");
    if (!verify_sums_signature(sums, sig, io_.release_key))
        return fail("The signature of Hermit " + r.version + "'s checksum file doesn't verify with Hermit's release key. "
                    "The update was refused and the installer was not run.");
    const std::string name = "Hermit-Setup-" + r.version + ".exe";
    const std::string expected = sha256_from_sums(sums, name);
    if (expected.empty())
        return fail("The checksum file of Hermit " + r.version + " lists no checksum for its installer, so the installer was not run.");
    const fs::path setup = dir / widen(name);
    if (!io_.get(r.installer_url, nullptr, setup, 1ull << 31, e)) return fail("Hermit couldn't download Hermit " + r.version + ". " + e);
    // From here on the file is used only through this handle, which nobody may write or replace
    // while it is open: hashed and launched as the same file.
    file = CreateFileW(setup.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return fail("The downloaded installer couldn't be opened.");
    std::string hex;
    if (!sha256_handle(file, hex) || hex != expected)
        return fail("The downloaded installer doesn't match the checksum published with Hermit " + r.version +
                    ". It was deleted and not run.");
    log("verified " + name + " sha256 " + hex);
    std::wstring exe(MAX_PATH, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size()));
        if (n < exe.size()) { exe.resize(n); break; }
        exe.resize(exe.size() * 2);
    }
    const fs::path bin = fs::path(exe).parent_path();
    // Interactive (the user sees the installer and Windows' own prompts), into this installation.
    // /HERMITUPDATE=1 ticks the installer's "Launch Hermit" box (packaging/wsm-setup.iss).
    const std::wstring cmd = L"\"" + setup.wstring() + L"\" /DIR=\"" + bin.parent_path().wstring() + L"\" /HERMITUPDATE=1";
    void* process = io_.launch ? io_.launch(cmd) : nullptr;
    if (!process) return fail("The installer couldn't be started.");
    // hermitd usually ends during the install (the installer closes it). When it does not
    // (the user cancelled), clean up here once the installer has exited.
    cleanup_ = std::thread([this, process, file, dir] {
        WaitForSingleObject(static_cast<HANDLE>(process), INFINITE);
        CloseHandle(static_cast<HANDLE>(process));
        CloseHandle(file);
        std::error_code ec;
        fs::remove_all(dir, ec);
        std::lock_guard<std::mutex> l(mu_);
        st_.installing = false;
    });
    return true;
}

} // namespace wsm::runtime
