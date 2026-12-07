# 外部审查整改报告（2026-11-28 起，最新 v1.5.117）

## 范围

外部审查报告 19 条发现 + 6 条性能优化 + 5 条测试缺口，逐条核对后：
11 条成立、5 条部分成立、3 条误报。本报告记录实际改动与验证结果。

## v1.5.117 持续循环第七十二轮：批量 5 项（诊断指向与文档引导）

| # | 项 | 说明 |
|---|---|---|
| 1 | `--console` 打印日志路径 | 那条路上没有托盘、也没有「更多设置 › 日志」入口 |
| 2 | `--list` 空结果指向 `--audio-devices` | 网段通但本机没有可用端点时，这条命令能直接回答 |
| 3 | README 中英「一直连接中」补日志引导 | 写明「握手失败: <原因>」这行，贴它比描述现象快 |
| 4 | README 补档位括号说明 | 菜单里档位带「250ms（推荐）」这类注释，表格只有数字，说明一句避免对不上 |
| 5 | DEVELOPMENT 补本机标识说明 | 启动日志里的 `本机标识 xxxxxxxx` 是接收端区分设备的依据 |
## v1.5.116 持续循环第七十一轮：批量 5 项

| # | 项 | 说明 |
|---|---|---|
| 1 | `check_docs` 第 40 项：安装器源文件 | `[Files]` 里列的文件必须存在（打包阶段才失败代价太高）；CI 现场产物与通配路径跳过 |
| 2 | `check_docs` 第 41 项：README 图片 | 顶部那张 `preview_connected.png` 改名/删除后 GitHub 上是破图，而 CI 不报错 |
| 3 | 启动日志补本机标识 | 「已加载设置」加 `本机标识 xxxxxxxx` |
| 4 | `--list` 补本机标识 | 贴扫描结果时同时能看到「接收端眼里的我们是谁」 |
| 5 | `--audio-devices` 补本机标识 | 同上；两台电脑互相顶掉时对比这一行即可判断是同一身份还是两个 |
## v1.5.115 持续循环第七十轮：批量 5 项（含一次外部调研）

| # | 项 | 说明 |
|---|---|---|
| 1 | `check_docs` 第 39 项：参数文档覆盖（反向） | 上一条防「文档写了没实现」，这条防「实现了没文档」；内部提权入口走白名单 |
| 2 | D16 补外部参照 | 按「拿不准就调研」查了 shairport-sync：其 `BUFFER_FRAMES` 默认 1024、`resend_request_number` 会对同一个包**多次**请求重发 —— 支持「窗口宜宽不宜窄」；同时写明两者语义不同（它是播放缓冲帧、我们是重传缓存包），不做直接类比 |
| 3 | `--volume` 文档澄清 | 代码只写配置、不动当前会话；文档原写「直设音量百分比」，容易被理解成立即生效 |
| 4 | PITFALLS 自查清单加一条 | 文档类改动（参数/档位/默认值/菜单路径/日志字段）必须跑 `check_docs`，并列出它能拦什么 —— `--host` 就是这样被抓到的 |
| 5 | 顺带修 D16 里的字符丢失 | `backlog_` 曾被写成 `acklog_`（写入时的编码事故），已订正 |
## v1.5.114 持续循环第六十九轮：批量 5 项（含一个自己引入的问题）

| # | 项 | 说明 |
|---|---|---|
| 1 | **修复**：`--host` 不存在 | 1.5.112 的 `--list` 提示写了「可用 --host <地址> 直连」，而源码从未解析它 —— 用户照做只是「跟着 '-' 被忽略、地址恰好落进位置参数」才显得能用。现补成正式参数（位置参数仍兼容） |
| 2 | `check_docs` 第 38 项：文档参数对齐 | 把文档里讲本程序的 `--xxx` 逐个到源码找字面量。实现时先误报 8 条（cmake/git 参数），收紧到「行首就是 airplay_bridge 命令」后归零；负向验证：把 `--host` 改名 → FAIL → 还原通过 |
| 3 | DEVELOPMENT 补返回码表 | 一次性命令的 0/1 含义 + 「`--list` 没扫到设备也算 0」，供脚本使用 |
| 4 | `--audio-devices` 默认设备说明 | 说明「未指定采集端点时采的就是这里的默认输出端点」 |
| 5 | DEVELOPMENT 记扫描预算差异 | `--list` 3000 ms、托盘 2500 ms —— 写明为什么不同，防止以后被「顺手统一」 |
## v1.5.113 持续循环第六十八轮：批量 5 项

| # | 项 | 说明 |
|---|---|---|
| 1 | `check_docs` 第 36 项：安装器 AppId | 把 GUID 写成常量比对 —— 它看起来像占位符，最容易被「顺手清理」，改了会让控制面板出现两条安装项、旧条目卸不掉 |
| 2 | `--audio-devices` 虚拟声卡段 | 按名字匹配（不尝试切换，诊断命令不能动用户默认设备）报「已检测到 / 未检测到虚拟输出端点」，直接回答「为什么电脑和音箱同时出声」 |
| 3 | WORKFLOW 去掉硬编码行号 | 「上游源码第 490 行」会随上游更新漂移，改为记函数名/附近代码 |
| 4 | README 待机默认加粗 | 表格里只有延迟标了默认值，待机默认 5 秒也标上（中英同步） |
| 5 | `check_docs` 第 37 项：发布说明分组白名单 | 只允许 新增/修改/修复/Added/Changed/Fixed；负向验证：把「修改」改成「优化」→ FAIL → 还原通过 |
## v1.5.112 持续循环第六十七轮：批量 5 项

