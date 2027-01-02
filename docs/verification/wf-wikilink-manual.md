# 真机走查记录：`[[` 文档/小节选择浮层与标准链接（FR-MD-026，Step 04）

## 自动化验证（最终构建）

- `cmake --build build-release --parallel`：通过（Release）。
- `build-release/bin/yamd_tests.exe --filter TC-DL-`：**12 cases / 6341 checks / 0 failed**（Step 04 实现收口时基线）。
  - `TC-DL-001..007`：共享标题锚点、UTF-8 路径、链接序列化/提取、重名/中文/嵌套/超长锚点跳转、跨文件跳转、HTML TOC 一致性。
  - `TC-DL-101`：`yamd_wiki_score` 空查询、中文子串/前缀、ASCII 大小写、模糊匹配与不匹配负值。
  - `TC-DL-102`：`yamd_wiki_index` 独立队列后台快照扫描、Markdown 标题计数、排除 `.txt`、`flush` 与释放。
  - `TC-DL-103`：无头 `yamd_app_frame` + `route_input` 驱动的真实交互：输入 `[[` 自动配对为 `[[]]` 并打开浮层，中文 query「目标」过滤，Enter 落盘标准链接 `[目标 笔记](目标%20笔记.md)`（无 `[`/`]` 残留，光标在链接末尾），Esc 关闭保留原文并空跑多帧不重开。
  - `TC-DL-104`：围栏代码、行内代码、反斜杠转义、pipe 表格、未闭合 Front Matter、行内公式内输入 `[[` 不打开浮层；`[[#安装` 只过滤当前文档小节并插入 `[安装](#安装)`。
  - `TC-DL-105`：无路径未保存文档选择小节提交后不写链接、保留触发文本、关闭浮层并显示「先保存」提示。
- 修复：浮层滚动窗口显示行索引（`wiki_window_start > 0` 时标签/细节曾错误按绝对 rank 访问 12 行数组）；去掉详情字符串冗余格式化；未闭合 Front Matter 现在按整个前导块排除触发；无保存路径守卫调整为先触发保存流程再写提示，避免提示被保存命令清空；浮层打开期间每 2 秒对同一根目录重扫，磁盘新建/改名文档可进入候选。
- 全量 `ctest --test-dir build-release --output-on-failure`：结果见 Progress Log（基线环境项 `yamd_ac_m9_3` 预期失败）。

## 真机走查（Release `build-release/bin/yamd.exe`，2027-01-02）

- 被测程序：`D:\projects\YaMD\build-release\bin\yamd.exe`，4,809,216 字节，mtime `2027-01-02 19:57:22`，SHA256 `C3D9CA2E04DFC538B6AB31A52BF4B76BC73FE166E62BA14B9BC9691809CF0F8E`
- 环境：Microsoft Windows 11 专业版 `10.0.26300`，DPI 192（200%）
- 驱动方式：`build/verify/e2e_launch_arg.py` + `build/verify/e2e_drive.py` 以 Win32 消息驱动真实 Release 窗口并 `PrintWindow` 截图；中文以 `WM_CHAR` 提交（覆盖应用 TEXT 路径，**不等同于物理微软拼音候选窗实测**）。
- 自建样本目录：`realtest/docs/wf-feature-test/wikidir/`（未跟踪，测后已还原为下列初始内容，保留供用户复测）：
  - `起点.md`（测试输入文档，含 fenced code block）
  - `目标 笔记.md`（中文+空格文件名）
  - `另一篇.md`（含两个同名 `## 重名标题`，用于 `#重名标题-1`）
  - `english-note.md`（英文文件名）

### 逐项结果

- [x] 新建样本目录并打开 `起点.md`；`[[` 浮层宽度约 340pt（截图约 680 物理像素 / 200% DPI），仅覆盖画布左侧，不横贯画布；开启自动配对时状态栏列号与字符数显示生成 `[[]]`，插入后磁盘无残留方括号（`step04-01-wiki-open.png`、`step04-03-wiki-inserted.png`、`step04-04-saved-preview.png`）。
- [x] 经 `WM_CHAR` 提交中文「目标」实时过滤候选，首项为「目标 笔记」，Enter 插入后预览态为红色下划线链接 `目标 笔记`；Ctrl+S 落盘逐字节为 `[目标 笔记](目标%20笔记.md)`，无 `[[`/`]]` 残留、无多余括号（`step04-02-wiki-filter.png`、`step04-04-saved-preview.png`）。
- [x] 再次输入 `[[` 提交「重名」过滤出 4 条小节候选，Down×1 选中另一篇.md 的第二个「重名标题」并 Enter；落盘为 `[重名标题](另一篇.md#重名标题-1)`；Ctrl+Click 该链接打开 `另一篇.md`，状态栏定位第 7 行第 1 列、光标在第二个 `## 重名标题` 起始处（`step04-05-dup-filter.png`、`step04-07-dup-saved.png`、`step04-08-dup-ctrlclick.png`）。
- [x] `[[` 打开浮层后按 Esc：保留 `[[]]` 原文，等待 2.2 秒多帧后浮层未重开（`step04-09-esc-before.png`、`step04-10-esc-after.png`）。
- [x] 在 fenced code block 内输入 `[[`：不弹浮层，字面写入代码块（`step04-11-codeblock-no-popup.png`）。
- [x] Alt 拖动放置多光标（两行同列）后输入 `[[`：不弹浮层，两处光标各自字面插入 `[[]]`（`step04-12-multicaret.png`、`step04-13-multicaret-no-popup.png`）。
- [x] Ctrl+N 新建未保存 `未命名` 文档，输入 `[[` 后提交「目标」并 Enter：弹出原生「另存为」对话框、背景仍为原文 `[[目标]]`、状态栏提示「请先保存文档再插入链接」；Esc 取消后未写入任何文件，正文保留 `[[目标]]` 字面文本，无坏链接（`step04-14-new-untitled.png`、`step04-15-untitled-picker.png`、`step04-16-untitled-enter.png`、`step04-17-untitled-cancelled.png`）。
- [x] 配置核对：`keybindings.jsonc` 全程哈希未变；`config.jsonc` 仅因打开样本文件正常更新 `recent_files_json`（其余字段逐字节一致），测后已从 `build/verify/appdata-backup-step04` 完整还原。还原后校验：
  - `config.jsonc` SHA256 `1E197FF9D3D6BD842967EE409D4FB412B7E4AE2156180B4009B40918AD1B67C4`
  - `keybindings.jsonc` SHA256 `C59998B905B43641FD02EA3752FE5B6A634093A2C8CDB36BA10AB34A710D1947`
  - `session` SHA256 `A9EBA52B8E806229582C39A65BF565CD6B9B3D75817E31CBDFF4B95CECFC45FB`
- [x] 测试进程已关闭（无残留 `yamd.exe`）；`wikidir` 样本已从初始备份还原（`起点.md`、`目标 笔记.md`、`另一篇.md`、`english-note.md` 均为初始 52–150 字节状态）。

## 待用户亲手目视确认（物理 IME）

- [ ] 使用真实微软拼音输入法（而非 `WM_CHAR` 文本提交）在 `[[` 浮层内逐字输入拼音，确认候选窗出现位置/跟随主光标、中文上屏只进入浮层查询而不漏到正文、实时过滤候选，以及 Down/Enter 组合在真实输入法状态下的按键时序。
