// SPDX-License-Identifier: Apache-2.0
//
// config_store.cpp -- 配置读写实现。

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include "config_store.h"

#include <windows.h>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace fxchain {
namespace {

// 找 JSON 里真正的 "key": 值起点。只接受 key token 后跳过空白紧邻冒号的
// 候选，避免设备名恰好等于 "volume" 等键时把值 token 当成键。
size_t findValue(const std::string& json, const std::string& key) {
    const std::string pat = "\"" + key + "\"";
    size_t search = 0;
    while ((search = json.find(pat, search)) != std::string::npos) {
        size_t i = search + pat.size();
        while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
        if (i < json.size() && json[i] == ':') {
            ++i;
            while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
            return i;
        }
        search += pat.size();
    }
    return std::string::npos;
}

std::string escapeJson(const std::string& s) {
    std::string o;
    for (char c : s) {
        switch (c) {
            case '"':  o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n";  break;
            case '\r': o += "\\r";  break;
            case '\t': o += "\\t";  break;
            default:   o += c;
        }
    }
    return o;
}

std::vector<std::string> parseStringArray(const std::string& json,
                                          const std::string& key) {
    std::vector<std::string> out;
    size_t i = findValue(json, key);
    if (i == std::string::npos || i >= json.size() || json[i] != '[') return out;
    ++i;
    while (i < json.size()) {
        while (i < json.size() &&
               (std::isspace(static_cast<unsigned char>(json[i])) || json[i] == ',')) ++i;
        if (i >= json.size() || json[i] == ']') break;
        if (json[i] != '"') { ++i; continue; }
        ++i;
        std::string value;
        bool closed = false;
        while (i < json.size()) {
            const char c = json[i++];
            if (c == '"') { closed = true; break; }
            if (c == '\\' && i < json.size()) {
                const char n = json[i++];
                if (n == 'n') value += '\n';
                else if (n == 'r') value += '\r';
                else if (n == 't') value += '\t';
                else value += n;
            } else {
                value += c;
            }
        }
        if (closed) out.push_back(value);
    }
    return out;
}

} // namespace

std::string jsonGetString(const std::string& json, const std::string& key) {
    size_t i = findValue(json, key);
    if (i == std::string::npos || i >= json.size() || json[i] != '"') return {};
    ++i;
    std::string out;
    while (i < json.size() && json[i] != '"') {
        if (json[i] == '\\' && i + 1 < json.size()) {
            char n = json[i + 1];
            if (n == 'n') out += '\n';
            else if (n == 'r') out += '\r';
            else if (n == 't') out += '\t';
            else out += n;
            i += 2;
        } else {
            out += json[i++];
        }
    }
    return out;
}

long long jsonGetInt(const std::string& json, const std::string& key, long long def) {
    size_t i = findValue(json, key);
    if (i == std::string::npos) return def;
    const char* p = json.c_str() + i;
    char* end = nullptr;
    long long v = std::strtoll(p, &end, 10);
    return (end == p) ? def : v;
}

bool jsonGetBool(const std::string& json, const std::string& key, bool def) {
    size_t i = findValue(json, key);
    if (i == std::string::npos) return def;
    if (json.compare(i, 4, "true") == 0) return true;
    if (json.compare(i, 5, "false") == 0) return false;
    return def;
}

// 运行时数据统一放 %LOCALAPPDATA%\\AirPlayBridge\\，
// 这样 exe 是真正零外挂的：放哪儿都能跑，不在自己旁边堆文件。
namespace {
ConfigSaveFailHook g_saveFailHook = nullptr;
ConfigSaveOkHook g_saveOkHook = nullptr;
ConfigRecoverFailHook g_recoverFailHook = nullptr;
ConfigRecoveredHook g_recoveredHook = nullptr;
}  // namespace

