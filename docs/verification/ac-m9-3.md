# AC-M9-3 参考软件抽检记录

## 最新一轮（2026-12-24 第 180 轮）：LibreOffice / MiKTeX 就位与图片内嵌后的十格式复核

AC-M9-3（`docs/06-tdd-plan.md`）要求：**每种导出格式在对应的参考软件中打开，内容与排版经人工确认**。本节为第 180 轮最新结果，覆盖下方第 179 轮记录中 ODT/LaTeX 未闭合、ePub 图片 `[image]`、DOCX 外部域图片的对应结论。

**证据性质说明**：所有参考软件与引擎的打开、转换、编译和目视核对由 **AI 实机执行并查看产物渲染图**完成，**不等于人类用户本人签字**；AC-M9-3 最终关闭仍需人类逐项复核本节证据图与产物后签字。

### 第 180 轮结论总览

- **10 个格式已全部完成真实参考软件或权威引擎的打开/编译核对**（第 179 轮 8 个 + 第 180 轮新增闭合 **ODT** 与 **LaTeX**），且原 2 个图片显示缺口（EPUB 图片不显示、DOCX 外部域图片离线占位）已通过**图片内嵌**解决并经实机复核显示图像。当前状态：**AI 实机核对 10/10 覆盖通过，待人类本人最终签核**。

| 格式 | 第 180 轮最新状态 | 参考软件/引擎与新增证据（均在 `docs/verification/ac-m9-3/`） |
|---|---|---|
| HTML | 通过（第 179 轮结果有效） | Edge（`edge-html.png`）；本轮 `ac_m9_3.py` 中 Edge 外部转换亦 PASS（81,335 B PDF） |
| PDF（直接导出） | 通过（第 179 轮结果有效） | WinRT 渲染（`winrt-pdf-p1.png`/`p2.png`）+ SumatraPDF 加载；本轮 poppler `pdftotext` 抽取 PASS（31,073 字符） |
| PNG / JPEG | 通过（第 179 轮结果有效） | 直接图像查看（`export-jpeg.jpg` 等） |
| DOCX | **内嵌图片后新增 LibreOffice 交叉复核通过**（原 WPS 实机结论保留） | 正式安装 LibreOffice 25.8.7.3 打开转 PDF PASS（117,581 B，1 页）：标题、粗/斜/删/高亮/上下标/链接/脚注、多级列表、引用、表格、代码及**彩色条纹 PNG 内嵌图片清晰显示**（`lo-docx-r180.png`）；包内 `word/media/image1.png` 字节与源图一致。注：公式仍为 TeX 文本 `E = mc^2`（既有契约非 OMML），流程图为代码块 |
| RTF | **新增 LibreOffice 交叉复核打开转 PDF 通过**（原 WPS 结论保留） | LibreOffice 转 PDF PASS（77,173 B）：文本、列表、代码、图片、脚注均渲染（`lo-rtf-r180.png`）。观察差异：图片内联排在“Sample image”题注右侧、表格边框在 LO 下较淡（既有 RTF 导出样式在 LO 的呈现差异） |
| ODT | **已闭合至参考软件实测通过（AI 目视，待人类签字）** | 正式安装 LibreOffice 25.8.7.3 打开并转 PDF PASS（66,841 B，2 页）：字体样式、高亮、列表、代码块、**图片与分割线**均正常渲染（`lo-odt-p1-r180.png`、`lo-odt-p2-r180.png`）。原 WPS 因缺 ODF 过滤器打不开的情况由 LibreOffice 补位解决 |
| ePub | **图片已内嵌：包内结构、WebView 章节渲染与 SumatraPDF 打开均通过** | ① 解压 `sample.epub` 后 `OEBPS/chapter1.xhtml` 经 Edge WebView 渲染：CSS 字体/代码底纹/引用左边条/表格边框/脚注齐全，**图片 `images/image1.png` 完整显示**（`epub-chapter-edge-r180.png`）；② SumatraPDF 3.6.1 打开 2 页、书签树完整（`sumatra-epub-embed-r180.jpg`，书签栏占宽导致横向视口偏窄如实保留）。块公式与流程图仍为源码文本（`export_epub.c` 既有契约） |
| LaTeX | **已用真实 TeX 引擎 `pdflatex` 编译通过（AI 目视，待人类签字）** | MiKTeX 26.5 便携版 `pdflatex` 编译 `sample.tex` **exit 0**，产出 **85,396 B 两页 PDF**：公式 `E = mc²` 真数学排版、删除线/高亮/上下标、彩色超链接、多级列表、带横线表格、verbatim 代码块、页底脚注与第 2 页整行宽插图均正常（`pdflatex-p1-r180.png`、`pdflatex-p2-r180.png`） |
| MediaWiki | 通过（第 179 轮 Wikipedia 官方解析器结果有效） | `mediawiki-preview.png`；`report.md` 结构检查 PASS |