| # | 项 | 说明 |
|---|---|---|
| 1 | 扫描耗时进日志 | 「重新扫描」会让界面顿一下；日志现在写明「扫描完成：耗时 N ms，发现 M 台（过滤后 K 台）」 |
| 2 | `--list` 补直连提示 | 扫到了却连不上时，下一步是 `--host <地址>` 直连（跳过扫描），把两条诊断路径接上 |
| 3 | README 中英「没声音」章节 | 补一段：会话摘要里的丢帧/见底指向电脑侧、削波指向系统混音、最低水位长期贴 0 说明缓冲偏紧 |
| 4 | DEVELOPMENT 摘要字段表 | 把六个字段的含义与「指向哪一侧」列成表，用户贴日志时双方能对同一套说法 |
| 5 | `check_docs` 第 35 项：README 菜单路径 | 抓「A › B」路径逐段核对是否存在于源码，防菜单改名后文档指错位置（已覆盖「更多设置 › 连接诊断」） |
## v1.5.111 持续循环第六十六轮：批量 5 项

| # | 项 | 说明 |
|---|---|---|
| 1 | `--console` 打印会话摘要 | 命令行模式没有托盘、用户也不会去翻 `%LOCALAPPDATA%` 下的日志；摘要同时打到 stdout |
| 2 | `--list` 报扫描耗时 | 「扫描很慢」时，先要区分慢在扫描还是慢在握手 |
| 3 | `check_docs` 第 34 项：README 范围一致 | 解析 README 表格第三列「100–300」「0–100」与 `showLatencyDialog`/`showVolumeDialog` 的 `spec.minValue/maxValue` 比对；待机档位（`kStandbyLevels` ÷10）也比对。负向验证：删掉 README 里的 120 秒档 → FAIL → 还原通过（顺带修了 `秒` 单位未 strip 导致解析失败的问题） |
| 4 | `--audio-devices` 输入段标注 | 「活动输入设备（仅供参照，串流不使用）」——本程序采的是输出端点环回 |
| 5 | PITFALLS 补第三例 | 「见底 375 次」实为 8ms 节拍轮数，与前两例归为同一规律，并写出自查问句 |
## v1.5.110 持续循环第六十五轮：批量 5 项

| # | 项 | 说明 |
|---|---|---|
| 1 | `--list` 隐藏设备提示 | 列表来自 `filterDevices`，被隐藏的不出现；补「配置里隐藏了 N 台设备」避免当成漏扫（措辞用「配置里隐藏」而非「过滤掉」，因为隐藏列表按 deviceId 记，那台此刻未必在网段） |
| 2 | `--audio-devices` 输出路径 | 末尾给出日志文件完整路径：从没有控制台的父进程拉起时，终端里看不到输出 |
| 3 | RULES C6b 同步 | 原文写「以 `\"w\"` 截断重开」，而 1.5.108 起改为先 rename 到 `bridge.log.old`；补上为何保留上一份、`.old` 上限 |
| 4 | DEVELOPMENT 日志章节 | 同上补一句 `bridge.log.old` |
| 5 | `check_docs` 第 33 项：PITFALLS 变量名 | 核对踩坑记录里点名的 `g_` 全局量仍存在于源码（改名/删除后文档会指路到空气里）；负向验证：插入 `g_notExistVar` → FAIL → 还原通过 |
## v1.5.109 持续循环第六十四轮：批量 5 项

| # | 项 | 说明 |
|---|---|---|
| 1 | 见底改毫秒 | 摘要原来写「见底 375 次」—— 那是 8ms 节拍的内部轮数，看不出严重程度；改为「见底 3000 ms」 |
| 2 | `check_docs` 第 32 项：README 档位一致 | 解析 `kLatencyLevels` / `kVolumeLevels` 与 README 表格里的档位列表逐值比对；负向验证：删掉 README 里的 200 档 → FAIL，还原 → 通过（顺带发现「README 默认值」检查也会同时报错，双重保护） |
| 3 | `--list` 补 deviceId 前 8 位 | 一台设备同时有有线 + WiFi 时是两条同名条目，光靠 IP 难以确认「是不是同一台」 |
| 4 | 未命名设备占位统一 | `--audio-devices` 里的 `(?)` 改为 `(未命名设备)`，与菜单文案一致 |
| 5 | 启动日志标明采集端点 | 「已加载设置」补「采集端点已指定」，排查「采的是哪个设备」时先确认配置里有没有这一项 |
## v1.5.108 持续循环第六十三轮：批量 5 项

| # | 项 | 说明 |
|---|---|---|
| 1 | **修复**：提示只设不清 | `no-device` / `mute-healed` 此前只 `setAdvice` 从不清除，连上后仍挂在 tooltip 里，与「已连接」同时出现。现于 `onConnected(true)` 清除 |
| 2 | 会话摘要补「见底 N 次」 | 最低水位只记「多低」，不记「多频繁」；偶发一次与持续贴 0 是两种病 |
| 3 | 采集端点为 0 的显式警告 | 原来对空列表打「采集 0 台输出设备: 」，容易被读成「只是没列出来」 |
| 4 | `check_docs` 第 31 项：README 默认值 | 从 `config_store.h` 抓 `latencyMs` / `volume`，核对 README 菜单示例里的「延迟 200 ms」「音量 45%」；已做负向验证（把 volume 改成 50 → 检查器 FAIL → 还原） |
| 5 | 日志轮转保留 `bridge.log.old` | 原来超限就地截断，前一份当场消失；用户「出问题才看日志」时可能刚好撞上轮转 |
## v1.5.107 持续循环第六十二轮：批量 7 项（按用户要求累积发版）

| # | 项 | 说明 |
|---|---|---|
| 1 | 连续被踢提示 | 连上又被断开连续第 3 次时记一条「常见原因是另一台设备也在连同一台接收端」—— 这正是项目注释里描述过的抢连场景 |
| 2 | 丢帧占比 | 摘要补「（占 X%）」：2 小时丢 352 帧与 10 秒丢 352 帧严重程度不同，只给绝对值看不出 |
| 3 | `--list` 端口与 AP2 | 显示 `host:port` 与 `AP2` 标记；端口非 7000 往往意味着接收端被改过配置，是「扫到了连不上」的常见原因 |
| 4 | `--list` 空结果指引 | 没有设备时给出下一步：同网段 / 可能被「隐藏设备」过滤 |
| 5 | `--audio-devices` 菜单指引 | 当前采集端点一段补「可在托盘菜单『设备 › 采集设备』里切换」 |
| 6 | 连接失败括号化 | `连接失败: Connection closed…` → `连接失败（Connection closed…）`；i18n 增 `连接失败（` 词条（`）` 已有，首次插入造成重复 key，被「i18n 重复词条」检查当场拦下） |
| 7 | PITFALLS 补坑 | 新增「计数器名实不符」一节：`g_clippedSamples`（块数）、`startFailures/runtimeFailures`（次数）两例，附自查方法（`grep fetch_add`） |

