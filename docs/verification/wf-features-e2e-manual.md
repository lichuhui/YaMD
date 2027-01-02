# Windows Release 四项工作流联合真机走查（Step 11）

- 日期：2027-01-02
- 状态：**GUI 自动化真机走查已执行并通过；真实微软拼音候选窗上屏仍待人工目视确认**
- 被测程序：`D:\projects\YaMD\build-release\bin\yamd.exe`
  - 初测 Release：4,809,216 字节，mtime `2027-01-02 19:16:52`，SHA256 `041F5BEFF697527DBF0033322F13B1555C1658B0E564C87A4A12C09B401A4BD3`
  - 走查发现并修复反链中文摘要截断缺陷后重建：4,809,216 字节，mtime `2027-01-02 19:45:05`，SHA256 `5A8B4D60E2E448AE2AB1945460B4B83B58FC218DAE5CE8236A05BFFE7D95E6C1`（用于场景 5 重启复测）；随后等价化简 `ml_utf8_trim()` 并最终重建：4,809,216 字节，mtime `2027-01-02 19:57:22`，SHA256 `C3D9CA2E04DFC538B6AB31A52BF4B76BC73FE166E62BA14B9BC9691809CF0F8E`（`step11-47-final-backlink-labels.png` 复核修复后最终二进制反链标签 `L3 返回首页` 完整）
- 源码基线：`86f8915`（Step 11 自动化收口）之上的本步修复工作树；最终提交 SHA 见 git 历史
- 环境：Microsoft Windows 11 专业版 `10.0.26300`，系统 DPI 192（200%）
- 测试目录（自建、未跟踪、未提交）：`realtest/docs/wf-feature-test/final-suite/`
  - `首页.md`：首页与两个入口链接（设计 规范、sub/实现记录）
  - `设计 规范.md`：含表格、Mermaid 流程图和两个重名 `## 安装` 小节（共享锚点应为 `安装` 与 `安装-1`）
  - `sub/实现记录.md`：通过相对链接 `../首页.md` 与 `../设计%20规范.md#安装` 链回首页与设计规范小节（供反向链接面板捕获）
  - 未触碰同目录既有 `mc-notes.md`、`mc-sample.md` 及用户其它文件
- 驱动方式：`build/verify/e2e_launch.py`、`build/verify/e2e_launch_session.py`、`build/verify/e2e_drive.py` 以 Win32 消息驱动真实 Release 窗口（截图 `PrintWindow`）；中文输入通过 `WM_CHAR` 提交到应用 TEXT 路径，**不等同于物理微软拼音候选窗实测**。
- 配置保护：测前将 `%APPDATA%\YaMD` 完整备份到 `build/verify/appdata-backup-step11`。测后进程已退出并完整还原，校验值：
  - `config.jsonc` SHA256 `1E197FF9D3D6BD842967EE409D4FB412B7E4AE2156180B4009B40918AD1B67C4`
  - `keybindings.jsonc` SHA256 `C59998B905B43641FD02EA3752FE5B6A634093A2C8CDB36BA10AB34A710D1947`
  - `session` SHA256 `A9EBA52B8E806229582C39A65BF565CD6B9B3D75817E31CBDFF4B95CECFC45FB`

## 自动化前置证据（已通过）

- 修复前基线：`cmake --build build-release --parallel` 通过；完整 `yamd_tests.exe` 退出码 0，**620 cases / 61,939 checks / 0 failed**（`build/verify/after-step11-yamd-tests-full.log`）。
- 修复后复跑：`cmake --build build-release --parallel 4` 通过（`build/verify/build-after-step11-backlink-fix.log`）；完整 `yamd_tests.exe` 退出码 0，**621 cases / 61,948 checks / 0 failed**（`build/verify/after-step11-backlink-fix-yamd-tests-full.log`）。
- `ctest --test-dir build-release --output-on-failure`（修复后日志 `build/verify/after-step11-backlink-fix-ctest.log`）：8/9 通过；仅既有环境项 `yamd_ac_m9_3` 因缺少参考浏览器/外部转换工具失败（与修复前基线一致，非本步引入）。
- 跨特性专项回归：`TC-CP-109`（命令面板多光标/撤销栈）、`TC-SL-106`（斜杠/双链互斥）、`TC-DL-312`（跨 tab 未保存 `[[` 反链联动）、`TC-MC-117`（富文档多光标撤销）、`TC-DL-313`（中文链接标签与 256 字节 UTF-8 边界）全部通过。
- FR↔TC 追溯由 `tools/verify/m11_traceability.py` 用修复后全量日志重生成到 `docs/verification/fr-tc-traceability.md`：P0 门槛 111/111 显式关联且通过，S1 146/146 显式关联且通过，全量日志 621 例通过、0 失败。

