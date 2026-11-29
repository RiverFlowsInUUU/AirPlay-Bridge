// SPDX-License-Identifier: Apache-2.0
//
// sysvolume.h -- 读写 Windows 系统播放音量（默认输出设备）。
//
// 用途：连上串流时把电脑自己的扬声器**静音**，这样声音只从接收端出；
// 断开时恢复。
//
// ★ 这里操作的是 **SetMute**，不是"音量调到 0"。
//   本头文件原来写着「音量调 0，音频流照常存在」—— 那是设计意图，
//   不是实现。实际一直是 mute，而这句话把风险盖住了：
//   部分声卡在端点静音后会**停止向环回供数**，环回采不到任何东西，
//   表现为周期性断连（P1-4，修了三轮才闭环）。
//   如果当初注释和实现一致，第一轮就会有人问"静音会不会掐掉音源"。
//   （2026-10-23 外部审查 P3，2026-10-24 改正）
//
//   getSystemVolume / setSystemVolume 是**保留但当前无人调用**的接口：
//   当初设想的"调 0"方案需要它们，改用 mute 后就没有调用方了。
//   留着是因为"音量调 0"仍是那个驱动的备选规避手段（见主循环里
//   撤销静音的日志），不是死代码 —— 但也别以为是现役路径。

#pragma once

#include <string>
#include <vector>

namespace fxchain {

// 读当前系统音量（0.0 - 1.0）。失败返回 -1。
float getSystemVolume();

// 设置系统音量（0.0 - 1.0）。成功返回 true。
bool setSystemVolume(float v);

// 是否处于静音状态
bool isSystemMuted();

// 设置静音
bool setSystemMuted(bool muted);

// ★ 静音端点身份 —— 静音时记下「静的是哪个端点」，恢复时按 id 找回。
//
//   setSystemMuted 操作的是**取的那一刻的默认端点**：会话中途默认设备
//   漂移（用户手切 / 拔出自动迁移）后，断开时的「默认」已不是静音时
//   那个 —— 恢复会打在别人的端点上（原来那个永久静着，新默认上用户
//   自己的静音反而被打开）。配对使用这两个函数就没有错位。
//   （2026-10-24 二次全面复审 N3）

// 当前默认输出端点的 IMMDevice::GetId（UTF-8）。取不到返回空串。
// 在静音成功的那一刻调用、把结果存起来（配置里的 localMutedEndpointId）。
std::string defaultRenderEndpointId();

// 按端点 id 静音 / 取消静音。id 为空 = 退回当时的默认端点（旧行为，
// 兼容旧配置）；指定的端点明确不存在 = 返回 true 且什么都不做
// （端点没了静音状态随之作废，绝不去碰新默认端点上用户的设置）；
// COM/RPC/驱动等其它 GetDevice 失败或 SetMute 真失败返回 false，
// 调用方按既有约定保留标记重试。
bool setSystemMutedOn(bool muted, const std::string& endpointIdUtf8);

// ---- 默认播放设备切换 ----

// 三角色默认端点快照。mask: bit0=eConsole, bit1=eMultimedia, bit2=eCommunications。
// complete=false 表示查询过程中出现 COM/RPC 等未知故障，不能据此执行接管。
struct RenderRoleSnapshot {
    std::string consoleId;
    std::string multimediaId;
    std::string communicationsId;
    unsigned    mask = 0;
    bool        complete = false;
};

RenderRoleSnapshot captureDefaultRenderRoleSnapshot();
bool defaultRenderRolesMatch(const RenderRoleSnapshot& snapshot);
bool restoreDefaultRenderRoles(const RenderRoleSnapshot& snapshot,
                               int attempts = 5, int retryDelayMs = 50);

// 取当前默认播放设备的可读名字
std::string getDefaultRenderDeviceName();
std::vector<std::string> defaultRenderDeviceNamesByRole();
// 旧配置逐角色判断用；known 区分明确不存在与 COM/属性查询失败。
bool getDefaultRenderDeviceNameForRole(int role, std::string& name, bool* known);
// 旧配置名字恢复用：精确名优先，子串候选唯一才返回 ID；歧义返回 false。
bool resolveDefaultRenderDeviceId(const std::string& name, std::string& idUtf8);

// 按设备名切换默认播放设备（三个角色一起切）。优先精确名；没有精确名时，
// 只在子串候选唯一才回退，避免 CABLE Input / CABLE Input (Legacy) 切错。
// 返回 true 表示 eConsole 已确认切到目标；失败时恢复三角色快照。
// rollbackFailed 非空时，若回滚也没完成会置 true，调用方必须保留恢复标记。
bool setDefaultRenderDevice(const std::string& nameSubstring,
                            bool* rollbackFailed = nullptr);

// 列出所有活动输出设备名
std::vector<std::string> listRenderDevices();

// 输出端点列表，返回 (设备 id, 友好名)。
// 菜单要 id（唯一、可持久化），显示要名字 —— 所以两个都要。
// id 取自 IMMDevice::GetId，形如 "{0.0.0.00000000}.{...}"。
std::vector<std::pair<std::string, std::string>> listRenderDevicesWithId();

} // namespace fxchain
