// Hermit must install and run beside WSM: pins the product identifiers, the version, the
// WSM-data isolation of the root resolver and the disabled updater.
#include "wsm/paths.hpp"
#include "wsm/product.hpp"
#include "wsm/updater.hpp"
#include "wsm/version.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

// The checks below compare compile-time constants on purpose.
#pragma warning(disable : 4127)

#define CHECK(cond) do { \
    if (!(cond)) { \
        std::cerr << "CHECK FAILED at line " << __LINE__ << ": " #cond "\n"; \
        return 1; \
    } \
} while (0)

int main() {
    namespace fs = std::filesystem;
    CHECK(wsm::product::kApiPort == 17621);
    // The full release version (WSM_VERSION_LABEL, e.g. 0.1.0-beta.1), not only project(VERSION).
    CHECK(std::string(wsm::kWsmVersion) == WSM_TEST_VERSION_LABEL);
    CHECK(std::string(wsm::kWsmVersion).rfind("0.3.1", 0) == 0);   // project(VERSION), the label's default
    CHECK(!wsm::product::kUpdaterEnabled);
    CHECK(std::wstring(wsm::product::kUserCliExe) == L"hmt.exe");   // Hermit 0.3.0; never "hermit" (Cash App's CLI)
    CHECK(std::string(wsm::product::kPathToolName) == "hmtpath");

    // The data folder of a WSM install on the same PC must not be picked up.
    const fs::path temp = fs::temp_directory_path() / ("hermit-product-test-" + std::to_string(GetCurrentProcessId()));
    std::error_code ec;
    fs::remove_all(temp, ec);
    fs::create_directories(temp / "WSM");
    std::ofstream(temp / "WSM" / "root.txt") << "Z:\\wsm-data\n";
    _putenv_s("HERMIT_ROOT", "");
    _putenv_s("LOCALAPPDATA", temp.string().c_str());
    const std::string root = wsm::core::resolve_wsm_root();
    CHECK(root != "Z:\\wsm-data");

    // The per-user folder is %LOCALAPPDATA%\Hermit; its root.txt names the storage, HERMIT_ROOT wins.
    CHECK(wsm::core::data_dir_in(temp) == temp / "Hermit");
    CHECK(wsm::core::save_wsm_root("Y:\\saved-root"));
    CHECK(wsm::core::resolve_wsm_root() == "Y:\\saved-root");
    _putenv_s("HERMIT_ROOT", "Y:\\env-root");
    CHECK(wsm::core::resolve_wsm_root() == "Y:\\env-root");
    _putenv_s("HERMIT_ROOT", "");
    fs::remove_all(temp, ec);

    // A HERMIT_ROOT the ANSI code page cannot represent must not throw (it crashed hermitd at
    // startup); the resolver falls through to the next source.
    _wputenv_s(L"HERMIT_ROOT", L"C:\\Hermit-\u0F00\U0001F600");
    std::string fallback;
    bool threw = false;
    try { fallback = wsm::core::resolve_wsm_root(); } catch (...) { threw = true; }
    _putenv_s("HERMIT_ROOT", "");
    CHECK(!threw);
    if (GetACP() != CP_UTF8) CHECK(fallback.size() > 7 && fallback.compare(fallback.size() - 7, 7, "\\Hermit") == 0);

    // The disabled gate is the first statement of the check, so nothing touches the network.
    wsm::runtime::Updater updater((fs::temp_directory_path() / "hermit-product-test-updater").string());
    updater.check_async();
    CHECK(updater.state().error == "Updates are disabled in this build.");
    CHECK(!updater.state().checking);
    std::cout << "hermit_product_tests passed\n";
    return 0;
}
