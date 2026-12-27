# WordLens · 项目必要事项清单

> 本文件是仓库的**长期记忆**：记录已确定的产品约束、架构决策与待办事项。
> 每次重大改动前先对照本文件，避免偏离约束或遗忘待办；完成后更新勾选状态并按要求提交 commit。

## 一、已确定的硬约束（不可随意更改）

- [x] **零注入**：不向任何目标进程注入 DLL，不改写输入法行为，不吞键、不模拟上屏。
- [x] **优先支持 Windows 自带微软拼音**：其读取路径本身零注入（UIA + 全局键盘钩子）。
- [x] **语言与编译**：C++17（MSVC `/std:c++17`），**不需要 C++20**。
- [x] **依赖策略**：核心主路径**零第三方库**，只依赖 Windows SDK；仅可选增强允许微软官方组件（WIL / C++/WinRT）。
- [x] **双模式，严格二选一，无自动判定**：
  - 模式一（默认）：IME 候选翻译 —— 读取输入法候选栏，中文候选→英文、英文→中文；
  - 模式二：英文前缀补全 —— 无输入法时直接输入 `spin`，按常见度列出 `spin / spine / spindle ...` 及中文释义。
- [x] **热键**：默认 **F11 = 总开关**、**F12 = 模式切换**，**两者均支持自定义**并做冲突提示；**启动默认显示主面板并开启功能**，按 F11 收起到 Windows 右下角托盘并停用功能。
- [x] **中途开启即时生效**：模式一下输入到一半按 F11 开启，须立即补读当前候选并展示，不要求重新敲字。
- [x] **模式二门控**：仅在「已开启 + 模式二」时启用字母流与前缀补全，关闭态绝不采集。
- [x] **翻译默认离线**：P1 只用本地词典（CC-CEDICT 中→英 + ECDICT 英→中）；在线/大模型默认关闭、显式开启。
- [x] **用户单词本最高优先级，默认为空**：用户可自行填充生僻词、领域词或不想发往外部翻译请求的词；查询顺序 `用户单词本 → 本地词典 → 本地增强 → 外部 HTTP → 外部大模型`，命中即短路，绝不触发外部请求。
- [x] **提交规范**：本地 Git 仓库（暂不推远端），每次重大改动一次 commit，Conventional Commits + 中文描述。
- [x] **单元测试**：核心逻辑必须配单元测试，防止后续改动引入回归。
- [x] **UI 设计已确认**（`documents/UI设计文档.md`）：固定右上角 440px 面板、最多 7 行、单行 34px / 双行 54px；主题 3 选（浅色/暗色/跟随系统，默认跟随系统）；顶栏 `×` 仅隐藏面板，**彻底退出只在托盘右键菜单**；支持点击候选行复制释义。
- [x] **跨平台预留**：`src/core/` 与 `src/app/` 保持纯 C++17 可移植；窗口/托盘/热键/输入监听/剪贴板/主题检测抽象为 `src/platform/platform.hpp`，本轮只实现 `src/platform/win/`，`src/platform/mac/` 留待后续，不改核心层。
- [x] **UI 稳定性保护机制**：内容级快照去重 + 空候选连续 3 次确认（防闪动）；热键零阻塞契约（Provider 启停由 80ms tick 幂等驱动，常驻后台线程双事件切换、不 join）；核心不变量由 `tests/test_ui_stability.cpp` 保护，UI 层由 `tools/ui_smoke.ps1` 与 `tools/settings_smoke.ps1` 冒烟测试保护。
- [x] **诊断日志默认关闭**：基础库 `src/base/log/`（`wordlens_base`）提供平台无关 Logger，默认关闭、零 I/O、路径默认空；设置窗口可配置开关/级别/路径/轮转上限（默认 `%LOCALAPPDATA%\WordLens\panel.log`、512KB 轮转），或 `--log` 临时开启；`tests/test_log.cpp` 与 `tests/test_settings.cpp` 保护默认关闭契约。

## 二、扩展边界（主程序不关心具体实现）

- [x] **输入法读取插件化**：定义 `ICandidateProvider` 接口（`poll()` 非阻塞 + 版本化 `CandidateSnapshot` + capabilities），主程序只认快照；不同输入法如何拿到候选，由插件/接口实现方自行负责，主程序不关心。
- [x] **翻译能力外部实现**：定义 `IDictionaryBackend` 接口，允许第三方以 **HTTP API、AI 大模型、其他词库/服务** 实现；本地词典只是默认后端之一。
- [x] **插件形态**：第三方适配器优先进程外独立 exe + Named Pipe（崩溃隔离、任意语言、仍零注入）。

## 三、待办事项（TODO）

### P0 / P1（当前阶段）
> 已完成：`CMakeLists.txt` + C++17 核心库（`src/core/`，含最高优先级用户单词本）+ `tools/ime_probe` 控制台链路验证工具 + `build_win.bat` + 226 项单元测试（`tests/`，含 UI 稳定性、UIA 读空保持、应用层渲染保持、设置持久化与词库模板、日志默认关闭回归，MSVC 19.51 实测通过）+ 本地词典数据落地与翻译链路自检（`ime_probe --selftest` PASS：中→英 12.1 万条、英→中/前缀 40.2 万条）+ 跨平台接口层（`src/platform/platform.hpp`、`src/app/`）+ Win32 正式应用 `WordLens.exe`（编译零警告、运行验证通过）。

