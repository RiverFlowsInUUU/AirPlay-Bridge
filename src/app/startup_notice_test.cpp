// SPDX-License-Identifier: Apache-2.0
//
// startup_notice_test.cpp -- 启动提示合并的边界回归。

#include "startup_notice.h"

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

    StartupNotice n;
    check(n.empty() && !n.due(true, 1000), "初始为空且不弹");

    n.add("A", 1000);
    check(n.size() == 1, "一条入队");
    check(!n.due(false, 1000), "刚入队不立即弹");
    check(!n.due(false, 10999), "宽限期内不弹");
    check(n.due(false, 11000), "超过宽限期弹");
    check(n.due(true, 1000), "已连接立即弹");

    n.add("B", 1000);
    n.add("A", 1000);   // 重复
    check(n.size() == 2, "重复提示不重复排队");
    const std::string merged = n.take();
    check(merged == "A\nB", "合并为换行分隔的一条");
    check(n.empty() && !n.due(true, 2000), "取走后清空");

    for (int i = 0; i < 10; ++i) n.add("M" + std::to_string(i), 5000);
    check(n.size() == StartupNotice::kMaxPending, "超过上限只保留前几条");

    StartupNotice a, b;
    a.add("only-a", 0);
    check(a.size() == 1 && b.empty(), "实例之间互不影响");

    BalloonThrottle throttle;
    check(throttle.due(1000), "第一条气泡允许");
    check(!throttle.due(2000), "冷却期内不再弹");
    check(!throttle.due(60999), "冷却期最后一毫秒仍不弹");
    check(throttle.due(61000), "冷却期满后允许");
    check(throttle.due(70000, 1000), "自定义冷却期生效");

    std::printf("\n结果: %d/%d 通过，%d 失败\n",
                checks - failures, checks, failures);
    return failures ? 1 : 0;
}
