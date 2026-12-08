#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""核对「文档里的声明」与「代码里的真值」是否一致。

为什么需要它
------------
文档会腐烂，不是因为没人勤奋，而是因为**写下的声明和实际之间没有连接**。
2026-10-18 审计发现：AGENTS.md 写着「有 19 条禁止事项」（实际 32 条）、
「硬约束 C1–C10」（实际到 C13）；ARCHITECTURE.md 写 `main()` 约 960 行
（实际 1483 行）—— 而且这些数字都出现在「动手前必读」的位置。

靠「每次改完记得查一遍文档」是没用的：触发条件太宽（大多数改动不动文档），
一宽就变成噪声，噪声最终被跳过。**所以把能机械核对的都钉在这里。**

设计原则
--------
- **有声明就必须对得上**：找不到声明锚点 = FAIL，不是静默跳过。
  这是故意的 —— 改动了声明的措辞，就该来更新这份清单（跟改接口要改测试同理）。
  否则「把声明删掉」会变成悄悄关掉检查的手段。
- **只核对能机械判断的**：措辞、语气、完整性这些判断类的东西不在这里，
  那属于 [RULES.md](../docs/RULES.md) C14 的「窄触发表」。

用法
----
    python tools/check_docs.py          # 在仓库根目录跑
退出码 0 = 全部一致；1 = 有不一致。
"""

import io
import os
import re
import sys

# Windows 上 stdout 默认可能是 cp936，中文输出会炸。
try:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
except Exception:
    pass

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

results = []  # (status, name, detail)


def read(rel):
    path = os.path.join(ROOT, rel)
    if not os.path.exists(path):
        return None
    return io.open(path, encoding="utf-8").read()


def ok(name, detail=""):
    results.append(("OK", name, detail))


def fail(name, detail):
    results.append(("FAIL", name, detail))


def find_any(rel, patterns, name):
    """按顺序试多个锚点，命中任一即可；全都命中不到才判 FAIL。

    中英文 README 的措辞不同，同一个事实要有多个锚点候选。
    """
    text = read(rel)
    if text is None:
        fail(name, "%s 不存在" % rel)
        return None
    for pat in patterns:
        m = re.search(pat, text)
        if m:
            return m
    fail(name, "%s 里找不到任一声明锚点（措辞被改过？去更新 check_docs.py）" % rel)
    return None


# ---------------------------------------------------------------- 真值提取

def code_numbers(rel, array_name):
    """从 C++ 数组里取出所有 `{ 数字, "..." }` 的数字（按出现顺序）。"""
    text = read(rel)
    if text is None:
        return None
    i = text.find(array_name + "[]")
    if i < 0:
        return None
    body = text[i:i + 2000]
    end = body.find("};")
    if end > 0:
        body = body[:end]
    return [int(x) for x in re.findall(r"\{\s*(\d+)\s*,", body)]


def slider_range(rel, after_marker):
    """取某段之后的 spec.minValue / spec.maxValue。"""
    text = read(rel)
    if text is None:
        return None
    i = text.find(after_marker)
    if i < 0:
        return None
    seg = text[i:i + 1500]
    lo = re.search(r"spec\.minValue\s*=\s*(\d+)", seg)
    hi = re.search(r"spec\.maxValue\s*=\s*(\d+)", seg)
    if not lo or not hi:
        return None
    return (int(lo.group(1)), int(hi.group(1)))


def dash_range(near):
    """把 '100–300' / '100-300' 这类区间抓成 (100, 300)。"""
    m = re.search(r"(\d+)\s*[–\-—~]\s*(\d+)", near)
    return (int(m.group(1)), int(m.group(2))) if m else None


CORE = "src/app/airplay_bridge.cpp"
DIALOG = "src/ui/latency_dialog.cpp"
CONFIG = "src/app/config_store.h"


def default_number(rel, field):
    """取 `int field = 200;` 这类默认值声明里的数字。取不到返回 None。

    只在结构体默认值声明上匹配（`= 数字;`），不会误抓注释里的数字 ——
    注释里恰好写着「实测的推荐值 250」，那正是这个断言要区分开的东西。
    """
    text = read(rel)
    if text is None:
        return None
    m = re.search(r"\b%s\s*=\s*(\d+)\s*;" % re.escape(field), text)
    return int(m.group(1)) if m else None


def table_row(rel, first_col):
    """取 README 里「首列 == first_col」那一行的各单元格（去掉首尾的 |）。"""
    text = read(rel)
    if text is None:
        return None
    m = re.search(r"^\|\s*(?:%s)\s*\|(.*)\|\s*$" % first_col, text, re.M)
    if not m:
        return None
    return [c.strip() for c in m.group(1).split("|")]


# 2026-10-21：可调项原来「表格 + 四行 Presets 说明」各写一遍档位数字，
# 同一批数字两处维护。现在合并成一张表 —— 表格是唯一来源。
# 这带来一个必须盯住的风险：**锚点从「独立成行的说明」变成了表格单元格**，
# 而表格的列是可以被重排的。所以下面按列名定位，不按列序号 ——
# 谁把 Presets 列挪到别处都不会让检查静默失效。


# -------------------------------------------------- ① 延迟档位

truth = code_numbers(CORE, "kLatencyLevels")
if truth is None:
    fail("延迟档位", "在 %s 里找不到 kLatencyLevels" % CORE)
else:
    for rel, hdr in (("README.md", "Latency"), ("README.zh-CN.md", "延迟")):
        cells = table_row(rel, hdr)
        if cells is None:
            fail("延迟档位 (%s)" % rel, "可调项表格里找不到「%s」这一行" % hdr)
            continue
        # 档位是第 1 列；粗体标记（**250**）不影响取数
        got = [int(x) for x in re.findall(r"\d+", cells[0])]
        got = [x for x in got if x >= 50]      # 滤掉年份这类噪声
        if got == truth:
            ok("延迟档位 (%s)" % rel, str(got))
        else:
            fail("延迟档位 (%s)" % rel,
                 "表格写 %s，代码是 %s" % (got, truth))

        # ①b 加粗的那个必须等于代码里的默认值。
        #
        # README 写「粗体为默认值」，而默认值在 config_store.h 里 ——
        # 这两个数字谁也没核过谁。实际就出过事：把 250（「实测的推荐值」）
        # 加粗当默认，代码却是 latencyMs = 200，新用户装完发现跑的是 200，
        # 以为配置被动过。集合比对查不出来，因为它只关心「有这几个数」。
        bold = re.findall(r"\*\*(\d+)\*\*", cells[0])
        if not bold:
            fail("延迟默认值加粗 (%s)" % rel,
                 "档位列里没有任何 **加粗** 的值，读者无从知道默认是哪一档")
        else:
            want = default_number(CONFIG, "latencyMs")
            if want is None:
                fail("延迟默认值加粗 (%s)" % rel,
                     "在 %s 里取不到 latencyMs 的默认值" % CONFIG)
            elif int(bold[0]) == want:
                ok("延迟默认值加粗 (%s)" % rel, "**%d**" % want)
            else:
                fail("延迟默认值加粗 (%s)" % rel,
                     "表格把 **%s** 标成默认，代码默认是 %d" %
                     (bold[0], want))

# -------------------------------------------------- ② 延迟滑块范围

rng = slider_range(DIALOG, "LatencyDialog")
if rng is None:
    fail("延迟滑块范围", "在 %s 里取不到 spec.minValue/maxValue" % DIALOG)
else:
    for rel, hdr in (("README.md", "Latency"), ("README.zh-CN.md", "延迟")):
        cells = table_row(rel, hdr)
        if cells is None:
            fail("延迟滑块范围 (%s)" % rel,
                 "可调项表格里找不到「%s」这一行" % hdr)
            continue
        got = dash_range(cells[1])         # 第 2 列是滑块范围
        if got == rng:
            ok("延迟滑块范围 (%s)" % rel, "%d–%d" % got)
        else:
            fail("延迟滑块范围 (%s)" % rel,
                 "表格写 %s，代码是 %s" % (got, rng))

# -------------------------------------------------- ③ 音量档位

# 原来拆成两条（明细行 + 表格行），现在表格是唯一来源，合成一条。
# 2026-10-18 的教训仍适用：表格写「Off + 30% steps」而实际是 30/50/70/100
# 非等距 —— 用户先看表格，所以表格必须被机器检查。
vt = code_numbers(CORE, "kVolumeLevels")
if vt is None:
    fail("音量档位", "在 %s 里找不到 kVolumeLevels" % CORE)
else:
    want_presets = " / ".join("%d%%" % v for v in vt if v != 0)
    for rel, hdr in (("README.md", "Volume"), ("README.zh-CN.md", "音量")):
        cells = table_row(rel, hdr)
        if cells is None:
            fail("音量档位 (%s)" % rel,
                 "可调项表格里找不到「%s」这一行" % hdr)
            continue
        row = cells[0]
        if want_presets in row:
            ok("音量档位 (%s)" % rel, want_presets)
        else:
            fail("音量档位 (%s)" % rel,
                 "表格写「%s」，应含「%s」" % (row[:60], want_presets))

# -------------------------------------------------- ④ 待机档位

st = code_numbers(CORE, "kStandbyLevels")
if st is None:
    fail("待机档位", "在 %s 里找不到 kStandbyLevels" % CORE)
else:
    want = [x // 10 for x in st]          # 代码存的是十分之一秒
    for rel, hdr in (("README.md", "Standby when silent"),
                     ("README.zh-CN.md", "无声音时待机")):
        cells = table_row(rel, hdr)
        if cells is None:
            fail("待机档位 (%s)" % rel,
                 "可调项表格里找不到「%s」这一行" % hdr)
            continue
        got = [int(x) for x in re.findall(r"\d+", cells[0])][:len(want)]
        if got == want:
            ok("待机档位 (%s)" % rel, str(got))
        else:
            fail("待机档位 (%s)" % rel,
                 "表格写 %s，代码是 %s" % (got, want))

# -------------------------------------------------- ④b 待机档位：标签 == 数值

# 2026-11-07 踩过的：档位标签写成「5 分钟」，而滑块的显示单位是秒
# （内部十分之一秒 ÷ 10 → 到顶显示「300.0 秒」）。同一个时长两套说法，
# 用户从滑块拖到 300 秒、回到菜单看到的却是勾在「5 分钟」上 ——
# 判定成"勾错了"完全合理，而代码按值判定其实没错。**错的是标签。**
#
# 所以钉两条：标签里的数字必须等于 tenths/10；滑块上限必须等于最大档。
# 再有人把档位改回「N 分钟」或者只改一边的范围，这里会红。
if st is not None:
    text = read(CORE) or ""
    seg = text[text.find("kStandbyLevels[]"):]
    seg = seg[:seg.find("};")] if "};" in seg else seg
    pairs = [(int(t), lbl) for t, lbl in
             re.findall(r"\{\s*(\d+)\s*,\s*\"([^\"]+)\"\s*\}", seg)]
    if len(pairs) != len(st):
        fail("待机档位标签", "解析到 %d 个标签，数组里有 %d 个档位"
             % (len(pairs), len(st)))
    else:
        bad = []
        for tenths, lbl in pairs:
            nums = re.findall(r"\d+", lbl)
            if not nums or int(nums[0]) * 10 != tenths or "秒" not in lbl:
                bad.append("%s（应为 %d 秒）" % (lbl, tenths // 10))
        if bad:
            fail("待机档位标签", "标签与数值对不上：%s" % "、".join(bad))
        else:
            ok("待机档位标签", "标签数字 == tenths/10，单位统一为秒（%d 档）"
               % len(pairs))

    rng = slider_range(DIALOG, "showStandbyDialog")
    if rng is None:
        fail("待机滑块上限", "在 %s 的 showStandbyDialog 里读不到 spec.maxValue"
             % DIALOG)
    elif rng[1] != max(st):
        fail("待机滑块上限", "滑块最大 %d，最大档位是 %d —— 只能改一边会不一致"
             % (rng[1], max(st)))
    else:
        ok("待机滑块上限", str(rng[1]))

# -------------------------------------------------- ⑤ 约束编号范围

rules = read("docs/RULES.md")
if rules is None:
    fail("约束编号范围", "docs/RULES.md 不存在")
else:
    nums = [int(x) for x in re.findall(r"^### C(\d+)", rules, re.M)]
    if not nums:
        fail("约束编号范围", "docs/RULES.md 里找不到任何 `### Cn`")
    else:
        hi = max(nums)
        claims = []
        for rel in ("AGENTS.md", "docs/WORKFLOW.md"):
            text = read(rel)
            if not text:
                continue
            for m in re.finditer(r"C1\s*[–\-—~]\s*C(\d+)", text):
                claims.append((rel, int(m.group(1))))
        if not claims:
            fail("约束编号范围",
                 "文档里找不到 `C1–Cn` 声明（若故意去掉，请更新 check_docs.py）")
        else:
            bad = [(r, n) for r, n in claims if n != hi]
            if bad:
                fail("约束编号范围",
                     "文档写 %s，RULES.md 实际到 C%d"
                     % (", ".join("%s→C%d" % t for t in bad), hi))
            else:
                ok("约束编号范围",
                   "C1–C%d（%s）" % (hi, ", ".join(r for r, _ in claims)))

# -------------------------------------------------- ⑥ 补丁覆盖文件数

patch = read("patches/upstream-airplay2-sender-cpp.patch")
if patch is None:
    fail("补丁文件数", "patches/upstream-airplay2-sender-cpp.patch 不存在")
else:
    n_files = len(re.findall(r"^diff --git ", patch, re.M))
    claims = []
    for rel in ("docs/RULES.md", "docs/ARCHITECTURE.md"):
        text = read(rel)
        if not text:
            continue
        for m in re.finditer(r"覆盖\s*(\d+)\s*个文件", text):
            claims.append((rel, int(m.group(1))))
    if not claims:
        fail("补丁文件数", "文档里找不到「覆盖 N 个文件」声明")
    else:
        bad = [(r, n) for r, n in claims if n != n_files]
        if bad:
            fail("补丁文件数",
                 "文档写 %s，补丁实际覆盖 %d 个文件"
                 % (", ".join("%s→%d" % t for t in bad), n_files))
        else:
            ok("补丁文件数", "%d 个（%s）"
               % (n_files, ", ".join(r for r, _ in claims)))

# -------------------------------------------------- ⑦ i18n：用户可见文案不许裸写中文

# 2026-10-18 实例（P2-3）：setTooltip("AirPlay Bridge - 已连接") 三处裸中文，
# 而 i18n 表里**早就有**对应英文词条 —— 词条是死的，英文界面一直显示中文。
# 这类问题机器能查：只看「传给用户可见出口的字面量里有没有中文」。
#
# 出口名单是故意写死的（窄）：新增一个面向用户的出口时，要把它加进来。
#
# ★ 2026-10-24 补上菜单出口（复查报告指出这里原本是盲区）：
#   托盘菜单项是 `TrayMenuItem{文字, id, ...}` 直接进原生菜单的，
#   不经过任何翻译层。原来只盯 setTooltip/notify/MessageBox 这几个，
#   `push_back({"未找到设备", 0, false, false, false})` 这种裸中文
#   永远不会进扫描视野 —— 于是"漏译 0"这个口径是假的。
#   现在 children.push_back( / sub.push_back( / menu.push_back( 都算出口。
_SINKS = ["setTooltip(", "onStatus(", "tray.notify(", "notify(", "MessageBox",
          "promptUser(",
          "children.push_back(", "sub.push_back(", "menu.push_back(", "hideItem.children"]
_SRC = ["src/app/airplay_bridge.cpp", "src/ui/tray.cpp",
        "src/ui/latency_dialog.cpp", "src/app/i18n.cpp"]
_CJK = re.compile("[一-鿿]")

_rawhits = []
for _rel in _SRC:
    _text = read(_rel)
    if not _text:
        continue
    if _rel.endswith("i18n.cpp"):
        continue            # 词条表本身就是中文，不查
    _lines_txt = _text.split(chr(10))
    for _ln, _line in enumerate(_lines_txt, 1):
        _st = _line.strip()
        if _st.startswith("//"):
            continue
        for _sink in _SINKS:
            _k = _line.find(_sink)
            if _k < 0:
                continue
            # ★ 跨行调用也要看得到：`setTooltip(` 换行后字面量在下一行。
            #   只看同一行是原版，会漏（2026-10-18 外部审查指出）。
            # ★ 从 sink 出发一直累计到匹配的右括号（最多再看 4 行）。
            #   原来只拼下一行，写成三行（参数 + 字面量各占一行）就漏了
            #   —— 2026-10-18 第三轮外部审查指出。
            _rest = _line[_k + len(_sink):]
            # ★ 计数器从 1 起（sink 名里那个左括号已经被吃掉）。
            #   写成 depth=0 的话，「promptUser( 独占一行」这种最常见的形态
            #   会算出 0 → 循环不进 → 完全漏掉。2026-10-18 我改错过一次，
            #   是反向测试把它揪出来的。
            _depth = 1 + _rest.count("(") - _rest.count(")")
            _j = _ln            # _lines_txt 是 0 基，_ln 是 1 基 → 下一行正是该下标
            while _depth > 0 and _j < len(_lines_txt) and (_j - _ln) < 4:
                _rest += " " + _lines_txt[_j]
                _depth += _lines_txt[_j].count("(") - _lines_txt[_j].count(")")
                _j += 1
            if "i18n::tr" in _rest or "tr(" in _rest:
                continue
            # ★ 宽字符字面量 L"..." 也要认。原来只认不带前缀的 "..."，
            #   而 promptUser 的参数类型是 const wchar_t*，实际写法几乎都是
            #   L"中文" —— 于是这条检查对 promptUser 基本无效。
            #   （2026-10-18 第三轮外部审查的反向测试用例就是 L"裸中文"。）
            for _m in re.finditer(r'(?:L)?"([^"]*)"', _rest):
                if _CJK.search(_m.group(1)):
                    _rawhits.append("%s:%d %s" % (_rel, _ln, _m.group(1)[:30]))
                    break

if _rawhits:
    for _h in _rawhits[:8]:
        fail("i18n 裸中文 (%s)" % _h.split(" ")[0], _h)
else:
    ok("i18n 裸中文扫描", "无（出口：%s）" % ", ".join(_SINKS))

# -------------------------------------------------- ⑧ 技术栈声明（AGENTS vs CMake）

# 2026-10-18 实例（P2-4a）：AGENTS.md 写「C++17 / CMake ≥3.20」，
# 而实际是 C++20 / cmake_minimum_required(3.16) —— 两个数字都反了。
# 这类「自述里的工具链版本」是最容易腐烂的一类（改 CMake 时没人会想到翻 AGENTS）。
_cm = read("CMakeLists.txt") or ""
_agents = read("AGENTS.md") or ""
_std = re.search(r"CMAKE_CXX_STANDARD\s+(\d+)", _cm)
_min = re.search(r"cmake_minimum_required\(VERSION\s+([0-9.]+)", _cm)
if _std:
    _want = "C++" + _std.group(1)
    _m = re.search(r"C\+\+(\d+)", _agents)
    if not _m:
        fail("技术栈 C++ 版本", "AGENTS.md 里找不到 C++NN 声明")
    elif ("C++" + _m.group(1)) == _want:
        ok("技术栈 C++ 版本", _want)
    else:
        fail("技术栈 C++ 版本",
             "AGENTS.md 写 C++%s，CMakeLists 是 %s" % (_m.group(1), _want))
if _min:
    _m = re.search(r"CMake\s*≥\s*([0-9.]+)", _agents)
    if not _m:
        fail("技术栈 CMake 版本", "AGENTS.md 里找不到 CMake 版本声明")
    elif _m.group(1) == _min.group(1):
        ok("技术栈 CMake 版本", "≥" + _min.group(1))
    else:
        fail("技术栈 CMake 版本",
             "AGENTS.md 写 ≥%s，CMakeLists 实际 %s" % (_m.group(1), _min.group(1)))

# -------------------------------------------------- ⑨ 抽头数说明（resampler.h vs 常量）

# 2026-10-18 实例（P2-4b）：注释写「4..64」，实际 kQualityMaxTaps = 32。
# 上一轮外部审查就提过这条，改了别处却漏了它 —— 正好说明需要机器盯。
_rs = read("src/audio/resampler.h") or ""
_mx = re.search(r"kQualityMaxTaps\s*=\s*(\d+)", _rs)
_mn = re.search(r"kQualityMinTaps\s*=\s*(\d+)", _rs)
if _mx:
    # ★ 两种写法都要盯：`抽头数 N..M` 和散文式「抽头数从 N 线性升到 M」。
    #   原来只认前者，而 P2-4 里被点名的恰恰是后者那条散文 ——
    #   机器盯住了另一行。（2026-10-18 外部审查指出覆盖面比安全感窄。）
    _claims = []
    for _m in re.finditer(r"抽头数\s*(\d+)\.\.(\d+)", _rs):
        _claims.append((_m.group(1), _m.group(2), "抽头数 N..M"))
    for _m in re.finditer(r"抽头数从\s*(\d+)\s*线性升到\s*(\d+)", _rs):
        _claims.append((_m.group(1), _m.group(2), "散文式"))
    if not _claims:
        fail("抽头数说明", "resampler.h 里找不到任何一种抽头数声明")
    elif not _mn:
        fail("抽头数说明", "resampler.h 里找不到 kQualityMinTaps，无法核对下限")
    else:
        # ★ 上下限都要比。原来只看上限 b，下限 a 被改坏也不会被发现 ——
        #   和「改了会变的事实必须可检查」这条约束自相矛盾。
        #   （2026-11-28 外部审查 P2-18）
        _bad = [(a, b, t) for (a, b, t) in _claims
                if a != _mn.group(1) or b != _mx.group(1)]
        if _bad:
            fail("抽头数说明",
                 "%s" % "; ".join("%s 写 %s..%s，实际 %s..%s"
                                  % (t, a, b, _mn.group(1), _mx.group(1))
                                  for a, b, t in _bad))
        else:
            ok("抽头数说明", "%d 处声明一致（%s..%s）"
               % (len(_claims), _mn.group(1), _mx.group(1)))

# -------------------------------------------------- ⑩ i18n 死词条（零引用）

# 2026-10-18 实例（P3-9）：词条表里有 16 条在全部源码里零引用 ——
# 多是已删功能的残留（首次运行的选语言向导、开机自启引导、早期 tooltip 文案）。
# 第 ⑦ 节只查「裸中文」（漏翻译方向），不查「多余词条」方向，所以 P3-9 一直没闭环。
#
# 做法：把 src/ 里除 i18n.cpp 之外的源码**去掉注释**后拼成一个大串，
# 再把引号与空白全去掉（源码里相邻字面量会被编译器拼接，去空白才对得上），
# 然后看每个词条 key 是否出现。
# 去掉注释是必要的：否则「注释里提到过某个 key」会把死词条误判成活的。
_I18N_SRC = read("src/app/i18n.cpp") or ""
_blob_parts = []
# ★ 覆盖 src/ 下全部 .cpp/.h（只排除 i18n.cpp 自身）。
#   原来写死 6 个文件 —— 若某词条只在被排除的文件里引用，会被误判成死词条。
#   当前 117 条零死词条是"恰好没踩到"，不是"踩不到"。
#   （2026-10-18 第三轮外部审查指出。）
_srclist = []
# ★ os.walk 必须基于 ROOT，不能依赖 CWD 恰好是仓库根。
#   从别处执行时裸 "src" 会返回空 → 所有词条被误判零引用（假 FAIL）。
#   （2026-11-28 外部审查 P2-17）
for _root, _dirs, _files in os.walk(os.path.join(ROOT, "src")):
    for _f in sorted(_files):
        if not _f.endswith((".cpp", ".h")):
            continue
        # _root 是绝对路径（基于 ROOT），read() 会自己拼 ROOT，
        # 所以这里必须先剥掉 ROOT 前缀，否则变成 ROOT/ROOT/src/...。
        _rel = os.path.relpath(os.path.join(_root, _f), ROOT).replace(os.sep, "/")
        if _rel.endswith("i18n.cpp"):
            continue
        _srclist.append(_rel)
_srclist.sort()
for _rel in _srclist:
    _t = read(_rel)
    if not _t:
        continue
    _t = re.sub(r"/\*.*?\*/", "", _t, flags=re.S)      # 去块注释
    _t = re.sub("//[^" + chr(10) + "]*", "", _t)                       # 去行注释
    _blob_parts.append(_t)
_blob = "".join(_blob_parts)
_blob = _blob.replace(chr(34), "").replace(chr(39), "")
_blob = re.sub(r"\s+", "", _blob)

_entries = re.findall(r"^\s*\{\s*\"([^\"]+)\"\s*,", _I18N_SRC, re.M)
if not _entries:
    fail("i18n 死词条", "在 i18n.cpp 里解析不出任何词条")
else:
    _dead = [k for k in _entries if re.sub(r"\s+", "", k) not in _blob]
    if _dead:
        for _k in _dead[:8]:
            fail("i18n 死词条", "零引用：%s" % _k[:44])
        if len(_dead) > 8:
            fail("i18n 死词条", "…另有 %d 条零引用" % (len(_dead) - 8))
    else:
        ok("i18n 死词条", "无（共 %d 条词条）" % len(_entries))

# -------------------------------------------------- ⑩b i18n 词条表自身的坑

# 2026-12-07 实例：词条表里有三条 key 用「名称 + 连续空格 + 值」整串对齐
# （"音质  "、"无声音时待机  "、"无声音时待机  关闭"）。这种 key 逐字敏感：
# 调用处少一个空格就查不到、英文界面掉回中文，肉眼还看不出差异。
# 现在改成在代码里拼「名称 + 两个空格 + 值」，词条表只存名称。
#
# 两条机械判据，专打这一类（对「拼接片段」无害）：
#   ① key 里不许出现**连续两个及以上空格** —— 对齐用的整串 key 必然带；
# 两条机械判据里只保留「连续空格」这一条。
#
# 另一条「带空白的 key 去掉空白后不许与正式词条同名」写过一版，**是错的**：
# "连接失败: " 与 "连接失败" 正是合法的前缀/后缀片段对（拼接用单空格），
# 那样判会把 '' 秒''、'发现新版本 ' 这类正常条目全拦下来，只能靠白名单救，
# 而白名单本身又会漂移。真正要禁的是「用连续空格对齐整串」——
# 单条判据就能精确命中，且对拼接片段零误伤。
if _entries:
    _aligned = [k for k in _entries if "  " in k]
    if _aligned:
        for _k in _aligned[:8]:
            fail("i18n 对齐式词条", "含连续空格：%r" % _k[:44])
        if len(_aligned) > 8:
            fail("i18n 对齐式词条", "…另有 %d 条" % (len(_aligned) - 8))
    else:
        ok("i18n 对齐式词条", "无（没有用连续空格对齐的 key）")

    _seen = {}
    _dups = []
    for _k in _entries:
        _seen[_k] = _seen.get(_k, 0) + 1
        if _seen[_k] == 2:
            _dups.append(_k)
    if _dups:
        for _k in _dups[:8]:
            fail("i18n 重复词条", "重复 key：%s" % _k[:44])
    else:
        ok("i18n 重复词条", "无（%d 条 key 唯一）" % len(_entries))


# -------------------------------------------------- ⑪ 卸载器不许递归删整个 {app}

# 2026-10-18 实例（第四轮审查 P1-1）：[UninstallDelete] 里有
#   Type: filesandordirs; Name: "{app}"
# 这会在用户把程序装进已有内容的目录（如 D:\Tools）时，卸载递归删光那里 ——
# 不可逆的数据丢失。而 [Files] 本来就会自动删自己装的 4 个文件，
# 那条规则唯一的作用就是删掉原本不该删的东西。
_iss = read("installer/airplay-bridge.iss") or ""
if not _iss:
    fail("卸载器递归删除", "读不到 installer/airplay-bridge.iss")
else:
    # 只看非注释行
    _live = [ln for ln in _iss.split(chr(10))
             if not ln.strip().startswith(";")]
    _bad = [ln.strip() for ln in _live
            if "filesandordirs" in ln and "{app}" in ln]
    if _bad:
        fail("卸载器递归删除", "仍然存在: %s" % _bad[0][:60])
    else:
        ok("卸载器递归删除", "无（[UninstallDelete] 不含 filesandordirs {app}）")

# 2026-10-18 实例（第四轮审查 P1-4）：控制通道有 4 MiB 上限，事件通道漏了 ——
# 接收端持续发「没有终止头的头」会让 eventPlainBuf_ 无限增长。
#
# ★ 查 **patches/**（真相源），不查 third_party/ 工作区。
#   原因：CI 检出的是干净子模块（未打补丁），工作区里根本没有那段代码 ——
#   查工作区会在 CI 上误报「没有上限」。补丁才是「用户装到的代码」的依据（C13）。
_patch = read("patches/upstream-airplay2-sender-cpp.patch") or ""
if not _patch:
    fail("事件通道上限", "读不到 patches/upstream-airplay2-sender-cpp.patch")
elif "kMaxEventPlainBuf" in _patch:
    ok("事件通道上限", "有（补丁含 kMaxEventPlainBuf）")
else:
    fail("事件通道上限", "补丁里没有事件通道上限 —— 与 P1-4 同一类问题")


# -------------------------------------------------- ⑬ 静音标记：内存与落盘必须同时清

# 2026-10-19 实例（第六轮复核 P3-B）：清 `g_mutedByUs` 的几处里，
# 有两处只清内存、不清 cfg.localMutedByUs —— 配置文件里留着 true，
# 下次启动会**再取消一次静音**，覆盖用户退出后手动设的静音。
# 这个坑我修了两轮才全改到，所以做成检查。
_ab = read("src/app/airplay_bridge.cpp") or ""
if not _ab:
    fail("静音标记一致性", "读不到 src/app/airplay_bridge.cpp")
else:
    _al = _ab.split(chr(10))
    _bad = []
    for _i, _l in enumerate(_al):
        if "g_mutedByUs.store(false)" in _l:
            _ctx = chr(10).join(_al[_i:_i + 12])
            if "localMutedByUs = false" not in _ctx:
                _bad.append(_i + 1)
    if _bad:
        fail("静音标记一致性",
             "这些行只清内存、没清落盘标记: %s" % _bad)
    else:
        ok("静音标记一致性",
           "每处都同时清了（共 %d 处）"
           % sum(1 for _l in _al if "g_mutedByUs.store(false)" in _l))

# -------------------------------------------------- ⑭ 源码里不许留测试注入标记

# 2026-10-19 实例（第七轮复核后自查）：我做反向测试时会往源码里注入临时改动
# （改优先级、去守卫、改名常量…）。有一次注入后没还原干净，工作区脏着 ——
# 幸好发现得早（那次没提交）。这类残留一旦提交，就是「产品里带着故意写坏的代码」。
#
# 约定：所有临时注入都必须带一个可 grep 的标记，收尾脚本按标记检查。
_INJECT_MARKS = ["TX-VERIFY", "TX-COUNT", "TX-bisect", "BUG-INJECT",
                 "TEMP-REPRO", "DISABLED_BY_TEST", "TX-disabled"]
_hits = []
for _dir in ("src", "third_party/airplay2-sender-cpp/src",
             "third_party/airplay2-sender-cpp/test"):
    # 同样基于 ROOT：裸相对路径在本脚本从别处执行时会静默扫到空目录，
    # 于是「无注入残留」变成假 OK。（2026-11-28 外部审查 P2-17）
    for _root, _dirs, _files in os.walk(os.path.join(ROOT, _dir)):
        for _f in _files:
            if not _f.endswith((".cpp", ".h")):
                continue
            _full = os.path.relpath(os.path.join(_root, _f), ROOT).replace(os.sep, "/")
            try:
                _txt = io.open(os.path.join(ROOT, _full), encoding="utf-8", errors="replace").read()
            except OSError:
                continue
            for _m in _INJECT_MARKS:
                if _m in _txt:
                    _hits.append("%s: %s" % (_full, _m))
if _hits:
    for _h in _hits[:6]:
        fail("测试注入残留", _h)
else:
    ok("测试注入残留", "无（检查 %d 个标记）" % len(_INJECT_MARKS))

# -------------------------------------------------- ⑮ 大括号缩进必须配对

# 2026-10-19 实例（第八轮复核 P4）：一段代码的缩进从 12 格理到 8 格，
# 却**只理了一半** —— 块首 `if (capture) {` 是 8 格，闭合它的 `}` 还是 12 格。
# 功能无影响，但读的人容易把那个 `}` 误读成内层块的。
#
# 通用缩进检查难写准（注释/续行/字符串都会误报），所以只盯这一段：
# **用括号配对找到 `if (capture) {` 真正对应的那个 `}`，比对两者缩进。**
_ab = (read("src/app/airplay_bridge.cpp") or "").split(chr(10))
_ai = None
for _k in range(len(_ab)):
    if "采集健康检查（2026-10-18 P2-1" in _ab[_k]:
        _ai = _k
        break
if _ai is None:
    fail("大括号缩进配对", "找不到采集健康检查那段锚点")
else:
    _oi = None
    for _k in range(_ai, min(_ai + 40, len(_ab))):
        if _ab[_k].lstrip().startswith("if (capture) {"):
            _oi = _k
            break
    if _oi is None:
        fail("大括号缩进配对", "锚点下找不到 if (capture) {")
    else:
        _depth = 0
        _ci = None
        for _k in range(_oi, min(_oi + 60, len(_ab))):
            _depth += _ab[_k].count("{") - _ab[_k].count("}")
            if _depth <= 0:
                _ci = _k
                break
        if _ci is None:
            fail("大括号缩进配对", "if (capture) { 60 行内找不到闭合")
        else:
            _io = len(_ab[_oi]) - len(_ab[_oi].lstrip())
            _ic = len(_ab[_ci]) - len(_ab[_ci].lstrip())
            if _io != _ic:
                fail("大括号缩进配对",
                     "块首(第%d行) %d格，闭合(第%d行) %d格" % (_oi+1, _io, _ci+1, _ic))
            else:
                ok("大括号缩进配对",
                   "采集健康检查块 首尾同缩进（%d格，第%d/%d行）" % (_io, _oi+1, _ci+1))

# -------------------------------------------------- ㉓ 发布说明的文风
#
# 2026-10-24 实例：连着发了 1.5.34/35/36 三版，三版的发布说明全是叙事体 ——
#   「1.5.35 里那套……仍未生效」「它读的峰值统计从握手之前就开始累积」
#   「还没生效」「之前正是这个巧合让检测永远慢一拍」
# 读者是用户，他想知道"这版我要不要升"，不是"我为什么修了三次"。
# docs/STYLE.md 写得清清楚楚，我**根本没打开过它** —— 规则只存在于文档里，
# 靠自觉遵守，就是这么个结果。所以把它变成机器检查。
#
# 检查面（三处都是 STYLE.md 明文禁止的）：
#   ① 第一人称/叙事 —— 我、我们、指出、之前偷懒
#   ② 解释"为什么"的连接词 —— 原来、本来、其实、因为、所以、导致
#   ③ 实现细节 —— 文件路径、函数名、行号、commit hash
#
# 只查**最近三版**：老版本是历史，不该为了通过检查去改历史条目。
# （真要批量改老版本，得人工判断，不能靠正则。）

_STYLE_BANNED = [
    # 第一人称与叙事
    ("我", "第一人称"),
    ("指出", "叙事（把审查过程写进发布说明）"),
    ("之前偷懒", "叙事"),
    ("被提醒", "叙事"),
    # 解释「为什么」
    #
    # 注意「导致」不在此列：它常用来描述**症状的因果**
    # （「静音后收不到声音、导致周期性断连」），那是用户需要知道的，
    # 不是解释作者为什么这么改。第一版词表把它算进去，误报了 2 条。
    ("原来", "解释为什么（STYLE 禁止）"),
    ("本来", "解释为什么（STYLE 禁止）"),
    ("其实", "解释为什么（STYLE 禁止）"),
    ("因为", "解释为什么（STYLE 禁止）"),
    ("所以", "解释为什么（STYLE 禁止）"),
    # 实现细节
    (".cpp", "实现细节（文件名）"),
    (".h ", "实现细节（文件名）"),
    ("()", "实现细节（函数调用）"),
    ("commit ", "实现细节（提交号）"),
]

_chg = read("CHANGELOG.md") or ""
# 取最近三个版本节（每节从 "## [" 到下一个 "## ["）
_secs = re.split(r"(?m)^(?=## \[)", _chg)
_recent = [s for s in _secs if s.startswith("## [")][:3]

if not _recent:
    fail("发布说明文风", "CHANGELOG.md 里找不到任何版本节")
else:
    _bad = []

    def _check_entry(ver, entry, sink):
        """判一整条（已把续行拼接好）。中文条目才套禁用词。"""
        if not _CJK.search(entry):
            return                      # 英文条目，不套中文词表
        for _word, _why in _STYLE_BANNED:
            if _word in entry:
                sink.append("%s「%s」→ %s" % (ver, _word, _why))
                return
        # 行号/数字指纹这类实现细节（形如 :2371 或 第123行）
        if re.search(r":\d{2,}|第\d+行", entry):
            sink.append("%s 行号 → 实现细节" % ver)

    for _sec in _recent:
        _ver = _sec.split("\n", 1)[0].strip()
        _buf = None
        for _ln in _sec.split("\n"):
            _s = _ln.strip()
            if not _s.startswith("- "):
                # ★ 续行必须并入上一条一起扫。
                #   第一版只扫 "- " 开头的行，于是
                #     - xxx：                ← 命中
                #       原来正是这个巧合…     ← 漏掉
                #   这种"首行干净、续行叙事"恰恰是最常见的写法，
                #   反向验证塞回原稿时因此没报错。条目本来就是多行的，
                #   必须整条拼起来看。
                if _buf is not None:
                    _buf += " " + _s
                continue

            # 遇到新的 "- "：先把上一条判完
            if _buf is not None:
                _check_entry(_ver, _buf, _bad)
            _buf = _s

        # 收尾最后一条
        if _buf is not None:
            _check_entry(_ver, _buf, _bad)

    if _bad:
        fail("发布说明文风",
             "%d 处违反 docs/STYLE.md：%s" % (len(_bad), "；".join(_bad[:4])))
    else:
        ok("发布说明文风", "最近 3 版无叙事/实现细节（%s）"
           % "、".join(s.split("\n", 1)[0].strip() for s in _recent))

# -------------------------------------------------- ㉔ 发布说明的骨架
#
# ㉓ 管"文风"（禁用词），这条管"骨架" —— STYLE 里那些**结构上可判定**的条款：
#
#   第 10 条  日期 ISO 格式            → `## [1.5.36] - 2026-10-24`
#   第 2 条   按 Added/Changed/… 分组  → 每块至少一个 `### 分组`
#   双语      中英文两块             → `**中文**` 与 `**English**` 都要在
#   第 6 条   可扫读                  → 条目长度作提示（不判 FAIL）
#
# ### 为什么不把 STYLE 十条全变成检查
#
# 剩下六条是**语义判断**，正则做不了：
#   「面向用户不面向自己」「从用户视角描述」「技术数据服务于判断」
#   「破坏性变更显眼」「一条一个改动」「禁止解释为什么的段落」——
# 半吊子的正则只会误报。已经有实例：第一版把「导致」当叙事词，
# 结果「静音后收不到声音、导致周期性断连」这种**描述症状因果**的
# 正确写法被误报 2 条。
#
# **宁可少查一条，也不要查错一条** —— 误报会训练人忽略这个检查。
# 语义条款留在文档里靠人判断，机器只干机器能干的。

_STRUCT_BAD = []
_STRUCT_HINT = []

for _sec in _recent:
    _ver = _sec.split("\n", 1)[0].strip()
    _m = re.match(r"## \[([0-9]+\.[0-9]+\.[0-9]+)\] - (\d{4}-\d{2}-\d{2})$", _ver)
    if not _m:
        _STRUCT_BAD.append("%s 标题格式不对（要 `## [x.y.z] - YYYY-MM-DD`）" % _ver)
    # 双语两块
    if "**中文**" not in _sec:
        _STRUCT_BAD.append("%s 缺 `**中文**` 块" % _ver)
    if "**English**" not in _sec:
        _STRUCT_BAD.append("%s 缺 `**English**` 块" % _ver)
    # 分组：去掉标题行后至少要有一个 `### `
    if not re.search(r"(?m)^### \S", _sec):
        _STRUCT_BAD.append("%s 没有任何 `### 分组`（STYLE 第 2 条）" % _ver)

    # 长度提示（不判 FAIL）：把每条拼好量字数。
    #
    # ★ 只量**含中文**的条目。英文不能按字符数卡：
    #   英文一个词平均 5-6 字符，142 字符才 ~25 个词，一行读得完；
    #   而中文 142 字就是实打实的长句。第一版不分语种，把三条英文
    #   （128/142/103 字符）全报成"偏长" —— 正是"误报训练人忽略检查"
    #   那个坑，自己又踩了一次。
    def _flush(buf):
        if buf and _CJK.search(buf) and len(buf) > 120:
            _STRUCT_HINT.append(len(buf))

    _b = None
    for _ln in _sec.split("\n"):
        _t = _ln.strip()
        if _t.startswith("- "):
            _flush(_b)
            _b = _t
        elif _b is not None and _t:
            _b += " " + _t
    _flush(_b)

if _STRUCT_BAD:
    fail("发布说明骨架",
         "%d 处：%s" % (len(_STRUCT_BAD), "；".join(_STRUCT_BAD[:3])))
elif _STRUCT_HINT:
    ok("发布说明骨架", "结构合规；%d 条偏长（最长 %d 字，STYLE 第 6 条是提示项）"
       % (len(_STRUCT_HINT), max(_STRUCT_HINT)))
else:
    ok("发布说明骨架", "%d 版均含日期/双语/分组，条目长度正常" % len(_recent))

# ㉕ CHANGELOG 最新一节的版本号必须等于 CMakeLists 的 project VERSION。
#
#   release.yml 在 tag 发布时若 CHANGELOG 缺当前版本节，以前只 ::warning，
#   release 照发、正文只剩校验和（P2-8）。护栏在这里补一层：
#   本地/CI 改文档时就能发现，不必等到发版。
_cver = re.search(r"project\(airplay_bridge\s+VERSION\s+([0-9.]+)", _cm)
_chg = read("CHANGELOG.md") or ""
_chgver = re.search(r"(?m)^## \[([^\]]+)\]", _chg)
if _cver and _chgver:
    if _cver.group(1) != _chgver.group(1):
        fail("版本三方一致",
             "CMakeLists VERSION=%s 但 CHANGELOG 最新节是 [%s] —— 发版前必须同步"
             % (_cver.group(1), _chgver.group(1)))
    else:
        ok("版本三方一致", "CMakeLists / CHANGELOG 均为 %s" % _cver.group(1))
elif not _cver:
    fail("版本三方一致", "CMakeLists.txt 里找不到 project(airplay_bridge VERSION …) 锚点")

# ㉖ 安装器传给 exe 的命令行参数，程序里必须真的解析。
#
#   这两处是一对**跨语言**的契约：.iss 用 Pascal 调
#   `AirPlayBridge.exe --uninstall-cleanup`，C++ 那边按字符串比较解析。
#   任一侧改名而另一侧没跟上，症状都很隐蔽：
#     · 卸载清理那侧：防火墙规则 / 开机自启项残留成指向已删文件的死记录，
#       用户重装后还会看到，且不知道该去哪清；
#     · 安装时那侧：装完连不上，每次启动都提示未被防火墙放行。
#   两边都不会报错，所以只能机械核对。
_iss = read("installer/airplay-bridge.iss") or ""
_cpp = read("src/app/airplay_bridge.cpp") or ""
if _iss and _cpp:
    # .iss 里的参数写法：Parameters: "--fix-firewall --quiet"
    _iss_params = sorted(set(re.findall(r'--[A-Za-z][A-Za-z0-9-]*', _iss)))
    _missing = [p for p in _iss_params if ('"%s"' % p) not in _cpp]
    if _missing:
        for _p in _missing[:8]:
            fail("安装器参数对齐", "iss 用了 %s，但程序里没有解析它的字面量" % _p)
    else:
        ok("安装器参数对齐",
           "iss 用到的 %d 个参数程序都解析（%s）"
           % (len(_iss_params), " ".join(_iss_params)))
else:
    fail("安装器参数对齐", "读不到 installer/airplay-bridge.iss 或 airplay_bridge.cpp")

# ㉗ README 的菜单示例里，延迟与音量必须等于配置默认值。
#
#   README 用一个菜单示意图告诉用户「装完大概长这样」，里面写着
#   「延迟  200 ms」「音量  45%」。这两个数字来自 config_store.h 的默认值 ——
#   改默认值而忘改 README，用户第一眼看到的示例就是假的（而且很难发现：
#   示例只是文字，跑程序不会报错）。机械核对一次，成本几乎为零。
_cfg_h = read("src/app/config_store.h") or ""
_readme_zh = read("README.zh-CN.md") or ""
if _cfg_h and _readme_zh:
    _lat = re.search(r"int\s+latencyMs\s*=\s*(\d+)", _cfg_h)
    _vol = re.search(r"int\s+volume\s*=\s*(\d+)", _cfg_h)
    _problems = []
    if _lat and ("延迟  %s ms" % _lat.group(1)) not in _readme_zh:
        _problems.append("延迟示例应为「延迟  %s ms」" % _lat.group(1))
    if _vol and ("音量  %s%%" % _vol.group(1)) not in _readme_zh:
        _problems.append("音量示例应为「音量  %s%%」" % _vol.group(1))
    if _problems:
        for _p in _problems:
            fail("README 默认值", _p + "（改默认值后记得同步 README）")
    else:
        ok("README 默认值",
           "延迟 %s ms / 音量 %s%% 与 config_store.h 一致"
           % (_lat.group(1) if _lat else "?", _vol.group(1) if _vol else "?"))
else:
    fail("README 默认值", "读不到 config_store.h 或 README.zh-CN.md")

# ㉘ README 的档位列表必须与代码里的档位数组一致。
#
#   延迟/音量档位是「改了代码但忘了改文档」的高发区：README 表格看起来
#   像规格说明，用户会照着它判断「我能不能调到 130」，而代码才是真值。
#   两边都是可解析的结构（代码是 `{ 130, "…" }`，README 是 `130 / 150 / …`），
#   直接比数值列表，比人工对照可靠。
def _levels_from_cpp(src, array_name):
    i = src.find(array_name + "[] = {")
    if i < 0:
        return []
    j = src.find("};", i)
    if j < 0:
        return []
    out = []
    for line in src[i:j].splitlines():
        m = re.match(r"\s*\{\s*(\d+)\s*,", line)
        if m:
            out.append(int(m.group(1)))
    return out


def _levels_from_readme(md, row_label):
    for line in md.splitlines():
        if line.startswith("| " + row_label + " |"):
            cols = [c.strip() for c in line.strip().strip("|").split("|")]
            if len(cols) < 2:
                return None
            cells = [c.replace("*", "").strip() for c in cols[1].split("/")]
            out = []
            for c in cells:
                c = c.replace("ms", "").replace("%", "").replace("秒", "").strip()
                if c in ("静音", "Off", ""):
                    out.append(0)
                elif re.fullmatch(r"\d+", c):
                    out.append(int(c))
                else:
                    return None
            return out
    return None


_bridge = read("src/app/airplay_bridge.cpp") or ""
_lat_code = _levels_from_cpp(_bridge, "kLatencyLevels")
_vol_code = _levels_from_cpp(_bridge, "kVolumeLevels")
_lat_doc = _levels_from_readme(_readme_zh, "延迟")
_vol_doc = _levels_from_readme(_readme_zh, "音量")
_level_problems = []
if _lat_code and _lat_doc != _lat_code:
    _level_problems.append("延迟档位 README=%s 代码=%s" % (_lat_doc, _lat_code))
if _vol_code and _vol_doc != _vol_code:
    _level_problems.append("音量档位 README=%s 代码=%s" % (_vol_doc, _vol_code))
if _level_problems:
    for _p in _level_problems:
        fail("README 档位一致", _p + "（改档位后记得同步 README 表格）")
else:
    ok("README 档位一致",
       "延迟 %s / 音量 %s 与代码一致" % (_lat_code, _vol_code))

# ㉙ PITFALLS 里点名的全局变量必须仍然存在。
#
#   踩坑记录经常靠「某某变量在哪儿、为什么会这样」来讲清楚一件事。
#   变量改名/删除后，这些说明会变成指路到空气里的话 —— 而文档不会报错。
#   这里只核对 `g_` 前缀的全局量（命名稳定、误报低）。
_pitfalls_md = read("docs/PITFALLS.md") or ""
if _pitfalls_md:
    _g_names = sorted(set(re.findall(r"\bg_[A-Za-z0-9_]+", _pitfalls_md)))
    _g_missing = [n for n in _g_names if n not in _blob]
    if _g_missing:
        for _n in _g_missing[:8]:
            fail("PITFALLS 变量名", "%s 在源码里找不到（改名/删除后要同步文档）" % _n)
    else:
        ok("PITFALLS 变量名",
           "%d 个 g_ 变量都能在源码里找到（%s）" % (len(_g_names), " ".join(_g_names)))

# ㉚ README 的「无极滑块范围」与待机档位必须与代码一致。
#
#   表格第三列写着「100–300」「0–100」，用户据此判断能不能调到某个值；
#   待机档位列表同理。这两处都改过（档位表加过 30/60/120/300），
#   而 README 是否跟上只能靠人眼 —— 所以机械比一次。
def _range_from_readme(md, row_label):
    for line in md.splitlines():
        if line.startswith("| " + row_label + " |"):
            cols = [c.strip() for c in line.strip().strip("|").split("|")]
            if len(cols) < 3:
                return None
            m = re.match(r"(\d+)\s*[–—-]\s*(\d+)", cols[2])
            if m:
                return (int(m.group(1)), int(m.group(2)))
            return None
    return None


def _range_from_cpp(src, func_marker):
    i = src.find(func_marker)
    if i < 0:
        return None
    j = src.find("showSliderDialog", i)
    if j < 0:
        j = len(src)
    block = src[i:j]
    mn = re.search(r"spec\.minValue\s*=\s*(\d+)", block)
    mx = re.search(r"spec\.maxValue\s*=\s*(\d+)", block)
    if not mn or not mx:
        return None
    return (int(mn.group(1)), int(mx.group(1)))


_dlg = read("src/ui/latency_dialog.cpp") or ""
_std_code = [t // 10 for t in _levels_from_cpp(_bridge, "kStandbyLevels")]
_std_doc = _levels_from_readme(_readme_zh, "无声音时待机")
_range_problems = []
for _label, _marker in (("延迟", "int showLatencyDialog"),
                        ("音量", "int showVolumeDialog")):
    _doc_r = _range_from_readme(_readme_zh, _label)
    _code_r = _range_from_cpp(_dlg, _marker)
    if _code_r and _doc_r != _code_r:
        _range_problems.append("%s 滑块范围 README=%s 代码=%s"
                               % (_label, _doc_r, _code_r))
if _std_code and _std_doc != _std_code:
    _range_problems.append("待机档位 README=%s 代码=%s" % (_std_doc, _std_code))
if _range_problems:
    for _p in _range_problems:
        fail("README 范围一致", _p + "（改范围/档位后记得同步 README）")
else:
    ok("README 范围一致",
       "延迟 %s / 音量 %s / 待机档位 %s 与代码一致"
       % (_range_from_readme(_readme_zh, "延迟"),
          _range_from_readme(_readme_zh, "音量"), _std_code))

# ㉛ README 里用「A › B」写出来的菜单路径，各段必须是代码里存在的菜单名。
#
#   菜单项改过好几次名（「修复连接问题」→「连接诊断」、「选择设备」并入「设备」…）。
#   README 里只要还留着旧名字，用户就会照着找一个不存在的菜单项 ——
#   而这是纯文本，编译器不会管。只查**书名号包起来的路径**，
#   避免把菜单示意图里的「延迟  200 ms  ›」这类带数值的行误判。
_menu_paths = re.findall(r"[「『]([^」』]*›[^」』]*)[」』]", _readme_zh)
_menu_segments = set()
for _path in _menu_paths:
    for _seg in _path.split("›"):
        _seg = _seg.strip()
        if _seg:
            _menu_segments.add(_seg)
if _menu_segments:
    _menu_missing = sorted(s for s in _menu_segments if s not in _blob)
    if _menu_missing:
        for _s in _menu_missing[:8]:
            fail("README 菜单路径", "「%s」在源码里找不到（菜单改名后要同步 README）" % _s)
    else:
        ok("README 菜单路径",
           "%d 段菜单名都能在源码里找到（%s）"
           % (len(_menu_segments), " / ".join(sorted(_menu_segments))))

# ㉜ 安装器的 AppId 必须保持原值。
#
#   AppId 是「这是同一个程序」的唯一凭据：改了之后 Windows 会当成另一个程序，
#   控制面板里出现两条安装项、旧的那条卸载不掉。而它在 .iss 里就是一串
#   GUID，看起来像占位符，很容易被「顺手清理」。
#   这里把它写成常量比对 —— 真要改，必须走一次显式修改（并接受后果）。
_APPID_EXPECTED = "{{B58BEA24-B1E5-4799-91D3-5DF384F6A7C0}"
_appid_m = re.search(r"(?m)^AppId=(.+?)\s*$", _iss)
if _appid_m:
    _appid_now = _appid_m.group(1).strip()
    if _appid_now != _APPID_EXPECTED:
        fail("安装器 AppId",
             "现在是 %s，期望 %s —— 改了会让控制面板出现两条安装项"
             % (_appid_now, _APPID_EXPECTED))
    else:
        ok("安装器 AppId", "与发布值一致（%s）" % _APPID_EXPECTED)
else:
    fail("安装器 AppId", ".iss 里找不到 AppId 行")

# ㉝ CHANGELOG 的分组标题只能是约定的那几个。
#
#   发布说明按「新增 / 修改 / 修复」分组，英文侧对应 Added / Changed / Fixed。
#   写成「变更」「优化」「其他」会让骨架检查失效、也让读者找不到落点。
_GROUP_ALLOWED = {"新增", "修改", "修复", "Added", "Changed", "Fixed"}
_first = re.search(r"(?m)^## \[", _chg)
if _first:
    _after = _chg[_first.start() + 3:]
    _next = re.search(r"(?m)^## \[", _after)
    _section = _after[:_next.start()] if _next else _after
    _groups = re.findall(r"(?m)^###\s+(.+?)\s*$", _section)
    _bad_groups = [g for g in _groups if g not in _GROUP_ALLOWED]
    if _bad_groups:
        for _g in _bad_groups:
            fail("发布说明分组", "「%s」不在允许的分组里（新增/修改/修复/Added/Changed/Fixed）" % _g)
    else:
        ok("发布说明分组", "本次分组：%s" % (" / ".join(_groups) if _groups else "（无）"))

# ㊳ 文档里提到的 `--xxx` 参数，程序必须真的解析。
#
#   这是 1.5.112 踩到的：--list 的提示里写了「可用 --host <地址> 直连」，
#   而源码当时并没有解析 --host —— 它「能用」纯粹是因为以 '-' 开头被忽略、
#   地址恰好落进位置参数。这种巧合一旦被别处改动破坏就静默失效。
#   把文档里所有 `--xxx` 捞出来逐个对照源码字面量，这类问题当场暴露。
_DOC_FILES = ["README.md", "README.zh-CN.md", "docs/DEVELOPMENT.md",
              "docs/WORKFLOW.md", "docs/PITFALLS.md", "docs/ARCHITECTURE.md"]
# 只扫「明确在讲本程序」的行：同一行出现 airplay_bridge，或参数表首列。
# 否则会把 cmake --build / git --stat 这类**别的程序**的参数也算进来（实测 8 条误报）。
_ALLOW_DOC_ONLY = {"--help"}   # 文档里用来解释「本程序不支持 --help」这类说法
_doc_params = set()
for _df in _DOC_FILES:
    for _line in (read(_df) or "").splitlines():
        # 本程序行 = 行首就是 airplay_bridge 命令，或参数表首列。
        # 注意不能用「行内出现 airplay_bridge」——`cmake --build … --target airplay_bridge`
        # 也满足，会把 cmake 的 --build/--config/--target 当成本程序参数（实测 3 条误报）。
        _is_ours = (_line.lstrip().startswith("| `--") or
                    re.match(r"^\s*(\./)?airplay_bridge(\.exe)?\s", _line) is not None)
        if not _is_ours:
            continue
        for _p in re.findall(r"(?<![\w-])(--[a-z][a-z0-9-]{2,})", _line):
            if _p not in _ALLOW_DOC_ONLY:
                _doc_params.add(_p)
_doc_missing = sorted(p for p in _doc_params if ('"%s"' % p) not in _cpp)
if _doc_missing:
    for _p in _doc_missing[:8]:
        fail("文档参数对齐", "%s 在文档里出现，但程序没有解析它" % _p)
else:
    ok("文档参数对齐",
       "文档提到的 %d 个参数都能在源码里找到（%s）"
       % (len(_doc_params), " ".join(sorted(_doc_params))))

# ㊴ 反向也要一致：源码解析的公开参数，文档表里要有。
#
#   上一条防的是「文档写了但没实现」，这条防「实现了但没文档」。
#   后者更隐蔽：用户永远不知道有这个开关，而维护者也容易忘。
#   只看「形如 a == "--xxx"」的解析分支（内部提权入口另有白名单）。
_PARAM_DOC_ONLY = {"--quiet", "--fix-firewall", "--clean-firewall-rules",
                   "--uninstall-cleanup", "--last"}
_impl_params = set(re.findall(r'==\s*"(--[a-z][a-z0-9-]{2,})"', _cpp))
_impl_missing_doc = sorted(p for p in _impl_params
                           if p not in _doc_params and p not in _PARAM_DOC_ONLY)
if _impl_missing_doc:
    for _p in _impl_missing_doc[:8]:
        fail("参数文档覆盖", "源码解析了 %s，但文档里没写" % _p)
else:
    ok("参数文档覆盖",
       "%d 个公开参数都在文档里（%s）"
       % (len(_impl_params), " ".join(sorted(_impl_params))))

# ㊵ 安装脚本 [Files] 里列出的源文件必须真实存在。
#
#   打包时才发现在 .iss 里写了个不存在的文件，代价是整条 release 流水线
#   白跑一遍（而且报错在 ISCC 那一行，不直观）。本地查一次成本几乎为零。
#   只查仓库内的相对路径（`..\README.md` 这类）；`..\build\Release\*.exe`
#   是 CI 现场产物，跳过。
_iss_files = re.findall(r'(?m)^Source:\s*"([^"]+)"', _iss)
_missing_iss_files = []
for _src in _iss_files:
    if "*" in _src or "build" in _src.replace("\\", "/"):
        continue
    _rel = _src.replace("\\", "/")
    while _rel.startswith("../"):
        _rel = _rel[3:]
    _rel = "installer/" + _rel if not _rel.startswith("installer/") else _rel
    _cand = _rel.replace("installer/", "", 1)
    if not (os.path.exists(os.path.join(ROOT, _cand)) or
            os.path.exists(os.path.join(ROOT, "installer", _cand))):
        _missing_iss_files.append(_src)
if _missing_iss_files:
    for _s in _missing_iss_files[:8]:
        fail("安装器源文件", "%s 不存在（[Files] 会在打包时失败）" % _s)
else:
    ok("安装器源文件", "%d 个 Source 路径都能找到" % len(_iss_files))

# ㊶ README 引用的本地图片必须存在。
#
#   README 顶部那枚图标是 `src/icons/preview_connected.png`。图标改名/搬家、
#   或者清理仓库时顺手删掉，GitHub 上就是一个破图标记 —— 而 CI 不会报错。
_readme_all = (read("README.md") or "") + (read("README.zh-CN.md") or "")
_local_imgs = set(re.findall(r'(?:src|href)="([^"#:]+\.(?:png|jpe?g|svg|gif))"', _readme_all))
_missing_imgs = [p for p in sorted(_local_imgs)
                 if not os.path.exists(os.path.join(ROOT, p.replace("/", os.sep)))]
if _missing_imgs:
    for _p in _missing_imgs[:8]:
        fail("README 图片", "%s 不存在" % _p)
elif _local_imgs:
    ok("README 图片",
       "%d 个本地图片引用都存在（%s）"
       % (len(_local_imgs), " ".join(sorted(_local_imgs))))
else:
    ok("README 图片", "无本地图片引用")

# ㊷ 托盘常驻提示：每个 setAdvice 的 key 都必须有清除路径。
#
#   2026-12-07 实锤过这个坑：`no-device` / `mute-healed` 只设不清，
#   连上之后那行还挂在 tooltip 里，与「已连接」同时显示。
#   常驻提示的生命周期必须成对，否则就是「说了不收回」。
_advise_set = set(re.findall(r'setAdvice\(\s*"([^"]+)"', _cpp))
_advise_clear = set(re.findall(r'clearAdvice\(\s*"([^"]+)"', _cpp))
# 有意的「持久提示」：描述的是**本次运行的既定模式**，随进程退出自然消失，
# 不需要显式清除。要进这个名单必须写清楚为什么它不会过期。
_ADVISE_PERSISTENT = {
    # 已判定「本机驱动会随静音掐掉环回」，本次运行不再自动静音 —— 状态不会回退
    "mute-nosignal",
    # 本次运行未装虚拟声卡，电脑与设备会同时出声 —— 装完要重启才重新判定
    "virtual-cable",
    # 本次启动的配置来自备份恢复 —— 是「本次运行的既定事实」，
    # 用户改任何设置都会重新保存、下次启动自然就没有这条了
    "config-recovered",
}
_advise_stuck = sorted(_advise_set - _advise_clear - _ADVISE_PERSISTENT)
if _advise_stuck:
    for _k in _advise_stuck:
        fail("提示生命周期", "setAdvice(\"%s\") 没有对应的 clearAdvice —— 会一直留在 tooltip 里" % _k)
else:
    ok("提示生命周期",
       "%d 个提示都有清除路径（%s）"
       % (len(_advise_set), " ".join(sorted(_advise_set))))

# ㊸ ARCHITECTURE 的模块表要覆盖 src/ 下的每个源文件。
#
#   接手项目的人第一眼看的就是这张表；表里没有的文件，等于「不存在」。
#   实际查过一次：20 个源文件不在表里（都是抽出来可单测的小头文件），
#   于是「为什么会有 log_stamp.h」这种问题只能靠翻代码。
#   判据放得很松：只要文档里出现过文件名（不含扩展名）就算覆盖 ——
#   这里要的是「有没有被提到」，不是排版是否完美。
_arch_md = read("docs/ARCHITECTURE.md") or ""
_missing_in_arch = []
for _root, _dirs, _files in os.walk(os.path.join(ROOT, "src")):
    for _f in sorted(_files):
        if not _f.endswith((".h", ".cpp")):
            continue
        if _f.endswith("_test.cpp") or _f.endswith(".rc"):
            continue
        _stem = os.path.splitext(_f)[0]
        if _stem not in _arch_md:
            _missing_in_arch.append(_f)
if _missing_in_arch:
    for _f in _missing_in_arch[:10]:
        fail("架构文档覆盖", "%s 没在 ARCHITECTURE.md 里出现" % _f)
    if len(_missing_in_arch) > 10:
        fail("架构文档覆盖", "…另有 %d 个文件未收录" % (len(_missing_in_arch) - 10))
else:
    ok("架构文档覆盖", "src/ 下全部源文件都在模块表里出现")

# ㊹ 配置恢复的通知钩子必须在主程序里注册。
#
#   `config_store` 提供两个钩子（恢复成功 / 恢复写回失败），它们自己不写日志。
#   主程序忘了注册的话，恢复会**完全静默** —— 用户的设置退回上一份，而他
#   既看不到日志也看不到提示，只会觉得「程序把我的设置改了」。
#   这里只需确认 airplay_bridge.cpp 里出现了注册调用。
if "setConfigRecoveredHook(" not in _cpp:
    fail("配置恢复通知", "airplay_bridge.cpp 没有注册 setConfigRecoveredHook —— 恢复会静默发生")
elif "setConfigRecoverFailHook(" not in _cpp:
    fail("配置恢复通知", "airplay_bridge.cpp 没有注册 setConfigRecoverFailHook")
else:
    ok("配置恢复通知", "成功与失败两个钩子都已在主程序注册")

# ㊹b 保存失败的提示必须能撤回：注册了失败钩子就要注册成功钩子。
#
#   只挂不撤的提示会永远留在 tooltip 上（磁盘满之后清出空间、保存恢复，
#   提示却还挂着，与事实相反）。生命周期成对是硬要求。
if "setConfigSaveFailHook(" in _cpp and "setConfigSaveOkHook(" not in _cpp:
    fail("配置保存提示", "注册了 setConfigSaveFailHook 却没有 setConfigSaveOkHook —— 提示无法撤回")
else:
    ok("配置保存提示", "保存失败与成功的钩子成对注册")

# ㊺ 「配置文件」章节必须同时说明 .bak 与 .corrupt。
#
#   这两个文件是数据安全的关键：`.bak` 是恢复源，`.corrupt` 是现场留证。
#   文档只写「配置存在 bridge_config.json」的话，用户看到目录里多出两个
#   陌生文件会以为中了毒；而维护者也可能不知道恢复依赖 .bak。
_dev = read("docs/DEVELOPMENT.md") or ""
if "## 配置文件" in _dev:
    _missing_terms = [t for t in (".bak", ".corrupt") if t not in _dev]
    if _missing_terms:
        fail("配置文档完整", "「配置文件」章节里没提到 %s" % " / ".join(_missing_terms))
    else:
        ok("配置文档完整", ".bak 与 .corrupt 都有说明")
else:
    fail("配置文档完整", "DEVELOPMENT.md 里找不到「## 配置文件」章节")

# ㊻ 滑块窗口里不许出现会立刻下发网络命令的调用。
#
#   `setVolume` / `setLatencyMs` 背后是 RAOP 的 SET_PARAMETER 与握手参数 ——
#   都不是本地变量。滑块拖动是 60~120 次/秒的事件，一旦在 paint/拖动路径里
#   调到它们，就是一秒几十条 RTSP 打到接收端（详见 DECISIONS D18）。
#   这条检查只覆盖「明显写在 dialog 里」的情况，防的是顺手加一行。
_dlg_src = read("src/ui/latency_dialog.cpp") or ""
_dlg_forbidden = [name for name in ("setVolume(", "setLatencyMs(", "setQualityLevel(")
                  if name in _dlg_src]
if _dlg_forbidden:
    for _n in _dlg_forbidden:
        fail("滑块不与网络直连", "latency_dialog.cpp 里出现了 %s —— 拖动会变成网络命令风暴" % _n)
else:
    ok("滑块不与网络直连", "对话框只负责取值，网络命令由调用方在「应用」后发一次")

# ㊼ 菜单「列表可能已过期」的阈值必须大于缓存有效期。
#
#   两个常量管的是不同的事：kDeviceCacheMaxAgeMs（30 秒）决定「重连时要不要
#   重新扫描」；kDeviceMenuStaleMs 决定「菜单里要不要提示列表可能陈旧」。
#   如果后者反而更小，菜单几乎每次打开都在喊过期 —— 提醒退化成噪音。
_cache_age = re.search(r"kDeviceCacheMaxAgeMs\s*=\s*([0-9*\s]+);", _bridge)
_menu_age = re.search(r"kDeviceMenuStaleMs\s*=\s*([0-9*\s]+);", _bridge)
def _eval_ms(expr):
    try:
        return eval(expr.replace(" ", ""), {"__builtins__": {}}, {})
    except Exception:
        return None


if _cache_age and _menu_age:
    _a, _b = _eval_ms(_cache_age.group(1)), _eval_ms(_menu_age.group(1))
    if _a is None or _b is None:
        fail("设备列表提示阈值", "两个常量解析失败（kDeviceCacheMaxAgeMs / kDeviceMenuStaleMs）")
    elif _b <= _a:
        fail("设备列表提示阈值",
             "菜单提示阈值(%s) 不大于缓存有效期(%s) —— 提示会变成噪音" % (_b, _a))
    else:
        ok("设备列表提示阈值", "菜单提示 %s ms > 缓存有效期 %s ms" % (_b, _a))
else:
    fail("设备列表提示阈值", "源码里找不到 kDeviceCacheMaxAgeMs / kDeviceMenuStaleMs")

# ㊽ 托盘初始 tooltip 不许写死中文。
#
#   这一刻还没问用户选哪种语言（首启引导在托盘创建之后），写任何状态词
#   都必然有一半用户看到看不懂的字 —— 曾经就是硬编码「AirPlay Bridge - 未连接」，
#   英文用户首启第一眼是中文。判据：`tray.create("...")` 的实参必须是纯 ASCII。
_tray_create = re.search(r"tray\.create\(([^)]*)\)", _cpp)
if _tray_create:
    _arg = _tray_create.group(1).strip()
    if _arg.startswith('"'):
        # 字面量：必须是纯 ASCII（中文状态词要等语言选定后才能出现）
        if any(ord(ch) > 127 for ch in _arg):
            fail("托盘初始文案", "tray.create(%s) 里有非 ASCII 字符 —— 此时语言还没选定" % _arg)
        else:
            ok("托盘初始文案", "初始 tooltip 是中性字面量（%s）" % _arg)
    else:
        # 常量/变量：假定它在中性化定义处（kAppDisplayName = "AirPlay Bridge"）
        ok("托盘初始文案", "初始 tooltip 用常量（%s），不含语言相关文案" % _arg)
else:
    fail("托盘初始文案", "源码里找不到 tray.create(...)")

# ㊾ 切换界面语言的分支必须重设 tooltip。
#
#   tooltip 与常驻提示都是**已经翻译好的成品文本**，不是"看着就翻译"的。
#   只调 setLang 不重算的话，用户切到英文后悬停托盘看到的还是中文 ——
#   要等下一次连接状态变化才会变，而他很可能就是在确认"切成功了没有"。
_lang_i = _cpp.find('id == MENU_LANGUAGE_EN')
if _lang_i < 0:
    fail("语言切换一致性", "源码里找不到语言切换分支")
else:
    _lang_end = _cpp.find("return;", _lang_i)
    _lang_block = _cpp[_lang_i:_lang_end if _lang_end > _lang_i else _lang_i + 2000]
    _missing = [x for x in ("setTooltip(", "clearAdvice(") if x not in _lang_block]
    if _missing:
        fail("语言切换一致性",
             "切换分支里缺少 %s —— 界面文本会留在旧语言" % " / ".join(_missing))
    else:
        ok("语言切换一致性", "切换后重设 tooltip 并清掉常驻提示")

# ---------------------------------------------------------------- 输出

print("")
print("文档声明 vs 代码真值")
print("=" * 46)
n_fail = 0
for status, name, detail in results:
    if status == "FAIL":
        n_fail += 1
    print("  [%-4s] %-28s %s" % (status, name, detail))
print("=" * 46)
print("  共 %d 项，%d 项不一致" % (len(results), n_fail))
if n_fail:
    print("")
    print("  修法：改文档去对齐代码，或者改代码后同步文档。")
    print("  如果是有意去掉/改写了某条声明，请同步更新 tools/check_docs.py 的锚点。")
print("")
sys.exit(1 if n_fail else 0)
