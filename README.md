<div align="center">

# YaMD

**原生 C99 桌面 Markdown 编辑器 · 以 Typora 为功能基线**

打开即写，标记自动隐藏，文件始终是普通 Markdown。

[![CI](https://github.com/lichuhui/YaMD/actions/workflows/ci.yml/badge.svg)](https://github.com/lichuhui/YaMD/actions/workflows/ci.yml)
![Version](https://img.shields.io/badge/version-0.1.0-blue)
![Language](https://img.shields.io/badge/C-C99-555)
![Platform](https://img.shields.io/badge/platform-Windows%20%7C%20macOS%20%7C%20Linux-lightgrey)

</div>

> [!WARNING]
> **项目处于早期开发中（v0.1.0，状态截至 2026-12-13）。** 目前可运行的是工程基线、文本内核和 Markdown 解析内核；**还没有可日常使用的所见即所得编辑器界面**。下文标注“1.0 目标”的内容是设计与验收目标，不代表已经交付。

## YaMD 是什么

YaMD 是一款用 C99 编写、基于 [CUI](https://github.com/yappologistic/CUI) 的桌面 Markdown 编辑器。它以 Typora 1.14.18 为功能基线，目标是在保留“打开即写、标记自动隐藏、文件就是普通文件”的写作体验的同时，把启动速度、内存占用和稳定性作为硬指标。

它不携带浏览器内核，不常驻后台，也不收集遥测；只在本机图片缓存缺失时为文档中引用的远程图片下载一次并写入本地缓存，之后离线可读。文档始终是磁盘上的普通文本文件；屏幕上的一切排版都由源码推导，保存时不存在“导出回 Markdown”的损耗。

选择 C99 不是怀旧：没有托管运行时和浏览器内核，启动路径、常驻内存和崩溃面都更可控；代价是排版、编辑器和解析器必须自己实现。YaMD 把这部分工作拆成不依赖窗口的核心层，用规范测试、模糊测试和性能门禁兜底。

对标指功能目标一致，不是逐像素复制。三平台标签页、内置常用导入导出、每个窗口一个进程等有意差异，记录在 [01 的 1.6 节](docs/01-product-scope.md)。

**面向**：用本地文件夹写书稿、论文、技术文档和知识库的人；从 Typora 迁移、希望文件和主题无需转换的人；在意启动速度与大文档流畅度的人。

**不做**：移动端、网页版、云同步与账户系统、可加载原生代码的插件、文档内嵌脚本、遥测。

## 设计原则

1. **文件就是数据。** 文档始终是磁盘上的普通文本文件；不维护私有数据库，不改用户没有要求修改的内容。
2. **源码是唯一事实。** 排版、光标、选区都由源码推导；任何操作都是一次可撤销的源码修改，保存没有格式损耗。
3. **绝不弄丢或弄坏用户文件。** 数据安全优先于功能，功能优先于性能，性能优先于外观。
4. **不等待。** 打开、输入、滚动、搜索都不因文档变大而卡住；做不完的工作切片放到后台。
5. **不给系统增加负担。** 不常驻后台进程，不修改系统设置；除打开文档时把其中的远程图片下载一次到本地缓存外不发起网络请求；文件关联仅在用户开启时注册。
6. **可度量才算完成。** 每项功能有验收用例，每项非功能要求有数值门槛。

## 现在能做什么

| 已有能力 | 说明 |
|---|---|
| 最小可用流程 | `yamd <file>` 打开 CUI 窗口，画布显示纯文本，可输入、退格、移动光标，状态栏显示行列 |
| 文本内核 | 片段表存储、事务撤销/重做、输入合并、行索引、UTF-8 校验、字素簇导航、GB18030/Big5/Shift_JIS 往返 |
| Markdown 解析 | CommonMark 0.31.2 全部 652 个示例通过；语法树带源码范围；输出参考 HTML |
| 排版内核 | 字体链（sfnt 解析、按码点回退、缺失计数）与字形光栅化（非零环绕、4×4 超采样、覆盖率），无字体文件时退回确定性参考度量。PNG 解码由 Wuffs 0.3.6 完成（块校验、zlib、五种过滤器、五种颜色类型、位深 1–16、Adam7），只读 33 字节文件头就能给出显示尺寸，所以图片在像素到达之前就有正确的盒子。设备无关盒子：字体度量、贪心折行（含东亚宽度与五个禁则例外）、段落，以及标题、引用、列表、分隔线、代码块、表格六类块。代码块等宽并带右对齐行号，表格列宽取自分隔行的破折号个数，图片底边贴基线、超出列宽按比例缩。惰性排版按数字视口只排上下各一屏的块，远处的块按源码行数估算高度（总高度等于各块高度之和，已测量的高度在盒子释放后保留） |
| 图片与设置 | 阅读视图加载本地图片与缓存后的远程图片：PNG 用 Wuffs 0.3.6；JPEG 用 libjpeg-turbo 3.2.1（TurboJPEG）；WebP 用 libwebp 1.6.0；AVIF 用 libavif 1.4.2 + dav1d 1.5.5；SVG 用 resvg 0.51.0（静态图形、路径、渐变、蒙版与滤镜；不启用文本和嵌入位图）；GIF（首帧）、BMP、TGA 仍用 stb_image 2.30。三平台走同一套 C 解码库，不再依赖 Windows WIC。远程图片下载一次到 `cache/images/<hash>.img` 后按本地文件读取。第三方版本、许可证与构建目标见 `third_party/THIRD_PARTY.md`。`View` 菜单可勾选 `Remote images` 开关远程下载、`Image cache folder...` 选择缓存目录；也可编辑 `%APPDATA%\YaMD\config.jsonc`（Linux/macOS 为 `$XDG_CONFIG_HOME/yamd/config.jsonc` 或 `~/.config/yamd/config.jsonc`，可用 `YAMD_CONFIG` 覆盖）中的 `remote_images` 与 `image_cache_dir` |
| 工程与质量 | `yamd_tests` 213 个用例、13250 个断言；1000 万次文本模糊测试与 100 万次编辑模型模糊测试；三平台 CI；25% 性能门禁 |
| 尚未完成 | 渲染管线、所见即所得、文件树与标签页、主题、公式与图表、导入导出 |

## 1.0 功能蓝图

以 Typora 1.14.18 为基线，逐项对照 159 项功能：111 项完全对标、34 项等价实现、9 项排入 1.x、4 项不做、1 项为 YaMD 增强；其中 111 项是 1.0 门槛。

| 领域 | 目标 |
|---|---|
| 写作体验 | 无缝实时预览；源码模式；专注模式、打字机模式；全屏与显示缩放；三平台标签页；大纲、文件树、文件列表、全局搜索侧栏 |
| Markdown | CommonMark 0.31.2 + GFM；表格、任务列表、脚注、目录、提示块、Front Matter、Emoji、上下标与高亮；围栏代码块与语法高亮；行内/块级公式；flow、sequence、mermaid 图表 |
| 文件与工作区 | 原子保存；每 10 秒恢复快照；外部修改检测；UTF-8/GB18030/Big5/Shift_JIS；LF/CRLF/CR 原样保存；快速打开、最近文件、拖放 |
| 编辑效率 | 查找替换（正则、全词、大小写）；跨文件搜索；字数统计；Hunspell 拼写检查；自动配对、Emoji 补全 |
| 输出与定制 | PDF、HTML、图片、Word、ODT、RTF、ePub、LaTeX；6 套内置主题；CSS 子集与 `base.user.css`；自定义键位、语言包、语法定义、外部命令 |
| 平台 | Windows 10 1809+、macOS 12+、Ubuntu 20.04+；x86-64 与 ARM64；100%–400% 缩放；中日韩输入法 |

### 所见即所得不是并排预览

每个块有三种状态：**渲染态**隐藏 Markdown 标记，只显示排版结果；**展开态**在光标进入时临时显示标记；**编辑态**把整个块当纯文本编辑。光标移动、点击命中和选区扩展都通过显示模型映射回源码偏移，因此“在排版结果上编辑”和“源码是唯一事实”并不矛盾。

菜单、快捷键、右键菜单和命令面板共享同一张命令表；每个命令带可用条件、选中状态和平台默认键位，改键时做冲突检测。

## 技术特点

> 以下是架构设计；已经落地的部分见“现在能做什么”。

| 设计 | 做法 | 为什么重要 |
|---|---|---|
| 源码唯一事实 | 文档模型只保存源码；排版、光标、选区都由源码偏移推导 | 保存无格式损耗；撤销就是源码事务；与 Typora 文件直接互通 |
| 片段表 + 有序行索引 | 原文与新增段分片存储；片段表带子树字节数；行索引记录每行起点，编辑后惰性重建 | 编辑不搬移全文；大文档的行定位为对数时间 |
| 视口排版 | 只解析、排版、绘制视口附近的块，其余块用估算高度 | 内存和每帧工作量与文档长度解耦 |
| 增量解析 | 按修改范围找出脏块，只重解析受影响的块（M2 目标） | 输入延迟不随文档变大 |
| 原生 C99 + CUI | 窗口、菜单、标签页用 CUI；排版、编辑器、解析器自研 | 不带 Chromium/Node；M0 的 MinSizeRel 构建实测 301 KB |
| 原子保存 | 同目录临时文件 → 落盘 → 原子替换；每 10 秒写恢复快照 | 中断不损坏原文件；最多丢 10 秒输入 |
| 可测试架构 | 核心层不依赖 CUI；测试可注入输入、读回绘制、用隐藏窗口截图 | 规范测试、模糊测试和 CI 门禁可以自动运行 |

目标分层如下。核心层和服务层不调用 CUI；界面层的 CUI 调用收敛到 `ui_cui` 适配模块，升级 CUI 时只需要检查这一层。当前外壳仍在向这个目标收敛。

```text
界面层  shell · editor · render · ui_cui        （唯一调用 CUI）
   ↓
核心层  cmd · model · md · text · layout · font  （无窗口可测试）
   ↓
服务层  file · workspace · io · search · config
   ↓
平台层  Win32 · Cocoa · X11 · 字体 · 剪贴板
```

### 性能门槛

| 指标 | 1.0 门槛 |
|---|---|
| 热启动到首帧 | P50 ≤ 40 ms，P99 ≤ 80 ms |
| 10 MB 文档按键到帧提交（内部） | P99 ≤ 8 ms |
| 打开 10 MB 文档到首屏 | ≤ 300 ms |
| 空文档常驻内存 | ≤ 25 MB |
| 10 MB 文档常驻内存 | ≤ 200 MB |
| 72 小时脚本化操作 | 0 崩溃、0 未响应 |

这些是设计门槛，不是当前实测。M0 已建立度量工具链，并在单机上记录了第一组首帧数据：软件渲染 32 ms；GPU 路径约 207 ms，其中约 190 ms 是显卡驱动初始化。完整数据见 [M0 验收报告](docs/verification/m0-report.md)。

## 路线图

| 阶段 | 里程碑 | 状态 |
|---|---|---|
| 工程与内核 | M0 工程基线 · M1 文本内核 · M2 Markdown 解析 | M0 完成；M1 功能与验证完成，待最终验收；M2 基本完成（目录交互待做） |
| 编辑器 | M3 排版与渲染 · M4 所见即所得 | M3 主体完成（字体链与光栅化、段落与六类块与图片、惰性排版、主题、滚动与打开性能、窗口输入链路）；M4 进行中（显示模型、光标/选区/剪贴板、样式与块命令、源码视图、图片与缓存、回车/退格/Delete 规则表、列表缩进（含有序列表嵌套往返）、任务复选框点击切换、菜单命令表/右键菜单、输入法提交路径（候选窗跟随光标）、D-L 增量编辑路径/编辑延迟与 100 万次随机按键/命令编辑模糊测试已落地；20 个循环完成，待里程碑最终验收） |
| 工作区与能力 | M5 文件/工作区 · M6 表格/图片/代码 · M7 公式/图表 · M8 编辑效率 | M5 进行中（循环 1–9：换行符多数识别、无修改往返、保存中途终止、只读目录与磁盘写满、外部修改 2 秒轮询自动重载、保存前冲突三选项对话框、每 10 秒恢复快照与启动恢复、可配置定时自动保存已完成）；M6 的图片解码与缓存、表格单元格编辑已提前落地；M7 公式/图表排版内核已实现，编辑交互与渲染集成未做 |
| 交付 | M9 导入导出 · M10 主题/键位/偏好 · M11 加固与发布 | 未开始 |

M0 的 5 项验收全部通过，三个平台的 CI 已跑通。M1 的文本内核功能、基准、1000 万次模糊测试与覆盖率已完成，待里程碑最终验收。当前工作区中，M2 已完成 CommonMark 0.31.2 的 652 个示例，以及 GFM 的表格、任务列表、删除线、裸链接与 tagfilter；Typora 的 Front Matter、提示块、下标/上标/高亮、Emoji、脚注、目录、公式与图表解析、严格模式及 300 例扩展测试集已完成（Front Matter 只在确实闭合时成立，未闭合的首行 `---` 退回分隔线——这条缺陷由模糊测试发现，已修，远处造出闭合行的编辑同时补了整体重解析的守卫）；增量解析核心已实现（局部段落更新中位 0.42 ms；D-L 1000 次随机编辑全字段一致；随机编辑不再回退全量，增量均值 43.5 ms）；1 亿次随机输入模糊测试已通过；D-P 超限样本通过复杂度上限安全截断。目录交互仍在进行。M7 的公式与图表排版内核（`display`/`math`/`diag`，设备无关盒子）已实现并接入测试：公式的解析/分式/根式/大型运算符/可伸长括号/矩阵与流程图的解析/时序图布局共 12 个用例、10 万次模糊测试烟测；公式编号（FR-MATH-004）按文档顺序在渲染层发放，支持只编号带 `\label` 的公式或全部编号，`\ref` 在公式与正文里都解析（渲染开销约为不编号时的 0.7 倍，1000 个公式的文档上不到 1 ms）。编辑交互与渲染集成仍属 M4/M7 后半，300 例对照公式集与性能门禁尚未做。M4 的 20 个循环已全部落地（三平台真实输入法候选窗与 24 小时浸泡仍属人工/夜间验收），单文档的只读渲染、图片显示、所见即所得编辑、命令、输入法与编辑模糊测试已经可用；M5 已开始文件服务（循环 1–9 的原子保存、编码/换行、故障注入、外部修改检测/冲突处理、恢复快照与定时自动保存完成），其余 M5–M11 主体（多文件/工作区、代码高亮、完整图表编辑、编辑效率、导入导出、偏好与发布）尚未开始。全部 12 个里程碑估计 52–70 人周。

## 构建与运行

### 依赖

- CMake 3.20 及以上
- C99 编译器：MSVC 2022、GCC 或 Clang
- Rust 1.89+ 与 Cargo：构建 resvg 的静态 C ABI（`third_party/resvg-capi`）
- Linux：iconv（glibc 自带）
- 不需要 NASM/Meson/pkg-config：dav1d 以 C 源码编译，libjpeg-turbo 关闭 SIMD 并用其 ExternalProject 构建
- 测试需要中文系统字体：Windows 用微软雅黑，macOS 用苹方；最小 Linux 环境安装 `fonts-wqy-microhei` 或 `fonts-noto-cjk`
- CUI 与全部图片解码器已固定在 `third_party/`，无需单独安装，也不需要联网；版本与许可证见 `third_party/THIRD_PARTY.md`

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

### 测试说明

`ctest` 会运行单元/集成测试、版本检查、1000 万次文本模糊测试、数据集可复现性检查和 25% 性能门禁。共享虚拟机噪声较大时可用 `YAMD_TEST_TIMING=0` 保留帧时间输出但不判 P99/掉帧阈值（CI 仅在 macOS 构建矩阵这样设置，Linux/Windows 与本地默认仍按 NFR 判定）。当前工作区结果：

- `yamd_tests`（Windows 本地）：213 个用例，13250 个断言；功能与结构断言全部通过，性能用例 TC-WYS-018 在当前共享机负载下 P99 时钟判定未过（`YAMD_TEST_TIMING=0` 下 213 例 / 13241 断言全过；性能判定随负载浮动，`yamd_bench_gate` 同；跨应用剪贴板 TC-SHELL-025 需要本机系统剪贴板可用）
- CommonMark 0.31.2：652/652
- 文本模糊测试：10,000,000 次随机编辑，消毒器运行无报告
- 编辑模型模糊测试：1,000,000 次随机按键与命令（seed 20261216，CTest `yamd_wys_fuzz`），每步检查 I1/I3/I5/I8；`yamd_tests` 内另跑 2 万次烟测（`TC-WYS-019-SMOKE`）。24 小时浸泡用 `yamd_wys_fuzz --seconds 86400 --iterations 50000`（消毒器下跑 `build-asan` 可执行文件）
- 覆盖率：`text` 行 98.51% / 分支 91.15%，`model` 行 97.87% / 分支 85.02%，
  Markdown 内核（`md.c` / `md_block.c` / `md_inline.c` / `md_html.c` / `md_ref.c`）行 96.76% / 分支 85.03%

模糊测试在普通构建下约 50 秒，MSVC AddressSanitizer 下约 6 分 25 秒。时钟噪声较大的机器可以 `-DYAMD_BENCH_GATE=OFF` 关闭性能门禁；消毒器构建请用 `-DYAMD_SANITIZE=ON`。

## 项目结构

```text
src/
  core/       文本内核、文档模型、Markdown 解析、字素簇、编码
  service/    文件读写：原子保存、编码识别、换行符
  shell/      CUI 适配、编辑画布、窗口外壳
  app/        命令行参数
  support/    内存池、时钟、日志、追踪
tests/        单元、集成、规范、交互测试与夹具
  data/       CommonMark 0.31.2、UAX #29、性能基线
tools/        基准、数据集、模糊测试、启动/内存测量、技术验证、变异套件（mutate/）
third_party/cui/  CUI 1.5.0（固定提交 5f1f2f0，MIT）
docs/         产品、功能、交互、架构、NFR、TDD、风险与验收报告
```

## 文档

| 文档 | 回答的问题 |
|---|---|
| [01 产品定位与范围](docs/01-product-scope.md) | 为谁做、做到什么程度、明确不做什么、与 Typora 的约定差异 |
| [02 功能清单与对标矩阵](docs/02-feature-matrix.md) | 159 项功能的逐项对照（含 1 项 YaMD 增强）、优先级与里程碑 |
| [03 交互与布局](docs/03-interaction-layout.md) | 窗口结构、三种显示状态、菜单与快捷键 |
| [04 架构与数据模型](docs/04-architecture.md) | 分层、数据模型、线程、CUI 缺口、主题与扩展 |
| [05 非功能需求](docs/05-nfr.md) | 启动、延迟、内存、稳定性、安全的数值门槛 |
| [06 TDD 开发计划](docs/06-tdd-plan.md) | 12 个里程碑的红-绿-重构序列与验收标准 |
| [07 风险与优先级](docs/07-risks-and-priorities.md) | 优先级判定、裁剪顺序、风险与应对 |
| [M0 验收报告](docs/verification/m0-report.md) | 工程基线、技术验证 V1–V10、首帧与基准实测 |
| [M1 进展](docs/verification/m1-progress.md) / [覆盖率](docs/verification/m1-coverage.md) | 文本内核落地情况与覆盖率测量 |
| [M2 进展](docs/verification/m2-progress.md) | Markdown 解析内核的规范通过率、GFM 扩展与缺口 |

功能编号为 `FR-域-序号`，非功能编号为 `NFR-域-序号`，测试用例编号为 `TC-域-序号`，里程碑为 M0–M11。编号规则与测试层级见 [06 的 6.3 节](docs/06-tdd-plan.md)。

## 参与开发

项目处于早期，接口和文档仍在快速变化。提交前请先读 [04 的 4.1 节](docs/04-architecture.md) 与 [06 的 6.2 节](docs/06-tdd-plan.md)，并确保：

- `ctest` 在本地通过；
- 缺陷修复附带一个先失败、后通过的测试；
- 核心层不调用 CUI；新增的界面 CUI 调用放在 `ui_cui` 适配层。

## 许可

YaMD 自身的许可证尚未确定。仓库内 `third_party/cui/` 是 CUI 1.5.0（固定提交 `5f1f2f0`），MIT 许可；第三方组件的来源、版本与许可证记录在 [04 的 4.13 节](docs/04-architecture.md)。

## 参考

- [CUI](https://github.com/yappologistic/CUI)：窗口、控件、自绘画布与测试接口
- [CommonMark 0.31.2](https://spec.commonmark.org/) / [GFM](https://github.github.com/gfm/)：Markdown 解析的验收依据
- [UAX #29](https://www.unicode.org/reports/tr29/) / Unicode 17.0.0：字素簇分段
- [Typora 文档](https://support.typora.io/)：功能对标基线
