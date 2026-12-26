# WordLens（词镜）

Windows 上的**零注入、离线优先**双模式输入辅助工具：打字时在候选栏旁直接看到中英互译；不打字时也能按英文前缀查常见单词与中文释义。

- **零注入**：不向任何目标进程注入 DLL，不改写输入法，不吞键、不模拟上屏
- **C++17 · 零第三方库**：核心主路径仅依赖 Windows SDK
- **离线优先**：本地词典即时查询，外部翻译默认关闭
- **可扩展**：输入法读取与翻译后端均通过接口/插件接入，主程序不关心具体实现

## 功能

### 模式一：IME 候选翻译

用 Windows 自带微软拼音打字，读取候选栏内容并实时给出：

| 输入 | 候选 | 展示 |
|---|---|---|
| `ship` | `视频 / 适配 / ship` | `视频 → video; footage`、`适配 → fit; adapt`、`ship → [/ʃɪp/] 船; 舰` |

### 模式二：英文前缀补全

无输入法时直接输入英文前缀，按常见度列出规范英文单词及中文释义：

| 输入 | 展示 |
|---|---|
| `spin` | `spin → [/spɪn/] 旋转; 纺纱`、`spine → 脊柱`、`spindle → 纺锤` |

两种模式**严格二选一，无自动判定**。

### 快捷键与开关

| 按键 | 作用 |
|---|---|
| **F11**（默认，可自定义） | 总开关：应用启动后默认显示主面板并开启功能；按一下收起到 Windows 右下角托盘并停止全部功能，再按恢复 |
| **F12**（默认，可自定义） | 在模式一与模式二之间切换，即时生效 |

- **输入中途按 F11 开启立即生效**：例如打到 `ship` 时按 F11，会立即补读当前候选栏并展示，无需重新敲字。
- **底栏热键实时同步**：面板底栏显示当前实际热键（含 Ctrl/Alt/Shift 修饰键），在设置中改键并保存后立即刷新，无需重启。
- **启动即时显示**：按热键开启时立即画出等待帧并定位到当前显示器右上角（实测约 60 ms），词典在后台加载，不再出现先闪在左上角、2 秒后才跳到右上角的情况。
- **热键冲突兜底**：`RegisterHotKey` 失败（如 F12 已被其他程序全局占用，`ERROR_HOTKEY_ALREADY_REGISTERED`）时，自动改由全局键盘钩子识别 F11/F12，并向自身消息窗口投递 `WM_HOTKEY`；不吞键、不在钩子回调里做窗口操作。仍可在设置中自定义热键。
- **词典懒加载**：关闭态不加载词典（空载私有内存约 2.5 MB、CPU 近零）；首次按 F11 开启时后台一次性加载 CC-CEDICT + ECDICT（约 2.2 s CPU，常驻约 175 MB）。
- **模式二严格受总开关门控**：关闭态绝不采集字母、绝不做前缀补全。

### 翻译优先级

```
用户单词本（★，默认空） → CC-CEDICT / ECDICT → 本地增强 → 外部 HTTP → 外部大模型
```

- **用户单词本优先级最高**：可自行填充生僻词、领域词、或不想发往外部翻译请求的词；**一旦命中立即短路**，不查本地词典、不触发任何外部请求，结果标 `★`。
- 默认位置 `%LOCALAPPDATA%\WordLens\user_wordbook.tsv`，首次启动自动创建带示例注释的空模板（UTF-8 TSV，无生效词条）；在设置「日志与词库」页可点「打开 / 创建单词本」直接用记事本编辑，或指定自定义路径。格式 `方向<Tab>词语<Tab>释义[<Tab>备注]`，方向 `zh2en` / `en2zh`，`#` 开头为注释；保存设置后立即生效。
- 外部翻译（HTTP / AI 大模型 / 其他词库）通过 `IDictionaryBackend` 接入，默认关闭、显式开启。

## 下载便携版（无需编译环境）

在 GitHub 仓库的 **Releases** 页面下载 `WordLens-Windows-x64.zip`：

1. 解压到任意目录（建议路径不含特殊字符），保持 `WordLens.exe` 与 `dict/` 同级。
2. 双击 `WordLens.exe`，右下角托盘出现 W 图标；默认处于关闭状态。
3. 按 **F11** 开启功能并显示面板，再按 F11 缩回托盘（功能关闭）；按 **F12** 切换模式一/模式二。
4. 顶栏 `×` 仅隐藏面板，彻底退出请托盘右键「退出」。

便携版特点：

