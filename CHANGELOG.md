# 更新日志

本项目遵循 [语义化版本](https://semver.org/lang/zh-CN/)，
格式参考 [Keep a Changelog](https://keepachangelog.com/zh-CN/1.1.0/)。

## [1.5.134] - 2026-12-08

**中文**

### 修复

- 资源管理器重启后若托盘图标一次没挂上，会每 2 秒自动重试，不再永久消失（托盘是程序唯一入口）。
- 手动断开连接后，「连续被断开」的托盘提示会一并撤掉，不再留在提示里。
- 采集设备子菜单在没有可用设备时显示「(未检测到采集设备)」，不再是一个看起来坏掉的空菜单。

**English**

### Fixed

- If the tray icon cannot be re-added after an Explorer restart, it is retried every 2 seconds instead of disappearing for good (the tray is the app's only entry point).
- After a manual disconnect, the "disconnected repeatedly" tray notice is cleared instead of lingering.
- The capture-device submenu now shows "(no capture devices found)" when the list is empty, instead of looking broken.

## [1.5.133] - 2026-12-08

**中文**

### 修复

- 首次运行时选择开机自启但注册表写入失败，会明确提示，不再静默失败。
- 开机自启项指向已删除的程序且修复失败时，日志会如实记录，不再写「已更新」。
- 「连接时静音电脑扬声器」没能静音时，日志说明原因，托盘提示会提醒电脑仍在出声。
- 采集设备打不开或中途失效时，托盘提示会指引检查连接或更换采集设备。
- 连续被音箱断开时，托盘提示会给出常见原因：另一台设备也在连同一台音箱。

**English**

### Fixed

- If enabling auto-start fails on first run (registry not writable), the app now says so instead of failing silently.
- When the auto-start entry points to a deleted program and repairing it fails, the log now records that accurately instead of claiming success.
- If "mute PC speakers on connect" could not mute them, the log explains why and a tray notice warns that the PC keeps playing.
- If the capture device cannot be opened or dies mid-playback, a tray notice points to checking the connection or choosing another capture device.
- After repeated disconnects by the speaker, a tray notice names the common cause: another device is connecting to the same speaker.

## [1.5.132] - 2026-12-08

**中文**

### 修复

- 「检查更新」失败时会说明原因：断网/被拦截、GitHub 限流，或接口返回异常，不再只有一句「请稍后重试」。
- 开机自启写入失败（注册表不可写）时会有提示，不再表现为「点了没反应」。
- 配置保存失败（磁盘满、目录不可写）时，托盘提示会提醒本次改动重启后会丢失；保存恢复后提示自动撤销。
- 更新提示里点「是」但浏览器拉不起来时，会弹出可手动访问的下载地址。
- 打开数据目录失败时会写日志，便于排查。

**English**

### Fixed

- A failed update check now states the cause: no network/blocked request, GitHub rate limiting, or an unreadable response - instead of a bare "try again later".
- If writing the auto-start entry fails (registry not writable), the app now says so instead of appearing to do nothing.
- When settings cannot be saved (disk full, folder not writable), a tray notice warns that the changes will be lost after a restart; it clears itself once saving works again.
- If the browser cannot be opened from the update prompt, the download address is shown so it can be opened manually.
- Failures when opening the data folder are now written to the log.

## [1.5.131] - 2026-12-08

**中文**

### 修复

- 托盘图标创建失败时程序会直接退出且毫无提示；现在会弹窗说明原因和可以尝试的办法。
- 采集端点处于静音且自动解除失败时，托盘提示会说明本次连接很可能没有声音，并指引在系统音量里打开。
- 默认播放设备未能恢复（异常退出后重启、或断开时回滚失败）时，托盘提示会提醒电脑可能没有声音，并指引到系统设置改回输出设备。
- 接管因读取音频设备信息或保存恢复标记失败而没做成时，提示不再误报「未检测到虚拟声卡」，而是说明真实原因。

**English**

### Fixed

- If the tray icon cannot be created, the app used to exit silently; it now shows a dialog with the reason and what to try.
- When the capture endpoint is muted and could not be unmuted, the tray notice now warns that the connection will likely be silent and points to the Windows volume mixer.
- When the default playback device could not be restored (after an abnormal exit or a failed rollback), the tray notice warns that the PC may have no sound and points to Windows sound settings.
- Takeover failures caused by unreadable audio device information or an unsaved recovery marker no longer claim "no virtual audio cable was found"; the notice states the real cause.

## [1.5.130] - 2026-12-08

**中文**

### 修复

- 「连接诊断」在管理员授权被拒绝时会明确提示规则未改动（此前界面毫无反应）。
- 诊断成功且当前已连接时主动重连一次，让新规则立即生效，与提示里的「正在重连」一致。

**English**

### Fixed

- "Connection check" now says the rule was left unchanged when the admin prompt is declined; previously nothing happened on screen.
- After a successful check while connected, the app reconnects once so the new rule takes effect, matching the "reconnecting" message.

## [1.5.129] - 2026-12-08

**中文**

### 修复

- 断开时恢复电脑扬声器失败的日志此前也写着「已恢复」，与失败行自相矛盾。
- 自动恢复失败时，托盘提示会说明电脑扬声器仍是静音、需要手动打开。

**English**

### Fixed

- The disconnect path logged "speakers restored" even when the restore failed, contradicting its own error line.
- When automatic restore fails, a tray notice now says the PC speakers are still muted and must be unmuted manually.

## [1.5.128] - 2026-12-08

**中文**

### 修改

- 托盘提示、菜单状态行与命令行提示都显示运行模式（接管 / 监听复制），「电脑会不会同时出声」一眼可见。

**English**

### Changed

- The tray tooltip, menu status line and console output now show the current mode (takeover or mirroring), making it obvious whether the PC also plays.

## [1.5.127] - 2026-12-08

**中文**

### 修复

- 切换界面语言后，托盘提示立即按新语言显示，不再残留旧语言。

### 修改

- 「关于」里补上运行模式（接管 / 监听复制）与日志路径。

**English**

### Fixed

- After switching the interface language, the tray tooltip updates immediately instead of keeping the previous language.

### Changed

- The About dialog now shows the current mode (takeover or mirroring) and the log path.

## [1.5.126] - 2026-12-08

**中文**

### 修复

- 首次运行的语言选择：直接回车与关闭窗口都按系统语言处理，不再把英文用户带进中文界面、或把中文用户带进英文界面。

**English**

### Fixed

- The first-run language prompt now follows the system language for Enter and for closing the dialog, instead of dropping users into the other language.

## [1.5.125] - 2026-12-08

**中文**

### 修改

- 「设备」菜单在列表明显陈旧时提示可点「重新扫描」刷新。
- 命令行模式下，配置文件从备份恢复也会在终端提示。

**English**

### Changed

- The devices menu notes when its list is likely stale and points at "Scan again".
- In console mode, a settings restore from backup is reported in the terminal too.

## [1.5.124] - 2026-12-08

**中文**

### 修改

- 在调节窗口点「应用」但数值没有改动时，不再触发重连或写盘。

**English**

### Changed

- Confirming a slider without changing the value no longer triggers a reconnect or a settings write.

## [1.5.123] - 2026-12-08

**中文**

### 修改

- 启动时清理上次异常退出残留的配置半成品，并在日志里说明。
- 配置保存失败的日志写明所在目录与后果；启动日志也显示配置目录。

**English**

### Changed

- Leftover half-written settings from an abnormal exit are cleaned up at startup and noted in the log.
- A failed save now names the folder and its consequences, and the startup log shows the settings folder.

## [1.5.122] - 2026-12-08

**中文**

### 修复

- 配置损坏并从备份恢复时，日志与托盘提示会说明「设置可能退回上次保存的状态」（此前完全静默）。

**English**

### Fixed

- When a damaged settings file is restored from backup, the log and a tray notice now explain that settings may have reverted to the last saved state.

## [1.5.121] - 2026-12-08

**中文**

### 修改

- 日志里多行文案的续行会对齐到时间戳之后，翻日志时不再有「不知归属的几行」。

**English**

### Changed

- Continuation lines of multi-line log messages are indented under the timestamp, so no log line is left without context.

## [1.5.120] - 2026-12-08

**中文**

### 修改

- 托盘菜单里的状态圆点按屏幕缩放生成，高分屏下不再显得又小又糊。
- `--list` 的输出同时写入诊断日志，从没有控制台的父进程启动时也能看到结果。

**English**

### Changed

- The tray menu status dots scale with the display, so they no longer look tiny and blurry on high-DPI screens.
- `--list` output is also written to the diagnostics log, so it is visible when started from a parent process without a console.

## [1.5.119] - 2026-12-07

**中文**

### 修改

- `--console` 也显示本机标识，两边各跑一次即可对比。

**English**

### Changed

- `--console` also shows this PC's device identity, so both machines can be compared directly.

## [1.5.118] - 2026-12-07

**中文**

### 修改

- 首次连上时记录「启动后 N ms」，托盘写日志、命令行打到终端，便于区分启动慢还是连接慢。

**English**

### Changed

- The first successful connection logs how long it took since launch (in the log for the tray, in the terminal for console mode), separating slow startup from slow connecting.

## [1.5.117] - 2026-12-07

**中文**

### 修改

- `--console` 结束后在终端打印日志文件路径。
- `--list` 找不到设备时，提示可用 `--audio-devices` 查看本机端点。

**English**

### Changed

- `--console` prints the log file path when the session ends.
- `--list` suggests `--audio-devices` when no device is found.

## [1.5.116] - 2026-12-07

**中文**

### 修改

- 启动日志、`--list` 与 `--audio-devices` 显示本机在接收端眼里的标识，便于分辨两台电脑互相顶掉的情况。

**English**

### Changed

- The startup log, `--list` and `--audio-devices` show this PC's device identity, which helps tell apart two PCs competing for one receiver.

## [1.5.115] - 2026-12-07

**中文**

### 修改

- `--volume` 在文档里写明「写进配置、对下一次连接生效」，避免误以为会改当前会话。

**English**

### Changed

- The documentation for `--volume` now states that it writes the config and applies from the next connection.

## [1.5.114] - 2026-12-07

**中文**

### 修复

- 补上 `--host <地址>` 参数：此前 `--list` 提示里写了它，程序却没有解析，只靠位置参数巧合生效。

### 修改

- `--audio-devices` 说明默认播放设备与采集端点的关系。

**English**

### Fixed

- `--host <address>` is now a real option; the `--list` hint mentioned it while only the positional form worked by coincidence.

### Changed

- `--audio-devices` explains how the default playback device relates to the capture endpoint.

## [1.5.113] - 2026-12-07

**中文**

### 修改

- `--audio-devices` 增加「虚拟声卡（接管模式）」一段：有没有虚拟输出端点、能否让电脑不出声。

**English**

### Changed

- `--audio-devices` now reports whether a virtual output endpoint exists, which decides if the PC can stay silent while streaming.

## [1.5.112] - 2026-12-07

**中文**

### 修改

- 每次扫描结束在日志里记录耗时与台数，「重新扫描」卡顿时有据可查。
- `--list` 末尾提示可用 `--host <地址>` 直连排查。

**English**

### Changed

- Each scan now logs its duration and device count, so a slow rescan can be diagnosed.
- `--list` suggests using `--host <address>` when a device is found but will not connect.

## [1.5.111] - 2026-12-07

**中文**

### 修改

- `--console` 模式退出时在终端打印会话摘要，不再只有日志文件里有。
- `--list` 报告扫描耗时，便于判断「扫描慢」发生在哪一步。
- `--audio-devices` 的输入设备一段标注「串流不使用」，避免误以为要选麦克风。

**English**

### Changed

- `--console` prints the session summary to the terminal instead of only in the log file.
- `--list` reports how long the scan took.
- The input-device section of `--audio-devices` is labelled as not used for streaming.

## [1.5.110] - 2026-12-07

**中文**

### 修改

- `--list` 在有隐藏设备时说明「配置里隐藏了 N 台」，避免以为被漏扫。
- `--audio-devices` 末尾给出输出文件的完整路径。

**English**

### Changed

- `--list` now notes how many devices are hidden by configuration, so they are not mistaken for scan misses.
- `--audio-devices` ends with the full path of its output file.

## [1.5.109] - 2026-12-07

**中文**

### 修改

- 会话摘要里的缓冲见底改为毫秒时长，不再是难以判断的轮数。
- `--list` 补设备标识前 8 位，便于区分同名设备。
- 未命名音频设备的占位文案统一为「(未命名设备)」。
- 启动日志的「已加载设置」会标明采集端点是否被指定。

**English**

### Changed

- Buffer underruns in the end-of-session summary are reported in milliseconds rather than internal tick counts.
- `--list` shows the first eight characters of each device identifier, making same-named devices distinguishable.
- Unnamed audio devices consistently show as "(unnamed)".
- The startup "settings loaded" log line states whether a capture endpoint is configured.

## [1.5.108] - 2026-12-07

**中文**

### 修复

- 连接成功后撤掉「没找到设备」「曾静音已解除」这类过期提示，不再与「已连接」同时显示。

### 修改

- 会话摘要补上缓冲见底次数。
- 采集端点为 0 时日志明确写出「本次会话不会有声音」。
- 日志轮转时保留上一份为 `bridge.log.old`，不再直接丢弃。

**English**

### Fixed

- After a successful connection, stale notices such as "no devices found" or "PC output was muted" are removed instead of sitting next to "Connected".

### Changed

- The end-of-session summary also reports how often the buffer ran dry.
- When no capture endpoint is available, the log states plainly that the session will have no audio.
- Log rotation keeps the previous file as `bridge.log.old` instead of discarding it.

## [1.5.107] - 2026-12-07

**中文**

### 新增

- 连续三次被接收端断开时，日志会提示可能的原因（另一台设备抢占同一接收端）。

### 修改

- 会话摘要补上丢帧占比，长会话与短会话的严重程度一眼可辨。
- `--list` 显示设备端口与是否 AirPlay 2；没有发现设备时给出下一步排查方向。
- `--audio-devices` 在当前采集端点一段提示可在哪个菜单里切换。
- 连接失败的提示改为「连接失败（原因）」，不再中英混排。

**English**

### Added

- After three consecutive disconnects by the receiver, the log suggests the likely cause (another device competing for the same receiver).

### Changed

- The end-of-session summary includes the drop ratio, so severity is comparable between long and short sessions.
- `--list` shows the device port and AirPlay 2 support, and offers a next step when nothing is found.
- `--audio-devices` points to the menu where the capture endpoint can be changed.
- Connection failures now read "Connection failed (reason)" instead of mixing languages.

## [1.5.106] - 2026-12-07

**中文**

### 修改

- 会话结束摘要补上结束原因（掉线 / 被接收端断开 / 待机 / 用户手动断开 / 退出 / 重连）。
- 采集失败日志的计数改为「次失败」，与实际含义一致。

**English**

### Changed

- The end-of-session summary now states why the session ended (dropped, kicked, standby, manual disconnect, exit, or reconnect).
- Capture-failure log lines now say "failures" rather than implying a device count.

## [1.5.105] - 2026-12-07

**中文**

### 修复

- 会话摘要里削波计数的单位写错：该计数器记的是触顶次数，不再写成「个样本」。

### 修改

- 丢帧与削波日志带上本轮增量，看日志时不必再做减法。

**English**

### Fixed

- The clipping figure in the end-of-session summary used the wrong unit; the counter records peak-hit events, so it no longer reads "samples".

### Changed

- Drop and clipping log lines now include the delta for the latest window, so the log needs no mental subtraction.

## [1.5.104] - 2026-12-07

**中文**

### 修改

- `--audio-devices` 标出当前采集端点；指定的端点已不在活动设备列表时明确说明。

**English**

### Changed

- `--audio-devices` marks the current capture endpoint and says so explicitly when the configured endpoint is no longer among active devices.

## [1.5.103] - 2026-12-07

**中文**

### 修改

- 会话结束摘要的时长改为可读格式（如「2 分 05 秒」「8 时 09 分」）。

**English**

### Changed

- The duration in the end-of-session summary is now human readable (for example "2 分 05 秒" or "8 时 09 分").

## [1.5.102] - 2026-12-07

**中文**

### 修改

- 连接中断后重连间隔延长时，日志里写明当前的退避秒数。
- `--list` 输出补上设备总数，名称与地址之间改用间隔号分隔。

**English**

### Changed

- When the reconnect interval grows after a drop, the log now states the current backoff in seconds.
- `--list` now prints the device count and separates names from addresses with a middle dot.

## [1.5.101] - 2026-12-07

**中文**

### 新增

- 托盘菜单的「关于」一项直接显示当前版本号。

### 修改

- 会话结束摘要补充本次会话的最低缓冲水位。

**English**

### Added

- The About entry in the tray menu now shows the current version.

### Changed

- The end-of-session summary also reports the lowest buffer level for that session.

## [1.5.100] - 2026-12-07

**中文**

### 修复

- 音质子菜单的勾选与标题一致：标题显示「至臻」时勾也落在「至臻」，不再出现在「自定义（滑块）」上。

**English**

### Fixed

- The quality submenu ticks the tier its title shows: with the title reading Maximum, the tick now sits on Maximum instead of Custom.

## [1.5.99] - 2026-12-07

**中文**

### 修改

- 日志行首改为带日期的时间戳，跨天排查时能分清先后。

**English**

### Changed

- Log lines now start with a dated timestamp, so entries from different days can be ordered when troubleshooting.

## [1.5.98] - 2026-12-07

**中文**

### 修改

- 每次连接结束时在日志里记一条摘要：本次时长、丢帧数、削波样本数。

**English**

### Changed

- Each session now leaves one summary line in the log: its duration, dropped frames, and clipped samples.

## [1.5.97] - 2026-12-07

**中文**

### 修改

- 连接失败时把失败阶段写进日志，便于排查；此前该信息只在托盘提示里短暂显示。

**English**

### Changed

- Connection failures now log the failing stage for troubleshooting; previously this only appeared briefly in the tray tooltip.

## [1.5.96] - 2026-12-07

**中文**

### 修改

- 安装与升级时，若程序未在运行，不再固定等待两秒。

**English**

### Changed

- Installation and upgrades no longer wait two seconds when the app was not running.

## [1.5.95] - 2026-12-07

**中文**

### 修改

- 调节窗口拖动时不再重复转换档位评价文字，拖动更跟手。

**English**

### Changed

- The adjustment window no longer re-converts the grade label while dragging, so dragging feels smoother.

## [1.5.94] - 2026-12-07

**中文**

### 修复

- 两秒内内容完全相同的通知不再重复弹出，连点档位或重连循环时不会刷出一串一样的气泡。

**English**

### Fixed

- Notifications with identical text within two seconds are no longer repeated, so clicking a preset repeatedly or a reconnect loop no longer spams identical balloons.

## [1.5.93] - 2026-12-07

**中文**

### 修复

- 托盘提示达到条数上限时改为淘汰最旧的一条，新出现的提示不会再被丢弃。

**English**

### Fixed

- When tray notices reach the line limit, the oldest one is now evicted so newly raised notices are no longer dropped.

## [1.5.92] - 2026-12-07

**中文**

### 修改

- 滑块窗口的说明文字与按钮文案只在创建时转换一次，拖动重绘不再逐帧做编码转换。

**English**

### Changed

- The slider window converts its hint and button labels only once at creation, so dragging no longer re-encodes them on every repaint.

## [1.5.91] - 2026-12-07

**中文**

### 修改

- 托盘提示内容没有变化时不再重复推送，减少重连抖动期间与资源管理器的跨进程调用。

**English**

### Changed

- The tray tooltip is no longer re-pushed when its text is unchanged, cutting cross-process calls to Explorer during reconnect churn.

## [1.5.90] - 2026-12-07

**中文**

### 修改

- 启动完成时在日志里记录一条耗时汇总（自启检查 / 防火墙检查 / 配置 / 托盘与首次连接），便于定位启动慢。

**English**

### Changed

- A startup timing summary is now written to the log (autostart check, firewall check, config load, tray plus first connect) to make slow starts diagnosable.

## [1.5.89] - 2026-12-07

**中文**

### 修改

- 启动时不再枚举音频端点，改为第一次打开「采集设备」菜单时再加载，启动路径少一次 COM 枚举。

**English**

### Changed

- Audio endpoints are no longer enumerated at startup; the list loads when the capture-device menu is first opened, removing one COM enumeration from the startup path.

## [1.5.88] - 2026-12-07

**中文**

### 修复

- 托盘提示的字符预算改为按 UTF-16 码元计算，包含 emoji 等字符时不会再低估长度而被整段截断。

**English**

### Fixed

- Tray tooltip length budgeting now counts UTF-16 code units, so notices containing emoji are no longer under-counted and truncated wholesale.

## [1.5.87] - 2026-12-07

**中文**

### 修改

- 滑块窗口把双缓冲画布与主题画刷改为复用，拖动重绘不再每次创建全尺寸位图和多个 GDI 对象。

**English**

### Changed

- The slider window now reuses its double-buffer canvas and theme brushes, so dragging no longer recreates a full-size bitmap and several GDI objects on every repaint.

## [1.5.86] - 2026-12-07

**中文**

### 修改

- 日志轮转检查改为每 2 秒最多一次，启动与看门狗告警时不再每条日志都查一次文件状态；截断后立即重新测量，不会连续截断丢日志。

**English**

### Changed

- Log rotation checks now run at most once every two seconds instead of on every line; after a truncation the state is re-measured immediately, so repeated truncation cannot drop entries.

## [1.5.85] - 2026-12-07

**中文**

### 修改

- 采集队列回收队首改为记录偏移，不再整段搬移缓冲；积压时每秒数十次的持锁 memmove 降为 O(1)。

**English**

### Changed

- Capture-queue front recycling now advances an offset instead of shifting buffers, replacing dozens of locked memmoves per second under backlog with O(1) bookkeeping.

## [1.5.84] - 2026-12-07

**中文**

### 修改

- 未推流时主循环节拍从 8ms 放宽到 20ms，断开或待机时的空转唤醒次数减少约 60%；推流时仍保持 8ms。

**English**

### Changed

- Idle main-loop tick widened from 8 ms to 20 ms, cutting idle wakeups by about 60% while disconnected or in standby; streaming still runs at 8 ms.

## [1.5.83] - 2026-12-07

**中文**

### 修改

- 界面文案查表改为排序索引 + 二分查找，菜单展开与滑块重绘的语言查询开销明显下降。

**English**

### Changed

- UI string lookup now uses a sorted index with binary search, cutting the cost of language lookups during menu popups and slider repaints.

## [1.5.82] - 2026-12-07

**中文**

### 修改

- 菜单里的设备名与地址改用间隔号分隔，延迟单位统一写作「200 ms」，省略号统一为单字形。
- 检查更新失败时在日志里写明原因（网络不可达 / HTTP 状态码 / 已改用发布页）。

**English**

### Changed

- Menu device names and addresses are separated by a middle dot, latency units read "200 ms", and ellipses use a single glyph.
- A failed update check now logs the reason (unreachable network, HTTP status, or fallback to the release page).

## [1.5.81] - 2026-12-06

**中文**

### 修改

- 托盘提示与弹窗的文字排版更整齐：提示行带缩进、延迟通知单位统一、关于窗口信息分行更清晰。

**English**

### Changed

- Text layout in tray tooltips and dialogs is tidier: indented advice lines, consistent latency notification units, and a cleaner About dialog.

## [1.5.80] - 2026-12-06

**中文**

### 修改

- 启动时只弹「已连接」一条通知；未检测到声卡、静音相关等提示改为显示在托盘提示里，不再各弹一个气泡。

**English**

### Changed

- Only the "connected" notification is shown at startup; sound-card and mute notices now appear in the tray tooltip instead of separate balloons.

## [1.5.79] - 2026-12-06

**中文**

### 修复

- 「检查更新」在 GitHub 接口限流时不再直接失败，会改用发布页重定向获取最新版本。
- 启动时「已连接」之后不再连弹静音建议的第二个通知，冷却期内该建议显示在托盘提示里。

**English**

### Fixed

- "Check for updates" no longer fails outright when the GitHub API is rate-limited; it falls back to the release-page redirect to find the latest version.
- A second notification with mute advice no longer follows the startup "connected" notice; within the cooldown it is shown in the tray tooltip instead.

## [1.5.78] - 2026-12-06

**中文**

### 修改

- 启动时的多条提示（已连接、静音自愈、缺少虚拟声卡等）合并为一条通知，不再一次弹出多个气泡。

**English**

### Changed

- Multiple startup notices (connected, mute healed, missing virtual audio cable, and similar) are merged into a single notification instead of several balloons at once.

## [1.5.77] - 2026-11-30

**中文**

### 修复

- 缺少设备身份字段的损坏配置不再覆盖或替换完好备份，避免设备配对信息与设置静默丢失。

**English**

### Fixed

- Corrupt configurations without a device identity no longer overwrite or replace valid backups, preventing silent loss of pairing information and settings.

## [1.5.76] - 2026-11-30

**中文**

### 修复

- 设备发现查询严格按剩余时间等待，不再超过设定预算或接受超时后的迟到应答。

**English**

### Fixed

- Device discovery queries now wait only within the remaining time budget and no longer accept late responses after the deadline.

## [1.5.75] - 2026-11-29

**中文**

### 修复

- 防火墙规则全部处于无效状态时，仍保留一条指向当前程序的规则，不再把同名规则清空。

**English**

### Fixed

- When all firewall rules for the current executable are invalid, one rule is still retained instead of clearing all same-named rules.

## [1.5.74] - 2026-11-29

**中文**

### 修复

- 托盘图标注册状态改为每个实例独立保存，Explorer 重启或一个实例创建失败时不再影响其它托盘实例。
- 重挂失败仍保留本实例的删除依据，后续可继续重试或安全销毁。

**English**

### Fixed

- Tray icon registration state is now stored per instance, so Explorer restarts or a creation failure in one instance no longer affect other tray instances.
- A failed re-registration retains the instance's deletion basis, allowing later retries or safe destruction.

## [1.5.73] - 2026-11-29

**中文**

### 修复

- 托盘菜单、心跳和退出回调改为每个实例独立保存，多个托盘窗口不再互相覆盖或清理回调。
- 窗口创建失败和销毁路径会先清空本实例回调与 userdata，避免残留引用。

**English**

### Fixed

- Tray menu, heartbeat, and quit callbacks are now stored per instance, so multiple tray windows no longer overwrite or clear each other's callbacks.
- Creation-failure and destruction paths clear the instance's callbacks and userdata first, preventing stale references.

## [1.5.72] - 2026-11-29

**中文**

### 修复

- 托盘模态心跳在定时器创建失败时不再污染嵌套状态，窗口销毁时会完整停止并复位心跳。
- 菜单回调与模态守卫改用 RAII 配平，异常或提前返回也不会遗留定时器状态。

**English**

### Fixed

- Tray modal heartbeats no longer corrupt nesting state when timer creation fails, and window destruction now stops and resets the heartbeat completely.
- Menu callbacks and modal guards use RAII balancing, so exceptions or early returns no longer leave timer state behind.

## [1.5.71] - 2026-11-29

**中文**

### 修复

- mDNS 记录缓存增加全局 owner 与 TXT 字节上限，异常多包应答不再持续撑大内存；合法 AirPlay 实例仍优先保留缓存空间。

**English**

### Fixed

- mDNS record caches now have global owner and TXT-byte limits, preventing abnormal multi-packet responses from growing memory indefinitely while preserving cache space for valid AirPlay instances.

## [1.5.70] - 2026-11-29

**中文**

### 修复

- 同一 IP 广播多个 AirPlay 实例时，会选择首个记录完整的实例，不再因第一个实例缺字段而漏掉设备。

**English**

### Fixed

- When one IP advertises multiple AirPlay instances, the first complete instance is selected instead of missing the device because the first instance lacks fields.

## [1.5.69] - 2026-11-29

**中文**

### 修复

- mDNS 记录按服务和实例名关联，无关 TXT/SRV 不再污染设备身份；身份探测必须有 deviceId。
- 托盘回调执行期间的新点击会被忽略，避免诊断或菜单等待期间嵌套重入。
- Explorer 重启后按当前连接状态和 tooltip 重建托盘图标。

**English**

### Fixed

- mDNS records are now correlated by service and instance, so unrelated TXT/SRV records cannot corrupt device identity; identity probes require a deviceId.
- New tray clicks are ignored while a tray callback is running, preventing nested re-entry during diagnostics or menu waits.
- The tray icon is rebuilt with the current connection state and tooltip after Explorer restarts.

## [1.5.68] - 2026-11-29

**中文**

### 修复

- RTSP 待响应请求现在有明确上限，接收端停止回复控制请求时会结束会话，不再无限占用内存。
- 请求方法与响应路由合并为同一 FIFO，避免超限或异常时两条队列错位。

**English**

### Fixed

- Pending RTSP requests now have a firm limit; a receiver that stops answering control requests ends the session instead of growing memory indefinitely.
- Request methods and response routing now share one FIFO, preventing queue misalignment on overflow or errors.

## [1.5.67] - 2026-11-29

**中文**

### 修复

- 扫描暂时失败后，历史 IP 不再被永久禁用，设备恢复后可重新直连。
- 设备名与配置键同名时，不再污染音量、延迟或恢复标记等真实字段。
- 隐藏设备 ID 含引号、反斜杠、换行或方括号时，也能完整保存和恢复。
- 滑块消息循环取消息失败时，会销毁窗口，不再留下悬垂指针。

**English**

### Fixed

- A temporary scan failure no longer disables the remembered IP permanently, so direct connection can recover when the device returns.
- Device names matching configuration keys no longer corrupt volume, latency, or recovery fields.
- Hidden device IDs containing quotes, backslashes, newlines, or brackets now round-trip correctly.
- Slider message-loop failures now destroy the window instead of leaving a dangling stack pointer.

## [1.5.66] - 2026-11-29

**中文**

### 修复

- 菜单和弹窗的心跳不再执行完整会话拆除，避免界面长时间无响应。
- 连接失败时先做一次快速默认设备回滚，完整清理与复核回到主循环执行。
- 重复失败回调不会反复触发快速回滚或重置退避状态。

**English**

### Fixed

- Menu and dialog heartbeats no longer perform full session teardown, preventing long UI stalls.
- Connection failures now get one quick default-device rollback, with full cleanup and verification deferred to the main loop.
- Repeated failure callbacks no longer retrigger quick rollback or reset backoff state.

## [1.5.65] - 2026-11-29

**中文**

### 修复

- 静音与采集健康窗口不再被重置前已经排队的旧音频样本污染。
- 旧代际样本不再延长静音待机计时；健康窗口切换时仍保留可播放音频。
- 多路采集不会把不同代际的样本混合成同一个峰值窗口。

**English**

### Fixed

- Silence and capture-health windows are no longer polluted by queued audio from before a reset.
- Stale-generation samples no longer extend silence standby timing; health-window rotation still preserves playable audio.
- Multi-device capture no longer mixes samples from different generations into one peak window.

## [1.5.64] - 2026-11-29

**中文**

### 修复

- 旧配置恢复时，友好名读取失败不再被误判为角色不存在，恢复标记会继续保留。
- 原音频端点已经消失时，不再永久阻止新的虚拟声卡接管。
- 待机唤醒和常规重连都会进行有界设备身份检查，降低旧 IP 被占用时送错音频的风险。

**English**

### Fixed

- Legacy recovery no longer treats a failed friendly-name lookup as a missing role, so the recovery marker is retained.
- A removed original audio endpoint no longer permanently blocks new virtual-device takeover.
- Standby wake-up and normal reconnects perform bounded device-identity checks, reducing the risk of sending audio to a different device that reused the old IP.

## [1.5.63] - 2026-11-29

**中文**

### 修复

- 默认播放设备的接管与恢复现在逐角色记录和复核，不再只看主输出设备。
- 异常退出后，未恢复成功的多媒体或通信角色会继续保留恢复标记并在下次启动重试。
- 旧版配置恢复更保守：设备名无法唯一定位时保留标记，不再猜测或覆盖原本不同的物理设备。

**English**

### Fixed

- Default playback-device takeover and recovery now snapshot and verify each role instead of checking only the main output.
- Multimedia or communications roles that fail to recover keep their recovery marker and are retried on the next launch.
- Legacy configuration recovery is more conservative: ambiguous device names keep the marker, and distinct physical devices are no longer overwritten by guesswork.

## [1.5.62] - 2026-11-29

**中文**

### 修复

- 默认设备从未切换成功时，不再被误判为已接管。
- 配置恢复写回失败后，再次保存不再覆盖唯一完好的备份。
- 静音检测窗口不再被切换前的旧峰值污染。
- 重新扫描并选择设备后，掉线仍会自动重连。
- 音频服务瞬时故障不再清掉扬声器静音恢复标记。
- 重连时重新核对设备身份，降低旧 IP 被占用时送错音频的风险。
- 切换默认播放设备前先保存恢复意图，异常退出后可自动恢复。

**English**

### Fixed

- A default-device switch that never succeeded is no longer mistaken for an active takeover.
- Saving after a failed configuration recovery no longer overwrites the only valid backup.
- Silence detection windows are no longer polluted by peaks from before a reset.
- Automatic reconnection remains enabled after rescanning and selecting a device.
- Transient audio-service failures no longer clear the speaker-mute recovery marker.
- Reconnects re-check device identity, reducing the risk of sending audio to a different device that reused the old IP.
- A recovery intent is saved before switching the default playback device, allowing automatic restoration after an abnormal exit.

## [1.5.61] - 2026-11-29

**中文**

### 修复

- 快速启动或停止音频采集时，不再卡住采集线程。
- 默认播放设备切换失败时自动恢复原设备，避免本机扬声器无声。
- 握手成功后不再迟到切换采集源，避免已连接但没有声音。
- 接收端更换 IP 地址后自动重新扫描，无需手工选择设备。
- 菜单或弹窗期间掉线时，立即恢复本机音频输出。

**English**

### Fixed

- Starting or stopping audio capture rapidly no longer deadlocks the capture thread.
- Failed default-device switches now restore the original devices, preventing silent PC output.
- A successful handshake no longer switches the capture source late, preventing connected-but-silent sessions.
- Receiver IP changes now trigger automatic rescanning instead of requiring manual device selection.
- PC audio output is restored immediately when a connection drops while a menu or dialog is open.

## [1.5.60] - 2026-11-28

**中文**

### 修复

- 接收端不可用或连接失败时，本机扬声器不再长时间无声。
- 检查更新后立即退出程序，不再偶发崩溃。
- 防火墙诊断可识别禁用、非 UDP 或非允许规则。
- 指定采集设备后，静音待机仍能从同一设备唤醒。
- 调节滑块时不能再操作托盘，避免重复连接或窗口嵌套。
- 默认播放设备名称相似时，不再误选第一个匹配项。
- 日志文件被其他程序占用时不再无限增长。

**English**

### Fixed

- PC speakers no longer stay silent for an extended period when the receiver is unavailable or a connection fails.
- Exiting immediately after checking for updates no longer causes an occasional crash.
- Firewall diagnostics now recognise disabled, non-UDP, or non-allow rules.
- Standby wake-up uses the selected capture device after a custom endpoint is chosen.
- The tray cannot be operated while a slider dialog is open, preventing duplicate connections or nested dialogs.
- Similar playback-device names no longer cause the first partial match to be selected.
- Log files no longer grow without limit while held open by another program.

## [1.5.59] - 2026-11-28

**中文**

### 修复

- 串流中弹出「检查更新」结果提示时，音频不再中断。
- 某些已初始化 COM 的线程上访问防火墙规则后，后续 COM 调用不再失败。
- 安装路径或参数值里含 `--fix-firewall` 等字样时，程序不再被误判为重复启动而跳过单实例检测。
- 切换默认播放设备时，同名设备不再因枚举顺序被选错；部分驱动上不再因语音角色不跟随而反复判断切换失败。
- 音频采集设备在运行中失效时，状态标记与实际保持一致，停止采集的等待更短。
- 畸形 mDNS 响应包不会再把解析位置推过报文边界。
- 调节窗口不再吞掉同线程其他窗口的退出消息。

**English**

### Fixed

- Audio no longer stops when the update-check result appears during playback.
- COM calls after a firewall-rule lookup no longer fail on threads where COM was already initialised.
- A path or argument value containing `--fix-firewall` no longer bypasses the single-instance check.
- Default playback-device switching no longer picks the wrong device because of enumeration order, and no longer reports failure on drivers that do not follow the communications role.
- Audio capture state stays consistent after a mid-stream device failure, and stopping capture responds sooner.
- Malformed mDNS replies can no longer push the parser past the packet boundary.
- The adjustment window no longer swallows quit messages meant for other windows on the same thread.

## [1.5.58] - 2026-11-07

**中文**

### 修复

- 无声音时待机的档位和滑块对同一个时长写法不一致：滑块拖到 300 秒时，
  菜单里勾的却是「5 分钟」。现在两处统一按秒显示（30 / 60 / 120 / 300 秒）。

**English**

### Fixed

- Standby presets and the slider labelled the same duration differently: at
  300 s the menu ticked "5 min". Both now read in seconds
  (30 / 60 / 120 / 300 s).

## [1.5.57] - 2026-11-06

**中文**

### 修复

- 播放中途本地缓冲被抽干后，声音会以一声「咔」重新出现；现在改为平滑淡入。
- 长时间播放后爆音变频繁、并伴随断连时，可先看日志里的「本地缓冲见底」：
  它出现说明问题在本地缓冲，没出现则更可能出在网络上。

### 新增

- 日志新增「本地缓冲见底」计数（窗口内抽干的轮数与最低水位）。
  此前只有反方向的「音频丢帧」可见，缓冲被抽干是完全静默的。

### 修改

- 无声音时待机新增 30 秒 / 1 分钟 / 2 分钟 / 5 分钟四档，
  滑块上限从 20 秒放宽到 300 秒。有声书、播客、长视频的章节间隔
  不再必然触发断连。默认档位不变。

**English**

### Fixed

- Audio came back with a click after the local buffer ran dry mid-playback;
  it now fades in.
- When crackling grows more frequent during long playback and comes with
  dropouts, check the new "local buffer bottomed out" log line: present means
  the local buffer is at fault, absent points at the network.

### Added

- The log now counts how often the local buffer ran dry, with the lowest
  level in the window. Previously only the opposite direction (dropped
  frames) was visible.

### Changed

- Standby when silent gains 30 s / 1 min / 2 min / 5 min presets, and the
  slider now goes up to 300 s. Chapter gaps in audiobooks, podcasts and long
  videos no longer force a disconnect. The default is unchanged.

## [1.5.56] - 2026-10-31

**中文**

### 修复

- 修复上一版引入的行尾规则覆盖问题：全局行尾规则现在排在文件最前，
  补丁不转换、图标二进制、资源 CRLF 三条特化规则恢复生效。
- 采集设备回退的原因说明现在会真正写入日志（上一版写进了没人读取的缓冲区）。
- 修复托盘图标回退路径的一处资源释放方式错误。

**English**

### Fixed

- Fixed an attribute-ordering regression from the previous release: the global
  line-ending rule now comes first in .gitattributes, so the patch/icon/rc
  specialisations take effect again.
- The reason for a capture-device fallback is now actually written to the log
  (the previous release wrote it into a buffer nobody read).
- Fixed a resource-release mistake in the tray icon fallback path.

## [1.5.55] - 2026-10-31

**中文**

### 修复

- 修复使用 VB-CABLE 以外的虚拟声卡（如 Voicemeeter）时，程序异常退出后
  下次启动不再恢复默认播放设备的问题 —— 声音会一直留在虚拟设备上。
- 修复打开某些菜单后再关闭，声音会停几秒的问题。
- 命令行参数 `--volume <n>` 此前被静默忽略，现已生效并保存。
- 降低日志写入量：空闲与正常播放期间不再每 5 秒记录一条采集电平，
  日志保留期延长约十倍。
- 若干健壮性加固：配置文件容忍 UTF-8 BOM、版本号解析防溢出、
  非法 IP 不再广播、GDI 资源耗尽时不再崩溃。

### 新增

- 配置的采集设备打不开时，日志会记录回退原因。

**English**

### Fixed

- Fixed the default playback device not being restored after a crash when a
  virtual cable other than VB-CABLE (e.g. Voicemeeter) was in use — sound
  stayed stuck on the virtual device.
- Fixed audio dropping for a few seconds after closing certain menus.
- The `--volume <n>` command-line switch was silently ignored; it now works
  and persists.
- Reduced log volume: the capture level is no longer logged every 5 seconds
  while idle or playing, extending the log retention roughly tenfold.
- Hardening: config files with a UTF-8 BOM no longer read as corrupted,
  version parsing no longer overflows, invalid IPs are rejected instead of
  broadcast to, and tray icon fallback no longer crashes when GDI is exhausted.

### Added

- When the configured capture device cannot be opened, the log now records
  why it fell back.

## [1.5.54] - 2026-10-30

**中文**

### 修复

- 待机唤醒改为按「累计有声时长」判断：既不会因单帧电平毛刺误唤醒，
  也不会在系统音量较低时漏掉真实声音。

**English**

### Fixed

- Standby wake-up now uses accumulated audio time: single-frame spikes no
  longer wake it, and quiet playback at low system volume is still detected.

## [1.5.53] - 2026-10-30

**中文**

### 修复

- 修复没有播放任何音频时，程序偶尔自己连上一次又断开的问题（待机状态被
  单帧电平毛刺误唤醒）。现在需要连续有声才会唤醒。

**English**

### Fixed

- Fixed the app occasionally reconnecting and disconnecting on its own while
  nothing was playing — a single-frame level spike could wake it from standby.
  Continuous audio is now required.

## [1.5.52] - 2026-10-30

**中文**

### 新增

- 没找到虚拟声卡、或声卡在静音后采集不到声音时，弹提示说明原因，
  并建议安装 VB-Cable。此前这些情况只写日志，用户只看到「连上了没声音」或回声。

**English**

### Added

- When no virtual audio cable is found, or the sound card cannot capture audio
  while muted, the app now explains why and suggests installing VB-Cable.
  Previously these cases were only logged.

## [1.5.51] - 2026-10-30

**中文**

### 修复

- 支持 VB-CABLE 以外的虚拟声卡（如 Voicemeeter）作为隔离输出。此前只认
  「CABLE Input」，装了别的虚拟声卡时不会隔离，电脑和 AirPlay 设备会同时出声。

**English**

### Fixed

- Virtual audio cables other than VB-CABLE (e.g. Voicemeeter) are now used for
  isolation. Previously only "CABLE Input" was recognised, so sound played on
  both the PC and the AirPlay device at the same time.

## [1.5.50] - 2026-10-30

**中文**

### 修复

- 修复关闭程序后电脑输出可能一直停在静音、再次打开后放音乐也连不上的问题。
- 修复「连接时静音电脑扬声器」在部分声卡上要等 30 秒才发现采不到声音，
  期间一直无声的问题。现在 5 秒内就会恢复。

### 新增

- 检测到电脑输出处于静音时自动解除，并提示一次 —— 静音状态下无法采集声音。

**English**

### Fixed

- Fixed computer output staying muted after the app was closed, which made the
  next session unable to connect at all.
- Fixed "mute computer speakers when connected" taking up to 30 seconds to
  notice that no audio could be captured on some sound cards. It now recovers
  within 5 seconds.

### Added

- If the computer output is muted, the app now unmutes it and says so once —
  no audio can be captured while it is muted.

## [1.5.49] - 2026-10-30

**中文**

### 修改

- 更新与接收端协商时使用的设备型号与系统版本标识。

**English**

### Changed

- Updated the device model and system version reported to receivers.

## [1.5.48] - 2026-10-30

**中文**

### 修复

- 修复使用虚拟声卡接管时，程序把采集用的虚拟声卡本身静音的问题 ——
  表现为连接成功却听不到声音，断开后也无法自动连回来。
- 修复播放器自身音量较低时，正在播放的音乐被误判为静音、提前断开，
  之后不再自动重连的问题。

### 新增

- 「关于」窗口显示当前连接设备的固件版本，例如 27.2。
- 日志新增一行连接参数：延迟档位、对应帧数、对端固件版本。

**English**

### Fixed

- Fixed the app muting the virtual audio cable it captures from when takeover
  mode is active — the connection succeeded but stayed silent, and would not
  reconnect afterwards.
- Fixed quiet playback (low player volume) being treated as silence, which
  disconnected early and never reconnected.

### Added

- The About dialog now shows the firmware version of the connected device.
- The log now records the connection parameters: latency setting, frame count,
  and receiver firmware version.

## [1.5.47] - 2026-10-24

**中文**

### 改进

- 播放期间音频相关线程改用系统的高优先级多媒体调度。电脑同时在
  编译、跑游戏或导出视频等高负载场景下，串流更不容易出现爆音或丢音。
- Windows 11 下，程序在后台时的时钟精度不再被系统自动放宽
  （系统默认会这样对待后台且无声音的程序），低延迟档位在后台
  串流时的稳定性随之改善。

**English**

### Improved

- Audio threads now run under the system's high-priority multimedia
  scheduling during playback — streaming is less likely to crackle or
  drop when the PC is busy compiling, gaming, or exporting.
- On Windows 11, the timer resolution the app requests while playing is
  no longer relaxed by the system when the app is in the background,
  improving stability of the low-latency modes while backgrounded.

## [1.5.46] - 2026-10-24

**中文**

### 修复

- 修复「连接时静音电脑扬声器」在串流期间切换默认播放设备后，断开时把
  静音恢复到错误设备上的问题 —— 被静音的那台设备会一直没声音。
- 修复采集设备被其他程序独占占用时，每次连接都失败、必须手动重选设备的
  问题 —— 现在会自动改用系统默认设备继续。
- 修复个别声卡上拔掉正在使用的设备后，程序长时间停留在「已连接但没有
  声音」状态、不自动重连的问题。
- 修复配置文件的损坏检测可能漏掉「截断处恰好是花括号」的半份文件 ——
  之前会静默丢失设备身份，接收端把电脑当成新设备。
- 修复设备搜索的耗时比设定上限多出约 1 秒的问题（搜索期间的卡顿窗口
  相应变短）。
- 修复个别情况下设备名显示不全或结尾带一小段乱码的问题。
- 「隐藏设备」列表里的条目现在带上 IP，同名设备（例如有线 + 无线
  同时在线）能分清了。

**English**

### Fixed

- Fixed un-muting the wrong device after switching the default playback
  device during streaming — the originally muted one used to stay silent.
- Fixed startup failing on every connect when the selected capture device
  is held in exclusive mode by another app — it now falls back to the
  system default device.
- Fixed staying in a silent "connected" state for too long on some sound
  cards after unplugging the device mid-stream instead of reconnecting.
- Fixed the config corruption check missing truncations that happen to end
  on a brace, which silently lost the device identity.
- Fixed device discovery taking about a second longer than its configured
  budget (the UI freeze window during a scan is shorter accordingly).
- Fixed device names occasionally shown truncated or with a short garbled
  tail.
- Entries in the "hide devices" list now show the IP address, so same-name
  devices (e.g. wired + wireless) can be told apart.

## [1.5.45] - 2026-10-24

**中文**

### 修复

- 修复配置文件损坏时，从备份恢复失败的那句提示在个别启动路径下不出现的
  问题（例如已有实例在运行、又启动了第二个）。

**English**

### Fixed

- Fixed the backup-restore failure notice missing on some startup paths
  (for example when a second instance is launched while one is already running).

## [1.5.44] - 2026-10-24

**中文**

### 修复

- 修复配置文件损坏后，从备份恢复失败时那句提示日志不出现的问题
  —— 之前它只在极少数情况下才会写出来。

**English**

### Fixed

- Fixed the warning about a failed config restore never being logged —
  it previously only appeared in rare cases.

## [1.5.43] - 2026-10-24

**中文**

### 新增

- 安装包自身的版本信息补全了。右键 Setup.exe 看「属性 → 详细信息」，
  现在能看到版本号、发布者和说明，不再只有文件名能对照。

**English**

### Added

- The installer now carries full version information. Its Properties → Details
  page shows the version, publisher and description instead of relying on the
  file name alone.

## [1.5.42] - 2026-10-24

**中文**

### 新增

- 程序文件和安装包的图标、版本信息现在都完整了。右键看「属性 → 详细信息」
  能看到版本号、产品名和公司，不再是一片空白。

### 修复

- 配置文件从备份恢复后，若写回主文件失败，现在会写一条日志说明
  「本次运行正常，但下次启动可能再次损坏」，并清掉残留的临时文件。

**English**

### Added

- The executable and installer now carry complete icon and version information.
  The Properties → Details page shows the version, product name and company
  instead of being blank.

### Fixed

- If writing the recovered config back to the main file fails, a log entry now
  explains that this run is fine but the next launch may break again, and the
  leftover temporary file is removed.

## [1.5.41] - 2026-10-24

**中文**

### 修复

- 修复点「连接诊断」后，防火墙放行规则反而被删光、彻底连不上的问题
  —— 1.5.39 起的三个版本都有。现在只在规则确实不对时才添加，加完不再误删。
- 修复配置文件损坏、从上一次备份恢复后，下次启动又变回坏的那份的问题。
- 修复放行规则检查在提权等待期间处理界面消息过慢的问题。
- 修复扫描时可能漏掉本机某些网卡地址、把自己当成设备的问题。

**English**

### Fixed

- Fixed Connection check wiping out the firewall rule entirely, leaving the app
  unable to connect — present since 1.5.39. The rule is now only added when
  genuinely missing, and no longer deleted right after.
- Fixed the recovered config being lost again on the next launch after a
  corrupted file was restored from the last good backup.
- Fixed slow UI message handling while waiting for the elevated process.
- Fixed the scan occasionally missing some local adapter addresses, which let
  the app list itself as a device.

## [1.5.40] - 2026-10-24

**中文**

### 修复

- 修复设备名偶尔带着 `._AirPlay._TCP.local` 尾巴显示在菜单里的问题。
- 修复设备列表里同一台音箱重复出现两次（有线 + WiFi 各算一台）的问题。
- 修复扫描时把自己当成一台 AirPlay 设备列出来的问题。
- 修复配置文件损坏后设置全部丢失、音箱需要重新授权的问题
  —— 现在会从上一次保存成功的备份自动恢复。
- 修复在副屏上打开设置窗口时，窗口跑到主屏的问题。
- 修复手动「重新扫描」后，「隐藏设备」菜单里还是旧列表的问题。
- 修复日志里把删除失败的防火墙规则也报成「已清理」的问题。
- 修复从设备列表选设备连接后，掉线不再自动重连的问题。
- 修复命令行模式掉线后停在「串流中」、实际早已断开的问题。
- 修复启动时重复检查防火墙规则导致的开机卡顿。

**English**

### Fixed

- Fixed device names occasionally showing with a `._AirPlay._TCP.local` suffix.
- Fixed the same speaker appearing twice in the device list (wired + Wi-Fi).
- Fixed the app listing itself as an AirPlay device during a scan.
- Fixed losing all settings and needing to re-authorise the speaker after a
  corrupted config file — the last good backup is now restored automatically.
- Fixed the settings window jumping to the primary monitor when opened from a
  secondary one.
- Fixed the Hide devices submenu showing a stale list after Rescan.
- Fixed failed firewall rule deletions being reported as cleaned.
- Fixed auto-reconnect stopping after connecting from the device list.
- Fixed console mode staying on "streaming" after the connection had dropped.
- Fixed a startup delay caused by checking firewall rules three times.

## [1.5.39] - 2026-10-24

**中文**

### 修复

- 修复点「连接诊断」或「清理防火墙规则」时声音卡住最长 20 秒的问题。
- 修复在禁止修改防火墙规则的电脑上点「连接诊断」，反而把原本能用的
  放行规则删光、彻底连不上的问题。
- 修复设备列表里偶尔出现「某台音箱的名字配着另一台机器的 IP」、
  点了却连不上的问题。

**English**

### Fixed

- Fixed playback stalling for up to 20 seconds after clicking Connection check
  or Clean firewall rules.
- Fixed Connection check wiping out the working firewall rule on PCs where
  rules cannot be modified, leaving the app unable to connect at all.
- Fixed the device list occasionally showing one speaker's name with another
  machine's IP, which failed to connect when clicked.

## [1.5.38] - 2026-10-24

**中文**

### 修复

- 修复命令行模式（`--console` 或直接指定 IP）被强行结束后，电脑可能彻底
  没声音、重启程序也救不回来的问题。

**English**

### Fixed

- Fixed the PC ending up completely silent after console mode (`--console` or
  a direct IP) was killed, unrecoverable by restarting the app.

## [1.5.37] - 2026-10-24

**中文**

### 修复

- 修复日志里同一条诊断每 5 秒重复写一次、长时间收听会把日志刷满的问题。

**English**

### Fixed

- Fixed the same diagnostic being written every 5 seconds, flooding the log
  during long listening sessions.

## [1.5.36] - 2026-10-24

**中文**

### 修复

- 修复部分声卡在静音后收不到声音、周期性断连仍未解决的问题。
- 修复把「连接时静音电脑扬声器」关掉再打开后，自动静音不恢复、需重启的问题。
- 修复待机唤醒后连接失败时，之后不相关的会话会沿用最灵敏判断的问题。
- 修复重连间隔最长会到 80 秒、与说明不符的问题（现在最长 60 秒）。

**English**

### Fixed

- Fixed periodic disconnects on sound cards that stop capturing while muted
  still not being resolved.
- Fixed automatic muting not coming back after toggling Mute local output off
  and on, requiring a restart.
- Fixed sessions unrelated to a failed wake-from-standby reconnect using the
  most sensitive detection afterwards.
- Fixed the reconnect interval capping at 80 s instead of the documented 60 s.

## [1.5.35] - 2026-10-24

**中文**

### 修复

- 修复部分声卡在静音后收不到声音的问题没被检测到、周期性断连依旧的问题。
- 修复撤销静音后重连又立刻静音、造成来回抖动的问题。
- 修复设备掉线后重连间隔不再增长、一直每 10 秒重试的问题。
- 修复英文界面下重新扫描为空时仍显示中文的问题。

**English**

### Fixed

- Fixed periodic disconnects on sound cards that stop capturing while muted
  still not being detected.
- Fixed the mute being re-applied right after reconnecting, causing the two to
  fight each other.
- Fixed the reconnect interval no longer growing after a device dropped off,
  retrying every 10 seconds indefinitely.
- Fixed Chinese still showing in the English UI when a rescan finds nothing.

## [1.5.34] - 2026-10-24

**中文**

### 修复

- 修复「采集设备」子菜单里选具体设备时没有反应的问题。
- 修复未连接时收到通知后，托盘图标一直显示为已连接、且不会自行恢复的问题。
- 修复拔掉 USB 声卡后每次连接都失败、需要手动重选设备的问题。
- 修复「连接诊断」和「清理防火墙规则」在部分机器上无法启动的问题。
- 修复两台设备争用同一个接收端时，每 5 秒断连重连且不会停止的问题。
- 修复部分声卡在静音后收不到声音、导致周期性断连的问题。
- 修复英文界面下仍有 9 处中文提示的问题。
- 修复延迟设置的英文说明与中文阈值不一致的问题。
- 修复其他程序取消注销时，本程序提前退出的问题。
- 修复中文设备名在托盘菜单里被截断成乱码的问题。
- 修复静默卸载在清理失败时会卡住、无人应答导致永久挂起的问题。
- 修复非中文系统安装时默认预选简体中文界面的问题。

**English**

### Fixed

- Fixed picking a specific device in the Capture from submenu doing nothing.
- Fixed the tray icon staying on "connected" after a notification while
  disconnected, with no way to recover.
- Fixed every connection attempt failing after a USB sound card was unplugged.
- Fixed Connection check and Clean firewall rules failing to start on some PCs.
- Fixed reconnecting every 5 seconds without stopping when two devices compete
  for the same receiver.
- Fixed periodic disconnects on sound cards that stop capturing while muted.
- Fixed nine remaining Chinese strings in the English UI.
- Fixed the English latency note disagreeing with the Chinese one.
- Fixed the app closing itself when another program cancelled the shutdown.
- Fixed Chinese device names showing as garbage in the tray menu.
- Fixed silent uninstalls hanging forever when cleanup failed.
- Fixed non-Chinese systems defaulting to the Simplified Chinese installer.

## [1.5.33] - 2026-10-23

**中文**

### 变更

- 鼠标悬停在托盘图标上，现在分行显示状态、设备名和 IP 地址 ——
  连着哪台设备一眼可见，两台同型号设备也能分清。
- 连接状态不再附带「未装虚拟声卡」的括号说明。

**English**

### Changed

- Hovering the tray icon now shows the status, device name and IP on separate
  lines, so you can tell which device is connected — including two units of the
  same model.

- The connected tooltip no longer appends a note about the missing virtual audio
  device.

## [1.5.32] - 2026-10-19

**中文**

### 修复

- 修正一处代码缩进（不影响行为）。

**English**

### Fixed

- Corrected a code indentation (no behaviour change).

## [1.5.31] - 2026-10-19

**中文**

### 修复

- 修正代码注释中一处过时的说明（不影响行为）。

**English**

### Fixed

- Corrected an outdated code comment (no behaviour change).

## [1.5.30] - 2026-10-19

**中文**

### 修复

- 修复播放中音频设备失效后，偶尔需要重启程序才能恢复的问题。

### 安全

- 接收端发来数值非法的内容长度时，事件通道现在会被关闭，不会再被当成
  正常请求处理。

**English**

### Fixed

- Fixed the audio occasionally needing a restart to recover after the audio device
  went away during playback.

### Security

- A content length that is not a valid number now closes the event channel instead
  of being treated as a normal request.

## [1.5.29] - 2026-10-19

**中文**

### 修复

- 修复播放中拔掉声卡或禁用输出设备时，状态栏提示为「采集启动失败」的问题；
  现在会明确提示「音频设备已失效」。
- 修复关闭「连接时静音电脑扬声器」后，若当时恢复失败，退出后手动设置的静音
  会在下次启动时被取消的问题。

**English**

### Fixed

- Fixed the status message saying "capture failed to start" when the audio device
  went away during playback; it now says "audio device disconnected".
- Fixed a mute you set manually being turned off on the next launch after turning
  off "Mute computer speakers on connect" and the restore having failed.

## [1.5.28] - 2026-10-19

**中文**

### 修复

- 发布包里附上 SHA-256 校验和，方便下载后核对文件完整性。

**English**

### Fixed

- The release notes now include the SHA-256 checksum of the installer.

## [1.5.27] - 2026-10-19

**中文**

### 修复

- 修复播放中拔掉声卡、或在系统里禁用当前输出设备后，程序仍显示「已连接」
  但完全没有声音、也不会自动恢复的问题。
- 修复关闭「连接时静音电脑扬声器」开关后，若当时恢复失败就不会再重试的问题。

### 安全

- 接收端发来畸形的长度字段时，现在会直接断开事件通道，而不是忽略它继续。

**English**

### Fixed

- Fixed the app continuing to show "Connected" with no audio, and never recovering,
  after the sound card was unplugged or the current output device was disabled
  while playing.
- Fixed the speaker mute not being retried after turning off "Mute computer
  speakers on connect" when that restore failed.

### Security

- A malformed length field from the receiver now closes the event channel instead
  of being ignored.

## [1.5.26] - 2026-10-18

**中文**

### 修复

- 卸载程序不再删除安装目录里的其它文件。此前如果把程序装进一个已有内容的
  文件夹，卸载会把它整个删掉。
- 修复「无声音时待机」开启时，在待机状态下退出程序会让进程异常终止的问题。
- 修复切换默认播放设备后若采集无法启动，电脑的声音不会切回原设备的问题。
- 修复音频采集无法启动时界面仍显示「已连接」、但完全没有声音的问题；
  现在会提示并自动重连。
- 修复设备名较长时托盘提示整条变空白的问题。

### 安全

- 接收端持续发送异常数据时，事件通道不再无限占用内存。

**English**

### Fixed

- The uninstaller no longer deletes other files from the installation folder.
  Installing into a folder that already had content used to wipe it on uninstall.
- Fixed the process terminating abnormally when quitting while the speaker was in
  standby.
- Fixed the computer audio not switching back to the original device when audio
  capture failed to start.
- Fixed the app showing "Connected" with no audio at all when capture failed to
  start; it now reports the problem and reconnects.
- Fixed the tray tooltip turning blank when a device name was long.

### Security

- The event channel no longer grows without bound when the receiver keeps sending
  malformed data.

## [1.5.25] - 2026-10-18

**中文**

### 修复

- 修复第一次运行时，若配置无法写入磁盘（目录不可写、磁盘已满），
  日志里不会留下任何记录的问题。

**English**

### Fixed

- Fixed the very first run leaving no trace in the log when the configuration
  could not be written to disk (unwritable folder, full disk).

## [1.5.24] - 2026-10-18

**中文**

### 修复

- 修复 Windows 用户名（或安装路径）含中文时，设置改动无法保存的问题。
  此前这种情况下改设置不生效、重启后全部回落默认，且这台电脑会被音箱当成新设备。

**English**

### Fixed

- Fixed settings failing to save when the Windows user name (or the install path)
  contains non-ASCII characters. Settings changes were silently lost, every value
  reverted to its default on restart, and the computer was treated as a new device
  by the speaker.

## [1.5.23] - 2026-10-18

**中文**

### 修复

- 修复英文界面下，把鼠标停在托盘图标上时显示的提示仍为中文的问题。
- 修复设置文件写入过程被打断（强制结束、断电）后，下次启动各项设置回落默认、
  且这台电脑被音箱当成一台新设备的问题。
- 修复设备名或状态文字较长时，托盘提示整条变成空白的问题；现在会截断显示。
- 修复诊断日志里「音频丢帧」计数虚报一倍的问题。

### 安全

- 检查更新时只会打开 github.com 上的链接；接口返回其它地址时忽略。

**English**

### Fixed

- Fixed the tray tooltip still being shown in Chinese when the interface language is
  English.
- Fixed settings falling back to defaults — and the computer being treated as a new
  device — after the settings file was interrupted mid-write.
- Fixed the tray tooltip turning completely blank when a device name or status text
  was long; it is now truncated instead.
- Fixed the dropped-frame count in the diagnostics log being reported at twice the
  real value.

### Security

- The update check now only opens links on github.com and ignores anything else the
  API returns.

## [1.5.22] - 2026-10-18

**中文**

### 修复

- 修复连接音箱时，托盘「已连接」提示自身的系统提示音被一并转发到音箱的问题。
  该提示音此前会混进转发的音频里，在音箱上表现为一声爆音。气泡提示本身不受影响。

**English**

### Fixed

- Fixed the system sound of the tray "connected" notification being forwarded to the
  speaker along with the audio. It used to mix into the forwarded stream and was heard
  as a pop. The notification itself still appears.

## [1.5.21] - 2026-10-18

**中文**

### 修复

- 修复刚连上、刚开始播放时的一声爆音。此前会话建立后的开头几十毫秒送往设备的是纯静音，
  真实音频接上时会出现突变；现在开头会平滑淡入。

**English**

### Fixed

- Fixed a pop heard right after connecting, when playback first starts. The first few
  tens of milliseconds sent to the device used to be pure silence, so the real audio
  arrived as an abrupt step; playback now fades in smoothly.

## [1.5.20] - 2026-10-17

**中文**

### 修复

- 修复低延迟档位下可能出现的零星爆音。此前送往设备的缓冲范围上限会随延迟设置
  等比缩小，最低档位下压缩得过紧；现在改用协议标准范围。

**English**

### Fixed

- Fixed occasional crackling at the low-latency presets. The buffer range sent to
  the device used to shrink along with the latency setting and became too tight at
  the lowest presets; the standard protocol range is now used.

## [1.5.19] - 2026-10-17

**中文**

### 修复

- 修复设备搜索计时在长时间开机后可能失去准确性的隐患。
  改用 64 位计时，不再依赖截断后的数值恰好抵消。

- 诊断日志超过 256 KB 时在启动时轮转一份，避免长期追加无限增长。

### 修改

- 移除一段不会执行到的提示分支，界面文案不变。

**English**

### Fixed

- Fixed a latent timing inaccuracy in device discovery on machines that stay
  powered on for a long time. Timing now uses 64-bit values instead of relying on
  truncation cancelling out.

- The diagnostics log now rotates at 256 KB on startup instead of growing forever.

### Changed

- Removed an unreachable message branch. On-screen wording is unchanged.

## [1.5.18] - 2026-10-17

**中文**

### 修复

- 修复同网段设备较多时，搜索设备可能长时间无响应的问题。
  此前候选设备越多等得越久（实测 254 个候选时最坏超过 2 分钟），
  期间界面和播放都会卡住；现在无论有多少候选，总耗时不超出既定上限。
- 修复同时安装两份副本时，「另一份在哪」的提示永远不出现的问题。
- 修复诊断日志在首次写入失败后永久静默的问题。
- 修复设备搜索在开机多周后可能返回空结果的问题。

**English**

### Fixed

- Fixed long freezes when scanning a busy network with many candidate devices.
  The scan used to scale with the candidate count (worst case over two minutes at
  254 candidates), blocking the interface and playback; total time is now capped.
- Fixed the "where is the other copy" hint never appearing when two copies are
  installed side by side.
- Fixed diagnostic logging going permanently silent after one failed write.
- Fixed device discovery returning nothing after the machine has been running for
  several weeks.

## [1.5.17] - 2026-10-17

**中文**

### 修复

- 修复采集设备采样率低于 44100 Hz 时的音质异常。此前 16 kHz、22.05 kHz、
  32 kHz、8 kHz 等设备（蓝牙免提模式、低端 USB 声卡、部分虚拟声卡）会读到
  无效数据，表现为高频失真。

- 上一版音质提升的实际幅度更大：按实际播放条件（分块送入）测量，
  19.9 kHz 处信噪比从 27.6 dB 提升到 41.7 dB。

**English**

### Fixed

- Fixed distorted audio when the capture device runs below 44100 Hz. Devices at
  16 kHz, 22.05 kHz, 32 kHz or 8 kHz (Bluetooth hands-free mode, low-end USB
  audio, some virtual devices) could pick up invalid data, heard as high-frequency
  distortion.

- The previous release improved audio more than stated: measured under real
  playback conditions (chunked input), signal-to-noise at 19.9 kHz rose from
  27.6 dB to 41.7 dB.

## [1.5.16] - 2026-10-17

**中文**

### 修复

- 修复音质随采集回调帧数变化的问题。此前同一段音频，换一个回调帧数就可能
  产生 10% 量级的样点差异，表现为高频失真和电平起伏；现在任何帧数下的结果
  完全一致，19.9 kHz 处的信噪比也从 39.5 dB 提升到 41.7 dB。

**English**

### Fixed

- Fixed audio quality varying with the capture callback size. The same input could
  differ by as much as 10% between callback sizes, causing high-frequency
  distortion and level fluctuation. Output is now identical at any callback size,
  and signal-to-noise at 19.9 kHz improved from 39.5 dB to 41.7 dB.

## [1.5.15] - 2026-10-17

**中文**

### 修复

- 修复注销或关机时没有把默认播放设备切回去的问题。此前这类退出后，
  下次开机电脑可能没有声音（音频仍送往虚拟声卡）。

**English**

### Fixed

- Fixed the default playback device not being restored on sign-out or shutdown.
  After such an exit the computer could come back silent, with audio still routed
  to the virtual cable.

## [1.5.14] - 2026-10-17

**中文**

### 修复

- 修复设备短暂连上又被断开后，重连间隔固定在 5 秒、反复重试的问题。
  此前一旦出现这种情况，程序会一直重连但始终连不上，直到设备自己释放会话
  （实测约需 90 秒）。现在会逐步拉长重试间隔，让设备有机会恢复。

**English**

### Fixed

- Fixed the reconnect loop getting stuck at a fixed 5-second interval after the
  device accepted a session and then dropped it. The app used to retry forever
  without ever succeeding until the device released the session on its own
  (about 90 seconds in testing). Retries now back off progressively.

## [1.5.13] - 2026-10-17

**中文**

### 修复

- 修复界面文字转换时的缓冲区越界写入。每次刷新菜单、提示或弹窗都会多写 2 字节，
  可能破坏相邻内存，表现为难以复现的随机异常。
- 修复切换采集设备与重连同时发生时，读取设备名可能访问已释放内存的问题。
- 修复配置文件里的音量和延迟超出范围时，菜单显示与实际不符的问题。

**English**

### Fixed

- Fixed an out-of-bounds write when converting interface strings. Every menu refresh,
  tooltip or dialog wrote 2 bytes past the buffer, potentially corrupting adjacent
  memory and causing intermittent, hard-to-reproduce faults.
- Fixed a use-after-free when the capture device was changed while reconnecting.
- Fixed the menu showing an out-of-range volume or latency value that did not match
  what was actually applied.

## [1.5.12] - 2026-10-17

**中文**

### 修改

- 延迟档位调整为 130 / 150 / 200 / 250 / 300 ms，250 ms 标为推荐值。
- 延迟滑块改为 100 – 300 ms 无极调节。
- 音量档位调整为 静音 / 30% / 50% / 70% / 100%。

**English**

### Changed

- Latency presets are now 130 / 150 / 200 / 250 / 300 ms, with 250 ms marked as recommended.
- The latency slider now adjusts freely from 100 to 300 ms.
- Volume presets are now Mute / 30% / 50% / 70% / 100%.

## [1.5.11] - 2026-10-17

**中文**

### 修复

- 修复装了虚拟声卡时，播放会周期性卡顿、断开并切回电脑扬声器的问题。
  启用「无声音时待机」时尤其明显 —— 每几秒断一次。
- 修复窗口被关闭时（任务管理器结束任务、或关机）程序不退出、
  且音频设备未还原的问题。

**English**

### Fixed

- Fixed periodic dropouts when a virtual audio cable is installed: playback
  could cut out and fall back to the PC speakers every few seconds.
- Fixed the app not exiting when its window was closed, leaving the audio
  device in a switched state.

## [1.5.10] - 2026-10-17

**中文**

### 修复

- 修复切换延迟档位后音量被重置的问题。掉线重连、从待机唤醒时同样会重置，
  一并修好。

**English**

### Fixed

- Fixed the volume being reset after changing the latency preset, after a
  reconnect, or when waking from standby.

## [1.5.9] - 2026-10-17

**中文**

### 修改

- 延迟档位调整为 105 / 110 / 120 / 150 / 200 ms，默认 200 ms。
- 滑块范围调整为 100 – 250 ms。
- 档位评语跟随调整（可能爆音 / 偶有爆音 / 稳定 / 推荐）。

**English**

### Changed

- Latency presets are now 105 / 110 / 120 / 150 / 200 ms, default 200 ms.
- Slider range is now 100 - 250 ms.
- Preset descriptions updated accordingly.

## [1.5.8] - 2026-10-17

**中文**

### 修复

- 修复低延迟档位（100 ~ 150ms）下接收端缓冲不足导致的爆音。
  设备此前被允许用比设定值更浅的缓冲播放，现在下限与设定的延迟一致。

**English**

### Fixed

- Fixed crackling at low latency settings (100 - 150 ms): the receiver could
  previously buffer less than the configured latency.

## [1.5.7] - 2026-10-17

**中文**

### 修复

- 修复启动后设备音量不跟随设置的问题 —— 此前每次启动都会以最大音量播放，
  只有在菜单里手动调一次才生效。

**English**

### Fixed

- Fixed the device volume not following your setting after a restart: playback
  started at full volume unless the volume was changed from the menu.

## [1.5.6] - 2026-10-17

**中文**

### 修改

- 音频数据发送得更密集（间隔从中位约 20ms 缩到约 4ms），用于改善
  低延迟档位下的播放稳定性。

**English**

### Changed

- Audio packets are now sent more evenly (median interval from ~20 ms down
  to ~4 ms), improving stability at low latency settings.

## [1.5.5] - 2026-10-17

**中文**

### 修改

- 延迟滑块的下限从 120ms 放宽到 60ms，便于在低延迟下试验；
  菜单里的档位（150 / 200 / 250 / 300ms）保持不变。

**English**

### Changed

- Lowered the latency slider minimum from 120 ms to 60 ms for
  experimentation. The presets in the menu are unchanged.

## [1.5.4] - 2026-10-17

**中文**

### 修复

- 从菜单里选定的延迟档位现在会被记住，重启后不再被改回默认值。
- 已有一个程序在运行时，再次打开弹出的提示会跟随界面语言；
  此前在中文界面下仍显示英文。

**English**

### Fixed

- The latency preset you pick from the menu is now remembered across restarts.
- The "already running" message now follows the interface language.

## [1.5.3] - 2026-10-17

**中文**

### 修改

- 播放时音频发送的节奏更均匀，有助于减少低延迟档位下的偶发卡顿。
  播放结束后自动恢复系统默认设置，空闲时不占额外开销。

**English**

### Changed

- Smoother audio pacing while streaming, which helps reduce occasional
  glitches at low latency settings. Restored automatically when playback stops.

## [1.5.2] - 2026-10-17

**中文**

### 修复

- 修复长时间播放时偶发的声音卡顿（爆音）。
  原因是连接建立期间采集已经开始缓冲，导致本地缓冲长期接近满仓，
  只剩很少余量；任何一次网络抖动都会把它顶出去。

**English**

### Fixed

- Fixed occasional audio glitches during long playback. Audio captured while
  the connection was still being established filled the local buffer, leaving
  almost no headroom for network jitter.

## [1.5.1] - 2026-10-17

**中文**

### 修复

- 修复开机自动启动时弹出一个黑色命令行窗口的问题。
  那个窗口关不掉也等不到，关掉它程序就会退出 —— 现在自启动完全静默。

**English**

### Fixed

- Fixed a stray console window appearing when the app starts at login.
  Closing that window would also close the app; startup is now silent.

## [1.5.0] - 2026-10-16

**中文**

### 修改

- 点击「关于」等菜单项时不再播放系统提示音。
  信息类和提问类的弹窗去掉了图标（Windows 下图标与提示音是绑定的），
  只有真正需要提醒的「连接诊断」警告仍保留提示音。

**English**

### Changed

- Menu dialogs no longer play the system notification sound, except the
  connection-check warning where it is still useful.

## [1.4.9] - 2026-10-16

**中文**

### 修复

- 修复点击托盘菜单里的「关于」「连接诊断」等项时，声音会中断的问题。
  滑块窗口（延迟 / 音量 / 音质 / 待机时长）同样受影响，一并修好。

- **v1.4.8 没有真正修好这个问题** —— 那个版本的改动没能生效，请升级到本版。

**English**

### Fixed

- Fixed audio dropping out when opening About, Connection check, or any
  slider window from the tray menu.

- **v1.4.8 did not actually fix this** - please update to this version.

## [1.4.8] - 2026-10-16

**中文**

### 修复

- 修复点击托盘菜单里的「关于」「连接诊断」等项时，声音会短暂中断的问题。
  滑块窗口（延迟 / 音量 / 音质 / 待机时长）同样受影响，一并修好。

**English**

### Fixed

- Fixed audio briefly dropping out when opening About, Connection check,
  or any slider window from the tray menu.

## [1.4.6] - 2026-10-16

**中文**

### 修复

- 修复切换成英文后，托盘菜单里仍有部分文字保持中文的问题（顶部状态行、「音质」、
  「无声音时待机」、设备列表里的「(未命名设备)」等）。

**English**

### Fixed

- Fixed parts of the tray menu staying in Chinese after switching to English
  (the status line at the top, Quality, Standby when silent, and "(unnamed device)"
  in the device list).

## [1.4.5] - 2026-10-16

**中文**

### 修改

- 系统通知改用本程序自己的图标，不再显示成灰色的默认图标。
- 「更多设置」里「语言」移到「日志」上方。

**English**

### Changed

- System notifications now use the app's own icon instead of a grey default.
- Moved Language above Logs in More settings.

## [1.4.4] - 2026-10-16

**中文**

### 修改

- 「关于」弹窗、连接诊断弹窗、授权提示等界面文案接入多语言。
- 托盘菜单和滑块窗口里的档位名（延迟 / 音质 / 待机时长）跟随界面语言。
- 「关于」弹窗标题用英文。

**English**

### Changed

- Translated the About dialog, the connection-check dialogs, and the
  admin-prompt text.
- Preset names in the tray menu and slider windows (latency / quality /
  standby) now follow the interface language.
- The About dialog title is now in English.

## [1.4.3] - 2026-10-16

### Added

- 界面支持中文与英文。首次运行时可选择，之后可在「更多设置 › 语言」里随时切换。
- README 提供中英双语版本，顶部可互相切换。

### Changed

- 「高级设置」改名为「更多设置」。
- 「设备」菜单里直接列出扫到的设备，不再需要多点一层。

## [1.4.2] - 2026-10-16

### Changed

- 「高级设置」里的「登录时打开」改回「开机自启」。

## [1.4.1] - 2026-10-16

### Changed

- 「连接诊断」「无声音时待机」「静音本机输出」「登录时打开」「日志」收进「高级设置」。
- 「关于」不再直接跳转网页：点开先看版本信息，有新版本时才提示，并可直接前往下载。
- 菜单用词统一为系统设置的习惯说法（原来「修复连接问题（需要管理员权限）」
  「连接时静音电脑扬声器」这类句子过长）。

## [1.4.0] - 2026-10-16

### Changed

- 托盘菜单里的「选择设备」「隐藏设备」「采集设备」合并为一项「设备」，
  一级菜单更短。三者在程序里都是设一次就不用再动的低频操作，
  收进二级不影响日常使用。

## [1.3.3] - 2026-10-16

### Fixed

- 移除 1.3.2 中遗留的一行调试输出。

## [1.3.2] - 2026-10-16

### Fixed

- 修复虚拟声卡模式下指定了采集设备时听不到声音的问题。该模式下声音已被送到虚拟声卡，
  此时应始终采集它，而不是用户指定的那个端点。
- 修复程序被强制结束时电脑扬声器可能停留在静音状态的问题。
- 命令行模式不再绕过单实例限制，避免两个实例争抢同一台设备。

### Changed

- 说明文档跟进当前功能与延迟档位范围。

## [1.3.1] - 2026-10-16

### Fixed

- 修复覆盖安装后网络放行规则没有配置成功的问题。此前升级时会清除原有规则却加不回新的，
  导致连不上、并且每次打开都提示未被防火墙放行。

## [1.3.0] - 2026-10-16

### Added

- 连接时自动静音电脑自己的扬声器，断开时恢复。可在托盘菜单里关闭。
  此前电脑接了音箱的话，会和 AirPlay 设备同时出声。
  （若声音已被送到虚拟声卡、电脑本来就听不到，则不做这个动作。）
- 托盘菜单新增「隐藏设备」：可以把不想看到的设备从「选择设备」列表里去掉，
  随时从同一处放回来。
- 托盘菜单新增「采集设备」：可以指定从哪一个输出端点采声音，
  默认跟随系统默认输出设备。

### Changed

- 延迟档位改为 150ms（低延迟）/ 200ms（较平衡）/ 250ms（推荐）/ 300ms（更稳）。
## [1.2.61] - 2026-10-16

### Changed

- 升级后延迟若低于 250ms 会自动调整为 250ms，无需手动设置。
  低于该值时接收端缓冲区不足，会出现爆音（延迟越低越明显）。仍可在菜单里改回任意值。

## [1.2.60] - 2026-10-16

### Fixed

- 修复机器上存在多份程序时，只有其中一份能用的问题：网络放行设置此前会被拥有它的那一份独占，
  另一份每次打开都提示未被放行、并且连不上，反复点修复也没用。现在各份都能正常工作。
- 清理仍然只针对指向已删除文件的失效设置，不会影响正在使用的那些。

## [1.2.59] - 2026-10-16

### Changed

- 延迟档位调整：150ms / 200ms / 250ms（推荐）/ 300ms，默认 250ms，可调范围 120–400ms。
  低于 250ms 时接收端缓冲区不足以吸收抖动，会出现爆音（延迟越低越明显）。

### Fixed

- 修复延迟偏低时的爆音：此前默认 150ms 且最低可到 120ms，均在可靠范围之外。

## [1.2.58] - 2026-10-16

### Fixed

- 修复升级时不再沿用原先的安装位置、而是强制装到默认目录的问题。
  此前如果程序装在别的位置，升级后会出现两份并存，导致网络放行设置互相冲突，
  表现为连不上、并且每次打开都提示未被防火墙放行。

## [1.2.57] - 2026-10-16

### Fixed

- 修复安装后网络放行规则没有自动配置的问题。此前如果程序正在运行，安装的最后一步
  会被当成重复启动而退出，导致装完仍然连不上、并且每次打开都提示未被防火墙放行。

## [1.2.56] - 2026-10-16

### Fixed

- 修复旧版本正在运行时的升级：此前可能因旧实例未被结束而跳过覆盖程序文件，
  表现为「装了新版，打开还是旧版」。

## [1.2.55] - 2026-10-16

### Fixed

- 修复安装时可能装到上次的目录、而原位置的文件没被更新的问题（已装了旧版本的机器会表现为
  「升级后还是老样子」）。现在始终安装到默认位置。

## [1.2.54] - 2026-10-16

### Fixed

- 修复安装程序在旧版本仍在运行时会卡住的问题。此前会停在「请关闭 AirPlay Bridge」提示上，
  点了确定也过不去，导致装到一半中断、网络放行规则没配上，装完连不上并且每次启动都提示。
- 放行设置被另一个副本占用时，提示里直接给出那个文件的位置，而不是只说「建议只保留一份」。

### Removed

- 停止发布免安装版，只提供安装版。
  系统集成（网络放行、开机自启）按 exe 完整路径记录，两份副本会互相顶掉对方的设置，
  谁点一次修复就把对方顶掉，两份轮流提示、永远修不好。

## [1.2.53] - 2026-10-16

### Added

- 日志新增「采集电平」：每 5 秒记录一次采集到的最大峰值，用于定位杂音、爆音与误判静音。

## [1.2.52] - 2026-10-16

### Fixed

- 修复音频丢帧记录在未连接时误报的问题（会刷出「每 5 秒丢 4 秒音频」这种无意义警报）。
- 安装版和免安装版同时存在时，会说明放行设置被另一份占用，而不是只说「未被放行」。

## [1.2.51] - 2026-10-16

### Added

- 日志会记录音频链路的关键指标（采样率、丢帧、削波），便于定位杂音与爆音。

## [1.2.50] - 2026-10-16

### Changed

- 安装版在安装过程中就把网络放行配好，装完即可使用，不需要再手动点一次。

## [1.2.49] - 2026-10-16

### Added

- 提供安装版。装到固定位置后，以后升级不需要重新配置网络放行和开机自启。
- 卸载时会自动清理留在系统里的网络放行设置、启动项。

### Note

- 免安装版仍然提供，适合放 U 盘或临时使用。

## [1.2.48] - 2026-10-16

### Changed

- 未安装虚拟声卡时的提示改用更准确的说法：系统声音仍会送往电脑的输出设备。

## [1.2.47] - 2026-10-16

### Changed

- 静音自动待机的滑块改为 0 – 20 秒无级调节，拖到 0 即关闭该功能。
- 默认时长由 10 秒改为 5 秒。

## [1.2.46] - 2026-10-16

### Fixed

- 修复安静但有声音的内容（例如球赛解说停顿时的现场环境声）被误判成静音、
  导致频繁断连的问题。

## [1.2.45] - 2026-10-16

### Changed

- 静音自动待机的档位改为 5 / 10 / 15 / 20 秒，滑块范围同步放宽到 5–20 秒。
  默认时长由 5 秒改为 10 秒（此前保存过设置的不受影响）。

## [1.2.44] - 2026-10-16

### Changed

- 启动后立即连接上次用过的音箱。此前首次运行时需要等待数秒才开始连接。

### Added

- 首次运行时会询问是否开机自动启动。
- 首次运行没找到音箱时会给出提示，说明需要检查什么。

## [1.2.43] - 2026-10-16

### Fixed

- 修复托盘图标与菜单状态不一致的问题。此前连接中断后图标仍显示为已连接，
  菜单里却是未连接。

## [1.2.42] - 2026-10-16

### Fixed

- 修复更换程序存放位置或重命名后「开机自启」失效的问题。此前开机不会
  自动启动，菜单里却仍显示为已开启。

### Added

- 启动时会记录「开机自启」的实际状态，便于确认是否已启用。

## [1.2.41] - 2026-10-15

### Fixed

- 统一了两处网络放行检查的口径，避免同一个问题出现两种结论。

## [1.2.40] - 2026-10-15

### Fixed

- 修复放行检查可能误判、以及重连间隔不再逐次拉长的问题。

### Changed

- 去掉一轮多余的设备扫描，重连时不再做无用功。

## [1.2.39] - 2026-10-15

### Fixed

- 启动检查不再把正在使用的网络放行设置误判为遗留配置；重复的设置会被
  合并为一条，不再越积越多。

## [1.2.38] - 2026-10-15

### Added

- 启动时检测遗留的旧网络放行设置，并可就地清理，避免系统里堆积无效配置。

## [1.2.37] - 2026-10-15

### Added

- 启动时会检查网络放行是否有效，失效则直接提示并可就地修复。
  更换文件位置或重命名后不会再用到旧的放行设置。

## [1.2.36] - 2026-10-15

### Fixed

- 修复下载新版本后「修复连接问题」提示已配置、程序却仍连不上的问题。
  更换文件位置或重命名后，旧设置不再被误认为仍然有效。

## [1.2.35] - 2026-10-15

### Added

- 托盘菜单新增「检查更新」，可直接查看是否有新版本并前往下载。

### Fixed

- 修正「关于」里显示的版本号。

## [1.2.34] - 2026-10-15

### Added

- 启动时检查是否已有一个 AirPlay Bridge 在运行。已有的话会提示并退出，
  避免两个实例互相打断声音。

## [1.2.33] - 2026-10-15

### Added

- 托盘菜单新增「关于」，显示当前版本号，点击可打开项目主页。

## [1.2.32] - 2026-10-15

### Fixed

- 修复「修复连接问题」在某些系统上执行失败的问题。

## [1.2.31] - 2026-10-15

### Fixed

- 「修复连接问题」现在始终显示在托盘菜单里。此前它只在检测到缺少
  放行规则时才出现，导致刚装好或已经配好的用户完全看不到这个入口。

## [1.2.30] - 2026-10-15

### Added

- 托盘菜单新增「修复连接问题」。一直显示「连接中」时，点它一次即可自动
  完成网络放行，不需要手动操作。

## [1.2.29] - 2026-10-15

### Added

- 一直显示「连接中」时，日志会说明可能的原因和排查方法。
  此前只有一句「连接失败」，无法判断问题出在哪。

## [1.2.28] - 2026-10-15

### Fixed

- 连接失败后的重试间隔不再始终停留在几秒。此前会每 10 秒不停重试，
  接收端持续拒绝而无法恢复；现在重试间隔会逐步拉长，最长 60 秒。

## [1.2.27] - 2026-10-15

### Fixed

- 修复一次连接失败后程序失去响应的问题：托盘菜单不再反应、
  状态一直停在「连接中」，只能重启程序。

## [1.2.26] - 2026-10-15

### Fixed

- 重连时不再每次都重新扫描局域网设备，改为先直连上次用过的设备。
  连接不顺畅时，托盘菜单不再反复卡顿。

## [1.2.25] - 2026-10-15

### Added

- 卡顿会被记录进日志：界面一旦超过约 1 秒没响应，日志会写明卡了多久、
  当时正在做什么。

### Changed

- 反复重连时不再每次都重新扫描局域网设备（30 秒内复用上次结果）。

## [1.2.24] - 2026-10-15

### Changed

- 主循环处理网络事件的最长等待由 50ms 降到 10ms。连接不顺畅时，
  托盘菜单的响应会更快。

## [1.2.23] - 2026-10-15

### Fixed

- 连接失败过一次之后，之后每次连接都会在几秒后被程序自己拆掉，
  表现为一直显示「连接中」而永远连不上 —— 重启设备也没有用。

## [1.2.22] - 2026-10-15

### Fixed

- 点开托盘菜单之后菜单可能失去响应，此后点托盘图标也没有任何反应。
  菜单打开期间用于维持音频的心跳会阻塞菜单自身的消息处理，
  在连接不顺畅时尤其容易触发。

## [1.2.21] - 2026-10-15

### Changed

- 「静音自动待机」的时限改为 5 / 6 / 8 / 10 秒四个档位，另加一个 5–10 秒的
  无极滑块（每 0.5 秒一档）。默认 5 秒。
- 原来的 0 / 1 / 3 秒档位取消 —— 太短，换歌和安静段落会被误判成静音。

## [1.2.20] - 2026-10-15

### Changed

- 「静音自动待机」改为二级菜单：可选 0 / 1 / 3 / 5 / 8 / 10 秒，或关闭。
  默认 1 秒，改动立即生效。

## [1.2.19] - 2026-10-15

### Fixed

- 待机状态下手动点「连接」之后，如果连接真的断掉，不会再自动重连。
  现在只要开始建立连接就会正确退出待机状态。

## [1.2.18] - 2026-10-15

### Fixed

- 静音待机进入后约 5 秒又被自动连回来，设备屏幕反复亮灭。
  现在待机期间不会再被掉线重连逻辑接管。

## [1.2.17] - 2026-10-15

### Added

- 静音自动待机：连续 20 秒没有声音，就断开与设备的连接（设备屏幕随之熄灭）；
  一旦检测到声音立刻自动重连。托盘菜单里可以关闭。

## [1.2.16] - 2026-10-15

### Changed

- 延迟的调节滑块范围收窄到 120–150ms，与预设档位一致。
- 延迟档位的评价文案改为「最低延迟 / 推荐 / 更稳」。

## [1.2.15] - 2026-10-15

### Changed

- 延迟的调节滑块范围由 60–1000ms 收窄到 60–300ms。120–150ms 这一段现在占去
  滑块大部分行程，微调精度明显提高。
- 延迟的档位评价分段随之调整。

### Fixed

- 配置里存着超出滑块范围的值时，打开调节窗口会被重置为最小值。

## [1.2.14] - 2026-10-15

### Changed

- 延迟的预设档位由 60–600ms 收窄到 120–150ms（120 / 130 / 140 / 150）。
  需要更大值的仍可用「自定义」滑块。

## [1.2.13] - 2026-10-15

### Fixed

- 打开托盘菜单时声音会中断。菜单弹出期间主循环被系统的菜单循环占用，
  音频数据送不出去，接收端因此断流。现在菜单打开期间继续正常推流。

## [1.2.12] - 2026-10-15

### Fixed

- 程序的设备标识此前是写死的，同一账号下的多台电脑在接收端看来是同一台设备，
  同时使用时互相顶掉。现在每台机器首次运行生成各自的标识。

## [1.2.11] - 2026-10-15

### Fixed

- 调节窗口的「取消」和「应用」两个按钮宽度计算有误，彼此重叠。
  现在等宽排列，中间留出正常间距。

## [1.2.10] - 2026-10-15

### Changed

- 延迟、音量、音质的调节窗口重做：跟随系统深浅色，当前档位评价用主色标出，
  滑块配色与托盘图标一致。

## [1.2.9] - 2026-10-15

### Changed

- 托盘的小尺寸图标改用简化处理。原图的网布纹理在缩到 16–24px 时会平均成
  一团发闷的橘色，现在这部分单独提纯，颜色更干净、边缘更利落。
  32px 及以上仍保留原始细节。

## [1.2.8] - 2026-10-15

### Added

- 托盘菜单跟随系统深浅色主题。深色模式下菜单为深色，浅色模式下保持原样。

## [1.2.7] - 2026-10-15

### Fixed

- 延迟、音量、音质的子菜单里，用滑块调出来的值不会选中任何一项。
  现在该值不属于任何预设档位时，勾打在「自定义」上。

## [1.2.6] - 2026-10-15

### Fixed

- 系统显示缩放不是 100% 时，托盘菜单、托盘图标和滑块窗口会被系统整体放大，
  显示发虚；菜单在屏幕底部还会被截掉一行。现在按原生分辨率渲染。

## [1.2.5] - 2026-10-15

### Fixed

- 图标四周的透明留白此前未生效，1.2.4 中显示的仍为旧图标。

## [1.2.4] - 2026-10-15

### Changed

- 图标四周的透明留白由约 11% 减少到 1.5%，图标在同尺寸下显示得更大。

## [1.2.3] - 2026-10-15

### Changed

- 延迟、音量、音质、选择设备恢复为从主菜单展开的子菜单。
  此前改为点击后弹出独立菜单，主菜单会消失，展开时位置也发生跳变。

## [1.2.2] - 2026-10-15

### Changed

- 延迟、音量、音质、选择设备四项改为点击后才展开，不再在鼠标经过时自动展开。
- 四项右侧的展开提示改为与其余菜单文字对齐的样式。

## [1.2.1] - 2026-10-14

### Changed

- 延迟、音量、音质改为子菜单，与「选择设备」一致。
  菜单项右侧会显示展开箭头，此前这三项没有该提示，
  用户不易看出可以展开。

## [1.2.0] - 2026-10-14

### Changed

- 设备列表在设备名称后显示局域网 IP，便于区分同型号设备。

## [1.1.9] - 2026-10-14

### Changed

- 设备列表只显示设备名称，不再附带型号标识与协议版本。
  这些信息改为写入日志，需要时可在日志中查看。

## [1.1.8] - 2026-10-14

### Changed

- 设备选择改为子菜单：「选择设备」展开后直接列出已发现的设备，
  当前连接的设备带勾选标记。「重新扫描」移到该子菜单内。
- 移除主菜单中重复的「重新扫描设备」项。

### Fixed

- 此前选择设备时弹出的是独立菜单窗口，而非从主菜单展开的子菜单。

## [1.1.7] - 2026-10-14

### Fixed

- 「重新扫描设备」此前仅在找到两台以上设备时显示设备列表；
  只找到一台会直接连接，一台都没找到则没有任何提示，
  菜单直接关闭。
- 现在无论找到几台都会显示设备列表，需要选择后才发起连接。
  未找到设备时列表中给出排查提示。

### Added

- 扫描期间显示提示，此前扫描耗时一两秒且界面无任何反馈。

## [1.1.6] - 2026-10-14

### Changed

- 左键单击托盘图标同样打开菜单（此前仅响应右键）。
  托盘图标是程序唯一的入口，只认右键会让习惯左键的用户
  以为程序没有响应。

## [1.1.5] - 2026-10-14

### Changed

- 音质最低档由「关闭」改名为「快速」。该档并非不做转换，
  而是采用更省 CPU 的算法；原名称容易被误解为关闭音频输出。
- 档位划分按实测数据调整：快速 / 标准 / 高 / 极高 / 至臻

## [1.1.4] - 2026-10-14

### Changed

- 音质改用档位名显示（关闭 / 标准 / 高 / 极高 / 至臻），不再显示百分比
- 音质菜单的预设档位与滑块使用同一套名称

## [1.1.3] - 2026-10-14

### Changed

- 音质从 4 个固定档改为 0-100 连续可调。0 为关闭（交给系统默认转换），
  1-100 映射到内部滤波器的抽头数 4-32。
- 音质在主菜单中显示为百分比。
- 音质菜单项位置调整到延迟、音量之后。

### Fixed

- 旧版配置中的音质档位（0-3）会被自动换算为新的百分比，
  不会把原来的最高档误判为 3%。

## [1.1.2] - 2026-10-14

### Changed

- 音质菜单项位置移到延迟、音量之后。
- 音质改为子菜单，与延迟、音量保持一致的交互。

## [1.1.1] - 2026-10-14

### Added

- 日志超过 30 天未写入时自动清除。
- 启动时在日志中记录已加载的设置（音量、延迟、音质、设备），
  便于确认设置是否被正确记住。

## [1.1.0] - 2026-10-14

### Added

- 音质档位。可选择重采样质量，改善高频段的清晰度。

### Fixed

- 高频段（15 kHz 以上）的音频失真。原先使用的线性插值在 15 kHz 处
  信噪比仅 14 dB，现改为窗函数插值，提升至约 39 dB。

## [1.0.1] - 2026-10-14

### Changed

- 发布包改为单个可执行文件，不再需要解压。
- 音频设备诊断与默认设备切换功能并入主程序，不再需要单独的工具。

### Fixed

- 命令行参数此前被忽略，现已可用（`--list`、`--last`、`--install`、
  `--uninstall`、`--audio-devices`、`--set-default`）。

## [1.0.0] - 2026-10-14

首个版本。

### Added

- 将 Windows 系统声音串流到 AirPlay 2 设备（HomePod、Apple TV）。
- 自动发现局域网内的 AirPlay 设备。
- 接管模式：配合虚拟声卡，电脑自身不发声，声音只从 HomePod 输出。
  连接时自动切换默认播放设备，退出时切回；程序异常退出后下次启动自动恢复。
- 断线自动重连，按设备标识记忆目标设备。
- 延迟可调（60-1000 ms）。
- 音量可调。
- 开机自启。
- 单文件运行，配置存放于 `%LOCALAPPDATA%\AirPlayBridge\`。
