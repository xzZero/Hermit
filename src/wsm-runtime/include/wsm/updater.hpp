#pragma once
// Updates for Hermit itself (L-115).
//
// Checking: at most once a day (and when Settings asks) the release list of github.com/xzZero/Hermit
// is read; nothing else is sent. Drafts, tags that are not v<semver> and versions not newer than
// this one are ignored; pre-releases count unless Settings turns them off. A found version is
// announced once (tray notice and the Manager banner). Without network or on an API error the
// automatic check stays silent and only logs.
//
// Installing, only when the user clicks Install: the release's Hermit-Setup-<version>.exe,
// SHA256SUMS-<version>.txt and SHA256SUMS-<version>.txt.sig are downloaded over HTTPS into a
// private folder. The sums file must carry a valid Ed25519 signature by the release key built
// into hermitd, and the installer's SHA-256 must match it; else nothing runs. The installer then
// runs interactively, started directly. Hermit's builds are not code-signed; the signed checksum
// is the integrity and authenticity check. The download is removed afterwards.
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

namespace wsm::runtime {

// Semantic-version precedence (major.minor.patch, then pre-release identifiers; a pre-release
// sorts before its release): -1, 0 or 1. A leading "v" is ignored.
int compare_versions(const std::string& a, const std::string& b);

// A release tag the updater accepts: v<1-6 digits>.<1-6 digits>.<1-6 digits>[-<pre-release>], the
// pre-release made of dot-separated [0-9A-Za-z-] identifiers. The version ends up in a file name
// and a command line, so nothing else is let through.
bool valid_release_tag(std::string_view tag);

struct ReleaseInfo {
    std::string version;        // without the "v"
    std::string tag;
    std::string installer_url;  // https://github.com/xzZero/Hermit/releases/download/<tag>/Hermit-Setup-<version>.exe
    std::string sums_url;       // .../SHA256SUMS-<version>.txt
    std::string sig_url;        // .../SHA256SUMS-<version>.txt.sig
};
// The newest release in GitHub's release list newer than `current`: no drafts, valid tags only,
// pre-releases only when `include_prereleases`, both assets from Hermit's own releases. Nothing
// when that release is `skipped` or older. nullopt (error set for an unreadable list); never throws.
std::optional<ReleaseInfo> pick_update(std::string_view releases_json, const std::string& current,
                                       bool include_prereleases, const std::string& skipped, std::string& error);
// The lowercase SHA-256 listed for `file_name` in a "<hex>  <name>" sums file; empty when absent.
std::string sha256_from_sums(std::string_view sums, const std::string& file_name);
// True when `sig_text` (one base64 line: the 64-byte Ed25519 signature that release.yml's signing
// job makes of the file's exact bytes) verifies `sums` with `key_hex` (64 hex digits).
bool verify_sums_signature(std::string_view sums, std::string_view sig_text, std::string_view key_hex);
// True when the last check (seconds since 1970) is a day old, or lies in the future.
bool check_due(int64_t now, int64_t last_checked);

// %TEMP%\Hermit-Update-<random>, created with a protected DACL for this account only; empty with
// error set on failure.
std::filesystem::path make_private_update_dir(std::string& error);
// SHA-256 of the whole file behind an open handle (read from offset 0), lowercase hex.
bool sha256_handle(void* file, std::string& hex);

// The updater's view of the outside world; tests replace it.
struct UpdaterIo {
    // HTTPS GET: the body into `body`, or into `file` when body is null. False with error set.
    std::function<bool(const std::string& url, std::string* body, const std::filesystem::path& file,
                       uint64_t max_bytes, std::string& error)> get;
    // Starts a command line in a process of its own; its process handle, or null.
    std::function<void*(const std::wstring& cmdline)> launch;
    // The Ed25519 public key update signatures must verify with (64 lowercase hex digits; empty: no
    // update installs). hermitd always uses default_updater_io(), i.e. the compile-time constant
    // wsm::kReleaseKeyHex; no setting, file or environment variable changes it. Tests pass a throwaway key.
    std::string release_key;
};
UpdaterIo default_updater_io();

struct UpdateState {
    std::string current;
    std::string latest;          // the version offered, without "v"; empty when none
    std::string tag;
    bool available = false;
    bool checking = false;
    bool installing = false;
    bool auto_check = true;      // the daily check
    bool prereleases = false;    // pre-releases are offered (off by default since 1.0.0)
    std::string skipped;         // "Skip this version"
    std::string error;           // the last check the user asked for, or the last install
    int64_t checked_at = 0;      // seconds since 1970, 0 = never
};

class Updater {
public:
    explicit Updater(std::string wsm_root, UpdaterIo io = default_updater_io());
    ~Updater();

    UpdateState state() const;
    std::string state_json() const;
    // `manual`: the Settings button, whose failure is shown; automatic checks only log.
    void check_async(bool manual);    // no-op while a check runs
    void wait();                      // until the running check and install clean-up are done
    // Called by hermitd at start and then periodically: checks when auto-check is on and due.
    void tick();
    bool set_auto_check(bool on);
    bool set_prereleases(bool on);
    bool skip(const std::string& version);
    // Called with the version, once per found version (remembered across restarts).
    void set_notifier(std::function<void(const std::string&)> notify);
    // Downloads, verifies and starts the installer. The runtime must already be stopped.
    bool install(std::string& error);

private:
    void check_now(bool manual);
    void evaluate_locked();      // st_ and offer_ from the cached release list
    void log(const std::string& line);
    std::string config(const char* name) const;

    std::string root_;
    UpdaterIo io_;
    mutable std::mutex mu_;
    UpdateState st_;
    ReleaseInfo offer_;
    std::string releases_;       // the last release list read
    std::function<void(const std::string&)> notify_;
    std::thread worker_;
    std::thread cleanup_;
    std::atomic<bool> busy_{false};
};

} // namespace wsm::runtime
