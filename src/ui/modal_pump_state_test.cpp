// SPDX-License-Identifier: Apache-2.0
//
// modal_pump_state_test.cpp -- 模态心跳状态机回归。

#include "modal_pump_state.h"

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

    ModalPumpState state;
    int arms = 0;
    int disarms = 0;
    auto arm = [&] { ++arms; return true; };
    auto disarm = [&] { ++disarms; };

    check(!state.timerActive() && state.depth() == 0, "初始无 timer/depth");
    check(state.begin(arm, disarm), "首次 begin 成功");
    check(state.timerActive() && state.depth() == 1 && arms == 1, "首次建立 timer");
    check(state.begin(arm, disarm), "嵌套 begin 成功");
    check(state.depth() == 2 && arms == 1, "嵌套不重复 SetTimer");
    state.end(disarm);
    check(state.depth() == 1 && state.timerActive() && disarms == 0, "内层结束保留 timer");
    state.end(disarm);
    check(state.depth() == 0 && !state.timerActive() && disarms == 1, "最外层结束 KillTimer");
    state.end(disarm);
    check(disarms == 1, "额外 end 不重复 KillTimer");

    auto failArm = [&] { ++arms; return false; };
    check(!state.begin(failArm, disarm), "SetTimer 失败返回 false");
    check(state.depth() == 0 && !state.timerActive(), "SetTimer 失败不污染 depth/timer");
    check(state.begin(arm, disarm), "失败后下一轮可重试");
    state.reset(disarm);
    check(state.depth() == 0 && !state.timerActive() && disarms == 2, "destroy reset 清状态");
    state.reset(disarm);
    check(disarms == 2, "重复 reset 不重复 KillTimer");

    std::printf("\n结果: %d/%d 通过，%d 失败\n",
                checks - failures, checks, failures);
    return failures ? 1 : 0;
}
