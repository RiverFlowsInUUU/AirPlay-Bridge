// SPDX-License-Identifier: Apache-2.0
//
// config_store.h -- 极简 JSON 配置读写（记忆上次选择的设备、音量、黑名单）。
//
// 刻意不引第三方 JSON 库：只处理我们这个固定结构，手写解析足够且没有依赖。

#pragma once

#include <string>
#include <vector>

namespace fxchain {

struct BridgeConfig {
    // 本机自己的设备标识（形如 02:AB:CD:EF:01:23）。首次运行生成后固定。
    // 每台机器必须不同 —— 写死的话接收端会把所有装了本程序的电脑
    // 当成同一台设备，两台同时连会互相顶掉。
    std::string deviceId;          // 本机自身标识，每台唯一，首次运行生成
    std::string lastDeviceId;      // 上次连接的 deviceid（MAC），优先于 IP
    std::string lastDeviceName;    // 显示名
    std::string lastHost;          // 上次的 IP（deviceid 找不到时的回退）
    int         volume = 45;
    // 端到端延迟（毫秒）。不同网络/设备能承受的最小值不同，
    // 所以做成可调档位，由用户自己找到不爆音的那一档。
    int         latencyMs = 200;   // 见 airplay_bridge.cpp 里 kLatencyLevels 的说明：实测的推荐值
    // 重采样品质 0-100（0=关，1-100 连续映射到抽头数 4..32）。
    // 采集端的设备通常是 48kHz，而 AirPlay 流固定 44.1kHz ——
    // 这个值决定怎么转。默认 100（最高）。
    //
    // 注意：老版本用的是 0-3 的 quality 字段，加载时会自动换算。
    int         qualityLevel = 100;
    // 接管模式：记录切到虚拟声卡之前的默认播放设备名。
    // 正常退出时会清空；如果程序崩了，启动时看到它非空就说明
    // 上次是异常退出，需要自动切回去，否则用户会以为电脑没声音了。
    std::string preCaptureDevice;
    // 接管前三角色端点快照。mask: bit0=eConsole, bit1=eMultimedia, bit2=eCommunications。
    // 平铺存储避免手写 JSON 数组的转义/ schema 问题；旧配置缺这些字段时 mask=0，
    // 继续用 preCaptureDevice 名字恢复。preCaptureDevice 始终保留 eConsole 原名供旧版回退。
    std::string preCaptureConsoleId;
    std::string preCaptureMultimediaId;
    std::string preCaptureCommunicationsId;
    int         preCaptureDeviceMask = 0;
    bool        autoReconnect = true;
    bool        hideAppleTV = true;    // 列表里静默 Apple TV，只显示 HomePod
    // 无声音时待机：连续无声音若干秒就断开与接收端的连接，
    // 让 HomePod 屏幕熄灭；一旦再听到声音立刻重连。
    bool        standbyEnabled = true;
    // 静音判定时长，单位十分之一秒（50 = 5.0 秒）。
    // 档位 5 / 10 / 15 / 20 / 30 / 60 / 120 / 300 秒；滑块连续 0-300 秒，
    // 0 = 关掉这个功能。
    // （原来这里写「范围固定在 5.0-10.0 秒」，是早期只有 5/10 两档时的说明，
    //   后来加了 15/20 和「0 = 关」，注释没跟上；2026-11-06 加到 5 分钟时
    //   一并改正。改档位表必须回来改这一行 —— 它和 kStandbyLevels 是同一件事。）
    int         standbyTenths = 50;    // 默认 5 秒
    std::vector<std::string> ignoredDeviceIds;   // 用户手动忽略的设备
    // 首次运行引导是否已经做过。
    // 只做一次 —— 每次启动都问用户"要不要开机自启"是骚扰。
    bool        askedAutoStart = false;
    // 连接成功时静音电脑自己的输出端点，断开时恢复。
    //
    // 实测确认：WASAPI loopback 采的是端点静音**之前**的信号（静音前后
    // 采集峰值 11678 vs 11653，几乎不变），所以静音不会掐掉自己的音源。
    //
    // 只在「没有走虚拟声卡接管」时生效 —— 接管时默认端点已经被切到虚拟设备，
    // 用户本来就听不到，再静音它没有意义。
    bool        muteLocalOnConnect = true;
    // 指定采集哪一个音频端点（设备 id）。空 = 跟随系统默认输出设备。
    std::string captureDeviceId;
    // 「连接时静音电脑扬声器」是否由我们置上的。
    //
    // 和 preCaptureDevice 同一个用途：落盘记录，这样即使程序被强杀
    // （退出兜底没跑到），下次启动也能看出「上次我们把端点静音了、
    // 但没来得及恢复」并把它还回去。否则用户会以为电脑没声音了。
    bool        localMutedByUs = false;
    // 静音那一刻记下的端点 id（IMMDevice::GetId，UTF-8）。
    //
    // ★ 恢复要按 id 找回，不能认「当时的默认端点」：会话中途默认设备
    //   漂移（用户手切 / 拔出自动迁移）后，默认已不是静音时那个 ——
    //   按默认恢复会把恢复打在别的端点上（原来那个永久静着，新默认上
    //   用户自己的静音反而被打开）。见 sysvolume.h 的配对说明。
    //   空 = 旧版本配置（按 id 记录之前静的音），恢复退回默认端点。
    //   （2026-10-24 二次全面复审 N3）
    std::string localMutedEndpointId;
    // 界面语言："en" / "zh"。默认英文 —— 仓库面向英文用户。
    // 未知值一律按 "en" 处理（见 i18n::fromConfigValue）。
    std::string language = "en";
};

inline bool hasPreCaptureRecovery(const BridgeConfig& c) {
    return !c.preCaptureDevice.empty() || c.preCaptureDeviceMask != 0;
}

inline void clearPreCaptureRecovery(BridgeConfig& c) {
    c.preCaptureDevice.clear();
    c.preCaptureConsoleId.clear();
    c.preCaptureMultimediaId.clear();
    c.preCaptureCommunicationsId.clear();
    c.preCaptureDeviceMask = 0;
}

// 静音待机是否真的启用。
//
// 两个条件缺一不可：开关打开，且时长大于 0。
//
// **时长为 0 时绝不能参与「静音超过 N 秒」的判断** —— 那个条件恒成立，
// 连上就立刻断，然后在待机/唤醒之间反复振荡。
// 所以 0 在语义上就是「关闭」，菜单里显示成关闭、和「关闭」那一项共用一个勾。
inline bool standbyActiveConfig(const BridgeConfig& c) {
    return c.standbyEnabled && c.standbyTenths > 0;
}

// 运行时数据目录（%LOCALAPPDATA%\\AirPlayBridge\\），不存在则创建。
std::string appDataDir();

// 默认配置路径
std::string defaultConfigPath();

// saveConfig 失败时的通知钩子。
//
// 为什么需要它：saveConfig 有 29 个调用点，**全都忽略返回值** ——
// 一旦写盘失败（路径不可用、磁盘满）就是完全静默的，用户只会看到
// 「设置改了没用」。主程序注册这个钩子落一条日志。
//（2026-10-18 外部审查指出「29 个调用点全忽略返回值本身是风险放大器」。）
using ConfigSaveFailHook = void (*)();
void setConfigSaveFailHook(ConfigSaveFailHook fn);

// saveConfig 成功时的通知钩子。
//
// 失败提示必须能撤回：磁盘满 → 用户清出空间 → 保存恢复；没有这条的话，
// 托盘上「设置无法保存」会一直挂到进程退出，与事实相反。
using ConfigSaveOkHook = void (*)();
void setConfigSaveOkHook(ConfigSaveOkHook fn);

// 「从 .bak 恢复成功、但写回主文件失败」时的通知钩子。
//
// 为什么要单独一个而不是复用上面那个：
//   两者的用户含义完全不同 ——
//     · saveFail：设置改了存不住
//     · 这个：这一次启动是好的（内存里已恢复），但**下次启动还会坏**
//   日志里必须能分辨。否则将来有人报「主文件还是坏的」，
//   只有一条笼统的"保存失败"根本对不上。
//
// 为什么需要钩子而不是直接打日志：config_store 里没有 logLine，
// 它是 airplay_bridge.cpp 的静态函数。钩子让主程序决定文案。
// （2026-10-24 遗留清单第 1 条）
using ConfigRecoverFailHook = void (*)();
void setConfigRecoverFailHook(ConfigRecoverFailHook fn);

// 恢复**成功**时的钩子：主文件坏了，但用 .bak 顶上并把主文件修好了。
//
// 和上面那个失败钩子成对。为什么成功也要通知：用户改过设置、某次写坏、
// 启动后从备份恢复 —— 设置会退回到「上一次成功保存」的状态。如果界面和
// 日志都不吭声，用户只会觉得「程序自己把我的设置改了」。
// config_store 里同样没有 logLine，所以还是走钩子。
using ConfigRecoveredHook = void (*)();
void setConfigRecoveredHook(ConfigRecoveredHook fn);

bool loadConfig(const std::string& path, BridgeConfig& out);
bool saveConfig(const std::string& path, const BridgeConfig& cfg);

// 供外部复用的最小 JSON 取值（很笨但够用）
std::string jsonGetString(const std::string& json, const std::string& key);
long long   jsonGetInt(const std::string& json, const std::string& key, long long def);
bool        jsonGetBool(const std::string& json, const std::string& key, bool def);

} // namespace fxchain