- [x] 使用 `tools/ime_probe.exe` 在本机实测微软拼音 UIA 候选读取（用户已确认可捕获当前输入法内容）
- [x] 用户单词本的编辑入口与默认空文件落盘（`user_wordbook.tsv` 存 `%LOCALAPPDATA%\WordLens\`，自动创建带示例注释的 UTF-8 BOM 空模板；设置页支持打开/创建与自定义路径，保存后立即生效）
- [x] Win32 应用层：`RegisterHotKey`（F11/F12 + 自定义/冲突提示）、托盘图标（右键彻底退出）、单实例互斥量、固定分层面板（GDI + `UpdateLayeredWindow`，440px/7 行、主题 3 选默认跟随系统、点击行复制、顶栏 × 仅隐藏）、设置窗口。
- [x] 全局触发层：独立线程 `WH_KEYBOARD_LL`（只累积字母、不吞键，受总开关门控）与 `WINEVENT_OUTOFCONTEXT` 极轻哨兵（关闭态仅判断是否有候选窗）。
- [x] 模式一内置适配器：`MsPinyinProvider`，后台 STA 线程手写 COM UIA 限深读取微软拼音候选；F11 开启时立即补读一次（`AppRuntime::tick()` 80 ms 调度链）。
- [x] 词典数据落地：`dict/cedict.txt`（CC-CEDICT，CC BY-SA 4.0，见 `dict/NOTICE.md`）+ `dict/ecdict.csv`（ECDICT，MIT，见 `dict/ECDICT-NOTICE.md`），已接入 `LocalDictionary`；修复 CC-CEDICT 繁简字段解析（取简体列），翻译链路自检通过（`视频→video`、`适配→adaptation`、`ship→[ʃip] n. 船, 舰...`、`spin→spin/spindle/spine...`）。
- [x] 打包：Release `/MT` 静态 CRT 免装运行库，`tools/package_release.ps1` 一键产出 `dist/WordLens-Windows-x64.zip`（仅含 `WordLens.exe`、`dict/`、授权与使用说明，不含 `ime_probe.exe`）。
- [ ] 合入主干前确认 Windows x64 和 macOS arm64 两端构建通过，下载 Actions 产物验收。合并后从 main 推送新版本标签并检查同一 Release 下的两个 ZIP。
- [ ] macOS 分发：接入 Developer ID 签名和 Apple 公证；现阶段仅提供临时签名测试包。

### P2（稳健性）
- [ ] **macOS 原生拼音局部 OCR（暂缓）**：macOS 26.6.2 上已能在 TextEdit 定位插入点，但 SCIM 与 CursorUIViewService 未返回可用候选。后续仅用 `mac_ime_probe` 先验证 ScreenCaptureKit 能否捕获候选浮层，再评估 Vision 离线识别的顺序、翻页、延迟与功耗。默认关闭、用户明确授权、只取光标附近小区域；安全输入或无法定位时停用，不保存或上传图像，不影响搜狗 AX 路径。
- [ ] **OCR 兜底（TODO，暂不实现）**：仅在 UIA 等接口拿不到输入法候选内容时才启用的兜底方案（候选窗矩形截图 + `Windows.Media.Ocr` zh-Hans-CN）；实现为 `GenericOcrProvider`，默认关闭/自动降级开关可配置；需系统语言包。
- [ ] UIA COM 事件订阅（`AddStructureChangedEventHandler`）进阶低延迟触发。
- [ ] UIPI 检测与"以管理员身份重启主程序"提示（仍零注入）。
- [ ] 高 DPI / 多屏（PerMonitorV2，物理像素定位）、模式二排除应用列表（密码框/网银/终端）。
- [ ] 可选在线翻译外部后端示例（HTTP，350 ms 防抖 + 缓存 + revision 校验 + 数据最小化 + DPAPI 密钥）。

### P3（生态与体验）
- [ ] `ICandidateProvider` / `IDictionaryBackend` 稳定化，进程外插件协议（Named Pipe + JSON-lines）与 `manifest.json`。
- [ ] 第三方输入法插件示例（搜狗 OCR 路线、Rime 开放接口），主程序零改动接入。
- [ ] 外部 AI 大模型翻译后端示例（本地 Ollama/llama.cpp 优先，用户主动触发）。
- [ ] 可选跟随候选栏模式（须 `WS_EX_NOACTIVATE`）、TTS 发音、用户词库/收藏、本地句向量语义重排。

## 四、仓库文件约定

- `README.md`：项目简介、功能、下载便携版、开源发布、快速开始与扩展入口
- `package_win.bat`：一键打包便携版入口（薄封装 `tools/package_release.ps1`）
- `LICENSE`：程序代码 MIT 授权（词典数据授权独立，见 `dict/NOTICE.md` 与 `dict/ECDICT-NOTICE.md`）
- `.github/workflows/release.yml`：tag 触发自动构建、测试、打包并上传 Release
- `packaging/README-START.txt`：便携版随包中文快速上手模板
- `documents/目录介绍.md`：目录结构与构建/测试说明
- `documents/设计文档.md`：完整设计文档（当前 v0.6）
- `documents/架构文档.html`：可视化架构图（HTML 单页，无外部依赖）
- `documents/Win端流程图.html`：Windows 端端到端运行流程图
- `src/core/`：可移植的 C++17 核心逻辑（不依赖 Win32，必须配单元测试）
- `src/app/`：Win32 应用层与系统适配（热键/托盘/UIA/渲染）
- `tools/`：独立验证/运维工具（`ime_probe.cpp` 控制台候选链路探针、`fetch_dict.ps1` 词典下载、`package_release.ps1` 打包实现、`ui_smoke.ps1` 热键与面板冒烟、`settings_smoke.ps1` 设置窗口冒烟）
- `tests/`：零第三方框架的单元测试，`ctest` 运行
- `TODO.md`：**本文件**，每次重大改动前后对照更新
