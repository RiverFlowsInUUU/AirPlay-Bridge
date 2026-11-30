// SPDX-License-Identifier: Apache-2.0
//
// discovery_timing.h -- mDNS 查询 deadline 的纯计算辅助函数。

#pragma once

#include <algorithm>
#include <cstdint>

namespace fxchain {

// 返回本次 select 可等待的微秒数；deadline 已到或越过时返回 0。
// 每片最多 maxSliceMs，且绝不超过 deadline 的剩余预算。
inline uint64_t discoverySelectSliceUs(uint64_t now, uint64_t deadline,
                                       uint64_t maxSliceMs = 200) {
    if (now >= deadline) return 0;
    const uint64_t remainingMs = deadline - now;
    return (std::min)(remainingMs, maxSliceMs) * 1000ULL;
}

} // namespace fxchain