void setConfigSaveFailHook(ConfigSaveFailHook fn) { g_saveFailHook = fn; }
void setConfigSaveOkHook(ConfigSaveOkHook fn) { g_saveOkHook = fn; }
void setConfigRecoverFailHook(ConfigRecoverFailHook fn) { g_recoverFailHook = fn; }
void setConfigRecoveredHook(ConfigRecoveredHook fn) { g_recoveredHook = fn; }

namespace {
void notifySaveFail() { if (g_saveFailHook) g_saveFailHook(); }
void notifySaveOk() { if (g_saveOkHook) g_saveOkHook(); }
void notifyRecoverFail() { if (g_recoverFailHook) g_recoverFailHook(); }
void notifyRecovered() { if (g_recoveredHook) g_recoveredHook(); }
}  // namespace

std::string appDataDir() {
    // 用宽版 API 取，再转成本地编码 —— 这样：
    //   ① 不会因为 MAX_PATH 截断而悄悄回落
    //   ② 超长路径也有机会拿到完整值
    // 注意：本文件其余部分（ifstream/ofstream 的窄路径）仍走 ACP，
    // 所以这里必须转回 ACP 而不是 UTF-8，两端要同一个编码。
    wchar_t wbuf[32768] = {};
    const DWORD wn = GetEnvironmentVariableW(L"LOCALAPPDATA", wbuf, 32767);
    std::string base;
    if (wn > 0) {
        const int need = WideCharToMultiByte(CP_ACP, 0, wbuf, -1, nullptr, 0, nullptr, nullptr);
        if (need > 1) {
            base.resize(static_cast<size_t>(need));
            WideCharToMultiByte(CP_ACP, 0, wbuf, -1, base.data(), need, nullptr, nullptr);
            base.resize(static_cast<size_t>(need - 1));
        }
    }
    if (base.empty()) {
        // ★ 绝不能回落到 "." —— 那会把配置写到「当前工作目录」，
        //   而托盘程序的工作目录可能是任何地方（开机自启时甚至是 system32）。
        //   写到那里用户永远找不到，卸载也清不掉。
        //   退到 TEMP：至少是个可预期、可清理的位置。
        //   （2026-10-18 第四轮外部审查 P3-2 指出回落 "." 的问题）
        char tbuf[MAX_PATH] = {};
        const DWORD tn = GetTempPathA(MAX_PATH, tbuf);
        base = (tn > 0 && tn < MAX_PATH) ? std::string(tbuf, tn) : std::string();
        while (!base.empty() && (base.back() == 92 || base.back() == 47)) base.pop_back();
    }
    const std::string dir = base + "\\AirPlayBridge\\";
    CreateDirectoryA(dir.c_str(), nullptr);   // 已存在时返回失败，忽略
    return dir;
}

std::string defaultConfigPath() {
    return appDataDir() + "bridge_config.json";
}

namespace {

// 本地编码（A 版 API 的字符串）-> UTF-16。
//
// ★ 必须是 CP_ACP，不是 CP_UTF8（2026-10-18 修正了一个我自己引入的回归）：
//   本文件里的路径来自 appDataDir()，而它用 **GetEnvironmentVariableA** ——
//   返回的是**系统本地编码（ACP）**字节，不是 UTF-8。
//   拿它去按 UTF-8 解码，非法字节会被换成 U+FFFD，得到一条**错误的宽路径**，
//   于是 MoveFileExW / DeleteFileW 全部失败 → 配置写不进去、.tmp 残留，
//   而这 29 个调用点全都忽略返回值 → **完全静默**。
//
//   中文用户名（如“张三”）下必然触发。实测（同一段 ACP 路径）：
//     CP_UTF8 转换 -> MoveFileExW 失败 err=3（路径找不到）
//     CP_ACP  转换 -> MoveFileExW 成功
//
//   注意：另一个文件 airplay_bridge.cpp 里的 acpToWide() 是同一套约定 ——
//   这条链上（路径、防火墙规则名）一律是 ACP。
//
// 注意 need **包含结尾的 NUL**，所以按 need 分配、之后再 resize(need - 1) ——
// 这个坑在本项目踩过三次（MultiByteToWideChar 越界写 2 字节）。
std::wstring acpToWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    const int need = MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, nullptr, 0);
    if (need <= 1) return std::wstring();
    std::wstring out(static_cast<size_t>(need), 0);
    MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, out.data(), need);
    out.resize(static_cast<size_t>(need - 1));
    return out;
}

}  // namespace

