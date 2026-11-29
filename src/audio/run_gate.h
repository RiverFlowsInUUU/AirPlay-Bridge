// SPDX-License-Identifier: Apache-2.0
//
// run_gate.h -- 采集 run/stop 的单一原子状态机。

#pragma once

#include <atomic>

namespace fxchain {

// 把“正在运行”和“已请求停止”合并成一个原子状态，消除
// check running/stopRequested -> store running=true 之间的竞态窗口。
class RunGate {
public:
    bool tryStart() {
        State expected = State::Idle;
        return state_.compare_exchange_strong(expected, State::Running,
                                              std::memory_order_acq_rel);
    }

    void requestStop() {
        state_.store(State::StopRequested, std::memory_order_release);
    }

    bool isRunning() const {
        return state_.load(std::memory_order_acquire) == State::Running;
    }

    // 只在没有 worker 运行、准备重新 open() 时调用。
    void reset() {
        state_.store(State::Idle, std::memory_order_release);
    }

private:
    enum class State { Idle, Running, StopRequested };
    std::atomic<State> state_{State::Idle};
};

} // namespace fxchain
