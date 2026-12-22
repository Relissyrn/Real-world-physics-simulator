// =============================================================================
//  rl/parallel.hpp  -  a minimal thread pool for data-parallel loops
// =============================================================================
//  run(n, fn) calls fn(0) ... fn(n - 1) on the pool's threads and the calling
//  thread, and returns when all calls are done. Callers that store results by
//  task index (never by thread) get identical answers with any thread count.
// =============================================================================
#pragma once

#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace rl {

class ThreadPool {
public:
    // `threads` includes the caller: 1 (or less) runs every task on the calling thread.
    explicit ThreadPool(int threads = 1) {
        for (int i = 1; i < threads; ++i) workers_.emplace_back([this] { worker_loop(); });
    }
    ~ThreadPool() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stop_ = true;
        }
        wake_.notify_all();
        for (std::thread& t : workers_) t.join();
    }
    ThreadPool(const ThreadPool&)            = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    int size() const { return static_cast<int>(workers_.size()) + 1; }

    void run(int tasks, const std::function<void(int)>& fn) {
        if (tasks <= 0) return;
        if (workers_.empty() || tasks == 1) {
            for (int i = 0; i < tasks; ++i) fn(i);
            return;
        }
        {
            std::unique_lock<std::mutex> lock(mutex_);
            idle_.wait(lock, [this] { return busy_ == 0; });  // no worker is still leaving the last batch
            fn_      = &fn;
            tasks_   = tasks;
            next_    = 0;
            pending_ = tasks;
            ++generation_;
        }
        wake_.notify_all();
        drain();
        std::unique_lock<std::mutex> lock(mutex_);
        idle_.wait(lock, [this] { return pending_ == 0; });
    }

    // One thread per logical processor.
    static int hardware_threads() {
        const unsigned n = std::thread::hardware_concurrency();
        return n > 0 ? static_cast<int>(n) : 1;
    }

private:
    // Runs tasks until none are left to start.
    void drain() {
        for (;;) {
            int                             index;
            const std::function<void(int)>* fn;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (next_ >= tasks_) return;
                index = next_++;
                fn    = fn_;
            }
            (*fn)(index);
            std::lock_guard<std::mutex> lock(mutex_);
            if (--pending_ == 0) idle_.notify_all();
        }
    }

    void worker_loop() {
        unsigned long long seen = 0;
        for (;;) {
            {
                std::unique_lock<std::mutex> lock(mutex_);
                wake_.wait(lock, [&] { return stop_ || generation_ != seen; });
                if (stop_) return;
                seen = generation_;
                ++busy_;
            }
            drain();
            std::lock_guard<std::mutex> lock(mutex_);
            if (--busy_ == 0) idle_.notify_all();
        }
    }

    std::vector<std::thread>        workers_;
    std::mutex                      mutex_;
    std::condition_variable         wake_, idle_;
    const std::function<void(int)>* fn_         = nullptr;
    int                             tasks_      = 0;
    int                             next_       = 0;
    int                             pending_    = 0;
    int                             busy_       = 0;
    unsigned long long              generation_ = 0;
    bool                            stop_       = false;
};

}  // namespace rl