## 走查发现并修复的缺陷

- **现象**：反向链接面板条目的中文链接标签末尾出现替换符，例如 `返回首页` 显示为 `返回首`、`实现记录` 显示为 `实现记`、`安装步骤` 显示为 `安装步`（修复前截图 `step11-03-backlinks.png`、`step11-04-jump-source.png`）。
- **根因**：`src/core/md_link.c` 的 `ml_utf8_trim()` 在缓冲长度未超过 256 字节时也无条件回退跳过末尾 UTF-8 续字节并误删最后一个完整字符的起始字节；随后 256 字节上限切片同样可能在多字节字符中间截断。
- **修复**：仅当长度达到 256 字节上限时按完整 UTF-8 码点边界回退，短标签原样保留；新增回归 `TC-DL-313`（`tests/suite_backlinks.c`），覆盖 4 字中文标签、短中文标签以及 100 个三字节汉字截断到 85 个整字（255 字节）的边界。
- **真机验证**：重建启动后 `step11-38-relaunch-session.png` 中 `返回首页`、`首页`、`一二三四五六七八九十`、`返回首页第二段文字` 均完整显示；`step11-45-ctrlclick-alert-link.png` 中 `安装步骤`、`设计 规范`、`安装` 均完整显示；最终重建二进制用 `step11-47-final-backlink-labels.png` 复核 `L3 返回首页` 完整。

## 联合用户故事走查清单（GUI 自动化实测）

以下步骤均在 Release 真机窗口执行；勾选项为已通过 Win32 消息驱动实测并截图留证。涉及物理微软拼音候选窗的条目保留在下方人工清单，不在此处宣称通过。

### 1. 反向链接面板与跨文件跳转

- [x] 用 Release `yamd.exe` 打开 `realtest/docs/wf-feature-test/final-suite/首页.md`；启动后侧栏隐藏，`Ctrl+Shift+L` 显示含 5 个面板的侧栏（`step11-01-sidebar.png`）。
- [x] 切到第 5 侧栏面板「反向链接」：显示 `sub/实现记录.md` 链接过来的条目（来源 `实现记录.md`、`L3`），自链不出现（`step11-03-backlinks.png`）。
- [x] 点击条目：跳转到 `sub/实现记录.md` 第 3 行第 1 列，光标位于链接偏移（`step11-04-jump-source.png`）。

### 2. 斜杆流程图与提示块

