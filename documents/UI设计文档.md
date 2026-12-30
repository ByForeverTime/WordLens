# WordLens · UI 设计文档

> 版本：v0.1（供评审，确认后再进入 `src/app/` 实现）
> 对应实现：Win32 分层窗口 + GDI / GDI+ + `UpdateLayeredWindow`，C++17、零第三方库

---

## 1. 设计目标与形态

- **固定右上角落脚**：默认常驻屏幕右上角（可拖动、位置写入 `%LOCALAPPDATA%\WordLens\pos.json`），不贴靠候选窗。好处是彻底规避候选窗抖动、多屏夹取、开始菜单/搜索面板遮挡等系统限制。
- **零打断**：默认鼠标穿透或仅顶栏/按钮可交互；显示不抢焦点；不模拟按键、不改写输入法。
- **一眼可读**：中文候选与英文释义主次分明，长释义单行省略、双行完整；结果来自 `Translator::renderIme()` / `renderPrefix()` 产出的 `DisplayRow[]`。

### 1.1 面板结构

```text
┌────────────────────────────────────────────────────────┐  ← 宽 440px（100% DPI）
│ ● 模式一 · 输入中              ship         [设置] [×] │  ← 顶栏 30px；× 仅隐藏面板
├────────────────────────────────────────────────────────┤
│ 1  视频         video                                  │
│ 2  适配         adaptation                             │  ← 候选行，单行 34px / 双行 54px
│ 3  ship         [ʃip] n. 船, 舰; vt. 以船运送, 装船... │     最多 7 行
│ 4  船舶         shipping; boats                        │
│ 5  你好         hi; hello                        ★      │
├────────────────────────────────────────────────────────┤
│ F11 开关 · F12 切换模式                      离线词典  │  ← 底栏 24px
└────────────────────────────────────────────────────────┘
```

| 区域 | 尺寸（100% DPI） | 内容 |
|---|---|---|
| 宽度 | 440 px | 固定；内容超长时省略号截断 |
| 顶栏 | 30 px | 模式状态点 + 模式名 + 当前键入串（`composition`）+ 设置/关闭入口 |
| 候选行 | 单行 34 px / 双行 54 px | 编号(22 px) + 源词(≥78 px) + 释义(自适应) + 来源标记 |
| 底栏 | 24 px | 快捷键提示 + 词典/后端状态；等待态显示「等待输入…（模式一）」 |
| 圆角 / 边距 | 8 px 圆角，左右 12 px 内边距 | 与 Win11 浮窗风格一致 |

高度 = `30 + 行数 × 34(或54) + 24 + 8`；7 行单行约 300 px、双行约 440 px。面板变高超出屏幕时自动夹回屏内。

---

## 2. 两种模式的视图

| 模式 | 顶栏标识 | 数据源 | 示例（`ship` / `spin`） |
|---|---|---|---|
| **模式一 · IME 候选翻译** | `● 模式一 · 输入中` + 拼音串 | `Translator::renderIme(CandidateSnapshot, 7)` | `视频→video`、`适配→adaptation`、`ship→[ʃip] n. 船, 舰...` |
| **模式二 · 英文前缀补全** | `● 模式二 · 英文补全` + 字母串 | `Translator::renderPrefix(letters, 7)` | `spin→[spin] n. 旋转...`、`spindle→...`、`spine→...` |

- **单行布局**：源词列宽取本屏最长源词，与释义左对齐；适合快速扫读。
- **双行布局**：源词独占一行，释义缩进 22 px 于下一行；适合较长释义（英→中音标+多义）。
- **编号**：对应输入法候选序号 1–7；设置里可关闭（模式二仅作排序序号）。
- **等待态**：候选为空或字母串为空时显示「等待输入…（当前：模式一/模式二）」，不显示空白面板。

### 2.1 来源标记（`DisplayRow::tag`）

| 标记 | 含义 | 展示 |
|---|---|---|
| 空 | 本地词典命中 | 正常释义色 |
| `★` | 用户单词本命中（最高优先级，短路） | 行尾强调色标记 |
| `≈` | 外部在线翻译后端 | 释义前缀 `≈` |
| `AI` | 大模型主动触发结果 | 释义前缀 `AI` |

---

## 3. 视觉规范

### 3.1 主题（3 选，默认「跟随系统」）

| 选项 | 行为 |
|---|---|
| **跟随系统（默认）** | 自动检测系统深浅色，选用下方「浅色」或「暗色」色板；Win 读 `HKCU\...\Themes\Personalize\AppsUseLightTheme`，macOS 读 `NSAppearance` |
| **浅色** | 固定使用浅色色板 |
| **暗色** | 固定使用暗色色板 |

