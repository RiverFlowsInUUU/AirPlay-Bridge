// SPDX-License-Identifier: Apache-2.0
//
// discovery_timing_test.cpp -- mDNS select 分片不得越过 deadline。

#include "discovery_timing.h"

#include <cstdio>

int main() {
    using fxchain::discoverySelectSliceUs;
    int failures = 0;
    int checks = 0;
    auto check = [&](uint64_t got, uint64_t want, const char* why) {
        ++checks;
        if (got != want) {
            ++failures;
            std::printf("      FAIL  %s: got %llu, want %llu\n", why,
                        static_cast<unsigned long long>(got),
                        static_cast<unsigned long long>(want));
        }
    };

    check(discoverySelectSliceUs(0, 250), 200000, "首片最多 200ms");
    check(discoverySelectSliceUs(200, 250), 50000, "末片只等剩余 50ms");
    check(discoverySelectSliceUs(0, 150), 150000, "短预算不抬到 200ms");
    check(discoverySelectSliceUs(0, 1000), 200000, "长预算仍分片");
    check(discoverySelectSliceUs(250, 250), 0, "deadline 等点不等待");
    check(discoverySelectSliceUs(300, 250), 0, "越过 deadline 不等待");
    check(discoverySelectSliceUs(100, 250, 20), 20000, "自定义分片上限生效");

    std::printf("\n结果: %d/%d 通过，%d 失败\n",
                checks - failures, checks, failures);
    return failures ? 1 : 0;
}
