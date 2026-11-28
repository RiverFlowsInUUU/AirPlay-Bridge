// SPDX-License-Identifier: Apache-2.0
//
// oneshot_args.h 的回归测试。
//
// 钉死一个静默故障：安装路径/参数值里含 "--fix-firewall" 字样时，
// 普通启动被误判成一次性工具调用，跳过单实例检测 ——
// 两个实例同时连 HomePod，互相踢，用户只听到声音反复断。

#include "oneshot_args.h"

#include <cstdio>

using namespace fxchain;

namespace {

int g_fail = 0;
int g_checks = 0;

void check(bool got, bool want, const char* why) {
    ++g_checks;
    if (got != want) {
        ++g_fail;
        std::printf("      FAIL  %s（实际 %s，期望 %s）\n", why,
                    got ? "true" : "false", want ? "true" : "false");
    }
}

}  // namespace

int main() {
    std::printf("\n1. 真正的工具参数 -> 豁免\n");
    {
        wchar_t a0[] = L"AirPlayBridge.exe";
        wchar_t a1[] = L"--fix-firewall";
        wchar_t* argv[] = {a0, a1};
        check(isOneShotToolArgIn(2, argv), true, "--fix-firewall");
    }
    {
        wchar_t a0[] = L"AirPlayBridge.exe";
        wchar_t a1[] = L"--audio-devices";
        wchar_t* argv[] = {a0, a1};
        check(isOneShotToolArgIn(2, argv), true, "--audio-devices");
    }

    std::printf("\n2. ★ exe 路径含工具名子串 -> 不豁免（原 wcsstr 的误判）\n");
    {
        // 模拟 CommandLineToArgvW 切出的 argv[0] 是带目录的完整路径。
        wchar_t a0[] = L"C:\\--fix-firewall\\AirPlayBridge.exe";
        wchar_t* argv[] = {a0};
        check(isOneShotToolArgIn(1, argv), false, "路径含 --fix-firewall");
    }
    {
        wchar_t a0[] = L"C:\\AirPlayBridge.exe";
        wchar_t a1[] = L"--volume=--fix-firewall";  // 单个参数里含工具名子串
        wchar_t* argv[] = {a0, a1};
        check(isOneShotToolArgIn(2, argv), false, "参数值含 --fix-firewall");
    }
    {
        wchar_t a0[] = L"--fix-firewall-test.exe";   // 前缀相同但不是同一参数
        wchar_t* argv[] = {a0};
        check(isOneShotToolArgIn(1, argv), false, "前缀相同");
    }

    std::printf("\n3. 普通启动 / --console -> 不豁免\n");
    {
        wchar_t a0[] = L"AirPlayBridge.exe";
        wchar_t* argv[] = {a0};
        check(isOneShotToolArgIn(1, argv), false, "无参数");
    }
    {
        wchar_t a0[] = L"AirPlayBridge.exe";
        wchar_t a1[] = L"--console";
        wchar_t* argv[] = {a0, a1};
        check(isOneShotToolArgIn(2, argv), false, "--console 不得加入");
    }
    {
        wchar_t a0[] = L"AirPlayBridge.exe";
        wchar_t a1[] = L"192.168.1.50";
        wchar_t* argv[] = {a0, a1};
        check(isOneShotToolArgIn(2, argv), false, "直连 IP");
    }

    std::printf("\n4. argc=0 / 空指针不崩\n");
    {
        wchar_t* argv[] = {nullptr};
        check(isOneShotToolArgIn(0, argv), false, "argc=0");
        check(isOneShotToolArgIn(1, argv), false, "argv[0] 为空");
    }

    std::printf("\n结果: %d/%d 通过，%d 失败\n", g_checks - g_fail, g_checks, g_fail);
    return g_fail ? 1 : 0;
}
