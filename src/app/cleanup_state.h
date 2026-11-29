// SPDX-License-Identifier: Apache-2.0
//
// cleanup_state.h -- 失败收尾状态：pending + 模态快速回滚是否已尝试。

#pragma once

#include <atomic>
#include <cstdint>

namespace fxchain {

class CleanupState {
public:
    bool request() {
        auto current = state_.load(std::memory_order_acquire);
        for (;;) {
            if (current & kNeeded) return false;   // 重复失败回调不能重置快速尝试标记
            if (state_.compare_exchange_weak(current, current | kNeeded,
                                             std::memory_order_acq_rel,
                                             std::memory_order_acquire)) {
                return true;
            }
        }
    }

    bool tryQuick() {
        auto current = state_.load(std::memory_order_acquire);
        for (;;) {
            if ((current & kNeeded) == 0 || (current & kQuickTried)) return false;
            if (state_.compare_exchange_weak(current, current | kQuickTried,
                                             std::memory_order_acq_rel,
                                             std::memory_order_acquire)) {
                return true;
            }
        }
    }

    bool consumeFull() {
        auto current = state_.load(std::memory_order_acquire);
        while ((current & kNeeded) != 0) {
            if (state_.compare_exchange_weak(current, 0,
                                             std::memory_order_acq_rel,
                                             std::memory_order_acquire)) {
                return true;
            }
        }
        return false;
    }

    bool pending() const { return (state_.load(std::memory_order_acquire) & kNeeded) != 0; }
    void reset() { state_.store(0, std::memory_order_release); }

private:
    static constexpr std::uint8_t kNeeded = 1;
    static constexpr std::uint8_t kQuickTried = 2;
    std::atomic<std::uint8_t> state_{0};
};

} // namespace fxchain