### 第 180 轮自动脚本运行结果（含如实并列的失败项）

- 复跑 `python tools/verify/ac_m9_3.py --samples build-release/bin/yamd_export_samples.exe --out out/ac-m9-3`（PATH 加入 MiKTeX `bin`）：
  - 独立结构检查（HTML/DOCX/ODT/EPUB/PDF/RTF/MediaWiki）**全部 PASS**；其中 `check_docx` 报 `media: 1`、脚注 1、`includes_local_media: True`，`check_odt` 6 个包项含 `Pictures/fig.png`，`check_epub` manifest 5 项含内嵌图片，全部断言 `True`。
  - 外部工具检查：LibreOffice 转换 **DOCX PASS / ODT PASS / RTF PASS**（三者 PDF 均实际生成）；Edge HTML PASS；poppler `pdftotext` 抽取 PASS；pandoc、Calibre（ebook-convert 与 epub 工具）未安装仍 **SKIP**（共 7 项 SKIP）。
  - **1 项 FAIL 如实披露**：自动 LaTeX 行显示 `FAIL XeLaTeX compiles to PDF (LaTeX xelatex` —— 因为脚本 `find_tool("xelatex") or find_tool("pdflatex")` 优先选到了 `xelatex`，MiKTeX 基础包集首次跑 `xelatex` 需内嵌下载大量 xetex 依赖，`sample.log` 0 字节卡在 120s 超时。脚本固定超时未改，原始 `out/ac-m9-3/report.md`/`report.json` 保留该 FAIL 记录；随后用同一脚本生成的 `sample.tex` 由 **`pdflatex` 独立实编 exit 0 产出 PDF** 并经渲染目视核对通过（见上表）。
  - `pdflatex` 普通模式（不带 `--disable-installer`）复跑亦 exit 0（无弹窗，`out/r180/latex-pdftex/sample.pdf`）。

### 第 180 轮产品缺陷修复（TDD）与抽检工具改动

1. **根因排查：ODT 为何被正式 LibreOffice 拒载**（`Error: source file could not be loaded`）：
   - 原怀疑 zip 或 `manifest.xml` 违规；但 `sample.odt` 全部 XML 良构，`mimetype` 首条 stored 且本地头字节与 LibreOffice 自产 ODT 一致；用 LibreOffice 自产 ODT 替换 `manifest.xml`/`content.xml` 做交叉实验后确认 **`manifest.xml` 本身合规**。
   - 单变量变体实验证明：唯一原因是 `content.xml` 中的 `<draw:image xlink:href="fig.png" xlink:actuate="onLoad"/>` 指向**既未打进 zip 也未写入 `META-INF/manifest.xml` 的外部相对图片**。把 `fig.png` 打包进包内并写入 manifest 后，其余内容原样不变即可被 LibreOffice 正常打开转 PDF。此前 WPS 无 ODF 过滤器、文本解析只查 XML 良构，导致该缺陷从未被真机暴露。
   - 同类问题：EPUB 原仅写 `<img src="fig.png">` 不打包媒体（阅读器容器内相对路径不可见，显示 `[image]`/缺图）；DOCX 原仅写 `INCLUDEPICTURE \d` 外部域（离线查看器不取外部像素）。