| 色板 | 背景 bg | 顶栏 bar | 边框 border | 主文字 zh | 释义 en | 次文字 sub | 强调 accent | 选中行 sel |
|---|---|---|---|---|---|---|---|---|
| 浅色 | `#FFFFFF` | `#F1F4F8` | `#B9C3D0` | `#0B0E12` | `#1E2732` | `#54606D` | `#0B5CC4` | `#E3EAF3` |
| 暗色 | `#121418` | `#1A1E24` | `#3A424E` | `#F5F7FA` | `#DBE4F0` | `#9AA5B3` | `#7FB3FF` | `#262C35` |

> 色板参考已验证的同类实现，实测在浅色/深色桌面下均可读；透明模式给文字加深色描边。

### 3.2 字体与字号

- 中文字体：`Microsoft YaHei UI Bold`（微软雅黑粗体），英文/音标：`Microsoft YaHei UI`；符号用 `Segoe UI Symbol`；
- 基准中文 15 pt、英文 13 pt（英文字号比例 0.8× / 0.9× / 1.0× / 1.15× 可调）；
- 字号档位：紧凑 14 pt / 标准 15 pt / 放大 17 pt；DPI 缩放 `pt × 1.3333 × scale`。

---

## 4. 交互规范

1. **总开关 F11**（可自定义）：开启显示面板、启动当前模式后端；关闭缩到右下角托盘（面板隐藏、停 UIA/OCR/字母采集、仅留极轻哨兵）。模式一下输入到一半按 F11，立即补读当前候选并显示。
2. **模式切换 F12**（可自定义）：严格二选一在模式一/模式二间切换，清上一模式残留、刷新面板顶栏标识。
3. **热键冲突**：`RegisterHotKey` 注册失败或被前台程序抢占时，托盘气泡提示并引导在设置里改键。
4. **焦点纪律**：`WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED`。**显示/隐藏动作绝不抢焦点**；面板可命中鼠标以支持点击交互（点击面板可能使当前组字提交，固定面板下可接受）。
5. **拖动与位置记忆**：按住顶栏空白处拖动，`SetWindowPos` 更新；位置写 `pos.json`。
6. **顶栏 `×` 与托盘右键**：顶栏 `×` 仅**隐藏面板并暂停当前显示**（程序继续驻留托盘，F11 可再唤出）；**彻底退出程序只放在托盘右键菜单**「退出」。托盘右键菜单：显示/隐藏、切换模式、设置、退出。
7. **点击行复制释义**：点击任意候选行，把该行 `DisplayRow::gloss`（无释义时取 `source_text`）写入系统剪贴板，行短暂高亮反馈；Win 用 `OpenClipboard/CF_UNICODETEXT`，macOS 用 `NSPasteboard`。
8. **设置窗口**（顶栏 `[设置]` 或托盘右键「设置…」打开，580×570 原生 TabControl 三页签，「保存并关闭」立即生效并持久化到 `settings.json`）：
   - **常规与快捷键**：主题（**浅色 / 暗色 / 跟随系统**，默认跟随系统）、布局、字号、英文字号比例、候选编号、不透明度下拉框（**50%–100%**，5% 步进，默认 100% 不透明；兼容旧版任意整数值）、点击行复制、**开机自启动**（`HKCU\...\Run`）、默认模式、面板宽度/最大行数；F1–F12 热键 + Ctrl/Alt/Shift 修饰键自定义（冲突时自动启用键盘钩子兜底），底部「恢复默认」与「保存」（保存后不关闭窗口）；
   - **日志与词库**：诊断日志开关（默认关闭）、级别（Error/Warn/Info/Debug）、自定义日志路径（默认空 → `%LOCALAPPDATA%\WordLens\panel.log`）、轮转上限（默认 512 KB）；用户单词本路径（默认空 → `%LOCALAPPDATA%\WordLens\user_wordbook.tsv`）、「打开 / 创建单词本」（缺失时生成带示例注释的 UTF-8 BOM 空模板）；
   - **高级**：主循环刷新间隔（80 ms）、UIA 活跃/静止轮询（120/300 ms）、空候选确认次数（3 次）、每行释义条数（3 条）、输入结束清屏延迟（**1500 ms**，300–10000 ms 可调；距最后一次按键达到该值即清空翻译）；
   - 尚未实现（后续）：开机自启、排除应用列表（模式二在密码框/网银/终端自动停用）。

---

## 5. GDI 实现要点（零第三方库）