- **免安装**：Release 以 `/MT` 静态链接 CRT，目标机无需安装 VC++ 运行库，也不需要 Python / .NET。
- **完全离线**：词典（`dict/cedict.txt`、`dict/ecdict.csv`）与授权声明已随包，不联网、不上传输入内容。
- **仅 Windows 10/11 x64**；包内 `使用说明.txt` 提供中文快速上手。`ime_probe.exe` 仅作为源码构建中的开发诊断工具，不包含在发布包内。

## 开源与 GitHub Release 发布

代码以 MIT 授权（见 `LICENSE`），词典数据授权独立（见 `dict/NOTICE.md` 的 CC BY-SA 4.0 与 `dict/ECDICT-NOTICE.md` 的 MIT）。

本地一键打包（需 VS/MSVC + CMake），**双击 `package.bat` 或命令行执行**：

```bat
.\package.bat
```

它是 `tools\package_release.ps1` 的薄封装，省去 `-ExecutionPolicy Bypass`；参数会原样透传（如 `.\package.bat -SkipFetch`），设置 `BUILD_NO_PAUSE=1` 可跳过结束时的暂停。等价的 PowerShell 调用：

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\package_release.ps1
```

脚本会：下载缺失词典（`tools/fetch_dict.ps1`）→ 以 `/MT` 构建 Release → 运行单元测试 → 生成 `dist\WordLens-Windows-x64.zip`。脚本自动探测 `cmake.exe` 与最新 Visual Studio 生成器，无需手动打开开发者命令环境；**构建中间目录放在工程下 `build-release\release_<时间戳>_<PID>`，最终 zip 放在工程下 `dist\WordLens-Windows-x64.zip`**（两者均已被 `.gitignore` 忽略）。每次使用唯一目录做干净构建且不删除任何目录，避免旧 `.obj/.lib` 混用（`LNK2001`）以及删除被占用目录导致的 `cl.exe` 退出码 5 / `MSB8066`；若工程路径移到中文目录，构建目录会自动回退到 `%LOCALAPPDATA%\WordLensBuild\`（规避 MSVC `LNK1201`）。编译采用串行（`/m:1`）并在失败时自动换新目录重试最多 3 次，以规避杀软/Windows 搜索索引器对 `cl.exe` 的瞬时拦截；若持续报 `cl.exe` 退出码 5，可将工程目录加入 Windows 安全中心排除项。旧构建目录可自行在 `build-release\` 清理。

首次开源到 GitHub：

```bash
git remote add origin https://github.com/<你的账号>/WordLens.git
git branch -M main
git push -u origin main
```

之后每次发版只需打 tag，`.github/workflows/release.yml` 会自动拉取词典、构建、跑测试、打包并上传 Release 资产：

```bash
git tag v1.0.0
git push origin v1.0.0
```

> 词典数据约 73 MB，未纳入 git（由 `.gitignore` 忽略），CI 在打包时从 CC-CEDICT / ECDICT 官方源下载；网络受限时可先本地执行 `tools/fetch_dict.ps1`。

## 快速开始

需要 Windows 10/11 x64、Visual Studio 2022/2026（含「使用 C++ 的桌面开发」与 Windows SDK 10）+ CMake，**无需安装任何第三方库**。`build.bat` 会自动探测常见 VS 安装路径。

```bat
.\build.bat
```

脚本会自动探测 MSVC / Windows SDK 环境，构建到仓库下的 `.\build`（已被 `.gitignore` 忽略，不提交到 git；可通过环境变量 `BUILD_DIR` 覆盖），并运行单元测试。执行结束后会暂停等待按任意键关闭窗口（设置环境变量 `BUILD_NO_PAUSE=1` 可跳过暂停）。

### 0. 运行正式应用（WordLens.exe）

```bat
.\build\WordLens.exe
```

- **F11**：总开关（启动默认显示主面板并开启；按一下收起到托盘并停用功能；可自定义）；输入到一半按 F11 会立即补读当前候选。
- **F12**：模式切换（可自定义），严格二选一：模式一 IME 候选翻译 / 模式二 英文前缀补全。
- **托盘**：右下角图标右键提供「显示/隐藏」「切换模式」「设置」「彻底退出」；顶栏 `×` 仅隐藏面板，不退出程序。
- **面板**：默认当前显示器右上角 440 px、最多 7 行，可拖动顶栏调整且限制在工作区内；主题 3 选（浅色/暗色/跟随系统，默认跟随系统）；点击候选行复制释义。
- **设置窗口**（顶栏 `[设置]` 或托盘右键「设置…」）：三页签
  - **常规与快捷键**：主题、布局、字号、英文字号比例、候选编号、半透明面板、点击行复制、**开机自启动**（写 `HKCU\...\Run`，无需管理员权限）、默认模式、面板宽度/最大行数；F1–F12 热键 + Ctrl/Alt/Shift 修饰键自定义，底部「恢复默认」与「保存」（保存后不关闭窗口）。
  - **日志与词库**：诊断日志开关（默认关闭）、级别（Error/Warn/Info/Debug）、自定义日志路径（默认空）、轮转上限（默认 512 KB）；用户单词本路径（默认空）与「打开 / 创建单词本」按钮。
  - **高级**：主循环刷新间隔（80 ms）、UIA 活跃/静止轮询（120/300 ms）、空候选确认次数（3 次）、每行释义条数（3 条），保存后立即生效。
- 所有配置存 `%LOCALAPPDATA%\WordLens\settings.json`，位置存 `pos.json`，词典按「exe 同级 `dict/` → exe 上级 `dict/` → 当前目录 `dict/`」查找。
- **诊断日志默认关闭、默认路径为空**：需要排查时在设置窗口勾选「启用诊断日志」，或以 `.\\build\\WordLens.exe --log` 临时开启（不写入配置）；路径留空时使用 `%LOCALAPPDATA%\\WordLens\\panel.log`，超过设定大小自动轮转为 `.old`。基础库位于 `src/base/log/`，平台无关。

### 1. 词典数据与翻译链路自检

把 `cedict.txt`（CC-CEDICT，中→英）与 `ecdict.csv`（ECDICT，英→中 / 前缀补全）放到 `dict/` 下即构成完全离线的本地翻译链路；数据文件已被 `.gitignore` 忽略，授权声明见 `dict/NOTICE.md` 与 `dict/ECDICT-NOTICE.md`。探针按「exe 同级 `dict/` → exe 上级 `dict/` → 当前目录 `dict/`」顺序查找。

无需打字即可验证翻译链路（对 `ship` 候选与 `spin` 前缀做一次完整渲染）：

```bat
.\build\ime_probe.exe --selftest
```

链路顺序：`ICandidateProvider` 产出 `CandidateSnapshot` → `Translator` 先查用户单词本（命中即短路）→ 本地词典（中→英 CC-CEDICT / 英→中 ECDICT / 模式二前缀索引）→ 未命中时走 `IDictionaryBackend` 外部后端。

### 2. 验证输入法候选链路（当前可用）

```bat
.\build\ime_probe.exe
```

菜单回车选 `[1] 微软拼音（Windows 自带，UIA 零注入）`，然后在任意输入框用微软拼音打字，控制台实时打印拼音、候选词、中英释义与 UIA 读取耗时；Ctrl+C 退出。`ime_probe` 实现了 `ICandidateProvider`，可同时验证插件契约。

调试/UIA 树 dump 输出默认关闭；需要排查时运行 `.\build\ime_probe.exe --debug`，或在 CMake 配置时加 `-DWORDLENS_PROBE_DEBUG=ON` 使其默认开启。

### 3. 运行单元测试

```bat
.\build\wordlens_tests.exe
```

目前 226 项断言全部通过（状态机、词典解析与词形还原、前缀索引、用户单词本与模板、外部后端短路、UI 稳定性、热键幂等、UIA 读空保持、应用层渲染保持、日志默认关闭、设置持久化与修饰键）。

### 4. UI 冒烟测试（防闪动/卡死回归）

启动 `WordLens.exe` 后，另开 PowerShell 运行：

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\ui_smoke.ps1 -Rounds 20
```

