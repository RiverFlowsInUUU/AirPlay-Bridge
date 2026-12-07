// SPDX-License-Identifier: Apache-2.0
//
// log_stamp.h -- 日志行首的时间戳（纯函数，可单测）。
//
// 为什么带日期：日志按 30 天 / 512KB 轮转，里面**跨天**是常态。
// 只有 HH:MM:SS 时，用户贴来的日志里「23:58 那条」和「00:03 那条」
// 谁在前全靠猜；排查「昨天晚上那次爆音」根本对不上号。
//
// 格式固定成 `YYYY-MM-DD HH:MM:SS`（定宽、无本地化）：
//   · 定宽便于肉眼对齐，也便于以后写脚本按列切；
//   · 无本地化（不用「2026年12月7日」）——日志是给人看也给机器看的，
//     本地化格式在跨语言环境下会漂。

#pragma once

#include <cstdio>
#include <string>

namespace fxchain {

inline std::string logStampText(unsigned year, unsigned month, unsigned day,
                                unsigned hour, unsigned minute, unsigned second) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04u-%02u-%02u %02u:%02u:%02u",
                  year, month, day, hour, minute, second);
    return std::string(buf);
}

} // namespace fxchain
