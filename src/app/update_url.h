// SPDX-License-Identifier: Apache-2.0
//
// update_url.h -- 更新检查的纯字符串逻辑（可单测）。
//
// api.github.com 的匿名请求有每小时 60 次的共享配额；用尽后返回 403，
// 「检查更新」就永远失败。github.com 的 releases/latest 重定向不受该配额
// 限制，所以 API 失败时改用它，只需要从 Location 头里取出 tag。

#pragma once

#include <cstddef>
#include <string>

namespace fxchain {

// 从 releases/latest 的 Location 里解析版本 tag。
// 形如 https://github.com/RiverFlowsInUUU/AirPlay-Bridge/releases/tag/v1.5.78
// 不匹配（别的域名/路径、空串）返回空。
inline std::string parseLatestTagFromLocation(const std::string& location) {
    const std::string prefix =
        "https://github.com/RiverFlowsInUUU/AirPlay-Bridge/releases/tag/";
    if (location.rfind(prefix, 0) != 0) return {};
    std::string tag = location.substr(prefix.size());
    const size_t cut = tag.find_first_of("?#");
    if (cut != std::string::npos) tag.resize(cut);
    while (!tag.empty() && tag.back() == '/') tag.pop_back();
    return tag;
}

// 由 tag 拼出用户可以打开的发布页。
inline std::string releasePageUrl(const std::string& tag) {
    if (tag.empty()) return {};
    return "https://github.com/RiverFlowsInUUU/AirPlay-Bridge/releases/tag/" + tag;
}

} // namespace fxchain
