<div align="center">

<img src="images/logo.svg" alt="YaMD Logo" width="96" height="108">

# YaMD

**原生 C99 桌面 Markdown 编辑器 · 以 Typora 为功能基线**

打开即写，标记自动隐藏，文件始终是普通 Markdown。

[![CI](https://github.com/lichuhui/YaMD/actions/workflows/ci.yml/badge.svg)](https://github.com/lichuhui/YaMD/actions/workflows/ci.yml)
![Version](https://img.shields.io/badge/version-0.3.23-blue)
![Language](https://img.shields.io/badge/C-C99-555)
![Platform](https://img.shields.io/badge/platform-Windows%20%7C%20macOS%20%7C%20Linux-lightgrey)
[![License](https://img.shields.io/badge/license-MIT-green.svg)](LICENSE)

**简体中文** · [English](README.en.md) · [繁體中文](README.zh-TW.md) · [日本語](README.ja.md) · [한국어](README.ko.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Español](README.es.md) · [Português](README.pt.md) · [Русский](README.ru.md)

</div>

> [!WARNING]
> **项目处于早期开发阶段（v0.3.23，状态截至 2027-01-01）。** Windows x64、macOS arm64 与 Linux x86_64 均已提供安装包，主要编辑、工作区、导出/导入、偏好设置功能已可用，应用内自动更新目前仅支持 Windows；M7 公式/图表源码编辑交互、对照快照、1 亿次模糊测试与人工对照签核均已通过，M9 参考软件人工抽检等收尾工作与 1.0 性能/稳定性门槛验收仍在进行。功能与行为可能变化。

## 下载与安装

从 [GitHub Releases](https://github.com/lichuhui/YaMD/releases/latest) 下载最新版本：

| 文件 | 说明 |
|---|---|
| `YaMD-0.3.23-win64-setup.exe` | Windows 10 1809+ / 11 x64 安装程序：安装到 `%LOCALAPPDATA%\Programs\YaMD`（无需管理员权限），带开始菜单快捷方式、可选桌面快捷方式与卸载程序；不注册 `.md` 文件关联 |
| `YaMD-0.3.23-win64-portable.zip` | Windows 便携版：解压后直接运行 `yamd.exe` |
| `yamd-0.3.23-Linux-x86_64.deb` | Linux x86_64（Ubuntu 20.04+ 等）安装程序：`sudo apt install ./yamd-0.3.23-Linux-x86_64.deb`，安装 `/usr/bin/yamd`、`.desktop` 桌面入口与 PNG/SVG 图标 |
| `yamd-0.3.23-Linux-x86_64.tar.gz` | Linux x86_64 免安装版：解压后运行 `usr/bin/yamd`，同样带桌面入口、图标与文档 |
| `YaMD-0.3.23-macOS-arm64.dmg` | macOS 12+ Apple Silicon 磁盘映像：挂载后把 `YaMD.app` 拖到「应用程序」；ad-hoc 签名，首次打开需右键 → 打开 |
| `yamd-0.3.23-Darwin-arm64.tar.gz` | macOS 12+ Apple Silicon 免安装版：解压后可运行 `bin/yamd` 或 `YaMD.app/Contents/MacOS/yamd` |

Windows 两包均内置 `vcruntime140.dll`，无需另装 VC 运行库。v0.1.0 不包含更新器，需手动升级到 0.3.23；从 0.2.0 起可在 Windows 应用内检查并安装后续更新。Linux / macOS 需手动下载新版本升级；所有发布资产均在 Release 中带 SHA-256 摘要，可对照校验。

## YaMD 是什么

YaMD 是一款用 C99 编写、基于 [CUI](https://github.com/yappologistic/CUI) 的桌面 Markdown 编辑器。它以 Typora 1.14.18 为功能基线，目标是在保留“打开即写、标记自动隐藏、文件就是普通文件”的写作体验的同时，把启动速度、内存占用和稳定性作为硬指标。

它不携带浏览器内核，不常驻后台，不收集遥测；除文档中的远程图片可在缺失时下载一次到本地缓存外，不主动发起网络请求（手动检查更新或开启自动更新除外）。文档始终是磁盘上的普通文本文件；排版、光标和选区都由源码推导，保存时没有“导出回 Markdown”的格式损耗。

**面向**：用本地文件夹写书稿、论文、技术文档和知识库的人；从 Typora 迁移、希望文件与主题无需转换的人；在意启动速度和大文档流畅度的人。

**不做**：移动端、网页版、云同步与账户系统、可加载原生代码的插件、文档内嵌脚本、遥测。

## 现在能做什么

| 领域 | 已交付能力 |
|---|---|
| 写作体验 | 所见即所得编辑（渲染态 / 展开态 / 编辑态）、源码视图、只读模式、实时预览由源码推导；自动保存、每 10 秒恢复快照、外部修改检测与保存前冲突提示、崩溃后恢复 |
| Markdown | CommonMark 0.31.2 全部 652 个示例通过；GFM 表格、任务列表、删除线、裸链接、tagfilter；Front Matter、提示块、上下标与高亮、Emoji、脚注、目录等 Typora 扩展解析 |
| 表格与代码块 | 表格创建/编辑、单元格导航与增删行列、拖动列宽与行列排序、悬浮工具栏与鼠标拖动手柄；围栏代码块语法高亮（内置 30+ 常用语言，逐行增量会话与后台分片高亮、行号、自动换行、语言输入与补全、自定义语法与主题配色） |
| 图片 | 插入、缩放、引用更新、损坏占位与置入废纸篓联动；本地与缓存远程图片阅读；PNG（Wuffs）、JPEG（libjpeg-turbo）、WebP、AVIF（dav1d）、SVG（resvg）、GIF/BMP/TGA 解码；上传预设与可取消上传 |
| 公式与图表 | 公式（分式、根式、矩阵、编号与 `\ref`）与图表（流程图、时序图）排版，在阅读视图、PDF 导出、图片导出和 HTML（内联 SVG）导出中渲染；公式/图表的编辑交互仍在完善 |
| 文件与工作区 | 多标签页与拖动排序、标签关闭前未保存询问、会话与窗口状态恢复、左栏文件树/文件列表/大纲/搜索/反向链接五个面板、快速打开（`Ctrl+P`）、新建窗口、文件树操作（新建/重命名/复制/移到废纸篓/复制路径/在文件管理器显示）、命令行 `--new` / `--reopen-file` / `--new-window` |
| 导出与导入 | 导出 HTML、PDF、PNG/JPEG 图片、DOCX、ODT、RTF、ePub、LaTeX、MediaWiki，支持导出设置、后台导出与取消、选区裁剪、自定义导出菜单与外部命令导出；内置导入 HTML、LaTeX、DOCX、ePub、OPML、reStructuredText、Org、MediaWiki、DokuWiki、Textile |
| 定制与本地化 | 偏好设置九个分区（General / Appearance / Editor / Markdown / Files / Image / Export / Spelling / Shortcuts）；自定义键位（`keybindings.jsonc`）与冲突检测；自动配对、智能标点；`themes/` 主题文件（CSS 子集、`<主题>.css` → `base.user.css` → `<主题>.user.css` 级联与热重载）；界面内置简体中文与英文（693 条文案），支持 `<配置目录>/lang/<id>.json` 语言包与系统语言自动选择 |
| 自动更新 | **Help > Check for Updates...** 手动检查 GitHub Release，弹窗显示版本说明、下载进度与取消；安装包下载完成后按发布资产 SHA-256 摘要校验并原子落盘；**Restart and Install** 退出后静默覆盖安装并重启（Windows）。偏好设置 General 页可开启启动时自动检查（默认关闭） |

## 自动更新

- 默认关闭自动检查；可在 **Preferences > General > Check for updates automatically** 开启。开启后启动时静默检查，只有发现新版本才提示，已是最新或检查失败时不打扰。
- 手动检查：**Help > Check for Updates...**。支持平台以窗口弹窗展示检查中、已是最新、发现新版本（Release Notes）、下载进度与取消、已就绪重启安装、失败重试。
- 更新器优先选择 Release 中 `*setup.exe` 资产，忽略便携 zip；下载前要求发布资产带 SHA-256 摘要（GitHub Release 资产 `digest`），下载后校验大小与 SHA-256，校验失败不覆盖旧文件。缺少摘要的发布会被拒绝下载。
- 静默安装由独立 PowerShell 辅助脚本完成：等待当前进程退出后以 `/S` 安装并重启 `%LOCALAPPDATA%\Programs\YaMD\yamd.exe`。macOS/Linux 暂不支持应用内自动更新，检查时会提示该平台不可用。

## 平台与运行要求

| 平台 | 状态 |
|---|---|
| Windows 10 1809+ / 11 x64 | 提供安装程序与便携包；完整编辑、导出、导入与自动更新 |
| macOS 12+（Apple Silicon） | 提供 `.dmg` 与 `.tar.gz`（含 `.app` bundle 与 icns 图标）；完整编辑、导出、导入；自动更新暂不可用 |
| Linux x86_64（Ubuntu 20.04+） | 提供 `.deb` 与 `.tar.gz`（含桌面入口与图标）；完整编辑、导出、导入；自动更新暂不可用 |

## 质量与验证

- 测试套件：本地 `yamd_tests` **533 个用例 / 44,012 项检查全部通过**（测试数随开发变化）。
- 解析：CommonMark 0.31.2 规范测试 **652/652** 通过；UAX #29 字素簇测试；1000 万次文本模糊测试与 100 万次编辑模型模糊测试；24 小时 ASan 浸泡（累计 86,503.7 秒 / 1.63 亿次操作，无断言失败、无消毒器报告）。
- 性能：热启动、首帧、大文档编辑/打开/保存、导出、滚动等带数值门禁；测量工具与基线位于 `tools/bench/` 与 `tests/data/`。
- CI：Windows MSVC、Linux GCC/Clang、macOS Clang 三平台构建与测试，另含消毒器构建与性能门禁；发布工作流生成三平台桌面包并校验后上传到 GitHub Release。

这些是当前工作区记录；1.0 验收门槛与完整证据见 [docs/05-nfr.md](docs/05-nfr.md) 与 `docs/verification/`。

## 设计原则

1. **文件就是数据。** 文档始终是磁盘上的普通文本文件；不维护私有数据库，不改用户没有要求修改的内容。
2. **源码是唯一事实。** 排版、光标、选区都由源码推导；任何操作都是一次可撤销的源码修改，保存没有格式损耗。
3. **绝不弄丢或弄坏用户文件。** 数据安全优先于功能，功能优先于性能，性能优先于外观。
4. **不等待。** 打开、输入、滚动、搜索都不因文档变大而卡住；做不完的工作切片放到后台。
5. **不给系统增加负担。** 不常驻后台进程，不修改系统设置；只做文档必要的本地文件与显式网络操作。
6. **可度量才算完成。** 每项功能有验收用例，每项非功能要求有数值门槛。

## 技术架构

```text
界面层  shell · editor · render · ui_cui        （唯一调用 CUI）
   ↓
核心层  cmd · model · md · text · layout · font  （无窗口可测试）
   ↓
服务层  file · workspace · io · search · config
   ↓
平台层  Win32 · Cocoa · X11 · 字体 · 剪贴板
```

| 设计 | 做法 | 为什么重要 |
|---|---|---|
| 源码唯一事实 | 文档模型只保存源码；排版、光标、选区由源码偏移推导 | 保存无格式损耗；撤销就是源码事务；与 Typora 文件直接互通 |
| 片段表 + 有序行索引 | 原文与新增段分片存储，编辑后惰性重建行索引 | 编辑不搬移全文；大文档行定位为对数时间 |
| 视口排版 | 只解析、排版、绘制视口附近的块，其余块按估算高度 | 每帧工作量与文档长度解耦 |
| 增量解析与高亮 | 按修改范围重解析脏块；代码高亮按块增量并在后台分片计算 | 输入延迟不随文档变大 |
| 原生 C99 + CUI | 窗口、菜单、标签页使用 CUI；排版、编辑器、解析器自研 | 不带 Chromium/Node；启动路径与崩溃面可控 |
| 原子保存 | 同目录临时文件落盘后原子替换；定时恢复快照 | 中断不损坏原文件 |
| 可测试架构 | 核心层不依赖 CUI；测试可注入输入、读回绘制、用隐藏窗口截图 | 规范测试、模糊测试与 CI 门禁可自动运行 |

第三方组件固定在 `third_party/`，版本、许可证与构建目标见 [third_party/THIRD_PARTY.md](third_party/THIRD_PARTY.md)。

## 路线图

| 里程碑 | 状态 |
|---|---|
| M0 工程基线 · M1 文本内核 · M2 Markdown 解析 | 完成（M1 功能与验证完成，待最终验收） |
| M3 排版与渲染 · M4 所见即所得 · M5 文件与工作区 · M6 表格/代码/图片/偏好设置 | 主体完成：文本布局与图片渲染、编辑状态机、命令/输入法提交、文件与工作区循环、表格/代码高亮/图片交互、偏好设置九个分区与 i18n 已落地 |
| M7 公式与图表 · M8 编辑效率 | M7 排版内核、源码编辑与实时预览、错误位置提示、300/60 对照快照、1 亿次模糊测试与人工对照签核均已完成；M8 自动配对与智能标点已落地 |
| M9 导入导出 · M10 定制 | 导出九类格式（含图片）与内置十种格式导入、外部命令导出、自定义键位、界面语言与语言包已落地；M9 参考软件人工抽检进行中 |
| M11 加固与发布 | Windows 安装包/便携包、macOS `.app`/`.dmg`、Linux `.deb`/`.tar.gz`、应用图标/关于弹窗、Windows 应用内自动更新已落地；Linux/macOS 自动更新与其余加固项待做 |

## 构建与运行

### 依赖

- CMake 3.20 及以上
- C99 编译器：MSVC 2022、GCC 或 Clang
- Rust 1.89+ 与 Cargo：构建 resvg 的静态 C ABI（`third_party/resvg-capi`）
- Linux：iconv（glibc 自带）
- 不需要 NASM/Meson/pkg-config：dav1d 以 C 源码编译，libjpeg-turbo 关闭 SIMD 并用其 ExternalProject 构建
- 测试需要中文系统字体：Windows 用微软雅黑，macOS 用苹方；最小 Linux 环境安装 `fonts-wqy-microhei` 或 `fonts-noto-cjk`
- CUI 与全部图片解码器已固定在 `third_party/`，无需单独安装，也不需要联网

### Windows（MSVC + Ninja）

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### Linux / macOS

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### 运行

```sh
./build/bin/yamd README.md
./build/bin/yamd --version
```

Windows 使用 Ninja 时程序在 `build\bin\yamd.exe`；多配置生成器（如 Visual Studio）在 `build\bin\RelWithDebInfo\yamd.exe`。

时钟噪声较大的机器可用 `YAMD_TEST_TIMING=0` 保留帧时间输出但不判 P99/掉帧阈值；或用 `-DYAMD_BENCH_GATE=OFF` 关闭性能门禁；消毒器构建用 `-DYAMD_SANITIZE=ON`。

## 配置位置

- 配置：`%APPDATA%\YaMD\config.jsonc`（Linux/macOS 为 `$XDG_CONFIG_HOME/yamd/config.jsonc` 或 `~/.config/yamd/config.jsonc`，可用 `YAMD_CONFIG` 覆盖）
- 语言包：`<配置目录>/lang/<id>.json`
- 主题：`<配置目录>/themes/`
- 图片缓存：默认 `<配置目录>/cache/images/`，可在偏好设置或配置文件的 `image_cache_dir` 修改
- 下载的更新安装包：`<配置目录>/updates/`

## 项目结构

```text
src/
  core/       文本内核、文档模型、Markdown 解析、命令表、排版、字体、公式与图表
  service/    文件读写、设置、主题、语法高亮、图片解码与缓存、导入导出、更新与 SHA-256
  shell/      界面：外壳、画布编辑、更新弹窗、偏好设置
  app/        应用生命周期、多标签、工作区与后台任务
  support/    内存池、时钟、日志、路径与平台辅助
tests/        单元、集成、规范、交互测试与夹具
  data/       CommonMark 0.31.2、UAX #29、性能基线
tools/        基准、数据集、模糊测试、发布打包（NSIS）与变异测试
third_party/  CUI 1.6.0 与图片解码器（固定版本）
docs/         产品、功能矩阵、交互、架构、NFR、TDD、风险与验证报告
```

## 文档

| 文档 | 内容 |
|---|---|
| [01 产品定位与范围](docs/01-product-scope.md) | 为谁做、做到什么程度、明确不做什么、与 Typora 的约定差异 |
| [02 功能清单与对标矩阵](docs/02-feature-matrix.md) | 159 项功能的逐项对照、优先级与里程碑 |
| [03 交互与布局](docs/03-interaction-layout.md) | 窗口结构、显示状态、菜单与快捷键 |
| [04 架构与数据模型](docs/04-architecture.md) | 分层、数据模型、线程、CUI 缺口、主题与扩展 |
| [05 非功能需求](docs/05-nfr.md) | 启动、延迟、内存、稳定性、安全的数值门槛 |
| [06 TDD 开发计划](docs/06-tdd-plan.md) | 里程碑红-绿-重构序列与验收标准 |
| [07 风险与优先级](docs/07-risks-and-priorities.md) | 优先级判定、裁剪顺序、风险与应对 |
| [验证报告目录](docs/verification/) | M0–M7 进展、覆盖率、性能与验收记录 |

功能编号为 `FR-域-序号`，非功能编号为 `NFR-域-序号`，测试用例编号为 `TC-域-序号`，里程碑为 M0–M11。编号规则与测试层级见 [06 的 6.3 节](docs/06-tdd-plan.md)。

## 参与开发

项目处于早期，接口和文档仍在快速变化。提交前请先读 [04 的 4.1 节](docs/04-architecture.md) 与 [06 的 6.2 节](docs/06-tdd-plan.md)，并确保：

- `ctest` 在本地通过；
- 缺陷修复附带一个先失败、后通过的测试；
- 核心层不调用 CUI；新增界面 CUI 调用放在 `ui_cui` 适配层。

## 许可

YaMD 以 [MIT 许可](LICENSE) 发布，Copyright (c) 2026 YaMD contributors。你可以自由使用、修改和再分发，包括商业用途，只需在副本中保留版权声明与许可声明。`third_party/cui/` 是 CUI 1.6.0（固定提交 `29d34e4`），同为 MIT 许可；其余第三方组件的来源、版本与许可证见 [third_party/THIRD_PARTY.md](third_party/THIRD_PARTY.md)。

## 参考

- [CUI](https://github.com/yappologistic/CUI)：窗口、控件、自绘画布与测试接口
- [CommonMark 0.31.2](https://spec.commonmark.org/) / [GFM](https://github.github.com/gfm/)：Markdown 解析验收依据
- [UAX #29](https://www.unicode.org/reports/tr29/) / Unicode 17.0.0：字素簇分段
- [Typora 文档](https://support.typora.io/)：功能对标基线
