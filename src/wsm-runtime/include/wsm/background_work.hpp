#pragma once
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>

namespace wsm::runtime {
// Detached helper threads whose work uses their owner (they capture `this`). Make it the owner's
// last member: it is destroyed first and waits until every helper has returned, so none runs on
// a destroyed owner. A helper may start more helpers; they must end once the owner is stopped.
// The wait is bounded: past `limit`, on_timeout gets the number still running and the process
// ends with kStuckExitCode. Returning would free the owner under them (a use after free).
class BackgroundWork {
public:
    static constexpr int kStuckExitCode = 70;
    explicit BackgroundWork(std::chrono::milliseconds limit = std::chrono::seconds(60),
                            std::function<void(size_t)> on_timeout = {})
        : limit_(limit), on_timeout_(std::move(on_timeout)) {}
    BackgroundWork(const BackgroundWork&) = delete;
    BackgroundWork& operator=(const BackgroundWork&) = delete;
    ~BackgroundWork() {
        std::unique_lock<std::mutex> lk(mu_);
        if (idle_.wait_for(lk, limit_, [this] { return count_ == 0; })) return;
        const size_t left = count_;
        lk.unlock();
        if (on_timeout_) on_timeout_(left);
        std::fflush(nullptr);
        std::_Exit(kStuckExitCode);   // no destructors or atexit handlers: nothing frees what helpers use
    }
    template <class F> void run(F&& f) {
        {
            std::lock_guard<std::mutex> lk(mu_);
            ++count_;
        }
        try {
            std::thread([this, f = std::forward<F>(f)]() mutable {
                f();
                std::lock_guard<std::mutex> lk(mu_);
                if (--count_ == 0) idle_.notify_all();
            }).detach();
        } catch (...) {
            std::lock_guard<std::mutex> lk(mu_);
            --count_;
            throw;
        }
    }

private:
    std::mutex mu_;
    std::condition_variable idle_;
    size_t count_ = 0;   // helpers not yet returned (mu_)
    std::chrono::milliseconds limit_;
    std::function<void(size_t)> on_timeout_;
};
} // namespace wsm::runtime
