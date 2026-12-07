# SPDX-License-Identifier: Apache-2.0
#
# AirPlay Bridge -- Windows 系统声音 -> AirPlay 2 (HomePod)
#
# 把上游引擎（third_party/airplay2-sender-cpp）作为子目录引入，
# 再加上 WASAPI 采集、设备发现、托盘界面。
#
# 首次构建：
#   git submodule update --init --recursive
#   cd third_party/airplay2-sender-cpp && git apply ../../patches/upstream-airplay2-sender-cpp.patch && cd ../..
#   cmake -S . -B build -G "Visual Studio 17 2022" -A x64
#   cmake --build build --config Release

cmake_minimum_required(VERSION 3.16)
# 静态链接 CRT：产物不依赖 MSVCP140.dll / VCRUNTIME140.dll，
# 用户下载 exe 双击即用，不用先装 VC++ 运行库。
# 必须在 project() 之前设置才生效。
#
# ★ AddressSanitizer 要求动态 CRT（/MD），和静态链接互斥 —— 所以留一个开关：
#     cmake -S . -B build-asan -DAIRPLAY_BRIDGE_ASAN=ON
#   用途：把内存错误（越界读写 / use-after-free）整程序扫一遍。
#   这个项目真踩过三次越界写（MultiByteToWideChar 的 need 含 NUL），
#   所以这一类检查有实际价值，不是仪式。
#   **这个开关编出来的产物不可分发**（依赖 ASan 运行库）。
#   旧名 ALMA_ASAN 仅保留为命令行 alias，避免老脚本突然失效。
option(AIRPLAY_BRIDGE_ASAN "用 AddressSanitizer 构建（动态 CRT，产物不可分发）" OFF)
if(DEFINED ALMA_ASAN AND ALMA_ASAN)
    set(AIRPLAY_BRIDGE_ASAN ON CACHE BOOL
        "用 AddressSanitizer 构建（动态 CRT，产物不可分发）" FORCE)
endif()
if(AIRPLAY_BRIDGE_ASAN)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL" CACHE STRING "" FORCE)
elseif(NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)
    # 只在用户没有显式指定时设置默认静态 CRT；不要 FORCE 覆盖调用方选择。
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded" CACHE STRING "")
endif()

# 版本号唯一来源 —— 发版只改这一行（PROJECT_VERSION）。
# 它通过下面的 target_compile_definitions(APP_VERSION=...) 注入到代码里，
# 托盘菜单「关于」自动跟着走，不会再出现"忘了改源码里的版本号"。
#
# 2026-10-24：同一个 PROJECT_VERSION 现在还喂给 exe 的 VERSIONINFO 资源
# （见 src/icons/bridge.rc），资源管理器「属性 → 详细信息」才不空白。
# 仍是单一来源 —— 资源文件里不另存一份版本号。
project(airplay_bridge VERSION 1.5.103 LANGUAGES CXX)

if(AIRPLAY_BRIDGE_ASAN)
    add_compile_options(/fsanitize=address /Zi)
    add_link_options(/fsanitize=address)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT WIN32)
    message(FATAL_ERROR "AirPlay Bridge 目前只支持 Windows (WASAPI)")
endif()

find_package(Threads REQUIRED)

# /utf-8 必须对所有目标一致：源码含中文注释，MSVC 默认按系统代码页
# (936/GBK) 解码会吞掉换行，把注释和下一行声明并成一行。
if(MSVC)
    add_compile_options(/utf-8)
endif()

# ---- 上游引擎（git submodule）----
set(UPSTREAM ${CMAKE_CURRENT_SOURCE_DIR}/third_party/airplay2-sender-cpp)
if(NOT EXISTS ${UPSTREAM}/CMakeLists.txt)
    message(FATAL_ERROR
        "找不到上游引擎。请先执行:\n"
        "  git submodule update --init --recursive\n"
        "  cd third_party/airplay2-sender-cpp && git apply ../../patches/upstream-airplay2-sender-cpp.patch")
endif()

# 只建库，不建它的示例与测试
set(AIRPLAY_BUILD_EXAMPLE OFF CACHE BOOL "" FORCE)
set(AIRPLAY_BUILD_TESTS   OFF CACHE BOOL "" FORCE)
add_subdirectory(${UPSTREAM} ${CMAKE_BINARY_DIR}/sender)

