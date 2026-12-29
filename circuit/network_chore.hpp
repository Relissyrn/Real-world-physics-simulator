// =============================================================================
//  circuit/network_chore.hpp  -  a run of a neural network on another core of this PC
// =============================================================================
#pragma once

#include "network.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <new>
#include <thread>

namespace ckt {

inline Tensor copyOf(const Tensor& t) {
    Tensor r = t;
    if (t) r.all = std::make_shared<std::string>(*t.all);
    return r;
}
inline void attempt(const Network& net, Run& r, Network::Memory& memory, NetworkFault& fault) {
    try {
        net.run(r, &memory);
    } catch (const NetworkFault& f) {
        fault = f;
    } catch (const Trouble& t) {
        fault = {t.text, 1};
    } catch (const std::bad_alloc&) {
        fault = {"bad allocation", 1};
    } catch (const std::exception& e) {
        fault = {e.what(), 1};
    }
}
class Chore {
public:
    Chore(std::shared_ptr<const Network> n, Run r, Network::Memory m) : net(std::move(n)), run(std::move(r)), memory(std::move(m)), thread_([this] { work(); }) {}
    ~Chore() { stop_ = true, thread_.join(); }  // (it stops after the layer that it is at)
    Chore(const Chore&) = delete;
    Chore& operator=(const Chore&) = delete;
    double since() const { return std::chrono::duration<double>(std::chrono::steady_clock::now() - began_).count(); }  // s, that it has begun
    bool done(double seconds) {  // waits for it, but no longer than that
        const auto until = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
        if (seconds > 0.1) {
            std::unique_lock<std::mutex> lock(mutex_);
            over_.wait_until(lock, until, [this] { return done_.load(); });
        }
        // Windows would let a short wait last until its clock ticks, and that may be 16 ms later: a picture of the window.
        while (!done_ && std::chrono::steady_clock::now() < until) std::this_thread::yield();
        return done_;
    }
    const std::shared_ptr<const Network> net;
    Run                                  run;
    Network::Memory                      memory;
    NetworkFault                         fault{"", 0};  // code 0: there is none
    double                               took = 0.0;    // s of this PC, once it is done

private:
    void work() {
        run.stop = &stop_;
        attempt(*net, run, memory, fault);
        took = since();
        const std::lock_guard<std::mutex> lock(mutex_);
        done_ = true;
        over_.notify_all();
    }
    const std::chrono::steady_clock::time_point began_ = std::chrono::steady_clock::now();
    std::atomic<bool>       stop_{false}, done_{false};
    std::mutex              mutex_;
    std::condition_variable over_;
    std::thread             thread_;  // (the last one: it needs all the others)
};

}  // namespace ckt