> 按用户要求：本轮 7 项改动累积后**只发一个版本**，不再一项一版。
## v1.5.106 持续循环第六十一轮：会话结束原因 + 措辞纠偏

| 问题 | 整改 |
|---|---|
| 会话摘要只说「会话结束」，不说**为什么**结束 —— 排查「怎么老是断」时无法区分掉线、被踢、待机还是用户自己断开 | `teardown(why)` 增加原因参数，默认「重连（参数或设备变更）」；四处关键路径标注：掉线或连接失败 / 待机 / 被接收端断开 / 用户手动断开 / 退出程序 |
| 采集失败日志写「（N 路设备）」，而计数器实际是**失败次数**（多路各失败一次会累加） | 改为「（N 次失败）」 |
## v1.5.105 持续循环第六十轮：计数器单位与增量

| 问题 | 整改 |
|---|---|
| 会话摘要写「削波 N 个样本」，而 `g_clippedSamples` 实际是**每个采集块**只要出现 >= 32700 就 +1 —— 单位错了，数值会被读成比实际大几个数量级 | 摘要改「削波 N 次」；变量处补注释说明名字是历史遗留、日志一律按「次」表述（本次复查发现上一版 v1.5.98 写错） |
| 丢帧/削波日志只打累计值，看的人得自己做减法，且跨轮次会算错 | 两条都改为「本轮 +N（累计 M）」 |
## v1.5.104 持续循环第五十九轮：采集端点可见

| 问题 | 整改 |
|---|---|
| `--audio-devices` 只列「系统里有哪些端点」，看不出**程序在采哪个**。用户指定过采集设备、或端点被拔出/禁用后 GUID 变了时，正是「显示已连接但没声音」的典型原因，而诊断输出无法回答 | 新增 `=== 当前采集端点 ===` 段：未指定时写「跟随系统默认输出设备」；指定且在线时在活动设备列表里标 `← 当前采集`；指定但不在活动列表时明确写「可能已被拔出或禁用」并打出 id |
## v1.5.103 持续循环第五十八轮：时长可读化 + 文档数字去漂移

| 问题 | 整改 |
|---|---|
| 会话摘要用 `msToSecsText` 只输出秒数，跑一整晚的会话在日志里是「29371.4 秒」，读的人要停下来换算 | 新增 `durationText()`：<60 秒一位小数、<1 小时「2 分 05 秒」、>=1 小时「8 时 09 分」；负值夹到 0；新增 `duration_text` 测试（9 条边界：0 / 59.9 / 60 / 125.4 / 59 分 59 秒 / 1 时 / 8 时 9 分 / 负数） |
| `ARCHITECTURE.md` 写「`main()` 近 1500 行」，实际已是 2150 行 —— 这类数字每版都在漂 | 改成「两千余行，逐版增长；要看当前规模直接数文件」，不再写死会漂的数字 |
## v1.5.102 持续循环第五十七轮：退避可观测 + --list 输出

| 问题 | 整改 |
|---|---|
| 断线后重连间隔从 5 秒一路退到 60 秒，日志里只有一次次扫描和失败，用户报「断了很久才连回来」时无法解释 | 退避**变化时**记一条「被接收端断开 / 连接中断：重连退避延长到 N 秒」；只在数值真变化时记，不会每轮刷 |
| `--list` 输出没有总数、名称与地址靠补空格分隔（中文名按字节补格永远对不齐） | 先打「共 N 台设备：」，条目改用 `名称  ·  地址  ·  固件 features=…` |
## v1.5.101 持续循环第五十六轮：关于菜单带版本号 + 摘要补最低水位

| 问题 | 整改 |
|---|---|
| 菜单里只有「关于」，版本号要点开弹窗才看得到（用户提出） | 菜单项直接写成「关于  vX.Y.Z」；弹窗里的版本行保留（那里还带对端固件与项目主页） |
| 会话摘要只有时长/丢帧/削波，缺「本次缓冲紧不紧」 | `pump()` 维护会话级最低水位（只在已有数之后采，启动空环不计；真被抽干记 0），`teardown()` 摘要补「最低水位 X ms」，未采到时写「-」而不是 0 |

> 说明：本轮原本还评估了「会话摘要加网络重传统计」，但引擎侧的重传请求只在 `onControlDatagram_` 里就地回复、没有对外计数器；
> 要暴露它就得给 `RaopSender` 加成员，属 D17 ① 记录的禁区，未做。
## v1.5.100 持续循环第五十五轮：音质勾选按档位名匹配 + README 对齐

| 问题 | 整改 |
|---|---|
| 音质是连续量、档位只是拐点，`qualityLevelName()` 按**区间**给名字（>=80 都叫「至臻」）。默认值 100 显示成「音质  至臻」，但数值不等于 90，按相等判定时勾落在「自定义（滑块）」—— 标题说一套、勾说另一套 | 勾选改为按**档位名**匹配：名字落在哪个档位区间，勾就落在哪；「自定义」只在没有任何区间覆盖当前值时勾上。点档位仍把值设为该档数值（90），属用户主动选择 |
| README 与实现漂移：菜单示例写「延迟  200ms」（1.5.82 起代码是「200 ms」）、中文写「音量  50%」（默认是 45%）、表格写「关」（菜单标签是「静音」）、「粗体是默认值」但音量/音质默认不是档位值 | 中英两份同步：单位统一「200 ms」、音量示例改 45%、表格改「静音」、补一句说明音量 45% 与音质 100 是连续量/区间值 |
## v1.5.99 持续循环第五十四轮：日志时间戳带日期