# ---- 主程序（托盘）----
add_executable(airplay_bridge WIN32
    # 主程序与配置
    src/app/airplay_bridge.cpp
    src/app/config_store.cpp
    src/app/i18n.cpp
    # 音频：系统声音采集、音量与设备切换
    src/audio/wasapi_capture.cpp
    src/audio/sysvolume.cpp
    # 设备：局域网发现
    src/device/discovery.cpp
    # 界面：托盘、滑块窗口
    src/ui/tray.cpp
    src/ui/latency_dialog.cpp
    # 图标与资源
    src/icons/bridge.rc
)

target_include_directories(airplay_bridge PRIVATE
    src/app
    src/audio
    src/device
    src/ui
    ${UPSTREAM}/src
)

# 版本号注入：源码用 APP_VERSION 拿，值就是 project(... VERSION x.y.z)。
# 引号在这里带上 —— APP_VERSION 在代码里当字符串用。
target_compile_definitions(airplay_bridge PRIVATE
    APP_VERSION="${PROJECT_VERSION}")

# VERSIONINFO 资源要的是**分开的数字段**（FILEVERSION x,y,z,0），
# 不能直接用 "${PROJECT_VERSION}" 这个字符串。
# 所以再传三个整数 + 一个显示用字符串。
#
# ★ 必须挂在 source-file 属性上，不能进 target_compile_definitions ——
#   后者只传给 C/C++ 编译器（cl.exe），而 .rc 由 rc.exe 单独处理。
#   不传的话 bridge.rc 里那几个 #ifndef 兜底生效，资源里会是 0.0.0 ——
#   编译能过、属性页显示 0.0.0，很难发现。
set_source_files_properties(src/icons/bridge.rc PROPERTIES
    COMPILE_DEFINITIONS
        "APP_VER_MAJOR=${PROJECT_VERSION_MAJOR};APP_VER_MINOR=${PROJECT_VERSION_MINOR};APP_VER_PATCH=${PROJECT_VERSION_PATCH};APP_VER_STRING=\"${PROJECT_VERSION}\"")

target_link_libraries(airplay_bridge PRIVATE
    raop_sender
    Threads::Threads
    ole32       # COM
    uuid        # __uuidof / IID
    avrt        # 音频线程优先级
    winmm
    winhttp     # 检查更新（WinHTTP 拉 GitHub release）
    ws2_32      # socket
    bcrypt      # 加密
    shell32     # 托盘
    user32
    gdi32
)

if(MSVC)
    target_compile_options(airplay_bridge PRIVATE /W3)
endif()




# 重采样器自测（不参与发布，但必须能一键跑）
#
# ★ 接入 CTest：`ctest -C Release` 就会执行它。
#   之前只有 add_executable，既没有 enable_testing() 也没有 add_test()，
#   等于"有测试但永远不会被跑到"—— 分块塌缩那个 bug 就是这样活下来的。
#
# 关键用例是「分块不变性」：同一条输入，喂不同的块大小，输出必须逐样点相同。
# 线上 WASAPI 回调的帧数本来就不固定，所以这不只是理论要求。
add_executable(resampler_test src/audio/resampler_test.cpp)
target_include_directories(resampler_test PRIVATE src/audio)
if(MSVC)
    target_compile_options(resampler_test PRIVATE /W3)
endif()

enable_testing()
add_test(NAME resampler COMMAND resampler_test)

# 配置读写自测：纯文件 I/O，不需要声卡/网络。
# 为什么值这个：配置那条链坏过两次（v1.5.4 延迟被纠偏、v1.5.10 音量两份副本），
# 而它的核心断言是「界内的值一个都不许被改」—— 出界的拉回来是保护，
# 界内的动一下就是篡改。
add_executable(config_store_test src/app/config_store_test.cpp src/app/config_store.cpp)
target_include_directories(config_store_test PRIVATE src/app)
if(MSVC)
    target_compile_options(config_store_test PRIVATE /W3)
endif()
add_test(NAME config_store COMMAND config_store_test)