- `WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW` + `UpdateLayeredWindow(ULW_ALPHA)`；`AC_SRC_ALPHA` 要求**预乘 alpha**（RGB 乘以 alpha），否则透明背景会发白。
- `UpdateLayeredWindow` 的 `SourceConstantAlpha` 由不透明度换算（50% → 128，100% → 255），圆角外像素 alpha 保持 `0`、圆角内为 `255`，保证任意档位下窗口仍可命中鼠标与拖动。
- 类光标显式设为 `IDC_ARROW` 并拦截 `WM_SETCURSOR`，否则鼠标移上会继承系统沙漏。
- 无边框窗口先 `-alpha 0 → 定位 → -alpha 1`，杜绝左上角闪一帧。
- 进程 `SetProcessDpiAwareness(2)`（PerMonitorV2），全程物理像素 `SetWindowPos`，不混用 DIP。
- 渲染去重：`(mode, composition, tuple(source_text, gloss, tag))` 未变则不重绘；单一 80 ms 调度链。
- 底栏状态、等待态、来源标记均只重绘变化时更新。

---

## 6. 跨平台实现与差异

核心原则：**业务逻辑、状态机、词典、翻译、UI 数据结构 100% 可移植；只有窗口、托盘、热键、输入监听、剪贴板、深浅色检测属于平台层**。

### 6.1 分层与接口

```text
src/core/       # 纯 C++17，已可移植：types / state_machine / dictionary / translator / wordbook / ime_adapter
src/app/        # 可移植应用编排：配置模型、主题枚举、80ms 唯一调度链、DisplayRow 生成
src/platform/
  ├─ platform.hpp    # 跨平台抽象接口（KeyCode / ThemePreference / IOverlayView / IPlatformServices）
  ├─ win/            # 本轮实现：Win32 分层窗口、托盘、RegisterHotKey、WH_KEYBOARD_LL、UIA、剪贴板、主题
  └─ mac/            # AppKit 非激活面板、菜单栏、Carbon 热键、NSEvent、搜狗 AX 读取器
```

`src/platform/platform.hpp` 定义：

| 接口 | 职责 | Win 实现 | macOS 实现 |
|---|---|---|---|
| `IOverlayView` | 显示、隐藏、渲染、复制、拖动、设置 | `WS_EX_LAYERED` + `UpdateLayeredWindow` | 无边框非激活 `NSPanel` + `NSView` 绘制 |
| `IPlatformServices::registerHotkey` | 全局热键（平台无关 `KeyCode`） | `RegisterHotKey`（F11/F12 + 自定义） | Carbon `RegisterEventHotKey` |
| `IPlatformServices::initTray` | 托盘图标与右键菜单（显示/隐藏、切模式、设置、退出） | `Shell_NotifyIcon` + `WM_RBUTTONUP` 菜单 | `NSStatusItem` + `NSMenu` |
| `IPlatformServices::setClipboard` | 点击行复制释义 | `OpenClipboard` / `CF_UNICODETEXT` | `NSPasteboard` |
| `IPlatformServices::isSystemDark` | 跟随系统深浅色 | 注册表 `AppsUseLightTheme` | `NSAppearance` |
| `IPlatformServices::startInputMonitor` | 英文字母流 | `WH_KEYBOARD_LL` + `WINEVENT_OUTOFCONTEXT` | `NSEvent` 全局监听，安全输入时暂停 |
| `ICandidateProvider` | 候选快照 | `MsPinyinUiaProvider`（COM UIA） | `MacProvider` 路由到搜狗 AX 或实验性苹果简体拼音 AX |

### 6.2 平台无关的配置模型（`UiSettings`）

`ThemePreference{ Light, Dark, FollowSystem }`（默认 `FollowSystem`）、`LayoutMode{ SingleLine, DoubleLine }`、`font_size`、`en_ratio`、`show_numbers`、`opacity`（50–100，默认 100；兼容旧版 `transparent` 布尔项）、`hotkey_toggle`、`hotkey_mode`、`initial_mode`；序列化为 `%LOCALAPPDATA%\WordLens\settings.json`（macOS 映射到 `~/Library/Application Support/WordLens/`），由 `src/app/` 统一管理。

### 6.3 面板交互与 macOS 规格

1. 主题 3 选（浅色 / 暗色 / 跟随系统），**默认跟随系统**；
2. 顶栏 `×` 仅隐藏面板；退出用 Windows 托盘右键菜单或 Mac 菜单栏的「退出词镜」；
3. 支持点击候选行复制释义（含短暂高亮反馈）；
4. Mac 按点布局：默认宽 440、最多 7 行，可设 320–700 点和 3–10 行。顶栏 30、底栏 24、单行 34、双行 54。拖动记住左上角，行数变化向下展开并限制在屏幕可用区域。
5. Mac 底栏用 `⌃`、`⌥`、`⇧` 表示 Control、Option、Shift。保存后立即刷新可见面板，不清空候选，也不强制显示已隐藏的窗口。快捷键冲突时尝试恢复旧绑定。
6. Mac 设置分为「常规与快捷键」「日志与词库」「高级」。采样参数对应 AX 而非 Windows UIA；启动模式下次启动生效。Windows 登录自启与钩子兜底不适用于当前 Mac 版。
