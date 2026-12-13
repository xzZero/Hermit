// Updater (L-115): versions, the release list, skipped versions, the daily check, the signed
// checksum file, checksum refusal and silence without network. GitHub is never contacted: the
// HTTP layer is faked, and signatures come from a throwaway key made here.
#include "wsm/updater.hpp"

#include <windows.h>
#include <aclapi.h>
#include <wincrypt.h>

extern "C" {
#include "tweetnacl.h"
}

#pragma comment(lib, "crypt32.lib")

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

#define CHECK(cond) do { \
    if (!(cond)) { \
        std::cerr << "CHECK FAILED at line " << __LINE__ << ": " #cond "\n"; \
        return 1; \
    } \
} while (0)

namespace fs = std::filesystem;

namespace {
const std::string kDl = "https://github.com/xzZero/Hermit/releases/download/";

// One entry of GET /repos/xzZero/Hermit/releases.
std::string release(const std::string& tag, bool prerelease = true, bool draft = false, bool assets = true, bool sig = true) {
    const std::string v = tag.size() > 1 && tag[0] == 'v' ? tag.substr(1) : tag;
    std::string a;
    if (assets)
        a = R"({"name":"Hermit-)" + v + R"(-win64.zip","browser_download_url":")" + kDl + tag + "/Hermit-" + v + R"(-win64.zip"},)"
            R"({"name":"Hermit-Setup-)" + v + R"(.exe","browser_download_url":")" + kDl + tag + "/Hermit-Setup-" + v + R"(.exe"},)"
            R"({"name":"SHA256SUMS-)" + v + R"(.txt","browser_download_url":")" + kDl + tag + "/SHA256SUMS-" + v + R"(.txt"})" +
            (sig ? R"(,{"name":"SHA256SUMS-)" + v + R"(.txt.sig","browser_download_url":")" + kDl + tag + "/SHA256SUMS-" + v + R"(.txt.sig"})"
                 : std::string());
    return R"({"tag_name":")" + tag + R"(","draft":)" + (draft ? "true" : "false") + R"(,"prerelease":)" +
           (prerelease ? "true" : "false") + R"(,"html_url":"https://github.com/xzZero/Hermit/releases/tag/)" + tag +
           R"(","assets":[)" + a + "]}";
}
std::string list(const std::vector<std::string>& releases) {
    std::string s = "[";
    for (size_t i = 0; i < releases.size(); ++i) s += (i ? "," : "") + releases[i];
    return s + "]";
}

// The fake network: answers by URL, writes files like the real one, counts calls.
struct FakeNet {
    std::string releases;
    std::string sums;
    std::string sig;              // SHA256SUMS-<v>.txt.sig
    bool has_sig = true;
    std::string key;              // the release key the Updater trusts (hex)
    std::string installer = "MZ the installer";
    bool online = true;
    int calls = 0;
    std::vector<std::wstring> launched;
    wsm::runtime::UpdaterIo io() {
        wsm::runtime::UpdaterIo io;
        io.get = [this](const std::string& url, std::string* body, const fs::path& file, uint64_t, std::string& error) {
            ++calls;
            if (!online) { error = "Hermit couldn't reach GitHub. Check the internet connection."; return false; }
            std::string data;
            if (url.find("api.github.com") != std::string::npos) data = releases;
            else if (url.size() > 4 && url.compare(url.size() - 4, 4, ".sig") == 0) {
                if (!has_sig) { error = "GitHub answered with HTTP 404."; return false; }
                data = sig;
            } else if (url.find("SHA256SUMS-") != std::string::npos) data = sums;
            else if (url.find("Hermit-Setup-") != std::string::npos) data = installer;
            else { error = "GitHub answered with HTTP 404."; return false; }
            if (body) *body = data;
            else std::ofstream(file, std::ios::binary) << data;
            return true;
        };
        io.launch = [this](const std::wstring& cmd) -> void* {
            launched.push_back(cmd);
            return CreateEventW(nullptr, TRUE, TRUE, nullptr);   // an "installer" that already exited
        };
        io.release_key = key;
        return io;
    }
};

