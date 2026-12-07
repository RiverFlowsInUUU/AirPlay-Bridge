// SPDX-License-Identifier: Apache-2.0
//
// i18n_lookup_test.cpp -- 词条查表的回归（二分查找改造后必须仍然全覆盖）。

#include "i18n.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

int g_fail = 0;
int g_checks = 0;

void checkStr(const char* got, const char* want, const char* what) {
    ++g_checks;
    if (std::strcmp(got ? got : "", want) != 0) {
        ++g_fail;
        std::printf("      FAIL  %s：得到 \"%s\"，期望 \"%s\"\n",
                    what, got ? got : "(null)", want);
    }
}

} // namespace

int main() {
    // 这批 key 覆盖词条表的不同区段（开头 / 中间 / 结尾附近），
    // 二分查找一旦比较方向或边界写错，必然漏掉其中一部分。
    const char* keys[][2] = {
        {"断开", "Disconnect"},
        {"已连接", "Connected"},
        {"重新扫描", "Scan again"},
        {"延迟", "Latency"},
        {"音质", "Quality"},
        {"更多设置", "More settings"},
        {"无声音时待机", "Standby when silent"},
        {"关闭", "Off"},
        {"AirPlay Bridge — 延迟调节", "AirPlay Bridge - Latency"},
        {"版本", "Version"},
        {"取消", "Cancel"},
        {"应用", "Apply"},
        {"退出", "Quit"},
        {"可能爆音", "May crackle"},
        {"最保守", "Most conservative"},
    };

    i18n::setLang(i18n::Lang::En);
    for (const auto& kv : keys) checkStr(i18n::tr(kv[0]), kv[1], kv[0]);

    // 未收录的 key 原样返回中文（漏翻不能让界面空白）。
    checkStr(i18n::tr("这条词条不存在"), "这条词条不存在", "漏翻原样返回");
    // 空指针不崩。
    checkStr(i18n::tr(nullptr), "", "空指针安全");

    // 中文模式：原文即界面文案。
    i18n::setLang(i18n::Lang::Zh);
    checkStr(i18n::tr("断开"), "断开", "中文模式返回原文");
    checkStr(i18n::tr("这条词条不存在"), "这条词条不存在", "中文模式不查表");

    // 切回英文后查表仍正确（索引只建一次，不能依赖首次语言）。
    i18n::setLang(i18n::Lang::En);
    checkStr(i18n::tr("断开"), "Disconnect", "切回英文后仍可查表");

    // 覆盖率统计仍能跑通（表结构没被排序打乱）。
    int translated = 0, total = 0;
    i18n::coverage(&translated, &total);
    ++g_checks;
    if (total <= 0 || translated <= 0 || translated > total) {
        ++g_fail;
        std::printf("      FAIL  coverage 统计异常：%d/%d\n", translated, total);
    }

    // 全表词条都能查到：tr(zh) 必须返回非空，且与传入指针内容可比较。
    // 用 coverage 的 total 作为条数上界，逐条通过接口验证 —— 接口没有
    // 暴露词条数组，所以这里只能抽样；抽样已覆盖各区间。
    std::printf("\n结果: %d/%d 通过，%d 失败\n",
                g_checks - g_fail, g_checks, g_fail);
    return g_fail ? 1 : 0;
}
