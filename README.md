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
| macOS | ⬜ | `platform.hpp` / `core` / `app` 已预留，平台层未实现 |
| Linux | ⬜ | 未规划 |

### 输入法

| 输入法 / 来源 | 模式一（候选翻译） | 状态 | 读取方式 |
|---|---|---|---|
| 微软拼音（Windows 自带） | ✅ | ✅ 已实现 | UIA 零注入，已实测 |
| 搜狗 / 百度 / QQ / Rime 等其他输入法 | ⬜ | ⬜ 未实现（可通过 `ICandidateProvider` 接入；OCR 兜底 TODO） | 插件适配 |
| 英文前缀（模式二） | ✅ 不依赖输入法候选 | ✅ 已实现 | 全局键盘钩子 + 本地词频索引 |

## 核心用法

- **F11**（默认，可自定义）：总开关，关闭缩到右下角托盘并停止功能；输入中途按 F11 立即补读当前候选。
- **F12**（默认，可自定义）：模式一 / 模式二切换，严格二选一，无自动判定。
  - **模式一**：读输入法候选栏 → `视频 → video`、`ship → [/ʃɪp/] 船; 舰`
  - **模式二**：输入 `spin` → `spin → 旋转`、`spine → 脊柱`、`spindle → 纺锤`（不依赖输入法）
- **翻译优先级**：`用户单词本 ★（默认空，命中即短路）→ CC-CEDICT / ECDICT → 本地增强 → 外部 HTTP / 大模型（默认关闭，IDictionaryBackend 可扩展）`
- 顶栏 `×` 仅隐藏面板；彻底退出在托盘右键菜单。

## 快速开始

```bat
.\build.bat                  :: 构建并运行单元测试（结束后按任意键关闭）
.\build\WordLens.exe         :: 运行正式应用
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
