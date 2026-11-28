# 外部审查整改报告（2026-11-28，v1.5.60）

## 范围

外部审查报告 19 条发现 + 6 条性能优化 + 5 条测试缺口，逐条核对后：
11 条成立、5 条部分成立、3 条误报。本报告记录实际改动与验证结果。

## v1.5.60 二次复核与整改

| 问题 | 复核结论 | 整改 |
|---|---|---|
| 握手/采集失败后虚拟声卡接管不回滚 | 成立；`launched(false)` 只清标志，失败路径要等退避才 `teardown()` | 新增 `needsCleanup`，同步失败立即 `teardown()`，异步失败在 pump 后立即收尾并重置退避 |
| 更新检查线程 detach 后访问全局状态 | 成立；退出时全局 mutex/string 可能先于线程析构 | 改为 `shared_ptr<UpdateChannel>`，线程按值捕获，状态活到线程结束 |
| 防火墙规则只校验名字和 program | 成立；禁用/TCP/Block 规则会被当成已放行 | 校验 Enabled/Direction/Protocol/Action/Profiles；有效编号规则也算已配置；属性读取失败归 Unknown 并保留，不删除 |
| 待机耳朵忽略所选采集端点 | 成立；待机固定采默认设备 | 正常采集与待机共用 `makeCaptureConfig()` |
| 滑块窗口可重入托盘 | 成立；owner 为空且接收全线程消息 | 传入托盘 HWND，模态期间禁用 owner，退出后恢复原状态；正常关闭不投递 WM_QUIT，只有外部 WM_QUIT 才交还 |
| 相似设备名可能切错 | 成立；多个子串候选时取第一个 | 精确名优先；子串回退仅在候选唯一时允许 |
| marker 文件变更不触发 CI | 成立；三个 workflow 路径过滤遗漏 | 纳入 paths；改为显式 `test -s` + 直接重定向读取 |
| 手动试打包可产出空发布说明 | 成立 | 手动触发也强制要求 CHANGELOG 节；release 上传加 `fail_on_unmatched_files` |
| ASan 开关遗留名与 FORCE 覆盖 | 成立 | 改为 `AIRPLAY_BRIDGE_ASAN`，保留 `ALMA_ASAN` alias；非 ASan 不覆盖显式 CRT 选择 |

`utf8ToWide()` 尾 NUL 与 24-bit 转换按 C++20/MSVC 目标复核为误报，未改。

## 已修（按优先级）

| 原编号 | 改动 | 位置 |
|---|---|---|
| P1-2 | `RPC_E_CHANGED_MODE` 不再计入 `needUninit`，避免误调 `CoUninitialize()` | `src/app/airplay_bridge.cpp` `forEachFirewallRule` |
| P1-1 | 新增 `TrayIcon::beginModalPump/endModalPump` + `ModalPumpGuard` RAII；更新结果弹窗包在 guard 内，复用菜单同一条 10ms 心跳 | `src/ui/tray.h/.cpp`、`airplay_bridge.cpp` 更新结果块 |
| P2-7 | 参数判定抽成纯函数 `isOneShotToolArgIn()`（header-only），用 `CommandLineToArgvW` 切分后逐项 `wcscmp`，不再子串匹配 | `src/app/oneshot_args.h`、`airplay_bridge.cpp`、`oneshot_args_test.cpp` |
| P2-8 | `waitProcessPumping()` 改墙钟 deadline（`GetTickCount64`），模态回调耗时计入总超时 | `src/app/airplay_bridge.cpp` |
| P2-5 | worker runtimeFailures 退出补 `dc->running=false`；`stop()` 对每个设备 `SetEvent` 唤醒等待 | `src/audio/wasapi_capture.cpp` |
| P2-9/10 | menu pump 的 depth/timer 收进 begin/end 成对接口，end 加下界保护；`NIM_ADD` 成功后才写 `g_lastNid`，失败清空 | `src/ui/tray.cpp` |
| P2-11 | 模态滑块循环收到 `WM_QUIT` 后重新 `PostQuitMessage`，不再吞掉线程退出消息 | `src/ui/latency_dialog.cpp` |
| P2-12 | 默认设备切换精确名优先，子串匹配只作回退 | `src/audio/sysvolume.cpp` |
| P2-13 | 三角色复核放宽为 eConsole 必须成功，其他角色不跟随按成功处理 | `src/audio/sysvolume.cpp` |
| P0-4 | mDNS Question 段跳过 QTYPE/QCLASS 前补 `pos+4<=got` 边界检查 | `src/device/discovery.cpp` |
| P2-14 | marker 清单抽成 `tools/patch-markers.txt` 单一事实源，三份 workflow 共读；原来 release/build 各少一条淡入标志行 | `.github/workflows/*.yml`、新文件 |
| P2-17 | `check_docs.py` 的 `os.walk` 和注入残留扫描改为基于 `ROOT` | `tools/check_docs.py` |
| P2-18 | 抽头数检查同时比对下限 `kQualityMinTaps` 与上限 `kQualityMaxTaps` | `tools/check_docs.py` |
| 版本 | `1.5.58 → 1.5.59`，CHANGELOG 双语条目 | `CMakeLists.txt`、`CHANGELOG.md` |