| 问题 | 整改 |
|---|---|
| 日志行首只有 `HH:MM:SS`，而日志按 30 天 / 512KB 轮转，跨天是常态 —— 用户贴来的「23:58 那条」和「00:03 那条」谁在前全靠猜 | 抽出 `logStampText()` 纯函数，格式定宽为 `YYYY-MM-DD HH:MM:SS`（不本地化，便于肉眼看也便于以后按列切）；新增 `log_stamp` 测试（常规 / 全个位补零 / 午夜 / 当天最后一秒 / 定宽 19 字符 / 最小年份补 4 位） |
## v1.5.98 持续循环第五十三轮：会话结束摘要

| 问题 | 整改 |
|---|---|
| 「偶尔爆音」的排查要在周期日志的「累计 N」增量行里做减法，跨多次会话还会串味 | start() 记录会话起点与丢帧/削波基线，	eardown() 打一条「会话结束：时长 X 秒，丢帧 N 帧，削波 M 个样本」；只在真的推过流的会话打，重连抖动不会刷空会话 |
## v1.5.97 持续循环第五十二轮：握手失败原因落盘

| 问题 | 整改 |
|---|---|
| 引擎在 `launched(false, why)` 里给的是**具体失败阶段**（`Could not bind UDP sockets` / `Connection closed by the device` / RTSP 各步），但原先只塞进 tooltip；悬停一下就没了，用户贴日志时只剩「握手连续超时 N 次」这种没有上下文的结论 | 失败分支原样记一行「握手失败: <原因>」，引擎未给原因时记「引擎未给出原因」；防火墙诊断提示逻辑不变（仍在第 3 次后写一次） |
## v1.5.96 持续循环第五十一轮：安装器不再无谓等待 + 参数对齐检查

| 问题 | 整改 |
|---|---|
| PrepareToInstall 无条件 Sleep(2000)：程序本来没在运行时也要白等两秒，进度条不动 | KillOldInstance 改为带回「是否真的杀掉进程」（taskkill 返回 0 = 杀掉、128 = 没找到）；只有真杀掉才等句柄释放，否则写一行日志直接继续。判错最坏也是回到原来的固定等待，不会更糟 |
| .iss 与程序之间的命令行参数契约（--fix-firewall / --quiet / --uninstall-cleanup）跨语言、改单侧不报错 | check_docs.py 增第 30 项：把 iss 里出现的 --xxx 参数逐个到 irplay_bridge.cpp 里查字面量。已做负向验证：把 --uninstall-cleanup 改成 --uninstall-cleanupX 后 FAIL，撤销后回到 0 不一致 |

> 说明：本轮还核对了安装器其余字段（x64compatible 需 Inno 6.3+，CI 固定 6.7.1，合法；AppId 双大括号转义、VersionInfoVersion 补 .0 均正确），未发现问题。
## v1.5.95 持续循环第五十轮：评价文案缓存 + 检查器补两项

| 问题 | 整改 |
|---|---|
| 调节窗口每次重绘都把档位评价做一遍 UTF-8→UTF-16 转换；同一数值在拖动途中会被重绘很多次 | DialogState 增加 wGrade/gradeValue/gradeValid，只在数值变化时重算 |
| 「用连续空格对齐整串」的词条（"音质  "）此前只能靠人眼发现，改完还会长回来 | check_docs.py 增两项机械检查：**对齐式词条**（key 含连续空格即失败）、**i18n 重复词条**（同名 key 即失败）。做了负向验证：临时插入一条 "版本  " 后检查器 FAIL，撤销后回到 0 不一致 |

> 说明：另有一条判据「带空白的 key 去掉空白后不许与正式词条同名」写过又删了 ——
> 它会误伤合法的前缀/后缀片段对（"连接失败: " 与 "连接失败"、" 秒" 与 "秒"），
> 只能靠白名单救，而白名单本身会漂移。保留的那条对拼接片段零误伤。
## v1.5.94 持续循环第四十九轮：气泡去重

| 问题 | 整改 |
|---|---|
| 连点同一个档位、或重连循环里同一句提示反复触发时，右下角会连弹多个完全相同的气泡 | 新增 alloonNeedsShow(text, lastText, lastMs, now)：2 秒窗口内同文本跳过，换文本或过窗口照常弹；TrayIcon::notify 记录上一条文本与时间；补五条断言 |
## v1.5.93 持续循环第四十八轮：提示上限改为淘汰最旧

| 问题 | 整改 |
|---|---|
| TrayAdvice 达到 3 条上限后**丢弃新提示**：旧提示占满槽位时，新出现、往往更相关的提示（如刚检测到声卡缺失）进不来，用户看到过期信息 | 改为 FIFO 淘汰最旧一条；测试同时钉住「最旧被淘汰、后加入的三条都在」。顺带修正 pump() 里「主循环一轮 = pump + 20ms」的过时注释（现在是推流 8ms / 空闲 20ms） |
## v1.5.92 持续循环第四十七轮：滑块固定文案缓存

| 问题 | 整改 |
|---|---|
| paint() 每次都把 hint（几十上百字）与两个按钮文案做一遍 UTF-8→UTF-16 转换，拖动时每秒上百次 | 创建时算一次，存进 DialogState::wHint/wApply/wCancel；等级评价随数值变化，仍逐帧转换 |
## v1.5.91 持续循环第四十六轮：tooltip 推送去重

| 问题 | 整改 |
|---|---|
| setTooltip 每次状态变化都推一次 NIM_MODIFY，而重连抖动时文本往往和已显示的一样；每次都是一次到 Explorer 的跨进程调用 | 新增 	ooltipNeedsPush(next, current, applied)：内容相同且已成功推送过就跳过；NIM_ADD（含 TaskbarCreated 重建）成功时标记已应用；新增三条断言 |
## v1.5.90 持续循环第四十五轮：启动耗时打点

| 问题 | 整改 |
|---|---|
| 「启动多久才出现」没有数据，只能猜是哪一段慢 | 托盘模式启动末尾写一条「启动耗时: 总计 N ms（自启 / 防火墙 / 配置 / 托盘+首连）」；打点是 GetTickCount64，成本可忽略，常驻也不影响性能 |

