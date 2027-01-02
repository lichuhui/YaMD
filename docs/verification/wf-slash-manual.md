# 斜杆菜单真机走查（Step 08，FR-CMD-006）

状态：**Windows Release 真机走查已完成（2027-01-02）**。自动化侧 `TC-SL-001..006`、`TC-SL-101..106` 全绿；全量 `yamd_tests.exe` **622 cases / 62,119 checks / 0 failed**（`build/verify/after-alert-fix-yamd-tests-full.log`），`ctest` **8/9** 仅既有基线环境项 `yamd_ac_m9_3` 缺参考工具失败（`build/verify/after-alert-fix-ctest.log`）。

- **最终被测二进制**：`build-release/bin/yamd.exe`，4,814,848 B，mtime `2027-01-02 21:34:33`，SHA256 `D3F96569D9BCF8D49CA48D6CD55C83F5452634F457C965F51657FF7A9095D0A5`（含本轮提示块渲染修复）。
- **走查方式**：Windows 11 10.0.26300、DPI 200%、中文界面，Release 窗口 2600×1700；每个场景用 `build/verify/e2e_launch_arg.py` 打开 `realtest/docs/wf-feature-test/slash-test.md`，经 `build/verify/e2e_drive.py` 的 Win32 消息（鼠标 `move/down/up`、键盘 `WM_CHAR` 提交中文、物理 Alt 键态 + 拖动）驱动并 `PrintWindow` 截图。第 1–4 项在 4faace8 构建走查；第 5 项发现缺陷并在修复后的最终构建完整复测；第 6–8 项与第 1/7 项菜单卡片/图标/自适应宽度均在最终构建复测。
- **未验证项（如实保留）**：本机走查的中文过滤和上屏均通过 `WM_CHAR` 提交已上屏字符模拟，**真实微软拼音物理候选窗及按键时序未目视验证**；该人工项目保留在 `docs/verification/wf-features-e2e-manual.md` 的待确认清单，不声称已通过真实 IME 候选窗测试。

