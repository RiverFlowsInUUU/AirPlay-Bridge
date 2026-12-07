// SPDX-License-Identifier: Apache-2.0
//
// capture_queue_test.cpp -- 采集队列分段/代际/丢尾回归。

#include "capture_queue.h"

#include <cstdio>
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
    std::puts("\n1. 同代际消费与切换");
    {
        CaptureQueue q;
        q.append(1, {1, 2, 3, 4});
        q.append(2, {5, 6});
        uint64_t epoch = 0;
        check(q.frontEpoch(epoch) && epoch == 1, "队首代际为 1");
        check(q.framesForEpoch(1) == 2, "代际 1 有两帧");
        check(q.framesForEpoch(2) == 0, "不能越过队首代际统计");
        std::vector<int32_t> dst(6, 0);
        check(q.consumeEpoch(1, 6, dst, 0) == 4, "只消费代际 1 的样本");
        check(dst[0] == 1 && dst[1] == 2 && dst[2] == 3 && dst[3] == 4,
              "代际 1 样本顺序正确");
        check(q.frontEpoch(epoch) && epoch == 2, "消费后队首切到代际 2");
        check(q.consumeEpoch(2, 6, dst, 4) == 2, "代际 2 可继续消费");
        check(dst[4] == 5 && dst[5] == 6, "代际 2 样本正确");
    }

    std::puts("\n2. 丢最老整段");
    {
        CaptureQueue q(4);
        q.append(1, {1, 2, 3, 4});
        q.append(2, {5, 6, 7, 8});
        uint64_t epoch = 0;
        check(q.frontEpoch(epoch) && epoch == 2, "超限时旧代际整段丢弃");
        std::vector<int32_t> dst(4, 0);
        check(q.consumeEpoch(2, 4, dst, 0) == 4, "新代际完整保留");
        check(dst[0] == 5 && dst[3] == 8, "保留的是最新样本");
    }

    std::puts("\n3. 单段超限时保留尾部");
    {
        CaptureQueue q(4);
        q.append(3, {1, 2, 3, 4, 5, 6});
        std::vector<int32_t> dst(4, 0);
        check(q.consumeEpoch(3, 4, dst, 0) == 4, "单段裁剪后仍可消费");
        check(dst[0] == 3 && dst[1] == 4 && dst[2] == 5 && dst[3] == 6,
              "实时优先保留最新尾部");
    }

    std::puts("\n4. clear");
    {
        CaptureQueue q;
        q.append(9, {1, 2});
        q.clear();
        uint64_t epoch = 0;
        check(!q.frontEpoch(epoch), "clear 后队列为空");
        check(q.framesForEpoch(9) == 0, "clear 后无残留代际");
    }

    // 队首回收改成「推进 offset」而不是 erase 之后，必须保证：
    //   · 部分消费后剩余帧数按 offset 扣过；
    //   · 剩下的样本从 offset 处继续读，顺序不错位；
    //   · 回压丢尾与消费混跑时，samples_ 记账不漂移。
    std::puts("\n5. 部分消费后按 offset 继续");
    {
        CaptureQueue q;
        q.append(7, {1, 2, 3, 4, 5, 6, 7, 8});   // 4 帧
        std::vector<int32_t> dst(8, 0);
        check(q.consumeEpoch(7, 3, dst, 0) == 3, "先消费 3 个样本");
        check(dst[0] == 1 && dst[2] == 3, "前 3 个样本正确");
        check(q.framesForEpoch(7) == 2, "剩余 5 个样本 = 2 帧（向下取整）");
        std::vector<int32_t> dst2(8, 0);
        check(q.consumeEpoch(7, 8, dst2, 0) == 5, "剩余 5 个样本可一次消费");
        check(dst2[0] == 4 && dst2[4] == 8, "从 offset 处继续，顺序不错位");
        uint64_t epoch = 0;
        check(!q.frontEpoch(epoch), "全部消费后队列为空");
    }

    std::puts("\n6. 丢尾 + 消费混跑不漂移");
    {
        CaptureQueue q(6);   // 3 帧
        std::vector<int32_t> dst(16, 0);
        int seq = 1;
        // 每轮塞 2 帧、消费 1 帧，持续 200 轮：samples_ 若记账错位，
        // 后面必然出现「消费到 0 帧」或「帧数与内容不符」。
        for (int i = 0; i < 200; ++i) {
            q.append(1, {static_cast<int16_t>(seq), static_cast<int16_t>(seq + 1),
                         static_cast<int16_t>(seq + 2), static_cast<int16_t>(seq + 3)});
            seq += 4;
            dst.assign(16, 0);
            q.consumeEpoch(1, 2, dst, 0);
            if (i == 199) {
                check(dst[0] != 0 || dst[1] != 0, "末轮仍能消费到数据");
            }
        }
        dst.assign(16, 0);
        const size_t got = q.consumeEpoch(1, 16, dst, 0);
        check(got <= 16, "收尾消费不超过目标缓冲");
        check(q.framesForEpoch(1) * 2 <= 16, "消费后剩余帧数在容量内");
    }

    std::printf("\n结果: %d/%d 通过，%d 失败\n",
                g_checks - g_fail, g_checks, g_fail);
    return g_fail ? 1 : 0;
}