** backlog 评估（不改代码）**：重传窗口 1024 包≈8 秒、约 1.4 MB。缩到 512 只省 0.7 MB，却可能让链路抖动超出窗口后重传落空、产生可听见的爆音 —— 不划算。结论与理由写进 docs/DECISIONS.md 的 D16，不为此单独升版。
## v1.5.89 持续循环第四十四轮：启动不再枚举端点

| 问题 | 整改 |
|---|---|
| 启动路径上就调 `listRenderDevicesWithId()`（COM 枚举端点 + 逐个读友好名），而列表只服务「采集设备」子菜单，多数用户从不打开 | 改为 `buildCaptureDeviceListIfNeeded()`：第一次开菜单时才枚举一次（`g_captureDevicesLoaded` 原子闸）；启动路径少一次 COM 枚举，点击代价被菜单展开掩盖 |

## v1.5.88 持续循环第四十三轮：tooltip 码元预算

| 问题 | 整改 |
|---|---|
| `TrayAdvice` 按「码点」估 szTip 预算，而 szTip 上限是 128 个 **UTF-16 码元**；BMP 外字符（emoji）1 码点占 2 码元，含 emoji 的提示会被低估、整段截掉 | `wideUnits` 按 UTF-8 序列长度折算码元（4 字节记 2），截断时也不切在代理对中间；新增「64 个 emoji 必须触发截断且不超预算」回归 |

## v1.5.87 持续循环第四十二轮：滑块窗口 GDI 复用

| 问题 | 整改 |
|---|---|
| `paint()` 每次都 CreateCompatibleDC + 全尺寸 CreateCompatibleBitmap（约 500KB）+ 若干画刷画笔，拖动时 60~120 次/秒 | 画布与主题画刷缓存进 `DialogState`，仅在尺寸/DPI/深浅色变化时重建；`WM_DESTROY` 统一释放（漏掉就是每个窗口泄漏一张位图），主题切换先释放再重建 |

## v1.5.86 持续循环第四十一轮：日志轮转节流

| 问题 | 整改 |
|---|---|
| `logLine` 每条都做一次 `GetFileAttributesEx`（文件系统往返），启动连写十几条、看门狗告警每秒一条时全是白花 | 抽出 `LogRotateGate`：每 2 秒最多量一次；**判定截断后立即作废缓存**，避免窗口内反复用截断模式打开（第一版实现正是踩了「边写边清只剩一行」这个坑，测试把它钉住） |

## v1.5.85 持续循环第四十轮：采集队列回收 O(1)

| 问题 | 整改 |
|---|---|
| `CaptureQueue` 丢尾/消费都用 vector 前段 `erase`，回压时每块都是一次持锁 memmove | `QueuedBlock` 增加 `offset`，回收只推进偏移、块整体不动；新增「部分消费后按 offset 继续」与「丢尾+消费混跑 200 轮」两条回归，钉住记账不漂移 |

## v1.5.84 持续循环第三十九轮：空闲节拍

| 问题 | 整改 |
|---|---|
| 主循环固定 8ms 空转：只有在推流时才需要按 pacer 节拍喂 tick，断开/待机时 125 次/秒纯属浪费 | 抽出 `loopTickMs(streaming)` 纯函数：推流 8ms、空闲 20ms，唤醒次数降约 60%；新增 `loop_tick` 测试把两条契约钉住（推流不得大于 8ms） |

## v1.5.83 持续循环第三十八轮：文案查表算法

| 问题 | 整改 |
|---|---|
| `i18n::tr()` 线性扫描 139 条词条并逐条 `strcmp`，菜单展开（约 60 次查询）与滑块重绘都会重复付这份开销 | 首次查询时构建按中文原文排序的索引（`std::call_once`），之后二分查找：单次比较从最多 139 次降到约 8 次；新增 `i18n_lookup` 回归测试，覆盖各区间 key、漏翻原样返回、空指针、语言切换与覆盖率统计 |

## v1.5.82 持续循环第三十七轮：文案与诊断统一

| 问题 | 整改 |
|---|---|
| 父项标题依赖带尾随空格的词条（`音质  `、`无声音时待机  关闭`），逐字敏感易漏改 | 改为「名称 + 两个空格 + 当前值」由代码拼接，从词条表删掉三条脆弱 key |
| 设备菜单用 `名字  [IP]`，与「关于」的间隔号风格不一致 | 统一为 `名字  ·  IP`；延迟单位统一 `200 ms`；省略号统一 `…`（含截断路径） |
| 检查更新失败只有一句笼统提示，用户无法自查 | `fetchLatestRelease` 带回失败原因，主循环写日志：网络不可达 / HTTP 状态码 / 已回退发布页 |

## v1.5.81 持续循环第三十六轮：文字排版打磨

| 问题 | 整改 |
|---|---|
| tooltip 提示行与状态行缺乏层次 | 提示行加全角空格缩进，字符预算同步扣除缩进 |
| 延迟通知「xxxms」中文粘连 | 「ms，正在重连…」合成一个词条，中英文均带空格分隔 |
| 「关于」里设备与固件挤在一对括号里 | 设备名与固件版本用间隔号分开 |
| i18n 词条表及测试同步更新 | 保持 139 条无重复、无死词条 |

## v1.5.80 持续循环第三十五轮：通知收敛到 tooltip

| 问题 | 整改 |
|---|---|
| 启动仍可能弹第二条（静音/虚拟声卡建议） | 气泡只保留「已连接」；新增 `TrayAdvice` 常驻提示（同 key 覆盖、最多 3 条、按 szTip 字符预算排版），未检测到声卡、静音相关、未找到设备全部改走 tooltip |
| v1.5.78/79 的聚合与节流机制不再需要 | 删除 `StartupNotice`/`BalloonThrottle` 及其测试，避免死代码 |

## v1.5.79 持续循环第三十四轮：更新检查回退