std::string sha256_of(const std::string& data) {
    const fs::path f = fs::temp_directory_path() / ("hermit-updater-hash-" + std::to_string(GetCurrentProcessId()));
    { std::ofstream(f, std::ios::binary) << data; }
    HANDLE h = CreateFileW(f.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    std::string hex;
    wsm::runtime::sha256_handle(h, hex);
    CloseHandle(h);
    std::error_code ec;
    fs::remove(f, ec);
    return hex;
}

// A throwaway Ed25519 key (never a real release key) and the .sig text the release job writes:
// base64 of the 64-byte signature of the file's exact bytes.
struct TestKey {
    unsigned char pk[32] = {}, sk[64] = {};
    TestKey() { crypto_sign_keypair(pk, sk); }
    std::string hex() const {
        std::string h;
        char b[3];
        for (unsigned char c : pk) { snprintf(b, sizeof(b), "%02x", c); h += b; }
        return h;
    }
    std::string sig(const std::string& message) const {
        std::vector<unsigned char> sm(message.size() + 64);
        unsigned long long n = 0;
        crypto_sign(sm.data(), &n, reinterpret_cast<const unsigned char*>(message.data()), message.size(), sk);
        return base64(sm.data(), 64);
    }
    static std::string base64(const unsigned char* data, DWORD size) {
        DWORD chars = 0;
        CryptBinaryToStringA(data, size, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr, &chars);
        std::string out(chars, '\0');
        CryptBinaryToStringA(data, size, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, out.data(), &chars);
        out.resize(chars);
        return out + "\n";
    }
};

std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}
} // namespace

