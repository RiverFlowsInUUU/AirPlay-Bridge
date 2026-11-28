# 外部审查整改报告（2026-11-28，待审）

## 范围

外部审查报告 19 条发现 + 6 条性能优化 + 5 条测试缺口，逐条核对后：
11 条成立、5 条部分成立、3 条误报。本报告记录实际改动与验证结果。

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

## 未修（核对后判定不成立或低价值）

| 原编号 | 裁定 | 理由 |
|---|---|---|
| P0-3 `utf8ToWide` 越界 | 不成立 | C++20 `wstring::data()` 保证 `data()+size()` 可写终止 NUL；写第 `need` 个不越界 |
| P0-6 24-bit 转换实现定义 | 不成立 | MSVC 二补码 + C++20 算术右移，结果数学正确 |
| P2-15 手动触发空发布说明 | 影响有限 | `publish` job 只在 tag ref 运行，手动触发不建 release；空 artifact 不改变用户可见行为 |
| P2-16 ASAN 开关遗留名 | 低价值 | `FORCE` 覆盖用户值属实，但无功能影响；改名需兼容别名，留待后续 |
| P1-4（原报告第 4 条） | 部分成立 | 缺检查属实，但后续 Answer 段有边界保护，原越界读后果不成立；已加防护性检查 |
| 性能优化 1–6 | 暂缓 | 多为非热路径，收益低；ring buffer 与 sinc 相位表改动面大，需独立评估 |
| 测试缺口 2/3/5 | 部分成立 | 已有基础用例；补 fuzz/契约/快照成本与收益需单独排期 |

## 验证

- 构建：MSVC 19.51 / VS 2026 BuildTools，Release 全目标编译通过，只有既有 `fopen/getenv` 弃用警告。
- CTest：7 项中 6 项通过；新增 `oneshot_args` 10/10 通过。
- `config_store` 失败：用 stash 回基线编译后对照，**基线同样 76/106 失败**，属本机环境既有问题，与本次改动无关；`config_store.cpp`/测试文件均未改动。
- `check_docs.py`：仓库根与外部 CWD 两种运行方式均 27/27 全绿。
- 补丁 marker：5 行全部能在 `patches/upstream-airplay2-sender-cpp.patch` 中匹配；子模块补丁干净应用、覆盖 4 个文件。
- 产物版本：`build/Release/airplay_bridge.exe` 的 FileVersion/ProductVersion 均为 1.5.59。

## 交付边界

- 未提交、未推送、未打 tag、未发布。按 AGENTS.md 红线，改了 `src/` 的控制流，整改报告先送审，通过后再发版。
- 运行时验收（真机连 HomePod 120 秒）未做：本机没有可用接收端，且非默认构建目录跑托盘会触发防火墙路径不匹配的模态提示。