| 问题 | 整改 |
|---|---|
| `api.github.com` 匿名配额（60 次/小时/IP）用尽后「检查更新」永远失败 | API 失败时改用 `github.com/.../releases/latest` 的 302 Location 解析版本，并拼出发布页；新增纯逻辑测试 |
| 「已连接」聚合气泡之后静音建议又弹第二个 | `BalloonThrottle`：60 秒冷却内的自动提示改走 tooltip + 日志 |

根因核实：本机 curl 直接请求 API 返回 `403 rate limit exceeded`（`X-RateLimit-Remaining: 0`），而 `releases/latest` 重定向正常返回 `Location: .../tag/v1.5.78`。

## v1.5.78 持续循环第三十三轮：启动通知合并

| 问题 | 整改 |
|---|---|
| 开机启动时可能同时弹出已连接、静音自愈、缺虚拟声卡等多个气泡 | 新增 `StartupNotice` 队列：相同提示去重、上限 4 条，只在「已连接」或 10 秒宽限期后合并弹一条 |

## v1.5.76 持续循环第二十二轮：mDNS deadline 越界

| 问题 | 整改 |
|---|---|
| `queryOne` 最后一轮 select 使用完整 waitMs，可能越过 deadline 并接受迟到应答 | select 按 deadline 剩余预算计算分片；recvfrom 后再次检查 deadline，超时包丢弃；新增纯逻辑边界测试 |

第十六至第二十一轮未发现新增高置信度功能 bug，按规程未发空版。

## v1.5.77 持续循环第二十三轮：配置备份完整性

| 问题 | 整改 |
|---|---|
| 花括号配平但缺 `deviceId` 的主文件可覆盖唯一好 `.bak` | 新增 `jsonConfigBackupWorthy`：完整 JSON 且 `deviceId` 非空才可覆盖备份或作为恢复源；旧配置主文件加载语义不变 |

## v1.5.75 持续循环第十五轮：防火墙清理边界

| 问题 | 整改 |
|---|---|
| 当前 exe 的同名规则全部 Invalid 时被全量列入 stale | 分组 A 保留一条 Invalid 规则（优先精确名），只清重复项；Unknown 仍不动 |

第十五轮候选中「create 未设置 GWLP_USERDATA」经 grep 二次核查为误报：`tray.cpp:394` 已设置。其它项为策略/API 防御，本轮不改。

## v1.5.74 持续循环第十四轮：托盘 NID 状态隔离

| 问题 | 整改 |
|---|---|
| `g_lastNid/g_haveNid` 进程级共享 | 删除未使用的 lastNid，`haveNid` 移入 Impl；TaskbarCreated 按 self 当前状态重建 |
| 一个实例 NIM_ADD 失败/销毁影响其它实例 | 创建失败与 destroy 只改本实例 haveNid；重挂失败保留删除依据，后续可重试 |

## v1.5.73 持续循环第十三轮：托盘实例回调隔离

| 问题 | 整改 |
|---|---|
| `g_menuPump/g_quitRequest/g_handler` 进程级共享 | 移入 `TrayIcon::Impl`，wndProc 通过 GWLP_USERDATA 的 self 路由 |
| destroy/NIM_ADD 失败遗留回调引用 | 先清本实例回调与 userdata，再销毁 HWND；其它实例不受影响 |

`g_lastNid/g_haveNid` 仍是进程级托盘图标状态，作为已知单图标实例残余保留。

## v1.5.72 持续循环第十二轮：托盘模态心跳生命周期

| 问题 | 整改 |
|---|---|
| SetTimer 失败仍增加 depth | 新增 `ModalPumpState`，失败返回 false 且不改变状态；guard 只有成功才 end |
| showMenu/回调提前返回可能漏 end | showMenu 改用 `ModalPumpGuard` RAII，覆盖 TrackPopupMenu 与回调整个生命周期 |
| destroy 不清 timer/depth | 移入 Impl 的 state 在 DestroyWindow 前 reset/KillTimer，并清空进程级回调 |

## v1.5.71 持续循环第十一轮：mDNS 全局缓存上限

| 问题 | 整改 |
|---|---|
| 非 PTR owner 的 SRV/TXT map 可随多包应答无限增长 | 全局 owner 上限 128、普通 TXT 64KB/AirPlay TXT 256KB、单 owner 8192；越界新记录丢弃 |
| 无关 owner 占满可能饿死合法 AirPlay 实例 | 已接受 PTR 的 owner 预留槽位；新 AirPlay PTR 在上限处挤掉一个无关候选 owner |

## v1.5.70 持续循环第十轮：mDNS 多实例

| 问题 | 整改 |
|---|---|
| 首个 AirPlay 实例记录不完整时漏掉后续完整实例 | `MdnsAirPlayRecords` 缓存全部实例，优先选择首个 SRV+TXT 完整实例；首实例后来完整时按顺序切回 |

## v1.5.69 持续循环第九轮 9A

| 问题 | 整改 |
|---|---|
| mDNS 无关记录污染身份/提前结束 | 新增 `MdnsAirPlayRecords`，PTR 只认 `_airplay` owner，SRV/TXT 按实例名缓存关联；probe 要求 deviceId |
| 诊断等待期间托盘点击重入 | `callbackActive` 守卫覆盖回调派发，期间新 `WM_TRAY_CALLBACK` 直接丢弃，WM_TIMER 不受影响 |
| Explorer 重启后托盘状态陈旧 | Impl 保存当前 tooltip/icon，`TaskbarCreated` 用当前状态重建完整 NID |

## v1.5.68 持续循环第八轮：RTSP 待响应队列

| 问题 | 整改 |
|---|---|
| `pendingMethods_`/`pendingIsHttp_` 无上限且可能漂移 | 合并为单一 `deque<PendingRequest>`，method 与路由类型永远同长度 |
| 接收端停止回控制响应时内存持续增长 | 共同上限 32；超限清队列、停 timer、`fail_` 关闭会话，且不写越界请求 |
| stop/start/fail/close 残留旧请求 | 所有生命周期入口清 pending；stop 满队列时先清再发 best-effort TEARDOWN |
| 回归覆盖 | 上游 `core_tests` 新增 AP2 feedback、volume 超限与满队列 stop 场景；补丁标记同步更新 |
| 补丁一致性 | 正常上下文补丁在独立 `fc91350` archive 仓库应用后，4 个文件 SHA256 与工作树全部一致 |

