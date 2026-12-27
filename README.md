# WordLens（词镜）

WordLens 是 Windows 和 macOS 上的离线输入辅助工具。输入拼音时，悬浮面板按候选顺序显示翻译；切换到英文前缀模式后，输入 `spin` 就能查看常见补全和中文释义。

- **零注入**：不注入目标进程、不改写输入法、不吞键、不模拟上屏
- **共享 C++17 核心**：Windows 使用 Win32 与 UI Automation，macOS 使用 AppKit 与辅助功能 API（AX），无需第三方运行库
- **离线优先**：本地词典即时查询，用户单词本最高优先级，外部翻译默认关闭

## 支持情况

| 平台 | 模式一：候选翻译 | 模式二：英文前缀 | 应用入口 |
|---|---|---|---|
| Windows 10/11 x64 | 微软拼音已实测；搜狗等第三方输入法尚未接入 | 已实现 | `WordLens.exe`，系统托盘 |
| macOS 测试版（Apple Silicon） | 搜狗拼音已接入；苹果自带简体拼音实测未取得候选，暂不支持 | 已实现，系统安全输入期间暂停 | `WordLens.app`，菜单栏图标 |

模式二不依赖输入法候选。其他输入法需要分别适配，Linux 暂未规划。

## 快速开始

### 下载与安装

在 GitHub 仓库的 **Releases → Assets** 中选择对应平台的 ZIP。早期版本可能仅提供 Windows 包。

- Windows x64：解压 `WordLens-Windows-x64.zip`，保留同级 `dict/` 目录并运行 `WordLens.exe`。
- Apple Silicon：解压 `WordLens-macOS-arm64.zip`，将 `WordLens.app` 放入「应用程序」。测试包仅临时签名，未经 Apple 公证，macOS 可能阻止启动。可改用下面的源码构建方式。当前不提供 Intel 预编译包。

### macOS 源码构建

安装 Xcode 命令行工具和 CMake 后执行。首次构建会自动下载缺失的词典，已有词典可用 `--offline` 禁用下载。

```sh
./build_mac.sh               # Release 编译、单元测试和探针自测
open build-mac/WordLens.app
./package_mac.sh             # 独立构建并生成 dist/WordLens-macOS-<架构>.zip
```

点击菜单栏的词镜图标，选择「辅助功能授权…」，授权 **WordLens 本身**。在备忘录里切到搜狗拼音，输入 `shipin`，先不要上屏，对照候选栏看翻译。若一直等待或翻译闪烁，见[使用与发布指南](documents/使用与发布指南.md)。Mac ZIP 仅作本地测试，未经 Apple 公证。

### Windows 源码构建

需要 Visual Studio 2022/2026（含「使用 C++ 的桌面开发」与 Windows SDK 10）和 CMake。开发运行前将 `cedict.txt` 与 `ecdict.csv` 放入 `dict/`，打包脚本可下载缺失词典。

```bat
.\build_win.bat              :: 编译并运行单元测试
.\build\WordLens.exe         :: 运行正式应用
.\package_win.bat            :: 生成 dist\WordLens-Windows-x64.zip
```

## 核心用法

- **F11**（默认，可自定义）：启用或停用。Mac 键盘可能需要同时按 `fn`，也可以用菜单栏操作。
- **F12**（默认，可自定义）：模式一 / 模式二切换，严格二选一，无自动判定。
  - **模式一**：读输入法候选栏 → `视频 → video`、`ship → [/ʃɪp/] 船; 舰`
  - **模式二**：输入 `spin` → `spin → 旋转`、`spine → 脊柱`、`spindle → 纺锤`（不依赖输入法）
- **翻译优先级**：`用户单词本 ★（默认空，命中即短路）→ CC-CEDICT / ECDICT → 本地增强 → 外部 HTTP / 大模型（默认关闭，IDictionaryBackend 可扩展）`
- 顶栏 `×` 仅隐藏面板，不停用。恢复显示或彻底退出请使用 Windows 托盘菜单或 Mac 菜单栏图标。

## 构建与发布

[GitHub Actions 工作流](.github/workflows/release.yml) 并行构建并测试 Windows x64 和 macOS arm64。向 `main` 提交 PR 或手动运行工作流时，可在 Actions 的 **Artifacts** 中下载 `package-windows` 和 `package-macos` 验收，**不会创建 Release**。

合并到 `main` 后，从主干推送新的 `v*` 版本标签才会触发发布。工作流会重新构建并校验两份 ZIP，再将它们上传到同一个 GitHub Release。无需把 `dist/` 或词典数据提交到仓库。详细步骤见[双平台发布指南](documents/使用与发布指南.md#6-双平台-github-release)。

## 扩展

- **新输入法**：实现 `ICandidateProvider`（非阻塞 `poll()`），主程序只认 `CandidateSnapshot`，不关心候选如何获取。
- **外部翻译**：实现 `IDictionaryBackend` 或注入 `ExternalBackend` 回调（HTTP / 大模型 / 其他词库）。

## 文档

详细操作、配置、诊断、测试与发布说明均在 `documents/`：

- [使用与发布指南](documents/使用与发布指南.md) — 操作、设置、自检、打包与 Release
- [设计文档](documents/设计文档.md) — 约束、技术选型、接口与里程碑
- [架构文档](documents/架构文档.html) — 可视化状态机与分层架构
- [Win端流程图](documents/Win端流程图.html) — Windows 端端到端运行流程
- [Mac端流程图](documents/Mac端流程图.html) — 搜狗采集、英文前缀和面板刷新
- [UI设计文档](documents/UI设计文档.md) — 面板规格、主题、交互与平台差异
- [目录介绍](documents/目录介绍.md) — 目录职责与构建/扩展细节
- [必要事项清单](TODO.md) — 长期约束与待办

代码 MIT（`LICENSE`）；词典授权独立见 `dict/NOTICE.md`（CC BY-SA 4.0）与 `dict/ECDICT-NOTICE.md`（MIT）。
