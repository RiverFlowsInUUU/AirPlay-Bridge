// SPDX-License-Identifier: Apache-2.0
//
// drain_gate_test.cpp -- WASAPI 缓冲排空代际回归。

#include "drain_gate.h"

#include <cstdio>

using namespace fxchain;

int main() {
    int failures = 0;
    auto check = [&](bool condition, const char* why) {
        if (!condition) {
            ++failures;
            std::printf("      FAIL  %s\n", why);
        }
    };

    DrainGate gate;
    check(!gate.needsDrain(), "初始无需排空");
    gate.request(1);
    check(gate.needsDrain(), "discard 后要求排空设备缓冲");
    gate.markDrained(1);
    check(!gate.needsDrain(), "完成一次排空");

    gate.request(3);
    gate.markDrained(2);
    check(gate.needsDrain(), "旧完成标记不能覆盖更新的 discard");
    gate.markDrained(3);
    check(!gate.needsDrain(), "最新代际排空后结束");

    gate.request(5);
    gate.request(4);
    gate.markDrained(5);
    check(!gate.needsDrain(), "乱序旧请求不能复活已排空代际");

    std::printf("\n结果: %d/6 通过，%d 失败\n", 6 - failures, failures);
    return failures ? 1 : 0;
}