2. **TDD 红绿过程与实现范围**：
   - 红灯：先在 `tests/suite_io.c` 新增 `TC-IO-026-IMG`（DOCX 内嵌）、`TC-IO-027-IMG`（ODT 打包）、`TC-IO-028-IMG`（EPUB 内嵌）三例并加返回 0 的接口桩，构建后跑出 **3 例失败（`out/r180/img-tdd-red.log`）**。
   - 转绿：实现共享本地图片加载器 `yamd_export_load_local_image`（`export_util.c/.h`：走 `yamd_fs` 抽象、百分号解码、剥离 query/fragment、以 `base_dir` 解析相对路径、魔数识别 PNG/JPEG/GIF/WebP/BMP 与尺寸；`http(s):`/`data:`、远端、缺失或未知格式返回 0 回退旧行为）。EPUB/DOCX/ODT 各新增 `yamd_export_*_in_dir` 与 `_in_dir_file`（`base_dir == NULL` 时与旧函数逐字节一致，旧 `yamd_export_*`/`_file` 签名全部保留转发）。内嵌均按 URL 字符串去重：
     - DOCX：写 `word/media/imageK.<ext>` 原始字节、内部 `<Relationship Id="rIdImgK" ... Target="media/imageK.<ext>"/>`（无 `TargetMode="External"`）、`<Default Extension>` 插在 `<Override>` 之前，正文用 DrawingML `<w:drawing><wp:inline>` 引用（96dpi EMU 尺寸，上限宽 5486400/高 7315200 EMU 等比缩放），远端/缺失图保留 `INCLUDEPICTURE`。
     - EPUB：写 `OEBPS/images/imageK.<ext>`，OPF `<manifest>` 加 `<item id="imgK" href="images/imageK.<ext>" media-type="..."/>`，正文 `<img src="images/imageK.<ext>">`（相对 XHTML 路径正确解析）。
     - ODT：写 `Pictures/imageK.<ext>` 并加 `<manifest:file-entry manifest:full-path="Pictures/imageK.<ext>" manifest:media-type="..."/>`，`content.xml` 引用包内路径；内嵌图按 96dpi 原宽高比计算 `svg:width`/`svg:height`（上限 4in）替代旧固定 `4in×3in` 拉伸。
     - 接入方：GUI 导出 `src/shell/app.c`（`YAMD_EXPORT_DOCX/ODT/EPUB` 分支传 `job->base_dir`）和 `tools/verify/export_samples.c` 均切到 `_in_dir` 接口。
   - 转绿：IO 定向 **45 例 / 3,749 检查 / 0 失败**（含旧 `TC-IO-026/027/028` 原契约用例全部原样通过）。之后全量功能与计时回归见 `docs/verification/m11-progress.md`（**403 例 0 失败**）。

### 第 180 轮环境准备说明（用户明确授权项）

- **LibreOffice 25.8.7.3 正式安装**：官方下载站在本机返回 403，改从荷兰官方镜像 `ftp.nluug.nl` 下载 MSI（366,170,112 B）到 `out/installers/`。仅解压（`msiexec /a`）版缺自定义动作配置不可用、非管理员 `msiexec /i ALLUSERS=2 MSIINSTALLPERUSER=1` 报 1603；经用户授权安装并由用户放行 UAC 后正式安装到 `C:\Program Files\LibreOffice`（`ELEVATED_INSTALL_EXIT=0`）。临时测试转换统一用独立 `-env:UserInstallation` 目录（跑后已清理），早前试建的坏解压目录 `%LOCALAPPDATA%\Programs\LibreOffice-Extracted` 已删除；正式 LibreOffice 保留供后续使用。
- **MiKTeX 26.5 便携版与依赖宏包**：便携安装于 `out/miktex-portable`（用户授权）。因内嵌自动安装弹“宏包安装”窗口卡死，经用户明确授权后从 `https://mirrors.ustc.edu.cn/CTAN/systems/win32/miktex/tm/packages/` 用官方 `miktex packages require` 预装 `soul`/`ulem`/`pdfescape`/`hycolor`/`nameref`/`stringenc`/`ltxcmds` 及其余迭代解析出的依赖子包（如 `infwarerr` 等，单次 USTC 偶发 `SSL connect error` 经重试通过）。编译测试加 `--disable-installer` 保证缺文件立即报错不弹窗，全部包只写入 `out/miktex-portable`。

### 第 180 轮环境副作用披露

