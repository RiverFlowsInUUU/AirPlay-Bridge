// SPDX-License-Identifier: Apache-2.0
//
// peak_window.h -- 跨线程峰值窗口，reset 不会接收旧窗口的在途更新。

#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <mutex>

namespace fxchain {

class PeakWindow {
public:
    // producer 在计算峰值前取代际；reset/exchange 后代际变化，
    // 旧回调即使随后才发布也会被丢弃。
    std::uint64_t beginUpdate() const {
        return generation_.load(std::memory_order_acquire);
    }

    void publish(std::uint64_t generation, int peak) {
        std::lock_guard<std::mutex> lk(mutex_);
        if (generation != generation_.load(std::memory_order_relaxed)) return;
        maxPeak_ = (std::max)(maxPeak_, peak);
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
