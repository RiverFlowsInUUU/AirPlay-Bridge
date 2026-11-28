// SPDX-License-Identifier: Apache-2.0
//
// oneshot_args.h -- 单实例检测的「一次性工具参数」判定（纯函数，可单测）。
//
// ★ 只接受 CommandLineToArgvW 切好的参数数组，逐项精确比较。
//   绝不能退回 wcsstr(整条命令行, "--fix-firewall") 的子串匹配：
//   安装路径/其他参数值只要含这几个字，普通启动就会被误判成工具调用，
//   跳过单实例检测，两个实例同时抢接收端。
//   （2026-11-28 外部审查 P2-7）

#pragma once

#include <cwchar>

namespace fxchain {

inline bool isOneShotToolArgIn(int argc, wchar_t** argv) {
    static const wchar_t* kTools[] = {
        L"--fix-firewall",
        L"--clean-firewall-rules",
        L"--uninstall-cleanup",
        L"--audio-devices",
        // ⚠️ 不要加 --console。它不是一次性工具参数 —— 会起引擎去连接收端，
        // 放进来就等于允许两个实例同时抢同一个接收端。
    };
    for (int i = 0; i < argc; ++i) {
        if (!argv[i]) continue;
        for (const wchar_t* t : kTools) {
            if (wcscmp(argv[i], t) == 0) return true;
        }
    }
    return false;
}

} // namespace fxchain
