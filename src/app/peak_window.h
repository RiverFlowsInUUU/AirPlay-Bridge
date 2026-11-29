// SPDX-License-Identifier: Apache-2.0
//
// peak_window.h -- 跨线程峰值窗口，reset 不会接收旧窗口的在途更新。

#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <utility>

namespace fxchain {

class PeakWindow {
public:
    // 调用方在取出采集数据的同一临界区内取代际；reset/exchange 后代际变化，
    // 已取走但尚未发布的旧回调会被丢弃。
    std::uint64_t beginUpdate() const {
        return generation_.load(std::memory_order_acquire);
    }

    template <typename OnAccepted>
    bool publishAccepted(std::uint64_t generation, int peak, OnAccepted&& onAccepted) {
        std::lock_guard<std::mutex> lk(mutex_);
        if (generation != generation_.load(std::memory_order_relaxed)) return false;
        maxPeak_ = (std::max)(maxPeak_, peak);
        // 与 reset/exchange 同一 mutex：接受后代际不会在回调 store 前变化。
        std::forward<OnAccepted>(onAccepted)();
        return true;
    }

    bool publish(std::uint64_t generation, int peak) {
        return publishAccepted(generation, peak, [] {});
    }

    int exchange() {
        std::lock_guard<std::mutex> lk(mutex_);
        const int value = maxPeak_;
        maxPeak_ = 0;
        generation_.fetch_add(1, std::memory_order_release);
        return value;
    }

    void reset() {
        std::lock_guard<std::mutex> lk(mutex_);
        maxPeak_ = 0;
        generation_.fetch_add(1, std::memory_order_release);
    }

private:
    std::mutex mutex_;
    int maxPeak_ = 0;
    std::atomic<std::uint64_t> generation_{0};
};

} // namespace fxchain
