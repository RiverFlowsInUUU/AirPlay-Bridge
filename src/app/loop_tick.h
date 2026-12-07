// SPDX-License-Identifier: Apache-2.0
//
// loop_tick.h -- 主循环节拍的纯计算（可单测）。
//
// 为什么分两种节拍：
//   推流时 pacer 的设计节拍是 8ms —— 主循环必须按这个粒度驱动 tick，
//   否则每批发包之间会留空窗，接收端缓冲浅时会爆音。
//   但**没在推流**时（断开、待机、连不上）没有任何 pacer 要喂，8ms
//   空转纯属浪费：125 次/秒 × 每秒都在跑，笔记本上能明显看出耗电。
//   这里把「按状态选节拍」抽成纯函数，好测也好看。

#pragma once

namespace fxchain {

struct LoopTick {
    static constexpr int kStreamingMs = 8;   // 与 RAOP pacer 同节拍
    static constexpr int kIdleMs      = 20;  // 不推流时的空转节拍
};

// streaming = 当前是否有会话在跑（决定要不要喂 pacer）。
inline int loopTickMs(bool streaming) {
    return streaming ? LoopTick::kStreamingMs : LoopTick::kIdleMs;
}

} // namespace fxchain
