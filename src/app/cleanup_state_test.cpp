// SPDX-License-Identifier: Apache-2.0
//
// cleanup_state_test.cpp -- 模态快速回滚/完整收尾状态机回归。

#include "cleanup_state.h"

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

    CleanupState state;
    check(!state.pending() && !state.tryQuick() && !state.consumeFull(),
          "初始状态无收尾");
    state.request();
    check(state.pending(), "request 后 pending");
    check(state.tryQuick(), "首次模态心跳可快速回滚");
    for (int i = 0; i < 100; ++i) check(!state.tryQuick(), "快速回滚只尝试一次");
    state.request();
    check(!state.tryQuick(), "重复失败回调不重置快速尝试");
    check(state.pending(), "快速尝试后完整收尾仍 pending");
    check(state.consumeFull(), "主循环完整收尾恰好一次");
    check(!state.consumeFull() && !state.pending(), "完整收尾后不重复");

    state.request();
    check(state.tryQuick(), "新一轮失败可重新快速回滚");
    state.reset();
    check(!state.pending() && !state.tryQuick(), "teardown reset 清状态");

    std::printf("\n结果: %d/%d 通过，%d 失败\n",
                checks - failures, checks, failures);
    return failures ? 1 : 0;
}