- **SumatraPDF 用户窗口误关与恢复**：SumatraPDF 原本已由用户开启（含 `Home`、`FDE-Handbook.pdf`、`SO101757...` 等标签）。我们的 `sample.epub` 被单实例并入其标签；早期一次屏幕截图误抓前景的用户 YaMD 窗口且 `PageDown` 落在用户窗口上（仅滚动视图约一页，未修改文档文本），随后一次 `CloseMainWindow()` 误把整个 SumatraPDF 窗口连同用户标签一起关闭。发现后立即重新启动 SumatraPDF 触发其会话恢复，**用户原有标签已确认恢复**（截图核对 `Home`、`FDE-Handbook.pdf`、`SO101757...` 均在标签栏，SumatraPDF 保持运行不再触碰）。差异残留：窗口位置/尺寸约变为 `(50,50)` 1200×950、书签面板展开，且多出一个 `sample.epub` 标签页（用户可直接关掉该标签）；YaMD 前景文档若需回到原阅读位置可向上翻一页。在此向用户如实致歉。
- 收尾核验：无残留 `yamd_tests`/`soffice`/`pdflatex`/`kpsewhich` 进程；`%APPDATA%\YaMD` 用户原有项未增改、`recovery` 为空；HKCU `Uninstall\YaMD` `DisplayVersion=0.3.6` 完整；电源方案已恢复“平衡”。

---

## 第 179 轮原始记录（2026-12-24，部分状态已被上方第 180 轮覆盖）

AC-M9-3（`docs/06-tdd-plan.md`）要求：**每种导出格式在对应的参考软件中打开，内容与排版经人工确认**。

本轮在 Release 优化版下重新生成 10 个导出产物并逐格式独立校验，再用本机真实安装的参考软件（以及 OS 原生 PDF 渲染引擎、Wikipedia 官方 MediaWiki 解析器）打开核对，并保留截图证据。

**证据性质说明**：本轮参考软件的打开、翻页与目视核对由 **AI 实机执行并查看窗口截图**完成，证据图归档在 `docs/verification/ac-m9-3/`。这属于真实参考软件上的实测目视检查，**不等于人类用户本人签字**；AC-M9-3 最终关闭仍需人类逐项复核下表截图与产物后确认。

### 复现命令

```text
cmake --build build-release --target yamd_export_samples
python tools/verify/ac_m9_3.py --samples build-release/bin/yamd_export_samples.exe --out out/ac-m9-3
```

自动校验结果：**33 项独立结构校验，0 失败，12 项参考工具 SKIP**。注意 `ac_m9_3.py` 内置的外部 CLI 检测只查 `soffice`/`pandoc`/`xelatex`/`ebook-convert`/`pdftotext` 及 Edge（均查 PATH/固定路径），因此它的 12 项 SKIP 反映的是**该脚本未覆盖本机已装 GUI 软件的调用方式**，不等于本机没有参考软件。本机实际安装并用于抽检的工具如下：

| 工具 | 版本 / 位置 | 用于 |
|---|---|---|
| WPS Writer | WPS Office 12.1.0.29690（`%LOCALAPPDATA%\Kingsoft\WPS Office\12.1.0.29690\office6\wps.exe`） | DOCX、RTF 打开；ODT 尝试打开 |
| SumatraPDF | 3.6.1（`%LOCALAPPDATA%\SumatraPDF\SumatraPDF.exe`） | PDF 页数/书签加载核对；ePub 阅读器打开与逐页截图 |
| Microsoft Edge | `C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe` | HTML 与 Wikipedia 渲染 HTML 整页截图及 DOM 核对 |
| Windows 系统 PDF 渲染引擎 | WinRT `Windows.Data.Pdf.PdfDocument`（非 YaMD 自身渲染器） | PDF 两页高清位图渲染核对（本轮会话 SumatraPDF 画布在脚本改尺寸后不重绘，改用系统原生引擎核对页面像素） |
| Wikipedia 在线 MediaWiki 解析器 | `en.wikipedia.org/w/api.php?action=parse`（Parser + Math + Cite 扩展） | `.mediawiki` 真实 wikitext 解析，再用 Edge 渲染核对 |

本机确认**未安装**：Microsoft Word、LibreOffice、Calibre、Adobe Reader、TeX 发行版（MiKTeX/TeX Live，`pdflatex`/`xelatex` 均无）。尝试下载 TinyTeX 到临时目录以补 LaTeX 参考编译时，被工具安全审核以“未经用户批准安装外部软件”为由拦截，故未安装、未编译任何外部 TeX 软件。

### 逐格式实机抽检结果

