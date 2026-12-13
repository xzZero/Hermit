#pragma once
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>

namespace wsm::runtime {
// Detached helper threads whose work uses their owner (they capture `this`). Make it the owner's
// last member: it is destroyed first and waits until every helper has returned, so none runs on
// a destroyed owner. A helper may start more helpers. The wait has no time bound on purpose
// (a timeout would bring the use after free back): helpers must end once the owner is stopped.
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
        idle_.wait(lk, [this] { return count_ == 0; });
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
