// SPDX-License-Identifier: Apache-2.0
//
// tray_advice_test.cpp -- tooltip 附加提示的去重/上限/预算回归。

#include "tray_advice.h"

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
    auto checkStr = [&](const std::string& got, const std::string& want, const char* why) {
        ++checks;
        if (got != want) {
            ++failures;
            std::printf("      FAIL  %s：得到 \"%s\"，期望 \"%s\"\n",
                        why, got.c_str(), want.c_str());
        }
    };

    TrayAdvice a;
    checkStr(a.appendTo("状态", 128), "状态", "空提示不改状态");

    a.set("cable", "未检测到虚拟声卡");
    a.set("mute", "电脑输出曾静音");
    checkStr(a.appendTo("状态", 128),
             "状态\n　　未检测到虚拟声卡\n　　电脑输出曾静音",
             "提示行带全角缩进");

    a.set("cable", "未检测到虚拟声卡（已更新）");
    check(a.size() == 2, "同 key 覆盖不新增");
    checkStr(a.appendTo("状态", 128),
             "状态\n　　未检测到虚拟声卡（已更新）\n　　电脑输出曾静音",
             "覆盖后内容更新");

    a.clear("cable");
    checkStr(a.appendTo("状态", 128), "状态\n　　电脑输出曾静音", "按 key 清除");

    a.set("x1", "1");
    a.set("x2", "2");
    check(a.size() == 3, "上限三条");
    a.set("x3", "3");
    check(a.size() == 3, "超过上限丢弃新 key");

    a.clearAll();
    check(a.empty() && a.appendTo("状态", 128) == "状态", "清空");

    TrayAdvice budget;
    budget.set("long", "一二三四五六七八九十");
    const std::string out = budget.appendTo("ABCD", 10);
    check(out.rfind("ABCD\n", 0) == 0, "保留状态行");
    check(out.size() > 5 && out.back() != '\n', "预算内输出有效提示");
    checkStr(budget.appendTo("ABCD", 4), "ABCD", "状态占满预算时不追加");

    std::printf("\n结果: %d/%d 通过，%d 失败\n",
                checks - failures, checks, failures);
    return failures ? 1 : 0;
}
