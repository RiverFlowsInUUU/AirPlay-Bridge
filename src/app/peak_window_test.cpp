// SPDX-License-Identifier: Apache-2.0
//
// peak_window_test.cpp -- 峰值窗口代际与并发回归测试。

#include "peak_window.h"

#include <atomic>
#include <cstdio>
#include <thread>
#include <vector>

using namespace fxchain;

namespace {

int g_fail = 0;
int g_checks = 0;

void check(bool condition, const char* why) {
    ++g_checks;
    if (!condition) {
        ++g_fail;
        std::printf("      FAIL  %s\n", why);
    }
}

} // namespace

int main() {
    std::puts("\n1. 基本最大值与 exchange");
    {
        PeakWindow window;
        const auto token = window.beginUpdate();
        check(window.publish(token, 10), "当前代际发布被接受");
        window.publish(token, 30);
        window.publish(token, 20);
        check(window.exchange() == 30, "取窗口最大峰值");
        check(window.exchange() == 0, "exchange 后窗口清零");
    }

    std::puts("\n2. reset/exchange 丢弃旧代际在途更新");
    {
        PeakWindow window;
        const auto oldToken = window.beginUpdate();
        window.publish(oldToken, 100);
        window.reset();
        check(!window.publish(oldToken, 200), "reset 后旧代际发布被拒绝");
        bool acceptedCallback = false;
        check(!window.publishAccepted(oldToken, 300, [&] { acceptedCallback = true; }),
              "旧代际 accepted 回调被拒绝");
        check(!acceptedCallback, "旧代际不得执行 lastLoudMs 等效回调");
        check(window.exchange() == 0, "reset 前旧峰值不能污染新窗口");

        const auto oldToken2 = window.beginUpdate();
        window.publish(oldToken2, 300);
        check(window.exchange() == 300, "当前代际正常发布");
        window.publish(oldToken2, 400);
        check(window.exchange() == 0, "exchange 后旧代际更新被丢弃");
    }

    std::puts("\n3. 并发发布不丢最大值");
    {
        PeakWindow window;
        std::vector<std::thread> threads;
        for (int t = 0; t < 8; ++t) {
            threads.emplace_back([&window, t] {
                for (int i = 1; i <= 1000; ++i) {
                    const auto token = window.beginUpdate();
                    window.publish(token, t * 1000 + i);
                }
            });
        }
        for (auto& thread : threads) thread.join();
        const int peak = window.exchange();
        if (peak != 8000) std::printf("      actual peak = %d\n", peak);
        check(peak == 8000, "并发发布保留全局最大峰值");
    }

    std::printf("\n结果: %d/%d 通过，%d 失败\n",
                g_checks - g_fail, g_checks, g_fail);
    return g_fail ? 1 : 0;
}
