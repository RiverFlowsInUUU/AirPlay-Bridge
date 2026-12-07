// SPDX-License-Identifier: Apache-2.0
//
// duration_text_test.cpp -- 时长文本的边界回归。

#include "duration_text.h"

#include <cstdio>
#include <string>

using namespace fxchain;

int main() {
    int failures = 0;
    int checks = 0;
    auto checkStr = [&](const std::string& got, const char* want, const char* why) {
        ++checks;
        if (got != want) {
            ++failures;
            std::printf("      FAIL  %s：得到 \"%s\"，期望 \"%s\"\n",
                        why, got.c_str(), want);
        }
    };

    // 秒段：一位小数
    checkStr(durationText(0), "0.0 秒", "零");
    checkStr(durationText(12300), "12.3 秒", "12.3 秒");
    checkStr(durationText(59900), "59.9 秒", "59.9 秒（秒段上界）");
    // 跨到分钟段：60 秒整
    checkStr(durationText(60000), "1 分 00 秒", "60 秒 → 1 分 00 秒");
    checkStr(durationText(125400), "2 分 05 秒", "125.4 秒 → 2 分 05 秒");
    checkStr(durationText(3599000), "59 分 59 秒", "59 分 59 秒（分段落点）");
    // 跨到小时段
    checkStr(durationText(3600000), "1 时 00 分", "1 小时整");
    checkStr(durationText(29371400), "8 时 09 分", "8 小时 9 分");
    // 负数按 0 处理（时钟异常时不要让日志出现负数）
    checkStr(durationText(-5000), "0.0 秒", "负数夹到 0");

    std::printf("\n结果: %d/%d 通过，%d 失败\n",
                checks - failures, checks, failures);
    return failures ? 1 : 0;
}
