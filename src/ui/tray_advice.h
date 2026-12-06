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

    // 同 key 覆盖；超过上限时丢弃新 key。
    void set(const std::string& key, std::string text) {
        if (text.empty()) return;
        for (auto& line : lines_) {
            if (line.first == key) { line.second = std::move(text); return; }
        }
        if (lines_.size() >= kMaxLines) return;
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
        size_t used = codePoints(base);
        if (used >= maxChars) return base;
        std::string out = base;
        for (const auto& line : lines_) {
            const size_t indent = codePoints(kIndent);
            if (used + 1 + indent >= maxChars) break;   // 至少还要留 1 个字符
            const size_t budget = maxChars - used - 1 - indent;
            std::string text = line.second;
            if (codePoints(text) > budget) text = truncateCodePoints(text, budget);
            out += '\n';
            out += kIndent;
            out += text;
            used += 1 + indent + codePoints(text);
        }
        return out;
    }

private:
    // 提示行的缩进：两个全角空格，让 tooltip 的提示块与状态行有层次感。
    static constexpr const char* kIndent = "\xE3\x80\x80\xE3\x80\x80";

    static size_t codePoints(const std::string& s) {
        size_t n = 0;
        for (const char c : s)
            if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) ++n;
        return n;
    }

    static std::string truncateCodePoints(const std::string& s, size_t maxCp) {
        if (maxCp == 0) return {};
        if (maxCp <= 1) return "…";
        size_t n = 0, i = 0;
        while (i < s.size() && n < maxCp - 1) {
            ++i;
            while (i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) ++i;
            ++n;
        }
        return s.substr(0, i) + "…";
    }

    std::vector<std::pair<std::string, std::string>> lines_;
};

} // namespace fxchain
