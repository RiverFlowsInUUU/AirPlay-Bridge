// SPDX-License-Identifier: Apache-2.0
//
// log_rotate.h -- 日志轮转检查的节流状态机（纯逻辑，可单测）。
//
// 背景：日志每条都要判断「是否该截断重开」，而判断要读文件大小和修改时间。
// 原来每条都读一次（文件系统往返），启动时连写十几条就是十几次白花。
// 现在节流到每 2 秒最多量一次 —— 但这里有个容易踩的坑：
//
//   **一旦决定截断，必须立刻作废缓存**。否则这个「该截断」的结论会在
//   节流窗口内被反复取用，这期间每条日志都用截断模式打开，边写边清，
//   最后文件里只剩一行。这不是理论问题：第一版实现就写错了。

#pragma once

#include <cstdint>

namespace fxchain {

class LogRotateGate {
public:
    static constexpr std::uint64_t kIntervalMs = 2000;

    // 现在是否该重新量一次文件状态。
    bool due(std::uint64_t nowMs) const {
        return lastCheckMs_ == 0 || nowMs - lastCheckMs_ >= kIntervalMs;
    }

    // 量完之后登记时间；reset 决定本次是否截断。
    //
    // 返回 true = 本次以截断模式打开，并把缓存作废（下次重新量）。
    bool settle(std::uint64_t nowMs, bool needsReset) {
        lastCheckMs_ = nowMs;
        if (!needsReset) return false;
        lastCheckMs_ = 0;   // 作废缓存：避免窗口内反复截断
        return true;
    }

private:
    std::uint64_t lastCheckMs_ = 0;
};

} // namespace fxchain