## 误报、暂缓与后续已修项

| 原编号 | 裁定 | 理由 |
|---|---|---|
| P0-3 `utf8ToWide` 越界 | 不成立 | C++20 `wstring::data()` 保证 `data()+size()` 可写终止 NUL；写第 `need` 个不越界 |
| P0-6 24-bit 转换实现定义 | 不成立 | MSVC 二补码 + C++20 算术右移，结果数学正确 |
| P2-15 手动触发空发布说明 | v1.5.60 已修 | 手动触发也强制要求 CHANGELOG 节；release 上传加 `fail_on_unmatched_files` |
| P2-16 ASAN 开关遗留名 | v1.5.60 已修 | 改为 `AIRPLAY_BRIDGE_ASAN`，保留 `ALMA_ASAN` alias；非 ASan 不 FORCE 覆盖显式 CRT |
| P1-4（原报告第 4 条） | 部分成立 | 缺检查属实，但后续 Answer 段有边界保护，原越界读后果不成立；已加防护性检查 |
| 性能优化 1–6 | 暂缓 | 多为非热路径，收益低；ring buffer 与 sinc 相位表改动面大，需独立评估 |
| 测试缺口 2/3/5 | 部分成立 | 已有基础用例；补 fuzz/契约/快照成本与收益需单独排期 |

## 验证

- 构建：MSVC 19.51 / VS 2026 BuildTools，Release 全目标编译通过，只有既有 `fopen/getenv` 弃用警告。
- 提交前独立复核：发现并修正滑块 `WM_QUIT` 残留、防火墙 Unknown 误删两个阻塞项，二次复核确认闭环。
- CTest：可写 `%TEMP%` 下 7/7 通过；`oneshot_args` 10/10 通过。默认短路径 `%TEMP%` 会让 `config_store` 的 `MoveFileExW` 返回 err=5，属本机环境问题，测试文件与实现均未改动。
- 上游协议测试：`raop_core_tests`、`raop_loop_tests` 两套全部通过。
- `check_docs.py`：仓库外 CWD 运行 27/27 全绿；三份 workflow YAML 解析通过。
- 补丁 marker：5 行全部能在 `patches/upstream-airplay2-sender-cpp.patch` 中匹配；子模块补丁干净应用、覆盖 4 个文件。
- ASan 配置：`AIRPLAY_BRIDGE_ASAN=ON` 时 `CMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL`。
- 产物版本：FileVersion/ProductVersion 均为 1.5.60。
- 运行冒烟：`--audio-devices` 与 `--list` 正常；扫描到 HomePod，当前默认输出为 Realtek，配置中无未恢复的接管标记。120 秒长连未完成：Harness 的进程包装未稳定返回，未把它记作通过。

## 交付边界

- 本报告随 v1.5.60 代码提交；tag 推送后由 `release.yml` 构建安装包并发布。
