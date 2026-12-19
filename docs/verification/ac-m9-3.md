# AC-M9-3 参考软件抽检记录（2026-12-19）

AC-M9-3 要求每种导出格式在对应参考软件中打开并人工确认内容与排版。仓库内新增了一套可重复执行的抽检包：

- `tools/verify/ac_m9_3_fixture.md`：覆盖标题、段落与行内格式（粗体/斜体/删除线/行内代码/高亮/上下标）、链接、脚注、嵌套列表、引用与提示框、对齐表格、围栏代码、块公式、流程图、图片与分隔线。
- `tools/verify/export_samples.c` / 目标 `yamd_export_samples`：把该文档一次导出为 `sample.html`、`.pdf`、`.png`、`.jpg`、`.docx`、`.odt`、`.rtf`、`.epub`、`.tex`、`.mediawiki`。
- `tools/verify/ac_m9_3.py`：生成 `sample.png` 夹具，运行样例导出，用 Python 标准库独立校验每个文件（不调用产品导出代码），并在检测到参考工具时调用它们；输出 `report.md` / `report.json` 与逐格式人工确认清单。CTest 中注册为可选的 `yamd_ac_m9_3`（需要 Python，未安装时跳过注册）。

复现命令：

```text
cmake --build build --target yamd_export_samples
python tools/verify/ac_m9_3.py --samples build/bin/yamd_export_samples.exe --out out/ac-m9-3
```

## 本次自动校验结果（Windows，MSVC 构建）

自动化 33 项检查，0 失败，12 项因本机缺少参考软件跳过：

| 格式 | 产物 | 独立结构校验 |
|---|---|---|
| HTML | 4177 B | 通过：HTMLParser 解析出 85 个标签，标题/列表/表格/代码/引用/链接/图片与样式块齐全 |
| PDF | 9766330 B（嵌入 SimHei 字体） | 通过：2 页、22 个对象、经典 xref 偏移逐项指向对象、trailer/Outlines、FlateDecode 文本流、Type0 字体与 ToUnicode、内嵌 PNG 图片 |
| PNG | 58197 B（900×982） | 通过：分块 CRC、zlib 解压与逐行反滤波，画面非空（500 种采样颜色） |
| JPEG | 59833 B（900×982） | 通过：SOI/EOI、DQT/DHT/SOS 与 SOF0 基线帧，尺寸 900×982 |
| DOCX | 20002 B | 通过：ZIP CRC、全部 XML 良构；document/styles/numbering/footnotes、标题/正文/表格/脚注引用/INCLUDEPICTURE 图片字段 |
| ODT | 17679 B | 通过：`mimetype` 首位且 stored、ZIP CRC、content/styles/meta/manifest XML 良构；`text:note` 脚注、`draw:frame`/`draw:image`、表格与标题 |
| RTF | 1780 B | 通过：`{\rtf1` 头、花括号平衡、字体/颜色表、`\trowd`/`\cellx` 表格、脚注、HYPERLINK 与 INCLUDEPICTURE，解码文本核对 |
| ePub | 6181 B | 通过：`mimetype` 首位 stored、container→OPF、EPUB 3.0、manifest 条目全部存在、spine 章节 XML 良构与正文核对、NCX |
| LaTeX | 1322 B | 通过：`\documentclass`/`\begin{document}`、花括号与 `\begin`/`\end` 环境栈平衡、tabular/verbatim/includegraphics/footnote/href 与正文 |
| MediaWiki | 1039 B | 通过：标题、`'''bold'''`、wikitable `{|`/`|}`, `[[File:sample.png|Sample image]]`, `<ref>`, `<math>`、代码块与正文 |

独立校验使用临时生成的 96×48 彩色 `sample.png` 作为图片夹具；PNG/JPEG 产物另由抽检人打开目视确认（标题层级、粗/斜/删除/高亮、列表缩进、表格对齐、代码行号与语法色、公式与流程图、图片均按预期排版；行内上下标在图片中的字形受系统字体限制）。

## 参考软件与人工确认状态

本机检测到的参考软件只有 Microsoft Edge（HTML 经 headless 浏览器渲染并核对 DOM 文本，通过）。以下工具未安装，自动检查标记为 SKIP，仍需在装有对应软件的机器上按清单人工打开确认：

| 格式 | 参考软件 | 状态 |
|---|---|---|
| HTML | Edge / Chrome | 自动渲染通过；人工可再目视 |
| PDF | Adobe Reader / Edge PDF | 仅独立解析通过；本机无 PDF 文本/渲染工具，人工目视待做 |
| PNG/JPEG | 图片查看器 | 已目视通过 |
| DOCX | Microsoft Word / WPS / LibreOffice | LibreOffice 未安装，SKIP；人工待做 |
| ODT | LibreOffice Writer | SKIP；人工待做 |
| RTF | Word / LibreOffice Writer | LibreOffice 未安装，SKIP；人工待做 |
| ePub | Calibre / Apple Books / Thorium | Calibre 未安装，SKIP；人工待做 |
| LaTeX | XeLaTeX / Overleaf | TeX 未安装，SKIP；人工待做 |
| MediaWiki | MediaWiki / Wikipedia preview | 本机无 MediaWiki 环境，SKIP；人工待做 |

在装有上述工具的环境重复运行同一脚本（加 `--strict-reference` 可把缺失参考工具也视为失败），`out/ac-m9-3/report.md` 会生成带产物路径的逐项人工确认表。AC-M9-3 中“人工确认”的部分仍需真实参考软件目视签字，本文件不把 SKIP 记为通过。