// 「完整 JSON」的判据：**字符串感知**的花括号配平。
//
// ★ 原来只查「去尾部空白后首尾都是花括号」—— 截断恰好落在字符串里的
//   '}' 后面（设备名等用户数据可以含花括号）时，半份文件也能通过：
//   解析按缺失字段回落默认值，deviceId 悄悄重新生成，恢复机制根本
//   不触发。配平把它挡住：那种文件的字符串没闭合，一眼假。
//   字符串内的 { } 一律不计；\" 等转义不当字符串边界（本程序写出的
//   JSON 都经 escapeJson，转义规范）。
//   （2026-10-24 二次全面复审 N7；主文件与 .bak 校验共用本判据）
bool jsonBracesBalanced(const std::string& s) {
    // 去尾部空白（与原检查的口径一致）
    size_t end = s.size();
    while (end > 0) {
        const char c = s[end - 1];
        if (c == 10 || c == 13 || c == 32 || c == 9) { --end; continue; }
        break;
    }
    if (end < 2) return false;
    // 容忍 UTF-8 BOM：用户用带 BOM 的编辑器手改过配置时，按原判据整份
    // 配置会被判损坏，无 .bak 就静默丢光设置（2026-10-31 外部审查 P3-18）。
    size_t b = (static_cast<unsigned char>(s[0]) == 0xEF &&
                static_cast<unsigned char>(s[1]) == 0xBB &&
                static_cast<unsigned char>(s[2]) == 0xBF) ? 3 : 0;
    if (b && end < b + 2) return false;
    if (s[b] != char(123)) return false;        // 首必须是 {
    if (s[end - 1] != char(125)) return false;  // 尾必须是 }
    int depth = 0;
    bool inStr = false;
    for (size_t i = b; i < end; ++i) {
        const char c = s[i];
        if (inStr) {
            if (c == '\\') { ++i; continue; }   // 跳过转义字符本身
            if (c == '"') inStr = false;
            continue;
        }
        if (c == '"') { inStr = true; continue; }
        if (c == char(123)) {
            ++depth;
        } else if (c == char(125)) {
            --depth;
            if (depth < 0) return false;        // '}' 比 '{' 先出现
        }
    }
    return depth == 0 && !inStr;                // 没闭合的字符串 = 截断
}

// 只有带非空 deviceId 的完整 JSON 才有资格覆盖 .bak 或作为恢复源。
// deviceId 是接收端身份锚点；缺它时 loadConfig 仍可按旧配置语义宽容加载，
// 但这类文件不能顶掉唯一完好的备份。
bool jsonConfigBackupWorthy(const std::string& s) {
    return jsonBracesBalanced(s) && !jsonGetString(s, "deviceId").empty();
}