| 格式 | 参考软件 / 引擎实机结果 | 目视核对到的内容与排版 | 状态 |
|---|---|---|---|
| HTML (`sample.html`) | **Edge** headless 渲染（整页截图 `ac-m9-3/edge-html.png`）+ DOM 文本核对 | H1/H2 层级，粗/斜/删/行内代码/黄色高亮/上下标，链接，脚注上标与文末参考列表，两级圆点与有序列表，引用块与带左边框浅底色的 Note 提示卡，左/中/右对齐表格，带行号和语法色的代码块，SVG 公式 `E=mc²`，SVG 流程图（方框、菱形判断、箭头连线与 yes 标签），彩色条纹图片，分隔线，全部正常 | AI 实机目视通过，待人类签字 |
| PDF (`sample.pdf`) | **SumatraPDF** 加载确认 2 页且书签栏 7 个标题齐全；页面像素用 **Windows WinRT PDF 引擎**渲染核对（`winrt-pdf-p1.png`、`winrt-pdf-p2.png`） | 两页结构完整，粗/斜/删/行内代码/高亮/上下标，脚注上标与页底脚注正文，无序圆点（修复后正常）与有序列表，表格对齐与边框，代码行号与关键字着色，公式 `E = mc²`（上标正常），流程图与图片（第 2 页）清晰，分隔线正常 | 独立 PDF 引擎目视通过 + SumatraPDF 加载核对，待人类签字 |
| PNG / JPEG (`sample.png` / `.jpg`，900×1088) | 图像查看直接打开核对（`ac-m9-3/export-jpeg.jpg` 等） | 修复后无序圆点 `•` 正常显示；标题、行内样式、表格对齐、代码行号与着色、公式与流程图、彩色图片、底部脚注均正常。轻微外观项：代码灰框顶部留空略偏高（行框估算），不影响阅读 | AI 目视通过，待人类签字 |
| DOCX (`sample.docx`) | **WPS Writer** 实机打开（`ac-m9-3/wps-docx.jpg`） | 标题、粗/斜/删/行内代码/高亮/上下标/链接/脚注上标 `1`、圆点与有序列表、引用斜体、Note 斜体、带边框且对齐的表格、等宽代码块均正常。**已知契约限制**：块公式为 Cambria Math 字体的 TeX 源文本 `E = mc^2`（非 OMML 公式）；流程图为源码块（非图形）；图片用 `INCLUDEPICTURE "fig.png" \d` 外部域，`\d` 禁止自动更新且未嵌入缓存像素，WPS 显示域结果文字 `Sample image`（符合既有设计契约）。注：WPS 内嵌画布 UIA 一直处于“正在打开文档···”，底部脚注分隔线未滚入视图（脚注 XML 与上标已核对） | 实机打开核对通过（有契约级排版取舍待确认） |
| ODT (`sample.odt`) | **WPS Writer 无法按文档打开**：弹窗“请选择打开文件的方式…源文件格式为 Zip 归档文件 (.ZIP)” | 核实根因：本机 WPS 安装目录 `office6` 下递归搜索 `*odf*` 组件为 0（本机 WPS 未装 ODF 过滤器），与导出文件本身无关。独立 zipfile 校验：`mimetype` 为第 1 项、stored（`compress_type=0`）、内容精确为 `application/vnd.oasis.opendocument.text`（无多余字节）；全部 XML 良构；`text:note`、`draw:image`（`fig.png`）、对齐表格齐全 | **未闭合**（本机缺 ODF 参考软件；需 LibreOffice Writer / 带 ODF 插件的 Office） |
| RTF (`sample.rtf`) | **WPS Writer** 实机打开（`ac-m9-3/wps-rtf.jpg`，1/1 页） | H1/H2 字号层级与粗体、粗/斜/删/行内代码/高亮/上下标、链接、圆点列表与有序列表、对齐表格（列对齐正确，边框较淡）、等宽代码、**彩色条纹图片成功通过 INCLUDEPICTURE 显示**、底部分隔线均可见。**已知排版限制**：块引用 `A quoted paragraph.` 与 `Note:` 的 `\li` 缩进视觉上偏宽；脚注写为无 `\chftn` 的 `{\footnote ...}`（该精确格式由 TC-IO-023 断言锁定），WPS 不显示上标编号与页底脚注正文，仅作行内文本处理 | 实机打开核对（有已知排版限制，待确认是否接受） |
| ePub (`sample.epub`) | **SumatraPDF** EPUB 阅读器打开，2 页及书签树齐全（`ac-m9-3/sumatra-epub-p1.jpg`、`sumatra-epub-p2.jpg`） | 第 1 页：标题、正文粗/斜/删/行内代码、上下标、蓝色链接、脚注 `[1]`、两级圆点与有序列表、引用与 Note 左边条、带边框对齐表格正常。第 2 页：代码块、分隔线与脚注正文 `[1] Footnote text for the sample.` 正常。**发现真实排版问题**：图片位置只显示字面 `[image]` 而非图像——`export_epub.c` 输出外部相对路径 `<img src="fig.png"/>` 但未把图片打进 zip（OPF manifest 仅 4 项、无媒体文件），相对路径在 EPUB 容器内部对阅读器不可见，属必然丢失；块公式显示原始 `E = mc^2`（含 `^` 原字符），流程图为源码块（符合 `export_epub.c` 头注释的既有契约） | **部分通过**（参考软件能打开且主体排版正常，但图片不显示图像；是否支持打包内嵌图片需决策） |
| LaTeX (`sample.tex`) | **本机无 TeX 引擎可打开编译** | 独立结构校验通过：`\documentclass`、花括号与 `\begin/\end` 环境栈平衡、`tabular` 对齐、`verbatim` 代码、`\includegraphics{fig.png}`、`\footnote`、`\href`、公式 `\[ E = mc^2 \]`、mermaid `verbatim` 块 | **未闭合**（缺 XeLaTeX/TeX 参考环境；需用户批准安装 TeX 发行版或指定机器） |
| MediaWiki (`sample.mediawiki`) | **Wikipedia 官方 `action=parse` 真实解析**（HTTP 200，Parser + Math + Cite 扩展），**Edge** 渲染核对（`ac-m9-3/mediawiki-preview.png`） | 自动生成目录、H1/H2、粗/斜/删/行内代码/高亮/上下标、外部链接、`<ref>` 脚注生成 `[1]` 且 Cite 自动补参考列表（无 Cite 报错）、`<math>` 渲染为真实 MathML 公式 `E = mc²`、wikitable 边框与左/中/右对齐、代码块、修复后嵌套列表连续无断档。两点属远程维基固有语义：未上传 `fig.png` 时 `[[File:fig.png]]` 指向该维基上同名文件页（解析器将文件名首字母大写归一化），非语法错误；未装 Mermaid 扩展的维基把 `<pre class="mermaid">` 显示为源码块（预期回退） | 官方解析器实机渲染核对通过（AI 目视，待人类签字） |

