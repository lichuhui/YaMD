# 反向链接面板真机走查（Step 06，FR-FILE-024）

状态：**真机走查通过**（2027-01-02，Windows Release `build-release/bin/yamd.exe`；本次为中文界面 2600×1700、DPI 200%，样本在 `realtest/docs/wf-feature-test/backlinkdir/`，测后还原样本与 `%APPDATA%\YaMD`）。自动化 `TC-DL-301..309` 与新增片段副行断言全部通过。

| # | 检查项 | 步骤 | 预期 | 结果 |
|---|--------|------|------|------|
| 1 | 面板入口 | View 菜单 / 命令 `sidebar-backlinks` 切换到第 5 项「反向链接」 | 侧栏显示 5 个图标，面板标题「反向链接」 | [x] 点击顶部 View（视图）菜单，弹出项中含「反向链接」；点击后侧栏第 5 项「反向链接」选中，面板标题「反向链接」；见 `bl-02-view-menu.png`、`bl-04-panel-settled.png`。 |
| 2 | 反向链接列表 | 在真实文件夹工作区打开 `target.md`（被同目录及子目录的 `sub/source.md` 用 `[..](../target.md)` 与 `[..](../target.md#sec)` 链接） | 列出源文件两条，副行含 `L<n>` 与片段信息；自链、图片、代码块、外链不出现 | [x] `target.md` 的工作区为 `backlinkdir/`，`sub/source.md` 链接为 `../target.md` 与 `../target.md#小节一`；面板列出两条 `source.md`：`L3 目标首页`、`L4 → #小节一 小节链接`（副行为 muted 小字，源文件行、链接文本与片段齐全）。`target.md` 内自链 `#小节一`、图片 `missing-image.png`、外链 `https://example.com`、代码块与行内代码假链接均未出现。**首次走查发现片段 `#小节一` 未显示，已修复为 `L<n> → #<fragment> <link_text>` 并把副行改为 muted 样式，TC-DL-306 增加 `L3 → #Sec to target` 文本断言；见 `bl-20-fragment-fixed.png`（修复后）。** |
| 3 | 点击跳转 | 依次点击两条 | 打开/切换到源文件，光标落在链接文本起始处；原 tab 未保存内容保留 | [x] 点击第一条 `source.md` 行：切到 `source.md`，状态栏「第 3 行，第 11 列」，光标位于 `[目标首页]` 链接文本起始处（`bl-06-jump-first.png`）；点击第二条：状态栏「第 4 行，第 11 列」，光标位于 `[小节链接]` 起始处（`bl-08-jump-second.png`）。原 `target.md` tab 保持未保存圆点。 |
| 4 | 未保存保护 | 修改 `target.md` 不保存，点反链跳走再切回 | 修改文本与未保存星号仍在 | [x] 在 `target.md` 末尾追加 ` UNSAVED`：tab 出现未保存圆点、状态栏「未保存」（`bl-05-target-modified.png`）；点击反链跳走再切回 `target.md`，正文末尾 ` UNSAVED`、tab 圆点与状态栏「未保存」均保留（`bl-07-unsaved-kept.png`）。 |
| 5 | 源文件已删除 | 缓存条目对应源文件在工作区外被删除后点击 | 不崩溃，状态栏提示「源文件已不存在」，当前文档不变 | [x] 关闭 `source.md` tab 后将磁盘 `sub/source.md` 临时改名为 `.bak`，立即点击缓存条目：进程未崩溃，状态栏显示「源文件已不存在」，当前仍是 `target.md`（未保存正文与圆点保持）；随后恢复文件（`bl-10-source-deleted.png`）。 |
| 6 | 中文与空态 | 切中文；打开无入链文件/未保存新文档 | 显示「未找到反向链接」「打开已保存的文件以查看反向链接」等中文 | [x] 当前为中文界面：打开无入链的 `unlinked.md`，面板显示 `unlinked.md` 与「未找到反向链接」（`bl-13-unlinked-empty.png`）；`Ctrl+N` 新建未保存文档显示「打开已保存的文件以查看反向链接」（`bl-14-unsaved-newdoc.png`）。 |
| 7 | 窄屏 overlay | 窗口缩窄到侧栏浮层阈值以下，打开反向链接面板并点击条目 | 面板正常渲染不破版，点击跳转正常 | [x] `SetWindowPos` 将窗口缩到 1200×1400 物理像素（视口 < 900pt）：侧栏以覆盖层压在画布上，反向链接面板两条条目完整可读、无破版（`bl-15-narrow-overlay.png`）；点击第一条后切到 `source.md`，状态栏「第 3 行，第 11 列」（`bl-16-narrow-click-jump.png`）；随后恢复 2600×1700（`bl-17-restored-width.png`）。 |
| 8 | 重启 session 恢复 | 停留在反向链接面板退出并重启 | 侧栏仍停在「反向链接」 | [x] 在工作区打开 `target.md`/`unlinked.md`/`source.md` 且停在反向链接面板，WM_CLOSE 关闭（未保存 target 弹窗选「不保存」）后无参数重启：三个 tab 恢复，侧栏仍选中第 5 项「反向链接」并显示 `target.md` 的条目（加载瞬间显示「更新中...」后出两条），见 `bl-19-session-restored.png`。 |
| 9 | 5000 截断提示 | （如可构造）超过 5000 条入链 | 底部显示「仅显示前 5000 条结果」 | [ ] 可选构造项本轮未构造（需在面板滚动 5000 行才能看到底部提示，样本成本高）；`YAMD_BACKLINK_MAX_RESULTS` 截断逻辑保留，未在真机核对此提示。 |

备注：第 1–8 项必须项全部通过；第 9 项为可选构造项。真机测试期间发现并修复的缺陷（反向链接副行缺少片段信息）已纳入同一提交，并补充自动化断言。测试后 `%APPDATA%\YaMD` 已从 `build/verify/appdata-backup-step06` 还原，`backlinkdir` 已从 `build/verify/backlinkdir-initial` 还原，未发现残留 `yamd.exe` 进程。
