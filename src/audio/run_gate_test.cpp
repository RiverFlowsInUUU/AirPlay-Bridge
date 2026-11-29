// SPDX-License-Identifier: Apache-2.0
//
// run_gate_test.cpp -- run/stop 原子状态机回归测试。

#include "run_gate.h"

#include <atomic>
#include <cstdio>
#include <thread>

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
    std::puts("\n1. 基本状态转换");
    {
        RunGate gate;
        check(gate.tryStart(), "Idle -> Running");
        check(gate.isRunning(), "Running 可被观察");
        check(!gate.tryStart(), "Running 时不能重复启动");
        gate.requestStop();
        check(!gate.isRunning(), "StopRequested 后不是 Running");
        check(!gate.tryStart(), "StopRequested 未 reset 前不能重启");
        gate.reset();
        check(gate.tryStart(), "reset 后可以重新启动");
    }

    std::puts("\n2. start/stop 并发最终必为 StopRequested");
    for (int i = 0; i < 2000; ++i) {
        RunGate gate;
        std::atomic<bool> go{false};
        std::thread starter([&] {
            while (!go.load(std::memory_order_acquire)) {}
            gate.tryStart();
        });
        std::thread stopper([&] {
            while (!go.load(std::memory_order_acquire)) {}
            gate.requestStop();
        });
        go.store(true, std::memory_order_release);
        starter.join();
        stopper.join();
        check(!gate.isRunning(), "并发 start/stop 后不能残留 Running");
        check(!gate.tryStart(), "并发 stop 后必须保持 StopRequested");
    }

    std::printf("\n结果: %d/%d 通过，%d 失败\n",
                g_checks - g_fail, g_checks, g_fail);
    return g_fail ? 1 : 0;
}