| # | 检查项 | 步骤 | 预期 | 结果 |
|---|--------|------|------|------|
| 1 | 中文菜单与尺寸 | 在中文界面顶层空行输入 `/` | 弹出中文标题菜单（「表格」「块公式」「备注提示块」等），宽度按最长菜单项自适应（128..320pt，旧固定 320pt 已废弃），不拉满画布，紧贴光标且不溢出窗口 | [x] `s08-01-slash-open-zh.png` 显示中文标题与语义图标、圆角卡片 + 阴影；中文菜单宽约 145pt（约 290 物理像素），远小于旧 320pt，紧贴光标下方且不溢出。最终构建的 `s08-33a-click-menu.png`（`/提示` 5 行）与 `s08-25-alert-note-menu.png` 再次确认卡片、图标与自适应宽度 |
| 2 | 微软拼音过滤与表格 | 用微软拼音输入「表」过滤并回车插入表格，在表头首格输入中文 | 查询阶段中文只过滤；插入后无 `/表` 残留，表格出现，中文正常上屏到单元格 | [x] 以 `WM_CHAR` 提交「表」过滤（`s08-02-filter-biao.png`，命中表格/流程图/时序图/饼图），Enter 插入表格后表头首格输入「表头」正常（`s08-04-table-cell-zh.png`）；保存副本 `build/verify/step08-saved-table.md` 为预期 3×3 表格且无 `/表` 残留。真实微软拼音物理候选窗未目视验证 |
| 3 | 块公式 | 用斜杆插入块公式并输入 `E = mc^2` | 公式块正常渲染，无解析错误文字 | [x] `/块公式` 过滤（`s08-10-formula-filter.png`）→ Enter → 输入 `E = mc^2`，界面渲染出 `E = mc²` 且无解析错误文字（`s08-11-formula-rendered.png`）；保存副本 `build/verify/step08-saved-formula.md` 为 `$$\nE = mc^2\n$$` |
| 4 | Mermaid 图表 | 依次插入流程图、时序图、饼图 | 正文静态渲染出对应图形且无报错文字；点图表右上角「在画布中查看图表」可打开交互画布 | [x] 流程图 `/流程图` 模板 `graph TD / A --> B` 静态渲染 A→B（`s08-12-flow-filter.png`、`s08-13-flow-rendered.png`），点击右上角「在画布中查看图表」打开「图表画布」模态（节点 A→B、拖动节点/适应窗口/重置节点位置/缩放 100%/小地图/关闭，`s08-14-diagram-canvas.png`）；时序图 `/时序图`（`s08-16-sequence-rendered.png`）静态显示 A、B 与 `Hello` 连线无报错；饼图 `/饼图`（`s08-17-pie-rendered.png`）无报错且出现「在画布中查看图表」入口，静态渲染器把数据画为带标签的数据盒 `A (1)`、`B (2)` 而非扇形（现有静态饼图样式如此，如实记录） |
| 5 | 5 种提示块 | 依次插入备注/建议/重要/警告/注意提示块，并在正文输入中文 | 均识别为 GitHub Alerts（颜色/标题/图标），不是普通引用；中文输入正常 | [x] 先按实际关键词语法逐个插入：`/备注`、`/建议`、`/重要`、`/警告`、`/注意`（完整显示名 `/备注提示块` 不命中属关键词顺序设计，见 `docs/03`；应使用关键词）。**走查发现缺陷**：初版渲染所有提示块都退化为同一浅粉底 + 暗红引用条、无标题/图标（`s08-21-alert-{note,tip,important,warning,caution}.png`，像素均 `#F8F4F4`/`#990000`）。已修复 GitHub Alert 绘制：`layout` 把解析出的 `admonition 1..5` 带到引用盒并预留 26pt 头部，`theme/render/pdf` 为 5 类提供不同强调色/底色、徽章图标与标题；新增 `TC-REN-008` 覆盖。最终构建复测 `s08-27-alert-{note,tip,important,warning,caution}.png`：蓝 Note `i`、绿 Tip 对勾、紫 Important 感叹号、琥珀 Warning 三角、红 Caution 叉号，标题/底色/竖条各不相同，正文「中文内容」正常 |
| 6 | 关闭与互斥 | 菜单中按 Esc；删除 `/`；在代码块输入 `/`；构造多光标输入 `/` | Esc 保留 `/query` 原文；删除 `/` 浮层关闭；代码块/多光标不弹菜单 | [x] ① `/表` 打开菜单（`s08-31-esc-menu-open.png`）→ Esc 保留 `/表` 且浮层关闭（`s08-28-esc-retained.png`），继续输入 `x` 成 `/表x` 不重弹（`s08-28b-esc-then-x.png`），保存后磁盘为 `/表x`（`s08-28c-esc-saved.png`）。② `/` 打开菜单（`s08-29a-slash-menu-open.png`）→ Backspace 清空文档并关闭浮层，磁盘长度 0（`s08-29-backspace-closed.png`）。③ `/代码` 插入围栏代码块后在块内输入 `/`：无菜单，磁盘为三反引号围栏且围栏之间只有一行 `/`（`s08-30a-code-filter.png`、`s08-30b-code-inserted.png`、`s08-30-code-no-popup.png`）。④ 预置三行列表文档，物理 Alt 拖动放 3 个同列光标（`s08-32b-multicaret-placed.png`），输入 `/` 后无菜单（`s08-32-multicaret-no-popup.png`），三处同时写入斜杠，磁盘为 `- al/pha`、`- b/ravo`、`- c/harlie` |
| 7 | 鼠标与焦点 | 输入 `/` 后过滤出多项，用鼠标点击第 2/3 行；提交后直接打字 | 插入所点行对应块而非高亮首行，无残留 query；浮层关闭且输入落到块内落点 | [x] `/提示` 过滤出 5 行（`s08-33a-click-menu.png`，首行高亮为备注提示块）；真实 `move → down → up` 点击第 3 行（Important 提示块）后直接输入「落点文字」：插入的是第 3 行 `> [!IMPORTANT]` 而非首行 Note，无 `/提示` 残留，浮层关闭且输入落到 `> ` 之后（`s08-33b-click-row3-inserted.png`、`s08-33c-click-row3-typed.png`）；保存后磁盘为 `> [!IMPORTANT]\n> 落点文字\n` |
| 8 | 撤销 | 先普通输入，再在新行 `/query` 提交块；提交后按 Ctrl+Z 一次，再按一次 | 第一次恢复 `/query` 原文与原光标；第二次回退触发前的普通输入 | [x] 输入「前置」→ Enter → 在 1 秒合并窗口内连续输入 `/备注` → Enter 插入提示块（`s08-34a-undo-inserted.png`）；第 1 次 Ctrl+Z 恢复 `/备注` 原文、光标回到第 3 行第 4 列且浮层不重开（`s08-34b-undo1-query.png`，磁盘 `前置\n\n/备注\n`）；第 2 次 Ctrl+Z 回退 `/备注` 查询输入、保留「前置」且光标在第 3 行第 1 列（`s08-34c-undo2-prev.png`，磁盘 `前置\n\n`）。另实测若 `/` 与查询词间隔超过 1 秒合并窗口，会按普通输入合并规则拆成两步逐次撤销（先撤查询词再撤 `/`），第 1 次仍恢复完整 `/query`，符合 `docs/03` §3.9.14 撤销契约 |

