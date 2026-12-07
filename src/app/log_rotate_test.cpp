// SPDX-License-Identifier: Apache-2.0
//
// log_rotate_test.cpp -- 日志轮转节流与「截断后作废缓存」的回归。

#include "log_rotate.h"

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

    LogRotateGate g;
    check(g.due(1000), "首次必须量一次");
    check(!g.settle(1000, false), "不超限不截断");
    check(!g.due(1000), "刚量过不再量");
    check(!g.due(2999), "窗口内不重复量");
    check(g.due(3000), "超过 2 秒窗口后重新量");
    check(!g.settle(3000, false), "仍不截断");

    // 关键不变量：判定要截断后，缓存必须作废。
    check(g.settle(3100, true), "超限时本次截断");
    check(g.due(3100), "截断后缓存作废，下一次必须重新量");
    check(!g.settle(3200, false), "截断后文件变小，下一轮不截断");
    check(!g.due(3200), "重新量过之后恢复节流");
    check(!g.due(5199), "窗口边界内不重复量");
    check(g.due(5200), "满 2 秒后再次量");

    // 连续超限也不能在窗口内反复截断（每次截断都伴随一次「重新量」，
    // 此时文件已变小，正常路径不会再判超限；这里验证状态机本身不粘连）。
    LogRotateGate h;
    h.settle(0, false);
    check(h.settle(5000, true), "第一次超限");
    check(h.due(5000), "作废后可立即重测");
    check(!h.settle(5001, false), "重测发现不超限");

    std::printf("\n结果: %d/%d 通过，%d 失败\n",
                checks - failures, checks, failures);
    return failures ? 1 : 0;
}
