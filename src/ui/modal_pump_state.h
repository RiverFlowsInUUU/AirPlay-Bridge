// SPDX-License-Identifier: Apache-2.0
//
// modal_pump_state.h -- 托盘模态音频心跳的嵌套/失败/销毁状态机。

#pragma once

namespace fxchain {

class ModalPumpState {
public:
    template <typename Arm, typename Disarm>
    bool begin(Arm&& arm, Disarm&& disarm) {
        if (depth_ == 0) {
            if (!arm()) return false;   // SetTimer 失败不能增加 depth
            timerActive_ = true;
        }
        ++depth_;
        return true;
    }

    template <typename Disarm>
    void end(Disarm&& disarm) {
        if (depth_ == 0) return;
        --depth_;
        if (depth_ == 0 && timerActive_) {
            disarm();
            timerActive_ = false;
        }
    }

    template <typename Disarm>
    void reset(Disarm&& disarm) {
        if (timerActive_) {
            disarm();
            timerActive_ = false;
        }
        depth_ = 0;
    }

    int depth() const { return depth_; }
    bool timerActive() const { return timerActive_; }

private:
    int depth_ = 0;
    bool timerActive_ = false;
};

} // namespace fxchain