## 本轮修复记录

- **缺陷**：真机第 5 项发现编辑器渲染把 5 种 GitHub Alerts 全部画成普通引用面板（同一底色、左侧暗红条、不显示标题/图标），不满足 `FR-MD-017` 与走查预期。
- **修复**：
  - `src/core/display.h`：`yamd_box` 新增仅视觉的 `int admonition`（1..5，0 普通引用；不进入布局快照/源码）。
  - `src/core/layout.{h,c}`：引用盒透传 `node->admonition`；Alert 在正文上方多预留 `YAMD_ALERT_HEADER_HEIGHT = 26pt` 标题/图标条，正文起点随之下移，普通引用几何不变。
  - `src/core/theme.{h,c}`：新增 `alert-note/tip/important/warning/caution` 5 个主题令牌（六套内置主题补齐、亮暗有别），并导出 `yamd_theme_admonition_accent/background/title` 共享给屏幕与 PDF。
  - `src/core/render.c`：引用面板按 `admonition` 使用 Alert 强调色/混色底，绘制 14pt 徽章图标（`i`、对勾、感叹号、三角、叉号）、加粗标题与中文正文。
  - `src/service/pdf.c`：PDF 导出的引用面板同步使用 Alert 颜色/标题/图标，避免导出空白标题带。
  - `tests/suite_render.c`：新增 `TC-REN-008`（5 种 Alert 的 `admonition`、71.6pt 面板高度、强调条/底色像素、图标徽章、标题映射、强调色/底色两两不同、深色主题独立取值）。
  - `docs/03-interaction-layout.md`：§3.9.14 补充 GitHub Alerts 绘制规格。
- **回归**：最终构建 `yamd_tests.exe` **622 cases / 62,119 checks / 0 failed**；`ctest` **8/9**（仅环境基线 `yamd_ac_m9_3` 失败）；追溯脚本重生成 `docs/verification/fr-tc-traceability.md`（`FR-MD-017` 显式关联新增 `TC-REN-008`，P0 111/111、S1 146/146）。

## 测后清理

- 已终止测试 `yamd.exe`（无残留进程），`%APPDATA%\YaMD` 从 `build/verify/appdata-backup-step08` 整体还原；`config.jsonc` SHA256 `1E197FF9D3D6BD842967EE409D4FB412B7E4AE2156180B4009B40918AD1B67C4`、`keybindings.jsonc` SHA256 `C59998B905B43641FD02EA3752FE5B6A634093A2C8CDB36BA10AB34A710D1947`，与备份逐字节一致。
- `realtest/docs/wf-feature-test/slash-test.md` 已恢复为空（0 字节）；版本仍 `0.3.23`，未改版本号、未打 tag、未发 Release。
