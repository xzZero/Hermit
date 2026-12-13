// WindowStreamer::stop() and the shared guest shell (review of #2): stop() ends a quick() that
// waits on a guest that does not answer, and no quick() starts a new shell after stop(). The
// "guest" is a local socket that accepts SSH connections and never sends a byte.
#include "wsm/ssh_port.hpp"
#include "wsm/ssh_tools.hpp"
#include "wsm/vm_paths.hpp"
#include "wsm/window_streamer.hpp"

#include <winsock2.h>
#include <windows.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <string>
#include <thread>

#define CHECK(cond) do { \
    if (!(cond)) { \
        std::cerr << "CHECK FAILED at line " << __LINE__ << ": " #cond "\n"; \
        return 1; \
    } \
} while (0)

namespace fs = std::filesystem;
using namespace std::chrono_literals;

int main() {
    if (!wsm::runtime::ssh_tools_available()) {
        std::cout << "note: no OpenSSH client on this PC; hermit_streamer_stop_tests skipped\n";
        return 0;
    }
    WSADATA wsa{};
    CHECK(WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
    const SOCKET silent = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    CHECK(silent != INVALID_SOCKET);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    CHECK(bind(silent, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
    int len = sizeof(addr);
    CHECK(getsockname(silent, reinterpret_cast<sockaddr*>(&addr), &len) == 0);
    CHECK(listen(silent, 8) == 0);   // the backlog accepts the TCP connections; no banner is ever sent

    const fs::path root_path = fs::temp_directory_path() / ("hermit-streamer-stop-" + std::to_string(GetCurrentProcessId()));
    const std::string root = root_path.string();
    const std::string toml = wsm::runtime::runtime_vm_toml_path(root, wsm::runtime::active_instance(root));
    fs::create_directories(fs::path(toml).parent_path());
    std::ofstream(toml) << "[network]\nssh_port = " << ntohs(addr.sin_port) << "\n";
    CHECK(wsm::runtime::runtime_ssh_port(root) == ntohs(addr.sin_port));

    wsm::compositor::RootlessCompositor compositor;
    {
        wsm::runtime::WindowStreamer streamer(compositor, root);
        // The guest does not answer: quick() waits for its own deadline.
        auto t0 = std::chrono::steady_clock::now();
        CHECK(streamer.quick("true", nullptr, 800) == -1);
        CHECK(std::chrono::steady_clock::now() - t0 >= 700ms);

        // stop() ends a quick() still waiting on the shared shell.
        auto waiting = std::async(std::launch::async, [&] { return streamer.quick("true", nullptr, 25000); });
        std::this_thread::sleep_for(1500ms);   // the shell is started and waits for the guest
        t0 = std::chrono::steady_clock::now();
        streamer.stop();
        CHECK(waiting.wait_for(5s) == std::future_status::ready);
        CHECK(waiting.get() == -1);
        CHECK(std::chrono::steady_clock::now() - t0 < 5s);

        // After stop() no new shell starts: quick() fails at once.
        t0 = std::chrono::steady_clock::now();
        CHECK(streamer.quick("true", nullptr, 5000) == -1);
        CHECK(std::chrono::steady_clock::now() - t0 < 500ms);
    }
    {
        // The root shell (quick_root, 0.3.2) the same way (L-35.1).
        wsm::runtime::WindowStreamer streamer(compositor, root);
        auto waiting = std::async(std::launch::async, [&] { return streamer.quick_root("true", nullptr, 25000); });
        std::this_thread::sleep_for(1500ms);
        auto t0 = std::chrono::steady_clock::now();
        streamer.stop();
        CHECK(waiting.wait_for(5s) == std::future_status::ready);
        CHECK(waiting.get() == -1);
        CHECK(std::chrono::steady_clock::now() - t0 < 5s);
        t0 = std::chrono::steady_clock::now();
        CHECK(streamer.quick_root("true", nullptr, 5000) == -1);
        CHECK(std::chrono::steady_clock::now() - t0 < 500ms);
    }
    closesocket(silent);
    WSACleanup();
    std::error_code ec;
    fs::remove_all(root_path, ec);
    std::cout << "hermit_streamer_stop_tests passed\n";
    return 0;
}