int main() {
    using namespace wsm::runtime;

    // ---- versions: semver precedence, pre-releases before their release ----
    CHECK(compare_versions("0.3.1-rc1", "0.3.1") < 0);
    CHECK(compare_versions("0.3.1", "0.3.1-rc1") > 0);
    CHECK(compare_versions("v0.3.1", "0.3.1") == 0);
    CHECK(compare_versions("0.3.10", "0.3.9") > 0);
    CHECK(compare_versions("0.4.0-alpha", "0.3.9") > 0);
    CHECK(compare_versions("1.0.0-alpha", "1.0.0-alpha.1") < 0);
    CHECK(compare_versions("1.0.0-alpha.1", "1.0.0-alpha.beta") < 0);   // numeric before alphanumeric
    CHECK(compare_versions("1.0.0-beta.2", "1.0.0-beta.11") < 0);       // numeric identifiers by value
    CHECK(compare_versions("1.0.0-rc.1", "1.0.0-beta.11") > 0);
    CHECK(compare_versions("1.0.0", "0.3.3") > 0 && compare_versions("v1.0.0", "0.3.10") > 0);   // 1.0.0
    CHECK(compare_versions("1.0.0-rc1", "0.3.3") > 0 && compare_versions("1.0.0-rc1", "1.0.0") < 0);
    CHECK(compare_versions("1.0.1-ci.7", "1.0.0") > 0 && compare_versions("1.10.0", "1.9.0") > 0);

    // ---- tags: v<semver> only; anything else is never offered ----
    CHECK(valid_release_tag("v0.3.1") && valid_release_tag("v0.3.1-rc1") && valid_release_tag("v10.20.300-beta.2"));
    CHECK(!valid_release_tag("0.3.1") && !valid_release_tag("inputs-wsm-0.2.6") && !valid_release_tag("v1.2"));
    CHECK(!valid_release_tag("v1.2.3 & calc") && !valid_release_tag("v1.2.3-") && !valid_release_tag("v1.2.3-a..b"));
    CHECK(!valid_release_tag("v1.2.3+build") && !valid_release_tag("v1.2.3-..\\x") && !valid_release_tag(""));
    CHECK(!valid_release_tag("V1.2.3") && !valid_release_tag("v1234567.0.0") && !valid_release_tag("v1.2.3.4"));

    // ---- the release list: drafts, foreign tags, older versions and asset-less releases skipped ----
    std::string error;
    const std::string feed = list({release("v0.3.2", true, true), release("inputs-wsm-0.2.6"), release("v0.3.1-rc1"),
                                   release("v0.3.0"), release("v0.2.9", false)});
    auto pick = pick_update(feed, "0.3.0", true, "", error);
    CHECK(pick && pick->version == "0.3.1-rc1" && pick->tag == "v0.3.1-rc1");
    CHECK(pick->installer_url == kDl + "v0.3.1-rc1/Hermit-Setup-0.3.1-rc1.exe");
    CHECK(pick->sums_url == kDl + "v0.3.1-rc1/SHA256SUMS-0.3.1-rc1.txt");
    CHECK(!pick_update(feed, "0.3.0", false, "", error));                        // pre-releases off
    CHECK(!pick_update(feed, "0.3.1-rc1", true, "", error));                     // nothing newer
    pick = pick_update(list({release("v0.3.1", false), release("v0.3.2-rc1")}), "0.3.0", false, "", error);
    CHECK(pick && pick->version == "0.3.1");                                     // stable only
    pick = pick_update(list({release("v0.3.1", false), release("v0.3.2-rc1")}), "0.3.1-rc1", true, "", error);
    CHECK(pick && pick->version == "0.3.2-rc1");                                 // newest wins
    pick = pick_update(list({release("v1.0.0", false), release("v0.3.3")}), "0.3.3", false, "", error);
    CHECK(pick && pick->version == "1.0.0");                                     // 0.3.3 to 1.0.0
    CHECK(!pick_update(list({release("v0.3.1", true, false, false)}), "0.3.0", true, "", error));   // no installer
    CHECK(!pick_update(list({release("v0.3.1", true, false, true, false)}), "0.3.0", true, "", error));   // unsigned sums
    const std::string elsewhere = R"([{"tag_name":"v0.3.1","draft":false,"prerelease":true,"assets":[
        {"name":"Hermit-Setup-0.3.1.exe","browser_download_url":"https://evil.example/Hermit-Setup-0.3.1.exe"},
        {"name":"SHA256SUMS-0.3.1.txt","browser_download_url":"https://evil.example/SHA256SUMS-0.3.1.txt"}]}])";
    CHECK(!pick_update(elsewhere, "0.3.0", true, "", error));                    // Hermit's own assets only
    error.clear();
    CHECK(!pick_update("{not json", "0.3.0", true, "", error) && !error.empty());    // malformed: no throw
    CHECK(!pick_update(R"({"tag_name":"v9.0.0"})", "0.3.0", true, "", error));
    CHECK(!pick_update(R"([1,{"tag_name":7},{"tag_name":"v9.0.0","assets":"none"}])", "0.3.0", true, "", error));

    // ---- skip this version: it and older are not offered, a newer one is ----
    CHECK(!pick_update(feed, "0.3.0", true, "0.3.1-rc1", error));
    pick = pick_update(list({release("v0.3.1"), release("v0.3.1-rc1")}), "0.3.0", true, "0.3.1-rc1", error);
    CHECK(pick && pick->version == "0.3.1");

    // ---- the checksum file ----
    const std::string hex64(64, 'a');
    const std::string sums = std::string(64, 'b') + "  Hermit-0.3.1-win64.zip\r\n" + hex64 + "  Hermit-Setup-0.3.1.exe\r\n";
    CHECK(sha256_from_sums(sums, "Hermit-Setup-0.3.1.exe") == hex64);
    CHECK(sha256_from_sums(sums, "Hermit-Setup-0.3.2.exe").empty());
    CHECK(sha256_from_sums(std::string(63, 'a') + "  Hermit-Setup-0.3.1.exe\n", "Hermit-Setup-0.3.1.exe").empty());
    CHECK(sha256_from_sums(std::string(64, 'A') + " *Hermit-Setup-0.3.1.exe\n", "Hermit-Setup-0.3.1.exe") == hex64);

    // ---- at most one check a day ----
    CHECK(check_due(100000, 0));
    CHECK(!check_due(100000, 100000 - 3600));
    CHECK(check_due(100000, 100000 - 24 * 3600));
    CHECK(check_due(100000, 200000));                                            // clock went back

    // A private download folder: this account only, no inherited permissions.
    const auto dir = make_private_update_dir(error);
    CHECK(!dir.empty() && fs::is_directory(dir));
    {
        PSECURITY_DESCRIPTOR sd = nullptr;
        PACL dacl = nullptr;
        CHECK(GetNamedSecurityInfoW(dir.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, &dacl, nullptr, &sd) == ERROR_SUCCESS);
        SECURITY_DESCRIPTOR_CONTROL control = 0;
        DWORD revision = 0;
        CHECK(GetSecurityDescriptorControl(sd, &control, &revision) && (control & SE_DACL_PROTECTED));
        CHECK(dacl && dacl->AceCount == 1);
        LocalFree(sd);
    }
    const auto dir2 = make_private_update_dir(error);
    CHECK(dir2 != dir);                                                          // random each time
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::remove_all(dir2, ec);

    // ---- the Updater with a fake network ----
    const fs::path base = fs::temp_directory_path() / ("hermit-updater-test-" + std::to_string(GetCurrentProcessId()));
    fs::remove_all(base, ec);
    // A % in the download path must reach the installer literally (no shell expansion).
    const fs::path root = base / "root", temp = base / "temp%PATH%", config = root / "runtime" / "config";
    fs::create_directories(config);
    fs::create_directories(temp);
    // Downloads go under %TMP%: point it at a folder this test can watch.
    _wputenv_s(L"TMP", temp.wstring().c_str());
    _wputenv_s(L"TEMP", temp.wstring().c_str());
    const std::string next = "99.0.0-rc1";
    const auto never_checked = [&] { std::ofstream(config / "update-checked") << 0 << "\n"; };

    {   // Since 1.0.0 pre-releases are off without the key, also with a 0.3.x "off" marker left over.
        FakeNet net;
        CHECK(!Updater(root.string(), net.io()).state().prereleases);
        std::ofstream(config / "update-prereleases-off") << "off\n";
        CHECK(!Updater(root.string(), net.io()).state().prereleases);
        fs::remove(config / "update-prereleases-off", ec);
    }
    {   // Defaults: auto-check on, pre-releases out. No network: silent, logged only.
        FakeNet net;
        net.online = false;
        {
            Updater u(root.string(), net.io());
            CHECK(u.state().auto_check && !u.state().prereleases);
            CHECK(u.set_prereleases(true) && Updater(root.string(), net.io()).state().prereleases);   // kept
            std::vector<std::string> notes;
            u.set_notifier([&](const std::string& v) { notes.push_back(v); });
            u.tick();
            u.wait();
            CHECK(net.calls == 1);
            CHECK(u.state().error.empty() && !u.state().available && !u.state().checking);
            CHECK(notes.empty());
            u.tick();
            u.wait();
            CHECK(net.calls == 1);                                               // throttled for 24 h
            u.check_async(true);                                                 // the Settings button says why
            u.wait();
            CHECK(net.calls == 2 && u.state().error.find("reach GitHub") != std::string::npos);
        }
        CHECK(read(root / "logs" / "updater.log").find("reach GitHub") != std::string::npos);
    }
    {   // An API error is silent too.
        FakeNet net;
        net.releases = "<html>rate limited</html>";
        never_checked();
        Updater u(root.string(), net.io());
        u.tick();
        u.wait();
        CHECK(net.calls == 1 && u.state().error.empty() && !u.state().available);
    }
    {   // Auto-check off: tick never goes to the network.
        FakeNet net;
        never_checked();
        Updater u(root.string(), net.io());
        CHECK(u.set_auto_check(false));
        u.tick();
        u.wait();
        CHECK(net.calls == 0 && !Updater(root.string(), net.io()).state().auto_check);
        CHECK(u.set_auto_check(true));
    }
    {   // Found: one notice per version, kept across restarts; skip hides it.
        FakeNet net;
        net.releases = list({release("v" + next), release("v0.0.1", false)});
        never_checked();
        std::vector<std::string> notes;
        {
            Updater u(root.string(), net.io());
            u.set_notifier([&](const std::string& v) { notes.push_back(v); });
            u.tick();
            u.wait();
            CHECK(u.state().available && u.state().latest == next && u.state().tag == "v" + next);
            u.check_async(true);
            u.wait();
            CHECK(notes.size() == 1 && notes[0] == next);
        }
        {
            Updater u(root.string(), net.io());                                  // restart: no new check
            CHECK(u.state().available && u.state().latest == next);
            never_checked();
            Updater again(root.string(), net.io());
            again.set_notifier([&](const std::string& v) { notes.push_back(v); });
            again.tick();
            again.wait();
            CHECK(notes.size() == 1);                                            // already told
            CHECK(u.set_prereleases(false) && !u.state().available);             // re-evaluated offline
            CHECK(u.set_prereleases(true) && u.state().available);
            CHECK(!u.skip("not a version"));
            CHECK(u.skip(next) && !u.state().available && u.state().skipped == next);
        }
        CHECK(!Updater(root.string(), net.io()).state().available);              // skip is kept
        fs::remove(config / "update-skip", ec);
    }
    {   // Downloads left behind by an install that ended hermitd are removed at the next start.
        fs::create_directories(temp / "Hermit-Update-stale");
        std::ofstream(temp / "Hermit-Update-stale" / ("Hermit-Setup-" + next + ".exe")) << "old";
        FakeNet net;
        Updater u(root.string(), net.io());
        CHECK(fs::is_empty(temp));
    }
    {   // Install: only a checksum file signed with the release key, and a matching installer.
        const TestKey release_key, other_key;
        FakeNet net;
        net.key = release_key.hex();
        net.releases = list({release("v" + next)});
        const std::string good_sums = sha256_of(net.installer) + "  Hermit-Setup-" + next + ".exe\n";
        Updater u(root.string(), net.io());
        u.check_async(true);
        u.wait();
        CHECK(u.state().available);
        std::string err;
        // Refused: nothing runs, nothing is left behind, and the reason names the failed check.
        const auto refused = [&](Updater& up, const char* why) {
            err.clear();
            return !up.install(err) && err.find(why) != std::string::npos && err.find("not run") != std::string::npos &&
                   net.launched.empty() && !up.state().installing && fs::is_empty(temp);
        };
        net.sums = good_sums;
        net.has_sig = false;
        CHECK(refused(u, "signature"));                                          // missing .sig
        net.has_sig = true;
        net.sig = "not base64 at all\n";
        CHECK(refused(u, "signature"));                                          // unreadable .sig
        net.sig = TestKey::base64(std::vector<unsigned char>(64, 0).data(), 64);
        CHECK(refused(u, "signature"));                                          // bad signature
        net.sig = other_key.sig(good_sums);
        CHECK(refused(u, "signature"));                                          // another key
        net.sig = release_key.sig(good_sums + "\n");
        CHECK(refused(u, "signature"));                                          // other bytes
        {
            FakeNet unkeyed = net;                                               // a build without a release key
            unkeyed.key.clear();
            unkeyed.sig = release_key.sig(good_sums);
            Updater nokey(root.string(), unkeyed.io());
            err.clear();
            CHECK(!nokey.install(err) && err.find("signing key") != std::string::npos && unkeyed.launched.empty());
            CHECK(fs::is_empty(temp));
        }
        // Signed, but the installer doesn't match: refused as before.
        net.sums = std::string(64, '0') + "  Hermit-Setup-" + next + ".exe\n";
        net.sig = release_key.sig(net.sums);
        CHECK(refused(u, "checksum"));
        net.sums = hex64 + "  Hermit-" + next + "-win64.zip\n";                 // no checksum for the installer
        net.sig = release_key.sig(net.sums);
        CHECK(refused(u, "checksum"));
        // Replay: an older release's validly signed checksum file names the older installer only.
        net.sums = sha256_of(net.installer) + "  Hermit-Setup-0.3.0.exe\n";
        net.sig = release_key.sig(net.sums);
        CHECK(refused(u, "checksum"));
        // Signed and matching: the installer itself starts, interactively, with no shell between.
        net.sums = good_sums;
        net.sig = release_key.sig(good_sums);
        CHECK(u.install(err));
        u.wait();
        CHECK(net.launched.size() == 1);
        const std::wstring& cmd = net.launched[0];
        const std::wstring setup = L"\\Hermit-Setup-" + std::wstring(next.begin(), next.end()) + L".exe\" /DIR=\"";
        CHECK(cmd.rfind(L"\"" + temp.wstring() + L"\\Hermit-Update-", 0) == 0);    // quoted, %PATH% kept literally
        CHECK(cmd.find(setup) != std::wstring::npos);
        const std::wstring tail = L"\" /HERMITUPDATE=1";
        CHECK(cmd.size() > tail.size() && cmd.compare(cmd.size() - tail.size(), tail.size(), tail) == 0);
        CHECK(cmd.find(L"cmd.exe") == std::wstring::npos && cmd.find(L"start ") == std::wstring::npos);
        CHECK(cmd.find(L"/VERYSILENT") == std::wstring::npos && cmd.find(L"/SILENT") == std::wstring::npos);
        CHECK(fs::is_empty(temp));
        CHECK(!u.state().installing);                                            // the installer exited
    }
    fs::remove_all(base, ec);
    std::cout << "hermit_updater_tests passed\n";
    return 0;
}