# 版本比较 + JSON 取值：同样是纯函数，几毫秒跑完。
# 这两类函数最容易错、也最容易被漏测（P3-3）。
add_executable(version_test src/app/version_test.cpp src/app/config_store.cpp)
target_include_directories(version_test PRIVATE src/app)
if(MSVC)
    target_compile_options(version_test PRIVATE /W3)
endif()
add_test(NAME version COMMAND version_test)

# 采集失败分类：纯函数，几毫秒跑完。
# 它把「运行中失效优先于启动失败」这个优先级钉死 —— 那正是用户提示
# 会不会说错的关键（2026-10-19 第六轮复核 P2-A）。
add_executable(capture_health_test src/audio/capture_health_test.cpp)
target_include_directories(capture_health_test PRIVATE src/audio)
if(MSVC)
    target_compile_options(capture_health_test PRIVATE /W3)
endif()
add_test(NAME capture_health COMMAND capture_health_test)

# 采集看门狗：判定链 + 「只触发一次」（2026-10-19 第七轮复核要求补的回归）。
add_executable(capture_watchdog_test src/audio/capture_watchdog_test.cpp)
target_include_directories(capture_watchdog_test PRIVATE src/audio)
if(MSVC)
    target_compile_options(capture_watchdog_test PRIVATE /W3)
endif()
add_test(NAME capture_watchdog COMMAND capture_watchdog_test)

# 托盘提示文案：纯函数拼装，钉住「长设备名不能把 IP 挤掉」
# 与「名字为空时 IP 不重复出现」这两条（2026-10-20）。
add_executable(tooltip_text_test src/app/tooltip_text_test.cpp)
target_include_directories(tooltip_text_test PRIVATE src/app)
if(MSVC)
    target_compile_options(tooltip_text_test PRIVATE /W3 /utf-8)
endif()
add_test(NAME tooltip_text COMMAND tooltip_text_test)

# 词条查表：二分索引改造后仍要全覆盖、漏翻要原样返回（可读性回归）。
add_executable(i18n_lookup_test src/app/i18n_lookup_test.cpp src/app/i18n.cpp)
target_include_directories(i18n_lookup_test PRIVATE src/app)
if(MSVC)
    target_compile_options(i18n_lookup_test PRIVATE /W3 /utf-8)
endif()
add_test(NAME i18n_lookup COMMAND i18n_lookup_test)

# 主循环节拍：推流 8ms、空闲 20ms，两条契约都不能被改坏。
add_executable(loop_tick_test src/app/loop_tick_test.cpp)
target_include_directories(loop_tick_test PRIVATE src/app)
if(MSVC)
    target_compile_options(loop_tick_test PRIVATE /W3 /utf-8)
endif()
add_test(NAME loop_tick COMMAND loop_tick_test)

# 日志轮转节流：窗口内不重复量、截断后必须作废缓存。
add_executable(log_rotate_test src/app/log_rotate_test.cpp)
target_include_directories(log_rotate_test PRIVATE src/app)
if(MSVC)
    target_compile_options(log_rotate_test PRIVATE /W3 /utf-8)
endif()
add_test(NAME log_rotate COMMAND log_rotate_test)

# 日志时间戳：带日期且定宽补零（跨天排查靠它）。
add_executable(log_stamp_test src/app/log_stamp_test.cpp)
target_include_directories(log_stamp_test PRIVATE src/app)
if(MSVC)
    target_compile_options(log_stamp_test PRIVATE /W3 /utf-8)
endif()
add_test(NAME log_stamp COMMAND log_stamp_test)

# 时长文本：秒/分/时三段切换与边界（会话摘要用）。
add_executable(duration_text_test src/app/duration_text_test.cpp)
target_include_directories(duration_text_test PRIVATE src/app)
if(MSVC)
    target_compile_options(duration_text_test PRIVATE /W3 /utf-8)
endif()
add_test(NAME duration_text COMMAND duration_text_test)

# 一次性工具参数判定：纯函数，钉死「路径含 --fix-firewall 子串被误判」。
add_executable(oneshot_args_test src/app/oneshot_args_test.cpp)
target_include_directories(oneshot_args_test PRIVATE src/app)
if(MSVC)
    target_compile_options(oneshot_args_test PRIVATE /W3 /utf-8)
endif()
add_test(NAME oneshot_args COMMAND oneshot_args_test)

