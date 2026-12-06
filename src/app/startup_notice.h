// SPDX-License-Identifier: Apache-2.0
//
// startup_notice.h -- 启动阶段多条提示合并成一条气泡（纯逻辑，可单测）。
//
// 为什么要合并：开机自启时静音自愈、首次连接、缺虚拟声卡等提示可能同时满足，
// 右下角一次弹三个通知，既吵又互相遮挡。这里把它们排队，只在「已连接」
// 或超过宽限期时合并弹一次。

#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace fxchain {

class StartupNotice {
public:
    static constexpr size_t kMaxPending = 4;

    // 排队一条提示；完全相同的不重复排队，超过上限丢弃后续。
    void add(std::string msg, long long nowMs) {
        if (msg.empty()) return;
        for (const auto& m : pending_)
            if (m == msg) return;
        if (pending_.size() >= kMaxPending) return;
        if (firstAtMs_ < 0) firstAtMs_ = nowMs;
        pending_.push_back(std::move(msg));
    }

    bool empty() const { return pending_.empty(); }
    size_t size() const { return pending_.size(); }

    // 该不该弹：已连接立即弹；否则排队超过宽限期也弹，避免没连上时
    // 提示被永久吞掉。
    bool due(bool connected, long long nowMs, long long graceMs = 10000) const {
        if (pending_.empty()) return false;
        if (connected) return true;
        if (firstAtMs_ < 0) return false;
        return nowMs - firstAtMs_ >= graceMs;
    }

    // 取走合并后的文本（换行分隔）并清空。
    std::string take() {
        std::string out;
        for (const auto& m : pending_) {
            if (!out.empty()) out += '\n';
            out += m;
        }
        pending_.clear();
        firstAtMs_ = -1;
        return out;
    }

private:
    std::vector<std::string> pending_;
    long long firstAtMs_ = -1;
};

// 自动气泡节流：冷却期内的自动提示不再弹，由调用方改走 tooltip/日志。
// 启动时「已连接」聚合气泡之后，静音建议等后到的提示不再连弹第二个。
class BalloonThrottle {
public:
    bool due(long long nowMs, long long cooldownMs = 60000) {
        if (lastMs_ >= 0 && nowMs - lastMs_ < cooldownMs) return false;
        lastMs_ = nowMs;
        return true;
    }

private:
    long long lastMs_ = -1;
};

} // namespace fxchain
