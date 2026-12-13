// Detached helpers that use their owner (WindowStreamer's raise and place workers): destroying
// the owner waits for them, so none runs on freed memory. The wait is bounded: past it the
// process reports the helpers still running and ends, rather than free memory they use.
#include "wsm/background_work.hpp"

#include <windows.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <memory>
#include <thread>

#define CHECK(cond) do { \
    if (!(cond)) { \
        std::cerr << "CHECK FAILED at line " << __LINE__ << ": " #cond "\n"; \
        return 1; \
    } \
} while (0)

namespace {
struct Owner {
    int value = 7;
    wsm::runtime::BackgroundWork work;   // last member: destroyed first
};
} // namespace

// Child mode: two helpers that never return, an owner with a 200 ms bound. Reaching the end of
// this function means the owner was freed under running helpers.
int stuck_child(const char* report) {
    {
        wsm::runtime::BackgroundWork work(std::chrono::milliseconds(200),
                                          [report](size_t left) { std::ofstream(report) << left; });
        for (int i = 0; i < 2; ++i) work.run([] { Sleep(INFINITE); });
    }
    return 0;
}

int main(int argc, char** argv) {
    using namespace std::chrono_literals;
    if (argc == 3 && std::string(argv[1]) == "--stuck") return stuck_child(argv[2]);
    // Helpers that never return: destruction reports them and ends the process after its bound.
    {
        wchar_t self[32768]{};
        GetModuleFileNameW(nullptr, self, 32768);
        const std::wstring report = (std::filesystem::temp_directory_path() / ("hermit-bg-stuck-" + std::to_string(GetCurrentProcessId()) + ".txt")).wstring();
        DeleteFileW(report.c_str());
        std::wstring cmd = L"\"" + std::wstring(self) + L"\" --stuck \"" + report + L"\"";
        STARTUPINFOW si{}; si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        CHECK(CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi));
        const bool ended = WaitForSingleObject(pi.hProcess, 15000) == WAIT_OBJECT_0;
        if (!ended) TerminateProcess(pi.hProcess, 1);
        DWORD code = 0;
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        CHECK(ended);
        CHECK(code == static_cast<DWORD>(wsm::runtime::BackgroundWork::kStuckExitCode));
        std::string left;
        { std::ifstream in(report); std::getline(in, left); }
        DeleteFileW(report.c_str());
        CHECK(left == "2");
    }
    // A helper still running when its owner is destroyed (shutdown during a guest raise).
    {
        std::atomic<bool> started{false}, finished{false};
        std::atomic<int> seen{0};
        auto owner = std::make_unique<Owner>();
        owner->work.run([&, o = owner.get()] {
            started = true;
            std::this_thread::sleep_for(300ms);   // a slow guest command
            seen = o->value;
            finished = true;
        });
        while (!started) std::this_thread::yield();
        owner.reset();
        CHECK(finished);
        CHECK(seen == 7);
    }
    // A helper that queues another one (the raise worker draining its queue), and several at once.
    {
        std::atomic<int> done{0};
        auto owner = std::make_unique<Owner>();
        for (int i = 0; i < 4; ++i)
            owner->work.run([&, o = owner.get()] {
                std::this_thread::sleep_for(50ms);
                o->work.run([&] { std::this_thread::sleep_for(100ms); ++done; });
                ++done;
            });
        owner.reset();
        CHECK(done == 8);
    }
    // No helper: destruction does not wait.
    {
        const auto t0 = std::chrono::steady_clock::now();
        { Owner idle; }
        CHECK(std::chrono::steady_clock::now() - t0 < 1s);
    }
    std::cout << "hermit_background_work_tests passed\n";
    return 0;
}