### 本轮抽检发现并修复的问题

1. **MediaWiki 嵌套列表被空行拆断（产品导出缺陷，已修）**
   - 现象：在 Wikipedia 真实解析中，`Third bullet` 前出现额外间距并与前面的 `** Nested bullet` 分属两个列表。原因是 `src/service/export_mediawiki.c` 的 `mw_list` 在每次递归结束时无条件多输出一个 `\n`，子列表结束时多出的空行终止了外层列表。
   - TDD：先新增 `TC-IO-025-MWLIST`（`tests/suite_io.c`），单独运行确认失败（5 个断言失败，精确复现 `** Nested\n\n* Third` 和 `#* Sub b\n\n# Three`），再修改 `mw_list` 仅在顶层列表结束（`list_len` 归零）时输出列表分隔空行；复跑 `TC-IO-025` 过滤为 2 例 / 83 断言 0 失败。
2. **抽检样例 PDF 圆点变 `?`、PNG/JPEG 圆点消失（抽检工具字体链缺陷，已修）**
   - 现象与根因：SimHei 字体本身没有 U+2022 BULLET 字形（cmap 查得 `gid=0`；它有 U+00B7 `gid=103` 和 U+25CF `gid=536`）。`export_samples.c` 原先只把 SimHei 一款字体装进 `yamd_font_chain`，导致圆点落到缺字形分支：光栅绘制跳过（图片里空白），PDF 文本编码回退输出 `?`（`pdf.c`）。真实 app 字体链会带多款回退字体。
   - 修复：在 `export_samples.c` 的主字体后加入 `arial.ttf`（Arial 的 U+2022 查得 `gid=135`）、`seguisym.ttf` 回退，并在退出时按 `yamd_font_chain_face_at` 逐个释放 face（`yamd_font_chain_free` 只借用不释放 face）。修后 PDF（WinRT 渲染）与 PNG/JPEG 的 `•` 均正常显示。