## v1.5.67 持续循环第七轮 7A

| 问题 | 整改 |
|---|---|
| 扫描失败后历史地址永久失效 | `resolveDevice()` 成功/失败都清 `directHostInvalidated`，下一轮恢复带 probe 的直连 |
| 配置查找匹配到设备名字值 | `findValue()` 只接受 `"key"` 后空白紧邻 `:` 的真实键 |
| 忽略设备数组不处理转义 | 数组解析改为字符串感知，支持 `\"`、`\\`、换行和字符串内 `]` |
| 滑块 `GetMessageW=-1` 留下悬垂窗口 | 保存错误、销毁窗口、恢复 owner 后返回 |

RTSP 待响应队列无上限留到下一轮，需同步上游补丁。

## v1.5.66 持续循环第六轮：模态分步清理

| 问题 | 整改 |
|---|---|
| `WM_TIMER` 内完整 teardown 冻结 UI | 模态心跳只做一次快速回滚，完整拆采集/发送线程与刷盘回到主循环 |
| 快速回滚最长 750ms Sleep | `restoreDefaultRenderRoles(attempts=1, delay=0)`，不在模态线程重试等待 |
| 重复失败回调反复触发 | `CleanupState` 原子 pending/quickTried 状态，只有 false→true 才重置快速尝试 |
| 快速成功后外部改默认设备 | 快速成功不写盘；主循环完整 teardown 从配置快照重新逐角色复核再清标记 |
| 状态机回归 | 新增 `cleanup_state_test`，覆盖 100 次心跳只尝试一次、重复回调、完整收尾、新一轮失败 |

## v1.5.65 持续循环第五轮：PeakWindow 排队代际

| 问题 | 整改 |
|---|---|
| reset 前已排队、reset 后才回调的样本污染静音首窗 | 采集队列按 `peakEpoch` 分段，run 只混同代际段；旧代际使用无效 window token |
| worker pull 跨 reset | pull 前取 `audioEpoch/peakEpoch`；mute discard 后入队的旧音频块整块丢弃，并用 `DrainGate` 先排空 WASAPI 自身缓冲 |
| 健康 exchange 与旧队列样本 | `advancePeakEpoch()` 不清音频，只让旧块退出峰值统计；可播放音频继续 |
| `lastLoudMs` 仍被旧峰值延长 | `PeakWindow::publishAccepted()` 在同一 mutex 内确认代际并提交 `lastLoudMs`，消除 TOCTOU |
| 缺少确定性测试 | 新增 `CaptureQueue`/`capture_queue_test` 与 `DrainGate`/`drain_gate_test`，覆盖分段、跨代际、丢尾、clear、乱序排空 |

模态分步清理保留为下一轮。

## v1.5.64 持续循环第四轮 4A

| 问题 | 整改 |
|---|---|
| 旧名字恢复把友好名读取失败当成角色不存在 | 友好名查询改三态：明确 `E_NOTFOUND` 才可跳过，名称为空/属性失败保持 Unknown 并保留标记 |
| 原端点消失导致恢复永久失败并锁死新接管 | 逐角色检查 `GetDevice/E_NOTFOUND`，端点消失视为该角色路由状态作废；其它错误继续重试 |
| 待机唤醒跳过身份 probe | 每次 remembered-host 直连前做有界 probe：普通 400ms、待机 150ms；deviceId 不符立即失效并扫描，超时维持直连 |

PeakWindow 排队样本与模态分步清理确认为真问题，但跨线程/生命周期改动较大，留到下一轮 4B。

## v1.5.63 持续循环第三轮：关闭 K5

| 问题 | 整改 |
|---|---|
| 接管/回滚/启动恢复只复核 eConsole | 新增三角色端点 ID/mask，切换前持久化，回滚与启动恢复逐角色设置并复核 |
| 快照查询失败与角色不存在混淆 | `known` 状态区分明确 `E_NOTFOUND` 与 COM/RPC 故障；未知故障放弃接管 |
| 旧配置只有设备名 | 精确/唯一解析目标 ID，只恢复当前仍为虚拟设备的角色，物理角色保持 |
| 恢复标记清理分散 | 新增 `clearPreCaptureRecovery()`，名字/ID/mask 统一清理 |
| 配置兼容与测试 | 平铺 JSON 字段、mask 校验、特殊字符往返、旧配置/部分 mask/非法 mask/统一清理测试 |

## v1.5.62 持续循环第二轮

| 问题 | 复核结论 | 整改 |
|---|---|---|
| 默认设备从未切成功却建立假接管标记 | 成立；全部 Set 失败后恢复调用也失败被误报为路由残留 | `restoreRole()` 先确认原角色未变，只有真实偏离快照才补偿 |
| 恢复写回失败后保存会覆盖唯一好 `.bak` | 成立；`saveConfig()` 无条件复制损坏主文件 | 备份前校验主 JSON，损坏时保留旧 `.bak`，并扩展 4b-2 回归 |
| 峰值窗口 reset 与 producer 更新竞态 | 成立；旧回调峰值可污染静音后首窗 | 新增 `PeakWindow` 代际 + mutex，旧代际发布被丢弃 |
| 重新扫描选择设备后未恢复自动重连 | 成立；该分支漏清 `userDisconnected` | 仅在有效设备选择回调内清零，取消/无设备保持原状态 |
| `GetDevice` 任意失败被当成端点不存在 | 成立；瞬态 COM/RPC 失败会清静音恢复标记 | 仅 `E_NOTFOUND` / `ERROR_NOT_FOUND` 返回成功，其它失败保留标记 |
| remembered-host 重连跳过身份 probe | 成立；`teardown()` 不清 host | teardown 清 host，下次直连重新执行节流 probe 并比对 deviceId |
| 接管成功后才持久化恢复意图 | 成立；强杀窗口无恢复依据 | 切换前先写 `preCaptureDevice`；落盘失败则不切换，干净失败再撤销 |

