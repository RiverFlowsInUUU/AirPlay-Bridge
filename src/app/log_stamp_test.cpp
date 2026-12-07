// SPDX-License-Identifier: Apache-2.0
//
// log_stamp_test.cpp -- 日志时间戳格式回归（定宽、补零、带日期）。

#include "log_stamp.h"

#include <cstdio>
#include <cstring>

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

    // 常规时间
    checkStr(logStampText(2026, 12, 7, 20, 33, 25), "2026-12-07 20:33:25",
             "常规时间");
    // 全部个位数时要补零（日志对齐靠的就是这个）
    checkStr(logStampText(2026, 1, 2, 3, 4, 5), "2026-01-02 03:04:05",
             "个位数补零");
    // 午夜 / 正午边界
    checkStr(logStampText(2026, 12, 7, 0, 0, 0), "2026-12-07 00:00:00",
             "午夜");
    checkStr(logStampText(2026, 12, 7, 23, 59, 59), "2026-12-07 23:59:59",
             "当天最后一秒");
    // 定宽：任何取值下都必须是 19 个字符
    const std::string a = logStampText(1, 1, 1, 1, 1, 1);
    ++checks;
    if (a.size() != 19) {
        ++failures;
        std::printf("      FAIL  定宽：长度 %zu，期望 19（\"%s\"）\n",
                    a.size(), a.c_str());
    }
    checkStr(a, "0001-01-01 01:01:01", "最小年份也补到 4 位");

    std::printf("\n结果: %d/%d 通过，%d 失败\n",
                checks - failures, checks, failures);
    return failures ? 1 : 0;
}
