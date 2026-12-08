// SPDX-License-Identifier: Apache-2.0
//
// airplay_bridge -- 把 Windows 系统声音实时串流到 AirPlay 2 接收端（HomePod）。
//
// 用法:
//   airplay_bridge                    托盘模式：常驻右下角，右键选设备
//   airplay_bridge --console          命令行模式（带设备列表）
//   airplay_bridge --list             只列出设备后退出
//   airplay_bridge <ip>               直连指定 IP（命令行）
//   airplay_bridge --last             直接重连上次的设备（开机自启用）
//   airplay_bridge --install          注册开机自启
//   airplay_bridge --uninstall        取消开机自启
//   airplay_bridge --fix-firewall     添加防火墙入站规则后退出（内部用，由托盘菜单提权拉起）
//   airplay_bridge --clean-firewall-rules  清理指向旧文件的同名放行规则后退出（内部用）
//
// 架构:
//   WASAPI 环回采集 -> RingBuffer -> RaopSender -> 加密 ALAC -> HomePod
//   托盘/命令行共享同一套引擎逻辑；托盘模式下主循环同时 pump 托盘消息和网络。

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include "discovery.h"
#include "config_store.h"
#include "i18n.h"
#include "version.h"
#include "capture_health.h"
#include "tooltip_text.h"
#include "peak_window.h"
#include "cleanup_state.h"
#include "oneshot_args.h"
#include "update_url.h"
#include "loop_tick.h"
#include "log_rotate.h"
#include "log_stamp.h"
#include "duration_text.h"
#include "capture_watchdog.h"
#include "wasapi_capture.h"
#include "resampler.h"
#include "tray.h"
#include "darkmode.h"
#include "sysvolume.h"
#include "audiodevices.h"
#include "latency_dialog.h"

#include "raop_loop.h"
#include "raop_sender.h"
#include "raop_auth.h"
#include "ring_buffer.h"

#include <windows.h>
#include <shellapi.h>
#include <objbase.h>
#include <avrt.h>
#include <comdef.h>
#include <netfw.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <random>
#include <cstdlib>
#include <cstring>
#include <timeapi.h>   // timeBeginPeriod（播放期间提高时钟精度）
#include <functional>
#include <future>
#include <memory>
#include <algorithm>
#include <string>
#include <thread>
#include <mutex>
#include <winhttp.h>   // 检查更新
#include <vector>

using namespace fxchain;

int main(int argc, char** argv);   // 前置声明（WinMain 要调它）

namespace {

std::atomic<bool> g_stop{false};

// 延迟档位。
//
// 实测能跑通的区间很窄：100ms 上下就够，600ms 那种档位纯属占地方。
// 所以档位收在 120-150ms 这一段 —— 需要更大值的话用下面的"自定义"滑块。
// 用户自己试出"不爆音的最低档"就是最优解。
struct LatencyLevel { int ms; const char* label; };
// ⚠️ 不要往 250ms 以下加档位当默认值。
//
// 端到端延迟决定接收端预先垫多少音频；垫得越少，网络和调度抖动越容易
// 把缓冲掏空（underrun），听感就是爆音。上游源码里写得很明确：
//「调小可以降低延迟，但太小会导致接收端 underrun（爆音）」
// 并注明 0.25s 才是 AP2 的现实下限（shairport-sync 作者给出的约 250ms）。
//
// 此前默认 150ms、还提供 120ms 档 —— 都在下限以下。实测 120ms 爆音明显、
// 150ms 有间歇性爆音，调到 250ms 以上才干净。
// 档位按实测的可靠程度排（维护者耳朵验的）：
//   105ms  零星爆音      —— 实测能接受的底线
//   110ms  基本不爆      —— 低延迟可用区间的起点
//   150ms  完全流畅
//   200ms  很难听到爆音
//   250ms  AP2 的现实下限（shairport-sync 作者给出的约 250ms）—— 推荐值
//
// 当前档位 130/150/200/250/300 是维护者定的：从 130 起步（低于实测 110 的
// 安全区仍有距离，标「可能爆音」），到 300 更稳。滑块允许 100-300 无极，
// 给愿意试更低值的用户留口子，但档位表不再主动推荐 110 以下。
const LatencyLevel kLatencyLevels[] = {
    { 130,  "130ms（最低）" },
    { 150,  "150ms（低延迟）" },
    { 200,  "200ms（平衡）" },
    { 250,  "250ms（推荐）" },
    { 300,  "300ms（更稳）" },
};
constexpr int kLatencyLevelCount = sizeof(kLatencyLevels) / sizeof(kLatencyLevels[0]);

// 音量档位（百分比）。音量可以运行时改，不用重连。
struct VolumeLevel { int pct; const char* label; };
const VolumeLevel kVolumeLevels[] = {
    {  0,   "静音" },
    { 30,  "30%" },
    { 50,  "50%" },
    { 70,  "70%" },
    { 100, "100%" },
};
constexpr int kVolumeLevelCount = sizeof(kVolumeLevels) / sizeof(kVolumeLevels[0]);
constexpr int kVolumeMenuBase = 1200;   // 音量档位菜单 id = base + index

// 音质是 0-100 连续可调的（底层是 sinc 抽头数，4..32）。
// 这几个是快捷预设 —— 实测曲线上的几个拐点，不是为了凑数：
//   5% 约 20dB / 20% 约 30dB / 45% 约 38dB / 70% 到顶 39.5dB
struct QualityLevel { int value; const char* label; };
const QualityLevel kQualityLevels[] = {
    {  0, "快速" },
    { 20, "标准" },
    { 45, "高" },
    { 70, "极高" },
    { 90, "至臻" },
};
constexpr int kQualityLevelCount = sizeof(kQualityLevels) / sizeof(kQualityLevels[0]);
constexpr int kQualityMenuBase = 1300;   // 音质档位菜单 id = base + index
constexpr int kDeviceMenuBase  = 1400;   // 设备列表菜单 id = base + index
constexpr int kLatencyMenuBase = 1100;   // 档位菜单 id = base + index
constexpr int kStandbyMenuBase = 1500;   // 静音待机档位菜单 id = base + index
// 隐藏设备 / 采集端点的子项 id 基址（和设备数量无关，各留 100 个位置）
// 「连接时静音电脑扬声器」用到的状态。
//
// g_mutedByUs     —— 是我们把端点静音了吗（只有自己静音的才负责恢复）
// g_wasMutedBefore —— 静音之前用户本来的状态（他本来就静音的话，断开时别给打开）
// 最近一次扫描的**未过滤**设备列表。
//
// 「选择设备」列表用的是过滤后的结果（被隐藏的不出现）；
// 但「隐藏设备」子菜单必须能看到**全部**，否则被隐藏的设备
// 就再也没有入口可以取消隐藏了 —— 用户会以为它消失了。
// 可选采集端点（设备 id + 友好名）。启动时枚举一次 ——
// 菜单树必须在弹出前一次建好，不能等到展开子菜单时再去枚举 COM。
// 当前生效的采集端点 id（UTF-8）。空 = 跟随系统默认输出设备。
//
// 为什么用全局而不是 Session 成员：Session::start() 每次重连都会被调用，
// 而它的调用点分散在 main 的多个 lambda 里，逐个传参会牵动一大片。
// 配置本身也是全局唯一的，放这里语义上并不别扭。
// 采集端点（UTF-8，空 = 跟随系统默认输出设备）。
//
// ★ 用锁保护：main 线程在「菜单切换采集设备」时写它，而 Session::start()
// （主循环线程）在别处读 c_str() 转宽字符。std::string 赋值会释放旧缓冲，
// 读到的指针就悬空了 —— 而「切设备」和「重连」完全可能同时发生。
static std::mutex g_captureDeviceIdMutex;
std::string g_captureDeviceId;

std::string getCaptureDeviceId() {
    std::lock_guard<std::mutex> lk(g_captureDeviceIdMutex);
    return g_captureDeviceId;
}
void setCaptureDeviceId(const std::string& v) {
    std::lock_guard<std::mutex> lk(g_captureDeviceIdMutex);
    g_captureDeviceId = v;
}

// 当前是否处于「虚拟声卡接管」状态。
//
// 接管时程序会把默认输出设备切到虚拟声卡，系统声音全部流向它 ——
// 这时必须采默认设备（也就是虚拟声卡）才能拿到声音。
// 用户指定的采集端点在这个模式下没有意义，采它会「HomePod 没声音、
// 电脑那边还在出声」（隔离也失效）。所以 start() 里要按这个标志跳过。
std::atomic<bool> g_takeoverActive{false};
// 启动恢复尚未完成时禁止建立新接管快照，避免覆盖旧恢复标记。
std::atomic<bool> g_preCaptureRecoveryPending{false};

std::vector<std::pair<std::string, std::string>> g_captureDevices;
// 采集设备列表是否已枚举过（启动时不枚举，第一次开菜单再装）。
std::atomic<bool> g_captureDevicesLoaded{false};

// 按需枚举一次采集设备（渲染端点）。只在托盘线程调用。
void buildCaptureDeviceListIfNeeded() {
    if (g_captureDevicesLoaded.load()) return;
    g_captureDevices = listRenderDevicesWithId();
    g_captureDevicesLoaded.store(true);
}

std::vector<AirPlayDevice> g_lastScanAll;
std::mutex                 g_lastScanAllMutex;

std::atomic<bool> g_mutedByUs{false};
std::atomic<bool> g_wasMutedBefore{false};
// 本次启动是否发生过「配置损坏 → 从备份恢复」。
// 恢复发生在托盘创建之前（读配置时），那时还没有 tray 可以挂提示，
// 所以先记下来，等图标建好再补给用户看。
std::atomic<bool> g_configRecoveredOnLoad{false};
// 启动时「电脑扬声器恢复静音失败」——托盘还没建好，先记标志再补提示。
std::atomic<bool> g_muteRestoreFailedOnLoad{false};
// 「默认播放设备接管后未能恢复」。
//
// 这件事的用户视角是：电脑突然没声音了，而他不知道是谁干的。
// 失败可能发生在启动恢复（托盘还没建好）或运行中的回滚，所以统一用一个
// 标志：置位 = 有角色还没恢复；回滚成功时清零。主循环据此挂/撤常驻提示。
std::atomic<bool> g_takeoverRestoreFailed{false};
// 配置保存失败（磁盘满 / 目录不可写）。
// saveConfig 的调用点全都忽略返回值，所以只能靠钩子：失败置位、成功清零，
// 主循环据此挂/撤常驻提示。
std::atomic<bool> g_configSaveFailed{false};

constexpr int kHideDeviceMenuBase    = 1600;
constexpr int kCaptureDeviceMenuBase = 1700;

// 无声音时待机的固定档位（内部单位是十分之一秒）。
// 更短的档位（0/1/3 秒）实测体验很差 —— 一停就断，换歌和安静段落都会误触，
// 所以整档砍掉；中间值走「自定义（滑块）」。
//
// 长档位（30 秒以上）是给「一直在播、但内容本身停顿很长」的场景加的：
// 有声书、播客、长视频的章节间隔，20 秒上限会稳定触发断连 —— 每次断连都
// 要重建整个会话（扫描 + 握手 + SETUP），接收端屏幕还会闪一下，
// 用户看到的就是「听久了老是断」。
// 默认值不变（50 = 5 秒），所以现有用户升级后行为完全一样，只是多几个选项。
//
// ★ 单位一律用「秒」，不要写成「1 分钟 / 5 分钟」。
//   滑块的显示单位是秒（内部十分之一秒 ÷ 10），菜单和滑块必须同一套说法：
//   菜单写「5 分钟」而滑块到顶显示「300.0 秒」时，用户从滑块拖到 300 秒，
//   回头看到勾打在「5 分钟」上，只会认为勾错了 —— 两个说法指同一个值，
//   却让人以为菜单没跟上。（2026-11-07 用户就是这样报的，别再改回分钟。）
struct StandbyLevel { int tenths; const char* label; };
const StandbyLevel kStandbyLevels[] = {
    {   50, "5 秒" },
    {  100, "10 秒" },
    {  150, "15 秒" },
    {  200, "20 秒" },
    {  300, "30 秒" },
    {  600, "60 秒" },
    { 1200, "120 秒" },
    { 3000, "300 秒" },
};
constexpr int kStandbyLevelCount = sizeof(kStandbyLevels) / sizeof(kStandbyLevels[0]);

// 十分之一秒 -> 显示文本（50 -> "5 秒"，75 -> "7.5 秒"）。
// 整秒不带小数点，避免菜单里出现"5.0 秒"这种多余的尾巴。
std::string tenthsToSecsText(int tenths) {
    const int whole = tenths / 10;
    const int frac  = tenths % 10;
    if (frac == 0) return std::to_string(whole) + i18n::tr(" 秒");
    return std::to_string(whole) + "." + std::to_string(frac) + i18n::tr(" 秒");
}

// 托盘菜单 ID
enum : int {
    MENU_STATUS    = 100,   // 状态（禁用项，只显示）
    MENU_TOGGLE    = 101,   // 连接 / 断开
    MENU_RESCAN    = 102,   // 重新扫描并选择设备
    MENU_RESCAN_SUB = 113,  // 子菜单里的"重新扫描"
    MENU_AUTOSTART = 103,   // 开机自启开关
    MENU_LATENCY   = 105,   // 延迟档位（子菜单）
    MENU_LATENCY_CUSTOM = 106,   // 自定义延迟（无极滑块）
    MENU_VOLUME   = 107,   // 音量（子菜单）
    MENU_VOLUME_CUSTOM = 108,   // 自定义音量（滑块）
    MENU_QUALITY   = 110,   // 音质（子菜单）
    MENU_QUALITY_CUSTOM = 111,   // 自定义音质（滑块）
    MENU_OPEN_LOG  = 109,   // 日志（打开日志文件夹）
    MENU_STANDBY   = 114,   // 无声音时待机（子菜单）
    MENU_STANDBY_CUSTOM = 115,   // 自定义静音待机（无极滑块）
    MENU_FIX_FIREWALL = 116,   // 连接诊断（一键加入站放行规则）
    MENU_CHECK_UPDATE = 118,   // 检查更新（无独立菜单项；由「关于」落下触发）
    MENU_MUTE_LOCAL = 119,      // 连接时静音电脑扬声器（开关）
    MENU_HIDE_DEVICE = 120,     // 隐藏设备（子菜单）
    MENU_CAPTURE_DEVICE = 121,  // 采集哪一个音频端点（子菜单）
    MENU_DEVICE_GROUP = 122,    // 设备（一级子菜单，含 选择/隐藏/采集 三项）
    MENU_ADVANCED = 123,        // 更多设置（一级子菜单，含诊断/待机/静音/自启/日志）
    MENU_LANGUAGE = 124,        // 语言（子菜单）
    MENU_LANGUAGE_EN = 125,
    MENU_LANGUAGE_ZH = 126,
    MENU_ABOUT     = 117,   // 关于（版本 + 项目主页）
    MENU_QUIT      = 104,   // 退出
};

// 版本号由 CMake 在编译期注入（见 CMakeLists.txt 的
// target_compile_definitions APP_VERSION），值来自 project(... VERSION x.y.z)。
//
// 唯一的版本来源就是 CMakeLists.txt 那一行 —— 源码里不再手写版本号，
// 所以不会再出现"发版忘了改这里"的情况（v1.2.33 就是这样漏掉的）。
// 兜底 0.0.0 只对"脱离 CMake 直接编译"的情况生效。
#ifndef APP_VERSION
#define APP_VERSION "0.0.0"
#endif
constexpr const char* kAppVersion = APP_VERSION;
// 界面上显示的程序名。通知标题、对话框标题都用它 —— 原来这些字符串
// 在十几处各写一遍，改名就得改十几处，漏一处用户就会看到两个名字。
constexpr const char* kAppDisplayName  = "AirPlay Bridge";
constexpr const wchar_t* kAppDisplayNameW = L"AirPlay Bridge";

// 项目主页。「关于」里点一下跳这里。
constexpr const char* kProjectUrl = "https://github.com/RiverFlowsInUUU/AirPlay-Bridge";

// ============================================================
// 检查更新（托盘菜单）
// ============================================================
//
// 为什么不用更省事的办法：项目要单文件、不装运行库，所以不能引 libcurl
// 之类的东西。WinHTTP 是系统自带的，链接 winhttp.lib 就能用，
// 而且原生支持 TLS，正好。
//
// 注意 GitHub API 对没有 User-Agent 的请求会返回 403，必须带上。
constexpr const char* kLatestReleaseApi =
    "https://api.github.com/repos/RiverFlowsInUUU/AirPlay-Bridge/releases/latest";

// 版本比较已抽到 version.h（纯函数，抽出去才能单测）。
// 这里用 using namespace fxchain，所以调用点不用改。

// 检查更新的结果。网络线程填、主线程读 —— 用 mutex + atomic 传递。
enum class UpdateState { Failed, UpToDate, HasNew };
struct UpdateResult {
    UpdateState state = UpdateState::Failed;
    std::string tag;
    std::string url;
    // 失败或回退的原因（写日志用）。空 = 没有额外说明。
    std::string why;
    // API 的 HTTP 状态码：0 = 根本没拿到响应（断网/被拦截）。
    // 弹窗用它区分「你的网」和「GitHub 限流」—— 只说「失败了」等于没说。
    unsigned long httpStatus = 0;
};
struct UpdateChannel {
    std::mutex       mutex;
    UpdateResult     result;
    std::atomic<bool> ready{false};
    // 防连点：检查更新进行中就不再起第二个线程。
    std::atomic<bool> running{false};
};
// 网络线程按值捕获 shared_ptr：即使用户点「关于」后立刻退出，
// 主线程返回时全局 shared_ptr 析构也不会销毁线程仍在使用的状态。
std::shared_ptr<UpdateChannel> g_update = std::make_shared<UpdateChannel>();

// 从 GitHub 的 JSON 里抠出某个字符串字段（够用就行，不引 JSON 库）。
std::string jsonField(const std::string& body, const std::string& key) {
    const std::string pat = std::string(1, '"') + key + std::string(1, '"');
    size_t pos = body.find(pat);
    if (pos == std::string::npos) return "";
    pos = body.find(':', pos + pat.size());
    if (pos == std::string::npos) return "";
    pos = body.find('"', pos);
    if (pos == std::string::npos) return "";
    const size_t end = body.find('"', pos + 1);
    if (end == std::string::npos) return "";
    return body.substr(pos + 1, end - pos - 1);
}

// api.github.com 匿名请求的共享配额（60 次/小时/IP）用尽后回退：
// github.com 的 releases/latest 重定向不受该配额限制，只取 Location 里的 tag。
std::string fetchLatestTagViaRedirect() {
    HINTERNET hS = WinHttpOpen(L"AirPlayBridge/" L"" APP_VERSION,
                               WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                               WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hS) return {};
    WinHttpSetTimeouts(hS, 5000, 5000, 5000, 5000);

    std::string tag;
    HINTERNET hC = WinHttpConnect(hS, L"github.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (hC) {
        HINTERNET hR = WinHttpOpenRequest(
            hC, L"GET", L"/RiverFlowsInUUU/AirPlay-Bridge/releases/latest",
            nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
            WINHTTP_FLAG_SECURE);
        if (hR) {
            // 不跟随重定向，才能从 302 的 Location 取出 tag。
            DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
            WinHttpSetOption(hR, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy));
            if (WinHttpSendRequest(hR, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                   WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                WinHttpReceiveResponse(hR, nullptr)) {
                wchar_t loc[1024] = {};
                DWORD len = sizeof(loc);
                if (WinHttpQueryHeaders(hR, WINHTTP_QUERY_CUSTOM, L"Location",
                                        loc, &len, WINHTTP_NO_HEADER_INDEX)) {
                    std::string narrow;
                    for (const wchar_t* p = loc; *p; ++p)
                        narrow.push_back(*p < 128 ? static_cast<char>(*p) : '?');
                    tag = parseLatestTagFromLocation(narrow);
                }
            }
            WinHttpCloseHandle(hR);
        }
        WinHttpCloseHandle(hC);
    }
    WinHttpCloseHandle(hS);
    return tag;
}

// 拉一次最新 release。成功返回 true，结果填进 tag / url。
// why 非空时带回失败或回退的原因（供调用方写日志 —— 本函数在 logLine
// 定义之前，不能自己打日志）。
bool fetchLatestRelease(std::string& tag, std::string& url,
                        std::string* why = nullptr,
                        unsigned long* httpStatus = nullptr) {
    HINTERNET hS = WinHttpOpen(L"AirPlayBridge/" L"" APP_VERSION,
                               WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                               WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hS) return false;

    // 5 秒超时：检查更新是个可选动作，不该让用户等太久。
    WinHttpSetTimeouts(hS, 5000, 5000, 5000, 5000);

    bool ok = false;
    std::string body;
    DWORD apiStatus = 0;      // 0 = 没走到响应；否则是真实 HTTP 状态码
    bool redirected = false;  // 是否走了 releases/latest 回退
    HINTERNET hC = WinHttpConnect(hS, L"api.github.com",
                                  INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (hC) {
        HINTERNET hR = WinHttpOpenRequest(hC, L"GET",
                                          L"/repos/RiverFlowsInUUU/AirPlay-Bridge/releases/latest",
                                          nullptr, WINHTTP_NO_REFERER,
                                          WINHTTP_DEFAULT_ACCEPT_TYPES,
                                          WINHTTP_FLAG_SECURE);
        if (hR) {
            // User-Agent 必须带 —— 不带的话 GitHub API 直接 403。
            WinHttpAddRequestHeaders(hR,
                L"User-Agent: AirPlayBridge" L"", (DWORD)-1L,
                WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
            WinHttpAddRequestHeaders(hR,
                L"Accept: application/vnd.github+json", (DWORD)-1L,
                WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);

            if (WinHttpSendRequest(hR, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                   WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                WinHttpReceiveResponse(hR, nullptr)) {
                DWORD code = 0, len = sizeof(code);
                WinHttpQueryHeaders(hR,
                    WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                    WINHTTP_HEADER_NAME_BY_INDEX, &code, &len,
                    WINHTTP_NO_HEADER_INDEX);
                apiStatus = code;
                if (code == 200) {
                    char buf[4096];
                    DWORD got = 0;
                    while (WinHttpReadData(hR, buf, sizeof(buf), &got) && got > 0) {
                        body.append(buf, got);
                        if (body.size() > 512 * 1024) break;   // 防御：别被撑爆
                    }
                    ok = true;
                }
            }
            WinHttpCloseHandle(hR);
        }
        WinHttpCloseHandle(hC);
    }
    WinHttpCloseHandle(hS);
    if (httpStatus) *httpStatus = apiStatus;
    if (ok) {
        tag = jsonField(body, "tag_name");
        url = jsonField(body, "html_url");
    }
    if (tag.empty()) {
        // API 不可用（常见：出口 IP 的匿名配额用尽 → 403）。走重定向回退，
        // 只拿到 tag，再拼发布页。
        tag = fetchLatestTagViaRedirect();
        url = releasePageUrl(tag);
        redirected = !tag.empty();
        // 失败时把原因带回给调用方 —— 用户反馈「每次点都失败」时，
        // 日志里必须能看出是限流、断网还是接口改了，否则只能靠猜。
        if (!redirected && why) {
            *why = apiStatus == 0
                       ? "网络不可达或请求被拦截"
                       : ("HTTP " + std::to_string(apiStatus) +
                          "（API 与发布页重定向均未取到版本）");
        } else if (redirected && apiStatus != 0 && apiStatus != 200 && why) {
            *why = "API 返回 HTTP " + std::to_string(apiStatus) +
                   "，已改用发布页重定向";
        }
    }
    return !tag.empty();
}

// 静音判定的峰值阈值（int16 满量程 32767）。
//
// 5 约等于 -76dBFS。演变过程：
//
//   300（-40dBFS）→ 20（-64dBFS）→ 5（-76dBFS）
//
// 第一次下调的原因：实测「球赛解说安静时的环境声」只有 30~158、「钢琴尾音」
// 334，而 300 会把它们整段判成静音，表现为频繁待机。
//
//   | 场景                        | 采集到的峰值 |
//   |-----------------------------|--------------|
//   | 真安静（数字静音）           | 0            |
//   | 球赛解说安静时的现场环境声   | 30 ~ 158     |
//   | 钢琴每拍衰减到尾部           | 334          |
//   | 正常内容                     | 1700 ~ 5000  |
//
// 第二次下调（2026-10-30）的原因：上面那张表是在**播放器音量正常**时测的。
// 实测发现两件事：
//
//   · **端点音量会衰减环回 —— 但只对物理端点成立**（2026-10-30 复测更正）：
//       物理端点（Realtek 扬声器）：100% → 11669 / 50% → 3690 / 10% → 232 / 0% → 0
//       虚拟端点（VB-CABLE）：100% / 10% / 0% 全部 11670，完全不受影响
//     ★ 早先这里写着「端点音量不影响环回」，那是在虚拟声卡上测的，
//       不能推广到物理声卡 —— 差了一个数量级以上，结论正好相反。
//   · **会话音量（播放器自己的音量）也会衰减** —— 它在混音阶段就被应用：
//     WMP 会话音量 10% 时，同一段音乐峰值只有 **11**，卡在 20 以下 →
//     被判全程静音 → 待机后永远醒不来（用户实际踩到的）。
//
// 所以 20 隐含假设「播放器音量接近满、系统音量也接近满」。降到 5 以后，
// 系统音量 5% + 会话音量 10%（≈0.5%）这种组合仍可能落到阈值之下 ——
// 届时真正的解法是接虚拟声卡接管（采集不再经过物理端点的音量衰减），
// 而不是继续往下降阈值：再降就会把噪声底也判成有声。
//
// 取舍方向没变 —— 阈值偏低只会「该待机时不待机」（用户可调长待机缓解），
// 偏高则会「有声音也待机」（用户没有别的办法，只能关掉待机）。
constexpr int kSilencePeak = 5;

// 「静音后采集不到电平」要连续几个 5 秒窗口才撤销静音。
//
// ★ 2026-10-30 由 6 改成 1：6 个窗口 = 30 秒，而默认待机是 20 秒 ——
//   「等到第 30 秒发现问题」和「第 20 秒就被待机拆掉」永远差一截，
//   用户看到的是「连上没声音 → 断 → 再连」的死循环，且每次都要重来。
//   等一个窗口（5 秒）就足够判定：物理端点在静音后环回直接归零
//   （实测 Realtek：静音时 0，解除后 11669），不存在"静了几秒才归零"的过渡。
//   代价是：待机关闭、用户又恰好在静音后 5 秒内暂停时，会误撤销一次静音 ——
//   那种情况下本机扬声器恢复发声，但因为没有在播放，用户听不到任何东西。
constexpr int kMuteNoSignalPasses = 1;

// 「静音后采集不到电平」的连续窗口计数（主循环专用，仅主线程读写）。
int muteNoSignalPasses = 0;
// 上一窗口「有声吗」—— 电平日志只在翻转时记（P2-3）。
bool lastLevelLoud = false;

// 已经因为「采集不到电平」放弃过静音：本次进程内不再自动静音。
//
// 不加这个 latch 的话，会话一重建（被踢、掉线重连）就会又静上，
// 再等一个窗口再撤销，表现成静音开关来回抖。
// 只影响「自动静音」，用户手动在菜单里开关仍然生效。
bool muteGaveUp = false;

// 「采集端点原本是静音，已自动解除」这条气泡说过没有（只主线程读写）。
// 只影响提示次数：冷却期过去后再次静音仍会静默自愈，只是不再打扰用户。
bool muteHealNotified = false;

// 「这台电脑静音后采不到声音，请装虚拟声卡」这条气泡说过没有。
// 和上一条分开记：用户可能先遇到"端点本来就是静的"，再遇到"我们静了却采不到"，
// 两件事的原因不同，各说一次才讲得清。
bool muteAdviceShown = false;

// 「没找到虚拟声卡，电脑会和设备同时出声」这条气泡说过没有。
bool takeoverAdviceShown = false;

// 本次静音是否发生在「待机唤醒」建起的会话里。
// 唤醒说明用户正在播放 —— 这条判据把「静音后第一个窗口就无电平」
// 变成足以定案的证据，不必等 30 秒（默认 5 秒待机根本等不到）。
bool muteFromWake = false;

// 「静音后仍有电平」那条诊断日志说过没有（每次静音重置）。
//
// 独立于 muteFromWake：后者决定判据严不严（1 窗口 / 6 窗口），
// 不能为了少写日志把它清掉，否则会把判据悄悄降级。
bool muteNoSignalLogged = false;

BOOL WINAPI onCtrl(DWORD sig) {
    if (sig == CTRL_C_EVENT || sig == CTRL_BREAK_EVENT || sig == CTRL_CLOSE_EVENT) {
        g_stop.store(true);
        return TRUE;
    }
    return FALSE;
}

std::string exePath();   // 前置声明

// 托盘模式没有控制台，把关键事件写到 exe 同目录的日志文件
void logLine(const std::string& msg) {
    // 日志会被多个线程写（主循环、看门狗、网络 pump、更新检查）。
    // fopen/fprintf/fclose 是逐次调用，不加锁两个线程会交错写同一行，
    // 排查时看到的日志就是断的。锁的范围就包住这一次写入。
    static std::mutex logMutex;
    std::lock_guard<std::mutex> lk(logMutex);
    static std::string path = []() {
        // 日志放用户目录，不在 exe 旁边留文件（exe 保持零外挂）。
        // 复用配置目录路径，避免 LOCALAPPDATA 缺失/超长时回落到 system32。
        return appDataDir() + "bridge.log";
    }();
    // 日志清理，两条规则：
    //   1) 超过 30 天没动过 -> 截断重开（老日志没参考价值了）
    //   2) 超过 512KB -> 也截断重开（长时间挂机每 2 秒一条心跳，
    //      不限制会涨到几十 MB）。不用 remove：文件被查看器占用时 remove
    //      会失败，随后每条日志都重试同一个失败操作，文件继续无限增长。
    //
    // ★ 检查节流到每 2 秒一次：原来**每条日志**都做一次
    //   GetFileAttributesEx（文件系统往返）。启动阶段一次能连写十几条，
    //   看门狗卡住时每秒一条，全是白花的系统调用；而日志增长的粒度
    //   远小于 2 秒，慢这两秒没有任何影响。
    //
    //   注意：一旦判定要截断，就**立刻作废缓存**（lastCheckMs=0）。否则
    //   这个 true 会在 2 秒内被反复取用，这期间每条日志都用 "w" 打开 ——
    //   等于边写边清，最后只剩一行。
    static LogRotateGate rotateGate;
    bool resetLog = false;
    {
        const ULONGLONG nowMs = GetTickCount64();
        if (rotateGate.due(nowMs)) {
            bool needsReset = false;
            WIN32_FILE_ATTRIBUTE_DATA attr{};
            if (GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &attr)) {
                const ULONGLONG size = (ULONGLONG(attr.nFileSizeHigh) << 32) |
                                       attr.nFileSizeLow;
                // FILETIME -> 100ns 单位。30 天 = 30*24*3600*10^7
                constexpr ULONGLONG k30Days = 30ULL * 24 * 3600 * 10000000ULL;
                ULONGLONG lastWrite = (ULONGLONG(attr.ftLastWriteTime.dwHighDateTime) << 32) |
                                      attr.ftLastWriteTime.dwLowDateTime;
                FILETIME nowFt{};
                GetSystemTimeAsFileTime(&nowFt);
                const ULONGLONG now = (ULONGLONG(nowFt.dwHighDateTime) << 32) |
                                      nowFt.dwLowDateTime;
                const bool tooOld = (now > lastWrite) && (now - lastWrite > k30Days);
                const bool tooBig = size > 512 * 1024;
                needsReset = tooOld || tooBig;
            }
            resetLog = rotateGate.settle(nowMs, needsReset);
        }
    }
    // ★ 轮转时先把旧文件挪成 bridge.log.old，再新建 —— 不要直接截断。
    //
    //   原来超限就地 fopen("w")，前一份日志当场消失。而用户往往是
    //   「出了问题才打开日志看」，这时可能刚好撞上轮转，线索全没了。
    //   挪一份 .old 的成本是一次 rename；失败（被查看器占用）就退回截断，
    //   行为与原来一致。
    if (resetLog) {
        const std::string oldPath = path + ".old";
        MoveFileExA(path.c_str(), oldPath.c_str(), MOVEFILE_REPLACE_EXISTING);
    }
    FILE* f = std::fopen(path.c_str(), resetLog ? "w" : "a");
    if (!f) return;
    SYSTEMTIME st{};
    GetLocalTime(&st);
    // 行首带日期（见 log_stamp.h）：日志跨天是常态，只有时分秒对不上号。
    //
    // ★ 多行文案（防火墙诊断那种 5 行的）必须让续行对齐到时间戳之后。
    //   否则日志里会出现几行「没有时间戳」的文字，翻日志时无法判断它属于
    //   哪一条、发生在什么时候 —— 这正是 onStatus 那条路径早就处理过的坑
    //   （那边把换行换成空格），但 logLine 直接调用时没兜住。
    //   缩进宽度 = 时间戳 19 字符 + 2 空格 = 21。
    std::string body = msg;
    if (body.find('\n') != std::string::npos) {
        const std::string indent(21, ' ');
        for (size_t p = body.find('\n'); p != std::string::npos;
             p = body.find('\n', p + 1 + indent.size())) {
            body.insert(p + 1, indent);
        }
    }
    std::fprintf(f, "%s  %s\n",
                 logStampText(st.wYear, st.wMonth, st.wDay,
                              st.wHour, st.wMinute, st.wSecond).c_str(),
                 body.c_str());
    std::fclose(f);
}

std::string exePath() {
    // 这里拿到的路径要写进防火墙规则、还要跟规则里存的路径做等值比较。
    // 不要试图用 GetModuleFileNameA(nullptr, nullptr, 0) 先探长度 ——
    // 实测这个 API 传空指针直接返回 0 / ERROR_INSUFFICIENT_BUFFER，
    // 它不支持两段式调用。照着写会得到永远为空的路径，
    // 而空路径拿去和防火墙规则里的路径比较永远不相等 ——
    // 表现为「明明已放行，程序却说没放行」。
    //
    // 用足够大的缓冲：216 是 Windows 上不含 \\?\ 前缀的最大路径长度，
    // 留到 1024 足够覆盖长路径场景；真被截断也不会报错，
    // 只是那条防火墙规则会对不上（下次启动会提示重建）。
    std::string buf(1024, static_cast<char>(0));
    const DWORD got = GetModuleFileNameA(nullptr, buf.data(),
                                         static_cast<DWORD>(buf.size()));
    if (got == 0 || got >= buf.size()) return std::string();
    buf.resize(got);   // resize 到实际长度，末尾不残留空字符
    return buf;
}

// 弹窗正文统一走这里：源码是 UTF-8，直接喂给 MessageBoxA 的话，
// 系统会按当前代码页（中文机器上是 936/GBK）解码，中文会变成乱码。
// 显式转成 UTF-16 再走 MessageBoxW。
//
// （--fix-firewall 那一份里也有一份同样的转换，只是它是 lambda；
//   这里是给启动检查用的，不碰它，避免动到 v1.2.29-37 的那块逻辑。）
std::wstring screenText(const std::string& s) {
    const int need = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    // need 含结尾 NUL 且函数会写入 need 个字符 —— 必须按 need 分配，
    // 否则每次调用都越界写 2 字节（v1.3.1 修过同类 4 处，这里漏了）。
    if (need <= 1) return std::wstring();
    std::wstring w(static_cast<size_t>(need), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), need);
    w.resize(static_cast<size_t>(need - 1));   // 去掉结尾 NUL
    return w;
}

// 本地编码（A 版 API 的字符串）-> UTF-16。
//
// ★ 约定（2026-10-18 统一，P2-6）：**防火墙那一条链上的 std::string 一律是
//   系统本地编码（ACP）**，不是 UTF-8。原因是源头：
//     · exePath() / netshExePath() 用 GetModuleFileNameA / GetSystemDirectoryA
//     · exePath() 还被 ShellExecuteA（启动失败时打开日志、打开安装目录）消费
//   所以「改成 UTF-8」会连带弄坏那些调用方；统一到 ACP 才是改动最小、
//   且对 A 版 API 完全自洽的选择（ACP 字节正是 A 版 API 自己能表示的那批）。
//
//   原来这个文件里有三套写法并存：firewallRuleExists 逐字节扩宽、
//   findOtherCopies/findStale 用 CP_ACP、runCommandLine 也是逐字节扩宽
//   而 deleteFirewallRuleByNameEx 为了配合它把规则名编成 UTF-8 ——
//   于是一条命令里 exe 路径是 ACP、规则名是 UTF-8，谁也不对谁。
//   非 ASCII 路径下 firewallRuleExists 会「明明已放行却说没放行」。
std::wstring acpToWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    // need 含结尾 NUL，所以按 need 分配、再 resize(need-1)。
    const int need = MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, nullptr, 0);
    if (need <= 1) return std::wstring();
    std::wstring out(static_cast<size_t>(need), 0);
    MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, out.data(), need);
    out.resize(static_cast<size_t>(need - 1));
    return out;
}

// ============================================================
// 单实例检测（命名互斥体）
// ============================================================
// 为什么必须有这道闸：AirPlay 接收端只服务一路。同一台机器开两个实例、
// 或两台机器各开一个去连同一个 HomePod，都会互相把对方踢掉
// （连上 -> 被踢 -> 自动重连 -> 再踢，无限循环，声音反复中断）。
// 已实际踩到过：日志特征为「会话还在跑的时候又发起新连接」
// 加 RAOP connection closed by the device。
//
// 名字固定、不带版本号 —— 新旧版本之间也要能互相检测到。
//
// 为什么用 Global\ 前缀：不加的话互斥体落在调用者自己的会话命名空间里，
// 一个跑在 RDP 会话、一个跑在控制台的进程看到的不是同一个对象，检测不到。
// 加 Global\ 才会落到全局（跨会话）命名空间。
//
// 为什么要用互斥体而不是 FindWindow / EnumWindows 找窗口：
// 托盘程序本来就没有（也不需要）可见窗口，窗口查找根本看不见它；
// 而且进程名、窗口类名一旦变（发版改名）就会漏判。互斥体是内核对象，
// 与窗口、与版本都无关。
//
// 返回的句柄必须活到进程退出（放静态里）—— 句柄一关，互斥体就被回收，
// 后面再启动的进程就会以为"没有实例"。进程退出时由系统自动释放。
HANDLE g_singleInstanceMutex = nullptr;

// 已经有实例在跑时弹提示。文案用 wstring + static_cast<wchar_t>(10) 拼换行。
// 正在弹窗等用户回答。
//
// MessageBox 是**模态**的 —— 主线程在等用户作答，这是预期行为，不是卡住。
// 看门狗看到主循环不转就会每分钟写一条"主线程无响应"，
// 首次运行连着问两个框就能把日志刷满，真出问题时反而被淹掉。
std::atomic<bool> g_inUserPrompt{false};


// 统一的弹窗入口：期间给看门狗打豁免。
// 所有 MessageBox 都要走这里，别直接调 —— 漏一个就漏一个误报源。
int promptUser(const wchar_t* text, const wchar_t* title, UINT flags) {
    g_inUserPrompt.store(true);
    // 这里必须调真正的 MessageBoxW —— 注意别被"把所有弹窗换成 promptUser"
    // 的批量替换误伤成自己（那样会无限递归，而且**编译照样通过**）。
    const int r = MessageBoxW(nullptr, text, title, flags);
    g_inUserPrompt.store(false);
    return r;
}

// 安装程序调用的一次性工具参数 —— 必须豁免单实例检测。
//
// 为什么：安装的最后一步（以及卸载清理）会拉起本程序跑这些参数，
// 而那时用户机器上**很可能正开着程序**（开机自启），于是被单实例检测
// 当成「重复启动」静默退出 —— 结果是放行规则没配上。
//
// 用户看到的就是「装了新版还是连不上，而且每次打开都提示未被防火墙放行」。
// （实测复现：装完版本正确，但放行规则 0 条。）
//
// 这些参数只做一次性动作，不起托盘、不进主循环、不碰接收端，
// 与「同时跑两个实例会互相抢接收端」是两回事。
// ⚠️ 不要往里加 --last 或任何正常启动参数。
// 参数精确比对的实现在 oneshot_args.h（纯函数，单独有单测）。
// 这里只负责把 Win32 原始命令行切成 argv，再交给它判定。
bool isOneShotToolArg() {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return false;
    const bool oneShot = isOneShotToolArgIn(argc, argv);
    LocalFree(argv);
    if (oneShot) logLine("单实例检测: 一次性工具调用，豁免检测");
    return oneShot;
}

bool anotherInstanceIsRunning() {
    if (isOneShotToolArg()) return false;

    constexpr const wchar_t* kMutexName = L"Global\\AirPlayBridge_SingleInstance";
    g_singleInstanceMutex = CreateMutexW(nullptr, TRUE, kMutexName);
    if (!g_singleInstanceMutex) {
        // 句柄都拿不到（极罕见）：不把用户挡在门外，放行。
        logLine("单实例检测: CreateMutexW 失败（" +
                std::to_string(GetLastError()) + "），跳过检测");
        return false;
    }
    // 注意：ERROR_ALREADY_EXISTS 不是"失败"，只是告诉我们别人已经建过了。
    // 句柄照样要留着（见上），所以这里不做任何清理。
    if (GetLastError() != ERROR_ALREADY_EXISTS) return false;

    logLine("单实例检测: 已有 AirPlay Bridge 在运行，本进程退出");


    std::wstring title = kAppDisplayNameW;
    std::wstring msg;
    msg += i18n::trw("已有 AirPlay Bridge 在运行。");
    msg += static_cast<wchar_t>(10);
    msg += static_cast<wchar_t>(10);
    msg += i18n::trw("同时运行两个会导致声音反复中断，请先关闭另一个再启动本程序。");

    // MB_SETFOREGROUND：托盘程序是后台进程，不加的话弹窗可能被压在
    // 别的窗口后面，用户只看到进程一闪而过，完全不知道发生了什么。
    promptUser(msg.c_str(), title.c_str(),
                MB_OK | MB_SETFOREGROUND);
    return true;
}

// ============================================================
// 防火墙入站规则的修复（托盘菜单「更多设置 › 连接诊断」）
// ============================================================
// 背景见下面「握手超时的防火墙诊断」。结论是：缺的就是一条入站 UDP
// 放行规则，加规则必须管理员权限 —— 所以这条路径是：托盘菜单提权拉起
// 自己（带 --fix-firewall），被拉起的那一份加规则、弹提示、退出。
//
// 规则名固定。重复点菜单不会堆出一串规则、exe 挪位置后 program 路径会更新，
// 靠的是**加之前先判「当前这条对不对」**（firewallRuleExists 会核对 program=），
// 以及加完之后由 cleanStaleFirewallRules() 精确清掉多余的。
//
// ★ 不再有「加之前先按名字全删」这一步 —— v1.5.39 那版把顺序改成先加后删，
//   而删除函数是按名字全删的，于是刚加的也被删掉，规则归零。
//   详见 runFixFirewall 里的说明。
const char* const kFirewallRuleName = "AirPlay Bridge inbound UDP";

// 前置声明：它们的定义在下面（findStaleFirewallRules 依赖上面的常量与 exePath）。
std::vector<std::wstring> findStaleFirewallRules();
bool deleteFirewallRuleByNameEx(const std::wstring& name);

// netsh 的**完整路径** —— 不能只写 "netsh"。
//
// 实测：本程序从托盘启动时继承的是 Explorer 的环境，PATH 里当然有
// C:\Windows\System32；但用户也可能从 Git Bash / 各种便携终端的快捷方式
// 启动，那些环境会把 System32 从 PATH 里挤掉（实测这类环境下
// cmd /c netsh 直接报「不是内部或外部命令」，退出码 9009）。
// 写死 "netsh" 会在那种环境下一声不响地失败 —— 用户点了修复却什么都没发生。
//
// 用 %SystemRoot% 拼绝对路径，不写反斜杠转义（本项目工具链会写坏它）。
std::string netshExePath() {
    const char* root = std::getenv("SystemRoot");
    // 兜底值用两个字符拼：反斜杠不能写成字面转义 ——
    // 写成 "C:" 时，反斜杠会把结尾的引号转义掉，字符串变成 C: + 一个引号，
    // 于是路径成了 C:"/System32/netsh.exe（cmd 报「不是内部或外部命令」）。
    std::string base = (root && *root) ? std::string(root)
                      : std::string("C") + std::string(1, static_cast<char>(92));
    return base + "/System32/netsh.exe";
}

// 跑一条命令行，返回退出码。
//
// 不用 std::system()：它会把命令交给 cmd /c，而 cmd 对「以引号开头的命令」
// 有一套自己的引号剥离规则，会把 "C:/.../netsh.exe" advfirewall ... 里的
// program="带 空格 的路径" 咬坏 —— 实测报「不是内部或外部命令」。
// 直接把命令行交给 CreateProcessW，不做任何 shell 解析，最稳。
int runCommandLine(const std::string& cmd) {
    if (cmd.empty()) return -1;
    // ★ 按本地编码显式转换，不逐字节扩宽 —— 见 acpToWide 的约定说明。
    // CreateProcessW 需要一个可写的缓冲区
    std::wstring w = acpToWide(cmd);
    std::vector<wchar_t> buf(w.begin(), w.end());
    buf.push_back(0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    const BOOL ok = CreateProcessW(nullptr, buf.data(), nullptr, nullptr,
                                   FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                                   &si, &pi);
    if (!ok) return -1;
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return static_cast<int>(code);
}

// 日志 / 提示里的程序路径要动态取 —— 引号用 char 常量拼，
// 不写反斜杠转义（本项目工具链会写坏它）。
// 这里加的是**本程序自己**的路径：规则覆盖的是本进程，不是别的东西。
//
// 注意：给用户看的那条命令里仍然写 "netsh"（用户在命令行里敲，
// 他们的 PATH 没问题，短名字更好复制）。真正执行的走 netshExePath()。
std::string netshAddRuleArgs(bool useFullNetshPath) {
    const char QC = '"';
    std::string cmd = useFullNetshPath ? (QC + netshExePath() + QC) : std::string("netsh");
    cmd += " advfirewall firewall add rule name=";
    cmd += QC; cmd += kFirewallRuleName;              cmd += QC;
    cmd += " dir=in action=allow protocol=UDP program=";
    cmd += QC; cmd += exePath();                      cmd += QC;
    cmd += " remoteip=localsubnet profile=any";
    return cmd;
}

// 遍历所有防火墙规则，对每条调用 fn(rule)。
// fn 返回值：true = 继续遍历，false = 提前停止。
//
// 这里是**唯一**一处 COM 枚举骨架：
//   CoInitializeEx/CoUninitialize 的配对（含「调用方已经初始化过 COM
//   （RPC_E_CHANGED_MODE 等）就不重复初始化」的判断）、
//   NetFwPolicy2 -> get_Rules -> get__NewEnum -> IEnumVARIANT ->
//   QueryInterface(INetFwRule) 的每一步，以及所有 COM 对象和 BSTR/VARIANT
//   的释放，全部收敛在这里。调用方只写业务判据。
//
// 调用方因此不需要（也不允许）自己碰 policy / rules / enumerator —— 
// 提前 return、fn 返回 false 停遍历、枚举中途失败，走的都是同一条收尾路径，
// 不可能漏释放。
//
// 注：规则组是全局的、与 profile 无关，所以这里不按 profile 循环。
void forEachFirewallRule(const std::function<bool(INetFwRule*)>& fn) {
    // 已初始化过 COM 时不重复初始化（RPC_E_CHANGED_MODE 说明本线程
    // 已是别的 apartment，此时 CoInitializeEx 返回该值但 COM 是可用的）。
    //
    // ★ 只有 SUCCEEDED(hrInit) 才计入本次的初始化配对 —— RPC_E_CHANGED_MODE
    //   表示本次调用**没有**增加引用计数，若也去 CoUninitialize() 就会把
    //   调用方自己的 COM 生命周期提前释放，后续 COM 调用 CO_E_NOTINITIALIZED。
    //   （2026-11-28 外部审查 P1-2）
    HRESULT hrInit = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool needUninit = SUCCEEDED(hrInit);

    INetFwPolicy2* policy = nullptr;
    INetFwRules* rules = nullptr;
    // 提前声明：后面收尾统一释放
    if (SUCCEEDED(CoCreateInstance(__uuidof(NetFwPolicy2), nullptr,
                                   CLSCTX_INPROC_SERVER,
                                   __uuidof(INetFwPolicy2),
                                   reinterpret_cast<void**>(&policy))) && policy &&
        SUCCEEDED(policy->get_Rules(&rules)) && rules) {
        IEnumVARIANT* enumerator = nullptr;
        if (SUCCEEDED(rules->get__NewEnum(reinterpret_cast<IUnknown**>(&enumerator))) &&
            enumerator) {
            VARIANT item;
            VariantInit(&item);
            while (enumerator->Next(1, &item, nullptr) == S_OK) {
                bool keepGoing = true;
                if (item.vt == VT_DISPATCH && item.pdispVal) {
                    INetFwRule* rule = nullptr;
                    if (SUCCEEDED(item.pdispVal->QueryInterface(
                            __uuidof(INetFwRule),
                            reinterpret_cast<void**>(&rule))) &&
                        rule) {
                        keepGoing = fn(rule);
                        rule->Release();
                    }
                }
                VariantClear(&item);
                VariantInit(&item);
                if (!keepGoing) break;
            }
            VariantClear(&item);
            enumerator->Release();
        }
    }
    if (rules)  rules->Release();
    if (policy) policy->Release();
    if (needUninit) CoUninitialize();
}

// 一条规则只有同时满足「启用 + 入站 + UDP + 允许 + 至少一个 profile」
// 才能真正放行接收端的回连。属性读取失败必须视为 Unknown 并保留，
// 不能把防火墙服务/COM 瞬时故障误判成无效规则后删掉。
enum class FirewallRuleValidity { Valid, Invalid, Unknown };

FirewallRuleValidity inspectFirewallRuleValidity(INetFwRule* rule) {
    VARIANT_BOOL enabled = VARIANT_FALSE;
    NET_FW_RULE_DIRECTION direction = NET_FW_RULE_DIR_IN;
    long protocol = 0;
    NET_FW_ACTION action = NET_FW_ACTION_BLOCK;
    long profiles = 0;
    if (FAILED(rule->get_Enabled(&enabled)) ||
        FAILED(rule->get_Direction(&direction)) ||
        FAILED(rule->get_Protocol(&protocol)) ||
        FAILED(rule->get_Action(&action)) ||
        FAILED(rule->get_Profiles(&profiles))) {
        return FirewallRuleValidity::Unknown;
    }
    if (enabled != VARIANT_TRUE ||
        direction != NET_FW_RULE_DIR_IN ||
        protocol != NET_FW_IP_PROTOCOL_UDP ||
        action != NET_FW_ACTION_ALLOW ||
        profiles == 0) {
        return FirewallRuleValidity::Invalid;
    }
    return FirewallRuleValidity::Valid;
}

// 已经加过规则了吗？（菜单项「只在需要时才出现」的判据）
//
// 判断「本程序当前这个 exe」是否已经放行。
//
// 必须同时比对**规则名**和**规则指向的 exe 路径** —— 只看名字会出错：
// 规则绑定的是 exe 路径，用户换版本/换目录/改文件名之后旧规则还在，
// 但它指向的是已经不存在的文件。只看名字就会误判成「已配好」，
// 于是拒绝执行修复，用户点了菜单还是连不上。
bool firewallRuleExists() {
    bool found = false;
    const std::wstring prefix(
        kFirewallRuleName, kFirewallRuleName + std::strlen(kFirewallRuleName));
    forEachFirewallRule([&](INetFwRule* rule) -> bool {
        BSTR name = nullptr;
        if (SUCCEEDED(rule->get_Name(&name)) && name) {
            std::wstring wide(name);
            // 名字对了还不够 —— 还要看这条规则到底放行的是不是
            // 当前这个 exe。
            //
            // 规则是绑定 exe **路径**的。用户下载了新版本、换了目录
            // 或改了文件名之后，旧规则仍然在（名字还叫这个），但它
            // 指向的是那个已经不存在的老文件。只看名字的话程序会
            // 以为「已经配好了」而拒绝干活 —— 用户看到的就是
            // 「点了修复却说已搞过，但还是连不上」。
            if (wide.size() >= prefix.size() &&
                wide.compare(0, prefix.size(), prefix) == 0) {
                BSTR appPath = nullptr;
                if (SUCCEEDED(rule->get_ApplicationName(&appPath)) &&
                    appPath && *appPath) {
                    const std::string want = exePath();
                    // ★ 逐字节扩宽会把 ACP 路径里 >0x7F 的字节当成单个码点，
                    //   于是和注册表里的值对不上 ——「明明已放行却提示未放行」。
                    const std::wstring cur = acpToWide(want);
                    if (_wcsicmp(appPath, cur.c_str()) == 0 &&
                        inspectFirewallRuleValidity(rule) == FirewallRuleValidity::Valid) {
                        found = true;
                    }
                }
                if (appPath) SysFreeString(appPath);
            }
        }
        if (name) SysFreeString(name);
        return !found;   // 找到了就停
    });
    return found;
}

// 找**多余的**放行规则：本程序加过的那些，按「指向哪个 exe」分组，
// 每个 exe 路径只保留一条。
//
// 怎么攒出来的：netsh 遇到重名会自动加序号（"... UDP 1"、"... UDP 2"……），
// 而规则真正生效的是 program=（exe 完整路径）。于是同一台机器上会出现：
//
//   AirPlay Bridge inbound UDP      <- 指向当前 exe（正在起作用）
//   AirPlay Bridge inbound UDP 1    <- 也指向当前 exe（纯冗余）
//   AirPlay Bridge inbound UDP 2    <- 也指向当前 exe（纯冗余）
//   AirPlay Bridge inbound UDP 5    <- 指向已经不存在的旧 exe（陈旧）
//
// ⚠️ 只认**精确前缀** "AirPlay Bridge inbound UDP"。
// 本机还可能有别的 AirPlay 规则（"AirPlay Bridge UDP Range"、
// "AirPlay Bridge TCP Range"、"AirPlay Sender EXE"……），
// 那些**不是本程序加的**，一条都不能碰 —— 前缀多加一个字符就能把它们
// 排除干净，所以这里坚持用前缀 + 长度比较，而不是 find()。
//
// 判据（按规则指向的 exe 路径分组，每组只留一条）：
//   - 分组 A：ApplicationName == 当前 exePath() —— 正在起作用，**保留一条**，
//             其余同组的（带序号的冗余）收进待删列表。
//             ⚠️ 老板明确要求：正在起作用的规则绝不能删。
//   - 分组 B：ApplicationName != 当前 exePath() —— 旧版本 / 已删除 /
//             已换目录 / 已改名，那条规则已经不起作用，**全部收进待删列表**。
//
// 分组 A 里保留哪一条：优先留下名字恰好等于 kFirewallRuleName（不带序号）
// 的那条；没有的话（例如第一条被改名了）就留下枚举到的第一条。
//
// 与 firewallRuleExists() 用同一套接口（INetFwPolicy2 / INetFwRules /
// INetFwRule），同一个枚举写法。
std::vector<std::wstring> findStaleFirewallRules() {
    std::vector<std::wstring> stale;

    const std::wstring prefix(
        kFirewallRuleName, kFirewallRuleName + std::strlen(kFirewallRuleName));
    // 不带序号的那个名字：分组 A 里优先保留它。
    const std::wstring exact(kFirewallRuleName,
                             kFirewallRuleName + std::strlen(kFirewallRuleName));
    // 当前 exe 的宽字符形式：规则里存的是宽字符路径，比较要同类型。
    // exePath() 返回的是 A 版 API 拿到的**系统本地编码**字符串，
    // 用 CP_ACP 转回宽字符才能和注册表里的值逐字符对上 ——
    // 这就是这条链统一用 ACP 的依据（见 acpToWide 的说明）。
    std::wstring curExe;
    {
        const std::string p = exePath();
        const int need = MultiByteToWideChar(CP_ACP, 0, p.c_str(), -1, nullptr, 0);
        if (need > 1) {
            curExe.resize(static_cast<size_t>(need));
            MultiByteToWideChar(CP_ACP, 0, p.c_str(), -1, curExe.data(), need);
        }
    }

    // 两趟：先枚举收集，再在内存里分组做决定。
    // 不能边枚举边删 —— 分组 A 要「留下哪一条」得先看全同组的所有名字。
    std::vector<std::wstring> ours;      // 名字（前缀匹配的全部）
    std::vector<bool>        isCurrent;  // 与 ours 一一对应：是否指向当前 exe
    std::vector<bool>        aliveOther; // 指向的是**另一个确实存在**的文件
    std::vector<FirewallRuleValidity> validity; // 有效/无效/属性读取失败

    // 规则组是全局的、与 profile 无关，一趟枚举收齐。
    forEachFirewallRule([&](INetFwRule* rule) -> bool {
        BSTR name = nullptr;
        if (SUCCEEDED(rule->get_Name(&name)) && name) {
            const std::wstring wide(name);
            // 前缀匹配（含不带序号的那条本身）。
            // 别的 AirPlay 规则前缀对不上，天然被排除。
            if (wide.size() >= prefix.size() &&
                wide.compare(0, prefix.size(), prefix) == 0) {
                auto validityRule = inspectFirewallRuleValidity(rule);
                BSTR appPath = nullptr;
                bool appKnown = false;
                bool sameAsCurrent = false;
                bool otherFileExists = false;
                if (SUCCEEDED(rule->get_ApplicationName(&appPath)) &&
                    appPath && *appPath) {
                    appKnown = true;
                    sameAsCurrent =
                        (_wcsicmp(appPath, curExe.c_str()) == 0);
                    if (!sameAsCurrent) {
                        otherFileExists =
                            (GetFileAttributesW(appPath) !=
                             INVALID_FILE_ATTRIBUTES);
                    }
                }
                if (appPath) SysFreeString(appPath);
                if (!appKnown) validityRule = FirewallRuleValidity::Unknown;
                ours.push_back(wide);
                isCurrent.push_back(sameAsCurrent);
                aliveOther.push_back(otherFileExists);
                validity.push_back(validityRule);
            }
        }
        if (name) SysFreeString(name);
        return true;   // 收齐全部，不提前停
    });

    // keep[i] = true 表示第 i 条要保留，其余收进待删列表。
    std::vector<bool> keep(ours.size(), false);

    // 分组 B：指向**别的** exe 的规则 —— 文件不存在或规则属性确定无效才删；
    // 属性读取失败（Unknown）保留，避免瞬时 COM/防火墙服务故障误删有效规则。
    //
    // ⚠️ 这里曾经是「只要不指向当前 exe 就删」，后果很严重：
    // 机器上同时留着两份副本时（比如换了安装目录但旧的没卸干净），
    // 放行规则只能指向其中一份 —— 另一份每次启动都报「未被防火墙放行」，
    // 而且**真的连不上**；用户点多少次「连接诊断」都没用，
    // 因为修复只会把规则抢到自己这边、下次打开另一份又重复。
    //
    // 现在按「文件还在不在 + 规则是否有效」分：活着的另一份且规则有效才留；
    // 死路径或确定禁用/TCP/Block 的规则才清，Unknown 保留。既不堆积垃圾，
    // 也不会把有效副本顶掉。
    for (size_t i = 0; i < ours.size(); ++i) {
        if (isCurrent[i]) continue;          // 指向当前 exe 的走分组 A
        keep[i] = aliveOther[i] && validity[i] == FirewallRuleValidity::Valid;
    }

    // 分组 A：只留一条指向当前 exe 的规则 —— 优先有效精确名；若全部 Invalid
    // 也要保留一条（优先精确名），只清重复项。Unknown 不算 stale，不能删。
    size_t keepCurrentIdx = static_cast<size_t>(-1);
    for (size_t i = 0; i < ours.size(); ++i) {
        if (!isCurrent[i] || validity[i] == FirewallRuleValidity::Unknown) continue;
        if (keepCurrentIdx == static_cast<size_t>(-1)) keepCurrentIdx = i;
        if (ours[i] == exact) { keepCurrentIdx = i; break; }
    }
    if (keepCurrentIdx != static_cast<size_t>(-1)) keep[keepCurrentIdx] = true;

    for (size_t i = 0; i < ours.size(); ++i) {
        if (!keep[i] && validity[i] != FirewallRuleValidity::Unknown)
            stale.push_back(ours[i]);
    }
    return stale;
}

// 找「指向**另一份确实还存在**的副本」的放行规则，返回那些副本的完整路径。
//
// 为什么需要它：放行规则按 exe 完整路径记录，一台机器上只能有一份生效。
// 用户同时留着安装版和免安装版时，两份会互相顶掉对方的设置 —— 谁点一次
// 「修复」就把另一份顶掉，于是两份轮流提示、永远修不好，而且其中一份真的连不上。
//
// 光说「未被放行」会让人一头雾水（「我明明配过」）。所以要把另一份的**路径**
// 直接摆出来，用户才能动手删。
//
// ⚠️ 只在**文件确实还在**时才算 —— 指向已删除文件的规则是纯粹的陈旧垃圾，
//    由 findStaleFirewallRules() 那条路清理，不该在这里冒充「另一份副本」。
std::vector<std::wstring> findOtherCopies() {
    std::vector<std::wstring> out;

    std::wstring curExe;
    {
        const std::string p8 = exePath();
        const int need = MultiByteToWideChar(CP_ACP, 0, p8.c_str(), -1, nullptr, 0);
        if (need > 1) {
            curExe.resize(static_cast<size_t>(need));
            MultiByteToWideChar(CP_ACP, 0, p8.c_str(), -1, curExe.data(), need);
        }
    }
    if (curExe.empty()) return out;

    const std::wstring prefix(
        kFirewallRuleName, kFirewallRuleName + std::strlen(kFirewallRuleName));

    forEachFirewallRule([&](INetFwRule* rule) -> bool {
        BSTR name = nullptr;
        if (SUCCEEDED(rule->get_Name(&name)) && name) {
            const std::wstring wide(name);
            if (wide.size() >= prefix.size() &&
                wide.compare(0, prefix.size(), prefix) == 0) {
                BSTR appPath = nullptr;
                if (SUCCEEDED(rule->get_ApplicationName(&appPath)) && appPath) {
                    const std::wstring other(appPath);
                    const bool isOther =
                        (_wcsicmp(other.c_str(), curExe.c_str()) != 0);
                    const bool exists =
                        (GetFileAttributesW(other.c_str()) != INVALID_FILE_ATTRIBUTES);
                    if (isOther && exists &&
                        inspectFirewallRuleValidity(rule) == FirewallRuleValidity::Valid &&
                        std::find(out.begin(), out.end(), other) == out.end()) {
                        out.push_back(other);
                    }
                }
                if (appPath) SysFreeString(appPath);
            }
        }
        if (name) SysFreeString(name);
        return true;
    });
    return out;
}


// 指定名字的规则还在不在（按名字精确比对，不看 program=）。
//
// 只用来复核"删掉了吗"，所以只看名字：删的判据是"这个名字没了"。
// 放在这里而不是更大范围，是因为它只服务 deleteFirewallRuleByNameEx。
bool firewallRuleNameExists(const std::wstring& name) {
    if (name.empty()) return false;
    bool found = false;
    forEachFirewallRule([&](INetFwRule* rule) -> bool {
        BSTR n = nullptr;
        if (SUCCEEDED(rule->get_Name(&n)) && n) {
            if (name == n) found = true;
        }
        if (n) SysFreeString(n);
        return !found;      // 找到了就停
    });
    return found;
}

// 删掉一条指定名字的放行规则（**只能删我们自己的名字** ——
// 传进来的名字必须先确认过前缀，调用方负责）。
//
// 用 netsh 而不是 INetFwPolicy2::Remove：命令行跟日志/用户手册里
// 给用户看的那条完全一致，出问题时两边对得上。
bool deleteFirewallRuleByNameEx(const std::wstring& name) {
    if (name.empty()) return false;
    const char QC = '"';
    // 规则名里带空格，必须整体加引号；netsh 走的是 CreateProcess 直接
    // 传参（不经 cmd），不会被引号规则咬到。
    //
    // 名字从 BSTR 转成窄字符：走 WideCharToMultiByte 而不是迭代器构造。
    // 迭代器构造会把每个 wchar_t 按低字节截断（编译期 C4244），
    // 名字里一旦有超出 ASCII 的字符就会拼出一条不存在的规则名 ——
    // 删不掉，还一声不响。
    //
    // 用 CP_ACP：这条链统一走本地编码（见 acpToWide 的约定说明）。
    // 原来为了让「逐字节扩宽」碰巧还原正确，这里特意编成 UTF-8 ——
    // 结果是同一条命令里 exe 路径是 ACP、规则名是 UTF-8，谁也不对谁。
    // 现在两端都统一成 ACP，不再需要那种配合。
    // 规则名是我们自己生成的 ASCII 常量，ACP 一定表示得下。
    std::string narrow;
    {
        const int need = WideCharToMultiByte(CP_ACP, 0, name.c_str(), -1,
                                             nullptr, 0, nullptr, nullptr);
        if (need > 1) {
            narrow.resize(static_cast<size_t>(need));
            WideCharToMultiByte(CP_ACP, 0, name.c_str(), -1, narrow.data(),
                                need, nullptr, nullptr);
        }
    }
    if (narrow.empty()) return false;
    std::string cmd = QC + netshExePath() + QC;
    cmd += " advfirewall firewall delete rule name=";
    cmd += QC; cmd += narrow; cmd += QC;
    const int rc = runCommandLine(cmd);
    if (rc < 0) return false;      // 进程都没起来

    // ★ 不能只看退出码。
    //
    //   netsh 在"规则不存在"时返回 0，在**命令本身失败**（权限不足、
    //   组策略禁写、参数被改）时返回 1 —— 而 `rc >= 0` 把 1 也当成了成功。
    //   后果：cleanStaleFirewallRules 把没删掉的也计进"已清理 N 条"，
    //   日志向用户报告了一件没发生的事。
    //   （2026-10-23 外部审查 P3，2026-10-24 修）
    //
    //   ★ 但也不能简单改成 rc == 0：那会把"规则本来就不存在"（也是 0）
    //   和"删掉了"混为一谈 —— 本来就是要删，等价，没问题。
    //   真正的问题是 1。所以判据是 **rc == 0**，而不是 rc >= 0。
    //   保险起见再用枚举复核一次：规则真的不在了才算删掉。
    if (rc != 0) {
        logLine("删除防火墙规则失败（netsh 退出码 " + std::to_string(rc) + "）");
        return false;
    }
    return !firewallRuleNameExists(name);
}

// 删掉所有多余规则（重复的 / 指向旧文件的），返回删掉的条数。
//
// 只删 findStaleFirewallRules() 收进来的那些 —— 其中**不含**指向当前 exe
// 且被判定"要保留"的那一条。正在起作用的规则绝不在这里被删掉。
//
// ⚠️ 日志里只写条数，**不写规则名也不写路径** —— 用户目录的完整路径
// 属于隐私，日志可能被贴到 issue 里。
int cleanStaleFirewallRules() {
    const std::vector<std::wstring> stale = findStaleFirewallRules();
    int removed = 0;
    for (const std::wstring& name : stale) {
        if (deleteFirewallRuleByNameEx(name)) ++removed;
    }
    if (removed > 0) {
        logLine("已清理 " + std::to_string(removed) + " 条多余防火墙规则");
    } else if (!stale.empty()) {
        logLine("清理多余防火墙规则失败（可能没有管理员权限），共 " +
                std::to_string(stale.size()) + " 条");
    }
    return removed;
}

// 启动时检查放行规则是否指向**当前这个 exe**，不匹配就提醒用户去修。
//
// 为什么必须放在启动时做：
// 规则绑定的是 exe 路径。用户下载了新版本、换目录、改文件名之后，
// 旧规则还在（名字没变），但指向的是那个已经删掉的老文件 ——
// 新 exe 实际上没有被放行。等到用户连不上、自己去点菜单才发现，
// 中间他已经困惑半天了。启动时一句话就能省掉这个过程。
//
// 只在**确实有问题**时才打扰用户：规则指向当前 exe 就完全静默。
// 也不在这里直接修 —— 加规则要管理员权限，会弹 UAC，
// 让用户在还没搞清楚状况的时候先吃一个 UAC 弹窗是不礼貌的。
// 前置声明：两个提权入口定义在下面，而启动检查要用它们。
// 提权跑一次 --fix-firewall 的结果。
// 三态而不是 bool：菜单那边要区分「用户取消了 UAC」（什么都没发生）
// 与「跑完了、规则真的加上了」（可以主动重连让它生效）。
enum class FirewallFixOutcome { NotStarted, StartedFailed, StartedOk };
FirewallFixOutcome elevateAndRunFixFirewall();
bool elevateAndRunCleanFirewallRules();
bool setAutoStart(bool enable);   // 前置声明：卸载清理要用

// 等提权出来的那一份跑完，**期间继续派发消息**。
//
// 为什么不能直接 WaitForSingleObject(..., 20000)：这两个提权入口都是在
// **主线程**上调的（菜单回调 / 启动提示回调）。一次等满 20 秒的话，
// 整个托盘消息循环停摆 —— 串流中音频断供，看门狗每秒刷一条"主循环卡住"
// 的误报。用户看到的是"点了连接诊断，声音卡了二十秒"。
//
// 改成 100ms 一小步：每步之间 PeekMessage 派发一次，UI 保持响应。
// 命令行模式下没有窗口和消息队列，PeekMessageW(nullptr,...) 会直接返回
// FALSE，只是空转 —— 无害，所以不需要为"有没有主循环"分支。
// （2026-10-23 外部审查 P2-5，2026-10-24 修）
bool waitProcessPumping(HANDLE proc, DWORD totalMs) {
    const DWORD kStep = 100;
    if (WaitForSingleObject(proc, 0) == WAIT_OBJECT_0) return true;
    if (totalMs == 0) return false;
    // ★ 用墙钟 deadline 而不是累计 slice：DispatchMessageW 里若进了模态窗
    //   或长回调，那段时间原来完全不计入 elapsed，20 秒上限会被突破。
    //   （2026-11-28 外部审查 P2-8）
    // 用 GetTickCount64 而非 steadyNowMs：后者定义在本函数之后，
    // 而且两者都是单调时钟，墙钟 deadline 语义一致。
    const ULONGLONG deadline = GetTickCount64() + static_cast<ULONGLONG>(totalMs);
    for (;;) {
        const ULONGLONG now = GetTickCount64();
        if (now >= deadline) return false;       // 墙钟超时，不等了
        const long long left = static_cast<long long>(deadline - now);
        const DWORD slice = static_cast<DWORD>((std::min)(left, static_cast<long long>(kStep)));
        const DWORD r = WaitForSingleObject(proc, slice);
        if (r == WAIT_OBJECT_0) return true;      // 结束了
        if (r != WAIT_TIMEOUT) return false;      // 句柄异常

        // 派发消息：**有上限地排空**，不是只取一条、也不无限抽干。
        //
        //   · 只取一条（原来的写法）：每个 100ms 片只处理 1 条，
        //     消息密集时排空速度只有 10 条/秒，界面会明显迟钝。
        //   · 无限抽干：TrayIcon::pump 的注释解释过风险 ——
        //     菜单回调调 TrackPopupMenu（自带模态循环），抽干会让
        //     下一条 WM_TRAY_CALLBACK 在菜单里被派发，嵌套弹菜单，
        //     且"断开"分支会拆掉正在跑着的会话，有 use-after-free 风险。
        //
        //   16 条/片的上限：正常 UI 消息远达不到，足以保持响应；
        //   又不会在极端情况下一次钻进很深的嵌套。
        //   （2026-10-24 复查建议改成 while 排空；这里取有界版本，
        //    兼顾排空速度与既有的防重入约束。）
        constexpr int kMaxMsgsPerSlice = 16;
        MSG msg;
        for (int i = 0; i < kMaxMsgsPerSlice; ++i) {
            if (!PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) break;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
}

// 播放期间把系统时钟精度提到 1ms。
//
// 为什么需要：Windows 默认时钟粒度是 15.6ms，会让 std::this_thread::sleep_for
// 实际睡成两倍长 —— 主循环从设计的 20ms 变成 ~30ms，而音频 pacer 的发送节拍
// 也跟着从 8ms 拉长到 ~30ms（发包变成一批一批的，对 150ms 这种浅缓冲不友好）。
// 实测：开启后主循环单轮耗时 37ms → 21ms，回到设计值。
//
// 功耗考量（查过微软文档与社区实测）：
//   - Win10 2004 起，这个调用**只影响本进程**，不再拖累整个系统；
//   - Win11 下本进程窗口被遮挡/最小化时，系统会自动收回高精度；
//   - 但它确实会阻止 CPU 进入省电态 —— 所以**只在播放期间开、停止立刻关**，
//     不播放时零成本。这才是关键：待机/空闲时这个程序不占任何时钟开销。
//
// 必须成对调用；用 static 保证幂等，避免 begin/end 配不上。
void setHighResTimer(bool on) {
    static bool active = false;
    if (on == active) return;
    if (on) timeBeginPeriod(1);
    else    timeEndPeriod(1);
    active = on;
    logLine(on ? "时钟精度已提到 1ms（播放期间）"
               : "时钟精度已恢复默认（停止播放）");
}

// ★ Win11 的后台定时器打折：显式豁免（一次性，进程级）。
//
//   官方文档（SetProcessInformation / PROCESS_POWER_THROTTLING_STATE）：
//   Win11 默认对「窗口被完全遮挡 / 最小化 / 不可见，且无可闻音频」的进程
//   **忽略其 timeBeginPeriod 请求**。本程序只采集不渲染，恰好落在
//   「non-audible」里；而串流时它几乎总在后台 —— 上面的 1ms 提精度的
//   效果在 Win11 后台会被系统收回，主循环节拍退回 ~15.6ms，浅缓冲
//   （130-150ms 档）比 Win10 更容易爆音。
//   「Always honor Timer Resolution Requests」的官方写法是：
//     ControlMask = PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION
//     StateMask   = 0        // 0 = 关掉「忽略定时器」这个节流
//   仅 Win11 22H2+ 认识这个位；老系统返回失败（参数无效），无副作用。
//   注意这不破坏「只在播放期间提精度」的既有节制 —— 这里只是解除
//   「后台打折」，没有活动请求时依然零成本。
//   （2026-10-24 对比 WinAirCast 后补：他们宣传的 MMCSS 调度与这件事
//    是两个正交的问题 —— 那个解决「醒了抢得到 CPU」，这个解决「按时醒」。）
void exemptWin11TimerThrottling() {
#ifndef PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION
#define PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION 0x4
#endif
    PROCESS_POWER_THROTTLING_STATE pt{};
    pt.Version     = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    pt.ControlMask = PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
    pt.StateMask   = 0;
    if (!SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling,
                               &pt, sizeof(pt))) {
        // 老 Windows 不认识这个位 —— 本来就没有后台打折，不用管。
        logLine("Win11 定时器豁免未生效（本系统不需要或暂不支持）");
    }
}

// ★ 播放期间把**主线程（pacer 所在线程）挂进 MMCSS「Pro Audio」调度类**。
//
//   与 setHighResTimer 成对使用（同开同关）。解决的是另一个问题：
//   timeBeginPeriod 只保证「按时醒」，CPU 被编译 / 游戏 / 导出占满时，
//   醒了也未必抢得到时间片 —— RTP 发送节拍照样断。MMCSS 让线程在
//   就绪时获得高优先级调度（受系统管制，不会饿死别人），这正是
//   商业竞品宣传的「Pro Audio 调度」。
//   主线程同时跑着托盘 UI / 扫描 / 模态菜单 —— 优先级提升只作用于
//   「就绪待跑」的时刻，阻塞调用（扫描、菜单）不占 CPU，不会因此
//   变得更占；但「把 pacer 挪到专用线程」仍是更彻底的架构方向，
//   这里先不动主循环骨架。
//   失败（返回 0）只是拿不到提升，不影响功能。
//   （2026-10-24 对比 WinAirCast 后补）
void setPacerThreadPriority(bool on) {
    static HANDLE mmcss = nullptr;
    if (on && !mmcss) {
        DWORD taskIdx = 0;   // 官方要求：首次调用必须传 0
        mmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIdx);
    } else if (!on && mmcss) {
        AvRevertMmThreadCharacteristics(mmcss);
        mmcss = nullptr;
    }
}

// 启动自检需要的三个结论，一次 COM 枚举算齐。
//
// 三个判据分别来自 firewallRuleExists / findStaleFirewallRules /
// findOtherCopies —— 合并时**语义一字未改**，只是把「读 Name +
// ApplicationName」这一遍复用给三处消费。原来那三个函数仍然保留：
// 别处（清理、修复）还在用它们单独的版本。
struct FirewallStartupFacts {
    bool ruleOk = false;                      // 有没有指向当前 exe 的放行规则
    std::vector<std::wstring> stale;          // 该删的规则名
    std::vector<std::wstring> otherCopies;    // 指向另一份「确实存在」副本的路径
};

FirewallStartupFacts inspectFirewallRulesAtStartup() {
    FirewallStartupFacts f;

    // exe 路径（宽字符，ACP）—— 与 findStaleFirewallRules 里的取法一致
    std::wstring curExe;
    {
        const std::string p = exePath();
        const int need = MultiByteToWideChar(CP_ACP, 0, p.c_str(), -1, nullptr, 0);
        if (need > 1) {
            curExe.resize(static_cast<size_t>(need));
            MultiByteToWideChar(CP_ACP, 0, p.c_str(), -1, curExe.data(), need);
        }
    }

    const std::wstring prefix(
        kFirewallRuleName, kFirewallRuleName + std::strlen(kFirewallRuleName));
    const std::wstring exact(
        kFirewallRuleName, kFirewallRuleName + std::strlen(kFirewallRuleName));

    // 一趟枚举：把三处需要的信息都收下
    std::vector<std::wstring> ours;      // 前缀匹配的全部规则名
    std::vector<bool>        isCurrent;  // 是否指向当前 exe
    std::vector<bool>        aliveOther; // 指向的另一份文件是否仍存在
    std::vector<FirewallRuleValidity> validity; // 有效/无效/属性读取失败
    std::vector<std::wstring> otherPaths;// 指向的另一份的路径（去重后）

    forEachFirewallRule([&](INetFwRule* rule) -> bool {
        BSTR name = nullptr;
        if (SUCCEEDED(rule->get_Name(&name)) && name) {
            const std::wstring wide(name);
            if (wide.size() >= prefix.size() &&
                wide.compare(0, prefix.size(), prefix) == 0) {
                auto validityRule = inspectFirewallRuleValidity(rule);
                BSTR appPath = nullptr;
                bool appKnown = false;
                bool sameAsCurrent = false;
                bool otherFileExists = false;
                std::wstring otherPath;
                if (SUCCEEDED(rule->get_ApplicationName(&appPath)) &&
                    appPath && *appPath) {
                    appKnown = true;
                    sameAsCurrent = (_wcsicmp(appPath, curExe.c_str()) == 0);
                    if (!sameAsCurrent) {
                        otherPath = appPath;
                        otherFileExists =
                            (GetFileAttributesW(appPath) != INVALID_FILE_ATTRIBUTES);
                        if (otherFileExists &&
                            validityRule == FirewallRuleValidity::Valid) {
                            // 与 findOtherCopies 相同的去重
                            if (std::find(otherPaths.begin(), otherPaths.end(),
                                          otherPath) == otherPaths.end()) {
                                otherPaths.push_back(otherPath);
                            }
                        }
                    }
                }
                if (appPath) SysFreeString(appPath);
                if (!appKnown) validityRule = FirewallRuleValidity::Unknown;
                ours.push_back(wide);
                isCurrent.push_back(sameAsCurrent);
                aliveOther.push_back(otherFileExists);
                validity.push_back(validityRule);
            }
        }
        if (name) SysFreeString(name);
        return true;   // 收齐全部，不提前停
    });

    // ---- 判据 1：有没有指向当前 exe 的有效规则（= firewallRuleExists）----
    // 带序号的重复规则也能放行；只要它有效且指向当前 exe，就不该再提示修复。
    // 分组 A 仍会优先保留精确名，但「已放行」不以名字是否带编号为前提。
    for (size_t i = 0; i < ours.size(); ++i) {
        if (isCurrent[i] && validity[i] == FirewallRuleValidity::Valid) {
            f.ruleOk = true;
            break;
        }
    }

    // ---- 判据 2：哪些该删（= findStaleFirewallRules）----
    std::vector<bool> keep(ours.size(), false);
    // 分组 B：指向别的 exe —— 只有那个文件**已经不在了**才删
    for (size_t i = 0; i < ours.size(); ++i) {
        if (isCurrent[i]) continue;
        keep[i] = aliveOther[i] && validity[i] == FirewallRuleValidity::Valid;
    }
    // 分组 A：只留一条指向当前 exe 的规则；全部 Invalid 时也保留一条，
    // 避免把该 exe 的同名规则清空。Unknown 不删。
    size_t keepCurrentIdx = static_cast<size_t>(-1);
    for (size_t i = 0; i < ours.size(); ++i) {
        if (!isCurrent[i] || validity[i] == FirewallRuleValidity::Unknown) continue;
        if (keepCurrentIdx == static_cast<size_t>(-1)) keepCurrentIdx = i;
        if (ours[i] == exact) { keepCurrentIdx = i; break; }
    }
    if (keepCurrentIdx != static_cast<size_t>(-1)) keep[keepCurrentIdx] = true;

    for (size_t i = 0; i < ours.size(); ++i) {
        if (!keep[i] && validity[i] != FirewallRuleValidity::Unknown)
            f.stale.push_back(ours[i]);
    }

    // ---- 判据 3：另一份副本在哪（= findOtherCopies）----
    f.otherCopies = std::move(otherPaths);

    return f;
}

void checkFirewallRuleAtStartup() {
    // 一次启动最多弹**一个**窗口 —— 两个提示框叠着弹只会让用户烦。
    // 所以几件事（"还没放行" / "有陈旧规则" / "有另一份副本"）先各自算出结论，
    // 再合成一次 MessageBox。
    //
    // ★ 一次枚举算齐三个答案。
    //
    //   原来这里连调三个函数（firewallRuleExists / findStaleFirewallRules /
    //   findOtherCopies），每一个都独立做一遍**全量防火墙规则 COM 枚举** ——
    //   启动时三次、每次遍历全部入站规则。规则多的机器（装过一堆软件的）
    //   能感觉到启动那一下的顿挫。
    //   （2026-10-23 外部审查 P3，2026-10-24 修）
    //
    //   合并时**三个判据一字未改**，只是把「读 Name + ApplicationName」
    //   这一遍复用给三处消费。分组决策（哪个保留、哪个算陈旧）仍沿用
    //   原来的两趟结构：先收齐再分组，因为「留哪条」得看全同组。
    const FirewallStartupFacts facts = inspectFirewallRulesAtStartup();
    const bool ruleOk = facts.ruleOk;
    const int staleCount = static_cast<int>(facts.stale.size());


    // ★ 还要单独查「本机有没有另一份副本」——不能挂在 staleCount 上。
    //
    // 分组逻辑会把「指向另一份**仍存在**副本」的规则判为保留（那是刻意的：
    // 活着的另一份是条合法放行），所以两份并存时 staleCount 恰好是 0。
    // 原来这里直接 return，于是「另一份在哪」的提示永远不会出现 ——
    // 而那正是它唯一该出现的场景。
    const std::vector<std::wstring> others = facts.otherCopies;

    // 三件都没问题才静默。绝大多数启动走这条路 —— 不能每次开机都弹框烦人。
    if (ruleOk && staleCount == 0 && others.empty()) return;

    const wchar_t kNLw = static_cast<wchar_t>(10);
    std::wstring tip;
    bool wantFixOnYes = false;     // 点「是」= 修复放行（要提权）
    bool wantCleanOnYes = false;   // 点「是」= 清理陈旧规则

    if (!ruleOk) {
        logLine("启动检查: 本程序尚未被防火墙放行，可能影响连接");
        tip += i18n::trw("AirPlay Bridge 还没有被防火墙放行。");
        tip += kNLw; tip += kNLw;
        tip += i18n::trw("这会让声音连不上或频繁中断。");

        // 如果本机存在指向**另一份副本**的放行规则，说清楚 ——
        // 否则用户会疑惑「我明明配好了，怎么还提示」。
        // 放行规则按 exe 完整路径记，两份副本会互相顶掉对方的设置：
        // 谁点一次修复就把另一份的规则覆盖掉，于是两份轮流提示。
        if (!others.empty()) {
            // 把「另一份到底在哪」直接摆出来 —— 只说「建议只保留一份」，
            // 用户根本不知道该删哪个文件。
            logLine("启动检查: 检测到另一份副本占用了放行设置（两份会互相顶）");
            tip += kNLw; tip += kNLw;
            // 外层已经判过 !others.empty()（见上面），这里不必再判一次 ——
            // 原来这里嵌了一层同条件的 if，内层恒真、else 分支不可达。
            tip += i18n::trw("本机还有另一份 AirPlay Bridge，占着网络放行设置：");
            tip += kNLw;
            for (size_t i = 0; i < others.size() && i < 2; ++i) {
                tip += L"    ";
                tip += others[i];
                tip += kNLw;
            }
            tip += kNLw;
            tip += i18n::trw("两个文件不能同时用（放行设置只能指向一个），");
            tip += kNLw;
            tip += i18n::trw("而且会互相顶掉，所以每次打开都提示。");
            tip += kNLw;
            tip += i18n::trw("请删掉上面那个不用的，再用你常用的这个打开。");
        }
        wantFixOnYes = true;
    }

    if (staleCount > 0) {
        logLine("启动检查: 检测到 " + std::to_string(staleCount) +
                " 条多余的防火墙规则（同一条放行被重复添加，或指向旧文件）");
        // 已经有主提示时隔一行再追加，读起来是两段而不是一串。
        if (!tip.empty()) { tip += kNLw; tip += kNLw; }
        tip += i18n::trw("检测到 ") + std::to_wstring(staleCount) +
               i18n::trw(" 条多余的网络放行设置（重复添加，或指向已不存在或已更换位置的文件）。");
        tip += kNLw; tip += kNLw;
        tip += i18n::trw("它们不影响使用，但会让系统里的设置变乱。");
        wantCleanOnYes = true;
    }

    // 点「是」做什么，由上面哪几件事成立决定。
    // 三件事都成立（没放行 + 有陈旧规则）时：提权拉起的那一份跑完
    // --fix-firewall 之后顺带把陈旧规则也清掉，所以这里只提一个请求 ——
    // 用户只看到一次 UAC，再点一下就好。
    if (wantFixOnYes) {
        tip += kNLw;
        tip += i18n::trw("点「是」立即修复（需要管理员权限）。");
        tip += kNLw; tip += kNLw;
        tip += i18n::trw("也可以稍后从托盘菜单点「更多设置 › 连接诊断」。");
    } else {
        tip += kNLw;
        tip += i18n::trw("点「是」清理，点「否」跳过。");
    }

    // MB_SETFOREGROUND：托盘程序没有前台窗口，不加的话弹窗可能被压在别的
    // 窗口后面，用户只看到进程一闪而过。
    const int r = promptUser(tip.c_str(), kAppDisplayNameW,
                              MB_YESNO | MB_ICONWARNING | MB_SETFOREGROUND);
    if (r != IDYES) {
        if (staleCount > 0) logLine("用户选择跳过陈旧防火墙规则清理");
        return;
    }

    if (wantFixOnYes) {
        logLine("用户在启动提示里选择了立即修复，请求提权添加防火墙入站规则");
        // 提权那一份会在加完规则后顺带清理陈旧规则（见 runFixFirewall）。
        elevateAndRunFixFirewall();
    } else if (wantCleanOnYes) {
        logLine("用户在启动提示里选择了清理陈旧防火墙规则，请求提权");
        elevateAndRunCleanFirewallRules();
    }
}


// --fix-firewall 的入口（被提权拉起的那一份跑它）。
//
// 约束：这一份**不起托盘图标、不跑主循环** —— 做完就退。
// 用户点了菜单总得有反馈，所以做完必须弹一个 MessageBox；
// 提权进程一闪而过会让人以为没生效。
// quiet = true 时不弹提示框，只写日志 —— 给安装程序用。
// 用户在等安装完成，不该再冒一个框让他点；失败与否有日志，
// 而且程序启动时的自检还会再提示一次（有兜底）。
int runFixFirewall(bool quiet = false) {
    logLine("--fix-firewall: 开始添加防火墙入站规则");

    // ★ 顺序是「先加新的、成功了再删旧的」，不是「先删后加」。
    //
    //   原来是先 deleteFirewallRuleByName() 再 netsh add。在受组策略约束的
    //   机器上（域环境禁止本地防火墙规则写入），add 会失败 —— 而此时
    //   能用的规则**已经被删光了**。用户点了「连接诊断」，结果比不点还糟：
    //   放行规则从「有一条能用的」变成「零条」。
    //   （2026-10-23 外部审查 P2-4，2026-10-24 修）
    //
    //   现在的顺序：
    //     ① 当前 exe 的规则已经在（firewallRuleExists 会核对 program= 路径，
    //        不只是名字）→ 什么都不用做，规则本来就是对的；
    //     ② 否则先 add；add 成功了才删同名旧规则。
    //        这样任何一步失败都不会让「能用的规则」变少。
    //
    //   为什么不能「先加后删」直接照搬：netsh 遇到重名会自动加序号
    //   （"… UDP 1"、"… UDP 2"），所以必须先判存在，否则每次点修复都会
    //   多堆一条，越积越多。
    const bool already = firewallRuleExists();

    // 直接跑 netsh.exe（不走 cmd.exe）：绝对路径 + 参数全部带引号，
    // cmd 的引号剥离规则反而会咬到 program= 里那个带空格的路径
    // （实测 "C:\...\cmd.exe /c "C:\...\netsh.exe" ..." 会报
    //   「不是内部或外部命令」，退出码 1）。
    const std::string cmd = netshAddRuleArgs(true);
    int rc = 0;
    if (already) {
        logLine("--fix-firewall: 已有指向当前程序的放行规则，跳过添加");
    } else {
        logLine("--fix-firewall: 执行 " + cmd);
        rc = runCommandLine(cmd);
        // ★ 这里**绝对不能**再调 deleteFirewallRuleByName()。
        //
        //   v1.5.39 我把它从「先删后加」改成「先加后删」，本意是让 add 失败时
        //   别把规则删光。但 deleteFirewallRuleByName() 的语义是
        //   「按名字前缀删掉**全部**」—— 它不看 program=，
        //   所以刚 add 成功的那一条也名列其中，紧接着就被删掉了。
        //
        //   后果链（2026-10-24 复查指出，P1）：
        //     无规则的机器（首次安装 / 换了位置 —— 正是「连接诊断」的主场景）
        //       add 成功 → 删光 → 规则 0 条
        //     而 rc 取自 add（成功），界面弹出「已添加防火墙入站规则」。
        //     用户看到"修好了"，实际连不上，且每次启动都被提示未放行。
        //   **比原来那个缺陷更糟**：原缺陷只在 add 失败时归零（窄），
        //   这个在 add 成功时归零（几乎所有人）。
        //
        //   而且它本来就是**冗余**的：紧接着的 cleanStaleFirewallRules()
        //   已经正确处理「指向旧路径 / 已删除副本」的规则（分组 B）
        //   和「同指向的重复规则」（分组 A），并且它读 program=、
        //   能精确到"只删该删的"。按名字全删做不到这件事 ——
        //   deleteFirewallRuleByName 自己的注释里就写着这一点。
        if (rc != 0) {
            logLine("--fix-firewall: 添加失败，保留原有规则不动");
        }
    }

    // 顺手把陈旧规则清掉：这一份已经是管理员了，而启动检查里
    // 「还没放行 + 有陈旧规则」那一路就是靠这里一次性收拾干净的
    // —— 用户不会被要求点两次 UAC。
    cleanStaleFirewallRules();

    int exitCode = 0;
    std::string title;
    std::string msg;
    if (rc == 0) {
        // already / 新加 分开写日志和文案 —— 用户点「修复」结果什么都没变
        // 却被告知「已添加」，下次就不知道该不该相信这个提示了。
        logLine(already ? "放行规则本来就指向当前程序，无需改动"
                        : "已添加防火墙入站规则（允许接收端回连）");
        title = "AirPlay Bridge";
        msg  = already ? i18n::tr("放行规则本来就是对的，程序正在重连。")
                       : i18n::tr("已修复，程序正在重连。");
        msg += char(10);
        msg += char(10);
        msg += already ? i18n::tr("本机已有本程序的放行规则，无需重复添加。")
                       : i18n::tr("已添加防火墙入站规则，允许接收端回连本机做时钟同步。");
        msg += char(10);
        // 规则对已经建立的连接不一定立刻生效，所以提醒一句，
        // 而不是让用户对着一动不动的界面猜。
        msg += i18n::tr("若仍连不上，请断开后重新连接一次（或重启程序）。");
    } else {
        logLine("--fix-firewall: 添加防火墙入站规则失败（返回值 " +
                std::to_string(rc) + "）");
        title = "AirPlay Bridge";
        msg  = i18n::tr("修复失败：无法添加防火墙入站规则。");
        msg += char(10);
        msg += char(10);
        msg += i18n::tr("请确认在弹出的用户账户控制窗口中选择了「是」。");
        exitCode = 1;
    }

    // MessageBoxW 需要宽字符，从 UTF-8 转过去（源码含中文，
    // 走 A 版会按系统代码页解码，这里显式转）。
    auto toWide = [](const std::string& s) {
        int need = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
        if (need <= 1) return std::wstring();
        std::wstring w(static_cast<size_t>(need), 0);   // need 含 NUL，见 screenText
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), need);
        w.resize(static_cast<size_t>(need - 1));
        return w;
    };
    if (!quiet) {
        promptUser(toWide(msg).c_str(), toWide(title).c_str(),
                   MB_OK | MB_SETFOREGROUND);
    } else {
        logLine("--fix-firewall: 静默模式，跳过提示框");
    }
    return exitCode;
}

// --clean-firewall-rules 的入口（被提权拉起的那一份跑它）。
//
// 只做一件事：删掉指向旧文件的同名放行规则，然后弹提示、退出。
// 同样不起托盘、不跑主循环 —— 与 --fix-firewall 一个待遇。
//
// 为什么不就地用 INetFwPolicy2::Remove()：不是接口不好用，是 netsh
// 的命令行跟日志里给用户看的那条能对上，排查时少一层猜测。
// 而且这一条路径本来就在"有问题"时才走，多起一个 netsh 进程无所谓。
int runCleanFirewallRules() {
    logLine("--clean-firewall-rules: 开始清理陈旧防火墙规则");

    const int n = cleanStaleFirewallRules();

    std::string msg;
    if (n > 0) {
        msg  = std::string(i18n::tr("已清理 ")) + std::to_string(n) + i18n::tr(" 条旧的网络放行设置。");
        msg += char(10);
        msg += char(10);
        msg += i18n::tr("它们指向的文件已经不存在了，清理不影响正在使用的放行设置。");
    } else {
        // 走到这里通常有两种情况：读取规则时被挡（GROUP POLICY 禁了
        // INetFwPolicy2），或者删的动作没成功。都如实说。
        msg  = i18n::tr("没有可清理的旧设置，或清理未能完成。");
        msg += char(10);
        msg += char(10);
        msg += i18n::tr("请确认在弹出的用户账户控制窗口中选择了「是」。");
    }

    promptUser(screenText(msg).c_str(), kAppDisplayNameW,
                MB_OK | MB_SETFOREGROUND);
    // 提示框不是失败信号 —— 与 --fix-firewall 那里不同，这里没有"失败"的
    // 概念（没东西可删也是正常结束）。
    return 0;
}

// 提权拉起自己跑 --fix-firewall。用户会看到一次 UAC 弹窗 ——
// 加防火墙规则必须管理员，这个弹窗省不掉。
// 返回值只表示「有没有把提权请求递出去」，不代表规则加成功了
// （结果由那一份自己弹的 MessageBox 告知用户）。
FirewallFixOutcome elevateAndRunFixFirewall() {
    const char QC = '"';
    std::string params = "--fix-firewall";

    // exePath() 按值返回 std::string —— 必须落到命名变量上再取 c_str()。
    // 写成 sei.lpFile = exePath().c_str() 的话，临时对象在语句结束时析构，
    // ShellExecuteExA 拿到的指针指向已释放的堆块（路径几乎总超过 SSO 的
    // 15 字符，不可能是短字符串优化）。今天能跑只是因为那块内存还没被复用，
    // 任何堆活动（杀软 hook、CRT 差异）都会让 UAC 拉起乱码路径。
    const std::string exe = exePath();

    SHELLEXECUTEINFOA sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask  = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
    // NULL = 当前显示的窗口，系统自己挑一个父窗口挂 UAC 弹窗
    sei.hwnd   = nullptr;
    sei.lpVerb = "runas";
    sei.lpFile = exe.c_str();
    sei.lpParameters = params.c_str();
    sei.nShow  = SW_SHOWNORMAL;

    if (!ShellExecuteExA(&sei)) {
        const DWORD err = GetLastError();
        // 用户在 UAC 弹窗里点了「否」—— 这不是错误，是用户的选择。
        // 必须静默处理并写日志：不弹提示就让人干等才是真问题。
        if (err == ERROR_CANCELLED)
            logLine("已取消防火墙修复（UAC 弹窗被拒绝）");
        else
            logLine("拉起防火墙修复失败（错误码 " + std::to_string(err) + "）");
        return FirewallFixOutcome::NotStarted;
    }

    // 等那一份跑完再回收句柄。**不能 WaitForSingleObject INFINITE**：
    // 它在等用户点 MessageBox，可能停很久。
    // 也不能一次等满 20 秒 —— 这里在主线程上，会把消息循环整段停掉，
    // 串流中音频断供（见 waitProcessPumping 的说明）。
    if (sei.hProcess) {
        bool ok = false;
        if (waitProcessPumping(sei.hProcess, 20000)) {
            DWORD code = 1;
            if (GetExitCodeProcess(sei.hProcess, &code) && code == 0) {
                logLine("防火墙入站规则已就绪，等待下一轮重连生效");
                ok = true;
            } else {
                logLine("防火墙修复进程返回失败（退出码 " +
                        std::to_string(static_cast<unsigned long>(code)) + "）");
            }
        } else {
            // 还没结束（多半是 UAC 弹窗或结果提示框在等用户）：
            // 结果不确定，不当作成功 —— 调用方不会主动重连。
            logLine("防火墙修复进程仍在运行（等待 UAC / 提示框），不再等待");
        }
        CloseHandle(sei.hProcess);
        return ok ? FirewallFixOutcome::StartedOk : FirewallFixOutcome::StartedFailed;
    }
    return FirewallFixOutcome::NotStarted;
}

// 提权拉起自己跑 --clean-firewall-rules（清理陈旧规则）。
//
// 与 elevateAndRunFixFirewall 同一套路，只是换参数 —— 这里不复用它
// 是因为两者的日志文案、返回语义不同，硬套会让"谁在清理、谁在添加"
// 在日志里分不清。用户同样会看到一次 UAC 弹窗。
bool elevateAndRunCleanFirewallRules() {
    std::string params = "--clean-firewall-rules";

    // 同上：exePath() 是临时对象，必须先落到命名变量再取 c_str()。
    const std::string exe = exePath();

    SHELLEXECUTEINFOA sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask  = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
    sei.hwnd   = nullptr;
    sei.lpVerb = "runas";
    sei.lpFile = exe.c_str();
    sei.lpParameters = params.c_str();
    sei.nShow  = SW_SHOWNORMAL;

    if (!ShellExecuteExA(&sei)) {
        const DWORD err = GetLastError();
        // 用户在 UAC 弹窗里点了「否」—— 这是用户的选择，不是错误。
        if (err == ERROR_CANCELLED)
            logLine("已取消清理陈旧防火墙规则（UAC 弹窗被拒绝）");
        else
            logLine("拉起陈旧防火墙规则清理失败（错误码 " +
                    std::to_string(err) + "）");
        return false;
    }

    // 同 --fix-firewall：等一小会儿且期间继续派发消息。
    if (sei.hProcess) {
        if (waitProcessPumping(sei.hProcess, 20000)) {
            DWORD code = 1;
            if (GetExitCodeProcess(sei.hProcess, &code) && code == 0)
                logLine("陈旧防火墙规则清理进程已结束");
            else
                logLine("陈旧防火墙规则清理进程返回失败（退出码 " +
                        std::to_string(static_cast<unsigned long>(code)) + "）");
        } else {
            logLine("陈旧防火墙规则清理进程仍在运行（等待 UAC / 提示框），不再等待");
        }
        CloseHandle(sei.hProcess);
    }
    return true;
}

// 卸载前清理系统集成：删掉防火墙放行规则和开机自启项。
//
// 由安装程序在卸载时调用（Inno 的 [UninstallRun]）。这两样都是
// **按 exe 路径**写进系统的 —— 程序被删掉之后，它们会变成指向
// 一个不存在文件的死记录，留着只会让人困惑。
//
// 不弹窗、不起托盘、不读配置；配置和日志**保留**（用户重装还能续上设置）。
// 想彻底清干净的话，卸载说明里写了路径。
//
// 注意它和 --fix-firewall / --clean-firewall-rules 一样要**豁免单实例检测** ——
// 卸载时托盘里那个实例可能还开着，不能被自己挡住。
// 删掉本程序的**全部**防火墙规则（卸载时用）。
//
// ★ 唯一正确的「全删」入口。要删全部就调这个，别自己再写一个。
//
//   历史：这里原来还有个 deleteFirewallRuleByName()，语义注释写着
//   「删掉多余的、**保留**正在起作用的那条」，**但实现是按前缀全删** ——
//   注释和代码根本不是一回事。v1.5.39 我在 runFixFirewall 里按那句注释
//   的意图用了它（以为只会删旧的），结果把刚 add 成功的那条一起删了，
//   规则归零 —— 比它想修的缺陷更糟（v1.5.41 修）。
//   那个函数已整个删除：它没有任何调用点了，留着就是下次再踩的坑。
//
//   真正「只删该删的」是 cleanStaleFirewallRules() —— 它读 program=
//   分组（分组 A 留一条、分组 B 按文件是否存在判断），能做到精确。
void removeAllFirewallRules() {
    const std::wstring prefix(
        kFirewallRuleName, kFirewallRuleName + std::strlen(kFirewallRuleName));
    std::vector<std::wstring> names;
    forEachFirewallRule([&](INetFwRule* rule) -> bool {
        BSTR name = nullptr;
        if (SUCCEEDED(rule->get_Name(&name)) && name) {
            const std::wstring w(name);
            if (w.compare(0, prefix.size(), prefix) == 0) names.push_back(w);
        }
        if (name) SysFreeString(name);
        return true;   // 收齐全部
    });
    for (const auto& n : names) deleteFirewallRuleByNameEx(n);
}

bool runUninstallCleanup() {
    logLine("--uninstall-cleanup: 开始清理系统集成（防火墙规则 / 开机自启）");

    removeAllFirewallRules();
    logLine("--uninstall-cleanup: 防火墙放行规则已清空");

    if (setAutoStart(false))
        logLine("--uninstall-cleanup: 开机自启项已移除");
    else
        logLine("--uninstall-cleanup: 移除开机自启项失败（可能本来就没有）");

    logLine("--uninstall-cleanup: 完成");
    return true;
}

// ============================================================
// 握手超时的防火墙诊断
// ============================================================
// 接收端要主动回连做时钟同步，本机必须有一条入站 UDP 规则。
// 没有这条规则的话，「无主入站 UDP」会被系统静默丢掉：
//
//   RECORD 200 OK 之后，接收端向发送端在 session SETUP 里声明的
//   timingPort / controlPort 发 UDP（NTP 式时钟同步），收不到回话
//   就拿不到时间基准 —— 于是它不回应 stream SETUP。我们这边干等到
//   10 秒超时，界面永远停在「连接中」。
//
// 上游源码里就有这条提示（third_party/airplay2-sender-cpp/src/
// raop_sender.cpp:490 附近的注释）。放行入站规则后同一份 exe
// 3/3 成功 —— 所以这是环境问题，不是协议问题。
//
// 提示只在连续失败够多次之后打一次：重连循环每几秒跑一轮，
// 每轮都写一遍会把日志刷成废纸。

// 连续握手失败计数（每次 launched(false) 加一，连上一次清零）。
std::atomic<int> g_handshakeFailStreak{0};
// 已经提示过防火墙了吗？只提示一次，直到下一次连接成功才复位。
std::atomic<bool> g_firewallHintShown{false};
// 托盘菜单里已经出现过「连接诊断」了吗？
// 出现之后就不再关掉：一旦让用户看见它，menu 每弹一次都去枚举一遍
// 防火墙规则太贵，而且用户点完没成功时这项必须还在（还得能再点）。
std::atomic<bool> g_fixFirewallOffered{false};
// 提示的触发阈值。低于它不提示 —— 偶发一次超时很常见（接收端忙、
// 网络抖一下），先别让用户去翻防火墙。
// 这次启动如果没扫到设备，要不要给个气泡提示。
//
// 只在**首次运行**那一次置起：那时用户面对的是灰图标 + 菜单里
//「尚未扫描到设备」，完全不知道发生了什么，需要一句话说明。
// 之后就靠 tooltip 静态提示即可 —— 重连循环里反复弹气泡是骚扰。
// 用 atomic：主循环消费，启动阶段写入。
std::atomic<bool> g_notifyIfNoDevice{false};

// 音频链路的健康计数器 —— 专门用来定位「杂音 / 爆音」。
//
// 为什么需要：`ring->tryPush()` 在环满时返回 false，而调用处一直忽略返回值，
// 于是「丢帧」这条最经典的爆音线索完全看不见。
// 丢帧 = 音频不连续 = 咔哒/爆裂声；削波 = 波形被削平 = 失真。
// 两个都记下来，主循环每秒汇总一次（见 logAudioHealth）。
std::atomic<uint64_t> g_ringDroppedFrames{0};   // 推不进环、被丢掉的**帧**数
// ↑ 单位是帧，不是样本。ring 里存的是交错样本（帧数 x 2），
//   加进这里之前必须先换算 —— 2026-10-18 之前一直加的是样本数，
//   于是日志「累计 N 帧」立体声下虚报一倍。
std::atomic<uint64_t> g_clippedSamples{0};
// ↑ 名字里的 "Samples" 是历史遗留：实际计的是**峰值触顶的采集块数**
//   （每个回调块里只要出现 >= 32700 的样本就 +1），不是逐样本计数。
//   日志与会话摘要一律按「次」表述，不要写成「个样本」——那是错的。
//   （2026-12-07 复查：会话摘要里曾写成「削波 N 个样本」，已改）
// 诊断用：本窗口内采集到的最大峰值。
// 排查「杂音/爆音」时必须知道**采集侧到底有多大电平** ——
// 如果一直是 0 或接近 0，那问题在采集（比如把音频送到一个没接设备的
// 数字输出上，系统几乎不渲染），而不在后续链路。
// 代际 + mutex：reset/exchange 前已开始计算的旧回调不能把峰值写进新窗口。
PeakWindow g_peakWindow;

// 本地缓冲环的「最低水位」与「见底轮数」—— 爆音的另一半证据。
//
// 为什么需要：环被**推满**（丢帧）早就有计数了，但反方向 —— 环被**抽干** ——
// 一直是静默的。抽干时引擎拿不到足够样本，只能给这一包补零，听感同样是
// 「咔」；而日志里一个字都没有，用户报「爆音」时无法判断问题出在本地缓冲
// （我们自己的时序）还是网络（丢包重传），两者的修法完全不同。
// 2026-11-06 那份反馈日志就卡在这里：13 小时、19 次会话，丢帧和削波都是 0，
// 于是「爆音」既不能证实也不能排除。
//
// 采样点放在每轮 pump() 之后：pacer 刚抽过水，那一刻就是本轮的最低点。
// 水位单位是**帧**（环里存交错样本，除以声道数才是帧）。
std::atomic<long long> g_ringLowFrames{-1};   // 窗口内最低水位；-1 = 本窗口还没采到样
std::atomic<uint64_t>  g_ringEmptyTicks{0};   // 窗口内「抽完剩 0 帧」的轮数

constexpr int kFirewallHintAfterFails = 3;

// 如果本机已经有一条覆盖本程序的入站放行规则，就说明防火墙大概率
// 本程序当前这个 exe 是否已经放行（判据与启动检查完全一致）。
//
// 这里**不要**再写一套宽松的"名字里含 airplay 就算"的判据 ——
// 那会和启动检查得出相反结论（启动说"尚未放行"，超时提示说"已有规则"），
// 同一个问题两个答案，排查时反而误导。统一走 firewallRuleExists()。
bool hasInboundRuleForThisApp() {
    return firewallRuleExists();
}

// 打那条「握手超时，去放行入站 UDP」的诊断提示。
//
// 由 launched(false) 回调调用。计数不到阈值什么都不做；
// 到了阈值、且本机还没有放行规则时写一条。规则已存在则跳过 ——
// 那说明防火墙不是原因，再提示只会误导。
void maybeLogFirewallHint() {
    const int streak = g_handshakeFailStreak.fetch_add(1) + 1;
    if (streak < kFirewallHintAfterFails) return;
    // 只提示一次。用 exchange 原子置位，避免多线程重入时写两遍。
    bool expected = false;
    if (!g_firewallHintShown.compare_exchange_strong(expected, true)) return;

    if (hasInboundRuleForThisApp()) {
        logLine("握手连续超时 " + std::to_string(streak) +
                " 次，但本机已有本程序的入站放行规则 —— 若仍连不上，"
                "请检查接收端与本机是否在同一网段。");
        return;
    }

    std::string msg;
    msg += "握手超时。常见原因：Windows 防火墙拦了本程序的入站 UDP ——";
    msg += char(10);
    msg += "接收端需要通过 UDP 回连本机做时钟同步，收不到就不会回应 stream SETUP。";
    msg += char(10);
    msg += "放行方法（管理员命令提示符）：";
    msg += char(10);
    // 命令行用短名字 "netsh"（用户在终端里敲，PATH 是好的，短的好复制）；
    // 程序自己执行时走绝对路径，见 netshExePath()。
    // 程序路径必须动态取 —— 用户装在哪都有可能。
    msg += "  ";
    msg += netshAddRuleArgs(false);
    msg += char(10);
    // 上面那条命令是给老用户 / 远程排查用的。真正的用户路径是菜单：
    // 没人会去敲命令 —— 所以必须给出菜单里的入口。
    msg += "也可在托盘菜单点「更多设置 › 连接诊断」一键添加规则。";
    logLine(msg);
}

// ============================================================
// 主线程看门狗
// ============================================================
// 问题现场在别人的机器上，抓不到。所以让程序自己报告"卡在哪"。
//
// 做法：主循环每轮把当前时间戳和"正在做的事"写进两个原子变量，
// 看门狗线程每 500ms 检查一次 —— 超过 2 秒没更新就认为主线程卡住了，
// 把最后阶段和已卡住秒数写进日志。
//
// 卡住期间按固定节奏持续记录（每 1 秒一条），所以日志里能直接看出
// 总共卡了多久；恢复正常时再补一条收尾。
std::atomic<long long> g_mainTick{0};   // 主循环每轮更新（steady_clock 毫秒）

// 主循环"当前正在做的事"。这是可能耗时的操作清单 —— 每个值都对应
// 一处已知会阻塞主线程的调用（扫描网段、开采集设备、握手、弹菜单……）。
enum MainPhase : int {
    PHASE_IDLE = 0,        // 空闲（每轮循环开头重置成这个）
    PHASE_SCAN,            // 扫描设备
    PHASE_CAPTURE_OPEN,    // 打开音频采集
    PHASE_CONNECT,         // 建立连接
    PHASE_MENU_OPEN,       // 菜单打开中
    PHASE_NET_PUMP,        // 驱动网络
    PHASE_CAPTURE_STOP,    // 等采集线程退出（卡在这 = 采集停不下来）
    PHASE_COUNT,
};

std::atomic<int> g_phase{PHASE_IDLE};

// 枚举 -> 中文。用数组映射，不要用反斜杠转义拼接。
const char* const kPhaseNames[PHASE_COUNT] = {
    "空闲",
    "扫描设备",
    "打开音频采集",
    "建立连接",
    "菜单打开中",
    "驱动网络",
    "等采集线程退出",
};

inline long long steadyNowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch()).count();
}

// 打点：当前正在做什么。主循环每轮开头重置为"空闲"。
inline void setPhase(MainPhase p) {
    g_phase.store(static_cast<int>(p));
}

// 毫秒 -> 一位小数的秒文本（3400 -> "3.4"）。看门狗日志用。
std::string msToSecsText(long long ms) {
    const long long whole = ms / 1000;
    const long long tenth = (ms % 1000) / 100;
    return std::to_string(whole) + "." + std::to_string(tenth);
}

// 看门狗线程的主体。
//
// 持续记录的逻辑：
//   - 首次发现超时（>2 秒没心跳）立刻记一条，之后每 1 秒再记一条，
//     每条都带上"已经卡了多少秒"，所以最后一条就是卡住的总时长。
//   - 主线程恢复时补一条收尾，写明总共卡了多久。
//   - 没卡住时什么都不写 —— 空闲时不刷屏。
void watchdogLoop() {
    // 800ms 就报。定 2000 会漏掉最常见的卡顿 —— 同步扫网段大约 1~2.5 秒，
    // 刚好卡在 2 秒阈值下面，等于白装。用户点托盘时的「卡一下」就是它。
    constexpr long long kStallMs  = 800;
    constexpr long long kReportMs = 1000;   // 卡住期间每 1 秒记一条

    bool stalled = false;
    long long lastReported = 0;
    long long stalledSince = 0;

    while (!g_stop.load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        if (g_stop.load()) break;

        // 正在等用户回答弹窗：主循环停着是正常的，不算「卡住」。
        //
        // 但**音频还指着心跳定时器活**：弹窗的模态消息循环会把 WM_TIMER
        // 派发到托盘窗口，心跳里调 pumpNonBlocking() 推 RTP。
        // 心跳一停，用户听到的就是「点一下菜单里的东西，声音没了」——
        // 所以这里不能无条件放过，得单独盯心跳还在不在跳。
        // （已实测：MessageBox 模态期间 50ms 定时器照常触发，2.5 秒跳了 40 次。）
        if (g_inUserPrompt.load()) {
            const long long now2 = steadyNowMs();
            const long long tick2 = g_mainTick.load();
            if (tick2 != 0 && now2 - tick2 > kStallMs) {
                if (now2 - lastReported >= kReportMs || lastReported == 0) {
                    lastReported = now2;
                    logLine("弹窗期间音频心跳停了 " + msToSecsText(now2 - tick2) +
                            " 秒 —— 声音会断，检查菜单心跳定时器是否被提前 KillTimer");
                }
            } else {
                stalled = false;
            }
            continue;
        }

        const long long now = steadyNowMs();
        const long long tick = g_mainTick.load();
        // 主线程还没跑起来（启动阶段）时不做判断
        if (tick == 0) continue;

        const long long lag = now - tick;
        if (lag > kStallMs) {
            if (!stalled) {
                stalled = true;
                stalledSince = tick;
                lastReported = 0;
            }
            // 首次立刻记；之后每 1 秒一条，不刷屏
            if (now - lastReported >= kReportMs || lastReported == 0) {
                lastReported = now;
                const int p = g_phase.load();
                const char* name = (p >= 0 && p < PHASE_COUNT) ? kPhaseNames[p] : "未知";
                logLine("主线程无响应 " + msToSecsText(now - stalledSince) +
                        " 秒，最后阶段: " + name);
            }
        } else if (stalled) {
            // 恢复正常：收尾一条，写明总共卡了多久
            stalled = false;
            const int p = g_phase.load();
            const char* name = (p >= 0 && p < PHASE_COUNT) ? kPhaseNames[p] : "未知";
            logLine("主线程恢复（共卡住 " + msToSecsText(now - stalledSince) +
                    " 秒，最后阶段: " + name + "）");
        }
    }
}

bool setAutoStart(bool enable) {
    HKEY key = nullptr;
    const char* runKey = "Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    if (RegOpenKeyExA(HKEY_CURRENT_USER, runKey, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS)
        return false;

    const char* valueName = "AirPlayBridge";
    LONG rc;
    if (enable) {
        std::string cmd = "\"" + exePath() + "\" --last";
        rc = RegSetValueExA(key, valueName, 0, REG_SZ,
                            reinterpret_cast<const BYTE*>(cmd.c_str()),
                            static_cast<DWORD>(cmd.size() + 1));
    } else {
        rc = RegDeleteValueA(key, valueName);
        if (rc == ERROR_FILE_NOT_FOUND) rc = ERROR_SUCCESS;
    }
    RegCloseKey(key);
    return rc == ERROR_SUCCESS;
}

// 读「开机自启」注册表项，返回它里面记的 exe 路径。空 = 没有这一项。
//
// 值的格式是 "<exe 全路径>" --last —— 引号里是路径，后面跟着启动参数。
std::string autoStartExePath() {
    HKEY key = nullptr;
    const char* runKey = "Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    if (RegOpenKeyExA(HKEY_CURRENT_USER, runKey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return std::string();

    char buf[2048] = {};
    DWORD sz = sizeof(buf);
    DWORD type = 0;
    const char* valueName = "AirPlayBridge";
    const LONG rc = RegQueryValueExA(key, valueName, nullptr, &type,
                                     reinterpret_cast<BYTE*>(buf), &sz);
    RegCloseKey(key);
    if (rc != ERROR_SUCCESS) return std::string();

    const std::string v(buf);
    if (!v.empty() && v[0] == static_cast<char>(34)) {   // 开头的引号
        const size_t end = v.find(static_cast<char>(34), 1);
        if (end == std::string::npos) return std::string();
        return v.substr(1, end - 1);
    }
    const size_t sp = v.find(static_cast<char>(32));      // 无引号：取到第一个空格
    return (sp == std::string::npos) ? v : v.substr(0, sp);
}

// 自启是否指向**当前这个 exe**。
//
// 只看「注册表里有没有这一项」是不够的 —— 自启项存的是 exe 的完整路径。
// 用户换了目录、改了文件名、或者删掉旧文件之后，键还在，但它指向的是那个
// 已经不存在的老文件：开机时 Windows 找不到它，会**静默跳过**；
// 而菜单里「开机自启」照样打着勾，用户以为开着、实际从来没启动过。
//
// 所以必须同时比对路径：只有指向当前 exe 才算真的开着。
bool isAutoStartEnabled() {
    const std::string registered = autoStartExePath();
    if (registered.empty()) return false;
    const std::string cur = exePath();
    if (cur.empty()) return false;
    return _stricmp(registered.c_str(), cur.c_str()) == 0;
}

// 系统是否在「任务管理器 → 启动应用」里单独禁用过本项。
//
// Windows 把这类用户/系统决策记在 StartupApproved 里，是个二进制值：
// 第一个字节偶数（02/06）表示禁用，奇数（03/07）表示启用；
// 值不存在说明没被单独动过，按 Run 键本身生效。
//
// 这里只在需要时调用（日志诊断），取不到一律当作"没被禁用"——
// 宁可漏报也不误报。
bool autoStartDisabledBySystem() {
    HKEY key = nullptr;
    const char* k = "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";
    if (RegOpenKeyExA(HKEY_CURRENT_USER, k, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return false;
    BYTE buf[64] = {};
    DWORD sz = sizeof(buf);
    DWORD type = 0;
    const char* valueName = "AirPlayBridge";
    const LONG rc = RegQueryValueExA(key, valueName, nullptr, &type, buf, &sz);
    RegCloseKey(key);
    if (rc != ERROR_SUCCESS || sz == 0) return false;
    return (buf[0] % 2) == 0;
}

// 把开机自启的实际情况记进日志。
//
// 用户报「开机没有自启」时，光看代码猜不出是哪种 ——
// 可能是从没开过、可能是路径失效、也可能是被系统在「启动应用」里禁用了。
// 启动时记一笔，三种情况一眼可分。
// 首次运行时问一次「要不要开机自启」。
//
// 只在这个时机问：用户刚装好、第一次手动打开。开机自启启动的那一份
// （带 --last）绝不会走到这里 —— 每次开机都被问一遍是骚扰。
//
// 用系统的 MessageBox 而不是自绘窗口：这里只要一个二选一，
// 没必要再写一个窗口，也不会显得像来路不明的弹窗。
// 首次运行时问一次界面语言。只问一次，之后在「更多设置 › 语言」里改。
//
// 这个弹窗**不能用 tr()** —— 问的时候语言还没定。
// 所以正文里中英并列，用户自己挑。系统按钮是「是/否」，
// 正文里写清哪个对应哪个，不依赖按钮文字。
// 系统界面语言是不是中文 —— 决定首启语言弹窗的「默认按钮」与「关闭」语义。
//
// 只看主语言 ID（PRIMARYLANGID），繁体/简体都算中文：
// 这里要判断的是「用户看得懂哪种」，不是具体地区。
bool systemUiIsChinese() {
    const LANGID lang = GetUserDefaultUILanguage();
    return PRIMARYLANGID(lang) == LANG_CHINESE;
}

void askLanguageOnFirstRun(BridgeConfig& cfg, const std::string& cfgPath) {
    std::string msg;
    msg += "Choose the interface language.";
    msg += char(10);
    msg += "选择界面语言。";
    msg += char(10); msg += char(10);
    msg += "Yes / 是  ->  中文";
    msg += char(10);
    msg += "No  / 否  ->  English";
    msg += char(10); msg += char(10);
    msg += "You can change it later under \"More settings > Language\".";
    msg += char(10);
    msg += "之后可以在托盘菜单的「更多设置 › 语言」里随时更改。";

    const int need = MultiByteToWideChar(CP_UTF8, 0, msg.c_str(), -1, nullptr, 0);
    std::wstring w(need > 1 ? static_cast<size_t>(need) : 0, 0);
    if (need > 1)
        MultiByteToWideChar(CP_UTF8, 0, msg.c_str(), -1, w.data(), need);

    // 默认按钮跟随系统语言：中文系统默认「是」，其他默认「否」。
    // 原来固定默认「是」—— 英文用户回车就直接进了中文界面。
    const bool sysZh = systemUiIsChinese();
    const UINT flags = MB_YESNO | MB_SETFOREGROUND |
                       (sysZh ? MB_DEFBUTTON1 : MB_DEFBUTTON2);
    const int r = promptUser(w.c_str(), kAppDisplayNameW, flags);

    // 「关闭窗口 / ESC」= 用系统语言，而不是固定英文。
    // 原来只有 IDYES 才算中文，于是中文用户误关一下就被扔进英文界面，
    // 而他从来没选过英文。按系统语言兜底才符合「我只是关掉这个框」的意图。
    const bool zh = (r == IDYES) ? true
                  : (r == IDNO)  ? false
                                 : sysZh;
    cfg.language = zh ? "zh" : "en";
    logLine("首次运行：界面语言选择为 " + cfg.language +
            ((r == IDYES || r == IDNO) ? "" : "（关闭窗口，按系统语言）"));
    if (!cfgPath.empty()) saveConfig(cfgPath, cfg);
}

void askAutoStartOnFirstRun() {
    const wchar_t kNLw = static_cast<wchar_t>(10);
    std::wstring tip;
    tip += i18n::trw("要不要让 AirPlay Bridge 开机时自动启动？");
    tip += kNLw; tip += kNLw;
    tip += i18n::trw("选「是」之后，开机会自动运行并连上上次用过的音箱。");
    tip += kNLw;
    tip += i18n::trw("以后随时可以在托盘菜单里改。");

    const int r = promptUser(tip.c_str(), kAppDisplayNameW,
                              MB_YESNO | MB_SETFOREGROUND);
    if (r == IDYES) {
        // 用户明确要了，写不进去必须当面说：否则下次开机没自动启动，
        // 他只会以为这个选项根本没用。
        if (setAutoStart(true)) {
            logLine("首次运行：用户选择开机自启");
        } else {
            logLine("首次运行：开启开机自启失败（注册表 Run 项不可写）");
            const std::wstring msg = i18n::trw(
                "无法开启开机自启（注册表不允许写入）。以后可以在托盘菜单里重试。");
            promptUser(msg.c_str(), kAppDisplayNameW, MB_OK | MB_ICONWARNING);
        }
    } else {
        logLine("首次运行：用户暂不开启开机自启");
    }
}

void logAutoStartStatus() {
    const std::string registered = autoStartExePath();
    if (registered.empty()) {
        logLine("开机自启：未开启");
        return;
    }
    const std::string cur = exePath();
    const bool sameExe = !cur.empty() && _stricmp(registered.c_str(), cur.c_str()) == 0;
    const bool fileExists = GetFileAttributesA(registered.c_str()) != INVALID_FILE_ATTRIBUTES;

    if (!fileExists) {
        logLine("开机自启：指向的文件已不存在（换位置或改名留下的旧记录）");
    } else if (!sameExe) {
        logLine("开机自启：指向的是另一个程序，本程序没有自启");
    } else if (autoStartDisabledBySystem()) {
        logLine("开机自启：已在系统的「启动应用」里被禁用");
    } else {
        logLine("开机自启：已开启");
    }
}

// 启动时修一次已经失效的自启项。
//
// 只在「有这一项 且 它指向的文件已经不存在」时动手 —— 那明确是换位置留下的
// 死路径。用户当初既然开了自启，把路径更新到当前这个 exe 正是他的意图，
// 所以这里直接改，不弹窗打扰（只写一行日志）。
//
// 其它情况一律不碰：
//   - 没有这一项               -> 用户没开过（或主动关了），不该替他打开
//   - 指向的是另一个**存在**的文件 -> 那是另一个版本在用，别去抢
void fixAutoStartIfStale() {
    const std::string registered = autoStartExePath();
    if (registered.empty()) return;                       // 没开过自启

    if (GetFileAttributesA(registered.c_str()) != INVALID_FILE_ATTRIBUTES)
        return;                                           // 那个文件还在，别动

    const std::string cur = exePath();
    if (cur.empty()) return;
    if (_stricmp(registered.c_str(), cur.c_str()) == 0) return;

    // 先写再报：原来先打「已更新为当前程序」再调 setAutoStart，
    // 写失败时日志和事实相反（旧条目还在，指向已删除的文件）。
    if (setAutoStart(true)) {
        logLine("开机自启原本指向一个已不存在的文件，已更新为当前程序");
    } else {
        logLine("开机自启指向已不存在的文件，且更新失败（注册表不可写）");
    }
}

// ---- 设备过滤与显示 ----
std::vector<AirPlayDevice> filterDevices(const std::vector<AirPlayDevice>& in,
                                         const BridgeConfig& cfg) {
    std::vector<AirPlayDevice> out;
    // 已经收过的 deviceId —— 同一台设备会报多个地址。
    //
    // 一台设备同时有有线和 WiFi 时，mDNS 会从两个地址各答一次，
    // deviceId 相同、host 不同。原来两条都进列表 ——
    // 菜单里就是两台一模一样的 "客厅 HomePod"，点哪个都行但看着像重复。
    // （2026-10-23 外部审查 P3，2026-10-24 修）
    //
    // deviceId 为空时**不去重**：没有可靠标识，按不同设备处理比误合并安全。
    std::vector<std::string> seen;
    for (auto& d : in) {
        if (cfg.hideAppleTV && d.isAppleTV) continue;
        bool ignored = false;
        for (auto& id : cfg.ignoredDeviceIds)
            if (!id.empty() && id == d.deviceId) { ignored = true; break; }
        if (ignored) continue;

        if (!d.deviceId.empty()) {
            bool dup = false;
            for (auto& s : seen) {
                if (s == d.deviceId) { dup = true; break; }
            }
            if (dup) continue;
            seen.push_back(d.deviceId);
        }
        out.push_back(d);
    }
    return out;
}

// 菜单里显示的设备名。
//
// 只要名字就够了。原来还会拼上 "[HomePod AudioAccessory5,1] AP2"
// 这种尾巴，既重复又难懂：
//   名字里本来就带 HomePod，模型号是内部标识，AP2 是协议版本。
//   这些属于诊断信息，该出现在日志和 --list 里，不该塞进菜单。
std::string deviceLabel(const AirPlayDevice& d) {
    if (!d.name.empty()) return d.name;
    return d.host;   // 拿不到名字就退回 IP，至少能区分
}

// 固件的诊断标签："27.2 (1005.13.2)"。
// 缺字段时按有的拼，全空返回空串（老第三方接收端不广播这些键）。
// ★ 只用于日志和「关于」，不参与任何协议判断 —— 见 discovery.h。
std::string deviceFirmwareLabel(const AirPlayDevice& d) {
    if (!d.osvers.empty() && !d.srcvers.empty())
        return d.osvers + " (" + d.srcvers + ")";
    if (!d.osvers.empty()) return d.osvers;
    return d.srcvers;
}

// 已知的「虚拟输出」名字片段。两处用途：
//   1. 判断当前默认设备是否**已经**是虚拟设备 —— 那就直接采它，不必接管；
//   2. 接管时按这张表依次尝试 —— 用户装的未必是 VB-CABLE。
//
// 顺序有讲究：VB-CABLE 最常见，放前面；其余按名称特异性从高到低。
// 只匹配渲染端点（setDefaultRenderDevice 内部只枚举 eRender），不会误切麦克风。
//
// ★ 宁可漏判也不要错判：这张表只用于"要不要接管"和"往哪接管"，
//   真正的成败仍由 setDefaultRenderDevice 的返回值 + 复核决定。
const char* const kVirtualSinks[] = {
    "CABLE Input",     // VB-Audio Virtual Cable（默认推荐的那个）
    "Voicemeeter",     // Voicemeeter / Banana / Potato 的输入通道
    "Virtual Cable",
    "VB-Audio",
    "虚拟音频",         // 部分中文驱动/中文系统显示名
};

bool looksLikeVirtualSink(const std::string& name) {
    for (const char* s : kVirtualSinks)
        if (name.find(s) != std::string::npos) return true;
    return false;
}

// 旧配置只有 eConsole 名字时，保守恢复：只处理当前仍为虚拟设备的角色，
// 原本不同的物理角色不动；名字歧义或查询失败都保留标记。
bool restoreLegacyDefaultRenderRoles(const std::string& originalName, bool fast = false) {
    std::string targetId;
    if (!resolveDefaultRenderDeviceId(originalName, targetId)) return false;
    RenderRoleSnapshot subset;
    for (int role = 0; role < 3; ++role) {
        bool known = false;
        std::string roleName;
        if (!getDefaultRenderDeviceNameForRole(role, roleName, &known) || !known)
            return false;   // 查询失败不能当成角色不存在
        if (roleName.empty()) continue;   // 明确没有该角色，安全跳过
        if (!looksLikeVirtualSink(roleName)) continue;
        if (role == 0) subset.consoleId = targetId;
        else if (role == 1) subset.multimediaId = targetId;
        else subset.communicationsId = targetId;
        subset.mask |= 1u << role;
    }
    return subset.mask == 0 ||
           restoreDefaultRenderRoles(subset, fast ? 1 : 5, fast ? 0 : 50);
}

// 菜单里显示的设备项：名字 + 局域网 IP。
//
// 带上 IP 是为了能区分同名设备 —— 家里有两台同型号 HomePod 时，
// 光看名字分不出哪个是哪个。
std::string deviceMenuLabel(const AirPlayDevice& d) {
    const std::string name = deviceLabel(d);
    if (d.host.empty()) return name;
    // 名字与地址用间隔号分隔，和「关于」窗口同一套排版；
    // 方括号在菜单里看着像复选框残影，去掉更干净。
    return name + "  ·  " + d.host;
}

// ---- 命令行模式的选择 ----
const AirPlayDevice* pickDeviceConsole(const std::vector<AirPlayDevice>& devs) {
    if (devs.empty()) return nullptr;
    if (devs.size() == 1) return &devs[0];

    std::printf("\n发现设备:\n");
    for (size_t i = 0; i < devs.size(); ++i)
        std::printf("  [%zu] %s  %s\n", i + 1, deviceLabel(devs[i]).c_str(),
                    devs[i].host.c_str());
    std::printf("\n选择 [1-%zu, 回车=1]: ", devs.size());
    std::fflush(stdout);

    char line[64] = {};
    if (!std::fgets(line, sizeof(line), stdin)) return &devs[0];
    int n = std::atoi(line);
    if (n < 1 || static_cast<size_t>(n) > devs.size()) n = 1;
    return &devs[static_cast<size_t>(n) - 1];
}

// ============================================================
// 流会话：把采集 + 推流封装起来，托盘和命令行都用它
// ============================================================
// 本机在接收端眼里的设备标识（形如 02:AB:CD:EF:01:23）。
//
// 必须每台机器唯一。此前写死成一个固定 MAC，于是装了本程序的每台电脑
// 在接收端看来都是同一台设备 —— 实测两台同时连会互相顶掉。
//
// 首字节取 02（本地管理地址），不会和真实网卡冲突；随机部分也不暴露本机 MAC。
static std::string g_deviceId;

static std::string makeDeviceId() {
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<int> byte(0, 255);
    const char* fmt = "02:%02X:%02X:%02X:%02X:%02X";
    char buf[18];
    std::snprintf(buf, sizeof(buf), fmt,
                  byte(gen), byte(gen), byte(gen), byte(gen), byte(gen));
    return buf;
}

struct Session {
    BridgeConfig* cfg = nullptr;
    std::string   host;
    std::string   deviceId;
    std::string   deviceName;
    // 对端固件与 AirPlay 实现版本，例如 "27.2 (1005.13.2)"。
    // 来自 mDNS TXT，**只用于显示与日志**。用 IP 直连或 --last 重连时
    // 没有扫描结果，这里就是空 —— 日志会写「未知」，不要凭空填。
    std::string   deviceFirmware;

    // 本次会话没找到可用的虚拟声卡（接管失败）—— 主循环据此弹一次提示。
    // 放这里而不是直接弹：Session 里没有 tray，提示统一由主循环发。
    bool          takeoverUnavailable = false;
    // 接管因「读不到端点快照 / 存不下恢复标记」而没做成。
    // 与 takeoverUnavailable 分开：那类问题装虚拟声卡也修不好，
    // 提示必须说对原因，否则用户会照着错误的指引白折腾。
    bool          takeoverComFailed = false;
    // 采集设备打不开 / 播放中失效。重连循环会一直重试，但用户看不到
    // 「为什么一直连不上、该动哪里」—— 主循环据此挂常驻提示。
    bool          captureDeviceLost = false;

    std::unique_ptr<RingBuffer<int16_t>> ring;
    std::unique_ptr<RaopLoop>            loop;

    // 本次会话的缓冲环是否已经进过数据。
    //
    // 只给「本地缓冲见底」这条诊断用：会话刚建立时环本来就是空的
    // （采集还在往里面灌第一批），那几个 tick 的 0 水位是**正常启动**，
    // 不是欠载。不区分的话，每个会话开头都会记一条「见底」，
    // 这条诊断立刻退化成噪音。进过一次数据之后再看 0，才是真的被抽干。
    bool ringPrimed = false;
    // 会话统计（见 start()/teardown()）：时长、丢帧增量、削波增量、最低水位。
    bool      sessionActive = false;
    long long sessionStartMs = 0;
    uint64_t  sessionDroppedBase = 0;
    uint64_t  sessionClippedBase = 0;
    long long sessionLowFrames = -1;   // -1 = 本次会话没采到水位
    uint64_t  sessionEmptyTicks = 0;   // 本次会话「环被抽干」的轮数
    // 命令行模式：摘要同时打到 stdout（那里没有托盘，也看不到日志文件）。
    bool      echoSummaryToStdout = false;
    std::unique_ptr<RaopSender>          sender;
    std::unique_ptr<WasapiCapture>       capture;
    // 采集侧重采样：把设备采样率转到 44100，
    // 让引擎走 pass-through（绕开它那个线性插值）
    Resampler resampler;
    std::vector<int16_t> resampleBuf;
    std::thread                          producer;

    std::atomic<bool> connected{false};
    // 串流期间把默认播放设备切到虚拟声卡，这样电脑自己不出声，
    // 声音只从 HomePod 出。断开时切回原来的设备。
    // 空字符串表示还没保存过。
    std::string savedRenderDevice;
    // 三角色原端点快照；回滚/启动恢复逐角色复核，不能只看 eConsole。
    RenderRoleSnapshot savedRenderRoles;
    // 用于把"原设备"落盘（崩溃保护）。由外部在启动时注入。
    std::string cfgPath;
    std::atomic<bool> wantReconnect{false};
    std::atomic<bool> running{false};
    // 连接/采集失败后必须尽快拆掉接管、采集和发送线程。
    // 主循环在 pump 返回后消费；同步失败则在 start() 内直接 teardown。
    CleanupState cleanupState;
    // 直连旧 IP 的异步握手失败后，下一轮必须走设备发现，不能永远重试旧地址。
    std::atomic<bool> directHostInvalidated{false};
    std::atomic<bool> usingRememberedHost{false};
    // 失败收尾的 steady_clock 毫秒时间；模态心跳消费时主循环也能重置退避。
    std::atomic<long long> lastFailureMs{0};

    // ---- 无声音时待机 ----
    // 静音满配置的秒数就把整个会话拆掉（接收端屏幕随之熄灭）。
    // 拆掉后不能什么都不做 —— 那样就再也听不到声音、永远不会醒。
    // 所以另开一个轻量采集 standbyEar 只测峰值，听到声音就唤醒。
    // 待机期间不做任何周期性重连试探：那会让屏幕反复亮起，正是要避免的。
    std::atomic<bool> standbyActive{false};   // 已进入待机
    std::atomic<bool> standbyWake{false};     // 待机中听到声音了
    // 唤醒那一刻耳朵读到的峰值 —— 只用于日志取证。
    // 「没放音乐却反复唤醒」时，看这个数是几十还是上万，能立刻分清
    // "噪声误触发" 和 "真的有音频在走"（2026-10-30 排查用）。
    std::atomic<int>  standbyWakePeak{0};
    // 本次会话是「待机唤醒」建起来的吗。
    //
    // 能唤醒说明 standbyEar 刚听到声音 —— 用户此刻**正在播放**。
    // 这种会话里静音后第一个 5 秒窗口就没电平，只能是驱动把环回一起静掉了；
    // 而暂停播放不会产生唤醒，所以这条判据天然不会误伤。
    // 用于「静音掐断采集」的检测，见主循环 5 秒健康检查那段。
    std::atomic<bool> muteCheckFromWake{false};
    // 最近一次"有声音"的 steady_clock 毫秒时间戳。
    // 初值 0 是"从没响过"，主循环会立刻判成静音 —— 所以连接成功时
    // 必须重置为当前时间（见 ev.launched）。
    std::atomic<long long> lastLoudMs{0};
    // 待机期间的轻量采集：只用来唤醒，不推数据。
    std::unique_ptr<WasapiCapture> standbyEar;
    std::thread                    standbyThread;
    // sender->start() 是否**同步**失败过（RAOP 的 UDP 绑定失败会同步调 launched(false)）。
    // 见 start() 末尾的说明。
    std::atomic<bool>              launchSyncFailed{false};
    // 采集启动失败是否已经处理过（避免每轮重复触发重连）。
    CaptureWatchdog                 captureWatchdog;   // 采集健康看门狗（可测）

    // 事件回调（由外部设置）
    std::function<void(bool)>  onConnected;      // true = 已连接
    // 首次连上时调一次（之后置空）—— 用来弹一次性的欢迎提示
    std::function<void(const std::string&)> onFirstConnect;
    std::function<void(const std::string&)> onStatus;

    // skipResolve = true 时由调用方跳过设备扫描（resolveDevice 约 2.5 秒），
    // 复用已知的 host / deviceId / deviceName 直接建会话。
    // 唤醒走的就是这条路：等扫描完开头几秒的声音已经丢了。
    // 清掉待机状态：标志位 + 放掉那路「听声音」的采集。
    //
    // 只要开始建会话就该调它 —— 不管是静音唤醒回来的，还是用户手动点的连接。
    // 留着一个 true 的 standbyActive 会把「异常断线自动重连」永久挡死：
    // 主循环那条重连分支的判据里就带着 !standbyActive。
    void clearStandbyState() {
        standbyActive.store(false);
        standbyWake.store(false);
        if (standbyEar) standbyEar->stop();
        if (standbyThread.joinable()) standbyThread.join();
        standbyThread = std::thread();
        standbyEar.reset();
    }

    // 正常采集和待机唤醒必须听同一路端点，否则用户指定非默认声卡后
    // 会出现「正常播放有声音，待机却永远醒不过来」。
    WasapiCaptureConfig makeCaptureConfig() const {
        WasapiCaptureConfig wcfg;
        if (g_takeoverActive.load()) return wcfg;   // 接管中跟随当前默认（虚拟声卡）
        const std::string wantDev = getCaptureDeviceId();
        if (wantDev.empty()) return wcfg;
        const int need = MultiByteToWideChar(
            CP_UTF8, 0, wantDev.c_str(), static_cast<int>(wantDev.size()),
            nullptr, 0);
        if (need <= 0) return wcfg;
        wcfg.deviceId.resize(static_cast<size_t>(need));
        MultiByteToWideChar(CP_UTF8, 0, wantDev.c_str(),
                            static_cast<int>(wantDev.size()),
                            wcfg.deviceId.data(), need);
        return wcfg;
    }

    void requestCleanup() {
        if (cleanupState.request()) lastFailureMs.store(steadyNowMs());
    }

    bool start(std::string& err, bool skipResolve = false) {
        (void)skipResolve;   // 扫描发生在调用方（tryConnect），这里只记录意图
        // 上一轮异步失败可能还没等到主循环收尾。先清干净，避免把接管、
        // 采集线程或失败标志带进新会话。teardown 会清 host 以触发下次 probe，
        // 但本次 start 仍要使用调用方刚刚选定的目标，所以先保存再恢复。
        const std::string hostBeforeCleanup = host;
        if (cleanupState.consumeFull()) {
            teardown();
            if (host.empty()) host = hostBeforeCleanup;
        }
        // 开始建会话就意味着离开待机 —— 不清的话 standbyActive 会一直挂着，
        // 之后真掉线时自动重连那条路就是死的。
        clearStandbyState();

        // 要开始推流了：提高时钟精度，让主循环跑在设计节奏上。
        setHighResTimer(true);
        setPacerThreadPriority(true);   // 与时钟精度同开（见其说明）

        // wantReconnect 也必须一起清掉。
        //
        // 它是「掉线需要重连」的标志，但 start() 并不经过 teardown()，
        // 所以上一次失败留下的 true 会原样带进这个新会话。
        // 后果：退避循环每 5 秒看到「running && wantReconnect」，
        // 就把这个刚建好的健康会话整个拆掉再重连 —— 永远连不上，
        // 而且表现是「4 秒后会话 stopped、没有任何超时警告」（因为是我们自己拆的）。
        // 重启接收端也没用：毒在我们自己的标志位里。
        wantReconnect.store(false);
        // 先清干净：重复调用或上次失败残留时，producer 可能是个
        // joinable 的空线程，留着会在成员析构时 std::terminate。
        //
        // 但光 join 不够 —— 采集线程只有在 capture->stop() 之后才会退出，
        // 而 capture->stop() 只有 teardown() 会调。掉线那条路不经过 teardown，
        // 于是这里的 join 会等一个永远不会退出的线程，主线程就此死透
        // （表现为托盘菜单没反应 + 状态永远停在"连接中"）。
        // 所以：先停，再 join。
        if (capture) capture->stop();
        if (sender)  sender->stop();
        setPhase(PHASE_CAPTURE_STOP);
        if (producer.joinable()) producer.join();
        producer = std::thread();

        // 音频采集。默认采**系统默认输出设备**这一路 ——
        //（WasapiCaptureConfig 的 mode 是 DefaultOnly；多设备混音的实现
        //  另有未解决的问题，没有启用。）
        // 这样即使某个应用（比如浏览器）被单独指到了别的声卡，
        // 它的声音也能抓到，用户不用去音量合成器里改输出。
        // ★ 接管必须发生在**打开采集之前**。
        //
        // 采集的 deviceId 留空时会去取「此刻的默认输出设备」并绑死在那上面
        // （见 wasapi_capture.cpp 的 open()）。而接管（把默认设备切到 CABLE）
        // 原本是在握手成功后的 onConnected 回调里做的 —— 那时采集早已绑在
        // 原来的扬声器上，不会跟着切。
        //
        // 后果是一条自相矛盾的链：
        //   声音送进 CABLE → 采集还在听扬声器（那儿是静的）→ peak 恒为 0
        //   → 被判静音 → 5 秒待机 → 断开 → 恢复默认设备 → 采集又有声音 → 唤醒
        //   → 每 6 秒循环一次。用户看到的是「卡顿、断开、声音在两边抢」。
        //
        // 所以把接管提到这里：先切默认设备，再打开采集 —— 采集自然落到 CABLE 上。
        // 握手失败时会走 stop()/teardown()，那里本来就有「savedRenderDevice
        // 非空就切回去」的兜底，所以提前接管不会把用户的设备留在 CABLE 上。
        maybeTakeOverRenderDevice();

        capture = std::make_unique<WasapiCapture>(makeCaptureConfig());
        setPhase(PHASE_CAPTURE_OPEN);   // 打点：开采集设备可能耗时
        const bool captureOpened = capture->open(&err);
        // errOut 在成功路径也可能带回退说明（P3-1）：配置的采集端点打不开、
        // 回退默认设备时，WasapiCapture 会把原因写进 err —— 复审 R2 指出
        // 这条以前落在没人读的缓冲区里。成功也要记。
        if (captureOpened && !err.empty()) logLine(err);
        if (captureOpened) captureDeviceLost = false;   // 采集又能打开了：提示过期
        if (!captureOpened) {
            capture.reset();   // 失败路径不留半成品
            // ★ 必须撤销接管 —— 默认设备已经切到 CABLE 了，不撤销就等于
            //   把用户的声音送进一个没人采集的黑洞（P1-3）。
            rollbackTakeover();
            setHighResTimer(false);   // 同样别留着一个不断电的高精度定时器
            setPacerThreadPriority(false);
            return false;
        }

        {
            auto names = capture->deviceNames();
            std::string joined;
            for (size_t i = 0; i < names.size(); ++i) {
                if (i) joined += ", ";
                joined += names[i];
            }
            // 0 台是「连上了但绝对没声音」的确定信号，单独说清楚 ——
            // 原来这条日志会对空列表打「采集 0 台输出设备: 」，
            // 读的人容易以为只是没列出来。
            if (names.empty()) {
                logLine("采集端点列表为空：没有拿到任何输出设备，本次会话不会有声音");
            } else {
                logLine("采集 " + std::to_string(names.size()) + " 台输出设备: " + joined);
            }
        }

        uint32_t inputRate = capture->deviceSampleRate();

        // ring 深度 = 元素个数（int16_t）；引擎按立体声交错消费，
        // 帧数 = 元素数 / 2。1<<15 = 32768 元素 = 16384 帧 ≈ 371ms。
        // 注意：本地 ring 深度与"延迟"不是一回事——延迟是告诉接收端
        // 往后排多久再播，本地缓冲够喂就行，不必跟着延迟一起放大。
        ring = std::make_unique<RingBuffer<int16_t>>(1u << 15);
        ringPrimed = false;   // 新会话从空环开始，「见底」诊断要重新等第一次进数
        loop = std::make_unique<RaopLoop>();

        RaopEvents ev;
        ev.launched = [this](bool ok, const std::string& e) {
            // 连上了：只确认 start() 在采集绑定前建立的接管状态。
            // 这里绝不能迟到重试接管：capture 已经绑好端点，此时再切默认设备
            // 会把系统音频改走虚拟声卡，而采集仍听旧端点，形成“已连接但无声”。
            // 临时接管失败时保持监听复制模式，下一轮会话再尝试。
            if (ok) {
                if (g_takeoverActive.load()) {
                    // 已接管：声音进了虚拟声卡，由我们采集后推给 HomePod，
                    // 电脑自己不出声。
                } else {
                    // 切不过去（没装虚拟声卡、或名字不叫 CABLE Input）。
                    // 这时是「监听复制」模式：系统声音仍然送往默认输出设备，
                    // 程序只是复制一份推给接收端。
                    //
                    // 这里只写日志，不再往 tooltip 上挂括号说明 ——
                    // 托盘 icon 的提示只回答「连的是谁」，混进运行模式的解释
                    // 会让那一行变长又变糊（老板 2026-10-20 要求统一）。
                    // 没装虚拟声卡的后果已经写在 README 与菜单里。
                    logLine("未找到虚拟声卡：无法隔离系统声音，它仍会送往电脑的输出设备");
                }
            }

            connected.store(ok);
            // 握手成功就复位防火墙提示的整套状态：
            // 计数清零、提示解禁 —— 下次真出问题时还能再提示一次。
            if (ok) {
                g_handshakeFailStreak.store(0);
                g_firewallHintShown.store(false);
            } else {
                // 连续失败够多次就写一条可执行的诊断（只写一次）。
                // 见 maybeLogFirewallHint 上方关于入站 UDP 的说明。
                //
                // ★ 失败原因**必须落盘**。
                //   引擎在 launched(false, why) 里给的是具体阶段
                //   （"Could not bind UDP sockets" / "Connection closed by
                //   the device" / RTSP 各步的失败），而此前它只被塞进
                //   tooltip —— 悬停一下就没了，用户回头贴日志时只剩
                //   "握手连续超时 N 次" 这种没有上下文的结论。
                //   日志才是排查的第一手材料，所以原样记一行。
                if (!e.empty()) logLine("握手失败: " + e);
                else            logLine("握手失败（引擎未给出原因）");
                maybeLogFirewallHint();
            }
            // 刚连上：把"最近有声"的时间戳重置成现在。
            // 不重置的话 lastLoudMs 还是 0，主循环一看"距今一亿秒没声音"
            // 就立刻把刚建立的会话拆了 —— 表现为连上即待机。
            if (ok) {
                lastLoudMs.store(std::chrono::duration_cast<std::chrono::milliseconds>(
                                     std::chrono::steady_clock::now().time_since_epoch())
                                     .count());
            }
            if (onConnected) onConnected(ok);
            if (onStatus) {
                // ★ 送出去的是**翻译后**的文案（tooltip / 菜单要跟着界面语言走）；
                //   日志仍写中文 —— 那是排查用的，不跟界面语言变（既有设计）。
                //
                // 连上时拆成三行，和菜单状态区一一对应：
                //
                //     AirPlay Bridge - 已连接
                //     客厅 HomePod
                //     192.168.1.50
                //
                // 单行塞「（设备名：IP）」在长设备名时会被 szTip 的 128
                // 字符上限截掉 IP —— 而 IP 正是用来区分同名设备的那一项。
                // 换行不受这个限制：szTip 支持多行。
                // 设备名过长按菜单同样的 22 字符截断，避免提示框撑得过宽。
                if (!ok) {
                    // 括号化：原因来自引擎、是英文（"Connection closed by the device"），
                // 中文界面下用全角括号把它包起来，读起来是「连接失败（原因）」
                // 而不是中英混排的「连接失败: Connection closed…」。
                onStatus(std::string(i18n::tr("连接失败（")) + e + i18n::tr("）"));
                } else {
                    onStatus(connectedTipBody(deviceName, host,
                                              i18n::tr("已连接"),
                                              22,
                                              g_takeoverActive.load()
                                                  ? i18n::tr("接管")
                                                  : i18n::tr("监听复制")));
                }
            }
            // 首次连上时弹一次气泡。
            // 只在首次 —— 自动重连时不弹，否则隔一会儿蹦一个很烦。
            if (ok && onFirstConnect) {
                onFirstConnect(deviceName);
                onFirstConnect = nullptr;
            }
            if (!ok) {
                // 连接失败：running 必须清掉。
                // start() 是在 sender->start() 之后才置 running=true 的，
                // 而这个回调是 sender->start() 内部同步触发的 ——
                // 如果这里不显式清掉，主循环会把一个失败的会话当成"在跑"，
                // 并且把重连退避重置回 5 秒，形成密集重试。
                running.store(false);
                // ★ 标记「这次失败是 sender->start() 同步触发的」。
                //   launchSyncFailed 在 sender->start() 之前清零、之后检查 ——
                //   否则下面那句无条件 running=true 会把这里刚清掉的状态冲回来，
                //   主循环就把一个 Idle 状态的会话当成在跑（P2-2）。
                launchSyncFailed.store(true);
                wantReconnect.store(true);
                requestCleanup();
                if (usingRememberedHost.load() && !directHostInvalidated.exchange(true)) {
                    logLine("历史地址直连失败，下一轮改为扫描局域网重新定位设备");
                }
            }
        };
        ev.closed = [this]() {
            const bool wasConnected = connected.exchange(false);
            if (onConnected) onConnected(false);
            if (onStatus) onStatus(i18n::tr("连接断开"));
            wantReconnect.store(true);
            requestCleanup();
            if (!wasConnected && usingRememberedHost.load() &&
                !directHostInvalidated.exchange(true)) {
                logLine("历史地址直连失败，下一轮改为扫描局域网重新定位设备");
            }
        };
        ev.pinRequired = [](const std::string&) {};
        ev.credentialsObtained = [](const std::string&, const std::string&) {};

        RaopLogSink log = [](RaopLogLevel lvl, const std::string& m) {
            std::string tag = (lvl == RaopLogLevel::Warn) ? "[W] " : "[i] ";
            logLine(tag + m);
        };

        // 采集侧重采样：把设备采样率转到 44100。
        // 这样引擎走 pass-through，不用它自带的线性插值 ——
        // 那个在高频段失真很重（实测 15kHz 信噪比只有 14dB）。
        const uint32_t kAirPlayRate = 44100;
        bool needResample = (inputRate != kAirPlayRate);
        if (needResample) {
            // 按配置的百分比配重采样器（0 = 关，交给引擎自带的线性插值）
            const int q = cfg ? cfg->qualityLevel : 100;
            resampler.configure(inputRate, kAirPlayRate, q);
            // 品质为 0 时不做重采样，让引擎自己处理
            if (q <= kQualityOff) {
                needResample = false;
            }
        }
        // 告诉引擎送进去的是什么采样率：
        // 我们自己转过 -> 44100（引擎走直通）；没转 -> 原采样率（引擎自己转）
        uint32_t engineInputRate = needResample ? kAirPlayRate : inputRate;

        sender = std::make_unique<RaopSender>(*loop, std::move(ev), std::move(log));
        sender->attachRing(ring.get());
        // 音频链路一句话记清楚 —— 排查「杂音/爆音」时，
        // 第一件要确认的就是「采集多少 Hz、有没有转、引擎收到多少 Hz」。
        logLine("音频链路: 采集 " + std::to_string(inputRate) + " Hz -> 引擎 " +
                std::to_string(engineInputRate) + " Hz" +
                (needResample ? (std::string(i18n::tr("（本机重采样，品质 ")) +
                                  qualityLevelName(cfg ? cfg->qualityLevel : 0) +
                                  i18n::tr("）"))
                              : std::string(i18n::tr("（直通）"))));

        sender->setInputFormat(engineInputRate);
        sender->setIdentity({"AirPlay Bridge", g_deviceId, "Mac17,6"});
        sender->setAuth(RaopDeviceInfo::Auth::HapTransient, true, "", "", "");
        if (cfg) sender->setLatencyMs(cfg->latencyMs);   // 延迟必须 start() 前设

        // 协商前的关键参数留痕。
        //
        // 为什么单独打一行：HomePod OS 27.2 把 Mac 音频改成「持久连接」之后，
        // 接收端会按客户端声明的延迟和对端固件走不同的缓冲策略。用户报
        // 「连上了没声音」「延迟变大了」时，得能一眼看出**我们报的是哪一档、
        // 对端是哪一版** —— 现在日志里这两条都没有，只能靠猜。
        //
        // ★ 只打我们自己定的量。流类型 / 编解码是引擎里的常量，引擎紧跟其后
        //   就会打 "AP2 stream SETUP ok, dataPort=... controlPort=..."；
        //   latencyMax/Min 那些数在 patches/ 里，抄过来就多了一处要同步的
        //   地方（RULES C14），所以这里不算、不写。
        {
            const int latencyMs = cfg ? cfg->latencyMs : 0;
            if (latencyMs > 0) {
                // 帧数按引擎的换算公式现算（ms x 采样率 / 1000），
                // 不写死 6615 / 8820 这类派生值 —— 它们随档位变。
                const long long frames =
                    static_cast<long long>(latencyMs) * kAirPlayRate / 1000;
                logLine("协商参数: 延迟 " + std::to_string(latencyMs) + "ms = " +
                        std::to_string(frames) + " 帧 @" +
                        std::to_string(kAirPlayRate) + "Hz；对端固件 " +
                        (deviceFirmware.empty() ? std::string("未知") : deviceFirmware));
            }
        }

        producer = std::thread([this, needResample]() {
            // ★ 采集线程也挂进 MMCSS「Pro Audio」：CPU 被占满时，
            //   环回数据从 WASAPI 缓冲搬到重采样/环形缓冲的这一步
            //   不能被饿 —— 饿的是采集侧就会整段丢音（不是爆音，是缺块）。
            //   线程体没有提前 return（run() 阻塞到 stop），头尾配对即可。
            //   （2026-10-24 对比 WinAirCast 后补）
            DWORD producerTask = 0;
            HANDLE producerMmcss =
                AvSetMmThreadCharacteristicsW(L"Pro Audio", &producerTask);
            capture->run([this, needResample](const int16_t* d, size_t n,
                                             uint64_t windowToken) {
                // 先测峰值，再决定要不要推数据。
                // 推之前测是必须的 —— 送进 ring 的是立体声交错样本，
                // 帧数 = 元素数 / 2，两个通道都要看，不然单边声道会漏。
                int peak = 0;
                const size_t samples = n * 2;
                for (size_t i = 0; i < samples; ++i) {
                    const int v = d[i] < 0 ? -static_cast<int>(d[i]) : d[i];
                    if (v > peak) peak = v;
                }
                // 峰值触顶 = 波形可能已经被削平（系统混音过载）。
                // 这跟静音判定无关，单独计数，主循环汇总。
                // 丢帧只在「已连上、真的在推流」时才算 ——
                // 没连上时采集照跑但没人消费，丢弃是正常的，
                // 算进来会刷出「每 5 秒丢 4 秒音频」这种毫无意义的警报。
                const bool pushing = connected.load();

                if (peak >= 32700) g_clippedSamples.fetch_add(1);
                g_peakWindow.publishAccepted(windowToken, peak, [&] {
                    if (peak < kSilencePeak) return;
                    const long long tLoud = std::chrono::duration_cast<std::chrono::milliseconds>(
                                         std::chrono::steady_clock::now().time_since_epoch())
                                         .count();
                    lastLoudMs.store(tLoud);
                });
                if (!needResample) {
                    // 设备本来就是 44.1k，直接送。
                    // ★ 只在已连接时才推 —— 见下方 resampler 分支的说明。
                    if (pushing) {
                        // ★ 计数器是**帧数**，而 ring 里存的是**样本**（n*2）。
                        //   原来这里加的是 n*2（样本数），立体声下日志里
                        //   「音频丢帧：累计 N 帧」恒为真实值的 2 倍 ——
                        //   排查爆音时会被这个虚报的数字带偏（P2-8）。
                        if (!ring->tryPush(std::span<const int16_t>(d, n * 2)))
                            g_ringDroppedFrames.fetch_add(n);
                    }
                    return;
                }
                // 转到 44.1k 再送。resampleBuf 复用，避免每回调都分配。
                resampleBuf.clear();
                resampler.process(d, n, resampleBuf);
                // ★ 只在已连接时才推。
                //
                // 连接建立要几秒（发现 + 握手 + SETUP），期间采集照跑。
                // 原来无论连没连都往 ring 灌 —— 等发送启动时 ring 里已经积压了
                // 近满仓的音频（实测 8 秒内灌到 99%，掉 3528 帧）。
                //
                // 而 pacer 按「自 clockStart_ 以来的墙钟」发，只会补时间轴上的量，
                // 不会去排空已积压的部分 —— 于是那批积压永久留在 ring 里，
                // 水位稳定在 87%（余量仅 48ms）。之后任何一次超过 48ms 的发送停顿
                // （实测尖峰 56~89ms）都会再次溢出，听感就是「偶尔爆音」。
                //
                // 连上之前的音频本来就不该进缓冲：用户没在听，接收端也来不及播。
                // 断开时 teardown() 会 ring.reset()，所以重连一律从空 ring 开始。
                if (pushing && !resampleBuf.empty()) {
                    if (!ring->tryPush(std::span<const int16_t>(resampleBuf.data(),
                                                       resampleBuf.size()))) {
                        // resampleBuf 是交错样本，除以声道数才是帧（同 ①）。
                        g_ringDroppedFrames.fetch_add(resampleBuf.size() / 2);
                    }
                }
            }, [] { return g_peakWindow.beginUpdate(); });
            if (producerMmcss) AvRevertMmThreadCharacteristics(producerMmcss);
        });

        setPhase(PHASE_CONNECT);   // 打点：握手全在这一步里跑
        // ★ 清零必须在 sender->start() **之前** —— 它可能同步触发 launched(false)
        //   并把标志置 true（P2-2）。紧跟其后检查，再决定要不要置 running。
        launchSyncFailed.store(false);
        captureWatchdog.reset();      // 新会话重新观察采集状态
        sender->start(host, 7000, "AirPlay Bridge");

        // ★ 音量必须在 start() **之后**设。
        //
        // start() 内部会 `pendingVolumeDb_ = kNoVolume`（-1000，注释写着
        //「never carry volume between devices」）—— 它把会话开始前的音量设置
        // 当成上一台设备的残留清掉。所以 start() 之前调 setVolume 会被无声覆盖，
        // 之后 startStreaming_ 判定「用户没设过音量」→ 推 0 dB = 完全不衰减，
        // 也就是每次启动都是最大音量。
        // 实测：配置里写 35%，发出的却是 volume: 0.000000。
        //
        // 这时调是安全的：会话还没进入 Streaming，setVolume 只把它存进
        // pending，等 startStreaming_ 一并推给接收端。
        // ★ 取 cfg 的实时值，不要用 sess.volume 那个缓存。
        //
        // sess.volume 只在启动时被赋一次值，之后用户在菜单里改音量只更新了
        // cfg.volume（并直接 setVolume 到当前会话），**没有回写 sess.volume**。
        // 于是一旦重连（改延迟 / 掉线 / 待机唤醒 / 手动断开再连），
        // 这里就会用回启动时的旧值 —— 用户感受是「调完延迟，音量被重置了」。
        //
        // cfg 是指向 main 里那个 BridgeConfig 的指针，任何时刻读都是最新值。

        sender->setVolume(cfg->volume);

        // 注意：sender->start() 是异步的 —— 它发完握手请求就返回，
        // 真正的结果要等后续 pump() 里才出来（launched 回调）。
        // 所以这里不能按 connected 判断成败，只能先置 running，
        // 让主循环跑起来；失败由 launched(false) 回调负责清掉。
        if (launchSyncFailed.load()) {
            // sender->start() 同步失败（launched(false) 已经把 running 清了、
            // 把重连标志设了）。这里**不能再置 running=true** ——
            // 那会让主循环把一个 Idle 会话当成在跑，界面显示「已连接」
            // 但实际没有音频（2026-10-18 第四轮外部审查 P2-2）。
            // 同步失败不会再有 pump 来触发收尾，必须在这里立刻拆掉接管和采集。
            consumeCleanup();
            return false;
        }
        running.store(true);
        // 会话统计的起点：这次会话推了多久、期间丢了多少帧、削了多少样本。
        // teardown() 结束时打一条摘要 —— 用户贴日志排查「偶尔爆音」时，
        // 一条会话摘要比在一堆「累计 N」增量行里做减法可靠得多。
        sessionStartMs = steadyNowMs();
        sessionDroppedBase = g_ringDroppedFrames.load();
        sessionClippedBase = g_clippedSamples.load();
        sessionLowFrames = -1;
        sessionEmptyTicks = 0;
        sessionActive = true;
        return true;
    }

    // 主循环的一步
    void pump() {
        if (!sender) return;
        // ★ 采集健康检查（2026-10-18 P2-1 / 2026-10-19 第六轮复核 P2-A）：
        //   两种失败都会让「界面显示已连接、实际一个采样都没有」，
        //   但**原因不同、文案必须不同**，否则用户排障会被误导：
        //     · 启动失败：设备一开始就没打开（缺驱动/被独占）
        //     · 运行中失效：播着播着拔了声卡 / 端点被禁用 / 驱动重置
        //   只做一次（captureWatchdog 的 handled_），避免每轮重复触发重连。
        //
        // ★ 不能拿 !isRunning() 当入口：那个函数 2026-10-19 已删，
        //   而且它含 running_ —— stop() 会把 running_ 置 false，
        //   「已经停了」会被误判成「采集坏了」。这里只问两个失败计数。
        if (capture) {
            const auto dec = captureWatchdog.observe(
                capture->startFailures(), capture->runtimeFailures());
            if (dec.act) {
                if (dec.failure == CaptureFailure::Runtime) {
                    logLine("采集设备在播放中失效（" +
                            std::to_string(capture->runtimeFailures()) +
                            " 次失败），断开并等待重连");
                    captureDeviceLost = true;
                    if (onStatus) onStatus(i18n::tr("音频设备已失效"));
                } else {
                    logLine("采集启动失败（" +
                            std::to_string(capture->startFailures()) +
                            " 次失败），断开并等待重连");
                    captureDeviceLost = true;
                    if (onStatus) onStatus(i18n::tr("采集启动失败"));
                }
                running.store(false);
                wantReconnect.store(true);
                requestCleanup();
                return;
            }
        }
        // 等待上限压到 10ms（默认 50ms）。
        //
        // 主循环一轮 = pump + 节拍睡眠（推流 8ms / 空闲 20ms，见 loopTickMs），
        // 而托盘每轮只处理一条消息。流媒体正常时 sender 的 deadline 约 8ms，
        // pump 很快返回，改不改都一样；但连接不顺畅时 sender 空转、没有近
        // deadline，就会撑满 50ms —— 一轮变成 58~70ms，点托盘会觉得钝。
        setPhase(PHASE_NET_PUMP);
        loop->pump(*sender, std::chrono::milliseconds(10));

        // 采一次本地缓冲环的水位（pacer 刚抽过水，此刻最低）。
        // 只在已连上时采 —— 没连上时没人消费，水位恒满，采了也没意义。
        // 成本是一次原子读 + 一次原子写，不进热路径的预算。
        //
        // ringPrimed 的作用见它的声明：会话开头的空环不算欠载。
        if (ring && connected.load()) {
            const long long f = static_cast<long long>(ring->availableRead() / 2);
            if (f > 0) {
                ringPrimed = true;
                // 会话级最低水位：只在「已经有数」之后采，避免把启动时
                // 那几轮的空环记成 0（见 ringPrimed 的说明）。
                if (sessionLowFrames < 0 || f < sessionLowFrames) sessionLowFrames = f;
            } else if (ringPrimed) {
                g_ringEmptyTicks.fetch_add(1, std::memory_order_relaxed);
                sessionLowFrames = 0;   // 真的被抽干了，会话最低就是 0
                ++sessionEmptyTicks;    // 会话级累计，摘要里一并报
            }
            const long long prev = g_ringLowFrames.load(std::memory_order_relaxed);
            if (prev < 0 || f < prev) g_ringLowFrames.store(f, std::memory_order_relaxed);
        }
    }

    // 主循环完整收尾：必须等 sender 回调栈返回后再 teardown。
    bool consumeCleanup() {
        if (!cleanupState.consumeFull()) return false;
        lastFailureMs.store(steadyNowMs());
        teardown("掉线或连接失败");
        return true;
    }

    // 模态心跳只做一次快速回滚，不拆采集/发送线程、不刷盘。
    // 成功或失败都保留 pending，回主循环后再完整 teardown/复核。
    void consumeQuickCleanup() {
        if (!cleanupState.tryQuick()) return;
        rollbackTakeover(true);
    }

    // 非阻塞版本，给「菜单打开期间的心跳」用。
    //
    // 默认的 pump() 最多会阻塞 50ms（等 socket 或下一个 deadline）。
    // 菜单的模态循环里按 15ms 的节奏调它，等于把这个循环永久占满 ——
    // 菜单再也处理不了点击，TrackPopupMenu 不返回，主线程就卡死了。
    // 流媒体正常时 deadline 很近、pump 秒回，所以平时看不出来；
    // 一旦连接失败（sender 空转没有近 deadline），每次就阻塞满 50ms。
    void pumpNonBlocking() {
        if (!sender) {
            consumeQuickCleanup();
            return;
        }
        setPhase(PHASE_NET_PUMP);
        loop->pump(*sender, std::chrono::milliseconds(0));
        consumeQuickCleanup();
    }

    // 把系统默认播放设备切到虚拟声卡（接管），让声音进 CABLE、由我们采集。
    //
    // **幂等**：已经切过（savedRenderDevice 非空）就直接返回。
    // 只允许在 Session::start() 打开采集**之前**调用；握手回调不得迟到重试。
    //
    // 为什么必须在打开采集之前切：采集的 deviceId 留空时会取「此刻的默认设备」
    // 并绑死上去，之后系统默认设备再变它也不跟。原来接管发生在握手成功之后，
    // 那时采集已经绑在物理扬声器上 —— 声音进了 CABLE，采集却在听一个安静的口，
    // 结果是「采不到声音 → 判静音 → 待机 → 断开 → 恢复设备 → 又有声音」。
    void maybeTakeOverRenderDevice() {
        if (!savedRenderDevice.empty()) return;          // 已经接管过
        if (g_takeoverActive.load()) return;
        if (g_preCaptureRecoveryPending.load()) return;   // 旧恢复未完成，不能覆盖快照
        const std::string cur = getDefaultRenderDeviceName();
        if (cur.empty()) return;
        // 当前默认设备本来就是虚拟输出 → 直接采它就行，不需要接管。
        // ★ 判据从「名字里含 CABLE」扩成整张已知虚拟声卡表：用户装 Voicemeeter
        //   时，原来会被当成物理设备再去切 CABLE，切不到就白折腾一趟。
        if (looksLikeVirtualSink(cur)) return;

        // 先取三角色快照，再落盘“待恢复”意图，最后才执行切换。
        // 快照查询失败不能当成“角色不存在”；eConsole 必须成功。
        const RenderRoleSnapshot originalRoles = captureDefaultRenderRoleSnapshot();
        if (!originalRoles.complete || (originalRoles.mask & 1) == 0) {
            logLine("无法获取三角色默认端点快照，本次不执行虚拟声卡接管");
            // 这和「没装虚拟声卡」是两回事：用户按提示去装声卡也修不好。
            takeoverComFailed = true;
            return;
        }
        auto persistPreCapture = [&](const std::string& value) -> bool {
            if (!cfg || cfgPath.empty()) return false;
            BridgeConfig tmp;
            if (!loadConfig(cfgPath, tmp)) return false;
            if (value.empty()) {
                clearPreCaptureRecovery(tmp);
            } else {
                tmp.preCaptureDevice = value;
                tmp.preCaptureConsoleId = originalRoles.consoleId;
                tmp.preCaptureMultimediaId = originalRoles.multimediaId;
                tmp.preCaptureCommunicationsId = originalRoles.communicationsId;
                tmp.preCaptureDeviceMask = static_cast<int>(originalRoles.mask);
            }
            if (!saveConfig(cfgPath, tmp)) return false;
            // 后续任何 saveConfig(cfgPath, cfg) 都必须带着活动快照，
            // 否则改音量/重连/选设备会把磁盘里的恢复标记清掉。
            *cfg = tmp;
            return true;
        };
        if (!persistPreCapture(cur)) {
            // 无法落盘恢复意图时保持本机输出，不执行切换；否则强杀窗口仍在。
            logLine("无法保存默认设备恢复意图，本次不执行虚拟声卡接管");
            takeoverComFailed = true;
            return;
        }
        savedRenderRoles = originalRoles;

        // 依次尝试已知的虚拟声卡（第一个能切过去的就用它）。
        // ★ 原来只写死 "CABLE Input"：装了 Voicemeeter、或把 VB-CABLE 改名、
        //   或只有别的虚拟驱动的用户，接管必然失败 → 退回「本机也出声」，
        //   而 HomePod 晚 200ms，听起来就是回声。现在退而求其次也能接管。
        std::string target;
        for (const char* name : kVirtualSinks) {
            bool rollbackFailed = false;
            if (setDefaultRenderDevice(name, &rollbackFailed)) { target = name; break; }
            if (rollbackFailed) {
                // 切换失败且三角色快照也没恢复完：必须把它当作“已接管但待恢复”，
                // 否则退出/断开后没有标记，本机输出可能永久停在虚拟端点。
                savedRenderDevice = cur;
                g_takeoverActive.store(true);
                g_takeoverRestoreFailed.store(true);
                logLine("默认设备切换失败且回滚未完成，已保留恢复标记供下次启动重试");
                // 这里**不置** takeoverUnavailable：那条提示说的是「没装虚拟声卡，
                // 电脑与设备会同时出声」，而此刻真相相反 —— 设备可能正卡在虚拟
                // 端点、电脑没有声音。两条互相矛盾的提示同时挂着比没有更糟。
                return;
            }
        }
        if (target.empty()) {
            if (!defaultRenderRolesMatch(originalRoles)) {
                // 内部事务报告失败，但逐角色复核仍有残留：保留完整快照。
                savedRenderDevice = cur;
                g_takeoverActive.store(true);
                g_takeoverRestoreFailed.store(true);
                logLine("默认设备切换失败且逐角色复核仍有残留，保留恢复标记");
                // 同上：残留的是「设备卡在虚拟端点」，不是「没装虚拟声卡」。
                return;
            }
            // 所有候选都干净失败，撤销切换前的待恢复意图和内存快照。
            savedRenderRoles = {};
            persistPreCapture("");
            logLine("未找到虚拟声卡：无法隔离系统声音，它仍会送往电脑的输出设备");
            // 交给主循环弹一次气泡（Session 里拿不到 tray）。
            takeoverUnavailable = true;
            return;
        }
        savedRenderDevice = cur;
        g_takeoverActive.store(true);   // 见 g_takeoverActive 的说明
        takeoverComFailed = false;     // 这次真的接管成功了，之前的失败提示作废
        // 日志写实际切到的设备名（候选里第一个命中的），不是写死的字符串。
        logLine("已接管：默认播放设备切到 " + getDefaultRenderDeviceName() +
                "（原为 " + cur + "）");
    }
    // 只负责「把接管撤销掉」，不碰采集/发送线程。
    //
    // 为什么需要单独一个：start() 里 maybeTakeOverRenderDevice() 已经把默认设备
    // 切到 CABLE 了，之后若采集打不开就直接 return —— 那时 stop() 没被调用，
    // 用户的系统声音会继续送往一个**没人采集**的端点，表现是「没声音了」。
    // （2026-10-18 第四轮外部审查 P1-3）
    //
    // 这里比 stop() 里那段更保守：只有恢复**成功**才清标记 ——
    // 与 DECISIONS 的「恢复失败要保留重试依据」一致（P2-3 同类）。
    bool rollbackTakeover(bool fast = false) {
        RenderRoleSnapshot roles = savedRenderRoles;
        std::string originalName = savedRenderDevice;
        const bool haveMemorySnapshot = (roles.mask & 1) && !roles.consoleId.empty();
        if (!haveMemorySnapshot && savedRenderDevice.empty() && cfg &&
            !hasPreCaptureRecovery(*cfg)) {
            return true;   // 克隆模式没有接管，模态快速路径无需读盘
        }

        if (!haveMemorySnapshot) {
            // 内存没有完整快照：从落盘配置构造，兼容强杀恢复。
            if (!cfg || cfgPath.empty()) return false;
            BridgeConfig tmp;
            if (!loadConfig(cfgPath, tmp)) return false;
            originalName = tmp.preCaptureDevice;
            roles.consoleId = tmp.preCaptureConsoleId;
            roles.multimediaId = tmp.preCaptureMultimediaId;
            roles.communicationsId = tmp.preCaptureCommunicationsId;
            roles.mask = static_cast<unsigned>(tmp.preCaptureDeviceMask);
        }

        const bool haveSnapshot = (roles.mask & 1) && !roles.consoleId.empty();
        if (!haveSnapshot && originalName.empty()) return true;   // 没有接管，无需回滚
        bool restored = false;
        if (haveSnapshot) {
            restored = restoreDefaultRenderRoles(roles, fast ? 1 : 5, fast ? 0 : 50);
        } else if (!originalName.empty()) {
            // 旧配置只有名字：只恢复当前仍为虚拟设备的角色，物理角色不动。
            restored = restoreLegacyDefaultRenderRoles(originalName, fast);
        }

        if (!restored) {
            logLine("回滚接管失败：有角色未恢复，保留完整标记供下次启动重试");
            g_takeoverRestoreFailed.store(true);
            return false;
        }

        savedRenderRoles = {};
        savedRenderDevice.clear();
        g_takeoverActive.store(false);
        g_preCaptureRecoveryPending.store(false);
        g_takeoverRestoreFailed.store(false);
        if (fast) {
            // 不写盘：保留配置标记，主循环完整 teardown 会再复核并清标记。
            logLine("模态快速回滚成功，完整收尾待主循环执行");
            return true;
        }
        if (cfg && !cfgPath.empty()) {
            BridgeConfig tmp;
            if (loadConfig(cfgPath, tmp)) {
                clearPreCaptureRecovery(tmp);
                if (saveConfig(cfgPath, tmp)) *cfg = tmp;
            }
        }
        logLine("接管回滚成功，三角色恢复标记已清除");
        return true;
    }

    void stop() {
        running.store(false);
        // 不再推流了 —— 立刻恢复系统时钟精度（不播放时不占任何时钟开销）。
        setHighResTimer(false);
        setPacerThreadPriority(false);
        // 切回原来的默认设备
        // ★ 只有**恢复成功**才清标记 —— 这是 D4 的硬约束（docs/DECISIONS.md）：
        //   「失败必须保留标记，否则用户会永久失去声音且程序不再尝试恢复」。
        //   原来这里不看返回值直接清空，恢复失败就等于把重试依据也丢了
        //   （2026-10-18 第四轮外部审查 P2-3）。
        rollbackTakeover();
        if (capture) capture->stop();
        if (sender)  sender->stop();
        if (producer.joinable()) producer.join();

        // 状态改了就必须通知托盘。
        //
        // 图标和 tooltip 是**事件驱动**的（只在被通知时才更新），
        // 而托盘菜单是每次打开时**实时读** connected 的。
        // 这里只 store 不通知，就会出现自相矛盾的状态：
        // 图标/tooltip 说"已连接"、点开菜单却是"未连接"。
        //
        // 走到这里最常见的情况是重连：teardown() -> stop() 收尾之后
        // 才去连下一个，中间这段时间托盘会一直挂着上一次的状态。
        if (connected.load()) {
            connected.store(false);
            if (onConnected) onConnected(false);
        }
    }

    // why：这次会话为什么结束。写进摘要 —— 日志里只有「会话结束」而没有原因，
    // 排查「怎么老是断」时无法区分是掉线、被踢、待机还是用户自己断开。
    // 默认值覆盖「改了参数/换了设备要重连」这一类（调用点最多的那种）。
    void teardown(const char* why = "重连（参数或设备变更）") {
        // 会话摘要先打 —— 它读的是本次会话的基线，reset 之后就没了。
        // 只在真的推过流（start() 成功过）时打，避免重连抖动时刷出一堆空会话。
        if (sessionActive) {
            sessionActive = false;
            const long long ms = steadyNowMs() - sessionStartMs;
            const uint64_t dropped = g_ringDroppedFrames.load() - sessionDroppedBase;
            const uint64_t clipped = g_clippedSamples.load() - sessionClippedBase;
            // 最低水位：-1 表示整段会话都没采到（例如连上后立刻断），
            // 那种情况写「-」比写 0 ms 准确 —— 0 会被读成「抽干过」。
            const std::string lowText =
                (sessionLowFrames < 0)
                    ? std::string("-")
                    : (std::to_string(sessionLowFrames * 1000 / 44100) + " ms");
            // 丢帧占比：光看「352 帧」判断不了严重程度 —— 2 小时的会话
            // 丢 352 帧（0.002%）和 10 秒的会话丢 352 帧（8%）是两回事。
            // 采集侧固定 44.1k 立体声（见 RULES C7），帧数因此可直接由时长推。
            std::string dropText = std::to_string(dropped) + " 帧";
            {
                const unsigned long long totalFrames =
                    (ms > 0) ? static_cast<unsigned long long>(ms) * 44100ULL / 1000ULL : 0ULL;
                if (totalFrames > 0 && dropped > 0) {
                    char pct[32] = {};
                    std::snprintf(pct, sizeof(pct), "%.2f%%",
                                  100.0 * static_cast<double>(dropped) /
                                      static_cast<double>(totalFrames));
                    dropText += std::string("（占 ") + pct + "）";
                }
            }
            // 见底轮数单独给：最低水位只记「多低」，不记「多频繁」；
            // 偶发一次见底和持续贴着 0 走是两种完全不同的病。
            // 见底**时长**比「多少轮」直观：轮数是 8ms 节拍的内部单位，
            // 用户看到「见底 375 次」根本判断不出严重程度。
            const std::string summary =
                "会话结束：时长 " + durationText(ms) +
                "，丢帧 " + dropText +
                "，削波 " + std::to_string(clipped) + " 次" +
                "，最低水位 " + lowText +
                "，见底 " + std::to_string(sessionEmptyTicks * LoopTick::kStreamingMs) + " ms" +
                "，原因 " + why;
            logLine(summary);
            // 命令行模式没有托盘：用户既看不到 tooltip，也不会去翻
            // %LOCALAPPDATA% 下的日志文件 —— 同一条摘要也打到 stdout。
            if (echoSummaryToStdout) {
                std::printf("%s\n", summary.c_str());
                std::fflush(stdout);
            }
        }
        cleanupState.reset();
        stop();
        // ★ 必须清待机状态 —— 否则 standbyThread 仍是 joinable，
        //   Session 析构时 C++ 运行库会**确定性地**调 std::terminate。
        //   触发场景：开启「无声音时待机」→ 静音进入待机 → 从托盘退出 /
        //   注销 / 关机。进程以 0xC0000409 异常终止，日志落盘、崩溃标记
        //   清理都可能中断。（2026-10-18 第四轮外部审查 P1-2，已实测复现）
        //   clearStandbyState() 本身可重复调用（先判 joinable 再 join）。
        clearStandbyState();
        // 主动拆除时必须清掉重连标志：否则用户手动断开/重连后，
        // 下一个检查点会把这个健康的会话当成"待重连"再拆一次，
        // 表现为约 5 秒闪断一次。
        wantReconnect.store(false);
        // ★ muteCheckFromWake 也要清。
        //
        //   它只在「静音成功」那一刻被消费（一次性）。如果唤醒后连接失败
        //   （接收端忙、已断电），标志会滞留，然后在下一次**不相干的**
        //   会话里以 1 窗口阈值参与判定 —— 把误撤销面放大到那些
        //   本来该走 6 窗口判据的场景。
        //   放在 teardown 而不是 start：start 开头就调 clearStandbyState()，
        //   而唤醒路径是「先 leaveStandby() 置位、再 tryConnect → start()」，
        //   在 start 里清等于刚置上就抹掉。
        //   （2026-10-24 第三次复查指出标志无清理路径。）
        muteCheckFromWake.store(false);
        producer = std::thread();   // 清掉已 join 的线程句柄
        sender.reset();
        loop.reset();
        ring.reset();
        capture.reset();
        // 下一次 remembered-host 直连必须重新执行节流身份 probe，
        // 防止旧 IP 已被另一台 AirPlay 设备占用时静默连错设备。
        host.clear();
        cleanupState.reset();   // 清掉 stop/join 期间失败回调可能重新置入的 pending
    }

    // 进入待机：静音够久了，把整个会话拆掉让接收端屏幕熄灭。
    //
    // 三点必须注意：
    //   1. 不设 userDisconnected —— 那是给"用户手动断开"用的，
    //      设了就再也自动回不来了，而待机必须能自己醒。
    //   2. 不设 wantReconnect —— 那是给掉线重连用的，设了退避循环
    //      会插进来抢，表现为待机期间周期性重连，屏幕反复亮。
    //      而这里由主循环的 standbyActive 分支单独负责唤醒。
    //   3. teardown() 内部会把 wantReconnect 清掉，正是我们要的。
    void enterStandby() {
        if (standbyActive.load()) return;
        logLine("静音超时，进入待机（断开接收端，屏幕应熄灭）");
        teardown("待机");
        standbyActive.store(true);
        standbyWake.store(false);
        running.store(false);

        // 另外开一路轻量采集当"耳朵"。
        // 只测峰值，不推数据 —— 拆会话是为了让屏幕熄灭，
        // 但必须保留"听得到声音"的能力，否则永远醒不来。
        std::string err;
        standbyEar = std::make_unique<WasapiCapture>(makeCaptureConfig());
        if (!standbyEar->open(&err)) {
            // 打不开就没有耳朵，只能靠下次主循环的自动重连兜底 ——
            // 那会周期性试探，屏幕会闪。至少让用户知道。
            logLine("待机采集打开失败: " + err + "（唤醒将退化为周期性重连）");
            standbyEar.reset();
            standbyActive.store(false);   // 退回普通重连路径
            wantReconnect.store(true);
            return;
        }
        standbyThread = std::thread([this]() {
            // 待机耳同样挂 MMCSS：唤醒判定靠它，CPU 高负载时不能聋。
            DWORD earTask = 0;
            HANDLE earMmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &earTask);
            // ★ 判据：累计有声时间（不是"连续"，也不是单帧）。
            //
            //   2026-10-30 两次踩坑的合并结论：
            //   · 只看单帧 → 空闲时一个电平毛刺就唤醒，表现为「没人放音乐，
            //     每几十秒自己连上一次又断开」（实测峰值 5~11 的孤立尖峰）。
            //   · 改「连续 150ms」→ 又太严：系统音量 5% 时音乐峰值本来就在
            //     阈值附近抖，中间掉一帧就清零重来，低频/安静曲目前奏会醒不来。
            //
            //   现在用带衰减的累加器：有声就加分，无声只减一半速率。
            //   孤立毛刺（10~30ms）加不到 150；真正的音乐即使电平起伏，
            //   累计也很快过线 —— 两头都兼顾。
            auto lastCb = std::chrono::steady_clock::now();
            double loudMs = 0.0;
            standbyEar->run([this, &lastCb, &loudMs](const int16_t* d, size_t n,
                                                    uint64_t /*windowToken*/) {
                int peak = 0;
                const size_t samples = n * 2;
                for (size_t i = 0; i < samples; ++i) {
                    const int v = d[i] < 0 ? -static_cast<int>(d[i]) : d[i];
                    if (v > peak) peak = v;
                }

                const auto now = std::chrono::steady_clock::now();
                double dtMs = std::chrono::duration<double, std::milli>(now - lastCb).count();
                lastCb = now;
                if (dtMs > 200.0) dtMs = 200.0;   // 设备暂停很久后恢复，别一次加满

                if (peak >= kSilencePeak) {
                    loudMs = std::min(600.0, loudMs + dtMs);
                } else {
                    loudMs = std::max(0.0, loudMs - dtMs * 0.5);   // 衰减，容忍小起伏
                }

                if (loudMs >= 150.0) {
                    standbyWakePeak.store(peak);
                    standbyWake.store(true);
                    lastLoudMs.store(std::chrono::duration_cast<std::chrono::milliseconds>(
                                         now.time_since_epoch())
                                         .count());
                }
            }, [] { return uint64_t{0}; });
            if (earMmcss) AvRevertMmThreadCharacteristics(earMmcss);
        });
    }

    // 退出待机：听到声音了，立刻把会话建回来。
    //
    // 复用已记住的 host / deviceId / deviceName，不重新扫描设备 ——
    // resolveDevice 要扫约 2.5 秒，等它扫完开头几秒的声音就丢了。
    void leaveStandby() {
        if (!standbyActive.load()) return;
        logLine("检测到声音（峰值 " + std::to_string(standbyWakePeak.load()) +
                "），退出待机并重连");
        clearStandbyState();
    }
};

// 设备缓存的最长复用年龄。
//
// discoverAirPlayDevices(2500) 是同步的 —— 它在主线程上把网段扫满 2.5 秒。
// 每次重连都重扫一遍，托盘就僵 2.5 秒，正是"连接过程中菜单卡死"的来源。
// 局域网的设备列表不会几秒钟就变，30 秒内直接复用完全够用。
constexpr long long kDeviceCacheMaxAgeMs = 30000;
// 菜单里「设备列表可能过期」的提示阈值。比缓存有效期长得多：
// 30 秒只是「重连时要不要重新扫描」的判据，而菜单显示的是用户看到的信息，
// 只有明显陈旧（几分钟级）才值得打扰他。
constexpr long long kDeviceMenuStaleMs = 5 * 60 * 1000;

// 扫描 + 选中一个设备（托盘模式：自动选 HomePod；多个则用弹出菜单）
//
// lastScanMs = 上次真扫的时间戳（steady_clock 毫秒，0 = 从没扫过）。
// forceScan = true 时无视缓存强制重扫（用户点"重新扫描"走这条路）。
//
// 缓存判定分三步：
//   1. 缓存里一个设备都没有 -> 必须真扫。
//      不能把"空结果"当有效缓存反复用：那会让扫描失败（设备还没通电、
//      网卡没起来）永远卡在空列表里，之后再也不会重扫。
//   2. forceScan -> 真扫（用户明确要求刷新）。
//   3. 缓存非空、且年龄 < 30 秒 -> 直接复用，返回 true，不碰网络。
//   否则（过期）-> 真扫。
bool resolveDevice(Session& sess, const BridgeConfig& cfg,
                   std::vector<AirPlayDevice>& discovered,
                   long long& lastScanMs, bool forceScan = false) {
    const long long nowMs = steadyNowMs();
    const bool cacheFresh = !discovered.empty() && lastScanMs > 0 &&
                            (nowMs - lastScanMs) < kDeviceCacheMaxAgeMs;
    if (cacheFresh && !forceScan) {
        // 复用缓存：跳过那 2.5 秒的同步扫描
    } else {
        setPhase(PHASE_SCAN);   // 打点：这里是唯一会同步扫网段的地方
        {
            const long long scanT0 = steadyNowMs();
            std::vector<AirPlayDevice> all = discoverAirPlayDevices(2500);
            {
                std::lock_guard<std::mutex> lk(g_lastScanAllMutex);
                g_lastScanAll = all;
            }
            discovered = filterDevices(all, cfg);
            // 扫描耗时写日志：用户点「重新扫描」时界面会顿一下，那条日志能说明
            // 「顿多久、扫到几台」—— 排查「扫描很慢 / 扫不到」时是第一手数据。
            logLine("扫描完成：耗时 " + std::to_string(steadyNowMs() - scanT0) +
                    " ms，发现 " + std::to_string(all.size()) + " 台" +
                    (discovered.size() == all.size()
                         ? ""
                         : ("（过滤后 " + std::to_string(discovered.size()) + " 台）")));
        }
        lastScanMs = steadyNowMs();
    }
    if (discovered.empty()) return false;

    // 优先上次的设备
    for (auto& d : discovered) {
        if (!cfg.lastDeviceId.empty() && d.deviceId == cfg.lastDeviceId) {
            sess.host = d.host;
            sess.deviceId = d.deviceId;
            sess.deviceName = d.name;
            sess.deviceFirmware = deviceFirmwareLabel(d);
            return true;
        }
    }
    // 只有一个就直接用
    if (discovered.size() == 1) {
        sess.host = discovered[0].host;
        sess.deviceId = discovered[0].deviceId;
        sess.deviceName = discovered[0].name;
        sess.deviceFirmware = deviceFirmwareLabel(discovered[0]);
        return true;
    }
    // 多个且没有历史：选第一个 HomePod
    for (auto& d : discovered) {
        if (d.isHomePod) {
            sess.host = d.host;
            sess.deviceId = d.deviceId;
            sess.deviceName = d.name;
            sess.deviceFirmware = deviceFirmwareLabel(d);
            return true;
        }
    }
    sess.host = discovered[0].host;
    sess.deviceId = discovered[0].deviceId;
    sess.deviceName = discovered[0].name;
    sess.deviceFirmware = deviceFirmwareLabel(discovered[0]);
    return true;
}

} // namespace

// WIN32 子系统的入口。
//
#ifndef DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
#define DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 ((DPI_AWARENESS_CONTEXT)-4)
#endif

// 声明 DPI 感知。
//
// 不声明的话，系统缩放不是 100% 时 Windows 会把整个进程的界面按比例
// 位图放大（DPI 虚拟化）—— 托盘菜单、托盘图标、滑块窗口全部发虚。
// 本机 1920x1080 @125% 实测菜单被放大 1.25 倍，字是糊的。
//
// 必须在创建任何窗口之前调用，所以放在 WinMain 第一行。
static void enableDpiAwareness() {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (!user32) return;

    // Win10 1703+ 的 per-monitor v2，托盘图标能按当前显示器 DPI 取到正确尺寸
    using SetContextFn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
    if (auto fn = reinterpret_cast<SetContextFn>(
            GetProcAddress(user32, "SetProcessDpiAwarenessContext"))) {
        if (fn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) return;
    }

    // 更老的系统退回 system-aware
    using SetAwareFn = BOOL(WINAPI*)();
    if (auto fn = reinterpret_cast<SetAwareFn>(
            GetProcAddress(user32, "SetProcessDPIAware"))) {
        fn();
    }
}

// 注意：这里不能用 __argc/__argv —— 在 WIN32 子系统下 CRT 不保证填好它们，
// 实测拿不到参数（--audio-devices 之类会被静默忽略）。
// 改成从 GetCommandLineW 自己切分。
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    enableDpiAwareness();

    // ★ 越早越好：Win11 的「后台进程忽略 timeBeginPeriod」豁免。
    // 之后的 setHighResTimer(true) 才能在后台（串流的常态）兑现 1ms。
    // 一次性进程级设置，老系统上调用失败无害（见其说明）。
    exemptWin11TimerThrottling();

    // 托盘菜单跟随系统深浅色主题
    darkmode::init();

    int argc = 0;
    LPWSTR* wargv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!wargv) return main(0, nullptr);

    // 宽字符 -> UTF-8，凑一份 argv 给 main
    std::vector<std::string> storage;
    std::vector<char*> argv;
    storage.reserve(static_cast<size_t>(argc));
    for (int i = 0; i < argc; ++i) {
        int need = WideCharToMultiByte(CP_UTF8, 0, wargv[i], -1, nullptr, 0,
                                       nullptr, nullptr);
        std::string u(need > 1 ? static_cast<size_t>(need - 1) : 0, 0);
        if (need > 1)
            WideCharToMultiByte(CP_UTF8, 0, wargv[i], -1, u.data(), need,
                                nullptr, nullptr);
        storage.push_back(std::move(u));
    }
    LocalFree(wargv);

    for (auto& x : storage) argv.push_back(x.data());
    int rc = main(static_cast<int>(argv.size()), argv.data());

    // 命令行模式下确保输出刷干净再退出
    std::fflush(stdout);
    std::fflush(stderr);
    return rc;
}


int main(int argc, char** argv) {


    // WIN32 子系统默认没有控制台。命令行模式要把输出送到终端，
    // 得先 AttachConsole 接上父进程的控制台，再重绑 stdout/stderr
    // （直接 printf 没地方去 —— 所以这里是必须的）。
    //
    // ★ AllocConsole 只在 --console 时用。
    //
    // 它给进程**新建**一个控制台窗口。而绝大多数带参数启动的场景是
    // **无人值守**的，没有父终端，AttachConsole 必然失败：
    //
    //   开机自启   AirPlayBridge.exe --last
    //   安装程序   AirPlayBridge.exe --fix-firewall --quiet
    //   卸载清理   AirPlayBridge.exe --uninstall-cleanup
    //
    // 这些场景下 AllocConsole 会**凭空弹出一个黑色控制台窗口**，
    // 而且它不会自己消失 —— 用户把它关掉，等于关掉程序本身
    // （那个窗口就是进程的控制台，关窗即结束进程）。
    //
    // 所以：有终端就复用，没有就算了 —— 输出走日志文件
    // （见 audioOut()，C8 要求诊断类输出必须落盘）。
    bool wantsConsoleWindow = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--console") == 0) { wantsConsoleWindow = true; break; }
    }

    bool hasConsole = false;
    if (argc > 1) {
        hasConsole = AttachConsole(ATTACH_PARENT_PROCESS) != 0;
        if (!hasConsole && wantsConsoleWindow) hasConsole = AllocConsole() != 0;
    }

    if (hasConsole) {
        FILE* f = nullptr;
        freopen_s(&f, "CONOUT$", "w", stdout);
        freopen_s(&f, "CONOUT$", "w", stderr);
        // 行缓冲，保证日志能实时看到
        setvbuf(stdout, nullptr, _IONBF, 0);
        setvbuf(stderr, nullptr, _IONBF, 0);
    }
    // 退出前统一 flush（见文件末尾的 atexit）

    // 判断模式与解析参数
    bool wantList = false, wantInstall = false, wantUninstall = false;
    bool wantConsole = false, wantLast = false, wantTray = true;
    bool wantFixFirewall = false;       // --fix-firewall
    bool wantCleanFirewall = false;     // --clean-firewall-rules
    bool wantUninstallCleanup = false;  // --uninstall-cleanup
    bool wantQuiet = false;             // --quiet（配合 --fix-firewall 给安装程序用）
    bool wantAudioDevices = false;      // --audio-devices
    std::string setDefaultArg;          // --set-default <设备名子串>
    std::string hostArg;
    int volume = -1;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--list")           wantList = true;
        else if (a == "--install")   wantInstall = true;
        else if (a == "--uninstall") wantUninstall = true;
        else if (a == "--console")   { wantConsole = true; wantTray = false; }
        else if (a == "--last")      wantLast = true;
        else if (a == "--fix-firewall") { wantFixFirewall = true; wantTray = false; }
        else if (a == "--clean-firewall-rules") { wantCleanFirewall = true; wantTray = false; }
        else if (a == "--uninstall-cleanup") { wantUninstallCleanup = true; wantTray = false; }
        else if (a == "--quiet")     wantQuiet = true;

        else if (a == "--audio-devices") { wantAudioDevices = true; wantTray = false; }
        else if (a == "--set-default" && i + 1 < argc) {
            setDefaultArg = argv[++i];
            wantTray = false;
        }
        else if (a == "--volume" && i + 1 < argc) volume = std::atoi(argv[++i]);
        // 显式 --host <地址>：语义清楚、方便脚本。
        //
        // ★ 以前只有「位置参数」这一种写法（`airplay_bridge 192.168.1.5`），
        //   而 1.5.112 的 --list 提示里写了「可用 --host <地址> 直连」——
        //   那个参数当时并不存在，用户照做只会因为它以 '-' 开头被忽略、
        //   地址碰巧被当成位置参数才「能用」。这种「靠巧合生效」的写法
        //   一旦解析顺序变化就会静默失效，所以补成正式参数。
        else if (a == "--host" && i + 1 < argc) { hostArg = argv[++i]; wantTray = false; }
        else if (!a.empty() && a[0] != '-') { hostArg = a; wantTray = false; }
    }
    if (wantList || wantInstall || wantUninstall) wantTray = false;

    CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    // 启动耗时分解：只在托盘模式打一条汇总。
    //
    // 为什么要量：用户对「点了图标多久才出现」很敏感，而启动路径上串着
    // 自启项检查、防火墙 COM 枚举、配置读写、托盘创建、首次连接五段，
    // 拍脑袋猜哪段慢没有意义。这里记四个时间点，结束时打一行。
    // 打点本身是 GetTickCount64，成本可忽略，常驻也无害。
    const ULONGLONG tBoot = GetTickCount64();
    ULONGLONG tAfterAutostart = 0, tAfterFirewall = 0, tAfterConfig = 0;

    // ---- 防火墙修复（提权拉起的那一份，见托盘菜单「更多设置 › 连接诊断」）----
    // 放在最前面：这一份只做一件事 —— 加规则、弹提示、退出。
    // 不读配置、不起托盘图标、不跑主循环。走 COM 的函数自己管
    // CoInitialize，所以这里先放掉 main 开头那次初始化。
    if (wantFixFirewall) {
        CoUninitialize();
        return runFixFirewall(wantQuiet);
    }

    // ---- 清理陈旧放行规则（提权拉起的那一份）----
    // 与 --fix-firewall 同一待遇：一次性操作，做完即退，
    // 不起托盘、不读配置、不跑主循环。
    if (wantCleanFirewall) {
        CoUninitialize();
        return runCleanFirewallRules();
    }

    // ---- 卸载前清理（安装程序的 [UninstallRun] 调用）----
    // 与上面两个同待遇：一次性操作、豁免单实例检测。
    if (wantUninstallCleanup) {
        CoUninitialize();
        return runUninstallCleanup() ? 0 : 1;
    }

    // ---- 单实例检测（命名互斥体，见 anotherInstanceIsRunning）----
    //
    // 顺序上必须在 --fix-firewall / --clean-firewall-rules 之后，
    // 且只有它们被放行：
    // --fix-firewall 是一次性操作（加完规则就退出，不是"运行本软件"），
    // 而且用户恰恰在"已经有一个实例在跑"时最可能需要它 ——
    // 拿单实例闸去挡它，用户会在程序已经占着的情况下无法修复连接，
    // 只能先杀进程，那就本末倒置了。
    //
    // 其余所有路径（托盘模式、--console、--last、直连 IP 等）都会真正
    // 起引擎、真正去连接收端，所以一律受限制。
    //
    // 也放在读配置之前：被挡住的那一份不该产生任何副作用（不生成
    // deviceId、不写配置、不碰日志以外的状态）。
    //
    // ★★ 两个钩子必须注册在这下面**第一次 loadConfig 之前** ——
    //    也就是这里，不是后面那个主加载之前。
    //
    //    「配置损坏」的全部检测点（按出现顺序）：
    //      ① 本函数下方 earlyCfg 的这次加载（界面语言，:3195 附近）
    //      ② 主加载 loadConfig(cfgPath, cfg)
    //      ③ 会话中途的几处（Session 的标记读写）
    //    最早的是 ①，它曾经在钩子注册**之前** 44 行执行。
    //
    //    （2026-10-24 复查指出，同病灶第六次：我上一轮写下的规则是
    //      「先找它**全部**触发点里最早的那一个」，而我自己列的时候
    //      只想到 ② 和 ③，漏了 ① —— 规则第一次实战就抓到了我。）
    //
    //    earlyCfg 这次加载对任务而言只是"读个 language"，但底层
    //    loadConfig 现在会：检测损坏 → 写 .corrupt 留证 → 读 .bak
    //    → 恢复后写回主文件。**它早就不是纯读取了。**
    {
        // 配置保存失败要留痕 —— saveConfig 的调用点全都忽略返回值，
        // 写盘失败（路径不可用 / 磁盘满）本来是完全静默的。
        // 只报第一条：之后每次改设置都会再失败，刷屏没有意义。
        // 注意不写完整路径（隐私：日志可能被贴进 issue）。
        setConfigSaveFailHook([]() {
            g_configSaveFailed.store(true);
            static bool logged = false;
            if (logged) return;
            logged = true;
            // 把「存在哪」写出来：用户要自己去查权限/磁盘时，路径是第一手信息。
            // 还要点明后果 —— 存不住的**不只是**音量这类偏好，
            // 还包括接管恢复标记（preCaptureDevice），那条丢了会让默认设备
            // 停在虚拟声卡上（下次启动也没法自愈）。
            logLine("配置保存失败：本次改动不会保留，包括默认设备接管恢复标记 —— "
                    "请确认该目录可写、磁盘未满：" +
                    appDataDir() + "（后续同样失败不再重复记录）");
        });
        // 成功一次就把提示撤掉：磁盘满之后清出空间，保存会自己恢复，
        // 提示必须跟着事实走，不能挂到进程结束。
        setConfigSaveOkHook([]() { g_configSaveFailed.store(false); });

        // 配置文件损坏 → 从 .bak 恢复成功，但写回主文件失败。
        //
        // 这条必须与上面那条分开：含义完全不同 ——
        //   上面：改动存不住
        //   这条：**这次启动是好的（内存已恢复），但下次启动还会坏**
        // 将来有人报「主文件还是坏的」，靠这条日志能直接对上。
        // （2026-10-24 遗留清单第 1 条）
        setConfigRecoverFailHook([]() {
            static bool logged = false;
            if (logged) return;
            logged = true;
            logLine("配置文件已从备份恢复，但写回主文件失败 —— "
                    "本次运行正常，下次启动可能再次损坏；"
                    "请检查配置目录是否可写（或磁盘是否已满）");
        });
        // 恢复**成功**也要说一声：设置会退回「上一次成功保存」的状态。
        // 不吭声的话，用户只会觉得「程序自己把我的设置改了」——
        // 尤其当他刚改过一项、还没触发保存就碰到写坏的情况。
        setConfigRecoveredHook([]() {
            static bool logged = false;
            if (logged) return;
            logged = true;
            logLine("配置文件损坏，已从备份恢复并写回（原文件保留为 "
                    "bridge_config.json.corrupt）；"
                    "设置可能退回到上一次成功保存的状态");
            // 托盘还没建好，先记标志 —— 图标一起就把这条提示挂上去。
            g_configRecoveredOnLoad.store(true);
        });
    }

    // ★ 尽早把界面语言定下来。
    //
    // 下面几处（单实例提示、--fix-firewall 的结果弹窗）都走 i18n::trw()，
    // 而正常的「读配置 → setLang」在很后面 —— 那时语言还是默认的英文，
    // 于是中文用户会看到一个英文的「已经有程序在运行了」。
    //
    // ⚠️ 这次 loadConfig **不是纯读取**：配置损坏时它会做恢复并写回主文件。
    //    原注释写「只读文件、不改任何全局状态、不写盘、不生成 deviceId，
    //    所以不会破坏『被挡掉的进程不产生副作用』」—— 那个描述在
    //    v1.5.41 给 loadConfig 加上恢复写回之后就失实了，而注释没人更新。
    //    （2026-10-24 复查指出）
    //
    //    实际后果：第二个实例若在配置损坏时启动，会在单实例闸之前
    //    就写 .corrupt、改主文件。写回成功时是"被挡掉的进程修好了主文件"
    //    （方向良性但越权）；失败时留下 .corrupt。窗口很窄，已知不修 ——
    //    但注释必须如实，否则下一个人会按"纯读取"的前提去改这里。
    {
        BridgeConfig earlyCfg;
        loadConfig(defaultConfigPath(), earlyCfg);
        i18n::setLang(i18n::fromConfigValue(earlyCfg.language));
    }

    if (anotherInstanceIsRunning()) {
        CoUninitialize();
        return 0;
    }

    // 放行规则检查：必须放在单实例检测**之后** ——
    // 要被单实例挡掉的那一份进程只会一闪而过，不该弹这个窗口。
    //
    // 也放在读配置之前：它是纯粹的"能不能联网"问题，与用户设置无关。
    // 但托盘模式以外（--console 等）同样需要，所以只排除那两个内部开关
    //（--fix-firewall / --clean-firewall-rules，它们本来就在干这件事）。
    if (wantTray) {
        // 自启项失效就顺手修正（静默，只写日志）。
        // 放在防火墙检查之前：它不弹窗，不会跟后面那个提示抢注意力。
        fixAutoStartIfStale();
        logAutoStartStatus();
        tAfterAutostart = GetTickCount64();
        checkFirewallRuleAtStartup();
        tAfterFirewall = GetTickCount64();
    }

    // 两个钩子已在上面（earlyCfg 那次加载之前）注册 —— 那里是全函数最早
    // 的 loadConfig 调用点。这里不再重复注册。
    //
    // 历史：它们先是在这里，后来移到紧接其后的主加载之前（第五次修复），
    // 再后来移到 earlyCfg 之前（第六次修复）。每一次都是同一个问题：
    // 没数清「配置损坏」到底有几个检测点。

    // 运行时数据在 %LOCALAPPDATA%/AirPlayBridge/
    std::string cfgPath = defaultConfigPath();
    // 上次异常退出可能留下半成品 .tmp（写到这里就被杀了）。
    // 现在清掉：本进程还没开始写，删不到"正在写的"那份。
    // 删得掉 = 确实有残留 → 记一条，说明上次不是正常退出。
    if (DeleteFileW(acpToWide(cfgPath + ".tmp").c_str())) {
        logLine("清理了上次退出时残留的配置半成品（bridge_config.json.tmp）");
    }
    BridgeConfig cfg;
    loadConfig(cfgPath, cfg);
    tAfterConfig = GetTickCount64();


    // ★ 必须在**任何设备接管之前**跑。原来这段在 tryConnect 之后 ——
    //   而那时可能已经接管过（切到了 CABLE），于是「恢复」和「接管」打架：
    //   实测表现是「上次强杀留下了标记，这次启动既不恢复也不清标记」。
    //   （2026-10-18 第四轮整改时发现）
    // ---- 崩溃保护：自检上次是否异常退出 ----
    // 如果配置里记着"接管前的设备"，说明上次没走正常退出流程。
    // 而当前默认设备还是虚拟声卡的话，就把它切回去 —— 否则用户
    // 会以为电脑坏了（完全没声音，且不知道发生了什么）。
    const bool havePreCaptureName = !cfg.preCaptureDevice.empty();
    const bool havePreCaptureSnapshot =
        (cfg.preCaptureDeviceMask & 1) && !cfg.preCaptureConsoleId.empty();
    if (hasPreCaptureRecovery(cfg)) {
        bool restored = false;
        if (havePreCaptureSnapshot) {
            RenderRoleSnapshot roles;
            roles.consoleId = cfg.preCaptureConsoleId;
            roles.multimediaId = cfg.preCaptureMultimediaId;
            roles.communicationsId = cfg.preCaptureCommunicationsId;
            roles.mask = static_cast<unsigned>(cfg.preCaptureDeviceMask);
            logLine("检测到上次异常退出，按三角色快照逐项恢复默认音频设备");
            restored = restoreDefaultRenderRoles(roles);
        } else {
            logLine("检测到上次异常退出，按旧设备名保守恢复虚拟角色");
            restored = restoreLegacyDefaultRenderRoles(cfg.preCaptureDevice);
        }
        if (restored) {
            clearPreCaptureRecovery(cfg);
            g_preCaptureRecoveryPending.store(false);
            logLine("默认音频设备恢复完成，接管标记已清除");
        } else {
            g_preCaptureRecoveryPending.store(true);
            g_takeoverRestoreFailed.store(true);
            logLine("默认音频设备恢复未完成，保留完整标记以便下次重试");
        }
        saveConfig(cfgPath, cfg);
    }
    // 设备标识：第一次运行生成一个，之后一直复用
    if (cfg.deviceId.empty()) {
        cfg.deviceId = makeDeviceId();
        saveConfig(cfgPath, cfg);
    }
    g_deviceId = cfg.deviceId;

    // 延迟：**尊重用户存下的值，不做自动迁移。**
    //
    // 这里原来有一条「低于 250ms 一律提到 250ms 并落盘」。当时的依据是对的：
    // 250ms 是 AP2 的现实下限，低于它有欠载爆音风险（实测 120ms 明显、
    // 150ms 间歇性少量）；而 120~150 又恰好是我们自己给过的默认值，
    // 用户什么都没选就带着一个会爆音的配置 —— 那是我们的错，不是他的偏好。
    //
    // 但那个前提后来变了，两个修复把下限往下推了：
    //   v1.5.2  连接期间的音频不再灌满本地缓冲（水位 87% → 12%，余量 48ms → 323ms）
    //   v1.5.3  发包节奏回到设计值（时钟精度，主循环 30ms → 20ms）
    // 实测 150ms 长时间播放已无爆音。
    //
    // 所以改成**只记录、不改值**：用户显式选的值就是他的偏好，必须被记住。
    // 风险提示交给滑块窗口的档位评价（「可能爆音」/「接近下限」/「推荐」），
    // 而不是启动时偷偷改掉他的设置。
    if (cfg.latencyMs < 250) {
        logLine("延迟 " + std::to_string(cfg.latencyMs) +
                "ms（低于推荐的 250ms；如遇卡顿可在菜单里调高）");
    }

    // 值不在档位上时不再吸附到最近档位 —— 滑块调出来的 7.5 秒会被吸成 8 秒。
    // 菜单里这种情况由「自定义（滑块）」那一项承接勾选（见菜单构建处）。
    // --volume 命令行直设音量（0–100，写进配置持久化）。
    // 以前解析完就丢 —— 文档宣称有效、实际静默忽略（2026-10-31 外部审查 P2-2）。
    // 语义与菜单同一套：钳制范围、写 cfg、落盘。
    if (volume >= 0) {
        volume = volume > 100 ? 100 : volume;   // 外层已保证 >= 0（R4）
        cfg.volume = volume;
        saveConfig(cfgPath, cfg);
        logLine("命令行 --volume " + std::to_string(volume) + "%，已保存");
    }
    if (volume < 0) volume = cfg.volume;

    // 枚举可选采集端点，供托盘菜单使用。
    // 只做一次 —— 菜单树必须在弹出前建好，展开时才去枚举 COM 会卡。
    // 插拔设备后要刷新的话，重启程序即可（这类操作极罕见）。
    // 应用界面语言（默认英文）。首装引导里改过语言后会再应用一次。
    i18n::setLang(i18n::fromConfigValue(cfg.language));
    {
        // 漏翻自检：加了新界面文案却忘了补英文时，这里会报出来。
        // （查不到译文时 tr() 原样返回中文，界面不会空 ——
        //   但英文用户会看到一句中文，所以还是要知道。）
        int tr_ = 0, tot_ = 0;
        i18n::coverage(&tr_, &tot_);
        logLine("界面语言: " + std::string(i18n::toConfigValue(i18n::current())) +
                "（词条 " + std::to_string(tr_) + "/" + std::to_string(tot_) + "）");
    }

    setCaptureDeviceId(cfg.captureDeviceId);

    // 「连接时静音电脑扬声器」的崩溃恢复 ——
    // 和 preCaptureDevice 同一个模式：正常退出会清掉这个标记，
    // 启动时看到它还在，说明上次是被强杀的，端点多半还静着。
    if (cfg.localMutedByUs) {
        logLine("检测到上次异常退出时电脑扬声器仍处于静音，正在恢复");
        // ★ 只有恢复成功才清标记（D4 同一条原则，2026-10-18 审查 P2-4）。
        //   失败就留着 —— 下次启动还能再试，否则用户永久静音且无人再管。
        //   恢复按静音时落盘的端点 id 找回（N3）：上次静的端点和这次的
        //   默认端点不一定是同一个，认错了会把恢复打在别人的端点上。
        if (setSystemMutedOn(false, cfg.localMutedEndpointId)) {
            cfg.localMutedByUs = false;
            cfg.localMutedEndpointId.clear();
            saveConfig(cfgPath, cfg);
        } else {
            logLine("恢复电脑扬声器失败：保留标记，下次启动重试");
            // 托盘还没建好，先记标志（见托盘创建后的补挂）。
            g_muteRestoreFailedOnLoad.store(true);
        }
    }
    // 采集设备列表**不在启动时枚举**。
    //
    // 它只服务「设备 › 采集设备」这个子菜单，绝大多数用户从不打开；
    // 而 enumerate render endpoints + 逐个读 friendly name 是 COM 调用，
    // 慢的时候能有几十毫秒，全压在最敏感的启动路径上不划算。
    // 改成第一次打开菜单时再装（见 buildCaptureDeviceListIfNeeded）。
    g_captureDevicesLoaded.store(false);

    // 把加载到的设置写进日志 —— 用户能确认"上次调的值记住了"。
    logLine("配置目录: " + appDataDir());
    logLine("已加载设置: 音量 " + std::to_string(cfg.volume) + "%，延迟 " +
            std::to_string(cfg.latencyMs) + " ms" +
            "，音质 " + qualityLevelName(cfg.qualityLevel) +
            (cfg.lastDeviceName.empty() ? "" : ("，设备 " + cfg.lastDeviceName)) +
            // 采集端点是否被指定：排查「采的是哪个设备」时，
            // 先确认配置里到底有没有这一项，比去翻 json 快。
            (getCaptureDeviceId().empty() ? "" : "，采集端点已指定") +
            // 本机标识（前 8 位）：接收端眼里我们就是这串。两台电脑互相顶掉时，
            // 用户能看到两边标识不同 —— 这是「同一台设备被认成两个」还是
            // 「两个进程抢同一个身份」的第一手区分依据。
            (g_deviceId.empty() ? "" : ("，本机标识 " + g_deviceId.substr(0, 8))));

    // ---- 一次性命令 ----
    if (wantAudioDevices || !setDefaultArg.empty()) {
        // 把当前采集端点一起传进去：诊断输出要能回答「程序在采哪个」，
        // 而不只是「系统里有哪些」。
        // 顺便判一下有没有虚拟输出端点（接管模式的前提）——这里只按名字
        // 匹配，不尝试切换（切换有副作用，诊断命令不能动用户的默认设备）。
        int virtualSinkState = -1;
        buildCaptureDeviceListIfNeeded();
        if (!g_captureDevices.empty()) {
            virtualSinkState = 0;
            for (const auto& dev : g_captureDevices) {
                bool hit = false;
                for (const char* n : kVirtualSinks) {
                    if (!dev.second.empty() && dev.second.find(n) != std::string::npos) {
                        hit = true;
                        break;
                    }
                }
                if (hit) { virtualSinkState = 1; break; }
            }
        }
        printAudioDevices(getCaptureDeviceId(), virtualSinkState);
        // 本机标识：接收端按它区分设备。用户报「两台电脑互相顶掉」时，
        // 对比两边这个值就能看出是同一个身份还是两个。
        if (!g_deviceId.empty()) {
            audioOut("\n本机标识: %s\n", g_deviceId.substr(0, 8).c_str());
        }
        if (!setDefaultArg.empty()) {
            audioOut("\n");
            if (setDefaultRenderDevice(setDefaultArg)) {
                Sleep(200);
                audioOut("已切换到: %s\n",
                         getDefaultRenderDeviceName().c_str());
            } else {
                audioOut("切换失败: 没有匹配 '%s' 的设备\n",
                         setDefaultArg.c_str());
                CoUninitialize();
                return 1;
            }
        }
        CoUninitialize();
        return 0;
    }

    if (wantInstall) {
        bool ok = setAutoStart(true);
        std::printf(ok ? "已注册开机自启。\n" : "注册失败。\n");
        CoUninitialize();
        return ok ? 0 : 1;
    }
    if (wantUninstall) {
        bool ok = setAutoStart(false);
        std::printf(ok ? "已取消开机自启。\n" : "取消失败。\n");
        CoUninitialize();
        return ok ? 0 : 1;
    }
    if (wantList) {
        // 用 audioOut 而不是 printf：它会同时写一份到 audio-devices.log，
        // 从没有控制台的父进程拉起时（双击、计划任务）也能看到结果。
        audioOut("扫描中...\n");
        // 扫描耗时一起报：用户说「扫描很慢」时，第一个要确认的是
        // 到底慢在扫描（网段/接收端）还是慢在后面的握手。
        const ULONGLONG listT0 = GetTickCount64();
        auto all = discoverAirPlayDevices(3000);
        const ULONGLONG listScanMs = GetTickCount64() - listT0;
        auto devs = filterDevices(all, cfg);
        if (devs.empty()) {
            audioOut("没有发现设备（扫描耗时 %llu ms）。\n",
                        static_cast<unsigned long long>(listScanMs));
            // 空白结论最容易让人以为程序坏了 —— 给一句能往下走的提示。
            // 排查顺序有讲究：网段不通和「被隐藏」是两种完全不同的原因，
            // 后者在菜单里点两下就能确认，所以放前面。
            audioOut("  请确认：接收端与电脑在同一网段；"
                        "若只是被菜单里的「隐藏设备」过滤掉了，"
                        "在「设备 › 隐藏设备」里能看到并恢复。\n");
            // 另一条常被忽略的分支：网段通、但本机没有可用的输出端点
            // （采不到声音也就谈不上推流）—— 指向能直接回答的那条命令。
            audioOut("  也可运行 --audio-devices 查看本机音频端点与虚拟声卡状态。\n");
        } else {
            // 先给总数：用户贴这段给别人看时，「一共几台」是第一眼要的信息，
            // 数行数容易漏（尤其被隐藏设备过滤过之后）。
            audioOut("共 %zu 台设备（扫描耗时 %llu ms）：\n", devs.size(),
                        static_cast<unsigned long long>(listScanMs));
            // 过滤提示：这里用的是 filterDevices 的结果，被「隐藏设备」挡掉的
            // 不会出现。不写这一句时，用户会觉得「明明扫到了却不在列表里」。
            // 说「配置里隐藏了 N 台」而不是「过滤掉 N 台」：隐藏列表记的是
            // deviceId，被隐藏的那台此刻未必在网段内，说成「过滤掉」会虚报。
            if (!cfg.ignoredDeviceIds.empty()) {
                audioOut("  （配置里隐藏了 %zu 台设备，不在上面的列表里）\n",
                            cfg.ignoredDeviceIds.size());
            }
        }
        for (auto& d : devs) {
            // 固件 + 能力位一起打：--list 本来就是诊断入口，
            // 排查「对端行为变了」时这两项是第一手信息。
            std::string tail = deviceFirmwareLabel(d);
            if (!d.features.empty()) {
                if (!tail.empty()) tail += "  ";
                tail += "features=" + d.features;
            }
            // 协议版本也打出来：AirPlay 1 与 2 的握手路径不同，
            // 「同一台设备换个固件就连不上」时这是第一个要确认的差异。
            if (d.isAirPlay2) tail = tail.empty() ? "AP2" : ("AP2  " + tail);
            // deviceId 前 8 位：一台设备同时有有线 + WiFi 时会有两条同名条目
            // （同一台机器、两个地址），菜单里靠 IP 区分，这里再给一段 id，
            // 复制给别人看时能确认「说的是不是同一台」。
            if (!d.deviceId.empty()) {
                if (!tail.empty()) tail += "  ";
                tail += "id=" + d.deviceId.substr(0, 8);
            }
            // 端口一并显示 —— 默认 7000 之外的值往往意味着接收端被改过配置，
            // 而这正是「扫到了却连不上」的常见原因。
            std::string hostPort = d.host;
            if (d.port > 0) hostPort += ":" + std::to_string(d.port);
            // 用间隔号分隔而不是补空格对齐：中文设备名按字节补格永远对不齐，
            // 而「名称 · 地址 · 固件」读起来也不比表格差。
            audioOut("  %s  ·  %s%s%s\n", deviceLabel(d).c_str(), hostPort.c_str(),
                        tail.empty() ? "" : "  ·  ", tail.c_str());
        }
        if (!devs.empty()) {
            // 诊断闭环：扫到了但连不上时，下一步该做什么。
            audioOut("  提示：某个设备连不上时，可用 --host <地址> 直连测试（跳过扫描）。\n");
        }
        // 本机在接收端眼里的身份（前 8 位）。两台电脑互相顶掉时，
        // 对比两边这一行就能确认是不是同一个身份在抢。
        if (!g_deviceId.empty()) {
            audioOut("本机标识: %s\n", g_deviceId.substr(0, 8).c_str());
        }
        CoUninitialize();
        return 0;
    }

    // ---- 命令行模式 ----
    if (wantConsole || !hostArg.empty()) {
        SetConsoleCtrlHandler(onCtrl, TRUE);

        std::vector<AirPlayDevice> devs;
        std::string host = hostArg;

        if (host.empty()) {
            std::printf("扫描局域网 AirPlay 设备...\n");
            std::fflush(stdout);
            devs = filterDevices(discoverAirPlayDevices(2500), cfg);
            const AirPlayDevice* d = pickDeviceConsole(devs);
            if (!d) {
                std::printf("没有可用设备。\n");
                CoUninitialize();
                return 1;
            }
            host = d->host;
            cfg.lastHost = d->host;
            if (!d->deviceId.empty()) cfg.lastDeviceId = d->deviceId;
            if (!d->name.empty())     cfg.lastDeviceName = d->name;
            saveConfig(cfgPath, cfg);
            std::printf("目标: %s (%s)\n", d->name.c_str(), host.c_str());
        }

        Session sess;
        sess.cfg = &cfg;
        sess.host = host;
        // ★ cfgPath 必须给。缺了它，这个会话的崩溃恢复标记一个都不会落盘：
        //   接管默认播放设备后如果被强杀（Ctrl+C 之外的所有情况 ——
        //   关窗、任务管理器、断电），本地标记没写进配置，
        //   下次启动时那段"看到标记就把默认设备切回去"的逻辑看不到它，
        //   于是**电脑永久停在 CABLE Input 上，完全没声音，任何模式都不自愈**。
        //   托盘模式一直是给的，只有 console / 直连 IP 这条路漏了
        //   （2026-10-23 外部审查 P2-3，此后连续四轮挂在待办第一位）。
        sess.cfgPath = cfgPath;
        // 命令行模式：会话摘要也打到 stdout，见 Session::teardown。
        sess.echoSummaryToStdout = true;
        // 连上时打一条「启动到可用」的耗时 —— 与托盘模式同口径，
        // 排查「开机很久才有声音」时两种模式的数据能直接对比。
        sess.onConnected = [tBoot](bool ok) {
            if (!ok) return;
            static bool once = false;
            if (once) return;
            once = true;
            std::printf(">> 已连接（启动后 %llu ms，%s）\n",
                        static_cast<unsigned long long>(GetTickCount64() - tBoot),
                        g_takeoverActive.load() ? i18n::tr("接管")
                                                : i18n::tr("监听复制"));
            std::fflush(stdout);
        };
        sess.onStatus = [](const std::string& s) {
            std::printf(">> %s\n", s.c_str());
            std::fflush(stdout);
        };

        std::string err;
        if (!sess.start(err)) {
            std::printf("启动失败: %s\n", err.c_str());
            CoUninitialize();
            return 1;
        }

        // 本机标识：命令行模式也要能看到（排查「两台电脑互相顶掉」时，
        // 用户往往两边各跑一次 --console 对比）。
        if (!g_deviceId.empty()) {
            std::printf("本机标识: %s\n", g_deviceId.substr(0, 8).c_str());
        }
        // 配置是从备份恢复来的？命令行没有托盘提示，直接打一行。
        if (g_configRecoveredOnLoad.load()) {
            std::printf(">> 配置文件曾损坏，已从备份恢复（设置可能退回上次保存的状态）\n");
        }
        std::printf(">> 串流中，Ctrl+C 停止\n");
        std::fflush(stdout);        // ★ 掉线就退出，不能干挂着。
        //
        //   原来只判 g_stop（Ctrl+C）。接收端关闭连接后 sess.running 变 false，
        //   pump() 什么都不做，而循环照转 —— 屏幕永远停在「>> 串流中」，
        //   用户以为还在放，其实早就断了。console 是一次性直连工具，
        //   掉线后继续假装工作没有任何价值。
        //   （2026-10-23 外部审查 P3，2026-10-24 修）
        //
        //   不在这里做自动重连：命令行模式没有退避循环、没有托盘反馈，
        //   静默重连反而会让用户分不清"真连上了"和"还在重试"。
        while (!g_stop.load()) {
            sess.pump();
            if (!sess.running.load()) {
                std::printf(">> 连接已断开，退出\n");
                std::fflush(stdout);
                break;
            }
            // pump() 本身不睡眠，裸转会把一个核跑满。
            Sleep(8);
        }
        sess.teardown();

        // 命令行模式没有托盘、也没有「更多设置 › 日志」入口 ——
        // 直接把路径打出来，用户不必去猜 %LOCALAPPDATA% 在哪。
        std::printf("日志: %s\n", (appDataDir() + "bridge.log").c_str());
        std::fflush(stdout);

        CoUninitialize();
        return 0;
    }

    // ---- 托盘模式 ----
    TrayIcon tray;
    // 初始 tooltip 用**中性名字**：这一刻还没问用户选哪种语言，
    // 写「未连接」就必然有一半用户看到看不懂的字（以前是硬编码中文，
    // 英文用户首启第一眼就是中文）。连通状态由随后的 onConnected/onStatus 覆盖。
    if (!tray.create(kAppDisplayName)) {
        // 托盘图标建不起来 = 用户双击之后**屏幕上什么都没有**，程序看起来
        // 像根本没启动。这里必须弹一个框说明，否则用户只能去猜是杀软拦了、
        // 还是程序坏了。日志只有翻文件的人看得到。
        logLine("托盘图标创建失败，无法显示界面，程序退出");
        std::wstring tip = i18n::trw(
            "无法创建托盘图标，程序将退出。\n\n"
            "常见原因：任务栏/资源管理器没有运行，或系统资源不足。\n"
            "可以稍后重试，或重启资源管理器后再打开本程序。");
        promptUser(tip.c_str(), kAppDisplayNameW, MB_OK | MB_ICONERROR);
        CoUninitialize();
        return 1;
    }

    // 配置刚从备份恢复过？补一条常驻提示。
    // 恢复发生在读配置那一刻（图标还不存在），所以这里补挂；日志里那条
    // 只有翻文件的人看得到，用户看的是托盘。
    if (g_configRecoveredOnLoad.exchange(false)) {
        tray.setAdvice("config-recovered", i18n::tr(
            "配置文件曾损坏，已从备份恢复（设置可能退回上次保存的状态）"));
    }
    if (g_muteRestoreFailedOnLoad.exchange(false)) {
        tray.setAdvice("mute-restore-failed", i18n::tr(
            "电脑扬声器仍是静音（自动恢复失败）：请在系统里手动打开"));
    }

    Session sess;
    sess.cfg = &cfg;
    sess.cfgPath = cfgPath;   // 崩溃保护要用
    // 启动只弹「已连接」一条气泡；其余提示都进托盘 tooltip（TrayAdvice）。
    sess.onFirstConnect = [&tray](const std::string& dev) {
        // 首次连上弹一次。托盘图标只有 16px，颜色变化不明显，
        // 新用户需要一个明确的"连上了"信号。
        tray.notify(kAppDisplayName,
                    dev.empty() ? std::string(i18n::tr("已连接"))
                                : (std::string(i18n::tr("已连接: ")) + dev));
    };
    sess.onStatus = [&tray, &sess](const std::string& s) {
        std::string tip = "AirPlay Bridge - " + s;
        // 握手一直连不上时，tooltip 里补一句可读的排查方向 ——
        // 用户看的是托盘，不是日志；日志里那条 netsh 命令他未必找得到。
        //
        // 只在"连接中"状态下补，且同样要连续失败够多次才出现：
        // 偶发一次超时不该让 tooltip 变长。
        //
        // 这里只改 tooltip，不弹气泡 —— 重连循环里弹气泡是骚扰。
        if (sess.running.load() &&
            g_handshakeFailStreak.load() >= kFirewallHintAfterFails) {
            tip += i18n::tr("（若持续失败请检查防火墙入站规则）");
        }
        tray.setTooltip(tip);
        // 日志仍写成一行：logLine 给每条打时间戳，多行文案会在日志里留下
        // 几行没有时间戳的续行，翻日志时容易当成别的东西。
        std::string forLog = s;
        for (char& c : forLog) {
            if (c == '\n') c = ' ';
        }
        logLine(forLog);
    };
    // 捕获 cfgPath：下面「静音扬声器」那几条要落盘（崩溃恢复用）。
    // &sess：静音那一段要读 sess.muteCheckFromWake（本次会话是不是唤醒来的）。
    sess.onConnected = [&tray, &cfg, &cfgPath, &sess, tBoot](bool ok) {
        tray.setConnected(ok);
        // 首次连上时记一条「启动到可用」的总耗时。
        //
        // 用户报「开机后很久才有声音」时，光有分段启动耗时（自启/防火墙/配置）
        // 不够 —— 大头往往在扫描 + 握手，而那段发生在 tryConnect 里。
        // 这条把「启动 → 真的连上」闭合起来，一眼能看出是启动慢还是连接慢。
        if (ok) {
            static bool firstConnectLogged = false;
            if (!firstConnectLogged) {
                firstConnectLogged = true;
                logLine("首次连接完成：启动后 " +
                        std::to_string(GetTickCount64() - tBoot) + " ms");
            }
        }
        // 连上了就把「没找到设备」「曾静音已解除」这类**瞬时状态**的常驻提示撤掉。
        //
        // ★ 这两个 key 此前只设不清：启动时没扫到设备 → tooltip 里挂上
        //   「没找到 AirPlay 设备…」，之后连上了那行还赖在提示里，
        //   用户看到「已连接」和「没找到设备」同时存在，只会以为程序在胡说。
        //   常驻提示必须跟着状态走，不能只写不擦。
        if (ok) {
            tray.clearAdvice("no-device");
            tray.clearAdvice("mute-healed");
        }
        // tooltip 的"基础文案"跟着图标一起走 —— 这两者必须始终一致，
        // 分成两条独立的路就一定会有一条被漏掉。
        // 具体状态（失败原因、断开原因）稍后由 onStatus 覆盖上去。
        tray.setTooltip(ok ? i18n::tr("AirPlay Bridge - 已连接")
                           : i18n::tr("AirPlay Bridge - 未连接"));

        // 连接时静音电脑自己的扬声器，断开时恢复。
        //
        // 三条边界：
        //  1. 只在**没走虚拟声卡接管**时做 —— 接管中默认端点已经是虚拟设备，
        //     用户本来就听不到，静音它没有意义（而且会污染我们的判断）。
        //     ★ 2026-10-30 实测：这条边界原来**没实现** —— 条件里查的是
        //       preCaptureDevice（崩溃恢复标记），跟接管状态无关，于是
        //       「已接管」之后紧跟着又打「已静音电脑扬声器」，而此刻默认端点
        //       已经是 CABLE Input —— 静音的是采集源本身。后果：环回恒为 0，
        //       表现为连上没声音、待机后再也醒不来（用户为此排查了一上午）。
        //  2. **用户本来就静音**的话，我们什么都不做 —— 断开时也不去打开，
        //     那是他自己设的状态，不该被一个音频程序改掉。
        //  3. 恢复只看 g_mutedByUs，不受开关影响 —— 用户中途关掉开关时，
        //     已经静音的端点也必须还回去。
        //
        // 「没静成」的提示每次状态切换都先撤掉：连接时重新判定、断开后
        // 它就没有意义了。只在失败分支清除是不够的（断开时根本走不到那里）。
        tray.clearAdvice("mute-failed");
        if (ok) {
            // muteGaveUp：本次运行已经因为「静音后采不到电平」放弃过自动静音，
            // 不再重试 —— 否则会话一重建就又静上，来回抖。
            if (cfg.muteLocalOnConnect && !g_takeoverActive.load() &&
                !hasPreCaptureRecovery(cfg) &&
                !muteGaveUp && !g_mutedByUs.load()) {
                g_wasMutedBefore.store(isSystemMuted());
                // ★ 端点 id 拿不到就**不静音**（2026-10-30 实测事故）。
                //   静音只作用于「当时的默认端点」，而恢复必须按 id 找回 ——
                //   没有 id 就等于造出一个「静了但不知道静的是谁」的状态：
                //   下次启动的恢复会退回「当前默认端点」，一旦那时默认设备
                //   不是被静的那个（崩溃后常停在 CABLE），恢复就打在别人身上，
                //   还顺手把 localMutedByUs 清成 false —— 用户真正的扬声器
                //   就此永久静音，表现为「关掉程序后没声音、再开也连不上」。
                //   宁可这次不静音，也不能留下无法恢复的状态。
                const std::string muteTargetId = defaultRenderEndpointId();
                if (!g_wasMutedBefore.load() && !muteTargetId.empty() &&
                    setSystemMuted(true)) {
                    g_mutedByUs.store(true);
                    // 记下「这次静音是发生在唤醒会话里吗」。
                    // 唤醒 = 用户正在播放，静音后第一个窗口无电平即可断定
                    // 驱动把环回也静掉了（见主循环健康检查那段）。
                    muteFromWake = sess.muteCheckFromWake.load();
                    sess.muteCheckFromWake.store(false);   // 一次性
                    // 新的一次静音 = 新的一轮观测，那条诊断日志可以再说一次。
                    muteNoSignalLogged = false;
                    // ★★ 必须在这里把峰值累积清零 —— 这是整个判据能否生效的前提。
                    //
                    //   g_peakWindow 是 producer 线程**无条件**累积的
                    //   （见上面那行），而 start() 的顺序是
                    //     开采集(:2186) → 起 producer(:2352) → 握手(:2419)
                    //   —— 采集和累积都**早于**握手完成。
                    //   而静音发生在 launched(true) 里，也就是握手之后。
                    //
                    //   于是静音那一刻，g_peakWindow 里已经攒着握手期间
                    //   （0.5~2 秒）的**静音前响亮帧**。不清它的话，连接后的
                    //   第一个 5 秒窗口必然读到 pk >= kSilencePeak，
                    //   计数器被重置成 0 —— 而默认待机也是 5 秒，
                    //   第二个"干净"窗口永远晚于拆会话。
                    //   结果：判据在默认配置下**确定性失效**，循环照旧。
                    //   （2026-10-24 第三次复查指出；前两次分别败于
                    //     条件互斥、计数攒不齐，这次败于窗口没锚定到事件。）
                    //
                    //   清零后第一个窗口只含静音后的电平：
                    //     fromWake 会话 → pk=0 → 计数 1 ≥ need=1 → 立刻撤销，
                    //     且发生在 t1 < 静音+5s，恒早于待机拆会话。
                    if (sess.capture)
                        sess.capture->discardQueuedAudio([&] { g_peakWindow.reset(); });
                    else
                        g_peakWindow.reset();
                    // ★ 记下「静的是哪个端点」—— 恢复要按 id 找回。
                    //   setSystemMuted 操作的是**取的那一刻的默认端点**：
                    //   会话中途用户换了默认设备（或拔出触发自动迁移），
                    //   断开时的「默认」已不是现在静的这个 —— 按默认恢复
                    //   会打在别人的端点上（原来那个永久静着，新默认上
                    //   用户自己的静音反而被打开）。
                    //   （2026-10-24 二次全面复审 N3；见 sysvolume.h 配对说明）
                    cfg.localMutedEndpointId = muteTargetId;
                    // 落盘：万一进程被强杀，下次启动能据此把端点还回去。
                    cfg.localMutedByUs = true;
                    saveConfig(cfgPath, cfg);
                    logLine("已静音电脑扬声器（断开时自动恢复）");
                } else if (!g_wasMutedBefore.load()) {
                    // 开关开着却没静成：电脑会继续出声，和设备的声音叠在一起。
                    // 原来这里**一行日志都没有**，用户只觉得「这开关没用」。
                    logLine(muteTargetId.empty()
                        ? "未能静音电脑扬声器：拿不到默认端点 id（跳过，避免留下无法恢复的静音）"
                        : "未能静音电脑扬声器：系统拒绝了静音请求");
                    tray.setAdvice("mute-failed", i18n::tr(
                        "电脑扬声器未能静音：本次连接时电脑会继续出声（可手动关闭）"));
                }
            }
        } else if (g_mutedByUs.load()) {
            // 同 ①：成功才清，失败保留标记等下次（P2-4）。
            // 恢复按静音时记下的端点 id 找回（N3，见上面静音处的说明）。
            if (setSystemMutedOn(false, cfg.localMutedEndpointId)) {
                g_mutedByUs.store(false);
                cfg.localMutedEndpointId.clear();
                if (cfg.localMutedByUs) {
                    cfg.localMutedByUs = false;
                    saveConfig(cfgPath, cfg);
                }
                // ★ 这条必须在**成功分支里**。
                //
                //   原来它写在 if/else 之外 —— 恢复失败时日志会同时出现
                //   「恢复失败：保留标记」和「已恢复电脑扬声器的声音」，
                //   自相矛盾。排查「断开后电脑还是没声音」时，这两行会把人
                //   引向完全相反的方向。（2026-12-08 复查发现）
                logLine("已恢复电脑扬声器的声音");
                tray.clearAdvice("mute-restore-failed");
            } else if (cfg.localMutedByUs) {
                logLine("断开时恢复电脑扬声器失败：保留标记，下次启动重试");
                // 用户视角：电脑突然没声音，而他不知道是程序干的。
                tray.setAdvice("mute-restore-failed", i18n::tr(
                    "电脑扬声器仍是静音（自动恢复失败）：请在系统里手动打开"));
            }
        }
    };

    // 菜单打开期间继续推音频 IO。
    // TrackPopupMenu 自带模态消息循环，主循环在里面完全停摆 ——
    // 不在这儿接上这口气，点一下托盘声音就会断。
    // 窗口被要求关闭（任务管理器 / 系统关机）时走和菜单「退出」同一条路 ——
    // 设 g_stop 让主循环收尾（拆会话、恢复默认设备、删托盘图标）。
    //
    // 以前没有这条：DefWindowProcW 收到 WM_CLOSE 直接销毁窗口，
    // 而主循环只认 g_stop，于是进程变成没有窗口的僵尸 ——
    // 清理跑过了但任务管理器里还挂着，磁盘上的「接管中」标记也清不掉。
    tray.setQuitRequest([]() { g_stop.store(true); });

    tray.setMenuPump([&]() {
        // 这个回调本身就跑在主线程上，所以顺手刷新主线程心跳 ——
        // 菜单开着等用户点是正常的，不该被看门狗当成卡死；
        // 反过来，菜单真卡住时这里就不跳了，看门狗照抓不误。
        g_mainTick.store(steadyNowMs());
        // 必须用非阻塞版本；即使 running 已被失败回调清掉，也要继续调用，
        // 让 pumpNonBlocking 做一次快速回滚，完整 teardown 留给主循环。
        sess.pumpNonBlocking();
    });

    std::vector<AirPlayDevice> discovered;
    // discovered 的最后一次真扫时间（steady_clock 毫秒；0 = 从没扫过）。
    // 让重复重连不再每 5 秒同步重扫 2.5 秒 —— 见 resolveDevice。
    long long lastScanMs = 0;

    // 用「记住的设备」直接开一条会话（不扫网段）。
    //
    // 抽出这条路径是为了让两处复用同一份逻辑（这里只写一遍）：
    //   1) skipResolve —— 待机唤醒，等那 2.5 秒扫描开头的声音就丢了；
    //   2) 常规重连 —— 先直连试一次，失败才回落到扫描（见 tryConnect）。
    //
    // sess.host 为空时用 cfg.lastHost 补上（连带 deviceId / deviceName），
    // 这样即便进程刚起来 sess 还是空的也能直连。
    //
    // 返回 true 表示会话已建起来（start() 成功返回，握手结果由 pump 决定）；
    // false 表示没有可用目标或 start() 直接失败 —— 此时不弹气泡，
    // 由调用方决定后续（重连循环里反复弹气泡是骚扰）。
    auto startWithRememberedDevice = [&](bool quickProbe) -> bool {
        if (sess.host.empty()) {
            if (cfg.lastHost.empty()) return false;   // 没记住任何设备
            sess.host = cfg.lastHost;
            sess.deviceId = cfg.lastDeviceId;
            sess.deviceName = cfg.lastDeviceName;
            // 这条路径不扫网段，但每次直连前都做一次有界身份 probe，避免旧 IP
            // 被另一台 AirPlay 设备占用时静默送错音频。普通重连最多 400ms，
            // 待机唤醒最多 150ms；probe 超时仍按现有路径直连。
            sess.deviceFirmware.clear();
            AirPlayDevice probed;
            if (probeAirPlayDevice(sess.host, probed, quickProbe ? 150 : 400)) {
                if (!sess.deviceId.empty() &&
                    (probed.deviceId.empty() || probed.deviceId != sess.deviceId)) {
                    logLine("注意: " + sess.host + " 上应答的设备与上次记录的不是同一台（" +
                            probed.deviceId + " != " + sess.deviceId + "），改走扫描");
                    sess.directHostInvalidated.store(true);
                    return false;
                }
                sess.deviceFirmware = deviceFirmwareLabel(probed);
            }
        }
        sess.usingRememberedHost.store(true);
        std::string err;
        return sess.start(err, true);
    };

    // 尝试连接（托盘模式：优先历史设备；没有历史则自动选 HomePod）
    //
    // skipResolve = true 时不扫描网段，直接用 sess 里已经记住的
    // host / deviceId / deviceName 建会话。待机唤醒走这条路 ——
    // 扫描要 2.5 秒，等它扫完开头的声音已经错过了。
    //
    // forceScan = true 时无视设备缓存强制重扫（用户点"重新扫描"用）。
    //
    // 常规重连（skipResolve = false）也先试一次直连：
    // resolveDevice 会同步扫网段 2.5 秒，每次重连都扫一遍，托盘菜单就僵住。
    // 记住的设备通常还活着，直连基本都能成 —— 扫描留作回落。
    auto tryConnect = [&](bool skipResolve = false, bool forceScan = false) {
        if (sess.running.load()) return;

        // ★ 自愈：采集端点处于静音时，环回恒为 0（实测 Realtek：静音 → 0，
        //   解除 → 11669），程序不可能工作。无论静音是谁设的 —— 旧版本遗留、
        //   用户手滑、还是崩溃时没来得及恢复 —— 开流前一律解除，否则表现
        //   就是「放音乐却永远连不上」，而且日志里只有一行行峰值 0，毫无线索。
        //
        //   只在「不是本会话我们静的音」时动手（g_mutedByUs），否则会和
        //   「连接时静音电脑扬声器」抢同一个开关。
        if (!g_mutedByUs.load() && isSystemMuted()) {
            if (setSystemMuted(false)) {
                logLine("采集端点处于静音（环回采不到声音），已自动解除");
                // 上一次连接解除失败留下的常驻提示到这里就过期了。
                tray.clearAdvice("mute-unmute-failed");
                if (!muteHealNotified) {
                    muteHealNotified = true;
                    // 不弹气泡：只进 tooltip 的常驻提示。
                    tray.setAdvice("mute-healed",
                                   i18n::tr("电脑输出曾静音，已自动解除"));
                }
            } else {
                logLine("采集端点处于静音，且解除失败 —— 本次连接大概率没有声音");
                // 用户视角：连上了、显示已连接，但一点声音都没有。
                // 只写日志等于没说 —— 他不知道是"电脑静音"这么简单的原因。
                tray.setAdvice("mute-unmute-failed", i18n::tr(
                    "采集端点仍是静音：本次连接很可能没有声音（请在系统音量里打开）"));
            }
        } else {
            // 静音已经不在了（用户手动打开，或本来就没静音）：上一次的提示过期。
            // 只在失败分支清除是不够的 —— 用户自己修好之后那行会一直挂着。
            tray.clearAdvice("mute-unmute-failed");
        }

        // 直连路径：skipResolve 走它；forceScan（重新扫描）不走 ——
        // 用户点"重新扫描"就是要真扫，不能被记住的设备挡住。
        const bool tryDirect = skipResolve ||
                               (!forceScan && !cfg.lastHost.empty() &&
                                !sess.directHostInvalidated.load());
        if (tryDirect) {
            if (startWithRememberedDevice(skipResolve)) return;   // 直连成功
            // 直连失败：静默回落。这里绝不能弹「启动失败」——
            // 重连循环每几秒来一次，会反复弹气泡。
            if (skipResolve) return;   // 待机唤醒没有回落路径，交给常规重连
        }

        if (resolveDevice(sess, cfg, discovered, lastScanMs, forceScan)) {
            sess.usingRememberedHost.store(false);
            // 已重新定位到目标，旧历史地址失效状态不再需要；start 失败
            // 也不应把后续重试永久锁在扫描路径。
            sess.directHostInvalidated.store(false);
            std::string err;
            if (!sess.start(err)) {
                tray.setTooltip(i18n::tr("AirPlay Bridge - 启动失败"));
                tray.notify(kAppDisplayName,
                                std::string(i18n::tr("启动失败: ")) + err);
            } else {
                cfg.lastHost = sess.host;
                if (!sess.deviceId.empty()) cfg.lastDeviceId = sess.deviceId;
                if (!sess.deviceName.empty()) cfg.lastDeviceName = sess.deviceName;
                saveConfig(cfgPath, cfg);
            }
        } else {
            // 扫描没找到设备不代表旧 IP 已永久消失；下一轮仍允许带身份
            // probe 的直连，避免 mDNS 暂时失败时形成永久锁定。
            sess.directHostInvalidated.store(false);
            tray.setTooltip(i18n::tr("AirPlay Bridge - 未找到设备"));
            // 首次运行那一次把说明放进 tooltip 常驻提示（不弹气泡）：
            // 否则用户只看到一个灰图标，无从判断是坏了还是没配好。
            if (g_notifyIfNoDevice.exchange(false)) {
                tray.setAdvice("no-device", i18n::tr(
                    "没找到 AirPlay 设备。请确认音箱已通电，"
                    "并且和这台电脑在同一个网络下。"));
            }
        }
    };


    // 看门狗线程：只托盘模式拉起来。
    // 它盯着 g_mainTick —— 主线程每轮循环都会刷新它，哪天刷不动了
    // （卡在扫描 / 开采集 / 握手里），日志里就会留下"卡了多久、卡在哪"。
    g_mainTick.store(steadyNowMs());
    std::thread watchdog(watchdogLoop);

    // ---- 首次运行引导 ----
    //
    // 只在「用户手动打开托盘模式」时做，而且只做一次。
    // 绝不能在开机自启启动时做（那是 --last）—— 用户每次开机都被问
    // 一遍会非常烦。
    //
    // 放在这里而不是更早：托盘图标刚创建好，弹窗时图标已经在了，
    // 用户不会看到一个"没有来处"的对话框。
    if (wantTray && !wantLast && !cfg.askedAutoStart) {
        g_notifyIfNoDevice.store(true);   // 这次没扫到设备就提示一下
        // 先问界面语言 —— 必须排在「问自启」之前，
        // 这样后面那个弹窗出来时已经是用户选的语言了。
        askLanguageOnFirstRun(cfg, cfgPath);
        i18n::setLang(i18n::fromConfigValue(cfg.language));
        cfg.askedAutoStart = true;
        saveConfig(cfgPath, cfg);         // 先落盘，之后再崩也不会重复问
        askAutoStartOnFirstRun();
    }

    // 立即尝试连接。
    //
    // 以前这里是 if (wantLast || !cfg.lastHost.empty()) —— 只有"连过"
    // 才立即连。于是**首次运行**要干等一个重连退避周期（5 秒）才轮到它，
    // 而那 5 秒里菜单显示"尚未扫描到设备"，用户以为程序坏了。
    // 既然迟早都会连（重连分支一定会触发），不如立刻开始。
    tryConnect();

    // 启动耗时汇总（一条日志，便于用户贴回来定位「启动慢」）。
    {
        const ULONGLONG tEnd = GetTickCount64();
        auto seg = [](ULONGLONG a, ULONGLONG b) -> std::string {
            return (a && b && b >= a) ? std::to_string(b - a) : std::string("-");
        };
        logLine("启动耗时: 总计 " + std::to_string(tEnd - tBoot) + " ms"
                "（自启 " + seg(tBoot, tAfterAutostart) +
                " / 防火墙 " + seg(tAfterAutostart, tAfterFirewall) +
                " / 配置 " + seg(tAfterFirewall, tAfterConfig) +
                " / 托盘+首连 " + seg(tAfterConfig, tEnd) + "）");
    }

    // 主循环：同时 pump 托盘消息和网络
    auto lastCheck = std::chrono::steady_clock::now();
    // 重连退避：连续失败时逐次翻倍，避免每 5 秒猛扫一次
    int retryBackoffSec = 5;
    // 连接持续这么久才认为「真的连上了」，把重连退避复位回 5 秒。
    // 取值依据：HomePod 踢掉会话前通常能撑 3~8 秒，10 秒足以区分
    // 「短暂连上就被踢」和「稳定在用」。
    constexpr int kBackoffResetSec = 10;
    // 用户主动断开标记。
    // true = 用户自己点的"断开"，不要自动重连；
    // false = 正常状态（网络断线仍然自动重连）。
    // 没有这个标志的话，用户点完断开 5 秒后它又自己连上了。
    bool userDisconnected = false;
    // 默认播放设备没恢复的提示当前是否挂着（只主线程读写）。
    bool takeoverRestoreAdviceShown = false;
    // 接管因 COM/配置失败没做成的提示当前是否挂着（只主线程读写）。
    bool takeoverComAdviceShown = false;
    // 配置保存失败的提示当前是否挂着（只主线程读写）。
    bool configSaveAdviceShown = false;
    // 采集设备不可用的提示当前是否挂着（只主线程读写）。
    bool captureLostAdviceShown = false;
    // 后台扫描（避免阻塞托盘消息循环）

    while (!g_stop.load()) {
        // 每轮开头：先记心跳，再把阶段重置成"空闲"。
        // 顺序不能反 —— 先记时间戳，看门狗才不会把"上一轮的阶段"算成这一轮。
        g_mainTick.store(steadyNowMs());
        setPhase(PHASE_IDLE);

        // 没找到虚拟声卡时提示一次（由 Session 置位，这里负责弹）。
        // 为什么要说：这种情况下电脑和 AirPlay 设备会**同时出声**，后者慢约
        // 200ms，听起来像回声。用户不知道原因，只会觉得「音质有问题」。
        if (sess.takeoverUnavailable && !takeoverAdviceShown) {
            takeoverAdviceShown = true;
            // 不弹气泡：只进 tooltip 的常驻提示。
            tray.setAdvice("virtual-cable", i18n::tr(
                "未检测到虚拟声卡：电脑与设备会同时出声（可装 VB-Cable）"));
        }

        // 默认播放设备没恢复：电脑现在很可能没有声音，而用户不知道原因。
        // 这不是一次性状态 —— 之后任何一次回滚成功都会清零标志，提示跟着撤掉。
        if (g_takeoverRestoreFailed.load() != takeoverRestoreAdviceShown) {
            takeoverRestoreAdviceShown = g_takeoverRestoreFailed.load();
            if (takeoverRestoreAdviceShown) {
                tray.setAdvice("takeover-restore-failed", i18n::tr(
                    "默认播放设备未能恢复：电脑可能没有声音，请在系统设置里改回原来的输出设备"));
            } else {
                tray.clearAdvice("takeover-restore-failed");
            }
        }

        // 接管因 COM/配置读写失败而没做成：电脑与设备会同时出声（回声）。
        // 和「没装虚拟声卡」分开说，因为解决方式完全不同（重启程序 / 重试）。
        if (sess.takeoverComFailed != takeoverComAdviceShown) {
            takeoverComAdviceShown = sess.takeoverComFailed;
            if (takeoverComAdviceShown) {
                tray.setAdvice("takeover-failed", i18n::tr(
                    "无法隔离系统声音（音频设备信息读取失败）：电脑与设备会同时出声，可稍后重连或重启程序再试"));
            } else {
                tray.clearAdvice("takeover-failed");
            }
        }

        // 配置存不住：改了的设置重启后会丢，接管恢复标记也一起丢。
        // 成功保存一次就撤（由 saveConfig 的成功钩子清零）。
        if (g_configSaveFailed.load() != configSaveAdviceShown) {
            configSaveAdviceShown = g_configSaveFailed.load();
            if (configSaveAdviceShown) {
                tray.setAdvice("config-save-failed", i18n::tr(
                    "设置无法保存：本次改动重启后会丢失（请检查磁盘空间与目录权限）"));
            } else {
                tray.clearAdvice("config-save-failed");
            }
        }

        // 采集设备打不开或中途失效：重连循环会一直重试，但用户看不出
        // 「为什么连不上、该动哪里」。采集恢复后（start 成功打开）自动撤掉。
        if (sess.captureDeviceLost != captureLostAdviceShown) {
            captureLostAdviceShown = sess.captureDeviceLost;
            if (captureLostAdviceShown) {
                tray.setAdvice("capture-failed", i18n::tr(
                    "采集设备不可用：请检查设备连接，或在「设备 › 采集设备」里换一个"));
            } else {
                tray.clearAdvice("capture-failed");
            }
        }

        tray.pump([&](TrayEvent e) {
            // 左键和右键都弹菜单。
            // 只认右键的话，习惯左键的人会以为程序坏了 ——
            // 托盘工具没有别的入口，点不开等于失联。
            // 托盘图标的约定本来就是"点它看菜单"，左右键不该有区别。
            if (e != TrayEvent::RightClick && e != TrayEvent::LeftClick) return;

            std::vector<TrayMenuItem> menu;
            // 状态区：拆成两行，避免设备名把菜单撑得过宽。
            // 第一行只有状态本身，第二行是设备名 + IP。
            {
                std::string line1, line2, line3;
                if (sess.connected.load()) {
                    // 状态行带上运行模式，与托盘提示同一套说法：
                    // 「电脑会不会同时出声」是连接后最常被问的一句。
                    line1 = std::string(i18n::tr("已连接")) + "  ·  " +
                            (g_takeoverActive.load() ? i18n::tr("接管")
                                                     : i18n::tr("监听复制"));
                    // 设备名单独一行；过长则截断，避免把菜单撑宽。
                    // ★ 必须走 truncateUtf8 —— 直接 substr 按字节切会把
                    //   中文设备名的最后一个字砍成半个，显示成「客厅 HomePod�...」。
                    //   托盘提示那条路早就修过（tooltip_text.h），菜单这条漏着。
                    const std::string who =
                        sess.deviceName.empty() ? sess.host : sess.deviceName;
                    line2 = fxchain::truncateUtf8(who, 22);
                    // IP 再单独一行（短，不会撑宽菜单）。
                    // 名字为空时 line2 已经是 host 了，别再写一遍 ——
                    // 托盘提示里做了这个去重，菜单没有（两行同一个 IP）。
                    line3 = (sess.deviceName.empty()) ? std::string() : sess.host;
                } else if (sess.running.load()) {
                    line1 = i18n::tr("连接中…");
                } else {
                    line1 = i18n::tr("未连接");
                }
                // 状态行左侧用彩色圆点（绿=已连接，灰=未连接）。
                // 原生菜单不能给文字上色，圆点位图是唯一能做彩色的方式。
                // 1 = 绿点（已连接），2 = 空心点（未连接）。
                // 位图区是菜单自带的（系统在那儿画对号），SetMenuItemBitmaps
                // 可以把对号换成我们自己的图形。
                int dot = sess.connected.load() ? 1 : 2;
                // enabled 必须是 true：菜单对 enabled=false 的项一律画成灰色，
                // 那样文字和位图都会被系统灰色化，怎么调都出不来颜色。
                // 这里设成可点，但 MENU_STATUS 在回调里不做任何事。
                // 已连接时打勾（checked=true）：系统会用蓝底画那个勾，
                // 跟"开机自启"选中时一模一样 —— 这是原生菜单唯一
                // 能做出彩色高亮的地方。未连接则不打勾。
                // 只用系统自己的勾（蓝底那个），不要再挂自定义位图 ——
                // 位图会把勾的位置占掉，反而看不到勾。
                // 设备名和 IP 设成不可点（enabled=false），视觉上清楚它们是说明文字。
                bool markConnected = sess.connected.load();
                menu.push_back({line1, MENU_STATUS, true, false, markConnected, 0});
                if (!line2.empty()) menu.push_back({line2, MENU_STATUS, false, false, false});
                if (!line3.empty()) menu.push_back({line3, MENU_STATUS, false, false, false});
            }
            menu.push_back({"", 0, true, true, false});   // 分隔线
            menu.push_back({i18n::tr(sess.running.load() ? "断开" : "连接"), MENU_TOGGLE});

            // 防火墙修复入口：**只在需要时才出现**。
            //
            // 常驻显示，不做任何条件判断。
            //
            // 之前试着「只在缺规则时显示」，结果是把唯一的入口藏起来了：
            // 刚装好还没连过 -> 失败计数是 0 -> 不显示；已经加过规则 ->
            // 也不需要显示。两头都看不到它，用户根本不知道有这个东西。
            //
            // 点它时的行为才是分流的地方（见 MENU_FIX_FIREWALL 分支）：
            // 没规则就加，有规则就告诉用户已经配好了。
            // "选择设备"是个真子菜单（向右展开），内容来自缓存的设备列表。
            // 之所以要缓存：Windows 的菜单树必须在弹出前一次建好，
            // 没法在展开的那一刻去扫网段。
            // 「设备」一级子菜单：把 选择设备 / 隐藏设备 / 采集设备 收进来。
            //
            // 为什么可以收成三级：这三项都是**低频**的 —— 程序本来就会自动
            // 连上次的设备，用户配好一次基本不再动。家里也就一两台设备，
            // 不存在频繁切换。所以多两级展开可以接受，换来的是一级菜单更短。
            TrayMenuItem devGroup;
            devGroup.id = MENU_DEVICE_GROUP;
            devGroup.label = i18n::tr("设备");
            // 设备列表**直接**挂在「设备 ›」下 ——
            // 不再套一层「选择设备」：在叫「设备」的组里点「选择设备」是重复的，
            // 而且换设备要多展开一层。
            {
                // 列表来自缓存（扫描只在连接路径上发生）。明显陈旧时先说一句，
                // 否则「音箱换了 IP / 改了名」之后菜单还显示旧信息，用户会以为
                // 扫描没生效 —— 而刷新入口就在下面两行。
                const long long age = (lastScanMs > 0) ? (steadyNowMs() - lastScanMs) : -1;
                if (age > kDeviceMenuStaleMs) {
                    devGroup.children.push_back(
                        {i18n::tr("列表可能已过期，点「重新扫描」刷新"), 0, false, false, false});
                }
                if (discovered.empty()) {
                    // 缓存是空的（还没扫过，或者上次啥也没找到）
                    devGroup.children.push_back({i18n::tr("尚未扫描到设备"), 0, false, false, false});
                } else {
                    for (size_t i = 0; i < discovered.size(); ++i) {
                        TrayMenuItem d;
                        d.label = deviceMenuLabel(discovered[i]);
                        d.id = static_cast<int>(kDeviceMenuBase + i);
                        // 当前连着的打勾
                        d.checked = sess.connected.load() &&
                                    !discovered[i].host.empty() &&
                                    discovered[i].host == sess.host;
                        devGroup.children.push_back(std::move(d));
                    }
                }
                devGroup.children.push_back({"", 0, true, true, false});
                devGroup.children.push_back({i18n::tr("重新扫描"), MENU_RESCAN_SUB, true, false, false});
                // 设备列表和下面两项设置之间也隔一条线
                devGroup.children.push_back({"", 0, true, true, false});
            }

            // 「隐藏设备」子菜单 —— 列出**全部**扫到的设备，勾选 = 显示。
            //
            // 为什么必须列全部：被隐藏的设备不出现在「选择设备」里，
            // 如果这里也只列可见的，用户就再也没有入口把它放回来了 ——
            // 那会变成「一隐藏就永远消失」。
            {
                TrayMenuItem hideItem;
                hideItem.id = MENU_HIDE_DEVICE;
                hideItem.label = i18n::tr("隐藏设备");
                std::vector<AirPlayDevice> all;
                {
                    std::lock_guard<std::mutex> lk(g_lastScanAllMutex);
                    all = g_lastScanAll;
                }
                if (all.empty()) {
                    // ★ 必须过 tr()：菜单文字是直接进原生菜单的，不走任何翻译层。
                    //   同一个词组在上面「设备」子菜单里走的是 i18n::tr()，
                    //   这里漏了 —— 英文界面会显示中文（2026-10-24 复查指出）。
                    hideItem.children.push_back(
                        {i18n::tr("尚未扫描到设备"), 0, false, false, false});
                } else {
                    for (size_t i = 0; i < all.size(); ++i) {
                        TrayMenuItem d;
                        // ★ 用和「选择设备」一样的 deviceMenuLabel（名字 + IP）。
                        //   这里读的是**未过滤**的 g_lastScanAll：一台设备
                        //   同时有有线 + WiFi 时会有两条同名条目（按 deviceId
                        //   去重只作用在选择列表的 filterDevices）—— 光写
                        //   名字就是两条一模一样的「客厅 HomePod」，点哪条
                        //   都一样，用户分不清也分不出。带上 IP 至少能区分。
                        //   （2026-10-24 二次全面复审 N6）
                        d.label = deviceMenuLabel(all[i]);
                        d.id = static_cast<int>(kHideDeviceMenuBase + i);
                        // 勾选 = 显示中。取消勾选即隐藏。
                        bool ignored = false;
                        for (auto& ig : cfg.ignoredDeviceIds)
                            if (!ig.empty() && ig == all[i].deviceId) {
                                ignored = true; break;
                            }
                        d.checked = !ignored;
                        // 没有 deviceId 的设备无法被记住，禁止操作。
                        d.enabled = !all[i].deviceId.empty();
                        hideItem.children.push_back(std::move(d));
                    }
                }
                devGroup.children.push_back(std::move(hideItem));
            }

            // 「采集设备」子菜单 —— 指定从哪个输出端点采声音。
            // 默认跟随系统默认输出设备（绝大多数人不用改）。
            {
                TrayMenuItem capItem;
                capItem.id = MENU_CAPTURE_DEVICE;
                capItem.label = i18n::tr("采集设备");
                // 第一次展开菜单时才枚举端点（启动路径不背这个 COM 调用）。
                buildCaptureDeviceListIfNeeded();
                capItem.children.push_back({i18n::tr("跟随系统默认"),
                                           MENU_CAPTURE_DEVICE + 1000,
                                           true, false,
                                           cfg.captureDeviceId.empty()});
                if (!g_captureDevices.empty())
                    capItem.children.push_back({"", 0, true, true, false});
                else
                    // 空子菜单看起来像「坏了」：明确说一句没有设备。
                    capItem.children.push_back({i18n::tr("(未检测到采集设备)"),
                                                0, false, false, false});
                for (size_t i = 0; i < g_captureDevices.size(); ++i) {
                    TrayMenuItem d;
                    d.label = g_captureDevices[i].second.empty()
                                  ? std::string(i18n::tr("(未命名设备)"))
                                  : g_captureDevices[i].second;
                    d.id = static_cast<int>(kCaptureDeviceMenuBase + i);
                    d.checked = (cfg.captureDeviceId ==
                                 g_captureDevices[i].first);
                    capItem.children.push_back(std::move(d));
                }
                devGroup.children.push_back(std::move(capItem));
            }
            menu.push_back(std::move(devGroup));

            // 延迟 / 音量 / 音质 —— 三个都是音频参数，都做成真子菜单。
            //
            // 内容都是固定的预设档位，不需要扫描，所以可以直接建成
            // 带 children 的子菜单 —— 这样系统会自动加个 › 箭头，
            // 用户一眼就知道能展开。

            // 延迟
            {
                TrayMenuItem it;
                it.id = MENU_LATENCY;   // 父项本身不可点，但保留 id 便于识别
                it.label = std::string(i18n::tr("延迟")) + "  " + std::to_string(cfg.latencyMs) + " ms";
                for (int i = 0; i < kLatencyLevelCount; ++i) {
                    it.children.push_back({i18n::tr(kLatencyLevels[i].label),
                                           kLatencyMenuBase + i,
                                           true, false,
                                           cfg.latencyMs == kLatencyLevels[i].ms});
                }
                it.children.push_back({"", 0, true, true, false});
                // 当前值不等于任何预设档位时，勾打在「自定义」上 ——
                // 光比档位会让滑块调出来的值一个勾都没有。
                bool latencyCustom = true;
                for (int i = 0; i < kLatencyLevelCount; ++i)
                    if (cfg.latencyMs == kLatencyLevels[i].ms) latencyCustom = false;
                it.children.push_back({i18n::tr("自定义（滑块）…"), MENU_LATENCY_CUSTOM,
                                       true, false, latencyCustom});
                menu.push_back(std::move(it));
            }

            // 音量
            {
                TrayMenuItem it;
                it.id = MENU_VOLUME;
                it.label = std::string(i18n::tr("音量")) + "  " + std::to_string(cfg.volume) + "%";
                for (int i = 0; i < kVolumeLevelCount; ++i) {
                    it.children.push_back({i18n::tr(kVolumeLevels[i].label),
                                           kVolumeMenuBase + i,
                                           true, false,
                                           cfg.volume == kVolumeLevels[i].pct});
                }
                it.children.push_back({"", 0, true, true, false});
                // 当前值不等于任何预设档位时，勾打在「自定义」上 ——
                // 光比档位会让滑块调出来的值一个勾都没有。
                bool volumeCustom = true;
                for (int i = 0; i < kVolumeLevelCount; ++i)
                    if (cfg.volume == kVolumeLevels[i].pct) volumeCustom = false;
                it.children.push_back({i18n::tr("自定义（滑块）…"), MENU_VOLUME_CUSTOM,
                                       true, false, volumeCustom});
                menu.push_back(std::move(it));
            }

            // 音质
            {
                TrayMenuItem it;
                it.id = MENU_QUALITY;
                const std::string curQuality = qualityLevelName(cfg.qualityLevel);
                it.label = std::string(i18n::tr("音质")) + "  " + curQuality;
                // ★ 勾选按**档位名**匹配，不是按数值相等。
                //
                //   音质是 0–100 连续量，而档位只是几个拐点（0/20/45/70/90）；
                //   qualityLevelName() 用**区间**给名字（>=80 都叫「至臻」），
                //   默认值 100 因此显示成「音质  至臻」，可数值上不等于 90 ——
                //   按相等判定时，标题写着「至臻」、子菜单里却勾在
                //   「自定义（滑块）」上，用户只会认为勾错了。
                //   按名字匹配后，标题说什么、勾就落在哪，两者永远一致。
                //   点它仍会把值设成该档位的数值（90），这是用户主动选择的结果。
                bool qualityCustom = true;
                for (int i = 0; i < kQualityLevelCount; ++i) {
                    const bool sameTier =
                        (curQuality == i18n::tr(kQualityLevels[i].label));
                    if (sameTier) qualityCustom = false;
                    it.children.push_back({i18n::tr(kQualityLevels[i].label),
                                           kQualityMenuBase + i,
                                           true, false,
                                           cfg.qualityLevel == kQualityLevels[i].value ||
                                               sameTier});
                }
                it.children.push_back({"", 0, true, true, false});
                // 没有任何档位区间覆盖当前值时才勾「自定义」。
                it.children.push_back({i18n::tr("自定义（滑块）…"), MENU_QUALITY_CUSTOM,
                                       true, false, qualityCustom});
                menu.push_back(std::move(it));
            }
            menu.push_back({"", 0, true, true, false});
            // 更多设置 —— 平时不需要动的那些收在这里。
            // 命名照 Apple 系统设置的习惯：短名词短语、不放动词、不塞解释。
            {
                TrayMenuItem adv;
                adv.id = MENU_ADVANCED;
                // 叫「更多设置」而不是「高级设置」：里面五项都是常规设置，
                // 没有一项是"改了会出问题"的那种。用「高级」会让用户连不上时
                // 犹豫「高级的我不该碰」—— 恰好挡住最需要它的场景。
                adv.label = i18n::tr("更多设置");

                // 连接诊断：检查并修复网络放行（原来叫「修复连接问题」，动词开头太长）
                adv.children.push_back({i18n::tr("连接诊断"), MENU_FIX_FIREWALL});

                // 无声音时待机：原来叫「静音自动待机」——
                // 「静音」和「待机」两个概念粘在一起，容易被读成「静音就待机」。
                TrayMenuItem it;
                it.id = MENU_STANDBY;   // 父项本身不可点，但保留 id 便于识别
                const bool sbOn = standbyActiveConfig(cfg);
                it.label = sbOn
                               ? (std::string(i18n::tr("无声音时待机")) + "  " +
                                  tenthsToSecsText(cfg.standbyTenths))
                               : (std::string(i18n::tr("无声音时待机")) + "  " +
                                  i18n::tr("关闭"));
                bool standbyCustom = true;
                for (int i = 0; i < kStandbyLevelCount; ++i) {
                    const bool on = sbOn &&
                                    cfg.standbyTenths == kStandbyLevels[i].tenths;
                    if (on) standbyCustom = false;
                    it.children.push_back({i18n::tr(kStandbyLevels[i].label),
                                           kStandbyMenuBase + i,
                                           true, false, on});
                }
                it.children.push_back({"", 0, true, true, false});
                // 值不等于任何档位时勾打在「自定义（滑块）」上 —— 光比档位
                // 会让滑块调出来的 7.5 秒一个勾都没有。
                it.children.push_back({i18n::tr("自定义（滑块）…"), MENU_STANDBY_CUSTOM,
                                       true, false, standbyCustom});
                it.children.push_back({"", 0, true, true, false});
                // 时长为 0 也走这一项 —— 0 在语义上就是关闭。
                it.children.push_back({i18n::tr("关闭（不自动待机）"), MENU_STANDBY + 1000,
                                       true, false, !sbOn});
                adv.children.push_back(std::move(it));

                // 静音本机输出：原来叫「连接时静音电脑扬声器」——
                // 一句话塞进菜单，Apple 不会这么写。
                adv.children.push_back({i18n::tr("静音本机输出"), MENU_MUTE_LOCAL,
                                        true, false, cfg.muteLocalOnConnect});

                // 开机自启：这里**不用** macOS 的「登录时打开」——
                // 参考系统设置的措辞是为了更好懂，而中文 Windows 用户对
                // 「开机自启」远比直译过来的说法熟。参考不等于照搬。
                adv.children.push_back({i18n::tr("开机自启"), MENU_AUTOSTART,
                                        true, false, isAutoStartEnabled()});

                // 语言排在「日志」之上：它比翻日志更常被点。
                // 语言：用各语言自己的写法作项名 —— 中文用户找「中文」、
                // 英文用户找「English」，都不需要先看懂另一种语言。
                {
                    TrayMenuItem lang;
                    lang.id = MENU_LANGUAGE;
                    lang.label = i18n::tr("语言");
                    const i18n::Lang cur = i18n::current();
                    lang.children.push_back({i18n::nativeName(i18n::Lang::Zh),
                                             MENU_LANGUAGE_ZH, true, false,
                                             cur == i18n::Lang::Zh});
                    lang.children.push_back({i18n::nativeName(i18n::Lang::En),
                                             MENU_LANGUAGE_EN, true, false,
                                             cur == i18n::Lang::En});
                    adv.children.push_back(std::move(lang));
                }

                adv.children.push_back({i18n::tr("日志"), MENU_OPEN_LOG});

                menu.push_back(std::move(adv));
            }
            // 关于 —— 检查更新并进来了：点开就是版本信息，有新版本再告诉用户。
            // 版本号不放在菜单标题里（那是「关于」弹窗该说的）。
            // 版本号直接写在菜单项上 —— 用户想确认「我装的是哪一版」时
            // 不用点开弹窗，右键托盘图标一眼就能看到。弹窗里那一行仍保留
            // （那里还带对端固件和项目主页）。
            menu.push_back({std::string(i18n::tr("关于")) + "  v" + kAppVersion,
                            MENU_ABOUT});
            menu.push_back({"", 0, true, true, false});
            menu.push_back({i18n::tr("退出"), MENU_QUIT});

            // 打点：TrackPopupMenu 跑的是模态消息循环，主循环在里面停摆。
            // 这一步卡住的话用户看到的就是"点托盘没反应"。
            setPhase(PHASE_MENU_OPEN);
            tray.showMenu(menu, [&](int id) {
                // 设备列表里点了一项：直接连它。
                // 「隐藏设备」子菜单的点击 —— 切换该设备的显示/隐藏。
                //
                // ★ 必须带上界。原来只写 id >= kHideDeviceMenuBase（1600，无上界），
                // 而「采集设备」的 ID 是 kCaptureDeviceMenuBase + i = 1700+i，
                // 落进这个区间后会被当成 all[100+i] —— 家庭网络到不了 100 台设备，
                // idx < all.size() 恒假，静默 return。结果：采集设备子菜单里
                // 选任何具体端点都没反应，只有「跟随系统默认」还活着。
                if (id >= kHideDeviceMenuBase && id < kCaptureDeviceMenuBase) {
                    std::vector<AirPlayDevice> all;
                    {
                        std::lock_guard<std::mutex> lk(g_lastScanAllMutex);
                        all = g_lastScanAll;
                    }
                    const size_t idx =
                        static_cast<size_t>(id - kHideDeviceMenuBase);
                    if (idx < all.size() && !all[idx].deviceId.empty()) {
                        const std::string& did = all[idx].deviceId;
                        auto& v = cfg.ignoredDeviceIds;
                        auto it = std::find(v.begin(), v.end(), did);
                        if (it == v.end()) {
                            v.push_back(did);
                            logLine("已隐藏设备: " + all[idx].name);
                        } else {
                            v.erase(it);
                            logLine("已恢复显示设备: " + all[idx].name);
                        }
                        saveConfig(cfgPath, cfg);
                    }
                    return;
                }

                // 「采集设备」子菜单的点击 —— 选中即保存并重连生效。
                if (id == MENU_CAPTURE_DEVICE + 1000) {
                    cfg.captureDeviceId.clear();
                    setCaptureDeviceId(std::string());
                    saveConfig(cfgPath, cfg);
                    logLine("采集设备改为跟随系统默认，重连生效");
                    if (sess.running.load()) {
                        sess.teardown();
                        tryConnect();
                    }
                    return;
                }
                if (id >= kCaptureDeviceMenuBase) {
                    const size_t ci =
                        static_cast<size_t>(id - kCaptureDeviceMenuBase);
                    if (ci < g_captureDevices.size()) {
                        cfg.captureDeviceId = g_captureDevices[ci].first;
                        setCaptureDeviceId(cfg.captureDeviceId);
                        saveConfig(cfgPath, cfg);
                        logLine("采集设备改为: " + g_captureDevices[ci].second +
                                "，重连生效");
                        if (sess.running.load()) {
                            sess.teardown();
                            tryConnect();
                        }
                    }
                    return;
                }

                // 这些 id 在子菜单里（kDeviceMenuBase + 序号）。
                if (id >= kDeviceMenuBase &&
                    id < kDeviceMenuBase + static_cast<int>(discovered.size())) {
                    const size_t idx = static_cast<size_t>(id - kDeviceMenuBase);
                    // ★ 清掉「用户主动断开」标记 —— 从设备列表挑一台来连，
                    //   和按「连接」是同一个意图，两条路必须一致。
                    //
                    //   原来只有 MENU_TOGGLE 的清零分支会动这个标志，
                    //   设备列表这条路不清。后果：用户先手动断开（标志=true），
                    //   再从列表点一台设备 → 这次连接如果失败（接收端忙/刚断电），
                    //   标志还挡着，自动重连一次都不试，用户以为程序死了。
                    //   （2026-10-23 外部审查 P3，2026-10-24 修）
                    userDisconnected = false;
                    sess.teardown();
                    sess.host = discovered[idx].host;
                    sess.deviceId = discovered[idx].deviceId;
                    sess.deviceName = discovered[idx].name;
                    sess.deviceFirmware = deviceFirmwareLabel(discovered[idx]);
                    sess.usingRememberedHost.store(false);
                    std::string err;
                    if (!sess.start(err)) {
                        logLine("启动失败: " + err);
                        tray.setTooltip(i18n::tr("AirPlay Bridge - 启动失败"));
                        tray.notify(kAppDisplayName,
                                std::string(i18n::tr("启动失败: ")) + err);
                    } else {
                        cfg.lastHost = sess.host;
                        if (!sess.deviceId.empty()) cfg.lastDeviceId = sess.deviceId;
                        if (!sess.deviceName.empty()) cfg.lastDeviceName = sess.deviceName;
                        saveConfig(cfgPath, cfg);
                        sess.directHostInvalidated.store(false);
                    }
                    return;
                }

                // 延迟档位
                if (id >= kLatencyMenuBase && id < kLatencyMenuBase + kLatencyLevelCount) {
                    cfg.latencyMs = kLatencyLevels[id - kLatencyMenuBase].ms;
                    saveConfig(cfgPath, cfg);
                    logLine("延迟切换为 " + std::to_string(cfg.latencyMs) + "ms，重连生效");
                    tray.notify(kAppDisplayName,
                                    std::string(i18n::tr("延迟已设为 ")) +
                                    std::to_string(cfg.latencyMs) +
                                    i18n::tr("ms，正在重连…"));
                    // 延迟写在握手参数里，必须重连才生效
                    if (sess.running.load()) {
                        sess.teardown();
                        tryConnect();
                    }
                    return;
                }
                if (id == MENU_LATENCY_CUSTOM) {
                    const int picked = showLatencyDialog(cfg.latencyMs, tray.handle());
                    // 值没变就不要重连：点「应用」但没动滑块是常事，
                    // 而延迟是握手参数 —— 白重连一次就是几百毫秒断音。
                    if (picked > 0 && picked != cfg.latencyMs) {
                        cfg.latencyMs = picked;
                        saveConfig(cfgPath, cfg);
                        logLine("延迟改为 " + std::to_string(picked) + "ms，重连生效");
                        tray.notify(kAppDisplayName,
                                        std::string(i18n::tr("延迟已设为 ")) +
                                        std::to_string(picked) +
                                        i18n::tr("ms，正在重连…"));
                        if (sess.running.load()) {
                            sess.teardown();
                            tryConnect();
                        }
                    }
                    return;
                }

                // 音量档位
                if (id >= kVolumeMenuBase && id < kVolumeMenuBase + kVolumeLevelCount) {
                    const int v = kVolumeLevels[id - kVolumeMenuBase].pct;
                    cfg.volume = v;
                    saveConfig(cfgPath, cfg);
                    // 音量是运行时参数，改了立刻生效，不用重连
                    if (sess.sender) sess.sender->setVolume(v);
                    logLine("音量改为 " + std::to_string(v) + "%");
                    return;
                }
                if (id == MENU_VOLUME_CUSTOM) {
                    const int v = showVolumeDialog(cfg.volume, tray.handle());
                    // 值没变就什么都不做（不必写盘，也不必再发一次网络命令）。
                    if (v >= 0 && v != cfg.volume) {
                        cfg.volume = v;
                        saveConfig(cfgPath, cfg);
                        if (sess.sender) sess.sender->setVolume(v);
                        logLine("音量改为 " + std::to_string(v) + "%");
                    }
                    return;
                }

                // 音质档位
                if (id >= kQualityMenuBase && id < kQualityMenuBase + kQualityLevelCount) {
                    cfg.qualityLevel = kQualityLevels[id - kQualityMenuBase].value;
                    saveConfig(cfgPath, cfg);
                    logLine("音质档位改为 " + std::to_string(cfg.qualityLevel) + "，重连生效");
                    tray.notify(kAppDisplayName, i18n::tr("音质已调整，正在重连…"));
                    // 重采样器在会话建立时初始化，要重连才生效
                    if (sess.running.load()) {
                        sess.teardown();
                        tryConnect();
                    }
                    return;
                }
                if (id == MENU_QUALITY_CUSTOM) {
                    const int q = showQualityDialog(cfg.qualityLevel, tray.handle());
                    // 同上：值没变不必重连（音质要走重采样重建）。
                    if (q >= 0 && q != cfg.qualityLevel) {
                        cfg.qualityLevel = q;
                        saveConfig(cfgPath, cfg);
                        logLine("音质档位改为 " + std::to_string(q) + "，重连生效");
                        tray.notify(kAppDisplayName, i18n::tr("音质已调整，正在重连…"));
                        if (sess.running.load()) {
                            sess.teardown();
                            tryConnect();
                        }
                    }
                    return;
                }

                // 静音待机固定档位
                if (id >= kStandbyMenuBase && id < kStandbyMenuBase + kStandbyLevelCount) {
                    cfg.standbyEnabled = true;
                    cfg.standbyTenths = kStandbyLevels[id - kStandbyMenuBase].tenths;
                    saveConfig(cfgPath, cfg);
                    logLine("静音待机改为 " + tenthsToSecsText(cfg.standbyTenths));
                    // 阈值是主循环每次检查现读的，改了立刻生效，不用重连
                    return;
                }
                if (id == MENU_STANDBY_CUSTOM) {   // "自定义（滑块）…"
                    const int picked = showStandbyDialog(cfg.standbyTenths, tray.handle());
                    // 注意是 >= 0 —— 拉到 0 表示关闭，也要存下来。
                    // 只处理 > 0 的话，用户往左拖到底会没反应。
                    // 值没变则不写盘、不改状态（点「应用」但没动滑块是常事）。
                    if (picked >= 0 && (picked != cfg.standbyTenths ||
                                        !standbyActiveConfig(cfg))) {
                        cfg.standbyTenths = picked;
                        cfg.standbyEnabled = true;
                        saveConfig(cfgPath, cfg);
                        logLine(picked > 0
                                    ? ("静音待机改为 " + tenthsToSecsText(picked))
                                    : std::string("静音待机已关闭（滑块拉到 0）"));
                    }
                    return;
                }
                if (id == MENU_STANDBY + 1000) {   // "关闭（不自动待机）"
                    cfg.standbyEnabled = false;
                    saveConfig(cfgPath, cfg);
                    logLine("静音待机已关闭");
                    // 关掉时如果正处在待机，要立刻醒回来 ——
                    // 否则会卡在"用户以为没开待机，实际连接是断的"。
                    if (sess.standbyActive.load()) {
                        sess.leaveStandby();
                        tryConnect(true);
                    }
                    return;
                }
                if (id == MENU_STANDBY) return;   // 父项，展开用，点它本身不做事

                if (id == MENU_LANGUAGE_EN || id == MENU_LANGUAGE_ZH) {
                    cfg.language = (id == MENU_LANGUAGE_ZH) ? "zh" : "en";
                    i18n::setLang(i18n::fromConfigValue(cfg.language));
                    saveConfig(cfgPath, cfg);
                    logLine("界面语言切换为 " + cfg.language);
                    // 菜单是每次弹出时重建的，下次打开就是新语言 —— 不用重连。
                    //
                    // ★ 但 tooltip 和常驻提示都是**已经翻译好的成品文本**，
                    //   不重算就会一直留着旧语言（用户切到英文后悬停托盘仍是中文）。
                    //   tooltip 用当前连接状态重设一次；常驻提示存的是成品字符串、
                    //   没有"原文 → 译文"的映射，无法逐条重译，直接清掉 ——
                    //   下次状态变化会按新语言重新设置。
                    tray.setTooltip(sess.connected.load()
                                        ? i18n::tr("AirPlay Bridge - 已连接")
                                        : i18n::tr("AirPlay Bridge - 未连接"));
                    for (const char* key : {"no-device", "mute-healed", "virtual-cable",
                                            "mute-nosignal", "config-recovered"}) {
                        tray.clearAdvice(key);
                    }
                    return;
                }

                if (id == MENU_MUTE_LOCAL) {
                    cfg.muteLocalOnConnect = !cfg.muteLocalOnConnect;
                    saveConfig(cfgPath, cfg);
                    // 关掉开关时如果端点还静着，立刻还回去 ——
                    // 不能等下一次断开，那时用户已经在困惑电脑为什么没声音了。
                        // ★ 先尝试恢复，**成功才清标记**。
                        //   原来是先 exchange(false) 再恢复 —— 失败时标记已经没了，
                        //   本次会话不会再试，只能等下个进程启动（落盘标记还在）。
                        //   （2026-10-19 第五轮复核 P3-B）
                        if (!cfg.muteLocalOnConnect && g_mutedByUs.load()) {
                            // 恢复按静音时记下的端点 id 找回（N3）。
                            if (setSystemMutedOn(false, cfg.localMutedEndpointId)) {
                                g_mutedByUs.store(false);
                                cfg.localMutedEndpointId.clear();
                                // ★ 落盘标记也要清 —— 只清内存的话，配置里还留着
                                //   localMutedByUs=true，下次启动会再取消一次静音，
                                //   覆盖用户退出后手动设置的静音。
                                //   （2026-10-19 第六轮复核 P3-B）
                                if (cfg.localMutedByUs) {
                                    cfg.localMutedByUs = false;
                                    saveConfig(cfgPath, cfg);
                                }
                                logLine("已恢复电脑扬声器的声音（开关关闭）");
                            } else {
                                logLine("开关关闭后恢复电脑扬声器失败，保留标记稍后重试");
                                tray.setAdvice("mute-restore-failed", i18n::tr(
                                    "电脑扬声器仍是静音（自动恢复失败）：请在系统里手动打开"));
                            }
                        }
                    // ★ 用户重新打开开关 = 明确的"我要这个功能"，清掉放弃标记。
                    //
                    //   没有这一句的话，muteGaveUp 一旦置位就再没有复位路径
                    //   （本进程内），用户把开关关掉再打开也不生效，
                    //   只能重启程序 —— 而撤销可能本来就源自误诊
                    //   （待机关闭 + 暂停 ≥30 秒那条判据）。
                    //   承诺了"手动开关仍然生效"，就得让"开"这个方向真的生效。
                    //   （2026-10-24 第三次复查指出：只兑现了一半。）
                    if (cfg.muteLocalOnConnect) muteGaveUp = false;
                    return;
                }

                switch (id) {
                    case MENU_TOGGLE:
                        if (sess.running.load()) {
                            // 用户主动断开：标记一下，别再自动连回来
                            userDisconnected = true;
                            sess.teardown("用户手动断开");
                            tray.setConnected(false);
                            tray.setTooltip(i18n::tr("AirPlay Bridge - 已断开（手动）"));
                            // 「被反复踢」的提示是给连接中的场景的：用户自己
                            // 断开后它就没有意义了，必须跟着状态撤掉。
                            tray.clearAdvice("kicked");
                            logLine("用户手动断开，暂停自动重连");
                        } else {
                            // 用户手动连接：清掉标记，恢复正常
                            userDisconnected = false;
                            tryConnect();
                        }
                        break;
                    case MENU_RESCAN_SUB:   // 子菜单里的"重新扫描"走同一条路
                    case MENU_RESCAN: {
                        sess.teardown();
                        cfg.lastDeviceId.clear();   // 强制重新选择
                        tray.setConnected(false);
                        tray.setTooltip(i18n::tr("AirPlay Bridge - 扫描中"));

                        // 先给个反馈再扫。扫描要一两秒，期间主循环是卡住的，
                        // 没有这句话用户会以为点击没生效。
                        tray.notify(kAppDisplayName, i18n::tr("正在扫描局域网设备…"));
                        // 用户点重新扫描就是要刷新 —— 必须真扫，不能被缓存挡住。
                        setPhase(PHASE_SCAN);
                        {
                            // ★ 必须留一份**未过滤**的结果给「隐藏设备」子菜单。
                            //
                            //   原来只更新了 discovered（已按 ignoredDeviceIds 过滤），
                            //   而隐藏子菜单读的是 g_lastScanAll —— 那份还是
                            //   resolveDevice 上次扫的。后果：
                            //     · 手动重扫扫到的新设备，在隐藏菜单里看不到，藏不了
                            //     · 已经消失的设备还挂在隐藏菜单里，点了没意义
                            //   两条都和「刷新」的预期相反。
                            //   （2026-10-23 外部审查 P3，2026-10-24 修）
                            std::vector<AirPlayDevice> all =
                                discoverAirPlayDevices(2000);
                            {
                                std::lock_guard<std::mutex> lk(g_lastScanAllMutex);
                                g_lastScanAll = all;
                            }
                            discovered = filterDevices(all, cfg);
                        }
                        // 刷新缓存年龄：这是最新的一份设备列表
                        lastScanMs = steadyNowMs();
                        {
                            // 型号、协议版本这类诊断信息写日志，不进菜单
                            std::string detail;
                            for (auto& d : discovered) {
                                if (!detail.empty()) detail += "; ";
                                detail += d.name + " / " + d.model;
                                if (d.isAirPlay2) detail += " / AP2";
                            }
                            logLine("扫描完成，找到 " +
                                    std::to_string(discovered.size()) + " 台设备" +
                                    (detail.empty() ? std::string() : (": " + detail)));
                        }

                        // 不论扫到几台，都弹设备列表。
                        // 原来只有 2 台以上才弹：1 台直接连、0 台毫无动静，
                        // 用户点完菜单就消失，完全不知道发生了什么。
                        std::vector<TrayMenuItem> sub;

                        if (discovered.empty()) {
                            // 扫不到也给个明确交代，并提示该查什么。
                            // ★ 三条都要过 tr() —— 原来直接写中文，
                            //   英文界面的重新扫描结果里会冒出中文（2026-10-24 复查）。
                            sub.push_back({i18n::tr("未找到设备"), 0, false, false, false});
                            sub.push_back({"", 0, true, true, false});
                            sub.push_back({i18n::tr("请确认 HomePod 已通电"), 0, false, false, false});
                            sub.push_back({i18n::tr("且与电脑在同一 WiFi"), 0, false, false, false});
                            tray.setTooltip(i18n::tr("AirPlay Bridge - 未找到设备"));
                        } else {
                            for (size_t i = 0; i < discovered.size(); ++i) {
                                sub.push_back({deviceMenuLabel(discovered[i]),
                                               static_cast<int>(1000 + i),
                                               true, false, false});
                            }
                            tray.setTooltip(
                                std::string(i18n::tr("AirPlay Bridge - 找到 ")) +
                                std::to_string(discovered.size()) + i18n::tr(" 台设备"));
                        }

                        tray.showMenu(sub, [&](int sid) {
                            const size_t idx = static_cast<size_t>(sid - 1000);
                            if (idx >= discovered.size()) return;   // 包括"未找到设备"

                            // 只有有效设备选择才恢复自动重连；取消/无设备保持原状态。
                            userDisconnected = false;
                            sess.host = discovered[idx].host;
                            sess.deviceId = discovered[idx].deviceId;
                            sess.deviceName = discovered[idx].name;
                            sess.deviceFirmware = deviceFirmwareLabel(discovered[idx]);
                            sess.usingRememberedHost.store(false);
                            std::string err;
                            if (!sess.start(err)) {
                                logLine("启动失败: " + err);
                                tray.setTooltip(i18n::tr("AirPlay Bridge - 启动失败"));
                                tray.notify(kAppDisplayName,
                                std::string(i18n::tr("启动失败: ")) + err);
                            } else {
                                cfg.lastHost = sess.host;
                                if (!sess.deviceId.empty()) cfg.lastDeviceId = sess.deviceId;
                                if (!sess.deviceName.empty()) cfg.lastDeviceName = sess.deviceName;
                                saveConfig(cfgPath, cfg);
                                sess.directHostInvalidated.store(false);
                            }
                        });
                        break;
                    }

                    case MENU_FIX_FIREWALL:
                        // 一键加防火墙入站规则：提权拉起自己去跑
                        // --fix-firewall（用户会看到一次 UAC）。那一份加完
                        // 规则会弹 MessageBox 告知结果并退出 —— 这里不等它。
                        //
                        // 规则加好后不需要在这里做特殊处理：连接是断的，
                        // 下一轮重连本来就会再试一次，那时规则已经生效。
                        // 用户点了菜单后能看到的反馈来自：
                        //   1) 立即弹出的 UAC 窗口；
                        //   2) 那一份跑完后弹的结果提示框。
                        // 已经有规则就直接告知，不再走提权 —— 免得多弹一次 UAC。
                        if (firewallRuleExists()) {
                            logLine("「连接诊断」：本机已有放行规则，无需重复添加");
                            // 用 (wchar_t)10 拼换行，避免在源码里写转义字符。
                            const wchar_t kNLw = static_cast<wchar_t>(10);
                            std::wstring tip;
                            tip += i18n::trw("本机已有本程序的放行规则，无需重复添加。");
                            tip += kNLw; tip += kNLw;
                            tip += i18n::trw("若仍连不上，请确认接收端与本程序在同一网络下。");
                            promptUser(tip.c_str(),
                                        kAppDisplayNameW, MB_OK);
                            break;
                        }
                        logLine("用户点击「连接诊断」，请求提权添加防火墙入站规则");
                        {
                        const FirewallFixOutcome ow = elevateAndRunFixFirewall();
                        if (ow == FirewallFixOutcome::NotStarted) {
                            // UAC 被拒绝或进程拉不起来：规则一个字都没改。
                            // 原来这里什么都不说 —— 用户点了菜单、又点了「否」，
                            // 界面上毫无反应，分不清是取消了还是没生效。
                            tray.notify(kAppDisplayName, i18n::tr(
                                "连接诊断已取消：防火墙规则未改动"));
                        } else if (ow == FirewallFixOutcome::StartedOk && sess.running.load()) {
                            // 规则刚加上，但已建立的会话不会自己重连 ——
                            // runFixFirewall 的提示写着「程序正在重连」，
                            // 不主动连一次就是文案骗人。
                            logLine("放行规则已更新，主动重连一次使其生效");
                            sess.teardown("连接诊断后重连");
                            tryConnect();
                        }
                        }
                        break;
                    case MENU_AUTOSTART: {
                        // 写注册表可能失败（策略限制、权限、注册表损坏）。
                        // 原来完全不看返回值：菜单勾选状态下次打开没变，用户
                        // 只会以为「点了没用」，也不知道为什么。
                        const bool want = !isAutoStartEnabled();
                        if (setAutoStart(want)) {
                            logLine(want ? "开机自启已开启" : "开机自启已关闭");
                        } else {
                            logLine("开机自启设置失败（注册表 Run 项不可写）");
                            tray.notify(kAppDisplayName, i18n::tr(
                                "无法修改开机自启：注册表不允许写入，请检查系统策略"));
                        }
                        break;
                    }
                    case MENU_OPEN_LOG:
                        // 用资源管理器打开数据目录。
                        // 出错时用户要去看日志，那个路径带空格又是隐藏的，
                        // 手打太痛苦 —— 给个入口。
                        // 失败要留痕：ShellExecute 返回值 <= 32 即出错，
                        // 否则用户点了没反应、日志里也没有任何记录。
                        if (reinterpret_cast<INT_PTR>(ShellExecuteA(
                                nullptr, "open", appDataDir().c_str(),
                                nullptr, nullptr, SW_SHOWNORMAL)) <= 32) {
                            logLine("打开数据目录失败：ShellExecute 出错");
                        }
                        break;
                    case MENU_ABOUT: {
                        // 「关于」：**立刻弹窗，不等网络** —— 点下去就有反应。
                        //
                        // 检查更新并进来了：弹完窗**有意不 break**，让控制流落到
                        // 下面 MENU_CHECK_UPDATE 那段去做一次后台检查。
                        // 有新版本时它会再弹一个窗；已是最新则完全静默。
                        std::string about = "AirPlay Bridge";
                        about += char(10); about += char(10);
                        about += std::string(i18n::tr("版本")) + " v" + kAppVersion;
                        // 运行模式：用户报「电脑和音箱同时响」时，这一行直接给出
                        // 是「接管」还是「监听复制」—— 前者电脑不出声，后者会。
                        // 原来只能靠"没装虚拟声卡"去推，还要翻日志。
                        about += char(10);
                        about += std::string(i18n::tr("运行模式")) + ": " +
                                 (g_takeoverActive.load()
                                      ? i18n::tr("接管（电脑不出声）")
                                      : i18n::tr("监听复制（电脑同时出声）"));
                        // 已连接时补一行对端固件。
                        // 排查「连上了没声音」时，用户截这张图就够 ——
                        // 不用先教他去翻日志找 osvers。
                        if (sess.connected.load() && !sess.deviceFirmware.empty()) {
                            about += char(10);
                            about += std::string(i18n::tr("对端设备")) + ": " +
                                     (sess.deviceName.empty() ? sess.host : sess.deviceName) +
                                     "  ·  " + sess.deviceFirmware;
                        }
                        about += char(10); about += char(10);
                        // 日志路径也放进来：用户要贴日志/找日志时，
                        // 这张截图里就有位置，不必再教他点菜单。
                        about += std::string(i18n::tr("日志")) + ": " +
                                 appDataDir() + "bridge.log";
                        about += char(10); about += char(10);
                        about += kProjectUrl;
                        {
                            const int need = MultiByteToWideChar(
                                CP_UTF8, 0, about.c_str(), -1, nullptr, 0);
                            std::wstring w(need > 1 ? static_cast<size_t>(need) : 0, 0);
                            if (need > 1)
                                MultiByteToWideChar(CP_UTF8, 0, about.c_str(), -1,
                                                    w.data(), need);
                            const std::wstring aboutTitle = i18n::trw("关于");
                            promptUser(w.c_str(), aboutTitle.c_str(),
                                       MB_OK | MB_SETFOREGROUND);
                        }
                        // 落下去执行检查更新（见上方注释）。
                    }
                    // ★ 属性必须在**真正的穿越点**上，也就是本条 case 结束、
                    //   紧接着下一个 case 标签之前。放在块首是无效的
                    //   （标准要求它是该 switch section 的最后一条语句）——
                    //   2026-10-18 外部审查指出位置放错了。
                    [[fallthrough]];
                    case MENU_CHECK_UPDATE: {
                        // 网络请求放独立线程 —— 托盘程序卡一下就会被当成死掉。
                        // 结果通过 UpdateChannel 交给主循环去弹窗（见下面轮询）。
                        const auto channel = g_update;
                        if (channel->running.load()) break;   // 防连点
                        channel->running.store(true);
                        channel->ready.store(false);
                        logLine("开始检查更新，当前版本 " + std::string(kAppVersion));
                        // 必须按值捕获 channel：线程是 detach 的，用户点「退出」后
                        // 它可能还在跑。共享状态活到线程结束，避免访问已析构的全局量。
                        std::thread([channel]() {
                            std::string tag, url, why;
                            unsigned long httpStatus = 0;
                            const bool ok = fetchLatestRelease(tag, url, &why, &httpStatus);
                            UpdateResult r;
                            r.state = ok ? (isNewerVersion(tag, kAppVersion)
                                            ? UpdateState::HasNew : UpdateState::UpToDate)
                                         : UpdateState::Failed;
                            r.tag = tag; r.url = url; r.why = std::move(why);
                            r.httpStatus = httpStatus;
                            {
                                std::lock_guard<std::mutex> lk(channel->mutex);
                                channel->result = std::move(r);
                                channel->ready.store(true);
                            }
                            channel->running.store(false);
                        }).detach();
                        break;
                    }
                    case MENU_QUIT:
                        g_stop.store(true);
                        break;
                    default:
                        break;
                }
            });
        });

        // 检查更新的结果回来了就弹窗。
        // 不在网络线程里弹 —— MessageBox 是模态的，在非 UI 线程上弹
        // 没有正确的父窗口和消息泵，容易出怪问题。
        //
        // ★ 弹窗期间主循环停摆，必须接上和菜单同一条心跳定时器，否则
        //   RTP 无人推、用户还没点确认声音就已经断了。
        //   （2026-11-28 外部审查 P1-1）
        UpdateResult updateResult;
        bool haveUpdate = false;
        {
            std::lock_guard<std::mutex> lk(g_update->mutex);
            haveUpdate = g_update->ready.exchange(false);
            if (haveUpdate) updateResult = g_update->result;
        }
        if (haveUpdate) {
            fxchain::ModalPumpGuard updatePump(tray);
            UpdateResult& r = updateResult;
            const wchar_t kNLw = static_cast<wchar_t>(10);
            std::wstring tip;
            const std::wstring cur(kAppVersion, kAppVersion + std::strlen(kAppVersion));
            if (r.state == UpdateState::Failed) {
                // 「失败」必须能回答用户的下一个问题：是我的网，还是它限流？
                // 原来只有一句「请稍后重试」，用户只能反复点。
                tip += i18n::trw("检查更新失败：");
                if (r.httpStatus == 0) {
                    tip += i18n::trw("网络不可达或请求被拦截。请检查网络或代理后重试。");
                } else if (r.httpStatus == 403 || r.httpStatus == 429) {
                    tip += i18n::trw("GitHub 接口暂时限流。请稍后重试，或直接打开发布页。");
                } else if (r.httpStatus == 200) {
                    tip += i18n::trw("GitHub 接口返回的内容无法解析。请稍后重试。");
                } else {
                    tip += i18n::trw("GitHub 接口返回 HTTP ");
                    tip += std::to_wstring(r.httpStatus);
                    tip += i18n::trw("。请稍后重试。");
                }
            } else if (r.state == UpdateState::UpToDate) {
                // 已是最新：**什么都不弹** ——
                // 用户点「关于」只是想看版本，没更新就不该多一个窗打扰。
                logLine("检查更新：已是最新版本 v" + std::string(kAppVersion));
                tip.clear();
            } else {
                tip += i18n::trw("发现新版本 ");
                tip += std::wstring(r.tag.begin(), r.tag.end());
                tip += i18n::trw("（当前 v"); tip += cur; tip += L"）。";
                tip += kNLw; tip += kNLw; tip += i18n::trw("是否前往下载？");
                logLine("发现新版本 " + r.tag + "（当前 " + std::string(kAppVersion) + "）");
                const int r2 = promptUser(tip.c_str(), kAppDisplayNameW,
                                           MB_YESNO | MB_SETFOREGROUND);
                if (r2 == IDYES && !r.url.empty()) {
                    // ★ r.url 来自 GitHub API 返回的 JSON。
                    //   虽然那是我们自己请求的接口，但「把远端返回的字符串
                    //   直接交给 ShellExecute」是典型的注入面 —— API 被劫持或
                    //   中间人改包，就能让用户点一下「检查更新」打开任意东西。
                    //   只放行 https://github.com/ 开头的地址（纵深防御）。
                    if (r.url.rfind("https://github.com/", 0) != 0) {
                        logLine("更新检查: 返回的链接不是 github.com，已忽略");
                    } else if (reinterpret_cast<INT_PTR>(ShellExecuteA(
                                   nullptr, "open", r.url.c_str(),
                                   nullptr, nullptr, SW_SHOWNORMAL)) <= 32) {
                        // 拉不起浏览器时不能什么都不发生：用户刚点了「是」，
                        // 界面毫无反应只会让他再点一次。把地址直接给他。
                        logLine("打开下载页失败：ShellExecute 出错");
                        std::wstring msg = i18n::trw("无法自动打开浏览器，请手动访问：");
                        msg += kNLw;
                        msg += std::wstring(r.url.begin(), r.url.end());
                        promptUser(msg.c_str(), kAppDisplayNameW,
                                   MB_OK | MB_ICONINFORMATION);
                    }
                }
                tip.clear();
            }
            if (!tip.empty()) {
                promptUser(tip.c_str(), kAppDisplayNameW,
                            MB_OK | MB_SETFOREGROUND);
                logLine(r.state == UpdateState::Failed
                            ? ("检查更新失败：" +
                               (r.why.empty() ? std::string("未知原因") : r.why))
                            : ("检查更新：已是最新版本 " + std::string(kAppVersion)));
            }
        }

        // ---- 音频链路健康度汇总 ----
        // 每 5 秒看一次两个计数器，**只在有变化时**记一条 ——
        // 正常播放时一条都不写，出问题时能直接指出是「丢帧」还是「削波」。
        {
            static uint64_t lastDropped = 0;
            static uint64_t lastClipped = 0;
            static long long lastHealthCheck = 0;
            // 「缓冲见底」的状态与上次记录时间（详见下面的块）。
            static bool      ringLowLogged  = false;
            static long long lastRingLowLog = 0;
            const long long nowH = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count();
            if (nowH - lastHealthCheck >= 5000) {
                lastHealthCheck = nowH;
                const uint64_t dNow = g_ringDroppedFrames.load();
                const uint64_t cNow = g_clippedSamples.load();
                if (dNow != lastDropped) {
                    // 带「本轮增量」：累计值只说明历史总量，而看日志的人
                    // 想知道的是「这一段又丢了多少」——原来得自己做减法，
                    // 而且跨轮次还会把中间没记录的部分算错。
                    logLine("音频丢帧：本轮 +" + std::to_string(dNow - lastDropped) +
                            " 帧（累计 " + std::to_string(dNow) +
                            " 帧推不进缓冲环，音频不连续会造成爆音）");
                    lastDropped = dNow;
                }

                // 本地缓冲环见底 —— 与上面「丢帧」是同一个病的两端。
                //
                // 见底 = 引擎这一包拿不到足够样本、只能补零，听感同样是爆音。
                // 严重性不在「偶发」：环一旦被抽干就不会自己回到「刚好够」，
                // 它会一直贴着 0 走 —— 之后每一次发送停顿都变成一次补零。
                // 所以这条一旦出现，用户听到的爆音就可以归属到本地缓冲，
                // 与网络丢包无关；两者的修法完全不同（加水位 vs 调重传）。
                //
                // 只在「开始见底」时记一条，持续见底则每分钟补一条 ——
                // 长期偏紧的机器每 5 秒都会见底，不节流会自己把日志刷掉
                // （512KB 轮转，见 RULES C6b）。
                {
                    const long long lowF = g_ringLowFrames.exchange(-1);
                    const uint64_t  emptyTicks = g_ringEmptyTicks.exchange(0);
                    if (emptyTicks > 0) {
                        // 环里恒定是 44100（采集侧已经转好，见 RULES C7），
                        // 所以帧 -> 毫秒直接除。
                        const long long lowMs = lowF < 0 ? 0 : lowF * 1000 / 44100;
                        if (!ringLowLogged || nowH - lastRingLowLog >= 60000) {
                            ringLowLogged  = true;
                            lastRingLowLog = nowH;
                            logLine("本地缓冲见底：" + std::to_string(emptyTicks) +
                                    " 轮抽完（窗口内最低水位 " + std::to_string(lowMs) +
                                    " ms）—— 引擎会给这几包补零，音频短促断续");
                        }
                    } else {
                        ringLowLogged = false;
                    }
                }
                // 采集电平：只在「有声/无声」状态翻转时记一条。
                // 以前每 5 秒无条件一条 —— 注释承诺「正常播放时一条都不写」，
                // 实际挂机 10 小时就把 512KB 日志轮转掉，排查昨天的断连时
                // 日志只剩半天。（2026-10-31 外部审查 P2-3。）
                {
                    int pk = 0;
                    if (sess.capture)
                        sess.capture->advancePeakEpoch([&] { pk = g_peakWindow.exchange(); });
                    else
                        pk = g_peakWindow.exchange();
                    const bool loudNow = pk >= kSilencePeak;
                    if (loudNow != lastLevelLoud) {
                        logLine(std::string(loudNow ? "采集到声音（" : "采集转入静音（") +
                                "峰值 " + std::to_string(pk) +
                                "，阈值 " + std::to_string(kSilencePeak) + "）");
                        lastLevelLoud = loudNow;
                    }

                    // ★ 采集端点在静音后还采不采得到东西，**是驱动相关的**：
                    //   WASAPI loopback 一般在端点静音之前抽信号（我们实测过，
                    //   静音后峰值 11226/11629/11653 基本不变），但 TuneBlade 的
                    //   FAQ 与部分声卡驱动里，静音会让环回停止供数或输出全零。
                    //   一旦如此，后果是自我维持的循环：
                    //     静音 → peak 恒 0 → 静音待机计时到期 → 拆会话
                    //     → 断开时撤销静音 → 本机发声 → 唤醒重连 → 又静音
                    //   每「待机秒数 + 重连时间」循环一次，接收端周期性无声。
                    //
                    // ★★ 第一版这段是错的，别再犯（2026-10-24 复查指出）：
                    //   当时只写了「连续 6 个 5 秒窗口无电平」一条判据，还加了
                    //   !standbyActiveConfig(cfg) 做防误伤。可这个循环**恰恰只在
                    //   待机开启时存在**（拆会话那一步就是待机），而待机默认
                    //   开着（standbyEnabled=true、5 秒）——
                    //     ① 默认配置下 !standbyActiveConfig 恒假，一次都不执行
                    //     ② 就算去掉它，5 秒待机就把 running 打成 false，
                    //        计数器每轮清零，30 秒永远攒不齐
                    //   防误伤的判据（待机开着）与检查生效的条件（待机关着）
                    //   恰好互斥 —— 等于没修。
                    //
                    //   现在的判据分两种场景，覆盖真正的循环：
                    //
                    //   【甲】待机**开着**（默认）：只看「刚从待机唤醒」的会话。
                    //     能唤醒说明 standbyEar 刚听到声音 —— 用户此刻**正在播放**，
                    //     不是暂停。这种情况下静音后第一个 5 秒窗口就没电平，
                    //     唯一的解释是驱动把环回一起静掉了。默认 5 秒待机意味着
                    //     必须在**第一个窗口**就动手，等 30 秒循环早发生了。
                    //     暂停时不产生唤醒，所以天然不会误伤。
                    //
                    //   【乙】待机**关着**：没有待机路径可走，回到连续窗口判据。
                    //     这种配置下「暂停 ≥30 秒」确实会被误撤销 —— 接受它：
                    //     静音本来就是为了不打扰，而这里根本没在播放，撤销的
                    //     代价只是扬声器出声，比整机周期断连轻得多。
                    if (cfg.muteLocalOnConnect && g_mutedByUs.load() &&
                        sess.running.load() && sess.connected.load()) {
                        const bool fromWake = muteFromWake;
                        const int  need = fromWake ? 1 : kMuteNoSignalPasses;
                        if (pk < kSilencePeak) {
                            ++muteNoSignalPasses;
                        } else {
                            // 窗口里有电平 → 说明静音**没有**掐断采集
                            // （要么驱动不受影响，要么判据被静音前的音频污染）。
                            // 留一条日志是为了现场取证：用户报"还是在断连"时，
                            // 日志里能看到峰值，一眼分辨是哪种情况 ——
                            // 这两种的修法完全不同。
                            //
                            // ★ 每次静音只记一次。
                            //
                            //   第一版这里写着「正常播放不会走这里（外层要求
                            //   g_mutedByUs）」—— **那句注释是错的**：
                            //   g_mutedByUs 恰恰在这个功能**正常工作**期间恒为真，
                            //   而"撤销永不发生"是健康机器的常态。
                            //   于是健康驱动 + 默认配置的用户，每次暂停后唤醒，
                            //   之后每个有声音的 5 秒窗口都会命中外层条件，
                            //   一小时能刷 ~720 条同样的日志。
                            //   （2026-10-24 第三次复查指出 —— 与上一轮
                            //     muteGaveUp 文档承诺是同一个错：把"需要静音相关"
                            //     当成了"正常状态不会发生"。发生在同一份提交里。）
                            //
                            // ★ 用独立的 once 标志，**不能清 muteFromWake**。
                            //   muteFromWake 还决定着 need（1 窗口还是 6 窗口）：
                            //   清掉它等于把本次静音的判据从 1 降级到 6，
                            //   下次真出问题时反而要多等 30 秒。
                            //   两个语义分开：一个管"判据多严"，一个管"日志说过没有"。
                            if (fromWake && pk >= kSilencePeak && !muteNoSignalLogged) {
                                logLine("静音后窗口仍有电平（峰值 " +
                                        std::to_string(pk) +
                                        "）—— 这台机器的采集不受静音影响，"
                                        "无需撤销静音");
                                muteNoSignalLogged = true;   // 只记一次
                            }
                            muteNoSignalPasses = 0;
                        }
                        if (muteNoSignalPasses >= need) {
                            muteNoSignalPasses = 0;
                            // 撤销按静音时记下的端点 id 找回（N3）。
                            if (setSystemMutedOn(false, cfg.localMutedEndpointId)) {
                                g_mutedByUs.store(false);
                                cfg.localMutedEndpointId.clear();
                                // ★ latch：本次进程内不再自动静音。
                                //   不加这个的话，会话一重建（被踢、重连）就
                                //   又静上，再等一个窗口再撤销，来回抖。
                                muteGaveUp = true;
                                if (cfg.localMutedByUs) {
                                    cfg.localMutedByUs = false;
                                    saveConfig(cfgPath, cfg);
                                }
                                logLine(fromWake
                                    ? "待机唤醒后静音状态下采不到任何电平 —— "
                                      "这台机器的驱动会把环回一起静掉。"
                                      "已撤销静音，本次运行不再自动静音。"
                                    : "采集端点在静音后收不到电平 —— "
                                      "这台机器的驱动会把环回一起静掉。"
                                      "已撤销静音，本次运行不再自动静音。");
                                // 只写日志等于没说：用户看到的是「连上了没声音」，
                                // 不会去翻日志。这里进 tooltip 常驻提示，
                                // 一次就够（本次运行只加一次），不弹气泡。
                                if (!muteAdviceShown) {
                                    muteAdviceShown = true;
                                    tray.setAdvice("mute-nosignal", i18n::tr(
                                        "驱动会随静音掐掉环回：已停止本机静音（可装 VB-Cable）"));
                                }
                            }
                        }
                    } else {
                        muteNoSignalPasses = 0;
                    }
                }

                if (cNow != lastClipped) {
                    logLine("音频削波：本轮 +" + std::to_string(cNow - lastClipped) +
                            " 次（累计 " + std::to_string(cNow) +
                            " 次峰值触顶，系统混音可能过载会产生失真）");
                    lastClipped = cNow;
                }
            }
        }

        if (sess.running.load()) sess.pump();
        // 失败回调可能来自本次 pump，也可能来自菜单模态期间的心跳。
        // 在进入重连退避前立刻收尾，避免默认设备长时间停在虚拟声卡。
        if (sess.consumeCleanup()) {
            // 从失败时刻重新计退避，本机音频先完整恢复一个退避周期。
            lastCheck = std::chrono::steady_clock::now();
        }

        auto now = std::chrono::steady_clock::now();
        // 模态心跳可能已经消费过 cleanup；主循环看到时间戳后同样重置退避。
        static long long seenFailureMs = 0;
        const long long failureMs = sess.lastFailureMs.load();
        if (failureMs != seenFailureMs) {
            seenFailureMs = failureMs;
            lastCheck = now;
        }

        // 连上了就把退避复位回最短档。
        //
        // 判据必须是 connected，不能是 running —— start() 一返回
        // running 就是 true，哪怕握手随后立刻失败。用 running 的话退避
        // 永远长不起来，变成一直敲接收端；而它在连续被失败配对骚扰后会
        // 进入拒绝状态，于是它一直拒绝、我们一直敲，永远连不上。
        //
        // 之前这段被绑在「后台扫描是否回来」上，是错的：直连成功那条路
        // 根本不启动扫描，退避就永远不会复位。
        //
        // ★ 但「连上」这个判据太弱：HomePod 只允许一个活动会话，被踢之后
        //   如果我们 5 秒就重连，它往往还没释放上一个会话，于是又被踢。
        //   而每次被踢前都短暂 connected 过 —— 退避在那一瞬间被复位成 5，
        //   于是永远是「5 秒一次、连上、被踢」的死循环，直到设备自己冷却
        //   （实测要 90 秒），期间用户完全连不上。
        //   因此改成：连接持续存活满 kBackoffResetSec 秒才算「真的连上了」。
        static std::chrono::steady_clock::time_point connSince{};
        static bool wasConnected = false;
        // 本进程里是否**曾经建立过会话**（短暂连上也算）。
        //
        // 判据故意用「连上过」而不是「撑满 kBackoffResetSec」：被踢恰恰发生在
        // 撑不满 10 秒的时候，用撑满做判据永远置不上位，加速就永远不生效 ——
        // 那正是这个 bug 本身。这里要回答的是「用户是不是已经在用了、
        // 现在被反复踢」，不是「这条链路健不健康」。
        static bool everConnected = false;
        // 连续被踢计数：握手成功后又被断开算一次，连上即清零。
        // 只在「被踢」那一支自增（见下面的重连逻辑）。
        static int kickedStreak = 0;
        if (sess.connected.load()) {
            everConnected = true;
            if (kickedStreak != 0) {
                kickedStreak = 0;   // 连上了就重新计数
                // 连上之后「可能被别的设备抢连」的提示就过期了。
                tray.clearAdvice("kicked");
            }
            if (!wasConnected) { connSince = now; wasConnected = true; }
            if (std::chrono::duration_cast<std::chrono::seconds>(now - connSince).count()
                    >= kBackoffResetSec)
                retryBackoffSec = 5;
        } else {
            wasConnected = false;
        }

        // ---- 无声音时待机 ----
        // 必须在下面的重连逻辑之前处理：
        // 待机是主动断开，不是掉线，不能被重连退避循环接管。
        {
            const long long nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                        now.time_since_epoch()).count();
            if (sess.standbyActive.load() && sess.standbyWake.load()) {
                // 听到声音了：立刻醒回来。此时 running 是 false，
                // 能过 tryConnect 的 guard。
                sess.leaveStandby();
                // 标记这条会话是「唤醒」来的 —— 用户正在播放。
                // 静音检测据此把阈值降到 1 个窗口（见上面健康检查那段）。
                // 必须在 tryConnect 之前置位：连接一旦建立，
                // 第一个 5 秒窗口就会开始计。
                sess.muteCheckFromWake.store(true);
                tryConnect(true);   // skipResolve：不等那 2.5 秒扫描
                lastCheck = now;
            } else {
                // 静音够久了就待机。lastLoudMs 是"最近一次听到声音"的时间戳，
                // 连接成功时会被重置成当前时间（见 ev.launched），
                // 所以刚连上不会秒待机。
                // 十分之一秒 -> 毫秒是 ×100。
                // 用 standbyActiveConfig：时长为 0 时它返回 false，
                // 不会掉进「静音超过 0 秒」这个恒成立的条件里
                // （那样会连上就断、然后反复振荡）。
                const bool wantStandby =
                    standbyActiveConfig(cfg) && sess.running.load() &&
                    sess.connected.load() &&
                    nowMs - sess.lastLoudMs.load() >=
                        static_cast<long long>(cfg.standbyTenths) * 100;
                if (wantStandby) sess.enterStandby();
            }
        }

        if (std::chrono::duration_cast<std::chrono::seconds>(now - lastCheck).count() >= retryBackoffSec) {
            lastCheck = now;
            // 两条重连路径（被踢 / 掉线）都要让退避增长 ——
            // 原来只写在下面 else-if 里，而「握手成功、3~8 秒后被踢」这条路
            // 全程 running == true，走的是上面这支，退避一次都不翻倍：
            // 表现就是每 5 秒连一次、被踢、再 5 秒，两台设备抢同一个接收端时
            // 永远停不下来。这与上面「连上」判据那段注释想解决的问题是同一个，
            // 只是补在了错的一支上。
            //
            // 判据要区分「还没连上过」和「连上过又断了」：
            //   - 从没连上过（开机时音箱还没通电）→ 保持 5 秒慢慢试，别加速，
            //     用户刚开机就等 60 秒是骚扰；
            //   - 连上过、又断了 → 说明在反复被踢或在反复掉线，这才该加速。
            //
            // ★ 两条路径都要算进去（2026-10-24 复查指出这里曾漏一支）：
            //   【被踢】running && wantReconnect —— 会话还活着但已被要求重连
            //   【掉线】!running && 未待机 && autoReconnect && !userDisconnected
            //   上一版只在【被踢】那支翻倍，还在【掉线】那支写了句
            //   「翻倍已提到上面统一处理、两支共用」—— 而条件里带着
            //   running.load()，掉线时恒假，等于把掉线那支原有的翻倍删掉了。
            //   后果：连上过之后设备断电，先翻倍到 10 秒，然后永远卡在 10 秒
            //   （修复前会涨到 60）。每轮还带 ~2.5 秒设备扫描 + 全网段端口扫描。
            //   注释说"两支共用"而代码只覆盖一支，比不写注释更坏。
            const bool kicked   = sess.running.load() && sess.wantReconnect.load();
            const bool dropped  = !sess.running.load() && !sess.standbyActive.load() &&
                                  cfg.autoReconnect && !userDisconnected;
            // ★ 上限用显式 clamp，不要写成 `if (x < 60) x *= 2`。
            //   那个写法在 40 时会翻到 **80**，实际上限是 80 而不是 60 ——
            //   注释一直写"上限 60 秒"，与代码不符（2026-10-24 复查指出）。
            //   这类"注释写 60、代码到 80"的小误差不致命，但它会让人
            //   按错误的前提去推时序，属于该掐掉的类型。
            if (everConnected && (kicked || dropped)) {
                const int prevBackoff = retryBackoffSec;
                retryBackoffSec = (retryBackoffSec < 60) ? retryBackoffSec * 2 : 60;
                if (retryBackoffSec > 60) retryBackoffSec = 60;
                // 退避变化时留一行痕迹。
                //
                // 用户报「断了以后很久才连回来」时，日志里只有一次次扫描和失败，
                // 看不出重连间隔已经从 5 秒退到 60 秒 —— 那条信息正是解释
                // 「为什么这么久」的关键。只在数值真变化时记，不会每轮刷。
                if (retryBackoffSec != prevBackoff) {
                    logLine(std::string(kicked ? "被接收端断开" : "连接中断") +
                            "：重连退避延长到 " + std::to_string(retryBackoffSec) + " 秒");
                }
            }
            if (sess.running.load() && sess.wantReconnect.load()) {
                sess.wantReconnect.store(false);
                sess.teardown("被接收端断开");
                // 连续被踢到第 3 次时给一条能对症的提示。
                //
                // 「握手成功、几秒后又被断开」反复出现，最常见的成因是**另一台
                // 设备也在连同一台接收端**（手机/平板/TV 抢 HomePod），其次是
                // 接收端把本机认成了重复会话。日志里只有一次次「被接收端断开」，
                // 用户很难自己想到是抢连。
                ++kickedStreak;
                if (kickedStreak == 3) {
                    logLine("连续 3 次被接收端断开：常见原因是另一台设备也在连同一台接收端");
                    // 日志只有翻文件的人看得到，而这件事用户能自己解决
                    // （把手机/平板从音箱上断开），必须说到界面上。
                    tray.setAdvice("kicked", i18n::tr(
                        "连续被断开：可能另一台设备也在连同一台音箱"));
                }
                // ★ 用户主动断开之后不该被任何路径连回来 —— 包括「被踢」这一支。
                //
                //   下面那支（掉线）一直带着 !userDisconnected，这一支原来没有。
                //   目前 teardown() 会顺手清 wantReconnect，所以实际触发不了；
                //   但这是**依赖别人的副作用**，不是这里的判据 —— 任何一处回调
                //   在断开后置回 true（比如延迟的 launched(false)），用户就会
                //   在自己断开之后被莫名其妙连回去。
                //   （2026-10-23 外部审查 P3，2026-10-24 修：补显式守卫，
                //    不再依赖 teardown 的副作用。）
                if (!userDisconnected) tryConnect();
                // 待机也要排除掉：待机是主动断开，running 会是 false，
                // 不排除的话 5 秒后的下一次重连检查会立刻把它连回来 ——
                // 表现就是「一待机就秒醒」，屏幕反复亮。
            } else if (!sess.running.load() && !sess.standbyActive.load() &&
                       cfg.autoReconnect && !userDisconnected) {
                // 启动时没连上（设备还没通电），或中途掉线。
                // userDisconnected 挡住的只是"用户自己点的断开" ——
                // 那种情况重连是骚扰，不是帮忙。
                // 这里原本还起了一个后台扫描（std::async 扫网段），
                // 但它的结果从来没被读过 —— 真正用的是下面 tryConnect()
                // -> resolveDevice() 内部那份 discovered。等于每轮重连都白扫
                // 一次网段（约 2.5 秒、一次网段广播）。删掉。
                //
                // 如果以后真需要预热扫描，应该让 resolveDevice 用这份结果，
                // 而不是各扫各的。
                // 上一轮失败时没人收尾（掉线那条路不经过 teardown），
                // 采集线程还挂着。先收尾再连 —— 顺带把音频路由也恢复回去。
                sess.teardown();
                tryConnect();
                // 退避翻倍在进入这个块之前统一处理（kicked / dropped 两支），
                // 这里不要再翻一次 —— 会变成每轮 ×4。
            }
        }

        // 主循环节拍：推流 8ms、空闲 20ms。
        //
        // 音频 pacer 的设计节拍是 8ms（kPacerMs），而 pacer 靠主循环里的
        // loop->pump() → sender.tick() 驱动。20ms 一轮时，发包就是「每 20ms
        // 一批 2~3 个包」，批与批之间有 20ms 的空窗 —— 接收端要靠自己的缓冲
        // 撑过那个空窗。
        //
        // 缓冲越浅，空窗占比越大：150ms 时 20/150 = 13%，125ms 时 16%。
        // 实测的爆音边界正好落在 100~150 之间，所以把节拍对齐到 pacer 的设计值。
        //
        // ★ 反过来，**没在推流时**没有任何 pacer 要喂：断开/待机/连不上
        //   这三种状态下 8ms 空转纯属浪费（125 次/秒）。这里按状态选节拍，
        //   空闲时降到 20ms —— 唤醒次数降到 40%，托盘交互依然跟手
        //   （菜单和模态窗走各自的模态消息循环，不依赖这个节拍）。
        //   v1.5.3 已经 timeBeginPeriod(1)，所以两种节拍都是真实值。
        std::this_thread::sleep_for(
            std::chrono::milliseconds(loopTickMs(sess.running.load())));
    }

    // 停看门狗：先置 g_stop（上面循环条件已置），再 join。
    // 看门狗内部每 500ms 检查一次 g_stop，最坏等 500ms 就退出来。
    if (watchdog.joinable()) watchdog.join();

    sess.teardown("退出程序");
    // 兜底：万一断开那条路没走到，退出前保证端点恢复原状，
    // 否则用户会以为电脑没声音了。
    // 退出前最后一次尝试；失败也没机会重试了，至少留一条日志。
    // ★ 失败时**不要清掉落盘标记** —— 进程马上就没了，内存标记无所谓，
    //   但落盘那份是下次启动重试的唯一依据。
    //   （2026-10-19 第五轮复核 P3-B）
    if (g_mutedByUs.load()) {
        // 恢复按静音时记下的端点 id 找回（N3）。
        if (setSystemMutedOn(false, cfg.localMutedEndpointId)) {
            g_mutedByUs.store(false);
            cfg.localMutedEndpointId.clear();
            // ★ 同样要清落盘标记（第六轮复核 P3-B）：不清的话下次启动会
            //   再取消一次静音 —— 那会覆盖用户退出后手动设的静音。
            if (cfg.localMutedByUs) {
                cfg.localMutedByUs = false;
                saveConfig(cfgPath, cfg);
            }
        } else {
            logLine("退出时恢复电脑扬声器失败，保留落盘标记供下次启动重试");
        }
    }
    tray.destroy();
    CoUninitialize();
    return 0;
}
