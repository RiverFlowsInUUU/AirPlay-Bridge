// SPDX-License-Identifier: Apache-2.0
//
// tray.h -- 系统托盘图标 + 右键菜单 + 气泡通知。
//
// 纯 Win32（Shell_NotifyIcon），不依赖任何 GUI 框架。
// 用法：主循环里反复调用 pump()，它把用户交互翻译成 TrayEvent 回调。

#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <functional>
#include <string>
#include <vector>

namespace fxchain {

enum class TrayEvent {
    LeftClick,     // 左键单击（通常用于"显示状态"）
    RightClick,    // 右键单击（弹出菜单）
    DoubleClick,   // 左键双击
};

using TrayEventHandler = std::function<void(TrayEvent)>;

struct TrayMenuItem {
    std::string label;         // 显示文字
    int  id = 0;               // 回传的标识
    bool enabled = true;
    bool separator = false;    // true = 画分隔线，label/id 忽略
    bool checked = false;      // 显示选中标记
    // 左侧彩色圆点：0=无，1=绿（已连接），2=灰（未连接）
    // 原生菜单不能给文字上色，只能靠位图做视觉指示。
    int  dot = 0;
    // 非空即表示这是一项可展开的子菜单（会有个右箭头）。
    // 注意：内容必须在 showMenu 之前就确定 —— Windows 的菜单树
    // 是弹出前一次性建好的，没法在展开时再去算。
    std::vector<TrayMenuItem> children;
};

class TrayIcon {
public:
    TrayIcon();
    ~TrayIcon();

    TrayIcon(const TrayIcon&) = delete;
    TrayIcon& operator=(const TrayIcon&) = delete;

    // 创建托盘图标。tooltip 是鼠标悬停提示。
    bool create(const std::string& tooltip);

    void setTooltip(const std::string& tooltip);
    // 附在 tooltip 状态后面的常驻提示（同 key 覆盖，可单独清除）。
    void setAdvice(const std::string& key, const std::string& text);
    void clearAdvice(const std::string& key);
    void setConnected(bool connected);   // 绿点 / 灰点
    void notify(const std::string& title, const std::string& text);
    void destroy();
    bool valid() const;
    // 模态子窗口的 owner。滑块打开期间禁用这个窗口，避免托盘操作重入。
    HWND handle() const;

    // 主循环调用：处理窗口消息，把交互事件抛给 handler
    void pump(const TrayEventHandler& handler);

    // 弹出菜单（通常在收到 RightClick 时调用）。选中项通过 cb 回传。
    void showMenu(const std::vector<TrayMenuItem>& menu, const std::function<void(int)>& cb);

    // 菜单打开期间的心跳。
    //
    // Windows 的 TrackPopupMenu 会跑它自己的模态消息循环，主循环在这段
    // 时间里完全停摆。而音频的 socket IO 是靠主循环里的 pump 推的 ——
    // 于是菜单一弹出来，声音就断了。
    //
    // 这里注册一个回调：菜单开着的时候用定时器继续推，菜单关掉就停。
    // 定时器消息能进得来，是因为 TrackPopupMenu 的循环会把消息派发给
    // 菜单的宿主窗口（也就是托盘那个隐藏窗口）。
    void setMenuPump(std::function<void()> pump);

    // 任意模态窗（更新结果提示等）期间接上同一条音频心跳。
    //
    // 和 showMenu 内部用的是同一个定时器/深度计数 —— 模态 MessageBox 的
    // 消息循环会把 WM_TIMER 派发到托盘窗口，心跳就能继续推 RTP。
    // 必须成对调用；推荐用下面的 ModalPumpGuard。
    bool beginModalPump();
    void endModalPump();

    // 窗口收到 WM_CLOSE 时回调（用户从任务管理器关它、或系统关机时）。
    //
    // 托盘窗口没有「关闭」按钮，DefWindowProcW 收到 WM_CLOSE 会直接销毁窗口；
    // 而主循环是靠 g_stop 判断退出的 —— 窗口没了它不知道，进程变成没有
    // 窗口的僵尸，清理跑过了但程序还挂在任务管理器里。
    void setQuitRequest(std::function<void()> cb);

private:
    struct Impl;
    Impl* d_ = nullptr;
    void refreshTooltip_();
};

// RAII 包装：构造时接上心跳，析构时断开。任何 return / 异常路径都配平。
class ModalPumpGuard {
public:
    explicit ModalPumpGuard(TrayIcon& tray) : tray_(tray) {
        started_ = tray_.beginModalPump();
    }
    ~ModalPumpGuard() { if (started_) tray_.endModalPump(); }

    ModalPumpGuard(const ModalPumpGuard&) = delete;
    ModalPumpGuard& operator=(const ModalPumpGuard&) = delete;

private:
    TrayIcon& tray_;
    bool started_ = false;
};

} // namespace fxchain
