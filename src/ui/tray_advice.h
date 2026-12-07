// SPDX-License-Identifier: Apache-2.0
//
// tray_advice.h -- 托盘 tooltip 里附在状态后面的常驻提示（纯逻辑，可单测）。
//
// 为什么需要：启动时的「未检测到声卡 / 静音相关」提示以前各弹一个气泡，
// 一次开机连弹好几个。气泡只留「已连接」一条，其余信息放这里，随 tooltip
// 一起显示；同 key 覆盖、可单独清除，不会互相顶掉。

#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace fxchain {

class TrayAdvice {
public:
    static constexpr size_t kMaxLines = 3;

    // 同 key 覆盖；到上限时**淘汰最早的一条**，给新提示腾位置。
    //
    // 原来是「满了就丢弃新的」—— 三条旧提示占着槽位时，新出现的、
    // 往往更相关的提示（比如刚检测到声卡缺失）根本进不来，用户看到的
    // 是过期信息。这里改成 FIFO 淘汰，最新的信息一定在。
    void set(const std::string& key, std::string text) {
        if (text.empty()) return;
        for (auto& line : lines_) {
            if (line.first == key) { line.second = std::move(text); return; }
        }
        if (lines_.size() >= kMaxLines) lines_.erase(lines_.begin());
        lines_.emplace_back(key, std::move(text));
    }

    void clear(const std::string& key) {
        for (auto it = lines_.begin(); it != lines_.end(); ++it) {
            if (it->first == key) { lines_.erase(it); return; }
        }
    }

    void clearAll() { lines_.clear(); }
    bool empty() const { return lines_.empty(); }
    size_t size() const { return lines_.size(); }

    // 把提示逐行追加到状态文本后面，整个结果不超过 maxChars 个字符
    // （按码点计，与 szTip 的宽字符预算同量级）。超出时截断该行并加 "…"。
    // 排版：提示行前加全角空格做视觉缩进，跟状态行拉开一档。
    std::string appendTo(const std::string& base, size_t maxChars) const {
        if (lines_.empty()) return base;
        size_t used = wideUnits(base);
        if (used >= maxChars) return base;
        std::string out = base;
        for (const auto& line : lines_) {
            const size_t indent = wideUnits(kIndent);
            if (used + 1 + indent >= maxChars) break;   // 至少还要留 1 个字符
            const size_t budget = maxChars - used - 1 - indent;
            std::string text = line.second;
            if (wideUnits(text) > budget) text = truncateUnits(text, budget);
            out += '\n';
            out += kIndent;
            out += text;
            used += 1 + indent + wideUnits(text);
        }
        return out;
    }

private:
    // 提示行的缩进：两个全角空格，让 tooltip 的提示块与状态行有层次感。
    static constexpr const char* kIndent = "\xE3\x80\x80\xE3\x80\x80";

    // UTF-8 序列长度（1~4）。非法首字节按 1 处理，保证循环一定前进。
    static size_t utf8Len(unsigned char c) {
        if (c < 0x80) return 1;
        if ((c >> 5) == 0x6) return 2;
        if ((c >> 4) == 0xE) return 3;
        if ((c >> 3) == 0x1E) return 4;
        return 1;
    }

    // 预算按 **UTF-16 码元** 计，而不是码点。
    //
    // ★ szTip 的上限是 128 个 wchar_t（Windows 上的 16 位码元），
    //   而 BMP 之外的字符（emoji 等）在 UTF-8 里是 4 字节、在 UTF-16 里
    //   占 **2 个码元**。按码点算会低估预算：一行 100 个 emoji 会算出
    //   100 单位、实际要 200 单位，最后被 Shell_NotifyIcon 整段截掉。
    static size_t wideUnits(const std::string& s) {
        size_t n = 0;
        for (size_t i = 0; i < s.size();) {
            const size_t len = utf8Len(static_cast<unsigned char>(s[i]));
            n += (len == 4) ? 2 : 1;
            i += (len == 0) ? 1 : len;
        }
        return n;
    }

    static std::string truncateUnits(const std::string& s, size_t maxUnits) {
        if (maxUnits == 0) return {};
        if (maxUnits <= 1) return "…";
        size_t n = 0, i = 0;
        while (i < s.size()) {
            const size_t len = utf8Len(static_cast<unsigned char>(s[i]));
            const size_t u = (len == 4) ? 2 : 1;
            if (n + u > maxUnits - 1) break;   // 给省略号留 1 个码元
            n += u;
            i += len;
        }
        return s.substr(0, i) + "…";
    }

    std::vector<std::pair<std::string, std::string>> lines_;
};

// tooltip 是否需要真的推一次 Shell_NotifyIcon。//
// 每次 NIM_MODIFY 都是一次到 Explorer 的跨进程调用。重连抖动时
// onConnected/onStatus 会反复设成同样的文本，内容和当前已显示的一模一样，
// 再推一次纯属浪费 —— 直接跳过。applied=false（还没成功推过）时必须推。
inline bool tooltipNeedsPush(const std::string& next,
                             const std::string& current,
                             bool applied) {
    if (!applied) return true;
    return next != current;
}

// 气泡是否需要真的弹：短时间内**完全相同**的文本不重复弹。
//
// 场景：用户在延迟/音量菜单里连点同一个档位，或重连循环里同一句提示
// 反复触发 —— 右下角会连弹好几个一模一样的通知。窗口取 2 秒：
// 足够吸收手抖连点，又不会把「隔一会儿又真的发生了一次」的提示吞掉。
constexpr std::uint64_t kBalloonDedupMs = 2000;

inline bool balloonNeedsShow(const std::string& text,
                             const std::string& lastText,
                             std::uint64_t lastMs,
                             std::uint64_t nowMs,
                             std::uint64_t windowMs = kBalloonDedupMs) {
    if (text.empty()) return false;
    if (text != lastText) return true;
    return nowMs - lastMs >= windowMs;   // 同文本：窗口外仍然要弹
}

} // namespace fxchain