三角色原端点 ID 持久化与逐角色恢复仍挂账为 K5，本轮不宣称该风险已完全关闭。

## v1.5.61 持续循环第一轮

| 问题 | 复核结论 | 整改 |
|---|---|---|
| WASAPI run/stop guard 与 store 之间有竞态 | 成立；stop 插入后 run 可重新置 Running，join 永久等待 | 新增 `RunGate` 原子状态机与 4000+ 次并发断言测试 |
| 默认设备三角色部分成功但复核失败 | 成立；调用方把半切换当成“完全没切” | 切换前保存三角色端点 ID，失败恢复；恢复失败由接管方保留标记 |
| 握手成功后迟到接管 | 成立；系统音频切走但 capture 仍绑旧端点 | 移除 `launched(true)` 的迟到接管，只允许采集绑定前切换 |
| 旧 IP 直连异步失败后扫描回退不可达 | 成立；`start()` 返回 true 只表示异步任务已接受 | 直连握手失败标记历史地址失效，下一轮强制发现 |
| 模态心跳期间不消费失败收尾 | 成立；默认路由要等弹窗关闭才恢复 | 主循环与模态心跳共用 `consumeCleanup()`，并记录失败时间重置退避 |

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
- 第一轮独立复核：finder 与 reviewer 一致确认 5 条问题；修复后 CTest 8/8，`run_gate` 4000+ 次并发断言通过，reviewer 最终确认“可发版”。
- 第二轮独立复核：finder 与 reviewer 一致确认 7 项小闭环；修复后 CTest 9/9，新增 `peak_window` 代际/并发测试通过，reviewer 最终确认“可提交、可发版”。
- 第三轮 K5：三角色快照、逐角色恢复、旧名字保守迁移已实现；CTest 9/9，配置新增旧配置/mask/特殊字符/统一清理回归，reviewer 最终确认“可提交、可发版”，K5 关闭。
- 第四轮 4A：友好名三态、原端点消失终态、有界身份 probe 已实现；CTest 10/10，新增 `endpoint_status` 正反例，reviewer 最终确认“可提交、可发版”。
- 第五轮 PeakWindow：采集分段代际、WASAPI 缓冲排空、同锁提交 `lastLoudMs` 已实现；CTest 12/12，新增 `capture_queue`/`drain_gate` 回归，reviewer 最终确认“可提交、可发版”。
- 第六轮模态清理：`CleanupState`、一次快速回滚、主循环完整 teardown/复核已实现；CTest 13/13，新增 100 次心跳状态机回归，reviewer 最终确认“可提交、可发版”。
- 第七轮 7A：历史 IP 锁死、配置键歧义、数组转义、滑块错误退出悬垂窗口已修复；CTest 13/13，配置回归 167/167，reviewer 最终确认“可提交、可发版”。
- 第八轮 RTSP：单一有界 FIFO、超限失败、生命周期清队列与满队列 stop 已修复；主 CTest 13/13、上游 core/loop 2/2，补丁干净仓库哈希一致，reviewer 最终确认“可提交、可发版”。
- 第九轮 9A：mDNS owner/instance 关联与响应头校验、probe deviceId 契约、托盘回调重入守卫、Explorer 重启状态重建已修复；CTest 14/14，reviewer 最终确认“可提交、可发版”。
- 第十轮：mDNS 多实例缓存与 discovery/probe 双口径选择、实例/TXT 上限已实现；CTest 14/14，reviewer 最终确认“可提交、可发版”。
- 第十一轮：mDNS 全局 owner/TXT 缓存上限、合法 AirPlay 候选优先准入与独立 TXT 预算已实现；CTest 14/14，reviewer 最终确认“可提交、可发版”。
- 第十二轮：托盘 ModalPumpState、SetTimer 失败保护、showMenu RAII 与 destroy reset 已实现；CTest 15/15，reviewer 最终确认“可提交、可发版”。
- 第十三轮：托盘 menuPump/quitRequest/handler 移入 Impl，wndProc 按 self 路由，创建失败/销毁先清回调与 userdata；CTest 15/15，reviewer 最终确认“可提交、可发版”。
- 第十四轮：托盘 haveNid 移入 Impl、删除旧 lastNid，TaskbarCreated 按当前状态重建，失败/销毁只影响本实例；CTest 15/15，reviewer 最终确认“可提交、可发版”。
- 第十五轮：防火墙规则全 Invalid 时保留一条当前 exe 规则，避免同名规则被清空；CTest 15/15，reviewer 最终确认“可提交、可发版”。
- 第二十二轮：mDNS select 按 deadline 剩余预算分片，接收后复查 deadline，迟到应答丢弃；CTest 16/16，reviewer 最终确认“可提交、可发版”。
- 第二十三轮：配置备份准入与恢复源统一要求非空 deviceId，缺身份主文件不再污染好备份；CTest 16/16，reviewer 最终确认“可提交、可发版”。
- CTest：可写 `%TEMP%` 下 17/17 通过；`oneshot_args` 10/10 通过。默认短路径 `%TEMP%` 会让 `config_store` 的 `MoveFileExW` 返回 err=5，属本机环境问题，测试文件与实现均未改动。
- 上游协议测试：`raop_core_tests`、`raop_loop_tests` 两套全部通过。
- `check_docs.py`：仓库外 CWD 运行 27/27 全绿；三份 workflow YAML 解析通过。
- 补丁 marker：5 行全部能在 `patches/upstream-airplay2-sender-cpp.patch` 中匹配；子模块补丁干净应用、覆盖 4 个文件。
- ASan 配置：`AIRPLAY_BRIDGE_ASAN=ON` 时 `CMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL`。
- 产物版本：FileVersion/ProductVersion 均为 1.5.78。
- 运行冒烟：`--audio-devices` 与 `--list` 正常；扫描到 HomePod，当前默认输出为 Realtek，配置中无未恢复的接管标记。120 秒长连未完成：Harness 的进程包装未稳定返回，未把它记作通过。

## 交付边界

- 本报告随 v1.5.78 代码提交；tag 推送后由 `release.yml` 构建安装包并发布。
