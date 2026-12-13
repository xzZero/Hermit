// Guest helper deployment (P2 C2): the stdin the host sends to "sh -s", run_guest_setup against the
// fake ssh.exe, and the real guest setup script under Git Bash sh with HERMIT_TEST_ROOT (stubs only:
// no sudo, no guest).
#include "wsm/devtools.hpp"
#include "wsm/guest_paths.hpp"
#include "wsm/guest_setup.hpp"

#include <windows.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

#define CHECK(cond) do { \
    if (!(cond)) { \
        std::cerr << "CHECK FAILED at line " << __LINE__ << ": " #cond "\n"; \
        return 1; \
    } \
} while (0)

namespace fs = std::filesystem;
using wsm::runtime::guest_setup_stdin;

namespace {

const std::string kToken = "0123456789abcdef0123456789abcdef";
using Shares = std::vector<wsm::runtime::Share>;
const auto RW = wsm::runtime::DriveAccess::ReadWrite;
const Shares kFirst = {{"C", L"C:\\", RW}, {"D", L"D:\\", RW}, {"proj b", L"H:\\Code\\proj b", RW}, {".dot", L"E:\\.dot", RW}};
const Shares kSecond = {{"C", L"C:\\", RW}};

bool rejected(const wsm::runtime::GuestSetupFiles& f, const Shares& shares, const std::string& token) {
    try { guest_setup_stdin(f, shares, true, token, 17521, "v"); } catch (const std::invalid_argument&) { return true; }
    return false;
}

std::string slurp(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

} // namespace

int main() {
    const auto files = wsm::runtime::load_guest_setup_files(fs::path(HERMIT_AGENT_DIR));
    CHECK(files.has_value());
    CHECK(files->setup.find("hermit-guest-setup") != std::string::npos && files->plist.find("com.hermit.boot") != std::string::npos);

    // Variables first (the share table as hmtpath reads it), then the payloads, then the script.
    const auto proxy = wsm::runtime::parse_host_proxy("127.0.0.1:3128", "*.corp;<local>;10.*", "");
    const std::string in = guest_setup_stdin(*files, kFirst, true, kToken, 17521, "v-test", proxy, true);
    // P4 E3: Git credential sharing on (the first run) and off by default (the second).
    CHECK(in.find("HERMIT_GIT_CREDENTIALS='true'\n") != std::string::npos && in.find("hermit_payload_git_credential() {") != std::string::npos);
    CHECK(guest_setup_stdin(*files, kSecond, true, kToken, 17521, "v").find("HERMIT_GIT_CREDENTIALS='false'\n") != std::string::npos);
    CHECK(in.rfind("HERMIT_SHARES='" + wsm::runtime::share_table(kFirst) + "'\n", 0) == 0);
    // The host proxy (loopback as 10.0.2.2); with none, every proxy variable is empty.
    // The bypass list always starts with 10.0.2.2, so the share URL and its token skip the proxy (A2-7 M1).
    CHECK(in.find("HERMIT_PROXY_HTTP='10.0.2.2:3128'\nHERMIT_PROXY_HTTPS='10.0.2.2:3128'\nHERMIT_PROXY_BYPASS='10.0.2.2,*.corp,10.*'\n"
                  "HERMIT_PROXY_PAC=''\n") != std::string::npos);
    CHECK(guest_setup_stdin(*files, kSecond, true, kToken, 17521, "v").find(
              "HERMIT_PROXY_HTTP=''\nHERMIT_PROXY_HTTPS=''\nHERMIT_PROXY_BYPASS=''\nHERMIT_PROXY_PAC=''\n") != std::string::npos);
    // GL2 T2: macOS's WebDAV client sends the share's requests (and token) to a PAC proxy even with
    // 10.0.2.2 in the bypass list, so a PAC URL (set or found by WPAD) never reaches the guest.
    const auto pac_only = wsm::runtime::parse_host_proxy("", "*.corp", "http://pac.corp/x.pac");
    CHECK(!pac_only.pac_url.empty());
    CHECK(guest_setup_stdin(*files, kSecond, true, kToken, 17521, "v", pac_only).find(
              "HERMIT_PROXY_HTTP=''\nHERMIT_PROXY_HTTPS=''\nHERMIT_PROXY_BYPASS=''\nHERMIT_PROXY_PAC=''\n") != std::string::npos);
    const auto pac_and_proxy = wsm::runtime::parse_host_proxy("p.corp:8080", "", "http://pac.corp/x.pac");
    CHECK(guest_setup_stdin(*files, kSecond, true, kToken, 17521, "v", pac_and_proxy).find(
              "HERMIT_PROXY_HTTP='p.corp:8080'\nHERMIT_PROXY_HTTPS='p.corp:8080'\nHERMIT_PROXY_BYPASS='10.0.2.2'\nHERMIT_PROXY_PAC=''\n") !=
          std::string::npos);
    CHECK(in.find("HERMIT_TOKEN='" + kToken + "'\n") != std::string::npos);
    CHECK(in.find("HERMIT_API_PORT='17521'\n") != std::string::npos && in.find("HERMIT_APPEND_PATH='true'\n") != std::string::npos);
    CHECK(in.find("hermit_payload_interop() {") != std::string::npos);
    // P7-A: the iOS Simulator helper rides along as /usr/local/hermit/bin/hmt-sim.
    CHECK(in.find("hermit_payload_sim() {\ncat <<'HERMIT_PAYLOAD_END'\n#!/bin/sh\n# hmt-sim (P7)") != std::string::npos);
    // Stacked windows: hmt-raise's script, built into /usr/local/hermit/libexec/hmt-raise.app.
    CHECK(in.find("hermit_payload_raise() {\ncat <<'HERMIT_PAYLOAD_END'\n// hmt-raise:") != std::string::npos);
    CHECK(in.find(files->setup) > in.find("hermit_payload_raise() {"));
    // L-604: "<pid> <wid> <nonce> close" presses that window's close button (AXCloseButton, AXPress).
    CHECK(files->raise.find("a[3] === 'close'") != std::string::npos);
    CHECK(files->raise.find("$('AXCloseButton')") != std::string::npos && files->raise.find("$('AXPress')") != std::string::npos);
    // L-9.2: it presses the close button of the app's main window only, and only when that window's
    // position and size match the target's window-server bounds; never the element it raised last.
    CHECK(files->raise.find("$('AXMainWindow')") != std::string::npos);
    CHECK(files->raise.find("'AXPosition'") != std::string::npos && files->raise.find("'AXSize'") != std::string::npos);
    CHECK(files->raise.find("kCGWindowBounds") != std::string::npos);
    CHECK(files->raise.find("pressClose(raised)") == std::string::npos);
    // L-4.2: the answer carries the request's nonce, and the helper stops within hermitd's 8 s wait
    // (a 4 s deadline from the request, at most 5 windows tried).
    CHECK(files->raise.find("nonce + ' ' + result") != std::string::npos);
    CHECK(files->raise.find("age() > 4") != std::string::npos && files->raise.find("k < 5") != std::string::npos);
    // L-4.1/L-9.1: the request comes only from /var/run/hermit, which only root can write; a file
    // or folder that is not root's, not a plain file or folder, or writable by group or others is
    // refused before it is read. The answer stays in the user's cache folder.
    CHECK(files->raise.find("reqDir = '/var/run/hermit/'") != std::string::npos);
    CHECK(files->raise.find("rootOnly(reqDir, 'NSFileTypeDirectory') && rootOnly(path, 'NSFileTypeRegular')") != std::string::npos);
    CHECK(files->raise.find("a.NSFileOwnerAccountID === 0") != std::string::npos);
    CHECK(files->raise.find("(a.NSFilePosixPermissions & 0o022) === 0") != std::string::npos);
    CHECK(files->raise.find("rootOnly(") < files->raise.find("stringWithContentsOfFileEncodingError"));
    CHECK(files->raise.find("raise(reqDir, req)") != std::string::npos);
    // The AXWindows list reaches JXA as a JS array on Tahoe (objectAtIndex is undefined there; owner
    // VM run 2026-12-13) or as an NSArray: both become a JS array before an element is used.
    CHECK(files->raise.find("if (Array.isArray(x)) return x;") != std::string::npos);
    CHECK(files->raise.find("list.push(x.objectAtIndex(j))") != std::string::npos);
    CHECK(files->raise.find("wins.objectAtIndex") == std::string::npos && files->raise.find("wins.count") == std::string::npos);
    CHECK(files->raise.find("'/Library/Caches/Hermit/'") != std::string::npos);
    // The warm-up start after a build opens hmt-raise as the macOS user, not as root (the root part
    // of the setup runs as root, so $(id -u) would be 0).
    CHECK(files->setup.find("asuser \"$(id -u wsm)\" $sudo -u wsm /usr/bin/open -g") != std::string::npos);
    CHECK(files->setup.find("asuser \"$(id -u)\"") == std::string::npos);
    CHECK(in.find(files->setup) != std::string::npos && in.find(files->setup) > in.find("hermit_payload_plist() {"));
    CHECK(guest_setup_stdin(*files, {}, false, kToken, 17521, "v").rfind("HERMIT_SHARES=''\nHERMIT_APPEND_PATH='false'\n", 0) == 0);

    // Bad input never reaches the guest: share names are one plain path segment.
    for (const char* bad : {"", ".", "..", "a/b", "a\tb", "a\nb"}) CHECK(rejected(*files, {{bad, L"C:\\", RW}}, kToken));
    CHECK(rejected(*files, kSecond, "x"));
    CHECK(rejected(*files, kSecond, kToken.substr(0, 31) + "'"));
    auto broken = *files;
    broken.hmtpath += "\nHERMIT_PAYLOAD_END\n";   // would end the heredoc early
    CHECK(rejected(broken, kSecond, kToken));
    broken = *files;
    broken.sim += "\nHERMIT_PAYLOAD_END\n";
    CHECK(rejected(broken, kSecond, kToken));
    broken = *files;
    broken.raise += "\nHERMIT_PAYLOAD_END\n";
    CHECK(rejected(broken, kSecond, kToken));

    {   // P4 D1: the developer tools stdin. No consent, no "yes"; a quote never reaches the guest.
        const wsm::runtime::PortPin pin{"2", "T1", {{{"14", "https://x/14.pkg", "a14"}, {"15", "https://x/15.pkg", "a15"},
                                                     {"26", "https://x/26.pkg", "a26"}}}};
        const std::string yes = wsm::runtime::devtools_stdin("SCRIPT\n", pin, {{"https_proxy", "http://10.0.2.2:3128"}}, true);
        CHECK(yes.rfind("HERMIT_ACCEPT_LICENSE='yes'\nHERMIT_PORT_TEAM_ID='T1'\n"
                        "HERMIT_PORT_PKG_URL_14='https://x/14.pkg'\nHERMIT_PORT_PKG_SHA256_14='a14'\n"
                        "HERMIT_PORT_PKG_URL_15='https://x/15.pkg'\nHERMIT_PORT_PKG_SHA256_15='a15'\n"
                        "HERMIT_PORT_PKG_URL_26='https://x/26.pkg'\nHERMIT_PORT_PKG_SHA256_26='a26'\n"
                        "export https_proxy='http://10.0.2.2:3128'\nSCRIPT\n", 0) == 0);
        bool bad_major = false;   // the major becomes part of a variable name in the guest's sh
        try { wsm::runtime::devtools_stdin("S", {"2", "T1", {{{"1x", "u", "s"}, {"15", "u", "s"}, {"26", "u", "s"}}}}, {}, true); }
        catch (const std::invalid_argument&) { bad_major = true; }
        CHECK(bad_major);
        CHECK(wsm::runtime::devtools_stdin("S", pin, {}, false).find("HERMIT_ACCEPT_LICENSE") == std::string::npos);
        bool threw = false;
        try { wsm::runtime::devtools_stdin("S", pin, {{"http_proxy", "a'b"}}, true); } catch (const std::invalid_argument&) { threw = true; }
        CHECK(threw);
        threw = false;
        try { wsm::runtime::devtools_stdin("S", pin, {{"bad name", "x"}}, true); } catch (const std::invalid_argument&) { threw = true; }
        CHECK(threw);
        const auto good = wsm::runtime::devtools_result(0, {"STAGE x", "DEVTOOLS clt=26.1.0 port=2.12.7"});
        CHECK(good.ok && good.clt == "26.1.0" && good.port == "2.12.7" && good.error.empty());
        const auto bad = wsm::runtime::devtools_result(4, {"STAGE x", "ERROR MacPorts' installer has the wrong SHA-256 (ab)."});
        CHECK(!bad.ok && bad.error == "MacPorts' installer has the wrong SHA-256 (ab).");
        CHECK(wsm::runtime::devtools_result(255, {}).error == "The developer tools install stopped (exit 255).");
        CHECK(!wsm::runtime::devtools_result(0, {"STAGE only"}).ok);
        // Security review I1: only the last ERROR and DEVTOOLS lines are kept, however much the guest prints.
        std::vector<std::string> kept;
        for (int i = 0; i < 10000; ++i) wsm::runtime::keep_devtools_line(kept, "noise " + std::to_string(i));
        for (int i = 0; i < 1000; ++i) wsm::runtime::keep_devtools_line(kept, "ERROR e" + std::to_string(i));
        wsm::runtime::keep_devtools_line(kept, "DEVTOOLS clt=26.1.0 port=2.12.7");
        wsm::runtime::keep_devtools_line(kept, "STAGE late");
        CHECK(kept.size() == 2);
        const auto capped = wsm::runtime::devtools_result(4, kept);
        CHECK(!capped.ok && capped.error == "e999" && capped.clt == "26.1.0");
        // ...and a guest line is cut at kMaxGuestLine bytes; the rest of it is dropped, CR removed.
        std::vector<std::string> got;
        wsm::runtime::GuestLines split([&](const std::string& l) { got.push_back(l); });
        split.feed("a\r\nb");
        split.feed("c\n");
        const std::string chunk(4096, 'x');
        for (int i = 0; i < 64; ++i) split.feed(chunk);   // 256 KiB, no newline
        split.feed("\nlast\r");
        split.finish();
        CHECK(got.size() == 4 && got[0] == "a" && got[1] == "bc" && got[3] == "last");
        CHECK(got[2].size() == wsm::runtime::kMaxGuestLine && got[2].find_first_not_of('x') == std::string::npos);
        got.clear();
        split.feed("\r");
        split.finish();
        CHECK(got.empty());   // a lone CR at the end is no line
        // Security review DI1: whole guest output the window streamer keeps stops at kMaxGuestOutput.
        std::string kept_out;
        for (int i = 0; i < 1024; ++i) CHECK(wsm::runtime::append_guest_output(kept_out, chunk));   // 4 MiB fits
        CHECK(kept_out.size() == wsm::runtime::kMaxGuestOutput);
        CHECK(!wsm::runtime::append_guest_output(kept_out, "y") && kept_out.size() == wsm::runtime::kMaxGuestOutput);
        // The pin (0.2.0): MacPorts 2.12.7, one pkg per macOS major, signer team QTA3A3B7F3 (Joshua Root).
        const auto& mp = wsm::runtime::kPortPin;
        CHECK(std::string(mp.version) == "2.12.7" && std::string(mp.team_id) == "QTA3A3B7F3");
        const char* const names[] = {"14-Sonoma", "15-Sequoia", "26-Tahoe"};
        for (size_t i = 0; i < mp.pkgs.size(); ++i) {
            const std::string major = mp.pkgs[i].macos_major, url = mp.pkgs[i].url, sha = mp.pkgs[i].sha256;
            CHECK(major == std::string(names[i]).substr(0, 2));
            CHECK(url == std::string("https://github.com/macports/macports-base/releases/download/v2.12.7/MacPorts-2.12.7-") + names[i] + ".pkg");
            CHECK(sha.size() == 64 && sha.find_first_not_of("0123456789abcdef") == std::string::npos);
        }
    }

    // run_guest_setup: ssh -T <options> -- wsm@127.0.0.1 "/bin/sh -s", the text on stdin only.
    const fs::path log = fs::temp_directory_path() / ("hermit-guest-setup-" + std::to_string(GetCurrentProcessId()) + ".log");
    std::error_code ec;
    fs::remove(log, ec);
    _putenv_s("HERMIT_FAKE_SSH_LOG", log.string().c_str());
    _putenv_s("HERMIT_FAKE_SSH_RC", "0");
    const wsm::runtime::GuestSsh g{HERMIT_FAKE_SSH, L"C:\\keys\\id", L"C:\\kh", 2422};
    CHECK(wsm::runtime::run_guest_setup(g, in) == 0);
    const std::string seen = slurp(log);
    CHECK(seen.find("arg:-T\n") != std::string::npos && seen.find("arg:BatchMode=yes\n") != std::string::npos);
    CHECK(seen.find("arg:--\narg:wsm@127.0.0.1\narg:/bin/sh -s\n--stdin--\n" + in + "--end--\n") != std::string::npos);
    CHECK(seen.find(kToken) > seen.find("--stdin--"));   // the fake logs argv first: the token is never in it
    {   // 0.3.2: as root, over the login the caller names (Hermit's privileged login when ready).
        fs::remove(log, ec);
        wsm::runtime::GuestSsh r = g;
        r.login = L"_hermit@127.0.0.1";
        r.as_root = true;
        CHECK(wsm::runtime::run_guest_setup(r, in) == 0);
        CHECK(slurp(log).find("arg:--\narg:_hermit@127.0.0.1\narg:sudo -n /usr/bin/env -i PATH=/usr/bin:/bin:/usr/sbin:/sbin "
                              "HOME=/var/root LANG=en_US.UTF-8 HERMIT_USER=wsm HERMIT_HOME=/Users/wsm SUDO_USER=$(/usr/bin/id -un) /bin/zsh -f -c '/bin/sh -s'\n--stdin--\n" + in + "--end--\n") != std::string::npos);
    }
    _putenv_s("HERMIT_FAKE_SSH_RC", "3");
    CHECK(wsm::runtime::run_guest_setup(g, in) == 3);
    {   // run_guest_script: the same call, with each stdout line handed over without its CR.
        fs::remove(log, ec);
        _putenv_s("HERMIT_FAKE_SSH_STDOUT", "STAGE a\nDEVTOOLS clt=1 port=2");
        std::vector<std::string> lines;
        CHECK(wsm::runtime::run_guest_script(g, "SCRIPT\n", 10000, [&](const std::string& l) { lines.push_back(l); }) == 3);
        CHECK((lines == std::vector<std::string>{"STAGE a", "DEVTOOLS clt=1 port=2"}));
        CHECK(slurp(log).find("arg:/bin/sh -s\n--stdin--\nSCRIPT\n--end--\n") != std::string::npos);
        _putenv_s("HERMIT_FAKE_SSH_STDOUT", "");
        // L-405: the watchdog's kill gives kGuestScriptTimedOut, which no ssh exit code can be.
        _putenv_s("HERMIT_FAKE_SSH_SLEEP_MS", "5000");
        CHECK(wsm::runtime::run_guest_script(g, "SCRIPT\n", 300, [](const std::string&) {}) == wsm::runtime::kGuestScriptTimedOut);
        _putenv_s("HERMIT_FAKE_SSH_SLEEP_MS", "");
        static_assert(wsm::runtime::kGuestScriptTimedOut > 255);
    }
    fs::remove(log, ec);

#ifdef HERMIT_TEST_BASH
    // The script itself, twice (C D, then C without the shims on PATH), under Git Bash sh.
    const fs::path dir = fs::temp_directory_path() / ("hermit-guest-setup-" + std::to_string(GetCurrentProcessId()));
    fs::create_directories(dir);
    std::ofstream(dir / "first", std::ios::binary) << in;
    std::ofstream(dir / "second", std::ios::binary) << guest_setup_stdin(*files, kSecond, false, kToken, 17521, "v-test");
    const std::wstring cmd = L"\"\"" + std::wstring(HERMIT_TEST_BASH) + L"\" \"" + std::wstring(HERMIT_SETUP_TESTS) + L"\" \"" +
                             (dir / "first").generic_wstring() + L"\" \"" + (dir / "second").generic_wstring() + L"\"\"";
    const int rc = _wsystem(cmd.c_str());
    fs::remove_all(dir, ec);
    CHECK(rc == 0);
#else
    std::cout << "bash not configured: the script run is skipped\n";
#endif
    std::cout << "hermit_guest_setup_tests passed\n";
    return 0;
}