脚本向本程序消息窗口投递 `WM_HOTKEY`（不干扰全局按键），连续切换 F11/F12，检查消息循环与面板窗口始终响应且 F11 能唤出面板。核心逻辑另有 `tests/test_ui_stability.cpp` 用 UT 保护「内容级快照去重、空候选防抖、Provider 启停幂等」、`tests/test_settings.cpp` 保护「设置持久化与词库模板」。

设置窗口冒烟（`tools/settings_smoke.ps1`）：模拟点击顶栏 `[设置]`，真实点击切换三页签并点「保存」（保存后窗口保持打开），验证 `settings.json` 全部键与用户单词本模板落地：

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\settings_smoke.ps1
```

## 目录结构

```text
WordLens/
├─ README.md                 # 本文件
├─ TODO.md                   # 必要事项、硬约束与待办清单（改动前先读）
├─ CMakeLists.txt / build.bat# C++17 构建脚本与自包含构建入口（Release 静态 CRT /MT）
├─ LICENSE                   # 程序代码 MIT 授权（词典授权独立）
├─ .github/workflows/release.yml # 打 tag 自动构建并发布 GitHub Release
├─ packaging/README-START.txt# 便携版随包中文快速上手模板
├─ documents/
│  ├─ 目录介绍.md            # 目录职责、构建与扩展指引
│  ├─ 设计文档.md            # 完整设计文档（v0.8）
│  ├─ UI设计文档.md          # 面板/主题/交互规格与跨平台预留架构
│  ├─ 架构文档.html          # 可视化架构图（单页 HTML）
│  └─ Win端流程图.html       # Windows 端端到端运行流程图
├─ src/core/                 # 可移植 C++17 核心逻辑（不依赖 Win32，配单元测试）
│  ├─ types.hpp              # 数据契约
│  ├─ state_machine.*        # F11/F12、双模式门控、revision 去重
│  ├─ wordbook.*             # 用户单词本（最高优先级）
│  ├─ dictionary.*           # CC-CEDICT / ECDICT 解析、词形还原、前缀索引
│  ├─ translator.*           # IDictionaryBackend 与优先级链渲染
│  └─ ime_adapter.hpp        # ICandidateProvider 输入法插件接口
├─ src/app/                  # 可移植应用编排（AppRuntime：80ms 调度链、模式门控）
├─ src/platform/
│  ├─ platform.hpp           # 跨平台接口（IOverlayView / IPlatformServices / UiSettings）
│  ├─ settings.cpp           # 主题解析与 INI 设置读写（平台无关）
│  └─ win/                  # Win32 实现：分层面板/托盘/热键/钩子/UIA Provider/设置窗口
│     └─ (mac/ 预留，后续实现不改 core 与 app)
├─ dict/                     # 本地词典数据（NOTICE.md / ECDICT-NOTICE.md 入库，数据文件忽略）
├─ tools/
│  ├─ ime_probe.cpp          # 控制台候选链路验证工具
│  ├─ fetch_dict.ps1         # 从官方源下载离线词典
│  ├─ package_release.ps1    # 一键构建 + 打包便携 zip
│  └─ *_smoke.ps1            # UI / 设置窗口冒烟测试
└─ tests/                    # 零第三方单元测试
```

## 扩展方式

- **接入新输入法**：实现 `ICandidateProvider`（`poll()` 必须非阻塞），第三方适配器推荐进程外独立 exe + Named Pipe；主程序只认 `CandidateSnapshot`，不关心候选具体如何获取。
- **接入外部翻译**：实现 `IDictionaryBackend` 或用 `ExternalBackend` 注入 HTTP / 大模型查询回调；异步结果须携带触发时的 `revision` 供主循环校验。
- **OCR 兜底**：已列为 TODO（P2），仅当结构化接口拿不到候选内容时启用，通过同一 `ICandidateProvider` 接口接入。

## 当前进度

**已完成**：核心状态机、用户单词本（含编辑入口）、本地词典与前缀索引、翻译优先级链与外部后端接口、输入法适配接口、226 项单元测试、`tools/ime_probe` 控制台链路验证工具、真实词典数据落地、**Win32 正式应用 `WordLens.exe`（F11/F12、托盘、分层面板、点击复制、三页签设置窗口、主题 3 选默认跟随系统、开机自启）**、跨平台接口预留、**`/MT` 静态 CRT 与一键便携版打包 / GitHub Release 自动化**。

**待办**（详见 `TODO.md`）：离线词典二进制索引优化、OCR 兜底、UIPI 与排除应用列表、进程外插件协议、在线与大模型后端示例、macOS 平台实现。

## 数据与授权

- 本地词典数据（`dict/cedict.txt`、`dict/ecdict.csv`）已落地并被 `.gitignore` 忽略，分发时须连同 `dict/NOTICE.md`（[CC-CEDICT](https://www.mdbg.net/chinese/dictionary?page=cc-cedict)，CC BY-SA 4.0）与 `dict/ECDICT-NOTICE.md`（[ECDICT](https://github.com/skywind3000/ECDICT)，MIT）一起保留。
- 默认离线、不上传输入内容；开启外部翻译时仅发送未命中词条文本，且用户单词本命中不会触发任何外部请求。

## 文档索引

- [设计文档](documents/设计文档.md) — 约束、技术选型、接口草案与里程碑
- [架构文档](documents/架构文档.html) — 可视化状态机与分层架构
- [Win端流程图](documents/Win端流程图.html) — Windows 端端到端运行流程
- [目录介绍](documents/目录介绍.md) — 目录职责与构建/扩展细节
- [UI设计文档](documents/UI设计文档.md) — 面板规格、主题、交互与跨平台预留架构
- [必要事项清单](TODO.md) — 长期约束与待办
