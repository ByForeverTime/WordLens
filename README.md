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
| **F11**（默认，可自定义） | 总开关：关闭时缩到 Windows 右下角托盘图标并停止全部功能；再按显示面板并开启 |
| **F12**（默认，可自定义） | 在模式一与模式二之间切换，即时生效 |

- **输入中途按 F11 开启立即生效**：例如打到 `ship` 时按 F11，会立即补读当前候选栏并展示，无需重新敲字。
- **模式二严格受总开关门控**：关闭态绝不采集字母、绝不做前缀补全。

### 翻译优先级

```
用户单词本（★，默认空） → CC-CEDICT / ECDICT → 本地增强 → 外部 HTTP → 外部大模型
```

- **用户单词本优先级最高**：可自行填充生僻词、领域词、或不想发往外部翻译请求的词；**一旦命中立即短路**，不查本地词典、不触发任何外部请求，结果标 `★`。
- 外部翻译（HTTP / AI 大模型 / 其他词库）通过 `IDictionaryBackend` 接入，默认关闭、显式开启。

## 快速开始

需要 Windows 10/11 x64、VS 18 Insiders（含 MSVC 与 Windows SDK 10）+ CMake，**无需安装任何第三方库**。

```bat
.\build.bat
```

脚本会自动探测 MSVC / Windows SDK 环境，构建到仓库下的 `.\build`（已被 `.gitignore` 忽略，不提交到 git；可通过环境变量 `BUILD_DIR` 覆盖），并运行单元测试。执行结束后会暂停等待按任意键关闭窗口（设置环境变量 `BUILD_NO_PAUSE=1` 可跳过暂停）。

### 1. 验证输入法候选链路（当前可用）

```bat
.\build\ime_probe.exe
```

菜单回车选 `[1] 微软拼音（Windows 自带，UIA 零注入）`，然后在任意输入框用微软拼音打字，控制台实时打印拼音、候选词与 UIA 读取耗时；Ctrl+C 退出。`ime_probe` 实现了 `ICandidateProvider`，可同时验证插件契约。

调试/UIA 树 dump 输出默认关闭；需要排查时运行 `.\build\ime_probe.exe --debug`，或在 CMake 配置时加 `-DWORDLENS_PROBE_DEBUG=ON` 使其默认开启。

### 2. 运行单元测试

```bat
.\build\wordlens_tests.exe
```

目前 110 项断言全部通过（状态机、词典解析与词形还原、前缀索引、用户单词本、外部后端短路）。

## 目录结构

```text
WordLens/
├─ README.md                 # 本文件
├─ TODO.md                   # 必要事项、硬约束与待办清单（改动前先读）
├─ CMakeLists.txt / build.bat# C++17 构建脚本与自包含构建入口
├─ documents/
│  ├─ 目录介绍.md            # 目录职责、构建与扩展指引
│  ├─ 设计文档.md            # 完整设计文档（v0.8）
│  └─ 架构文档.html          # 可视化架构图（单页 HTML）
├─ src/core/                 # 可移植 C++17 核心逻辑（不依赖 Win32，配单元测试）
│  ├─ types.hpp              # 数据契约
│  ├─ state_machine.*        # F11/F12、双模式门控、revision 去重
│  ├─ wordbook.*             # 用户单词本（最高优先级）
│  ├─ dictionary.*           # CC-CEDICT / ECDICT 解析、词形还原、前缀索引
│  ├─ translator.*           # IDictionaryBackend 与优先级链渲染
│  └─ ime_adapter.hpp        # ICandidateProvider 输入法插件接口
├─ src/app/                  # Win32 应用层（TODO：热键、托盘、UIA、面板）
├─ tools/ime_probe.cpp       # 控制台候选链路验证工具
└─ tests/                    # 零第三方单元测试
```

## 扩展方式

- **接入新输入法**：实现 `ICandidateProvider`（`poll()` 必须非阻塞），第三方适配器推荐进程外独立 exe + Named Pipe；主程序只认 `CandidateSnapshot`，不关心候选具体如何获取。
- **接入外部翻译**：实现 `IDictionaryBackend` 或用 `ExternalBackend` 注入 HTTP / 大模型查询回调；异步结果须携带触发时的 `revision` 供主循环校验。
- **OCR 兜底**：已列为 TODO（P2），仅当结构化接口拿不到候选内容时启用，通过同一 `ICandidateProvider` 接口接入。

## 当前进度

**已完成**：核心状态机、用户单词本、本地词典与前缀索引、翻译优先级链与外部后端接口、输入法适配接口、110 项单元测试、`tools/ime_probe` 控制台链路验证工具。

**待办**（详见 `TODO.md`）：Win32 应用层（F11/F12 热键、托盘、分层面板）、微软拼音 UIA Provider 接入主程序、真实词典数据落地、用户单词本编辑入口、OCR 兜底、进程外插件协议、在线与大模型后端示例。

## 数据与授权

- 计划使用 [CC-CEDICT](https://www.mdbg.net/chinese/dictionary?page=cc-cedict)（CC BY-SA 4.0，分发须署名并相同方式共享）与 [ECDICT](https://github.com/skywind3000/ECDICT)（MIT），分别附 `NOTICE.md`；本仓库目前尚未附带词典数据文件与代码 LICENSE 文件。
- 默认离线、不上传输入内容；开启外部翻译时仅发送未命中词条文本，且用户单词本命中不会触发任何外部请求。

## 文档索引

- [设计文档](documents/设计文档.md) — 约束、技术选型、接口草案与里程碑
- [架构文档](documents/架构文档.html) — 可视化状态机与分层架构
- [目录介绍](documents/目录介绍.md) — 目录职责与构建/扩展细节
- [必要事项清单](TODO.md) — 长期约束与待办
