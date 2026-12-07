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
    // 到上限后是 FIFO 淘汰最旧的一条，新提示必须能进来 ——
    // 原来「丢弃新的」会让最相关的提示进不来，用户看到过期信息。
    // 此刻最旧的是第 46 行残留的「电脑输出曾静音」，应当被淘汰。
    check(a.size() == 3, "超过上限仍保持三条");
    {
        const std::string merged2 = a.appendTo("", 128);
        check(merged2.find("电脑输出曾静音") == std::string::npos,
              "最旧一条被淘汰");
        check(merged2.find("1") != std::string::npos &&
              merged2.find("2") != std::string::npos &&
              merged2.find("3") != std::string::npos, "后加入的三条都保留");
    }

    a.clearAll();
    check(a.empty() && a.appendTo("状态", 128) == "状态", "清空");

    TrayAdvice budget;
    budget.set("long", "一二三四五六七八九十");
    const std::string out = budget.appendTo("ABCD", 10);
    check(out.rfind("ABCD\n", 0) == 0, "保留状态行");
    check(out.size() > 5 && out.back() != '\n', "预算内输出有效提示");
    checkStr(budget.appendTo("ABCD", 4), "ABCD", "状态占满预算时不追加");

    // 预算按 UTF-16 码元计：emoji（4 字节 UTF-8）占 2 个码元。
    // 若仍按码点算，64 个 emoji 会被当成 64 单位塞进 128 的预算，
    // 实际却是 128 码元 + 换行 = 超限，整段被 Shell_NotifyIcon 截掉。
    {
        const std::string emoji = "\xF0\x9F\x8E\xB5";   // 🎵
        std::string many;
        for (int i = 0; i < 64; ++i) many += emoji;
        TrayAdvice e;
        e.set("emoji", many);
        const std::string got = e.appendTo("S", 40);    // 只剩 38 单位给提示行
        // 必须有省略号：说明按码元预算判超限了
        check(got.find("…") != std::string::npos, "emoji 按码元预算触发截断");
        // 截断结果不能超过 40 个码元（换算成 UTF-8 字节上限 160）
        check(got.size() <= 160, "emoji 截断后不超预算");
    }

    // tooltip 推送去重：内容没变时不该再调 Shell_NotifyIcon（跨进程）。
    check(tooltipNeedsPush("A", "A", false), "未成功推送过时必须推");
    check(!tooltipNeedsPush("A", "A", true), "内容相同时跳过");
    check(tooltipNeedsPush("A", "B", true), "内容变化时推送");

    // 气泡去重：2 秒内完全相同的文本不重复弹；换了文本或过了窗口都要弹。
    check(balloonNeedsShow("A", "", 0, 1000), "首条必弹");
    check(!balloonNeedsShow("A", "A", 1000, 1500), "窗口内同文本不弹");
    check(balloonNeedsShow("B", "A", 1000, 1500), "文本变化要弹");
    check(balloonNeedsShow("A", "A", 1000, 3000), "窗口外同文本再弹");
    check(!balloonNeedsShow("", "A", 1000, 5000), "空文本不弹");

    std::printf("\n结果: %d/%d 通过，%d 失败\n",
                checks - failures, checks, failures);
    return failures ? 1 : 0;
}
