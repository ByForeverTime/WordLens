# WordLens（词镜）

Windows 上**零注入、离线优先**的双模式输入辅助工具：打字时在候选栏旁直接看到中英互译；不打字时按英文前缀查常见单词与中文释义。

- **零注入**：不注入目标进程、不改写输入法、不吞键、不模拟上屏
- **C++17 · 零第三方库**：核心主路径仅依赖 Windows SDK
- **离线优先**：本地词典即时查询，用户单词本最高优先级，外部翻译默认关闭

## 支持情况

### 平台

| 平台 | 状态 | 说明 |
|---|---|---|
| Windows 10/11 x64 | ✅ | 正式应用 `WordLens.exe`、便携版打包、234 项单元测试 |
| macOS | 开发版 | 原生菜单栏与悬浮面板，搜狗候选翻译待真机联调，苹果拼音暂不支持 |
| Linux | ⬜ | 未规划 |

### 输入法（Windows）

| 输入法 / 来源 | 模式一（候选翻译） | 状态 | 读取方式 |
|---|---|---|---|
| 微软拼音（Windows 自带） | ✅ | ✅ 已实现 | UIA 零注入，已实测 |
| 搜狗 / 百度 / QQ / Rime 等其他输入法 | ⬜ | ⬜ 未实现（可通过 `ICandidateProvider` 接入；OCR 兜底 TODO） | 插件适配 |
| 英文前缀（模式二） | ✅ 不依赖输入法候选 | ✅ 已实现 | 全局键盘钩子 + 本地词频索引 |

### macOS 开发版

安装 Xcode 命令行工具和 CMake 后执行。首次构建会自动下载缺失的词典，已有词典可用 `--offline` 禁用下载。

```sh
./build_mac.sh               # Release 编译、单元测试和探针自测
open build-mac/WordLens.app
./package_mac.sh             # 独立构建并生成 dist/WordLens-macOS-<架构>.zip
```

在菜单栏「词镜 → 辅助功能授权」给应用本身授权（终端的权限不等同于应用权限）。切换搜狗拼音，输入 `shipin`，核对候选顺序、翻页和取消。菜单栏也能切换模式、显示隐藏的面板、调整设置或退出。数据保存在 `~/Library/Application Support/WordLens/`。英文前缀模式仅在启用时监听输入，系统安全输入期间暂停。

适配按平台分开：Windows 保留 `src/platform/win/ms_pinyin_provider.cpp`；Mac 的 `src/platform/mac/ime/` 中，`provider.mm` 负责调度，`sogou.mm` 读取搜狗 AX，`parser.cpp` 识别输入源和解析候选，`apple_pinyin.cpp` 暂时返回空快照。新增输入法时在各平台实现自己的读取器，只共享 `ICandidateProvider` 和 `CandidateSnapshot` 契约。

待办：macOS 26.6.2 的简体拼音 `com.apple.inputmethod.SCIM.ITABC` 可以识别，但探针未匹配到可读候选窗口。后续用 `mac_ime_probe --discover` 和 `--tree` 分别核对宿主与节点，不能据此判定系统禁用 AX。未适配时不预测候选，也不读取前台文档。

## 核心用法

- **F11**（默认，可自定义）：总开关，关闭缩到右下角托盘并停止功能；输入中途按 F11 立即补读当前候选。
- **F12**（默认，可自定义）：模式一 / 模式二切换，严格二选一，无自动判定。
  - **模式一**：读输入法候选栏 → `视频 → video`、`ship → [/ʃɪp/] 船; 舰`
  - **模式二**：输入 `spin` → `spin → 旋转`、`spine → 脊柱`、`spindle → 纺锤`（不依赖输入法）
- **翻译优先级**：`用户单词本 ★（默认空，命中即短路）→ CC-CEDICT / ECDICT → 本地增强 → 外部 HTTP / 大模型（默认关闭，IDictionaryBackend 可扩展）`
- 顶栏 `×` 仅隐藏面板；彻底退出在托盘右键菜单。

## 快速开始

```bat
.\build_win.bat                  :: 构建并运行单元测试（结束后按任意键关闭）
.\build\WordLens.exe         :: 运行正式应用
.\package_win.bat            :: 编译、测试并生成 Windows 便携包
```

需要 Windows 10/11 x64、Visual Studio 2022/2026（含「使用 C++ 的桌面开发」与 Windows SDK 10）+ CMake，无需第三方库；将词典放入 `dict/` 即可离线使用。

## 扩展

- **新输入法**：实现 `ICandidateProvider`（非阻塞 `poll()`），主程序只认 `CandidateSnapshot`，不关心候选如何获取。
- **外部翻译**：实现 `IDictionaryBackend` 或注入 `ExternalBackend` 回调（HTTP / 大模型 / 其他词库）。

## 文档

详细操作、配置、诊断、测试与发布说明均在 `documents/`：

- [使用与发布指南](documents/使用与发布指南.md) — 操作、设置、自检、打包与 Release
- [设计文档](documents/设计文档.md) — 约束、技术选型、接口与里程碑
- [架构文档](documents/架构文档.html) — 可视化状态机与分层架构
- [Win端流程图](documents/Win端流程图.html) — Windows 端端到端运行流程
- [UI设计文档](documents/UI设计文档.md) — 面板规格、主题、交互与跨平台预留
- [目录介绍](documents/目录介绍.md) — 目录职责与构建/扩展细节
- [必要事项清单](TODO.md) — 长期约束与待办

代码 MIT（`LICENSE`）；词典授权独立见 `dict/NOTICE.md`（CC BY-SA 4.0）与 `dict/ECDICT-NOTICE.md`（MIT）。
