// SPDX-License-Identifier: Apache-2.0
//
// update_url_test.cpp -- 更新检查回退路径的纯逻辑回归。

#include "update_url.h"

#include <cstdio>

using namespace fxchain;

int main() {
    int failures = 0;
    int checks = 0;
    auto check = [&](bool condition, const char* why) {
        ++checks;
        if (!condition) {
            ++failures;
            std::printf("      FAIL  %s\n", why);
        }
    };
    auto checkStr = [&](const std::string& got, const std::string& want, const char* why) {
        ++checks;
        if (got != want) {
            ++failures;
            std::printf("      FAIL  %s：得到 \"%s\"，期望 \"%s\"\n",
                        why, got.c_str(), want.c_str());
        }
    };

    checkStr(parseLatestTagFromLocation(
                 "https://github.com/RiverFlowsInUUU/AirPlay-Bridge/releases/tag/v1.5.78"),
             "v1.5.78", "标准 Location 解析");
    checkStr(parseLatestTagFromLocation(
                 "https://github.com/RiverFlowsInUUU/AirPlay-Bridge/releases/tag/v1.5.78/"),
             "v1.5.78", "尾部斜杠去掉");
    checkStr(parseLatestTagFromLocation(
                 "https://github.com/RiverFlowsInUUU/AirPlay-Bridge/releases/tag/v1.5.78?x=1"),
             "v1.5.78", "查询串截掉");
    checkStr(parseLatestTagFromLocation(
                 "https://github.com/other/repo/releases/tag/v9"),
             "", "别的仓库不认");
    checkStr(parseLatestTagFromLocation(""), "", "空串不认");
    checkStr(parseLatestTagFromLocation("/relative/path"), "", "相对路径不认");

    checkStr(releasePageUrl("v1.5.78"),
             "https://github.com/RiverFlowsInUUU/AirPlay-Bridge/releases/tag/v1.5.78",
             "由 tag 拼发布页");
    checkStr(releasePageUrl(""), "", "空 tag 不拼 URL");

    std::printf("\n结果: %d/%d 通过，%d 失败\n",
                checks - failures, checks, failures);
    return failures ? 1 : 0;
}
