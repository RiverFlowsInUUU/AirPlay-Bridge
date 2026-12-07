// SPDX-License-Identifier: Apache-2.0
//
// loop_tick_test.cpp -- 主循环节拍选择的回归。

#include "loop_tick.h"

#include <cstdio>

using namespace fxchain;

int main() {
    int failures = 0;
    int checks = 0;
    auto check = [&](bool condition, const char* why) {
        ++checks;
        if (!condition) {
            ++failures;
            std::printf("      FAIL  %s\n", why);
        }
    };

    check(loopTickMs(true) == 8, "推流时按 pacer 节拍 8ms");
    check(loopTickMs(false) == 20, "空闲时降到 20ms");
    check(loopTickMs(true) != loopTickMs(false), "两种状态节拍必须不同");
    check(loopTickMs(true) < loopTickMs(false), "推流必须比空闲更密");
    check(LoopTick::kStreamingMs == 8 && LoopTick::kIdleMs == 20,
          "常量与契约一致");
    // 推流节拍不能被改成大于 8 —— 那会重新引入发包空窗。
    check(LoopTick::kStreamingMs <= 8, "推流节拍不得大于 8ms");

    std::printf("\n结果: %d/%d 通过，%d 失败\n",
                checks - failures, checks, failures);
    return failures ? 1 : 0;
}