bool loadConfig(const std::string& path, BridgeConfig& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::stringstream ss;
    ss << f.rdbuf();
    std::string j = ss.str();
    if (j.empty()) return false;

    // ★ 截断 / 损坏保护：一次写入被中断会留下**半份 JSON**，而它「非空」，
    //   原来会被当成有效配置 —— deviceId 缺失就重新生成、设置全部回落默认。
    //   这与本项目的红线（v1.5.4「fallback 悄悄改掉用户存下的值」）是同一类。
    //
    //   检查用 jsonBracesBalanced（字符串感知的花括号配平，见其说明）。
    //   不通过 → 把内容另存一份 .corrupt 留证、尝试从 .bak 恢复，
    //   都不行才拒绝加载。调用方按「没有配置」处理（保持默认值），
    //   不拿半份文件当真。
    //
    //   空白判断用数字字面量（10/13/32/9），不写反斜杠转义 ——
    //   本文件顶部注释说明过：反斜杠转义在这条工具链里会被吃掉。
    {
        if (!jsonBracesBalanced(j)) {
            // ★ 顺序很重要：**先读旧的 .bak，再覆盖它**。
            //
            //   原来这里只做「把坏内容另存 .bak + 拒绝加载」，调用方按
            //   "没有配置"处理：deviceId 重新生成（接收端会把电脑当成
            //   一台新设备，用户得在 HomePod 上重新授权）、首启引导重新弹、
            //   设置全部回落默认 —— 而一份完好的旧配置明明就在旁边躺着。
            //   （2026-10-23 外部审查 P3，2026-10-24 修）
            //
            //   能救的前提是写坏之前有过一次成功保存留下的 .bak。
            //   没有就照旧失败 —— 不硬编造配置。
            const std::string bak = path + ".bak";

            std::string bakText;
            {
                std::ifstream bf(bak, std::ios::binary);
                if (bf) {
                    std::stringstream bs;
                    bs << bf.rdbuf();
                    bakText = bs.str();
                }
            }

            // ★ 留证写到 .corrupt，**不要覆盖 .bak**。
            //
            //   v1.5.40 那版是覆盖 .bak 的，结果恢复是"自消耗"的：
            //   唯一的好副本恰在使用的同一刻被坏内容顶掉。于是
            //     · 恢复只发生在内存，主文件仍是坏的
            //     · 程序退出前若没再保存过（不改设置、非接管模式完全可能）
            //       下次启动读到「主文件坏 + .bak 也坏」→ 恢复失败，
            //       而好副本已经没了 —— 正撞在这个修复要防的损失上。
            //   （2026-10-24 复查指出）
            {
                std::ofstream b(path + ".corrupt", std::ios::binary | std::ios::trunc);
                if (b) b << j;
            }

            // 试着用旧备份顶上：它自己也得是完整 JSON 且带非空 deviceId。
            // 「花括号合法但缺身份字段」的半份不能作为恢复源，否则会把
            // 丢字段的配置重新写回主文件（N7）。
            if (jsonConfigBackupWorthy(bakText)) {
                // ★ 恢复成功后**立刻写回主文件**，让这次修复自己站得住。
                //
                //   只改内存的话，坏的主文件还在原地；只要下次启动前
                //   没发生过一次保存（很可能），就会再读一次坏文件 ——
                //   那时 .bak 可能也变了，链式损坏无法续命。
                //
                //   用 .tmp + 换名，和 saveConfig 同一套原子写法；
                //   这里不调 saveConfig，因为它会先 CopyFile 把**坏的**
                //   主文件复制成 .bak —— 正好毁掉我们刚用上的好副本。
                // ★ 必须先把主文件的读句柄关掉，否则换名一定失败。
                //
                //   本函数开头 `std::ifstream f(path)` 一直活到 return，
                //   期间主文件被持读写共享（默认 _SH_DENYNO 但 Windows 上
                //   替换仍要求没有其他句柄持有它）。不放的话
                //   MoveFileExW 返回 FALSE / GetLastError()==5（拒绝访问），
                //   整个写回静默失效 —— 表现就是"恢复看起来成功了，
                //   下次启动照样读到坏文件"。
                //   （2026-10-24 实测踩到：加了写回却没生效，err=5。）
                f.close();

                const std::string tmp = path + ".tmp";
                bool wroteOk = false;
                {
                    std::ofstream tf(tmp, std::ios::binary | std::ios::trunc);
                    if (tf) {
                        tf << bakText;
                        tf.flush();
                        wroteOk = static_cast<bool>(tf);
                    }
                }
                // ★ 必须看返回值。
                //
                //   原来这里直接丢弃 MoveFileExW 的结果 —— 失败时
                //   既没有日志、又留一个 .tmp 残留。本文件开头那个
                //   `std::ifstream f` 忘了 close() 时就是这种情况：
                //   err=5（拒绝访问），写回静默失效，表面一切正常，
                //   下次启动照样读到坏文件。
                //   那是我 2026-10-24 实测踩到的，靠断言才发现。
                //   （2026-10-24 遗留清单第 1 条：补日志 + 清 .tmp）
                bool renamed = false;
                if (wroteOk) {
                    renamed = (MoveFileExW(acpToWide(tmp).c_str(),
                                           acpToWide(path).c_str(),
                                           MOVEFILE_REPLACE_EXISTING |
                                           MOVEFILE_WRITE_THROUGH) != FALSE);
                }
                if (!renamed) {
                    // 清掉半成品，别在用户目录里留垃圾
                    DeleteFileW(acpToWide(tmp).c_str());
                    // 通知主程序落一条日志：这次恢复只在本次启动有效
                    notifyRecoverFail();
                } else {
                    // 写回主文件成功：这次启动是好的，而且下次也不会再读到坏的。
                    // 仍然要告诉用户一声 —— 他的设置退回了上一次成功保存的状态。
                    notifyRecovered();
                }

                j.swap(bakText);     // 用备份当这次的内容，往下走正常解析
            } else {
                return false;
            }
        }
    }

    out.lastDeviceId   = jsonGetString(j, "lastDeviceId");
    out.lastDeviceName = jsonGetString(j, "lastDeviceName");
    out.lastHost       = jsonGetString(j, "lastHost");
    out.volume         = static_cast<int>(jsonGetInt(j, "volume", out.volume));
    out.latencyMs      = static_cast<int>(jsonGetInt(j, "latencyMs", out.latencyMs));
    // 读进来就钳到可用范围。
    // 上游 setVolume/setLatencyMs 各自也会钳，但菜单标题显示的是这里的原值 ——
    // 不钳的话会出现「菜单写着 9999ms、实际按 1000ms 播」，显示和实际不一致。
    // 音量与菜单一致（0-100）；延迟的钳制范围（100-1000）故意比菜单（100-300）
    // 宽 —— 它只是防脏数据的兜底，不是可选项列表。写「与菜单一致」是错的。
    if (out.volume < 0)      out.volume = 0;
    if (out.volume > 100)    out.volume = 100;
    if (out.latencyMs < 100) out.latencyMs = 100;
    if (out.latencyMs > 1000) out.latencyMs = 1000;
    // 新的连续品质字段
    if (j.find("\"qualityLevel\"") != std::string::npos) {
        out.qualityLevel = static_cast<int>(jsonGetInt(j, "qualityLevel", 100));
    } else if (j.find("\"quality\"") != std::string::npos) {
        // 老配置是 0-3 的档位，换算成 0-100。
        // 不换算的话，老的"3=最好"会被当成"3/100=很差"。
        const int old = static_cast<int>(jsonGetInt(j, "quality", 3));
        switch (old) {
            case 0:  out.qualityLevel = 0;   break;   // 关
            case 1:  out.qualityLevel = 30;  break;   // 老的"线性"
            case 2:  out.qualityLevel = 60;  break;   // 老的"好"
            default: out.qualityLevel = 100; break;   // 老的"最好"
        }
    }
    if (out.qualityLevel < 0)   out.qualityLevel = 0;
    if (out.qualityLevel > 100) out.qualityLevel = 100;
    out.deviceId       = jsonGetString(j, "deviceId");
    out.preCaptureDevice = jsonGetString(j, "preCaptureDevice");
    out.preCaptureConsoleId = jsonGetString(j, "preCaptureConsoleId");
    out.preCaptureMultimediaId = jsonGetString(j, "preCaptureMultimediaId");
    out.preCaptureCommunicationsId = jsonGetString(j, "preCaptureCommunicationsId");
    out.preCaptureDeviceMask = static_cast<int>(jsonGetInt(j, "preCaptureDeviceMask", 0));
    if (out.preCaptureDeviceMask < 0 || out.preCaptureDeviceMask > 7)
        out.preCaptureDeviceMask = 0;
    // 新快照必须包含 Console bit；只有可选角色的 mask 视为非法，降级旧名字恢复。
    if (out.preCaptureDeviceMask != 0 && (out.preCaptureDeviceMask & 1) == 0)
        out.preCaptureDeviceMask = 0;
    // 置位角色必须有 ID；Console 是恢复前提，缺它时整个新快照降级为旧名字恢复。
    if (((out.preCaptureDeviceMask & 1) && out.preCaptureConsoleId.empty()) ||
        ((out.preCaptureDeviceMask & 2) && out.preCaptureMultimediaId.empty()) ||
        ((out.preCaptureDeviceMask & 4) && out.preCaptureCommunicationsId.empty())) {
        out.preCaptureDeviceMask = 0;
    }
    out.autoReconnect  = jsonGetBool(j, "autoReconnect", out.autoReconnect);
    out.hideAppleTV    = jsonGetBool(j, "hideAppleTV", out.hideAppleTV);
    out.standbyEnabled = jsonGetBool(j, "standbyEnabled", out.standbyEnabled);
    // 新的十分之一秒字段优先；没有就按老的整秒字段迁移。
    if (j.find("\"standbyTenths\"") != std::string::npos) {
        out.standbyTenths = static_cast<int>(jsonGetInt(j, "standbyTenths", out.standbyTenths));
    } else if (j.find("\"standbySecs\"") != std::string::npos) {
        // 老配置是整秒（还有已经被砍掉的 0/1/3 秒档位）。乘 10 换算成十分之一秒，
        // 再钳到 0-200（十分之一秒，即 0-20 秒；0 = 关掉静音待机）。
        out.standbyTenths = static_cast<int>(jsonGetInt(j, "standbySecs", 5)) * 10;
    }
    // 0-200（0-20 秒）之外的都是脏数据或老配置的越界值，钳回区间。
    // 首次运行引导有没有做过。
    // 走 jsonGetBool，不手写带转义的 key 字面量。
    out.askedAutoStart = jsonGetBool(j, "askedAutoStart", out.askedAutoStart);
    out.muteLocalOnConnect =
        jsonGetBool(j, "muteLocalOnConnect", out.muteLocalOnConnect);
    out.captureDeviceId = jsonGetString(j, "captureDeviceId");
    out.localMutedByUs = jsonGetBool(j, "localMutedByUs", out.localMutedByUs);
    // 静音端点 id：缺键 = 旧版本配置 → 空串 → 恢复时退回默认端点（见
    // config_store.h 的字段说明）。
    out.localMutedEndpointId = jsonGetString(j, "localMutedEndpointId");
    // 缺键 → 保持传入值（与上面的 volume / latencyMs 一致）；
    // 键在但值为空 → 才回退 "en"（空语言会让界面一条词条都匹配不上）。
    //
    // 原来只写 jsonGetString 再判空，于是「文件里根本没有这个键」也被当成空、
    // 一并强制成 "en" —— 同一个函数里两套语义（数值保传入值、字符串不保）。
    // v1.5.4 那次事故就是「一个 fallback 悄悄改掉了用户存下的值」，同一类问题。
    if (findValue(j, "language") != std::string::npos) {
        out.language = jsonGetString(j, "language");
        if (out.language.empty()) out.language = "en";
    }

    // 钳制上限必须跟 kStandbyLevels 的最大档一致（3000 = 5 分钟）。
    // 改档位表时这里要一起改，否则「菜单里选了 5 分钟，重启变回 20 秒」。
    if (out.standbyTenths < 0)    out.standbyTenths = 0;
    if (out.standbyTenths > 3000) out.standbyTenths = 3000;

    // 数组字段统一按覆盖语义解析，避免同一对象 load 两次累积。
    out.ignoredDeviceIds = parseStringArray(j, "ignoredDeviceIds");
    return true;
}