- [x] 在 `首页.md` 顶层空行输入 `/` 打开斜杆菜单，`WM_CHAR` 提交中文「流程」过滤出唯一「流程图」并回车插入 Mermaid 块，渲染出 A→B 图及「在画布中查看图表」「放大查看」入口（`step11-05-slash-open.png`～`step11-07-flow-inserted.png`）。
- [x] 再输入 `/提示` 过滤出 5 个中文提示块，选「重要提示块」插入并提交中文正文「联调提醒：保存前请先核对链接。」（`step11-08-slash-alert-filter.png`、`step11-09-alert-inserted.png`）。
- [x] 切到源码模式核对：保存到磁盘为干净的标准 Markdown（` ```mermaid ` 代码块与 `> [!IMPORTANT]` 引用），无 `/` 菜单查询残留、无 `[[` 残留；切回渲染模式图表/提示块正常（`step11-10-source-mode.png`）。

### 3. `[[` 重名小节、Ctrl+Click 与反链刷新

- [x] 在段落末尾输入 `[[`，`WM_CHAR` 提交中文「安装」列出两条同名小节，选第二条回车插入链接（`step11-11-wiki-open.png`～`step11-13-wiki-inserted.png`）。
- [x] 保存后磁盘为标准 `[安装](设计%20规范.md#安装-1)` 形态，无多余括号；Ctrl+Click 打开 `设计 规范.md` 并定位到第 23 行第 1 列第二个 `## 安装`（`step11-15-link-rendered3.png`、`step11-16-ctrlclick-target.png`）。
- [x] 未保存时序：在 `首页.md` 插入 `[配置](设计%20规范.md#配置)` 不保存（tab 有脏点、磁盘未变），直接切到 `设计 规范.md`，反链面板自动新增 `L22 配置` 条目（`step11-17-unsaved-wiki-filter.png`～`step11-19-unsaved-backlink-target.png`）。

### 4. Alt 多光标 + 中文输入 + 命令面板

- [x] 在自建三行列表样例中用 Alt 拖动放置 3 个同列光标；通过 `WM_CHAR` 提交中文短语「联调」，三行同列同时出现「联调」，状态栏显示第 3 行第 10 列、字符数 45（`step11-24-multicaret-preview.png`～`step11-26-multicaret-typed.png`）。
- [x] Ctrl+Z 一次恢复三行原文与 3 个光标位置（`step11-27-multicaret-undo.png`；磁盘文件保持原文）。
- [x] 多光标状态下 `Ctrl+Shift+P` 打开命令面板并输入「加粗」显示「粗体」；Esc 关闭后 3 个光标仍保留（`step11-30-multicaret-rearmed.png`～`step11-32-palette-esc-cursors.png`）。
- [x] 重新打开命令面板执行「加粗」：按收敛规则折叠为主光标（第 3 行第 8 列），随后输入「粗」仅在主光标处写入 `**粗**`，未复制到其余行（`step11-33-bold-executed.png`、`step11-34-bold-primary-typed.png`）；Ctrl+Z 恢复（`step11-35-bold-undo.png`）。未崩溃、未写坏文档。
- [ ] 物理微软拼音候选窗跟随主光标与连续上屏（见下方人工确认清单）。

### 5. 重启会话与快捷键

- [x] `WM_CLOSE` 正常关闭后无文件参数重新启动：会话恢复到 4 个 tab（首页、实现记录、设计 规范、多光标），侧栏仍处于第 5 面板「反向链接」，未拒载 session（`step11-38-relaunch-session.png`）。
- [x] 重启后 Ctrl+Click 首页「安装」链接仍打开 `设计 规范.md` 并定位第 23 行第 1 列（`step11-45-ctrlclick-alert-link.png`）；`Ctrl+Shift+P` 打开命令面板正常并显示过滤输入（`step11-46-relaunch-palette.png`）。
- [x] 测后已退出实例，按测前备份恢复 `%APPDATA%\YaMD`（config/keybindings/session 哈希与测前一致）及 `final-suite` 原始三个文件；走查期间临时创建的 `多光标.md`、`测试反链.md` 已移除。

## 微软拼音/人工目视确认清单（自动化不可替代）

- [ ] 微软拼音真实候选窗上屏：`[[` 查询、`/` 斜杆查询、命令面板查询、正文多光标同时上屏；候选窗位置与主光标关系、拼音串不内联到各光标、撤销合并符合预期。（本步仅用 `WM_CHAR` 提交已上屏中文，候选窗本身未验证。）
- [ ] 源码模式 Alt 拖动/输入完整回归（Step 02 `wf-multicaret-manual.md` d 组）+ 次级流程 e 组（Ctrl+Click、图片放大、偏好设置、切 tab、Esc/点击折叠）。
- [ ] Step 06 `wf-backlinks-manual.md` 第 1–9 项（含删除源文件提示、空态中文、窄屏 overlay、5000 截断提示）。
- [x] Step 08 `wf-slash-manual.md` 第 1–8 项（含 5 种提示块颜色/标题/图标、图表交互画布入口、鼠标点第 2/3 行、撤销两步）——2027-01-02 已完成，详见 `wf-slash-manual.md`；真实微软拼音物理候选窗仍见上方第 74 行待人工确认。
- [ ] Step 09/10 `wf-palette-manual.md` a–f 六项（含隐藏导出格式、只读禁用、改键还原与配置哈希一致、模态互斥）。

> 说明：本步已用真实 Release 窗口 + Win32 消息完成联合流程实测并修复反链中文摘要缺陷；物理微软拼音候选窗与其余人工目视项仍保持未勾选，后续由用户在真实桌面与微软拼音下补填。自动化测试已覆盖的等效逻辑见 `tests/suite_caret.c`、`suite_links.c`、`suite_backlinks.c`、`suite_slash.c`、`suite_palette.c` 与 `docs/verification/fr-tc-traceability.md`。
