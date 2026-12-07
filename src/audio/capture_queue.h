// SPDX-License-Identifier: Apache-2.0
//
// capture_queue.h -- 带峰值代际的采集音频队列（纯逻辑，可单测）。

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <vector>

namespace fxchain {

class CaptureQueue {
public:
    explicit CaptureQueue(size_t maxSamples = 44100 * 2 * 2)
        : maxSamples_(maxSamples) {}

    void append(uint64_t peakEpoch, const std::vector<int16_t>& samples) {
        std::lock_guard<std::mutex> lk(mutex_);
        blocks_.push_back(QueuedBlock{peakEpoch, samples, 0});
        samples_ += samples.size();
        while (samples_ > maxSamples_ && !blocks_.empty()) {
            auto& front = blocks_.front();
            const size_t avail = front.samples.size() - front.offset;
            const size_t drop = (std::min)(samples_ - maxSamples_, avail);
            samples_ -= drop;
            if (drop == avail) {
                blocks_.pop_front();
            } else {
                // ★ 只推进偏移，不做 erase。
                //
                //   原实现在这里 erase 队首的一段 —— vector 前段删除意味着
                //   整块 memmove。回压时每来一块都要挪一次，48kHz 立体声下
                //   就是每秒几十次、每次几千字节的搬运，而且是在持锁状态下。
                //   记录 offset 后收益是 O(1)，且队列里其余块完全不动。
                front.offset += drop;
            }
        }
    }

    bool frontEpoch(uint64_t& epoch) const {
        std::lock_guard<std::mutex> lk(mutex_);
        if (blocks_.empty()) return false;
        epoch = blocks_.front().peakEpoch;
        return true;
    }

    size_t framesForEpoch(uint64_t epoch) const {
        std::lock_guard<std::mutex> lk(mutex_);
        size_t samples = 0;
        for (const auto& block : blocks_) {
            if (block.peakEpoch != epoch) break;
            samples += block.samples.size() - block.offset;
        }
        return samples / 2;
    }

    // 只消费队列头部连续属于 epoch 的段，绝不跨代际混音。
    size_t consumeEpoch(uint64_t epoch, size_t maxSamples,
                        std::vector<int32_t>& dst, size_t dstOffset) {
        std::lock_guard<std::mutex> lk(mutex_);
        size_t consumed = 0;
        while (consumed < maxSamples && !blocks_.empty() &&
               blocks_.front().peakEpoch == epoch) {
            auto& front = blocks_.front();
            const size_t avail = front.samples.size() - front.offset;
            if (avail == 0) { blocks_.pop_front(); continue; }
            const size_t takeN = (std::min)(maxSamples - consumed, avail);
            for (size_t i = 0; i < takeN; ++i)
                dst[dstOffset + consumed + i] += front.samples[front.offset + i];
            consumed += takeN;
            samples_ -= takeN;
            front.offset += takeN;
            if (front.offset >= front.samples.size()) blocks_.pop_front();
        }
        return consumed;
    }

    void clear() {
        std::lock_guard<std::mutex> lk(mutex_);
        blocks_.clear();
        samples_ = 0;
    }

private:
    struct QueuedBlock {
        uint64_t peakEpoch = 0;
        std::vector<int16_t> samples;
        // 已被丢弃/消费掉的前缀长度。用它代替 erase，队首回收变成 O(1)。
        size_t offset = 0;
    };

    mutable std::mutex mutex_;
    std::deque<QueuedBlock> blocks_;
    size_t samples_ = 0;
    size_t maxSamples_ = 0;
};

} // namespace fxchain
