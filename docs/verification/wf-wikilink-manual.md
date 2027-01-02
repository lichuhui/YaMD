# 真机走查记录：`[[` 文档/小节选择浮层与标准链接（FR-MD-026，Step 04）

## 自动化验证（最终构建）

- `cmake --build build-release --parallel`：通过（Release）。
- `build-release/bin/yamd_tests.exe --filter TC-DL-`：**12 cases / 6341 checks / 0 failed**。
  - `TC-DL-001..007`：共享标题锚点、UTF-8 路径、链接序列化/提取、重名/中文/嵌套/超长锚点跳转、跨文件跳转、HTML TOC 一致性。
  - `TC-DL-101`：`yamd_wiki_score` 空查询、中文子串/前缀、ASCII 大小写、模糊匹配与不匹配负值。
  - `TC-DL-102`：`yamd_wiki_index` 独立队列后台快照扫描、Markdown 标题计数、排除 `.txt`、`flush` 与释放。
  - `TC-DL-103`：无头 `yamd_app_frame` + `route_input` 驱动的真实交互：输入 `[[` 自动配对为 `[[]]` 并打开浮层，中文 query「目标」过滤，Enter 落盘标准链接 `[目标 笔记](目标%20笔记.md)`（无 `[`/`]` 残留，光标在链接末尾），Esc 关闭保留原文并空跑多帧不重开。
  - `TC-DL-104`：围栏代码、行内代码、反斜杠转义、pipe 表格、未闭合 Front Matter、行内公式内输入 `[[` 不打开浮层；`[[#安装` 只过滤当前文档小节并插入 `[安装](#安装)`。
  - `TC-DL-105`：无路径未保存文档选择小节提交后不写链接、保留触发文本、关闭浮层并显示「先保存」提示。
- 修复：浮层滚动窗口显示行索引（`wiki_window_start > 0` 时标签/细节曾错误按绝对 rank 访问 12 行数组）；去掉详情字符串冗余格式化；未闭合 Front Matter 现在按整个前导块排除触发；无保存路径守卫调整为先触发保存流程再写提示，避免提示被保存命令清空；浮层打开期间每 2 秒对同一根目录重扫，磁盘新建/改名文档可进入候选。
- 全量 `ctest --test-dir build-release --output-on-failure`：结果见 Progress Log（基线环境项 `yamd_ac_m9_3` 预期失败）。

## 真机走查（Release `build-release/bin/yamd.exe`）— 待执行

本阶段未在本机真实窗口/微软拼音下完成目视走查，以下项目保持**未完成人工确认**，不做“真机通过”结论：

- [ ] 新建 `realtest/docs/wf-feature-test/wikidir/`，放中文/英文/带空格文件名 `.md` 及重名标题文档。
- [ ] 输入 `[[` 浮层出现、宽度 340pt 不横贯画布、开启自动配对无残留方括号。
- [ ] 微软拼音真实上屏过滤候选并 Down/Enter 插入；源码态与预览态检查标准 `[...](...)`。
- [ ] 选另一篇文档重名小节插入 `#xxx-1`，Ctrl+Click 跳转到第二个同名标题。
- [ ] Esc 保留原文且不重弹；代码块内不弹；Alt 多光标不弹。
- [ ] 未保存新建文档触发另存为提示且不写入坏链接。
- [ ] 核对 `%APPDATA%\YaMD\config.jsonc` 哈希测前后一致并关闭测试进程。
