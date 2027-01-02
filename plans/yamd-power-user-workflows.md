# YaMD 重度用户工作流与文档库治理开发计划（Power-User Workflows）

plan-format: 1
status: PLANNED
workflow-mode: direct-local-commit
created: 2027-01-02
depends-on: `plans/yamd-editor-workflow-features.md`（以下简称《工作流计划》）全部 11 步 `[x]` 后启动
execution-unit: 本文件按用户要求把同批需求集中在一个总计划中；内含三个**各自独立验收、顺序执行**的阶段子计划（Stage A 10 步、Stage B 11 步、Stage C 12 步，共 33 个执行步骤），不得把三个阶段合并为一个提交或一次批量交付。

## Objective

在《工作流计划》（多选区、反向链接索引、大纲重排、斜杆菜单、命令面板）完成后，为 YaMD 增加重度 Markdown 使用者真正需要的后续能力：跨文件安全替换与链接重构、文档库健康治理、模板/片段与输入补全、分屏与长文章节导航、TeX 宏、Front Matter 属性与跨文件任务视图、差异/三方合并以及多文档汇编导出。

本计划不改变 `.md` 作为唯一权威数据的定位：不在用户工作区建立私有数据库，不引入 Docker、不引入云端账号、不在未显式触发时联网，不用“重构”之名重写已有编辑器事务模型。

## Feature Coverage Matrix（需求 → 步骤对照）

以下覆盖 2027-01-02 需求讨论中的全部建议项；标注“后续候选”的条目记录进入条件，不占本三阶段执行步骤。

| 需求项 | 对应步骤 | FR 编号 | 阶段 |
|---|---|---|---|
| 工作区替换（正则、路径过滤、大小写/全词、diff 预览、取消/失败清单/恢复） | A01、A02、A03 | FR-PWR-001 | A |
| 文件重命名/移动自动更新所有引用链接；不更新时给出断链影响 | A04 | FR-PWR-002 | A |
| 标题重命名同步更新 `#anchor` | A05 | FR-PWR-003 | A |
| 断链、标题锚点、图片/附件失效检查；重复标题歧义链接 | A08、A09 | FR-PWR-006 | A |
| 孤立文档、未使用本地图片检查（不默认删除文件） | A08、A09 | FR-PWR-006 | A |
| 未链接提及（unlinked mentions）识别与确认转换 | A10 | FR-PWR-007 | A |
| 图片/链接路径、标题锚点、脚注 ID、引用式链接 ID、双链目标自动补全 | A07 | FR-PWR-005 | A |
| 选中文字粘贴 URL 生成链接；复制指向标题的链接 | A06 | FR-PWR-004 | A |
| 行内链接与引用式链接互转；清理未使用链接定义 | A06 | FR-PWR-004 | A |
| 搜索排除目录/只搜标题或正文或代码/保存搜索条件 | A01、A03 | FR-PWR-001 | A |
| 模板（普通 `.md`）、变量与 `$1`/`$0` 停靠点；每日笔记/会议/读书笔记/技术设计内置模板 | B01、B03 | FR-PWR-008 | B |
| 片段插入与包裹选区 | B02 | FR-PWR-009 | B |
| 自定义模板/片段加入斜杆菜单与命令面板 | B04 | FR-PWR-010 | B |
| 标题、代码块、Front Matter 折叠 | B05a、B05b | FR-PWR-011 | B |
| 章节提升/聚焦（临时只显示当前章节）与专注模式区分 | B06 | FR-PWR-012 | B |
| 左右/上下分屏、同一文档两个视图、独立滚动与选区、打开到另一侧 | B07a、B07b | FR-PWR-013 | B |
| 分屏可选同步滚动（默认关闭）与跨窗格导航 | B08 | FR-PWR-014 | B |
| 标签页固定与防误关、会话恢复 | B09 | FR-PWR-015 | B |
| 用户自定义 TeX 宏，支持用户级与工作区级共享 | C11、C12 | FR-PWR-016 | C |
| Markdown Lint 规则集与 Health 面板 `Lint` 子页签 | C01 | FR-PWR-017 | C |
| Markdown 安全格式化（语义不变守卫、format-on-save 默认关）与表格列对齐/排序/空白清理 | C02、C03 | FR-PWR-018 | C |
| CSV/TSV 与 Markdown 表格互转、粘贴预览与导出 | C04 | FR-PWR-019 | C |
| Front Matter 属性表单编辑、属性筛选与保存视图（不破坏复杂 YAML） | C05、C06 | FR-PWR-020 | C |
| 跨文件任务汇总、按文件/目录/标签/文本过滤、勾选回写源文档并可撤销 | C07 | FR-PWR-021 | C |
| 与磁盘/快照/Git HEAD 比较；外部修改冲突逐块三方合并 | C08、C09 | FR-PWR-022 | C |
| 多文档书稿/文档集汇编导出 PDF/ePub/DOCX/Markdown；跨文档链接、图片、脚注与标题编号 | C10 | FR-PWR-023 | C |
| 学术 CSL 引文、图表/公式交叉引用扩展 | 后续候选（见 Non-Goals & Later Backlog） | — | — |
| 知识图谱大屏、内置 AI、继续扩张语法家族 | 明确暂缓（同上） | — | — |

## Constraints & Guardrails

### 工程与架构硬约束

1. **先读项目文档**：执行任何步骤前读 `README.md`、`docs/01-product-scope.md`、`docs/02-feature-matrix.md`、`docs/03-interaction-layout.md` 相关章节、`docs/04-architecture.md`（分层、线程、内存、文件系统）和本计划全文。仓库当前没有 `CLAUDE.md` 或 `AGENTS.md`（已于 2027-01-02 核实）；若执行时已新增，一并先读。
2. **纯逻辑可测**：正则、diff、链接定位、替换批次、CSV、Front Matter 属性、Lint/格式化、TeX 宏展开、三方合并、汇编等核心算法放在 `src/service/` 或 `src/core/`，不得调用 CUI 或依赖窗口句柄。`src/core/` 不得反向依赖 `src/service/`；跨 core/service 的链接或宏逻辑放在 `src/service/` 并只通过公开头文件消费 `core` 类型。
3. **复用现有原语，不重造**：
   - 正则用 `src/service/search.h` 中的 `yamd_regex_compile` / `yamd_regex_find` / `yamd_regex_expand_at`（实现位于 `src/service/regex.c`，线性时间、非回溯），不引入第二套正则引擎。
   - 文件原子写入与可替换文件系统接口用 `src/service/file.h` 的 `yamd_fs_active()`（`read_file` / `write_temp` / `replace` / `discard` / `stat_file`），测试通过 `yamd_fs_set()` 注入内存文件系统。
   - 编码转换用 `src/core/encoding.h` 的 `yamd_encoding_decode` / `yamd_encoding_encode`；编码探测顺序与 `file.c` 保持一致：UTF-8（去 BOM）→ GB18030 → Big5 → Shift_JIS，全程严格转换、禁止替换字符兜底。
   - SHA-256 用 `src/service/sha256.h` 的 `yamd_sha256_hex`。
   - 文档编辑只走 `yamd_doc_begin_transaction` / `yamd_doc_replace` / `yamd_doc_insert` / `yamd_doc_delete` / `yamd_doc_end_transaction`；不直接改写 `doc->text`。
   - 跨保存版本快照复用 `src/service/version_history.h`；外部修改哈希/身份检查复用 `file.h` 的 `yamd_file_check_external` 与 `yamd_doc_identity`。
4. **安全批处理**：任何跨文件写入必须满足“先算后写”：先生成不可变预览（目标文件、原始字节 SHA-256、替换 span、前后文本），应用时逐文件复核哈希再原子写；失败即逆序回滚已写文件，且回滚同样校验“当前哈希仍等于本步写入后的哈希”，绝不覆盖回滚期间被外部程序改过的文件。跨文件写不宣称物理上的一次 ACID 事务，计划与 UI 文案都必须如实表述为“原子单文件写入 + 失败补偿回滚 + 批次撤销记录”。
5. **网络边界**：链接健康检查、未链接提及、任务汇总、属性筛选、宏展开全部离线运行。`http://`、`https://`、`mailto:` 等外部 URL 永不进入自动可达性探测；Git 比较只运行本地 `git show` 读取对象库，禁止 `git fetch` / `git pull` / `git push`。
6. **命令与国际化**：新增用户命令登记到 `src/core/cmd.h` 枚举尾部和 `src/core/cmd.c` 命令表，菜单标签与错误/状态文案用英文源串作为 key 走 `YAMD_T()` / `YAMD_TE()`（`src/service/i18n.h`）。简体中文翻译写入 `src/service/i18n_zh.inc`（由 `i18n.c` 的 `k_zh_pairs` 引入），**必须保持按 `src` 字节序升序排列**，新增英文源串同步补进该表并跑既有 i18n 测试；不需要创建 `resources/i18n/`（该目录不存在）。不得用 `system()` 拼接用户输入执行命令。
7. **文档与追踪**：本计划新增功能行使用 `FR-PWR-001`…`FR-PWR-023`（2027-01-02 已核实未占用），里程碑列写 `EXT-A`、`EXT-B` 或 `EXT-C`，优先级 `P2`，在对应步骤测试通过后把对标列从 `○` 更新为与实现相符的 `●` 或 `◐`（未完整覆盖范围必须 `◐` 并在设计要点写清剩余边界，禁止虚报 `●`）。测试用例函数体或注册行必须写出对应 `FR-PWR-xxx`，描述包含清晰中文关键词。

### Git 与文件安全护栏（针对 2027-01-02 实测工作区状态）

- 2027-01-02 实测：仓库在 `main` 分支，远端为 SSH `git@github.com:komos727/YaMD.git`；未安装 GitHub CLI `gh`；工作区已有用户未提交改动和未跟踪项（例如 `.gitignore` 修改、`.screenshots/`、`docs/handoff-*.md`、`plans/`、`realtest/` 等）。`plans/` 当前整体未被 Git 跟踪。
- 本计划采用 **direct-local-commit**：不建远端 PR、不推送、不打发布 tag、不改远端设置。每个步骤结束时在本分支形成一个只包含本步文件的本地提交（提交信息形如 `feat(ws): ...`、`test(ws): ...` 或与仓库现有 Conventional Commits 风格一致）。
- **严禁**执行：`git add -A`、`git add .`、`git commit -a`、`git reset --hard`、`git checkout .`、`git clean`、`git stash`（未经用户明确要求）、`git push`、`git tag`、修改 git user.name/email 配置。
- 每步开始前：
  1. 记录 `git status --porcelain=v1` 与 `git diff --cached --name-only` 到 `build/verify/step-<ID>-baseline.txt`。
  2. 若暂存区非空，停止并请用户处理已有暂存内容，不得代为 unstage 或混入提交。
  3. 运行基线测试（见下）确认无回归后才进入红测阶段；若用户未提交改动恰好改动了本步要改的文件，先读 `git diff -- <file>`，在保留这些改动的前提下叠加工作，不得 `git restore` 掉它们。
- 每步提交：只对明确列出的本步文件逐个 `git add -- <path>`，随后检查 `git diff --cached --name-only` 与预期完全一致，再执行 `git commit -m "<message>"`。计划文件本身及用户原有未跟踪文件默认不提交，除非用户另行指示。
- 回滚：
  - 提交前失败：只对 `git diff --name-only` 中属于本步且**不是用户预先脏改**的文件执行 `git restore --source=HEAD -- <精确路径列表>`；本步新建文件用 PowerShell `Remove-Item -LiteralPath '<精确完整路径>'` 逐个删除（删前核对绝对路径位于 `D:\projects\YaMD\` 或当前仓库根内且确为本步创建）。若文件原本已有用户未提交改动，回滚时只能手工逆向撤销本步 hunk（用 `git diff` 对照），严禁整文件 restore 覆盖用户改动。
  - 提交后失败：执行 `git revert --no-edit <本步 commit SHA>` 生成反向提交，保留历史。

## Prerequisites

开始前逐项打勾；任一不满足不得进入 A01。

- [ ] 《工作流计划》`plans/yamd-editor-workflow-features.md` 的 Progress Log 中 Step 01–11 全部为 `[x]`；若其中有 `[SKIP]`，必须确认被跳过项不含多选区（Step 01–03）、反向链接/标题锚点索引（Step 04–05）、斜杆菜单（Step 08–09）或命令面板（Step 10–11），否则先补齐或另经用户批准改写本计划相关步骤。
- [ ] 已核实《工作流计划》执行后实际存在的模块接口并记录在本文件 Review Log：重点读 `src/core/doc.h`（多选区 API 与 `yamd_doc_selection` 兼容语义）、`src/service/link_index.h`（反向链接查询、标题 slug/锚点计算、索引刷新接口）、斜杆菜单条目来源（静态/动态）和命令面板入口（`src/shell/shell.c`（`build_command_palette`） 或实际承载文件）。若《工作流计划》执行时改用了不同文件名/函数名，在本计划 Review Log 写一张“计划名 → 实际符号”映射表，后续步骤以该表为准，**禁止凭猜测调用不存在的函数**。
- [ ] 用户已审阅当前未提交改动；暂存区为空；基线状态已保存（Windows PowerShell，在仓库根执行）：

```powershell
New-Item -ItemType Directory -Force build\verify | Out-Null
git status --porcelain=v1 | Out-File -Encoding utf8 build\verify\program-baseline-status.txt
git diff --cached --name-only
```
- [ ] 基线构建与测试通过（Windows PowerShell，于仓库根执行）：

```powershell
cmake --build build --target yamd_tests
.\build\bin\yamd_tests.exe --max-level 3
ctest --test-dir build --output-on-failure
```

若基线本身存在失败，先把失败测试 ID 与原因记入 Review Log 并请用户决定是修基线还是带已知基线继续；未记录前不得把新失败归因于“原本就失败”。Linux/macOS 下将测试程序路径换为 `./build/bin/yamd_tests`。

## Design Decisions

以下为已作出的架构决策。执行者发现**事实性错误**（文件/符号不存在且无法由前置计划映射解释）时在 Review Log 记录并调整；不得仅因个人偏好重新争论已定方案。

### D1. 复用现有正则与线性索引，不在每帧主线程全库扫描
A01 的工作区搜索在工作线程执行，UI 线程只接收不可变快照；取消用原子 `volatile`/`_Atomic` 标志按文件和每 N 个匹配轮询。链接索引、标题锚点和任务/属性索引共享同一“文件代际（path + mtime/size + SHA-256）”缓存；`file_watch`（现有文件监听）或文档 revision 变化只标脏受影响文件，后台防抖重建，禁止每次击键同步遍历整个目录。目录遍历排除 `.git/`、`.svn/`、`.hg/` 及隐藏配置目录；符号链接/目录联接默认不跟随进入循环，记录已访问真实目录身份防环。

### D2. 搜索匹配位置基于“解码后的 UTF-8 全文”，写回时保留编码、BOM 与换行
现有 `src/service/search.c` 只逐行做 ASCII 折叠字面匹配，且结果只给 `line`、行内 `offset` 与截断片段，不足以支撑跨行正则替换或无损批量回写。A01 新增 `src/service/ws_search.h/.c`，对文件原始字节解码成 UTF-8 后做全文匹配（字面匹配保持行级快路径，正则允许跨行 `[\s\S]` 等模式），每个匹配记录 UTF-8 字节区间 `[start, end)`、行列号、是否代码区/标题区。为每个文件保存 `{encoding, bom, dominant_eol}` 元数据；写回时从 UTF-8 严格编码回原编码并恢复原 BOM。CRLF 文件的换行字节不因跨行匹配或替换被无意统一改成 LF（跨行字面匹配把查询中的 `\n` 同时兼容 `\r\n`，正则替换尊重替换串显式换行）。

### D3. 开放标签页、脏缓冲与关闭文件采用三种明确写策略
跨文件替换、链接联动、任务回写统一使用 A02 的批次引擎：
- **已打开且磁盘干净（`!modified`）**：在对应 `yamd_doc` 上用一次事务替换并走 `yamd_file_save()`；若 `yamd_file_save` 因外部修改拒绝，则跳过该文件并回滚，绝不自动调用 `yamd_file_save_overwrite`。
- **已打开且有未保存修改（`modified`）**：默认应用到内存缓冲并保持 `modified=true`、不落盘；预览列表明确标注“仅改内存缓冲，保存后生效”。用户可在预览弹窗单独勾选“同时保存这些已修改文件”（仍走身份校验，不强制覆盖）。
- **未打开（磁盘文件）**：读取原始字节→解码→计算替换后 UTF-8→编码并恢复 BOM→通过 `yamd_fs_active()` 的 `write_temp` + `replace` 原子替换；写前 SHA-256 必须等于预览哈希。
批次撤销记录（内存中，最多保留最近 20 批、总前镜像不超过 128 MiB）保存每个文件的前文本/前原始哈希及打开状态；执行“撤销上次批量修改”命令可跨批次恢复磁盘与打开缓冲。单文件内产生的多次 `yamd_doc_replace` 包在一个 `yamd_doc_begin/end_transaction` 内，保证打开文档自身 `Ctrl+Z` 也符合用户直觉。

### D4. 链接目标定位必须扫描真实源码 span，绝不把解码后的 URL 直接全局替换
AST 节点的 `url` 是解析后的字符串，不等于源码中的字节范围；`[label](a%20b.md "标题")` 的 URL、显示文本和 title 各不相同。A04 建立统一的链接目的地定位器（`service/link_rewrite.h/.c`）：直接链接在 `YAMD_MD_LINK` / `YAMD_MD_IMAGE` 节点的 `[start, end)` 内用平衡括号与转义感知扫描定位 `<...>` 或裸目的地字节区间（复用/对齐 `md_internal.h` 中 `md_scan_destination` 的语法规则，若其可见性不足则在本模块实现等价纯扫描器，不改解析器行为）；引用式链接/图片定位到对应 link reference definition 行（`[label]: dest "title"`）的目的地区间，改一处定义即更新所有引用它的节点，除非用户只对单个引用选择“解引用并单独改链接”。Wiki 链接更新 `[[target#anchor|alias]]` 中 `|` 前的 target 部分，保留 alias。HTML `<img src>` 可复用 `yamd_image_collect_refs` 已给出的精确 `start/end`；普通 HTML `<a href>` 不在 V1 自动改写范围内，在报告里列为“未处理 HTML 链接”而不误改。

### D5. 文件改名联动整合现有图片引用更新与链接索引，且避免二次改写
当前 `yamd_app_fs_operation`（`src/shell/app.c` 约 1387 行起）在 `YAMD_FSOP_RENAME` 成功只调用 `yamd_app_update_image_refs(old,new)` 更新**已打开标签页**中的图片引用（约 4574 行；`yamd_image_collect_refs` 还不收集引用式图片）。A04 把“移动/改名 + 所有受影响工作区 `.md` 链接与图片目标更新”收进一个协调器：
1. 在 `yamd_fileops_rename` 之前先算出目标相对路径形式（相对 `./`、绝对相对工作区路径、保留原链接是否 `./` 风格）与受影响引用预览。
2. 先移动文件，再对关闭文件原子写、对打开文件事务编辑；若链接写回中途失败，逆序恢复已改文档/文件，并用 `yamd_fileops_rename` 逆向移回文件；任一步补偿失败都把完整清单写进错误弹窗与日志，禁止静默留下半改状态。
3. 替换 `app.c` 重命名成功分支中单独调用 `yamd_app_update_image_refs` 的旧行为（保留该公开函数本身供既有测试/调用兼容）；`YAMD_FSOP_UNDO` 路径同样经由协调器或批次撤销记录恢复链接改动。文件夹重命名按目录前缀映射所有被移动的 `.md` 目标与资源路径。
4. 默认设置 `link_update_on_rename` 开启；关闭该设置或用户在确认框选“仅移动不更新链接”时，执行前显示“将产生/保留 N 条断链引用”的精确计数，执行后写入批次结果。

### D6. 标题锚点 slug 只有一处真源；锚点改名走显式命令而非拦截每次击键
slug 规则必须直接调用前置计划 `link_index` 暴露的锚点/slug 函数（若未导出，在 A05 把内部静态 slug 函数原样提取为非静态函数并在 `link_index.h` 声明，保持行为逐字节不变）。标题 slug 冲突按索引既有的 `-1`、`-2` 序号规则计算。自动同步不在每次键盘输入时触发（边打字边改全库链接会产生大量半词锚点和撤销碎片）；提供显式命令“重命名当前章节并更新链接…”以及可选提示：当检测到带外部入站 `#anchor` 链接的标题在编辑会话中被改动且当前无其他模态框时，状态栏出现非模态按钮“同步 N 个锚点链接”，用户点击才预览并应用。

### D7. 模板与片段都是普通 `.md` 文件；变量语法限定在展开阶段
- 全局模板目录：`<config dir>/templates/*.md`；片段目录：`<config dir>/snippets/*.md`；均通过菜单“打开模板文件夹/片段文件夹”显式创建。不在用户工作区自动写入隐藏目录。
- 工作区共享：用户在设置中可额外指定一个工作区内普通文件夹（如 `templates/`）作为附加模板来源，文件名冲突时按“工作区模板 > 用户模板 > 内置模板”优先级并显示来源标签。
- 内置模板：每日笔记（Daily Note）、会议记录、读书笔记、技术设计文档、通用笔记。内置模板以 C 字符串常量编译进程序（或 `resources/` 资源随包分发，优先常量避免安装路径问题），首次打开模板管理器即可用，不依赖网络。
- 变量只在插入/新建展开阶段识别：`${title}`、`${date}`（默认 `YYYY-MM-DD`）、`${date:格式}`（支持 `YYYY`、`MM`、`DD`、`HH`、`mm`、`ss` 字面替换）、`${time}`、`${clipboard}`（读取文本剪贴板长度上限 1 MiB）、`${workspace}`、`${filename}`。未知 `${...}` 原样保留并给提示，不抛错中断。
- 停靠点语法（唯一口径，共三种写法）：
  1. `${1:默认文本}` … `${9:默认文本}`：有序停靠点，插入后默认文本处于选中态；默认文本内允许普通转义与 `\}`，不允许嵌套 `${...}`（嵌套按字面文本保留并给出提示）。
  2. `${1}` … `${9}`：无默认文本的纯插入点（等价简写 `$1`…`$9` 也支持，二者完全等价）；多个相同编号共享一次输入同步。
  3. `${0}`（或 `$0`）：最终光标落点；省略时默认落在最后一个编号停靠点之后（无停靠点则落在正文末尾）。
  `\$` 表示字面 `$`，其他 `$` 开头且不符合上述精确形式的文本原样保留。B02 利用前置计划的多选区 API 把同一编号的所有停靠点注册为次级选区，用户输入一次即同步修改所有同编号占位符，Tab 切到下一编号，Shift+Tab 回到上一编号，最后落到 `${0}` 后清空次级选区并结束停靠会话。

### D8. 斜杆菜单与命令面板通过“动态条目提供者”接入模板/片段，不污染静态命令枚举
`yamd_cmd_table` 是编译期静态枚举表，不适合为每个用户模板分配 `YAMD_CMD_*` 枚举值。B04 在斜杆菜单和命令面板各增加一个动态提供者接口：提供者返回 `{provider_id, local_id, label, hint, icon_or_kind, userdata_token}` 列表；UI 选中后把 `(provider_id, local_id)` 交回应用层路由（斜杆执行插入片段/模板展开；命令面板执行“从模板新建”或“在光标处插入模板/片段”）。静态条目与动态条目合并、去重、按同一 fuzzy 分数排序；菜单 `checked/avail` 对动态项给安全默认。不提供“任意模板里写 shell 命令然后执行”的能力。

### D9. 折叠与章节聚焦只改显示映射，不改 `doc->text`；V1 限定渲染模式
渲染模式的顶层块由 `yamd_lazy_doc`（`src/core/lazy.h`）按块维护 `tops/advance/boxes`（见 `lazy.c` 约 590–635 行）。B05 在 lazy 层增加 `hidden` 掩码：被隐藏的顶层块 `advance` 记 0、不排版/不绘制、命中测试跳过；标题折叠保留该标题块本身，隐藏其下属于该章节的其他顶层块。代码块折叠与 Front Matter 折叠是块内折叠：在布局块绘制时传入折叠标记，把正文区替换为一条固定高度的摘要行（显示行数或 YAML 键数量），源码完全不动。
- 源码模式（`editor_view.h` 明确采用等行高、按行号算术定位、不换行）V1 不做行隐藏；切换到源码模式时保留折叠状态但暂时不生效并给一次状态栏提示，回到渲染模式自动恢复。折叠状态不写入磁盘会话的跨版本强约束，仅按文档会话内记忆（键为标题路径哈希/块源哈希而非绝对行号，上方插行时折叠尽量跟随正确章节）。
- B06 章节聚焦使用独立的 `focus_heading` 过滤器，与手动折叠集合分开存储：聚焦时隐藏焦点章节之外的所有顶层块（显示顶部面包屑/状态栏胶囊“正在聚焦：<标题> · 退出”），退出聚焦后恢复此前的手动折叠状态，不强行全部展开。专注模式（F8，淡化非当前块）是另一正交视觉状态，可与章节聚焦叠加，互不覆盖快捷键与字段。

### D10. 分屏采用“焦点窗格独占 `app->doc` + 非焦点窗格只读渲染视图”的焦点切换交换模型
代码现状：`app->doc` 是当前活动文档本体，切换标签时 `yamd_app_select_tab`（`app.c` 约 688 行）把 `app->doc` 与槽位 `tabs[i].doc` 整体交换；`shell.c` 中 `app->doc` / `shell->view` 被引用数百次，还有单个 `canvas_id`（`"editor"`）与单个 `shell->view` / `shell->editor`。若强行同时让两套输入路由分别直接改 `app->doc` 与 `tabs[i].doc`，会造成命令、撤销、弹窗、IME 与状态栏大面积错位。
因此采用以下可渐进接入的模型：
- 分屏容器在侧边栏 split 的第二格内部再嵌套一个 `cui_split`（`cui_split_opts.vertical` 为 1 时上下排布，0 时左右排布；以 `cui.h` 字段语义实测为准），两个窗格 ID 固定为 `"editor-pane-a"`、`"editor-pane-b"`。
- **键盘焦点所在的窗格**始终绑定主 `shell->view` / `shell->editor` / `app->doc` / `shell->canvas_id` 与现有全部命令路径，完整可编辑。
- **非焦点窗格**用独立的副 `yamd_doc_view` 和副 `yamd_editor_view` 渲染其目标 `yamd_doc`（来自另一非活动 tab 槽位，或与焦点窗格同一文档的 `&app->doc`）。非焦点窗格可滚轮滚动、显示独立选区/光标外观、点击链接跳转；用户点击其正文或在其中输入字符的第一时间，先执行“焦点转移事务”：
  1. 把当前 `app->doc.caret/anchor` 与主视图滚动位置保存到旧焦点窗格状态；
  2. 若新焦点窗格的 `tab_id` 不是当前 `active_tab` 对应的 tab，调用现有 `yamd_app_select_tab` 切到该 tab（保证任何时刻最多只有一份文档驻留 `app->doc`）；
  3. 若两窗格指向同一 `tab_id`（同文档双视图），不交换文档，仅把目标窗格保存的 caret/anchor 恢复到 `app->doc`；
  4. 将副视图的滚动位置同步给新主视图、调用 `yamd_doc_view_invalidate`（或既有重绑定接口）、更新 `shell->canvas_id` 指向新焦点窗格画布。
- 当主文档因“标签栏点选另一个标签”变化时：若该 tab 已在另一窗格显示，则直接转移焦点到那个窗格而不是把两个窗格指成同一 tab（用户显式执行“左右显示同一文档”除外）；否则替换当前焦点窗格的 `tab_id`，非焦点窗格保持原 `tab_id`。
- 关闭标签时：若关闭的是非焦点窗格独占的 tab，关闭该窗格并保留另一个窗格为单栏全宽；若两窗格同 tab，关闭该 tab 并退出分屏。拖动标签移动索引时各窗格存的是稳定的 `tab_id`（见 `yamd_app_tab.id`），渲染前再把 `tab_id` 解析为当前数组下标，索引失效立即降级单栏。
- 同文档双视图的两边滚屏与光标互不干扰：非焦点视图用副 `yamd_doc_view` 自己的 `scroll_y` 与绘制选区参数（绘制副视图前临时传入窗格保存的 caret/selection 到 `yamd_doc_view` 字段，画完不影响 `doc`），焦点切换时保存/恢复。

### D11. 会话格式版本单向递增：v3 加双窗格，v4 加固定标签
`src/service/session.h/.c` 当前版本 2（含 v1 兼容读取），每个 tab 固定 32 字节尾部 + 路径。B07a 升级写入版本为 3（112B header，精确字段偏移见 B07a，运行时 `tab_id` 序列化为 tab 数组下标；tab 记录尾部保留区在 v3 写 0），读取支持 v1/v2/v3。B09 升级写入版本为 4（header 保持 112B），在 tab 记录偏移 20 的原保留 `uint32` 写 `tab_flags`（bit0 = pinned，其余 bit 写 0 且读取忽略）；读取器兼容 v1(24B header)/v2(64B header)/v3(112B)/v4(112B)。pinned 属于 tab 而非窗格。所有新增整数读取前检查记录长度与下标 `< tab_count`，截断/越界文件按既有契约安全降级或返回“无会话”而不是越界访问。

### D12. TeX 宏展开走纯函数参数传递，不用全局可变宏表
`yamd_math_parse`（`src/core/math.c`）目前没有 `\newcommand` 支持，被 `layout.c`（两处）与 `md_html.c` 调用。C11 新增 `core/math_macro.h/.c`（纯字符串宏表与展开器，不依赖 service），导出 `yamd_tex_macros_*`（解析文件文本、合并表、释放、展开、生成规范化定义文本）以及 `yamd_math_parse_with_macros(const char *tex, size_t len, const struct yamd_tex_macros *macros, char **error)`；原 `yamd_math_parse` 变为传 `NULL` 宏表的薄包装，函数体内递归调用统一走内部 `math_parse_impl`，保证既有测试与默认行为不变。
- 在 `yamd_layout_options` 与 `yamd_md_options`（后者供 `md_html.c` 从 `doc` 的 options 读取）各增加一个前向声明类型指针 `const struct yamd_tex_macros *tex_macros` 可选字段，默认初始化函数置 `NULL`；layout 与 HTML 渲染公式时透传给 `yamd_math_parse_with_macros`。宏表由应用层 `app->tex_macros` 唯一持有，`yamd_doc_view` 与 `yamd_export_options` 只存非拥有指针；应用层在启动、切工作区、宏文件保存或 `Reload TeX Macros` 时重读 `<config>/tex-macros.tex` 与 `<workspace>/tex-macros.tex`（工作区层可覆盖用户层自定义宏，覆盖顺序见 C11），先把所有消费者指针切到新表再释放旧表。
- 支持的定义指令仅 `\newcommand`、`\renewcommand`、`\providecommand`（可选 `[n]` 参数数，0–4；参数用 `#1`…`#4`；不支持 `[default]` 可选参数默认值），不支持任意 TeX `\def`、条件求值或文件读写。任何层任何指令都不能覆盖内核内置命令；同层内遵循标准 `newcommand`（不覆盖已存在名）、`renewcommand`（只重定义已存在用户宏）、`providecommand`（不存在才定义）语义，工作区层对同名用户层自定义宏允许覆盖（C11 测试固定）。展开上限：嵌套深度 32、输出 64 KiB、总替换步数 100000；超限回退原始公式解析不死循环。单个宏文件上限 64 KiB，超过拒载并提示。
- 范围诚实：宏用于编辑器公式渲染（`layout.c`）和 HTML 导出（`md_html.c`）；当前 PDF walker 不绘制公式，不宣称让 PDF 获得公式宏排版。LaTeX 导出由 `export_latex.c` 在 `\begin{document}` 之前插入规范化后的非内置用户宏定义（`emit_definitions` 生成，默认开启，可用 `latex_include_tex_macros=0` 关闭），正文保留宏调用文本；不使用 `head_extra`。由 Stage C 收尾门禁同步 `docs/01-product-scope.md` 把“自定义公式宏”从非目标移除并写明上述子集边界。

### D13. Front Matter 编辑只做保守 YAML 子集，复杂结构按不透明字节段保留
现有 `doc->front_matter` 保存原始字符串，`yamd_doc_front_matter_get` 是轻量行解析，不足以安全改写复杂 YAML。项目不引入 libyaml（会破坏注释、引号风格与键顺序，增大依赖面）。C05 自建行级保守模型：
- 只识别文档开头第一行 `---`（精确允许行尾空格）到闭合 `---` 或 `...` 之间的 Front Matter。
- 顶层 `key: value`（`key` 为简单字母/数字/`_`/`-`）支持四种可表单编辑形态：未加引号或单/双引号标量、布尔/数字、行内字符串数组 `[a, "b,c"]`、紧随其后的 `  - item` 块字符串列表。写回时只替换该 key 的行范围，其余行（包括注释、空行、未识别键、键顺序）原字节保留；新增 key 插入闭合 `---` 前。
- 遇到嵌套映射（值缩进且非 `- `）、块标量 `|`/`>`、锚点/别名 `&`/`*`、多行未闭合引号、制表符缩进、重复键时，该 key 标为 `opaque`：表单只读展示原文片段，拒绝通过表单覆盖（引导用户进入源码模式手改）；删除该 key 也不提供按钮。这样保证“编辑 tags 绝不毁坏相邻 complex YAML”。

### D14. Lint/格式化以“语义指纹等价”为硬门禁，默认不随保存自动运行
C01 的规则只做只读诊断与可逐项撤销的 Quick Fix；C02 的安全格式化修改源码文本（调用 `yamd_doc_replace`），包括表格对齐、列表标记/缩进整理、标题前后空行、引用定义块排序与未使用项处理（未使用清理默认关闭）、脚注定义块按引用首次出现顺序排序（**不重命名脚注 label**）。每次格式化在提交事务前：
1. 用与编辑器一致的 Typora Markdown 选项分别解析原文和格式化后文本（完整展开 inlines，关闭 defer），生成规范化语义树序列化（忽略 `start/end` 等源码字节位置、行尾空白节点？不忽略真实 TEXT 空白变化，只忽略 HTML 无影响的块间纯空行间隔；列表 marker 差异映射为同一无序容器；标题 setext/ATX 风格规范化后比较 heading level 与可见 inline 序列；代码块保留 literal 逐字节比较；表格比较单元格文本与对齐标志）。
2. 每次格式化以块/规则阶段为单位应用并比较 `yamd_md_semantic_equal`（C01 建立的精确规范序列化字节比较，非仅哈希），被该守卫判定为不等价的块/规则阶段跳过并记入 skipped 统计；全部阶段结束后再做一次全文 `yamd_md_semantic_equal(input, final)` 双保险，若全文不等价则整个文件放弃格式化（返回未改变）并报告触发的规则。
设置项 `format_on_save` 默认 `false`；用户手动运行“格式化 Markdown（安全检查）”或显式开启保存时格式化。永不格式化源码模式未解析完的不完整容器到语义改变（门禁会自动拦截）。

### D15. 三方合并用本地 base 快照 + 行级 diff3；Git HEAD 通过无 shell argv 执行
- `yamd_doc` 只存原始字节哈希/mtime 等身份，不保存 base 全文；C08/C09 在 app 的标签槽位元数据（`yamd_app_tab` 或并行映射，按 tab id 关联）保存上次干净打开/保存成功时的 UTF-8 base 文本（单文档上限 16 MiB，超出则不启用三方合并并说明原因，可退回两方 diff）。每次 `yamd_file_reload`、干净保存成功或用户选择“重新载入磁盘版本”时刷新该 base。
- 三方合并纯模块 `service/diff3.h/.c` 以 base、ours（编辑器当前缓冲）、theirs（磁盘最新）做行级 diff，两端非重叠修改自动合并，同一区域双方都改且结果不同则生成 conflict hunk，由用户在 C09 逐块选 ours/theirs/both 或编辑合并文本。应用合并结果只写入 `yamd_doc`（一个事务，保持 `modified=true`），**不自动覆盖磁盘**；用户检查后按保存键落盘。
- Git HEAD 对比新增 `yamd_process_capture_argv`（在现有 `src/service/process.c` 中实现，Windows `CreateProcessW` 组装带正确引号的命令行、POSIX `execvp`），参数数组 `{"git", "-C", workspace_root, "show", "HEAD:<相对路径>", NULL}` 不经过 shell，设 5 秒超时、可取消、stdout 动态上限 16 MiB、非零退出码视为“不在 Git 仓库或该文件未跟踪/无 HEAD 版本”并展示 stderr 摘要。`out` 固定小缓冲的现有 `yamd_process_capture` 不得直接拿来读大 blob。

### D16. 文档集汇编以 Markdown 清单为源，统一重定位资源与锚点，不改原文件
C10 用普通 Markdown 清单（如 `SUMMARY.md` 中的有序链接列表，也支持在汇编对话框中手动增删/拖拽排序）描述书稿章节，避免引入私有书稿格式。
- 纯函数 `service/book_compile.h/.c` 输入一组章节绝对路径、阅读顺序、标题层级偏移（默认 0 或 +1 由预览选项决定）、可选书名标题与“自动章节编号”开关（默认关），在内存生成编译后的规范 Markdown 与各章节元数据。
- 跨章节 `.md` 链接与 `#anchor`：锚点统一使用目标标题在合并稿中实际生成的标题 slug（复用渲染器现有 slug 规则，基于标题偏移/自动编号后的最终标题文本计算，重复标题消歧序号与渲染器一致，不依赖 PDF/DOCX 未验证的 `<a id>` HTML 标签）；指向本汇编内另一章文件的链接重写为指向目标标题 slug 的 `#slug`（若原链接带 `#old` 则优先映射原锚点对应标题在合并稿中的新 slug），ePub 多章 xhtml 输出时再把跨章 `#slug` 改写为 `chapter-NNN.xhtml#slug`。链接到汇编外 `.md` 或本地附件的路径重定位为**相对最终导出目标目录**（外部文件路径保持可点击相对路径并在预览中提示会随移动失效）。图片路径同样相对各章原目录解析后，换算为相对输出目录/导出 base_dir 的路径（遵守 `io.c` 与 `export_epub.c` 现有图片解析/打包规则，禁止按错误 cwd 拼路径）。
- 脚注 label 按章加稳定前缀（`[^c001-原label]`，定义与引用同步改写），确保跨章不串脚注。公式 `\label`/`\tag` 不做复杂 LaTeX 重排，V1 不改写公式内部；章节编号仅作为可选的标题可见编号前缀（如 `1 `、`1.2 `）写入编译产物并同步按最终标题计算锚点映射，绝不改源 `.md`。
- 输出 `.md`、PDF、DOCX 通过现有 `yamd_io_export`（`io.h`）写出合并后的文档；ePub 要呈现多章节目录结构，在 `export_epub.h/.c` 增加接收“章节数组 `{title, markdown, base_dir}`”的新入口，每章生成独立 spine item 与 nav/ncx 目录项、内部跨章链接映射到对应章节文件锚点。导出不修改任何源文档；在临时工作目录/内存完成后再原子写出目标文件。

### D17. 跨文件任务回写保持“纯任务列表视图”，不滑向完整任务管理系统
任务识别只用 AST 中 `YAMD_MD_LIST_ITEM` 的 `task` 字段（`md.h`：1 未勾选、2 已勾选）与该项行首 checkbox 的字节范围（`[ ]`/`[x]` 三字节区间），任务文本取该项首行可见文本（截断展示）。在 Tasks 汇总视图勾选/取消时，**不为后台写勾选去新开隐藏标签页**，而是直接构造 A02 `ws_batch` 的单文件批次复用 D3 三种写策略：未打开磁盘文件原子写盘并保留编码/BOM/换行；打开且干净标签改内存后保存；打开且脏标签只改内存保持 dirty 不代写盘。回写前做 SHA-256 与预期旧 checkbox 字节双重校验，整次动作写入 A02 批次撤销记录，UI 的 Undo 按 span 逆替换且只覆盖仍等于上次写入字节的区间（避免误撤用户后续手敲文字）。过滤支持路径/目录、front matter tags（来自 C05）与行内 `#tag`、任务文本与完成状态。不实现截止日期、负责人、优先级字段、看板或提醒。

### D18. 单工作区严格串行执行，不并行写代码、不建并行 worktree
三个阶段内部共享热点极多：`CMakeLists.txt`、`docs/02-feature-matrix.md`、`src/core/cmd.h/.c`、`src/shell/app.c`、`src/shell/shell.c`、`src/shell/app_commands.inc`、`src/service/i18n_zh.inc` 以及测试 suite 文件。因此本计划所有步骤在同一工作区按 Progress Log 顺序严格串行执行（理由见 Dependency Graph 的 Parallelizable 说明），不启用并行 worktree 或多代理并发改码，也不绕过每个步骤的 direct local commit 门禁。每个步骤内部（纯模块实现与测试编写、文档更新）可由同一执行者交错推进，但不得跳过“先失败测试”顺序。

## Invariants（每一步完成后都必须成立）

1. **源码真源与字节保真**：未执行用户确认写操作的文档磁盘字节、BOM、编码、换行风格完全不变；批量操作不会把非 UTF-8 文件静默改写成 UTF-8 或用替换符吞掉不可映射字符。所有 `.md` 改动可通过 `yamd_doc` 正常撤销（或按 D3 明示的关闭文件批次撤销恢复）。
2. **单一文档驻留**：任何时刻 `app->doc` 是且仅是 `app->active_tab` 对应的活动文档；非焦点窗格渲染使用副视图且不私自修改 `tabs[i].doc` 的 caret。切换窗格/标签/关闭标签后 `yamd_app_validate` 或等价断言（tab 指针、`active_tab` 范围、选区在 `doc->len` 内）全部成立。
3. **链接索引一致性**：工作区内链接/图片/标题锚点索引与最近一次文件 revision/磁盘代际一致；滞后期间 UI 明示“索引更新中”，不把过期缓存的断链当最终事实直接批量删除/改写。
4. **代码与 Front Matter 保护区**：链接自动补全不在 fenced code / inline code 内误触发；Lint、格式化、未链接提及、跨文件搜索“正文”作用域默认不把代码块内容当普通正文替换（用户显式选“包含代码”作用域时除外）；Front Matter 表单改写绝不触碰 opaque 键所在字节。
5. **网络与进程安全**：默认运行路径不发起 HTTP 请求；除用户主动运行外部命令/Git 对比外不启动子进程；启动子进程均带超时、取消与非 shell argv 边界。
6. **资源与所有权**：新模块公开 `_free`/`_destroy` 接口成对释放 malloc 内存、AST 与文件句柄；新增模块跑在现有 ASan/LSan 或项目内存检查配置下无泄漏（仓库已有 ASan 构建经验，至少用 Debug/Release 构建跑目标测试 + 失败注入用例验证 OOM 路径不崩溃）。
7. **线程边界**：后台任务只访问自己拷贝的快照数据与只读配置，不触碰 `app->doc`、`yamd_shell` 或 CUI widget；结果回主线程应用前校验文档 revision/请求代际，过期结果直接丢弃。
8. **现有测试零回归**：每步 `yamd_tests --max-level 3` 全过；每阶段收尾 `ctest --test-dir build --output-on-failure` 全过（若个别测试因环境缺外部工具原本就跳过，保持其 skip 行为且记录）。新增 TC 前缀不与既有测试冲突。
9. **功能矩阵诚实**：标 `●` 的 `FR-PWR-*` 必须在本步有显式关联测试且通过；跨多个步骤完成的 `FR-PWR-*`（见 Coverage Matrix 一对多条目）在前置子步骤中可标 `◐` 并在里程碑列保持对应 `EXT-x`，最后一步补齐范围后才升 `●`，避免追踪脚本把未完成项当已完成。若某行首次创建即包含明确 V1 子集边界，也可一步标 `●` 并在“设计要点”列完整写出边界，且测试断言这些边界。
10. **构建三平台可移植**：不引入仅 Windows 可用的 API 到 core 无条件编译路径（平台差异用 `#if defined(_WIN32)` 或现有 support 层封装）；不用 GNU 专属嵌套函数或 MSVC 不支持的 C99 变长数组（仓库 MSVC 支持边界以现有代码写法为准）。

## Agent Autonomy Boundary

- **Autonomous（直接执行，无需询问）**：在 `src/`、`tests/`、`docs/` 新建或修改本计划指定文件；运行 CMake 构建、测试、fuzz smoke、Python 追踪脚本；在 `build/`、`out/` 写测试报告与追踪 JSON；按护栏精确 `git add` 和本地 `git commit`。
- **User-confirmed（必须先停下询问用户）**：删除或覆盖用户工作区中的既有文档/图片（健康检查面板本身也只提供打开/在文件管理器中显示，不提供一键删除）；在测试临时目录之外执行文件删除；修改 `.gitignore`、git config、远端、CI secrets；推送远端、建 PR、打 tag；安装新第三方库或系统软件；改变本计划已锁定的产品边界（例如放开自动删除未使用图片、自动改写 HTML `<a>` 链接、跨工作区扫描上级目录、支持任意 `\def` TeX 宏）。
- 测试需要创建/移动/删除文件时，全部放在测试框架提供的临时沙箱目录或 `yamd_fs` 内存文件系统中；测试结束后只清理该测试自己创建的精确临时路径。

## Prescription Calibration

- **Zero freedom（零自由，逐字执行）**：精确构建/测试命令、Git 禁止命令清单、禁联网约束、`FR-PWR-*` 编号、`TC-*` 前缀、文件名/目录所有权位置（`<config>/templates` 等）、不变量中关于不覆盖外部修改与不改源码偏移的规则。
- **Low freedom（接口与职责固定，细节可调）**：每步新增模块职责、公开函数签名草图、步骤拆分顺序、文件修改范围上限（≤15 个文件）、数据结构字段语义。若前置计划执行导致接口名变化，按 Prerequisites 映射表在 Review Log 说明后适配。
- **High freedom（自由实现）**：函数内部算法实现代码、局部变量命名、静态辅助函数、commit message 具体措辞、UI 配色与像素间距微调（须沿用现有主题 token，不硬编码与主题冲突颜色）。

## Verification Command Contract（所有步骤共用的真实命令）

以下命令均已在 2027-01-02 仓库根验证存在（`build/` 已用 Ninja 配置，测试可执行文件位于 `build/bin/yamd_tests.exe`，支持 `--filter <子串>`、`--list`、`--max-level <N>`；`--filter` 对测试 ID 做子串匹配，所以筛选前缀要足够唯一，防止误跑 `-SELFTEST` 或无关项）。若 `build/` 已被清理导致 `cmake --build build` 报目录不存在，先执行 `cmake -S . -B build -G Ninja`（若 Ninja 不可用按 `README.md` 默认生成器命令配置）再继续；本计划各步全程统一用 `build` 目录，不要与 `build-release` 混跑导致日志或 exe 路径错位。

Windows PowerShell（仓库根 `D:\projects\YaMD`）：

```powershell
# 构建目标（根 CMakeLists.txt 定义 yamd_core / yamd_shell / yamd_tests）
cmake --build build --target yamd_tests yamd

# 运行本步新增测试前缀（例如 TC-WX- 替换为各步给定的精确前缀或 TC 编号）
.\build\bin\yamd_tests.exe --filter TC-WX-

# 运行 L1-L3 回归（L4 含慢速/扩展集成测试，阶段收尾全跑）
.\build\bin\yamd_tests.exe --max-level 3

# CTest 全量与超时（tests/CMakeLists.txt 中 yamd_tests TIMEOUT 300）
ctest --test-dir build --output-on-failure
```

Linux / macOS 等价：将 `.\build\bin\yamd_tests.exe` 替换为 `./build/bin/yamd_tests`，其余参数一致。

全量测试日志与追踪校验（阶段门禁使用；`m11_traceability.py` 自身不根据失败数返回非零退出码，因此必须用后面的 Python 断言检查 JSON）：

```powershell
New-Item -ItemType Directory -Force -Path build\verify | Out-Null
.\build\bin\yamd_tests.exe --max-level 4 *> build\verify\power-tests.log
if ($LASTEXITCODE -ne 0) { throw "yamd_tests failed: $LASTEXITCODE" }
python tools/verify/m11_traceability.py --run-log build/verify/power-tests.log --out build/verify/traceability-power.json
```

各步 `Verification` 中的 `TC-XXX-###` 均为**本步必须新建并通过**的具体用例族最低清单；执行者可增加边界/OOM/随机 round-trip 用例，但不得用“改个断言让它过”的方式降低约束。测试注册沿用现有 `tests/suite_*.c` 的 `{ "TC-...", "中文描述", level, fn }` 表结构（`m11_traceability.py` 用正则解析该结构，函数签名须为 `static void fn(void)` 或 `static int fn(void)`，与所在 suite 现有风格一致）。

---
## Stage A — 工作区可改性与文档库健康（EXT-A，10 步）

**阶段目标**：让用户敢对几百篇 `.md` 做批量替换、文件移动与标题重命名，并能定位、预览和修复断链、孤立文档、未使用图片与未链接提及。
**阶段门禁**：Stage A 完成前不得开始 Stage B。结束时 Progress Log 中 A01–A10 全为 `[x]`，`FR-PWR-001`…`007` 全部有显式关联测试并通过全量追踪校验。

### Step A01: 工作区级搜索核心 v2（编码往返、正则、glob 过滤与代码/标题作用域） [ ]

**Size**: L
**Agent**: default
**FR / TC 前缀**: `FR-PWR-001`（本步先建矩阵行，标 `◐`）/ `TC-WX-`
**依赖**: 前置计划完成；仅使用仓库现有模块。

**Context**（冷启动简报）:
- 现有 `src/service/search.h` / `search.c` 的 `yamd_search_run*` 只支持逐行字面匹配（ASCII 大小写折叠、ASCII word byte 全词判断），`yamd_search_match` 只有 `line`、行内 `offset`、截断后的 `line_text`；`yamd_regex_compile` / `yamd_regex_find` / `yamd_regex_expand_at` 已在 `search.h` 声明、在 `regex.c` 实现，支持 `$1` 展开与 `whole_word`，时间复杂度线性。
- `src/service/file.c` 的编码探测顺序是 UTF-8（去 BOM）→ GB18030 → Big5 → Shift_JIS（`file.c` 约 361 行 `k_fallbacks`），`yamd_encoding_decode/encode` 严格转换。`yamd_fs_active()` 提供可替换的 `read_file` 接口，但**没有目录遍历回调**；目录遍历仍用现有 `yamd_workspace_walk_markdown(root, callback, user)`（`workspace.h`），注意它直接扫真实磁盘，所以单元测试对“单文件匹配/替换/编码往返”用纯文本 API + `yamd_fs` 测试读写，对“遍历过滤”用临时真实目录 fixture。
- 本步不改替换写盘，只提供不可变结果结构与单文本匹配器；侧栏搜索 UI 增加 Regex 开关并把结果点击跳转所需的 `start/end` 传回主线程（现有 `yamd_app_search_result` 或结果跳转入口在 `app.c`/`shell.c` 中按行定位，扩展为优先用精确 UTF-8 span，找不到时回退行内 offset）。

**改动文件清单（精确 12 个，每行一个文件）**：

- `src/service/ws_search.h`
- `src/service/ws_search.c`
- `src/service/search.c`
- `src/service/search.h`
- `src/shell/shell.h`
- `src/shell/shell.c`
- `src/shell/app.c`
- `CMakeLists.txt`
- `tests/suite_file.c`
- `tests/suite_shell.c`
- `docs/02-feature-matrix.md`
- `src/service/i18n_zh.inc`

**Tasks**:
1. [guided] 在 `tests/suite_file.c` 先写失败测试并运行确认失败（至少覆盖下列 TC；用例体注释写 `FR-PWR-001`）：
   - `TC-WX-001`：字面/正则结果给出 UTF-8 全文精确 `byte_start/byte_end`（0-based、半开区间）及 1-based 行列号；跨行正则匹配包含 `\r\n` 时坐标准确。
   - `TC-WX-002`：非 UTF-8 编码往返：GB18030（含中文）与 Big5 样本在 decode → 模拟替换 → encode 后严格可解码，BOM 保留；含无法编码为目标编码的新字符时返回失败而不写替换符。
   - `TC-WX-003`：include/exclude glob（`docs/**/*.md`、`*.md`、`**/archive/**`、多个模式）匹配统一为相对工作区根、`/` 分隔路径；`**/archive/**` 与 `*.md` 语义写清并测试（建议 glob 实现支持 `*` 跨段除外、`**` 跨目录、大小写按平台路径惯例或显式 query 规则——选一种并在头文件注释固定，默认 `include` 为空表示全部 `.md`，`exclude` 优先于 `include`）。跳过 `.git`、`.hg`、`.svn`。
   - `TC-WX-004`：作用域掩码：`TITLE`（仅 `YAMD_MD_HEADING` 可见文本区间）、`BODY`（排除 fenced/indented code block、inline code 与 Front Matter 的文本区间）、`CODE`（仅 fenced/indented code 与 inline code）；组合掩码取并集，默认全包含以兼容旧行为。Markdown AST 用 `yamd_md_parse` + 递归遍历（`options.defer_inlines = 0`）。
   - `TC-WX-005`：正则错误在编译阶段返回可读错误、不崩溃、不扫描任何文件；取消标志在匹配循环中被轮询并提前返回；结果上限默认 100000 条，超出设置 `truncated=1`。
2. [guided] 定义并实现 `ws_search.h/.c`：
   - `yamd_ws_search_query`：`pattern`、`case_sensitive`、`whole_word`、`regex`、`include_globs`/`exclude_globs`（`const char **` + count）、`scope_mask`、预算参数。
   - `yamd_ws_match`：`size_t start, end, line, column`（`line/column` 为 1-based 字符列）。
   - `yamd_ws_file_matches`：`path`（malloc 绝对路径）、`rel`（相对 `/` 路径）、`matches` 数组、原始编码/BOM/EOL 记录、原始文件字节 SHA-256 hex 字符串（供 A02 复核，用 `yamd_sha256_hex` 算在原始磁盘字节上）、`truncated`。
   - 纯文本匹配入口（不碰磁盘）：`yamd_ws_search_text(path, rel, raw_bytes, raw_len, query, out, err, err_cap)`；编码自动探测复用同一顺序并保证“UTF-8 非 BOM 有效时不误判为 GB18030”。把原文字节哈希记录在结果集中，A02 直接比对而不依赖 mtime 分辨率。
3. [exact] 把 `src/service/ws_search.c` 加入根 `CMakeLists.txt` 的 `yamd_core` 源列表；旧 `yamd_search_run_interruptible` 内部改为调用 `ws_search`（`regex=0`、默认 scope、默认 glob），保持原公开函数签名与 `search.c` 现有测试行为不变（包括 `line_text` 的 160 字节 UTF-8 截断预览——可为旧接口单独生成 snippet，不要求 snippet 含完整长行）。
4. [guided] 侧栏全局搜索 worker 参数结构（在 `shell.h`/`shell.c`/`app.c` 找到现有后台 search job 定义与投递函数）增加 `regex` 字段；Search 面板加 Regex 复选框（快捷键/记忆与文内 Regex 一致但状态独立），完成后把选中结果的精确 span 用于定位跳转（主视图或源码视图按现有跳转 API，不要自行滚像素）。`i18n_zh.inc` 按字节序插入 `"Regex"` 等新增英文源串。
5. [exact] 在 `docs/02-feature-matrix.md` 新建子节“重度工作流扩展（EXT）”及表头（与现有 6 列一致），加入 `FR-PWR-001` 行（`EXT-A`、`◐`、`P2`，设计要点写明“本步完成搜索、过滤与作用域；替换预览与批量写回在 A03 补齐”）。

**Rollback**: 按 Guardrails 对本步精确文件执行逆向恢复（提交前只还原本步新增 hunk，提交后 `git revert --no-edit <SHA>`）；无外部副作用。

**Verification**:
- [ ] Automated:
  ```powershell
  cmake --build build --target yamd_tests
  .\build\bin\yamd_tests.exe --filter TC-WX-
  .\build\bin\yamd_tests.exe --filter TC-FIND-
  .\build\bin\yamd_tests.exe --max-level 3
  ```
- [ ] Manual（L3）：打开含 `.git`、子目录 `archive/`、GB18030 文件与代码块的临时工作区；侧栏开启 Regex 搜 `^## .+$` 并选 BODY/排除 `**/archive/**`，点击结果，光标落在正确标题而非代码块同名文本；关闭再搜确认普通字面查询行为未变。

**Exit criteria**: `TC-WX-001`…`005` 及旧 `TC-FIND-*` 全部通过；`FR-PWR-001` 矩阵行存在且为 `◐`；L1–L3 零失败；本步本地提交只含上述清单内实际改动文件。

---

### Step A02: 跨文件批量写事务、预览哈希复核、补偿回滚与批次撤销 [ ]

**Size**: L
**Agent**: strongest
**FR / TC 前缀**: `FR-PWR-001`（保持 `◐`）/ `TC-WX-`（续用前缀，编号 `TC-WX-101` 起）
**依赖**: A01（`yamd_ws_file_matches` 的原始字节 SHA-256 与编码元数据）。

**Context**:
- 本步做**纯批次引擎 + 编辑器缓冲桥接**，不做搜索 UI（A03 接入）。所有磁盘 I/O 通过 `yamd_fs_active()`（`file.h`：`read_file`、`write_temp`、`replace`、`discard`、`stat_file`），因此测试可用 `tests/fixtures/memfs.c`（先读其接口确认如何安装到 `yamd_fs_set`）或自建故障注入 `yamd_fs` 包装器。
- 打开文档必须走 `yamd_doc` 事务 API；干净缓冲写盘走 `yamd_file_save()`（自带外部修改身份检查），禁止批量操作直接调 `yamd_file_save_overwrite()`。
- D3 已规定三种打开/脏状态策略与前镜像/哈希规则；批次内存撤销最多保留最近 20 批、累计前镜像原始字节不超过 128 MiB，超出拒绝执行并提示用户缩小范围，不静默丢弃回滚能力。

**改动文件清单（精确 9 个，每行一个文件）**：

- `src/service/ws_batch.h`
- `src/service/ws_batch.c`
- `src/shell/app.h`
- `src/shell/app.c`
- `CMakeLists.txt`
- `tests/suite_file.c`
- `tests/suite_m11_app.c`
- `docs/02-feature-matrix.md`
- `src/service/i18n_zh.inc`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-001`）：
   - `TC-WX-101`：同一文件多个非重叠 span 逆序替换不互相错位；重叠 span 在构造预览阶段报错并指出冲突区间；空替换（删除匹配）与替换为更长文本均正确；正则替换用 `yamd_regex_expand_at` 展开 `$1`、`$0`、`\1`、`$$`。
   - `TC-WX-102`：关闭文件通过注入 `yamd_fs` 完成 `write_temp`+`replace`；第 2 个文件 `replace` 被注入失败时，第 1 个已写文件被恢复为原始字节与编码，未写文件不动；`discard` 被调用清理临时文件。
   - `TC-WX-103`：预览后某文件被外部改写（磁盘 SHA-256 不再等于预览哈希），应用前复核直接拒绝写该文件并跳过其依赖写入（策略：整个批次零写入并报告该文件“已过期，请重新预览”，最安全且易测）。
   - `TC-WX-104`：回滚过程中第 1 个文件当前哈希已不等于“本批刚写入的哈希”（模拟外部程序并发修改），回滚器**不覆盖**该文件，把它列入 `unrestored_paths`，继续恢复其余可恢复文件并返回部分恢复状态码。
   - `TC-WX-105`：打开且干净缓冲修改后 `modified==0` 且磁盘更新、撤销历史可回退；打开且脏缓冲默认 `modified==1` 且磁盘未变（若用户显式传 `save_dirty_open=1` 且身份校验通过才落盘）；关闭文件批次通过批次撤销记录恢复全部前镜像字节（GB18030 BOM/EOL 字节级相等）。
   - `TC-WX-106`：超 128 MiB 前镜像预算或空文件列表返回清晰错误；取消发生在两文件之间时已处理部分执行与 D3 一致的补偿回滚（取消默认回滚已处理部分，避免用户以为取消却留下半批结果）。
2. [guided] 在 `ws_batch.h` 定义：
   - 输入编辑项 `yamd_ws_edit`（`path`、`start/end` 相对该文件解码后 UTF-8、`replacement` 已展开 UTF-8 字符串）；构造器接收 `yamd_ws_search_query`（用于 regex expand）或显式 literal replacement。
   - `yamd_ws_batch_preview`：按文件聚合排序后的编辑（校验互不重叠、UTF-8 边界）、每文件 `before_raw`（或哈希+解码元数据）、`after_utf8`、编码元数据、`expected_before_sha`、预计 `after_raw` 与逐文件行级摘要占位（A03 用 `text_diff` 填充 diff hunk）。
   - `yamd_ws_batch_result`：每文件状态枚举（applied-clean-saved / applied-open-dirty / skipped-external-change / failed / rolled-back / rollback-failed）、字节数、错误消息、批次撤销句柄 ID。
   - 公开 API：构建预览、释放预览、应用预览（接收可选打开缓冲回调表，避免 `ws_batch.c` 直接 include `shell/app.h` 反向耦合 UI）、撤销批次句柄、释放批次结果/句柄。
3. [guided] 在 `app.h/.c` 增加薄桥接（供 A03 和 A05/A10 复用）：
   - 提供打开文档查找回调：把 `app->doc` 与所有 `app->tabs[i].doc`（跳过 `active_tab` 空占位槽）映射为绝对路径与 `yamd_doc*`（复用 `app.c` 已有路径规范化比较逻辑 `app_same_path`；若其为 static，在本文件内直接调用并给 `ws_batch` 传回调）。
   - 提供 UI 命令处理函数 `yamd_app_apply_ws_batch(app, preview, save_dirty_open, result_out)` 与 `yamd_app_undo_last_ws_batch(app)`（内部调用 `ws_batch`，更新受影响 tab 标题脏点、恢复/清理各文档视图 sync、恢复 `app->doc` 可见状态与撤销栈）。批次撤销不要与单文档 Ctrl+Z 互相抵消：在文档内同时提交逆事务或清状态时必须使选择清晰——选择“撤销批次”时，对仍处于本批后状态（比较当前文本/哈希等于本批 after）的打开文档执行一次新的逆替换事务；若用户又手动改过该文档，不强行用旧快照覆盖整篇，而是只逆向替换批次记录中未被后续编辑触碰的替换区间，无法安全逆向的文档列入需确认清单。
4. [exact] 把 `ws_batch.c` 加入 `CMakeLists.txt` 的 `yamd_core`；补齐 `i18n_zh.inc` 按序翻译。

**Rollback**: 同 A02 精确文件清单；故障注入测试只操作临时内存 FS 或测试沙箱。

**Verification**:
- [ ] Automated:
  ```powershell
  cmake --build build --target yamd_tests
  .\build\bin\yamd_tests.exe --filter TC-WX-
  .\build\bin\yamd_tests.exe --filter TC-FILE-009
  .\build\bin\yamd_tests.exe --max-level 3
  ```
- [ ] Manual：本步无独立弹窗，可在调试测试夹具中确认报告字段可读；UI 手验合并到 A03 门禁。

**Exit criteria**: `TC-WX-101`…`106` 全过；任一注入失败场景下不存在“已覆盖外部并发修改”或“静默留下半批文件却无失败清单”的行为；L1–L3 零失败。

---

### Step A03: 跨文件替换面板、逐文件/逐块 diff 预览与保存搜索条件 [ ]

**Size**: L
**Agent**: default
**FR / TC 前缀**: `FR-PWR-001`（本步完成 V1 范围后升 `●`）/ `TC-WX-`（`TC-WX-2xx`）与 `TC-SHELL-` 现有段新增测试函数（ID 用 `TC-WX-3xx` 避免撞号）
**依赖**: A01（`ws_search`）、A02（`ws_batch` 预览与应用/撤销 API）。

**Context**:
- Search 侧栏构建在 `src/shell/shell.c`（Search 面板部分搜索 `build_sidebar` / `YAMD_SIDEBAR_SEARCH` 定位），后台 job 在 `shell_tasks_poll` 中轮询；所有模态弹窗通过 `yamd_shell_modal_open`（`shell.c` 约 4807 行 `shell_table_modal`）纳入快捷键静默判断，新弹窗标志必须加进该函数。
- CUI 可用组件在 `third_party/cui/include/cui/cui.h`：`cui_dialog_begin/end`、`cui_checkbox`、`cui_input_text`（以头文件实际签名为准）、列表/滚动容器。diff 预览逐行渲染用只读列表/文本组件，不在本步改编辑器渲染器。
- 行级 diff 本步新建纯模块 `service/text_diff.h/.c`（后续 C08/C09 三方合并复用）。采用 Myers O(ND) 或带公共前后缀裁剪的 LCS；对 16 MiB 单文件必须先裁剪公共前缀/后缀并对超大未变中段分块，防止 O(ND) 内存爆炸，给出最大编辑距离预算（如单文件 D>20000 退化按行块对齐并标注近似）。

**改动文件清单（精确 15 个，每行一个文件）**：

- `src/service/text_diff.h`
- `src/service/text_diff.c`
- `src/service/saved_search.h`
- `src/service/saved_search.c`
- `src/core/cmd.h`
- `src/core/cmd.c`
- `src/shell/shell.h`
- `src/shell/shell.c`
- `src/shell/app.c`
- `src/shell/app_commands.inc`
- `CMakeLists.txt`
- `tests/suite_file.c`
- `tests/suite_m11_app.c`
- `docs/02-feature-matrix.md`
- `src/service/i18n_zh.inc`

**Tasks**:
1. [guided] 先写失败测试：
   - `TC-WX-201`：diff 纯模块对插入、删除、连续替换、相邻块合并输出最小 hunk 集合 `{old_start, old_lines, new_start, new_lines}`；同一行 CRLF/LF 差异可识别或按选项忽略；公共前后缀裁剪后小改动快；1 万行随机小修改 round-trip 拼接 hunk 后与目标文本逐字节相等。
   - `TC-WX-202`：按 hunk 勾选/取消后重建出的目标文本精确包含且仅包含被勾选 hunk（关闭的 hunk 保留原文），取消全部 hunk 的文件自动从待写清单移除。
   - `TC-WX-203`：保存搜索条件持久化到 `<config>/saved-searches.json`（经 `yamd_fs_active` 原子写，文件名固定，容量上限 32 条、单条件字符串上限 1024 字节）；坏 JSON/截断文件读取安全返回 0 条而不崩溃；重名保存覆盖同名旧项而非无限追加。保存条件包含 query、regex、case、whole_word、include/exclude、scope_mask，**不保存 `replacement` 字段**（避免载入旧条件时误套旧替换串造成意外改写）。
2. [guided] 实现 `text_diff.h/.c` 与 `saved_search.h/.c`（JSON 解析写最小严格 reader，支持字符串转义与数组对象固定 schema，未知字段跳过；不手写不闭合缓冲的 `strcat`），注册进 `CMakeLists.txt`。
3. [guided] Search 侧栏扩展（折叠在“替换与过滤”高级区，默认收起，保持窄侧栏不溢出）：
   - 替换输入框；Regex 复选框（A01 已加）；include / exclude glob 输入（逗号分隔）；作用域下拉（全部 / 标题 / 正文 / 代码）；“预览替换”按钮。
   - 点“预览替换”后在工作线程跑 A01 查询，主线程组装 A02 不可变 preview 并用 `text_diff` 生成 hunk 数据；随后弹出替换预览 modal（宽度约 960，标题显示文件数与匹配总数、是否达到上限 truncated）。
   - 预览 modal：左侧文件列表（复选框、路径、匹配数、打开缓冲/未保存标记），右侧当前文件 unified diff（红色删除行、绿色新增行、hunk 复选框）；提供“全选”“全不选”“恢复默认全选”三个快捷按钮；底部按钮“应用所选更改（N）”、“取消”。若 `truncated=1` 顶部显著警告“结果已达上限，仅预览前 N 条，请用过滤缩小范围”，并禁止直接执行未加载部分（只能执行当前已预览部分）。
   - 执行时显示进度与取消按钮（应用前阶段可取消；进入单文件 `replace` 临界区时只允许在文件之间取消，若用户取消则按 A02 规则回滚已写部分）；结束后弹出结果摘要（成功/仅内存/跳过/回滚/未恢复文件清单），提供“复制报告”和“撤销本次批量修改”。
4. [guided] 新增命令并在 `app_commands.inc` / 菜单 / 命令面板可用：
   - `Replace in Workspace…`（打开 Search 面板、展开替换区并聚焦替换框；如无 workspace 根目录则提示先打开文件夹并禁用）。
   - `Undo Last Batch Modification`（无批次记录时 `avail` 为不可用；即使批次里含已关闭文件，撤销后若某文件仍打开则其视图刷新并给结果提示）。
   - 搜索条件保存/载入 UI：Search 高级区提供命名保存（输入名称+保存按钮）与下拉载入/删除；存储路径从配置目录推导（用现有 config 路径函数，查 `file.h`/`settings.h` 中的默认路径助手，不硬编码用户绝对路径）。
5. [guided] 把预览与结果弹窗 flag 加进 `shell_table_modal` 和 `shell_picker_open`（若用 CUI picker）短路条件；确认所有按钮文案有英文源串和 `i18n_zh.inc` 按序中文翻译。
6. [exact] 将 `docs/02-feature-matrix.md` 中 `FR-PWR-001` 设计要点补全 V1 范围并把对标列改为 `●`（V1 明确不做：替换结果超过上限时自动跨批执行、多行上下文树折叠编辑、工作区外任意文件系统全盘替换）。

**Rollback**: 新增模块/弹窗均为增量；回滚本步提交不影响磁盘用户文件（预览本身不写盘，已执行的批次可在回滚代码前通过 UI 撤销，或按 A02 前镜像恢复）。代码回滚按精确清单。

**Verification**:
- [ ] Automated:
  ```powershell
  cmake --build build --target yamd_tests yamd
  .\build\bin\yamd_tests.exe --filter TC-WX-
  .\build\bin\yamd_tests.exe --max-level 3
  ```
- [ ] Manual（L3，真实窗口或项目 L3 驱动测试）：
  1. 在临时工作区对 20 个 `.md`（含 1 个已打开未保存脏文件、1 个只读文件、1 个 GB18030 文件）执行替换 `foo -> bar($1)`（regex 开关分别开关各跑一次）。
  2. 预览中取消其中 1 个文件和另 1 个文件的单个 hunk，应用后核对磁盘与未勾选项原文一致、脏文件内存已改但仍显示未保存点、只读文件失败被列出且其余成功。
  3. 点击“撤销本次批量修改”，已写关闭文件字节恢复、打开缓冲恢复原状；模拟外部在预览后改动某文件，再应用时整批拒绝并报该文件过期。

**Exit criteria**: `TC-WX-201`…`203` 全过；所有替换预览/弹窗交互测试与 `FR-PWR-001` 显式关联；`FR-PWR-001` 为 `●`；所有弹窗打开时底层 Ctrl+V/Ctrl+B/快捷键不误改文档；L1–L3 零失败。

---

### Step A04: 链接目的地精确定位与文件改名/移动自动更新工作区引用 [ ]

**Size**: L
**Agent**: strongest
**FR / TC 前缀**: `FR-PWR-002` / `TC-LNK-`
**依赖**: 前置计划 `link_index`（反向链接查询）；A02 `ws_batch` 批次引擎。

**Context**:
- 前置计划产出的 `src/service/link_index.h` 提供文档链接/反向链接索引（执行前先读该头文件与实现，确认其记录的是解码后 target 还是原始字符串、是否覆盖 wiki/anchor/图片）。若 `link_index` 不含图片引用，本步用自研 AST 扫描补齐，不强行扭曲 link_index 语义。
- 现有 `yamd_image_collect_refs(base, src, len, &refs)` 返回 `yamd_image_ref.start/end`（目的地字节区间）与解析后 `path`，但**不收集引用式 Markdown 图片**（见 `image_manage.h` 注释）。本步统一定位器补齐引用式图片与引用定义目的地，HTML `<img src>` 可复用 collect_refs 的精确区间。
- `yamd_app_fs_operation`（`app.c` 约 1387 行）当前调用 `yamd_fileops_rename` 成功后只调 `yamd_app_update_image_refs`（约 4574 行）改已打开 tab 的图片；`yamd_fileops_rename`（`fileops.c`）直接走真实文件系统（含目录遍历与 undo 记录），memfs 单测不要拿它测跨文件协调器——把协调器做成“传入已执行的移动映射表 + 目标磁盘文件列表”的纯规划函数和“执行移动+链接回写”薄壳两层：纯规划层用内存字符串测到 100% 边界，薄壳用真实临时目录测文件改名。

**改动文件清单（精确 14 个，每行一个文件）**：

- `src/service/link_rewrite.h`
- `src/service/link_rewrite.c`
- `src/shell/app.h`
- `src/shell/app.c`
- `src/service/settings.h`
- `src/service/settings.c`
- `src/shell/shell.h`
- `src/shell/shell.c`
- `CMakeLists.txt`
- `tests/suite_file.c`
- `tests/suite_m11_app.c`
- `tests/suite_image.c`
- `docs/02-feature-matrix.md`
- `src/service/i18n_zh.inc`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-002`）：
   - `TC-LNK-001`：直接 Markdown 链接 `[文本](<old name.md> "标题")` 只替换 `<...>` 内部路径，`文本` 与 `"标题"` 不变；括号嵌套目标 `(a(b)c.md)`、反斜杠转义 `\)`、百分号编码 `%20`、查询/片段后缀 `page.md?x=1#sec`（查询非典型但保留后缀）处理正确；目的地与 title 分行（CommonMark 允许换行 title）时不改 title。
   - `TC-LNK-002`：引用式 `[x][lbl]`、`[lbl][]`、快捷 `[lbl]` 与引用式图片 `![alt][img]` 都定位到同一 reference definition 的目的地区间，一次替换全部生效；两个不同 label 指向同一文件时互不干扰；未使用引用定义若指向被改名文件同样更新（因为它仍是有效定义）。
   - `TC-LNK-003`：代码块与行内代码中的 `` `[x](old.md)` ``、转义 `\[x](old.md)`、纯文本 URL 不改动；HTML `<img src="old.png">` 更新 `src` 内区间；Wiki 链接 `[[old#锚点|显示别名]]` 只更新 `|` 前路径段、保留 `#锚点`（若标题未变）与 `显示别名`。
   - `TC-LNK-004`：移动文件 `a/old.md -> dir/sub/new.md` 时，对“位于 workspace 根、`dir/`、`dir/sub/` 的引用方”分别生成正确的相对路径（如 `dir/sub/new.md`、`./new.md` 或 `../new.md`，遵循原引用是否带 `./` 或 `<...>` 包裹风格：原路径含空格或 `<` 则保持 `<...>`）；源文档自己内部的相对图片/链接若引用方自身也被移动，其**指向未移动资源的**相对路径也要相对新位置重算（重要：只改“指向被移动目标的引用”不够，被移动文件 A 自己写的 `![](./pic.png)` 在 A 移入子目录后会指向错位置——A04 必须同时修复“被移动文档内部指向未移动文件/图片的相对引用”！）。
   - `TC-LNK-005`：目录重命名时目录下所有 `.md` 的路径映射以及工作区外部未移动文档指向这些 `.md` 的引用都更新；未更新模式（`update_links=0`）下精确报告受影响引用总数与涉及文件数，且不改任何 `.md` 字节。
   - `TC-LNK-106`：薄壳集成（真实临时目录）：重命名 `.md` 文件后，**未打开**的引用方 `.md` 磁盘链接已更新，已打开干净/脏缓冲按 D3 更新，图片与文档链接同时只被改写一次（不出现 `dir/sub/new.md` 被二次拼成 `dir/sub/dir/sub/new.md`）；触发一次图片引用或链接写入失败后，文件移回原路径且已改文件回滚。
2. [guided] 实现 `link_rewrite.h/.c`：
   - 定位扫描器：输入 UTF-8 文本与 AST，输出数组 `{node_kind: link/image/wiki/image_ref_def/html_img, dest_start, dest_end, resolved_target_path, fragment, is_remote, original_wrapped_angle, dot_prefix_style}`；复用 `yamd_image_collect_refs` 处理 HTML `<img>` 区间，其余 AST 遍历避免重复收集同一区间（以 `(dest_start, dest_end)` 去重）。
   - 路径解析与生成：目标 URL 先剥离 `<>`、反转义 Markdown 标点，区分 `#anchor`、外部 scheme（`scheme:` 按 RFC 3986 scheme 字符集识别，含 Windows 盘符单字母冒号 `C:` 排除）、相对/绝对路径；用 `support/path.h` 或等价规范归一化生成新相对路径，保留原 fragment 并写回原始编码形式（空格在 `<...>` 内可原样写，裸形式含空格必须 `<...>` 或 `%20`，统一选保持原包裹风格、裸路径遇空格自动包 `<...>`）。
   - 纯规划函数 `yamd_link_plan_move(...)` 输入：工作区根、`moves[]`（`old_abs -> new_abs`，单文件或目录展开后的文件映射，也可含目录前缀映射）、候选引用文件快照（path + UTF-8 文本 + 是否打开）以及设置项，输出一批目标文本补丁（交给 A02 `ws_batch`）与未处理/影响计数。这样同时处理“被移动文档自身的相对出链修正”与“外部指向被移动目标的入链修正”。
3. [guided] 在 `app.c` 接入重命名协调器（对 `YAMD_FSOP_RENAME` 以及 Ctrl+Z 的 `YAMD_FSOP_UNDO` 路径一并检查）：
   - 先通过现有 workspace walk 收集 `.md` 快照，并对候选非 Markdown 资源引用用链接扫描；调用 `yamd_fileops_rename` 前把规划结果算好，移动成功后对“非被移动文件”的引用更新走 A02 `ws_batch`（对刚被移动的文件，其路径已变为 `new_path`，规划器按其 `new_path` 匹配打开 tab 槽位并更新文档自身的路径身份或让打开 tab 路径沿用现有 `app.c` 重命名后同步逻辑——**先读 `app.c` 重命名后如何更新已打开 tab 的 `doc->path` 与标题**，复用该既有代码块，不在本步另写一套改 `doc->path` 的代码）。
   - 在重命名成功分支删除旧的独立 `yamd_app_update_image_refs(old,new)` 调用，改调协调器（`yamd_app_update_image_refs` 公开函数保留供外部/既有测试调用）。记录协调器自身的撤销闭包或登记 A02 批次撤销记录，使文件树 Ctrl+Z 撤销移动时链接改动一并回退。
   - Preferences 加“移动/重命名文件时自动更新链接与图片引用”开关（默认开）；关闭时或在文件树改名确认提示中显示“将更新 N 处引用 / 若关闭将保留 N 处指向旧路径的引用”。若保持默认自动执行不弹确认框，非阻塞 `app->message` 提示“已更新 N 个文件中的 M 处引用（可 Ctrl+Z 撤销）”。
4. [exact] `CMakeLists.txt` 与 `i18n_zh.inc` 更新；`docs/02-feature-matrix.md` 新增 `FR-PWR-002`（`●`、`P2`、`EXT-A`，设计要点明确边界：支持 Markdown 直接/引用式链接与图片、Wiki 链接、HTML `<img src>`；自动改写不含普通 HTML `<a href>`，该部分在报告中计数说明）。

**Rollback**: 若用户刚执行了文件改名，代码回滚前先用文件树 Ctrl+Z 撤销改名（协调器保证链接一并回退）；代码本身按精确清单回滚。单测全程临时目录。

**Verification**:
- [ ] Automated:
  ```powershell
  cmake --build build --target yamd_tests
  .\build\bin\yamd_tests.exe --filter TC-LNK-
  .\build\bin\yamd_tests.exe --filter TC-IMG-
  .\build\bin\yamd_tests.exe --max-level 3
  ```
- [ ] Manual：打开一个未打开过的 `refs.md`（链接到 `old.md`）与打开着的 `note.md`（引用式图片 `![a][p]` 指向 `assets/a.png`）；在文件树把 `old.md` 改名到子目录 `sub/new name.md`、把 `assets/a.png` 改名；检查 `refs.md` 磁盘链接已更新为正确相对路径，`note.md` 引用式图片定义已更新；执行文件树撤销，文件名与两处引用全部恢复。

**Exit criteria**: `TC-LNK-001`…`005`、`TC-LNK-106` 全过；既有图片引用更新测试零回归；被移动文件自身内部出链在移动后仍能解析到同一绝对资源（测试断言解析后绝对路径不变）。

---

### Step A05: 标题锚点统一 slug 接口与章节重命名同步入站 `#anchor` [ ]

**Size**: M
**Agent**: default
**FR / TC 前缀**: `FR-PWR-003` / `TC-LNK-`（编号 `TC-LNK-2xx`）
**依赖**: 前置计划 `link_index`（标题锚点与反向链接）；A04 `link_rewrite` 定位器与 A02 批次引擎。

**Context**:
- 前置计划《工作流计划》Step 04 设计文档说明标题锚点存于 `link_index` 的 `anchor_map`（执行前打开实际 `src/service/link_index.h` 确认公开 API；若 slug 计算仍是 `link_index.c` 内 static 函数，本步只做“提取为 `link_index.h` 声明的非静态函数”这一处重构，函数体逐字节保留并在 Context 记录原静态函数名）。
- 章节重命名发生在当前打开文档 `app->doc` 内：输入框预填当前标题可见文本，用户确认新文本后先替换当前标题行文本（走 `yamd_doc_replace` 事务），再根据新 slug 改写全工作区指向该文档旧锚点的链接，两者放入同一可撤销事务组合。
- 同一个标题文本在文档中可能出现两次：索引 slug 按出现次序产生 `slug`、`-1` 等；重命名第 2 个重复标题时，旧锚点是它的实际消歧锚点（需读 `link_index` 的序号生成规则），更新后**未改名的同文本兄弟标题**获得的新 slug 可能前移——规划器必须基于“标题修改后全文重新解析出的完整 heading→anchor 映射”计算所有受影响旧锚点的去向：未改名兄弟标题锚点若因序号前移而改变，也一并同步其入站链接！这是最容易漏掉的重度场景。

**改动文件清单（精确 14 个，每行一个文件）**：

- `src/service/link_index.h`
- `src/service/link_index.c`
- `src/service/link_rewrite.h`
- `src/service/link_rewrite.c`
- `src/core/cmd.h`
- `src/core/cmd.c`
- `src/shell/app.c`
- `src/shell/shell.h`
- `src/shell/shell.c`
- `src/shell/app_commands.inc`
- `tests/suite_file.c`
- `tests/suite_m11_app.c`
- `docs/02-feature-matrix.md`
- `src/service/i18n_zh.inc`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-003`）：
   - `TC-LNK-201`：slug 导出接口与现有链接索引对同一文档生成的标题锚点逐一相等（中英文混排、emoji/标点剥离或保留规则以索引既有行为为准、显式/自动 ID 规则以索引为准）。
   - `TC-LNK-202`：文档 `a.md` 标题 `## 设计 方案` 改为 `## 架构设计` 后，工作区内指向 `a.md#设计-方案`、`./a.md#设计-方案`、裸 `#设计-方案`（在 `a.md` 自己内部）、Wiki `[[a#设计-方案|别名]]`、引用式链接定义中的旧 fragment 全部变为新 slug；外部 URL `https://x.test/#设计-方案` 与别的文件 `b.md#设计-方案` 不被误改。
   - `TC-LNK-203`：文档有两个相同标题 `## 重复`（旧锚点 `重复`、`重复-1`），只改第二个为 `## 新章` 后，第二个旧锚点 `重复-1` 链接到 `#新章`，而原本指向第一个 `重复` 的链接保持 `#重复`；若改第一个标题，原本第二个的 `#重复-1` 同步前移为新的消歧值（按修改后完整标题表重算）。
   - `TC-LNK-204`：取消输入、空标题名（若允许空标题则按索引空 slug 规则处理或明确拒绝并提示）、目标锚点修改后与其他标题冲突时（按索引规则得 `-1` 消歧），链接仍指向**该章节实际生成的新锚点**，不产生悬空链接；一次 Ctrl+Z 同时恢复标题原文和所有文件链接（测试打开文档缓冲事务与批次记录协同）。
2. [guided] 若 `link_index.c` 内部已有 `(node/start -> anchor)` 计算函数，导出 `yamd_link_index_anchor_for_heading(...)`（或等价命名，记录于头文件）并确保返回值与索引完全一致；不要另写一套 slug 规则。
3. [guided] 在 `link_rewrite` 增加 fragment 重写函数：给定原链接目标解析出的绝对文件路径等于目标文档绝对路径（相对当前引用文件目录解析）且 fragment（解码百分号编码与 `#` 后内容）等于旧锚点时，只替换 fragment 字节区间，路径部分保持原写法；Wiki 链接无 `|` 时也处理 `target#frag`，纯锚点链接 `[x](#frag)` 只在引用文件就是目标文档时处理。
4. [guided] 应用层流程 `yamd_app_rename_heading(app, heading_start, new_text, err, ...)`：
   - 用 AST 找到 `heading_start` 所在顶层或容器内 `YAMD_MD_HEADING`（V1 支持文档任意 heading，slug 仍用索引规则），保存修改前该文档全部标题旧锚点列表与“每个旧锚点 → 标题身份（标题源 span 序号 + 内容哈希）”映射。
   - 在当前文档事务中只替换标题行的可见标题文本区间（保留行首 `## `、尾部可选闭合 `#` 与行尾），重新解析索引对应单文档标题表（提供 `link_index` 的单文档锚点计算纯函数直接复用，无需为算单文件重扫全工作区），按“标题序号位置”配对未变标题与目标标题：目标标题对应它的新 slug；未变标题若新 slug 与旧 slug 不同（消歧序号前移），列入 fragment 重映射表。
   - 扫描全工作区 `.md`（优先用 `link_index` 的入站索引筛出引用文件，再对引用文件重解析精确定位，避免过期索引漏改——对索引未收录的最新未保存打开缓冲也遍历 `app` 所有打开 tab 文本），用 A02 `ws_batch` 应用到关闭/干净/脏缓冲，并在预览摘要中报告修改的链接数。本步弹窗确认时预览显示“标题：`旧` → `新`；将更新 N 个文件中的 M 处锚点链接”，用户点确认才落盘。
   - 若批次失败需要回滚，当前标题文本事务也一并逆向恢复，保证标题与链接不分裂。
5. [guided] 右键标题块（`shell_context_kind` 已为标题返回 `YAMD_CMD_CTX_TEXT`，可在命令表 `YAMD_CMD_CTX_TEXT` 项通过 heading 上下文检查或在 `build_context_menu` 中对光标位于 heading 时显示该项）和“编辑/格式”菜单加 `Rename Heading and Update Links…`（`app_commands.inc` 命令表快捷键不设默认或设不冲突快捷键，标签走 i18n）。另加状态栏非模态提示（可选轻量版）：当文档修改导致某旧锚点消失且存在入站锚点链接时，`app->message` 提示“标题锚点已变，可运行‘重命名当前章节并更新链接’同步”——只在用户刚跑过手动改名预览取消后提示，不做持续噪音弹窗。

**Rollback**: 预览未应用前取消零副作用；已应用通过预览结果中的“撤销”或文件树/批次撤销恢复。代码按精确清单回滚。

**Verification**:
- [ ] Automated:
  ```powershell
  cmake --build build --target yamd_tests
  .\build\bin\yamd_tests.exe --filter TC-LNK-
  .\build\bin\yamd_tests.exe --max-level 3
  ```
- [ ] Manual：建 `a.md`（含两个同名标题）和 `b.md`（含指向 `a.md` 两个标题的链接）。在 `a.md` 右键第二个标题重命名，预览数字正确，确认后 `b.md` 两条链接分别指向正确的新锚点与旧锚点；Ctrl+Z 或批次撤销后完全恢复。

**Exit criteria**: `TC-LNK-201`…`204` 全过；`FR-PWR-003` 矩阵行标 `●`（V1 支持任意 Markdown 标题含重复标题消歧同步；自动在每次击键时静默改外链明确列为非目标）；标题与引用同步撤销测试通过；L1–L3 零失败。

---
### Step A06: 链接效率命令（复制章节链接、行内/引用式互转、清理未用定义、选区粘贴 URL） [ ]

**Size**: M
**Agent**: default
**FR / TC 前缀**: `FR-PWR-004` / `TC-LNK-`（编号 `TC-LNK-3xx`）
**依赖**: A04 `link_rewrite`（精确目的地与引用定义区间定位）。

**Context**:
- `clipboard_paste`（`src/shell/app.c` 约 4589 行）负责 Ctrl+V 的普通/富文本/图片分支；粘贴 URL 到选区只在该函数**纯文本剪贴板**分支最前面加一个窄条件判断，不能拦截图片剪贴板、HTML 富文本剪贴板或空选区。
- 引用式定义数据结构在 AST 中挂在 `doc->refs`（`md_internal.h` 的 `struct md_ref { label, url, title }`），它**不含定义在源码中的字节范围**；清理未用定义必须用 A04 `link_rewrite` 的“引用定义源码 span 扫描器”扩展返回完整定义行范围（含行尾换行与可选续行 title），不能按 `url` 字符串去删行。
- 链接行内形式语法：`[label](dest "title")`，图片 `![alt](dest "title")`；label 内的嵌套括号或链接、转义字符在互转时保持原始 label 源码（不要重建解码后的 label，避免丢格式/转义）。

**改动文件清单（精确 12 个，每行一个文件）**：

- `src/service/link_edit.h`
- `src/service/link_edit.c`
- `src/core/cmd.h`
- `src/core/cmd.c`
- `src/shell/app.h`
- `src/shell/app.c`
- `src/shell/app_commands.inc`
- `CMakeLists.txt`
- `tests/suite_file.c`
- `tests/suite_m11_app.c`
- `docs/02-feature-matrix.md`
- `src/service/i18n_zh.inc`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-004`）：
   - `TC-LNK-301`：复制光标所在标题链接：在标题行/标题子块内取所属 heading 可见文本作为 label（label 中 `]` 转义为 `\]`），目标为 `#slug`（命令“复制本节锚点链接”）或相对当前文档目录的目标文件相对路径+`#slug`（命令“复制指向该章节的链接”，跨文档引用场景用后者）；非标题块且无嵌套父标题时不生成并给提示（规则：取光标之前最近的上级 heading 作为章节标题，用户期望“指向所在章节”）。
   - `TC-LNK-302`：行内转引用式：3 个相同 `[A](x.md "t")` 共用一个新 label（取 label 规范化 slug 或 `ref-1`，若 label 与现有 ref label 冲突则追加数字），label 含中文时默认生成 `ref-1` 而不是拼音化猜测；生成定义统一追加到正文末尾（放在 Front Matter 之后、保留原文末尾换行风格；若文档已有 reference definitions 聚集区，插到最后一条定义之后），所有 inline link 节点替换为 `[原label源码][ref-1]`，图片同样支持但默认只处理 links（参数控制是否含 images，UI 弹选择框默认 links only）。展开后的链接 AST 可见文本、`url`、`title` 与转换前完全一致。
   - `TC-LNK-303`：引用式转行内：full/collapsed/shortcut 三种形式均展开为 `[原始label文本源码](dest "title")`（shortcut 若原文本是 `[foo]`，展开后是 `[foo](dest)`）；跳过定义本身不在 link node 上重复处理；转换后未再被引用的定义**保留**（由清理命令单独处理），AST 语义指纹等价。
   - `TC-LNK-304`：清理未使用引用定义：shortcut/collapsed/full 任一引用算“已使用”；未使用的 `[unused]: dest` 单行定义连同其空行收敛（最多收掉相邻一个多余空行，不吞掉段落间必要空行）被删除；代码块里的 `[fake]: x` 行不是定义绝不删除；嵌套在 blockquote/list 或复杂多行 title 的定义若不在本定位器安全支持范围内标记 skipped 并在结果报告计数，不强行删。未使用数为 0 时文档 `modified` 不变、撤销栈不增加空事务。
   - `TC-LNK-305`：选区粘贴 URL：非空选区 + 剪贴板去除首尾空白后是单个 `http://`、`https://` 或 `mailto:` 且无空格/换行（URI 内不允许空白字符）+ 光标选区不在代码块、Front Matter、已有链接 URL 内时，插入 `[选中源码](剪贴板URL)` 作为一次撤销事务；若选区本身已是完整 `[x](y)` 链接则降级普通粘贴（避免嵌套链接）；空选区/多行 URL/非 URL 剪贴板行为与现状 100% 相同。命令面板另提供显式命令 `Format Pasted URL as Link`（仅当剪贴板满足条件可用）。
2. [guided] 实现 `link_edit.h/.c` 纯文本转换函数（返回替换计划 `start/end/text` 数组或完整新文本 + 变更计数；优先返回 span 数组供 `yamd_doc_replace` 逆序执行并包在一个事务里），所有生成链接对含空格/括号的路径使用 `<...>` 包裹并转义 title 中的 `"`（或选用未被使用的 `'...'`/`(...)` 包裹，简单策略：title 含 `"` 时把 `"` 转义为 `\"`）。
3. [guided] 在 `link_rewrite` 中扩展引用定义结构带 `def_start/def_end`（整行含行尾）与 `cont_start/cont_end`（可选 title 续行范围）；只处理行首 0–3 空格、不在代码块/Front Matter/ blockquote 内的定义，复杂定义明确 skipped。
4. [guided] 在 `app.c` 注册 5 条命令处理（走 `app_commands.inc`、Edit/Format 或右键菜单合适分组，不设冲突默认快捷键）：
   - `Copy Link to Current Section`（生成相对路径+`#slug` 完整引用链接并写系统剪贴板，用 `shell` 现有剪贴板写入适配函数，查 `ui_cui.h`/`app.c` 现有 copy 调用）；
   - `Copy Anchor of Current Section`（仅 `#slug`）；
   - `Convert Inline Links to Reference`；
   - `Convert Reference Links to Inline`；
   - `Clean Up Unused Link Definitions`；
   - 另外在 `clipboard_paste` 纯文本分支加 D 中 `TC-LNK-305` 规则（不需新设置，或者加 Editor 偏好开关？保持无新设置、规则足够窄即可，行为测试断言普通粘贴零回归）。
   复制完成后在状态栏 `app->message` 显示已复制的链接文本摘要。
5. [exact] `CMakeLists.txt`、`i18n_zh.inc` 更新；`docs/02-feature-matrix.md` 新增 `FR-PWR-004`（`●`、`P2`、`EXT-A`）。

**Rollback**: 代码按精确清单回滚；粘贴新分支可通过测试开关或回滚提交恢复，用户文档内容未被工具永久改动（事务均可撤销）。

**Verification**:
- [ ] Automated:
  ```powershell
  cmake --build build --target yamd_tests
  .\build\bin\yamd_tests.exe --filter TC-LNK-
  .\build\bin\yamd_tests.exe --max-level 3
  ```
- [ ] Manual：选中一个词 Ctrl+V 粘贴 `https://example.com/a b`（带空格不自动包，应普通粘贴）与 `https://example.com/a`（生成链接）各试一次；运行行内转引用再转行内，检查往返语义与未用定义清理数量；对文档内标题执行复制章节链接粘贴到另一篇笔记可正确跳转。

**Exit criteria**: `TC-LNK-301`…`305` 全过；现有剪贴板测试零回归；`FR-PWR-004` 为 `●`；L1–L3 零失败。

---

### Step A07: Markdown 链接目标、标题锚点、脚注、引用 ID 与 Wiki 目标自动补全 [ ]

**Size**: M
**Agent**: default
**FR / TC 前缀**: `FR-PWR-005` / `TC-LNK-`（编号 `TC-LNK-4xx`）
**依赖**: A04 `link_rewrite` 路径归一化；前置计划工作区索引/大纲 anchor 函数（若用 A05 导出的 anchor 计算接口）；前置计划斜杆菜单弹窗组件如可复用则复用其视觉风格，不共用其触发状态机。

**Context**:
- 输入按键统一经过 `app.c` 的 `route_input`（或键盘分发入口，搜索 `yamd_editor_key` 调用处）和 IME 文本提交入口；补全弹窗必须在普通字符插入/回车/Tab 之前消费按键，且 IME composition 进行中（查 `shell` 或 `ui_cui` 的 IME composing 标志）只过滤展示、不抢方向键以外的确认键（稳妥规则：IME 组合态下除 Esc 外不拦截，避免破坏中文候选词选择）。
- 工作区文件列表需要包含非 Markdown 图片扩展（图片路径补全用于 `![alt](...)`），使用 A08 计划新增的 `yamd_workspace_walk_files` 会在 A08 才实现；为避免 A07 依赖后面的 A08，本步在 `src/service/workspace.h/.c` **提前实现通用文件遍历函数** `yamd_workspace_walk_files(root, visit, user)`（隐藏目录跳过、含所有普通文件、排除目录与 `.git` 等 VCS 目录，名字排序确定性，`walk_markdown` 改为它的 `.md` 过滤包装，保持原行为）。A08 直接复用，不再重复实现。
- 现有 `yamd_workspace_fuzzy_score`（`workspace.h`）可直接做候选 fuzzy 评分。

**改动文件清单（精确 15 个，每行一个文件）**：

- `src/service/md_completion.h`
- `src/service/md_completion.c`
- `src/service/workspace.h`
- `src/service/workspace.c`
- `src/shell/shell.h`
- `src/shell/shell.c`
- `src/shell/app.h`
- `src/shell/app.c`
- `src/core/cmd.h`
- `src/core/cmd.c`
- `CMakeLists.txt`
- `tests/suite_file.c`
- `tests/suite_m11_app.c`
- `docs/02-feature-matrix.md`
- `src/service/i18n_zh.inc`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-005`）：
   - `TC-LNK-401`：上下文判定（纯函数输入源码+caret offset）识别且仅在以下上下文激活：
     a) 行内链接/图片目的地 `](…)` 内（返回 query 子串范围，即光标前自 `(` 或空格后到光标的路径片段；若已有 `<` 则以 `<` 后为起点，遇 `>` 闭合不触发）；
     b) 在链接目的地内输入 `#` 后（模式为锚点补全，目标文件由 `(` 到 `#` 前解析出的相对路径确定；空路径表示当前文档）；
     c) `[^` 后未闭合的 `]` 前（脚注 label 模式，到 `]` 或空白/行尾为 query）；
     d) `][` 后未闭合 `]` 前（引用式 label 模式）；
     e) `[[` 后未闭合 `]]` 前（仅 `settings.wiki_links` 开启时激活 Wiki 目标模式；锚点子模式 `[[file#` 交给锚点候选）。
   - `TC-LNK-402`： fenced code block、indented code block、inline code span、HTML 注释、Front Matter 内五种上下文一律不触发（即使文本含 `](` 或 `[[`）；在链接 label `[...]` 内部不误判成 `](`。
   - `TC-LNK-403`：锚点候选来自目标文档实际 heading slug（去重或显示 `标题文本 → #slug`，插入的是 slug 而非中文标题可见串？插入 URL fragment 允许 UTF-8 中文锚点原样写或百分号编码——统一与现有链接点击解析兼容：**插入与索引 slug 相同的 UTF-8 字符串**，若 slug 含空格百分号编码空格）；脚注候选列出当前文档已有定义 label，过滤掉光标所在处已定义的自身 label（补全引用时不插入重复定义）；引用 ID 候选来自现有未使用 ref labels，选中只插入 label 文本（不自动新建定义）。
   - `TC-LNK-404`：路径补全候选相对**当前文档目录**生成 `../assets/pic.png` 或 `./sub/a.md`（若原输入以 `./` 开头则保持 `./` 前缀；含空格路径包裹 `<...>` 时补全结果替换 `<...>` 内区间并保留 `<>`）；图片模式（`![`）优先列出图片扩展文件和目录，普通链接模式优先列出 Markdown 文件（`yamd_workspace_is_markdown_name` 覆盖 `.md/.markdown/.mdown/.mkd/.qmd`）和目录，其他文件不隐藏但排后；输入绝对/相对前缀实时过滤。
   - `TC-LNK-405`：接受补全只替换 query 字节区间：当光标后紧跟的恰好是闭合 `]`、`]]` 或 `)` 时不重复插入闭合符，否则自动补上对应闭合符；一次插入是一个撤销事务；Esc 取消不修改文本。
2. [guided] 实现 `workspace.c` 的 `yamd_workspace_walk_files` 与 `walk_markdown` 包装重构，先跑既有 `suite_file.c` 遍历测试确认 `walk_markdown` 输出集合与顺序完全不变。
3. [guided] 实现 `md_completion.h/.c`：纯上下文解析器（用 AST 定位 code/front matter 排除区间 + 当前行内小状态扫描括号）与候选结构 `{insert_text, display_label, detail, kind, replace_start, replace_end}`；异步目录快照缓存（按工作区根 + 代际失效，后台生成候选 path 数组，打开弹窗期间文件名过滤全部在内存中做，单帧/单次按键工作量 <1ms 对 1 万文件）。
4. [guided] 在 `shell.h/.c` 增加紧凑补全浮层（借用斜杆菜单的卡片样式常量：候选主文本、右侧 detail 类型标签、选中高亮、无结果时不弹或显示“无匹配”在 1 秒后自动消失；最多绘制 10 条可见项，内部选中索引滚动窗口）。触发时机：
   - 每次文档 revision 改变后（或输入字符时）在 `app.c` 检查 caret 上下文，若命中则打开/更新补全列表；用户输入非上下文闭合字符时自动关闭（如按空格、`)`、`]` 后不在 query 状态时关闭）。
   - 优先级：若现有链接确认/自动配对菜单或斜杆菜单正打开，普通打字触发让位（斜杆菜单只在线首 `/` 触发，与 `](` 天然互斥）；手动触发命令强制重新评估。
   - 按键消费顺序在 `route_input` 中排在斜杆菜单之后、普通光标移动/字符插入之前：Up/Down 移动选中、Tab 或 Enter 接受（Enter 接受后是否换行？补全弹窗打开时 Enter 只接受不换行）、Esc 关闭并吞掉该次 Esc（避免同时触发编辑器 Esc 清除选区/其他行为，弹窗标志加入模态/浮层按键短路列表）。
5. [exact] 更新 `CMakeLists.txt`、`i18n_zh.inc`（候选类型标签如 `Heading`、`Image`、`Footnote`）与 `docs/02-feature-matrix.md` 的 `FR-PWR-005`（`●`、`P2`、`EXT-A`）。

**Rollback**: 补全是纯内存交互，回滚代码即可；通用遍历函数若回滚需一并回滚 `walk_markdown` 包装，按本步同一提交整体 revert 保证一致。

**Verification**:
- [ ] Automated:
  ```powershell
  cmake --build build --target yamd_tests
  .\build\bin\yamd_tests.exe --filter TC-LNK-
  .\build\bin\yamd_tests.exe --max-level 3
  ```
- [ ] Manual：在临时工作区打开 `notes/a.md`，输入 `![](` 验证图片路径补全与中文路径 `<...>` 插入；输入 `[](` 再按 `#` 验证另一文档锚点补全；输入 `[^`、`][`、`[[` 验证各自候选；代码块内输入同样字符不弹窗；中文输入法候选窗口打开时按 1/2 选词不被补全截获。

**Exit criteria**: `TC-LNK-401`…`405` 全过；`walk_markdown` 既有测试全过；`FR-PWR-005` 为 `●`；L1–L3 零失败。

---

### Step A08: 文档库健康检查核心（断链/锚点/图片/附件、孤立文档、未使用图片与歧义锚点） [ ]

**Size**: L
**Agent**: default
**FR / TC 前缀**: `FR-PWR-006`（本步先建矩阵行标 `◐`，A09 完成面板后升 `●`）/ `TC-HLT-`
**依赖**: A04 `link_rewrite` 目标解析；A05 导出的标题 slug 计算；A07 实现的 `yamd_workspace_walk_files`；`yamd_workspace_is_markdown_name`（覆盖 `.md/.markdown/.mdown/.mkd/.qmd`）。

**Context**:
- 纯分析模块 `src/service/workspace_health.h/.c` **不自行遍历目录或打开窗口**：调用方传入快照（工作区 Markdown 文件 `{abs_path, rel_path, utf8_text}`、工作区图片文件绝对路径列表、一个 `exists(user, abs_path)` 回调用于附件/图片存在性判断）与选项，输出可释放的 issue 数组。后台扫描器在 A09 组装快照；本步可用纯内存 fixture 测全部规则。
- 外部 URL（`scheme://`、`mailto:`、`tel:` 等）与纯 `#anchor` 本文件链接区分处理；纯 `#anchor` 在当前文档找 slug。本地链接路径在 Windows 按大小写不敏感规范化比较（与 `app.c` 的 `app_same_path` 规则一致），POSIX 按大小写敏感比较；统一封装一个 `health_path_equal` 内部静态函数并在跨平台测试中按宏分支断言。
- 大文件与二进制保护：非 Markdown 附件存在性只用 `exists`，不读内容；Markdown 单文件 >16 MiB 在后台扫描阶段跳过正文解析并记录 `skipped_large_files` 计数，不崩溃也不把其未解析链接误报为断链。

**改动文件清单（精确 7 个，每行一个文件）**：

- `src/service/workspace_health.h`
- `src/service/workspace_health.c`
- `CMakeLists.txt`
- `src/shell/app.c`
- `tests/suite_file.c`
- `tests/suite_m11_app.c`
- `docs/02-feature-matrix.md`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-006`）：
   - `TC-HLT-001`：失效文档链接与附件链接：指向不存在 `.md` 的 `[x](missing.md)` 报 `BROKEN_DOC_LINK`；指向不存在非 Markdown 文件（pdf/zip 等本地附件）报 `BROKEN_ATTACHMENT`；`yamd_workspace_is_markdown_name` 的五种扩展（`.markdown`、`.qmd` 等）都能被识别为有效目标文档而非断链；相对路径含 `./`、`../`、`<...>`、百分号编码空格均解析正确。
   - `TC-HLT-002`：失效锚点：`[x](a.md#不存在)` 与 `a.md` 内部 `[x](#不存在)` 报 `BROKEN_ANCHOR`；目标为某文档的链接没有 fragment 不报 anchor 错；目标文档本身已 `BROKEN_DOC_LINK` 时只报文档断链，不再对同一链接重复报第二条 anchor 断链（issue 去重键 `(file, link_dest_start, kind)`）。
   - `TC-HLT-003`：失效图片：Markdown 直接图片、引用式图片（A04 补齐）与 HTML `<img src>` 指向不存在的本地图片报 `BROKEN_IMAGE`；远程 `https://...` 图片不报断图也不触发任何网络调用（用注入 `exists` 回调计数断言外部 URL 调用 `exists` 次数为 0）。
   - `TC-HLT-004`：孤立文档：没有任何**其他** Markdown 文档链接到它（自己链接自己不算入站）的文档标为 `ORPHAN_DOCUMENT`（severity = info，不是 error）；`README.md`、根目录 `index.md` 以及用户配置的 ignore globs（如 `daily/**`）默认不报孤立；只被另一篇孤儿文档链接的节点也算“无有效根可达”吗？V1 规则定为**直接入站计数为 0 即孤立**（简单可解释），并在 UI 文案写清“未被其他文档直接链接”；不以递归图可达性混为一谈。
   - `TC-HLT-005`：未使用本地图片：工作区图片文件（至少覆盖 `yamd_image_path_is_image` 认定的扩展，另加 `.gif/.svg/.webp/.avif/.bmp` 以 `image_manage` 现有判断为准）若未被任何被解析的 Markdown 图片引用（或链接形式直接指向它也算被使用！例如 `[下载图](a.png)` 也是使用——规则：**任何有效本地文件链接目的地解析到该图片绝对路径都算使用**，避免误报）则报 `UNUSED_IMAGE`（severity = info）；隐藏目录图片不参与检查；ignore globs（如 `assets/keep/**`）排除。
   - `TC-HLT-006`：重复标题/歧义锚点提示：当某文档内同一 slug 基值（去掉 `-1` 序号后的基础 slug）出现 2 次及以上，且工作区存在链接指向该基础 slug（未带 `-1`）时，报告一条 `AMBIGUOUS_ANCHOR`（info，附候选标题行号数组），说明它解析到第一个匹配标题；没有入站引用时不刷重复标题噪音。
   - `TC-HLT-007`：性能与取消：5000 篇文档、每篇 50 链接的内存 fixture 完整分析在基准阈值内完成（Debug 放宽，测试只断言 O(N·L) 行为与无平方级去重：内部用哈希表存 `abs_path` 与标题 slug 集合，不用两两嵌套 strcmp），取消标志在文件循环中检查并返回“部分结果未完整，不用于自动修复”状态。
2. [guided] 实现 `workspace_health.h/.c`：
   - `yamd_ws_issue_kind` 枚举：`BROKEN_DOC_LINK`、`BROKEN_ANCHOR`、`BROKEN_IMAGE`、`BROKEN_ATTACHMENT`、`ORPHAN_DOCUMENT`、`UNUSED_IMAGE`、`AMBIGUOUS_ANCHOR`。
   - 每条 issue 字段：`kind`、`severity`（warning/info）、`source_path`（问题所在文档，或孤立文档自身路径、未使用图片自身路径）、`byte_start/byte_end`（链接/图片目的地或标题位置 span，供点击跳转；文件级 issue 填 0）、`line`（1-based）、`target_path`（解析后的目标绝对路径或原 target 串）、`message`（malloc 字符串，英文或本地化由调用方格式化，核心层存结构化参数以便 i18n）、`fix_kind`（`NONE` / `REPLACE_LINK_TARGET`）。
   - 核心分析纯函数接收所有快照与 `exists` 回调、`cancel` 指针，输出 issue 数组与统计计数（扫描文件数、跳过超大文件数、各类计数）；提供 `_free`。内部用开放寻址或链式哈希桶索引规范化绝对路径和每文件 slug→行号列表，保证 O(N) 平均复杂度。
3. [guided] 在 `app.c` 增加后台健康扫描任务骨架（与现有 search background job 相同的线程/轮询模式：工作线程遍历目录和读文件、解析纯内存文本；打开文档若缓冲 `modified` 则使用缓冲快照文本副本——UI 线程先短暂复制打开文档文本与路径列表再启动 worker，worker 绝不直接读 `yamd_doc*`；完成后把快照和结果留在 app 私有缓存，revision/代际校验由 A09 UI 读取）。

**Rollback**: 纯只读分析，零用户数据副作用；代码按清单 revert。

**Verification**:
- [ ] Automated:
  ```powershell
  cmake --build build --target yamd_tests
  .\build\bin\yamd_tests.exe --filter TC-HLT-
  .\build\bin\yamd_tests.exe --max-level 3
  ```
- [ ] Manual：本步为后台核心，可通过测试报告确认 5000 文件 fixture 耗时与内存释放正常（开 `--timings` 观察 `TC-HLT-007`）。

**Exit criteria**: `TC-HLT-001`…`007` 全过；`exists` 回调对远程 URL 零调用；外部链接零网络请求；`FR-PWR-006` 矩阵行存在且为 `◐`；L1–L3 零失败。

---

### Step A09: Health 侧栏面板、跳转定位与确定性断链一键修复（批次预览） [ ]

**Size**: M
**Agent**: default
**FR / TC 前缀**: `FR-PWR-006`（完成 V1 面板与修复后升 `●`）/ `TC-HLT-`（编号 `TC-HLT-1xx`）
**依赖**: A08 健康分析核心与后台任务骨架；A03 批次预览与写回引擎；A05 slug/候选锚点。

**Context**:
- 侧栏现有 **4 个**面板，代码中有明确的范围检查与魔数，新增第 5 个面板必须全部改到（以下均已核实）：
  - `src/shell/shell.h` 约 118 行：`YAMD_SIDEBAR_OUTLINE=0`、`FILES=1`、`TREE=2`、`SEARCH=3`，末尾新增 `YAMD_SIDEBAR_HEALTH = 4`（保留 `YAMD_SIDEBAR_SEARCH` 作为“最后一个旧面板”的既有判断要逐一审查，不能直接把所有 `<= YAMD_SIDEBAR_SEARCH` 机械改成 `HEALTH` 导致“文件搜索快捷键逻辑”把 Health 也当成 Search）。
  - `src/shell/shell.c`：`k_sidebar_titles[4]`（约 937 行）、面板越界钳制（约 2050 行 `panel > YAMD_SIDEBAR_SEARCH`）、`switch(panel)`（约 2073–2076 行）、侧边栏导航条按钮与窄屏 rail（搜索 `k_sidebar_titles`、`YAMD_SIDEBAR_SEARCH` 出现的每一处）。
  - `src/shell/app.c`：`panel > YAMD_SIDEBAR_SEARCH`（约 1866 行）、`panel <= YAMD_SIDEBAR_SEARCH`（约 5936 行）、`YAMD_CMD_SIDEBAR_*` 映射（约 7175–7178 行的 if/else 链末尾默认 else 分支把其他值都映射成 SEARCH，新增 HEALTH 后必须加显式分支，不能让未知命令落到 SEARCH）。
  - `src/service/session.h`（约 20 行注释 `0..3`）与 `src/service/session.c`（约 186 行 `session->sidebar.panel <= 3` 校验）：改为 `0..4` / `<= 4`（或 `< 5`），旧会话不受影响，损坏会话 `panel=99` 仍回退默认。
  - `src/core/cmd.h` / `cmd.c` 加 `YAMD_CMD_SIDEBAR_HEALTH`（label `"Health"`，菜单 View 下与其他侧栏面板同组，分配默认快捷键前搜索现有快捷键表确认无冲突，或先不设默认快捷键）。
- “修复”只允许**确定性候选**：
  - `BROKEN_DOC_LINK` / `BROKEN_IMAGE`：目标旧链接 basename（文件名部分）在工作区全路径候选中**唯一同名**存在，且链接原来写的是相对路径（例如移动了文件夹导致目录前缀变了）→ 候选新路径生成正确相对路径；有 0 个或 ≥2 个同名文件时 `fix_kind=NONE`，只提供“打开搜索/复制路径/在文件管理器查找”按钮，绝不弹下拉盲猜后自动批量写。
  - `BROKEN_ANCHOR`：目标文档中所有标题 slug 规范化后与目标 fragment 完全相等（例如大小写或旧 slug 差 1 个字符不算相等，必须**精确相等**才算确定性——那什么情况下 anchor 断链能自动修？只有“目标 fragment 大小写与现有 slug 不同且该大小写折叠形式唯一匹配”或“目标链接指向旧 fragment 且 A05 有明确重命名映射记录”才确定；其余只给候选下拉供用户**单条手动选**，手动选择不进“一键批量修复”）。批量修复按钮默认仅勾选“同 basename 唯一文件”类修复，锚点需逐条从候选下拉选定后才进入预览。

**改动文件清单（精确 15 个，每行一个文件）**：

- `src/shell/shell.h`
- `src/shell/shell.c`
- `src/shell/app.c`
- `src/service/session.h`
- `src/service/session.c`
- `src/core/cmd.h`
- `src/core/cmd.c`
- `src/shell/app_commands.inc`
- `src/service/workspace_health.h`
- `src/service/workspace_health.c`
- `tests/suite_file.c`
- `tests/suite_shell.c`
- `tests/suite_m11_app.c`
- `docs/02-feature-matrix.md`
- `src/service/i18n_zh.inc`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-006`）：
   - `TC-HLT-101`：`session` 对 `sidebar.panel = 4`（Health）正常序列化/反序列化往返；`panel = 5`、`99` 损坏值仍按原规则钳制/视为无会话（先读 `session.c` 现有越界行为并匹配既有测试预期）；v1/v2 旧会话默认恢复 Outline 不报错。
   - `TC-HLT-102`：侧栏第 5 项 `YAMD_SIDEBAR_HEALTH` 可通过命令 `YAMD_CMD_SIDEBAR_HEALTH` 打开，`app.c` 范围钳制接受 4，命令映射不会落回 Search；窄窗口 rail 与宽窗口 nav strip 都显示 5 个按钮且图标/标签不为 NULL。
   - `TC-HLT-103`：确定性候选纯函数：工作区有且仅有一个 `guide.md`（位于 `docs/guide.md`），断链写 `old/guide.md` → 生成正确相对路径候选且 `fix_kind=REPLACE_LINK_TARGET`；工作区有两个不同目录的 `guide.md` → `fix_kind=NONE`；大小写折叠唯一锚点匹配可给单候选，锚点候选不自动进批量默认勾选集。
2. [guided] 改完第 5 面板所有枚举、switch、nav、session 范围；Health 面板 UI 包含：
   - 顶部工具条：“扫描 / 重新扫描”按钮、扫描状态（“索引更新中…”/“上次扫描 HH:MM:SS · N 个问题”）、按严重度/类型过滤下拉或一组紧凑 toggle chips（全部、断链、图片、孤立、未使用图片、其他）、ignore glob 设置入口（可先用一个小输入框存内存会话选项，不落私有工作区文件）。
   - 问题列表（虚拟列表或分页渲染，最多渲染可见行）：图标/颜色区分 warning/info（`ORPHAN_DOCUMENT` 与 `UNUSED_IMAGE` 明确显示“提示”而非错误红色叉），每行显示相对文件路径、行号与简短说明；右侧对可修复项显示复选框（仅确定性修复可选）。
   - 点击行：若 `source_path` 是 `.md` 用现有 `yamd_app_open` 打开并跳到 `byte_start`（通过 A01 精确 span 定位接口，打开后设置选区/高亮并滚动可见；若是未使用图片文件则调用 `yamd_process_reveal` 在文件管理器中显示，或双击才 reveal，单击只选中行避免乱跳）。
   - 底部/顶部操作按钮：“预览所选修复（N）”→ 把选中的 `REPLACE_LINK_TARGET` 转成 A02/A03 替换预览弹窗（预览标题为“修复链接”，复用 A03 逐文件/逐块勾选与应用/撤销全流程）；“复制问题清单”把过滤后的文本清单放剪贴板；对选中行提供“打开文件”和“在文件管理器中显示”按钮（**不提供删除孤立文档或删除未使用图片按钮**）。
3. [guided] 健康扫描与文档编辑同步：文档 revision 变化后把当前健康结果标记 `stale=1`（顶部提示“文档已修改，结果可能已过期”并自动防抖 500ms 触发增量/全量后台重扫，不要每击键扫全盘）；重扫进行中保留旧列表但禁用批量修复按钮，直到新快照与索引代际一致后启用。
4. [guided] 同步 `session.h` 注释与 `i18n_zh.inc`，`FR-PWR-006` 升 `●` 并写明“V1 不联网检查外部 URL、不提供一键删除文件、模糊候选不自动批量修复”。`docs/03-interaction-layout.md` 的“四个面板 → 五个面板”文字更新留到 Stage A 收尾门禁纯文档提交（已在文件清单说明）。

**Rollback**: 新增第 5 面板不改变既有 0–3 枚举值，代码回滚后旧 session 文件若已存 panel=4，回滚后的旧二进制会按 `<=3` 规则回退 Outline，安全无崩溃。用户数据由 A03 预览与批次撤销保护。

**Verification**:
- [ ] Automated:
  ```powershell
  cmake --build build --target yamd_tests
  .\build\bin\yamd_tests.exe --filter TC-HLT-
  .\build\bin\yamd_tests.exe --max-level 3
  ```
- [ ] Manual：打开一个含断链（两个同名目标文件歧义、一个移动目录导致的唯一 basename 断链）、一个孤儿 `.md`、一张未使用 `.png` 和远程图片的临时工作区。Health 面板分类计数正确、远程图片不报断链；单击断链跳到正确行并高亮；歧义项不可勾自动修复，唯一 basename 项可勾选并在预览后修复成功；未使用图片可“在文件管理器中显示”且无删除按钮。

**Exit criteria**: `TC-HLT-101`…`103` 全过；旧 session 兼容测试与全量 L1–L3 通过；`FR-PWR-006` 为 `●`；侧栏 0–3 原有面板功能与快捷键行为无回归。

---

### Step A10: 未链接提及检测与确认后批量建立链接 [ ]

**Size**: M
**Agent**: default
**FR / TC 前缀**: `FR-PWR-007` / `TC-HLT-`（编号 `TC-HLT-2xx`）
**依赖**: A03 替换预览引擎与弹窗；A04 相对链接路径生成；A08 后台快照采集。

**Context**:
- 未链接提及 = 文档正文中出现了另一篇工作区文档的标题词（或文件名去扩展名词），但当前没有被 Markdown 链接包裹。它容易误伤普通高频词（如 `设计`、`test`、`note`），因此必须保守匹配 + 全量预览勾选。
- 跨步骤小重构（按规则在此明确说明）：A03 中在 `shell.c`/`app.c` 实现的“替换预览 modal”（显示 `yamd_ws_batch_preview` 及 `text_diff` hunk、允许逐文件/hunk 勾选、调用 A02 应用）目前是服务于 Search Replace 的内部状态/函数。本步**把预览 modal 的状态从 Search 专用字段中抽成通用 `yamd_batch_preview_ui` 结构**（放在 `shell.h` 或新内部头？为守文件预算直接放 `shell.h` 现有 preview 结构定义处并复用），展示标题字符串由参数传入（替换预览传 `"Replace Preview"`，本步传 `"Create Links from Mentions"`），应用回调统一调用 A02 `yamd_app_apply_ws_batch`。A03 既有测试必须在重构后不改断言语义全过。
- 候选词生成规则：
  - 来源只取 Markdown 文档的**文件名 stem**（去掉 `.md` 等 `yamd_workspace_is_markdown_name` 扩展后的文件名）以及文档一级标题 H1 文本（可选开关，默认只用文件名 stem，减少歧义；UI 复选框“同时匹配文档 H1 标题”默认关）。
  - 最小长度：ASCII 词至少 4 个字符（`rust`、`react`、`linux` 可匹配，`go`、`ai` 不匹配），CJK 连续词至少 2 个汉字；去掉扩展后长度不足的 stem 跳过。
  - 停用词过滤：内置短黑名单（如 `readme`、`index`、`todo`、`note`、`notes`、`test`、`untitled` 大小写不敏感）默认不作为提及词；用户文件名恰为 `notes.md` 时可接受不出现在建议列表。

**改动文件清单（精确 15 个，每行一个文件）**：

- `src/service/unlinked_mentions.h`
- `src/service/unlinked_mentions.c`
- `src/shell/shell.h`
- `src/shell/shell.c`
- `src/shell/app.h`
- `src/shell/app.c`
- `src/core/cmd.h`
- `src/core/cmd.c`
- `src/shell/app_commands.inc`
- `CMakeLists.txt`
- `tests/suite_file.c`
- `tests/suite_m11_app.c`
- `docs/02-feature-matrix.md`
- `src/service/i18n_zh.inc`
- `README.md`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-007`）：
   - `TC-HLT-201`：目标文档 `Cognee.md` 在另一篇 `notes.md` 正文出现 `Cognee` 时产生候选 span；如果 `notes.md` 已经是 `Cognee.md` 本身（目标文档匹配自己的名字）不产生；同一 span 不被同一目标重复报告。
   - `TC-HLT-202`：排除上下文：fenced/indented code、inline code、已有链接的 label 与 URL 内部、图片 alt/URL、Wiki 链接、HTML 标签属性内、Front Matter、URL 裸文本内部出现目标词均不生成候选（避免嵌套链接和破坏 URL）。
   - `TC-HLT-203`：词边界：ASCII 目标 `Rust` 在 `Rustacean`、`trust`、`my_rust` 中不匹配，在 `Rust.`、`(Rust)`、` Rust ` 中匹配（Unicode 字母/数字与 `_` 都视为词内字符，不只用 ASCII `is_word_byte`）；CJK 目标 `果冻猫` 在 `一只果冻猫趴在窝里` 中可匹配（CJK 无空格分词，按连续非重叠从左到右优先匹配，若两个不同目标在同一位置重叠如 `果冻` 与 `果冻猫`，取**更长匹配**且不重叠，平局时目标路径字典序小者优先并记录冲突计数）。
   - `TC-HLT-204`：最短长度与停用词规则生效（`go`/`AI`/`notes.md` stem 不产生）；同名 stem 两篇目标文档 `a/guide.md` 与 `b/guide.md` 都存在时，正文 `guide` 匹配仍给出候选但 `ambiguous=1`、默认不勾选，预览中展示目标相对路径由用户手动勾选确认后才写。
   - `TC-HLT-205`：默认转换为标准 Markdown 链接 `[原文本](相对目标文档路径)`（若用户选择 Wiki 链接选项且 `wiki_links` 开启则输出 `[[目标路径 stem|原文本]]` 或 `[[target]]`——V1 提供下拉“链接格式：Markdown / Wiki（仅 Wiki 模式可用）”，默认标准 Markdown；路径含空格用 `<...>`），保留提及原文本作为 label，一次应用后点击链接能跳回目标文档。
2. [guided] 实现 `unlinked_mentions.h/.c`：纯函数输入全部 Markdown 文件快照 `{abs_path, rel_path, stem, text}` 与选项（min_ascii、include_h1、exclude_globs、停用词扩展列表），用哈希集/长度分桶索引候选词（按词长降序做非重叠扫描，或先收集所有命中 span 再按“长度降序、起点升序”贪心选互不重叠 span），每个输出 `{source_path, start, end, target_path, ambiguous}`。代码/链接排除区间通过 A04/A01 已有的 AST 区间提取工具获得（若 A01/A04 的区间收集函数是各自 static，提取到 `link_rewrite.h` 导出共用 `yamd_link_collect_exclusion_ranges`，不要复制第三份代码）。
3. [guided] 完成上述 A03 预览 modal 通用化重构（Context 写明范围），先跑 `TC-WX-` 全过再继续。新增 `Link Unlinked Mentions…` 命令：无工作区或正在索引时给状态提示；后台计算候选后打开通用预览 modal（默认勾选**非歧义**候选所在替换项，歧义项显示目标路径后缀且默认未勾选，用户可展开逐条勾选）；确认后走 A02 批次引擎写入并支持“撤销上次批量修改”。Markdown 路径 label 用源码原文本区间替换，插入 `[原文本](相对路径)`，多个候选在一个文件内逆序替换。
4. [exact] `docs/02-feature-matrix.md` 新增 `FR-PWR-007`（`●`、`P2`、`EXT-A`）；更新 `README.md` 增加 EXT-A 简介（中文主 README 按现有风格精简列出：跨文件搜索替换与正则/作用域过滤、改名联动更新链接、锚点重命名同步、链接补全与链接命令、Health 面板与未链接提及）；`i18n_zh.inc` 按字节序补齐新源串。

**Rollback**: 通用预览重构与 A10 功能在同一提交内 revert 即可保持一致；已写入链接通过批次撤销恢复。

**Verification**:
- [ ] Automated:
  ```powershell
  cmake --build build --target yamd_tests yamd
  .\build\bin\yamd_tests.exe --filter TC-WX-
  .\build\bin\yamd_tests.exe --filter TC-HLT-
  .\build\bin\yamd_tests.exe --max-level 3
  ```
- [ ] Manual：在工作区放 `果冻猫.md`、`Rust 指南.md`（文件名含空格），另一篇 `阅读.md` 正文含“一只果冻猫喜欢 Rust 和果冻猫饼，代码里也有果冻猫 `果冻猫`”。运行“从未链接提及建立链接…”，确认只选中代码外的果冻猫和 Rust 指南对应项、默认链接不含代码块与链接内部，预览应用后 Ctrl+Z 全恢复。

**Exit criteria**: `TC-HLT-201`…`205` 全过；A03 替换预览全部测试零回归；`FR-PWR-007` 为 `●`；Stage A 所有 FR-PWR-001…007 为 `●`（或明确说明未完成子集的 `◐`？**Stage A 门禁要求 001–007 全部为 `●`**）。

---

## Stage A 收尾门禁（执行者在 A10 提交后、开始 B01 前逐项执行）

1. 确认 Progress Log 中 A01–A10 全部为 `[x]`，且每个步骤只有一个逻辑意图和对应本地提交；若有 `[SKIP]` 或遗留 `[>]`，Stage A 门禁不通过。
2. 跑完整构建、L1–L4 全量测试、CTest 与追踪脚本，并对 `FR-PWR-001`…`007` 做 JSON 断言（下面命令一次给出，PowerShell 执行）：

```powershell
cmake --build build
.\build\bin\yamd_tests.exe --max-level 4 *> build\verify\stage-a-tests.log
if ($LASTEXITCODE -ne 0) { throw "Stage A full tests failed" }
ctest --test-dir build --output-on-failure
if ($LASTEXITCODE -ne 0) { throw "Stage A ctest failed" }
python tools/verify/m11_traceability.py --run-log build/verify/stage-a-tests.log --out build/verify/traceability-stage-a.json
python -c "import json,sys; d=json.load(open('build/verify/traceability-stage-a.json',encoding='utf-8')); want={'FR-PWR-00%d'%i for i in range(1,8)}; bad=[r['id'] for r in d['items'] if r['id'] in want and (not r['explicit_tests'] or r['explicit_missing_from_log'] or r['explicit_failed_tests'])]; found={r['id'] for r in d['items'] if r['id'] in want}; print('missing=',sorted(want-found),'unverified=',sorted(bad)); sys.exit(1 if bad or want!=found or not d['run_log_summary_0_failed'] else 0)"
if ($LASTEXITCODE -ne 0) { throw "Stage A traceability gate failed" }
```

3. 在 Review Log 记录 Stage A 实际完成日期、三平台中已实测的平台（本机 Windows 必测；Linux/macOS 若无可运行环境在 Review Log 写明未实测原因，不伪造结果）以及 A03 预览通用化重构后的接口签名，供后续步骤冷启动参考。
4. 同步布局文档并做一次纯文档提交：在 `docs/03-interaction-layout.md` 把侧栏面板数由 4 更新为 5（新增 Health 面板、子页签 `Links`/`Lint` 与面板快捷键/菜单项说明），核对 `README.md` 功能清单与 Stage A 一致。若这两个文件没有用户在计划外未提交的预存改动，用 `git add -- docs/03-interaction-layout.md README.md`（仅限本轮未暂存其它文件时）提交 `docs(stage-a): update sidebar and workflow docs`；若发现预存改动则只写工作区并在 Review Log 记录，绝不混入提交。

---
## Stage B — 写作效率、模板片段与长文/多窗导航（EXT-B，11 步）

**阶段目标**：把重复写作结构沉淀为可共享的普通 `.md` 模板与片段，配合补全后的斜杆/面板动态入口减少重复输入；再用折叠、章节聚焦、同文档/跨文档分屏、联动滚动与固定标签支撑长文与双栏写作。
**阶段门禁**：Stage A 收尾门禁通过后才启动 B01。Stage B 完成前不得开始 Stage C。

### Step B01: 模板引擎（普通 `.md` 模板、变量、转义与停靠点展开） [ ]

**Size**: M
**Agent**: default
**FR / TC 前缀**: `FR-PWR-008`（本步建矩阵行标 `◐`，B03 管理器与新建流程完成后升 `●`）/ `TC-TPL-`
**依赖**: 无 UI 依赖；只依赖 `core/utf8` 与现有字符串/FS 工具。

**Context**:
- 本步是纯模块 `src/service/template.h/.c`，不碰窗口、不直接读系统剪贴板（剪贴板文本由调用方作为参数传入，测试传固定字符串）、不直接取系统时钟（时间结构体作为参数传入，保证测试确定）。
- 语法严格采用 D7 最终口径：
  - 变量：`${title}`、`${date}`、`${date:格式}`、`${time}`、`${clipboard}`、`${selection}`、`${workspace}`、`${filename}`。格式串支持 token `YYYY`、`MM`、`DD`、`HH`、`mm`、`ss`，其余字符原样复制（例如 `YYYY年MM月DD日`）。
  - 停靠点：`${1:默认文本}`…`${9:默认文本}`、`${1}`…`${9}`（等价简写 `$1`…`$9`）、`${0}`（等价 `$0`）。默认文本支持 `\}`、`\$`、`\\` 转义，不支持嵌套 `${`（若出现未转义嵌套，解析器给出警告并把内层当普通字符或报错？**选明确拒绝该模板并给出错误偏移**更安全，不让用户得到半展开的坏模板）。
  - 转义：`\$` 输出字面 `$` 且不触发后续变量/停靠点解析（因此 `\${title}` 输出字面 `${title}`）。未知变量如 `${unknown}` 原样保留并记入 `unknown_vars[]` 警告列表；孤立 `}` 或普通文本原样输出。

**改动文件清单（精确 5 个，每行一个文件）**：

- `src/service/template.h`
- `src/service/template.c`
- `CMakeLists.txt`
- `tests/suite_file.c`
- `docs/02-feature-matrix.md`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-008`）：
   - `TC-TPL-001`：全部内置变量展开准确；`${date:YYYY-MM-DD}`、`${date:YYYY年MM月DD日 HH:mm}`、`${time}` 使用传入时间字段；`${title}`/`${workspace}`/`${filename}` 含 UTF-8 中文正确复制；`${clipboard}` 含换行与 `$1` 字符串时**不再二次展开**其中的 `$1`（单遍流式扫描，不循环对结果再跑替换器）。
   - `TC-TPL-002`：停靠点位置精确：`A${1:foo}B${2}C${1:bar}${0}D` 展开后文本为 `AfooBCbarD`，索引 1 的两个停靠点 span 分别为 `[1,4)`（选中 `foo`）和 `[7,10)`（选中 `bar`，偏移按真实字节核对），索引 2 在 B/C 之间，`$0` final offset 指向末尾 `D` 前；按编号升序排列，编号内按出现顺序排列；省略 `${0}` 时最终落点规则（D7：落到最后一个停靠点之后，即最后一个停靠点 `end`；无停靠点则为文本末尾）。
   - `TC-TPL-003`：转义与未知项：`\$1` 输出 `$1`（不是停靠点）、`\${title}` 输出 `${title}`（不是变量）；`${unknown}` 原样保留且 `unknown_count==1`；空模板、纯停靠点、默认文本含换行或中文均正确；`\${1:a\}b}` 解析为默认文本 `a}b`（验证 `}` 转义后闭合边界正确）。
   - `TC-TPL-004`：错误处理：未闭合 `${1:abc`、默认文本内嵌套未转义 `${2:x}`、参数数超 32/文本超 8 MiB 上限时返回 0 并给出 1-based 错误偏移与英文错误信息（供上层 `YAMD_T` 包装），调用方传入的部分输出安全释放、不泄漏。
   - `TC-TPL-005`：内置 5 模板内容完整性：Meeting（会议记录，含参会人、议题、结论、待办 `${1:行动项}` 与 `${0}`）、Daily（每日笔记，含 `${date}` 标题、今日重点与记录区）、Reading（读书笔记，含书名/作者/摘录/感想）、TechDesign（技术设计，含背景/目标/非目标/方案/风险/验收）、Note（通用笔记）；中英文界面（参数 `lang_zh` 0/1）各有完整版本，且五个模板自身都能通过展开器无错误展开（内置模板源码含 Front Matter `title` 时提供可选 `strip_front_matter` 参数剥离或保留——**规则固定：内置模板不内嵌 `---` Front Matter，正文直接从标题开始**，方便直接插入当前文档）。
2. [guided] 定义并实现 `template.h/.c`：
   - `yamd_template_time {int year, mon, day, hour, min, sec;}`、`yamd_template_context {const char *title, *clipboard, *selection, *workspace, *filename; yamd_template_time time;}`。
   - `yamd_template_stop {int index; size_t start, end; int has_default;}`、`yamd_template_expansion {char *text; size_t len; yamd_template_stop *stops; size_t stop_count; size_t final_offset; int has_explicit_final; char **unknown_vars; size_t unknown_count;}`。
   - 核心函数：`int yamd_template_expand(const char *src, size_t len, const yamd_template_context *ctx, yamd_template_expansion *out, size_t *err_off, char *err, size_t err_cap)` 与 `void yamd_template_expansion_free(...)`；`yamd_template_builtin(int kind, int lang_zh)` 返回 `const char *` 常量。
   - 单遍扫描器维护 `md_buf` 或等价动态缓冲与 `stops` 动态数组：扫描时直接记录剥离标记后写入缓冲的精确字节位置；对 `\$` 先识别转义；遇到 `${` 后严格匹配到对应 `}`（仅在 `${N:...}` 分支里按 `\}` 规则找闭合括号）。
3. [exact] 加入 `CMakeLists.txt` 的 `yamd_core`，`docs/02-feature-matrix.md` 建 `FR-PWR-008` 行（`◐`、`P2`、`EXT-B`，设计要点写明模板引擎与 5 内置模板已完成，管理器/新建流程 B03 补齐）。

**Rollback**: 纯增量模块与测试，代码按精确清单 revert。

**Verification**:
- [ ] Automated:
  ```powershell
  cmake --build build --target yamd_tests
  .\build\bin\yamd_tests.exe --filter TC-TPL-
  .\build\bin\yamd_tests.exe --max-level 3
  ```
- [ ] Manual：本步纯引擎，无需手测窗口；查看 `TC-TPL-005` 断言内置模板展开结果非空且五个模板无错误。

**Exit criteria**: `TC-TPL-001`…`005` 全过；`FR-PWR-008` 行存在且为 `◐`；L1–L3 零失败。

---

### Step B02: 片段文件解析与基于多选区的停靠点会话（Tab 同步占位） [ ]

**Size**: L
**Agent**: strongest
**FR / TC 前缀**: `FR-PWR-009` / `TC-TPL-`（编号 `TC-TPL-1xx`）
**依赖**: 前置计划《工作流计划》Step 01–03 多选区内核（执行前读 `src/core/doc.h` 确认多选区结构/API 名称；B02 把具体函数封装在一个内部 adapter 函数中，不散落调用）；B01 `template` 展开器。

**Context**:
- 片段文件也是普通 `.md`：放在 `<config>/snippets/*.md` 或工作区配置的附加片段目录。文件可选 Front Matter 字段只支持三个简单标量：`name`（显示名，缺省用文件名 stem）、`trigger`（斜杆/快捷触发词，缺省用文件名 stem，必须非空、不含空白）、`description`（说明）；正文是闭合 `---`（或 `...`）之后的原始文本（保留正文开头不额外吞空行——闭合 fence 行换行后的第一字节即正文起点）。
- 停靠点会话期间 Tab 优先级高于列表缩进/表格下一格：只有 `tab_session.active` 且尚未到最后停靠点时拦截 Tab/Shift+Tab；会话结束后下一次 Tab 立即恢复表格/列表原行为。Esc 结束停靠会话但**保留**已插入的片段文本和当前选区/光标（标准行为），不把文档回滚。
- 跨文档/撤销一致性：首次插入展开文本是一个 `yamd_doc` 撤销事务；随后用户对同一编号占位输入修改走正常编辑事务（多选区一次替换是一个事务，按 Ctrl+Z 逐步回退编辑，不把“进入停靠点”本身做成撤销步）。

**改动文件清单（精确 13 个，每行一个文件）**：

- `src/service/snippet.h`
- `src/service/snippet.c`
- `src/core/cmd.h`
- `src/core/cmd.c`
- `src/shell/app.h`
- `src/shell/app.c`
- `src/shell/app_commands.inc`
- `CMakeLists.txt`
- `tests/suite_file.c`
- `tests/suite_m11_app.c`
- `tests/suite_wys.c`
- `docs/02-feature-matrix.md`
- `src/service/i18n_zh.inc`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-009`）：
   - `TC-TPL-101`：片段 `.md` 元数据解析：无 Front Matter 时 name/trigger 取文件名 stem、body 为全文；有合法简单 Front Matter（`name:`、`trigger:`、`description:` 或顺序任意）时剥离 fence 与这 3 个字段，其他 Front Matter 键原样留在正文？**不，snippet 的 Front Matter 整块是元数据，不进入正文**：规则定为若文件以 `---` 开头，则剥离开头到闭合 fence 的整块 Front Matter（元数据只从该块读上述三键，其余键忽略），正文从闭合 fence 下一行开始；`trigger` 含空格或为空视为解析错误并给出文件名提示。CRLF 文件同样正确处理。
   - `TC-TPL-102`：插入与包裹模式纯规划：光标无选区时把展开文本插到 caret；选区非空且片段体含 `${selection}` 时展开（`${selection}` 替换为选中文本）并替换原选区范围；用户显式调用“包裹选区片段”但片段体不含 `${selection}` 时返回明确错误而不把选中文本弄丢；片段含 `${selection}` 但当前选区为空时 `${selection}` 展开为空字符串并在该处保留停靠点（若作者把它设为 `${1:占位}` 外部再包一层不在本版支持）。
   - `TC-TPL-103`：停靠点会话状态机（纯状态模块或 app 适配测试）：插入含索引 1（两处）、2（一处）、无索引纯文本与 `${0}` 的片段后，主选区+次级选区正好落在所有索引 1 的 span（带默认文本的 span 为选中态，无默认文本的是插入点 caret，多选区 API 通过 `yamd_doc_selection` / 前置计划选择集 API 验证）；模拟输入统一字符串后，**所有索引 1 占位同时变成该字符串**且只产生一次撤销记录。
   - `TC-TPL-104`：Tab 顺序按数值索引升序（先 1 再 2 再 3，即使源码里先写 `${2}` 后写 `${1}` 也先去索引 1），同编号内首位置作为主光标；Shift+Tab 返回上一有停靠点编号（在第一组按 Shift+Tab 停在第一组不越界）；最后一组按 Tab 落到显式 `${0}`（无 `${0}` 落最后停靠点 `end`）并结束会话、清空次级选区只留单光标。
   - `TC-TPL-105`：边界互斥：会话激活时 Tab 不触发表格下一单元格或列表缩进；会话结束后的下一次 Tab 立即恢复表格/列表原有行为；用户点击会话外其他位置使 caret 不在当前组 span 内后按方向键移动，会话自动失效且后续 Tab 不劫持；开启新停靠会话时旧会话干净结束；文档被撤销/重做/外部重载导致 revision 非预期或文本长度不再匹配会话记录时，下次 Tab 前校验失败并安全终止会话（不越界替换）。
2. [guided] 实现 `snippet.h/.c`：
   - 片段元数据解析纯函数（从完整 `.md` 字节解析元数据+正文指针/长度，或从目录读取 `yamd_fs_active` 读文件）；纯内存片段列表缓存 API 留给 B03/B04 扫描调用。
   - 会话状态结构（可放 `app.h` 私有字段 `yamd_snippet_session` 或独立头中纯 C 结构）：`active`、`groups`（按 index 排序的组，每组若干 `start,end` 位置区间）、`group_count`、`current_group`、`final_offset`、最近一次应用后记录的期望文本哈希/长度（用于检测撤销/外部编辑使位置失效——不用哈希每次输入重算整篇，记录 session 激活时的文本 `len` 与每个 span 仍合法的保守检查；一旦多选区编辑触发 revision 变化且位于当前组内，允许文档偏移自动移动？**简化规则**：多选区编辑由 doc 内核自动调整选区位置；会话状态直接读取当前 `doc` 多选区集合，不自己存易过期绝对 offset！只有 final_offset 和各后续组 offset 在编辑当前组后可能偏移——用 doc 选区/标记追踪或最稳妥方案：**每次停靠会话前进到第 k 组时，基于当前文档文本在插入片段的范围 `[session_start, session_end)` 内重新定位尚未编辑的停靠点？**已剥标记无法重定位。改用**占位标记追踪器**：为会话保存各组区间，并在每次文档编辑回调中用 `yamd_doc` 现有 edit range（`edit_start/edit_end_old` 或增量位置映射接口）平移所有尚未到达组的 offset；若用户撤销越过初始插入事务（`session_base_revision` 不连续），直接结束会话。具体复用 doc 现有 offset 映射/选区调整 helper，在 `app.c` 编辑提交统一出口调用 `snippet_session_on_edit(session, change_start, removed_len, inserted_len)`，纯函数可测）。
3. [guided] 在 `app.c` 实现片段插入入口与 Tab/Shift+Tab/Esc 路由（放在 `route_input` 中斜杆/补全浮层处理之后、表格 Tab 处理与 `yamd_editor_key` 之前；渲染模式与源码模式都支持多选区则都启用，若源码模式多选区编辑支持范围有限则先支持已支持多选区的视图并在不支持时降级单光标顺序跳停靠点、状态栏说明）。在 `route_input` 中查所有触发 `Tab` 的分支（表格、列表缩进、多行缩进），确保 `yamd_app_snippet_tab(app, shift)` 返回已消费时不继续下落。
4. [exact] 注册命令 `Insert Snippet…`（打开一个简单候选列表——本步可先弹 B04 之前实现的通用候选 modal 或复用命令面板式列表组件？B04 在后，本步若 B04 动态入口尚未做，先提供一个简单的内置片段菜单/对话框：用 CUI 列表 dialog 列出 `<config>/snippets` 下片段并插入；B04 再把同一候选源挂进斜杆/命令面板）。同步 `CMakeLists.txt`、`i18n_zh.inc` 与 `docs/02-feature-matrix.md` `FR-PWR-009`（`●`、`P2`、`EXT-B`，明确停靠点会话作用范围）。

**Rollback**: 代码按精确清单 revert；已插入片段文本是正常编辑事务，用户可在编辑器 Ctrl+Z 恢复。

**Verification**:
- [ ] Automated:
  ```powershell
  cmake --build build --target yamd_tests
  .\build\bin\yamd_tests.exe --filter TC-TPL-
  .\build\bin\yamd_tests.exe --filter TC-WYS-
  .\build\bin\yamd_tests.exe --max-level 3
  ```
- [ ] Manual：在 `<config>/snippets/callout.md` 建含 `${1:提示语}`、`${2:正文}`、`${1:作者}`、`${0}` 的片段；插入后输入一次检查两处索引 1 同步变化，Tab 顺序到 2 再 Tab 到 `${0}` 落点，再按 Tab 确认列表/表格行为恢复正常；Esc 退出不撤销已插入文本。

**Exit criteria**: `TC-TPL-101`…`105` 与 B01 测试全过；`FR-PWR-009` 为 `●`；表格/列表 Tab 既有测试零回归；L1–L3 零失败。

---

### Step B03: 模板库管理、从模板新建与每日笔记 [ ]

**Size**: M
**Agent**: default
**FR / TC 前缀**: `FR-PWR-008`（完成后升 `●`）/ `TC-TPL-`（编号 `TC-TPL-2xx`）
**依赖**: B01 模板展开与内置模板；B02 片段/展开后停靠会话启动能力（把 B02 在 `app.c` 内启动停靠会话的代码抽成非静态内部函数 `yamd_app_start_template_session(app, expansion, replace_start, replace_end)`，供本步和 B04 复用，Context 显式记录该重构点）。

**Context**:
- 模板来源优先级（D7）：工作区指定模板目录（settings 中 `template_dir` 相对工作区路径，可空） > 用户 `<config>/templates/` > 内置 5 模板。同名模板（按 `name` 或文件名 stem，规则：**以模板文件 stem 作为稳定 id**，内置模板 id 固定为 `builtin:daily`、`builtin:meeting`、`builtin:reading`、`builtin:tech-design`、`builtin:note`）冲突时工作区覆盖用户同名 stem、用户覆盖内置同名 stem（内置也支持别名 id 查找，列表里高优先级项覆盖低优先级同名显示名并标来源）。
- 目录扫描通过 `yamd_fs_active` 或 `yamd_path`（config 目录在真实磁盘，`yamd_fs_active` 测试 memfs 也可读）；模板必须是 `.md` 文件（`yamd_workspace_is_markdown_name` 接受 5 种扩展，但模板目录只收 `.md` 保持纯简单），单文件 ≤1 MiB。
- 新建标签页代码现状：`app.c` 处理 `YAMD_CMD_NEW` 的分支创建新 untitled tab；公开 `yamd_app_open`（`app.h:315`）用于打开磁盘路径；`yamd_file_save_as`（`file.h:100`）原子落盘并设置文档路径/清脏标/更新身份，`yamd_app_save_as`（`app.h:280`）带应用层流程。**不在本步自动弹 Save As 对话框**：从模板新建按配置的默认目标文件夹直接原子生成文件并 `yamd_app_open` 打开，避免用户每建一篇笔记多点一次对话框。
- 每日笔记路径：`<workspace>/<daily_folder>/<YYYY-MM-DD>.md`；`daily_folder` 默认 `"daily"`（相对工作区根，设置项可改为 `""` 表示根目录）；若今天的文件已存在，直接 `yamd_app_open(existing_path)` 打开**不修改、不覆盖**已有内容（模板只在新文件创建时展开）。

**改动文件清单（精确 15 个，每行一个文件）**：

- `src/service/template_store.h`
- `src/service/template_store.c`
- `src/service/settings.h`
- `src/service/settings.c`
- `src/core/cmd.h`
- `src/core/cmd.c`
- `src/shell/shell.h`
- `src/shell/shell.c`
- `src/shell/app.c`
- `src/shell/app_commands.inc`
- `CMakeLists.txt`
- `tests/suite_file.c`
- `tests/suite_m11_app.c`
- `docs/02-feature-matrix.md`
- `src/service/i18n_zh.inc`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-008`）：
   - `TC-TPL-201`：模板扫描与优先级：目录里 `.txt` 被忽略、`.md` 收入、超大 >1 MiB 跳过并记录 warning；用户目录 `daily.md` 覆盖内置 `daily`，工作区目录 `daily.md` 再覆盖用户同名；列表按显示名排序稳定，每项含 `source_kind`（builtin/user/workspace）与可读路径或内置标签。
   - `TC-TPL-202`：非覆盖文件名分配：目标 `meeting.md` 已存在时分配 `meeting-1.md`、`meeting-2.md`（连续检查真实文件存在性，竞态下原子创建失败则重试分配）；名称清洗把 Windows/POSIX 非法文件名字符 `< > : " / \ | ? *` 和控制字符替换为 `-`，尾部点/空格去掉，空名回退 `"Untitled"`；路径长度上限与目录穿越防护：`daily_dir` / `template_dir` 设置若含 `..` 越出工作区根则拒绝并回退默认相对目录（`daily`），保证只能在工作区内新建。
   - `TC-TPL-203`：每日笔记幂等：第一次调用在临时工作区创建 `daily/2027-01-02.md`（日期取上下文注入时间而非测试机当天时钟），文件内容为 Daily 模板变量展开后结果，BOM/EOL 按默认 UTF-8 LF 或用户 `default_eol` 设置；第二次同日调用返回已存在路径并**打开它**，原文件字节哪怕被用户改过也一字不动。
   - `TC-TPL-204`：模板 Front Matter 处理：用户模板 `.md` 可以含 `${date}` 的 YAML Front Matter（如 `---\ndate: ${date}\ntags: [meeting]\n---\n`），新建文件时保留 Front Matter 并展开变量；插入到当前文档光标处时默认保留全文（用户自己选模板插入即预期插入全部内容；提供管理器选项“插入时不含 Front Matter”复选框默认关）。
2. [guided] 实现 `template_store.h/.c`：
   - 扫描用户目录、工作区目录并合并内置项的只读列表 API（目录不存在不报错当空目录；用 `yamd_fs_active` 或统一读写抽象，保证 memfs 可测——注意 `mkdir` 在 `yamd_fs` 接口里没有，真实磁盘目录创建用 `yamd_path` / 平台目录创建 helper，先查 `file.c` 写临时文件如何创建父目录，复用其公开 helper 或在 `template_store.c` 写最小 `_mkdir`/`mkdir` 平台封装）。
   - 原子“不存在才写”（exclusive create）：`yamd_fs` 的 `write_temp`+`replace` 会覆盖同名目标，不能用来保证并发不覆盖；在 `template_store.c` 中用平台原子独占创建（Windows `CreateFileW` `CREATE_NEW`，POSIX `open(O_CREAT|O_EXCL)`）直接写新文件并关闭（新文件没有旧版本可损坏，O_EXCL 保证绝不覆盖已存在文件；若写一半失败 `unlink` 刚创建的精确新路径），测试用真实临时目录跑并发/已存在用例。查找空闲候选名时先检测再 `O_EXCL` 创建，碰撞返回 `EEXIST` 自动尝试下一个序号。
3. [guided] 应用层与 UI：
   - 提取 `app.c` 新建 untitled tab 内部 helper 供复用（Context 说明：`YAMD_CMD_NEW` 分支抽出 `app_create_untitled_tab(app)`，原命令与新功能同调一个实现）。从模板新建流程：在内存先用 B01 展开模板（`title` = 计划文件名 stem，`workspace` = 工作区文件夹名，`filename` = 最终文件名，`clipboard` = 当前文本剪贴板，`selection` = `""`）→ 用 `O_EXCL` 创建写入文件 → 调 `yamd_app_open(app, full_path)` 打开（而不是新建 untitled 后再 Save As，这样零重复打开窗口）→ 如果展开结果有停靠点，打开后在 `app->doc` 启动 B02 停靠会话（不额外产生一次修改撤销记录！因为打开时已含展开文本，`yamd_app_open` 后 doc 是 clean 状态；直接按展开结果的 span 设置初始选区组即可）。
   - 插入到当前文档：用 B02 `yamd_app_apply_expanded_text_with_stops`（替换当前选区或插到 caret，一个事务）。
   - Daily Note 命令：要求已打开工作区文件夹（`app->root` 或现有工作区根字段，读代码确认字段名），未打开时提示先打开文件夹；打开已有今日文件则直接 `yamd_app_open`，不启动模板停靠会话。
   - 模板管理器 Modal（`shell_table_modal` 纳入静默）：左列模板列表（显示名 + 来源徽标），右侧源码预览（只读文本，显示变量说明小字）+ 底部按钮：“新建文档”、“插入到当前文档”、“用编辑器编辑”（仅用户/工作区模板：`yamd_app_open` 打开模板 `.md` 文件；“新建自定义模板”/“将当前文档另存为模板”提供输入模板名的简单输入框并在 `<config>/templates/<name>.md` 原子新建/冲突改名保存，绝不用 `O_EXCL` 覆盖用户已有模板；若同名存在提示加后缀或取消）、“打开模板文件夹”（用 `yamd_process_reveal` 或在文件管理器打开目录：查 `process.h` 只有 reveal 文件，`reveal` 对目录文件也能 select；或者提供 `Open Templates Folder` 用 `yamd_fileop`/`ShellExecute`？最简单：`yamd_process_reveal` 传模板目录下任一文件会打开所在目录，空目录时先用 `yamd_process_spawn_window`？不对。**核实后使用**：`process.h` 没有打开文件夹函数，只新增一个最小 `yamd_process_open_folder(path)` 超出预算；改为按钮“在文件管理器中显示模板”对选中用户模板调 `yamd_process_reveal(path)` 打开其所在目录，内置模板不显示此按钮。这样零新增进程 API）。
4. [guided] 新增菜单与命令（File 菜单或 `app_commands.inc` 现有合适分组）：
   - `Templates…`（打开模板管理器 Modal）
   - `New from Template`（快速子菜单或打开管理器聚焦新建按钮，V1 直接打开管理器）
   - `Open Daily Note`（每日笔记，支持默认快捷键如 `Ctrl+Alt+D` 前先查快捷键冲突，有冲突不设）
   - `Save Current Document as Template…`（把当前缓冲文本原样存为模板文件，不展开变量）
5. [exact] 在 `tests/suite_file.c`（或 `settings` 既有测试所在文件若与清单一致——本清单统一放 `suite_file.c`）补 `settings` 新字段默认值与 JSON 读写测试，更新 `i18n_zh.inc`、`CMakeLists.txt`；`FR-PWR-008` 在 `docs/02-feature-matrix.md` 升 `●` 并写明工作区附加目录在设置项配置。

**Rollback**: 新建笔记写入的是新文件（绝不覆盖已有），代码回滚不删除用户已建笔记（如需删除测试生成的笔记只能在测试沙箱内清理）。代码按精确清单 revert。

**Verification**:
- [ ] Automated:
  ```powershell
  cmake --build build --target yamd_tests
  .\build\bin\yamd_tests.exe --filter TC-TPL-
  .\build\bin\yamd_tests.exe --filter TC-PREF-
  .\build\bin\yamd_tests.exe --max-level 3
  ```
  （`TC-PREF-` 若不存在先用 `--list` 查 settings 测试 ID 或依赖 `--max-level 3` 全量覆盖。）
- [ ] Manual：设置一个临时工作区文件夹为根，执行 `Open Daily Note` 两次，第二次不覆盖第一次已输入内容；在 `<config>/templates/meeting.md` 放自定义模板并在工作区 `templates/meeting.md` 放覆盖版，管理器显示工作区版本优先；从模板新建一篇带 `${1:参会人}` 的会议笔记，打开后第一个占位已选中、输入即替换且文档不脏（保存状态干净）。

**Exit criteria**: `TC-TPL-201`…`204` 全过；同日每日笔记不覆盖测试通过；`FR-PWR-008` 升 `●`；L1–L3 零失败。

---

### Step B04: 斜杆菜单与命令面板接入动态模板/片段条目 [ ]

**Size**: M
**Agent**: strongest
**FR / TC 前缀**: `FR-PWR-010` / `TC-TPL-`（编号 `TC-TPL-3xx`）
**依赖**: B01/B03 模板库列表与插入/新建执行函数；B02 片段库扫描（在 `snippet.h/.c` 增加与 `template_store` 同风格的目录扫描函数，本步补齐）；前置计划《工作流计划》的斜杆菜单（`src/core/slash_menu.h/.c` 与 `shell.c` 的 `build_slash_popup`）与命令面板（`shell.c` 的 `build_command_palette`）。

**Context**:
- 前置计划已完成斜杆菜单（`src/core/slash_menu.h/.c` 纯目录与过滤 API：`yamd_slash_catalog`、`yamd_slash_filter`、`yamd_slash_trigger_check`、`yamd_slash_build_replacement`；`src/shell/shell.c` 的 `build_slash_popup` 与 `app.c` 的 `app_slash_commit`）和基于 `yamd_cmd_table` 的自建命令面板（`shell.c` 的 `build_command_palette`，状态字段 `palette_open/palette_query/palette_selected/palette_results` 在 `shell.h`；测试在已注册的 `tests/suite_slash.c` 与 `suite_m11_app.c`）。本步**跨计划重构范围**（先读前置代码确认实际字段/函数签名再改）：
  0. 前置计划的命令面板把过滤结果放在 `int palette_results[YAMD_CMD_COUNT]`（容量按命令表大小固定）：接入动态条目后容量不再够用。把 `shell.h` 的结果结构改为条目联合数组（如 `struct { int is_dynamic; int value; } palette_items[YAMD_CMD_COUNT + 512]`，静态项 `value` 为 `yamd_cmd` 枚举值、动态项 `value` 为打开面板时的动态快照数组下标），保留原 `palette_selected` 指向当前过滤位置第 k 项的语义与 `palette_focus/query/open` 字段名不变。
  1. 斜杆菜单的条目列表构建处（搜索 `slash_menu` 相关 `.c` 中组装条目数组的函数）目前消费编译期固定表；在其中增加 `yamd_slash_dynamic_item` 输入数组或 provider 回调参数，把动态条目追加进同一排序/过滤流程。如果前置 `slash_menu` 条目结构含固定枚举 `kind`/`cmd`，在枚举**末尾**追加一个 `DYNAMIC` kind 并给条目加 `size_t dynamic_index`（或 `void *user` token 指针 + `provider_id` 字段），静态项 `dynamic_index = SIZE_MAX`。
  2. 命令面板 `shell.c` 的 `build_command_palette` 目前遍历 `yamd_cmd_table`（只排除自身）：把候选收集抽成“静态命令 + 动态模板/片段快照”两段，统一进入原有的忽略大小写打分排序函数（保留前置计划的打分分层规则）；动态项用结构 `{label, hint, source_kind, local_id[128]}` 存于打开面板时构建的内存快照数组，结果项 `is_dynamic=1`、`value` 指向该快照下标；执行分支先关 palette（保持前置计划既定关闭顺序与焦点归还），动态项回调给 `app.c` 执行插入/新建，静态项照旧把 `yamd_command` 传给 `yamd_app_command`，不伪造 `yamd_command` 枚举值。
- 动态条目来源三类（本步一次性接入）：
  - 用户/工作区片段：`/片段trigger` 标签 `"插入片段：<name>"` → 在当前光标插入片段并启动停靠会话（注意斜杆触发自带的 `/query` 文本在插入前已由斜杆菜单现有逻辑删除，复用前置斜杆菜单的“替换触发词范围”钩子，不要插完片段留下 `/trigger` 残字）。
  - 用户/工作区模板：`/模板名` 标签 `"插入模板：<name>"` → 在当前光标处插入展开模板（斜杆场景插入当前文档，不新建文件）并启动停靠会话。
  - 命令面板额外两类动作：“从模板新建：<name>”（调用 B03 新建文件流程）与“在光标处插入模板：<name>”。

**改动文件清单（精确 12 个，每行一个文件）**：

- `src/core/slash_menu.h`
- `src/core/slash_menu.c`
- `src/shell/shell.h`
- `src/shell/shell.c`
- `src/shell/app.c`
- `src/service/snippet.h`
- `src/service/snippet.c`
- `tests/suite_slash.c`
- `tests/suite_file.c`
- `tests/suite_m11_app.c`
- `docs/02-feature-matrix.md`
- `src/service/i18n_zh.inc`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-010`）：
   - `TC-TPL-301`：动态斜杆 provider 合并：静态斜杆项 + 3 片段 + 2 模板合并后数量与顺序稳定；用户输入 `/meet` 时 `trigger=meeting` 的动态项被过滤到前列且显示 label 含来源提示；`trigger` 与内置命令名（如内置已有 `/table`）相同时两条都保留，去重键只用 `(provider, local_id)` 而不互相覆盖。
   - `TC-TPL-302`：斜杆执行动态片段后，斜杆触发词 `/trig`（连同前置计划斜杆菜单定义的触发范围）被替换为片段展开文本、无残留 `/`，文档 undo 一次回到输入片段前；光标落在第一个停靠点且会话激活。
   - `TC-TPL-303`：命令面板静态命令与动态模板/片段混合 fuzzy 排序后，选中静态项仍返回原 `yamd_command` 枚举并走原分发（前置计划命令面板测试不改断言全过）；选中动态项时回调返回正确的 `provider_id` + `local_id`，模板不会被当成静态整数下标执行错命令。
   - `TC-TPL-304`：片段 trigger 重复：同目录两个文件写同一 `trigger` 时列表显示两条（带文件名区分）而不是随机覆盖；trigger 含中文（如 `例会`）输入 `/例会` 可 fuzzy/子串匹配；非法/超长 label（>120 字节）安全截断显示而不溢出固定缓冲。
2. [guided] 在 `snippet.h/.c` 实现 `yamd_snippet_scan_dirs(...)`（复用 `template_store` 的文件列表思路，只读 `.md`、上限 500 个文件、单文件 ≤256 KiB），生成稳定 `local_id`（对文件绝对路径做哈希 + 文件名，保证刷新列表时同一文件 id 稳定，面板执行前再按 id 在最新扫描表查找一次，找不到提示“片段文件已移动或删除，请刷新”）。
3. [guided] 按 Context 给斜杆菜单和命令面板加动态 provider 接口（保持纯数据接口可脱离 CUI 单测：菜单核心函数接收额外动态候选数组指针和 count，输出选中项是 static 还是 dynamic 的结构体）；把合并/过滤/选中编码逻辑放在纯模块中测试，视图层只读结果绘制。
4. [guided] 在 `app.c` 把斜杆触发重算和命令面板重算接上 provider（每次打开面板时读一次模板/片段目录快照，或复用 B03 缓存，最多 500 文件；不要在每次敲一个过滤字符时扫磁盘——打开时扫一次存内存，过滤在内存做）。路由选中动态项：
   - 斜杆菜单：先调前置斜杆菜单既有的“消费/删除触发词”函数，再调 B02 片段插入或 B03 模板插入函数；
   - 命令面板：“在光标处插入”走插入函数；“从模板新建”走 B03 新建函数；关闭面板后焦点归还编辑器（`canvas_focus_pending` 按现有惯例置 1）。

**Rollback**: 动态 provider 通过接口参数注入，回滚本步提交后斜杆与命令面板恢复纯静态行为，用户片段/模板文件保留无损。

**Verification**:
- [ ] Automated:
  ```powershell
  cmake --build build --target yamd_tests
  .\build\bin\yamd_tests.exe --filter TC-TPL-
  .\build\bin\yamd_tests.exe --max-level 3
  ```
- [ ] Manual：在 `<config>/snippets/meeting.md` 写 trigger `meeting`，在 `<config>/templates/design.md` 写模板；编辑器里输入 `/meet` 选片段插入后无 `/meet` 残留且占位可 Tab 跳转；命令面板搜 `design` 能看到“从模板新建：design”和“在光标处插入模板：design”，分别执行结果正确；前置斜杆菜单和命令面板原有键盘导航测试全过。

**Exit criteria**: `TC-TPL-301`…`304` 全过；前置斜杆/命令面板测试零回归；`FR-PWR-010` 矩阵行标 `●`（`P2`、`EXT-B`）；L1–L3 零失败。

---

### Stage B 折叠公共设计说明（B05a 与 B05b 共用的背景知识，非独立任务步骤）

- 渲染视图通过 `yamd_lazy_doc`（`src/core/lazy.c`）维护顶层块的 `tops/advance/boxes/measured` 与虚拟滚动高度（公开函数有 `yamd_lazy_block_count/top/height/box`、`yamd_lazy_total_height`、`yamd_lazy_invalidate_block` 等，先读 `lazy.c` 的 `lazy_full_total`、`lazy_range`、编辑同步 `yamd_lazy_sync_edit` 确认高度数组如何汇总）。`doc_view.c` 有大量 `yamd_lazy_*` 调用（滚屏、命中、滚动条、块绘制），因此**隐藏逻辑放在 lazy 层统一生效**（隐藏块高度 `advance=0`、永不进入可见范围、hit-test 跳过），上层自动跟随，不在 `doc_view.c` 打零散补丁。
- 折叠不改变 `yamd_doc` 文本，也不改 AST 节点 `start/end` 区间（保证 `model.h` I3 覆盖不变量不被破坏）；代码块和 Front Matter 的“折叠摘要”属于**视图装饰 chrome**，用覆盖绘制实现，不作为伪造的文档 TEXT atom 放进 `model.c` 原子流。
- V1 范围（D9）：
  - **标题折叠**：仅顶层标题块（AST 文档根的直接子块 heading；嵌套在 blockquote/list 中的 heading 不做标题折叠，命令禁用）。折叠级别 1–6 任意顶层 heading；隐藏范围是其后的顶层块直到下一个 level ≤ 当前 level 的顶层 heading（不含）或文档末尾；被折叠章节内部的子标题与内容随顶层块一起隐藏。
  - **代码块折叠**：fenced code block（源码行首 0–3 空格后跟 ``` 或 ~~~ 判定；缩进代码块不支持折叠正文，菜单禁用）保留顶部 40pt 代码 header（`YAMD_CODE_HEADER_HEIGHT`），把代码内容区换成一条约 28pt 的“已折叠 N 行代码 · 点击展开”摘要 chrome。
  - **Front Matter 折叠**：文档开头的 `YAMD_MD_FRONT_MATTER` 块折叠为一条约 32pt 的“Front Matter · K 个键（已折叠）”摘要条（K 用简单顶层 `key:` 行计数，估算值仅供展示）。
- 折叠集合生命周期：折叠集合本体挂在按 tab id 关联的缓存（`yamd_app_tab` 字段或 app 侧按 `tab->id` 映射表，参考 C08 按 tab id 存缓存避免 active 槽 swap 漏字段的同样原则），切标签时把当前 tab 的 fold set 绑定到共用的 `shell->view`，不要把 fold set 只存在全局唯一的 `shell->view` 导致切 tab 互相串折叠。
- 折叠身份稳定性：折叠记录 `kind` + 锚点键（heading 用 `yamd_md_heading_id` slug + 同级序号或内容哈希；code/front matter 用块起始内容前 64 字节 FNV-1a/简单稳定哈希 + 序号）以及最近一次块 `start`。每次文档编辑后 lazy 同步时，通过新旧 top block 对齐（复用 `doc->edit_start/edit_end_old` 区间）平移折叠块索引：完全落在被删除区间内的折叠块自动移除记录；插入发生在折叠块上方时索引整体偏移。
- B05 预拆声明：本功能正式拆为下方 **Step B05a** 与 **Step B05b** 两个执行步骤，Progress Log 使用 B05a、B05b 两行（不存在名为 `B05` 的独立 Progress Log 行）。

---

### Step B05a: lazy/layout 块隐藏、per-block 折叠占位与 fold 纯模型（无窗口 UI） [ ]

**Size**: L
**Agent**: strongest
**FR / TC 前缀**: `FR-PWR-011`（建矩阵行标 `◐`）/ `TC-FLD-`
**依赖**: 仅 `core/lazy`、`core/layout`、`core/md`，不依赖 shell。

**Context**:
- 见上方“Stage B 折叠公共设计说明”与 D9；本步只改 core 层并做单测，`shell` 层尚未接入。
- **本步一次把 per-block layout flags 接口设计到位**（避免 B05b 回头改本步接口）：`yamd_lazy` 除了接收 `hidden` 字节位图（1 = 整块完全隐藏），再接收（或合并进同一个 per-block 状态位 `uint8_t flags` 的 bit1 = `FOLD_CODE_BODY`、bit2 = `FOLD_FRONT_MATTER`）一个与顶层块等长的 per-block flags 数组；lazy 在把对应块交给 layout 排版时把 `block_index` 与 flags 透传给布局，或在 layout 前通过 `yamd_lazy_block_layout_options` 回调/参数把当前块是否折叠正文传给 `yamd_layout`（先读 `lazy.c` 调用 `yamd_layout` 的位置，选改动最小且不破坏既有 `yamd_lazy_doc` 公开签名的方式；如给 `yamd_lazy_set_block_states(doc, flags, count)` 传 bit0 hidden / bit1 fold_code / bit2 fold_fm，让 lazy 内部保存 flags 数组并在排版该块时把 `fold_code_body`/`fold_front_matter` 写进临时 layout options 副本）。本步接口由 B05b 直接消费，不再重构签名。

**改动文件清单（精确 9 个，每行一个文件）**：

- `src/core/fold.h`
- `src/core/fold.c`
- `src/core/lazy.h`
- `src/core/lazy.c`
- `src/core/layout.h`
- `src/core/layout.c`
- `CMakeLists.txt`
- `tests/suite_layout.c`
- `docs/02-feature-matrix.md`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-011`）：
   - `TC-FLD-001`：`fold` 纯模型输入一组顶层块 `{type, level, start, end}`（或用解析后 AST 测试构造）：标题 level 2 折叠后隐藏其下块直到下一个 level ≤2 标题；level 3 子标题也被包含；兄弟级 level 2 与其后内容不隐藏；文档末尾章节正确闭合。
   - `TC-FLD-002`：`yamd_lazy` 设置块 `hidden` 后，被隐藏块 `height==0`、累计 `total_height` 减少对应高度、`block_top` 单调且隐藏块顶部等于下一个可见块顶部（无负间隙），`visible_range` 与滚动映射不把隐藏块算成可见行；取消隐藏后总高度和 box 精确恢复（与原值差 0）。增量编辑发生在隐藏区上方/内部/下方后高度累计不漂移。
   - `TC-FLD-003`：fenced code 与 Front Matter 折叠占位：layout options 新增折叠标志后，代码块 box 高度 = 原 header（40pt）+ 摘要行高（常量固定，写注释与测试），Front Matter 高度 = 摘要行高；源码未改、节点 `start/end` 不变；非 fenced 代码块请求折叠返回不支持（高度不变）。
   - `TC-FLD-004`：偏移编辑平移：插入发生在折叠 heading 之前时记录跟随块移动不丢折叠；被折叠隐藏范围内发生外部文本编辑（比如通过命令修改）时 fold 记录仍指向正确 heading 或按删除规则清理，越界索引全部钳制在 `[0, block_count)` 内不越界访问。
2. [guided] 实现 `core/fold.h/.c`（`yamd_fold_set` 动态数组：每项 `{kind: HEADING/CODE/FRONT_MATTER, anchor_hash, heading_level, last_top_index, pinned_start}` 与 API：添加/移除/切换/查询块是否隐藏、由 AST+top_blocks 计算隐藏索引位图 `uint8_t *hidden`、按文档编辑区间平移）。
3. [guided] 在 `lazy.h/.c` 按 Context 的 per-block flags 设计增加设置接口（lazy 内部持有 `uint8_t` flags 副本：`1<<0` 整块隐藏、`1<<1` 折叠 code 正文、`1<<2` 折叠 Front Matter，同时提供 `yamd_lazy_set_hidden_map` 便利包装只写 bit0），`yamd_lazy_set_block_states` 触发重算所有受影响 `tops/advance`、重置缓存测量标志并保证 hidden 块不排版（把 `lazy_full_total` 和区间定位循环改为 `hidden ? 0 : measured_height`）；在 `layout.h/.c` 给 `yamd_layout_options` 加 `int fold_code_body; int fold_front_matter;`（`yamd_layout_options_init` 默认 0），在 layout block 对 fenced code 和 front matter 生成保留原 block box 属性但固定高度的占位 box（先读 `display.h` 可用 box 类型选择最贴近现有卡片的类型），lazy 排单个块时用 per-block flags 覆盖临时 options 副本再调 layout。
4. [exact] 接入 `CMakeLists.txt` 与 `docs/02-feature-matrix.md` 的 `FR-PWR-011`（`◐`）。

**Rollback**: 代码按清单 revert；核心新 API 默认参数 0/NULL 时与原行为完全等价（全量既有 layout/lazy 测试证明）。

**Verification**:
- [ ] Automated:
  ```powershell
  cmake --build build --target yamd_tests
  .\build\bin\yamd_tests.exe --filter TC-FLD-
  .\build\bin\yamd_tests.exe --filter TC-LAY-
  .\build\bin\yamd_tests.exe --max-level 3
  ```

**Exit criteria**: `TC-FLD-001`…`004` 全过；既有 `TC-LAY-*` 零回归；`FR-PWR-011` 为 `◐`；L1–L3 零失败。

---

### Step B05b: 折叠交互入口、视图摘要绘制、按 Tab 记忆与源码模式降级 [ ]

**Size**: M
**Agent**: default
**FR / TC 前缀**: `FR-PWR-011`（本步完成后升 `●`）/ `TC-FLD-`（编号 `TC-FLD-1xx`）
**依赖**: B05a 的 `fold` 模型、lazy hidden map 与 layout 折叠占位。

**Context**:
- 折叠按钮/chrome 绘制位置：`doc_view.c` 中已有绘制代码 header、链接预览、表格悬浮按钮或复选框 widget 的逻辑（搜索代码块 header 绘制位置），折叠 chevron 画在块左侧 margin 或标题行右侧（选右侧靠近内容边缘的小 chevron `▸`/`▾` 字符或用线条画三角，避免 emoji 字体缺失——用 `yamd_draw_line`/`cui` 线条绘制三角最稳）。
- 光标落在被折叠隐藏字节区间时：应用折叠的瞬间若 `doc->caret` 在隐藏区间，移到该隐藏区间的第一个可见边界（对标题折叠是该章标题行尾或标题末尾可见位置，选标题块末尾 `end`；对 code/front matter 是块 `start`）。此后键盘输入若 caret 已在可见位置不会误插入隐藏区。非折叠块中隐藏区间不映射 caret。
- 源码模式（`shell->render == 0`）忽略 lazy hidden map（源码编辑器按 `editor_view.c` 原样显示全文），菜单“折叠…”类命令在源码模式下禁用或提示“折叠仅在渲染模式可用”（选禁用并在 tooltip 说明，最清晰）。切回渲染模式时从当前 tab 的 fold set 恢复 hidden map。
- 双击或单击代码折叠摘要区（B05a 的固定高度 box）触发展开；点击标题右侧 chevron 切换标题折叠；点击左侧或右键菜单可切换代码块/Front Matter 折叠。折叠摘要文字绘制在 `doc_view` overlay pass（用节点原 `start/end` 仅作 tooltip/双击定位，不写入文本布局 atom）。

**改动文件清单（精确 11 个，每行一个文件）**：

- `src/shell/doc_view.h`
- `src/shell/doc_view.c`
- `src/shell/app.c`
- `src/core/cmd.h`
- `src/core/cmd.c`
- `src/shell/app_commands.inc`
- `src/shell/shell.c`
- `tests/suite_view.c`
- `tests/suite_m11_app.c`
- `docs/02-feature-matrix.md`
- `src/service/i18n_zh.inc`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-011`）：
   - `TC-FLD-101`：tab A 折叠某标题、切到 tab B 后 `shell->view` 无折叠或只有 tab B 自己的折叠，切回 tab A 恢复折叠且源码字符串从未改变；关闭 tab A 后其 fold set 释放无泄漏。
   - `TC-FLD-102`：应用标题折叠时若 caret 原本位于将被隐藏的段落中，caret 被移到标题可见末端（不是随机跳到文档开头）；取消折叠后文档可正常编辑，undo 栈没有新增“移动光标”文本撤销步。
   - `TC-FLD-103`：命中测试：点 chevron 只切换折叠不移动 caret/不改文本；点折叠代码摘要或按展开命令只展开代码；点击隐藏区域坐标映射到相邻可见块而非隐藏块内部；滚动到底部 `total_height` 与实际绘制 box 范围一致（不出现滚动到底下方一大片空白）。
   - `TC-FLD-104`：源码模式下折叠不隐藏源码行且相关菜单项不可用；切回渲染模式原折叠恢复；手动折叠 code/front matter 在编辑其他段落后仍保持折叠。
2. [guided] 在 `yamd_doc_view` 增加绑定外部 `yamd_fold_set`（fold set 本体由 `app.c` 内部按 tab id 缓存持有）和 lazy block states 同步逻辑：每次 `yamd_doc_view_sync` 处理完增量编辑后，用 fold 模型生成 per-block flags 数组并调用 B05a 的 `yamd_lazy_set_block_states`（标题折叠设 bit0 隐藏后续块；代码块折叠设对应代码块 bit1；Front Matter 折叠设对应块 bit2）。
3. [guided] 绘制 chevron 与折叠摘要 chrome：三角线段图标 + 圆角浅底摘要行（主题 token 取色）；点击区域坐标转换到内容坐标与既有滚动偏移一致。加右键菜单项（在 `build_context_menu` 根据 `context_kind` / 光标所在 block 类型显示对应“折叠/展开本节”“折叠/展开代码块”“折叠 Front Matter”）以及 View 菜单项与全局命令：
   - `Toggle Fold for Current Section`
   - `Fold All Top-Level Headings`（只折叠 H1 或所有顶层 heading？明确：`Fold All Heading Sections` 折叠所有顶层 heading 块，子章节自然包含；`Unfold All` 清空本 tab fold set）
   - `Fold / Unfold Current Code or Front Matter`（按光标所在块类型分发）
4. [exact] 全部新字符串进 `i18n_zh.inc` 并保持排序；`FR-PWR-011` 升 `●`，设计要点写明“渲染模式下折叠顶层标题子树、fenced 代码正文与 Front Matter；源码模式不隐藏行；折叠状态不跨重启持久化”。

**Rollback**: 折叠只存在内存，回滚代码重启/重开后即无折叠状态，用户 `.md` 文件完全未改。代码按精确清单 revert。

**Verification**:
- [ ] Automated:
  ```powershell
  cmake --build build --target yamd_tests yamd
  .\build\bin\yamd_tests.exe --filter TC-FLD-
  .\build\bin\yamd_tests.exe --max-level 3
  ```
- [ ] Manual：长文 H1/H2/H3 多层级 + fenced code + Front Matter 文档：分别点 chevron 折叠 H2（H3 子内容一起隐藏而下一个 H2 保留）、折叠代码块、折叠 Front Matter；切到另一标签再切回折叠仍在；切源码模式看到全文源码；折叠时总滚动条高度合理且搜索跳转到隐藏区（若搜索跳转把 caret 设进隐藏区，跳转前自动展开目标所在 fold——**顺手补规则**：统一在 app 的“跳转到字节 offset”帮助函数前检查目标 offset 是否落在折叠隐藏区，若是自动展开该 fold，避免搜索/大纲点击后用户看不到光标！写入测试 `TC-FLD-105`）。

**Exit criteria**: `TC-FLD-101`…`104` 与 B05a 测试全过；`FR-PWR-011` 升 `●`；L1–L3 零失败。

---
### Step B06: 章节聚焦（临时只显示当前章节）及与专注模式/大纲/搜索的组合 [ ]

**Size**: M
**Agent**: default
**FR / TC 前缀**: `FR-PWR-012` / `TC-FLD-`（编号 `TC-FLD-2xx`）
**依赖**: B05a/B05b 折叠集合、lazy hidden map 与跳转前自动展开折叠规则。

**Context**:
- 章节聚焦与手动折叠分开存储：在 `yamd_fold_set`（`src/core/fold.h`）增加独立 `focus` 字段（`focus_active`、焦点标题的 `anchor_hash`/`start` 与章节范围 `[first_visible_top, last_visible_top]`），**不**把外部块塞进手动折叠数组。计算 hidden map 时：当 `focus_active` 为真，当前 top block 不在聚焦章节范围内即隐藏；手动折叠集合仍然保留但处于非聚焦区的手动折叠不再额外可见。
- 退出章节聚焦（点击顶部非模态横幅的“退出聚焦”按钮或命令）只清 `focus_active` 并重算 hidden map，此前手动折叠的标题/代码块/Front Matter **全部原样恢复**（对比聚焦前 hidden 位图逐位相等）。
- 章节聚焦只支持渲染模式（与 B05 一致）；切换源码模式时保留 focus 状态但隐藏不生效（横幅隐藏并给一次提示），切回渲染恢复。
- 大纲（`shell.c` `yamd_outline_item`）仍展示全文大纲：当聚焦激活时点击**聚焦外**标题，焦点切到该新标题章节并滚动到新章节顶部；点击聚焦内标题只滚动不退出聚焦。搜索/快速跳转若目标 offset 不在当前聚焦范围内：**先自动退出章节聚焦**，再执行跳转（B05b 已有跳转前展开目标折叠的钩子，在其前加“若章节聚焦且目标在范围外则退出聚焦”）。

**改动文件清单（精确 12 个，每行一个文件）**：

- `src/core/fold.h`
- `src/core/fold.c`
- `src/core/cmd.h`
- `src/core/cmd.c`
- `src/shell/app.c`
- `src/shell/shell.h`
- `src/shell/shell.c`
- `src/shell/app_commands.inc`
- `tests/suite_layout.c`
- `tests/suite_m11_app.c`
- `docs/02-feature-matrix.md`
- `src/service/i18n_zh.inc`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-012`）：
   - `TC-FLD-201`：聚焦某 H2 时，隐藏位图 = 该 H2 之前顶层块 + 下一个同级或更高级标题起的后续块，保留 H2 自身与其下属 H3/正文；隐藏区之外不残留任何块。
   - `TC-FLD-202`：进入章节聚焦前手动折叠了聚焦章节内的一个代码块和章节外一个 H3；聚焦再退出后，逐块比较手动折叠造成的隐藏状态与聚焦前完全一致，章节外隐藏不再生效。
   - `TC-FLD-203`：正交状态：开启 F8 专注模式后再开章节聚焦，两个布尔/状态字段互不清除；退出章节聚焦后 `focus_mode` 仍保持原值；切换源码模式不修改 `focus_active` 与文本内容。
   - `TC-FLD-204`：聚焦下跳转规则：目标在当前章节内时保持聚焦并跳到目标；目标在章节外时退出聚焦并跳到目标；点击大纲聚焦外标题改为聚焦新标题（新章节标题名显示在横幅/状态中）。
2. [guided] 在 `fold.h/.c` 实现 focus 范围计算、hidden map 合并规则与大纲切换聚焦纯函数，跑 `suite_layout` 测试。
3. [guided] 在 `shell.c` 主画布/分屏画布上方加一个轻量 CUI 横幅（非 modal、透明/主题卡片背景、左侧文本 `"正在聚焦：<标题文本>（其他章节已临时隐藏）"`，右侧按钮 `"退出章节聚焦"`），仅在 `focus_active && shell->render` 时显示，不挡文档点击；顶部标题文本截断到 80 UTF-8 字节于字符边界。
4. [guided] 新增命令 `Focus Current Section`（在光标所在章节——找光标上方最近 heading 及所属顶层块范围，光标在第一个标题之前则禁用或提示无章节）与 `Exit Section Focus`；View 菜单与右键菜单加对应项；大纲点击与跳转 helper 按上述规则联动（在 `app.c` 找到大纲 `offset` 请求落地和搜索结果落地的公共函数，若有多处独立跳转点，封装 `app_reveal_offset(app, offset, focus_new_section)` 收敛这三处调用并写明重构范围）。
5. [exact] `i18n_zh.inc`、`docs/02-feature-matrix.md` 新增 `FR-PWR-012`（`●`、`P2`、`EXT-B`）。

**Rollback**: 纯视图状态，代码回滚后重启/切文档即清除，源文件零改动。

**Verification**:
- [ ] Automated: `cmake --build build --target yamd_tests` → `.\build\bin\yamd_tests.exe --filter TC-FLD-` → `.\build\bin\yamd_tests.exe --max-level 3`。
- [ ] Manual：长文聚焦中间一个 H2，顶部横幅显示正确标题、外部章节隐藏、内部代码块折叠仍生效；F8 专注模式叠加后再退出章节聚焦，F8 仍开启且原代码块仍折叠；点大纲另一章切到新聚焦；搜索一个聚焦外词自动退出聚焦并落到结果。

**Exit criteria**: `TC-FLD-201`…`204` 全过；`FR-PWR-012` 为 `●`；L1–L3 零失败。

---

### Step B07a: 分屏窗格纯状态机与 session v3 持久化（无 UI） [ ]

**Size**: L
**Agent**: strongest
**FR / TC 前缀**: `FR-PWR-013`（建矩阵行 `◐`）/ `TC-SPL-`
**依赖**: 现有 `yamd_app_tab` 的 `id` 字段（`app.h`）与 `yamd_app_select_tab` 交换模型。

**Context**:
- 采用 D10 焦点交换模型与 D11 会话格式规则。本步把分屏逻辑做成可纯测的状态模块 `src/shell/pane_state.h/.c`（加入 `yamd_shell` 静态库源列表；纯逻辑只操作 C 结构，不依赖 CUI 函数），并升级 `session.h/.c`。
- `yamd_app_tab.id` 是进程内稳定 ID，**重启后 `tab_id` 会重新生成**，因此 session 文件里存的是 **tab 数组下标**（v3 写盘前把运行时 `tab_id` 解析成当前下标；读取后由 app 校验下标再映射回运行时 `tab_id`）。
- session v3 二进制布局（严格按 `session.h` 小端序与现有读写 helper 实现，注释同步更新）：
  - magic `"YAMDSES1"`、version = **3**；header 从 v2 的 64 字节扩为 **112 字节**（v1 header 24 字节、v2 header 64 字节保持不变；读写器按 version 选择 header_size：`v1→24`、`v2→64`、`v3→112`）。
  - 偏移 0–63 与 v2 完全一致；新增字段：
    - `64: uint32 split_open`（0/1）
    - `68: uint32 split_vertical`（0 左右分，1 上下分）
    - `72: float split_ratio`（IEEE754 bits，钳制到 `[0.2, 0.8]`，NaN/越界回退 0.5）
    - `76: uint32 split_focused`（0 或 1，非法回退 0）
    - `80: uint32 split_flags`（bit0 留给 B08 `linked_scroll`，B07 写 0、读时保留）
    - `84: uint32 split_reserved`（0）
    - `88: uint32 split_pane_a_tab`（A 窗格显示的 tab 下标）
    - `92: uint32 split_pane_b_tab`（B 窗格显示的非 A 或允许同 A 的 tab 下标）
    - `96: double pane_a_scroll`（IEEE754 bits，非负有限数）
    - `104: double pane_b_scroll`（同上）
  - 随后每个 tab 仍是 32 字节元数据 + 路径（与 v2 逐字节相同）。v3 reader 在解析完 header 后还要把 `pane_a_tab/pane_b_tab` 与 `tab_count` 做边界检查：`split_open=1` 且 `tab_count >= 1` 时两者都必须 `< tab_count`（`pane_a_tab` 不存在或越界则把 `split_open` 降为 0，按普通单栏恢复 active tab，而不是丢弃整个有效会话；`pane_b_tab` 越界同理降级单栏）。

**改动文件清单（精确 8 个，每行一个文件）**：

- `src/shell/pane_state.h`
- `src/shell/pane_state.c`
- `src/service/session.h`
- `src/service/session.c`
- `CMakeLists.txt`
- `tests/suite_file.c`
- `tests/suite_shell.c`
- `docs/02-feature-matrix.md`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-013`）：
   - `TC-SPL-001`：session v3 写入后读回所有 split 字段、tab 列表、active、window、sidebar 字段完全一致；手工构造 v1（24B header）与 v2（64B header）文件读取后 `split_open==0` 且原有字段默认值/原值正确；截断在 v3 header 第 100 字节或 tab 路径中途的文件返回“无会话”而不越界读；`split_ratio` 写 NaN/5.0 读回被归一化。
   - `TC-SPL-002`：`pane_state` 基础开关：单栏初始只有主 pane（focused pane = A 或 PANE_MAIN 表示主栏），`open_split(current_tab_id, target_tab_id, vertical)` 后两窗格各有 tab_id 与独立 scroll；`split_open=0` 时旧 API 完全等价。
   - `TC-SPL-003`：焦点切换事务纯逻辑：
     - A 显示 tab1、B 显示 tab2；焦点从 A 切到 B 时，状态机输出动作序列 `{save_pane_state(A, current_caret, scroll), activate_tab(B.tab_id), restore_caret_from_pane(B)}`，并将 `focused_pane` 改为 B；
     - 若 B 与 A 同一 `tab_id`（同文档双视图），动作序列**不包含** `activate_tab`，只恢复 B 保存的 caret/anchor 与 scroll；
     - 保存非焦点窗格 A 的 caret 时，用窗格自己缓存的 `saved_caret/saved_anchor` 而非覆盖成当前焦点文档的 caret。
   - `TC-SPL-004`：tab 移动/关闭/激活降级规则（输入 tab_id 列表模拟）：
     - 标签栏选择 tabX：若 tabX 等于另一窗格显示的 `tab_id` 且两窗格当前显示不同 tab，直接把焦点转到那个窗格（不交换成两窗格同 tab）；否则替换当前焦点窗格的 `tab_id` 为 tabX，非焦点窗格保持不变。
     - 移动 tab 顺序不改变窗格绑定（因为绑定 `tab_id` 非数组下标）；序列化为 v3 参数时把 `tab_id` 转成最新下标。
     - 关闭非焦点窗格独占的 tab → 非焦点窗格关闭、剩余窗格扩展为单栏，`split_open=0`；关闭两窗格共享的 tab → 退出分屏并由 app 走原关闭/切换逻辑（纯状态返回目标单栏 tab_id 或 -1 表示无 tab）。
2. [guided] 实现 `pane_state.h/.c`：数据结构只含 `split_open`、`vertical`、`ratio`、`focused`（0/1）、`flags`、两个 `pane { active, tab_id, scroll_y, editor_scroll, saved_caret, saved_anchor }` 与上述转换函数（输出动作枚举数组或让调用方传入回调执行 `activate_tab`，纯函数返回下一步需要调用方做的动作枚举列表最便于测试且不强耦合 app）。
3. [exact] 按精确 112B header 修改 `session.h` 结构体（新增 `yamd_session_split` 子结构挂到 `yamd_session`，含 `open, vertical, ratio, focused, flags, pane_a_tab, pane_b_tab, pane_a_scroll, pane_b_scroll`）与 `session.c` 读写校验；旧代码初始化 `yamd_session` 用 `memset`/`init` 处确保新字段零初始化（检查 `session.c` 内部 zero 函数自动覆盖整个 struct，外部若栈分配未初始化调用 writer 需在调用前清零新字段——`session.c` writer 自身对 `split` 字段做归一化读取并在 `app.c` 会话快照填充处显式赋 0）。`CMakeLists.txt` 把 `pane_state.c` 加入 `yamd_shell` 源列表。
4. [exact] `docs/02-feature-matrix.md` 建 `FR-PWR-013`（`◐`、设计要点注明 B07a 状态与持久化完成，双栏编辑视图在 B07b 完成）。

**Rollback**: 纯状态与 session v3 代码回滚后，新代码写出的 v3 session 文件遇到旧版 reader 会因 version 不匹配安全忽略（`session.h` 契约本就如此），不会崩溃。代码按清单 revert。

**Verification**:
- [ ] Automated: `cmake --build build --target yamd_tests` → `.\build\bin\yamd_tests.exe --filter TC-SPL-` → `.\build\bin\yamd_tests.exe --max-level 3`。
- [ ] Manual：用 Python 脚本读取测试生成的 v3 session 二进制，确认 header version=3、tab 起始偏移 112 且路径长度前缀与文件对齐（或者测试断言首条 path 与写入一致即可覆盖）。

**Exit criteria**: `TC-SPL-001`…`004` 全过；既有 session 测试全过；`FR-PWR-013` 为 `◐`；L1–L3 零失败。

---

### Step B07b: 双窗格画布、焦点切换可编辑、同文档双视图与打开到另一侧 [ ]

**Size**: L
**Agent**: strongest
**FR / TC 前缀**: `FR-PWR-013`（完成后升 `●`）/ `TC-SPL-`（编号 `TC-SPL-1xx`）
**依赖**: B07a `pane_state` 与 session v3。

**Context**:
- 分屏 UI 落点在 `src/shell/shell.c` 的主框架构建（约 7893–7913 行，`sidebar-split` 第二格当前直接调用一次 `cui_canvas_ex(ctx, "editor", ...)`）和 `paint_document`（约 4772 行）。
- 按 D10 实现焦点交换：
  - 状态字段放 `app`/`shell`：`pane_state`（B07a）+ 副视图 `yamd_doc_view split_view` 和源码副视图 `yamd_editor_view split_editor`（在 `shell.h` 的 `yamd_shell` 增加，初始化与析构挂到现有 `shell` init/free 处；`split_view` 的 `follow` 平时置 0，避免非焦点窗格因共享/切换同步被自动滚到焦点 caret）。
  - 每次 `shell` frame 构建前先执行“pending focus transfer”（如果上一帧点击/键盘触发了焦点切换请求）：
    - 解析目标窗格 `tab_id` 到 `tab` 数组下标；若目标 tab 不存在则关闭分屏降级单栏。
    - 先保存旧焦点窗格的 `scroll_y/editor_scroll`（从 `shell->view`/`shell->editor` 或既有字段取）与 `app->doc.caret`/`anchor`（查 `doc.h` 选区 anchor 字段或 `yamd_doc_selection` 返回与 anchor 存储字段，若 anchor 无直接字段就存 `sel_start/sel_end`）到旧窗格 `pane`。
    - 若目标窗格 `tab_id != 当前 active_tab 的 id`：调用 `yamd_app_select_tab(app, target_index)`，它会把旧 `app->doc` 换入旧 tab 槽位并把目标文档换入 `app->doc`；之后对 `shell->view`/`shell->editor` 调用同步/invalidate 使其指向新 `app->doc`（复用 `yamd_app_select_tab` 后原有刷新流程，`app_apply_tab_scroll` 可能先应用了 tab 默认 scroll，接着**用目标窗格保存的 scroll 覆盖**并设置 `follow=0` 一次防止跳回 caret）。
    - 若目标窗格与当前 `app->doc` 同 tab：不 swap 文档，直接把目标窗格 `saved_caret/saved_anchor` 写回 `app->doc` 选区（用 `doc.h` 选区 setter，若只有 anchor/caret 字段则赋值公开结构字段并调 clamp，参考 `app.c` 既有选区恢复代码），并 `yamd_doc_view_scroll_to(&shell->view, target_pane.scroll_y)`。
    - 更新 `focused_pane` 和 `shell->canvas_id` 为当前焦点窗格画布 ID。
  - 解析“非焦点窗格目标 `yamd_doc*`”辅助函数（**极易踩坑点**）：`tab_index` 若是 `app->active_tab`（即两窗格同 tab），目标是 **`&app->doc`**；否则目标是 **`&app->tabs[tab_index].doc`**（`tabs[active].doc` 存的是空占位，绝不传给渲染器）。
- 非焦点窗格绘制与输入：
  - `paint_document` 拆出一个带参数内部函数 `paint_pane_impl(shell, ui, rect, pane_index, doc, is_focused)`：焦点窗格照旧使用 `shell->view` / `shell->editor` 并更新 IME 矩形与滚动条；非焦点窗格先 `yamd_doc_view_sync(&shell->split_view, target_doc)`（源码模式用 `split_editor`），把该窗格 `saved` 选区写进 `split_view.caret/sel_start/sel_end`（绘制参数），用 `yamd_doc_view_paint(&shell->split_view, ...)` 绘制。宽度变化时 layout options width 自动跟随 pane rect。
  - 两个画布分别用固定 CUI ID `"editor-pane-a"`、`"editor-pane-b"`（非分屏时仍用原 `"editor"` 保持既有测试与焦点行为完全不变；从分屏退出回单栏时把 `canvas_id` 重设回 `"editor"` 并触发 `canvas_focus_pending`）。两个画布 `opts.focusable=true`、`opts.component_input=true`。
  - 现有 `route_input` 只接焦点窗格：`shell->canvas_id` 设为焦点窗格 CUI id，`shell->canvas_x/y/w/h` 设为焦点窗格矩形（paint 回调各自按 pane 写自己的 `pane_rect[i]`，只有焦点 pane 写公共 `shell->canvas_*`，否则非焦点 canvas 后画会把主输入坐标系覆盖掉！这是关键顺序坑，写测试断言 split 下 `shell->canvas_w` 等于焦点 pane 宽度而非非焦点 pane）。
  - 非焦点窗格事件：收集各自 `cui_canvas_ex` 返回结果/mouse 信息（先读 `cui.h` `cui_canvas_result` 字段）；点击非焦点窗格正文或在该窗格收到键盘输入前，先发焦点转移请求（本帧不直接在旧缓冲上插字；用 `app` 的 pending 动作在下一帧 swap 完成后若点击带 offset 再设置一次 caret，避免“第一击既切焦点又在旧文档插字”）。滚轮在非焦点窗格矩形内滚动时直接滚对应副视图的 `scroll_y`（若 CUI 全局 wheel id 冲突，给非焦点窗格单独注册 wheel id 或在 `route_input` 里按鼠标坐标位于哪个 `pane_rect` 路由滚轮——优先在统一滚轮消费处按 `pane_rect` 路由，干净且避免双滚）。
- 打开到另一侧（Open in Other Pane）：
  - 命令 `Split Editor Vertically`（左右，或按命名统一：左右分叫 `Split Right`/`Split Editor Left Right`，上下分叫 `Split Down`/`Split Editor Top Bottom`，选简单 `Split View` 左右 + `Split View Horizontal` 上下并在 tooltip 写清方向）、`Close Split View`、`Open in Other Pane…`（打开现有快速打开/文件选择流程，选定路径后目标窗格 `tab_id` 指向该文件打开的 tab：若文件已打开直接用其 tab，否则 `yamd_app_open(app, path)` 打开后把**新窗格**设为其 tab_id 而焦点窗格恢复原 tab_id——注意 `yamd_app_open` 会改变 `active_tab` 到新开文件，若用户想留在焦点窗格编辑原文档，可在打开新 tab 后切回焦点窗格所属 tab；对“Open in Other Pane”定义行为：**焦点转到新打开那一侧**或**留在原侧**？产品定义选“留在当前焦点窗格编辑，其他侧加载目标文档并显示为未聚焦状态”最符合“打开参考资料到旁边”的直觉，测试按此断言）。
  - 开启分屏默认目标：若当前有 ≥2 个打开 tab，A（焦点）保持当前 tab，B 取相邻下一个打开的 tab；若只有 1 个 tab，默认执行“同文档双视图”（两窗格同 `tab_id`，B 初始滚动到当前章节的下一个标题或保持同位置，让用户立即可调）。
  - 会话保存/恢复：在 `app.c` 生成 session 快照处填 B07a v3 字段（把 pane 运行时 `tab_id` 转为 tab 数组下标），启动恢复 session 后若 `split_open` 有效则恢复两窗格 `tab_id`、ratio、方向与焦点（恢复在 tab 打开完成后执行，避免引用尚未加载的槽位）。

**改动文件清单（精确 10 个，每行一个文件）**：

- `src/shell/shell.h`
- `src/shell/shell.c`
- `src/shell/app.c`
- `src/core/cmd.h`
- `src/core/cmd.c`
- `src/shell/app_commands.inc`
- `tests/suite_shell.c`
- `tests/suite_m11_app.c`
- `docs/02-feature-matrix.md`
- `src/service/i18n_zh.inc`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-013`）：
   - `TC-SPL-101`：分屏开启且只有 1 个 tab → 同文档双视图（两 pane `tab_id` 相同）；有 3 个 tab 时默认 A=当前、B=相邻 tab；双画布 ID `"editor-pane-a"`/`"editor-pane-b"` 存在，焦点窗格 `shell->canvas_id` 等于对应画布 ID，`shell->canvas_x/y/w/h` 始终等于焦点窗格矩形（非焦点绘制后不被覆盖）。
   - `TC-SPL-102`：两不同文档 A=`one.md`、B=`two.md`，焦点在 A 输入文本只改 `one.md` 且 `two.md` 不变；点击/模拟焦点切到 B 后，焦点转移完成（A 的 caret/scroll 已保存），再输入文本只改 `two.md`、两文档各只有一次对应修改的 undo、状态栏文件名与 `active_tab` 都指向 `two.md`。任何时刻 `&app->doc` 等于活动 tab 文档（断言活动槽 `tabs[active_tab].doc.len` 是占位 0 或按 `app_active_to_slot` 契约检查，不直接把占位当文档渲染）。
   - `TC-SPL-103`：同文档双视图：A 与 B 同 tab_id，滚动 B 副视图改变其 scroll 不改变 A 主视图 scroll；点击 B 中位置 X 焦点转到 B 后 `app->doc.caret` 等于 X（clamp 后），再点回 A 恢复原 A 保存的 caret；一边编辑文本后另一边副视图 revision 同步更新且源文本一致。
   - `TC-SPL-104`：关闭非焦点 tab → 自动退出分屏变单栏且不丢未保存文本；拖动标签改变 tab 顺序后两窗格仍各显示原来的文档（通过 `tab_id` 解析）；把非焦点 pane 绑定到一个已移动索引的 tab，序列化 session v3 后重启恢复（app 级恢复测试）两窗格文档对应正确。
   - `TC-SPL-105`：“Open in Other Pane”：当前焦点在 `a.md` 编辑到第 50 行，执行 Open in Other Pane 打开 `b.md`，`b.md` 显示在非焦点侧、`a.md` 仍在焦点侧且焦点未跳走、未保存修改仍在；打开已打开的 `b.md` 不新建重复 tab（复用 `yamd_app_open` 去重或先查路径已有 tab）。
2. [guided] 按 Context 完成 `shell.h/.c` 副视图生命周期、双 canvas 构建、`paint_pane_impl`、焦点窗格公共坐标字段隔离、滚轮按 pane 路由和 focus-transfer pending 队列（放在 `app.c` 帧循环每帧输入路由前或 `shell` frame 前执行，禁止在 `cui_canvas` paint 回调里直接 `yamd_app_select_tab` 交换文档——paint 期间改文档会崩，必须帧后/pending 队列执行！这条写进代码注释和测试）。
3. [guided] 接入命令、菜单 View → Split 子菜单（或平级菜单项）、文件列表/文件树右键“Open in Other Pane”（在文件树右键菜单处理处若有位置则加，若跨文件超预算则保留命令面板与 View 菜单入口并在矩阵说明文件树右键入口未加？为了用户易用尽量加：查看 `shell.c` 文件树右键菜单或 `app.c` 文件树命令分发；若需第 15 个文件内可容则加）。
4. [guided] 在 `app.c` 会话快照与恢复处对接 B07a v3 字段；退出分屏（Close Split 或降级关闭 tab）时把当前焦点文档留在 `app->doc`/active tab，非焦点未保存 tab 仍保留在标签栏不关闭（只关分屏不关文档！写测试验证）。
5. [exact] `i18n_zh.inc` 与 `FR-PWR-013`（升 `●`，设计要点写明左右/上下分屏、同文档双视图、完整编辑经焦点窗格、可选联动滚动 B08 提供）。

**Rollback**: 分屏是纯视图状态，用户文档与标签列表在异常时安全降级单栏；代码按精确清单 revert。

**Verification**:
- [ ] Automated:
  ```powershell
  cmake --build build --target yamd_tests yamd
  .\build\bin\yamd_tests.exe --filter TC-SPL-
  .\build\bin\yamd_tests.exe --max-level 3
  ```
- [ ] Manual：打开 `a.md`、`b.md` 开启左右分屏，分别在两窗格打字、删除、Ctrl+Z（每次先切焦点），验证没有串文档；同文档双视图两侧分别滚到不同章节、交替点击定位光标；拖宽分栏分隔条不溢出；重启应用恢复分屏两文档与比例；Close Split 后两篇未保存修改都还在标签页里。

**Exit criteria**: `TC-SPL-101`…`105` 及 B07a 测试全过；`FR-PWR-013` 升 `●`；L1–L3 零失败；手测确认 paint 回调内无 tab swap。

---

### Step B08: 分屏可选同步滚动（默认关闭）与跨窗格导航映射 [ ]

**Size**: M
**Agent**: default
**FR / TC 前缀**: `FR-PWR-014` / `TC-SPL-`（编号 `TC-SPL-2xx`）
**依赖**: B07a/B07b 双窗格滚动与副视图；前置计划 `link_index` 标题 slug 或 B05 heading AST 映射。

**Context**:
- 同步滚动默认 **OFF**（D 需求明确要求）。开关命令 `Toggle Linked Scrolling`（仅在分屏开启时可用），状态存于 B07a `pane_state.flags` bit0（session v3 已预留 `split_flags` 偏移 80，本步直接把 bit0 接上持久化，无需升级 session 版本）。
- 同步策略纯模块 `src/service/scroll_sync.h/.c`：
  - **同文档双视图**：优先按源码位置对齐（A 当前顶部可见块的 `source start` 映射到 B 同一 source offset 对应块顶），这样相同宽度两侧逐行对齐、不同宽度标题仍对齐；若用户显式在 B 窗格设置独立锚点后同步？V1 用同一 `source offset → y` 映射即可。
  - **不同文档**：以标题为锚点。输入 A 当前顶部可见字节 offset 和 A 的标题列表（`start`, `level`, 规范化标题可见文本、slug），找 `offset` 所在或上方最近的标题 `hA` 与段内进度 `fraction`（`offset - hA.start` / `(next_heading_start - hA.start)`，无下一标题用文档长度；fraction 钳制到 `[0,1]`）；在 B 文档中找**相同规范化标题文本**（先比 slug 再比文本，优先从上次匹配到的 B 标题下标附近找同名最近项，处理两文档有多个同名标题如多个“概述”）的目标标题 `hB`，映射到 `hB` 对应视图 y 坐标 + `fraction` 乘以 B 该节高度（上限不超过下一节起点）。若 A/B 找不到共同标题（例如参考手册毫无同名标题）回退为**总滚动比例** `ratio = scroll_y / max_scroll_y`。
  - 视图块顶坐标通过 `yamd_lazy_block_top` 或 `yamd_doc_view_scroll_to_offset` 间接求取：先读 `doc_view.h` 公开函数，若已有 offset→y 查询（搜索 `offset_to` / `y_for`）直接用，没有则在 `doc_view.c` 加一个小的只读查询 `yamd_doc_view_y_for_offset(const yamd_doc_view*, size_t offset)`（利用 lazy top + block box 内位置或近似块顶，精确到块级即可，不为同步滚动全量排版所有块）。

**改动文件清单（精确 14 个，每行一个文件）**：

- `src/service/scroll_sync.h`
- `src/service/scroll_sync.c`
- `src/shell/doc_view.h`
- `src/shell/doc_view.c`
- `src/shell/app.c`
- `src/shell/shell.c`
- `src/core/cmd.h`
- `src/core/cmd.c`
- `src/shell/app_commands.inc`
- `CMakeLists.txt`
- `tests/suite_file.c`
- `tests/suite_m11_app.c`
- `docs/02-feature-matrix.md`
- `src/service/i18n_zh.inc`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-014`）：
   - `TC-SPL-201`：标题锚点映射：A 滚动到 `## 安装` 下方 50% 处，B 有同名标题 `## 安装` 但前文长度不同，映射结果落在 B 的 `## 安装` 节内约 50% 处（误差不超过 B 该节高度 5%），而不是按全文比例跑偏到别的节。
   - `TC-SPL-202`：重复同名标题消歧：A 有连续两个 `## 概述`，A 在第二个时映射到 B 的第二个 `## 概述`（按标题出现序号配对优先于 nearest 启发式：直接实现“第 k 个同名标题对第 k 个”，比模糊启发式确定得多）；B 没有第二个同名标题时回退比例滚动。
   - `TC-SPL-203`：无同名标题时按比例回滚，比例在 `[0,1]` 内；`max_scroll<=0`（一页装得下）映射到 0，不除零出 NaN。
   - `TC-SPL-204`：防回环状态机（纯状态或小 helper）：用户滚 A → A 为主动源驱动 B 一次，B 的程序化滚动**不会**反过来再驱动 A（测试模拟同一帧先滚 A 再检查无反向二次调用）；用户随后滚 B → 主动源切到 B 驱动 A；开关关闭时任意一侧滚动另一侧 `scroll_y` 完全不变。
   - `TC-SPL-205`：默认关闭验证：新建分屏 `linked_scroll == 0`；打开 session v3 `flags=1` 后恢复开启，普通 toggle 往返持久化。
2. [guided] 实现 `scroll_sync.h/.c`（纯函数输入两侧标题数组及总/当前滚动参数，输出目标比例或目标标题 index + fraction；以及防回环 source token `last_applied_token`）。找到 `doc_view` 当前顶部可见 offset（若现有接口只有 `scroll_y`，用 lazy `block_top` 二分查最上方块或 `yamd_doc_view` 现有公开 `top_offset` 函数；若无公开 getter 在 `doc_view.h/.c` 加小 getter，若加文件则控制在 ≤15）。
3. [guided] 在滚轮路由、滚动条 drag 和键盘 PageUp/Down 滚动完成后调用同步入口（仅当 `split_open && linked_scroll`）：先更新焦点/被滚 pane 的视图位置，再把目标 pane 对应 `y` 传给 `yamd_doc_view_scroll_to(&split_view, y)` 或主 `shell->view`（源是非焦点视图时用 `split_view`，目标为主视图时用 `shell->view`），并更新该 pane 保存的 `scroll_y`；设置 `suppress_sync_origin` 标记防止下一帧布局 sync 把程序化滚动误判为用户滚动。Tab 切换/焦点交换过程中（D10 焦点转移帧）**暂停一帧同步**，避免交换瞬间两边位置互拉。
4. [exact] 更新 `CMakeLists.txt`、`i18n_zh.inc` 与 `docs/02-feature-matrix.md` `FR-PWR-014`（`●`、`P2`、`EXT-B`）。

**Rollback**: 同步滚动默认关闭，回滚代码即完全恢复独立滚动，无文件副作用。

**Verification**:
- [ ] Automated: `cmake --build build --target yamd_tests` → `.\build\bin\yamd_tests.exe --filter TC-SPL-` → `.\build\bin\yamd_tests.exe --max-level 3`。
- [ ] Manual：两篇结构相近但段落长短不同的设计文档分屏，默认滚左栏确认右栏不动；开启同步滚动后左右交替滚动，两边都停在相同章节且光标不被强拉、没有抖动回弹；打开同一文档两侧也能同步对齐章节。

**Exit criteria**: `TC-SPL-201`…`205` 全过；`FR-PWR-014` 为 `●`；默认 `linked_scroll==0` 有测试断言；L1–L3 零失败。

---
### Step B09: 标签页固定、防误关/关闭其他、分屏保护与 session v4 [ ]

**Size**: M
**Agent**: default
**FR / TC 前缀**: `FR-PWR-015` / `TC-SPL-`（编号 `TC-SPL-3xx`）
**依赖**: B07a/B07b 分屏 tab 生命周期策略；B08 session v3（本步在其上升 v4）。

**Context**:
- 标签栏组件是 CUI 的 `cui_doc_tabs_ex`（`shell.c` `build_tabs` 约 866 行）：`cui_doc_tab` 结构当前只有 `title/icon/tooltip/dirty`（`third_party/cui/include/cui/cui.h` 约 3776 行），实现在 `third_party/cui/src/cui_chrome.c`。仓库已有对 CUI 的本地补丁先例（如 `cui_split_opts.first_hit_opaque` 注释明确写了 “YaMD local patch”），因此在 `cui_doc_tab` **末尾**追加 `bool pinned;` 并在 `cui_chrome.c` 绘制一个小 pin 标记属于项目既有扩展方式（先读 `cui_doc_tabs_ex` 实现，确认结构体默认零初始化与绘制顺序，不破坏其 label 宽度/关闭按钮点击测试）。pinned 标记绘制用简单几何线条/小圆点（不依赖 emoji 字体），`pinned` 标签可保留关闭 X，但应用层拦截关闭请求并给提示（X 也拦，规则统一：想关先取消固定）。
- 固定位置规则：pinned tabs 集中在标签栏左侧连续区间 `[0, pin_count)`；固定一个未固定 tab 时用现有 `yamd_app_move_tab` 移到 `pin_count` 位置并设 `pinned=1`（移动过程中保持 `active_tab` 由既有 move_tab 逻辑同步）；取消固定移到固定区末尾（即新 `pin_count` 索引）并设 `pinned=0`。用户在标签栏拖动一个 pinned tab 到 unpinned 区、或拖 unpinned 到 pinned 区：规范化回对应分组边界内（写一个小 `app_normalize_pin_order` 在 `tab_move` 处理后执行，保持相对顺序稳定）。
- session v4 布局（`session.h` 注释同步）：
  - `version = 4`；header **112 字节与 v3 完全相同**（含 split 字段）；v4 reader 按 version 选 header_size：v1→24、v2→64、v3/v4→112。
  - 每个 tab 的 32 字节元数据中，原偏移 20 的 `uint32 reserved = 0` 在 v4 定义为 **`uint32 tab_flags`**（bit0 = `pinned` = 1，其他 bit 写 0 且读时忽略）；偏移 24 的 8 字节 reserved 保持 0。
  - v4 reader 只在 version==4 时从偏移 20 读 `tab_flags & 1`；v1/v2/v3 一律 `pinned=0`。writer 写 `pinned` 位并按 `yamd_session_write` 已有的原子写路径落盘。

**改动文件清单（精确 14 个，每行一个文件）**：

- `src/shell/app.h`
- `src/shell/app.c`
- `src/shell/shell.c`
- `src/service/session.h`
- `src/service/session.c`
- `src/core/cmd.h`
- `src/core/cmd.c`
- `src/shell/app_commands.inc`
- `third_party/cui/include/cui/cui.h`
- `third_party/cui/src/cui_chrome.c`
- `tests/suite_file.c`
- `tests/suite_m11_app.c`
- `docs/02-feature-matrix.md`
- `src/service/i18n_zh.inc`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-015`）：
   - `TC-SPL-301`：session v4 往返：3 个 tab 分别 pin 状态 0/1/1，重启解析后 pinned 对应正确且其他字节（路径、view_scroll、editor_scroll）不变；v1/v2/v3 文件读入 `pinned` 全 0；v4 tab_flags 写入未知高位 bit 时读回只取 bit0。
   - `TC-SPL-302`：Pin/Unpin 顺序与 active 保持：tab 序列 `[A,B,C,D]`（active=B）中 Pin C → 序列 `[C,A,B,D]` 或 `[C,A,B,D]`（移到 pin 区尾部即索引 0）且 `active_tab` 仍指向 B（`yamd_app_move_tab` 内部保证），Pin A → pinned 区 `[C,A]`，序列 `[C,A,B,D]`；Unpin C → `[A,C,B,D]`（C 到 unpinned 区首位）且 active 仍为 B；拖动 pinned C 到索引 3 后规范化仍在 pinned 区内。
   - `TC-SPL-303`：关闭拦截：Ctrl+W、CUI `res.close` 请求、菜单 Close Tab 对 pinned tab 全部不关闭且 `app->message` 提示先取消固定；执行 `Unpin Current Tab` 后 Ctrl+W 正常走原关闭确认流程（脏文档仍弹保存确认，pin 逻辑绝不绕过脏关闭确认）。
   - `TC-SPL-304`：`Close Other Tabs` 保留集 = 当前焦点 tab + 所有 pinned tab + 分屏开启时**另一窗格正在显示的 tab**；其余非保留 tab 若有未保存修改，先按现有批量关闭确认流程处理（不能静默丢弃脏缓冲！复用现有 `yamd_app_close` / close prompt 单文档或逐个确认机制，确认路径不能自造绕过保存提示的删除）。`Close Unpinned Tabs` 关闭所有非 pinned 且不在另一窗格显示的 tab，同样经过脏确认。
   - `TC-SPL-305`：pin 状态存于 tab 而非窗格：把某 tab 移到另一窗格显示或改变焦点窗格后 pinned 属性不变；session 快照序列化时从当前活动文档与槽位元数据正确收集 `pinned`（注意 `app_active_to_slot` 调用时机，别把 active tab 的 pinned 读成 0——复用现有 active 元数据同步 helper，测试专门覆盖 active tab 为 pinned 时保存会话重启后仍 pinned）。
2. [guided] 在 `cui.h` `cui_doc_tab` 末尾加 `bool pinned;` 并在 `cui_chrome.c` 绘制 pin 小图标（同时确保 `cui_chrome.c` 内所有栈上 `cui_doc_tab` 临时变量或 memset 兼容新字段，grep `cui_doc_tab ` 检查）。先跑既有 tab 相关 shell 测试。
3. [guided] 在 `yamd_app_tab` 加 `int pinned` 字段（或元数据区随 active/slot 同步的字段——先读 `app_active_to_slot` / `app_slot_to_active` 两个 helper，把 `pinned` 纳入它们管理的元数据列表或只存 slot 元数据而 active 读取 `tabs[active_tab].pinned`。**更简单方案**：pinned 只存于 `app->tabs[i].pinned` 元数据槽位，`app_active_to_slot` 已经把元数据写回 slot（读这两个函数确认 pinned 是否自动包含在 struct 赋值里——它们是字段拷贝还是整 struct 赋值？`app.c` 689 行看到 `app->doc` 单独交换，说明 `app_active_to_slot` 很可能拷元数据字段；若是逐字段拷贝必须手动加 `t->pinned`！Context 提示务必打开这两个函数检查，测试 `TC-SPL-305` 就是抓这个坑）。
4. [guided] 实现 pin 切换、pin 分组规范化、关闭拦截与 Close Other / Close Unpinned 命令，接入 View 菜单（`app_commands.inc`）与命令面板；若 `cui_chrome.c` 已有 tab 右键菜单 hook 则加“固定/取消固定”，没有则不为此新增复杂 popup 回调（View 菜单和命令面板已足够）。
5. [exact] 升级 `session.c` 读写 v4 并改 `app.c` session 填充/恢复字段，补齐 `i18n_zh.inc`；`docs/02-feature-matrix.md` 新增 `FR-PWR-015`（`●`、`P2`、`EXT-B`）。

**Rollback**: 代码回滚后旧二进制读 v4 session 会因 version!=2 安全视为无会话（既定契约），不崩溃也不改文档。代码按精确清单 revert（含 CUI 两处本地补丁一起 revert）。

**Verification**:
- [ ] Automated:
  ```powershell
  cmake --build build --target yamd_tests
  .\build\bin\yamd_tests.exe --filter TC-SPL-
  .\build\bin\yamd_tests.exe --max-level 3
  ```
- [ ] Manual：固定两个标签（含当前活动标签），试 Ctrl+W、点 X、Close Other，全部被保留；未固定标签被关掉且脏文档弹出保存确认；重启后固定状态和左侧顺序恢复；分屏时 Close Other 不会把另一侧参考文档关掉。

**Exit criteria**: `TC-SPL-301`…`305` 全过；CUI 标签栏测试与 session 测试零回归；`FR-PWR-015` 为 `●`；L1–L3 零失败。

---

## Stage B 收尾门禁（执行者在 B09 提交后、开始 C01 前逐项执行）

1. 确认 Progress Log 中 B01、B02、B03、B04、B05a、B05b、B06、B07a、B07b、B08、B09（共 11 个执行步骤）全部为 `[x]`，无遗留 `[>]`；Progress Log 中不存在名为 `B05`、`B07` 或 `B10` 的行（B05 与 B07 已在计划中预拆为 B05a/B05b、B07a/B07b，TeX 宏功能安排在 Stage C 的 C11/C12）。
2. 跑完整构建、L1–L4 全量测试、CTest 与 `FR-PWR-008`…`015` 追踪断言（把 Stage A 命令中的日志/JSON 文件名换成 `stage-b-*`，FR 范围换成 8–15）：

```powershell
cmake --build build
.\build\bin\yamd_tests.exe --max-level 4 *> build\verify\stage-b-tests.log
if ($LASTEXITCODE -ne 0) { throw "Stage B full tests failed" }
ctest --test-dir build --output-on-failure
if ($LASTEXITCODE -ne 0) { throw "Stage B ctest failed" }
python tools/verify/m11_traceability.py --run-log build/verify/stage-b-tests.log --out build/verify/traceability-stage-b.json
python -c "import json,sys; d=json.load(open('build/verify/traceability-stage-b.json',encoding='utf-8')); want={'FR-PWR-%03d'%i for i in range(8,16)}; bad=[r['id'] for r in d['items'] if r['id'] in want and (not r['explicit_tests'] or r['explicit_missing_from_log'] or r['explicit_failed_tests'])]; found={r['id'] for r in d['items'] if r['id'] in want}; print('missing=',sorted(want-found),'unverified=',sorted(bad)); sys.exit(1 if bad or want!=found or not d['run_log_summary_0_failed'] else 0)"
if ($LASTEXITCODE -ne 0) { throw "Stage B traceability gate failed" }
```

3. 在 Review Log 记录 Stage B 已实测平台、会话格式版本（v4）兼容结论、以及分屏焦点交换 / 停靠会话在异常关闭时的已知边界。更新 `README.md` 增加 Stage B 功能小节（若 B09 提交尚未包含 `README.md`，在 B09 后单独做一个纯文档提交 `docs(power): document Stage B writing workflows`，只 stage `README.md` 和必要的 `docs/03-interaction-layout.md` 布局章节同步，不触碰用户其他文档）。

---
## Stage C — 数据化文档管理、差异合并、汇编与公式宏（EXT-C，12 步）

**阶段目标**：在文本真源不被破坏的前提下提供 Markdown Lint/安全格式化、表格数据互转、Front Matter 属性与筛选视图、跨文件任务汇总、差异/三方合并、多文档书稿汇编与自定义 TeX 宏。
**阶段门禁**：Stage B 收尾门禁通过后才启动 C01。每个步骤独立提交、独立可回滚。

### Step C01: Markdown Lint 规则引擎、语义指纹模块与 Health 面板 Lint 标签页 [ ]

**Size**: L
**Agent**: strongest
**FR / TC 前缀**: `FR-PWR-017` / `TC-FMT-`
**依赖**: A09 `YAMD_SIDEBAR_HEALTH` 面板；A06 链接定义 span 扫描器（用于 reference 规则）。

**Context**:
- `src/core/diag.h` 是 Mermaid/流程图布局模块，**不是**诊断/代码检查框架；YaMD 没有现成文本 lint 面板。为避免再加第 6 个侧栏面板（不动 session 面板范围），本步在已有 Health 侧栏内顶部放两个子页签：`Links`（A09 内容）和 `Lint`（当前活动文档的检查结果）。
- 语义指纹共享模块 `service/md_semantic.h/.c` 在本步建立，供 C01 安全自动修复与 C02 格式化共同使用：
  - 解析两份 UTF-8 文本（`yamd_md_options_typora`，`defer_inlines=0`），逐顶层块及子节点构造规范语义流：
    - 跳过纯空白字节范围与 `MARK` 标记（复用 `yamd_model_block`（`model.h`）对每块产出 `yamd_atoms`，把 `YAMD_ATOM_TEXT` 的解码后 `text/text_len` 与 `style` 语义样式位写入指纹缓冲；对 `WIDGET` 原子从 `atom->node` 追加 `node->type`、`literal`（代码/公式/HTML 叶子等）、`url`、`title`、`align` 或 checkbox/task 状态，保证链接目标、图片、任务勾选框、公式源码变化都能被识别）；
    - 容器/块结构写入节点类型、`level`、`ordered`、`tight`（重要！多空行导致 loose 列表改变时指纹不同，格式器据此拦截）、`list_start`、`align`、表格列数与单元格序列（跳过 `col_dashes` 破折号个数，因为表格对齐加宽/缩窄破折号正是格式化目的）；
    - 链接引用定义（`md_ref`）和脚注：正文链接节点的 `url/title` 已由 AST 解析给出，只要引用 label 重命名但 url/title 不变语义仍等价；脚注按“引用首次出现顺序 + 每个 label 对应定义内容的规范子流”比较（C02 重排脚注定义位置时 label 与正文顺序不变则指纹相等），同时验证引用到的脚注 label 集合完全一致。
  - 返回 64 位稳定哈希（如 FNV-1a 64）+ 可选详细差异位置诊断（测试断言等价/不等价布尔值即可，哈希碰撞测试同时保留规范化字符串精确 `memcmp` 选项——提供 `int yamd_md_semantic_equal(a, alen, b, blen)` 直接比较规范序列化字节流，不只比哈希，彻底消除碰撞假通过）。
- Lint 规则只做只读扫描，Quick Fix 每个修复也走 `yamd_md_semantic_equal` 门禁（先对当前全文试算修复后字符串比较语义指纹，不等价则禁用该一键修复按钮并注明原因）。

**V1 Lint 规则固定清单**（ID 字符串用于持久化/设置与测试断言）：
1. `heading-blank-lines`：顶层 `YAMD_MD_HEADING`（不在 list/quote 容器内）前若不是文档首行/Front Matter 后紧接（统一风格：前面除文件开头或 Front Matter 闭合行紧邻情况外需空行——**选定简单规则**：前面非空行且不是文件第一行则提示补一个空行；后面若紧跟非空内容且不是文档结尾则提示补一个空行）。Fix：精确插入一个原文档主换行序列（CRLF/LF）。
2. `list-marker-consistent`：同一父列表容器下兄弟项 marker 字符（`-`/`*`/`+`）不一致时报 style 提示（AST `node->bullet` 字段）；Fix 只改 marker 单字节为该列表首项字符，且改后经 `yamd_md_semantic_equal` 校验。
3. `list-indent-inconsistent`：兄弟项行首空格缩进宽度不一致时报提示（只报不修或仅对差值 ≤2 空格的兄弟行首缩进修为一致——选“报告且仅对单行首段缩进差 ≤2 的项提供安全缩进修复”，其余只报不自动改）。
4. `trailing-spaces`：非代码块、非 Front Matter 的行尾空格：默认允许恰好 2 个空格作为硬换行（`allow_hard_break=true`）；1 个尾随空格报提示（Fix 删掉这 1 个空格），≥3 个尾随空格报提示（Fix 收敛为 2 个空格，保留硬换行语义）；空行上的空格报提示（Fix 清空行尾空格）。
5. `link-ref-duplicate-identical`：同名 reference label 定义了两次及以上且目标 URL/title 完全相同（按 label 规范化折叠比较）时，对多余重复定义给 Fix（删除多余定义行及多余空行）；URL/title 不同的冲突定义只报 warning（`link-ref-conflict`）不给自动删除 Fix。
6. `footnote-missing-def` / `footnote-unused-def`：正文引用 `[^x]` 但全文无 `[^x]:` 定义报 `footnote-missing-def`（warning，无自动 Fix，绝不猜内容）；有定义但正文从未引用报 `footnote-unused-def`（info，默认只报不自动删，V1 不提供一键删除未引用脚注防误删草稿）。

**改动文件清单（精确 15 个，每行一个文件）**：

- `src/service/md_lint.h`
- `src/service/md_lint.c`
- `src/service/md_semantic.h`
- `src/service/md_semantic.c`
- `CMakeLists.txt`
- `src/core/cmd.h`
- `src/core/cmd.c`
- `src/shell/app_commands.inc`
- `src/shell/shell.h`
- `src/shell/shell.c`
- `src/shell/app.c`
- `tests/suite_file.c`
- `tests/suite_m11_app.c`
- `docs/02-feature-matrix.md`
- `src/service/i18n_zh.inc`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-017`）：
   - `TC-FMT-001`：语义指纹等价：`- a` vs `* a`（无序 marker 换）、表格 `|a|---|` 不同破折号宽度/补空格、标题前后多空行增减（**多空行减少不改变块结构时**）、ATX `## 标题` 尾闭合 `##` 差异 → `yamd_md_semantic_equal` 为 1。不等价对照：正文改一个词、链接 URL 改了、任务 `[ ]` 变 `[x]`、表格列对齐改（left 变 center）、紧凑列表被多空行改成 loose 列表、代码块里多空行被改、脚注 `[^a]` 指向的定义文本被改 → 全部返回 0。
   - `TC-FMT-002`：heading-blank-lines 在文档首行不误报、CRLF 文档 Fix 插入 `\r\n`、blockquote/list 内标题不误当顶层报、Front Matter 紧邻标题按既定规则测试一致。
   - `TC-FMT-003`：list marker 一致性检测只针对同一 list 的兄弟项，嵌套子列表用自己的首项 marker；分隔线 `---`/`***`（`YAMD_MD_HR`）不触发；marker Fix 经语义指纹验证后一次撤销恢复。
   - `TC-FMT-004`：trailing-spaces：恰好 2 空格不报、1 空格报且 Fix 后语义等价、4 空格 Fix 为 2 空格且硬换行 `<br>` 语义不变（测试 `yamd_md_semantic_equal` 为 1）、代码块与 Front Matter 尾随空格一律不报不改、空行空格可安全清空。
   - `TC-FMT-005`：reference 完全相同重复定义 Fix 删后语义等价；同 label 不同 URL 报 conflict 且不可自动修；footnote 缺定义与未使用报告行号/label 准确，代码块中的 `[^x]` 不触发。
   - `TC-FMT-006`：Lint UI 集成：Health 面板切到 `Lint` 子页签后显示当前文档问题列表（行号、规则 ID、说明），点击一条跳到精确 `start` 偏移并选区，点 Quick Fix 后文档内容按预期改变、`Ctrl+Z` 一次恢复且 Lint 列表自动刷新；切换文档标签后 Lint 列表切换到新文档结果，文档编辑防抖 300ms 后在后台/轻量重算（文档 <2 MB 可在后台快照计算）。
2. [guided] 实现 `md_semantic.h/.c`（规范序列化字节流直接比较，`yamd_model_block` 必须对每块调用以获取解码后 text，调用前 `yamd_md_ensure_inlines` 确保全部 inline 已解析；跳过 MARK，保留 TEXT/WIDGET 顺序与样式/链接属性/列表结构 flags）。
3. [guided] 实现 `md_lint.h/.c` 与规则表（规则 ID 常量、开关参数掩码默认全开，后面 C02 可传规则子集）；所有 Fix 输出 `{start, end, replacement}` span 而非直接改 doc；Quick Fix 入口统一走 `md_semantic` 校验后再 `yamd_doc_replace` 一个事务执行。
4. [guided] 在 `shell.c` Health 面板顶部加两个按钮切换 `Links`/`Lint` 子页（状态字段放 `shell.h` 如 `health_subtab`，0=Links 默认保持 A09 行为，1=Lint），Lint 子页渲染当前文档诊断缓存（点击行跳转复用 `app` 跳转 offset helper；若 B05/B06 的跳转自动展开隐藏区 helper 已存在，跳 Lint 项也调它确保折叠代码/标题里的问题跳过去时自动可见）。新增命令 `Lint Current Document`（切到 Health 面板 Lint 页并立即扫描）。
5. [exact] `docs/02-feature-matrix.md` 新增 `FR-PWR-017`（`●`、`P2`、`EXT-C`，设计要点列明 6 组规则与安全 Quick Fix 语义校验边界）；`i18n_zh.inc` 补齐按序中文翻译。

**Rollback**: Lint 结果在内存，Quick Fix 是正常文档事务可 Ctrl+Z；代码按精确清单 revert。

**Verification**:
- [ ] Automated:
  ```powershell
  cmake --build build --target yamd_tests
  .\build\bin\yamd_tests.exe --filter TC-FMT-
  .\build\bin\yamd_tests.exe --max-level 3
  ```
- [ ] Manual：对一份故意混用 `-` 和 `*`、含 1 个尾随空格、代码块行尾空格和重复引用定义的 `.md` 打开 Health → Lint：代码块尾随空格不报、重复冲突 ref 不能一键删；逐项 Quick Fix 后撤销能恢复；编辑正文后列表自动刷新。

**Exit criteria**: `TC-FMT-001`…`006` 全过；`FR-PWR-017` 为 `●`；L1–L3 零失败。

---

### Step C02: 语义守卫的安全格式化器（默认手动运行，保存时格式化可选默认关） [ ]

**Size**: L
**Agent**: strongest
**FR / TC 前缀**: `FR-PWR-018`（建矩阵行 `◐`，C03 表格工具完成后升 `●`）/ `TC-FMT-`（编号 `TC-FMT-1xx`）
**依赖**: C01 `md_semantic` 语义等价比较与 `md_lint` 部分规则检测；A06 未使用引用定义清理纯函数（若需要 cleanup_unused_refs 选项则调用 A06 接口，默认关闭）。

**Context**:
- 格式化函数是纯函数 `yamd_md_format_safe(text, len, options, out_text, report, err)`：内部按固定管线阶段计算候选文本，**每个阶段完成后立刻跑一次 `yamd_md_semantic_equal(original_or_prev_safe, next)`**：
  - 最稳实现采用**逐阶段语义门**：`cur = 原文`；按顺序应用每个启用规则 `next = rule(cur)`，若 `yamd_md_semantic_equal(cur, next)` 为 0 则**丢弃该规则这次对全文的结果**并记入 `skipped_rules[]`（或只对单块做 try-apply，逐块通过语义比较才保留该块修改——逐块门颗粒度更细且容易定位，推荐“以候选块为单位的 apply-try-check”：表格块逐个格式化校验、每个列表块逐个整理校验、标题空行按区域插入后整体校验）。最终还做一次全文 `yamd_md_semantic_equal(input, final)` 双保险；最终失败则返回 `changed=0` 与原文字节不变，报告哪些规则被拒。
- 格式化规则与边界（D14）：
  1. `table_align`：对每个 `YAMD_MD_TABLE` 解析出每行单元格 raw 范围（复用 `yamd_table_row_range` / `yamd_table_cell_range` 或基于 AST 行列 `start/end` 与转义 pipe 规则的纯切分函数，保证 `` `a|b` `` 与 `\|` 不切列）。计算每列最大显示宽度（用 UTF-8 码点宽度近似或码点数+东宽字符计 2：选确定性 UTF-8 codepoint 宽度函数 `wcwidth` 不跨平台统一，自己写 `utf8_display_width`：ASCII 1、常用 CJK/全角区间 2、其余 1，测试固定规则），把每行规范为 `| cell_pad | cell2 |`（最外侧保留 pipes，cell 左右各 1 空格，中文按宽度补空格使 `|` 视觉对齐），分隔行按 `align`（0 写最小 `---` 补足列宽、1 `:--` 左冒号、2 左右冒号、3 右冒号，总破折号长度与列宽协调且每格至少 3 个 `-`）。**不得改任何 cell 内非首尾 padding 字节**（单元格内原文去首尾空白后原样写回，内部双空格/转义/code span 保留；若 cell 原文含首尾特殊空格需小心，semantic check 把关）。
  2. `list_indent` / `list_marker`：对每个顶层列表（含嵌套子列表的相对缩进）统一同级 marker 为配置字符（默认 `-`）和同级缩进步长（默认 2 或按 marker 宽+1 空格即 `- ` 后内容列对齐，选 marker 宽 + 1 空格标准，例如 `- ` 内容列 2、子级缩进 2 空格；`1. ` 内容列 3，有序列表保持各自编号原值只调整缩进与分隔空格 `1. ` 后单空格）。只在列表项首行 marker 与行首缩进区间修改，不碰多段续行内部缩进（除非对应 continuation 前缀同步且语义检查通过；V1 保守只改 item 首行 marker+空格区间）。有序列表编号**不强制重排为 1,2,3**（`1.` 全 1 风格合法且用户常用，提供 `renumber_ordered` 选项默认 false）。
  3. `heading_blank_lines`：用 C01 规则对顶层标题前后补空行（不删除多余空行，避免影响松散列表以外的视觉节奏？多余连续 3+ 空行可收敛为 1 空行但列表项间会改变 tight→loose，语义门会自动拒绝涉及列表的改动；V1 只补空行、不删空行更安全）。
  4. `ref_order`：把文档顶部正文区之外（正文之后）的 reference definition 行（A04 扫描出的单行安全定义，不含复杂多行 title）按规范化 label 字典序集中排列到末尾连续块，未在块内的复杂定义留在原位不动；绝不删除重复非等价定义。`cleanup_unused_refs` 默认 false。
  5. `footnote_order`：把文档末尾的 footnote 定义块（`[^label]:` 起至下一个未缩进非空块级起始行之前的连续缩进续行/段落块——纯行块扫描保守限定：只处理**单行 footnote 定义**或续行全部以 ≥2 空格/tab 缩进的定义块）按正文首次引用顺序排序（未被引用定义保持原相对顺序排最后，不删除），同步校验 `yamd_md_semantic_equal`。
  6. `trailing_spaces`：用 C01 安全尾随空格规则清理（保留 2 空格硬换行）。
- 设置与开关：`settings.c` 新增 `format_on_save`（默认 0）以及格式化选项在对话框中的开关记忆（放 `settings` 一个整型位掩码 `format_rules_mask` 即可，默认全开除 cleanup_unused_refs / renumber_ordered）。设置保存时格式化的触发点：在 `yamd_app_save`（`app.c` 中查保存入口）确认文档无外部冲突、即将写入前：若 `format_on_save` 开启，先在**内存缓冲**调用格式化器，若返回 changed 则用一次事务替换 `app->doc` 全文（这样格式化也能被 Ctrl+Z 撤销！不要直接格式化磁盘字节绕过文档 undo），然后继续原保存流程；若格式化因语义不等价返回未改变，照常保存原文档并在状态栏提示“格式化已跳过（语义保护）”，不阻止用户保存！

**改动文件清单（精确 14 个，每行一个文件）**：

- `src/service/md_format_safe.h`
- `src/service/md_format_safe.c`
- `src/service/settings.h`
- `src/service/settings.c`
- `src/core/cmd.h`
- `src/core/cmd.c`
- `src/shell/app.c`
- `src/shell/shell.c`
- `src/shell/app_commands.inc`
- `CMakeLists.txt`
- `tests/suite_file.c`
- `tests/suite_m11_app.c`
- `docs/02-feature-matrix.md`
- `src/service/i18n_zh.inc`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-018`）：
   - `TC-FMT-101`：表格对齐 round-trip：不等宽列、中文宽字符、含 `\|`、含 `` `a|b` ``、含对齐 `:--`/`:-:`/`--:` 的 10×6 表格格式化后各列 `|` 按设定的 `utf8_display_width` 对齐，每格语义文本/链接/代码 literal 与原完全一致，`yamd_md_semantic_equal` 为 1；连续格式化第二次输出字节与第一次相同（幂等性！）。
   - `TC-FMT-102`：列表整理：同级混用 `+`、`*` 和 1/3 空格缩进统一为 `-` 与规范缩进，marker 后多空白收敛为 1 空格；有序列表 `1.`、`3.` 原编号默认不变；任务项 `[x]`/`[ ]` 的括号紧跟 marker 后单空格且任务状态不变；嵌套引用/代码块内看起来像列表的文本不动；遇到会触发语义改变的极端输入时该块被跳过而不是强行写入。
   - `TC-FMT-103`：尾随空格保留硬换行（2 空格行后 HTML `<br>` 语义保留）；引用定义重排 label 顺序但全文链接 `url/title` 不变；单行脚注定义按首次引用顺序排列后脚注编号与内容对应不变；未使用引用默认不被删，勾选 `cleanup_unused_refs` 后才清理。
   - `TC-FMT-104`：整体幂等性：对上述混合特性 20 个样本文档各连续跑两次格式化，第二次 `changed == 0` 且输出 `memcmp` 与第一次完全相同（防止格式化抖动）。
   - `TC-FMT-105`：应用与保存：手动 `Format Markdown Safely` 对当前文档产生一次撤销事务（一次 Ctrl+Z 完整还原格式化前字节），文档选区/caret 偏移通过原位置映射或钳制落在合理位置；`format_on_save` 默认 0 时保存不改动文档字节；开启 `format_on_save=1` 后保存干净写盘且 Ctrl+Z 能撤掉保存前的格式化编辑（保存本身不清除文档 undo，验证 `yamd_file_save` 行为）。
2. [guided] 实现 `md_format_safe.h/.c` 纯管线（每个阶段输出规则名、应用块数、被语义守卫拒绝块数统计，供 UI/测试断言）；格式化函数内部不读 `yamd_doc` 状态，纯 `(const char *src, size_t len)` → 新 malloc 字符串，方便跨文件调用（A02 或外部批处理也能用）。
3. [guided] `settings.h/.c` 加 `format_on_save`（默认 0）与 `format_rules_mask`（默认除高风险可选位外全开），JSON 读写与旧配置缺省默认测试；在 `app.c` 保存主入口接入 `format_on_save` 钩子（先 Grep `yamd_app_save(` 定位所有保存路径——手动 Ctrl+S 与定时 autosave：定时 autosave 是否触发格式化？**不触发**，只在用户显式 Save / Ctrl+S 时触发 format_on_save，避免后台自动保存悄悄改动排版；写明代码判断入口）。
4. [guided] 新增命令 `Format Markdown Safely`（默认快捷键候选 `Ctrl+Alt+L` 或 `Ctrl+Shift+Alt+F`，先查 `cmd.c`/keymap 快捷键表避免冲突，冲突则不设）与菜单/右键项。格式化完成后 `app->message` 显示“已整理 N 处；语义校验通过（跳过 M 项有风险改动）”或“无需格式化”。
5. [exact] 更新 `CMakeLists.txt`、`i18n_zh.inc`、`docs/02-feature-matrix.md` `FR-PWR-018`（`◐`，注明格式化核心完成，C03 补列排序/清理等表格工具后升 `●`）。

**Rollback**: 纯文本变换器，已格式化文档 Ctrl+Z 可撤销；代码回滚按精确清单 revert；`format_on_save` 默认关保证回滚后保存行为不变。

**Verification**:
- [ ] Automated: `cmake --build build --target yamd_tests` → `.\build\bin\yamd_tests.exe --filter TC-FMT-` → `.\build\bin\yamd_tests.exe --max-level 3`。
- [ ] Manual：打开 `format_on_save`（默认关先验证保存原文不动），再开启并 Ctrl+S 格式化一篇含复杂表格、脚注、代码块的文档，随后 Ctrl+Z 验证撤销格式化；构造一个格式化会改变 loose 列表的极端例子（可用单元测试模拟）确认自动跳过不损坏结构。

**Exit criteria**: `TC-FMT-101`…`105` 全过（含严格幂等与逐字节撤销）；`FR-PWR-018` 为 `◐`；L1–L3 零失败。

---

### Step C03: Markdown 表格列对齐、列排序与空白清理工具 [ ]

**Size**: M
**Agent**: default
**FR / TC 前缀**: `FR-PWR-018`（完成后升 `●`）/ `TC-FMT-`（编号 `TC-FMT-2xx`）
**依赖**: 现有 `src/core/table.h`（`yamd_table_shape_at`、`yamd_table_row_range`、`yamd_table_cell_range`）与 AST 表格行列解析；C02 `md_format_safe` 的单表格规范化辅助函数（C03 把 C02 内部的“格式化单个表格块纯函数”改为非静态或在 `md_format_safe.h` 声明复用）。

**Context**:
- `table.h` 的契约明确：表格行是一物理源行；`yamd_table_row_range(doc, pos, ...)` 给出整行 `[line_start, line_end)`（不含换行符），`yamd_table_cell_range` 给出单元格 trimmed 内容字节区间，分隔行本身 `cell_range` 返回 0。
- 本步提供 6 个菜单/命令面板命令（作用于光标所在表格；4 个列对齐 + 1 个列排序 + 1 个空白清理）：
  1. `Align Column Left` / `Align Column Center` / `Align Column Right` / `Align Column Default`：只重写**分隔行**光标所在列的破折号 cell 为左/中/右/默认对齐（dash 数满足 GFM ≥3 且与列宽协调，其他 body/header 行文字不变；若其他分隔 cell 为保持等宽需调整破折号数，允许同步调整分隔行其他格破折号，但 header/body 行原字节不动），一次 undo 事务。
  2. `Sort Table Column…`：打开一个简单 modal 参数窗（新增 `table_sort_open` flag 加入 `shell_table_modal`），选项只有：方向 Ascending / Descending 单选、比较类型 Auto / Text / Number 单选、忽略 ASCII 大小写复选框（默认开），底部 Apply/Cancel。排序**只交换 body 行整行字节顺序**（分隔行和 header 不动，行内字节原封不动）：stable sort，比较相等时保持原行相对顺序；空单元格在升序和降序中都排在最后。
  3. `Trim Table Cell Padding`：复用 C02 的单表格格式化纯函数清理单元格首尾多余空白并规范单空格 padding，一次事务。
- C02 实现时须把内部“格式化单个表格块”的纯函数以非静态形式暴露并在 `src/service/md_format_safe.h` 声明（供 C03 `Trim Table Cell Padding` 直接调用，不重写第二份表格规范化逻辑）。
- 数值比较（`Number`）：支持可选前导 `+`/`-`、小数点、科学计数法 `1.2e3` 和千分位逗号（逗号仅当符合 `^[+-]?\d{1,3}(,\d{3})+(\.\d+)?$` 才剥离，否则当普通字符串）；非法数字排在有效数字之后、空值之前。`Auto` 模式先扫整列非空值判定是否**全部**为合法数值：全数值按数值比较，否则整列按文本比较（避免混合列比较器不满足传递性！）。
- `Text` 比较：ASCII 大小写折叠（由 ignore_case 开关控制）后按 UTF-8 字节字典序比较，不引 locale 依赖，保证跨平台排序结果可复现。
- UI 放置：菜单表格右键分组（`YAMD_CMD_CTX_TABLE` 上下文）与命令面板入口；光标不在表格内时命令 `avail` 返回不可用或执行后给 `app->message` 提示，不修改文档。

**改动文件清单（精确 14 个，每行一个文件）**：

- `src/service/table_tools.h`
- `src/service/table_tools.c`
- `src/service/md_format_safe.h`
- `src/core/cmd.h`
- `src/core/cmd.c`
- `src/shell/app.c`
- `src/shell/shell.h`
- `src/shell/shell.c`
- `src/shell/app_commands.inc`
- `CMakeLists.txt`
- `tests/suite_table.c`
- `tests/suite_m11_app.c`
- `docs/02-feature-matrix.md`
- `src/service/i18n_zh.inc`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-018`）：
   - `TC-FMT-201`：对齐分隔行重写：光标在数据行第 2 列，设右对齐后只有分隔行第 2 格变 `---:`（列宽对齐规则与 C02 一致则分隔格 dash 数与宽度匹配，其他格宽度同步适配但不改 header/body 行文字；测试断言对齐值与分隔行合法，其他非分隔行**整行字节不变**）。一次 Ctrl+Z 恢复。
   - `TC-FMT-202`：稳定排序与行字节不变：含重复 key 的 body 行（如 `b, row1` / `b, row2`）升序排序后 row1 仍在 row2 前；排序后每行字符串与原某一行逐字节相等（含行内反引号、转义 `\|`、中文和尾随 cell 空格均未改）；header 与分隔行原位不动；只有 1 行 body 或空表时 `changed==0` 不产生撤销记录。
   - `TC-FMT-203`：`Auto` 数值判定与传递性：全数字列（含 `-2`、`10`、`1e2`、`1,000`）升序为 `-2 < 10 < 1e2=100 < 1,000`；含一个非数字 `abc` 时整列转文本字典序排序（比较器严格弱序无循环）；空单元格在升序和降序中都排在最后；并列数值保持原始行顺序。
   - `TC-FMT-204`：非法表格/分隔行/光标不在表格时三个命令安全返回 0 不改文档；排序前后列数与每行 cells 集合一致（排序不会改变表格维度）。
2. [guided] 实现 `table_tools.h/.c` 纯规划函数：输入源码与表格起始位置/目标列参数，输出替换整张表格文本区间的新文本（或空变更标记）。排序后 caret 跟随被移动行内容移动：记录原 body 行下标到新 body 行下标的置换映射，用 `yamd_table_cell_position` 计算移动后该行同列的新 caret 偏移。每个命令整表一次 `yamd_doc_replace` 并包在一个事务内完成，不产生多次撤销步。
3. [guided] 在 `shell.h` 添加排序参数 modal 字段（`table_sort_open`、`table_sort_dir`、`table_sort_mode`、`table_sort_ignore_case`）并在 `shell.c` 实现该 modal 构建函数（加入 `shell_table_modal`，含参数 radio/checkbox 与 Apply/Cancel）；在 `build_context_menu` 的 `YAMD_CMD_CTX_TABLE` 分组与 `yamd_cmd_table` 登记 6 个命令枚举（插在 `YAMD_CMD_COUNT` 紧前、不改旧枚举数值）：`Sort Table Column…`、`Align Column Left`、`Align Column Center`、`Align Column Right`、`Align Column Default`、`Trim Table Cell Padding`。
   - `Sort Table Column…`（打开参数窗）
   - `Align Column Left` / `Align Column Center` / `Align Column Right` / `Align Column Default`（可只加前 3 + Default 合并在 tooltip 右键？4 个枚举成本低，全部加）。
   - `Trim Table Cell Padding`。
4. [exact] `CMakeLists.txt`、`i18n_zh.inc` 与 `FR-PWR-018`（升 `●`，设计要点综合 C02+C03 范围：表格对齐/列排序/空白整理、列表与空行/引用/脚注顺序、语义守卫、可选保存时格式化默认关）。

**Rollback**: 所有表格操作都是单事务文档编辑，用户 Ctrl+Z 可恢复；代码按清单 revert。

**Verification**:
- [ ] Automated: `cmake --build build --target yamd_tests` → `.\build\bin\yamd_tests.exe --filter TC-FMT-` → `.\build\bin\yamd_tests.exe --filter TC-TBL-` → `.\build\bin\yamd_tests.exe --max-level 3`。
- [ ] Manual：在一个含中文、千分位数字、重复 key 和 `\|` 单元格的表格上按数值降序排一次、设置列居中再 trim padding，检查每列数据对齐预期、行内特殊字符未坏，一次撤销恢复原表格。

**Exit criteria**: `TC-FMT-201`…`204` 全过；`FR-PWR-018` 升 `●`；既有 `TC-TBL-*` 零回归；L1–L3 零失败。

---

### Step C04: CSV/TSV 与 Markdown 表格互转及粘贴预览 [ ]

**Size**: M
**Agent**: default
**FR / TC 前缀**: `FR-PWR-019` / `TC-FMT-`（编号 `TC-FMT-3xx`）
**依赖**: C02/C03 表格解析与生成基础；现有 `io.c` 的 CSV/TSV 若存在先查（已核实 `io.c` 格式表无 CSV，`table.h` 也无 CSV 函数）。

**Context**:
- 新建纯模块 `src/service/csv_table.h/.c`，不依赖 UI。CSV 解析遵循 RFC 4180 子集：UTF-8（可剥 BOM）、逗号分隔字段、双引号包裹字段、`""` 转义字面双引号、引号内允许逗号/CR/LF/CRLF、非引号字段不允许裸 `"`（报错给行列偏移）；记录结束支持 CRLF/LF，忽略末尾单个空行尾记录（即文件以换行结尾不多出一行全空记录；真正的空记录 `""` 或单独空行规则明确：单独空行不算记录，与 Python csv 的常见行为做测试固定，选择“完全空白行跳过，含分隔符行保留空字段”并在头文件注释写清）。
- **TSV 规则**：用 tab 分隔字段，字段内双引号按普通字面字符处理（不支持引号包裹多行）；输入中的一行就是一条记录。导出 TSV 时把字段内换行替换为两字符字面 `\n`（反斜杠加字母 n）并把字段内 tab 替换为单个空格，预览中明示“换行已转义为 \n”。**CSV→Markdown 换行规则**：CSV 字段内的真实换行转为 Markdown cell 内的 `<br>`（因 `table.h` 规定 GFM 表格一行对应一个物理源行）；其余字符不做 HTML 转义，按 Markdown 行内语义交给表格渲染，预览顶部固定显示说明“CSV 换行转为 `<br>`”。
- 列数不齐与上限处理：预览计算最大列数 `max_cols`；少于 `max_cols` 的行补齐空单元格；超过首行列数的行同样保留全部字段并补齐列，预览顶部显示提示“有 N 行比首行多出 M 列，已补入额外列”（不静默丢数据）；空输入报“无数据”。资源硬上限：列数不超过 200、数据行数不超过 50,000、总单元格数不超过 2,000,000，任一超限拒绝转换并提示用户先用电子表格软件处理。
- 转义到 Markdown cell 的无损规则：逐字符扫描原始数据字符串，对每个竖线 `|` 字符无条件在其前面插入一个反斜杠 `\`（反斜杠本身原样输出，不额外翻倍）。这样在 GFM 行内解析时，原始普通 `|` 变成 `\|`（解析回字面 `|`）；原始 `\`+`|` 序列变成 `\`+`\|`（前两个反斜杠解析回一个字面反斜杠，后一个转义 pipe 解析回字面 `|`），因此 AST 解析后的 cell 文本逐字节等于原始数据字符串。首尾空白统一 trim 并在预览中注明首尾空格已收敛。测试必须包含原始数据含纯 `|` 和反斜杠加 pipe 两种样例，断言转换后 AST cell 文本与 trim 后原数据逐字节相等。

**改动文件清单（精确 14 个，每行一个文件）**：

- `src/service/csv_table.h`
- `src/service/csv_table.c`
- `src/core/cmd.h`
- `src/core/cmd.c`
- `src/shell/app.h`
- `src/shell/app.c`
- `src/shell/shell.h`
- `src/shell/shell.c`
- `src/shell/app_commands.inc`
- `CMakeLists.txt`
- `tests/suite_table.c`
- `tests/suite_m11_app.c`
- `docs/02-feature-matrix.md`
- `src/service/i18n_zh.inc`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-019`）：
   - `TC-FMT-301`：RFC 4180 CSV：带引号 `"a,b"`、`"say ""hi"""`（解析为 `say "hi"`）、引号内换行（转 `<br>` 后单元格源码不含换行符）、CRLF 与 LF 混合行尾、UTF-8 BOM 剥除、末尾换行不多出空行、全空字段 `a,,c` 保留 3 列。
   - `TC-FMT-302`：转义无损往返：CSV 字段分别为纯文本加 `|`、反斜杠加 `|` 序列（用 `\` 字符常量拼接测试输入）、带首尾空格文本三种；转 Markdown 表格后用 `yamd_md_parse` AST 提取 cell 文本，断言前两个与未 trim 原数据逐字节相等、第三个等于 `"padded"`。
   - `TC-FMT-303`：TSV：含 tab 分隔、字段含双引号按字面、空行跳过、字段内字面 `\n` 处理明确；CSV 与 TSV 显式转换互不混用；自动检测仅在“粘贴预览”开始时统计前 20 行未引号包裹的 tab 数和逗号数：若 tab 明显多于逗号建议 TSV，否则 CSV，用户可在预览下拉手动改（下拉切换后用同一原始剪贴板文本重新解析，不拿上次生成 Markdown 再解析）。
   - `TC-FMT-304`：首行作为表头（`header_row=true` 默认开）生成 GFM 表格：第 1 行为 header，第 2 行生成对齐分隔行（用户选默认左/中/右对齐）；`header_row=false` 时用空表头 `|   |` 或 `Column 1`？选**空表头单元格** `|  |  |` 加合法 `| --- |`（GFM 表格必须有 header 行，空 header 单元格合法且语义测试确认解析器接受）；列数不齐自动补齐最大列数且额外列信息提示计数准确；Markdown 解析后的每个非换行 cell 文本与原 CSV 字段 trim 后一致。
   - `TC-FMT-305`：Markdown → CSV/TSV 导出：取光标所在 `YAMD_MD_TABLE`（用 AST 或 `table.h` cell range 遍历所有行和列，分隔行不导出为数据行！header 行导出为第一行记录），cell 内 `<br>` 在 CSV 导出时可选还原换行或保留字面 `<br>`？规则：**按原始 Markdown cell 可见文本导出**（用 AST 该 cell inline 文本，图片取 alt，格式标记去除与否选“导出可见纯文本”——用 `yamd_model_block` 或 cell 内 text 拼接获得可见文本，把 `<br>` 解析为换行后由 CSV writer 加双引号包裹！这比导出带 `**` 的 Markdown 源码更适合表格程序），CSV writer 对含 `,`、双引号、CR/LF 的字段加双引号并把内部 `"` 变 `""`；TSV writer 对含 tab/换行的字段把换行转成 `\n` 字面序列（并在 UI 提示）；CSV 输出 UTF-8（带 BOM 选项供 Excel 兼容，设置复选框“导出 UTF-8 BOM”默认开——Excel 对无 BOM UTF-8 中文常乱码，默认开 BOM 是重度用户刚需！）。导出字节级 round-trip 测试：`CSV parse -> MD -> parse cells -> CSV write -> CSV parse` 字段值完全相等（忽略首尾空白规范化）。
2. [guided] 实现 `csv_table.h/.c`：动态二维字段表（每个 cell `char *` + len，行列数 `size_t`），严格长度参数而非依赖 NUL（字段内 `\0` 拒绝作为不支持二进制）；转换器与 writer 分离，附 table 提取接口（通过 AST 节点遍历或 `yamd_doc` 源码 + `table.h` 函数）。
3. [guided] UI 集成：
   - `Paste CSV/TSV as Table` 显式命令（命令面板/编辑菜单/右键菜单可用；**不改普通 Ctrl+V 行为**！保持现有 HTML 表格和文本粘贴零回归）。触发时读纯文本剪贴板，解析并打开“CSV/TSV 粘贴预览”modal：
     - 顶部 dialect 选择（Auto detected CSV / TSV 显示 + 下拉可切）、`First row is header` 勾选、对齐方式下拉（Default / Left / Center / Right）、“换行显示为 `<br>`”固定说明；
     - 中部预览前 20 行表格（只读文本网格或虚拟行列表展示 cell 值）与行列总数、警告（列数不齐补齐数、被截断预览前 20/共 N 行、TSV 转义提示）；
     - 底部“插入表格”（一次 `yamd_doc_replace` 事务插入到当前光标或替换当前选区；若当前选区本身是一个完整 Markdown 表格则替换该表格，否则插入光标处）、“取消”。
   - 导出命令 `Export Current Table as CSV` / `Export Current Table as TSV`（光标在表格内时 `avail` 可用）：弹出文件保存选择（复用现有 CUI 保存 picker 流程，在 `shell.c` 加两个 picker mode 或在导出对话框加 CSV/TSV 选项——看 `io.h` `YAMD_EXPORT_FORMAT_COUNT` 是 9 种格式绑定 Typora 功能矩阵，**不要**把 CSV 塞进 `yamd_io_export` 的 9 格式枚举以免破坏 `FR-IO` 既有计数测试；用独立 `save_table_picker` mode 在 `app.c` 处理选定路径调 `yamd_csv_write_table` 原子写出）。默认文件名 `<当前文档stem>-table.csv`（或 `-<N>.csv` 同文档多表用行号命名），写出成功后状态栏提示路径。
4. [exact] `CMakeLists.txt`、`i18n_zh.inc`、`docs/02-feature-matrix.md` 新增 `FR-PWR-019`（`●`、`P2`、`EXT-C`）。

**Rollback**: 粘贴转换是单次插入事务，可 Ctrl+Z；导出只写用户选的新路径，代码回滚按精确清单。

**Verification**:
- [ ] Automated: `cmake --build build --target yamd_tests` → `.\build\bin\yamd_tests.exe --filter TC-FMT-` → `.\build\bin\yamd_tests.exe --max-level 3`。
- [ ] Manual：从 Excel/网页复制带逗号和换行的 TSV 文本，执行 `Paste CSV/TSV as Table`：自动识别 TSV、预览前 20 行、关闭 header 或改 CSV 下拉后预览重算、插入后列对齐正常；把该 Markdown 表格导出为带 BOM CSV 并用文本编辑器打开核对中文与引号字段无乱码。普通 Ctrl+V 原有富文本粘贴不受影响。

**Exit criteria**: `TC-FMT-301`…`305` 全过；`FR-PWR-019` 为 `●`；`YAMD_EXPORT_FORMAT_COUNT` 未变、既有 IO 导出测试零回归；L1–L3 零失败。

---

### Step C05: Front Matter 属性保守 YAML 子集模型（标量/字符串数组读写与 opaque 保留） [ ]

**Size**: L
**Agent**: strongest
**FR / TC 前缀**: `FR-PWR-020`（建矩阵行 `◐`，C06 属性编辑 UI 与筛选完成后升 `●`）/ `TC-PRP-`
**依赖**: D13 设计约束；A02 或普通 `yamd_doc_replace` span 编辑。

**Context**:
- 纯模块 `src/service/frontmatter_props.h/.c`，输入完整 UTF-8 文档文本（从开头判断 Front Matter，不用 `doc->front_matter` 丢字节切片——需要保留精确源码 span，直接扫原文）。
- Front Matter 边界：
  - 第一行（允许 UTF-8 BOM 之后，BOM 不在 `yamd_doc` 文本内但外部纯函数调用兼容 BOM）精确为 `---`（允许尾随空格/tab）；
  - 闭合行为 `---` 或 `...`（允许尾随空格/tab）且不在引号/块标量延续中——保守扫描器按行找第一个独立闭合 fence；若闭合 fence 出现在一个疑似块标量 `|`/`>` 的缩进块内（闭合行若缩进 >0 不算闭合 fence，只认**顶格**无缩进的 `---`/`...`，YAML Front Matter 规范 fence 本就在第 0 列），顶格查找不会误中缩进文本。
  - 找不到闭合 fence 返回“无有效 Front Matter”（不报错崩溃，不把它当 YAML 编辑）。
- 属性条目结构：
  - `key`（原始字符串）、`line`（1-based）、`start/end`（该 key 在原文中的完整字节跨度，含块列表后续 `- item` 行，但不含闭合 fence；若后面紧跟属于该 key 的无空行注释行？保守：块列表只收紧接的 `- ` 项行，遇注释/空行停止跨度）。
  - `kind`：`SCALAR`、`STRING_LIST`（行内 `[a, b]` 或块列表 `- a`）、`OPAQUE`。
  - `scalar` 编辑子类型记录：`plain`、`single_quoted`、`double_quoted`；写回标量时保留原引号风格（原 `plain` 若新值含 `: `、`#`、首尾空格、以 `- ` 开头或 YAML 布尔/数字歧义如 `"123"`/`"true"`，自动改用双引号并转义内部 `\` 和 `"`；原 `double_quoted` 做 JSON 风格 `\"`、`\\`、`\n` 转义；原 `single_quoted` 把 `'` 双写为 `''`）。
  - 块列表 `- item` 项同样记录每项 scalar 风格（默认按原文件首项风格或双引号规则生成）；支持增删项（API 接收新的字符串数组直接替换整个 key 的块/行范围，一次替换计算最干净）。
  - 行内列表 `[a, b]` 解析逗号分隔（单/双引号内逗号不切分、单引号 `''` 转义、双引号 `\"` 转义、去首尾空白），含嵌套 `[...]`/`{...}` 时直接判为 `OPAQUE` 不强行当字符串数组。
- `OPAQUE` 判定规则（D13）：
  - 值为空但后续有非列表缩进行（嵌套 map）→ OPAQUE；值为 `|`、`>`、`|-` 等块标量 → OPAQUE；值含 `&锚点`、`*别名`、显式 tag `!!` 开头 → OPAQUE；键行以 tab 缩进或非简单字符 key（点、空格、`:` 在 key 中）→ OPAQUE 但仍识别跨度（无法确定跨度时把从该行到闭合 fence 或下一个顶格简单 key 之前的行全部归入 OPAQUE 保护块，**绝不拆开被保护块**）。
  - **重复 key**：同一个简单 key 在顶层出现两次及以上时，把涉及的这些重复 key 全部标为 `OPAQUE`（因为改哪一份都有歧义），表单只读展示，不修改也不删除。

**改动文件清单（精确 5 个，每行一个文件）**：

- `src/service/frontmatter_props.h`
- `src/service/frontmatter_props.c`
- `CMakeLists.txt`
- `tests/suite_file.c`
- `docs/02-feature-matrix.md`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-020`）：
   - `TC-PRP-001`：解析典型 Front Matter：`title: "Hello"`、`tags: [a, "b,c"]`、块列表 `tags2:\n  - 中文\n  - x`、数字与布尔标量；key 顺序、行号与字节跨度准确，原文 `source[start:end]` 与该 key 完整定义行范围一致。
   - `TC-PRP-002`：编辑标量保留周围字节：改 `title` 的值后，`# 顶部注释`、空行、`tags` 行、`nested:` opaque 块、`draft: true # 行尾注释` 中 draft 改值是否保留行尾注释？**保守规则：标量原行尾存在未在引号内的 ` #` 注释时保留该注释**（改写 value 区间时只替换 value 字节区间而非整行！最佳设计：每个非 opaque 条目额外记录 `value_start/value_end`（引号字符串含引号，plain 到注释/行尾前 trim），编辑 API 只替换 `value_start..value_end` 或列表整块区间，这样行尾注释天然保留）。测试给 plain 值加含 `: ` 的新值自动加双引号、`single_quoted` 含 `'` 双写、`double_quoted` 含换行/引号转义正确。
   - `TC-PRP-003`：列表增删改：`tags: [a, b]` 改为 `["c", "a,b"]` 后数组元素精确是 `c`、`a,b`；块列表增加第 3 项保持 `  - ` 缩进风格（继承原首项前导空格，无首项默认两空格）；空列表 `tags: []` 解析为空数组且能添加首项（把行内 `[]` 替换为 `[new]` 或块形式，选原形态保持：行内空列表写回行内 `[item]`）；重排列表元素顺序语义指纹（body 全文 MD AST）不变且 key 顺序不变。
   - `TC-PRP-004`：opaque 保护：含 `summary: |` 多行块、嵌套 map `meta:\n  a: 1`、锚点 `x: &a foo` 与引用 `y: *a`、重复 key `tags: [a]\ntags: [b]`、tab 缩进的属性——全部被标 `OPAQUE`，对它们的 `set_value` API 返回 0 且原文字节 0 改动；修改同文件另一个普通 `title` 时所有 OPAQUE 块的字节序列**逐字节包含于新文本且相对顺序不变**（用测试辅助断言原文每个 opaque slice 都在新文中出现且位置递增）。
   - `TC-PRP-005`：新增/删除 key 与边界：在无 Front Matter 文档上 `add` 指定 key 会在文首生成 `---\nkey: value\n---\n`（保留原文首行开始内容）；在已有 Front Matter 中 `add` 插到最后一个顶层条目之后、闭合 `---` 之前；`remove` 仅允许对非 OPAQUE 键调用，删除后相邻空行最多收敛一个不多删；未闭合 Front Matter 拒绝所有写操作。
   - `TC-PRP-006`：通过 `yamd_doc_replace` 在真实 `yamd_doc` 上应用一次属性编辑是一个 undo 事务，`doc->front_matter`（现有导出设置读取的字符串字段，确认 `doc.c` 如何维护 `front_matter`——`yamd_doc_replace` 后 `doc->front_matter` 若需重同步，检查现有 front matter 编辑路径如何处理）和 `typora-root-url` 等已有 Front Matter 功能不损坏。
2. [guided] 实现 `frontmatter_props.h/.c`：
   - 公开数据结构含 key、kind、scalar_style、解码后的标量/字符串数组（malloc 数组 + free 函数）、`key_span_start/end`、`value_span_start/end`、`opaque_reason`。
   - 纯字符串规划 API：解析数组；生成单个属性修改的 `{start, end, text}`（`set_scalar`、`set_list`、`add_key`、`remove_key`），所有函数都先检查目标不是 OPAQUE 且区间落在已验证 Front Matter 内。
   - 对行内列表/块列表统一解码为 `const char **items, size_t count`，写回时选择 `was_inline` 保持行内 `[...]`，块列表保持原缩进 `- `；多行字符串值（标量含 `\n`）用双引号加 `\n` 转义单行写回，不引入 YAML 块标量写语法。
3. [exact] 加入 `CMakeLists.txt`，`docs/02-feature-matrix.md` 建 `FR-PWR-020`（`◐`）。

**Rollback**: 纯模块零自动写入，代码按清单 revert。

**Verification**:
- [ ] Automated: `cmake --build build --target yamd_tests` → `.\build\bin\yamd_tests.exe --filter TC-PRP-` → `.\build\bin\yamd_tests.exe --max-level 3`。
- [ ] Manual：纯模块测试即覆盖所有边界；可用一段含复杂 YAML（`|`、`>`、嵌套、注释、锚点）的样例做 fuzz/随机测试（新增 `TC-PRP-007` 随机插入合法标量值 500 次，每次写回后用解析器确认其他属性值与 opaque 原文不变）。

**Exit criteria**: `TC-PRP-001`…`006` 全过；`FR-PWR-020` 为 `◐`；L1–L3 零失败。

---
### Step C06: 属性表单编辑器、工作区属性索引与保存筛选视图 [ ]

**Size**: L
**Agent**: default
**FR / TC 前缀**: `FR-PWR-020`（完成后升 `●`）/ `TC-PRP-`（编号 `TC-PRP-1xx`）
**依赖**: C05 `frontmatter_props` 模型；A07 `walk_files` 工作区 `.md` 枚举；D3 `yamd_fs` 原子写路径（本步不自动写工作区用户文件，只写 `<config>` 视图 JSON）。

**Context**:
- `yamd_doc` 文本缓冲为 UTF-8，磁盘可能是 GB18030/Big5/Shift_JIS：属性后台索引读取磁盘字节后先用 `yamd_file_open` 或 encoding 探测+`yamd_encoding_decode`（`core/encoding.h`）转 UTF-8 再解析 Front Matter（优先复用 `yamd_file_open` 的只读打开 helper 或直接 `yamd_fs_read_file` + 编码探测函数，读 `file.h` 复用公开探测接口，不自己重实现编码检测）。索引项缓存 `path`、`size`、`mtime`（或内容字节 FNV-1a64 hash 比对），只对 mtime/size 变化或新出现的文件重解析；不建磁盘数据库，纯内存缓存。
- 属性编辑入口（当前文档）：
  - 命令 `Edit Document Properties`（View 菜单/命令面板/Front Matter 源码行右键入口可选）。打开一个非模态或模态属性面板——选用 **modal 表单窗**（复用 `yamd_dialog` 多行/输入组件或 `shell` 自建 canvas 面板，保持键盘焦点管理简单）：
    - 每一行显示属性名、类型徽标（文本/列表/只读复杂）和当前值（列表用逗号分隔输入框，用户输入按逗号解析但支持双引号包裹带逗号值？用 UI 的“逐项列表编辑器”：每个列表项一个小输入行 + 末尾“+ Add”按钮和每项删除按钮，比逗号分隔输入框可靠且没有转义歧义！V1 简化：标量一个 text field；字符串列表在 modal 里用多行文本框“一行一个元素”，列表顺序=行顺序，空行忽略并提示，单元素内换行不支持——一行一项直观无歧义且测试简单！）。
    - `OPAQUE` 行显示原文摘要（只读截断显示），提供“在源码中查看”按钮：关闭弹窗、切到源码模式（若当前渲染模式，切换源码模式）并把 caret 移到该 key 行首。
    - 每个非 opaque 标量行有“删除”按钮（标 `pending_delete` 并划线/灰显，可“Undo pending”恢复）；底部“+ Add Property”输入新 key 与初值（key 只允许 `[A-Za-z0-9_一-鿿-]` 简单键名且不与已有 key 重复，否则提示无效/重复）。
    - 点 **Apply** 时：收集所有变更（修改的 value span 替换 + 删除 span 移除 + 新增 key 插入），因为多个 span 顺序替换会移位，统一用 C05 纯规划函数在一个函数内从后往前应用 span 到文本副本生成完整新文本，校验后**对 `app->doc` 执行一次 `yamd_doc_replace` 事务**（一次 Ctrl+Z 完整恢复全部属性改动），若任一改动让正文/Front Matter 以外字节变化立刻中止（规划函数按 C05 构造本就保证）。Apply 后保持 dirty 状态交由用户 Ctrl+S 保存，不偷偷写盘。
- 工作区属性筛选（File list 侧栏面板）：
  - 在 `YAMD_SIDEBAR_FILES`（文件列表）顶部工具区加一个“属性筛选”折叠栏（展开后显示最多 3 条 AND 条件行）：每条 = 属性 key 下拉（来自后台索引统计出的 key 列表，按出现频率降序、同频字典序，用户也可手动输入 key）+ 操作符（`equals` / `contains` / `exists`；对标量 equals 大小写敏感？默认不区分大小写比较字符串、支持 `case-sensitive` 不需要太多开关，固定：equals 精确字符串比较但忽略大小写；contains 对列表表示“任一元素包含该子串”、对标量表示子串包含；exists 只看该属性存在且非 OPAQUE？`exists` 对 opaque 属性也存在——opaque 属性值本身只是未结构化，key 存在就是 true，`exists` 对全部 key 类型有效）。
  - 筛选激活时文件列表只显示匹配的 `.md` 文件（目录层级可折叠或平铺显示相对路径列表，选简单平铺带目录提示），顶部显示“N 个文件匹配 · 清除筛选”；**筛选状态只保存在内存不持久化到 session**，避免重启后用户看到空文件列表疑惑。
  - 索引更新：打开筛选栏/工作区打开时启动后台扫描，遍历间隔 200ms 让出，未完成时显示“正在建立属性索引…”进度文本；当编辑器保存或外部文件修改事件到达时更新对应单文件索引项（复用现有文件监听/invalidate 回调，若无单文件 hook 则在应用回到前台时按 mtime 增量刷新）。
- 保存属性视图（Saved Property Views）：
  - 存 `<config>/property-views.json`（与 `config.jsonc` 同目录，通过 `app->settings_path` 去掉文件名拼接，仿 `yamd_session_path_from_config` 写法加一个纯函数 `yamd_property_views_path_from_config` 放 `frontmatter_props.c` 或 app 内部 static）。
  - 用该模块内部自包含的小型严格 JSON 读写器（字符串转义 `\" \\ \n \r \t \uXXXX` 支持 UTF-16 代理对解析或拒绝孤立代理、对象键查找限已知键、数组/嵌套深度上限 32、输入文件上限 1 MiB、损坏 JSON 备份原内容到 `.broken` 或报错不覆盖且返回空视图列表——绝不因读损坏文件把它静默清空覆盖！）。
  - 结构：`{"version":1,"views":[{"name":"Drafts","conditions":[{"key":"status","op":"equals","value":"draft"}]}]}`；最多 64 个视图、每个最多 3 条件（与 UI 一致）、单字段长度 ≤256；用 `yamd_fs` 的临时文件写入+替换（若 `yamd_fs` 没公开原子 replace 接口，写 `<path>.tmp` 再 rename 覆盖——参考 `session.c` 保存 session 的原子写法直接复用同一个 write-replace helper 思路，在 Windows 用 `MoveFileExW(..., MOVEFILE_REPLACE_EXISTING)` 或项目已有函数）。
  - UI：筛选栏提供“Save View As…”输入名字保存当前条件、下拉选择已保存视图一键载入条件并应用、Delete View 删除当前选中视图（删除确认一次）；同名保存提示覆盖确认。

**改动文件清单（精确 13 个，每行一个文件）**：

- `src/service/frontmatter_props.h`
- `src/service/frontmatter_props.c`
- `src/shell/app.h`
- `src/shell/app.c`
- `src/shell/shell.h`
- `src/shell/shell.c`
- `src/core/cmd.h`
- `src/core/cmd.c`
- `src/shell/app_commands.inc`
- `tests/suite_file.c`
- `tests/suite_m11_app.c`
- `docs/02-feature-matrix.md`
- `src/service/i18n_zh.inc`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-020`）：
   - `TC-PRP-101`：条件匹配语义：对一批文档（含 plain/引号/数组/块列表/数字标量/OPAQUE）跑 `equals`（忽略大小写，列表匹配任一元素精确等于）、`contains`（列表元素子串匹配、标量子串匹配）、`exists`（含 OPAQUE key 存在即为真）；多条件之间为 AND；空条件列表匹配全部 `.md`；value 为空时 `contains` 等价 exists（写明规则并测）。
   - `TC-PRP-102`：索引增量更新：100 篇 `.md`（其中 3 篇 GB18030 编码、含中文属性值）经索引接口构建，对其中 2 篇改 Front Matter 属性值、1 篇改为非 UTF-8 编码、1 篇删除，模拟 mtime/size 变化或路径移除后更新缓存，重查匹配结果与重新全量扫描完全一致（测试不要求真实线程计时，调用同步 step 函数即可驱动逻辑）。
   - `TC-PRP-103`：批量属性编辑生成一次规划：一次 Apply 同时修改 title 标量、替换 tags 列表、删除一个属性、新增一个属性，所有变更应用后其他键顺序和 OPAQUE 字节不变，且用 `yamd_doc_replace` 一次执行后一次 Ctrl+Z 字节级恢复原全文。
   - `TC-PRP-104`：保存视图 JSON 往返：写入 `<config>/property-views.json`（用测试临时目录 + 内存 fs）含中文 name、特殊引号/反斜杠 value，重新读取后 name、条件 key/op/value、顺序完全一致；读取超过 64 视图或字段超 256 字节的条目截断/丢弃超限条目（写清：超过 64 条时只读前 64 条合法视图，单条字段 >256 字节跳过该视图），JSON 语法损坏时返回错误码**且不覆盖原文件字节**（测试读取后再触发一次显式 Save 才写新内容，自动 load 失败不主动写盘）。
2. [guided] 在 `frontmatter_props.c` 实现条件结构、匹配函数、索引缓存（增删改查与失效判断）和自包含 JSON reader/writer + `property-views.json` 读写（写盘通过注入的 `yamd_fs` 接口便于 `memfs` 测试，测试不写用户真实配置目录！）。
3. [guided] 实现当前文档属性表单 modal（加入 `shell_table_modal` 或独立 flag 并更新 `shell.c` 各处 modal 拦截列表，搜索现有某个 modal flag 在 `shell.c` 的所有引用点保证一致性）：字段编辑、opaque 查看源码、Apply 单事务与一次撤销；OPAQUE 的“在源码中查看”点击后安全跳行。
4. [guided] 在 File list 面板顶部加属性筛选折叠栏（最多 3 条件行，CUI 文本输入 + key 下拉/输入 + op 下拉）与文件列表过滤结果展示；复用 A03/A08 的后台扫描 worker 模式定期解析文件属性并增量更新缓存，点文件打开沿用现有打开路径（含未保存确认）。
5. [guided] 接入 Save/Load/Delete Property View 流程（`<config>` 目录可能尚不存在时先创建目录——查现有保存 session 如何建 `<config>` 目录，用同样 helper），加命令 `Filter Files by Properties`（展开筛选栏并聚焦第一个输入框）和 `Edit Document Properties`；更新 `i18n_zh.inc` 与 `FR-PWR-020`（升 `●`）。

**Rollback**: 属性编辑全是 `app->doc` 一次可撤销事务；筛选栏默认折叠、筛选不持久化；`property-views.json` 只在用户点保存时写且原子替换；代码按清单 revert。

**Verification**:
- [ ] Automated: `cmake --build build --target yamd_tests` → `.\build\bin\yamd_tests.exe --filter TC-PRP-` → `.\build\bin\yamd_tests.exe --max-level 3`。
- [ ] Manual：打开一篇含嵌套 map 和 tags 数组的文档，修改 tags 多行项、删除 title、新增 status=draft 后 Apply，Ctrl+Z 全部恢复；重新 Apply 后在 Files 面板筛选 `status` contains `draft` 能找到该文件及其他草稿；保存视图“草稿箱”，重启后从下拉载入该视图得到相同文件集合；opaque 字段点击“在源码中查看”准确跳到对应行。

**Exit criteria**: `TC-PRP-101`…`104` 全过；`FR-PWR-020` 升 `●`；`config.jsonc` 未新增自定义键且正常设置保存不受影响；L1–L3 零失败。

---

### Step C07: 跨文件任务汇总与源文档安全回写 [ ]

**Size**: M
**Agent**: default
**FR / TC 前缀**: `FR-PWR-021` / `TC-TSK-`
**依赖**: A02 `ws_batch` 单文件批次替换/三种缓冲写策略/批次撤销（单文件勾选即 1 文件 batch 特例）；A08 文件枚举与排除规则；Front Matter tags 复用 C05 解析器。

**Context**:
- 任务来源：GFM AST `YAMD_MD_LIST_ITEM` 的 `task` 字段（`md.h:122`：`0` 非任务、`1` 未勾选、`2` 已勾选）。**精确 checkbox 字节定位**算法：
  - 从 `node->start` 开始跳过行首缩进空格/tab、跳到 list marker（`-`/`*`/`+` 或数字+`.`/`)`）、跳过 marker 后的空格/tab，随后预期字节精确是 `[ ]`（`task==1`）或 `[x]`/`[X]`（`task==2`）；验证这 3 字节后只有该 `[...]` 的左右括号偏移 `[cb_start, cb_start+3)` 可被替换，中间状态字节位于 `cb_start+1`（或整 3 字节替换为 `[x]` / `[ ]`）。若 AST `task` 标记与文本不符则跳过该节点（绝不整行正则盲替换）。
  - 任务显示文本：取该 list item 第一行去掉 marker 和 checkbox 后的文本（或 model 纯文本，截断到 160 字节于 UTF-8 字符边界）；tags 来自该文件 Front Matter 的 `tags` 或 `tag` 属性（字符串数组或单个字符串，兼容大小写 key `tags`/`Tags` 不强制，统一查 `tags` 精确小写即可写明）；同时提供按任务行内 `#tag` 过滤？需求提 tags 过滤用 Front Matter tags 与可选行内 `#tag` 都支持：行内 `#tag` 用简单边界扫描（`#` 前是空格/行首，`#` 后是字母数字/`-`/`_`/`/`或 CJK，遇到空白/标点结束，排除 `#123` 纯数字当标题颜色？排除纯数字 `#tag`）作为附加 tag 列表，筛选框统一匹配两者并标注来源不必要。
- 汇总索引缓存（内存）：后台 worker 遍历工作区 `.md`（排除 `.yamd`、`node_modules`、`.git`、A08 设置的排除目录与符号链接循环），对每个文件提取 `{path_rel, line_1based, cb_start, cb_end, checked, text_preview, tags}`。缓存单文件结果按 mtime/size 校验；每文件任务数上限 10,000，全库汇总条数显示前 50,000 并提示截断。
- UI：用命令 `Open Tasks Overview`（View 菜单、命令面板）打开一个 **非模态大窗口式 modal 或底部/侧栏内嵌视图**——选 modal 体验一致但勾选时不关闭 modal：在 `shell.c` 画一个宽 modal（例如 960×640 或窗口 85% 宽高）带：
  - 顶部过滤行：目录 glob/子串输入框（如 `notes/`）、tag 输入（逗号分隔多个 tag 时按任一还是全部匹配？固定为“多个 tag 需全部匹配 (AND)”并在 placeholder 写明）、状态三态按钮（All / Open / Done，默认 Open 或 All 默认 All）、文本子串搜索框；
  - 结果列表行：复选框 `[ ]`/`[x]`、任务文本（截断显示完整 tooltip）、文件相对路径 + 行号、Front Matter tags；
  - 点击某行文本或“Go to Task”按钮：关闭 modal（或保留 modal 记录位置？关闭 modal 并把该文件打开到活动 tab，定位到 `cb_start` 偏移——若文件在编辑器中有未保存修改，直接打开内存已有 tab 并按**当前内存文本重新查找该行任务 checkbox**（因为磁盘行偏移可能与内存不一致！），找不到该行时退回 `cb_start` 钳制偏移或给提示“任务已在未保存编辑中移动”）。**这条防错定位规则必须写测试**。
- 勾选回写策略（复用 A02 批次引擎与 D3 铁律）：
  - 构造一个只含 1 个 edit（`cb_start..cb_end` → 目标 `[x]`/`[ ]`）的 `ws_batch` 计划并立即执行（A02 已内建：干净打开标签走内存事务+保存、脏打开标签只改内存标 dirty 并报告、未打开磁盘文件原子写盘并保留原编码/BOM、写前 SHA-256 校验）。
  - 回写前还要验证目标字节区间当前内容确实是预期的旧 `[ ]` 或 `[x]`（防止汇总缓存过时导致打勾到刚编辑过的别的文字上！A02 已做整文件 SHA 检查，单文件勾选走同样路径）；如果目标文件是打开且脏缓冲，修改内存 checkbox 字节后保持 dirty **不写盘**（在 UI 上该文件标签显示 `*` 且结果行旁提示“已改内存缓冲（未保存）”），如果用户希望立即落盘提供命令旁提示按 Ctrl+S 保存——默认遵循 D3 脏缓冲不代写盘原则，避免把用户其他未保存编辑强写盘。
  - **统一撤销**：把该次单文件回写纳入 A02 的批次撤销记录栈（作为 `batch_size=1` 的批次项），Tasks modal 工具栏提供“Undo Last Task Change”按钮，调用 A02 批次撤销执行：内存打开的文档逆序应用 reverse edit（一次撤销事务内或直接撤销栈——调用 A02 的 undo 函数而不是外部模拟 Ctrl+Z，因为用户可能在两次任务勾选之间手动在编辑器里敲了字，直接模拟全局 Ctrl+Z 会误撤用户手敲文字！A02 undo 用逆序 span 补偿修复：先核对被改 span 的当前字节是否仍等于上次替换后字节，若是则逆替换；若用户已在那附近手敲导致字节不符则**跳过该文件并报告“该任务附近已有后续编辑，未强行覆盖，请手动核对”**！）。这个安全撤销细节对跨文件任务特别重要，写进测试。

**改动文件清单（精确 14 个，每行一个文件）**：

- `src/service/task_index.h`
- `src/service/task_index.c`
- `src/core/cmd.h`
- `src/core/cmd.c`
- `src/shell/app.h`
- `src/shell/app.c`
- `src/shell/shell.h`
- `src/shell/shell.c`
- `src/shell/app_commands.inc`
- `CMakeLists.txt`
- `tests/suite_file.c`
- `tests/suite_m11_app.c`
- `docs/02-feature-matrix.md`
- `src/service/i18n_zh.inc`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-021`）：
   - `TC-TSK-001`：AST 精确定位：普通任务 `- [ ] a`、`* [X] b`、`+ [x] c`、有序 `12. [ ] d`、嵌套任务（3 空格与 2 空格缩进）、Front Matter 列表中类似 `- [ ] not-task` 不识别（AST Front Matter 不是 LIST_ITEM）、代码围栏内的 `- [ ] code` 不识别、引用块内 `> - [ ] q` 能识别且 span 偏移正确；替换 `cb_start..cb_end` 只动括号内字符。
   - `TC-TSK-002`：过滤：目录子串匹配（正斜杠相对路径统一分隔符）、多个 tag AND 匹配（Front Matter `tags: [work, urgent]` 和正文 `#work` 都能匹配）、状态 All/Open/Done、文本大小写不敏感子串组合条件。
   - `TC-TSK-003`：回写三态（走 A02 batch 测试用临时目录+真实 fs 或 memfs）：未打开磁盘 UTF-8 BOM/GB18030 文件勾选后字节只变 checkbox 位置且编码/BOM/CRLF 保持、磁盘哈希更新；干净打开标签勾选后内存与磁盘都更新且不产生重复 tab；打开且脏标签勾选后内存任务已勾选、**磁盘文件原字节完全未动**、标签 dirty 仍为真。
   - `TC-TSK-004`：安全撤销与过时保护：勾选 A 任务后再对同一行附近手工敲几个字改变 span 周边但保持被改 `[x]` 字节仍在原位置时，A02 span 逆替换只把 `[x]` 改回 `[ ]` 且保留新敲的字；若用户把该 `[x]` 已手动改成 `[X]` 或改掉 `[` 字节使当前 span 内容 ≠ 上次写入文本，则撤销跳过该文件并返回 skipped 状态，文档零改动。过时索引回写测试：索引记录某 offset 是 `[ ]` 但磁盘文件已被外部改为无 checkbox 文本（SHA 变化）→ 回写整批拒绝，文件零改动。
   - `TC-TSK-005`：跳转打开：任务来自未打开文件 `b.md` 时点击跳转到对应行选中 checkbox；任务来自当前**已脏编辑**文件时，按行内容中的任务文本在当前内存缓冲重新搜索定位（找不到旧行则提示不盲跳字节），绝不切到已关闭的其他 tab。
2. [guided] 实现 `task_index.h/.c`（纯 AST 任务提取 + 过滤 + 增量缓存数据结构）；在 `app.c` 复用后台 worker 遍历工作区填充缓存（写文件日志避免 fs 竞态，沿用 A08 对读取失败的跳过计数）。
3. [guided] 实现 Tasks 汇总 modal（非全屏不透明背景，支持 Esc/关闭按钮；勾选复选框时只执行该 1 文件回写并即时更新该行状态、文件 dirty 标记或写盘结果提示；Undo Last Task Change 调 A02 批次撤销函数；Go to Task 实现内存内容重查找定位）。
4. [exact] 更新 `CMakeLists.txt`（C07 新增 `task_index.c`）、`i18n_zh.inc` 与 `docs/02-feature-matrix.md`（`FR-PWR-021` `●`、`P2`、`EXT-C`）。`docs/01-product-scope.md` 的“任务管理”非目标措辞收窄留到 Stage C 收尾门禁统一文档提交（见门禁第 4 条）。

**Rollback**: 单次回写可通过 UI Undo 或正常 Ctrl+S/关闭丢弃未保存修改恢复；代码按清单 revert。

**Verification**:
- [ ] Automated: `cmake --build build --target yamd_tests` → `.\build\bin\yamd_tests.exe --filter TC-TSK-` → `.\build\bin\yamd_tests.exe --max-level 3`。
- [ ] Manual：建 5 个分布在子目录的 `.md` 文件（含 GB18030 保存的一篇、已打开未保存编辑的一篇），打开 Tasks Overview 按 tag 筛选勾选几项：磁盘文件只改 checkbox 且中文不乱码，脏缓冲标签显示未保存改动；用 Undo Last Task Change 撤销上一次勾选，确认不误撤刚在其他地方敲的字。

**Exit criteria**: `TC-TSK-001`…`005` 全过；`FR-PWR-021` 为 `●`；L1–L3 零失败。

---

### Step C08: diff3 三方合并纯引擎、文本基线快照与无 shell `capture_argv` [ ]

**Size**: L
**Agent**: strongest
**FR / TC 前缀**: `FR-PWR-022`（建矩阵行 `◐`，C09 UI 完成后升 `●`）/ `TC-MRG-`
**依赖**: A03 `text_diff` 行级 diff（必须明确：若 A03 只做字符区间 diff，本步在 `text_diff.h` 增加 `yamd_text_diff_lines` 行级接口或在此实现共享行级 LCS/Myers diff——**选型**：在 `service/text_diff.h/.c` 实现/复用统一的 line diff `yamd_diff_hunks_lines(a, b, &hunks, &count)`，供本步 diff3 与 A03/C09 文本差异共同使用；A03 若已写行级 diff 则直接调用，不重写）。基线刷新点依赖 `app.c` 现有 save/reload 路径；`process.c` 子进程接口。

**Context**:
- diff3 纯模块 `src/service/diff3.h/.c`（输入三份 UTF-8 字符串 `base, ours, theirs`）：
  - 先计算 `base→ours` 行 hunk 列表和 `base→theirs` 行 hunk 列表（每个 hunk 为 base 区间 `[b_start_line, b_end_line)` + 替换行切片），把 base 行切分为稳定唯一行号区间，扫描两边 hunk 按 base 坐标合并重叠簇：
    - 两边 hunk 的 base 区间不相交（或相邻且插入点不冲突）→ 自动合并（按 base 顺序拼接未改行与各方改动行）。
    - base 区间重叠（含一个点在区间端点上的插入与另一方的修改重叠；把**同一 base 起点**的两侧插入合并策略写明：同一插入点的两个不同纯插入文本如果用户都要求保留会撞顺序——纯插入在同一位置但两侧插入文本不同视为 conflict 而不是擅自拼接顺序，更诚实！只有一侧插入另一侧未改则自动保留插入）。
    - 重叠簇：若 ours 替换文本 == theirs 替换文本 → 自动接受一份；否则生成一个 `YAMD_DIFF3_CONFLICT` hunk，记录该 hunk 内 `ours_lines`、`theirs_lines`、对应 `base_lines` 切片（供 UI 并排/上下显示三块对比），合并函数 `yamd_diff3_render(doc_or_state, choices)` 根据用户每个冲突块的选择枚举 `{OUR, THEIRS, BOTH_OURS_FIRST, BOTH_THEIRS_FIRST, MANUAL}` 生成最终文本；未做选择的 conflict 默认在预览中显示 conflict marker `<<<<<<< Ours` / `=======` / `>>>>>>> Theirs` **仅在预览文本显示**，绝不把带 conflict marker 的文本静默当成最终合并结果——`apply` 前若仍有 `choice == UNRESOLVED` 冲突块则按钮禁用！这是关键产品安全规则。
- 打开标签的 baseline（base 文本快照）：
  - 存于每个 tab 的基线缓存（`yamd_app_tab` 增加 `char *base_text; size_t base_len; int base_available;`，注意释放点 `app.c` 释放 tab 的 `doc`/路径位置同步 `free`，以及复制/移动 tab 槽位时指针跟随 tab 不泄漏不重复释放——先读 `yamd_app_tab` 移动/复制 helper（`app_select_tab` 交换 `doc` 时用临时 `tmp` 交换还是只交换若干字段？B09 已遇到 `app_active_to_slot` 字段拷贝！所以 base 缓存**不要直接挂 `yamd_app_tab` 裸指针字段而忘了拷入活动槽**，可以放在独立的按 `tab->id` 查找的链表/数组 `tab_baselines` 挂在 `app` 上，与 tab 数组布局解耦，关闭 tab 时按 id 释放！此设计彻底规避 active 槽 swap 陷阱，写进 Context 强制采用）。
  - 基线语义：baseline = **最后一次从磁盘读取到内存或成功写入磁盘的版本**（UTF-8，不含 BOM）。刷新时机：文件成功打开后、从磁盘重载成功后、`yamd_file_save`/`save_as` 成功后、外部修改冲突解决选“从磁盘重载”后、外部修改自动重载（文档干净时静默 reload）成功后。**手动编辑 dirty 过程中不刷新基线**（否则 diff 就恒空了）；字节数上限 16 MiB，超过上限标记 `too_large=1`（仍可两两 diff 若有 content，三方 merge 禁用并提示）。
- 本地 Git HEAD 版本读取（无网络、无 shell）：
  - `process.h/.c` 新增 `int yamd_process_capture_argv(const char *const argv[], const char *cwd, char **out_stdout, size_t *out_len, int *out_exit_code, int timeout_ms, void *cancel_user, int (*is_cancelled)(void *))`：动态缓冲捕获 stdout（上限 16 MiB，超出即终止子进程并返回 size-limit 错误码）、stderr 有界捕获供错误诊断（上限 64 KiB），默认 timeout 5000ms。Windows 用 `CreateProcessW`（**自己构造命令行**：仅程序名加 `.exe` 搜索 PATH 时 argv[0] 写 `git.exe` 或 `git`，用标准 Windows CommandLineToArgvW 逆规则给参数加双引号与 `\` 转义，子进程不经过 `cmd.exe`）；POSIX 用 `fork` + `execvp(argv[0], argv)`，子进程 `chdir(cwd)` 与 pipe fd 重定向，`killpg` 清理超时残留子进程（参考 `process.c` 现有超时取消代码复用其平台函数）。绝不把用户文件路径拼成字符串交给 `system()`/`sh -c`！
  - Git base 解析函数（放 `diff3.c` 或 `service/git_base.c`？放 `diff3.c` 加一个小函数即可省新文件，声明在 `diff3.h`）：`yamd_git_show_head(root_dir, file_abs_path, &content, &len, &errmsg)`：
    1. 计算 `relpath`：`file_abs_path` 必须在 `root_dir` 下（规范化路径前缀匹配，大小写 Windows 不敏感，含盘符不同直接判不在仓库内）；相对路径分隔符统一 `/`；**拒绝 relpath 含换行或 NUL**（含空格/中文没问题，`git show HEAD:path` 单 argv 参数 `HEAD:sub/中文 file.md` 直接传）。
    2. 先跑 `git -C <root> rev-parse --show-toplevel`（或直接由 `app` 当前 workspace 根作为 cwd：只有当 `root_dir` 本身是 git worktree 根或子目录时才有效，`git -C` 支持子目录，所以 relpath 相对 `root_dir` 若 `root_dir` 不是仓库顶层会写错路径！稳妥做法：先用 `yamd_process_capture_argv({"git","-C",root_dir,"rev-parse","--show-toplevel","--path-format=absolute"})` 拿真实 toplevel 绝对路径，再基于真实 toplevel 算 relpath——**这个两步解析必须写进实现**，否则用户打开 `repo/docs` 子文件夹作为工作区时 `HEAD:docs/a.md` 会找不到文件）。
    3. 跑 `git -C <root_dir> show "HEAD:<relpath>"`，退出码非 0（未跟踪文件、无 commit 的初始仓库、不在 git 仓库）返回“无 HEAD 版本”友好提示，绝不报错崩溃；文件内容按 Git blob 原始 UTF-8/字节返回后尝试 UTF-8 验证/转码，非 UTF-8 提示编码不支持三方 diff（二进制文件含 NUL 判不可比较）。
  - 外部磁盘版本读取：读 `yamd_fs_active()` 文件原始字节 → 编码探测 + `yamd_encoding_decode` 转 UTF-8（保留 CRLF 行尾用于 diff 显示，比较行时忽略 CRLF 的 CR？行级切行去掉尾部 `\r` 比较、生成合并输出时按 ours 的主换行符统一写回！选定输出换行符 = ours 缓冲的主换行符，测试 LF 与 CRLF 混合文档输出统一为 LF 或 CRLF 可断言）。

**改动文件清单（精确 12 个，每行一个文件）**：

- `src/service/diff3.h`
- `src/service/diff3.c`
- `src/service/text_diff.h`
- `src/service/text_diff.c`
- `src/service/process.h`
- `src/service/process.c`
- `src/shell/app.h`
- `src/shell/app.c`
- `CMakeLists.txt`
- `tests/suite_file.c`
- `tests/test_main.c`
- `docs/02-feature-matrix.md`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-022`）：
   - `TC-MRG-001`：非重叠自动合并：base 100 行，ours 改第 10 行、theirs 改第 80 行 → 合并结果同时含两处改动，0 冲突；ours 在第 10 行插入两行、theirs 删除第 80–85 行 → 自动合并正确。
   - `TC-MRG-002`：重叠与冲突分类：双方把同一行都改成 `X` → 0 冲突自动用 `X`；ours 改 `A`、theirs 改 `B` → 1 个 conflict hunk 且 `base/ours/theirs` 三段文本完整；双方在完全相同 base 位置插入不同文本 → 判冲突（不擅自拼顺序）；一侧未改另一侧改 → 自动取改动侧。
   - `TC-MRG-003`：逐块选择渲染与未完成拦截：构造 2 个独立冲突块，choice 分别选 OURS、THEIRS 和 BOTH（ours first / theirs first）及 MANUAL 自定义文本时输出精确符合预期；有任一 UNRESOLVED 时 `yamd_diff3_all_resolved()` 返回 0（UI 据此禁用 Apply）；CRLF 输入 base 合并输出换行符统一为选定 ours 换行符（无夹杂裸 `\r`）。
   - `TC-MRG-004`：`yamd_process_capture_argv`：传 `{"python", "-c", "import sys; print(sys.argv[1])", "a b; $(echo BAD) & \"q\""}`（测试环境 Windows 若无 python 则用 `yamd_tests` 自身子模式或系统 `cmd`? **不用 cmd 当测试样例**，用跨平台可靠程序：POSIX 可用 `/usr/bin/printf` 或 `sh` 仅测试参数透传 `sh -c 'printf %s "$1"' _ <arg>`，Windows 可直接以当前测试进程 `yamd_tests.exe` 加隐藏参数 `--print-arg <arg>` 自我调用（在 `test_main.c` 加 5 行 `--print-arg` 早退分支，算测试辅助不是 shell）——在 `test_main.c` 加 `--print-arg` / `--sleep-ms` 测试子模式（仅测试辅助），零外部依赖且不调用任何 shell）验证带空格、`&`、`$`、引号的参数原样作为 1 个 argv 到达子进程（未被 shell 执行）；stdout >16 MiB 截断报错；sleep 子进程（自测模式 `--sleep-ms 10000`）在 timeout 200ms 时被杀死且函数及时返回 timeout 错误码（测试总耗时 <2s）。
   - `TC-MRG-005`：Git HEAD 集成测试（测试临时目录真初始化 `git init`、`git config user.email/name`、提交文件后改工作区）：
     - 工作区根设为 `<tmp>/repo/docs` 子目录时也能正确解析 toplevel 并读到 `HEAD:docs/中文 file.md` 的 HEAD 内容；
     - 未跟踪新文件、无初始 commit 仓库、非 git 目录、二进制 blob 均返回结构化状态码（`YAMD_GITBASE_OK`、`NO_HEAD`、`UNTRACKED`、`BINARY_OR_ENCODING`、`ERROR`）而不崩溃；
     - 整个函数路径不含网络命令（只调 `rev-parse` 与 `show`，可用测试包装拦截记录 argv 断言第 3 个参数严格属于这两个子命令）。
   - `TC-MRG-006`：tab baseline 生命周期：打开 `a.md`（内容 A1）→ 编辑成 A2 dirty（base 仍 A1）→ 保存（base 变 A2）→ 外部磁盘改 A3 触发 reload（干净重载后 base 变 A3）→ 切换标签来回 20 次后按 tab id 查询基线仍对应正确文件（不串到另一个 tab）→ 关闭 tab 基线内存释放（测试分配计数或析构检查接口确认无泄漏）。
2. [guided] 实现/复用 `text_diff` 行级 Myers/LCS hunk（LCS 内存避免 O(N*M) 爆炸：行数 >20000 或大文件用 patience diff/锚点或分段 LCS，V1 限制每份输入 ≤16 MiB 且 ≤200,000 行，普通实现 Myers O((N+M)D) 即可，病态全文不同 Myers D 大时设 D 上限/退化处理确保不死循环）。
3. [guided] 实现 `diff3.c` 合并/渲染纯函数与 `yamd_git_show_head`（两步解析 toplevel，路径分隔符 `/`，无 shell argv 调用）。
4. [guided] 在 `process.h/.c` 实现 `yamd_process_capture_argv`（参照 `process.c` 现有 `capture` 的进程创建、管道非阻塞读取、超时 cancel 与终止回收代码改造为动态缓冲，不破坏原 `yamd_process_capture` 行为——原函数可保留原实现或改为薄包装，跑既有 process 测试验证）；在 `test_main.c` 加 `--print-arg` / `--sleep-ms` 子模式支持测试（已在本步 12 文件清单内）。
5. [guided] 在 `app.c` 实现按 `tab->id` 的基线缓存表及 open/save/reload/external-apply 成功点刷新（Grep 找 `yamd_file_save`、`yamd_file_reload`、`yamd_app_open` 成功分支逐一挂上并跑测试断言），更新 `CMakeLists.txt` 与 `FR-PWR-022`（`◐`）。

**Rollback**: 纯后端计算与只读 git 查询，不写工作区文件；代码按清单 revert（tab 基线缓存释放代码一起清理）。

**Verification**:
- [ ] Automated:
  ```powershell
  cmake --build build --target yamd_tests
  .\build\bin\yamd_tests.exe --filter TC-MRG-
  .\build\bin\yamd_tests.exe --filter process
  .\build\bin\yamd_tests.exe --max-level 3
  ```
  （若 `--filter process` 无匹配退出码 2，直接改为跑 `--max-level 3` 一次覆盖既有进程测试，写进步骤执行注意。）

**Exit criteria**: `TC-MRG-001`…`006` 全过；`FR-PWR-022` 为 `◐`；无 shell 元字符执行与超时回收测试通过；L1–L3 零失败。

---

### Step C09: Diff 查看器与外部冲突/三方合并 UI [ ]

**Size**: L
**Agent**: default
**FR / TC 前缀**: `FR-PWR-022`（完成后升 `●`）/ `TC-MRG-`（编号 `TC-MRG-1xx`）与 L3 应用测试
**依赖**: C08 `diff3` 引擎、baseline 缓存、`yamd_git_show_head`；现有 `version_history`（`src/service/version_history.h`）与 `shell.c` `build_conflict_dialog`（约 901 行）、`shell.h` `YAMD_CONFLICT_*` 枚举（约 24 行）。

**Context**:
- 先读 `shell.h` 顶部 `YAMD_CONFLICT_*` 枚举与 `app.c` 约 5195、5886 行冲突处理代码确认当前数值顺序：**所有既有枚举值数值保持不变**，新值 `YAMD_CONFLICT_MERGE` **追加到末尾**（若是 `enum` 隐式值直接在最后一项后加一行带显式 `= prev+1` 或不写值保持递增即可，绝不插中间）。`build_conflict_dialog` 按钮布局当前 3 个按钮（`ui->items` 索引 `shell->conflict_choice` 0/1/2），扩为 **4 个按钮**：保留我的修改、从磁盘重载、另存副本（**前 3 个顺序与行为完全不变**）、`Merge…`（第 4 个；窗口宽度不够时 label 用短中文/英文 `"Merge"`，重排按钮间距使每个最小宽度 ≥88px，对话框总宽可从现宽扩到最多 680px 且不超窗口宽）。
- Diff/合并查看器 modal（新 `shell` flag `diff_modal_open`，加入 `shell_table_modal` 汇总函数及所有检查该列表的地方）：
  - 命令入口：
    - `Compare with Disk Version`（当前内存缓冲 vs 磁盘文件：Ours=内存，Theirs=磁盘，Base=tab baseline 用于三方显示合并建议）；
    - `Compare with Saved Version…`（从 `yamd_version_history_list` 选一个历史快照 → 两列并排 diff，只读比较，提供“把此快照替换到编辑器”按钮：选中快照文本执行一次 `app->doc` 全文替换事务，dirty 保留可撤销，不直接写盘绕过版本历史！）；
    - `Compare with Git HEAD`（C08 函数读取 HEAD，本地不可用给 modal 内提示不弹错框）；
    - 外部修改冲突弹窗第 4 项 `Merge…`（触发 `YAMD_CONFLICT_MERGE` → 打开三方合并 modal：Base=tab baseline（若 `base_available` 且大小合规）、Ours=`app->doc` 当前未保存文本、Theirs=磁盘最新文本；若 baseline 不可用（如外部超过 16 MiB）降级为两方 diff 对比 + 手动编辑预览，不伪造 base 把磁盘当 base 造成 ours 改动全被当冲突）。
  - 并排两列显示（左 Ours / 右 Theirs，或上下模式窄窗口自动切换）：按行 hunk 高亮背景（插入绿、删除红、修改琥珀色，背景色取自主题派生 alpha 混合而非硬编码死色），顶部导航按钮 `上一处差异` / `下一处差异` 滚到对应行；中部下方/并排合并预览窗显示 `yamd_diff3_render` 结果：
    - 每个未冲突 hunk 标“自动合并”；每个冲突块上方一行小操作栏/内嵌行按钮：`Ours`、`Theirs`、`Both (Ours first)`、`Both (Theirs first)`（选中状态高亮）及一个小输入行可输入自定义替换文本或点击“在合并预览中手动编辑”把合并结果放到底部可编辑文本框？实现简单可靠方式：下方**合并预览区是一个只读文本展示 + 每个冲突块一组固定 4 按钮 + 自定义文本输入框（默认空，输入非空即选 MANUAL 并校验）**。用户点按钮后实时重算合并预览文本（diff3 纯函数很快，实时调用即可）。
  - **应用到编辑器**（按钮）：
    - 仅当所有 conflict 都已 `resolved` 时可用（提示剩余 N 个未解决冲突）；
    - 点击后**只改 `app->doc` 内存缓冲**：执行一次 `yamd_doc_replace` 全文事务（保持 `modified=true` dirty，**绝不自动调用 `yamd_file_save` 落盘**——因为合并结果需要用户检查！若冲突来自外部修改，应用合并到内存后把磁盘当前文件版本标记为已知/刷新 baseline？不刷新 baseline 为合并结果，而是把 baseline 更新为**磁盘 theirs**（因为用户选择以当前内存+磁盘合并为起点继续工作，之后的 Compare with Disk 应只显示新差异；同时保留 dirty 状态使原自动保存冲突提示不会立刻再次弹窗——设置 `yamd_file` 已知磁盘版本/冲突忽略标记为当前磁盘版本，读 `app.c` 外部冲突状态字段（`external_modified`/`disk_hash` 之类，Grep `build_conflict_dialog` 设置点），关闭冲突提示并把已知磁盘版本更新为合并时所见的磁盘版本，测试断言 apply 后不再立即弹出旧冲突弹窗且文档保持 dirty 未写盘）。如果磁盘在合并过程中**又被外部修改**（apply 时复核磁盘 mtime/内容 SHA 与 modal 打开时 theirs 字节不同）→ **拒绝应用并提示“磁盘文件在合并期间再次变化，请刷新合并”**，防止用户合并了旧 theirs 却覆盖了更新的 theirs！）。

**改动文件清单（精确 11 个，每行一个文件）**：

- `src/shell/shell.h`
- `src/shell/shell.c`
- `src/shell/app.c`
- `src/core/cmd.h`
- `src/core/cmd.c`
- `src/shell/app_commands.inc`
- `tests/suite_m11_app.c`
- `tests/suite_shell.c`
- `docs/02-feature-matrix.md`
- `docs/03-interaction-layout.md`
- `src/service/i18n_zh.inc`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-022`）：
   - `TC-MRG-101`：三方合并 UI 状态模型：模拟 3 个冲突 hunk，依次在界面状态设置 OURS / THEIRS / BOTH_OURS_FIRST 后预览文本等于 `diff3_render` 结果，`resolved_count == 3`、Apply 按钮 `enabled==1`；未全选时 `enabled==0` 且点击不修改文档。
   - `TC-MRG-102`：应用合并事务：文档原文有用户未保存修改、磁盘有外部修改，全部冲突选定后点 Apply：`app->doc` 内容等于合并文本，`doc` dirty 为真，磁盘文件字节与合并前磁盘**完全相同**（未偷偷落盘）；按一次 Ctrl+Z 恢复合并前 `app->doc` 缓冲内容。
   - `TC-MRG-103`：并发磁盘再修改保护：打开合并 modal 后记录 theirs 快照，外部测试代码再把磁盘文件改写一次，点 Apply → 返回拒绝且不修改 `app->doc`、不覆盖磁盘新内容，modal 显示“磁盘已再次变化，请重新加载合并”提示并提供 `Refresh Merge` 按钮重新读盘重置选择。
   - `TC-MRG-104`：冲突弹窗第 4 项：原有选项 0（保留我的）、1（从磁盘重载）、2（另存副本）的行为和枚举数值不变；选择新 `YAMD_CONFLICT_MERGE` 分支打开合并 modal 而不重载/不覆盖文档，关掉合并 modal 取消操作时不改文档也不丢冲突状态（或安全回到冲突弹窗/保持 dirty，行为明确测试固定：取消 Merge 返回原 3+1 冲突弹窗或保持冲突标记，不默默选“保留我的”）。
   - `TC-MRG-105`：Compare with Disk / HEAD / Snapshot：三方入口正确填入 ours/theirs/base 文本；Git 非仓库或未跟踪文件时 modal 显示友好提示不弹模态报错叠加；`version_history` 快照预览后“载入到编辑器”执行一次可撤销替换、文档 dirty 且磁盘未改。合并/对比 diff 渲染前后 tab baseline 只在明确规则点变化（Compare 纯查看不改 baseline！测试断言 Compare 后 baseline 未变）。
2. [guided] 按 Context 修改 `shell.h` 冲突枚举末尾追加 `YAMD_CONFLICT_MERGE`，扩展 `build_conflict_dialog` 为 4 按钮并检查 dialog 宽度/按钮布局；在 `app.c` 两处冲突消费 switch 加分支（含从外部冲突弹窗触发 merge 的入口按钮点击映射 `shell->conflict_choice=3`）。
3. [guided] 实现 Diff/合并 modal（UI 绘制+交互，加入 `shell_table_modal`）：可滚动两侧文本/行高亮（复用简单行文本绘制函数，限制最大渲染行数虚拟化绘制可见 100 行，防止大文件卡 UI）、4 类差异来源状态、冲突块选择按钮、底部合并预览与 Apply / Refresh 按钮；接入命令 `Compare with Disk Version`、`Compare with Saved Version…`、`Compare with Git HEAD` 到菜单与命令面板（`Compare` 子菜单或平级）。
4. [exact] `i18n_zh.inc`、`docs/02-feature-matrix.md` `FR-PWR-022`（升 `●`，注明对比磁盘/历史快照/Git HEAD、三方 diff3 手动裁决、应用到编辑器保持未保存 dirty 与磁盘并发复核）、`docs/03-interaction-layout.md` 冲突对话框更新。

**Rollback**: Apply 是单事务 `yamd_doc_replace` 可 Ctrl+Z；代码回滚时把 `YAMD_CONFLICT_MERGE` 分支和按钮一起精确 revert，原 3 按钮恢复。

**Verification**:
- [ ] Automated:
  ```powershell
  cmake --build build --target yamd_tests yamd
  .\build\bin\yamd_tests.exe --filter TC-MRG-
  .\build\bin\yamd_tests.exe --max-level 3
  ```
- [ ] Manual：外部编辑器修改一个当前已 dirty 打开的文件触发冲突弹窗，点 `Merge`：一边选 Ours、一边选 Theirs、第三处选 Both 后预览实时更新，Apply 后内存成为合并结果且标题仍为 `*`（未自动保存），Ctrl+Z 回到合并前；保持冲突不选时直接 Ctrl+W 仍会询问保存，未被误清 dirty。分别在终端改仓库文件后运行 `Compare with Git HEAD` 检查差异高亮。

**Exit criteria**: `TC-MRG-101`…`105` 全过；`FR-PWR-022` 升 `●`；原冲突三选回归测试全过；L1–L3 零失败。

---

### Step C10: 多文档书稿汇编（Markdown / PDF / DOCX / ePub）与跨文档引用归一 [ ]

**Size**: L
**Agent**: strongest
**FR / TC 前缀**: `FR-PWR-023` / `TC-BOK-`
**依赖**: A04/A05 链接与锚点定位解析（复用 URL 规范化与标题 slug 算法）；`yamd_io_export`（`src/service/io.h`）与 `export_epub.c` 扩展接口；图片路径解析（`image.h`/`app.c` 已有文档相对图片解析逻辑可参考）。

**Context**:
- 纯汇编模块 `src/service/book_compile.h/.c`：输入一组章节 `{title_override_or_null, markdown_utf8, source_path_abs}` 和编译选项，输出统一的合并 Markdown 文本（以及记录每章映射关系供 ePub 切分章节），**绝不修改磁盘上任何源 `.md` 文件字节**（测试前后对比源文件 SHA-256 全等）。
- 章节清单来源：
  - 用户选择清单文件（典型 `SUMMARY.md`）：解析其中列表项内的 Markdown 链接 `[标题](path/to/chapter.md)`（含相对路径、可选 `#anchor` 取整篇文件但锚点可作子标题参考、忽略外部 `http(s)://` 链接并统计跳过数、支持嵌套列表缩进保留为目录层级 depth）→ 按出现顺序收集 `.md` 章节路径（相对于清单文件所在目录解析）。也允许不含链接的列表项作为“分卷/部”标题节点（输出成对应层级标题，不产生链接），把嵌套深度映射成合理层级。
  - 也提供对话框手动添加 `.md` 文件（打开多选文件框或单选多次添加）、移除选中、上移/下移排序（拖拽列表若复杂可用上下移按钮保证可用）。
  - 支持把当前章节列表保存/导出为普通 Markdown 链接清单文件（`- [标题](相对路径.md)`）以便下次直接选择该清单再汇编——不造私有 `.ybook` 格式。
- 章节正文编译规则（顺序固定）：
  1. 剥除每篇章节开头的 Front Matter（不重复插入多篇文档的 YAML Front Matter 到合稿里；如需标题用首个一级标题或文件名/override；若文档从 Front Matter 后直接 H1 开始，保留 H1 除非 heading_offset 调整）。
  2. **标题层级偏移** `heading_shift`（整数 `-2..+3`，默认 0；对话框提供 `0 / +1` 常用快捷或数值输入）：每个 `ATX` / Setext 标题级别 `level + shift`；若 `<1` 钳制到 1 并在诊断里记录；若 `>6` **报错阻止编译并列出文件名与原标题行**（不静默截断成 H6 导致层级塌缩）。
  3. **可选自动章节编号** `auto_number`（默认 false）：给顶层 H1（或偏移后顶层目标标题，固定规则：**按偏移前原文 H1** 依次加前缀 `"第 N 章 "` 或 `"N. "`？跨语言通用选简洁 `"<N>. "`，用户勾选“自动章节编号”时中文书常用“第 N 章”，提供格式选项默认 `"第 N 章 "` 无第 1 章偏见问题——产品默认字符串 `"第 N 章 "` 可在对话框文本框改模板如 `"{n}. "`，支持 `{n}` 占位符！）：把编号文本加到目标标题可见文本开头（跳过原本已以 `第 N 章` 或 `N. ` 开头匹配同一编号的章节防止双重编号？保守只加一次并写明不重跑去重逻辑，若重复编译同一内存文本不会重复因为每次从源文件重新编译），然后**基于加编号后的标题文本重新计算锚点 slug**，同时把标题 AST 节点标识符同步（汇编从文本生成）。
  4. **跨文档与页内链接归一**（核心难点，用 A04/A05 的链接目标扫描/定位接口列出每个 `[text](dest)` 非代码区链接）：
     - 外链（`scheme:` 如 `http:`, `https:`, `mailto:`，或协议相对 `//`）不改（`mailto:` 邮箱不改；纯 `#anchor` 同章内锚点映射到本章在该合稿中确定的锚点 `ch-XXX-...`，见下）。
     - 解析相对路径链接：目标 = normalize(`dirname(source_path)` + dest_path)。先映射**跨章文档链接**：若目标文件是章节列表中的某章 → 重写为合稿内的统一锚点引用（合稿 Markdown 内写到同一合并文档时，用 HTML 显式锚点还是 Markdown `#slug`？`yamd_md_render_html` 给 heading 生成 slug 规则取决于标题文本——跨章链接若指向目标章 H1，只需把链接写成 `[text](#目标章该H1在合稿里的slug)` 或直接在目标章标题行前插一个显式 HTML `<a id="ch-001"></a>`？HTML 内嵌 `<a id>` 会影响 markdown-it/自有 parser 的渲染（YaMD 支持 HTML 块但 PDF/DOCX walker 是否识别 `<a id>` 锚点？）。**最稳跨格式方案**：目标链接统一指向**目标标题在合稿中实际生成的标题 slug**（复用 `md_html.c` 标题 id 生成纯函数或导出的 slug helper，保证 Markdown/HTML/PDF/DOCX 内部链接都走同一 slug 体系），若指向非标题位置则映射到最近前置标题 slug；`SUMMARY.md` 目录项也指向该 slug。**不要用 `<a id>` 依赖未验证的锚点支持**，用与 Markdown 导出器原生一致的 `#slug`！
     - 在最终合并 Markdown 生成后，用 AST 解析一次验证所有内部 `#...` 链接都有对应标题 id（用 `yamd_md_heading_id` 或 HTML 渲染输出的 `id=` 集合交叉比对，测试断言悬空锚点数 = 0）。若某指向目标章的链接没有可匹配锚点（如目标章无标题或原锚点被改名）则报告 warning 并保留可诊断列表。
     - 若链接指向**不在章节列表里的其他本地 `.md` 文件**：保持相对链接语义——计算从**导出目标文件所在目录**到该目标 `.md` 文件的相对路径（导出为单文件 Markdown 时外部链接仍指向源库其他文件；对 PDF/DOCX/ePub 外部本地 md 链接在 PDF 里会变成相对链接，如实保留并在报告里提示有 K 个未包含进书的跨库文件链接）。
     - 普通非 `.md` 本地文件链接（如 `.pdf` 附件）也按源文件目录解析后换算为相对导出目标目录的路径（单文件 Markdown 输出时链接相对输出文件位置有效；HTML 临时文件导出 PDF 同理）。
  5. **图片路径归一**：每个 Markdown 图片（含 `![]()` 与引用式 `![][id]` 的 ref 定义目标，**必须同时处理引用式图片定义 URL**！A01/A04 已认识 AST 中 `YAMD_MD_IMAGE` 的 `url` 及 `label` ref 定义）：
     - 本地相对路径图片解析自**该章原文件所在目录**（若源文档 Front Matter 有 `typora-root-url` 或类似 root-url，先应用 root-url 规则再解析），然后换算为相对**导出目标目录**（或 HTML 临时构建目录）的相对路径或 `file:///` URI（PDF/DOCX 导出器读本地图片时接受的格式与 `io.c` 当前单文档导出一致——直接看 `io.c` 对 `md_file` 根目录/图片路径怎么传给 walker：`yamd_md_render_html` 可能原样写 `src` 属性，PDF walker 再按 base_dir 解析！读 `io.h`/`io.c` `yamd_io_export` 怎么处理 HTML 内图片相对路径，按 `io.c` 既有机制传递 base_dir 或对每章先转绝对 `file://` URI 最稳，测导出临时 HTML 的 `src` 解析路径确实存在且不等于原样拼接出错）。
  6. **脚注 label 命名空间隔离**：把每章出现的脚注引用 `[^label]` 与定义 `[^label]:` 的 label 同时加章前缀 `c<NNN>-`（例如 `[^c002-note1]`）——**同时替换引用与定义**（只改标识符 label 部分，不改冒号后正文；label 中已含 `]` 不合法，label 按非空白非 `]` 字节序列匹配），确保两章都叫 `[^1]` 的脚注在合稿里不串号！同时跳过代码围栏与行内 code span 内的 `[^...]` 文本（用 AST 位置或扫描排除 code span/fence 区间）。
- 输出格式与导出通道：
  - **Markdown**：把编译后的合并 Markdown 原子写到用户选定 `.md`（文件头写 YAML Front Matter `title`/`author`? 可选写最小 `---\ntitle: "书名"\n---`，但若合并首章也有标题会产生两个 H1，不额外加正文 H1，title 只进导出 options.metadata_title；Markdown 输出就不插额外标题正文，直接是各章编译正文）。
  - **PDF / DOCX**：直接调用 `yamd_io_export`（`io.h`）从编译后的 Markdown 文本导出（`yamd_io_export` 接受 `markdown`/`text` 输入参数，先读 `io.h` 行 214 附近签名：调用接口是按 `in` 内容 + `md_path` 传参考源文件路径来解析相对图片，我们传入一个**临时/虚拟合稿路径**或在调用前已把图片转为相对导出目录的路径，确保 PDF/DOCX 找得到图片；`math_diagrams` 等选项沿用现有导出对话框用户已配选项）。
  - **ePub 多章节**：在 `src/service/export_epub.h/.c` 新增多章入口（不动原单文件函数签名与行为）：
    - `yamd_export_epub_chapters(chapters, count, opts, fs_or_out, err)`：接收 `chapters[] = { title, xhtml_body_or_markdown, md_base_dir }` 或接收已切分章节 Markdown 数组与原始 `md_options`：为每章单独调用 `yamd_md_parse` + `yamd_md_render_html_export`（或调原 `yamd_export_epub` 的内部 HTML 渲染管线拆出的 helper）生成 `Text/chapter-001.xhtml`…`Text/chapter-NNN.xhtml`，每章一个独立 `<item>` 进 `content.opf` manifest 和 `<spine>`，同时生成 `nav.xhtml` 与 `toc.ncx` 嵌套/平级目录项（目录项指向 `chapter-001.xhtml` 或 `chapter-001.xhtml#anchor`）；每章 HTML 内的本地相对图片若落在导出目录以外，用 ePub 现有资源打包逻辑（读 `export_epub.c` 如何收集图片写入 OEBPS/images 或 Text 旁）——**先读 `export_epub.c` 的图片打包代码**，确保跨目录章节的图片也能打进 ePub 包内且 `src` 路径重写指向包内图片（若原单章 ePub 已支持图片打包则复用其收集函数，若原 ePub 不打包图片只是 data/相对路径，先核实并在测试里断言真实 zip 内图片条目存在——如果原 `export_epub.c` 压根不支持本地图片打包，**不能在本步夸口打包全部图片**：Context 指示先读源码，若原函数打包图片则复用，若不打包则本步实现最小本地图片收集进 zip 并重写 xhtml 内 `src`，约 120 行以内并配 zip 内容测试）。
  - ePub 内部跨章链接：`chapter-A` 里指向目标章节的 `#slug` 或链接，因为在单章 ePub 里 `chapter-A.xhtml#slug` 不在同章，**切分为独立 xhtml 时要把跨章链接重写为 `chapter-B.xhtml#slug`**！`book_compile` 先输出单合并 Markdown 的同时给出每章边界与跨章映射表，ePub 分支基于映射表把指向他章的 `#...` 替换为 `chapter-NNN.xhtml#...` 再渲染各章 xhtml；测试解开 zip 读 xhtml 断言 `href="chapter-002.xhtml#...` 存在且无本文件悬空链接。

**改动文件清单（精确 15 个，每行一个文件）**：

- `src/service/book_compile.h`
- `src/service/book_compile.c`
- `src/service/export_epub.h`
- `src/service/export_epub.c`
- `src/core/cmd.h`
- `src/core/cmd.c`
- `src/shell/shell.h`
- `src/shell/shell.c`
- `src/shell/app.c`
- `src/shell/app_commands.inc`
- `CMakeLists.txt`
- `tests/suite_io.c`
- `tests/suite_m11_app.c`
- `docs/02-feature-matrix.md`
- `src/service/i18n_zh.inc`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-023`）：
   - `TC-BOK-001`：`SUMMARY.md` 解析：含嵌套列表、分卷纯文本项、章节相对链接（带空格文件名与中文名、括号转义 URL 或 `<...>` 包裹链接按 Markdown 标准解析）、外部链接跳过计数、锚点链接映射到对应章节；按出现顺序返回正确章节序列与嵌套层级。
   - `TC-BOK-002`：标题偏移与自动编号：源章 1 有 `## Sub` 无 H1 或含 `# A`/`## B`；`heading_shift=+1` 后 H1 变 H2、H2 变 H3；`shift=+2` 使 `##### H5` 超过 H6 时返回**阻断错误**并指出文件名与标题（不静默变 H6）；`auto_number` 模板 `"第 {n} 章 "` 加到目标顶层标题后，跨章链接指向的 slug 按编号后的标题重新计算且最终 HTML 中链接 `href="#..."` 与目标 `id="..."` **精确相等**（无悬空锚点）。
   - `TC-BOK-003`：跨章链接与图片相对路径：章 A 在 `<root>/ch1/a.md` 链接到 `../ch2/b.md#intro` 和 `pic.png`，图片实际在 `<root>/ch1/pic.png`；章 B 在 `<root>/ch2/b.md` 链接回 `a.md` 和本地不存在的附件 `miss.pdf`。汇编成输出目录 `<root>/out/book.md` 后：跨章链接指向合稿内有效标题 id；章 A 的 `pic.png` 相对路径从 `<root>/out/` 解析后等于 `<root>/ch1/pic.png`（且该文件存在）；`miss.pdf` 被报告为 broken/外部缺失诊断而非静默丢弃链接文字；两章磁盘源字节完全未变（测试写源文件并比对前后 SHA）。
   - `TC-BOK-004`：引用式图片与 Front Matter root-url：章内 `![alt][logo]` 底部 `[logo]: ../img/logo.png` 以及 Front Matter 声明 root-url 时，编译结果里图片最终解析路径正确且正文不留重复 Front Matter；代码块里出现的 `[x](b.md)` 和 `![a](p.png)` **不被重写**（AST 位置过滤）。
   - `TC-BOK-005`：同名脚注隔离：两章都有 `[^1]` 引用和 `[^1]:` 定义，合稿中 label 变为 `[^c001-1]`、`[^c002-1]` 且正文引用与定义一一对应、HTML 渲染出的脚注区有两条互不相同的注文，无交叉引用。
   - `TC-BOK-006`：ePub 多章 zip 内容断言（使用项目现有 zip 读取测试工具或解 zip helper）：生成的 `.epub` 包含 `mimetype`（首个 entry 且未压缩/STORED 按原 `export_epub` 规则）、`content.opf` 的 manifest 有 N 个 chapter item、spine 顺序与章节顺序一致、`nav.xhtml`/`toc.ncx` 含全部章节标题；`chapter-001.xhtml` 中指向第二章的链接重写为 `chapter-002.xhtml#...`；两章本地图片被打进 zip 且 xhtml `src` 指向包内存在的条目（若源码核实 `export_epub.c` 已有图片打包，断言与原打包路径一致；测试里图片用真实最小 1×1 PNG 字节）。
   - `TC-BOK-007`：端到端 PDF/DOCX/Markdown 导出：在临时目录对三章（含跨章链接与真实 PNG 图片）分别导出 `.md`、`.docx`、`.pdf`（DOCX/PDF 导出测试用仓库 `suite_io.c` 现有断言方式，如检查 ZIP `word/document.xml` 文本与图片关系或 PDF 文件非空且页对象数量>0），断言产物存在、非空、无异常返回码，且源 `.md` 文件字节完全未变。
2. [guided] 读 `export_epub.c` 图片打包与 `io.c` 相对路径/导出输入接口，把关键签名和 base_dir 规则确认后写进 Progress Log Notes（不超过 10 行）。实现 `book_compile.h/.c`：清单解析、章节读取（经 encoding 转 UTF-8，原文件不改）、标题偏移/编号、AST 区间定位链接/图片/脚注重写（从后往前替换 span 避免位移）、跨章 `#slug` 与目标 slug 计算。
3. [guided] 扩展 `export_epub` 多章 API（保持原 `yamd_export_epub` 签名不动，可内部复用原函数的资源处理 helper 或拆静态 helper 两路共用），确保图片打包与跨章链接路径正确。
4. [guided] UI：新增命令 `Compile Book from Manuscript…`（File 菜单或 File → Export 子菜单，命令面板可搜）：弹出 Book Compile modal（可复用 `shell` 对话框框架）：章节列表行（显示序号、标题、路径，选中行后 `Up`/`Down`/`Remove` 按钮）、`Add Files…`（打开多选/多次添加文件 picker，每次添加追加到列表）、`Load SUMMARY.md…`（载入链接清单替换或追加章节列表——提供“替换”默认和追加勾选即可）、`Save List as Markdown…`（写普通 Markdown 链接列表到用户指定路径，**路径若等于某源章节文件时拒绝覆盖**，防用户误选章节文件把正文覆盖成链接列表！）。
   - 底部选项：`Book Title` 输入、`Heading Shift` 数值（默认 0）、`Auto Number` 勾选与模板输入（默认 `第 {n} 章 `）、输出格式下拉（Markdown / PDF / DOCX / ePub）、`Export` 按钮 → 弹保存路径选择（默认 `<workspace>/book-out/<书名>.<ext>` 仅作建议路径展示不自动建目录，用户确认保存位置后才创建父目录并写文件）→ 调用编译并 `yamd_io_export` 或多章 ePub 导出，完成后显示报告（章数、跨章链接重写数、未打包进书的链接数、缺失图片警告数、输出路径）。临时 HTML/中间缓冲在导出结束（成功或失败）后清理释放。
5. [exact] `CMakeLists.txt`、`i18n_zh.inc`、`docs/02-feature-matrix.md` `FR-PWR-023`（`●`、`P2`、`EXT-C`）。

**Rollback**: 编译只写用户选定的新输出路径（若目标已存在弹确认覆盖，用原子写替换），源文件从不写入；代码按清单 revert。

**Verification**:
- [ ] Automated:
  ```powershell
  cmake --build build --target yamd_tests yamd
  .\build\bin\yamd_tests.exe --filter TC-BOK-
  .\build\bin\yamd_tests.exe --filter TC-IO-
  .\build\bin\yamd_tests.exe --max-level 3
  ```
  （若 `--filter TC-IO-` 不匹配仓库真实 IO 测试前缀导致退出码 2，改用 Grep 先在 `tests/` 查到真实前缀再填，或直接依赖 `--max-level 3` 全量断言。）

**Exit criteria**: `TC-BOK-001`…`007` 全过；`FR-PWR-023` 为 `●`；源文件字节不变与无悬空内部锚点测试通过；L1–L3 零失败。

---
### Step C11: TeX 宏纯解析/展开引擎与公式解析器接入（math/layout/md_html） [ ]

**Size**: L
**Agent**: strongest
**FR / TC 前缀**: `FR-PWR-016`（本步放入 Stage C 末尾，在矩阵从 B 列改到 C 列，建为 `◐`，C12 加载与导出集成后升 `●`）/ `TC-MAC-`
**依赖**: 现有 `src/core/math.h/.c` AST 解析器与测试 `tests/suite_m11_math.c`、`src/core/layout.c`、`src/core/md_html.c` 的公式渲染入口；无工作区文件 IO（纯内存解析）。

**Context**:
- 宏表采用**实例传递指针**，严禁新增全局可变宏表（多窗口/多测试并行与跨测试污染风险）。所有函数显式接收 `const struct yamd_tex_macros *`；默认 `NULL` 时走完全原有的 `yamd_math_parse` 代码路径，保证既有数学测试零行为变化。
- 支持命令子集（D12）：
  - `\newcommand{\foo}[n]{body}`、`\newcommand\foo[n]{body}`（花括号包命令名可选）；`\renewcommand...`、`\providecommand...` 同语法；`n` 为 `0..4` 整数（`[n]` 可省略，默认 0；n 超出 0..4 非数字则跳过并记录警告）。**不支持可选参数默认值**（`[n][default]` 第二个 `[...]`）：遇到该语法跳过整个定义并记带行号警告，不把它误吞成 body。
  - **不支持** `\def`、条件分支、文件 IO、`\input`、`\catcode`：遇到未识别顶层命令行记录“忽略未支持定义”诊断或直接跳过非宏命令行（用户 `.tex` 文件可能含普通 LaTeX 宏包 `\usepackage` 或注释，**忽略非宏定义行**，不报错整文件；只有宏定义语法残缺如缺闭合 `{}` 时给出明确行号警告）。
  - 宏名：反斜杠后 ASCII 字母序列，长度 1..48。`%` 注释：lexer 遇到未转义 `%`（前一个非转义字符不是 `\`）忽略到行尾；替换注释时保留换行符防止相邻控制词粘连。宏 body 扫描平衡花括号（忽略 `\{` 和 `\}`，深度上限 64 防病态输入栈溢出）。
- 内置命令保护：提供谓词回调接口（`math.c` 中实现 `yamd_math_is_builtin_command(const char *name, size_t len)`，内部直接查 `math.c` 既有的命令/符号查找表——实现前 Grep `math.c` 里查找 `\frac`、`\alpha` 等命令的表/函数名并复用，不手写几百个内置命令清单；另外常见 TeX 基本原语如 `frac, sqrt, left, right, sin, cos, text` 等都必须在查找表中返回 true）。
- 三层定义优先级（单文件内 vs 跨文件层明确规则）：
  - 每个定义条目带 `layer`（`0`=用户级文件，`1`=工作区级文件；手工测试直接入表默认同一 layer 内规则）。
  - **同一 layer 内**：遵循 LaTeX 语义——`\newcommand` 在名字已存在（同 layer 或更低 layer）或为内置时拒绝并记 warning；`\renewcommand` 仅当名字已存在于用户宏表（任意更低/同 layer，非内置）时替换，名字不存在时拒绝并记 warning；`\providecommand` 仅在名字不存在（且非内置）时定义。
  - **跨 layer（工作区覆盖用户文件）**：按顺序先载入 `layer=0` 文件，再载入 `layer=1` 工作区文件。工作区层遇到用户层已定义的同名非内置宏时，`\newcommand` 与 `\renewcommand` 都允许覆盖用户层旧定义（标准 LaTeX 严格 newcommand 跨文件重定义会报错，但产品需求明确要求工作区覆盖用户级默认宏，故选定此清晰规则并写测试）；`\providecommand` 只在完全未定义时定义；**任何层任何命令都不覆盖内置命令**。最终有效定义表同时保留每个宏的**获胜来源命令字符串**（`newcommand` 或 `renewcommand`）与参数个数、展开前 body，供 C12 LaTeX 导言区导出使用。
- 参数替换与展开循环守卫：
  - 展开器扫描待展开 TeX：遇到 `\` 紧跟 `[A-Za-z]+` 组成完整控制词（最长字母匹配，符合 TeX 规则），查宏表命中则取 `nargs` 个实参：跳过宏名后空白；若下一个字符是 `{` 则读平衡 `{}` 内部内容（保留内部嵌套 `{}` 原样）；否则读下一个 token（反斜杠+字母控制序列，或单个字符）作为参数。参数不足（EOF）返回明确缺参错误。
  - 替换 body 中的 `#1`…`#n`（未转义 `#` 紧跟数字 `1..n`；`n+1..9` 出现在该宏 body 中属于定义非法：解析定义时若 body 含超出 nargs 的 `#k` 参数标记则拒绝该宏并给行号警告；`#` 后非数字直接保留，`#10` 解释为 `#1` 紧跟字面 `0`，与 TeX 一致）。`\#` 不替换。
  - 展开循环：`expand` 对整段字符串做多轮替换直到无宏被替换或达到**深度 32 轮 / 输出长度 64 KiB / 累计替换次数 100,000** 任一上限；超限时返回失败错误码（不返回死循环后的半成品）。`yamd_math_parse_with_macros` 在宏展开失败时：先释放临时缓冲，调用 `math.c` **原有的错误回退路径**（把原 TeX 作为未展开源码走原 `yamd_math_parse` 处理，使编辑器/导出表现与现有未知宏完全一致），并把错误信息通过 `error` 字符串或单独接口返回供诊断（注意原 `yamd_math_parse` 对含未知宏 `\foo` 本身不抛错而是生成 identifier/symbol 节点——测试直接断言 `yamd_math_parse_with_macros("\\newcommand循环展开文本", ...)` 不挂死且返回的 AST 与直接 `yamd_math_parse(原文)` 一致！）。
- `math.h/.c` 接口落地（不复制 1000 行解析器）：
  - 把 `math.c` 约 966 行的 `yamd_math_parse(const char *tex, size_t len, char **error)` 现有函数体原封不动改名为内部 `static yamd_math_node *math_parse_impl(const char *tex, size_t len, char **error)`（先 Read 函数签名与函数体内是否有递归自调用 `yamd_math_parse`——**关键坑**：如果解析器内部递归调用 `yamd_math_parse` 解析子公式如 `\frac{...}` 或环境内容，重命名外部入口为 `_impl` 后，内部递归调用也会指向已展开文本上的 `_impl` 或错误地递归展开！**正确处理**：让内部递归保持调用原解析入口 `math_parse_impl` 不变（把原函数体改名后，函数体内部所有 `yamd_math_parse(` 递归调用**全部同步改名为 `math_parse_impl(`**，保证子结构不重复做宏展开，因为整段 tex 已经在入口一次性展开完毕！用 Grep 统计改名前后 `yamd_math_parse` 与 `math_parse_impl` 出现次数证明无遗漏）。
  - 新增公开：
    `yamd_math_node *yamd_math_parse_with_macros(const char *tex, size_t len, const struct yamd_tex_macros *macros, char **error)`（当 macros 非空且有宏时先调 `yamd_tex_macros_expand`，成功则把展开后字符串传给 `math_parse_impl` 并释放展开串；否则直接调 `math_parse_impl`）；
    `yamd_math_node *yamd_math_parse(const char *tex, size_t len, char **error)` 改为 1 行薄包装 `return yamd_math_parse_with_macros(tex, len, NULL, error);`。
  - `layout.h`：`struct yamd_layout_options` 末尾追加字段 `const struct yamd_tex_macros *tex_macros;`（文件顶部前向声明 `struct yamd_tex_macros;`），`yamd_layout_options_init` 中显式赋 `NULL`；`layout.c` 两处公式 `yamd_math_parse(...)`（约 252 与 2192 行，先 Grep `yamd_math_parse(` 确认当前准确行数和上下文 options 指针变量名）改为调 `yamd_math_parse_with_macros(..., options->tex_macros, ...)`（`options` 换成实际上下文结构字段名）。
  - `md.h`：`struct yamd_md_options` 末尾（所有现有字段之后）追加 `const struct yamd_tex_macros *tex_macros;` 并前向声明 `struct yamd_tex_macros;`；`md.c` `yamd_md_options_init`（约 411 行）赋 `NULL`（gfm/typora 都从 init 派生自动为 NULL，测试断言 gfm/typora 默认也是 NULL）；`md_html.c` 公式解析处（Grep `yamd_math_parse(` 找到准确行，确认上下文 document/options 指针名）改为传 `doc->options.tex_macros`（或对应的 options 字段）调 `yamd_math_parse_with_macros`。

**改动文件清单（精确 13 个，每行一个文件）**：

- `src/core/math_macro.h`
- `src/core/math_macro.c`
- `src/core/math.h`
- `src/core/math.c`
- `src/core/layout.h`
- `src/core/layout.c`
- `src/core/md.h`
- `src/core/md.c`
- `src/core/md_html.c`
- `CMakeLists.txt`
- `tests/suite_m11_math.c`
- `tests/suite_m11_md.c`
- `docs/02-feature-matrix.md`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-016`）：
   - `TC-MAC-001`：基础解析与替换：`\newcommand{\R}{\mathbb{R}}`、`\newcommand{\pow}[2]{{#1}^{#2}}`（嵌套花括号 body 保留）、无花括号宏名 `\newcommand\RR{\mathbb R}`、`[4]` 四参数替换、`#1` 与 `#10`（#1 后接 0）、`\#` 原样保留、`%` 注释剥除与跨多行 body 解析。
   - `TC-MAC-002`：实参形态：花括号实参 `{x+y}`、无花括号单 token 实参 `x` 与控制序列实参 `\alpha`；参数不够（宏定义 2 参只给 1 个）展开失败但 `yamd_math_parse_with_macros` 安全回退原 TeX 不崩溃；宏 body 含超出声明数的 `#3`（声明 2 参）时解析定义拒绝该宏。
   - `TC-MAC-003`：定义规则与优先级：内置命令（测试取 `\frac`、`\alpha` 等真实内置）不能被 `\newcommand`/`\renewcommand`/`\providecommand` 覆盖；同层 `\newcommand` 不覆盖同名已存在宏；同层 `\renewcommand` 对未定义名报错跳过、对已存在用户宏生效；`\providecommand` 只在未定义时定义；工作区 layer=1 `\newcommand` 可覆盖用户 layer=0 自定义宏，但不能覆盖内置命令；未支持的可选默认值 `\newcommand{\x}[1][a]{...}` 被干净跳过并产生 warning 而不把 `[a]` 当正文宏。
   - `TC-MAC-004`：循环与上限防护：自递归 `\a`→`\a`、互递归 `\a`→`\b`→`\a`、指数膨胀宏在限制内快速返回错误码（测试用计时或单纯调用返回不挂起，单测正常 <50ms），且 `yamd_math_parse_with_macros` 对循环宏公式输出 AST 与 `yamd_math_parse` 直接解析原文一致；输出 64 KiB 上限与替换 100000 上限有单元测试覆盖。
   - `TC-MAC-005`：端到端解析一致性：`yamd_math_parse` 旧入口与 `yamd_math_parse_with_macros(..., NULL, ...)` 对 20 条典型公式 AST 序列化/绘制一致；传宏表时 `$\pow{x}{2} + \R$` 的 AST 与直接 `yamd_math_parse("{x}^{2} + \\mathbb{R}")` 结构等价（测试比较节点 type/literal 递归等价，不比指针地址）；gfm/typora `md_options.tex_macros` 默认均为 NULL，设入宏表后 `yamd_md_render_html` 输出与直接写展开公式的 HTML **逐字节相同**；给 `layout_options.tex_macros` 传宏表后 `yamd_layout` 对 `$\pow{x}{2}$` 的布局节点 box 数与直接解析展开式的布局一致（公式宏在渲染模式画布也生效，而非只 HTML 生效！）。
   - `TC-MAC-006`：选项默认值回归：`yamd_layout_options_init` 后 `tex_macros == NULL`；`yamd_md_options_init`/`_gfm`/`_typora` 后 `tex_macros == NULL`；既有 `suite_m11_math` 和 `suite_m11_md` 测试在默认参数下全部原样通过。
2. [guided] 实现 `math_macro.h/.c`（纯 C 无平台依赖）：定义解析 lexer、宏表（带 layer 和来源命令记录）、`add_file` 批量解析接口（接收文本与 `layer` 和 `is_builtin` 谓词回调，收集 warnings 数组 `{line, message}` 供 C12 UI 查询）、`expand`（迭代多轮直到稳定，每轮扫描替换计数；也可做递归展开单 token 深度优先+总替换上限——迭代全文扫描最多 32 轮可能漏“前一轮结果需第 33 次展开”但这就是深度 32 定义，行为固定可测）和 `yamd_tex_macros_emit_definitions`（生成规范化 `\newcommand{\name}[n]{body}` 列表字符串，供 C12 LaTeX 导言复用——本步顺手实现并写 `TC-MAC-007` 测试输出定义可被同一解析器重新读入得到等价宏表！加这个 round-trip 测试让 C12 导出零意外）。
3. [guided] 按 Context 在 `math.h/.c` 实现 `yamd_math_is_builtin_command`、`math_parse_impl` 重命名（用 Grep 统计所有出现确保递归调用同步改）、`yamd_math_parse_with_macros` 与薄包装；把 `math_macro.h` 的 C 类型结构对 `math.h` 只用前向声明避免头文件循环依赖。
4. [guided] 修改 `layout.h/.c`、`md.h/.c`、`md_html.c` 传递宏指针；`CMakeLists.txt` 把 `src/core/math_macro.c` 加入 `yamd_core` 库源文件列表。跑全部数学、layout、markdown 相关测试和 `--max-level 3` 全量测试确认默认 NULL 零回归。
5. [exact] `docs/02-feature-matrix.md` 新增 `FR-PWR-016`（`◐`，阶段列写 `EXT-C`，设计要点注明纯引擎与 math/layout/HTML 解析钩子已完成，宏文件加载与 LaTeX 导言集成在 C12）。

**Rollback**: 纯核心功能默认关闭（宏表 NULL），回滚代码只需精确 revert 清单文件即可恢复原解析器入口；磁盘未写任何文件。

**Verification**:
- [ ] Automated:
  ```powershell
  cmake --build build --target yamd_tests
  .\build\bin\yamd_tests.exe --filter TC-MAC-
  .\build\bin\yamd_tests.exe --max-level 3
  ```
- [ ] Manual：本步为纯核心引擎，由 C11 单元测试验证 HTML 与 layout 输出与手写展开式一致；C12 做真实工作区文件 UI 手测。

**Exit criteria**: `TC-MAC-001`…`006` 全过；`FR-PWR-016` 建行为 `◐`（阶段列 `EXT-C`）；默认宏指针 NULL 测试断言通过；L1–L3 全量零失败。

---

### Step C12: TeX 宏用户/工作区文件加载、热重载、编辑入口与 HTML/LaTeX 导出集成 [ ]

**Size**: M
**Agent**: default
**FR / TC 前缀**: `FR-PWR-016`（完成后升 `●`）/ `TC-MAC-`（编号 `TC-MAC-1xx`）
**依赖**: C11 宏解析/展开/`emit_definitions` 与 `math`/`layout`/`md_html` 钩子；B 阶段独占创建与 `<config>` 路径拼接模式；`yamd_fs_active` 与 `yamd_app_open`。

**Context**:
- 宏文件位置（固定公开路径，写进产品文档，用户可直接用任意文本编辑器改）：
  - 用户级：`<config>/tex-macros.tex`（与 `config.jsonc` 同目录，从 `app->settings_path` 去文件名拼接）。
  - 工作区级：`<workspace_root>/tex-macros.tex`（工作区根目录下的普通可见 `.tex` 文件；工作区为文件模式无文件夹根时不加载工作区级宏，只加载用户级）。宏文件单文件上限 **64 KiB**（超过则跳过该文件并给明确提示，防误把巨型 `.tex` 全文当宏定义）。
  - **绝不自动创建**这两个文件；仅当用户显式执行 `Edit Workspace TeX Macros` 或 `Edit User TeX Macros` 时，若文件不存在才用**独占创建**（Windows `CREATE_NEW` / POSIX `O_CREAT|O_EXCL`，或项目现有平台封装 helper）新建带头部注释说明的文件：
    ```
    % YaMD TeX macros
    % Example: \newcommand{\R}{\mathbb{R}}
    % \renewcommand redefines a user macro; workspace macros override user macros.
    ```
    然后用 `yamd_app_open` 在编辑器打开该文件供普通文本编辑。已存在文件直接 `yamd_app_open` 打开，**一个字节都不改**（测试重复执行两次命令验证原内容原封不动）。
- 宏表缓存位置与生命周期：放在 `yamd_doc_view`（`doc_view.h` 增加 `struct yamd_tex_macros *tex_macros;` 拥有所有权指针 + `yamd_doc_view_set_tex_macros` / `yamd_doc_view_reload_tex_macros(view, workspace_dir, config_dir)` 接口；**注意**：`doc_view` 属 `shell` 层，依赖 `service` 的文件读取和 `core` 的 `math_macro` 符合现有依赖方向 `shell → service → core`，无需改分层规则）。`yamd_doc_view_init` 初始化为 `NULL`，`yamd_doc_view_free` 释放宏表（释放后指针置 NULL）。在 `app` 持有 `workspace_dir` 变化或启动配置路径时，由 `app.c` 调 `yamd_doc_view_reload_tex_macros(&shell->view, workspace_dir, config_dir)`（分屏副视图 B07b 若独立 `split_view` 也同步设同一宏表指针或各持副本——宏表小，让 `split_view` 持独立副本或共享只读指针由主 view 拥有，简单选主 view 拥有宏表，副 view 通过额外只读字段 `shared_tex_macros` 或 app 刷新时两边都 reload；写 `doc_view.h` 时标明 `tex_macros` 是否 owned，避免 double free——**最稳方案**：`app.c` 管理一个 `struct yamd_tex_macros *app_tex_macros` 缓存在 app 层（`app.h` 字段），负责 `reload_app_tex_macros(app)` 统一读两个文件合成一张表；主/副 `yamd_doc_view` 只增加**非拥有**指针字段 `const struct yamd_tex_macros *tex_macros`（view 析构不释放，init 设 NULL），app 在 reload 后把新表指针同时赋给主 view、副 view 与 `app->export_opts.tex_macros`，再释放旧表（注意顺序：先把所有 view 指针切到新表或释放旧表前先清 view 指针，不能留悬垂指针！在旧表释放前把主/副 view 的 `tex_macros` 和 `export_opts.tex_macros` 全部重指向新表再 free 旧表），然后触发当前文档重新解析/排版（调用 `app` 现有的 `yamd_app_reparse` / `yamd_doc_view_refresh` / `shell_invalidate_all` 函数——Grep 找主题切换或 strict 模式切换时强制重排当前文档的现成函数复用，确保当前打开公式立即用新宏重绘！）。
- 自动加载与刷新时机（保持简单可预测，不做复杂 fs 监听线程）：
  1. 应用启动加载配置后、打开/切换工作区文件夹后，调 `reload_app_tex_macros`。
  2. 打开文档时若 app 缓存尚未加载则懒加载一次。
  3. **显式命令 `Reload TeX Macros`**：用户在编辑 `.tex` 宏文件按 Ctrl+S 保存后，执行该命令立即重读用户和工作区宏文件并刷新所有打开公式的渲染（同时自动保存未保存的宏文件？不，Reload 只读磁盘，若宏文件在编辑器中 dirty 提示状态栏“宏文件有未保存修改，请先 Ctrl+S 保存后再 Reload”，避免读旧盘让用户困惑——写测试或逻辑检查该宏文件路径对应的 tab 是否 dirty）。
  4. 可选自动重载：当 `yamd_app_save` 保存的文件路径恰好等于 `<config>/tex-macros.tex` 或 `<workspace>/tex-macros.tex` 时自动触发 `reload_app_tex_macros`（这让用户“改宏 → Ctrl+S → 公式立刻生效”体验顺滑，无需手动命令，且逻辑确定：仅匹配这两个精确路径！实现简单且测试容易，本步实现它；若其他工作区文档保存时路径不匹配则零开销字符串比较跳过）。
- 解析警告呈现：`reload_app_tex_macros` 收集每个文件的行号+warning message 到 app 固定缓冲数组（最多 32 条，每条 ≤240 字节 UTF-8），同时 `app->message` 显示摘要：`"已加载 N 个 TeX 宏（M 条警告，运行 Show TeX Macro Warnings 查看）"`（有警告时）或 `"已加载 N 个 TeX 宏"`。新增命令 `Show TeX Macro Warnings`（无警告时提示无警告；有警告时用简单 modal 文本列表或写到消息面板，用现有简单文本 modal 即可，不需要新侧栏面板）。
- 编辑器与导出接线：
  - `doc_view.c`：在构造布局 `yamd_layout_options` 的函数中把 `v->tex_macros` 赋给 `options.tex_macros`；在创建/更新当前 `yamd_doc` Markdown 解析选项处（Grep `yamd_md_options_typora` 在 `doc_view.c` 和 `app.c` 的位置）把 `tex_macros` 赋进 options（`yamd_doc` 的 options 存储字段位置：`doc.c` 内部 `yamd_md_parse` 调用时的 options，用 `yamd_doc` 现有 `set_options` 接口或直接 `doc->` 字段，读 `doc.h` 公开接口优先调公开 setter；若文档解析 options 已固定缓存于 `yamd_doc` 内部，切换宏表后调用 `yamd_doc_set_md_options` 或 `yamd_app` 现有的重新解析函数使 `doc->options.tex_macros` 生效——在 C11 已保证 `md_html.c` 从 `doc` 的 options 读取，因此 HTML 导出若复用已打开 `yamd_doc` 或重新 parse 时也能拿到指针）。
  - `io.h` `yamd_export_options` 末尾追加两个字段（先读 `io.h` 结构体尾部和 `io.c` 默认值初始化函数）：
    `const struct yamd_tex_macros *tex_macros;`（默认 NULL）
    `int latex_include_tex_macros;`（默认 1：宏表非空时把有效宏定义加入 LaTeX 导言区）
    注意：`io.c` 解析 Front Matter 覆盖 export options 的代码按已知键名 switch/strcmp，新加字段只要不在映射表加字符串键名就不会被 Front Matter 意外转成字符串；`io.c` 中 HTML 导出构造 `yamd_md_options` 处（Grep `yamd_md_options_` 在 `io.c` 的出现）把 `opts->tex_macros` 传进 md options；`app.c` 在调 `yamd_io_export` 前把 `app->export_opts.tex_macros = app->tex_macros` 确保已加载宏传进导出器（现有导出对话框生成 options 副本时也要带这两个字段——指针结构体整体赋值会自动带，若逐字段拷贝则检查 `export_opts` 复制点并补上，Grep `export_opts =` 检查）。
  - `export_latex.c` 导言区宏定义（**直接改 `export_latex.c` 写导言的地方，不用 `head_extra`——已核实 `head_extra` 不在 LaTeX 导言中消费**）：在 `\documentclass{article}` 及现有宏包/字号设置之后、`\begin{document}` 之前，若 `opts->latex_include_tex_macros` 且 `opts->tex_macros` 有效非空，把 `yamd_tex_macros_emit_definitions(macros)` 生成的规范化 `\newcommand{\name}[n]{body}` 逐行插入（每行一条 + `\n`），并附带一行注释 `% Custom TeX macros from YaMD`；正文公式保持宏调用文本原样输出（LaTeX 编译时由导言定义展开）。测试断言：
    1. 输出含 `\documentclass` 恰好一次；
    2. 宏定义行出现在 `\begin{document}` **之前**；
    3. `\begin{document}` 后的正文里公式仍是 `\pow{x}{2}` 等宏调用源码（不被提前展开破坏可读性）；
    4. `latex_include_tex_macros=0` 时导言无宏定义；默认 `export_options` 初始化函数返回 `latex_include_tex_macros == 1`。
  - PDF 公式宏边界：**明确不改 PDF walker 绘制公式逻辑**（`io.c` 中 `math_diagrams` 对 PDF 关闭，当前 PDF 不绘制公式）；HTML 导出公式宏在 C11 已通过 `md_html` 生效；LaTeX `.tex` 导出在 C12 生效；`docs/01-product-scope.md` 由本阶段收尾门禁统一更新（说明编辑器/HTML 公式渲染支持自定义宏、LaTeX 导出可选导言附宏，PDF 公式排版非本功能承诺范围），并移除“自定义公式宏”非目标项——同时保持第 3 节非目标文档一致（见收尾门禁）。

**改动文件清单（精确 15 个，每行一个文件）**：

- `src/shell/app.h`
- `src/shell/app.c`
- `src/shell/doc_view.h`
- `src/shell/doc_view.c`
- `src/service/io.h`
- `src/service/io.c`
- `src/service/export_latex.c`
- `src/core/cmd.h`
- `src/core/cmd.c`
- `src/shell/app_commands.inc`
- `src/shell/shell.c`
- `tests/suite_io.c`
- `tests/suite_m11_app.c`
- `src/service/i18n_zh.inc`
- `docs/02-feature-matrix.md`

**Tasks**:
1. [guided] 先写失败测试（注释写 `FR-PWR-016`）：
   - `TC-MAC-101`：文件合并与优先级：测试临时目录 config 与 workspace 各放一个 `tex-macros.tex`：用户级定义 `\R` 和 `\foo` 带注释/空行/中文附近文本；工作区级用 `\newcommand` 重定义 `\foo` 并新定义 `\bar`；合并后 `\R` 取用户值、`\foo` 取工作区值、`\bar` 存在；工作区文件尝试 `\renewcommand{\frac}{BAD}` 被忽略且产生 warning（带文件/行号）；用户或工作区宏文件不存在时静默视为空文件不报错；宏文件 >64 KiB 时跳过该文件并在 warnings 中说明超限，其他小文件仍正常加载。
   - `TC-MAC-102`：HTML 与编辑器选项联动：`yamd_export_options` 默认 `latex_include_tex_macros==1`、`tex_macros==NULL`；设入宏表后 `yamd_io_export` HTML 输出包含展开后的数学结构（与直接展开文本导出的 HTML 一致）；`yamd_doc_view` 默认 `tex_macros==NULL`，设置后 layout options 收到的指针非空（提供测试 seam/验证导出 HTML 渲染出宏展开后的结果）。
   - `TC-MAC-103`：LaTeX 导言：含两个宏（一个带参数 `\pow`）的 `tex_macros` 导出 `.tex` 后：`\documentclass` 只出现一次、`\newcommand{\pow}` 位于 `\begin{document}` 之前、`\begin{document}` 之后公式源码保留 `\pow{` 调用、每条宏定义可被 C11 解析器重新读回且参数/body 等价；`latex_include_tex_macros=0` 时导言不含宏定义；不含 `\newcommand` 普通正文代码块中的 `\newcommand` 文本不被误处理（导出器正文原逻辑保持）。
   - `TC-MAC-104`：编辑宏文件不覆盖已有内容：测试 app 环境下 `Edit Workspace TeX Macros` 两次——第一次文件不存在时创建含示例注释的合法文件并作为 tab 打开；随后用户往该文件追加 `\newcommand{\foo}{x}`（写盘），第二次执行命令后文件 SHA/字节**完全不变**且不会新建重复 tab；工作区无文件夹（空 workspace）执行 `Edit Workspace TeX Macros` 返回提示“请先打开工作区文件夹”而不在磁盘根目录乱建文件。
   - `TC-MAC-105`：保存宏文件自动重载与悬垂指针安全：app 加载旧宏 `\foo`→`A` 后，把磁盘工作区 `tex-macros.tex` 改为 `\foo`→`B`（未保存或外部写入磁盘），打开宏文件执行保存（或调内部 `app_reload_tex_macros`）后：新宏表生效、主 view 和 `export_opts` 的 `tex_macros` 都指向**新表地址**、旧表已释放（可用 debug 分配计数或重复 reload 100 次测试不崩溃无泄漏），重渲染公式 `$\foo$` 的 HTML/layout 反映 `B`。
2. [guided] 在 `io.h/.c` 给 `yamd_export_options` 加两个字段并在初始化函数设默认值、HTML 导出 `md_options` 传 `tex_macros`；跑既有 `suite_io` 确认默认行为不变。
3. [guided] 修改 `export_latex.c` 在 `\begin{document}` 之前拼装宏定义块；在 `doc_view.h/.c` 加非拥有 `tex_macros` 指针字段并在 init 置 NULL、layout options 与文档 md 解析 options 构造处传入指针。
4. [guided] 在 `app.h/.c` 实现 `app->tex_macros` 拥有缓存、`reload_app_tex_macros(app)`（先读磁盘两文件生成新表，再切换所有 view/export_opts 指针到新表，最后 free 旧表触发重排；用结构体持有防止栈内未初始化 free）、`Show TeX Macro Warnings` 数据准备与四个新命令：
   - `Reload TeX Macros`
   - `Edit User TeX Macros`
   - `Edit Workspace TeX Macros`
   - `Show TeX Macro Warnings`
   独占创建文件辅助函数用平台 `#ifdef _WIN32` `CreateFileW(..., CREATE_NEW, ...)`（宽字符路径通过现有 `path_to_wide` helper 转换，若项目有 `wmain`/`utf8_to_wide` 工具函数优先复用）与 POSIX `open(..., O_WRONLY|O_CREAT|O_EXCL, 0644)` 实现（写在 `app.c` 静态 helper 内；写入失败如并发已被创建则退回直接打开现有文件）。
   在启动/切工作区、保存路径等于两个宏文件路径时触发 `reload_app_tex_macros`；在 `shell.c` 加警告查看小 modal（复用简单 modal flag 并加入 `shell_table_modal`）与 View/Format 菜单入口（放 Format 或 Preferences 菜单合适分组，并在 `app_commands.inc` 登记）。
5. [exact] `CMakeLists.txt` 本步无新 C 文件不用改；更新 `i18n_zh.inc`（严格按英文源串字节升序插入）与 `docs/02-feature-matrix.md` `FR-PWR-016`（升 `●`，阶段列 `EXT-C`，设计要点写明用户/工作区文件路径、优先级、参数上限、HTML/编辑器生效与 LaTeX 导言可选附加边界）。

**Rollback**: 宏表是纯内存缓存，删除代码即回退默认 NULL；`tex-macros.tex` 只有用户显式触发命令才创建且绝不覆盖已有文件；代码按精确清单 revert。

**Verification**:
- [ ] Automated:
  ```powershell
  cmake --build build --target yamd_tests yamd
  .\build\bin\yamd_tests.exe --filter TC-MAC-
  .\build\bin\yamd_tests.exe --max-level 3
  ```
- [ ] Manual：在工作区建 `tex-macros.tex` 定义 `\newcommand{\R}{\mathbb{R}}` 和 `\newcommand{\pow}[2]{{#1}^{#2}}`，打开含 `$\R$` 和 `$\pow{x}{2}$` 的 Markdown 文档执行 `Reload TeX Macros`，渲染模式立即显示黑板粗体 R 与幂运算；在工作区宏里重定义一个用户级宏并保存，确认工作区版本生效；导出 HTML 检查公式渲染与编辑器一致；导出 LaTeX 检查导言含宏定义且正文宏调用保留。

**Exit criteria**: `TC-MAC-101`…`105` 全过；`FR-PWR-016` 升 `●`；代码中无全局可变宏表；L1–L3 全量零失败。

---

## Stage C 收尾门禁与阶段文档收口（执行者在 C12 提交后逐项执行）

1. 确认 Progress Log 中 Stage C 全部 **12 个执行步骤**（C01–C12）均为 `[x]`；若执行中有按 Plan Mutation 拆分的 `Cxxa` 步骤，以 Progress Log 中对应字母后缀行的 `[x]` 为准并更新覆盖矩阵步骤号（写进 Notes）。
2. 跑全量 Release/默认配置构建、L1–L4 测试、CTest 与 `FR-PWR-016`…`023` 追踪断言：

```powershell
cmake --build build
.\build\bin\yamd_tests.exe --max-level 4 *> build\verify\stage-c-tests.log
if ($LASTEXITCODE -ne 0) { throw "Stage C full tests failed" }
ctest --test-dir build --output-on-failure
if ($LASTEXITCODE -ne 0) { throw "Stage C ctest failed" }
python tools/verify/m11_traceability.py --run-log build/verify/stage-c-tests.log --out build/verify/traceability-stage-c.json
python -c "import json,sys; d=json.load(open('build/verify/traceability-stage-c.json',encoding='utf-8')); want={'FR-PWR-%03d'%i for i in ([16]+list(range(17,24)))}; bad=[r['id'] for r in d['items'] if r['id'] in want and (not r['explicit_tests'] or r['explicit_missing_from_log'] or r['explicit_failed_tests'])]; found={r['id'] for r in d['items'] if r['id'] in want}; print('missing=',sorted(want-found),'unverified=',sorted(bad)); sys.exit(1 if bad or want!=found or not d['run_log_summary_0_failed'] else 0)"
if ($LASTEXITCODE -ne 0) { throw "Stage C traceability gate failed" }
```

3. 终局总核对（必须一次通过）：
   - 检查 `docs/02-feature-matrix.md` 中 `FR-PWR-001` 至 `FR-PWR-023` 共 **23 行全部存在且状态为 `●`**、没有重复 `FR-PWR-` ID；Coverage Matrix（本计划顶部）如有执行拆步编号偏差同步更新；
   - 跑一遍程序级全量覆盖率终检：
     ```powershell
     python tools/verify/m11_traceability.py --run-log build/verify/stage-c-tests.log --out build/verify/traceability-final-all-pwr.json
     python -c "import json,sys; d=json.load(open('build/verify/traceability-final-all-pwr.json',encoding='utf-8')); want={'FR-PWR-%03d'%i for i in range(1,24)}; items={r['id']:r for r in d['items']}; missing=sorted(want-set(items)); partial=sorted(k for k in want if k in items and items[k].get('coverage_status') and items[k]['coverage_status']!='covered'); print('missing=',missing,'status_warn=',partial); sys.exit(1 if missing else 0)"
     ```
     （若 JSON 字段名不含 `coverage_status` 或取值不同，先用 `python -c "import json; d=json.load(open('build/verify/traceability-final-all-pwr.json',encoding='utf-8')); print(d.keys(), d['items'][0].keys())"` 查看真实字段名，断言所有 23 个 ID 在 `items` 中均有显式测试关联、无显式失败且 `run_log_summary_0_failed` 为 true 即可；改断言字段名后重跑。）
   - 全量性能与启动抽查：打开含 5000 行、多表格/公式/双链的工作区文档，开关分屏、运行健康检查与属性索引，观察无 UI 卡死、CPU 后台任务在完成后归零（`top`/`任务管理器`观察 10 秒）。

4. **阶段文档收口提交**（只 stage 下列文档与本计划自身的最终 Progress Log 更新——`plans/` 默认不提交，因此本计划更新留在工作区即可；`git status` 核对只提交下面明确列出的受版本控制文件）：
   - `docs/01-product-scope.md`：
     - 在 §3.4 非目标中**删除“自定义公式宏”**，改为准确范围内边界说明（“公式宏支持用户级 `<config>/tex-macros.tex` 与工作区级 `<workspace>/tex-macros.tex` 的 `\newcommand`/`\renewcommand`/`\providecommand`（1–4 个参数，无默认值参数）子集，作用于编辑器公式渲染与 HTML 导出，LaTeX 导出可选在导言区附加宏定义；不包含宏包加载、条件宏编程、完整 LaTeX 宏语言或 PDF 公式重排”）；
     - 核对任务管理非目标已按 C07 收窄为完整任务管理系统而非原生 GFM 任务汇总；
     - 同步补充已交付的模板/片段/每日笔记、折叠与章节聚焦、分屏、工作区替换/改名联动/健康检查、属性/Lint/任务汇总/合并/汇编的功能范围摘要。
   - `README.md`：增加一节“重度用户与文档库工作流”（按三组阶段列核心能力、快捷键/命令名、宏文件位置、模板目录位置与边界）。
   - `docs/03-interaction-layout.md`：确认 Health 侧栏双标签页（Links/Lint）、第 5 面板、分屏布局、Merge 冲突四按钮、Tasks/属性/CSV 预览 modal 布局图与当前实际代码一致（若 B09/C09 已同步局部，本步只补遗漏）。
   - 用 `git diff -- docs/01-product-scope.md docs/03-interaction-layout.md` 先查看这两份文件在会话开始时是否已有用户未提交改动；若有用户预存改动，不要整文件提交混入用户内容——只在计划/Review Log 记录未提交的精确 hunk 位置并留给用户确认（默认安全行为：预存修改的文档**不自动 commit**，留工作区并在最终回复中说明）。

---
## Non-Goals & Later Backlog（后续候选与暂缓项，不在本计划执行范围）

以下项目已评估，**本计划不实现**，仅给出未来立项条件；不要由执行代理顺手实现：

1. **学术 CSL 引文与参考文献管理（如 Pandoc `[@key]` + CSL JSON/BibTeX）**
   - 暂缓原因：会改变行内解析与导出（HTML/PDF/DOCX/LaTeX）的统一引用管线，且 BibTeX/CSL-JSON 解析与 CSL 样式引擎本身是独立子系统；YaMD 当前 CommonMark/GFM 语法基线不能被默认改变。
   - 进入条件：用户单独确认开启可选 `citations` 扩展方言，定义纯文本 CSL-JSON（首选，免写 BibTeX 全解析器）数据源路径配置、引用 key 自动补全和未解析引用诊断规则后另立计划。A07 的补全架构和 C10 汇编管道可作为后续挂点。
2. **图表编号与交叉引用扩展（图 caption / 表 caption 的 `\ref`）**
   - 现状依据：`src/core/md.h` 已有 `math_numbering`（`NONE / LABELLED / ALL`）与 `yamd_math_label` 公式编号基础，`md_html.c` 对公式编号与 `\ref` 已有渲染基础——**不是从零没有公式编号**。缺的是图/表 caption 计数、按章重置计数与跨文档引用。
   - 进入条件：C10 汇编确定书稿章节模型后，再单独设计 caption 语法与跨章编号配置（默认关闭以保持现有渲染字节不变）。
3. **知识图谱大屏 / 力导向关系图可视化**
   - 暂缓原因：视觉炫技成本高、日常检索价值低于反向链接与文档库健康指标；前置计划 `link_index` 与 A09 健康检查已提供真实的链接拓扑与断链数据。若未来做关系图视图，应基于 `link_index` 增量边数据另立只读视图计划，不先造空壳大屏。
4. **内置云端 AI 写作/补全/自动标签**
   - 暂缓原因：涉及云端服务、API key 管理、文档内容外发隐私（违反当前本地优先非目标）与订阅计费，需用户明确产品决策后独立立项；不能用本地伪规则冒充 AI。
5. **PDF 原生公式宏排版与继续扩张 Markdown 方言语法家族**
   - 现状依据：`io.c` 的 PDF 导出 `math_diagrams` 对 PDF 关闭，PDF walker 不绘制原生公式版面；C11/C12 宏支持只承诺编辑器 layout 与 HTML 导出公式渲染、LaTeX 导言区附加宏定义。
   - 进入条件：若未来要让 PDF 直接排版 TeX 公式宏，必须先独立建设 PDF 公式排版子系统并评估与现有 `math_diagrams` 的关系，单独写性能与视觉回归计划，不并入本计划。
6. **侧边栏更多面板（第 6/7 个 `YAMD_SIDEBAR_*`）**
   - 本计划刻意只把侧栏从 4 扩到 **5**（`YAMD_SIDEBAR_HEALTH=4`）；Lint 复用 Health 内 `Links/Lint` 子页签，Tasks/属性表单/合并/CSV 预览用 Modal。这样避免每次新功能都膨胀 `session` 面板枚举、`shell.c` 标题数组与 `app.c` 范围检查。后续新增面板需单独做 UI 布局论证。

---

## State Snapshot（起点 → 各阶段完成后的状态对照）

| 维度 | 执行起点（当前代码实测） | Stage A 完成后 | Stage B 完成后 | Stage C 完成后（全部完成） |
| --- | --- | --- | --- | --- |
| 全局搜索 | 侧栏逐行字面匹配；文内有正则查找替换 | 侧栏支持正则/大小写/全词/排除目录/glob 过滤与替换预览（A01–A03） | 不变 | 不变 |
| 文件改名/移动链接维护 | `yamd_fs_operation` RENAME 成功后只更新已打开标签页的普通内联图片引用 | 链接/图片/引用式图片/锚点/Wiki 链接全库联动更新（A04–A05）；提供链接效率命令与补全（A06–A07） | 模板/片段路径与模板内引用走同一解析辅助 | 书稿汇编与合并路径复用同一链接解析 |
| 批量写入安全 | 无跨文件批次写与补偿回滚引擎 | `ws_batch`：SHA-256 复核、3 类缓冲写策略、原子替换+补偿回滚、20 批撤销栈（A02） | 模板批量生成用独占创建；任务回写单文件复用批次 | 跨文件任务勾选复用 A02 写策略与安全撤销（C07） |
| 文档库健康与提及 | 无断链/未用图/孤立文档/未链接提及扫描 | 后台扫描引擎 + 第 5 侧栏 `YAMD_SIDEBAR_HEALTH=4` 面板与修复预览（A08–A10） | 不变 | Health 面板顶部 `Links` / `Lint` 两个子页签（C01） |
| 侧栏面板枚举 | `YAMD_SIDEBAR_OUTLINE..SEARCH = 0..3`（4 个） | `0..4`（5 个，`HEALTH=4`，session 范围校验 `<= 4`） | `0..4`（不变） | `0..4`（不变；Lint 是 Health 子页签不新增枚举） |
| 会话文件二进制格式 | version=2，header 64 字节；tab 记录 32 字节元数据+路径 | v2 读写不变（若 A09 未写自定义字节则保持 v2） | version=3（B07a/B08）：112B header 带 split 字段与 flags bit0 linked_scroll；version=4（B09）：header 仍 112B，per-tab 偏移 20 为 `tab_flags` bit0 pinned；reader 兼容 v1(24B)/v2(64B)/v3(112B)/v4(112B) | 与 Stage B 相同（属性视图单独存 `<config>/property-views.json`，不塞 session） |
| 分屏与折叠/聚焦 | 单 canvas `"editor"`，单 `yamd_doc_view`；标题/代码块无视图折叠 | 不变（折叠未开始） | 折叠/章节聚焦复用 lazy hidden map（仅渲染模式生效，源码模式保留状态但不隐藏行）；焦点窗格持有 `app->doc`/`shell->view`，副窗格副视图渲染目标 doc、通过焦点转移事务切编辑目标（B05a–B09） | 不变；宏表指针共享进主/副 view |
| 命令与补全/菜单 | `cmd.h` 静态命令表；固定斜杆菜单；纯文本粘贴 | 链接补全、改名联动/链接命令、替换与修复命令 | 模板与片段动态进斜杆菜单与命令面板；`$1..$9`/`$0` 停靠会话；自定义菜单命令入口 | Lint/格式化/表格/CSV/属性/任务/Diff/合并/书稿/宏命令全部经 `cmd.h/.c` 注册并在命令面板可搜 |
| 模板/片段/宏配置位置 | 无 | 用户级与工作区普通目录约定确立（不自动在工作区建隐藏配置目录） | 用户模板 `<config>/templates/*.md`、片段 `<config>/snippets/*.md`、工作区可配普通目录；优先级 工作区 > 用户 > 内置；每日笔记 `<workspace>/<daily_dir>/<YYYY-MM-DD>.md`（`daily_dir` 默认 `daily`） | TeX 宏 `<config>/tex-macros.tex` 与 `<workspace>/tex-macros.tex`；`property-views.json` 在 `<config>` 下 |
| `settings.h` 新增布尔/路径/掩码键 | 无 | `link_update_on_rename`（默认 1）、工作区路径排除列表复用健康/搜索设置存储 | `template_dir`（可空，空则用默认目录）、`daily_dir`（默认 `"daily"`） | `format_on_save`（默认 0）、`format_rules_mask`；TeX 宏定义放独立 `.tex` 文件**不放 `config.jsonc`**；保存属性视图放独立 JSON |
| 核心/服务新增模块 | 无 | `ws_search`、`ws_batch`、`text_diff`、`saved_search`、`link_rewrite`、`link_index`、`link_edit`、`md_completion`、`workspace_health`、`unlinked_mentions`（均位于 `src/service/`） | `template`、`template_store`、`snippet`、`scroll_sync`（`src/service/`）与 `shell/pane_state.h/.c` | `md_lint`、`md_semantic`、`md_format_safe`、`table_tools`、`csv_table`、`frontmatter_props`、`task_index`、`diff3`、`book_compile`（`src/service/`）与 `src/core/math_macro.h/.c`（`text_diff.h/.c` 扩展行区间 hunk API，`export_epub.h/.c` 扩展多章入口） |
| 外部进程接口 | `process.h` 只有固定上限的命令字符串 capture | 不变 | 不变 | 新增无 shell 的 `yamd_process_capture_argv`（动态 stdout 上限 16 MiB、超时/取消终止），只用于本地 `git rev-parse` 与 `git show` |
| 冲突弹窗 | 3 个按钮（保留我的修改/从磁盘重载/另存副本），`YAMD_CONFLICT_*` 枚举 0..2 | 不变 | 不变 | 4 个按钮（前 3 顺序与行为不变，末尾加 `Merge` 与 `YAMD_CONFLICT_MERGE`），合并只写内存 dirty 不自动落盘 |
| 公式宏 | `math.c` 只支持单公式语法解析，无 `\newcommand` | 不变 | 不变 | 纯宏引擎 + 实例化只读宏表指针；`layout_options.tex_macros` 与 `md_options.tex_macros` 默认 `NULL`；LaTeX 导言可选附加宏定义 |
| 追踪矩阵 | 无 `FR-PWR-*` | `FR-PWR-001`…`007` 均为 `●` | `FR-PWR-008`…`015` 均为 `●` | `FR-PWR-001`…`023` 全部 23 个 ID 为 `●` |

> 注：State Snapshot 与改动文件清单中的模块路径为固定施工路径；若确需按 Plan Mutation 调整路径，必须同步更新本快照、对应步骤清单和 Dependency Graph 后再执行。

---

## Dependency Graph（依赖顺序与串行约束）

```text
外部前置：原计划 plans/yamd-editor-workflow-features.md 全部 11 步 [x]（尤其 Step 04–05 link_index/heading anchors）
   │
   ▼
┌─ Stage A：工作区可改性与健康（10 步，串行）───────────────────────────────┐
│ A01(跨文件搜索/正则/过滤与链接扫描) ──► A02(ws_batch 预览/替换/原子写/撤销)   │
│   │                                      │                                │
│   ├──────────────► A04(改名/移动联动更新引用) ◄── A02(批量写复用)            │
│   │                      │                                                │
│   │                      ├────► A05(标题改名同步 #anchor 链接)              │
│   │                      └────┐                                            │
│   └────────► A03(替换 diff 预览与逐项/全部接受)                               │
│                           │         A05 ──► A06(链接效率命令)              │
│                           │                  │                            │
│                           │                  ▼                            │
│                           │              A07(补全 + walk_files 工作区枚举)  │
│                           │                  │                            │
│                           ▼                  ▼                            │
│                     A08(健康扫描引擎，消费 A07 walk_files 与链接/标题索引)   │
│                           │                                               │
│                           ▼                                               │
│                     A09(第 5 侧栏 HEALTH 面板与修复预览)                    │
│                                                                           │
│     A03(预览/diff 应用) + A07/A08(文件枚举与链接索引) ──► A10(未链接提及建链)│
└─────────────────────────────┬─────────────────────────────────────────────┘
                              ▼
                     【Stage A 收尾门禁（测试/追踪/手测/Progress Log）】
                              │
                              ▼
┌─ Stage B：模板片段、停靠、折叠聚焦与分屏（11 步，串行）───────────────────┐
│ B01(模板引擎/变量/$n 停靠点解析) ──► B02(片段库与多光标停靠会话) ──┐        │
│   │                                                              ├─► B04  │
│   └──────────────────────► B03(模板库/每日笔记/新建模板) ─────────┘ (动态  │
│                                                                   斜杆/   │
│  B05a(fold 集合与 lazy hidden map) ──► B05b(折叠 UI/命令/模式降级)         命令│
│                                              │                     面板)  │
│                                              ▼                            │
│                                           B06(章节聚焦，独立 focus 状态)   │
│                                                                           │
│  B07a(pane_state 焦点交换状态机 + session v3 112B header)                  │
│           │                                                               │
│           ▼                                                               │
│        B07b(双 canvas、焦点交换可编辑、同文档双视图、session 保存恢复)        │
│           │                                                               │
│           ├────► B08(linked_scroll 默认关、scroll_sync 与防回环)             │
│           └────► B09(固定标签、pin 分组规范化、Close Other 保护、session v4)│
└─────────────────────────────┬─────────────────────────────────────────────┘
                              ▼
                     【Stage B 收尾门禁（11 步 [x] + 追踪 FR 008–015）】
                              │
                              ▼
┌─ Stage C：数据化、差异合并、书稿与公式宏（12 步，串行）───────────────────┐
│ 跨阶段前置：C01 复用 A09 Health 面板与 A06 ref 扫描；C02 用 C01 md_semantic│
│   C01(md_lint + md_semantic) ──► C02(md_format_safe 语义守卫) ──► C03(表格) │
│   C03(表格切分/模型复用) ──► C04(CSV/TSV 互转与粘贴预览)                    │
│                                                                            │
│   C05(frontmatter_props 保守 YAML 模型) ──► C06(属性表单、索引、筛选视图)   │
│   跨阶段 A02 ws_batch ─────────────────────► C07(任务汇总与回写) ◄─ C05(tags)│
│                                                                            │
│   跨阶段 A03 行级 diff 基础 ──► C08(diff3 + baseline 缓存 + git argv) ──► C09│
│   C08(git_head) ────────────────────────────────────────────────────────► C09│
│                                                                            │
│   跨阶段 A04/A05 链接解析与锚点 slug ──► C10(多文档书稿汇编与 ePub 多 spine)│
│                                                                            │
│   C11(math_macro 引擎 + math/layout/md_html 钩子) ──► C12(宏文件加载/重载/  │
│                                                       LaTeX 导言/编辑入口)  │
└─────────────────────────────┬─────────────────────────────────────────────┘
                              ▼
                     【Stage C 收尾门禁（FR 001–023 全 ● + 文档收口）】
```

**Parallelizable 判断（明确决策：本计划在单一工作区全串行执行）**：
- 虽然图上有若干逻辑上可交换的分支（如 B05–B06 折叠线与 B07–B09 分屏线、C05–C06 属性线与 C08–C09 合并线），它们却共同高频修改同一批热点文件：`src/shell/app.c`、`src/shell/shell.c`、`src/core/cmd.h/.c`、`src/shell/app_commands.inc`、`CMakeLists.txt`、`docs/02-feature-matrix.md`、`src/service/i18n_zh.inc`。
- 计划采用单工作区 direct local commit（不建并行 worktree、不派并行写代码子代理），若并行改必然在 `app.c`/`shell.c` 和 `i18n_zh.inc` 排序处互相覆盖或制造半合并提交。因此**不设并行执行组**，严格按 A01→A10、B01→B09、C01→C12 顺序执行。
- 真正的并行只发生在**单个步骤内部的工作方式**：执行者先同时编写失败测试与读相关上下文，再红→绿→重构循环；这只是操作节奏，不产生并发写同一文件的两个进程。

---

## Progress Log（执行状态唯一真源）

本表是进度唯一真源。恢复执行时先读本表，再从第一个 `[ ]` 或 `[>]` 行继续；`[x]` 与 `[SKIP]` 永不重跑。状态值仅允许 `[ ]`（未开始）、`[>]`（进行中/部分完成）、`[x]`（完成并通过该步 Exit criteria）、`[SKIP]`（跳过，必须在 Notes 写明原因/替代步骤）。本表共 **33 个实际执行步骤**：Stage A 10 步（A01–A10）、Stage B 11 步（B01–B09，其中 B05→B05a/B05b、B07→B07a/B07b 已在计划中预拆，TeX 宏移至 Stage C 的 C11/C12）、Stage C 12 步（C01–C12）。

| Step | Status | Notes |
| --- | --- | --- |
| A01 | [ ] | — |
| A02 | [ ] | — |
| A03 | [ ] | — |
| A04 | [ ] | — |
| A05 | [ ] | — |
| A06 | [ ] | — |
| A07 | [ ] | — |
| A08 | [ ] | — |
| A09 | [ ] | — |
| A10 | [ ] | — |
| B01 | [ ] | — |
| B02 | [ ] | — |
| B03 | [ ] | — |
| B04 | [ ] | — |
| B05a | [ ] | — |
| B05b | [ ] | — |
| B06 | [ ] | — |
| B07a | [ ] | — |
| B07b | [ ] | — |
| B08 | [ ] | — |
| B09 | [ ] | — |
| C01 | [ ] | — |
| C02 | [ ] | — |
| C03 | [ ] | — |
| C04 | [ ] | — |
| C05 | [ ] | — |
| C06 | [ ] | — |
| C07 | [ ] | — |
| C08 | [ ] | — |
| C09 | [ ] | — |
| C10 | [ ] | — |
| C11 | [ ] | — |
| C12 | [ ] | — |

---

## Review Log

### 2027-01-02 — 计划初稿创建（MainAgent）
- 触发：用户以重度 Markdown 使用者视角询问超出 YaMD 现有功能与 `yamd-editor-workflow-features.md` 计划的新功能，随后要求把建议一起写入开发计划。
- 范围决策：原计划 11 步保持原编号与内容不动（避免触发其 >50% 剩余范围变更规则、保护内部步骤编号交叉引用），新建本伴随计划并在原计划顶部加交叉引用说明。全部建议去重归入 23 个 `FR-PWR-001`…`023`，分 Stage A（10 步）/Stage B（11 步）/Stage C（12 步）共 33 个执行步骤；TeX 宏拆为 C11/C12 放到 Stage C 末尾，以同时满足“每步 ≤15 文件”与“每阶段 3–12 步”。
- 代码库核查事实：亲自阅读/检索了 `CMakeLists.txt`、`tests/CMakeLists.txt`、`app.c`（`yamd_fs_operation` RENAME、冲突弹窗、tab swap、session 快照）、`shell.c`（侧栏 4 面板硬编码、单 `"editor"` canvas、`paint_document`、`build_conflict_dialog`）、`session.c`（v2 64B header 与原子写）、`math.c`（`yamd_math_parse` 无宏支持）、`layout.c`/`md_html.c`（`yamd_math_parse` 调用点）、`md.h`（`task`、`col_dashes`、`align`、`yamd_md_render_html` 签名）、`table.h`（行区间与 cell range 接口）、`process.c`（仅字符串命令 capture）、`i18n_zh.inc`（按英文源串升序）与 `tools/verify/m11_traceability.py`。
- 测试基线实测：`cmake --build build --target yamd_tests` 构建成功；`.\build\bin\yamd_tests.exe --filter TC-FIND` 实测 8 cases / 547 checks / 0 failed；`m11_traceability.py --help` 可运行。确认 `FR-PWR` 及各新 TC 前缀未与现有测试冲突。

### 2027-01-02 — 计划完整性与一致性自审（MainAgent）
- 评审方式说明：遵循当前会话“除非用户明确要求多 agent，否则不主动委派子代理”的系统约束，本次评审由主代理直接执行 blueprint 的 review checklist / anti-patterns 清单与自动化静态核验，未伪造外部子代理评审记录。
- 自审覆盖项：
  1. 23 个需求 ID 与覆盖矩阵、23 个最终 `●` 状态映射到 A/B/C 各步骤；TeX 宏位置统一修正为 Stage C / C11、C12（同步修正顶部 `execution-unit`、覆盖矩阵行、D12 引用与 Stage B 步数描述）。
  2. 清理预拆残留：去掉 B05 带 `[ ]` 的父步骤重复标题，统一 B05a/B05b 为 `### Step`；全部 33 个 `### Step <ID>` 标题与 Progress Log 33 行一一对应（由脚本精确集合比对）。
  3. 清理早稿中全部 33 份改动文件清单：重写为“标签精确数量 + 每行一个精确反引号路径”，去掉备选文件名与自言自语；所有清单均 ≤15 个文件、路径无重复；删除会零匹配退出码 2 的无效测试过滤参数，测试过滤参数全部核对过现有测试前缀或本计划定义的 TC 前缀。
  4. 跨步隐式依赖检查：`walk_files`（A07→A08/C06/C07）、A02 `ws_batch`（A03→A04/C07）、A03 `text_diff`（C08）、C01 `md_semantic`（C02）均在 Dependency Graph 与被依赖方 Context 中双向声明。
  5. 安全护栏检查：计划不含执行指令形式的 `git push`、`git reset --hard`、`git clean -fd`；冲突枚举追加在末尾、apply 合并只改内存 dirty 且复核磁盘再次变化、脏缓冲默认不写盘。
- 最终自动化静态核验实测结果（交付前已通过，错误数 0）：
  - 执行步骤共 33 个（Stage A 10 / Stage B 11 / Stage C 12），`### Step` 标题 ID 集合与 Progress Log 中 33 行 `[ ]` 完全相等；无残留 `#### Step` 或未拆分的父级重复任务标题。
  - 33 个改动文件清单全部满足：标注数量 == 实际逐行列出的唯一路径数，且每步 ≤15 个文件（最大单步 15 个）。
  - 所有步骤 11 项必需字段（Size / Agent / FR 与 TC 前缀 / 依赖 / Context / 改动文件清单 / Tasks / Rollback / Verification / Exit criteria）齐全；`strongest` 13 步、`default` 20 步按算法与跨模块风险分层。
  - 162 个具体 TC 测试用例编号在各自步骤 Tasks 中定义且跨步骤零重号；每个步骤 Tasks 定义的测试编号全部包含在自身 Exit criteria 的明确区间内，无模糊数字通配。
  - `FR-PWR-001`…`023` 全部在 Feature Coverage Matrix 中以单一 FR ID 单元格出现，并通过三个收尾门禁逐步升为 `●`；阶段门禁内嵌的 3 条 `python -c` 追踪断言代码均通过 Python `compile()` 语法检查。
  - 无执行指令形式的 `git push`、`git reset --hard`、`git add -A` 等危险 git 命令；前置计划接口引用已按原计划真实文件核对（`src/core/slash_menu.h/.c`、`shell.c` 的 `build_slash_popup`/`build_command_palette`、`tests/suite_slash.c`、session 测试位于 `tests/suite_file.c`）。

---

## Operational References（内联操作手册，冷启动不依赖外部 skill 路径）

### 1. Plan Mutation（执行中发现需要拆步/插步/跳步/放弃/大改范围时）

当实际情况与计划不符，按下面规则修改本计划文件本身并在 Review Log 记录原因，**绝不留着虚假步骤或静默跳步**：

- **Split（拆步）**：当某步执行到一半发现要改的文件 >15 个、或包含两个本应独立提交的设计意图、或模型工作量超 L 级 2 倍以上时：
  - 若原步骤尚未完成，把剩余工作拆出为带字母后缀的新步骤 ID：首次拆分 `B05` → `B05a`、`B05b`；若已拆的 `B05a` 还要再拆，使用 **`B05a1` / `B05a2`**（或把未执行的兄弟步骤顺延字母名如 `B05b1`），保证全文件 ID 唯一。
  - 把原步骤标题和编号改掉时，同步更新：① Dependency Graph 中该 ID 的依赖箭头；② 顶部 Feature Coverage Matrix 的 Steps 列；③ Progress Log 把原行替换为各子步骤行并继承依赖状态（若原步骤标了 `[>]` 且已有提交，已完成的部分归入前一个子步骤并如实标 `[x]`、在 Notes 写已提交 SHA）。
- **Insert（插步）**：发现遗漏的独立前置工作时，用当前最大相邻字母后缀插入，如 `B03` 后插入 `B03a`，**绝不把后面的 B04–B09 全部重编号**（避免破坏所有交叉引用和 Review Log 历史）。插入后同时加入 Progress Log（位置紧随对应前序步骤）与 Dependency Graph。
- **Skip（跳步）**：仅在功能已被更优方式覆盖、平台无法执行且经用户确认，或前置阻塞已不存在且该步价值消失时：将 Progress Log 该步 Status 改为 `[SKIP]`，Notes 写明具体原因和替代步骤 ID；**保留该步正文与 Progress Log 行，永不删除**。
- **Reorder（换序）**：仅在不违反 Dependency Graph 依赖边的前提下调整顺序，改 Progress Log 行序（或保持 ID 顺序并在 Notes 写执行顺序）并在 Review Log 记录；更新后重查每个被移动步骤的 `依赖` 字段已全部完成（`[x]` 或 `[SKIP]`）。
- **Abandon（整体放弃）**：不删除计划文件。在文件顶部元数据下方加一行 `> Status: ABANDONED — <YYYY-MM-DD> 放弃原因与替代计划路径`，在 Review Log 记一条原因说明；已落盘代码的处置（回滚哪些提交）列出清单交用户决定。
- **Scope Change（范围大幅变化）**：若用户提出新需求或架构重构导致**剩余未完成步骤中超过 50% 的步骤**需要改变目标、重写或废弃，**停下来问用户**是“直接继续改本计划”还是“把剩余工作另存为新计划文件并从本计划标记迁移”。预估受影响比例时按剩余步骤数计算（例如剩 20 步、需大改 12 步 = 60% > 50%）。

### 2. Resumption（中断后/新会话恢复执行的精确步骤）

给接手代理的恢复协议（无需口头上下文，照此操作）：

1. **读骨架**：读本文件 `Objective`、`Constraints & Guardrails`（特别是 Git 安全、D3 写策略、不覆盖用户改动）、`Design Decisions`、`Invariants`、`Dependency Graph`；再读原计划 `yamd-editor-workflow-features.md` 的 Progress Log 确认前置计划处于全部 `[x]` 状态。
2. **找位置**：读本文件 `Progress Log`：
   - 找出所有 `[>]` 行和第一个 `[ ]` 行。如果存在 `[>]` 行（上次执行中途退出），优先处理最早的 `[>]` 步骤；只有没有 `[>]` 时才开始第一个 `[ ]`。
   - `[x]` 与 `[SKIP]` 行**一律跳过，绝不重跑、绝不重做提交**（重复执行会破坏工作区或产生重复测试注册）。
3. **核对现场**（对目标步骤）：
   - 运行 `git status --porcelain=v1` 与 `git log --oneline -15`：
     - 若 `git log` 已有该步骤特征提交且工作区属于该步的文件已提交干净、Exit criteria 满足，说明上次在更新 Progress Log 前中断：验证测试通过后直接把该步改为 `[x]` 并填提交 SHA，跳到下一步。
     - 若改动未提交或不完整，对照该步 `Tasks` 与 `Exit criteria` **逐项检查哪些已做、哪些没做**：已写测试先跑一遍看红绿状态，只补未完成项，不整文件重写已正确完成的部分（尤其不得覆盖用户同时留下的未提交改动）。确认目标文件若与上次遗留的用户无关临时冲突冲突，先保护性排查。
   - 若存在暂存区已有内容（`git diff --cached --name-only` 非空）且来源无法明确归属本步骤，停下向用户说明清单，**不擅自 unstage 或 commit 用户暂存内容**（除非明确是本步骤 `[>]` 上次未完成的精确提交清单）。
4. **读 Review Log 的偏差记录**：查看 Review Log 最近几条，确认是否有步骤被拆成 `Axxa`、文件改名或设计决策修订（Review Log 与 Progress Log Notes 是后续步骤微调的备忘录）。
5. **继续单步闭环**：从该步当前未完成的第一条 Task 继续；按 `Verification` 跑自动化与必要手测；过 Exit criteria 后用该步精确文件清单做 direct local commit；最后把 Progress Log 该行改为 `[x]` 并填 commit 短 SHA（`[x]`，Notes 写提交短 SHA 与任何实测偏差）。一个步骤没有完成时绝不跳到下一个 `[ ]` 开始写码。
