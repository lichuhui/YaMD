<div align="center">

# YaMD

**原生 C99 桌面 Markdown 编辑器 · 以 Typora 为功能基线**

打开即写，标记自动隐藏，文件始终是普通 Markdown。

[![CI](https://github.com/lichuhui/YaMD/actions/workflows/ci.yml/badge.svg)](https://github.com/lichuhui/YaMD/actions/workflows/ci.yml)
![Version](https://img.shields.io/badge/version-0.2.0-blue)
![Language](https://img.shields.io/badge/C-C99-555)
![Platform](https://img.shields.io/badge/platform-Windows%20%7C%20macOS%20%7C%20Linux-lightgrey)

</div>

> [!WARNING]
> **项目处于早期开发中（v0.2.0，状态截至 2026-12-21）。** 目前可运行的是工程基线、文本内核和 Markdown 解析内核；**还没有可日常使用的所见即所得编辑器界面**。下文标注“1.0 目标”的内容是设计与验收目标，不代表已经交付。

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
| 工程与质量 | `yamd_tests` 303 个用例、24083 个断言（`YAMD_TEST_TIMING=0` 口径）；1000 万次文本模糊测试与 100 万次编辑模型模糊测试；三平台 CI；25% 性能门禁 |
| 尚未完成 | 渲染管线、所见即所得、文件树与标签页、主题、公式与图表、导入导出 |

## 1.0 功能蓝图

以 Typora 1.14.18 为基线，逐项对照 159 项功能：111 项完全对标、34 项等价实现、9 项排入 1.x、4 项不做、1 项为 YaMD 增强；其中 111 项是 1.0 门槛。

| 领域 | 目标 |
|---|---|
| 写作体验 | 无缝实时预览；源码模式；专注模式、打字机模式；全屏与显示缩放；三平台标签页；大纲、文件树、文件列表、全局搜索侧栏 |
| Markdown | CommonMark 0.31.2 + GFM；表格、任务列表、脚注、目录、提示块、Front Matter、Emoji、上下标与高亮；围栏代码块与语法高亮；行内/块级公式；flow、sequence、mermaid 图表 |
| 文件与工作区 | 原子保存；每 10 秒恢复快照；外部修改检测；UTF-8/GB18030/Big5/Shift_JIS；LF/CRLF/CR 原样保存；快速打开、最近文件、拖放 |
| 编辑效率 | 查找替换（正则、全词、大小写）；跨文件搜索；字数统计；Hunspell 拼写检查；自动配对、智能标点、Emoji 补全 |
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
| 工作区与能力 | M5 文件/工作区 · M6 表格/图片/代码 · M7 公式/图表 · M8 编辑效率 | M5 进行中（循环 1–17 功能循环全部落地：换行符多数识别、无修改往返、保存中途终止、只读目录与磁盘写满、外部修改 2 秒轮询自动重载、保存前冲突三选项对话框、每 10 秒恢复快照与启动恢复、可配置定时自动保存、多标签页与关闭未保存询问、标签拖动排序、退出写会话/重启恢复标签与滚动位置、会话 2 秒延迟后台写盘、恢复快照后台写线程（NFR-PERF-034：1 MB UI 序列化中位 0.248 ms、后台写入中位 5.51 ms）、大文档后台保存（NFR-PERF-033：10 MB UI 中位 7.64 ms、总耗时中位 38.82 ms）、后台任务队列（目录扫描/搜索/快速打开索引/大纲重建后台化、过期结果丢弃）、窗口几何与侧边栏状态随会话保存恢复、侧边栏控件与四个面板内容（文件树/文件列表排序过滤与 2 秒刷新、大纲点击跳转/折叠与扁平切换/拖动重排、搜索面板）、快速打开 Ctrl+P 模糊匹配、命令行 --new/--reopen-file/缺失路径新建、只读模式（自动/手动切换与修改命令禁用）已完成；打开/另存为图形文件选择器（含 All files 切换与覆盖确认）与重新打开已关闭标签（Ctrl+Shift+T）已完成；新建与新建标签页（Ctrl+N / Ctrl+Alt+T）、新建窗口（Ctrl+Shift+N / --new-window）已完成；文件树操作（新建/重命名/复制/移到废纸篓/复制路径/文件管理器显示/在新窗口打开/撤销最后一次操作）已完成；性能/稳定性验收等待做）；M6 已启动：图片解码与缓存、表格单元格编辑已提前落地；第八十三至八十五轮落地表格创建（管道表头行回车转换为表格、Ctrl+T 行列对话框）、单元格 Tab/Shift+Tab 导航（末格新增一行）与单元格内输入、行/列增删（Ctrl+Enter、Ctrl+Shift+Backspace、表格右键菜单 Insert column right / Delete column）、列边界拖动改写分隔行破折号（布局列宽按新比例变化）、Alt+Up/Down 移动正文行、悬停工具栏（Left/Center/Right 改当前列对齐、Add/Delete row、Add/Delete column、Delete table）与拖动排序（拖动正文行左侧留白条移动整行、拖动表头单元格顶部留白条移动整列，对齐随列移动），TC-TBL-001 至 008 全部通过；第八十六轮落地代码语法高亮（自研数据驱动词法引擎、30 种核心语言样例、125 项以上名称/别名可识别、用户语法定义与 grammars 目录加载、逐行状态增量会话、5000 行高亮中位 6.1 ms 且布局支持先纯文本后着色、主题新增代码关键字/注释/字符串/数字/字面量/类型六色），TC-CODE-001 至 005 全部通过；第九十八轮落地行/列头悬浮增删按钮与超过 6 列 10 行改为输入数量（行/列头 `+`/`-` 按钮与悬停保持、10 行/6 列后数量输入框、核心多行多列插入与形状查询，TC-TBL-009/010 通过）、第八十七轮把增量高亮会话与后台高亮接入阅读视图（代码块首帧纯文本、后台线程算完下一帧着色、单块增量编辑只重扫受影响行），TC-CODE-004/005 补上视图级断言；第八十八轮解决视图高亮剩余限制（嵌套在引用/列表里的代码块进入同一缓存与后台路径、后台按 256 行分片并可取消任务、待处理块编辑取消任务后接管部分会话同帧增量更新、块数变化只平移后缀缓存不整表清空、滚动离开保留范围淘汰缓存并滚回重亮），TC-CODE-006 至 008 通过；第九十七轮落地顶层代码块的浮层语言输入框、悬停收起标签与复制按钮（TC-CODE-009 通过）；第一百零七轮补齐代码块行号与自动换行偏好、默认语言与上次语言、Ctrl+Shift+K 插入空代码块命令与语言补全下拉（TC-CODE-010 至 012 通过）；第一百零八轮落地更深词法（块注释嵌套、JS/TS 模板字符串 `${...}` 插值、HTML `<script>`/`<style>` 内嵌 JS/CSS）与主题文件自定义代码配色（`themes/` 目录 CSS 子集解析 `.cm-*`/`.md-fences` 代码颜色、`:root` 变量与 `var()`、`<主题>.css` → `base.user.css` → `<主题>.user.css` 层叠，TC-CODE-013/014 通过）；第一百零九轮解决上述已知限制（Python f-string 与 Ruby `#{}` 插值、HTML `script`/`style` 按 `type` MIME 识别、插值栈 8 层；主题扩展全部文档颜色令牌与边框色、渐变取首色、`:root` 变量两遍收集与 16 层 `var()`、浅色/深色主题名偏好与 Appearance 页输入、主题文件 mtime/size 变更热重载，TC-CODE-015、TC-CODE-014 扩展、TC-PREF-001/003 扩展通过）；第一百一十轮落地 M10 自定义键位（`service/keymap` 默认键位表与组合键解析/格式化、`keybindings.jsonc` 读写与原子加载、冲突检测与首命令解析、命令 kebab-case 稳定名；shell 快捷键分发与菜单标签改由 keymap 驱动；Preferences 新增 Shortcuts 页逐命令录制、清除与冲突标注，Save 持久化并立即生效、Close/Esc 丢弃；TC-CMD-003/004/005 通过）；第一百一十一轮落地 M8 自动配对（`core/edit_rules` 括号/引号与 Markdown 符号两类开关、开括号插入配对、闭合符跳过、选区按配对/`= $ ^` 包裹并保持选区、单步撤销；配置 `auto_pair_brackets`/`auto_pair_markdown` 默认开启、Editor 偏好页两开关持久化并即时生效，TC-FIND-011 通过）；第一百一十二轮落地 M8 智能标点（智能引号按前文空白/开括号/词尾决定弯引号方向、选区包裹与自动配对成对插入/跳过闭合弯引号、转义、`--`/`---`/`...` 转短破折号/长破折号/省略号，代码/公式/图表/Front Matter/HTML 块与行内代码/公式/HTML 忽略；配置 `smart_quotes`/`smart_dashes` 默认关闭、Editor 偏好页两开关持久化并即时/重启生效，TC-WYS-036 通过）；第一百一十三轮落地 M9 HTML 导出（`service/io` 文档壳/主题 CSS/大纲侧栏/head 与 body 附加/本地图片内嵌 data URI 或保留相对路径；导出安全模式转义全部原始 HTML 与危险链接/图片协议置 `#`；临时文件+原子替换写盘，TC-IO-001/002 通过）；第一百一十四轮把 File > Export 菜单命令接入（`YAMD_CMD_EXPORT`/Export... 行、HTML 保存选择器默认同目录 `.html` 文件名与覆盖确认、Esc 取消、只读可导出、未命名默认 Untitled.html、选中后写 HTML 并提示 Exported <file>，TC-IO-015 与 TC-WYS-017 菜单遍历通过）；第一百一十五轮落地多格式导出对话框（File > Export 先开对话框：左侧 HTML/PDF/Image/Word/ODT/RTF/ePub/LaTeX/MediaWiki 格式列表，右侧 HTML 选项含主题 CSS/大纲侧栏/内嵌本地图片/严格 GFM/head 与 body 附加；不可用格式显示未实现说明并禁用 Export；Export 与 Export with last settings 打开 HTML 保存选择器；上次成功导出写入 config.jsonc 的 export_* 键，对话框与重启恢复，按上次设置导出忽略当前编辑，取消不改设置；当前主题按浅/深模式读取 themes 级联 CSS，TC-IO-016 通过）；第一百一十六轮解决导出流程限制（后台导出任务、状态栏进度与 Cancel export、取消不留残缺目标（TC-IO-013）；Preferences Export 页默认导出目录并写入 config.jsonc、按上次设置直接写 <导出目录或文档目录>/<基名>.html 且目标已存在回退覆盖确认（TC-IO-017）；多行 head/body 文本域、按格式主题覆盖 export_theme、Front Matter 导出设置覆盖与严格模式跳过 Front Matter（TC-IO-018），TC-IO-015/016 与 TC-PREF-001/003 扩展）；第一百一十七轮落地 M9 PDF 导出（`service/pdf` 自研 PDF 1.7：纸张/页边距/自定义尺寸、按行分页与一级标题前分页、页眉页脚 `{title}/{page}/{pages}`、元数据、标题书签大纲、嵌入 TrueType Type0/Identity-H 字体与 ToUnicode 文本、本地图片 XObject、外链 URI 与内部锚点注释及危险协议丢弃；导出对话框 PDF 选项与 PDF 保存选择器、后台 worker 接入与上次设置直接导出、配置键 export_pdf_* 与 Front Matter `yamd-export-paper/margins/...` 覆盖，TC-IO-003/004/005/006/019 通过，TC-IO-018 与 TC-PREF-001 扩展）；第一百一十八轮落地 M9 图片导出并解决导出/PDF 限制（`core/png` 新增自研 PNG 编码器：RGBA8、CRC/Adler、质量 ≤50 存储块 / >50 固定 Huffman + 贪心 LZ77 无损压缩；新增 `service/image_export`：默认宽 640px、字号 16、质量 90，按阅读视图同一布局/主题/渲染管线整篇绘制（24px 左右边距、本地与缓存图片、主题文件级联、深色主题、严格模式跳过 Front Matter），像素与同宽高屏幕快照逐像素一致；四阶段取消检查与原子写盘；导出对话框 Image 页宽度/字号/质量数字框与 Theme 输入、PNG 保存选择器；配置键 `export_image_width/font_size/quality` 与 Front Matter `yamd-export-image-*` 覆盖；同时 PDF 支持主题文件级联、粗体描边/斜体倾斜合成与严格模式跳过 Front Matter；关闭会话恢复后退出不再覆盖 session 文件；保存相对导出目录立即相对配置目录展开，TC-IO-007/020 通过，TC-IO-003/004/016/017/018/019 与 TC-PREF-001/002 扩展）；第一百一十九轮让图片导出与阅读视图一起渲染公式与图表（布局层接入 M7 `math`/`diag` 内核：`YAMD_MD_MATH_BLOCK`/`YAMD_MD_DIAGRAM_BLOCK` 生成居中块，按字号缩放并按列宽缩小，解析失败或空图表回退源码代码块；渲染器绘制公式文本/分式线/上下标/矩阵/可伸长分隔符（修正右分隔符）与流程图节点/箭头、时序图参与者/生命线/消息箭头，全部使用主题令牌；新增 `layout.math_diagrams` 选项默认开启、PDF 设 0 保持无空白，TC-LAY-005、TC-IO-007/020、TC-IO-004 扩展，mutate97 39/39）；第一百二十轮让 PDF 导出也绘制公式与图表（PDF 布局启用 `math_diagrams`，遍历器绘制数学文本/分式线、流程图节点/边框/标签与带箭头连线、时序图参与者/生命线/消息箭头与标签；新增 PDF 线条图元按页输出矢量描边；公式与图表块作为分页流条目整体换页；TC-IO-021、TC-IO-004 更新，mutate98 33/33）；第一百二十一轮解决两项限制（PDF 视觉块新增 `layout.max_visual_height` 高度上限并按内容高度缩放，超高公式/图表不再溢出页外，TC-LAY-005、TC-IO-021 扩展；HTML 导出新增 `core/visual_svg`，把公式与图表按同一布局盒树输出为内联 SVG（`currentColor`/透明度随页面 CSS 适配深浅色、非法公式回退转义源码、正常渲染器仍保持 div 输出），TC-IO-022 新增，mutate99 33/33）；第一百二十二轮继续解决限制（PDF 视觉块超高时按内容高度切片分页并裁剪跨页描边，不再整体缩小；HTML SVG 改用主题令牌精确颜色与数学/图表字体栈，导出选项/服务/后台 worker 传递浅深或主题文件级联调色板；流程图支持边标签、时序图支持自消息回环，布局/渲染器/PDF/SVG 四处一致，TC-LAY-005、TC-IO-007/021/022 扩展，mutate100 46/46）；第一百二十三轮继续解决限制（PDF 对文档字体缺失的数学/希腊字符回退内置 Symbol 字体（约 90 个映射，未知字符仍为 `?`）；时序图解析 `activate`/`deactivate` 并生成激活条盒，屏幕/图片/PDF/HTML SVG 四处绘制带边框填充条，TC-IO-004/007/021/022、TC-LAY-005 扩展，mutate101 21/21）；第一百二十四轮继续解决限制（Symbol 映射再扩充希腊变体/花体/双箭头/Unicode 减号等 14 项；时序图激活条支持嵌套层级（最多 8 层，逐层右移 8pt）；流程图跨层或回边改为二次贝塞尔曲线路由（控制点偏移 48pt），渲染器采样、PDF 输出 `c` 曲线、HTML SVG 输出 `Q` 路径，边标签放在曲线中点并收紧竖边标签偏移，TC-LAY-005、TC-IO-004/007/021/022 扩展，mutate102 17/17）；第一百二十五轮继续解决限制（PDF 曲线图元按页边界求解交点并用 de Casteljau 分段裁剪、逐页输出，跨页流程图曲线不再整条画在起始页；Symbol 映射再补 Ω/⋅/⟨⟩/〈〉 6 项；时序图激活条改为每参与者动态栈（取消 8 层上限）并新增 `autonumber`/`autonumber off` 消息编号（dump 与布局标签同步）；图片导出新增 JPEG 格式（TurboJPEG 基线 4:2:0，质量 1–100 真实有损），导出对话框 Image 页新增 PNG/JPEG 选择、JPEG 保存选择器/默认 `.jpg` 扩展、配置键 `export_image_format` 与 Front Matter `yamd-export-image-format`，TC-LAY-005 207、TC-IO-004 77、TC-IO-007 218、TC-IO-016 317、TC-IO-018 146、TC-IO-020 127、TC-IO-021 113、TC-IO-022 58、TC-PREF-001 219，全量 307 例 / 24830 断言，mutate103 38/38）；第一百二十六轮继续解决限制（新增 `service/export_latex` 独立 LaTeX 导出：article 文档壳与常用宏包、特殊字符转义、强调/粗体/删除线/高亮/上下标/行内代码/链接/图片/行内与块公式/脚注/标题/引用与提示框/有序无序列表（含起始计数）/代码块与图表源码 verbatim/对齐表格/分隔线/TOC/原始 HTML 注释、严格模式与原子写盘；导出格式表启用 LaTeX，对话框显示说明、保存选择器 `Export LaTeX`/`*.tex`、后台 worker 分支与取消/写盘/记忆；时序图 `autonumber` 支持起始值与步长参数（`autonumber <start> [step]`，拒绝 step 0）；TC-IO-023 80、TC-LAY-005 224、TC-IO-016 317，全量 308 例 / 24921 断言，mutate104 42/42）；第一百二十七轮继续解决 M9 其余格式（新增 `service/export_rtf`：RTF 1.x 文档壳/字体与颜色表、Unicode `\u` 转义（含高码点有符号与代理对）、段落/标题/行内格式、链接与图片字段、脚注、列表编号/缩进、引用/提示框、代码/公式/图表/HTML 预格式化块、等宽单元格表格、分隔线、TOC、严格模式与原子写盘；新增 `service/export_mediawiki`：维基标记与 HTML 转义、标题、行内格式、外链/File 图片/math、脚注 `<ref>`、列表（有序起始用 `<ol start>`）、引用/提示框、代码/图表/HTML `<pre>`、wikitable 表格对齐、分隔线、`__TOC__`、严格模式与原子写盘；格式表启用 RTF 与 MediaWiki，对话框说明与保存选择器 `Export RTF`/`Export MediaWiki`、后台 worker 文本分支；TC-IO-024 83、TC-IO-025 76、TC-IO-016 299，全量 310 例 / 25068 断言，mutate105 66/66）；第一百二十八轮完成 M9 其余三种容器格式并补齐 ZIP 写入与共享导出辅助（新增 `core/zip` 存储型 ZIP 写入器：UTF-8 本地头/中央目录/EOCD、CRC32、重复名与参数校验，ODF/ePub 的 `mimetype` 首位无压缩；新增 `service/export_util` 共享 XML 转义、危险 URL 协议过滤与纯文本提取；新增 `service/export_docx`：OOXML 包（Content_Types、包与文档关系、document/styles/numbering/footnotes、docProps），标题/段落/行内格式/外部超链接/INCLUDEPICTURE 字段/脚注与引用/列表编号与起始覆盖/引用提示/代码公式图表/等宽表格/分隔线/TOC/严格模式与原子写盘；新增 `service/export_odt`：ODF 1.2 包（mimetype 首位、manifest/content/styles/meta），标题/行内样式/链接/图片框/脚注/列表与自定义起始样式自动样式/引用提示/预格式化代码公式图表/对齐表格/分隔线/TOC/严格模式；新增 `service/export_epub`：EPUB 3 包（mimetype 首位、container/content.opf/nav.xhtml/toc.ncx/style.css），按一级标题分章 XHTML、章节标题、标题锚点与扁平导航/NCX、行内格式/链接图片/脚注回链/列表/引用提示/代码公式图表/表格/分隔线/严格模式；格式表启用 DOCX/ODT/ePub（九种格式全部可用），导出对话框说明与 `Export DOCX`/`Export ODT`/`Export ePub` 选择器、后台 worker 包导出分支；TC-IO-016 279、TC-IO-018 143、TC-IO-026 181、TC-IO-027 136、TC-IO-028 134，全量 313 例 / 25496 断言，mutate106 125/125）；第一百二十九轮落地 M9 内置导入（新增 `core/inflate` 原生 raw DEFLATE 解码：存储/固定/动态 Huffman 与重叠回拷；`core/zip` 增加读取接口：中央目录/EOCD/本地头校验、stored/deflate 解压与 CRC32、拒绝加密/ZIP64；新增 `service/import` 分发与文件读取（扩展名大小写不敏感、`yamd_import_file`/`yamd_import_markdown`）；`service/import_html` 容错 HTML/XHTML 树解析与实体解码，跳过 head/script/style/svg/template/title/noscript 与注释，转换标题/段落/行内格式/链接图片/嵌套与起始列表/引用/代码围栏/数学 class/对齐表格/分隔线；`service/import_latex` 转换文档体/标题/转义/行内格式/链接图片/脚注/引用/列表起始/verbatim/行间公式/表格；`service/import_opml` 标题 H1/嵌套 outline 列表/链接与 feed/_note；`service/import_docx` 解析 OOXML 包（关系/超链接/INCLUDEPICTURE 字段/编号起始/脚注/表格/代码公式/TOC 域/标题与引用样式）；`service/import_epub` 解析 container/OPF/spine、相对路径章节并复用 HTML 转换；`app` 打开路径识别 `.html/.htm/.xhtml/.docx/.tex/.latex/.opml/.epub` 并转换为无路径的修改中未命名文档（HTML 可直接打开），Open 选择器过滤器包含导入格式；TC-IO-029 48、TC-IO-030 22、TC-IO-031 8、TC-IO-032 34、TC-IO-033 39、TC-IO-034 70，全量 319 例 / 25717 断言，mutate107 92/92）；第一百三十轮落地 M9 外部命令导出（`service/process` 新增 `{input}`/`{output}`/`{dir}` 模板引号格式化与已格式化命令行执行器；新增 `service/export_external`：目标旁唯一输入/输出临时文件、输入快照写入、注入式 runner、退出码与输出文件检查、成功原子替换目标、失败/超时/取消清理且保留原目标，超时 120 秒；配置键 `export_command`/`export_command_confirmed`；Export 对话框新增 `External command` 按钮与全文件输出选择器，Preferences Export 页模板输入（裁剪、拒绝换行、变更重置确认）；首次运行弹出 `Run External Command` 完整命令行确认并持久化、后续免确认，后台任务复用进度/取消/`Exported <file>`，新增 `yamd_app_set_external_runner` 测试接缝与 `yamd_external_tool` 替身；TC-IO-012 194 断言，全量 320 例 / 25911 断言，mutate108 62/62）；第一百三十一轮补齐剩余五种内置导入（reStructuredText/Org/MediaWiki/DokuWiki/Textile）：共享 `service/import_common`（实体解码、Markdown 转义、行内代码围栏、安全 URL 链接/图片、块与代码围栏辅助），五转换器覆盖标题/强调/链接图片/脚注/嵌套列表/表格/代码与公式引用/分隔线；扩展名/名称/标签与 Open 过滤器；TC-IO-029 66、TC-IO-034 92、TC-IO-035 22、TC-IO-036 18、TC-IO-037 19、TC-IO-038 16、TC-IO-039 14，全量 325 例 / 26040 断言，mutate109 169/169）；第一百三十二轮落地 M9 导出性能门禁与图片选区导出：新增 `tools/bench/export` 导出基准（默认选项、原子写盘、8 格式、D-M/D-L 与范围参数）；PDF 优化（字形登记 O(1)、每导出 1024 项字形缓存、热路径定点格式化、页查找二分与跨页填充/线段只遍历相关页，D-L PDF 中位约 12.0 s→5.7 s 达 ≤10 s）；图片导出 `range_start/range_end` 行扩张切片与服务校验，Export 命令在图片格式且存在选区时捕获选区；TC-IO-014（22/计时 38 断言）、TC-IO-040（40 断言），全量 327 例 / 26102 断言，mutate110 21/21）；第一百三十三轮解决两项已知限制：抽出共享 `core/zlib`（stored/fixed-Huffman+LZ77），PDF 大页内容流以 FlateDecode 压缩（D-L PDF 约 99 MB→25.7 MB，测试 PDF 助手透明解压），新增 `yamd_export_image_pages`/`max_height` 像素行分片与 `yamd_image_page_path`，应用长图导出按片写 `<stem>-1/-2…` 并在消息报 `(+N more)`（单片输出逐字节不变）；TC-IO-041（14）/TC-IO-042（80），全量 329 例 / 26196 断言，mutate111 39/39）；第一百三十四轮解决可见范围导出与选区像素级裁剪：新增 `File > Export visible range...`（`export-visible`）命令与 `yamd_doc_view_visible_range` 严格视口可见块源范围，快照仅含可见块；图片导出 `crop_selection` 按布局字形包围盒 + 4 px 内边距裁剪选区并应用自动启用；TC-IO-043（40）/TC-IO-044（78），TC-IO-040 更新（44），全量 331 例 / 26358 断言，mutate112 39/39）；第八十九轮落地 M6 图片工作流（图片规则/文件夹/相对路径与 ./ 前缀配置、剪贴板图片接缝与拖放/文件选择器插入、单击选中与拖角缩放改写 `<img>` 宽高、重命名图片更新 Markdown 与 `<img>` 引用并保持路径风格、首次命令行确认的图片上传与输出地址替换、损坏图片路径占位框，TC-IMG-101 至 105 通过）；第九十轮补齐图片操作面板（Insert local image / 保存规则下拉 / root path / Upload all / 全部图片目录输入与 Browse / Copy all / Move all，只读禁用修改按钮）、全部图片移动复制（去重、重名避让、缺失与远端跳过、根路径相对目标、单步撤销）、`typora-root-url` 图片根路径（Front Matter 解析/设置/清除、渲染与编辑重解析、插入与改写相对根路径）与上传后台化（去重任务队列、状态栏进度与 Cancel 项、取消丢弃结果、上传规则先本地后替换），TC-IMG-106 至 109 通过；第九十一轮补齐上传工具预设与“测试上传”（Image Operations 面板新增 Upload settings... 对话框，PicGo-Core/PicGo/uPic 默认命令预设与自定义命令、Save 写配置、内置 1×1 测试 PNG 经首次命令行确认后后台上传并显示结果地址、改命令重新确认与失败/取消清理，TC-IMG-110 通过）；第九十二轮解决上传命令已知限制（`%s` 占位与追加路径共用预览/执行格式化、日志前缀中提取 URL、独立 Test Upload Result 对话框、Save 关闭设置框、默认上传执行器可取消并终止外部命令（Windows 取消用 Job Object + Toolhelp32 进程树快照兜底，Job 失败或 BREAKAWAY 后代也终止；POSIX 超时/进程组终止），TC-IMG-111 通过）；第九十三轮补齐 iPic 内置 URL-scheme 桥（`iPic:///upload` + localhost 回调地址解码、iPic 预设与配置、命令框禁用与首轮预览、默认 runner 端到端上传，TC-IMG-112 通过）；第九十六轮补齐取消时父 PID 伪造与权限拒绝兜底（根进程唯一 `YAMD_UPLOAD_TAG` 环境标签随创建者环境继承，取消/超时/结束时扫描同用户进程环境精确匹配并终止，覆盖 `PROC_THREAD_ATTRIBUTE_PARENT_PROCESS` 伪造父 PID 并脱离 Job 的后代；`OpenProcess` 拒绝时启用 `SeDebugPrivilege` 后重试，TC-IMG-111 扩至 83 断言）；第九十七轮落地代码块语言输入框与复制按钮（悬停/激活控件、改写围栏信息串、移出收起为标签、复制代码、只读禁用，TC-CODE-009 通过）；第九十八轮落地行/列头悬浮增删按钮与超过 6 列 10 行改输入数量（行/列头 `+`/`-` 按钮、悬停保持与工具栏不重叠布局、核心多行/多列插入与形状查询、10 行/6 列后弹数量输入框（默认 1/输入/取消/Esc/单步撤销），TC-TBL-009/010 通过；第九十九轮行头竖排按钮按悬停行高自适应（CUI 按钮新增可选固定高度），短行不再纵向溢出到相邻行；第一百轮行/列头按钮改用加号、减号图标（CUI 新增显式 id 的纯图标按钮接口，tooltip 保留）；第一百零一轮新增高 DPI 按钮点击区域验证（1.0/1.25/1.5/2.0 缩放下逻辑尺寸不变、边缘点击命中与间隙不触发，TC-TBL-011）；第一百零二轮“全部移动/复制图片”接入网络图片下载（`remote_images` 开启时唯一远程 URL 只抓取一次、按响应字节嗅探扩展名、URL 末段生成文件名与重名 `-N` 后缀、失败/非图片跳过并计数、关闭开关保持远程引用不变、与本地文件同一撤销事务改写 Markdown/`<img>`，TC-IMG-113）；第一百零三轮图片置入废纸篓及撤销时同步改写所有打开文档的图片引用（保留相对/`./` 风格与 `<img src>`，单步撤销，TC-IMG-114）；第一百零四轮新增 Preferences 偏好设置对话框的图片页（File > Preferences... / Ctrl+,，预填远程图片开关、插入规则、图片目录、相对路径/`./` 前缀、上传工具预设与命令，Close/Esc 丢弃，Save 校验并写 config.jsonc、应用远程开关与命令变更重置上传确认，只读可用，TC-IMG-115）；第一百零五轮支持文档级图片设置覆盖（Front Matter `yamd-image-rule`/`typora-copy-images-to`/`yamd-image-relative-path`/`yamd-image-dot-prefix` 优先于全局，Preferences Image 页新增 Global defaults / This document 范围切换、分范围工作副本、单事务写入/清除并保留其他键，插入按文档有效设置执行，TC-IMG-116）；第一百零六轮补齐 Preferences 其余七个分区（General 恢复上次会话、Appearance 深色模式/正文字号 10–32/状态栏显隐、Editor 新文档默认换行、Markdown 代码高亮/严格模式、Files 自动保存间隔，Save 校验写 config.jsonc 并实时生效，Export 与 Spelling 页先说明未实现，TC-PREF-001 至 003）；第一百零七轮补齐代码块行号/自动换行偏好、默认语言与上次语言、Ctrl+Shift+K 插入命令与语言补全下拉（TC-CODE-010 至 012）；第一百三十五轮落地 FR-IO-010 自定义导出菜单：菜单栏新增“导出”菜单与 `export-last`（按上次设置导出）及 9 个 `export-<格式>` 命令，格式项支持重命名/排序/移除，`config.jsonc` 的 `export_menu_order` 与 `export_menu_label_<格式>`、Preferences“导出”页编辑保存、Shortcuts 页/keybindings.jsonc 快捷键，隐藏项拒绝并提示，导出对话框格式列表同步顺序/标签/显隐；AC-M9-3 抽检包 `tools/verify/export_samples` + `ac_m9_3.py`（十种格式独立结构校验，33 项自动检查 0 失败，CTest `yamd_ac_m9_3`）；第一百三十六轮修复高 DPI 文本发虚与 README 等大文档字形缓存扩容后闪退：文档纹理按设备像素对齐 1:1 贴图（TC-VIEW-005），`cache_rehash` 递增 generation 失效指向旧槽表的 memo（TC-VIEW-006），ASan 复现并验证 `yamd_open_bench README.md` 通过；第一百三十七轮重做表格悬停控件：行/列头改为带边框阴影的浮动小卡片内两枚 20pt 方形幽灵按钮（删除只把减号图标染红，不再出现实心红胶囊），工具栏改为 640pt 居中卡片内的幽灵文字按钮与分组竖线（删除行/列/表格为红字），卡片外接框包住全部按钮；悬停保持改为“表格+控件”包围盒且单元格优先命中，指针逐点滑过间隙不消失、离开即隐藏、跨单元格仍实时更新目标（TC-TBL-012）；第一百三十八轮修复偏好设置对话框溢出与内容截断：对话框加宽到 720pt 容纳九个标签页，页面主体改为按可用高度限高且可滚动（`preferences-body` 常显滚动条、短页按内容收紧、切页回顶、底部留出滚动条槽），Image/Export 长页底部字段与九个导出菜单行可经滚轮到达，页脚 Close/Save 始终留在面板内（CUI 新增 `cui_scroll_opts.always_bar` 本地扩展，TC-PREF-004）；第一百三十九轮修复三项：① 中文路径文件存在却报“文件不存在”：新增 `support/path` 以 UTF-16 宽 API 封装全部文件/目录/原子替换/扫描操作，Windows 命令行参数经 `CommandLineToArgvW` 转 UTF-8（TC-FILE-031）；② 视图模式文字发虚：窗口适配器改从 CUI 上下文读取 DPI 缩放而非固定 1.0、行内 run 记录字号而非按 ascent+descent 回退、内建 TTC 字体集合提取首面使视图与源码共用 Microsoft YaHei、字形合成采用 0.82 gamma 与 16 级采样（TC-VIEW-007 / TC-LAY-016 / TC-REN-006）；③ 光标改为 0.53 秒亮灭闪烁，活动重置并以 CUI wakeup 调度，渲染/源码视图同步（TC-WYS-037）；第一百四十轮修复表格悬停控件随文档滚动滞留旧屏位：悬停框记录命中的视口（滚动/画布/文档），桥接前按当前视图重读表块矩形并校验块起始与 TABLE 角色，删表或被段落替换即隐藏，编辑后惰性索引重建的一帧沿用旧卡片几何保持悬停稳定（TC-TBL-013）；第一百四十一轮修复中文标点邻接强调不生效（如 `**产品结论：**后续`）：按 CJK-friendly 修订 CommonMark 分隔符邻接规则，区分 CJK 与非 CJK 标点并放宽 CJK 字符/标点邻接的开合判定，ASCII/拉丁文本保持原规则，新增 CJK 字符区间表与中文标点强调/视图排版用例（TC-MD-006 / TC-LAY-017）），偏好设置剩余主题选择/语言等 M10 内容尚未做，自定义键位已由第一百一十轮补齐）；M7 公式/图表排版内核已实现，公式与图表已在阅读视图、图片导出、PDF 导出与 HTML 导出（内联 SVG）中渲染，编辑交互未做 |
| 交付 | M9 导入导出 · M10 主题/键位/偏好 · M11 加固与发布 | M10 进行中（自定义键位与偏好 Shortcuts 页已落地，TC-CMD-003/004/005；界面语言已落地：内置简体中文/英文、`<配置目录>/lang/<id>.json` 语言包、偏好 General 页选择与保存即时切换、`config.jsonc` 的 `ui_language` 持久化与启动恢复、未保存或未知语言按系统语言（Windows 界面语言 / POSIX locale，可由 `YAMD_LANG` 覆盖）自动选择与回退（无匹配回退英文），TC-I18N-001 / TC-PREF-005）；M9 自动化验收完成（九种格式导出全部可用：HTML/PDF/图片 PNG·JPEG/DOCX/ODT/RTF/ePub/LaTeX/MediaWiki，安全转义、原子写文件、File > Export 菜单命令、多格式导出对话框、后台导出与取消、默认导出目录、Front Matter 导出设置、PDF 公式/图表切片分页与 Symbol 回退、HTML 公式/图表内联 SVG；内置导入十种格式（HTML/LaTeX/OPML/DOCX/ePub/reStructuredText/Org/MediaWiki/DokuWiki/Textile）与 ZIP/DEFLATE 读取；外部命令导出（模板 `{input}`/`{output}`/`{dir}`、首次确认与持久化、超时/取消、原子采用输出）已落地，TC-IO-001..014/015..044；PDF 大页内容流 FlateDecode 压缩（D-L PDF 约 99 MB→25.7 MB），图片导出 `max_height` 像素行分片与应用 `<stem>-N` 多文件写出；选区导出 `crop_selection` 按字形包围盒 + 内边距像素级裁剪，新增 `Export visible range...` 命令与严格视口可见块切片；导出性能门禁 NFR-PERF-037..041 已测量达标（D-M/D-L 各格式，图片按选区范围），全量 345 例 / 28165 断言，mutate112 39/39、mutate113 57/57、mutate114 9/9、mutate115 20/20、mutate116 12/12、mutate117 24/24、mutate118 9/9、mutate119 9/9、mutate120 17/17、mutate121 13/13；FR-IO-010 自定义导出菜单（“导出”菜单/export-last/顺序/标签/显隐/快捷键/偏好导出页）已完成，AC-M9-3 参考抽检包（独立结构校验 33 项通过、Edge 渲染 HTML 通过；本机未装 Word/LibreOffice/Calibre/TeX/MediaWiki，参考软件人工目视清单见 docs/verification/ac-m9-3.md 仍待有软件环境签字），高 DPI 文本对齐与字形缓存扩容 UAF 修复）；M11 未开始 |

M0 的 5 项验收全部通过，三个平台的 CI 已跑通。M1 的文本内核功能、基准、1000 万次模糊测试与覆盖率已完成，待里程碑最终验收。当前工作区中，M2 已完成 CommonMark 0.31.2 的 652 个示例，以及 GFM 的表格、任务列表、删除线、裸链接与 tagfilter；Typora 的 Front Matter、提示块、下标/上标/高亮、Emoji、脚注、目录、公式与图表解析、严格模式及 300 例扩展测试集已完成（Front Matter 只在确实闭合时成立，未闭合的首行 `---` 退回分隔线——这条缺陷由模糊测试发现，已修，远处造出闭合行的编辑同时补了整体重解析的守卫）；增量解析核心已实现（局部段落更新中位 0.42 ms；D-L 1000 次随机编辑全字段一致；随机编辑不再回退全量，增量均值 43.5 ms）；1 亿次随机输入模糊测试已通过；D-P 超限样本通过复杂度上限安全截断。目录交互仍在进行。M7 的公式与图表排版内核（`display`/`math`/`diag`，设备无关盒子）已实现并接入测试：公式的解析/分式/根式/大型运算符/可伸长括号/矩阵与流程图的解析/时序图布局共 12 个用例、10 万次模糊测试烟测；公式编号（FR-MATH-004）按文档顺序在渲染层发放，支持只编号带 `\label` 的公式或全部编号，`\ref` 在公式与正文里都解析（渲染开销约为不编号时的 0.7 倍，1000 个公式的文档上不到 1 ms）。编辑交互与渲染集成仍属 M4/M7 后半，300 例对照公式集与性能门禁尚未做。M4 的 20 个循环已全部落地（三平台真实输入法候选窗仍属人工验收；24 小时 ASan 浸泡 AC-M4-5 已于 2026-12-16 以 8 分片通过：累计 86,503.7 秒 / 1.63 亿次操作，无失败、无消毒器报告），单文档的只读渲染、图片显示、所见即所得编辑、命令、输入法与编辑模糊测试已经可用；M5 已落地全部 17 个功能循环、AC-M5-2 五场景故障矩阵、AC-M5-3 性能测量与 AC-M5-4 无损往返证据（原子保存、编码/换行、故障注入、外部修改检测/冲突处理、恢复快照与定时自动保存、多标签页、关闭询问、标签拖动排序、会话保存与恢复及延迟后台写盘、窗口几何与侧边栏状态持久化、侧边栏控件与面板导航、四个侧边栏面板内容、快速打开、命令行启动、只读模式、打开/另存为文件选择器、重新打开已关闭标签、新建窗口、文件树操作、新建标签页），M6 的表格创建、单元格导航、单元格内编辑、行列增删、列边界拖动、行移动、悬停工具栏、行列拖动排序、行/列头悬浮增删按钮与超过 6 列 10 行改输入数量已落地（TC-TBL-001 至 010），代码语法高亮、语言清单、自定义语法、增量与分片取消后台高亮、嵌套代码块缓存与按可见范围淘汰已落地（TC-CODE-001 至 008），图片插入/缩放/引用更新/上传/损坏占位已落地（TC-IMG-101 至 105，AC-M6-1 的表格、代码与图片部分），上传预设/可取消命令/iPic 桥/代码块语言输入与复制/行头图标按钮/高 DPI 按钮命中/全部移动复制下载网络图片、置入废纸篓引用更新、偏好设置图片页与文档级图片覆盖、偏好设置八个分区页面、代码块行号/自动换行/默认语言/语言补全/Ctrl+Shift+K、更深词法（嵌套注释/模板插值/HTML 内嵌 JS 与 CSS）与主题文件自定义代码配色已落地（TC-IMG-106 至 116、TC-PREF-001 至 003、TC-CODE-009 至 015、TC-TBL-009 至 011，主题名选择与热重载），M10 的自定义键位（`keybindings.jsonc`、Preferences Shortcuts 页录制/清除/冲突标注、启动加载与保存即时生效）已落地（TC-CMD-003/004/005），M8 自动配对（括号/引号与 Markdown 符号开关、闭合符跳过、选区包裹、Editor 页开关与持久化）已落地（TC-FIND-011），智能标点（输入时弯引号/破折号/省略号转换、选区包裹、转义、代码/公式/HTML 区忽略、Editor 页开关与持久化）已落地（TC-WYS-036），M9 的 HTML 导出（安全转义、大纲、主题 CSS、图片内嵌与原子写文件）、File > Export 菜单命令（HTML 保存选择器、覆盖确认、只读导出与未命名默认名）、多格式导出对话框（格式列表、HTML 选项、上次设置记忆与按上次设置导出、当前主题 CSS 级联）、后台导出进度/取消、默认导出目录、多行附加片段、按格式主题与 Front Matter 导出设置、PDF 导出（纸张/页边距/分页/页眉页脚/元数据/书签/嵌入字体与可提取文本/本地图片/链接/PDF 对话框选项与 PDF 选择器）已落地（TC-IO-001/002/003/004/005/006/013/015/016/017/018/019），其余 M5–M11 主体（完整图表编辑、其余编辑效率/导入导出、主题选择/语言等其余偏好与发布）以及性能/稳定性验收尚未完成。全部 12 个里程碑估计 52–70 人周。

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

- `yamd_tests`（Windows 本地）：266 个用例，19041 个断言（`YAMD_TEST_TIMING=0` 口径；测量时共享机同时运行 ASan 24 小时浸泡，未在安静机器上重测含时钟判定的完整计数）；功能与结构断言全部通过，性能判定随负载浮动，`yamd_bench_gate` 同；跨应用剪贴板 TC-SHELL-025 需要本机系统剪贴板可用
- CommonMark 0.31.2：652/652
- 文本模糊测试：10,000,000 次随机编辑，消毒器运行无报告
- 编辑模型模糊测试：1,000,000 次随机按键与命令（seed 20261216，CTest `yamd_wys_fuzz`），每步检查 I1/I3/I5/I8；`yamd_tests` 内另跑 2 万次烟测（`TC-WYS-019-SMOKE`）。24 小时浸泡可一次 `--seconds 86400 --iterations 50000`，也可分批（适合中途关机）：每次运行 `--seconds 10800 --iterations 50000 --state build/soak_wys_state.txt --target 86400`（消毒器下跑 `build-asan` 可执行文件），状态文件累计已完成块种子链/耗时/操作数，关机后重跑同一命令继续，累计满 86400 秒即完成。也可用 `--shard I/N` 把同一累计浸泡拆到 N 个并行进程（N 个核）：分片 I 用状态文件 `<FILE>.shard<I>` 跑全局种子链的第 I、I+N、I+2N… 块，各自目标为 `target/N`，每批结束读取全部兄弟状态并打印合并耗时/操作数，全部满目标后把合并摘要写入 `<FILE>`（标记 `combined 1`）；例如 8 批并行 3 小时（每片 `--seconds 10800 --state build/soak_wys_state.txt --shard I/8 --target 86400`）即累计 24 小时；该浸泡已于 2026-12-16 完成：8/8 片满目标，合并累计 86,503.7 秒、3263 块、163,150,000 次操作，无失败断言、无 ASan 报告（日志 `build/soak_wys_asan_24h_shard0..7.log`，状态 `build/soak_wys_state.txt` 标记 `combined 1`）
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
