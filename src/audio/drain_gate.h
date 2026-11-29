// SPDX-License-Identifier: Apache-2.0
//
// drain_gate.h -- WASAPI discard 后的设备缓冲排空代际。

#pragma once

#include <atomic>
#include <cstdint>

namespace fxchain {

class DrainGate {
public:
    void request(uint64_t audioEpoch) {
        auto current = target_.load(std::memory_order_relaxed);
        while (audioEpoch > current &&
               !target_.compare_exchange_weak(current, audioEpoch,
                                              std::memory_order_release,
                                              std::memory_order_relaxed)) {
        }
    }

    bool needsDrain() const {
        return target_.load(std::memory_order_acquire) >
               drained_.load(std::memory_order_acquire);
    }

    void markDrained(uint64_t audioEpoch) {
        auto current = drained_.load(std::memory_order_relaxed);
        while (audioEpoch > current &&
               !drained_.compare_exchange_weak(current, audioEpoch,
                                               std::memory_order_release,
                                               std::memory_order_relaxed)) {
        }
    }

private:
    std::atomic<uint64_t> target_{0};
    std::atomic<uint64_t> drained_{0};
};

} // namespace fxchain
