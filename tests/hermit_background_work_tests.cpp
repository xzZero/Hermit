// Detached helpers that use their owner (WindowStreamer's raise and place workers): destroying
// the owner waits for them, so none runs on freed memory.
#include "wsm/background_work.hpp"

#include <atomic>
#include <chrono>
#include <iostream>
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

int main() {
    using namespace std::chrono_literals;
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