# 更新检查回退：API 限流时从 releases/latest 重定向解析版本。
add_executable(update_url_test src/app/update_url_test.cpp)
target_include_directories(update_url_test PRIVATE src/app)
if(MSVC)
    target_compile_options(update_url_test PRIVATE /W3 /utf-8)
endif()
add_test(NAME update_url COMMAND update_url_test)

# 托盘 tooltip 常驻提示：同 key 覆盖、上限与字符预算。
add_executable(tray_advice_test src/ui/tray_advice_test.cpp)
target_include_directories(tray_advice_test PRIVATE src/ui)
if(MSVC)
    target_compile_options(tray_advice_test PRIVATE /W3 /utf-8)
endif()
add_test(NAME tray_advice COMMAND tray_advice_test)

# 采集 run/stop 原子状态机：防止 stop 落在 guard 与 store 之间后 join 卡死。
add_executable(run_gate_test src/audio/run_gate_test.cpp)
target_include_directories(run_gate_test PRIVATE src/audio)
if(MSVC)
    target_compile_options(run_gate_test PRIVATE /W3 /utf-8)
endif()
add_test(NAME run_gate COMMAND run_gate_test)

# 峰值窗口代际：reset/exchange 前已开始计算的旧回调不得污染新窗口。
add_executable(peak_window_test src/app/peak_window_test.cpp)
target_include_directories(peak_window_test PRIVATE src/app)
if(MSVC)
    target_compile_options(peak_window_test PRIVATE /W3 /utf-8)
endif()
add_test(NAME peak_window COMMAND peak_window_test)

# Windows 音频端点“明确不存在”HRESULT 分类。
add_executable(endpoint_status_test src/audio/endpoint_status_test.cpp)
target_include_directories(endpoint_status_test PRIVATE src/audio)
if(MSVC)
    target_compile_options(endpoint_status_test PRIVATE /W3 /utf-8)
endif()
add_test(NAME endpoint_status COMMAND endpoint_status_test)

# 采集队列分段/代际/丢尾逻辑。
add_executable(capture_queue_test src/audio/capture_queue_test.cpp)
target_include_directories(capture_queue_test PRIVATE src/audio)
if(MSVC)
    target_compile_options(capture_queue_test PRIVATE /W3 /utf-8)
endif()
add_test(NAME capture_queue COMMAND capture_queue_test)

# WASAPI discard 后的设备缓冲排空代际。
add_executable(drain_gate_test src/audio/drain_gate_test.cpp)
target_include_directories(drain_gate_test PRIVATE src/audio)
if(MSVC)
    target_compile_options(drain_gate_test PRIVATE /W3 /utf-8)
endif()
add_test(NAME drain_gate COMMAND drain_gate_test)

# 模态快速回滚/主循环完整收尾状态机。
add_executable(cleanup_state_test src/app/cleanup_state_test.cpp)
target_include_directories(cleanup_state_test PRIVATE src/app)
if(MSVC)
    target_compile_options(cleanup_state_test PRIVATE /W3 /utf-8)
endif()
add_test(NAME cleanup_state COMMAND cleanup_state_test)

# mDNS PTR/SRV/TXT 按 owner/instance 关联。
add_executable(mdns_records_test src/device/mdns_records_test.cpp)
target_include_directories(mdns_records_test PRIVATE src/device)
if(MSVC)
    target_compile_options(mdns_records_test PRIVATE /W3 /utf-8)
endif()
add_test(NAME mdns_records COMMAND mdns_records_test)

# mDNS select 分片必须受 deadline 剩余预算约束。
add_executable(discovery_timing_test src/device/discovery_timing_test.cpp)
target_include_directories(discovery_timing_test PRIVATE src/device)
if(MSVC)
    target_compile_options(discovery_timing_test PRIVATE /W3 /utf-8)
endif()
add_test(NAME discovery_timing COMMAND discovery_timing_test)

# 托盘模态心跳嵌套/失败/销毁状态机。
add_executable(modal_pump_state_test src/ui/modal_pump_state_test.cpp)
target_include_directories(modal_pump_state_test PRIVATE src/ui)
if(MSVC)
    target_compile_options(modal_pump_state_test PRIVATE /W3 /utf-8)
endif()
add_test(NAME modal_pump_state COMMAND modal_pump_state_test)
