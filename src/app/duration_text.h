// SPDX-License-Identifier: Apache-2.0
//
// duration_text.h -- 把毫秒时长写成人能读的文本（纯函数，可单测）。
//
// 为什么单独抽：会话摘要原来直接用 msToSecsText()，它只输出「125.3」这种秒数
// ——跑了一晚上的会话在日志里是「29371.4 秒」，谁都要停下来换算。
// 这里按量级切换单位：
//   < 60 秒      -> "12.3 秒"
//   < 1 小时     -> "2 分 05 秒"
//   >= 1 小时    -> "8 时 09 分"
//
// 分钟/小时段里的秒与分都补两位（"05 秒"），这样多行日志竖着看能对齐。

#pragma once

#include <cstdio>
#include <string>

namespace fxchain {

inline std::string durationText(long long ms) {
    if (ms < 0) ms = 0;
    const long long totalSec = ms / 1000;
    if (totalSec < 60) {
        // 一位小数，便于看「刚连上就断」这类短会话
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%lld.%lld 秒",
                      totalSec, (ms % 1000) / 100);
        return std::string(buf);
    }
    const long long totalMin = totalSec / 60;
    if (totalMin < 60) {
        char buf[48];
        std::snprintf(buf, sizeof(buf), "%lld 分 %02lld 秒",
                      totalMin, totalSec % 60);
        return std::string(buf);
    }
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%lld 时 %02lld 分",
                  totalMin / 60, totalMin % 60);
    return std::string(buf);
}

} // namespace fxchain