3. **抽检脚本夹具图被导出器覆盖（工具缺陷，已修）**
   - 现象：原先夹具写入 `out/sample.png`，而图片导出器也把整页图片写为 `out/sample.png` 将其覆盖，导致 HTML/LaTeX 里引用的图片变成一张递归的整页截图。
   - 修复：夹具统一改名 `fig.png`（`ac_m9_3_fixture.md` 与 `ac_m9_3.py` 的写入、ODT/HTML/MediaWiki 断言、XeLaTeX 目录拷贝同步更新），`sample.png`/`sample.jpg` 保持为图片导出产物。
4. **抽检 HTML 提示块缺样式（工具 CSS 遗漏，已修）**
   - `export_samples.c` 自定义 CSS 只有 `blockquote` 没有 `.admonition`，导致 HTML 的 Note 提示块退化成普通段落；补上 `.admonition` 与 `.admonition-title` 规则后 Edge 中呈现为带左边框的卡片。

### 汇总与关闭判定

- **10 个格式中 8 个已在真实参考软件或权威渲染/解析引擎上打开并核对**（HTML、PDF、PNG、JPEG、DOCX、RTF、ePub、MediaWiki），其中 ePub 主体文字排版正常但**本地图片因外链契约在 EPUB 内显示 `[image]` 未显示图像**；DOCX/RTF/EPUB 的“公式与流程图为源码文本、外部图片域”是代码注释与历史测试锁定的既有契约，本次不擅自改 API 或契约。
- **2 个格式未能在参考软件中打开核对**：
  - ODT：本机 WPS 缺 ODF 过滤器，无 LibreOffice/Word；
  - LaTeX：本机无 TeX 引擎，安装 TeX 发行版被安全策略拦截需用户批准。
- **修复后的整体回归**：2026-12-24 在 MSVC Release `/W4 /WX`（零告警）下，计时断言开启跑全量 `yamd_tests`：**395 例、34,329 断言、0 失败**（日志 `out/m11/release-full-tests.log`）；另有 ASan+UBSan 下 395 例 0 报告。抽检产品修复（MediaWiki 列表）之外，同轮加固测试还修复了两个非导出逻辑缺陷（阅读视图旧 `ui` 纹理句柄 UAF、非零偏移处管道表回车光标偏移漏加 `ls`），详见 `docs/verification/m11-progress.md` §9。

- **第 179 轮时点结论（已被上方第 180 轮补测覆盖，保留作历史记录）**：AC-M9-3 **未完全闭合**。当时待决策项如下（第 180 轮已解决第 1、2 项中的参考环境与图片内嵌问题）：
  1. 是否允许安装 LibreOffice（用于 ODT 及交叉核对 DOCX/RTF/ePub）与 TeX 发行版（如 MiKTeX 便携版或 TinyTeX）以补齐 ODT、LaTeX 的参考软件抽检？
  2. 是否立项增强导出：EPUB 本地图片打包内嵌（解决阅读器 `[image]`）、DOCX/EPUB 图片内嵌或域更新策略、办公格式/EPUB 的 OMML/MathML 或公式图片渲染？
  3. 请人类逐项查看 `docs/verification/ac-m9-3/` 下的证据图与 `out/ac-m9-3/` 产物，做最终人工签字确认。

---

## 历史记录（2026-12-19 初次建抽检包）

- 建立 `tools/verify/ac_m9_3_fixture.md`、`tools/verify/export_samples.c`（目标 `yamd_export_samples`）和 `tools/verify/ac_m9_3.py`（Python 标准库独立解析校验 + 参考工具调用 + `report.md/json`），CTest 注册可选测试 `yamd_ac_m9_3`。
- 当次自动校验 33 项 0 失败、12 项因未检测到外部参考工具 SKIP；仅 Edge 被自动识别并核对 HTML DOM 文本通过。当时记录的 PDF 9766330 B（内嵌 SimHei）与 PNG/JPEG 尺寸为旧尺寸口径；2026-12-24 修复圆点与夹具后，产物经 SumatraPDF 核对为 2 页 PDF、900×1088 图片。
