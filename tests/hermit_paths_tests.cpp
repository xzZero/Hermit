// Host path mapping against the vector table shared with the guest hmtpath tool.
#include "wsm/guest_paths.hpp"
#include "wsm/paths.hpp"

#include <windows.h>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <iostream>
#include <string>

namespace {

std::wstring widen(const std::string& s) {
    std::wstring w(MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), static_cast<int>(w.size()));
    return w;
}

std::string narrow(const std::wstring& w) {
    std::string s(WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), static_cast<int>(s.size()), nullptr, nullptr);
    return s;
}

} // namespace

int main() {
    using namespace wsm::runtime;
    std::ifstream in(HERMIT_PATHS_VECTORS, std::ios::binary);
    if (!in) { std::cerr << "cannot open " HERMIT_PATHS_VECTORS "\n"; return 1; }
    std::ifstream table(HERMIT_SHARES_TABLE, std::ios::binary);
    const auto shares = parse_share_table(std::string(std::istreambuf_iterator<char>(table), {}));
    if (shares.size() != 6) { std::cerr << "cannot read " HERMIT_SHARES_TABLE "\n"; return 1; }
    int failures = 0, count = 0;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const auto t1 = line.find('\t'), t2 = line.find('\t', t1 + 1);
        const std::string mode = line.substr(0, t1), input = line.substr(t1 + 1, t2 - t1 - 1), expected = line.substr(t2 + 1);
        std::string got = "!";
        if (mode == "u") {
            if (auto r = windows_to_guest(shares, widen(input))) got = *r;
        } else {
            if (auto r = guest_to_windows(shares, input)) got = narrow(*r);
            if (mode == "m" && got != "!") std::replace(got.begin(), got.end(), '\\', '/');
        }
        ++count;
        if (got != expected) {
            ++failures;
            std::cerr << "FAIL " << mode << " [" << input << "] expected [" << expected << "] got [" << got << "]\n";
        }
    }
    // Invalid UTF-16 (lone surrogate) and invalid UTF-8 are rejected, not mangled.
    if (windows_to_guest(shares, std::wstring(L"C:\\a") + wchar_t(0xD800))) { ++failures; std::cerr << "FAIL lone surrogate\n"; }
    if (guest_to_windows(shares, "/Volumes/C/\xff")) { ++failures; std::cerr << "FAIL invalid UTF-8\n"; }
    // L-113: long_path gives the \\?\ form Win32 opens past MAX_PATH, normalized as Win32 would.
    {
        using wsm::core::long_path;
        const std::wstring deep = L"C:\\" + std::wstring(300, L'd');
        const auto check = [&](const std::wstring& in, const std::wstring& want) {
            if (long_path(in).native() != want) { ++failures; std::cerr << "FAIL long_path [" << narrow(in) << "] got [" << narrow(long_path(in).native()) << "]\n"; }
        };
        check(deep, L"\\\\?\\" + deep);
        check(L"C:/a/./b/../c.", L"\\\\?\\C:\\a\\c");                 // separators, "." and "..", trailing dot
        check(L"\\\\server\\s\\x", L"\\\\?\\UNC\\server\\s\\x");
        check(L"\\\\?\\C:\\x", L"\\\\?\\C:\\x");                     // already prefixed
        check(L"\\\\.\\pipe\\p", L"\\\\.\\pipe\\p");
        check(L"NUL", L"NUL");                                       // a device stays a device
        check(L"", L"");
    }
    if (count < 30) { std::cerr << "only " << count << " vectors read\n"; return 1; }
    if (failures) return 1;
    std::cout << "hermit_paths_tests: " << count << " vectors ok\n";
    return 0;
}