bool saveConfig(const std::string& path, const BridgeConfig& cfg) {
// ★ 原子写：先写同目录下的 .tmp，全部落盘后再整体换名覆盖正式文件。
//
// 原来直接 ofstream(path, trunc) 原地截断 —— 写到一半被杀（用户强杀、
// 断电、崩溃）就留下**半份 JSON**；而 loadConfig 只看「文件非空」，
// 于是半份文件被当成有效配置：deviceId 缺失会被重新生成
// （接收端把这台电脑当新设备），其余设置全部回落默认。
//
// 本程序明确以「用户可能强杀」为设计前提（preCaptureDevice / localMutedByUs
// 的崩溃恢复就是为此），配置这条链不该是唯一没有保护的那个。
const std::string tmpPath = path + ".tmp";
{
    std::ofstream f(tmpPath, std::ios::binary | std::ios::trunc);
    if (!f) { notifySaveFail(); return false; }

    f << "{\n";
    f << "  \"lastDeviceId\": \""   << escapeJson(cfg.lastDeviceId)   << "\",\n";
    f << "  \"lastDeviceName\": \"" << escapeJson(cfg.lastDeviceName) << "\",\n";
    f << "  \"lastHost\": \""       << escapeJson(cfg.lastHost)       << "\",\n";
    // 用 QC 拼引号、char(10) 换行。不用反斜杠转义 —— 它在工具链里会被吃掉。
    {
        const char QC = '"';
        f << "  " << QC << "deviceId" << QC << ": " << QC
          << escapeJson(cfg.deviceId) << QC << "," << char(10);
    }
    f << "  \"volume\": "           << cfg.volume                       << ",\n";
    f << "  \"latencyMs\": "        << cfg.latencyMs                    << ",\n";
    f << "  \"qualityLevel\": "     << cfg.qualityLevel                 << ",\n";
    f << "  \"preCaptureDevice\": \"" << escapeJson(cfg.preCaptureDevice) << "\",\n";
    f << "  \"preCaptureConsoleId\": \"" << escapeJson(cfg.preCaptureConsoleId) << "\",\n";
    f << "  \"preCaptureMultimediaId\": \"" << escapeJson(cfg.preCaptureMultimediaId) << "\",\n";
    f << "  \"preCaptureCommunicationsId\": \"" << escapeJson(cfg.preCaptureCommunicationsId) << "\",\n";
    f << "  \"preCaptureDeviceMask\": " << cfg.preCaptureDeviceMask << ",\n";
    f << "  \"autoReconnect\": "    << (cfg.autoReconnect ? "true" : "false") << ",\n";
    f << "  \"hideAppleTV\": "      << (cfg.hideAppleTV ? "true" : "false")   << ",\n";
    // 两个待机开关同样用 QC 拼引号、char(10) 换行（见上面的说明）。
    {
        const char QC = '"';
        f << "  " << QC << "standbyEnabled" << QC << ": "
          << (cfg.standbyEnabled ? "true" : "false") << "," << char(10);
        f << "  " << QC << "standbyTenths" << QC << ": "
          << cfg.standbyTenths << "," << char(10);
        f << "  " << QC << "askedAutoStart" << QC << ": "
          << (cfg.askedAutoStart ? "true" : "false") << "," << char(10);
        f << "  " << QC << "muteLocalOnConnect" << QC << ": "
          << (cfg.muteLocalOnConnect ? "true" : "false") << "," << char(10);
        f << "  " << QC << "captureDeviceId" << QC << ": " << QC
          << escapeJson(cfg.captureDeviceId) << QC << "," << char(10);
        f << "  " << QC << "localMutedByUs" << QC << ": "
          << (cfg.localMutedByUs ? "true" : "false") << "," << char(10);
        // 端点 id 是 "{0.0.0.00000000}.{guid}" 形式的纯 ASCII，仍走
        // escapeJson 保持与其它字符串字段同一套转义约定。
        f << "  " << QC << "localMutedEndpointId" << QC << ": " << QC
          << escapeJson(cfg.localMutedEndpointId) << QC << "," << char(10);
        f << "  " << QC << "language" << QC << ": " << QC
          << escapeJson(cfg.language) << QC << "," << char(10);
    }
    f << "  \"ignoredDeviceIds\": [";
    for (size_t i = 0; i < cfg.ignoredDeviceIds.size(); ++i) {
        if (i) f << ", ";
        f << "\"" << escapeJson(cfg.ignoredDeviceIds[i]) << "\"";
    }
    f << "]\n";
    f << "}\n";
    f.flush();
    if (!f) {                       // 写失败（磁盘满等）—— 不要覆盖正式文件
        f.close();
        DeleteFileW(acpToWide(tmpPath).c_str());
        notifySaveFail();
        return false;
    }
    f.close();                      // 必须先关：下面要独立句柄去刷盘
}
// ★ flush() 只把内容交到操作系统的缓存，**没落盘**。
//   断电时可能出现「目录项换了、内容是空的」—— 那正是本函数想防的
//   「半份文件」，只是触发条件从「进程被杀」变成「断电」。
//   所以：先 FlushFileBuffers 把 tmp 真正写进磁盘，再带 WRITE_THROUGH 换名。
//   （2026-10-18 第四轮外部审查 P3-1）
{
    const std::wstring wtmp = acpToWide(tmpPath);
    HANDLE h = CreateFileW(wtmp.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        FlushFileBuffers(h);        // 失败也继续：换名本身仍能保证「不出现半份」
        CloseHandle(h);
    }
}
// ★ 换名之前，把**当前的正式文件**复制成 .bak。
//
//   这样 .bak 永远是「上一次保存成功的内容」。loadConfig 发现正式文件
//   损坏时可以从它恢复 —— 否则用户会丢掉 deviceId（接收端把这台电脑
//   当成新设备，得在 HomePod 上重新授权）和全部设置。
//   （2026-10-23 外部审查 P3，2026-10-24 补：原来 .bak 只在"发现损坏"
//    那一刻才写，而那时写的正是坏内容 —— 永远没有可恢复的备份。）
//
//   第三个参数是 bFailIfExists：传 FALSE = **允许覆盖**。
//   必须覆盖 —— 否则 .bak 会永远停在第一次保存的那份，越用越旧。
//   要的正是"上一次成功保存的内容"。
//   但当前主文件如果是损坏 JSON 或缺非空 deviceId，绝不能把它复制成
//   .bak：恢复写回失败时主文件会保持损坏，而无条件 CopyFile 会毁掉唯一
//   完好的旧备份。
//   失败不致命（只影响恢复能力），不能因此让保存失败。
//   第一次保存时正式文件还不存在，跳过备份，正常。
{
    bool currentValid = false;
    {
        std::ifstream current(path, std::ios::binary);
        if (current) {
            std::stringstream cs;
            cs << current.rdbuf();
            currentValid = jsonConfigBackupWorthy(cs.str());
        }
    }
    if (currentValid) {
        const std::wstring wpath = acpToWide(path);
        const std::wstring wbak  = acpToWide(path + ".bak");
        CopyFileW(wpath.c_str(), wbak.c_str(), FALSE);
    }
}

// 同一目录内换名是原子的：要么旧文件完整、要么新文件完整，不存在半份。
// MOVEFILE_WRITE_THROUGH：等这次换名真正落到磁盘才返回。
if (!MoveFileExW(acpToWide(tmpPath).c_str(), acpToWide(path).c_str(),
                 MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    DeleteFileW(acpToWide(tmpPath).c_str());
    notifySaveFail();
    return false;
}
notifySaveOk();
return true;
}

} // namespace fxchain
