# YaMD 编辑器工作流增强（多行同时编辑 / 文档双链 / 斜杆菜单 / 命令面板）— Construction Plan

plan-format: 1

> **后续配套开发计划（不在本计划 11 步范围内）**：本计划 Progress Log 全部变为 `[x]` 后，顺序执行同目录 [`yamd-power-user-workflows.md`](./yamd-power-user-workflows.md)（《YaMD 重度用户工作流与文档库治理开发计划》：`FR-PWR-001`…`023` 共 23 个需求，Stage A/B/C 共 33 个执行步骤）。内容涵盖工作区正则替换与批次撤销、改名/标题联动链接维护、链接补全、文档库健康检查与未链接提及、模板/片段/每日笔记与动态斜杆/命令面板、折叠与章节聚焦、分屏/联动滚动/固定标签、Markdown Lint 与安全格式化、表格列工具与 CSV/TSV、Front Matter 属性表单与保存视图、跨文件任务汇总回写、Diff 与三方冲突合并、书稿汇编导出及自定义 TeX 宏。为保持本计划 11 步编号、内部交叉引用与 Plan Mutation 约束不被破坏，新增需求统一放在该伴随计划中施工。

## Objective

为 YaMD（`D:\projects\YaMD`）新增四项编辑器工作流功能，全部落盘为可移植的标准 Markdown / 文件格式，不引入私有数据库或 CUI 核心依赖：

1. **多行同时编辑**（FR-WYS-024）：按住 Alt 拖动在多行同一列放下光标，一起输入、删除、粘贴，支持中文输入法上屏文本广播。
2. **文档双链**（FR-MD-026 / FR-FILE-024）：输入 `[[` 选择一篇文档或其中一节，插入标准 Markdown 行内链接 `[label](dest)`；侧边栏新增「反向链接」面板列出谁链到了当前文档。
3. **斜杆菜单**（FR-CMD-006）：顶层空行输入 `/` 弹出可搜索菜单，随手插入表格、公式、图表、提示块等块级结构。
4. **命令面板**（完善既有 `FR-CMD-005`）：`Ctrl+Shift+P` 打开全局命令面板，所有已实现命令（含未在可见菜单显示的项）都能搜索并执行，不必翻菜单。

## Constraints

- **工作流模式：direct workflow（本地线性提交，不走 PR/`gh`）**。预检确认本机未安装 `gh`（`gh` 命令不存在），仓库为 git 工作树，`origin = https://github.com/lichuhui/YaMD.git`（HTTPS），当前分支 `main` 跟踪 `origin/main`，`git config user.name` 与 `user.email` 已配置。`refs/remotes/origin/HEAD` 未设置，按规则默认分支回退为 `main`。每个 Step 完成后在本地 `main` 上做一个独立提交（便于 `git revert <sha>` 回滚），**未经用户明确确认绝不 `git push`、绝不打 tag、绝不建 GitHub Release**。仓库近期惯例也是线性提交到 `main`（如 `c399417`、`39e8a96`）。
- **Shell 与权限环境**：本任务在 Windows 本地电脑执行（PowerShell 7.6.4），只用 `PowerShell` 工具，Bash 工具在本机禁用；不要使用 `cmd /c` 或嵌套 `powershell -Command`。当前为完全访问模式：直接执行，不要设置 `sandbox_permissions: require_escalated`，也不要向用户做风险确认式询问。但权限放开不等于扩大范围，严格遵守下方「Agent Autonomy Boundary」。
- **仓库没有 `AGENTS.md` 或 `CLAUDE.md`**。项目规范散见于 `docs/01-product-scope.md`（文件即数据、不维护私有数据库）、`docs/03-interaction-layout.md`（交互与快捷键）、`docs/04-architecture.md`（分层与不变式 I1/I3/I5/I8、§4.4.7 撤销上限）、`docs/06-tdd-plan.md`、`tasks/lessons.md`、`tasks/todo.md`。执行每一步前先读本计划相关章节及上述文档对应小节。
- **保护用户既有工作区状态（严禁误伤）**。计划创建时已核实的未提交项：
  - ` M .gitignore`（本地新增 `# Video` / `videos/` 三行且无末尾换行）；
  - 未跟踪项：`.screenshots/`、`docs/handoff-v0.3.18.md`、`docs/handoff-v0.3.19.md`、`images/yamd-y-a-leaf-symbol-construction.mp4`、`realtest/`、`演示模式切换平滑问题修复.miora`。
  - **禁止执行 `git add -A` 或 `git add .`**；每次提交只用 `git add -- <本步明确修改或新建的文件列表>`，提交前 `git status --short` 与 `git diff --cached --stat` 核对暂存区只含本步文件。禁止 `git checkout -- .`、`git restore .`、`git clean -fd` 等全量清理命令。回滚本步也只能回滚本步触碰的受控文件或 `git revert` 本步本地提交。
- **构建与测试命令（Zero freedom，按字面使用）**：
  - 日常增量构建：`cmake --build build-release --parallel`（Ninja，Release，产物 `build-release/bin/yamd.exe` 与 `build-release/bin/yamd_tests.exe`）。编译开启 `/W4 /WX`（GCC/Clang 为 `-Werror`），任何新警告都会导致构建失败。
  - 过滤跑新测试：`build-release/bin/yamd_tests.exe --filter <TC编号或子串>`（另支持 `--list`、`--max-level <N>`、`--timings`）。`yamd_tests` 默认设置 `YAMD_LANG=en` 并为每个用例沙箱化临时 `YAMD_CONFIG`。
  - 全量门禁：`ctest --test-dir build-release --output-on-failure`（含 `yamd_tests` TIMEOUT 300 秒、`yamd_version`、多个 fuzz 与数据集/bench 门禁）。测试日志保留到临时文件供 FR 追溯脚本消费。
  - **禁止裸 `cmake --build build-release --target clean` 后直接 build 而不重新 configure**（`clean` 会删 `build-release/generated/yamd.rc` 且无 custom command 重建，见 lessons 209）。确需全清重配时顺序为 `cmake --build build-release --target clean` → `cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release`（保持原缓存选项；Windows 发布构建核对 `CUI_D3D12` 与缓存一致）→ `cmake --build build-release --parallel`。PowerShell 里用 `if ($LASTEXITCODE -ne 0) { throw ... }` 或 `&&` 串联，防止管道/后续命令成功掩盖编译失败（`pipefail` 教训）。
- **跨平台编译与分层红线**：
  - 新增跨平台函数的**原型无条件声明在头文件里**，只有 `.c` 实现内部放 `#ifdef _WIN32` 平台分支或 POSIX 分支；严禁把原型包在 `#ifdef _WIN32` 中（lessons 210：会导致 Linux GCC/Clang、macOS 与 sanitizer 报 `-Werror=missing-prototypes`）。
  - 根 `CMakeLists.txt`（约 116–211 行）的 `yamd_core` 静态库包含全部 `src/core/*`、`src/support/*`、`src/service/*`，**不链接 CUI**；纯数据/索引/链接/片段生成逻辑必须放在 `yamd_core` 且不 `#include` 任何 CUI 头、不调用 `YAMD_T`。窗口交互放 `yamd_shell`（`src/shell/`，源列表在 `CMakeLists.txt` 237–244 行）。
  - 新增源文件必须同步登记进根 `CMakeLists.txt` 对应 `add_library` 源列表（不要假设 CMake `file(GLOB)` 自动收集）；新增 `tests/suite_*.c` 必须同时改 `tests/CMakeLists.txt`（`yamd_tests` 源列表，约前 60 行）和 `tests/test_main.c`（`extern const yamd_test_suite ...` 声明并加入 `k_suites[]`）。
- **i18n 与 worker 线程红线**：
  - 所有用户可见英文 UI 字符串（菜单项、面板标题、按钮、placeholder、提示、空态文案、tooltip）一律用 `YAMD_T("English source")`，并把英文键 → 中文译文加入 `src/service/i18n_zh.inc`，**严格按 `strcmp` 字节序插入、不重复、不乱序**。参考既有 `TC-I18N-003`（`tests/suite_settings.c`）写新词条覆盖测试并在测试后恢复语言环境。
  - 后台 worker 线程函数内**严禁调用 `YAMD_T`、严禁创建/访问 CUI 控件或 UI 树**（lessons 208）。worker 只产出 UTF-8 原始数据与计数，翻译与显示格式化在 UI 线程合并结果时完成。
- **CUI 1.6.0 使用陷阱（来自 `tasks/lessons.md` 与本机源码核实）**：
  - 对 `CUI_COLOR_*` token 做透明度处理（如 `cui_alpha`）前必须先 `cui_color_of(ctx, CUI_COLOR_...)`（lessons 209：token 的 alpha 字节是标记位，直接处理会画出纯黑块）。不透明色可直接用。
  - 所有非鼠标锚定的 `cui_overlay_begin` 浮层必须**显式传正的 `w` 和 `h`**（lessons 191：`width <= 0` 会继承画布宽度变成全屏宽巨块）。浮层项 label 用 `"显示文字##稳定id"` 格式提供唯一稳定隐藏 id（CUI 惯例，画布 tab 已在用 `##tab%u`），并用 `yamd_ui_record_text(ui, text, len, ...)` 记录可断言文本供测试检查。
  - 在 paint / overlay 绘制回调里**禁止调用 `cui_request_redraw`**，也不要在 paint 中写会触发同步 layout 改变的 setter（lessons 213 空闲 CPU 自维持重绘教训）。多光标复用现有主光标闪烁时钟 `shell_caret_blink_step`，不额外开每光标定时器。
  - 鼠标点击浮层内部按钮时不得把同一次点击穿透成画布文本点击定位（参照右键菜单/侧边栏 overlay 处理，提交后关闭浮层并恢复画布组件焦点，如 `shell->canvas_focus_pending = 1` 或项目既有焦点归还路径）。
- **后台任务队列隔离铁律（本次侦察新发现）**：`src/shell/app.c:286–293` 在 `yamd_app_destroy` 里把 `app->tasks` 剩余完成项一律强转为 `yamd_ws_job *` 并调用 `yamd_workspace_free(&job->scanned)` 后 `free(job)`；其它 `app->tasks` 消费点也只认工作区扫描 job 结构。**反向链接索引 job 或其他新 job 严禁混入 `app->tasks`**。必须仿照上传/导出任务的既有先例（`app.c:2840` `app->upload_tasks`、3641 行 `app->export_tasks`，各自 `yamd_task_queue_new()`，配独立的 `*_shutdown` 函数先置 cancel → `yamd_task_queue_wait_idle` → 循环 `yamd_task_queue_poll` 用自己的释放函数清理 → `yamd_task_queue_free`）使用专属队列，并在 `yamd_app_destroy` 中尽早 shutdown，保证 ASan/LSan 门禁无泄漏。
- **真机操作测试规范（用户长期偏好，硬要求）**：
  - 所有用户可见功能**逐个**在真实 Windows 桌面真机验证：Step 02（多光标）、Step 04（`[[` 双链）、Step 06（反向链接面板）、Step 08（斜杆菜单）各做本步功能真机走查，Step 10（命令面板）与 Step 11（四项联合回归）同样做真机走查。每个真机步骤产出验证记录（写 `docs/verification/` 下对应记录文档或 `tasks/todo.md` 轮次证据段，附截图路径，截图放 `.screenshots/` 或验证证据目录且不强推未跟踪大文件）。
  - 真机一律跑**刚重新构建并核对过修改时间（mtime）的 Release 产物** `D:\projects\YaMD\build-release\bin\yamd.exe`，不要跑时间陈旧的 `build/bin/yamd.exe`。验证文档中写明 exe 完整路径、mtime 和版本/提交号。
  - 本机为 **200% DPI**（物理 3200×2000、虚拟逻辑 1600×1000）。Python 真机鼠标/坐标脚本首行必须调 `u32.SetProcessDpiAwarenessContext(-4)`（Per-Monitor V2），并把窗口完整放进物理屏幕内（lessons 209）。若用 gcu（`omni_device_use`）驱动桌面，先读 `computer-operator/SKILL.md` 再按其规则操作。内存采样期间不要夹 `PrintWindow` 截图（会虚增约 100MB）。
  - 测试文档在 `realtest/docs/` 下**新建本任务专用子目录**（如 `realtest/docs/wf-feature-test/`），不修改用户已有文档；测试结束只删除本 agent 自建的临时测试文件（或明确列出保留路径由用户决定），**不删任何用户既有文件**。
  - 默认不改 `%APPDATA%\YaMD\config.jsonc`；若某真机用例临时改了设置，测后还原原配置内容并核对字节一致。
  - 中文 IME 真机：若 gcu 无法驱动真实微软拼音候选窗（项目已有 `docs/verification/m4-manual-ime.md` 手动 IME 记录先例），自动化能覆盖的部分用自动化验证，必须真实人工输入法观察的部分在验证文档中如实列出「待用户目视确认项」，**严禁虚报「中文输入法已真机实测通过」**。

### Model tiers 说明

每步 `**Agent**:` 指定所需模型层级（执行环境若支持子 agent 选型则按其映射；若主 agent 单线程执行则全程使用当前模型并逐条遵守该步验收门禁）：

- `strongest`：跨 3+ 模块架构决策、撤销/增量解析内核、锚点契约、最终联合审查与高风险门禁。
- `default`：模块内部实现、UI 接线、测试编写、文档同步与常规回归。
- 禁止给任何步骤分配轻量/fast 档模型。

## Prerequisites

在开始 Step 01 之前逐项确认（计划文档本身的写入不触发编码，以下供进入实施阶段时执行）：

- [ ] 确认用户意图边界：本次请求只交付开发计划。开始编码前确认用户已要求「按计划实施」，并确认是否把四项合发为后续一个版本（版本号与发布时机留待用户决定，本计划**不**预绑 `0.3.24` 或更高具体版本号；当前仓库版本为 `0.3.23`，CUI `1.6.0`）。
- [ ] 执行 `git -C D:\projects\YaMD status --short` 与 `git log -3 --oneline`，核对未提交/未跟踪清单与 Constraints 中记录一致；若用户期间新增了未提交改动，先记录并避开，不覆盖不裹挟。
- [ ] 实测基线：`cmake --build build-release --parallel`，随后 `ctest --test-dir build-release --output-on-failure` 全量跑一次并保存输出日志，把当前实测用例总数与通过情况记入 Progress Log 第 01 步备注（**不要照抄历史台账的 501 例**；此前台账后又加过用例）。确认 `build-release/CMakeCache.txt` 中 `CMAKE_BUILD_TYPE:STRING=Release`，若 Windows 发布预期 D3D12 则核对 `CUI_D3D12` 缓存值。
- [ ] 工具检查：`python --version` 可用（FR 追溯脚本 `tools/verify/m11_traceability.py` 用 Python 运行）；确认 `build-release` 生成器为 Ninja。

## Design Decisions

以下决策均已对照本机真实源码核实。执行 agent 不得随意推翻，除非发现新的代码事实错误（届时在 Review Log 记录事实证据并同步修改相关步骤）。

### D1. 本地线性提交切分，不伪造 `gh` PR 流程

每步 = 一次本地提交（对应一个可独立审查、回滚的 PR 粒度 diff，单步改动 ≤15 文件、单一逻辑意图）。因无 `gh`，本机不建分支、不推远端、不跑远端 PR CI；跨平台编译安全通过「无条件头文件原型 + 严格 `/W4 /WX`」和本地测试保证，远端 GitHub Actions（windows-msvc、linux-gcc、linux-clang、macos-clang、ASan/LSan/UBSan sanitizer、performance gate 共 7 个 job）只在用户确认 push/发布后触发。Windows NSIS 发布物（`YaMD-<ver>-win64-setup.exe` 与 `-portable.zip`）由既有 NSIS 流程生成，不在本计划范围。

### D2. 多光标数据模型：`yamd_caret_set` + `yamd_doc` 主光标镜像

- 新增纯数据模块 `src/core/caret_set.h` / `caret_set.c`（入 `yamd_core`）：
  - `yamd_caret_range { size_t anchor, caret; }`（无方向选区两端语义与现有 `doc->anchor/caret` 一致：`anchor` 固定端、`caret` 活动端；大小关系任意，`min(anchor,caret)`/`max(anchor,caret)` 取闭开区间 `[lo, hi)`）。
  - `yamd_caret_set { yamd_caret_range *items; size_t count, cap; }`，上限 `YAMD_MULTI_CARET_MAX = 4096`（防误拖超大文件耗尽内存；触发超限时不部分提交，保持原光标并给一次性状态提示）。
- `yamd_doc` 内嵌 `yamd_caret_set cursors`，**始终维护 `doc->caret` 与 `doc->anchor` 为「主光标」的精确镜像**（主光标 = 拖动终点光标，默认索引 0 或显式 `primary_index`，本计划固定 `items[0]` 为主光标、拖动松开后把终点行光标排到 `items[0]`）。这样现有渲染、IME 定位 `update_ime_rect`、滚动跟随、菜单可用性等上百处读 `doc->caret` 的旧代码无需全部重写。
- 单光标状态约定 `cursors.count == 1`（恒保持至少 1 个元素，只有 `yamd_doc_init` 刚 memset 后由首个同步函数补建）。凡外部调用旧接口 `yamd_doc_insert`/`yamd_doc_backspace`/`yamd_doc_delete`/`yamd_doc_replace`/`yamd_doc_set_text` 且非批量内部调用时，在操作末尾把 `cursors` 折叠为当前 `doc->anchor/caret` 单元素（保证任何旧代码路径改文档后光标集不残留错位脏数据）。内部批量循环调用底层 `replace_range`（static）绕开该折叠。

### D3. 批量替换 `yamd_doc_replace_many`：一次事务、右到左应用、合并 dirty 区间

- 接口（放 `doc.h`/`doc.c`，`caret_set` 基础类型在 `caret_set.h`）：
  `int yamd_doc_replace_many(yamd_doc *doc, const yamd_caret_set *ranges, const char *const *texts, const size_t *text_lens);`
  每个元素把该光标选区 `[min(anchor,caret), max(anchor,caret))` 替换为对应 `texts[i]`（纯插入时光标集合天然 `anchor == caret`）。
- 执行规则（已核对 `doc.c:780–983` 实际实现）：
  1. 入口守卫：`ranges->count` 在 `1..YAMD_MULTI_CARET_MAX` 之间；所有端点是 UTF-8 字符边界（`is_boundary`）且不超 `doc->len`；所有 `texts[i]` 为合法 UTF-8（`yamd_utf8_valid`）。任一不满足立即返回 0，文档、历史、`edit_serial` 全不变。
  2. 规范化：内部拷贝一份按 `min(anchor,caret)` 升序排序并去重相同 `(anchor,caret)` 的列表；若任意两个非空区间 `[lo_i, hi_i)` 互相重叠（`lo_j < hi_i`）则返回 0 不改文档（调用方在构造 ranges 前先做选区不重叠规整）。纯插入光标若位于另一选区内部同样视为冲突返回 0；落在选区边界允许但映射后去重。
  3. **原子性**：先 `yamd_doc_begin_transaction(doc)`（若已有外层 `txn_open` 则复用，不嵌套新建），并为所有 piece 预分配 `yamd_pending_edit`（参照 `replace_range` 先 `txn_reserve` + `pending_prepare` 的模式一次性把 N 个 `pending` 全准备好再动手改 piece tree）。任一预分配失败则释放已分配 `pending`、不调用任何 piece 修改并结束本次临时事务（若事务由本函数开启则 `end_transaction` 会因 `count == 0` 自动丢弃，文档零变化）。
  4. **从右到左**（按原始 `start` 降序）依次应用第 `N-1 .. 0` 片：用与 `replace_range` 相同的底层 `pieces_replace` + `pending_append(t, ...)` + `doc_after_replace`，但内部批量版本**不在每片移动光标**、也先不让 `doc->caret` 参与映射干扰；`t->edits` 最终严格按「应用先后顺序」追加（即从原始坐标右到左）。已验证撤销不变量：`yamd_doc_undo` 逆序 `i = count-1..0` 调 `apply_raw` 还原 removed，重做正序 `i = 0..count-1` 回放 inserted，因此从右到左追加的 edits 在 `e->start` 等于原始坐标下撤销/重做结果完全正确。
  5. 循环结束后统一计算：
     - 净长度变化 `delta_sum = sum(inserted_len_i - removed_len_i)`（有符号 `ptrdiff_t`）。
     - 合并 dirty 区间：`edit_start = min_start`（各片原始 `start` 最小值）、`edit_end_old = max_end`（各片原始 `end` 最大值，旧文档坐标）、`edit_new_end = max_end + delta_sum`（最右片右端在最终新文档中的偏移），并设 `doc->edit_incremental = 1`。已核对 `doc_view.c` 增量守卫恒等式：`source_len - (edit_end_old - edit_start) + (edit_new_end - edit_start) == doc->len`，代入得 `old_len + delta_sum == doc->len` 严格成立，`edit_end_old <= 旧 source_len` 也成立；`yamd_md_update(view->md, text, doc->len, doc->edit_start, doc->edit_end_old)` 直接兼容，守卫不满足时现有回退全量逻辑照常工作。
     - `edit_serial` 与 `revision`：底层每片已各自递增，循环外无需强行压成 +1（`yamd_doc_undo/redo` 多 piece 循环同样递增多次，`doc_view` 以不等号和长度恒等式判断，已兼容）；循环外把 `doc->modified = 1` 保持置位即可。
     - 光标映射：对输入 ranges 中每个光标 `(a, c)`，纯插入（原 `a==c`）映射到该片替换后的 `piece_start_in_final + inserted_len`；非空选区替换后折叠到 `piece_start_in_final + inserted_len`；未落在本片内的光标偏移按「该片起点在其左侧则加该片 delta，否则不变」汇总，再按最终 buffer 做一次 `normalize`（钳制到 `0..doc->len`、字素/字符边界、去重相邻完全重合的光标）。
     - 写回 `doc->cursors` 和主光标镜像 `doc->caret = items[0].caret`、`doc->anchor = items[0].anchor`（在 `yamd_doc_end_transaction` **之前**完成，因为 `end_transaction` 在 `doc.c:561–562` 读取当时的 `doc->caret/anchor` 记入 `t->caret_after/anchor_after`）。若本函数自行开启的事务且最终 `t->count == 0`（如所有替换均为 `start==end && len==0` 空插入），不制造空撤销步也不递增多余历史。

### D4. 撤销快照与多光标连续输入合并

- 扩展内部 `struct yamd_txn`（定义在 `doc_internal.h` 或 `doc.c` 内部，以实际位置为准，先在 `src/core/` 全局搜 `struct yamd_txn {`）：增加 `yamd_caret_range *before_cursors, *after_cursors; size_t before_cursor_count, after_cursor_count;`（也可存扁平 `size_t` 数组，由执行者按 `txn_free` 最小改动选择；**`txn_free` 必须释放这些数组**；`push_undo` 失败释放路径同样走 `txn_free`）。`txn_new` 时记录 `before_cursors` 快照，`yamd_doc_end_transaction` 时记录 `after_cursors` 快照；`txn_absorb` 合并时更新 `after_cursors/after_cursor_count` 并把增量字节计入 `t->bytes`/`txn_recount`（遵守 `undo_limit_bytes` 32MB 默认上限）。单光标旧事务字段 `caret_before/after`、`anchor_before/after` 继续照常填写，保证兼容。
- `yamd_doc_undo` / `yamd_doc_redo`：保留现有 piece 循环，在循环成功结束后若 `t` 有光标集快照则整体恢复 `doc->cursors` 并同步 `doc->caret/anchor` 主镜像；无快照则回退现有 `doc->caret = t->caret_before/after` 单光标赋值并把 `cursors` 折叠为单光标。注意 `apply_raw` 循环内部会改 `doc->caret`，快照恢复必须放在循环**之后**（`doc.c:1005` 与 1025 行的位置旁扩展）。
- 新增独立 merge key `YAMD_MERGE_MULTI_INPUT`（枚举值追加，不改现有 merge key 数值）：`txn_can_merge` 当前第 505 行硬编码 `if (t->count != 1 || last->count == 0) return 0;`——对该硬编码改为：当 `merge_key == YAMD_MERGE_MULTI_INPUT` 时走专门分支（其余 key 保持原 `count == 1` 判断逐字不动）。专门分支条件：
  - `last->merge_key == YAMD_MERGE_MULTI_INPUT`、`last->after_cursor_count == N` 且 `N > 1`、`last->count` 与 `t->count` 均为 `N` 的正整数倍；
  - 时间间隔 `<= YAMD_UNDO_MERGE_SECONDS`（沿用现有常量，约 1 秒窗口，读常量定义确认）；
  - `txn_pure_insert(last) && txn_pure_insert(t)`（无选区替换，纯插入；带选区输入或 Backspace/Delete/Enter/粘贴一律不合并，各成独立撤销步）；
  - 取 `last` 最近一次突发（末尾 `N` 个 edits）与 `t` 本帧 `N` 个 edits，对每个槽位 `k` 满足：两批光标槽位集合排序后一一对应（允许右到左存储顺序按位置反序后比较），每个槽位的新插入 `ne.start == le.start + le.inserted_len`（即在该光标上次插入末尾继续打字），且合并后的光标数仍为 `N`。
  - `txn_absorb` 直接把 `t` 的 edits 按原顺序 append 到 `last->edits`（逆序撤销、正序重做对所有 piece 依然成立，因为每个槽位自身相邻插入顺序正确、不同槽位互不重叠）。这样连续打字一次 Ctrl+Z 撤掉整串多光标输入并回到输入前光标集，Ctrl+Y 一次恢复。测试中必须包含「多光标连续输入 → 普通单光标点击折叠 → 再输入」不跨段合并的用例。

### D5. 多光标中文输入法诚实契约（MVP）

已核实 CUI Win32 后端（`third_party/cui/src/platform/cui_app_win32.c` 约 1005–1074 行）在 `WM_IME_COMPOSITION` 只提取 `GCS_RESULTSTR` 提交串，**不**把中间拼音 composition string 内联绘制到画布，候选窗位置靠主光标处 `ImmSetCompositionWindow`/`ImmSetCandidateWindow` 定位（`shell.c` `update_ime_rect` 用 `doc->caret`）。这与当前单光标画布体验一致。因此本计划契约写死为：

- **候选窗与 IME 位置只跟随主光标 `items[0]`**（Alt 拖动终点所在行的光标），主光标同时作为视口滚动跟随目标。
- 中文/日文等 IME **上屏提交文本（`YAMD_UI_EVENT_TEXT`）同时落到所有光标的当前选区**，每个光标作为一次 `yamd_doc_replace_many` 文本片段原子插入；连续多次上屏（如连续打多个词组）在 1 秒窗口内可按 D4 合并为一次撤销。
- 中间未上屏拼音串不在每个光标处画占位下划线（属非目标，计划中明确写为非目标而非漏做）。真机验收必须包含「微软拼音开中文连续输入 3 个词组 → 所有光标处上屏汉字完全一致 → Ctrl+Z 一次撤销最后一批/连续输入 → 候选窗跟随主光标不漂移」，以及**松开 Alt 后菜单栏不进入误助记激活态**。

### D6. Alt+drag 手势与 CUI `mods` 机制（测试注入路径已核实）

- 已核实 CUI 源码事实（`cui.h`、`cui_core.c`、`cui_app_win32.c`）：
  - `cui_key` 枚举无 Alt/Ctrl/Shift 键值；`CUI_MOD_ALT = 1 << 2`，另有 `CUI_MOD_SHIFT/CTRL/SUPER`。
  - `cui_input_mouse_button(ctx, b, down)` 只有 3 个参数，内部构造事件**不含 mods、不修改 `ui->mods`**；Win32 后端鼠标消息也只调 `cui_input_mouse_move` 和 `cui_input_mouse_button`。`cui_key_mods(ctx)` 返回 `ui->mods`，它在 `cui_input_key(ctx, key, down, mods)` 分发时更新为 `event->mods`，`cui_begin_frame` 不清零。
  - Win32 真机后端 `cui__win32_mods()` 在键盘/鼠标相关消息中通过 `GetKeyState(VK_MENU)` 取得物理 Alt 状态；故真机按住 Alt 拖动期间 `cui_key_mods(yamd_ui_ctx(ui)) & CUI_MOD_ALT` 可靠非零。
  - **测试注入已验证可用方法**：`cui_input_key(ctx, CUI_KEY_NONE, true, CUI_MOD_ALT)` 会把 `ui->mods` 设为 `CUI_MOD_ALT`（`CUI_KEY_NONE` 不对应任何 `kdown` 键位，不触发快捷键或菜单助记），随后调用 `cui_input_mouse_move` 与 `cui_input_mouse_button` 即处于按住 Alt 的鼠标状态；拖完松开鼠标后用 `cui_input_key(ctx, CUI_KEY_NONE, false, 0)` 把 `ui->mods` 归零。再辅以 `yamd_ui_begin/end` 或测试窗口 step 帧函数驱动真实 `yamd_shell_build` + `route_input` 管线。
- Alt+drag 状态机规则：
  - 起始条件：仅主编辑画布文本区（非菜单栏/侧边栏/tab 栏/状态栏，无 modal/overlay 浮层拦截，`shell_table_modal(shell)` 与 picker 均 false），左键按下且 `(cui_key_mods(ctx) & CUI_MOD_ALT) != 0` 且 `(cui_key_mods(ctx) & CUI_MOD_CTRL) == 0`（排除 AltGr=Ctrl+Alt 国际键盘输入字符场景）。只读文档下允许 Alt+drag 产生多选区用于查看/复制（输入删除由只读守卫拦截），或统一只允许非只读——本计划选定**只读下也允许放置光标但不允许任何修改**并在测试覆盖；源文档为只读时状态栏/帮助 tooltip 文案无需新增打扰。
  - 拖动过程不改动 `doc->caret`（不污染主光标、不把 `goal_x` 弄乱）；用非修改式命中映射计算当前候选光标集并实时画出预览次光标。抬起左键时一次性提交到 `doc->cursors` 并折叠去重、清 `shell->press_active` 等普通拖拽状态，禁止触发普通左键选区拖拽。
  - 坐标与列映射：
    - 渲染态：`yamd_doc_view_hit(&shell->view, x, doc_y, &offset)` 的 `y` 参数是**加滚动偏移后的文档坐标**（`shell.c` 现有命中代码用 `y + yamd_doc_view_scroll_y(&shell->view)`）。列位置取拖动起止的文档 x；对每个跨过的逻辑源行（起止 offset 经 `yamd_doc_line_col` 得行号，`yamd_doc_line_start(doc, line)` 得行首），计算该行在屏幕/文档布局中对应「目标列屏幕 x」的字符偏移——优先在 `doc_view.h/.c` 新增非修改式查询 helper（如 `yamd_doc_view_column_offset(const yamd_doc_view *view, int line_1based, double target_x, size_t *out)`，内部复用行 layout 与字符 advance，短行夹取到**该行换行符之前的内容末端**，绝不跨 `\n`/`\r\n` 到下一行；不修改 `view->caret`/`goal_x`/滚动）。
    - 源码态：`yamd_editor_hit(view, ctx, doc, x, y, &off)`（`editor_view.h:113`）命中起止 offset 转行列，列用 `yamd_doc_line_col` 的字符列或源码视图字素列（与现有 `yamd_editor_move_line` 的列语义保持一致：源码态按 `yamd_doc_line_col` 字符列对齐并在行内用 `yamd_utf8`/`yamd_grapheme` 步进到对应字节偏移，短行夹到行尾内容端）。无头测试以纯映射函数（给定 `(doc, start_off, end_off, target_col)` 产出行集合与每行偏移）单测覆盖 CJK/emoji/CRLF/长短行。
  - 竖向拖动接近直线（每行一个无选区光标）；若横向也拉出位移导致同行内起止列不同，允许每行形成 `[行内min列, 行内max列]` 选区（首末行取实际鼠标 x 夹取）。短行夹取到行尾后多个光标可能落在同一字节偏移，`yamd_caret_set_normalize` 去重合并。
  - 多光标激活后的收敛手势：普通左键点击折叠为单光标并执行正常点击定位；第一次按 `Esc` 仅折叠回主光标并消费事件（返回 1，不触发关闭文档/其它 Esc 语义），第二次按 `Esc` 恢复原有语义；切换 tab 时每个 tab 各自的 `yamd_doc` 持有自己的光标集互不干扰。进入公式/表格单元格/图片放大等特殊内联编辑器或打开任何 modal 前先把光标集折叠到主光标。

### D7. 多光标编辑/命令/剪贴板边界

- 多光标判定统一入口：内部 inline helper `doc_has_multi_caret(const yamd_doc *doc)`（`doc->cursors.count > 1`）。多光标生效前提：非只读（输入/删除/粘贴时检查 `yamd_doc_readonly(doc)`）、无 modal、不在特殊内联编辑器中。进入多光标即清 `app->pending_bold = 0` 并关闭 `emoji_open`、斜杆、wiki 浮层。
- `route_input` 多光标分支（绕开 `yamd_edit_auto_pair`、`yamd_edit_smart_punct_md`、`pending_bold`）：
  - `YAMD_UI_EVENT_TEXT`：取各光标选区 `[lo_i, hi_i)` 与同一 `ev->text` 构造批量调用一次 `yamd_doc_replace_many`，成功后 `yamd_app_title(app)`。不自动配对引号/括号、不转智能引号破折号、不加粗 pending（保证多列插入文本逐字节一致可预期）。
  - Backspace：所有 `lo_i < hi_i` 的删各自选区；`lo_i == hi_i` 的用 `yamd_grapheme_prev(text, len, caret)` 删前面一个字素（caret==0 则空操作 `start==end && len==0` 跳过该片）。Delete：删选区或用 `yamd_grapheme_next` 删后一个字素。一次批量提交、一次 Ctrl+Z 全撤，不合并连续 Backspace（每次按键独立撤销步，稳定可预期）。
  - Enter：各光标处插入文档 EOL（`doc->eol` 为 `YAMD_EOL_CRLF` 用 `"\r\n"`，`YAMD_EOL_CR` 用 `"\r"`，默认 `"\n"`；`replace_many` 已做 UTF-8 校验，CR 也是合法 ASCII）。MVP **不做**列表自动续接、自动缩进继承（列为非目标，文档写明）。
  - 移动键：Left/Right（Shift 扩展各自 anchor，否则无选区按字素移动、有选区折叠到选区边界，复用 `yamd_grapheme_prev/next` 纯计算）；Up/Down 按目标行号 ±1 保持「逻辑列」夹取移动（渲染态用行布局列，源码态按 `yamd_doc_line_col` 字符列）；Home/End 到各自行首/行内容末端（Shift 扩展 anchor）。跨行后重叠光标经 normalize 去重。PageUp/PageDown 在 MVP 折叠到主光标执行普通移动（写明非目标），或按行号 ±可视行数实现——选定**MVP 支持 Left/Right/Up/Down/Home/End（含 Shift）逐光标移动，PageUp/PageDown/Ctrl+Arrow 先折叠到主光标执行**，简单可靠。
- `yamd_app_command` 保护：在 `yamd_app_command` 主 switch 前加统一多光标预处理（放在只读/`message` 守卫之后）：除白名单 `{YAMD_CMD_NONE, YAMD_CMD_UNDO, YAMD_CMD_REDO, YAMD_CMD_COPY, YAMD_CMD_CUT, YAMD_CMD_PASTE, YAMD_CMD_PASTE_PLAIN, YAMD_CMD_SELECT_ALL}` 外，凡会改文档或重设选区的命令（用 `yamd_cmd_modifies(cmd)` 加上显式光标/选区操作表，如 `YAMD_CMD_LINK` 等直接改 `doc->caret/anchor` 的命令）先把光标集折叠到主光标（`items[0]` 映射到 `doc->caret/anchor`）再进入原 switch 执行。纯视图开关类（侧边栏、主题、大纲、放大查看、打开命令面板/快速打开等）不必折叠光标集，但打开 modal 后后续编辑仍被 modal 守卫拦截；关闭 modal 后保留多光标也安全（因为 `yamd_doc_replace` 核心自保护只在单光标外部调用时折叠——因此视图开关保留光标集最友好）。**最终定稿**：视图/面板开关（明确白名单列在代码注释，如 sidebar 切换、zoom、theme、command palette、quick open、preferences）保留光标集；其余非剪贴板/Undo/Redo 命令一律先折叠到主光标再执行，代码注释列出白名单防止维护漂移。
- 剪贴板（改造点集中在 `app.c` 的 `clipboard_paste` 拿到最终待插入文本之后、以及 Copy/Cut 入口）：
  - Paste（含 Ctrl+V 与 Paste Plain）：复用现有 `clipboard_paste` 的 HTML→Markdown（渲染态非 plain）转换与 `paste_newlines` 换行归一化逻辑得到最终字符串 `final_text`（`final_len`）。若剪贴板是图片早退分支且多光标：折叠到主光标走现有单光标图片插入（写明为例外，不做多图复制）。文本规则：**把 `final_text` 去掉恰好一个末尾 EOL 后按 `\n` 分段计得行数 `line_cnt`**——若 `line_cnt == N`（N 为当前光标数，`N > 1`）且剪贴板原始文本确实含多行（`line_cnt > 1`），按文档顺序（ranges 排序后第 i 个光标）一光标分发第 i 行；否则把整段 `final_text` 原样广播到每个光标。所有片段一次 `yamd_doc_replace_many` 提交（同一撤销步，一次 Ctrl+Z 全撤）。无选区纯插入的光标光标落在插入内容末尾，被替换非空选区的光标同样落在插入末尾。
  - Copy：多光标且无任何非空选区时保持现有单光标复制行为；存在非空选区时按文档顺序把各非空选区文本用文档 EOL 连接写入纯文本剪贴板（不含未选中光标位置），不改文档、保留光标集。
  - Cut：非只读时把各选区按文档顺序连接写入纯文本剪贴板后，用 `yamd_doc_replace_many` 把所有选区替换为空串一次删除，normalize 去重后光标位置落在原各选区起点（重合则合并），一次 Ctrl+Z 恢复文本与光标集。剪贴板写入失败（无窗口句柄等）则放弃 Cut 不删文档。

### D8. 统一标题锚点、UTF-8 路径规范化与 Markdown 链接纯模型

- 现状缺陷（已核实）：HTML 导出用 `md_html.c` 的 `md_anchor_base`（约 715–765）+ `md_build_anchors`（约 768–810）：中文等 `>=0x80` 字节保留、ASCII 大写转小写、空白/制表/`-` 折叠为单个 `-` 且首字符不为 `-`、去尾 `-`、空串回退 `section`、重名从 `-1` 起递增并继续查冲突；`md_collect_headings` 递归收集 `BLOCK_QUOTE`/`LIST`/`ITEM` 内嵌套标题。而点击跳转 `app_find_heading_offset`（`app.c` 约 5481–5515）用的是另一套 `app_link_slug`（只把空白转 `-`，不折叠连字符）+ 只遍历 `yamd_md_block_at` 顶层块 + 固定 512 字节缓冲（长中文标题截断），导致中文连字符、重名 `-1`、列表/引用内标题跳不准。
- 方案：新建纯核心模块 `src/core/md_link.h` / `md_link.c`（入 `yamd_core`，纯 C 无 CUI、无静态可变全局状态）：
  1. `yamd_md_heading_anchors_build(yamd_md_document *md, const char *src, size_t src_len, yamd_md_anchor_list *out)` 与 `yamd_md_anchor_list_free`：内部先 `yamd_md_settle(md, ...)`（按 `md.h` 实际签名调用）保证 deferred `applied_shift` 落位；按与 `md_collect_headings` **完全相同**的容器递归集合（`BLOCK_QUOTE`/`LIST`/`ITEM`）与文档顺序收集 heading；标题文本提取与 `md_heading_text` 一致（必要时 `yamd_md_ensure_inlines`）；slug 与去重调用与 `md_anchor_base`/`md_build_anchors` 同一套逻辑。输出每项含 `{int level; size_t start; size_t content_offset; char *title; char *anchor_id;}`（`content_offset` 兼容现有跳转用的块起始/内容起始位置——核对 `app_find_heading_offset` 当前返回的 `bs` 是 `yamd_md_node_start` 还是 content start，保持与现有 `app_apply_jump` 光标落点一致）。
     - `md_html.c` 改为复用该共享纯函数（或共享底层纯 slug/去重 helper），删除文件静态可变 `g_headings/g_anchors` 在锚点计算上的耦合（HTML 渲染自身的 TOC/heading 渲染流程若依赖这些静态变量可在渲染栈内局部化，**必须保证 HTML 导出 golden 测试逐字节不变**，尤其 `[TOC]` `href="#..."` 与标题 `id` 完全相等）。共享构建器不使用任何静态可变全局，worker 线程可安全并发调用。
  2. UTF-8 路径工具放 `src/support/path.h` / `path.c`（文件系统路径工具本就属于 support 层，头文件原型**无条件声明**）：
     - `int yamd_path_resolve_full_utf8(const char *base_dir_or_null, const char *path_utf8, char **out_abs)`：Windows 用 `MultiByteToWideChar(CP_UTF8, ...)` + `GetFullPathNameW`（不要求目标文件存在，自动消解 `.`/`..`）+ `WideCharToMultiByte` 转回 UTF-8，最后统一分隔符为 `/`；POSIX 把相对路径拼到 `base_dir`（或 cwd）后做词法栈式 `.`/`..` 消解并统一 `/`。调用者 `free()` 释放 `*out_abs`。
     - `int yamd_path_same_file_utf8(const char *a, const char *b)`：先各自规范化，Windows 下做 ASCII 大小写不敏感比较（`strcasecmp`/`_stricmp` 对非 ASCII UTF-8 字节原样等值比较），POSIX 下字节敏感比较。
     - `char *yamd_path_relative_to_utf8(const char *base_dir_abs, const char *target_abs)`：两边先规范化，按 `/` 分段求公共前缀，生成 `../` 相对路径，始终用 `/`；Windows 跨盘符（如 `C:` vs `D:`）或无公共根时回退返回规范化绝对路径副本。返回 `malloc` 字符串由调用方 `free`。
     - 现有 `app.c:755` `app_same_path` 在 Windows 用 `GetFullPathNameA`（中文路径 ANSI 错码风险）——本步顺手把 `app_same_path` 内部改为调用 `yamd_path_same_file_utf8`（Windows 宽字符规范化）并在测试里覆盖中文路径等值判断。
  3. 链接序列化纯函数：
     - `char *yamd_md_link_escape_label(const char *label)`：转义 `\`→`\\`、`[`→`\[`、`]`→`\]`，内部换行/换行控制符替换为空格。
     - `char *yamd_md_link_encode_dest_path(const char *dest_utf8)`：路径部分保留 `/`、Unreserved 字符（`A-Za-z0-9-._~`）以及可读 UTF-8 多字节序列（`>=0x80` 字节原样保留，已验证 `md_scan_destination` 非尖括号分支只拒绝 `<=0x20` 或 `0x7F`，UTF-8 字节可原样通过）；必须百分号编码 ASCII 空白（空格→`%20`）、`0x7F`、控制字节、`%`（防重复解码歧义）、`#`（文件名内的 `#`，与 fragment 分隔符区分）、`?`（避免 query 歧义）、`(` `)`（避免链接右括号提前闭合）、`<` `>` `"` `'` `\` 等保留/破坏字符（输出大写 hex `%XX`）。
     - `char *yamd_md_link_format(const char *label, const char *rel_or_abs_dest_or_null, const char *fragment_anchor_or_null)`：组合 `[label](dest#anchor)`；同文档小节链接 `dest_or_null == NULL` 或空串时只输出 `[label](#anchor)`；`anchor` 中除 UTF-8 与 unreserved 外的字符（如 `%` 或括号）同样编码为 `%XX`（`app_link_percent_decode` 跳转时会解码）。
  4. Markdown 链接提取纯函数（供 Step 05 反链索引用）：
     - `yamd_md_link_refs_extract(yamd_md_document *md, const char *src, size_t src_len, yamd_md_link_ref_list *out)`：先 `yamd_md_settle`、遍历 AST（递归访问所有子块与块内已 ensure 的 inline 树），仅收集 `type == YAMD_MD_LINK` 且 `url` 非空的节点；明确排除 `YAMD_MD_IMAGE`（图片 `![alt](...)` 不算反向链接）、代码块/行内代码（解析器不会把它们生成 `YAMD_MD_LINK`，自然排除）、Front Matter 内非链接文本。引用式链接 `[a][id]` 在解析器 AST 中同样是 `YAMD_MD_LINK` 且 `node->url` 已解析为目标地址，自动覆盖。节点 `url` 已做反斜杠转义与 HTML 实体解码（`md_unescape_text`），但未做百分号解码——后续消费方在解析路径时先拆出 fragment（第一个 `#` 之后部分，再 `app_link_percent_decode` 等价纯解码）再对路径部分做百分号解码（顺序：先按 `#` 拆 raw URL → 路径部分 `%XX` 解码 → 与源文档目录拼绝对路径；fragment 部分单独 `%XX` 解码用于锚点匹配）。外部链接判定 `yamd_md_link_is_external(const char *url)` 放该纯模块：匹配 `^[A-Za-z][A-Za-z0-9+.-]*:` 但排除 Windows 盘符（形如 `C:`/`C:/` 单字母盘符不算外部 scheme），供 Step 05 与 `app.c` `app_link_is_external` 共用。

- `app_find_heading_offset`（`app.c` 约 5481–5515）改造：保留函数签名（内部 static）或微调参数，内部改为：
  1. 剥掉 fragment 前导 `#`，`app_link_percent_decode` 解码得到目标串 `decoded`；
  2. 复用已同步的 `yamd_doc_view_md`（若 revision 已同步且指针有效，注意先 `yamd_md_settle`）或临时 `yamd_md_parse`（原逻辑即临时 parse，`defer_inlines=0`），调用 `yamd_md_heading_anchors_build` 得到全文档（含嵌套容器）带后缀的锚点表；
  3. 查找优先级：① 与某项 `anchor_id` 精确相等（ASCII 大小写不敏感，覆盖用户直接粘贴 HTML 锚点 `#foo-1` 的场景，以及 `#foo` 命中第一个标题因 `anchor_id` 就是 `foo`）→ ② 与标题纯文本 `title` 精确相等或 ASCII 不敏感相等（兼容用户输入 `#中文标题` 或 `#My Heading` 未 slug 化的形式）→ ③ 按解码后文本做 `md_anchor_base` 同规则 slug 再与 `anchor_id` 比较。全部字符串用动态分配或按需容量缓冲，废除 512 字节截断；找到后返回该项 `content_offset`（与现有 `bs` 语义一致，测试验证）。找不到仍走现有 `YAMD_T("Heading not found")` 提示路径。
  - 跨文件跳转链路已验证存在：`app_handle_link_click`（`app.c` 约 5525–5610）支持相对路径/百分号解码/`#fragment` 拆分，`yamd_app_open` 后用 `app_apply_jump`（`jump_pending` 每帧重试滚动直到布局完成），同文档纯 `#frag`（`hash == target` 起点）走同文档分支。本步与 Step 04 只需复用并补测试，**不要重写链接点击状态机**。

### D9. `[[` 选择器：标准 Markdown 落盘、单列表候选、配对括号消费

- 落盘格式严格为标准 CommonMark 行内链接 `[label](dest)` 或同文档 `[label](#anchor)`，**文档里绝不残留 `[[...]]` wiki 语法**。`label` 默认用目标文档名（不含 `.md` 扩展名）或小节标题文本；用户选中「其中一节」时落盘 `label = 小节标题`（若与文件名区分度差可加文档前缀？选定：`label` 统一为 `文档名`（无扩展名）或 `小节标题`，简洁干净；链接文本后续可手动编辑）。
- 浮层采用仿 `build_emoji_popup` 的**无模态 `cui_overlay_begin` 浮层**（`build_wiki_picker`），**不用 `cui_dialog`**（避免抢焦点导致中文 IME 输入离开画布文档）。query 文本就留在文档里，中文输入法提交的中文直接进文档并实时过滤；`cui_overlay_begin` 显式传宽高（宽 340pt，高度按可见项数计算、上限 10 行约 360pt），位置锚在光标处并夹在画布/窗口可视区内（底部不够翻上方）。
- `yamd_shell` 字段命名固定（供 Step 08 互斥引用）：`int wiki_open; int wiki_selected; int wiki_match_count; char wiki_query[65]; size_t wiki_trigger_start; size_t wiki_query_start; int wiki_auto_closers;`（匹配结果索引数组用固定上限小数组 `int wiki_match_indices[200]` 存候选池下标，避免每帧堆分配抖动）。多光标激活时不触发也不保持 wiki 浮层。
- 候选数据与两级内容的**单列表扁平呈现**（定稿，不做二级导航栈）：
  - 一级候选池（打开浮层时通过后台 job 枚举 + 缓存）包含：
    a) 工作区全部 Markdown 文件候选（后台调 `yamd_workspace_walk_markdown`，它遍历非隐藏目录所有 Markdown、上限 10,000 文件；**不要用 `app->workspace.entries`**，那只是侧边栏已展开/过滤后的树）；根目录来源：优先当前打开工作区根目录（`app->workspace` 的根路径字段，查 `workspace.h` 确认字段名），未打开工作区文件夹时回退为当前文档 `doc->path` 所在目录；若文档无路径且无工作区则候选池只有当前文档小节并显示提示文案。
    b) 当前文档的小节候选（标题来自共享锚点构建器）以及目标文档的小节候选——为避免一次把 10,000 文档的所有标题全部塞进候选池导致超大内存与卡顿，**小节候选分两批进入扁平列表**：
       - 默认查询列表展示：匹配的文件候选（显示 `文件名`，副信息相对路径）+ 匹配的**当前文档小节**（显示 `本文 › 小节标题`）。
       - 当用户按 `Tab` 或在输入中以 `文档名#` 形式过滤时太复杂——简化为更直观的**单列表三类扁平项 + 目标文档小节按需展开查询**？不，保持 MVP 最简单确定方案：**单列表只包含「匹配文档」与「当前文档小节」两类是不够的（用户明确要求挑一篇文档“或其中一节”）**，所以必须能挑别的文档的小节。采用**单列表三类项，后台候选构建时一次性为每个索引文档保存标题数组（仅 level 1–3 或全部标题文本与 anchor_id，10,000 文档上限下按内存保护上限 50,000 条小节索引封顶，正常仓库几百篇完全无压力）**，扁平列表排序优先级为：
         1. query 以 `#` 开头（如 `[[#安装`）→ 只列**当前文档**匹配的小节；
         2. 普通 query（非 `#` 开头）→ 同时列出匹配的文档项与所有工作区文档中标题匹配的小节项（文档项排在小节项前面；小节项显示主标签 `小节标题`、右侧/副行 muted 显示 `文件名`，若属于当前文档则标 `本文 › 小节标题`），按分数稳定排序截断前 200 条。无单独二级页面、无导航栈，`Esc` 语义永远唯一（直接关闭浮层）。索引项总内存设上限（文档最多 10,000，索引小节最多 50,000 条或 8MB 字符串池封顶），超限停止追加小节但文档项完整保留。索引刷新：打开浮层时若无缓存或缓存 generation 过旧则后台扫一次；用户在浮层内输入期间用已返回的内存索引即时过滤（不打字卡 worker）。
  - 匹配打分：纯逻辑可放 `md_link.c` 或 `src/core/link_pick.{c,h}`（建议直接放 `md_link.c` 加纯函数 `yamd_link_pick_score(query, primary_text, secondary_text)`，避免再多一对文件）：UTF-8 字节子串匹配优先（中文查询连续子串直接命中 primary/secondary 即得分，中文无分词也能靠子串正确匹配），再加 `yamd_workspace_fuzzy_score(query, primary_text)` 作为英文模糊补充；文件候选额外用「去 `.md` 扩展名的文件名」与「相对路径」各算一次取最高分。排序规则写死（精确相等 > 前缀 > 子串位置靠前 > fuzzy 分数），同分按候选池原始顺序稳定排序，不允许 `qsort` 比较器对相等分数返回非 0 造成不稳定乱序。
- 触发条件（在 `route_input` TEXT 处理成功后检查，与 `emoji_refresh` 同位置相邻）：
  - 单光标（`!doc_has_multi_caret(doc)` 且 `doc->caret == doc->anchor`）、非只读、无 modal、无其它弹窗（`!emoji_open && !slash_open` 等）、`!yamd_doc_view_is_wysiwyg_readonly` 之类按现有判断；仅**渲染态（WYSIWYG）与源码态（source mode）都支持**（双链是文本编辑功能，两种模式都能插入标准链接——确认 `rendered_md(app)` 两态下 AST 触发检查均可行；源码态也允许）。
  - 光标前两字节为未转义的 `[[`：即 `s[caret-2] == '[' && s[caret-1] == '['`，且第一个 `[` 前面紧邻的连续 `\` 个数为偶数（奇数表示被 `\[` 转义，不触发）。
  - 语法上下文排除：用当前文档 AST 找到 `caret` 所属顶层块（遍历块树含嵌套，因 `yamd_md_block_at` 只含顶层块——用 `md` 根递归定位包含 `caret` 的最内层块），排除 `YAMD_MD_CODE_BLOCK`、`YAMD_MD_MATH_BLOCK`、`YAMD_MD_FRONT_MATTER`、`YAMD_MD_HTML_BLOCK`（枚举名以 `md.h` 为准）内部，以及行内已 ensure 后命中 `YAMD_MD_CODE`、`YAMD_MD_MATH`（行内公式枚举名以 `md.h` 为准）、`YAMD_MD_LINK` label 内部；不在 pipe table 行内（顶层块为表格时直接排除）。
  - 会话维护与自动配对 `[[]]` 处理（已核实 `yamd_edit_auto_pair` 行为）：
    - 第二个 `[` 经正常 TEXT 管线插入后，光标在 2 个 `[` 之后。若 `auto_pair_brackets` 开启，插入第二个 `[` 时可能自动补 `]`，紧接着原有 `]` 又补了一个，典型空文档得到 `[[]]`（4 字节）、光标位于 2；若括号自动配对关闭则得到 `[[`（2 字节）、光标位于 2。
    - 会话开始记录 `trigger_start = caret - 2`、`query_start = caret`、`auto_closers` 估算公式：在第二个 `[` 插入**前**记录 `old_caret` 与 `old_len` 及插入后 `new_len`（`delta = (ptrdiff_t)new_len - (ptrdiff_t)old_len`）：
      `auto_closers = (delta >= 2 ? 1 : 0)`（本步多补了闭合括号）——但若原位置恰好已有用户打的 `]`，上式对 `[[` 场景估 1 个已足够（`end` 处会逐字节验证是 `]` 才消费）。为进一步准确：触发建立后**只看后续每次替换时的真实文本校验**：提交时从 `query_end` 起，只要文档在 `end` 处紧跟着字符 `']'` 就向右多包含一个 `]`，**最多消费 2 个 `]`**（因为 `[[` 打开浮层时合法预期自动闭合最多 2 个右方括号；若用户在 query 后手打了 `]` 则会先触发关闭守卫）。这样连 `auto_closers` 估算误差都能被「逐字节验证是 `]` 且不超过 2 个」彻底兜底，不会误吞正文里的方括号。关闭浮层/Esc 时完全不删任何已输入字符（保留用户原文 `[[query` 或 `[[]]`）。
    - 会话中每次文档变更后校验：触发前缀 `[trigger_start, trigger_start+2)` 仍是 `[[`、`query_start` 与 `trigger_start` 差 2、当前 `doc->caret`（无选区）位于 `[query_start, line_content_end)` 内、query 段（`[query_start, caret)`）不含 `\r`/`\n` 且字节长度 `<= 64`、光标后紧邻的最多 2 个 `]` 范围内用户没有输入非 `]` 字符把光标推到 `]` 右侧之外（即 `caret` 之后允许有 0..2 个自动闭合 `]`，若 `caret` 后第一个非 `]` 字符之前用户已经把光标移到 `]` 之后，则视为光标离开 query 关闭浮层——判定简化：`query` 内无换行、长度 ≤64、`[` 前缀不变、且光标所在行在 `[trigger_start, caret)` 内仍以 `[[` 起始，并检查 `caret` 紧邻右侧若为 `]` 则允许，若用户手动输入了 `]` 字符使右侧 `]` 数量超过初始值导致 query 含 `]`？——把「query 区间 `[query_start, caret)` 内含有 `]` 字符」也作为立即关闭浮层的条件，干净明确！用户想输入含 `]` 的查询本就不必要）。
  - `route_input` 键拦截（仿照 `emoji_open` 的拦截块，放在 `emoji_open` 块相邻位置，保证两者互斥）：当 `wiki_open` 时：
    - `ESC`：关 `wiki_open`（保留文档原文）、恢复画布焦点，返回 1；
    - `UP` / `DOWN`：循环移动 `wiki_selected`（在匹配数 `M` 内 `(sel ± 1 + M) % M`），返回 1；`M == 0` 时也返回 1 吞掉（防止光标跑出 query 区误关浮层？No——Up/Down 移出当前行会让光标离开 query 区，所以 `M == 0` 时按 Up/Down 直接返回 1 消费并只移动列表选中或不动，不移动文本光标）；
    - `ENTER`（无 Ctrl/Alt/Shift）：`M > 0` 执行选中项插入并返回 1；`M == 0` 时不插入链接，关闭浮层并返回 0 让 Enter 走正常换行（或直接吞掉返回 1 保持编辑？选定 **`M == 0` 时 Enter 关闭浮层并执行正常换行返回 0**，与「菜单没选中东西不挡用户回车」直觉一致，测试写死）；
    - `TAB`：**不用于提交链接**（避免用户习惯性 Tab 误触发替换），行为定为「关闭浮层并返回 0 走正常 Tab 缩进逻辑」（测试验证）。
    - `BACKSPACE`：不拦截，走正常单光标退格删除 query 字符（若删到 query 为空且把触发 `[[` 的第一个 `[` 也删了导致前缀检查失败，刷新时自动关闭浮层并保留剩余字符），删除后刷新匹配列表；若退格发生在光标紧贴自动闭合 `]` 左侧且只剩 `[[` 前缀时按普通字符删（MVP 不要求连删闭合括号）。
  - TEXT 分支（`wiki_open` 打开期间）：用 `yamd_editor_text(&app->doc, ev->text, ev->text_len)` 字面插入 `ev->text`（含中文 IME 上屏多字节串），**跳过 `pending_bold`、smart quotes/dashes 与 `yamd_edit_auto_pair`**（防止在 query 里输入 `( )` 或引号被自动补成对干扰触发区间），随后 `yamd_app_title(app)` 并按最新光标重算 query 与候选；若触发校验失败（例如粘贴了带换行的文本）则关闭浮层、保留已插入文本。
- 未保存源文档守卫：`app->doc.path == NULL`（未命名未落盘文档，含无路径的新 tab）时，`[[` 浮层仍可正常弹出浏览（体验不突兀），但用户选中任意目标执行插入时：由于源文件目录未知、相对链接保存后必然失效，**不写坏链接**，执行：
  1. `shell->wiki_open = 0`；
  2. 状态栏提示（用 `app` 现有 message/status 提示机制，如 `snprintf(app->message, ...)` 填 `YAMD_T("Save the document first to insert a link")`——先确认 `app->message` 或现有 toast/状态栏提示字段名再调用）；
  3. 触发保存流程：调用 `yamd_app_command(app, YAMD_CMD_SAVE)`（已核实 `app.c` 中 `YAMD_CMD_SAVE` 在无 `doc->path` 时自动转到 `YAMD_CMD_SAVE_AS` 弹出另存为对话框），用户完成另存后文档已有路径，可重新输入 `[[` 插入。自动化测试断言：无路径源文档选条目后文档正文未插入任何新链接字符、进入保存对话框/提示态而非产生坏链接。
- 插入替换与落盘正确性：
  - 目标为文档文件：计算 `base_dir = dirname_utf8(doc->path)`，`rel = yamd_path_relative_to_utf8(base_dir, target_abs)`（`target_abs` 为目标 `.md` 绝对路径），`dest = yamd_md_link_encode_dest_path(rel)`，`label = 文件名去 .md 扩展名`（若 label 为空用文件名），生成 `[label](dest)`。
  - 目标为小节：先取该标题的 `anchor_id`（必须来自共享锚点构建器，含 `-1` 等去重后缀，不能现场临时拼 slug）。若小节属于当前文档：`dest = ""`，生成 `[label](#<encoded anchor_id>)`；若属于其它文档：先算该目标文件的 `rel` 并百分号编码，再拼 `#` + 编码后的 `anchor_id`，生成 `[label](dest#anchor)`。
  - 替换区间 `[trigger_start, end)`（`end` 从 `caret` 起向右消费紧邻的最多 2 个 `]`）用一次 `yamd_doc_replace(&app->doc, trigger_start, end, link_str, link_len)` 完成（它自身是一个撤销事务），随后**在同一事务结束前还是后设光标**？`yamd_doc_replace` 内部隐式 `begin/end`（查 `yamd_doc_replace` 实现确认是否自行 begin/end：前面看到 `replace_range` 用 `doc->open_txn` 或 `implicit` 包裹，979–983 行 `if (implicit) yamd_doc_end_transaction(doc)` 证实外层 public 函数自行处理 implicit 事务）。若光标在 `yamd_doc_replace` 返回后再改，撤销后光标由 `caret_after` 记录——因为 `yamd_doc_replace`（`move_caret = 0`）用 `map_offset` 把光标映射到插入文本内的对应位置，`trigger_start` 处光标 `<= start` 保持 `trigger_start`，`>= end` 平移到 `trigger_start + link_len`，而原光标 `caret` 落在 `(trigger_start, end)` 内部时 `map_offset` 会把它映射成 `trigger_start + link_len`（替换文本末尾）——正好就是期望的「光标落在插入链接右括号之后」！所以直接用一次 `yamd_doc_replace` 即可同时满足文本替换、撤销记录 `caret_after`、光标落点三件事，无需外层再开事务或事后改光标。测试显式断言：插入后 `doc->caret == doc->anchor == trigger_start + link_len`；Ctrl+Z 一次完整恢复 `[[query...` 原文与插入前光标；`yamd_md_parse` 解析该区域产出且仅产出 1 个预期 `YAMD_MD_LINK` 节点、`node->url` 等于预期目标（`url` 内是百分号编码路径），无残留方括号垃圾。Ctrl+Click 该链接在「目标未打开」「目标已开未聚焦」「目标文档当前有未保存修改」「目标含重名标题 `-1`」「中文文件名+空格」五种场景下跳到正确文件与偏移（`app_handle_link_click` 与 `yamd_app_open` 已支持切换已有 tab 不丢未保存缓冲，测试验证）。

### D10. 反向链接索引与第 5 侧边栏面板

- **纯内存索引，绝不向用户工作区写任何 sidecar 文件/数据库**。索引数据与后台 job 状态放 `src/service/backlink_index.h` / `.c`（入 `yamd_core`，纯数据结构与解析缓存，任务队列指针也可封装在索引对象内，`backlink_index` 在 `yamd_core` 可用 `src/service/task.h` 的 `yamd_task_queue`——`task.c` 本就在 `yamd_core` 且与 CUI 无关，满足分层）。应用层 `yamd_app` 持有 `yamd_backlink_index *backlinks;`，`yamd_app_init/create` 创建、`yamd_app_destroy` 在 `app->tasks` 释放段（`app.c:286`）**之前**调用 `yamd_backlink_index_shutdown`（cancel 所有在途 job → `yamd_task_queue_wait_idle` → poll 取完所有完成项用自己的 free 释放 → `yamd_task_queue_free` → free 索引字符串表）。自建专属 `yamd_task_queue *`，严禁使用 `app->tasks`。
- 磁盘扫描与缓存：
  - job 在 worker 线程调 `yamd_workspace_walk_markdown(root, ...)` 获取全部非隐藏 Markdown 文件绝对路径列表；对每个文件用规范化绝对路径作 key 查缓存条目 `{abs_path, mtime, size, parsed_links[]}`，`(mtime, size)` 均未变则直接复用缓存 `parsed_links`（零磁盘重读、零 AST 重解析）；变化的文件用 `yamd_path_fopen`（宽字符安全）读取（单文件大小上限如 16MB，超限跳过并累计 `skipped_count`；UTF-8 非法或读取失败记 `skipped_count` 不崩溃），调 `yamd_md_parse`（用 `yamd_md_options_typora(&opts)`，`defer_inlines = 0` 确保 worker 内 inline 链接全部就绪）+ Step 03 的链接提取器与锚点构建器解析。
  - worker 内把每个链接的目标预解析为规范化绝对路径 `target_abs`（相对路径相对**源文件所在目录**解析，纯 `#frag` 解析到源文件自身；目标路径部分先百分号解码再 `yamd_path_resolve_full_utf8`，fragment 部分保留原始 anchor/解码文本供面板显示）。worker 只处理 C 字符串与纯结构体，取消标志 `job->cancelled` 在文件遍历循环与单文件解析之间高频检查，置位即提前释放并结束。翻译字符串一律不在 worker 生成。
  - UI 线程每帧（`yamd_app_frame` 开头既有 poll 任务区附近）非阻塞 poll 自己的 `backlink` 队列；只有 `job->root` 与当前工作区根一致且 `generation` 匹配最新请求时才合并进索引，过期 job 直接释放（项目 `ws_job` 丢弃过期结果同款模式）。
  - 叠加打开 tab 的未保存内存缓冲：合并磁盘扫描结果后，对每个 `doc->path != NULL` 的打开 tab 用其**当前内存文档内容**（即使未保存 `doc->modified`）重新提取链接覆盖该 `abs_path` 对应的源链接集合（无 path 的未命名新文档不覆盖磁盘条目，因为它的身份尚不存在磁盘上；但链接到它的其他文件按磁盘路径匹配当前已保存路径文档即可，写明规则）。每次合并后重算目标→源反链倒排视图（按规范化目标路径 key 哈希或排序数组二分查询）。
- 面板语义与排序（MVP 定稿）：
  - 「反向链接」面板列出**所有链接到当前文档（含指向本文任意 `#小节` 的链接，以及纯 `#本文小节` 的内部自链——自链是否计入？定稿：纯本文内部 `#小节` 链接不算「谁链到了这里」的外部反向链接，排除源规范化路径等于当前文档规范化路径的自链，避免列表被本文目录/跳转链接刷屏；跨文件指向本文任意位置或本文 `#小节` 的链接全部计入，并在条目副信息中标注目标小节或链接文字）**。
  - 目标匹配规则：反链项的 `target_abs` 与当前文档 `doc->path` 规范化后相等（Windows 大小写不敏感、POSIX 敏感）；对 fragment 不做强制过滤（任何指向本文的链接都列出），显示目标小节 anchor（若有）方便用户区分链到了哪一节。
  - 列表项字段：`{source_abs_path, source_offset（链接节点起始偏移，用于点击跳转回源文档上下文）, line_number（1-based，worker 由字节偏移按 `\n` 计数或 UI 计算）, link_text（链接纯文本摘要，截断 80 字节安全 UTF-8 边界）, target_fragment（原始解码后片段，可为空串）}`，排序按 `source_abs_path` 字典序升序、同文件按 `source_offset` 升序。结果上限 5000 条显示（总数单独记录，超出显示「Showing 5000 of N」类 i18n 提示），防超大仓库卡 UI。
- 第 5 侧边栏面板接线清单（一处都不能漏）：
  - `shell.h`：`enum yamd_sidebar_panel` 增加 `YAMD_SIDEBAR_BACKLINKS = 4`（放在 `YAMD_SIDEBAR_SEARCH = 3` 后）；`yamd_shell_sidebar`（134–138 行）按需增加只读展示字段，或在 `yamd_shell_frame` 中增加 `const yamd_sidebar_backlinks_view *backlinks_view`（建议后者：定义一个纯只读视图结构体含 `const item *items; size_t count, total_count; int loading; const char *doc_path;` 等，由 `app` 在组 frame 时填充，`shell` 只读渲染，不把 service 容器暴露给 shell 内部状态）。
  - `shell.c`：
    - `k_sidebar_titles` 从 `[4]` 扩为 `[5]`，增加 `"Backlinks"`（显示处包 `YAMD_T`）；
    - `build_sidebar_contents`（约 2050 行）的范围判断 `panel > YAMD_SIDEBAR_SEARCH` 改为 `panel > YAMD_SIDEBAR_BACKLINKS`；`cui_nav_item_ex` 循环 `i < 4` 改 `i < 5`；`switch (panel)` 增加 `case YAMD_SIDEBAR_BACKLINKS: build_backlinks_panel(...); break;`（窄屏 `build_sidebar_overlay` 若复用 `build_sidebar_contents` 自动生效，若单独 switch 也要补——执行时全局搜 `YAMD_SIDEBAR_SEARCH` 逐处排查）；
    - `cmd_checked` 为 `YAMD_CMD_SIDEBAR_BACKLINKS` 返回 `sidebar_visible && sidebar_panel == YAMD_SIDEBAR_BACKLINKS`；
    - 点击行回传跳转请求：用 `shell->sidebar_backlink_jump_request` 或复用请求字段（新增 `size_t backlinks_jump_offset` + `char backlinks_jump_path[...]` 动态串或索引序号 `int backlink_jump_request = -1`，推荐**回传选中项索引 `backlink_jump_request`**，`app` 在下一帧从自己的索引结果里按下标取路径与 offset 跳转，避免路径字符串拷贝越界，与 `sidebar_panel_request` 模式完全一致）。
  - `app.c`：范围校验 2 处（已定位 `app.c:1866` 的 `panel > YAMD_SIDEBAR_SEARCH` 改为 `YAMD_SIDEBAR_BACKLINKS`，`app.c:5936` 的 `panel <= YAMD_SIDEBAR_SEARCH` 改为 `YAMD_SIDEBAR_BACKLINKS`）；`app.c` 其它 `YAMD_SIDEBAR_SEARCH` 使用处（如 7178 行默认值/分支）逐一核对；`yamd_app_command` 的 `SIDEBAR_*` 分支加 `case YAMD_CMD_SIDEBAR_BACKLINKS:`（展开侧栏并切到该面板）；`yamd_app_frame` 组装 `yamd_shell_frame` 时填 `backlinks_view`，并消费 `shell->backlink_jump_request`：取对应条目 `item`，若 `!yamd_path_same_file_utf8(item.source_abs_path, app->doc.path)` 先调 `yamd_app_open(app, item.source_abs_path)`（已核实它切换或打开对应 tab 且不丢弃当前文档未保存内容），随后 `app_apply_jump(app, item.source_offset)`（利用 `jump_pending` 等布局滚动机制）；若已在源文档则直接 `app_apply_jump`。只读文档允许查看反链与点击跳转（只读只禁编辑）。
  - `src/service/session.c` 与 `session.h`：写侧面板范围 `<= 3` 放宽到 `<= 4`，读侧头校验 `spanel > 3u` 放宽到 `spanel > 4u`；`session.h` 注释改为 `0..4`。必须写测试：切到反链面板保存 session 再加载能恢复 `panel == 4`；旧 `panel=0..3` session 正常恢复；越界值 5/99 按原拒绝/回退规则处理，防止保存反链面板后下次启动整个 session 被拒载。
  - `cmd.h` / `cmd.c`：枚举增加 `YAMD_CMD_SIDEBAR_BACKLINKS`（插 `YAMD_CMD_COUNT` 紧前面，保持既有枚举数值不变）；`yamd_cmd_table` 在 View 菜单 Search panel 附近加条目（label `"Backlinks Panel"` 或 `"Backlinks"`——与面板标题统一用 `"Backlinks"`，英文 label 与 i18n 键统一，命令面板后续自动显示「反向链接」；`menu = YAMD_CMD_MENU_VIEW`、`place = YAMD_CMD_IN_MENU`、`group` 跟随相邻 sidebar 命令的 group 值、`avail = YAMD_CMD_AVAIL_ALWAYS`、checked 支持、`context = 0`）；`yamd_cmd_name` 返回 `"sidebar-backlinks"`；默认快捷键**不设**（`shortcut_str` 填 `NULL`/`""` 按表内其它无快捷键命令惯例，避免占用新组合键引发冲突，用户可通过 `keybindings.jsonc` 自定义）。
  - 更新触发：切换文档、当前文档保存完成（`doc->modified` 变回 0 / revision 保存标记）、外部文件重载、打开/切换工作区根、切到反链面板时请求刷新（内部用 400ms 防抖合并连续请求；`(mtime,size)` 未变文件零重解析，所以刷新开销小）；`loading` 期间采用 stale-while-revalidate（保留旧列表不清空闪白，顶部 muted 文案显示「Updating…」并附刷新按钮稳定 id）。
  - 空态：无打开路径文档显示 `YAMD_T("Open a saved file to see backlinks")`；扫描中且无结果显示加载文案；扫描完无结果显示 `YAMD_T("No backlinks found")`；顶部副标题显示当前文档相对路径或文件名与数量。
  - 文档同步（本步内）：`docs/02-feature-matrix.md` 新增 `FR-FILE-024` 行并同步统计；`docs/03-interaction-layout.md` §3.4 左栏面板数由 4 改 5、说明反向链接面板交互；`README.md` 第 58 行附近「左栏文件树/文件列表/大纲/搜索四个面板」改为含反向链接的五个面板描述。**其它 9 个语种 README 的同类描述统一放到 Step 11 收口**，避免本步文件数超过 15。

### D11. 斜杆菜单：GitHub Alerts 提示块、静态图表语法先测后定、顶层空行触发

- 「提示块」无需新语法：YaMD 已内置 GitHub Alerts（`md_block.c` `md_admonition_kind` 识别独占一行的 `> [!NOTE]`、`> [!TIP]`、`> [!IMPORTANT]`、`> [!WARNING]`、`> [!CAUTION]`，节点类型为 `YAMD_MD_BLOCK_QUOTE` 且 `node->admonition` 分别为 `1..5`，FR-MD-017）。**严禁**写成 `> [!NOTE] 提示文字` 同一行（解析器会当普通引用），必须生成：
  `> [!NOTE]` + EOL + `> ` + EOL（光标落在第二行 `> ` 之后），或更自然的 `> [!NOTE]` + EOL + `> `（正文行末不额外多插空行，光标就在 `> ` 后可直接打字——选定生成两行：`> [!NOTE]` + EOL + `> `，片段末尾**不带**多余换行，后续边界补空行由落点拼接器统一处理）。测试对 5 种提示块分别 `yamd_md_parse` 断言 `type == YAMD_MD_BLOCK_QUOTE` 且 `admonition == 1..5`。
- 固定目录项（14 项，`src/core/slash_menu.h/.c` 纯数据 + 纯片段构造函数，入 `yamd_core`，不调用 `YAMD_T`，每个 item 含 `{const char *key; const char *en_title; const char *keywords; yamd_slash_kind kind;}`，中文关键词 UTF-8 直接写进 `keywords` 以便纯函数无 i18n 匹配）：
  1. `table` — 表格（Table / `table tbl 表格`）：用 scratch `yamd_doc` 调 `yamd_edit_insert_table(&tmp, 3, 3)` 取出生成片段或提取纯片段函数（推荐 scratch `yamd_doc`：创建→`yamd_edit_insert_table`→读取文本→trim 掉首尾纯空行仅保留完整表格行→释放，保证与现有表格插入器格式 100% 一致；测试断言片段经 `yamd_md_parse` 为表格节点且行列数为 3×3）；光标落点 = 表头第一格内容起始偏移（跳过首行第一个 `|` 后的空格到首个内容字符处）。
  2. `math-block` — 公式 / 块公式（Math Block / `math formula latex 公式 块公式`）：`$$` + EOL + EOL + `$$`（光标在两个 `$$` 之间空白行的行首），参考 `yamd_format_math_block` 在空 scratch doc 上的输出格式核对，确保 `options.math` 下解析为 `YAMD_MD_MATH_BLOCK`（若 `options` 中 math 默认开启则按 Typora options 测试）。
  3. `code-block` — 代码块（Code Block / `code fence code block 代码块`）：` ``` ` + EOL + EOL + ` ``` `（光标在起始围栏下一行行首），解析为代码块节点。
  4. `quote` — 引用块（Quote / `quote blockquote 引用`）：`> `，光标紧跟 `> ` 后，解析为无 `admonition` 的 `YAMD_MD_BLOCK_QUOTE`。
  5. `callout-note` — 备注提示块（Note Callout / `note callout info 提示块 备注 提示`），`admonition = 1`
  6. `callout-tip` — 建议提示块（Tip Callout / `tip callout 提示块 建议`），`admonition = 2`
  7. `callout-important` — 重要提示块（Important Callout / `important callout 提示块 重要`），`admonition = 3`
  8. `callout-warning` — 警告提示块（Warning Callout / `warning callout caution 提示块 警告 警示`），`admonition = 4`
  9. `callout-caution` — 注意提示块（Caution Callout / `caution alert 提示块 注意`），`admonition = 5`（注意 Note 的专属词「备注」、Caution 用「注意」并在 keywords 中含「提示块」使输入 `/提示块` 能同时列出全部 5 种提示块）
  10. `diagram-flow` — 流程图（Flowchart Diagram / `mermaid flow graph diagram flowchart 图表 流程图 图`）：fenced 块 info 为 `mermaid`，内容首行用 `diag.c` **已验证支持**的流程图语法（先用测试探针确认 `graph TD` 或 `flowchart TD` 哪个在仓库 `yamd_diag_parse` 与静态渲染中零报错——已核实 `md_block.c` 把 info 为 `mermaid`/`flow`/`sequence` 的 fenced 标为 `YAMD_MD_DIAGRAM_BLOCK`，**但渲染器是否支持该语法子集由 `diag.c` 决定，严禁未测语法直接写死模板**；流程为：先在 `suite_slash` 写解析探针测试选定如 `graph TD\n  A[Start] --> B[End]` 经 `yamd_md_parse`（Typora options）为 `YAMD_MD_DIAGRAM_BLOCK` 且 `yamd_diag_parse` 返回非空且无 parse error，再把它固化为目录片段期望模板；`yamd_diag` 的错误字段/查询接口与 `yamd_diag_free` 签名以 `src/core/diag.h` 为准）。光标落在起始围栏后正文首行行首，方便用户直接改图定义。
  11. `diagram-sequence` — 时序图（Sequence Diagram / `mermaid sequence diagram 图表 时序图 序列图`）：fence info 选 `sequence` 或 `mermaid`（以 `diag.c` 实际支持的时序语法探针测试结果为准，如 `sequenceDiagram\n  Alice->>Bob: Hello` 或 `sequence` fence 下的简写），同样以 `yamd_md_parse` 块类型 + `yamd_diag_parse` 成功双断言固化模板。
  12. `diagram-pie` — 饼图（Pie Chart / `mermaid pie chart 图表 饼图`）：已见 `diag.h` 有 `YAMD_DIAG_PIE = 3`，同样先读 `diag.c` 确认 pie 所需 fence info 与首行 `pie` 语法后固化模板并加解析断言；**若探针证实当前 `diag.c` 尚不支持 pie**，则把饼图项替换为 `diag.c` 已确认支持的另一图表类型（如 class/state/ER/gantt 中实测支持的一种，或思维导图类受支持图表），并在 Progress Log 记录替换原因——绝不交付一个插入后报错或渲染空白的死模板。
  13. `math-block-paragraph` 不需要——换成更实用的 `horizontal-rule` — 分割线（Divider / `hr divider horizontal rule 分割线 分隔线`）：`---` 片段，光标落在插入块之后下一空行行首，解析为 `YAMD_MD_THEMATIC_BREAK`（枚举名以 `md.h` 为准）。
  14. `task-list` — 任务列表（Task List / `todo task checkbox task list 任务 待办 清单`）：`- [ ] `（EOL 规则同理），光标在 `[ ] ` 后，解析为任务列表项（核对现有 `yamd_edit`/`format` 任务列表输出惯例）。总计仍为 14 项纯目录（执行者按上述 14 个固定 key 实现，其中第 10–12 图表模板以 `diag.c` 探针结果定稿）。
- 触发纯函数（`slash_menu.c`）：`int yamd_slash_trigger_match(const char *text, size_t len, size_t caret, yamd_slash_match *out)`：
  - 触发位置为 `caret` 前最近的 `/`：当前逻辑源行（`/` 前同行）除 `/` 之前**只允许全是空格或 tab 的前导空白**（不允许行内其它非空白字符，因此 URL `https://...`、英文路径 `a/b`、句中 `/` 全不触发）；
  - `/` 之后紧邻的第一个字符不能是空格（用户敲 `/ ` 带空格不弹菜单或立即关闭），`query` 为 `/` 之后到 `caret` 的文本（不含换行、字节数 `<= 64`、不含第二个 `/`？不禁止 query 含 `/` 或特殊字符——只要不含换行且长度 ≤64 即可，简单统一）；
  - 调用方（UI 层）额外校验 `doc->caret == doc->anchor`（单光标无选区）、`!doc_has_multi_caret(doc)`、非只读、无 modal，且当前行不在 Front Matter / fenced Code Block / Math Block / HTML Block / 表格块内，并且**只允许顶层段落或空行**（所在顶层块为 `YAMD_MD_PARAGRAPH` 或尚无任何块归属的新空行；排除列表 `LIST`/`ITEM` 与引用 `BLOCK_QUOTE` 内部，避免在引用里删 `/` 后插表格破坏容器结构——此限制写入 `docs/03` 非目标与后续扩展说明）。因 AST 块归属判断依赖 `yamd_md_document`，触发纯函数的 AST 部分放在 `slash_menu.c` 内以 `const yamd_md_node *top_block`（或块 type 参数）传入判断，保持函数纯可单测。
- 落点拼接纯函数签名与完整规则见 Step 07 Task 4（`yamd_slash_build_replacement(const char *doc_text, size_t doc_len, yamd_eol eol, size_t line_start, size_t line_end_full, yamd_slash_kind kind, size_t *out_len, size_t *out_caret_rel)`）：
  - 取该行原换行符 `eol_str`（按 `doc->eol`）；
  - 替换区间统一为整行含行尾 EOL 的 `[line_start, line_end_full)`（若该行在文件末尾且无 EOL 则 `line_end_full == doc_len`），公式为「前一行非空时前缀补 1 个 `eol_str` + `fragment`（末尾不带 EOL）+ 1 个 `eol_str` + 下一行非空时后缀补 1 个 `eol_str`」，保证插入块前后都有规范空行分隔且不与相邻块粘连；
  - 返回替换字符串及 `out_caret_rel = prefix_len + fragment_internal_caret_offset`，光标绝对落点 = `line_start + *out_caret_rel`（调用方在 `yamd_doc_replace` 返回后把 `doc->caret = doc->anchor = landing`——注意 `yamd_doc_replace` 内部 implicit 事务在返回前已 `end_transaction` 记了 `caret_after`！要让 Ctrl+Z/Ctrl+Y 也落在正确位置，调用方必须**显式包一层 `yamd_doc_begin_transaction` → `yamd_doc_replace` → 设置 `doc->caret = doc->anchor = landing` → `yamd_doc_end_transaction`**。已核实 `yamd_doc_begin_transaction` 不可嵌套时会直接 return（`if (doc->txn_open) return;`），而内部 `yamd_doc_replace` 检测到 `doc->open_txn` 已存在会复用外层事务且不会自行 end，最后外层 `end_transaction` 在 `doc.c:561` 读取我们刚设好的 `landing` 记入 `caret_after`——所以「包一层事务并在 `end_transaction` 前设好 `doc->caret/anchor`」是完全正确且经源码验证的做法！此模式同样用于 Step 04 若需要自定义光标落点时；Step 04 默认 `map_offset` 已落到链接末尾则无需额外包）。
- 撤销语义写死并测试：用户在空行敲 `/`（一次隐式事务）、再敲查询词（可能合并进另一次撤销步）、回车插入块（独立一次替换事务）后：**第 1 次 Ctrl+Z** 撤销斜杆片段插入，完整恢复插入前的 `/query` 文本与当时光标；继续 Ctrl+Z 按普通撤销顺序逐次撤掉查询输入与 `/` 本身（不特殊合并斜杆触发与块插入，保证行为可预期）。

### D12. 斜杆菜单交互细节（无焦点弹层、字面查询、互斥）

- `yamd_shell` 字段名固定：`int slash_open; int slash_selected; int slash_match_count; int slash_match_indices[64];`（可见列表最多 64 项已够 14 项目录，无需滚动列表或设 `scroll_y` 小框，显示前 12 项并在底部有剩余时 muted 显示 `+N more` 提示——定稿：最多渲染 10 行，匹配更多时底部加一行不可点击的提示行，索引选中始终只在可见匹配前 64 项内循环；14 项目录即使全匹配也只有 14 项，上限 10 行内全部可见 `+N` 仅理论兜底）。
- 浮层 `build_slash_popup`：在 `yamd_shell_build` 中 `build_emoji_popup` 附近调用；`cui_overlay_begin(ctx, "slash-menu", x, y, popup_w, popup_h, &oo)` 显式宽高，宽度按最长菜单项实测自适应并夹在 `128..320pt`（中文实机约 145pt）；锚点屏幕坐标：渲染态用 `yamd_doc_view_caret(&shell->view, doc->caret, &cx, &cy, &ch)`（注意其返回 y 是文档坐标还是含滚动坐标，参照 `paint_caret` 里 `(y - origin_y)` 的用法——`paint_caret` 以 `(y - origin_y)*scale` 画在画布上，`origin_y` 即 scroll 偏移，弹层屏幕 y 按现有 emoji 浮层相对画布的位置公式换算并加/减 caret 行高；源码态用 `editor_view` 行布局与滚动换算），夹紧在画布可视矩形内、底部空间不足时翻到光标上方。
- 项绘制：按钮/列表项 label 显示 `YAMD_T(en_title)`（中文环境显示「表格」「块公式」等），副信息或同行 muted 英文别名（如 `Table` / `Callout`），带稳定隐藏 id `"##slash-%d"` 与 `yamd_ui_record_text`。
- `route_input` 集成：
  - 打开时机：正常单光标 TEXT 管线完成后，本次提交文本**恰好**为单字节 `"/"`（`ev->text_len == 1 && ev->text[0] == '/'`；粘贴一大段以 `/` 开头的文本不触发），且通过 D11 全部触发条件 → 打开 `slash_open`、清 `emoji_open` 和 `wiki_open`、重置 `slash_selected = 0`。
  - 打开期间 TEXT 分支（放在 `pending_bold`、smart punct、`yamd_edit_auto_pair` 之前拦截）：只读守卫后直接用 `yamd_editor_text(&app->doc, ev->text, ev->text_len)` 字面插入（中文 IME 上屏的「表」「公式」等直接进文档过滤），跳过括号/引号自动配对与智能标点，`yamd_app_title` 后重算触发区间与匹配列表（`slash_selected` 重置 0）；若触发条件失效（如粘贴了带换行文本、query 超 64 字节）则关闭 `slash_open` 并保留已插入文本，返回 1。
  - 打开期间 KEY 分支（与 `emoji_open`/`wiki_open` 互斥处理，若打开 slash 前先关了它们则同一时刻只可能开一个）：
    - `ESC`：关闭 `slash_open`（保留 `/query` 原文不动）、设 `canvas_focus_pending = 1`，返回 1；
    - `UP`/`DOWN`：在匹配列表内循环移动 `slash_selected`（忽略 disabled——斜杆目录项在可编辑文档中全启用，无需禁用态），返回 1；
    - `ENTER`（无修饰键）：执行选中项替换并返回 1；
    - `BACKSPACE`：不拦截，走正常单光标 `yamd_doc_backspace` 后刷新触发状态（query 删空显示全部 14 项；把 `/` 也删掉导致触发串消失则自动关闭浮层）；
    - `TAB`：不拦截提交，走正常 Tab 行为并在随后上下文刷新中因缩进/位置变化关闭菜单（计划写死，测试断言菜单已关闭且文本行为与现有一致）。
  - 外部失效每帧检查：在 `yamd_app_frame`（或 `yamd_shell_build` 同步后由 app 查询 `doc->caret` 的轻量 helper）检查：若 `slash_open` 而 `slash` 浮层因鼠标点击画布其它位置导致 `doc->caret` 已不在当前触发区间 `(trigger_start, query_end]` 内、或出现非空选区、或切了 tab（当前 `&app->doc` 指针变化）、或 `yamd_shell_modal_open(&app->shell)` 为真 → 关闭 `slash_open` 并同步列表状态。
  - 提交执行顺序：先从当前文档触发状态算出 `trigger_start/line_start/line_end_full`（**不能用打开时缓存的旧偏移**，因为期间用户可能输入/退格改变了 query 长度），取 Step 07 的 `yamd_slash_build_replacement` 生成字符串 → **先 `slash_open = 0`** → `yamd_doc_begin_transaction` → `yamd_doc_replace` → 设 `doc->caret = doc->anchor = landing` → `yamd_doc_end_transaction` → `yamd_app_title(app)`、清 `view.goal_valid`（若 `yamd_doc_view` 有该字段则按现有清法）、请求滚动跟随光标（复用 `app_apply_jump(app, landing)` 中只处理滚动的路径——注意 `app_apply_jump` 会重设 `doc->caret = offset` 恰好等于 `landing` 且清 `pending_bold`、触发 `app_try_jump_scroll`，直接调用 `app_apply_jump(app, landing)` 安全复用其滚动与 `jump_pending` 布局重试机制！已核实 `app_apply_jump` 约 5370 行只做清 pending_bold、设 caret、调 `app_try_jump_scroll` 及必要时的 `jump_pending` 设置，幂等无副作用，推荐直接调用）→ 保持/恢复画布焦点。
  - 互斥：斜杆打开时 `wiki` 与 `emoji` 触发检测全部短路（`!slash_open` 条件加入它们的 refresh 判断）；反向地 `wiki` 浮层打开时 `/` 在 query 里不触发斜杆（slash 触发要求 `!wiki_open && !emoji_open`）。多光标下三者全不开。

### D13. 命令面板：自建对话框、命令表驱动、统一执行路径

- **不用 CUI 自带 `cui_command_palette`**：核实 CUI 1.6.0 自带 palette 筛选只按 ASCII 折叠标题匹配，不支持 YaMD 动态快捷键标签（用户改键后实时变化）、完整禁用态规则、`checked` 勾选态、中文 UI label 与 kebab-case 名称双通道搜索。改为仿 `build_quick_open`（`shell.c` 约 2450–2550 行）用 `cui_dialog_begin` + `cui_input_ex` + `cui_box` + `cui_list_item_ex` 自建 `build_command_palette`，独占输入框焦点，中文查询直接走 CUI `cui_input` 自带 IME 处理（候选窗与中文过滤在输入框内原生工作）。
- 命令枚举与默认键：
  - 新枚举 `YAMD_CMD_COMMAND_PALETTE` 插在 `YAMD_CMD_COUNT` 紧前面（保持既有全部枚举值不变，因为 `yamd_keymap` 的 `binding[YAMD_CMD_COUNT]` 等数组按命令 id 索引）。
  - `yamd_cmd_table` 增加该项（`label = "Command Palette"`，`shortcut` 显示串字段按表内惯例填 `"Ctrl+Shift+P"`，`menu = YAMD_CMD_MENU_VIEW`，`place = YAMD_CMD_IN_MENU`（这样顶部 View 菜单自动出现命令面板入口，用户不记快捷键也能打开），`group` 取 View 菜单靠后或功能组附近值，`avail = YAMD_CMD_AVAIL_ALWAYS`，checked 按表内无勾选命令惯例填，`context = 0`）；`yamd_cmd_name` 新增 `case YAMD_CMD_COMMAND_PALETTE: return "command-palette";`。
  - `src/service/keymap.c` `k_default` 默认表增加 `{ YAMD_CMD_COMMAND_PALETTE, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT, YAMD_HOTKEY_KEY_P }`（已核实当前 `Ctrl+Shift+P` 无任何占用；`Ctrl+P` 仍是 `YAMD_CMD_QUICK_OPEN`）。持久化 `keybindings.jsonc` 直接通过 `yamd_cmd_name` 读写，改键自动生效。`keymap.c` 默认表注释要求新默认绑定在 `docs/03-interaction-layout.md` §3.8.1 登记——该表当前已有一行 `Ctrl+Shift+P` 命令面板设计行，核对文字与实际一致（补 macOS `Cmd+Shift+P` 说明，与 `YAMD_HOTKEY_MOD_PRIMARY` 跨平台语义一致）。
  - 已用脚本核对：非 `NONE/COUNT` 的 `yamd_command` 枚举共 99 个，`yamd_cmd_name` 覆盖 99 个，`yamd_cmd_table` 有 98 条，唯一不在表内的是内部回传命令 `YAMD_CMD_SET_CACHE_DIR`（它的前置选择命令 `YAMD_CMD_CHOOSE_CACHE_DIR` 在表内）。所以遍历 `yamd_cmd_table` 天然不会暴露内部回传命令 `SET_CACHE_DIR`。新增 `YAMD_CMD_SIDEBAR_BACKLINKS` 和 `YAMD_CMD_COMMAND_PALETTE` 后表内数量相应 +2（测试不要硬编码 100 这种魔数，用 `yamd_cmd_table_count()` 动态计算期望值）。
- 打开/关闭与模态集成（关键接线点）：
  - `yamd_shell` 字段固定：`int palette_open; int palette_focus; char palette_query[256]; int palette_selected;`（过滤后命令 id 数组可用固定 `int palette_results[YAMD_CMD_COUNT]` 栈/帧内缓冲，容量 `YAMD_CMD_COUNT` 足够）。
  - `yamd_app_command` 新增 `case YAMD_CMD_COMMAND_PALETTE`：若已有其它 modal 打开（检查 `quick_open_open`、`preferences_open`、`table_dialog_open` 等——直接复用 `yamd_shell_modal_open(&app->shell)` 但注意当 `palette_open` 自身已开时也属于 modal，故逻辑为：`if (shell->palette_open) { shell->palette_focus = 1; return; }` 已打开时再次触发不关闭只重新聚焦输入框（或再次触发关闭切换——定稿**再次触发切换关闭**更符合 VS Code/Ctrl+Shift+P 肌肉记忆？实测焦点在 input 里时按 Ctrl+Shift+P：由于 `palette_open` 加入了 `shell_table_modal`，`take_shortcut` 会被模态抑制，`Ctrl+Shift+P` 会作为普通 key 传到 `cui_input` 不产生 `YAMD_CMD`！因此在 palette 已打开时按 Ctrl+Shift+P 默认不会进入 `yamd_app_command`，所以定稿逻辑写「首次按打开；打开期间 Ctrl+Shift+P 不重复触发（由输入框消费），关闭用 Esc 或选中命令」，简单一致无争议）：无其它 modal 时设 `palette_open = true`、`palette_focus = 1`、`palette_query[0] = 0`、`palette_selected = 0`。
  - 把 `palette_open` **加入 `shell_table_modal()`**（`shell.c:4806` 返回或列表）一处即可联动生效：全局快捷键 `take_shortcut` 抑制、`yamd_shell_modal_open` 返回真、IME 开关与焦点归还守卫（`shell.c:8533/8545/8549` 等）统一走 modal 语义。同时检查 `yamd_shell_build` 末尾 `take_shortcut` 的显式 `!xxx_open` 条件列表（约 8557–8569）把 `!shell->palette_open` 也加上（双保险，即使某处绕过 `shell_table_modal` 也不误触）。`build_command_palette` 在 `yamd_shell_build` 内 modal 构建区调用；若 `palette_open` 为 false 不画。
  - 首帧聚焦：`build_command_palette` 内参照 `build_quick_open` 在 `palette_focus` 置位时调用 `cui_focus_id(ctx, input_id)` 并清 `palette_focus`（若 CUI 需下一帧才生效则沿用 `quick_open_focus` 的现有计数/延时写法，照抄 `build_quick_open` 实测可行模式）。
- 收录与禁用态规则（「所有命令都能搜到，不用翻菜单」的核心）：
  - 遍历 `yamd_cmd_table` 全部 `yamd_cmd_table_count()` 项，**唯一排除项是 `YAMD_CMD_COMMAND_PALETTE` 自身**（在 `docs/03` 写明「命令面板不收录自身，避免递归打开」，其余表内命令零白名单过滤全部收录——表格行列插入/删除等上下文命令、导出格式等全在可搜范围内）。内部命令 `YAMD_CMD_SET_CACHE_DIR` 不在表内天然排除。
  - 禁用判定函数 `cmd_disabled_palette(shell, ui, doc, entry)`（放 `shell.c`，以现有 `static int cmd_disabled` 为蓝本，**不要直接改全局 `cmd_disabled` 以免影响菜单原有显示规则**）：
    - 保留 `cmd_disabled` 的以下规则：只读且 `yamd_cmd_modifies(entry->id)` 禁用；`AVAIL_PATH` 无文件路径禁用；`AVAIL_SELECTION` 无选区禁用；`AVAIL_UNDO`/`AVAIL_REDO` 不可撤/重做禁用；`AVAIL_LATER` 未实现行为保持禁用；modal 冲突按表内 context 规则（palette 开着但执行时先关自己再执行，所以不因为「自身打开中」而禁用其它命令）。
    - **刻意差异点（写进 `docs/03` 并加测试）**：现有菜单 `cmd_disabled` 对 `YAMD_CMD_AVAIL_EXPORT_ITEM` 会检查「该导出格式是否在当前自定义导出菜单中显示」，未勾选的格式在菜单里变灰。但用户在命令面板找导出命令正是为了「不用翻菜单也不用去自定义菜单设置」，因此在**命令面板里放宽 `AVAIL_EXPORT_ITEM` 这一项：只要 `yamd_app_command` 对该导出命令有真实实现（非 `AVAIL_LATER`），即使该格式未显示在导出菜单里也启用可执行**。执行时走正常 `yamd_app_command` 导出流程（若导出命令需要先保存路径或弹导出确认框，则弹出正常对话框，不做绕过安全提示的静默写盘）。
    - 执行前二次校验：鼠标点击/Enter 触发时再次调 `cmd_disabled_palette`，disabled 行一律不执行、不关闭 palette（保持打开让用户改选）。
  - 显示内容：左侧 `YAMD_T(entry->label)`（中文界面显示中文命令名），右侧实时快捷键标签通过 `yamd_keymap_binding(&shell->keymap, entry->id)` + `yamd_keymap_format_combo` 生成（与 `shell.c:321` 生成 `cmd_shortcut_label` 的现有做法一致，用户改键后命令面板显示自动同步，不读静态 `shortcut_str`）；`cmd_checked(shell, doc, entry)` 为真的项显示勾选标记（如行首 `✓` 或 CUI 勾选图标，避免布局复杂可用前缀文本并配 muted 样式）；`entry->menu` 对应的所属菜单名（File/Edit/View/Format/Help 经 `YAMD_T` 翻译，`YAMD_CMD_MENU_NONE` 的不显示菜单标签）作 muted 副标签。禁用行用 muted 颜色绘制（若用 alpha 处理 `CUI_COLOR_*` 必须先 `cui_color_of`）。
  - 搜索与排序纯逻辑：query 为空时按 `yamd_cmd_table` 原表顺序列出全部收录项（含 disabled 原位置灰，最直观）。query 非空（首尾空白可 trim，大小写不敏感）时对每个 item 的多个匹配串打分取最高：
    1. `YAMD_T(entry->label)`（本地化中文/英文显示名，中文 UTF-8 子串直接命中）；
    2. `entry->label`（英文原名，防止英文记忆用户在中文界面搜 `Table` 找不到——额外支持！）；
    3. `yamd_cmd_name(entry->id)`（kebab-case，如 `insert-table`）以及把 `-` 换成空格的形式（如 `insert table`），让搜 `codeblock`/`code block` 都能中；
    4. 少量静态别名关键词表（在 `shell.c` 静态 `const` 数组 `{cmd_id, "keywords"}`，如 Bold→`b jiaku 加粗`，Table→`table biaoge 表格`，Command Palette 自身已排除，Backlinks→`backlink fxl 反向链接`，Multi cursor 无独立命令则不强加）。
    打分分层：忽略大小写精确相等(1000) > 前缀匹配(800) > 子串匹配(600，起始位置越靠前越高) > `yamd_workspace_fuzzy_score` 非负匹配(0..200 映射)。同分按 `yamd_cmd_table` 原索引稳定排序（用稳定插入排序或带原索引 tie-break 的比较器，结果总数 ≤ 命令表规模百级，稳定排序零成本）。`palette_selected` 始终指向**过滤结果中第 k 个位置**，query 输入变化（`input_flags & CUI_CHANGED`）时重置 `palette_selected = 0`。
- 导航与执行闭环：
  - `Up`/`Down`：**跳过 disabled 项**循环移动（找到下一个 enabled 索引才停；若过滤结果全 disabled 则选中态不动或停在 -1，Enter 无效）。鼠标悬停/点击 disabled 行不触发。
  - 触发执行（Enter `input_flags & CUI_SUBMITTED` 或点击 enabled 项）：
    1. 先把选中命令 `target_cmd` 存入局部变量（若为 disabled 直接忽略）；
    2. **先关闭命令面板**：把 `shell->palette_open` 置 false，并正常结束本帧 `cui_dialog_begin` 对应的 `cui_dialog_end`（参照 `build_quick_open` 里 Enter 选中项如何关闭 dialog——`cui_dialog_begin(ctx, ..., &shell->palette_open, &opts)` 内部若要求调 `cui_close_dialog` 才完全清理 CUI modal 状态，执行时先读 `build_quick_open` 选中分支与 `cui_dialog_begin` 头注释**按现有 quick_open 完全相同的方式关闭**；可在 palette 内设置 `shell->palette_chosen = target_cmd` 并设 `palette_open = false`，让关闭/弹层收尾与 quick_open 同构）；
    3. 通过 `yamd_shell_build` 的返回值返回 `target_cmd`（`yamd_shell_build` 返回类型 `yamd_shell_command`，内部用 `chosen` 局部变量返回，确认 `take_shortcut` 只在 `chosen == YAMD_CMD_NONE` 时才覆盖——已核实约 8557 行逻辑如此）。链路：`yamd_app_frame` 返回该命令 → `main.c`（约 95 行）对每帧返回命令调用 `yamd_app_command(app, cmd)`。因此**走的就是与顶部菜单点击完全一致的 `yamd_app_command` 执行路径**，`Quick Open` 选中后自然打开 `quick_open_open`、`Preferences` 选中后自然打开 `preferences_open`、Bold 选中后正常插入粗体。
    4. 检查 `yamd_app_command` 的 modal 守卫：已验证它内部各 case 会检查 `quick_open_open`、`preferences_open` 等其它弹窗旗标——因为我们**先关了 `palette_open` 再返回 `chosen`**，所以不会把新弹窗或文档修改挡在 modal 守卫外。命令执行完后若未打开新 modal/对话框，确保画布焦点归还（`canvas_focus_pending` 或现有菜单命令执行后的焦点路径），并用测试断言执行 Bold 后下一帧直接打字进入文档。

## Invariants

以下性质在**每一个 Step 完成后**都必须成立（每一步 Verification 都要验证相关子集）：

1. **每步独立可构建、可测试**：`cmake --build build-release --parallel` 以 0 退出码成功，`/W4 /WX` 无警告；`ctest --test-dir build-release --output-on-failure` 全绿（含既有测试与新增测试）。任何中间步骤留下的 `main` 本地提交都不是不可编译的半成品（含菜单项可点但无反应——新菜单/命令 UI 接线与其 handler 必须同步完成）。
2. **分层纯净**：`yamd_core`（含新增的 `caret_set`、`md_link`、`backlink_index`、`slash_menu` 与 `support/path` 扩展）不 `#include` CUI 头文件、不调用 `YAMD_T` 或任何 CUI API；后台 worker 线程函数体内无 `YAMD_T`、无 UI/CUI 调用。
3. **跨平台声明与枚举稳定**：跨平台函数原型在头文件中无条件声明（不包在 `_WIN32` 里）；`yamd_command` 新增枚举一律紧插 `YAMD_CMD_COUNT` 前，不改变既有命令数值；`yamd_cmd_name` 对表内命令与 `YAMD_CMD_COMMAND_PALETTE` 全部有 kebab-case 映射；用户既有 `keybindings.jsonc`、`config.jsonc` 和 session 文件读取兼容。
4. **标准格式与文件即数据**：双链落盘仅为标准 Markdown 行内链接 `[label](dest)`，斜杆块全部为既有 GFM/CommonMark/Mermaid fence/GitHub Alerts 语法；反向链接索引只驻留内存，不在用户工作区写任何 sidecar 数据库或缓存文件；不改写无关段落字节，保留文档原有 EOL 风格（`doc->eol`）。
5. **UTF-8 与撤销安全**：所有替换区间端点落在 UTF-8 字符边界；非法 UTF-8 或非边界请求在改 buffer 前整体拒绝；多光标一次批量编辑在文档与撤销栈上表现为一笔逻辑事务（除 `edit_serial`/`revision` 按底层 piece 递增外，撤销字节统计与 `undo_limit_steps`/`undo_limit_bytes` 裁剪仍正常），Ctrl+Z/Ctrl+Y 后文本与光标集精确往返。单光标既有所有编辑与撤销行为零回归。
6. **HTML 导出与增量解析零回归**：共享锚点模块上线后，`yamd_md_render_html` 输出（标题 `id`、TOC `href`、渲染 golden）逐字节保持不变；`doc_view` 增量同步长度恒等式 `source_len - (edit_end_old - edit_start) + (edit_new_end - edit_start) == doc->len` 在批量编辑后成立，不破坏 `yamd_md_update` 增量路径。
7. **工作区与用户数据零误伤**：任何步骤后 `git status --short` 中 `.gitignore` 的本地 `videos/` 修改以及原有未跟踪项仍在且内容未被改动；严禁 `git add -A`、`git clean`、强推、移动或删除已发布 tag、推送远端（未经用户确认）。
8. **事件与焦点卫生**：新浮层（多光标预览、wiki、slash、palette）不引起空闲自维持重绘（连续空跑 `yamd_ui_begin/end` 帧时文档 `revision`、滚动位置保持不变，无额外 `cui_request_redraw` 自触发）；中文 IME 输入文本在弹层中进入 query 而不误写正文（palette）或误加自动括号（wiki/slash）；弹层点击不穿透画布移动光标。
9. **i18n 与追溯闭环**：新增用户可见英文标签全部有 `i18n_zh.inc` 按 `strcmp` 排序的中文条目且测试覆盖；新增 FR 行用 6 列格式、FR 域段全字母符合 `FR-[A-Z]+-\d+`；FR↔TC 追溯文件只在 Step 11 通过官方 Python 脚本重新生成，不手改统计。
10. **Step 提交粒度与回滚**：每步在本地 `main` 单独提交（提交信息建议 conventional/项目现有风格，如 `feat: ...` 或仓库中文/英文现有风格，参照 `git log -5`），只暂存本步文件清单；用户未确认前不执行 `git push`。

## Agent Autonomy Boundary

按可逆性划分。执行者必须严格遵守：

**Autonomous（无需询问，直接执行）：**
- 按步骤修改/新建仓库源码、头文件、测试文件、构建脚本与 `docs/`、`tasks/` 文档（仅限步骤列出的文件范围）。
- 本地 `cmake` 构建、`ctest` / `yamd_tests` 测试、运行 `tools/verify/m11_traceability.py` 生成追溯文档。
- 在 `realtest/docs/wf-feature-test/` 下新建本任务专用测试文档并在测后清理这些**自建**临时文件（用户既有 `realtest/` 内其它文件一律不动）。
- 为验证 `m11` 等 Python 脚本用临时目录存放 `--out` JSON 与 run-log。
- 每步验收通过后用 `git add -- <本步明确文件列表>` 和 `git commit` 创建**本地**提交；失败回滚时用 `git revert --no-edit <本步commit>` 或 `git restore --source=HEAD -- <本步受控文件>`（仅限本步自己改过且未包含用户先前未提交改动的受控文件——若某受控文件在本步开始前已有用户未提交修改，则不得用 `git restore` 整文件覆盖，只能用补丁反做本步改动）。

**User-confirmed（执行前必须征得用户明确同意）：**
- 任何 `git push`（包括推 `main`）、创建/推送 tag、创建或上传 GitHub Release、运行 NSIS 打包替换发布物。
- 删除、移动、重命名用户的任何既有文件或未跟踪目录（含 `.screenshots/`、`realtest/` 下用户既有内容、两份 `docs/handoff-v0.3.*.md`、`.mp4`、`.miora`），或覆盖 `%APPDATA%\YaMD\config.jsonc` 后未还原。
- 修改 git 全局/仓库 `user.name`、`user.email`、remote URL、切换默认分支。
- 删除系统/用户进程或结束非本 agent 启动的 YaMD 实例（真机测试若检测到用户已开 `yamd.exe` 占用配置/窗口，先提示或另用沙箱配置启动，不强行杀掉用户窗口）。
- 计划范围外的大重构（影响 >50% 剩余步骤的范围变化，按 Operational References 询问用户是继续改计划还是另立新计划）。

## Prescription Calibration

- **Zero freedom（零自由裁量，照字面执行）**：
  - 构建/测试/追溯脚本命令、仓库与构建目录绝对路径（`D:\projects\YaMD`、`build-release`、`D:\projects\YaMD\build-release\bin\yamd.exe`）。
  - Git 安全约束（禁止 `git add -A`、禁止未确认 push/tag/release、保护未跟踪文件清单）。
  - 新命令枚举插入位置（`YAMD_CMD_COUNT` 紧前）、`shell_table_modal` 与侧栏范围校验点、`app->tasks` 队列隔离规则、worker 禁用 `YAMD_T`/CUI、头文件原型不包 `#ifdef _WIN32`。
- **Low freedom（方案与边界指定，代码组织可微调）**：
  - 各模块接口的具体函数名参数（本计划给出的签名是推荐契约，执行者可按仓库命名风格微调形参顺序，但语义与纯函数/线程约束不得变）、结构体内部字段布局（除本计划显式固定供跨步引用的字段名外，如 `wiki_open`、`slash_open`、`palette_open` 等指定名不可改名）。
  - 步骤内测试用例的具体拆分函数、临时测试辅助函数命名；本计划指定的 TC 前缀（`TC-MC-`、`TC-DL-`、`TC-SL-`、`TC-CP-`）优先使用。
- **High freedom（目标达成即可）**：
  - 具体函数体内 C 实现、commit message 措辞、注释风格（与相邻文件保持一致）、UI 配色具体间距（遵循 `docs/03` 与现有 emoji/quick-open 面板视觉一致即可）。

---

## Steps

### Step 01: 多光标核心模型与批量事务/撤销内核 [x]

**Size**: L
**Agent**: strongest

**Context** (cold-start brief):
- 仓库 `D:\projects\YaMD` 是纯 C + CUI 渲染的 Markdown 编辑器（当前 v0.3.23）。`src/core/doc.h` 的 `yamd_doc` 当前只有单一 `size_t caret, anchor`（`doc.h:46–47`），缓冲用 piece tree 存储；所有编辑通过 `doc.c` 内的 `replace_range(yamd_doc *doc, size_t start, size_t end, const char *text, size_t len, int move_caret)`（约 798–838 行）落到 `pieces_replace` + `doc_after_replace`，并把 `yamd_pending_edit {start, removed, inserted}` append 到 `doc->open_txn->edits`。
- 已核实关键源码坐标（基于当前 `main`，行号允许小幅漂移，以符号名为准）：
  - `txn_new` / `txn_free` / `txn_reserve` / `txn_recount` / `pending_prepare` / `pending_append` / `pending_free` 在 `doc.c` 前部（约 400–446 行）；`struct yamd_txn` 定义用全局搜索 `struct yamd_txn {` 定位（含 `edits`、`count`、`merge_key`、`time`、`bytes`、`caret_before/after`、`anchor_before/after` 等字段）。
  - `txn_can_merge`（`doc.c:502–518`）目前第 505 行 `if (t->count != 1 || last->count == 0) return 0;`；`YAMD_MERGE_INSERT`/`YAMD_MERGE_BACKSPACE`/`YAMD_MERGE_DELETE` 为现有 merge key；时间窗口常量为 `YAMD_UNDO_MERGE_SECONDS`（读定义确认数值）。
  - `txn_absorb`（520–533）把 `t->edits` 原顺序搬入 `last->edits` 并更新 `last->time/caret_after/anchor_after` 与 `bytes`；`txn_free` 释放 edits 字符串与结构体。
  - `yamd_doc_begin_transaction`（546–550）不可嵌套（`if (doc->txn_open) return;`）；`yamd_doc_end_transaction`（552–567）在 561–562 行把当前 `doc->caret/anchor` 写入 `t->caret_after/anchor_after` 后尝试 merge 或 `push_undo`；`t->count == 0` 直接 `txn_free` 丢弃。
  - `replace_range`（798–838）：`move_caret == 0` 时（即 `yamd_doc_replace` 路径，约 981 行）用 `map_offset` 平移 `doc->caret/anchor`，每片递增 `edit_serial` 和 `revision`、设 `edit_incremental = 1`、`edit_start = start`、`edit_end_old = end`、`edit_new_end = start + len`、`modified = 1`。
  - `yamd_doc_undo`（986–1010）逆序 `i = count-1..0` 对 `e` 调 `apply_raw(doc, e->start, e->start + e->inserted_len, e->removed, e->removed_len)` 后设 `doc->caret = t->caret_before`；`yamd_doc_redo`（1012–1029）正序 `i = 0..count-1` 调 `apply_raw(doc, e->start, e->start + e->removed_len, e->inserted, e->inserted_len)` 后设 `doc->caret = t->caret_after`。`apply_raw` 内部也会改 `doc->caret` 并递增 `edit_serial`。
  - `yamd_doc` 增量字段消费方在 `src/shell/doc_view.c`：先检查 `doc->edit_incremental` 与长度恒等式 `view->source_len - (doc->edit_end_old - doc->edit_start) + (doc->edit_new_end - doc->edit_start) == doc->len` 以及 `doc->edit_end_old <= view->source_len`，满足才调 `yamd_md_update(view->md, text, doc->len, doc->edit_start, doc->edit_end_old)`。
  - 字素/UTF-8 工具：`src/core/grapheme.h` 的 `yamd_grapheme_next/prev/is_boundary`，`src/core/utf8.h` 的 `yamd_utf8_valid`、`yamd_utf8_prev`；行列工具 `yamd_doc_line_start(doc, line_1based)` 与 `yamd_doc_line_col(doc, offset, &line, &col)`。
  - 内存失败注入先例：在 `src/core/` 内搜索 `fail_alloc`（如 `md.c` 的 `md_test_fail_alloc_after` 测试钩子）仿照实现，供分配失败原子性测试用。
- 测试框架：`tests/test.h` + `tests/test_main.c`（`extern const yamd_test_suite ...` + `k_suites[]`）+ `tests/CMakeLists.txt`（`yamd_tests` 源列表）。`k_cases[]` 项必须是**普通结构体字面量** `{ "TC-XXX-001", "中文描述（含预期）", level, case_fn }`（level 1..6），`parse_tests` 脚本只识别该字面量形式。新套件用 TC 前缀 `TC-MC-`（已全局查重未占用），FR 编号 `FR-WYS-024` 同时写进 `k_cases` 描述字符串和测试函数体注释里。
- 根 `CMakeLists.txt` 约 116–211 行是 `yamd_core` 的源列表；`yamd_core` 不链接 CUI。本步全部纯核心，不碰 `src/shell/`。

**Tasks**:
1. [guided] 新建 `src/core/caret_set.h` 与 `src/core/caret_set.c`，实现纯数据类型与函数：
   - `yamd_caret_range { size_t anchor, caret; }`、`yamd_caret_set { yamd_caret_range *items; size_t count, cap; }`，宏 `#define YAMD_MULTI_CARET_MAX 4096`。
   - API：`yamd_caret_set_init`、`yamd_caret_set_free`、`yamd_caret_set_clear_to_single(set, anchor, caret)`、`yamd_caret_set_clone`、`yamd_caret_set_reserve`、`yamd_caret_set_normalize(set, text, len)`（钳制到 `0..len`，非字符边界回退到前一字节边界——保证 UTF-8 边界；按 `min(anchor,caret)` 升序稳定排序、完全相同区间去重、若归一后 `count == 0` 自动补一个 `(0,0)` 保持恒 ≥1 元素；`normalize` 同时提供 `keep_order` 变体或 flag 以支持保留主光标 `items[0]` 顺序：实现时增加 `int preserve_primary` 参数——`preserve_primary != 0` 时先把 `items[0]` 放到首位，其余排序去重且与 `items[0]` 完全重合的丢弃），`yamd_caret_set_sort_ranges`（供批量替换按选区起点排序），返回 `int` 表示分配是否成功。上限超过 `YAMD_MULTI_CARET_MAX` 由调用方拒绝或函数内拒绝返回 0。
2. [exact] 扩展 `yamd_doc`（`src/core/doc.h`）与内部实现（`src/core/doc.c`，必要时 `doc_internal.h`）：
   - `yamd_doc` 增加 `yamd_caret_set cursors;`（初始化在 `yamd_doc_init`：`memset` 已清零，显式调 `yamd_caret_set_clear_to_single(&doc->cursors, 0, 0)`；释放必须在 `yamd_doc_free` 调 `yamd_caret_set_free(&doc->cursors)`——同时全局搜索 `memcpy`/`malloc(sizeof(yamd_doc))`/结构体整体拷贝 `yamd_doc` 的位置，确认没有按值拷贝 `yamd_doc` 的代码！若有按值拷贝点必须改为深拷贝 `cursors.items` 或改走指针，写入本步完成记录）。提供 `yamd_doc_cursors(const yamd_doc *doc)` 与 `yamd_doc_set_cursors(yamd_doc *doc, const yamd_caret_set *set)`（设值并同步主镜像 `doc->caret/anchor`）以及内部 `doc_sync_cursors_from_pair`。
   - 在 `replace_range` 外层 public 入口（`yamd_doc_insert`、`yamd_doc_backspace`、`yamd_doc_delete`、`yamd_doc_replace`、`yamd_doc_set_text*` 等）中：非批量内部调用完成编辑后把 `doc->cursors` 同步为单光标 `(doc->anchor, doc->caret)`（实现方式：设一个内部 static 函数 `replace_range_internal(..., int from_batch)` 或给 `yamd_doc` 加内部 `int batch_depth` 计数，批量期间不折叠，循环结束后统一折叠/写回——推荐 `replace_range` 保持不动，批量内部直接调用 `replace_range(doc, ...)` 的 static 本体并在 `yamd_doc_replace_many` 结束后统一写回 `cursors`；而单光标 public API 末尾统一调用 `doc_cursors_collapse_to_pair(doc)` 覆盖 `cursors`）。撤销/重做循环后同样写回对应快照并同步主镜像。
3. [guided] 扩展 `struct yamd_txn` 存前后光标集快照：
   - 增加动态数组字段 `yamd_caret_range *before_cursors, *after_cursors` 与 `size_t before_cursor_count, after_cursor_count`（为减少 `txn_new` 分配失败面，也可让快照在 `begin_transaction` 成功建立后惰性分配；所有分配失败点必须安全回滚不泄漏）。`txn_new` 或 `yamd_doc_begin_transaction` 在快照非空时拷贝当前 `doc->cursors`（若 `doc->cursors.count == 0` 则用 `(doc->anchor, doc->caret)` 单元素），`txn_free` 释放快照内存并计入 `t->bytes` 或内存统计（`bytes` 计入 `sizeof(yamd_caret_range)*(before+after)` 更精确反映内存占用，`txn_recount` 同步计算），`yamd_doc_end_transaction` 填 `after_cursors`。
   - `txn_absorb`：合并成功时把 `last` 的 `after_cursors` 替换为 `t` 的 `after_cursors`（深拷贝或转移所有权并更新 `after_cursor_count` 与 `bytes`/`txn_recount`）。
   - `yamd_doc_undo` / `yamd_doc_redo`：在 piece 循环结束、现有 `doc->caret = t->caret_before/after` 赋值处改为：若有 `before/after_cursors` 且 count>0 则深拷贝（在循环前先 `malloc` 好目标数组以避免应用完 piece 后 OOM 导致光标未恢复）恢复 `doc->cursors` 并设主镜像 `items[0]`；否则按旧逻辑恢复单 `caret_before/after` 并 `clear_to_single`。
4. [guided] 实现 `int yamd_doc_replace_many(yamd_doc *doc, const yamd_caret_set *ranges, const char *const *texts, const size_t *text_lens)`（声明在 `doc.h` 并写注释说明契约）：
   - 按 Design Decisions D3 严格执行：参数与 UTF-8 边界/合法性预检（失败立即返回 0，零改动）；内部拷贝排序去重并检测区间重叠冲突（重叠非空区间、或插入点落在他人选区内部返回 0）；计算原始坐标 `min_start`、`max_end` 与总 `delta_sum`；`doc->open_txn` 不存在则本函数开临时事务（`own_txn = !doc->txn_open`），先为所有 N 片预分配 `pending_prepare` 与 `txn_reserve`（任一失败释放全部 `pending` 返回 0，若 `own_txn` 调 `yamd_doc_end_transaction` 使空事务自动丢弃）。
   - 从右到左循环应用 N 片（`pieces_replace` + `pending_append` + `doc_after_replace`，注意维持 `doc->edit_*`/`revision`/`modified` 与 `replace_range` 相同的更新规则；`edit_serial` 每片递增可接受，也可循环结束统一设合并 dirty 区间后不再覆盖 `revision` 最终值）。
   - 循环结束统一覆写 `doc->edit_incremental = 1`、`doc->edit_start = min_start`、`doc->edit_end_old = max_end`、`doc->edit_new_end = (size_t)((ptrdiff_t)max_end + delta_sum)`（断言 `edit_end_old >= edit_start` 且长度恒等式成立），计算每个输入光标的最终 `(anchor', caret')`（落在新替换文本末尾），写回 `doc->cursors`（保留主光标顺序）并同步 `doc->caret/anchor`，最后若 `own_txn` 调 `yamd_doc_end_transaction` 提交。全程不得改变 `doc->eol`。
5. [guided] 新增 merge key `YAMD_MERGE_MULTI_INPUT`（追加枚举值）并改造 `txn_can_merge` / `txn_absorb`：
   - 将 `doc.c:505` 的 `if (t->count != 1 || last->count == 0) return 0;` 调整为：若 `t->merge_key == YAMD_MERGE_MULTI_INPUT` 走专门判断分支；其它 merge key 保持原逻辑逐字不变。
   - 专门分支按 D4 校验：`last->merge_key == YAMD_MERGE_MULTI_INPUT`、`N = last->after_cursor_count` 且 `N > 1`、两事务 `count` 均为 `N` 的整数倍、均 `txn_pure_insert`、时间差在 `YAMD_UNDO_MERGE_SECONDS` 内、取 `last` 末尾 `N` 个 edit 与 `t` 全部 `N` 个 edit 按位置槽位配对后每个槽位满足 `ne.start == le.start + le.inserted_len` 且两边槽位偏移对应关系一致（实现方法：因为每批内部都是按**从右到左原始坐标降序**存入 `t->edits`，最近 `N` 个 edit 与 `t` 的 `N` 个 edit 都按同一降序排列，第 `j` 个直接一一比较位置相邻即可——条件写明「本函数产生的多光标事务 edits 恒按原始坐标降序存储」，若首槽配对不成立则不合并）。
   - `txn_absorb` 中 `t->count` 个 edit 按原顺序 append 已满足逆序撤销正确性（不同槽位区间互不重叠，同槽位内新插入在上次插入右侧，逆序先撤最新右侧插入完全还原）。
6. [guided] 在 `src/core/doc.c` 加仅测试可见的分配失败注入钩子（仿 `md.c` 的 `*_test_fail_alloc_after` 模式，声明放 `src/core/doc.h` 的注释「test hook」区或 `doc_internal` 测试头），覆盖 `caret_set` 克隆、`txn` 扩展、`pending_prepare` 预分配失败路径，保证测试能验证失败时文档字节与历史计数完全不变。每次测试结束务必把钩子复位为 0。
7. [exact] 新建 `tests/suite_caret.c`，导出 `const yamd_test_suite suite_caret`（结构名参照现有 `suite_*.c` 尾部定义，先读一个现有 suite 头部与尾部确认 `yamd_test_suite` 字段名与 `k_cases` 写法），登记进根 `CMakeLists.txt`（`src/core/caret_set.c` 加入 `yamd_core`）、`tests/CMakeLists.txt`、`tests/test_main.c`。用例覆盖（编号 `TC-MC-001` 起，全部在描述与函数体注释带 `FR-WYS-024`）：
   - normalize 钳制、UTF-8 中文/emoji 边界对齐、去重、空集回单光标、`preserve_primary` 保持主光标在 `items[0]`；
   - 单光标旧 API（insert/backspace/delete/replace/set_text/undo/redo）后 `cursors.count == 1` 且与 `doc->anchor/caret` 一致（兼容守卫）；
   - 中文 + emoji + CRLF 混合文档 5 光标分散在不同行/选区的 `replace_many`：文本精确等于预期、每个光标落在各插入文本末尾、`doc->eol` 保持 CRLF、`edit_start/edit_end_old/edit_new_end` 满足长度恒等式且 `edit_end_old <= 旧长度`、`edit_incremental == 1`；
   - 重叠非空选区与超界/非 UTF-8 边界/非法 UTF-8 文本输入拒绝且 buffer、`revision`、`edit_serial`、`undo_count` 全部不变；
   - `yamd_md_parse`（或 `doc_view` 同步辅助，若在 core 测试里直接用 `yamd_md_parse` 对比全量重解析树与增量 `yamd_md_update` 后树）验证合并 dirty 区间后的 Markdown 解析树与全量 `yamd_md_parse` 完全一致（可序列化节点类型+范围+文本比对，或借助现有 `suite_md` 中的增量对比测试辅助函数——先搜 `yamd_md_update` 在 `tests/suite_md.c` 的现有断言辅助复用之）；
   - 一次批量编辑 Ctrl+Z 完整恢复原文与完整前光标集，Ctrl+Y 恢复替换后文本与后光标集；
   - 连续 5 次多光标纯输入（无选区）合并为一个撤销步：第 1 次 Ctrl+Z 一次撤掉 5 轮所有光标的字、光标集回到第 1 轮输入前；中间插入一次 Backspace 后再连续输入 3 次：Backspace 不并入插入合并，再按一次 Ctrl+Z 只撤 3 次输入，再按一次只撤 Backspace；跨超过合并时间窗口不合并（测试直接构造 `t->time` 间隔或 mock 时间——读 `txn_new` 时间来源确认是否可用测试钩子或直接调内部时间函数，避免测试 `Sleep` 拖慢套件）；
   - 分配失败注入：对预分配第 1、第 k、最后一片分别注入失败，断言文档文本、长度、`undo_count`、`cursors` 与未注入时原始状态逐项相等；
   - 两个 `yamd_doc` 实例交叉编辑光标集互不影响，`yamd_doc_free` 无泄漏；
   - L2 固定种子 PRNG 差分测试（约 300 轮随机操作，控制在 <2 秒内跑完，远低于 CTest 300s 超时）：维护朴素字符数组模型与朴素光标列表，随机执行多光标插入/删除/选区替换、单光标编辑、undo/redo，每轮断言 `yamd_doc` 文本字节与朴素模型完全相等、光标集合（normalize 后）一致，且全程任意 offset 的 UTF-8 合法性成立。

**Rollback**:
- 本步独立本地提交后若发现核心问题：未提交时仅对本步修改的受控文件 `git restore --source=HEAD -- src/core/doc.h src/core/doc.c src/core/doc_internal.h CMakeLists.txt tests/CMakeLists.txt tests/test_main.c`（执行前 `git diff --stat` 确认这些文件在本步开始前是干净的——若开始前已有用户未提交修改则禁用该命令，改用补丁反做），并仅删除本步新建的 `src/core/caret_set.c`、`src/core/caret_set.h`、`tests/suite_caret.c` 三个自建文件；已提交则用 `git revert --no-edit <step01_commit>`。回滚后重跑 `cmake --build build-release --parallel` 确认恢复可编译。

**Verification** (minimum coverage — executing agents should add boundary, round-trip, and edge-case tests beyond this list):
- [x] Automated: `cmake --build build-release --parallel`
- [x] Automated: `build-release/bin/yamd_tests.exe --filter TC-MC-`
- [x] Automated: `build-release/bin/yamd_tests.exe --filter TC-WYS`（确认既有文档编辑/撤销无回归）
- [x] Automated: `ctest --test-dir build-release --output-on-failure`（全量含 fuzz 与超时门禁；失败集合与基线完全一致，见 Progress Log）

**Exit criteria**:
- `yamd_core` 编译链接通过且不引用 CUI；`yamd_doc` 在所有单光标与批量路径下 `cursors` 与主镜像一致；`yamd_doc_replace_many` 在重叠/非法 UTF-8/OOM 注入下原子拒绝，成功时一次撤销完整恢复文本与光标集、合并 dirty 区间长度恒等式成立且增量解析结果与全量解析等价；`TC-MC-` 全绿，全量 `ctest` 通过，本步以单一独立本地提交落地且未裹挟用户既有未提交改动。

---

### Step 02: Alt 拖动列放置、多光标绘制、输入/删除/粘贴与中文输入法接线 [x]

**Size**: L
**Agent**: strongest

**Context** (cold-start brief):
- 前置 Step 01 已提供：`yamd_doc` 的 `cursors`（`yamd_caret_set`，`items[0]` 为主光标且与 `doc->caret/anchor` 镜像一致）、`yamd_doc_cursors`/`yamd_doc_set_cursors`、`yamd_doc_replace_many`、`YAMD_MULTI_CARET_MAX = 4096`、D4 的多光标纯插入撤销合并。单光标 public 编辑 API 会自动折叠光标集。
- 本步要把多光标接入真实窗口交互层（`src/shell/`）。关键代码位置（基于当前 `main`）：
  - `src/shell/shell.c`：
    - `paint_caret`（约 108–123 行）：签名 `static void paint_caret(void *user, yamd_canvas *canvas, double scale, double origin_y)`，通过 `yamd_doc_view_caret(&shell->view, shell->view.caret, &x, &y, &h)` 取主光标位置，`yamd_canvas_fill(canvas, x*scale, (y-origin_y)*scale, 2*scale, h*scale, ink)` 绘制；第 115 行附近有 `if (!shell->caret_blink_on) return;`（次光标必须画在 blink 判断之前，让次光标常显或仅主光标闪烁——定稿**主光标闪烁、所有非主光标常显**，且次光标绘制放 blink 早退**之前**，并先裁剪 `(y - origin_y)` 超出画布可视高度则跳过）。该 overlay 在第 381 行 `shell->view.overlay = paint_caret` 注册。
    - `shell_wants_key`（约 429–462 行）：`ev->alt` 返回 0（留给菜单栏助记），F10 也返回 0；`yamd_keymap_has_hotkey` 有绑定返回 0。Alt 单独松开/Alt+助记字母触发菜单栏是 CUI 层行为（`third_party/cui/include/cui/cui.h:3632` 附近注释、`cui_app_win32.c` `WM_SYSKEYUP`/`VK_MENU` 处理）——Alt+drag 后松开 Alt 是否误激活菜单栏属**本步真机必查风险项**。
    - 鼠标状态机在 `yamd_shell_build` 内（约 8238–8320 行）：`press_in_canvas`、`press_pending`、`press_active`、三击 `press_clicks`、`click_pending`；渲染态命中 `yamd_doc_view_hit(&shell->view, x, y + yamd_doc_view_scroll_y(&shell->view), ...)`（注意 `y` 加 scroll 偏移）。源码态命中 `int yamd_editor_hit(yamd_editor_view *view, cui_ctx *ctx, const yamd_doc *doc, float x, float y, size_t *offset)`（`editor_view.h:113`）；源码态光标绘制在 `src/shell/editor_view.c`（能拿到 `const yamd_doc *doc`，现有单光标绘制代码块可直接复用画次光标/次选区）。
    - `update_ime_rect`（`shell.c` 约 4678 行）已用主光标设候选窗矩形，跟随 `doc->caret` 自动跟随主光标。`build_emoji_popup`（约 4499–4518）是 `cui_overlay_begin` 显式宽高浮层参考。`shell_table_modal` 在 `shell.c:4806`。
    - `yamd_ui_capture_keys(ui, canvas_id)` 在 `shell.c:8005` 附近无条件调用（前一行 `yamd_ui_set_key_filter(ui, shell_wants_key, shell)`）。命令可用性 `cmd_disabled`（约 490–515）与 `cmd_checked`、公开 `yamd_shell_command_enabled`（`shell.c:8573` 附近）。
  - `src/shell/doc_view.h` / `doc_view.c`：封装渲染态布局与 `yamd_doc_view_caret`、`yamd_doc_view_hit`、`yamd_doc_view_scroll_y`、`yamd_doc_view_sync`。`yamd_doc_view_caret` 是 `const yamd_doc_view *` 纯查询（不修改 caret）。
  - `src/shell/app.c`：
    - `route_input`（static，约 4748 行起）：`YAMD_UI_EVENT_KEY` 分支先处理 `app->shell.emoji_open` 拦截（ESC 关弹窗返回 1、Up/Down 移 `emoji_sel`、Enter/Tab 执行 `emoji_apply_selection` 返回 1，其它非 Backspace 键先关 emoji），再往下处理 `pending_bold`、`extend = ev->shift`、移动键、`handled`/`is_move` 与末尾 `emoji_refresh(app)`。`YAMD_UI_EVENT_TEXT` 分支在约 4961–4993：只读返回 1 → `pending_bold` 走 `yamd_format_insert_text` → 渲染态 smart_quotes/dashes 走 `yamd_edit_smart_punct_md` → `yamd_edit_auto_pair` → `yamd_editor_text(&app->doc, ev->text, ev->text_len)` → `yamd_app_title` + `emoji_refresh(app)`。
    - 剪贴板：`static char *paste_newlines(const char *text, size_t len, yamd_eol eol, size_t *out_len)` 把换行统一成 `doc->eol`；`static int clipboard_paste(yamd_app *app, int plain_only)` 处理剪贴板图片早退、无窗口报错、渲染态非 plain_only 经 `yamd_ui_clipboard_html` + `yamd_clipboard_html_to_markdown` 转 Markdown 再回退纯文本。`YAMD_CMD_PASTE` → `clipboard_paste(app, 0)`，`YAMD_CMD_PASTE_PLAIN` → `clipboard_paste(app, 1)`。Copy/Cut 在 `yamd_app_command` 的 `YAMD_CMD_COPY`/`YAMD_CMD_CUT` 分支（用 `Select-String` 搜 `YAMD_CMD_CUT` 定位具体剪贴板写入函数）。
    - `yamd_app_command`（`app.c` 约 6766 起）开头清 `message[0]`、非 Bold 清 `pending_bold`、只读且 `yamd_cmd_modifies` 拦截。
  - CUI 修饰键与测试注入（已核实源码）：`cui_key_mods(ctx)` 返回 `ui->mods`；`cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, down)` 不改 `ui->mods`；`cui_input_key(ctx, CUI_KEY_NONE, true, CUI_MOD_ALT)` 会把 `ui->mods` 设为 `CUI_MOD_ALT`（`CUI_KEY_NONE` 不触发任何 `kdown`/快捷键），配合 `cui_input_mouse_move` 和 `cui_input_mouse_button` 即可驱动真实 `yamd_shell_build` 鼠标分支，拖完用 `cui_input_key(ctx, CUI_KEY_NONE, false, 0)` 清零 mods。`CUI_MOD_ALT = 1<<2`。
  - 剪贴板无头测试：查 `tests/` 中现有 Ctrl+C/Ctrl+V/Copy 测试（搜索 `clipboard` 在 `tests/` 中的用法，或 `yamd_ui` 的测试剪贴板钩子/`yamd_app_clipboard_*` 封装），优先复用项目已有的测试剪贴板 mock/钩子；若现有测试直接依赖 Win32 OpenClipboard，在无头测试中用临时 `OPEN_CLIPBOARD` 可用性或抽出纯函数 `yamd_multicaret_plan_paste(const char *clip, size_t len, size_t cursor_count, yamd_eol eol, ...)` 测分发计划，并用小型 UI 测试覆盖接入层。

**Tasks**:
1. [guided] 在 `doc_view.h` / `doc_view.c` 增加非修改式列映射查询接口：
   `int yamd_doc_view_column_offset(const yamd_doc_view *view, int line_1based, double target_x, size_t *out_offset);`
   给定 1-based 行号与目标水平文档坐标 x（pt 单位），返回该行最接近 `target_x` 的字符边界 offset，**短行或超出该行文本宽度的 x 一律夹取到该行换行符之前的内容末端**（不包含 `\r`/`\n`），绝不返回下一行的偏移。内部复用现有 `yamd_doc_view_caret` 反向（hit-to-offset）的行内定位实现但**不修改 `view->caret`、`view->anchor`、`goal_x`、滚动位置等任何状态**（若内部复用函数有副作用，抽出纯几何计算核心）。同时把 `yamd_doc_view_caret` 文档内坐标与画布屏幕坐标换算封装成小 helper 供次光标绘制和 Alt+drag 预览共用。
   源码态列映射辅助放 `editor_view.h/.c`（或 `app.c` static 纯函数）：给定 `yamd_doc` 行号与逻辑字符列（`yamd_doc_line_col` 的 col 语义），从 `yamd_doc_line_start` 起按 `yamd_utf8` 字符步进 `col` 个字符（遇换行符停止）得到字节偏移，遇 emoji/组合字素边界若落在字素中间则回退到字素起点（用 `yamd_grapheme_is_boundary`）。
2. [guided] 在 `shell.h` / `shell.c` 实现 Alt+drag 鼠标状态机：
   - `yamd_shell` 增加 `int alt_drag_active; int alt_drag_started; size_t alt_drag_press_off; double alt_drag_press_x; double alt_drag_cur_x, alt_drag_cur_y;` 及预览光标集（`yamd_caret_set` 元素在 `yamd_shell` 释放函数中 free；找到 `yamd_shell` 的 init/free 函数——先搜 `yamd_shell_free`/`memset(shell` 确认清理位置，防泄漏）。
   - 在 `yamd_shell_build` 画布鼠标按下处理（约 8238–8320）最前面插入 Alt 分支：当左键刚按下、鼠标位置在画布文本区内、`(cui_key_mods(ctx) & CUI_MOD_ALT)` 非零且 `(cui_key_mods(ctx) & CUI_MOD_CTRL) == 0`、无 modal/picker、非特殊内联编辑捕获态时，进入 `alt_drag_active = 1` 并记录起始文档 offset 与文档坐标 x，**拦截本帧后续普通 click/drag/三击选区逻辑**（直接消费，不让普通拖拽状态机覆盖）。
   - `alt_drag_active` 期间每帧读 `cui_mouse_pos(ctx)` 与 `cui_mouse_down(ctx, CUI_MOUSE_LEFT)` 更新预览光标集（纯函数 `compute_alt_drag_carets` 抽出在 `shell.c` 顶部或独立小函数，便于直接单测）：把起点行号到终点行号间每一行生成一个 range；若横向偏移（`fabs(cur_doc_x - press_x)`）超过一个字符宽阈值（如 6pt）则首末行按实际两端点列形成选区、中间行按目标列段形成选区，否则全部纯插入光标；构建后经 `yamd_caret_set_normalize(..., preserve_primary=1)` 去重并保证拖动终点所在行光标排在 `items[0]`（主光标）。若行跨度产生的候选数超过 `YAMD_MULTI_CARET_MAX`，不部分应用，保持原单光标预览并在抬起时不提交。
   - 松开左键帧：若 `alt_drag_active`，把预览集（去重、count ≥ 1；若 count == 1 也合法落为单光标）通过 `yamd_doc_set_cursors(doc, ...)` 写回（同步 `doc->caret/anchor` 主镜像），清空 `alt_drag_active`、清 `shell->view` 相关普通拖拽标志（`press_active` 等按现有清法），设 `canvas_focus_pending` 保持画布键盘焦点，**消费本次抬起事件不触发普通点击定位**。同时清 `pending_bold` 与 `emoji_open`（互斥）。
   - 把「普通左键点击折叠回单光标」也接上：因为单光标点击最终走 `yamd_doc` 移动/设光标路径时不会自动清多光标（`cursors` 不在 doc 外代码改动时自动折叠），在 `yamd_shell_build` 非 Alt 的普通画布左键按下确认分支以及 `route_input` 普通移动键（无多光标特殊处理路径）入口调用一个统一 helper `collapse_cursors_to_main(yamd_doc *doc)`（若 `doc->cursors.count > 1` 则把 `cursors` 折叠为当前 `doc->anchor/caret`）。Esc 第一次折叠在 `route_input` KEY 分支处理（见任务 4）。
   - 真机 Alt 松开菜单助记风险处理：先不预先改 CUI 源码，在任务 9 真机实测中检查「按住 Alt 拖完松开鼠标 → 松开 Alt」后菜单栏是否残留助记高亮/焦点捕获。若实测发现确实误激活菜单栏，最小修复方案放在 `src/shell/app.c` 或 `ui_cui.c`（记录一次 `alt_drag_just_released_alt` 标志，消费掉松开 Alt 触发的菜单激活键/助记序列，**不要修改 `third_party/cui` 源码**以免破坏 submodule 整洁；若 CUI 提供了抑制菜单激活的公开 API 优先用 CUI API），并在 Review Log 记录现象与修复。该项是 Step 02 真机 Exit criteria 硬门禁。
3. [guided] 多光标绘制（渲染态 + 源码态）：
   - 渲染态 `paint_caret`：在 `if (!shell->caret_blink_on) return;` **之前**遍历 `doc->cursors`（需要从 `shell->view` 或 frame 拿到 `const yamd_doc *doc`——先确认 `yamd_doc_view` 结构里是否存有 `const yamd_doc *doc` 指针，若无则在 `yamd_shell` 缓存当帧 `const yamd_doc *frame_doc` 由 `yamd_shell_build` 同步，供 `paint_caret` 读取）：跳过主索引 0（主光标沿用现有 blink 绘制），对 `i = 1..count-1` 用 `yamd_doc_view_caret(&shell->view, c->caret, &x, &y, &h)` 取位置（若 `anchor != caret` 非空选区可画一条窄高亮条或直接画 caret 竖线，MVP 统一画 `2*scale` 宽竖线，色用 `YAMD_THEME_TEXT` 配 `cui_alpha(cui_color_of(...))` 降一点透明度如 0.85 或全不透明，裁剪视口外 `y - origin_y < 0 || > view_height` 跳过），**禁止在 paint 里调 `cui_request_redraw`**。
   - 源码态 `src/shell/editor_view.c`：找到现有画单光标 caret 的绘制代码块（`yamd_editor_paint` 内），在画完主光标后遍历 `doc->cursors` 的非主元素，复用同一套单 offset → 屏幕 (x,y,h) 的计算函数绘制 `2pt` 竖线与（若有非空选区）选区背景（颜色用源码态现有选区色或 theme 色，注意 `cui_color_of`）。无头窗口测试若能通过 `record` 接口统计绘制矩形或直接把「按行/offset 计算 caret 屏幕矩形」抽成纯 helper 单测——优先抽纯 helper 断言次光标行位置与主光标计算互不干扰。
4. [guided] `src/shell/app.c` 多光标输入、导航、收敛与命令保护：
   - 加 static helper `static int mc_active(const yamd_app *app, const yamd_doc *doc)`：`doc->cursors.count > 1 && !yamd_doc_readonly(doc)`（只读时光标集可存在但修改函数不执行）；以及 `collapse_cursors_to_main(yamd_doc *doc)`。
   - `route_input` KEY 分支：
     - 最前处理多光标下的 `ESC`（仅当无 modal、`wiki_open/slash_open/emoji_open` 等浮层均已关闭时）：若 `doc->cursors.count > 1` 则折叠到主光标、`yamd_app_title` 不必（没改文档）、返回 1 消费本次 Esc；再次按 Esc 走原逻辑。
     - 若 `mc_active` 且无 modal/弹层：拦截 `BACKSPACE`、`DELETE`、`ENTER`、`LEFT`/`RIGHT`/`UP`/`DOWN`/`HOME`/`END`（含 `ev->shift` 扩展）返回 1 并统一走多光标批量路径；其中 Backspace/Delete 每次按键单独一次 `yamd_doc_replace_many`（不合并，D4 已定）；纯插入型 `TEXT` 在 TEXT 分支处理（D4 合并）。其他键（如 Ctrl 组合键）落到下方快捷键/命令处理，但除白名单外命令在 `yamd_app_command` 前折叠。
     - 具体移动与删除规则按 Design Decisions D7（Backspace 用 `yamd_grapheme_prev` 删一字素、Delete 用 `yamd_grapheme_next` 删一字素、非空选区优先删选区；零删除区间的光标片段可保留 `len=0` 批量跳过并由 `replace_many` 原样映射；Enter 插 `doc->eol` 字符串；Left/Right/Home/End/Up/Down 在 CPU 纯函数 `compute_mc_move(doc, cursors_in, key, extend, rendered_view_or_null, out_cursors)` 中计算并 `yamd_doc_set_cursors` 写回，**不修改文档文本**、不产撤销步；移动后统一清 `view.goal_valid` 或按现有移动惯例设目标列，滚动跟随主光标复用现有按键移动后的 `scroll_to_caret`/`follow` 调用）。
     - `route_input` 中凡单光标移动分支（不在 `mc_active` 拦截范围内的，如 Ctrl+Arrow、PageUp/PageDown）：若 `doc->cursors.count > 1` 先 `collapse_cursors_to_main` 再走原有移动逻辑（保证光标集折叠与主光标一致）。
   - `route_input` `YAMD_UI_EVENT_TEXT` 分支：放在 `pending_bold` / smart punct / `yamd_edit_auto_pair` **之前**：若 `yamd_doc_readonly(doc)` 返回 1（保持现有只读拦截）；若 `doc->cursors.count > 1`：清 `pending_bold`、关 `emoji_open`，为每个光标构造 `(anchor, caret)` 到同一 `ev->text`（长度 `ev->text_len`）的 `texts[]`/`lens[]` 数组（用栈上 VLA 或 malloc 临时数组，4096 上限下 `malloc` 更稳妥并检查 NULL），调一次 `yamd_doc_replace_many` 后 `yamd_app_title(app)`、清 `view.goal_valid`/保持滚动跟随主光标，释放临时数组返回 1。返回成功不调用 `emoji_refresh`（多光标抑制 Emoji 弹窗）；同时保证 `emoji_refresh` 入口在非单光标时直接关闭/不打开 emoji（`if (doc->cursors.count > 1) { close emoji; return; }`）。
   - `yamd_app_command`（`app.c` 约 6766 起）开头在只读与 `pending_bold` 处理后插入多光标命令预处理：
     - 视图/面板白名单（不折叠光标集直接放行）：`YAMD_CMD_SIDEBAR`（及所有侧边栏面板切换命令，含 Step 06 将加的枚举——Step 06 实现时自行确认其已在 `SIDEBAR` 白名单组）、缩放/zoom、主题外观切换、`YAMD_CMD_QUICK_OPEN`、`YAMD_CMD_PREFERENCES`、`YAMD_CMD_COMMAND_PALETTE`（Step 09 加枚举后再加入此白名单——本步先写 sidebar/quick open/preferences 等现有视图命令）、Undo/Redo、Copy/Cut/Paste/PastePlain、Select All。
     - 不在白名单且会改文档或重设光标/选区的命令：先 `collapse_cursors_to_main(&app->doc)` 再进入原 switch（特别是 `YAMD_CMD_LINK`、`YAMD_CMD_BOLD` 等格式命令——测试验证 `YAMD_CMD_LINK` 只在主光标处弹链接/设选区，不在 N 个位置乱改）。
5. [guided] 多光标剪贴板与粘贴分发（`app.c`）：
   - 抽出纯函数 `yamd_multicaret_paste_plan(const char *text, size_t len, yamd_eol eol, size_t cursor_count, yamd_mc_paste_plan *out)`（放 `src/core/caret_set.c` 纯模块并声明在 `caret_set.h`，便于纯单测覆盖 N 行匹配/广播边界）：输入已归一化换行后的 `text`，若 `cursor_count > 1` 且 `text` 去末尾恰好一个 EOL 后按 EOL 分段数 `line_cnt` 满足 `line_cnt == cursor_count && line_cnt > 1`，则输出 `mode = PER_LINE` 及每行 `(ptr, len)` 视图数组；否则输出 `mode = BROADCAST`。纯函数不分配字符串或只做一次数组分配并提供 free。
   - `clipboard_paste`：保留剪贴板图片早退分支（多光标时先 `collapse_cursors_to_main` 再走原图片分支）；拿到最终 `final_text/final_len`（HTML 转换或纯文本经 `paste_newlines` 归一化）后，若 `doc->cursors.count > 1` 且非只读：按 `yamd_multicaret_paste_plan` 结果构造 `texts[]`/`lens[]` 调一次 `yamd_doc_replace_many`（内部已做 UTF-8 校验；若转换产物含非 UTF-8 序列失败则不修改并走原有报错提示），随后 `yamd_app_title(app)`、释放临时内存并返回结果；单光标保持原路径不变。
   - Copy/Cut（在 `YAMD_CMD_COPY`/`YAMD_CMD_CUT` 对应的剪贴板实现处接入，先读现有函数确认写剪贴板 API）：
     - 多光标 Copy：把各**非空**选区按文档顺序取文本并用 EOL 字符串连接（`malloc` 缓冲），写纯文本剪贴板；全部为空选区则退化为按原单光标复制行为；不改文档、保留 `cursors`。
     - 多光标 Cut：非只读且至少一个非空选区时，先构造连接纯文本并确认写剪贴板成功（写剪贴板失败直接返回不改文档！），再 `yamd_doc_replace_many` 把所有选区（含空选区传空串或仅非空选区列表，注意保持未选光标原位置——**只把非空选区的 ranges 传给 `replace_many` 替换为空串**，空选区光标留在原地由文档平移映射正确处理，最后 normalize 去重）一次删除，随后 `yamd_app_title(app)`；单光标 Cut 保持原路径。
6. [exact] i18n 词条（`src/service/i18n_zh.inc`）：若新增状态栏/提示文案（如多光标超过 `4096` 上限提示 `"Too many carets (limit %d)"` 或 `"Too many cursors"`），英文键按 `strcmp` 顺序插入中文译文（如 `"光标数量过多（上限 %d）"`——注意 `i18n_zh.inc` 是否支持带 `%d` 格式串，`YAMD_T` 本质是 `strcmp` 查表翻译返回 `const char*`，支持带 `%d` 的字符串键，调用处 `snprintf` 格式化）。所有新增词条在 `tests/suite_caret.c` 中补一个 `TC-I18N-` 规则或并入 `TC-MC-` 的词条检查（设置中文环境取 `YAMD_T("...")` 不等于原英文，测完恢复原语言环境）。
7. [guided] `docs/02-feature-matrix.md` 新增 `FR-WYS-024`（6 列格式）与统计同步：
   - 在 §2.2「A. 所见即所得编辑」`FR-WYS-023` 行之后插入 6 列行：`| FR-WYS-024 | 多行多光标：支持 | 按住 Alt 拖动在多行同列放置光标，一起输入/删除/粘贴（IME 提交文本同步到各光标） | 增强 | P1 | M8 |`（列数与相邻 `FR-WYS-*` 行严格一致：若相邻行实际为 6 列按相邻列序核对 `特性 | Typora | YaMD 设计要点 | 对标 | 优先级 | 里程碑`）。
   - 同步 §2.17 统计与 §2.17.1 里程碑表（按当前文件实际基线数字用脚本重算并核对行列和；预期本行影响：`总计 +1`、`增强 +1`、本优先级 P1 `+1`、M8 总数 `+1` 而 P0 与 `●/◐` 的 S1 统计不变——用 Python 一次性读表统计所有 `| FR-` 行验证输出数字与表格统计行完全一致，不要只手算这一步的数字，因为后面 Step 04/06/08 还会连续加行）。`docs/03-interaction-layout.md` §3.3 补充「多行同时编辑（Alt 拖动）」小节：手势、主光标/候选窗跟随、IME 契约、粘贴按行分发与广播、Copy/Cut 规则、Esc/点击收敛、非目标（自动配对/智能标点/列表续行不做、PageUp/Down 先折叠到主光标、候选窗不内联各光标拼音串）。
8. [exact] 扩展 `tests/suite_caret.c`（同文件注册已就绪，无需再改 `test_main.c` / `tests/CMakeLists.txt`）UI 测试 `TC-MC-1xx` 系列（全部带 `FR-WYS-024`）：
   - `compute_alt_drag_carets` 纯映射测试：CJK/emoji 混排 6 行长短不一的文本，从第 1 行第 3 列竖直拖到第 6 行第 3 列 → 6 个光标（或短行夹取重合后去重的预期数）、全部严格在行尾换行符之前、主光标在拖动终点行；横向拖出宽度产生每行非空选区；CRLF 文档不跨 `\r\n`；超过上限保护不部分提交。
   - 真实窗口/CUI 注入驱动 Alt+drag：仿照现有 `tests/` 中创建 `yamd_app` + `yamd_ui` 多帧运行的 UI 测试（先搜 `yamd_ui_push_mouse` / `cui_input_mouse_button` / `cui_input_mouse_move` 在 `tests/` 中的现成封装复用），通过 `cui_input_key(ctx, CUI_KEY_NONE, true, CUI_MOD_ALT)` + `cui_input_mouse_move` + `cui_input_mouse_button` 在渲染态和源码态各做一次 Alt+drag，断言 `app.doc.cursors.count` 与每行偏移正确；再 `yamd_ui_push_text`（或 UI 文本事件入口）推入英文与中文 UTF-8 串，断言每行对应列同时插入；随后一次 Ctrl+Z 撤销连续输入恢复插入前文本与光标集。
   - Backspace / Delete / Enter（CRLF 下插入 `\r\n`）批量一次撤销；选区替换输入；方向键与 Shift 扩展后归并去重；第一次 Esc 折叠到主光标且文档不变，第二次 Esc 走原语义。
   - 只读文档：Alt+drag 产生光标集（或按实现允许）但 TEXT/Backspace/Paste/Cut 均不改文档字节。
   - 粘贴分发纯函数测试：`cursor_count = 3` 时 `"a\r\nb\r\nc\r\n"`（CRLF）与 `"x\ny\nz"` 按行分发，行数不等（如 2 行或 4 行）与单行文本广播；空尾行/仅末尾一个换行边界测试；Cut 后多选区删除一次撤销恢复、Copy 文本以 EOL 连接。
   - 特殊命令折叠保护：多光标下执行 `YAMD_CMD_LINK` / `YAMD_CMD_BOLD` 等后只在主光标对应位置生效（按该命令既有单光标语义断言，不乱撒 N 份）；切 tab 各自 `yamd_doc` 光标集独立。
   - 空闲不自维持重绘：多光标激活后无输入连续跑 20 帧 `yamd_ui_begin/end` + build/dispatch，断言 `doc.revision` 不变、`scroll_y` 不变。
9. [exact] Windows 真机走查（Release `build-release/bin/yamd.exe`，功能级必做）：
   - 先构建并核对 `build-release/bin/yamd.exe` mtime 为本次构建时间。若用户已有 `yamd.exe` 窗口在跑，不强行结束用户进程；用沙箱测试配置（或确认无冲突后启动测试实例，测试文档放 `realtest/docs/wf-feature-test/mc-notes.md`）。
   - 真机脚本首行 `SetProcessDpiAwarenessContext(-4)`（Python ctypes）或 gcu（先读 computer-operator skill）。操作并截图记录：
     a) 中文+英文混排 8 行长短不一文档，按住物理 Alt 从第 2 行某列拖到第 7 行同列，松开左键再松开 Alt：各行列位置光标竖线显示正确、短行夹取正确、**菜单栏未误激活助记态**（若误激活先修复再重测通过）；
     b) 多光标下输入英文、Backspace 删字、Delete、Enter 换行、多行剪贴板 Ctrl+V 按行分发与单行文本广播、Ctrl+Z 一步撤销；
     c) 真实微软拼音中文输入法切中文：多光标下连续输入「你好」「世界」上屏，确认所有光标处同时得到相同中文文本、候选窗跟随主光标、连续输入撤销行为符合 D4；
     d) 源码模式（source mode）下重复 a–b；
     e) 多光标下 Ctrl+Click 或点击图片放大/打开偏好设置等流程无异常（验证 modal 前折叠或保留策略生效），切 tab 再切回光标集保留，普通点击/Esc 折叠。
   - 测试结束还原临时改过的设置（默认不改配置，核对 `%APPDATA%\YaMD\config.jsonc` 与测前哈希一致），关闭本任务启动的测试窗口；把测试步骤、exe mtime、通过项与（若 gcu 无法注入真实 IME 的）人工待确认项写入 `docs/verification/wf-multicaret-manual.md`，截图放 `.screenshots/wf-mc-*.png`（未跟踪目录保持本地或按验证文档引用相对文件名说明，不强制提交大截图——但项目 `docs/verification/` 既有做法若提交证据图，只 `git add` 本步新建的明确 png 文件，注意仓库体积）。若微软拼音自动化上屏确实无法由 gcu 完成，**必须**在验证文档中明确写出哪些中文 IME 断言只做了模拟 TEXT 注入、哪些留待用户目视确认，不得写「已全通过」。

**Rollback**:
- 已本地提交用 `git revert --no-edit <step02_commit>`（注意只 revert 本步提交；若回滚后 `build-release` 需要重链直接 `cmake --build build-release --parallel`）。未提交时只对本步明确修改的受控文件（`src/shell/shell.c`、`shell.h`、`editor_view.c/.h`、`doc_view.c/.h`、`app.c`、`src/service/i18n_zh.inc`、`src/core/caret_set.c/.h`（仅追加计划函数部分）、`tests/suite_caret.c`、`docs/02-feature-matrix.md`、`docs/03-interaction-layout.md`）做补丁反做或 `git diff` 精确回退；本步新建验证文档与 `realtest/docs/wf-feature-test/` 内自建测试文档可删（仅删自建文件）。不得触碰 `Step 01` 已提交代码以外的用户改动。

**Verification** (minimum coverage — executing agents should add boundary, round-trip, and edge-case tests beyond this list):
- [x] Automated: `cmake --build build-release --parallel`
- [x] Automated: `build-release/bin/yamd_tests.exe --filter TC-MC-`（35 cases / 8791 checks / 0 failed）
- [x] Automated: `build-release/bin/yamd_tests.exe --filter TC-CMD`（5 cases / 1584 checks / 0 failed）
- [x] Automated: `ctest --test-dir build-release --output-on-failure`（9 项中 8 项通过，`yamd_tests` 全量通过；仅基线环境失败 `yamd_ac_m9_3` 缺参考浏览器工具）
- [x] Manual: 按任务 9 在真实 Windows Release 构建完成多行 Alt 拖动、输入/删除/粘贴/撤销走查并修复两处真机 bug（`doc_view.c` 列表隐藏标记跨行映射、`app.c` SAVE 白名单）；真实微软拼音物理 IME 上屏、源码模式完整流程及 e 组次级流程未自动化，已在 `docs/verification/wf-multicaret-manual.md` 如实列为待人工目视确认项。

**Exit criteria**:
- Alt+drag 在渲染态与源码态均能放置/预览多光标并去重，主光标同步候选窗与滚动跟随；多光标英文/中文上屏文本同时落到所有光标，Backspace/Delete/Enter/粘贴/Copy/Cut 规则符合 D7 且一次批量修改一次 Ctrl+Z 可完整恢复；普通点击/Esc 折叠正确，白名单外命令先折叠主光标不乱写；松 Alt 真机不卡菜单助记态（或已最小修复并复测通过）；`FR-WYS-024` 与统计经脚本核对一致；新增测试与全量 `ctest` 全绿；本步独立本地提交且未误改用户配置或既有文件。

---

### Step 03: 统一标题锚点、UTF-8 路径规范化与 Markdown 链接纯模型 [x]

**Size**: M
**Agent**: strongest

**Context** (cold-start brief):
- 本步建立文档双链（Step 04 `[[` 选择器）和反向链接（Step 05/06 索引）共用的**纯数据层**：标题锚点表、UTF-8 路径规范化与相对路径、标准 Markdown 链接序列化/解析辅助、链接提取。全部纯 C 放 `yamd_core`，不碰 CUI、不调 `YAMD_T`，worker 线程可并发调用（严禁任何新增文件静态可变全局状态）。
- 已核实的现有锚点/链接实现位置：
  - `src/core/md_html.c`：`md_anchor_base` 约 715–765 行（UTF-8 `>=0x80` 字节原样保留、ASCII 大写转小写、空格/制表/`-` 折叠为单个 `-` 且首字符不为 `-`、去尾 `-`、空则 `section`）；`md_build_anchors` 约 768–810（suffix 从 0 起，`suffix > 0` 时追加 `"-%d"`，用 `md_anchor_set_add` 去重，第一个重名得到 `-1` 并继续检查冲突）；`md_collect_headings` 递归容器 `YAMD_MD_BLOCK_QUOTE`、`YAMD_MD_LIST`、`YAMD_MD_ITEM`（**不含** footnote def，与 HTML TOC 保持一致）；`md_heading_text` 拼接 text/code literal 等生成纯标题文本；`md_html.c` 内有文件静态 `g_headings/g_anchors/g_anchor_count` 等被 TOC 与标题 `id` 渲染使用。
  - `src/core/md.h` / `md.c`：`yamd_md_node` 字段含 `type`、`start/end`、`content_start/content_end`、`literal/literal_len`、`url`（NUL 结尾，已做反斜杠转义与 HTML 实体解码，**未**做百分号解码）、`title`、`level` 等；类型有 `YAMD_MD_LINK`、`YAMD_MD_IMAGE`、heading 类型枚举名（查 `md.h` 精确名称，如 `YAMD_MD_HEADING`）、`YAMD_MD_CODE_BLOCK` 等。遍历前必须先 `yamd_md_settle(md, ...)`（按 `md.h` 声明的实际参数签名调用——先 Grep `yamd_md_settle` 看签名）处理增量 deferred shift；块 inline 若 `inlines_pending` 先 `yamd_md_ensure_inlines(...)`。注意 `yamd_md_block_count`/`yamd_md_block_at` 只返回**顶层块**，不能用来找嵌套标题或嵌套容器内的链接。
  - `src/core/md_ref.c`：`md_scan_destination`（非尖括号形式支持 `\` 转义与平衡括号、拒绝 `<=0x20` 或 `0x7F` 字节；尖括号 `<...>` 内不允许换行或未转义 `<`）与 `md_unescape_text`。
  - `src/shell/app.c`：
    - `app_same_path` 在 `app.c:755`（Windows 当前用 ANSI `GetFullPathNameA` 拼全路径后统一 `/` 并折叠大小写，中文路径有 ANSI 错码风险）。
    - `app_link_percent_decode(in, out, cap)`（约 5412 行）、`app_link_is_external`（约 5400 行，排除 Windows 盘符 `C:`）、`app_link_slug`（约 5469 行，规则与 `md_anchor_base` 不一致）、`app_find_heading_offset(app, fragment, &jump)`（约 5481–5515：剥 `#` → 百分号解码 → 临时 `yamd_md_parse` → 只遍历顶层块比对 `app_ascii_ieq`、固定 512 字节缓冲 → 返回块起始 `bs`）、`app_apply_jump(app, offset)`（约 5370，设置 `doc->caret/anchor` 并滚动，布局未完成时设 `jump_pending` 每帧重试）、`app_handle_link_click(app, raw)`（约 5525–5610，支持相对路径百分号解码、`#frag` 拆分、跨文件 `yamd_app_open` 后 `app_apply_jump`、纯 `#frag` 同文档跳转、目标不存在弹创建确认 `link_confirm_kind = 2`）。
  - `src/support/path.h` / `path.c`：现有 `yamd_path_fopen/stat/exists/is_dir/replace` 等 UTF-8 宽字符文件系统封装（Win32 内部转 UTF-16）。**没有**通用路径 normalize/relativize 函数。`src/service/file.h` 有 `yamd_file_base_name` 等可复用工具。
  - 测试：`tests/suite_md.c` 里有 HTML 导出 golden 测试（运行 `--filter TC-MD` 覆盖）与增量解析对比辅助；`tests/suite_io.c` / `suite_shell.c` 中有 `app_handle_link_click` 或链接点击测试（先搜 `app_find_heading_offset` / `Heading not found` / `link_confirm` 在 `tests/` 的现有测试复用其驱动模式）。新 TC 前缀本步用 `TC-DL-001` 起（已查重未占用），链接与锚点用 FR `FR-MD-026` 写进用例描述/注释（注意 `FR-MD-026` 对应行会在 Step 04 加入矩阵——**本步先不要往 `docs/02-feature-matrix.md` 加 `FR-MD-026` 行**以免测试追溯脚本在矩阵行未建时或提前报错？核实 `m11_traceability.py` 行为：测试里有 FR 而矩阵无该 FR 是否报错——先读脚本确认「orphan test FR」是否算失败；若脚本不报错可本步先写 FR 注释，若报错或讲究严格对应则 Step 03 测试关联 FR 写为 FR-MD 语法既有行或等 Step 04 加矩阵行后再关联——**推荐稳妥做法：本步测试函数体/描述带 `FR-MD-026` 标识前，先快速运行 `python tools/verify/m11_traceability.py --help` 并读 `parse_matrix` 与检查 orphan 的代码段，确认对「测试引用但矩阵未列的 FR」的处理规则，并在本步直接加好矩阵行或按脚本规则处理**；更干净的做法是：把 `FR-MD-026` 矩阵行和统计更新放在**本步 Step 03**（因为本步就是双链核心模型 + 锚点链接模型，语义匹配），这样测试关联 `FR-MD-026` 时矩阵行已存在，彻底避免顺序矛盾——执行本计划时按此调整：`FR-MD-026` 矩阵行在 Step 03 添加，Step 04 不再重复加该行，只更新其 `YaMD 设计要点` 列的交互细节描述（若需要）与确认统计不变）。

**Tasks**:
1. [guided] 新建 `src/core/md_link.h` 和 `src/core/md_link.c`（登记进根 `CMakeLists.txt` `yamd_core` 源列表），实现纯函数与列表释放函数（头文件必须写完整内存所有权注释：返回的 `char*` 由调用方 `free`，列表用配套 `_free`）：
   - 标题锚点构建：
     `int yamd_md_heading_anchors_build(yamd_md_document *md, const char *src, size_t src_len, yamd_md_anchor_list *out)` 与 `void yamd_md_anchor_list_free(yamd_md_anchor_list *list)`。
     每项结构 `yamd_md_anchor_entry { int level; size_t start; size_t content_offset; char *title; char *anchor_id; }`。内部先 `yamd_md_settle`，按与 `md_collect_headings` 完全相同的递归容器规则（`BLOCK_QUOTE`/`LIST`/`ITEM`）与文档顺序收集 heading 节点，标题纯文本提取逻辑与 `md_html.c` 的 `md_heading_text` 一致，slug 与去重完全复用从 `md_anchor_base`/`md_build_anchors` 提炼出的纯函数。`content_offset` 记录跳转用源码偏移——先查 `app_find_heading_offset` 当前返回的 `bs` 是什么（`yamd_md_node_start` 还是别的字段），填同语义字段保证现有跳转光标落点不后退。
   - 为保证与 HTML 导出 100% 同一算法且彻底去除旧静态状态隐患：把 `md_anchor_base`、slug 去重 set、`md_heading_text`、标题收集/锚点数组构建抽到 `md_link.c` 中（`md_link.c` 纯局部状态，不用全局变量），`md_html.c` 删除原有重复的静态 `md_anchor_base`/`md_build_anchors` 代码（保留函数名包装调用共享纯函数或直接调 `yamd_md_heading_anchors_build`），让 HTML 渲染标题 `id` 与 `[TOC]` `href="#..."` 直接使用该次渲染构建出的同一个 `anchor_id` 数组。若 HTML 渲染管线原来依赖 `g_headings` 数组，把它改为渲染栈内的局部变量/局部数组传递（重构范围限于 `md_html.c` 内标题收集与 anchor 查找的静态变量及其直接读写处，不得波及 HTML 标签属性/样式输出格式）。**硬性要求：既有 `suite_md` 的全部 HTML golden 测试逐字节通过，不修改任何 golden 期望值**（除非原代码本就因共享 slug 修正了 bug，而按同一算法迁移不应有任何差异）。
   - 路径规范化（声明在 `src/support/path.h`、实现在 `src/support/path.c`，原型**无条件**在头文件声明，`.c` 内 `#ifdef _WIN32` 用 `MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, ...)` + `GetFullPathNameW`（动态分配足够宽字符缓冲防长路径截断）+ `WideCharToMultiByte(CP_UTF8, ...)` 并统一 `\`→`/`；POSIX 下把相对路径拼到 `base_dir`（NULL 时用 `getcwd`）后做栈式词法 `.`/`..` 消解，`/` 分隔，根目录 `/` 之上的 `..` 忽略）：
     - `int yamd_path_resolve_full_utf8(const char *base_dir, const char *path_utf8, char **out_abs)`：成功返回 1、`*out_abs` 为 `malloc` 字符串（含 NUL），失败返回 0 且 `*out_abs = NULL`。
     - `int yamd_path_same_file_utf8(const char *a, const char *b)`：分别解析规范化（base_dir 传 NULL）后比较，Windows 用 `_stricmp`（ASCII 大小写不敏感，对 UTF-8 多字节字节不会误折），POSIX 用 `strcmp`；任一解析失败回退直接字符串规范化分隔符比较。
     - `char *yamd_path_relative_to_utf8(const char *base_dir_abs, const char *target_abs)`：两边先各自规范化（确保 `base_dir` 是绝对路径），按 `/` 切分前缀段，生成对应数量 `../` 加剩余段（用 `/` 拼接，不以 `/` 开头）。Windows 若两路径盘符根不同（比较第 2 字符 `:` 前的盘符部分）直接返回 `target_abs` 的规范化绝对路径副本；无公共前缀根时同样回退绝对路径。
     - `char *yamd_path_dirname_utf8(const char *file_path)`：返回不含末尾 `/` 的目录部分（根目录为 `/` 或 `C:/` 时保留根斜杠），纯词法处理。
   - 把 `app.c:755` `app_same_path` 的内部改为调用 `yamd_path_same_file_utf8(a, b)`（保持 static 签名不变，消除中文路径 `GetFullPathNameA` ANSI 风险），跑现有 `suite_io`/`suite_file` 路径相关测试确认无回归。
   - 链接序列化与百分号工具（放 `md_link.c`/`md_link.h`）：
     - `void yamd_md_percent_decode_inplace(char *s)` 或 `int yamd_md_percent_decode(const char *in, size_t len, char **out)`：纯 `%XX` hex 解码（非 `%`+2 个合法 hex 的 `%` 原样保留，宽松解码兼容手写链接），复用或等价于 `app_link_percent_decode`（把 `app_link_percent_decode` 内部改调此纯函数，消除重复实现；注意原函数是写入调用方固定 `out, cap` 缓冲的签名，保留原签名包装调用纯解码函数并截断保护即可）。
     - `char *yamd_md_link_escape_label(const char *label)`：`\`→`\\`、`[`→`\[`、`]`→`\]`，`\r`/`\n`/控制换行替换为空格，UTF-8 原样保留。
     - `char *yamd_md_link_encode_dest_path(const char *path_utf8)`：保留 `/`、字母数字与 `-._~` 以及全部 `>=0x80` 的 UTF-8 字节；把空格与 `<=0x20`、`0x7F`、`%`、`#`、`?`、`(`、`)`、`<`、`>`、`"`、`'`、`` ` ``、`\`、`[`、`]`、`{`、`}` 编码为大写 hex `%XX`（列表明确写死避免漏字符导致 CommonMark destination 解析断裂）。
     - `char *yamd_md_link_format(const char *label, const char *encoded_dest_or_null, const char *raw_anchor_or_null)`：内部对 label 做 `yamd_md_link_escape_label`，`raw_anchor_or_null` 非空时把 anchor 也按路径规则（或保留锚点常用字符的百分号编码，把非 unreserved 非 UTF-8 字符 `%XX`）拼 `#anchor`；当 `encoded_dest_or_null` 为 NULL/空串时输出 `[label](#anchor)`。注意输出 **不能**对 `#` 分隔符本身编码（先把路径编码好再拼字面 `'#'` 再拼编码 anchor）。
     - `int yamd_md_link_is_external(const char *url)`：匹配 `^[A-Za-z][A-Za-z0-9+.-]*:`，但若冒号前只有 1 个字母且其后是 `\0` 或 `/` 或 `\`（Windows 盘符 `C:`/`C:/...`）返回 0；否则返回 1（涵盖 `http:`, `https:`, `mailto:`, `tel:` 等）。`app.c` 的 `app_link_is_external` 改为调用此纯函数。
   - 链接提取纯函数：
     `int yamd_md_link_refs_extract(yamd_md_document *md, const char *src, size_t src_len, yamd_md_link_ref_list *out)` 与 `void yamd_md_link_ref_list_free(yamd_md_link_ref_list *list)`。
     每项 `{ size_t start; size_t end; char *url; char *text; }`（`url` 拷自 `node->url`，`text` 为链接 label 纯文本，用 title/literal 拼接 helper 生成并截断到比如 256 字节 UTF-8 安全边界）。实现：先 `yamd_md_settle`；遍历块树（递归所有块节点及容器子节点）并对每个块 `yamd_md_ensure_inlines`（若返回非零/需要），递归遍历 inline 节点树收集 `type == YAMD_MD_LINK && node->url && node->url[0]`；**不收集** `YAMD_MD_IMAGE`（图片排除，注意链接里套图片 `[![img](i.png)](target.md)` 外层 `LINK` 要收、`text` 为空也允许）；代码块与 code span 因 AST 不产生 `LINK` 天然排除；外部链接过滤留给调用方用 `yamd_md_link_is_external` 或本函数参数 `int skip_external`（定参数 `int skip_external`，索引时传 1 直接跳过外部链接提升效率）。去重？不去重（同一文件内两处链接到同一目标算 2 条反链上下文，各自有不同 `start` 供跳转）。
2. [guided] 改造 `src/shell/app.c` 的 `app_find_heading_offset`（保持 static 签名不变）：
   - 剥前导 `#` 后用 `app_link_percent_decode` 解码到动态缓冲 `decoded`；获取可用的已同步 md 树（`rendered_md(app)` 若已同步可直接用但需先 settle；否则临时 `yamd_md_parse` 并在函数末尾 `yamd_md_free`——用临时 parse 最干净无生命周期争议，文档 < 几 MB 开销可忽略，延续原有每次跳转临时 parse 的做法）。
   - 调 `yamd_md_heading_anchors_build` 得到含嵌套标题与 `-1` 后缀的锚点列表，按 D8 优先级查找：① `anchor_id` 与 `decoded` ASCII 不敏感精确相等；② `title` 与 `decoded` 精确或 ASCII 不敏感相等；③ 把 `decoded` 用共享 slug 规则转 slug 后与 `anchor_id` 比较。找到返回 `content_offset`（与原 `bs` 语义一致），找不到返回 0/原失败值。无 512 字节固定截断（长中文标题 2KB 测试通过）。
   - `app_link_slug` 若改完后无任何调用方则删除该 static 死函数避免 `-Wunused-function`（`/W4` 对未使用 static 函数可能告警）；若别处仍用则保留。
3. [exact] `docs/02-feature-matrix.md` 与 `docs/03-interaction-layout.md` 更新（本步承担 `FR-MD-026` 建项）：
   - 在 §2.3「B. Markdown 语法」现有最大编号 `FR-MD-025` 后插入 6 列行 `FR-MD-026`：`| FR-MD-026 | 双链/wiki 链接：不支持 [[]] | 输入 [[ 搜索文档或标题小节，插入标准 Markdown 行内链接（相对路径百分号安全编码与统一标题锚点，Ctrl+Click 跨文件跳小节） | 增强 | P1 | M8 |`（6 列字段以相邻行表头为准微调列数含义，保持 6 列）。
   - 同步 §2.17 统计与 §2.17.1 里程碑表（用 Python 重算所有 `| FR-` 行统计，验证 P0=111、总计/增强/P1/M8 计数行列和一致）。注意 Step 02 可能已加过 `FR-WYS-024`，重算基于**当前文件实际行**，不要把 `159` 硬编码覆盖（用脚本重算输出值）。
   - `docs/03-interaction-layout.md` 在链接/大纲相关小节补充：标题锚点 slug 规则（与 HTML 导出统一、重名 `-1` 后缀、支持嵌套容器标题）、双链存储格式约定（`[label](rel#anchor)` 标准链接、无 `[[...]]` 私有残留）作为 Step 04 交互实现的契约依据。
4. [exact] 新建 `tests/suite_links.c`（导出 `suite_links`，在 `tests/CMakeLists.txt` 与 `tests/test_main.c` 注册），用 `TC-DL-0xx` 编号并带 `FR-MD-026`：
   - 锚点一致性：对含中文标题、`A  --  B` 连续连字符、首尾 `-`、纯标点标题（空 slug→`section`）、同名标题 3 次（`foo`, `foo-1`, `foo-2`）及「标题本身叫 `foo-1` 与第二个 `foo` 冲突」边界、blockquote/list/item 嵌套标题、超长 200 字中文标题、行内代码+强调+链接混排标题的文档分别调 `yamd_md_heading_anchors_build` 与 `yamd_md_render_html`（启用 TOC 的 options），解析 HTML 输出中所有 `<hN id="...">` 与 TOC `href="#..."` 断言与列表 `anchor_id` **逐项完全相等**；确认共享构建器无全局状态（两个线程并发调 1000 次结果一致，若测试框架内直接开 `pthread`/Win32 线程复杂则至少验证交替对两个不同文档连续构建列表互不污染）。
   - HTML golden 回归：直接复跑全量 `TC-MD` 验证 `md_html.c` 重构后零字节差异。
   - 路径工具：中文目录+中文文件名（如 `D:\工作 目录\子\笔记.md` 在临时盘符/测试根下用 `/` 与 `\` 混写、`./a/../b.md`、跨盘符相对路径回退绝对路径、根目录 `..` 截断、含空格与 `%` 目录）；`yamd_path_same_file_utf8` 对同一中文路径不同正反斜杠/大小写盘符判真（Windows），POSIX 大小写差异判假（条件编译断言）；`app_same_path` 中文路径一致。
   - 序列化与 round-trip：label 含 `[` `]` `\` 换行；目标文件名含空格、`%`、`#`、`(`、`)`、中文、与目录 `../sub dir/`——序列化后用 `yamd_md_parse` 解析确认产出**恰好一个** `YAMD_MD_LINK` 节点，其 `url` 经路径百分号解码后指向原目标路径（用 `yamd_path_same_file_utf8` 判定相等），fragment 部分正确分离解码等于原 `anchor_id`；同文档 `#anchor` 形式产出 `node->url` 为 `#anchor`。确认 `yamd_md_link_is_external` 对 `http://`、`https://`、`mailto:` 返回 1，对 `C:/a/b.md`、`C:\a.md`、相对路径、`#anchor` 返回 0。
   - 链接提取：构造混合 Markdown（行内链接、`[x][ref]` 引用式链接+底部 `[ref]: rel.md`、图片 `![i](a.png)`、带图片的链接 `[![i](i)](b.md)`、代码块里的 `[fake](a.md)`、行内代码 `` `[fake2](b.md)` ``、`https://example.com` 外部链接、纯文本 `[not a link]`、同一目标链接 2 次）调用提取器断言数量、各自 `url`/`start` 偏移精确，外部链接在 `skip_external=1` 时排除。
   - `app_find_heading_offset` / `app_handle_link_click` 行为测试（参照现有链接测试驱动 `app`）：带重名标题 `#-1` 后缀跳转第二个同名标题；中文标题含连续空格/连字符生成 slug 跳转；列表/引用内嵌套标题跳转；百分号编码的中文 fragment（如 `#%E5%AE%89%E8%A3%85`）；超长标题 fragment 不截断；跨文件带 `#anchor` 链接点击后打开目标文档且 `jump_offset` 落在目标标题处。

**Rollback**:
- 已本地提交：`git revert --no-edit <step03_commit>`。未提交：`git restore --source=HEAD -- src/core/md_html.c src/shell/app.c src/support/path.c src/support/path.h CMakeLists.txt tests/CMakeLists.txt tests/test_main.c docs/02-feature-matrix.md docs/03-interaction-layout.md`（前置 `git diff` 核对无用户先前未提交改动），删除本步自建的 `src/core/md_link.c/.h`、`tests/suite_links.c`，再 `cmake --build build-release --parallel` 验证恢复。

**Verification** (minimum coverage — executing agents should add boundary, round-trip, and edge-case tests beyond this list):
- [x] Automated: `cmake --build build-release --parallel`
- [x] Automated: `build-release/bin/yamd_tests.exe --filter TC-DL-`
- [x] Automated: `build-release/bin/yamd_tests.exe --filter TC-MD`（重点验证 HTML 导出 golden 零变化）
- [x] Automated: `ctest --test-dir build-release --output-on-failure`

**Exit criteria**:
- `md_html.c` 锚点构建与共享纯构建器结果逐项一致，既有 HTML golden 测试零期望值修改通过；`app_find_heading_offset` 覆盖嵌套标题、`-1` 后缀、中文 slug/百分号 fragment 与超长标题且废除 512 字节截断；`app_same_path` 中文路径走宽字符规范化；序列化链接经 `yamd_md_parse` round-trip 精确还原且可 Ctrl+Click 链路跳转；链接提取器正确区分行内/引用式/图片/代码/外部链接；`FR-MD-026` 行与统计脚本核对一致；全量 `ctest` 通过并独立本地提交。

---

### Step 04: `[[` 文档/小节选择浮层与标准 Markdown 链接落盘 [x]

**Size**: L
**Agent**: default

**Context** (cold-start brief):
- 前置 Step 03 已提供 `md_link.h` 纯模块：`yamd_md_heading_anchors_build`（统一锚点，含 `-1` 后缀与 `content_offset`）、`yamd_path_resolve_full_utf8` / `yamd_path_relative_to_utf8` / `yamd_path_same_file_utf8` / `yamd_path_dirname_utf8`、`yamd_md_link_format` / `yamd_md_link_encode_dest_path` / `yamd_md_link_escape_label`、`yamd_md_link_refs_extract`。`app_find_heading_offset` 已使用统一锚点支持 `-1` 后缀与嵌套标题，`app_handle_link_click` 支持跨文件 `#fragment` 跳转与 `app_apply_jump` 布局重试滚动，`FR-MD-026` 矩阵行已存在。
- 多光标（Step 02）已落地：`doc->cursors.count > 1` 为多光标；多光标下禁止弹出 wiki 浮层。斜杆菜单（Step 08）尚未实现，但本步在 `yamd_shell` 预留/定义固定字段 `int wiki_open; int wiki_selected; int wiki_match_count; char wiki_query[65]; size_t wiki_trigger_start; size_t wiki_query_start; int wiki_auto_closers;` 和 `int wiki_match_indices[200];` 供 Step 08 通过 `!shell->wiki_open` 引用互斥。
- 相关代码坐标：
  - `yamd_shell` 结构在 `src/shell/shell.h`（约 153 行起），`shell` 初始化/重置字段在 `shell.c` 中搜现有 `emoji_open` / `emoji_sel` 的初始化与每帧重置位置仿照处理。`yamd_shell` 内存释放函数里若有动态 buffer 记得 free（本步 wiki 索引用指针缓存放 `app` 侧更合理：见下）。
  - `build_emoji_popup`（`shell.c:4499–4518`）与 `build_selection_toolbar`（4520–4538）：无模态 `cui_overlay_begin(ctx, "id", x, y, w, h, &oo)` + `cui_overlay_end(ctx)` 写法，控件 `yamd_ui_record_text` 供测试断言。`paint_caret` 与 `yamd_doc_view_caret(&shell->view, caret, &x, &y, &h)` 提供光标文档内坐标。
  - `src/shell/app.c` `route_input`（约 4748 起）：KEY 分支前部有 `app->shell.emoji_open` 拦截模板（ESC/Up/Down/Enter/Tab）；TEXT 分支（约 4961–4993）依次处理只读、`pending_bold`、smart punct、`yamd_edit_auto_pair`、字面 `yamd_editor_text` 插入，成功均调 `yamd_app_title(app)` 和 `emoji_refresh(app)` 返回 1。`rendered_md(app)` 取当前 `shell.view.md`；`yamd_doc_line_start` 与行号函数可算行首行尾。
  - 括号自动配对 `yamd_edit_auto_pair`（在 `src/core/edit_rules.c` 或 `format.c`，搜 `yamd_edit_auto_pair` 确认实现与 `auto_pair_brackets` 开关字段名）：开启时输入 `[` 会自动补 `]`，连续敲 `[[` 后文档常呈 `[[]]` 且光标在 2。
  - 工作区与后台任务：
    - `src/service/workspace.h`：`yamd_workspace_walk_markdown(root, visit_fn, ctx)`（跳过隐藏目录、上限 10,000 Markdown 文件）、`int yamd_workspace_fuzzy_score(const char *query, const char *text)`（负值不匹配；ASCII 大小写不敏感模糊打分，UTF-8 中文连续子串可逐字节匹配）。查 `app.h` 或 `workspace.h` 确认当前工作区根目录字段（如 `app->workspace.root`）及 `app_workspace` 的当前扫描模式。
    - 后台队列：本步的文档+小节索引 job 使用**独立专属队列或复用工作区 `ws_job` 同款模式但独立 job 类型**——牢记 Constraints 铁律：**严禁把自定义 job 类型提交进 `app->tasks`**（`app.c:286–293` destroy 会把 `app->tasks` 残留项强转 `yamd_ws_job*` 调 `yamd_workspace_free`）。推荐：在 `yamd_app` 里为 wiki 索引单独建一个 `yamd_task_queue *wiki_index_tasks`（或封装一个 `yamd_link_index` service 对象在内部自持队列与缓存，生命周期在 `yamd_app_create`/`init` 建立、在 `yamd_app_destroy` 的 `app->tasks` 释放段（`app.c:286`）**之前** shutdown：cancel → wait_idle → poll 完用自己的 job free 释放 → queue free），并提供同步排空函数供测试确定性等待（仿 `yamd_task_queue_wait_idle` + UI poll 循环 helper `app_wiki_index_flush(app)`，测试断言前先调它，不赌线程调度，lessons 215）。
    - worker 内严禁 `YAMD_T` 与 CUI 调用；`job->cancelled` 高频检查；过期 generation 结果在 UI 线程丢弃并释放内存。
  - 保存命令：`app.c` 中 `YAMD_CMD_SAVE` 分支在 `!app->doc.path` 时自动转 `YAMD_CMD_SAVE_AS`（已核实约 6896 行）。状态栏/提示信息用 `app.c` 现有 message 字段（先搜 `app->message` 或 `yamd_app_set_message` 确认准确字段/函数名，勿瞎编字段）。
  - `yamd_doc_replace` 已核实走 `replace_range(..., move_caret=0)` 用 `map_offset` 平移光标：对 `[trigger_start, end)` 替换为 `link`（长度 `L`），原光标在区间内部会被映射到 `trigger_start + L`（即链接右括号后），并在 implicit 事务结束时正确记 `caret_after`——所以插入只需**一次** `yamd_doc_replace` 调用即可精确落点且一次 Ctrl+Z 恢复原文。

**Tasks**:
1. [guided] 在 `src/service/backlink` 无关的新文件或 `src/service/wiki_index.h` / `wiki_index.c`（纯 service 数据模块，入 `yamd_core`，不碰 CUI 不调 `YAMD_T`）实现文档与小节候选索引缓存：
   - 索引项：`yamd_wiki_doc_entry { char *abs_path; char *rel_path; char *name_no_ext; yamd_wiki_heading_entry *heads; size_t head_count; }`（其中 heading entry 含 `title`、`anchor_id`，复用或包装 Step 03 的 `yamd_md_heading_anchors_build`）。内存上限保护：文档数最多 10,000，小节总条数最多 50,000 或标题字符串池总量 16MB 封顶（达到小节上限后停止收录小节但保留所有文档项），记录 `truncated` 标志供 UI 提示。
   - 提供 `yamd_wiki_index` 对象（自持 `yamd_task_queue *tasks` 与 `yamd_mutex` 若需要，但更简单方案是「worker 只构建独立的 `job->result` 不可变快照，UI poll 到后一次性替换 `index->snapshot` 指针」——**推荐不可变快照交换**：索引当前只读快照用 `yamd_wiki_snapshot *cur`（`malloc` 树/数组，worker 新建 `new_snap` 完成后通过 `yamd_task_queue` 的 user 指针返回给 UI 线程，UI 线程无锁直接 `swap` 指针并 `free` 旧快照！worker 运行期间 UI 只读旧快照 `cur`，零共享可变数据、零 mutex 竞争；job 里只存 `root` 字符串、`cancelled` 标志、结果快照指针）。线程安全干净，照此设计实现：
     - `yamd_wiki_index_init/free`（free 时置 `cancelled=1`、cancel 队列任务句柄（查 `task.h` 是否有 `yamd_task_queue_cancel(q, user)`——有则调，无则只置 `job->cancelled=1` 后 `yamd_task_queue_wait_idle`）→ `wait_idle` → poll 释放所有未消费 job → `free` 快照与队列）；
     - `yamd_wiki_index_request(index, root_abs_dir, base_doc_path)`：若当前已有在途 job 不重复提交（置 `dirty_again` 或直接复用在途结果——MVP 定：若已有 job 在跑则忽略新请求，若 `dirty` 标志置位则在当前 job 完成合并后补提一次最新根目录请求），分配 job 拷入 `root_abs_dir` 字符串、`generation` 递增并 submit 到自己的 `tasks`；worker 在 worker 线程 `yamd_workspace_walk_markdown` 遍历文件读盘解析标题（用 `yamd_path_fopen` 读文件、`yamd_md_parse` Typora options + `yamd_md_heading_anchors_build` 收集标题；读文件失败跳过计数），**当前文档的小节不走磁盘而是标记由 UI 线程从内存文档实时生成**，避免未保存新标题查不到——架构细化：worker 快照只负责「磁盘文件列表 + 各磁盘文件标题」，而当前文档的小节候选由 UI 线程在过滤时直接对当前 `app->doc`（已同步的 `md` AST）调一次轻量 `yamd_md_heading_anchors_build`（当前单文档标题构建极快，毫秒级以下，每次 query 变化算一次完全无压力，且未保存新标题立即生效！）。这个分工干净又准确。
     - `yamd_wiki_index_poll(index)`（UI 线程每帧调用）：poll 队列取完成 job，若 `job->generation == index->latest_requested_generation && !job->cancelled` 则释放旧 `cur` 换上 `job->snapshot` 并清 `loading`；否则释放 `job->snapshot`，`free(job)`；若合并后 `dirty_again` 则触发补扫。
     - `yamd_wiki_index_flush(index)`：循环 `{ 若 poll 消化完且无 pending job 则 break; yamd_task_queue_wait_idle(tasks); poll; }`（注意 `wait_idle` 返回后还要再 poll 直到队列空且 `!loading` 或在途 job 数清零），测试在输入/请求后调用它保证索引立即可用。
2. [guided] 匹配打分纯函数加入 `src/core/md_link.c`（或 `wiki_index.c` 纯函数区）：`int yamd_wiki_score(const char *query, const char *primary, const char *secondary)`：
   - `query` 为空返回固定基准分（保持原顺序）；非空时做 UTF-8 字节子串匹配（ASCII 字符折叠大小写、非 ASCII 字节原样比对——实现一个纯 UTF-8 安全的大小写不敏感子串查找 helper，中文按原字节匹配自然正确）：
     - `primary` 精确相等 1000、`primary` 前缀 800、`primary` 子串 `700 - min(pos, 200)`、`secondary` 子串 `500 - min(pos, 200)`；
     - 都不含子串时用 `yamd_workspace_fuzzy_score(query, primary)`，非负则映射到 `0..199` 分，负值返回 `-1`（不匹配）；
     - 调用方对文件项分别以 `name_no_ext` 作 `primary`、文件名（带扩展名）与 `rel_path` 作 `secondary` 取最高分；对小节项以 `title` 作 `primary`、`name_no_ext` 作 `secondary` 算分（文件项与小节项之间在分数相同时文件项排前，分数不同时按分数排序——D9 已定「匹配文档优先于小节」只作同分 tie-break 或小固定权重如文档项 +15 分，选定**同分文档优先 + 稳定原序**，并在测试里断言预期排序）。
3. [guided] `shell.h` / `shell.c` 实现 `build_wiki_picker` 无模态浮层并在 `yamd_shell_build` 合适位置（紧随 `build_emoji_popup` 调用处附近）渲染：
   - 仅当 `shell->wiki_open` 且非 `shell_table_modal(shell)` 且 `!shell->emoji_open` 时绘制；位置锚在光标处（渲染态 `yamd_doc_view_caret` 结果减滚动偏移，源码态用编辑器行高与 scroll 换算），显式宽高 `w = 340.0f`、`h = clamp(56 + visible_rows * 30, 120, 380)`，夹在画布可见矩形内（底部空间不足翻到光标上方）。
   - 顶部或首行 muted 小字标题 `YAMD_T("Link to document or section")`（加入 i18n：`链接到文档或小节`）；列表最多显示前 12 个匹配项（`wiki_match_count` 为总匹配数、另用 `wiki_visible_shown` 记录实际渲染行数，上限 12；用固定 `wiki_match_indices[200]` 存候选显示项索引，显示时只画前 12 个但 `wiki_selected` 在前 `min(wiki_match_count, 200)` 匹配项中循环——简单一致：索引数组上限 200 存前 200 个匹配项下标，`wiki_match_count` 记 `min(总匹配数, 200)`，`wiki_selected` 在 `0..wiki_match_count-1` 循环，UI 显示带滚动窗口（让 `wiki_selected` 始终落在显示的 12 行窗口内：渲染起始下标 `win_start = wiki_selected >= 12 ? wiki_selected - 11 : 0`，画 `win_start` 起最多 12 行！这样键盘 Down 超过 12 项也能正常翻行且不卡顶，代码只有几行）。每个 item 渲染成一个可点击按钮/列表项，主 label 为 `YAMD_T` 无关的动态文本（文件名或小节标题，直接传 UTF-8 字符串即可）+ 隐藏稳定 id `##wiki-<rank>`，副信息 muted 显示相对路径或 `文件名 › 小节`；当前选中行高亮用 `CUI_COLOR_*`（若调 alpha 先 `cui_color_of`）或组件 selected 参数。底部 muted 提示 `YAMD_T("Enter to insert · Esc to dismiss")`。
   - 所有行 label 通过 `yamd_ui_record_text(ui, label_without_hidden_id_or_plain_text, ...)` 或直接用 `cui_button`/`cui_list_item` 自动记录文本，让无头测试能读到候选文本断言。鼠标点击某行回调只设 `shell->wiki_click_index = rank`（在 `yamd_shell` 增加 `int wiki_click_index` 初值 -1）并关闭浮层由 `app.c` 统一执行插入（避免在 shell 绘制函数里直接改文档触发重排）——**事件回传模式**：`shell->wiki_chosen = rank`（-1 表示无，仿 `sidebar_panel_request` 模式），`yamd_app_frame` 在 `yamd_shell_build` 返回后检查 `shell->wiki_chosen >= 0` 并调 `app_wiki_commit(app, index)`，然后清回 -1。这样 shell 只画 UI 不改文档，架构干净。
4. [guided] 候选池构建与匹配列表更新 helper（`src/shell/app.c` static 函数）：
   - 候选统一视图结构（在 `app.c` 定义栈/静态小数组或动态数组 `wiki_cand`）：扁平化当前 query 的匹配结果，每项含 `{kind: 0 文件 / 1 当前文档小节 / 2 其它文档小节, doc_index_in_snapshot, head_index, score, primary_text, secondary_text}`；当前文档小节项直接引用栈上临时 `yamd_md_anchor_list` 的字段，因此「构建候选匹配列表」与「消费选中项」在同一次触发/提交函数内完成（提交时**重新按最新 query 过滤一次**再取 `wiki_selected` 下标对应的项，不跨帧保存裸指针，彻底避免文档 AST 重建或快照替换导致悬垂指针！这是关键安全要求：**绝不把 `yamd_md_node*` 或标题字符串指针跨帧存进 `yamd_shell`**；跨帧只存 `wiki_match_count`、`wiki_selected` 整数与字符串 `wiki_query`，匹配列表每次需要显示或提交时现场从 `wiki_index` 快照（长期有效直到下次 swap）与当前文档 AST 生成，文件名/标题用后立即释放——若 shell 绘制需要显示候选文本，可用一个 `app` 持有的、每帧刷新并保活当帧的 UI 字符串 arena（或固定环形静态缓冲池 `static char labels[12][512]`？文件/小节名可超 512 字节——用 `app` 侧动态数组 `wiki_rows`（元素为已拷贝的字符串 `char label[256]`/`char sub[256]` 定长 256 UTF-8 安全截断或动态 free 数组）由 `yamd_shell_frame` 传 `const wiki_row_view *` 指针给 shell 画，完全和反链 `backlinks_view` 同款只读视图模式，最干净）。采用此模式：在 `shell.h` 定义只读视图 `typedef struct yamd_wiki_row_view { const char *label; const char *detail; int is_section; } yamd_wiki_row_view;`，`yamd_shell_frame` 增加 `const yamd_wiki_row_view *wiki_rows; int wiki_row_count; int wiki_total_matches;`（以及 `wiki_open` 也可放 frame 或 shell 内，`shell->wiki_open` 已固定），`app` 在每帧 build 前填充最多 12 行的 `app->wiki_view_rows[12]`（字符串拷贝到 `app->wiki_row_text[12][256]` 与 `detail[12][256]` 定长数组并做 UTF-8 边界安全截断），随帧传给 shell 只读显示，点击回传 `shell->wiki_chosen`（存的是**行窗口内 rank 对应的绝对匹配序号 `win_start + row` 或行下标**——回传绝对匹配序号 `int wiki_chosen` 最直观，app 收到后用 `win_start + chosen_row` 或 shell 直接传绝对匹配序号回 app，由 app 从「当前缓存的全量匹配索引数组」取该绝对序号项；全量匹配索引数组（元素为文件 snapshot 下标或当前文档标题 index 的小结构体，不存字符串指针，标题若指 AST 则同帧内有效——app 每帧重建匹配数组，点击回传后 app 当场按当前快照+文档 AST 重建一次匹配列表并取第 `chosen_abs` 项，重新校验目标仍存在，万无一失）。按此「索引值 + 当场重建取值」实现，无跨帧指针悬空风险。
5. [guided] `app.c` 触发、会话维护、`route_input` 键/文本路由与提交：
   - 触发检测 helper `app_wiki_try_trigger(app)`：条件全部满足才开 `shell->wiki_open = 1` 并初始化会话字段（`wiki_trigger_start = doc->caret - 2`、`wiki_query_start = doc->caret`、`wiki_selected = 0`、`wiki_click/chosen = -1`，记录 `trigger_caret` 行号）：
     - 非只读、`doc->cursors.count == 1`、`doc->caret == doc->anchor`、无 modal（`yamd_shell_modal_open(&app->shell)` false）、`!shell->emoji_open`、若已有斜杆字段预留 `!slash_open`（Step 08 字段落地前用 `!shell->emoji_open` 即可，Step 08 会补 `!wiki_open` 守卫；为了 Step 08 冷启动不改 Step 04 代码，本步在 `shell.h` 直接预留 `int slash_open;` 字段并在本步触发守卫写 `!shell->wiki_open && !shell->slash_open`——允许本步只定义字段不实现功能，避免 Step 08 回头改 wiki 触发代码！跨步重构说明清楚写明此预留字段）。
     - 光标前两个字节 `s[caret-2]=='[' && s[caret-1]=='['`，第一个 `[` 之前的连续反斜杠 `\` 数为偶数；query 当前为空或前一字节之后在同一行。
     - AST 上下文合法：从 `md` 根递归找到包含 `doc->caret` 的最内层块（先 settle/ensure 按需要），该顶层或容器块不在 `YAMD_MD_CODE_BLOCK`/`MATH_BLOCK`/`FRONT_MATTER`/`HTML_BLOCK` 及 pipe table 内；若 caret 处于 inline 节点中则向上查父链或遍历 inline 确认不落在 `YAMD_MD_CODE`、行内 math、`YAMD_MD_LINK` label 内（递归 inline 树看是否有 `LINK` 节点的 `[content_start, content_end]` 覆盖 caret 来近似排除链接 label 内部）。
   - 会话刷新 `app_wiki_refresh(app)`（在 `route_input` 的 TEXT 插入后与 Backspace 删除后调用，并每帧 `app` frame tick 做一次轻量 caret 越界校验）：
     - 若 `!wiki_open` 先跑 `try_trigger`（仅当本次事件是 TEXT 或光标移动同步后由调用方显式触发，不要每帧无输入自动重开被用户 Esc 关掉的浮层！——**关键防骚扰细节**：用户按 Esc 关掉浮层后，文档里仍留着 `[[query` 且光标还在后面，如果每帧自动 `try_trigger` 会立刻又弹出来！所以：**只在 `route_input` 的 TEXT 插入后、Backspace 删除后触发 `try_trigger/refresh`**；Esc 关闭时设一个抑制标志 `wiki_dismissed_for_trigger = 1`（或记录 `dismissed_trigger_start`），直到光标移出该行/触发串被破坏（前缀不再是 `[[`）后重置抑制标志；普通无变化帧绝不重新自动打开。测试专门写「输入 `[[a` → Esc 关闭 → 空跑 10 帧不重开 → 再输入 `b` 也不重开（或重开？明确行为：**Esc 后本次连续 query 不再自动重开，直到用户删掉 `[[` 破坏触发前缀或点击别处后再重新触发**）」并断言通过）。`dismissed_trigger_start` 记录被 dismiss 的触发起点偏移，触发串位置变化或消失时清零。
     - 打开期间校验：前缀 `[trigger_start, trigger_start+2)` 为 `[[`、无选区、`doc->caret` 在 `[query_start, 行内容末端]` 内、`[query_start, caret)` 内无 `\r\n`、不含 `']'`、字节长度 `1..64` 上限内（0 字节空 query 合法，显示全列表前 200 项；query 字节长度 ≤64）。任一失败关闭 `wiki_open`（保留文档文本）。
     - 计算 `wiki_query` 为 `[query_start, caret)` 的字符串拷入 `shell->wiki_query`（≤64 字节 + NUL），更新 `wiki_match_count`、把 `wiki_selected` 夹到 `[0, max(0, match_count-1)]`。
   - `route_input` KEY 拦截块（紧跟 `emoji_open` 块之后）：若 `app->shell.wiki_open`：
     - `ESC`：`wiki_open = 0`、设 dismiss 抑制、恢复画布焦点，返回 1（文档一字不动）。
     - `UP`/`DOWN`：若有匹配项循环移动 `wiki_selected`，返回 1（无匹配也返回 1 防止光标移出行误触发）。
     - `ENTER`（无 Ctrl/Shift/Alt）：若 `wiki_match_count > 0` 当场执行 `app_wiki_commit_selected(app)`（内部重建匹配列表取 `wiki_selected` 项并插入，见任务 6）并返回 1；若 `wiki_match_count == 0` 则关闭浮层并返回 0 让正常 Enter 换行执行。
     - `TAB`：关闭浮层并返回 0（走正常 Tab 缩进行为），测试断言。
     - `BACKSPACE`：返回 0 不拦截，由正常 Backspace 分支删除后（在 `route_input` 末尾 Backspace 处理处或统一 handled 后）调 `app_wiki_refresh`；光标若删到 `trigger_start + 1`（把第二个 `[` 删了）则前缀检查失败自动关浮层。
   - `route_input` TEXT 分支：在 `wiki_open` 且多光标 false 且非只读时，走专用分支：`yamd_editor_text(&app->doc, ev->text, ev->text_len)` 字面插入，调 `yamd_app_title(app)`，调 `app_wiki_refresh(app)`，返回 1（跳过 pending_bold、smart punct、auto pair，防止 query 内出现自动配对括号或弯引号）。粘贴含换行或大段文本经 `yamd_editor_text` 插入后触发 refresh 校验失败自动关浮层并保留用户文本（不丢数据）。
   - 其它导致光标跳出 query 的情况（鼠标点击文档别处、打开 modal、切换 tab）：每帧轻量守卫或 modal 打开时若 `wiki_open` 且触发校验不通过则关闭浮层（注意「先点浮层内按钮」的点击不应触发关闭——浮层按钮点击在同帧 `shell->wiki_chosen` 已设置，守卫检查时若 `wiki_chosen >= 0` 跳过关闭直接交给提交分支处理）。
6. [guided] 提交执行 `app_wiki_commit_index(app, int abs_match_index)`：
   - 当场用最新 query 重建匹配列表，取第 `abs_match_index`（或键盘提交时 `wiki_selected`）项；若列表已变空或下标越界则关闭浮层返回不插入。
   - **无路径源文档守卫**：若 `app->doc.path == NULL`：`shell->wiki_open = 0`，设置状态栏提示 `YAMD_T("Save the document first to insert a link")`（加入 `i18n_zh.inc`：先保存文档再插入链接），调用 `yamd_app_command(app, YAMD_CMD_SAVE)` 触发保存/另存流程后返回（**不插入任何链接文本**）。
   - 有路径时计算替换区间终点 `end = doc->caret`（会话有效保证 `caret` 在 query 末端）：从 `end` 起检查源文本 `s[end]`，若为 `']'` 则 `end++`，最多连续检查 2 次（即消费紧邻光标右侧的最多 2 个自动闭合 `]`；不检查更多 `]`，防止误吞正文的 `]]]`）。
   - 构造链接字符串（`label` 选文件项的 `name_no_ext` 或小节 `title`，若 `label` 为空回退文件名）：
     - 文档项：`rel = yamd_path_relative_to_utf8(dirname(app->doc.path), item_abs_path)`，`enc = yamd_md_link_encode_dest_path(rel)`，`link = yamd_md_link_format(label, enc, NULL)`；
     - 当前文档小节项：`anchor_enc`（用 `yamd_md_link_format(label, "", anchor_id)` 内部对 anchor 编码），输出 `[label](#anchor_id_encoded)`；
     - 其它文档小节项：`rel` + `enc` 编码路径，anchor 编码后 `yamd_md_link_format(label, enc, anchor_id)`（`yamd_md_link_format` 内部在 dest 与 anchor 间拼字面 `#`）。
     全部 malloc 字符串检查 NULL 后释放。
   - 一次 `yamd_doc_replace(&app->doc, wiki_trigger_start, end, link, link_len)`；设 `shell->wiki_open = 0`（`wiki_dismissed` 不需要设，因为触发串已被替换掉自然不触发）；`yamd_app_title(app)`、`yamd_app_title` 之外调现有编辑后更新视图同步的函数（下一帧 `doc_view_sync` 会按 revision 自动同步）与滚动跟随主光标（调 `app_apply_jump(app, doc->caret)` 或现有 caret 滚动跟随 helper，确保插入长链接后光标可见且不会误滚动窗口布局）；恢复画布键盘焦点（`shell->canvas_focus_pending = 1` 或现有焦点 API）。
7. [exact] i18n 词条加入 `src/service/i18n_zh.inc`（按 `strcmp` 顺序、不重复）：
   - `"Link to document or section"` → `"链接到文档或小节"`
   - `"Enter to insert · Esc to dismiss"`（若用纯 ASCII 避免 middot 编码问题则用 `"Enter to insert, Esc to close"`）→ `"Enter 插入，Esc 关闭"`
   - `"No matching documents or sections"`（空匹配提示）→ `"没有匹配的文档或小节"`
   - `"Save the document first to insert a link"` → `"请先保存文档再插入链接"`
   - 以及目录面板空索引时提示 `"Open a folder to browse more documents"`（若实现该提示）→ `"打开文件夹以浏览更多文档"`。每个键确认与 `i18n_zh.inc` 现有键不重复（先 Grep 检查，若已有相同英文键直接复用其现有中文翻译）。
8. [guided] 文档更新（矩阵行 `FR-MD-026` 已在 Step 03 建）：
   - 核对 `docs/02-feature-matrix.md` 中 `FR-MD-026` 行存在且 `YaMD 设计要点` 描述与最终实现一致（可微调文字但行数/统计不变，用脚本核对 §2.17 不变）。
   - 更新 `docs/03-interaction-layout.md` 双链小节：完整交互规则（`[[` 未转义触发、代码/行内代码/公式/Front Matter/链接 label/表格内不触发、`#` 前缀只搜当前文档小节、普通查询单列表混排文档与所有文档小节、Up/Down/Enter/Esc/Tab/Backspace 语义、Esc 保留原文且不自动重开直到触发串破坏、自动配对 `[[]]` 右侧最多消费 2 个 `]`、未保存文档先弹保存守卫、标准链接存储格式、Ctrl+Click 跳转）。
9. [exact] 扩展 `tests/suite_links.c`（直接追加 `TC-DL-1xx` 用例到现有 `k_cases[]`，无需改 `test_main.c`），全部带 `FR-MD-026`：
   - `yamd_wiki_score` 纯打分：中文连续子串（query `安装` 命中 `安装指南`）、英文前缀/子串/模糊排序、不匹配返回负值、稳定顺序。
   - 索引缓存与 worker 测试：临时目录造 10 篇中文/英文文件名 `.md`（含嵌套子目录、隐藏目录 `.hidden/secret.md` 确认被跳过、非 Markdown `.txt` 排除）+ 其中几篇含多级标题；调 `request` 后立即调 `yamd_wiki_index_flush`（不 Sleep 赌时序），断言快照文档数与标题数正确、`free` 干净无泄漏；修改磁盘文件触发新 generation 后旧过期结果若晚到被丢弃。
   - 无头窗口 `app` 测试（驱动真实 `yamd_shell_build` 与 `route_input`）：
     - 输入 `[` 再输入 `[`（`yamd_ui_push_text` 或键盘 TEXT 事件逐字符注入以走真实 `yamd_edit_auto_pair` 自动配对路径，分别在开启/关闭 `auto_pair_brackets` 设置下测试）：浮层打开，开启配对时 buffer 为 `[[]]`，选中目标文档提交后 buffer **不再含任何方括号残留**，经 `yamd_md_parse` 产出且仅产出 1 个 `YAMD_MD_LINK`，`node->url` 等于预期编码相对路径，`doc->caret == doc->anchor` 在链接末尾；Ctrl+Z 一次完整恢复 `[[]]` 与光标位置，再 Ctrl+Z 恢复插入前初始文本。
     - 中文文件名+空格目标（如 `产品 需求 v2.md`）插入链接后 URL 含 `%20` 且中文保留可读，`yamd_md_parse` 能解析成 LINK 节点；Ctrl+Click（直接调 `app_handle_link_click(app, node->url)` 或模拟 Ctrl+Click 真实链路）在未打开/已打开/目标含未保存修改三种状态下均切换到正确 tab 且偏移在目标标题处，未保存修改不丢。
     - `[[` 后输入中文查询（`yamd_ui_push_text` 推 `"安装"`，模拟中文 IME 上屏）过滤到对应小节候选，按 Enter 插入该小节的 `#anchor`（同文档）或 `rel#anchor`（跨文档）链接；对重名标题选第二个（标题列表里锚点 `xxx-1`）断言插入链接 fragment 为 `...#xxx-1` 且 `app_handle_link_click` 点击跳转到第二个同名标题的 offset。
     - 用 `cui_input_text` 或 `yamd_ui_push_text` 在 query 中插入括号测试不触发自动配对干扰（wiki_open 期间 TEXT 走字面插入）。
     - Esc 测试：输入 `[[` + `abc` 后按 Esc 浮层关闭、buffer 保持原文（`[[abc` 或 `[[]]abc]` 原样）、空跑 10 帧不自动重开；Backspace 逐字删除 query 与 `[` 自动关浮层。
     - 非触发位置测试：代码块内、行内代码中、行内公式内、`$` 块内、Front Matter 内、pipe 表格行内、URL 中 `\[` 转义（`\[[`）均不打开浮层；多光标激活时输入 `[[` 不弹浮层。
     - 无路径源文档：新建未保存 tab 打开 `[[` 选中条目 → 断言正文无新链接文本、`wiki_open` 关闭、触发保存/另存提示流程（检查保存 dialog 旗标或 message 状态），不写坏链接。
     - 浮层宽度与位置检查（若测试能读 CUI 矩形）：浮层宽度在 300–360pt 区间而非画布全宽（lessons 191 回归断言），点击浮层项后焦点回画布可继续打字。
10. [exact] Windows 真机走查（Release `build-release/bin/yamd.exe`）：
    - 新建测试文件夹 `realtest/docs/wf-feature-test/wikidir/` 放若干中文/英文/带空格文件名 `.md` 文档（其中 `目标笔记.md` 含多个标题含重名标题），用 YaMD 打开该文件夹作为工作区（或打开其中一篇文件）在另一篇测试文档中：
      a) 输入 `[[` 弹出浮层（检查自动配对下无残留方括号、浮层宽度正常不横贯画布）；
      b) 用微软拼音中文输入法输入目标文件名关键词过滤，Down/Enter 插入标准链接，源码模式与预览态检查落盘为标准 `[...](...)`；
      c) 再输 `[[` 选「另一篇文档的某个重名小节」插入 `#` 锚点链接，Ctrl+Click 跳转正确打开目标文件并滚到第二个重名标题；
      d) Esc 关闭浮层保留原文且不自动重弹；代码块内输 `[[` 不弹；Alt 拖动多光标后输 `[[` 不弹（跨功能冒烟）；
      e) 未保存的新建未命名文档里输 `[[` 选条目触发另存为提示而不落坏链接。
    - 测试文档测后可保留在 `realtest/docs/wf-feature-test/`（在本计划自建的测试子目录内）并在验证文档写明位置，不碰用户其它 `realtest` 文件；核对配置哈希未变。真机记录写 `docs/verification/wf-wikilink-manual.md`。

**Rollback**:
- 已本地提交：`git revert --no-edit <step04_commit>`。未提交：对本步修改的受控文件精确 `git restore`（仅限无用户先前改动的文件）或补丁反做，删除本步新建的 `src/service/wiki_index.c/.h`、`docs/verification/wf-wikilink-manual.md` 与自建测试子目录 `realtest/docs/wf-feature-test/wikidir`（仅删自建子目录内本步文件），`cmake --build build-release --parallel` 复验。

**Verification** (minimum coverage — executing agents should add boundary, round-trip, and edge-case tests beyond this list):
- [x] Automated: `cmake --build build-release --parallel`
- [x] Automated: `build-release/bin/yamd_tests.exe --filter TC-DL-`
- [x] Automated: `build-release/bin/yamd_tests.exe --filter TC-I18N`（确认词条排序/查重通过——若过滤器无此 TC 编号前缀则跑 `ctest --test-dir build-release --output-on-failure` 覆盖）
- [x] Automated: `ctest --test-dir build-release --output-on-failure`
- [x] Manual: 按任务 10 在 Release 真机窗口完成 `[[` 浮层宽度/自动配对无残留、`WM_CHAR` 中文过滤与 Down/Enter 插入、源码/预览与磁盘标准链接、重名小节 `#重名标题-1` Ctrl+Click 跳转、Esc 不重弹、代码块与 Alt 多光标不触发、未保存新建文档另存为守卫走查并写入 `docs/verification/wf-wikilink-manual.md`；真实微软拼音物理候选窗/按键时序保留「待用户亲手目视确认」，不宣称 IME 真机通过。

**Exit criteria**:
- `[[` 触发、单列表混合文档与小节过滤（含中文 IME 上屏实时过滤与 `#` 前缀过滤当前文档小节）工作稳定；开启括号自动配对时插入后无残留 `[`/`]`，落盘为 `yamd_md_parse` 可精确解析的单条标准 Markdown 链接；重名小节锚点带 `-1` 且 Ctrl+Click 跳到正确小节；Esc 保留原文且不因每帧重检反复重开；未保存源文档不写坏链接而进入保存守卫；wiki 索引使用独立任务队列且 worker 无 `YAMD_T`/CUI 调用、测试用同步 flush 确定性通过；全量 `ctest` 通过并完成真机走查记录与独立本地提交。

---

### Step 05: 反向链接工作区索引与链接解析服务 [x]

**Size**: M
**Agent**: default

**Context** (cold-start brief):
- 纯数据层/服务层索引，本步**只做索引与查询模型及单元测试，不接侧边栏 UI**（Step 06 接面板），因此本步不改 `shell.c`/`shell.h`，只改 `app.c`/`app.h` 的生命周期挂接与 `CMakeLists.txt`、测试注册。
- 可复用模块（均已在前置步骤落地）：
  - Step 03 `md_link.h`：`yamd_md_link_refs_extract`（收集 `YAMD_MD_LINK` 节点 `{start, end, url, text}`，支持 `skip_external` 排除外部 scheme）、`yamd_md_link_is_external`、`yamd_md_percent_decode`（或等价解码接口）、`yamd_path_resolve_full_utf8`、`yamd_path_same_file_utf8`、`yamd_path_dirname_utf8`。
  - Step 04 `wiki_index` 的独立任务队列与不可变快照/flush 模式（若 Step 04 把通用队列封装写成了可复用模式，可直接参照其 job cancel/wait/poll/free 写法，但**本步索引语义不同**（增量 `(mtime,size)` 缓存 + 打开 tab 内存覆盖 + 按目标路径反查），单独写 `backlink_index` 更清晰，不要硬塞进步 04 的 `wiki_index`）。
- 铁律提醒（本计划 Constraints 已核实）：
  - **绝不向用户工作区写任何索引文件/数据库**，索引全在内存。worker 线程函数内**严禁 `YAMD_T`、严禁 CUI 调用**。
  - **绝不使用 `app->tasks` 队列**（`app.c:286–293` destroy 把 `app->tasks` 剩余完成项强转 `yamd_ws_job*` 并 `yamd_workspace_free(&job->scanned)`，混入其它 job 类型必崩/堆破坏）。索引自持专属 `yamd_task_queue *`（或放在 `yamd_backlink_index` 结构体内部由模块自管理），`yamd_app_destroy` 中在 `if (app->tasks)` 块**之前**调用 `yamd_backlink_index_free/destroy` 完成 cancel → `yamd_task_queue_wait_idle` → poll 全部排空用本类型释放 → queue free。
  - 任务队列 API（`src/service/task.h`）：`yamd_task_queue_new/free`、`yamd_task_queue_submit(q, void (*run)(void *), void *user)`、`yamd_task_queue_poll(q, &user)`（UI 非阻塞取完成项）、`yamd_task_queue_wait_idle(q)`；先 Grep `cancel` 在 `src/service/task.h` 确认是否有 `yamd_task_queue_cancel`（Step 04 已查过一次，直接复用查证结果）。job 内部自带 `int cancelled` 标志供 worker 协作取消（`app.c` 的 `ws_job` 即此模式）。
  - `yamd_workspace_walk_markdown(root, visit_fn, ctx)`：枚举非隐藏目录下所有 Markdown（扩展名 `.md/.markdown/.mdown/.mkd/.qmd`，以 `yamd_workspace_is_markdown_name` 为准），上限 10,000 文件。`yamd_path_fopen`（`src/support/path.h`）做宽字符安全的 UTF-8 路径文件打开。
  - `yamd_doc` 打开 tab 遍历：`app` 有 `app->tab_count` 与 `app_tab_doc(app, i)`（见 `app.c:272–273`），每个文档 `doc->path`（`NULL` 表示未保存）与 `yamd_doc_text(doc)`/`doc->len`。
  - 工作区根目录：查 `app.h`/`workspace.h` 获取当前工作区根路径字段（如 `app->workspace.root`）。当未打开工作区文件夹时，反链根目录回退规则写死：优先工作区根；若 `app->workspace` 未打开文件夹但有打开文件 `doc->path`，用 `dirname(app->doc.path)` 作为扫描根（这样单文件模式下也能发现同目录下的反向链接，体验优于空白；扫描根变化时重建缓存 root 键）。无任何路径时 `root == NULL` 不扫描、返回空列表。
- 测试：新建 `tests/suite_backlinks.c`（本步一次性改 `tests/CMakeLists.txt` 与 `tests/test_main.c` 注册好，Step 06 只追加用例不再动这两个文件）。TC 前缀 `TC-DL-3xx`（`TC-DL-` 已归双链组使用，`3xx` 段专门留给反向链接纯索引与面板测试——先用 Grep 在 `tests/` 确认 `TC-DL-3` 未被占用，Step 04 用的是 `TC-DL-1xx`、Step 03 用 `TC-DL-0xx`，不冲突）。FR 编号 `FR-FILE-024`——先读 `tools/verify/m11_traceability.py` 对「测试引用但矩阵暂未列出的 FR」的处理规则：若脚本对测试侧孤儿 FR 不报错则本步测试描述可带 `FR-FILE-024`；若脚本会校验报错则本步测试先不带 FR 编号、等 Step 06 加矩阵行时再补描述标签（在任务里写清这个条件分支，避免盲写导致脚本门禁失败）。

**Tasks**:
1. [guided] 新建 `src/service/backlink_index.h` 与 `src/service/backlink_index.c`（加入根 `CMakeLists.txt` `yamd_core` 源列表，不碰 CUI 不调 `YAMD_T`）：
   - 数据结构：
     - `yamd_backlink_source_link { char *target_abs; char *fragment_decoded; size_t offset; }`（一个源文件中指向某规范化绝对目标路径的一个链接，`fragment_decoded` 为空串表示链到整篇文档无 `#`，非空表示目标小节 fragment 的百分号解码文本；`offset` 为链接节点在源文档中的字节起始偏移 `node->start`，用于跳转回源文档上下文）。
     - `yamd_backlink_file_entry { char *abs_path; long long mtime; long long size; int mtime_valid; yamd_backlink_source_link *links; size_t link_count; int is_override; }`（`is_override` 标记来自打开 tab 的内存覆盖而非磁盘缓存）。
     - 公开查询结果项 `yamd_backlink_item { char *source_abs_path; size_t source_offset; size_t line_number; char *link_text; char *target_fragment; }`（查询结果由模块分配并随快照/列表释放，或放只读视图数组供 Step 06 frame 直接引用，提供配套 `_free`）。
   - 磁盘 `(mtime,size)` 缓存：用跨平台 `yamd_path_stat`（查 `src/support/path.h` 的实际 stat 结构与函数签名；若封装不含 mtime 则用平台 `GetFileAttributesExW`/`stat` 在 `#ifdef _WIN32` 下取 `FILETIME` 转 int64，POSIX 取 `st_mtime`/`st_mtim`+`st_size`）获取文件 mtime 与 size；命中且未变则**不重读文件、不重新 parse AST**（直接克隆/复用该条目已解析出的 `links` 列表——注意链接解析里的 `fragment_decoded` 与 `target_abs` 是字符串所有权，克隆深拷贝避免释放冲突）。
   - 单文件解析（worker 内纯函数，可被测试直接调用）：
     - 读文件（上限 `16 * 1024 * 1024` 字节，超出跳过并记 `skipped_count`）；UTF-8 校验（`yamd_utf8_valid`）失败则跳过记 `skipped_count`（避免乱码导致解析异常，不崩溃）。
     - 调 `yamd_md_parse`（`yamd_md_options_typora` 配置，`defer_inlines = 0`）得到临时 AST（用完 `yamd_md_free`），运行 `yamd_md_link_refs_extract(md, text, len, &refs, 1 /*skip_external*/)`；
     - 对每个 ref：把 `ref.url` 按第一个 `#` 拆成 `raw_path` 与 `raw_frag`；对 `raw_path` 做 `%XX` 百分号解码得解码路径串，再调 `yamd_path_resolve_full_utf8(source_dir_abs, decoded_path, &target_abs)` 得规范化目标绝对路径；若 `raw_path` 为空串（纯 `#frag`）则 `target_abs` = 源文件自身规范化绝对路径；`fragment_decoded` 为 `raw_frag` 经 `%XX` 解码的字符串（无 `#` 时为空串）。把有效结果 push 到该源文件的 `links`（若解析失败单个链接跳过不中断整个文件）。
     - 检查 `job->cancelled` 在文件循环中每次迭代检查，置位则提前 break 并释放 job 已构建的中间快照（worker 返回不带结果或带 `cancelled=1` 标记供 UI 丢弃）。
   - job 流程（不可变快照或整批变更列表返回）：
     - `yamd_backlink_index_request_refresh(index, root_abs, force_full)`（`force_full` 或首次：提交 worker job 遍历根下全部 Markdown，对未变缓存文件从当前 `index` 已有磁盘缓存**拷贝引用只读信息**——注意 worker 不能无锁读写 UI 正在改的 `index` 缓存！为避免 worker 与 UI 线程共享缓存数据结构产生竞态，采用「不可变缓存条目 + 旧对象延迟释放（retired 列表）」的无锁所有权策略：
       a) worker 收到 `root` 字符串后自己在 worker 线程跑 `yamd_workspace_walk_markdown` 收集文件路径列表，同时读取每个文件的 `(mtime,size)` 以决定命中缓存还是重新解析：**不可变缓存条目 + retired 延迟释放**——`job` 提交时由 UI 线程记录一份现有缓存条目指针数组 `job->borrowed_entries[]`（不复制 `links` 字符串）；UI 在 job 在途期间绝不原地修改或释放这些被借用的旧条目，若索引需要更新则把被替换下来的旧条目放入 `index->retired` 待释放列表，直到队列 `wait_idle` 且所有在途 job 已被 UI poll 消费完后才统一释放 `retired`。worker 只读访问 `job->borrowed_entries` 的不可变内容（绝对安全、无需互斥锁和原子引用计数、无需深拷贝已缓存 links），对缓存未命中的文件解析生成新条目随 job 结果返回；job 结束（合并或丢弃）在 UI 线程统一释放 job 容器并检查 `retired` 是否可清理。此法零竞态且能用 `parsed_count` 精确统计本轮实际重解析文件数供测试断言增量缓存生效。
     - job 完成后 worker 通过队列返回 `{root_abs, generation, 完整的新文件条目数组（含复用指针与新 malloc 条目）、total_scanned、parsed_count、skipped_count、cancelled}`；UI `poll` 时只接受 `generation == index->latest_generation` 且 `root` 与当前请求根匹配的结果替换工作文件表（把被替换下来的旧条目移入 `retired`），不接受的 job 直接减引用/延迟释放其新建条目。
   - 打开 tab 内存覆盖层（UI 线程执行，不在 worker 做）：
     - 提供 `yamd_backlink_index_set_open_doc(index, const char *abs_path_or_null, const char *text, size_t len)` 或批量 `yamd_backlink_index_apply_open_tabs(index, docs_array, count)`：由 `app` 每轮合并后或保存/编辑防抖后传入所有有 `path` 的打开 tab 的当前内存文本（未保存修改也传），对这些规范化路径建立 `override` 条目（内容改变才重解析：记录 override 条目对应的文档 `revision` 做脏检查，`revision` 没变不重 parse！传入 `{path, text, len, revision}` 四元组即可用 `revision` 判脏），把磁盘来源文件条目中同规范化路径者替换/覆盖为内存解析出的 links 参与反链计算（保留原磁盘缓存条目在缓存表中不动以便 tab 关闭后恢复磁盘视图——设计：维护 `disk_entries` 表 + `open_overrides` 表两张表，查询时对每个源文件先查 `open_overrides` 命中则用 override 的 links，否则用 `disk_entries` 的 links！tab 关闭时只需移除该 path 的 override 项即自动回到磁盘内容，干净无误）。
     - 无 `path`（`NULL`）的未命名文档跳过 override（不会作为磁盘源文件被引用）。
   - 反链查询与增量触发接口：
     - `int yamd_backlink_query(index, const char *target_doc_abs_path, yamd_backlink_result *out)`：遍历当前有效源集合（override 优先 + 磁盘表），收集所有 `link.target_abs` 与 `target_doc_abs_path` 满足「规范化后路径相等」（在构建 target 时已规范化，直接比较字符串即可，Windows 已统一规范化盘符大小写吗？`GetFullPathNameW` 保留盘符输入大小写——所以比较用 Windows 不敏感 helper 或在 `resolve_full` 时统一把盘符字母规范化为大写！**在 `yamd_path_resolve_full_utf8` 的 Windows 分支把盘符字母统一大写 `A-Z`**，路径比较直接 `strcmp` 更快更准——这属于对 Step 03 函数的微调，本步可以在 `md_link`/path 测试补一条盘符大小写归一断言，不破坏已有测试；若不统一盘符大小写则比较处用 `_stricmp` Windows 分支，两种任选但测试锁定行为）。**排除自链**：若源文件规范化路径与目标文档路径相等（含纯 `#本文小节` 链接），跳过不计入反向链接。
       每条结果填 `line_number`（从源文本 0 到 `source_offset` 数 `\n` 加 1——为了不在查询时重读所有源文件文本，worker/override 解析时直接根据读入的文本把每个 link 的 `line_number` 预计算好存进 `source_link`！1 行加法在解析时顺手算最省），按 `source_abs_path` 升序、再按 `source_offset` 升序排序输出（用带 tie-break 的 `qsort` 保证确定性）。结果总数存 `out->total_count`，数组项数 `out->count` 封顶 `YAMD_BACKLINK_MAX_RESULTS = 5000`。
     - 生命周期与调度 API：
       `yamd_backlink_index_create(void)` / `yamd_backlink_index_destroy(yamd_backlink_index *)`（内含专属 `yamd_task_queue` cancel/wait/poll/drain/free 与所有缓存/override/retired 表释放）；
       `yamd_backlink_index_request(yamd_backlink_index *, const char *root_abs, int force)`（若已有 job 在途则置 `refresh_pending` 不并发叠多个大 job；400ms 防抖由 app 层或 index 内计时戳实现——index 内纯逻辑暴露 `request` 与 `tick` 即可，防抖计时放 `app` 层用现有帧时间或时间 API 实现更简单）；
       `yamd_backlink_index_poll(yamd_backlink_index *index)`（非阻塞取完成 job 合并；返回 `int` 表示本帧是否有新结果并入，供 UI 触发重绘）；
       `yamd_backlink_index_set_doc_override(index, path, text, len, revision)` 与 `yamd_backlink_index_clear_doc_override(index, path)`；
       `yamd_backlink_index_flush(index)`（测试确定性排空：循环 `wait_idle` + `poll` 直到没有在途 job 且无 `refresh_pending` 待提交）；
       内部统计 getter（`parsed_files_total`、`skipped_files_total`、`scanned_files_total`）供测试断言增量缓存命中跳过了多少文件解析。
2. [guided] 在 `src/shell/app.h` / `src/shell/app.c` 接入索引生命周期（本步不做侧边栏 UI，只把对象建好、销毁干净、提供测试可调用的刷新辅助）：
   - `yamd_app` 结构增加 `yamd_backlink_index *backlinks;` 与相关防抖时间字段（如 `double backlink_next_refresh_time` 或帧计数）。
   - 在 `yamd_app` 初始化处（查 `app.h` 构造函数名如 `yamd_app_create`/`yamd_app_init`）调 `yamd_backlink_index_create()`（失败允许为 NULL，后续使用判空不崩）。
   - 在 `yamd_app_destroy` 里 `app->tasks` 释放块（`app.c:286`）**之前**调 `yamd_backlink_index_destroy(app->backlinks); app->backlinks = NULL;`（该函数内部自行 cancel + wait_idle + poll 排空释放所有自有 job 和字符串表，满足 ASan/LSan 无泄漏门禁）。
   - 提供内部（非 static，供 Step 06 与测试调用）小辅助：
     `void yamd_app_backlinks_refresh(yamd_app *app, int force)`（根据当前工作区根或文档目录定扫描根并调 `yamd_backlink_index_request`）；
     `void yamd_app_backlinks_flush(yamd_app *app)`（循环调 `yamd_backlink_index_flush(app->backlinks)` 并同步当前打开 tab overrides，保证测试一句调用即可拿到包含最新磁盘与内存未保存编辑的确定性索引快照，lessons 215 要求禁止靠多跑帧赌线程调度）。
3. [exact] 新建 `tests/suite_backlinks.c` 并注册到 `tests/CMakeLists.txt` 和 `tests/test_main.c`（本步一次注册完成，Step 06 只追加 `k_cases` 项不改注册文件）。编号 `TC-DL-301` 起，用临时目录 fixture 写多个中文/英文 `.md` 文件（fixture 辅助函数自动 `yamd_path_fopen` 写盘并在用例结束清理**自己创建**的临时文件，测试结束检查临时目录无残留文件——注意索引本身不往 fixture 目录写任何文件，测试里同时断言 fixture 目录文件数只增删测试显式写入的 `.md`，验证「不在工作区写私有索引文件」）：
   - 基础正反链提取：写 `a.md`（目标文档）、`b.md`（含 `[普通链接](a.md)` 与 `[章节链接](a.md#%E5%AE%89%E8%A3%85)` 指向 `a` 的小节、引用式 `[r][ref]` + `[ref]: a.md`、图片 `![img](a.md)`、代码块 `[code](a.md)`、行内代码 `` `[ic](a.md)` ``、纯文本 `[plain]`、外部 `https://example.com/a.md`）、`c.md`（含 `[to b](../x/../b.md)` 与 `[to a](./sub/../a.md)` 大小写/点路径规范化）：刷新并 flush 后查询 `a` 的反链：
     - `b` 的 2 个有效链接（普通 + `#章节` + 引用式共 3 个有效链接到 `a`——按 fixture 精确计数断言）全部返回，行号 `line_number` 与实际行一致，目标 fragment 解码后为 `"安装"`，图片/代码块/行内代码/外部 URL 均不计；
     - 查询 `b` 只返回 `c` 中规范化解码后指向 `b` 的链接（`../x/../b.md` 正确消解到目标）。
   - 文件名含空格与中文、链接路径含 `%20` 与中文未编码原文两种写法都能解析到同一个规范化 `target_abs` 并命中同一目标查询。
   - 增量缓存命中断言：首次全量扫描 `parsed_files_total == N`；不改任何文件再 `force=0` 刷新 flush → `parsed_files_total` **不增加**（0 个文件重解析）；只改其中一个文件的文本内容（让 mtime 或 size 变化，若临时文件 mtime 精度粗导致 size 相同的替换可能 mtime 未变，测试通过改变文件 size 或在必要时更新 mtime/等待文件系统时间粒度——优先改内容使字节长度变化保证 `size` 必变，避免依赖 mtime 精度）再刷新 flush → `parsed_files_total` 只 `+1`，反链结果同步更新；新增 `.md` 文件与删除本测试自建的 `.md` 文件后刷新，反链增删正确。
   - 打开 tab 未保存覆盖：磁盘 `b.md` 原本不链 `a.md`，测试内构造 override（模拟打开 tab 里尚未保存的文本含 `[new](a.md)`）设置 `revision=1` → flush 后查 `a` 立即包含该链接且**磁盘 `b.md` 文件字节未被测试改动**（读回校验）；清除 override 或恢复旧内容后查询结果回落到磁盘原状。带 override 的 tab 关闭（clear override）后再查，恢复磁盘缓存结果。
   - 自链排除：查询 `a` 时 `a.md` 自己内部的 `[跳自己的小节](#foo)` 和 `[跳自己](a.md)` 不列入反向链接；`b` 链 `a#foo` 仍正常列入且 `target_fragment` 显示 `"foo"`。
   - 无路径与空根边界：`index` 查询目标传 `NULL`、未打开任何文件、`root = NULL` 时不崩溃返回 `count == 0`。
   - 取消与生命周期无泄漏：构造数百个文件或大文档触发 worker 后立即发起 destroy（未 flush）或在在途时多次连续 `request`（防抖合并），`destroy` 正常完成不挂死、无 crash；随后全量测试由 CTest/sanitizer 流程检查无泄漏。`flush` 后连续查询 3 次结果完全一致（幂等）。
   - 路径盘符/大小写规范化补充测试（若本步微调了 `yamd_path_resolve_full_utf8` 盘符大写规则）：同步把该断言写进 `suite_links.c` 或本套件。

**Rollback**:
- 已本地提交：`git revert --no-edit <step05_commit>`。未提交：`git restore --source=HEAD -- src/shell/app.h src/shell/app.c CMakeLists.txt tests/CMakeLists.txt tests/test_main.c`（先确认这些文件无用户先前未提交修改），删除本步新建的 `src/service/backlink_index.c/.h` 和 `tests/suite_backlinks.c`，重跑 `cmake --build build-release --parallel`。

**Verification** (minimum coverage — executing agents should add boundary, round-trip, and edge-case tests beyond this list):
- [x] Automated: `cmake --build build-release --parallel`
- [x] Automated: `build-release/bin/yamd_tests.exe --filter TC-DL-3`
- [x] Automated: `ctest --test-dir build-release --output-on-failure`

**Exit criteria**:
- `backlink_index` 独立任务队列且与 `app->tasks` 完全隔离，`yamd_app_destroy` 先 shutdown 它再销毁其它任务队列；worker 无 `YAMD_T`/CUI 调用，不在用户目录写任何索引文件；`(mtime,size)` 缓存未变文件零重解析（测试用 `parsed_files_total` 精确证明）；打开 tab 未保存内存内容按 `revision` 覆盖参与反链计算且不写回磁盘；自链、图片、代码块、外部链接排除规则正确；`yamd_app_backlinks_flush` 使测试不依赖 Sleep/帧数赌时序；全量 `ctest` 通过并独立本地提交。

---

### Step 06: 「反向链接」第 5 侧边栏面板、导航入口与点击跳转 [x]

**Size**: M
**Agent**: default

**Context** (cold-start brief):
- Step 05 已落地 `yamd_backlink_index`（`src/service/backlink_index.h`）、`yamd_app` 的 `app->backlinks`、`yamd_app_backlinks_refresh(app, force)` 与 `yamd_app_backlinks_flush(app)`、结果项结构（含 `source_abs_path`、`source_offset`、`line_number`、`link_text`、`target_fragment`）。当前侧边栏只有 4 个面板：`YAMD_SIDEBAR_OUTLINE=0`、`FILES=1`、`TREE=2`、`SEARCH=3`（`shell.h:117–122`）。本步新增第 5 个 `YAMD_SIDEBAR_BACKLINKS = 4` 并把「所有链到当前文档的链接（跨文件链接到整篇或本文某小节，排除本文自链）」显示出来，点击跳转到**源文档**的链接上下文位置。
- 必须同步修改的所有硬编码面板范围/循环点（漏一处都会导致面板切不过去、点不开或 session 重载被拒）：
  1. `src/shell/shell.h:117–122` `yamd_sidebar_panel` 加 `YAMD_SIDEBAR_BACKLINKS = 4`；同时 `yamd_shell`（约 153 行起）增加 `int backlink_jump_request;`（点击行回传选中项索引，初始化与每帧重置参照 `sidebar_panel_request` 在 `shell.c:355` 与 `7831` 行的写法——注意 `sidebar_panel_request` 是**消费后才清**还是每帧开头清：读 355/7831/5933 附近确认生命周期，让 `backlink_jump_request` 与它完全同模式，防止回传被提前清掉）。
  2. `src/shell/shell.c`：
     - `build_sidebar_contents` 约 2050 行：`if (panel < YAMD_SIDEBAR_OUTLINE || panel > YAMD_SIDEBAR_SEARCH)` 上限改为 `YAMD_SIDEBAR_BACKLINKS`；
     - 同函数 `k_sidebar_titles` 若为文件顶部 static 数组（约 `k_sidebar_titles[4] = {"Outline", "File list", "File tree", "Search"}`）扩为 `[5]` 加 `"Backlinks"`；`cui_nav_item_ex` 循环 `i < 4` 改 `i < 5`；`switch (panel)` 约 2076 行加 `case YAMD_SIDEBAR_BACKLINKS: build_backlinks_panel(shell, ui, frame); break;`；
     - 全局搜 `YAMD_SIDEBAR_SEARCH` 和 `i < 4`（限定侧栏相关）排查是否还有第二处 nav 循环/窄屏 overlay switch（如 `build_sidebar_overlay`），一并补齐；
     - `cmd_checked`（`shell.c` 约 515–540）加 `YAMD_CMD_SIDEBAR_BACKLINKS` 的勾选态判断。
  3. `src/shell/app.c`：范围校验两处——`app.c:1866` `if (panel < 0 || panel > YAMD_SIDEBAR_SEARCH)` 与 `app.c:5936` `if (panel >= YAMD_SIDEBAR_OUTLINE && panel <= YAMD_SIDEBAR_SEARCH)` 上限改为 `YAMD_SIDEBAR_BACKLINKS`；全局搜 `YAMD_SIDEBAR_SEARCH` 检查其余分支（如 `app.c:7178` 命令到面板映射）补上新枚举。`yamd_app_command` 的 `SIDEBAR_*` 分支处理处（先搜 `YAMD_CMD_SIDEBAR_SEARCH` 或 `SIDEBAR_SEARCH` 定位 switch 分支写法）加 `YAMD_CMD_SIDEBAR_BACKLINKS` 同样设置展开可见并切 `app->sidebar.panel`。
  4. `src/service/session.c` 两处 + `src/service/session.h` 注释：用 `Select-String -Path src/service/session.c -Pattern 'spanel|sidebar'` 精确定位写侧 `<= 3` 和读侧头校验 `spanel > 3u`（读侧若超范围会拒载整个 session！），放宽到 `4` / `4u`；`session.h` 对应注释 `0..3` 改 `0..4`。
- 菜单与命令表（`src/core/cmd.h`、`cmd.c`）：
  - 现有 `yamd_cmd_table` 的 `yamd_cmd_entry` 字段顺序以 `cmd.h` 结构定义为准（`{id, label, shortcut_str, menu, place, group, avail, checked, context}`），View 菜单里现有 Sidebar 切换命令（搜 `YAMD_CMD_SIDEBAR` 在 `cmd.c` 的表项）可照抄其 `group`/`checked`/`context` 格式。
  - 新枚举 `YAMD_CMD_SIDEBAR_BACKLINKS` **必须插在 `YAMD_CMD_COUNT` 紧前面**（不可插中间，否则改变后续命令 id 破坏 keymap 与测试索引）。
  - `yamd_cmd_name` 返回 `"sidebar-backlinks"`（自动支持 `keybindings.jsonc` 持久化）。默认不设快捷键（避免与现有快捷键冲突；命令面板在 Step 09/10 会自动收录该命令，本步 View 菜单可见入口也已够）。
- 侧边栏渲染与 frame 传参模式：`yamd_app_frame`（`app.c`）组装 `yamd_shell_frame`（`shell.h:849–871`），其中有 `const yamd_shell_sidebar *sidebar`（`shell.h:134–138` 只有 `visible/panel/ratio`）。建议在 `shell.h` 定义纯只读展示视图结构 `yamd_backlinks_view`（含 `int active/loading; const char *doc_label; const yamd_backlink_item *items; int count, total_count;` 及 item 类型前置声明或直接放 `backlink_index.h` 的 `yamd_backlink_item` 视图指针）加进 `yamd_shell_frame`（如 `const yamd_backlinks_view *backlinks;`，NULL 时面板画空态不崩），`app` 在组 frame 前把索引查询结果填进该视图。
  - 注意性能：不要每帧全量重建排序列表堆分配字符串！在 `yamd_app` 缓存上一次查询的目标路径与 revision/索引 generation，仅当 `(目标文档路径变化 || 索引有新合并 || override revision 变化)` 时才重新调 `yamd_backlink_query` 缓存结果数组，面板与 frame 直接借用该缓存数组指针，稳定且无每帧分配抖动。
- 窄屏 overlay 侧栏与穿透：窗口宽度小于阈值（查 `shell.c` `build_sidebar_overlay` 触发条件，约 `<900`）时侧栏以浮层形式显示；确认新面板在 overlay 模式下也正常渲染、点击反链项后跳转并适当收起 overlay（若现有点击搜索结果跳转行为会收起 overlay，照搬该行为），点击列表不把点击穿透到下方画布移动光标（CUI overlay 的 opaque/组件命中处理保证）。
- i18n：新增英文键进 `src/service/i18n_zh.inc` 按 `strcmp` 排序，测试验证中文翻译生效。
- `docs/02-feature-matrix.md` 本步加 `FR-FILE-024`（6 列，插 §2.9 最大编号 `FR-FILE-023` 后），用脚本重算同步 §2.17/2.17.1。

**Tasks**:
1. [guided] 修改 `shell.h`、`shell.c`、`app.c`、`session.c`、`session.h`、`cmd.h`、`cmd.c` 完成面板枚举、5 项导航、范围上限、session 持久化、菜单命令 `YAMD_CMD_SIDEBAR_BACKLINKS` 及 `cmd_checked`/`yamd_app_command` 分支接线（按 Context 清单逐处打勾核对，全局搜 `YAMD_SIDEBAR_SEARCH` 确认没有遗漏的 `<4` 或 `<= SEARCH` 上限）。
2. [guided] 在 `shell.c` 实现 `build_backlinks_panel(shell, ui, frame)`：
   - 视觉与间距参照现有 `build_outline_panel`/`build_search_panel`（标题区/工具栏用 `cui_box`、行用 `cui_list_item` 或 `cui_button` `full_width = true`），所有可见静态文案用 `YAMD_T`：
     - 顶部信息行：显示当前文档相对路径（或文件名）及反链总数，若 `loading` 为真在旁边用 muted 文本显示 `YAMD_T("Updating…")`（stale-while-revalidate，不清空旧列表）；右侧放一个刷新按钮 `YAMD_T("Refresh")`（稳定 id 如 `"backlinks-refresh"`，tooltip 加 `YAMD_T("Refresh backlinks")` 或只按钮文本一致）点击设 `shell->backlink_refresh_request = 1`（app 消费触发 `yamd_app_backlinks_refresh(app, 0)`）。
     - 空态分支：`doc_label` 为空或无路径（`items` 无意义且当前 doc 无 `path`）显示 `YAMD_T("Open a saved file to see backlinks")`；非只读无关（只读文档正常显示反链）；非 loading 且 `total_count == 0` 显示 `YAMD_T("No backlinks found")`。
     - 列表区用 `cui_box`（`width = CUI_FILL`，自适应或固定最大高度随现有 panel 布局）渲染缓存反链数组：每项主行文本 = 源文件**相对当前工作区根的相对路径或文件名**（在 app 组 view 时预格式化为 `display_label` 缓冲，避免在 shell 里做路径工具依赖；显示格式推荐 `文件名（相对目录）` 或 `源文件名` 主行 + 第二行 muted 副文本），副行 muted 文本 = `line_number` 前缀 `L<n>` +（若 `target_fragment` 非空显示 `→ #<fragment>` 或 `→ <fragment>`）+ `link_text` 摘要（超长 UTF-8 安全截断约 80 字节）。每项 label 带稳定隐藏后缀 `"##bl-%d"`（保证同一文件多条链接 label 文本相同时 CUI id 唯一！）。
     - 点击第 `i` 项：设 `shell->backlink_jump_request = i`（对应缓存数组下标；因为 view 数组在 app 侧缓存稳定，按下标回传最稳，app 在 frame 后处理时校验 `i < cached_count` 才跳转，越界忽略）。
     - 若 `total_count > count`（超过 5000 上限截断），底部 muted 行显示 `YAMD_T("Showing first 5000 results")`。
3. [guided] `src/shell/app.c` 面板数据与交互逻辑：
   - `app` 维护 `yamd_backlink_item *backlink_view_items` 缓存、`size_t backlink_view_count, backlink_view_total` 及失效键（`char backlink_view_target[...]` 动态字符串 + `uint64_t` 索引 generation 计数——给 `backlink_index` 加一个单调递增的 `change_serial` 字段，每次合并磁盘 job 或修改 override 时 `change_serial++`，app 缓存条件判断 `cached_target_path != 当前目标 || cached_serial != index->change_serial || active_tab_doc_revision_changed` 即可精确失效，几行代码无每帧分配！）。
   - `yamd_app_frame` 内合适位置（`yamd_shell_build` 之前）：
     - poll 索引（`yamd_backlink_index_poll`）并在有结果时驱动视图刷新；当 `app->sidebar.visible && app->sidebar.panel == YAMD_SIDEBAR_BACKLINKS`（或刚打开/切换文档/文档保存完成）触发 `yamd_app_backlinks_refresh(app, 0)` 并做防抖（记录下一次允许刷新时间戳，400ms 内多次请求合并为一次，间隔窗口结束时补刷）。低频磁盘检查：切到面板或每 2 秒面板可见且非 modal 时做一次轻量 `(mtime,size)` 刷新（复用缓存零解析开销）。
     - 同步所有有 `path` 的打开 tab 的 override（`revision` 未变内部跳过重解析，开销极低；仅在文档 revision 变化时更新 override 缓存）。
     - 消费 `shell->backlink_refresh_request` 调强制/立即刷新；消费 `shell->backlink_jump_request`：
       校验下标在缓存 `count` 内取 `item`；若当前 `app->doc.path` 与 `item.source_abs_path` 不满足 `yamd_path_same_file`（`yamd_path_same_file_utf8`），调 `yamd_app_open(app, item.source_abs_path)` 打开或切换到源 tab（保留原 tab 未保存修改），然后 `app_apply_jump(app, item.source_offset)`；若已在源 tab 直接 `app_apply_jump(app, item.source_offset)`。若目标源文件已在磁盘被删除导致 `yamd_app_open` 失败（检查 `yamd_app_open` 返回值/打开后 tab 状态），给 `message` 提示 `YAMD_T("Source file no longer exists")` 并不崩溃。只读文档照常跳转。若侧栏处于窄屏 overlay 且现有搜索点击跳转会关 overlay，照搬关闭 overlay 的做法。
   - `yamd_app_command` 支持 `YAMD_CMD_SIDEBAR_BACKLINKS`（设 `app->sidebar.visible = 1; app->sidebar.panel = YAMD_SIDEBAR_BACKLINKS;` 走现有侧边栏命令同款 case 或共用 fallthrough），并把该命令加入 Step 02 多光标「视图/面板白名单」不折叠光标集的分支（若 Step 02 写了显式枚举白名单列表，本步在此列表补上 `YAMD_CMD_SIDEBAR_BACKLINKS`——明确跨步微调点，防止切到反链面板把多光标折叠掉）。
4. [exact] i18n 词条写入 `src/service/i18n_zh.inc`（先 Grep 确认 `i18n_zh.inc` 未含同名键，按 `strcmp` 升序插入）：
   - `"Backlinks"` → `"反向链接"`
   - `"Refresh"` → `"刷新"`（若已有 `"Refresh"` 键直接复用现有译文，不重复插入！）
   - `"Refresh backlinks"` → `"刷新反向链接"`（若只用一个 Refresh 按钮可省此键，按实际 UI 字符串来）
   - `"Updating…"`（若仓库已有 `"Updating..."` 三个点 ASCII 版优先复用 ASCII 版 `"Updating..."` → `"更新中..."`，避免编码省略号差异；统一用 `"Updating..."`）→ `"更新中..."`
   - `"Open a saved file to see backlinks"` → `"打开已保存的文件以查看反向链接"`
   - `"No backlinks found"` → `"未找到反向链接"`
   - `"Showing first 5000 results"` → `"仅显示前 5000 条结果"`
   - `"Source file no longer exists"` → `"源文件已不存在"`
   菜单命令 label 若用 `"Backlinks"` 与面板标题共用同一 i18n 键最整洁（命令面板后续显示也叫「反向链接」，在 View 菜单下配合勾选标记一眼可懂；若相邻命令叫 `"Outline"`/`"Search"` 等短名则完全一致风格——核对相邻 sidebar 命令 label 是否就是 `"Outline"` 等短名，若是则命令 label 也用 `"Backlinks"` 完美对齐）。
5. [guided] 文档同步（控制在文件数 ≤15 内，把其它语种 README 留到 Step 11）：
   - `docs/02-feature-matrix.md`：在 §2.9 `FR-FILE-023` 后插入 6 列行 `FR-FILE-024`：`| FR-FILE-024 | 反向链接：无 | 第 5 侧边栏「反向链接」面板列出工作区内链接到当前文档的所有来源与目标小节，点击跳回源文档链接处 | 增强 | P1 | M8 |`；用 Python 重算 §2.17 与 §2.17.1 统计（累计已加 FR-WYS-024、FR-MD-026、FR-FILE-024 共 3 行新行，`增强` 行数、P1 数、M8 总数与总计都 +3，`P0` 仍为 111，`FR-CMD-005` 仍为原 P2 增强行）。
   - `docs/03-interaction-layout.md`：§3.4 左栏面板数由 4 改为 5，新增反向链接面板小节（数据范围：工作区/当前文件目录内跨文件链接，含指向本文小节链接、排除本文自链；点击条目打开源文件并定位到链接位置；stale-while-revalidate 刷新、行数上限 5000、只读可看；窄屏 overlay 行为一致）。若 §3.8 有 View 菜单/侧边栏命令列表，同步补反向链接面板命令。
   - `README.md`：第 58 行附近「左栏文件树/文件列表/大纲/搜索四个面板」更新为包含反向链接的五个面板（用准确自然中文措辞）。
6. [exact] 扩展 `tests/suite_backlinks.c`（只往现有 `k_cases[]` 追加 `TC-DL-32x` 项，不动 `test_main.c`/`tests/CMakeLists.txt`），测试关联 FR `FR-FILE-024`（矩阵行已在本步建立）：
   - `yamd_cmd_name(YAMD_CMD_SIDEBAR_BACKLINKS)` == `"sidebar-backlinks"`；`yamd_cmd_table` 中存在该项且 `menu == YAMD_CMD_MENU_VIEW`、默认 `yamd_keymap_binding` 无冲突；View 菜单项勾选逻辑 `cmd_checked` / `yamd_shell_command_enabled` 正常。
   - 切面板 API/UI 驱动：通过 `yamd_app_command(app, YAMD_CMD_SIDEBAR_BACKLINKS)`（走公开 app 命令入口）后断言 `app->sidebar.visible != 0` 且 `app->sidebar.panel == YAMD_SIDEBAR_BACKLINKS`；渲染若干帧检查侧栏记录文本包含源文件名、`link_text` 摘要或 `"No backlinks found"`（空态）与中文翻译词条（切语言测试后恢复）；确认越界 `panel = 5` 或 `99` 被范围守卫归一化/拒绝而非进入未定义 switch。
   - 点击跳转闭环：临时目录写 `target.md` 与 `sub/source.md`（含两处链接到 `../target.md` 与 `../target.md#sec`），打开 `target.md` 切到反链面板刷新 flush 并填充 view → 通过模拟 UI 点击第 1/2 行（或设 `shell->backlink_jump_request` 经 `yamd_app_frame` 消费的真实路径）→ 断言 `yamd_app` 当前活动 tab 变为 `source.md`，且 `doc->caret` 落在对应链接 `source_offset` 附近（精确等于 `app_apply_jump` 设置的目标 offset，或经布局 jump_pending 后正确），行号文本匹配。再模拟「源文件已被外部删除」场景点击对应缓存项：不崩溃、有提示。
   - 当前文档有未保存修改时点反链跳走：`target.md` 里改几个字不保存（`modified != 0`）再点反链跳到 `source.md`：返回 `target.md` tab 时未保存文本还在（不被覆盖丢失）。
   - session 持久化（在临时路径写 session 文件，不碰真实 `%APPDATA%` 用户 session）：
     a) `sidebar.panel = YAMD_SIDEBAR_BACKLINKS` 保存再加载，恢复 `panel == 4`；
     b) `panel = 0..3` 旧值正常恢复；
     c) 手工构造越界头字段（按 session.c 实际编码格式把 panel 字节改成 `5` 或 `99`）按现有越界规则处理，不因本步放宽而放行 `>4` 的非法值导致其它内存错误。
   - 窄屏 overlay 侧栏下渲染反链面板不崩且记录文本正确；多光标下切到反链面板 `doc->cursors.count` 保持不变（白名单生效断言）。

**Rollback**:
- 已本地提交：`git revert --no-edit <step06_commit>`。未提交：对本步受控文件（`shell.h/.c`、`app.h/.c`、`session.c/.h`、`cmd.h/.c`、`i18n_zh.inc`、`suite_backlinks.c`、3 个 docs/README）在确认无用户先前未提交改动后精确恢复，独立新增验证记录可删，`cmake --build build-release --parallel` 复验。若仅 session 范围回归出错，优先单独回退 session 三处上限改动定位。

**Verification** (minimum coverage — executing agents should add boundary, round-trip, and edge-case tests beyond this list):
- [ ] Automated: `cmake --build build-release --parallel`
- [ ] Automated: `build-release/bin/yamd_tests.exe --filter TC-DL-`
- [ ] Automated: `build-release/bin/yamd_tests.exe --filter TC-IO`（既有 session/配置序列化回归）
- [ ] Automated: `ctest --test-dir build-release --output-on-failure`
- [x] Manual: 真机 Release 构建在真实文件夹工作区测试「反向链接」面板列出谁链到当前文档（含指向某小节的链接）、点击条目跳回源文档正确行、未保存文档内容不丢、中文面板标签正常、重启应用后侧边栏仍停在「反向链接」面板（session 恢复）。写入 `docs/verification/wf-backlinks-manual.md`（可合并到 Step 06 本步任务真机记录要求中，属于本步真机硬门禁）。

**Exit criteria**:
- 侧边栏 5 个面板导航、所有 4 处范围校验、窄屏 overlay、`cmd_checked`、`yamd_app_command` 与 session 读写兼容全部接通；反链面板正确显示链到当前文档的外部来源（排除自链/代码/外部 URL/图片）并在点击后打开源文件定位到链接 offset，跳转不丢源/目标未保存修改；只读可看；本步独立本地提交，全量 `ctest` 通过且真机走查记录落盘，README 英文主文件与文档描述同步。

---

### Step 07: 斜杆菜单纯目录、块片段生成与落点计算 [x]

**Size**: M
**Agent**: default

**Context** (cold-start brief):
- 本步只做 `yamd_core` 纯逻辑（目录表、匹配排序、触发区间识别、块片段生成与光标落点、替换区间前后边界拼接）和纯单元测试；**不接 UI 浮层与按键路由**（Step 08 做）。因此本步不碰 `shell.c`/`app.c`。
- 已核实的核心格式与接口事实：
  - 提示块（GitHub Alerts）：`src/core/md_block.c:823` 附近 `md_admonition_kind` 识别**独占一行**的 `> [!NOTE]`、`> [!TIP]`、`> [!IMPORTANT]`、`> [!WARNING]`、`> [!CAUTION]`；节点类型是 `YAMD_MD_BLOCK_QUOTE`，`node->admonition` 分别为 `1..5`（FR-MD-017）。写成 `> [!NOTE] 正文` 同一行不会被识别为提示块！所以片段必须是两行：`"> [!NOTE]" + eol + "> "`，光标落在末尾 `"> "` 之后（`frag_len` 处）。
  - Mermaid/图表块识别：`md_block.c` 中 fenced code 的 info 字符串为 `"mermaid"`、`"flow"` 或 `"sequence"` 时块类型为 `YAMD_MD_DIAGRAM_BLOCK`（依赖 `options.diagrams` 开启；`yamd_md_options_typora(&opts)` 设默认选项，读 `md.h` 确认 `options.diagrams` 字段名）。**块类型为 `YAMD_MD_DIAGRAM_BLOCK` 只代表 fenced info 匹配，图表语法本身能否被自研静态渲染器解析由 `src/core/diag.c` 决定**——`diag.h`（约 62 行）声明 `yamd_diag *yamd_diag_parse(const char *source, size_t len, int hint)`，`diag.h` 里有 `YAMD_DIAG_PIE = 3` 等枚举。必须先读 `diag.h` 和 `diag.c` 开头的解析分支，确认支持的图表类型、`hint` 参数语义、错误字段（如 `diag->error` 或错误查询函数）与释放函数名（`yamd_diag_free`/`yamd_diag_free`），再用测试探针验证所选具体模板在 `yamd_md_parse`（Typora options）下是 `YAMD_MD_DIAGRAM_BLOCK` **且** `yamd_diag_parse` 解析成功无 error。绝不未测盲写 `flowchart TD` 或 `pie` 模板导致插入后正文图表报错！
  - 表格插入器：`yamd_edit_insert_table(yamd_doc *doc, int rows, int cols)`（`src/core/edit_rules.h` 或 `format.h` 声明，先 Grep 确认头文件与精确签名）在 `yamd_doc` 上插入表格；生成 3×3 默认表格片段用 scratch `yamd_doc tmp`（用 `yamd_doc_init` 初始化、`yamd_doc_free` 释放）调用后取文本，去掉首尾纯空行/换行只留完整表格行，格式与现有表格插入功能 100% 一致。
  - 块公式参考 `yamd_format_math_block`（`format.h:29` 附近声明）、代码块参考 `yamd_edit_insert_code_block`（`yamd_edit_insert_code_block`，`edit_rules.h:82` 附近声明）：同样可在 scratch `yamd_doc` 上调用后提取片段（用 scratch 文档产片段无需担心嵌套事务，因为 scratch 是一次性独立临时文档用完即 `yamd_doc_free`）；也可纯字符串按已验证格式生成——**选定在 `slash_menu.c` 用纯字符串生成器为主（输入 eol 字符串参数）并用「与 scratch 调用现有 `yamd_edit_insert_table`/`yamd_format_math_block` 格式一致性测试」锁定格式**，既纯可测又无嵌套事务坑。
  - 块类型与行列工具：`md.h` 有 `YAMD_MD_PARAGRAPH`、`YAMD_MD_BLOCK_QUOTE`、`YAMD_MD_LIST`、`YAMD_MD_ITEM`、code/math/html/front-matter/table/thematic break 等枚举名（写代码前 Grep `md.h` typedef enum 列表抄准确枚举标识符，不要猜名字）；`yamd_doc_line_start(doc, line_1based)`、`yamd_doc_line_col`、`yamd_doc_line_col` 按字符列；`doc->eol` 取 `YAMD_EOL_LF`/`YAMD_EOL_CRLF`/`YAMD_EOL_CR`。
  - 匹配可用 `yamd_workspace_fuzzy_score`（`workspace.h:102` 声明，负值表示不匹配；该函数面向 ASCII 模糊匹配，中文关键词命中由 `yamd_slash_filter` 的中文子串包含规则保证）。
- 测试套件：新建 `tests/suite_slash.c`（本步改 `CMakeLists.txt`（根 `yamd_core` 加 `src/core/slash_menu.c`）、`tests/CMakeLists.txt`、`tests/test_main.c` 一次性注册好，Step 08 只追加 `k_cases` 不改注册文件）。TC 前缀 `TC-SL-001` 起（已全局查重未占用），FR `FR-CMD-006`——`FR-CMD-006` 矩阵行放在 Step 08 还是本步？为避免测试引用未建矩阵 FR 触发 `m11_traceability.py` 孤儿检查（先在写 FR 字符串前用 Grep/Read 确认脚本是否校验测试侧孤儿 FR；稳妥统一做法：**把 `FR-CMD-006` 矩阵行也在本步 Step 07 建**，放在 §2.14 `FR-CMD-005` 紧邻之后，同步统计；Step 08 不再加行只核对更新设计描述与交互文档），这样本步测试可直接带 `FR-CMD-006` 标识无顺序矛盾。

**Tasks**:
1. [guided] 新建 `src/core/slash_menu.h` 和 `src/core/slash_menu.c`（纯 C、不 `#include` CUI、不调用 `YAMD_T`，入 `yamd_core`），实现目录常量与查询接口：
   - 类型：
     枚举 `typedef enum yamd_slash_kind`：`YAMD_SLASH_TABLE, YAMD_SLASH_MATH_BLOCK, YAMD_SLASH_CODE_BLOCK, YAMD_SLASH_QUOTE, YAMD_SLASH_CALLOUT_NOTE, YAMD_SLASH_CALLOUT_TIP, YAMD_SLASH_CALLOUT_IMPORTANT, YAMD_SLASH_CALLOUT_WARNING, YAMD_SLASH_CALLOUT_CAUTION, YAMD_SLASH_DIAGRAM_FLOW, YAMD_SLASH_DIAGRAM_SEQUENCE, YAMD_SLASH_DIAGRAM_PIE, YAMD_SLASH_DIVIDER, YAMD_SLASH_TASK_LIST`（14 种 kind；若饼图探针不支持，第 12 项枚举标识符按替代图表命名，总数保持 14 项）。
     `typedef struct yamd_slash_item { const char *key; const char *en_title; const char *keywords; yamd_slash_kind kind; } yamd_slash_item;`
   - `yamd_slash_catalog(size_t *count_out)`：返回静态 `const` 目录数组与项数（14 项）。目录项 `key`、`en_title`、`keywords` 按 D11 表固定：
     - `table` / `"Table"` / `"table tbl 表格"`；
     - `math-block` / `"Math Block"` / `"math formula latex 公式 块公式"`；
     - `code-block` / `"Code Block"` / `"code fence code block 代码块"`；
     - `quote` / `"Quote"` / `"quote blockquote 引用"`；
     - `callout-note` / `"Note Callout"` / `"note callout 提示块 备注 提示"`；
     - `callout-tip` / `"Tip Callout"` / `"tip callout 提示块 建议"`；
     - `callout-important` / `"Important Callout"` / `"important callout 提示块 重要"`；
     - `callout-warning` / `"Warning Callout"` / `"warning callout 提示块 警告 警示"`；
     - `callout-caution` / `"Caution Callout"` / `"caution callout 提示块 注意"`；
     - `diagram-flow` / `"Flowchart"` / `"mermaid flow graph flowchart diagram 图表 流程图"`；
     - `diagram-sequence` / `"Sequence Diagram"` / `"mermaid sequence diagram 图表 时序图 序列图"`；
     - `diagram-pie` / `"Pie Chart"`（或探针证不支持后替换为实测支持图表并记 Review Log）/ `"mermaid pie chart 图表 饼图"`；
     - `divider` / `"Divider"` / `"hr divider horizontal rule 分割线 分隔线"`；
     - `task-list` / `"Task List"` / `"todo task checkbox task list 任务 待办 清单"`。
   - 纯匹配器：`int yamd_slash_filter(const char *query, const size_t *query_len_opt, int *out_indices, size_t max_out, size_t *match_count_out)`（简化签名推荐：`size_t yamd_slash_filter(const char *query, int *out_indices, size_t max_out)` 返回匹配总数，`out_indices` 写入前 `min(total, max_out)` 个目录下标——query 为 NULL/空串时按目录原序输出全部 14 项返回 14；非空时按「中文/英文子串分层 + fuzzy 兜底」打分：先对 `en_title` 做大小写不敏感匹配，再对每个 `keywords` 中的空格分隔词 token 做同样匹配，再直接对 `keywords` 整串做 UTF-8 字节子串包含（覆盖中文连续词如「提示块」「表格」「公式」直接命中），分层分数：精确 1000 > 前缀 800 > 子串 600 > fuzzy 非负 0..199；同分保持目录原下标升序（用稳定排序或插入排序，比较器同分按下标小排前）。调用方传入 `out_indices` 容量 `>= 14` 即可）。
2. [guided] 触发纯函数（在 `slash_menu.h/.c`）：
   `int yamd_slash_trigger_check(const char *text, size_t len, size_t caret, int enclosing_block_type, yamd_slash_trigger *out)`（`enclosing_block_type` 传当前最内层所属块 type，或当前行不在任何块内传 `-1`；规则内部判断）：
   - 输出结构 `yamd_slash_trigger { size_t line_start; size_t line_end_no_eol; size_t line_end_full; size_t slash_start; size_t query_start; size_t query_end; }`（`line_end_full` 为该逻辑行尾 EOL 之后的字节偏移，文件末尾无 EOL 时等于 `len`）（`slash_start` 是 `'/'` 的字节偏移，`query_start = slash_start + 1`，`query_end = caret`，`line_start` 为该逻辑行首字节，`line_end_no_eol` 为该行不含换行符的内容末端字节偏移）。
   - 规则：`caret <= len` 且 `caret` 为字符边界；从 `caret` 向前找最近换行符（处理 `\r\n` 为一个行分隔：行首在 `\n` 或孤立 `\r` 之后；`line_end_no_eol` 遇到 `\r\n` 或 `\n` 或 `\r` 停在其首字节）得 `line_start` 与 `line_end_no_eol`；要求 `caret <= line_end_no_eol`（光标在行内换行符之前，不在行尾换行符之后）；在 `[line_start, caret)` 内找**唯一一个作为触发起点的 `/`**——定规则简单明确：在 `[line_start, caret)` 内找到**第一个** `/`（从 `line_start` 扫描跳过前导空格/tab 后第一个非空白字符必须是 `'/'`！这样路径 `a/b` 首字符是 `a` 不满足，`https://` 首字符是 `h` 不满足，而 `/query` 中 query 里若用户又输入了 `/`（例如 `/table/xxx`）第二个 `/` 作为 query 普通字符参与过滤、不触发第二菜单——非常干净，取「前导空白后的第一个非空白字符为 `/` 且它后面紧跟到 caret 的区间即 query」）。条件写死：
     - `[line_start, slash_start)` 内全是 `' '` 或 `'\t'`（`slash_start` 为该行前导空白后第一个非空白字节且必须是 `'/'`）；
     - `caret >= slash_start + 1` 且 `caret <= line_end_no_eol`；
     - query（`[slash_start + 1, caret)`）不含 `\r`/`\n`、字节长度 `<= 64`；若 query 长度 `>= 1` 则 query 第一个字节**不能是空格或 tab**（`/` 后紧跟空格如 `/ ` 不触发/立即关闭菜单；用户想搜时敲 `/ta` 或 `/表` 无空格）。按 D11「整行除可选前导空白与 `/query` 外无其他字符」严格执行：要求 `caret == line_end_no_eol`（即光标必须在该行内容的最末端，query 后面没有别的行内字符）！这样替换整行 `[line_start, line_end_full)` 就是整个 `/query` 加它原有的行尾换行，语义最干净无歧义，测试锁定「光标在行中插入 `/` 且右侧还有字符时不触发」）。
     - `enclosing_block_type` 排除：`YAMD_MD_CODE_BLOCK`、`MATH_BLOCK`、`FRONT_MATTER`、`HTML_BLOCK`、table 类型以及 `YAMD_MD_BLOCK_QUOTE`、`YAMD_MD_LIST`、`YAMD_MD_ITEM` 内部块均返回 0（只允许 `enclosing_block_type == -1`（无块归属新空行）或 `YAMD_MD_PARAGRAPH` 顶层段落）。块枚举常量名以 `md.h` 实际为准。
3. [guided] 片段生成纯函数（`slash_menu.c`）：
   `char *yamd_slash_build_fragment(yamd_slash_kind kind, yamd_eol eol, size_t *out_len, size_t *out_caret_rel);`
   - 内部把 `eol` 转成 `"\n"`、`"\r\n"` 或 `"\r"`；返回 `malloc` 字符串（含 NUL），`*out_caret_rel` 为插入后光标应处的片段内相对字节偏移：
     - `TABLE`：生成与 `yamd_edit_insert_table(&tmp, 3, 3)` 行结构完全一致的 3×3 表格主体文本（先用测试探针确认 `yamd_edit_insert_table(&tmp, 3, 3)` 产出的表头行、`| --- | --- | --- |` 分隔行与数据行总数，片段内部换行统一转为 `eol`），`out_caret_rel` 指向表头行第一个 `|` 与紧随空格之后的内容起始字节位置（第一个单元格内可直接打字处）。
     - `MATH_BLOCK`：`"$$" + eol + eol + "$$"`，`out_caret_rel` = 3（`"$$\n"` 的长度，即两个 `$$` 之间空行行首；CRLF 下长度用 `strlen("$$") + eol_len` 计算通用表达式）；用 `yamd_format_math_block` 在 scratch doc 的输出格式对照确认围栏与空行一致（若 `yamd_format_math_block` 输出非标准格式，以本函数经 `yamd_md_parse` Typora options 验证为 `YAMD_MD_MATH_BLOCK` 的格式为准并在测试断言解析块类型）。
     - `CODE_BLOCK`：`"```" + eol + eol + "```"`，光标 `3 + eol_len` 处。
     - `QUOTE`：`"> "`，光标 `2` 处。
     - 5 种 CALLOUT：`"> [!NOTE]"`/`"!TIP"`/`"!IMPORTANT"`/`"!WARNING"`/`"!CAUTION"` 对应行 + `eol` + `"> "`，光标在末尾 `"> "` 之后即 `frag_len` 处。
     - 3 种 DIAGRAM：起始围栏 `"```mermaid"`（或 `diag.c` 探针确认的 fence info 字符串）+ `eol` + 模板正文（含 2–3 行最小合法图定义）+ `eol` + `"```"`（末尾围栏不加尾换行，光标在围栏内正文首行行首，即起始 fence 行 EOL 之后的位置，方便用户直接编辑第一行节点代码——若模板正文有首行 `graph TD` 类型声明不宜被用户打字破坏，光标放**声明行之后的下一内容行行首**（例如 `graph TD` 后第一行缩进节点行前）或声明行尾？选定：光标落在**声明行末尾**（如 `graph TD` 后，用户按 End/回车或直接在后面写节点均可；或者更贴心放正文最后一个空内容行行首？统一选定：**光标落在起始围栏内图类型声明行（如 `graph TD`）的行尾内容端**，用户一敲回车就在声明下新增节点行且不破坏首行关键字，写进测试断言光标恰好停在声明文本末尾）。
     - `DIVIDER`：片段返回 `"---"`（末尾**不带** EOL），光标不能停在 `---` 行尾（否则用户接着打字会与 `---` 粘连成 setext 标题）——由下面 Task 4 的统一拼接规则把 `DIVIDER` 的光标落点放到 `---` 之后新建的空行行首（`frag_caret` 在 Task 4 返回值中统一换算为 `frag_len + nl_len` 处的拼接后偏移，代码内清晰实现并加测试断言落在 `---` 后独立空行）。
4. [guided] 落点拼接纯函数（`slash_menu.h/.c`）：
   `char *yamd_slash_build_replacement(const char *doc_text, size_t doc_len, yamd_eol eol, size_t line_start, size_t line_end_full, yamd_slash_kind kind, size_t *out_len, size_t *out_caret_rel);`
   - 输入整篇文档文本（只读指针，不拷贝）与触发匹配给出的**整行替换区间 `[line_start, line_end_full)`**（`line_start` 为该行行首字节；`line_end_full` 为该行行尾 EOL 之后的字节偏移，该行若是文件末尾且无 EOL 则 `line_end_full == doc_len`）。
   - 统一契约：所有 kind 的 `frag` 末尾**均不带 EOL**，内部换行统一使用 `nl`（`eol` 对应字符串，长度 `nl_len`）；拼接公式为 `replacement = prefix + frag + body_eol + suffix`，其中：
     - 前缀 `prefix`：若 `line_start` 之前紧邻的前一行存在且为非空行（前一行去除行尾 EOL 后长度 > 0），补 1 个 `nl`；若前一行是空行或处于文档开头，补 0 个。（`line_start` 之前保留的上一行 EOL 仍在文档里，因此补 1 个 `nl` 恰好在前一行后形成一个空行分隔。）
     - 主体行尾 `body_eol`：`frag` 之后固定补 1 个 `nl`，重建被替换行的换行，保证后续块从新行开始。
     - 后缀 `suffix`：若 `line_end_full` 之后仍存在下一行且该下一行首行内容非空（非空行），在 `body_eol` 之后再补 1 个 `nl` 作块间空行分隔；若 `line_end_full == doc_len` 或下一行为空行，补 0 个。
     - 光标落点 `out_caret_rel`：对于光标位于块内的 kind（table 表头首格、math `$$` 间空行、code 空行、quote、5 种 callout 末尾 `> ` 后、diagram 声明行尾、task-list `[ ] ` 后），`out_caret_rel = strlen(prefix) + frag_caret`；唯独 `DIVIDER` 设 `out_caret_rel = strlen(prefix) + frag_len + nl_len`——光标落在 `---` 主体行尾换行之后的新空行行首（后面若有下一行，光标正停在其前方那个空行行首；若到 EOF，光标停在文件末尾新行行首），绝不落在 `---` 行尾引发 setext 粘连。调用方最终光标绝对位置 = `line_start + *out_caret_rel`。
   - 边界契约：`line_start <= line_end_full <= doc_len`；区间越界时安全返回 `NULL`。
   - 把这套精确公式写进代码注释与单元测试（覆盖 6 种邻接场景：文件开头、文件末尾无换行、文件末尾带 LF、文件末尾带 CRLF、前后均非空段落、前空后非空/前非空后空，LF 与 CRLF 各测一遍），断言：
     1. 插入后 `doc->caret = doc->anchor = line_start + out_caret_rel` 位置合法 UTF-8 边界；
     2. 插入片段经 `yamd_md_parse`（Typora options）解析出的目标块类型精确等于预期（TABLE 类型/分隔表格节点、MATH_BLOCK、CODE_BLOCK、BLOCK_QUOTE 且 `admonition` 0 或 1..5、DIAGRAM_BLOCK、THEMATIC_BREAK、LIST 任务项）；
     3. 前后的原段落/标题**各自仍是独立块、文本逐字节未变**（通过解析前后 AST 节点文本列表核对，无粘块、无吞段）；
     4. 图表 3 项（或探针选定项）的源码交给 `yamd_diag_parse` 解析返回非空且无 error 字段，释放干净。
5. [exact] 在写死 3 个图表模板前先做探针确认：
   - 读 `src/core/diag.h` 和 `src/core/diag.c` 中 `yamd_diag_parse` 的分支判断（识别哪些首行关键字/缩进/`hint` 参数以及支持的图类型：flow/graph、sequence、pie、其它）。记录 `yamd_diag` 结构体错误字段名（如 `error`/`err`/`error_msg`，或 API `yamd_diag_error`）和释放函数签名。
   - 对候选流程图模板（如 fence `mermaid`、首行 `graph TD` 或 `flowchart TD`）、时序图（`sequenceDiagram` 在 `mermaid` fence 下，或 `sequence` fence 下内容格式——按 `diag.c` 实际分支）、饼图（`pie` 在 `mermaid` fence 下或独立 fence）分别写小测试用 `yamd_md_parse` + `yamd_diag_parse` 实测，**只保留解析成功且零 error 的模板**。若 `pie` 实测不被 `diag.c` 支持，按 D11 替换为 `diag.c` 支持的一种图表（如 `class`/`state`/`er`/`gantt` 中实测成功者）并把目录 key 改为对应名称（保持总目录项数 14 项不变，或在确实无替代时保留 13 项并在 `docs/02-feature-matrix.md`/`docs/03` 写明支持的具体 13 项——优先选支持的替代图表保持图表类不少于 3 种选择）。把探针结论记入本步 Progress Log 或 Review Log，供 Step 08 冷启动直接知道最终片段格式。
6. [guided] `docs/02-feature-matrix.md` 新增 `FR-CMD-006` 行并同步统计：
   - 在 §2.14「M. 命令、快捷键与偏好设置」中现有 `FR-CMD-005` 行紧邻之后插入 6 列行：`| FR-CMD-006 | 斜杆菜单：不支持 | 顶层空行输入 / 弹出可过滤菜单，插入表格、块公式、代码块、引用、5 种提示块、Mermaid 图表、分割线、任务列表等标准 Markdown 块 | 增强 | P1 | M8 |`（注意 `FR-CMD-005` 行本身的「命令面板」`增强` P2 M10 **不要动**；先 Grep `FR-CMD-005` 确认在 §2.14 的实际列内容）。
   - 用 Python 脚本重算所有 `| FR-` 行更新 §2.17 统计表与 §2.17.1 里程碑交叉表（此时累计新增 4 行增强 P1 M8：FR-WYS-024、FR-MD-026、FR-FILE-024、FR-CMD-006；若前序步骤已建则核对一致，总计相对原始基线 `+4`，`增强` 从 1 → `5`，P1 `+4`，P0 `111` 不变，P2 `12` 不变，交叉表 `增强` 行变为 `P0=0, P1=4, P2=1, 合计=5`，里程碑 M8 行总数 `21 → 25`、P0 `16` 不变、底部合计 `159 → 163`、`111` 不变——以上数值为核对参考，**最终以脚本读全表重算值为准并验证行列求和**）。
   - `docs/03-interaction-layout.md` 增加斜杆菜单规格小节（供 Step 08 UI 实现对照）：触发条件（仅单光标、非只读、顶层段落空行/空白行、前导空白后紧跟 `/`、`/` 后非空格、`caret` 在行内容末端、不在代码/公式/Front Matter/HTML/表格/列表/引用块内）、14 项目录清单与中英文关键词、提交与落点空行规则、非目标（列表/引用内暂不触发，避免容器结构破坏，后续可扩展）。
7. [exact] 新建 `tests/suite_slash.c`（注册进 `tests/CMakeLists.txt` 与 `tests/test_main.c`），`TC-SL-001` 起全部带 `FR-CMD-006`：
   - 目录完整性：14 项（或经探针调整的记录数），每项 `key`/`en_title`/`keywords` 非空、`key` 全局唯一、`kind` 与片段生成函数映射一一对应。
   - 触发纯函数正/反例矩阵：空行 `/`、缩进两空格 `  /biao` 触发且 `query` 正确；`/ `（斜杠后空格）不触发；`a/b` 不触发；`https://x/y` 不触发；光标在 `/query` 右侧还有字符的行中间不触发；`/` 前是 `\` 等字符不触发；query 长度 64 字节边界通过、65 字节拒绝；CRLF 行中偏移计算 `line_start`/`line_end_no_eol`/`line_end_full` 精确；`enclosing_block_type` 传 code/math/front-matter/html/table/quote/list/item 各类型全部拒绝，传 `-1` 或 `PARAGRAPH` 通过。
   - 匹配器：query 为空返回全部目录且顺序与目录一致；英文 `table`、`tbl`（fuzzy/子串命中表格排第一）、`code` 首项 Code Block；中文 `表格` 首项为 table、`公式` 首项为 math-block、`提示块` 一次返回全部 5 个提示块 kind（断言 5 个 callout kind 全部出现在结果中）、`流程图` 命中流程图项；不匹配乱码 query 返回 0 项。
   - 每个目录项片段 + 6 种前后邻接场景 × LF/CRLF 两种 EOL 的参数化循环测试：生成 `replacement` 后拼进模拟文档，调用 `yamd_doc_set_text`（或新建 `yamd_doc`）再 `yamd_md_parse`（`yamd_md_options_typora`）验证块类型与 `admonition`（1..5 精确对应）与表格结构尺寸，验证光标 `line_start + out_caret_rel` 处上下文符合设计（例如 table 在表头第一格内、callout 在 `> ` 后、math 在 `$$` 之间空行、divider 在 `---` 后的空行），前后相邻块内容完整未粘连；对 3 个图表片段额外断言 `yamd_diag_parse` 返回非空且 `error` 为空，并调用对应的 free 函数释放。
   - 片段与现有插入器一致性抽查：`TABLE` 片段去掉换行归一后与 scratch `yamd_doc` 调 `yamd_edit_insert_table(&tmp, 3, 3)` 的表格行文本核心内容一致（允许首尾空行差异按提取规则对齐，断言解析出的表格行列数与对齐标记完全一致）。

**Rollback**:
- 已本地提交：`git revert --no-edit <step07_commit>`。未提交：精确恢复 `CMakeLists.txt`、`tests/CMakeLists.txt`、`tests/test_main.c`、`docs/02-feature-matrix.md`、`docs/03-interaction-layout.md`（确认无用户先前未提交改动后），删除本步新建 `src/core/slash_menu.c/.h` 与 `tests/suite_slash.c`，重跑构建确认通过。

**Verification** (minimum coverage — executing agents should add boundary, round-trip, and edge-case tests beyond this list):
- [ ] Automated: `cmake --build build-release --parallel`
- [ ] Automated: `build-release/bin/yamd_tests.exe --filter TC-SL-`
- [ ] Automated: `build-release/bin/yamd_tests.exe --filter TC-MD`（表格/提示块/Mermaid 块解析既有回归）
- [ ] Automated: `ctest --test-dir build-release --output-on-failure`

**Exit criteria**:
- 纯目录、触发区间识别、匹配排序、14 种块片段与落点拼接全部在 `yamd_core` 纯函数实现，无 CUI/`YAMD_T` 依赖；所有片段（含 5 种 GitHub Alerts 的 `admonition` 1..5 和图表的 `yamd_diag_parse` 零报错）经真实解析器测试验证且与相邻块无粘连；`FR-CMD-006` 已建 6 列矩阵行且 §2.17/2.17.1 数字与脚本全表重算完全一致；全量 `ctest` 通过并独立本地提交，Progress Log 记录图表模板探针结论供 Step 08 直接使用。

---

### Step 08: 斜杆菜单浮层 UI、`/` 触发交互、中文 IME 过滤与互斥规则 [x]

**Size**: M
**Agent**: default

**Context** (cold-start brief):
- 前置 Step 07 已提供 `slash_menu.h` 纯 API：`yamd_slash_catalog`、`yamd_slash_filter`、`yamd_slash_trigger_check`（含 `line_start`、`line_end_no_eol`、`line_end_full`、`slash_start` 区间）、`yamd_slash_build_fragment`、`yamd_slash_build_replacement`（注意其替换区间约定为整行含原行尾 EOL 的 `[line_start, line_end_full)`——执行前先读 `src/core/slash_menu.h` 的函数签名与注释确认精确区间契约，严格按该契约调用，切勿凭猜测只传 `line_end_no_eol` 导致行尾换行被吃两次或漏换行）。
- Step 07 已在 `docs/02-feature-matrix.md` 建好 `FR-CMD-006` 行并在 `docs/03-interaction-layout.md` 写好触发/片段规格；`tests/suite_slash.c` 已注册好，本步直接往里追加 `k_cases` 项（无需改 `tests/CMakeLists.txt` / `test_main.c`）。Progress Log / Review Log 里有 3 种图表最终模板的探针结论。
- 跨步已定字段/互斥契约：
  - `yamd_shell` 在本步新增固定字段：`int slash_open; int slash_selected; int slash_match_count; int slash_match_indices[64];`（`shell.h` 与初始化/每帧重置位置处理）。Step 04 已预留 `int slash_open;`（若 Step 04 按提示预留了该字段，本步**先检查 `shell.h` 是否已存在 `slash_open` 避免重复定义**；Step 04 的 `wiki_open` 字段已存在）。`emoji_open` 与 `wiki_open` 均已存在。
  - 跨步互斥补丁点（明确范围，执行者知道去哪改旧代码）：
    1. Step 04 在 `app.c` 写的 wiki 触发守卫处（搜 `wiki_open` 在 `app.c` 的触发条件 helper）确认已检查 `!shell->slash_open`（若 Step 04 已预留字段写了 `!slash_open` 则自动生效，无需再改；若没写则补上这一句并加测试）；
    2. 在 `emoji_refresh`（`app.c` 中 Grep 定位）入口加 `if (shell->slash_open || shell->wiki_open || doc->cursors.count > 1) { if (shell->emoji_open) shell->emoji_open = 0; return; }`（emoji 与 wiki/slash 同开时 emoji 让位；若 emoji 已开时用户在某行输 `/`，按下面打开条件 `!emoji_open` 处理——如果当前行触发斜杆时 emoji 开着，则斜杆触发优先开 slash 并关 emoji，二选一写死：**slash 触发成功时关闭 `emoji_open` 和 `wiki_open`；wiki 打开期间 slash 不触发**）。
- UI 参考：
  - `build_emoji_popup`（`shell.c:4499–4518`）：无模态 `cui_overlay_begin(ctx, "emoji-completion", x, y, w, h, &oo)` + `cui_overlay_end`，`cui_button(..., .full_width = true)` 或 list item，用 `yamd_ui_record_text` 记录文本供断言。
  - `shell.c` `yamd_shell_build` 中 `build_emoji_popup` 调用点附近（搜 `build_emoji_popup(` 找调用行）；`yamd_shell_build` 末尾的 `canvas_focus_pending` / `shell_table_modal` 焦点归还（约 8545–8553）。
  - 光标屏幕位置：渲染态 `yamd_doc_view_caret(&shell->view, doc->caret, &cx, &cy, &ch)`（注意 `cy` 的坐标系——`paint_caret` 用 `(y - origin_y)` 画，查 `paint_caret` 调用时 `origin_y` 传入值确认 `y` 是相对视口还是文档坐标，确保弹层贴在光标正下方或上方；源码态用 `editor_view` 现有 caret 屏幕矩形计算函数——搜 `editor_view` 里 caret 坐标计算 helper 复用）。
- 插入事务与撤销光标精确恢复（源码已验证机制）：
  - `yamd_doc_replace` 内部 implicit 事务在返回前就会 `yamd_doc_end_transaction`（把当时的 `caret_after` 写进 `t`）。所以本步提交块时必须**显式包一层事务并在 `end_transaction` 前设好最终光标**：
    ```c
    yamd_doc_begin_transaction(doc);
    int ok = yamd_doc_replace(doc, start, end, rep, rep_len);
    if (ok) { doc->caret = doc->anchor = landing; }
    yamd_doc_end_transaction(doc);
    ```
    已核实 `yamd_doc_begin_transaction` 在 `!txn_open` 时新建 `open_txn`；内层 `yamd_doc_replace` 检测到 `doc->open_txn != NULL` 会复用外层事务不自行 end；最后外层 `yamd_doc_end_transaction` 在 `doc.c:561–562` 读取刚设好的 `landing` 记为 `caret_after`。一次 Ctrl+Z 撤销该事务后恢复到插入前文本与 `caret_before`（插入前光标位置由 `begin_transaction` 时的 `txn_new` 捕获——注意 `yamd_doc_begin_transaction` 必须在改文档**之前**调，此时 `doc->caret` 还是插入前光标，正确！）。之后再调 `app_apply_jump(app, landing)`（内部 `doc->caret = offset` 与 `landing` 相同幂等 + 触发滚动跟随与 `jump_pending` 布局重试）和 `yamd_app_title(app)`。多光标下斜杆不触发，无需考虑光标集折叠（单光标事务默认 `cursors` 为 1 元素，若原 `cursors.count > 1` 已被守卫拦截根本不会进斜杆提交）。
- 真机要求：本步完成斜杆菜单用户可见功能，必须做一次 Windows Release 真机走查（含中文微软拼音输入中文过滤词）并写验证文档（用户偏好：每个功能逐个真机验证）。

**Tasks**:
1. [guided] `src/shell/shell.h` 增加/确认 `slash_open`（无重复定义）、`slash_selected`、`slash_match_count`、`slash_match_indices[64]`、`slash_visible_count`（本帧显示行数供 app 或测试观察）及 `int slash_commit_index;`（鼠标点击行回传的**目录项下标**或匹配下标——推荐回传**匹配列表中的选中下标** `slash_commit_index`（`-1` 无，有效 `0..match_count-1`），与键盘 Enter 走同一个 `app_slash_commit(app, match_rank)` 函数，避免两条路径行为分叉）。在 `shell.c` 初始化/每帧重置区设置 `slash_commit_index = -1`（仿 `sidebar_panel_request` 的清理时机，保证点击当帧回传给 app 后下一帧清）。
2. [guided] `src/shell/shell.c` 实现 `build_slash_popup` 并在 `yamd_shell_build` 中 `build_emoji_popup` 附近调用（仅 `shell->slash_open` 且 `!shell_table_modal(shell)` 时画）：
   - 浮层锚在 `/` 光标位置（转换到画布/窗口屏幕坐标），显式传宽高：`w = 320.0f`，每行高约 30pt，可见行数 `vis = min(slash_match_count, 10)`，若无匹配则画一行无匹配提示，`h` 按内容精确计算（含底部 `Enter/Esc` 提示行约 28pt，总高夹在 `64..380`pt），底部空间不足翻到光标上方并夹在窗口可视区内。严禁 `w <= 0`（lessons 191）。
   - 每一项显示 `YAMD_T(item->en_title)`（中文环境显示中文标题）+ 英文副标签或关键词提示（如 muted `item->en_title` 若主标题已翻译、或显示 `key` 短英文别名方便对照，别重复显示两次一模一样的英文——中文环境下主行显示中文标题、副行小字显示英文 `en_title`；英文环境下主行 `en_title` 不显示副行重复文本）。项 id 用 `"##slash-%d"` 稳定后缀，`cui_button` 或 `cui_list_item` 设置选中态，文本通过 `yamd_ui_record_text` 可观测（按钮自动记录文本的惯例沿用现有测试验证方式）。
   - `slash_match_count == 0` 时画一行不可点击 muted 文本 `YAMD_T("No matching blocks")`。
   - 底部提示 `YAMD_T("Enter to insert, Esc to close")`（与 Step 04 wiki 共用同一 i18n 键，若 Step 04 已加进 `i18n_zh.inc` 则**直接复用不重复添加**！先 Grep `i18n_zh.inc` 检查）。
   - 用户点击第 `rank` 行：设 `shell->slash_commit_index = win_start + row_offset`（回传绝对匹配序号 `0..match_count-1`），**不在 shell 内直接改文档**；同时不在画布命中逻辑里把这次点击当成文本点击（`cui_overlay_begin` 组件本身拦截鼠标 hot/active；再检查 `yamd_shell_build` 画布鼠标按下处理处（约 8238 行）开头是否有 `cui_wants_mouse(ctx)` 或对 overlay 内点击的豁免——**必须实测验证点击浮层按钮不会改变 `doc->caret`**：若浮层按钮点击同时让画布状态机看到 `mpressed` 而移动了光标，会导致提交前光标已跑出 query！防护方法：画布普通鼠标按下处理最前面加条件 `&& !shell->slash_open && !shell->wiki_open`（或在浮层区域矩形内时跳过画布 press 处理——更通用的方式：浮层打开时把 `slash` 加入画布点击豁免守卫 `!shell->emoji_open && !shell->slash_open && !shell->wiki_open`？注意 `emoji_open` 原来怎么防穿透的，Grep `emoji_open` 在 `shell.c` 画布鼠标代码附近看它是否已有豁免写法，直接照搬同款机制；若没有豁免则对「鼠标按下点落在 slash 浮层矩形内」跳过画布 `press_in_canvas` 设置，测试必须覆盖「点击弹层第 3 项后文档光标偏移在插入前始终未被鼠标点击改变，提交后落在块内设计位置」）。
3. [guided] `src/shell/app.c` 斜杆会话刷新、路由与提交逻辑：
   - 增加 static helper：
     - `app_slash_close(app)`：清 `shell->slash_open = 0`、`shell->slash_selected = 0`、`shell->slash_match_count = 0`，不改文档文本。
     - `app_slash_update_matches(app, const yamd_slash_trigger *trig)`：把 `[trig->query_start, trig->query_end)` 的 query 字符串拷到局部 `char q[65]`（长度 ≤64 保证不溢出），调 `yamd_slash_filter(q, shell->slash_match_indices, 64)` 得匹配总数存 `shell->slash_match_count`，可见展示数量若 `slash_match_indices` 只存 64 而目录总共才 14 项则 `match_count <= 14` 永不超 64（因为目录只有 14 项，匹配数上界就是 14！数组 64 绰绰有余）；`slash_selected` 夹到 `[0, match_count - 1]`（`match_count == 0` 时置 0）。
     - `app_slash_revalidate(app)`（在 TEXT/Backspace 后及每帧 `yamd_app_frame` 轻量调用）：若 `!slash_open` 直接返回；若当前 `&app->doc` 不是触发时的文档（可用会话缓存 `yamd_doc *slash_doc` 指针或触发所在 tab 下标比较——**必须检查同 tab 切换**：切 tab 时 `&app->doc` 地址可能变化，也可能多个 tab 用同一个文档池地址复用！最稳：打开时记录 `app->active_tab`（或当前 tab 索引/ID，查 `app.h` 当前活动 tab 字段名）存入会话字段，切 tab 立即 `app_slash_close`）；若有 modal 打开、`doc->cursors.count > 1`、`doc->caret != doc->anchor`（非空选区）则关闭；否则调 `yamd_slash_trigger_check` 并用当前 AST 顶层/最内层块类型检查 `enclosing_block_type`（与 Step 07 同一 helper 逻辑，抽一个共用 static 函数 `app_slash_match_context(app, &trig)` 算 `enclosing_block_type` 再调纯 `yamd_slash_trigger_check`，同时校验触发前缀未被破坏），成功则 `app_slash_update_matches` 并**要求当前匹配到的 `slash_start` 与会话首次打开记录的 `slash_start` 完全一致**（防止光标跑到本行另一个 `/` 触发位置导致会话串台）；失败则 `app_slash_close`。
   - 打开时机（`route_input` `YAMD_UI_EVENT_TEXT` 正常处理成功返回 1 的路径末尾，与 `emoji_refresh` 并列调用 `app_slash_after_text(app, ev)`）：
     - 仅当本次 `ev->text_len == 1 && ev->text[0] == '/'`（恰好敲了一个斜杠字符；中文 IME 或粘贴别的文本走会话内 refresh 而非新触发）、单光标（`doc->cursors.count == 1` 且 `doc->caret == doc->anchor`）、非只读、`yamd_shell_modal_open`、当前 `app_slash_match_context` 纯函数触发检查通过（它已含非空格 query 首字符/行末端等校验）：置 `shell->slash_open = 1`、`shell->slash_selected = 0`，记录 `slash_session_tab` 与 `slash_session_trigger_start`，同时**关掉** `shell->emoji_open = 0; shell->wiki_open = 0;`（若 `wiki_open` 正开着则根本不在 slash 触发分支启动，保证一次只开一个浮层——所以在 `wiki_open` 为 1 时直接不启动 slash，`wiki_open` 期间输入 `/` 只是 query 一部分；`emoji_open` 为 1 时若本行满足斜杆条件则斜杆优先关 emoji 开 slash，否则不触发）。
   - 打开期间 TEXT 拦截分支（放在 `route_input` `YAMD_UI_EVENT_TEXT` 的 `pending_bold`、smart punct、`yamd_edit_auto_pair` **之前**）：
     - 若 `shell->slash_open`：只读时关浮层返回 1；否则直接用 `yamd_editor_text`字面插入 `ev->text`（支持中文 IME 上屏的「表」「公式」等中文词），调 `yamd_app_title` 和 `app_slash_revalidate(app)`，返回 1（跳过 auto pair、smart punct、pending_bold，也不调 `emoji_refresh`）。若插入导致跨行/query 超长，`revalidate` 自动关浮层但已插入文本原样保留（不丢用户输入）。
   - 打开期间 KEY 拦截（在 `route_input` `YAMD_UI_EVENT_KEY` 分支中，与 `emoji_open`/`wiki_open` 块并列，放在普通移动键处理**之前**）：
     - `ESC`：`app_slash_close(app)`，设 `canvas_focus_pending` 或保持画布焦点，返回 1（文档里 `/query` 原样保留）。
     - `UP`/`DOWN`：若 `match_count > 0` 循环移动 `slash_selected`（`UP`：`sel == 0 ? match_count-1 : sel-1`；`DOWN`：`(sel+1) % match_count`），返回 1。
     - `ENTER`（无 Ctrl/Alt/Shift）：若 `match_count > 0` 调 `app_slash_commit(app, shell->slash_selected)` 并返回 1（提交函数内部关闭菜单并完成插入）；若 `match_count == 0` 关闭浮层并返回 0 走正常换行（与 wiki 空匹配行为一致，写测试）。
     - `TAB`：不拦截提交，关闭浮层并返回 0 走正常 Tab 行为（按 D12 选定契约，写测试断言菜单关闭且未插入块）。
     - `BACKSPACE`：不拦截（返回 0），让正常 Backspace 执行——在 Backspace 执行后的 `route_input` 公共收尾处（现在调 `emoji_refresh(app)` 的位置附近）调 `app_slash_revalidate(app)`，使删 query 时实时恢复更多候选、把 `/` 删掉后自动关浮层。
   - 外部光标移动/点击关闭：在 `yamd_app_frame` 每帧处理 `shell->slash_commit_index` **之后**（若 `slash_commit_index >= 0` 优先直接提交对应匹配序号并清回 -1，不走 revalidate 防止鼠标点浮层导致先关）调 `app_slash_revalidate(app)`（revalidate 内部要求 `caret` 仍在当前 `slash` 会话行的 `query` 有效范围且前缀匹配；用户在画布其它地方点了一下导致 `doc->caret` 改变 → `caret` 不满足 `query_end` 位置/行触发区间则自动关闭浮层，已插入的文本不动）。
   - 提交函数 `app_slash_commit(app, int match_rank)`：
     1. 当场重新执行 `app_slash_match_context` 取得**最新** `trig` 区间与匹配列表，若触发已失效或 `match_rank` 越界则 `app_slash_close` 返回；
     2. 取 `dir_index = shell->slash_match_indices[match_rank]`（重新算 filter 确保一致），得 `yamd_slash_item` 的 `kind`；
     3. 调 `yamd_slash_build_replacement` 传入 `doc->path` 无关的 `yamd_doc_text(doc)`、`doc->len`、`doc->eol` 和**最新** `trig` 对应的替换区间（按 Step 07 契约传 `line_start` 与 `line_end_full`），得到 `rep, rep_len, caret_rel`；
     4. 先 `app_slash_close(app)`（关闭浮层状态），然后按 Context 给出的 4 行事务模板执行 `begin_transaction` → `yamd_doc_replace`→ 设 `doc->caret = doc->anchor = trig.line_start + caret_rel` → `end_transaction`；
     5. 成功后 `yamd_app_title(app)`、清 `view.goal_valid`（按 `app.c` 现有清 goal_valid 的写法）、调 `app_apply_jump(app, landing)` 触发滚动跟随（或现有 caret follow helper），保持画布键盘焦点（`shell->canvas_focus_pending = 1` 若 CUI 焦点被按钮占用则恢复正常——写测试验证提交后下一帧 `yamd_ui_push_text` 能直接插入正文）。
     6. 注意 `app_slash_commit` 中局部变量 `landing` 在关闭事务前算好，提交后若 `slash_open` 已 false 不触发 revalidate 重开。
4. [exact] i18n 词条补齐（`src/service/i18n_zh.inc`，先 Grep 去重再按 `strcmp` 字节序插入，在 `tests/suite_slash.c` 内写词条排序/翻译断言并恢复语言）：
   - `"Table"` → `"表格"`（先查重！`Table` 很可能已在表菜单词条里存在，若存在直接复用不重复插）
   - `"Math Block"` → `"块公式"`
   - `"Code Block"` → `"代码块"`（大概率已存在，查重复用）
   - `"Quote"` → `"引用块"`（查重，若已有 `"Quote"` → `"引用"` 则直接复用现有译文不改原键值以免破坏既有菜单测试）
   - `"Note Callout"` → `"备注提示块"`、`"Tip Callout"` → `"建议提示块"`、`"Important Callout"` → `"重要提示块"`、`"Warning Callout"` → `"警告提示块"`、`"Caution Callout"` → `"注意提示块"`（5 个键各自独立）
   - `"Flowchart"` → `"流程图"`（查重）`"Sequence Diagram"` → `"时序图"`（若第 12 项探针替换为其它图表，同步加对应英文 title 的中文译文）`"Pie Chart"` → `"饼图"`
   - `"Divider"` → `"分割线"`（查重）
   - `"Task List"` → `"任务列表"`（查重）
   - `"No matching blocks"` → `"没有匹配的块"`
   - `"Enter to insert, Esc to close"` → `"Enter 插入，Esc 关闭"`（复用 Step 04 若已建）
   - 注意：如果目录某项英文 title 与现有菜单项英文键**部分重合但期望中文译名不同**（如现有 `"Quote"` 已译为 `"引用"`），**必须复用现有译文**（菜单一致性优先），不要为斜杆强行改全库同一个键的中文值；在测试里断言 `YAMD_T(item->en_title)` 非空且不为未翻译英文（若与英文同形的专有名词如 `Table` 已翻译则正常）。
5. [guided] 文档更新（本步控制在 8–10 文件，不碰 `todo.md` 集中留 Step 11）：
   - `docs/02-feature-matrix.md`：核对 `FR-CMD-006` 行存在、`YaMD 设计要点` 列描述与实际目录一致（如有图表模板探针调整同步改文字），用脚本核对 §2.17 统计无意外漂移。
   - `docs/03-interaction-layout.md`：在斜杆小节补齐完整交互细节（`/` 单字符即时输入才触发、粘贴以 `/` 开头的整段文本不触发；打开期间 query 字面插入不走自动括号/智能标点；Up/Down/Enter/Esc/Tab/Backspace 行为；Esc 保留 `/query`；与 wiki/emoji 互斥优先级；点击浮层不移动画布光标且点击后焦点回画布；块间空行自动补齐规则与 Ctrl+Z 撤销两次语义）。
6. [exact] 扩展 `tests/suite_slash.c` 追加 UI/集成用例 `TC-SL-1xx`（全部描述与函数体注释带 `FR-CMD-006`）：
   - 触发弹出：在无头 `yamd_app` 窗口中新建空段落，`yamd_ui_push_text` 推 `"/"` 驱动真实 `yamd_app_frame`/`route_input` 后断言 `shell.slash_open == 1`，浮层记录文本包含「表格」英文对应 `YAMD_T("Table")` 或 `"Table"` 项；在代码块内、URL `https://` 中间、非空行句尾输入 `/` 断言 `slash_open == 0`；粘贴（用 TEXT 事件一次推多字符 `"path/to"`）不触发斜杆。
   - 中文 IME 上屏过滤：浮层打开后通过 `yamd_ui_push_text`（模拟中文输入法上屏提交字符串）推中文 `"表格"`，多帧后断言文档 query 为 `/表格`、`slash_match_count >= 1` 且首个匹配目录项 `kind == YAMD_SLASH_TABLE`（注意文档里 query 仍是中文 `/表格`，提交时整个 `[line_start, line_end_full)` 被替换为表格片段——源码中不残留 `/表格` 字符，断言源码无 `/` 残留！）；同样测推 `"公式"` 与 `"提示块"`（`"提示块"` 下 `slash_match_count` 应等于 5 对应 5 个 callout）。
   - 英文过滤与键盘导航：`/` 后推 `"math"` 匹配到 Math Block；Down 移动 `slash_selected` 循环正确；Up 循环回绕。
   - Enter 插入闭环（对 table、math、5 种 callout 中抽 note+warning 两种全测、diagram flow、divider 各测一次）：执行后 `slash_open == 0`，文档源码含预期片段且**不含 `/query` 触发文本**；`yamd_doc` 解析出正确块类型/`admonition`；光标 `doc->caret == doc->anchor` 落在设计位置；下一次直接推 `yamd_ui_push_text` 普通字符能落到光标处正文（验证焦点回到画布）；第 1 次 Ctrl+Z 恢复插入前 `/query` 文本与原光标，再 Ctrl+Z 把 `/` 前的输入也正常按普通撤销步回退。
   - Esc 保留原文：输入 `/ta` 后按 Esc，`slash_open == 0` 且 `doc` 文本保持 `/ta`（若中途无自动配对因为斜杆不是括号就是干净的 `/ta`）；空跑 5 帧不重新打开（因为打开只靠敲 `/` 单字符触发，query 后续输入走 revalidate 不重开——测试验证 Esc 后紧接着推 `b` 变成 `/tab` 时是否重开？由于 `/tab` 不是本次新敲 `/`，不会走新触发分支，保持关闭——这个「Esc 后输入后续字符不骚扰重开」行为写测试锁定，用户重新按 Backspace 删掉再敲 `/` 才重开，符合直觉）。
   - Backspace 缩 query：输入 `/xyz`（匹配为空 `slash_match_count == 0` 浮层仍开着显示无匹配提示）→ Backspace 删回 `/x` 或 `/` 时匹配数恢复增大；再 Backspace 删掉 `/` 本身后 `slash_open == 0`。
   - 互斥测试：多光标（先用 Alt+drag 或 `yamd_doc_set_cursors` 设 2 个光标）下输入 `/` 断言 `slash_open == 0`；wiki 浮层打开时 `slash_open` 不会打开（输入 `/` 被当作 wiki query 一部分）；slash 浮层打开时输入触发 emoji 的字符不打开 emoji；打开 Quick Open（`yamd_app_command` Quick Open）或 Preferences modal 后 `slash_open` 关闭。
   - 鼠标点击测试：记录点击前 `doc->caret`（在 query 末端），对浮层可见第 2/3 行执行真实 CUI 鼠标点击（move → down → up 帧序列），断言点击后插入的是**所点击那一行对应的块**（而不是键盘当前高亮项的块、且光标没有先被画布点击移动到别处导致插入错位/产生多份替换），插入后焦点回画布、浮层关闭。浮层宽度断言为按最长菜单项自适应（`128..320pt`，中文约 145pt）而不是全画布宽。
   - i18n 中文测试：切到中文环境（仿 `tests/suite_settings.c` 中 `TC-I18N-003` 的 `setenv`/配置方式），确认新词条中文译文返回非英文原串且全部新加键在 `i18n_zh.inc` 中 `strcmp` 升序无重复，测试结束恢复语言设置。
7. [exact] Windows 真机走查（Release `build-release/bin/yamd.exe`）：
   - 在 `realtest/docs/wf-feature-test/` 下新建 `slash-test.md`（空文件或几段示例文字），用刚构建的 Release `yamd.exe` 打开：
     a) 顶层空行输 `/` 弹出中文菜单（默认 `YAMD_LANG` 中文界面下确认显示「表格」「块公式」「备注提示块」等中文名），宽度按最长菜单项自适应（`128..320pt`，实测中文菜单约 145pt，不再固定 320pt）不拉满画布、紧贴光标下方且底部不溢出；
     b) 用微软拼音中文输入法输「表」过滤并回车插入表格，光标落在表头第一格直接打字输入中文表头正常（注意斜杆 query 阶段中文进的是过滤词、插入后 IME 仍正常上屏到表格单元格）；
     c) 再插块公式并输入 `E = mc^2` 确认公式块正常渲染无解析错误；
     d) 依次插入 Mermaid 流程图（选真机流程图模板，检查正文静态 Mermaid 渲染出图形无报错文字，并可点图表右上角「在画布中查看图表」确认交互画布能打开）、时序图、饼图（或探针确定的替代图）；
     e) 逐个插入 5 种提示块确认左侧颜色/标题/图标识别为 GitHub Alerts 而非普通引用，在正文行输入中文正常；
     f) 斜杆菜单中按 Esc 保留 `/` 原文、删除 `/` 关闭、代码块里输 `/` 不弹、多光标下输 `/` 不弹。
   - 测后核对 `%APPDATA%\YaMD\config.jsonc` 未变（若改过快捷键/语言测试配置务必还原）；截图与步骤写入 `docs/verification/wf-slash-manual.md`。

**Rollback**:
- 已本地提交：`git revert --no-edit <step08_commit>`。未提交：精确恢复 `shell.c/.h`、`app.c`、`i18n_zh.inc`、`suite_slash.c`、两份 docs（确认无用户先前未提交改动），删除本步新建验证文档与 `slash-test.md`（仅自建文件），重跑构建测试。

**Verification** (minimum coverage — executing agents should add boundary, round-trip, and edge-case tests beyond this list):
- [x] Automated: `cmake --build build-release --parallel`
- [x] Automated: `build-release/bin/yamd_tests.exe --filter TC-SL-`
- [x] Automated: `build-release/bin/yamd_tests.exe --filter TC-MC-`（多光标与斜杆互斥/回退交叉验证）
- [x] Automated: `ctest --test-dir build-release --output-on-failure`
- [x] Manual: 按任务 7 真机完成 `/` 中文输入法过滤、表格/公式/图表/5 种提示块插入与渲染、撤销恢复与互斥走查，记录到 `docs/verification/wf-slash-manual.md`。

**Exit criteria**:
- `/` 在合规顶层空行触发按最长菜单项自适应宽度（`128..320pt`，中文实机约 145pt）的无模态卡片浮层；中文 IME 上屏词实时过滤且插入后文档无 `/query` 残留；插入的表格/公式/图表/提示块均被 `yamd_md_parse` 与静态图表渲染识别且图表 `diag` 无错；Esc/Tab/Backspace/鼠标点击与焦点归还行为符合测试锁定规则；与 wiki/emoji/多光标互斥且切 tab/modal 自动关闭；i18n 词条按 `strcmp` 排序查重；全量 `ctest` 通过、真机走查记录落盘并独立本地提交。

---

### Step 09: 命令面板命令注册、`Ctrl+Shift+P` 默认快捷键与基础模态弹窗 [>]

**Size**: M
**Agent**: default

**Context** (cold-start brief):
- 命令系统已核实事实：
  - `src/core/cmd.h`：`yamd_command` 枚举非 `NONE`/`COUNT` 项原有 99 个，新增 Step 06 的 `YAMD_CMD_SIDEBAR_BACKLINKS` 后相应 +1；新枚举 `YAMD_CMD_COMMAND_PALETTE` **必须插在 `YAMD_CMD_COUNT` 紧前面**（因为 `yamd_keymap` 的 `binding[YAMD_CMD_COUNT]`、`known[]`、`overridden[]` 按命令 id 作数组下标）。
  - `src/core/cmd.c`：`yamd_cmd_table` 是 `{id, label, shortcut_str, menu, place, group, avail, checked, context}` 结构数组（**先读 `cmd.h` 中 `yamd_cmd_entry` 字段定义按真实字段顺序和类型填写**）。原有表 98 条 + Step 06 反向链接 1 条 = 当前 99 条；唯一不在表内的命令是内部回传 `YAMD_CMD_SET_CACHE_DIR`（其前置命令 `YAMD_CMD_CHOOSE_CACHE_DIR` 在表里）。`place` 宏 `YAMD_CMD_IN_MENU = 1u<<0`、`YAMD_CMD_IN_CONTEXT = 1u<<1`；`menu` 含 `YAMD_CMD_MENU_NONE/FILE/EDIT/VIEW/FORMAT/EXPORT/HELP`；`avail` 含 `YAMD_CMD_AVAIL_ALWAYS/PATH/SELECTION/CLIPBOARD/UNDO/REDO/EXPORT_ITEM/LATER`。
  - `yamd_cmd_name(cmd)`（`cmd.c`）给每个命令返回 kebab-case 字符串（用于 `keybindings.jsonc` 持久化键名）；本步为 `YAMD_CMD_COMMAND_PALETTE` 加 `case YAMD_CMD_COMMAND_PALETTE: return "command-palette";`。
  - `src/service/keymap.c`：默认绑定表 `k_default` 项格式 `{ YAMD_CMD_QUICK_OPEN, YAMD_HOTKEY_MOD_PRIMARY, YAMD_HOTKEY_KEY_P }`。本步加 `{ YAMD_CMD_COMMAND_PALETTE, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT, YAMD_HOTKEY_KEY_P }`——已核实当前 `Ctrl+Shift+P` 无其它命令占用；`Ctrl+P` 仍为 Quick open（不要动）。`yamd_keymap_default_binding(cmd, &hk)`（或返回 `yamd_hotkey` 结构，读 `keymap.h` 确认签名：`yamd_keymap_default_binding(...)` 以实际头文件为准）、`yamd_keymap_binding(&shell->keymap, cmd)`、`yamd_keymap_format_combo`、`yamd_keymap_parse_combo` 均在 `src/service/keymap.h`。
  - `tests/suite_settings.c` 中 `case_keymap_defaults`（`TC-CMD-005`）断言默认绑定数 `bound >= 36` 并遍历所有默认绑定走真实窗口 accelerator 路径验证快捷键能路由到命令——新增默认绑定后它会被自动覆盖执行，跑 `ctest` 时必须一起通过。
  - `keymap.c` 注释要求新增默认绑定在 `docs/03-interaction-layout.md` §3.8.1 登记：`§3.8.1` 当前已有一行 `Ctrl+Shift+P` 命令面板设计行，核对措辞与实际行为一致并补 macOS `Cmd+Shift+P`（PRIMARY 在 macOS 映射 Cmd）。
- CUI 与 shell 集成点：
  - 为什么不用 CUI 自带 `cui_command_palette`：它的过滤只按 ASCII 折叠标题、不支持动态快捷键标签/禁用态/勾选态/中文 label 匹配（D13 已定）。
  - 自建仿 `build_quick_open`（`shell.c` 约 2450–2550 行，**动手前先完整读一遍该函数**，照抄其 dialog opts、首帧 focus、input 标志与 `cui_dialog_begin`/`cui_dialog_end` 配对和关闭方式）：`cui_dialog_opts opts` memset 0，`opts.width = 560`、`opts.no_close_button = true`；`cui_dialog_begin(ctx, YAMD_T("Command Palette"), &shell->palette_open, &opts)` 返回 false 直接 return，结束必须配对 `cui_dialog_end(ctx)`；`cui_input_ex(ctx, "command-palette-input", shell->palette_query, sizeof shell->palette_query, &io)`（`io.placeholder = YAMD_T("Type a command...")`、`io.size = CUI_SIZE_SM`、`io.width = CUI_FILL`）；键盘 `cui_key_pressed(ctx, CUI_KEY_ESCAPE/UP/DOWN)`、`input_flags & CUI_CHANGED`、`input_flags & CUI_SUBMITTED`；列表放 `cui_box`（`width = CUI_FILL`、`height = CUI_PX(320)`、`scroll_y = true`、`clip = true`）。
  - `shell_table_modal`（`shell.c:4806`）返回一串 `... || preferences_open || export_dialog_open ...` 布尔或——把 `palette_open` 加入这个或链即可让 `yamd_shell_modal_open`、快捷键抑制、焦点归还（`shell.c:8533/8545/8549`）、IME 开关等逻辑统一生效；同时在 `yamd_shell_build` 末尾 `take_shortcut` 调用处的显式 `!xxx_open` 条件列表（约 8557–8569）也加上 `!shell->palette_open` 双保险。
  - `yamd_shell_build` 返回值类型是 `yamd_shell_command`（赋值给 `yamd_shell_build` 内部的 `chosen` 变量返回；`yamd_shell_command` 在代码里就是命令枚举类型别名，直接 `chosen = (yamd_shell_command)cmd` 或看 `build_quick_open`/菜单返回 `chosen` 的现有类型写法照搬）。`main.c`（约 95 行）拿到 `yamd_app_frame` 返回的命令后调用 `yamd_app_command(app, cmd)`；`yamd_app_frame` 内部在 `yamd_shell_build` 返回后可能先处理其它弹窗/pending 再返回 `chosen`——先读 `app.c` 的 `yamd_app_frame` 看它是直接 `return yamd_shell_build(...)` 还是把返回值存局部变量后返回，确认从 `yamd_shell_build` 返回的 `chosen` 不会被 `app_frame` 吞掉或改写（若 `app_frame` 有自己的 switch/过滤，按其路径让 chosen 原样透传到 `yamd_app_command`）。
  - `yamd_app_command`（`app.c:6766` 起）内部各 case 自己检查其它 modal 旗标（如 `if (app->shell.quick_open_open) return;` 等）——因此选中项后**必须先关闭 `palette_open` 再让 `yamd_shell_build` 返回该命令**，否则后续新弹窗或文档命令可能被 app 的 modal 守卫挡掉。
- 本步切分原则（每步 main 可独立发布、不留「菜单里有但点了没反应」的半成品）：本步把 `YAMD_CMD_COMMAND_PALETTE` 注册、`keymap` 默认快捷键、`yamd_app_command` 打开处理、`shell_table_modal`/`take_shortcut` 集成、**一个已经能用的基础命令面板弹窗（打开、搜索表内 label、基础导航、Esc 关闭）** 一次做完并配测试；Step 10 再升级为完整全命令动态标签/禁用态精修/隐藏导出格式放行/中文与别名排序/全量审计。这样 Step 09 结束时菜单 View 里的命令面板入口和 `Ctrl+Shift+P` 都已真实可用。
- 测试套件：新建 `tests/suite_palette.c`（本步一次性改 `tests/CMakeLists.txt` 与 `tests/test_main.c` 注册，Step 10 只追加 `k_cases` 不再动它们）。TC 前缀 `TC-CP-`（已全局查重未占用），关联 FR `FR-CMD-005`（**该矩阵行已存在**于 §2.14，对标为 `增强`、P2、M10，`m11_traceability.py` 对既有 `FR-CMD-005` 可直接匹配；注意 `增强` 行不进 P0/S1 统计，但脚本会解析关联 TC——Step 11 生成追溯文档时会关联这些 TC，确保它们全绿）。`FR-CMD-005` 在 `docs/02-feature-matrix.md` 的「YaMD 设计要点」列本步先不改，Step 10 更新为最终实现描述（行数与 `增强`/P2/M10 不变，统计不变）。

**Tasks**:
1. [exact] 注册命令、名称与默认快捷键：
   - `src/core/cmd.h`：在 `YAMD_CMD_COUNT` 紧前插入 `YAMD_CMD_COMMAND_PALETTE`。
   - `src/core/cmd.c`：
     - `yamd_cmd_table` 加一项：label `"Command Palette"`、`shortcut` 字段按表内其它带快捷键命令惯例（填 `"Ctrl+Shift+P"` 或 `NULL` 以 `cmd.c` 相邻项写法为准，先看相邻项）、`menu = YAMD_CMD_MENU_VIEW`、`place = YAMD_CMD_IN_MENU`、`group` 与 View 菜单中适合分组一致（参照 Quick Open 或 Preferences 附近项的 group 值）、`avail = YAMD_CMD_AVAIL_ALWAYS`、checked 按无勾选命令惯例、`context` 填相邻命令同值（或 `0` 按相邻项）；位置放在 View 菜单靠后合理组或 Quick Open 相邻组，保证 View 菜单不突兀溢出。
     - `yamd_cmd_name` 加 `case YAMD_CMD_COMMAND_PALETTE: return "command-palette";`。
   - `src/service/keymap.c`：`k_default` 加 `{ YAMD_CMD_COMMAND_PALETTE, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_SHIFT, YAMD_HOTKEY_KEY_P }`。检查 `yamd_keymap_init` 是否自动遍历 `k_default` 填充 `known[]`（读 `keymap.c` init 函数确认，若 `known` 是另外手写列表也同步补上——Grep `YAMD_CMD_QUICK_OPEN` 在 `keymap.c` 全部出现处一次改齐）。
   - `src/shell/shell.c`：`yamd_shell_build` 顶部或 `cmd_label`/`cmd_shortcut_label` 初始化处（约 321 行）是按 `yamd_keymap_binding` + `yamd_keymap_format_combo` 自动刷新所有命令标签的话无需特判；若有手写 `case` 列表确认新命令不会显示错快捷键。菜单循环 `build_menu_bar` 遍历表内 `place & YAMD_CMD_IN_MENU` 自动收录 View 菜单项，不需改循环本身。
2. [exact] 状态字段、模态集成与 app 打开命令：
   - `src/shell/shell.h` 增加 `yamd_shell` 字段：`int palette_open; int palette_focus; char palette_query[256]; int palette_selected;`（再加 Step 10 会用到的 `int palette_count;` 当前过滤结果数，方便本步/下步测试断言）。
   - `shell.c`：
     - `palette_open` 加入 `shell_table_modal()` 的布尔或链（约 4806 行），并在 `yamd_shell_build` 末尾 `take_shortcut` 显式守卫列表加 `!shell->palette_open`。
     - `shell.c` 若有列式 modal 判断函数（如 `shell_picker_open` 不是 modal 类不用加；`shell_table_modal` 已覆盖）或 `yamd_shell_build` 开头重置 `palette_focus` 的位置参照 `quick_open_focus` 处理。
     - 实现 `build_command_palette(shell, ui, doc)` 并在 `yamd_shell_build` 内调用其它 dialog 的相邻区域调用（与 `build_quick_open` 并列）。本步实现**基础可用版**：
       - `cui_dialog_begin`（title `YAMD_T("Command Palette")`，`&shell->palette_open`，`opts.width = 560`，`opts.no_close_button = true`），返回 false 直接 return 保持配对规则；
       - 首帧/聚焦请求时 `cui_focus_id` 聚焦输入框（照抄 `build_quick_open` 的 `quick_open_focus` 写法）；
       - `cui_input_ex` 编辑 `shell->palette_query`；
       - 遍历 `yamd_cmd_table` 用 `yamd_cmd_label` 或 `YAMD_T(entry->label)`（先读 `cmd.c` `yamd_cmd_label` 是否已含 i18n 包装——若 `yamd_cmd_label` 直接返回本地化标签则复用它与菜单一致；本步先用简单子串匹配收集匹配项下标到 `int results[YAMD_CMD_COUNT]`，排除 `YAMD_CMD_COMMAND_PALETTE` 自身），显示在 `cui_box` 滚动列表中，每项 label `YAMD_T(entry->label)` 加隐藏 id 后缀 `##pal-<rank>`，选中态 `lo.selected = ...`；
       - Esc（`cui_key_pressed` 或 input 未消费 Esc）关闭 `palette_open = false` 并 `cui_dialog_end` 后 return（**注意：**不要在 `cui_dialog_begin` 后跳过 `cui_dialog_end` 早退——凡是 `cui_dialog_begin` 返回 true 进入主体，任何分支退出前都必须执行一次且仅一次 `cui_dialog_end(ctx)`！照 `build_quick_open` 的结构用单出口或确保早退在 begin 之前/关闭后配对）；
       - Up/Down 移动 `palette_selected` 并夹取范围；Enter 或点击 enabled 项（本步先按基础 `cmd_disabled` 规则或 `yamd_shell_command_enabled` 判断可用性）先把目标 `cmd` 存局部变量、设 `shell->palette_open = false` 并按 `build_quick_open` 选中项的完全相同关闭方式关闭 dialog、再设 `chosen = target_cmd` 从 `yamd_shell_build` 返回（执行闭环细节与 Step 10 共用，本步即走通，Step 10 扩充匹配/标签/禁用细则）。
   - `src/shell/app.c` `yamd_app_command` switch 中新增 `case YAMD_CMD_COMMAND_PALETTE:`：
     - 若 `app->shell.palette_open` 已为真：设 `palette_focus = 1`（重新聚焦输入框）并返回（不叠加开第二个）；
     - 若其它 modal 已打开（`yamd_shell_modal_open(&app->shell)` 为真）则直接返回不叠开（与 Quick Open 等弹窗守卫策略一致）；
     - 否则置 `palette_open = true`、`palette_focus = 1`、`palette_query[0] = '\0'`、`palette_selected = 0`。
     - 另外把 `YAMD_CMD_COMMAND_PALETTE` 加入 Step 02 写的多光标「视图/面板白名单」不折叠光标集列表（搜索 Step 02 在 `app.c` 写的白名单数组/case 列表补上此枚举；打开 palette 后用户取消还能保留多光标很顺手，执行命令时若非白名单仍会在选中执行时走对应守卫——注：选中一个 Bold 命令执行时，多光标下应不应该折叠到主光标？按 Step 02 定的规则 `yamd_app_command` 白名单外非剪贴板命令自动折叠到主光标，palette 只是命令入口所以自然遵守同一规则，安全一致！在测试里加一条「多光标下用命令面板执行 Bold 先折叠到主光标不乱写 N 处」或明确预期）。
3. [exact] i18n 词条（`src/service/i18n_zh.inc`，先 Grep 查重、按 `strcmp` 顺序插入）：
   - `"Command Palette"` → `"命令面板"`
   - `"Type a command..."`（若已有 `"Type a command"` 或无省略号版本优先复用现有键）→ `"输入命令..."`
   - 后续 Step 10 的 `"No matching commands"` 可本步一起加好 → `"没有匹配的命令"`。词条在 `tests/suite_palette.c` 写断言确认中文翻译命中且 `i18n_zh.inc` 仍严格 `strcmp` 有序。
4. [guided] 文档更新：
   - `docs/03-interaction-layout.md`：核对 §3.8.1 表格中 `Ctrl+Shift+P` 行已存在且描述为命令面板，确认平台标注包含 macOS `Cmd+Shift+P`（若表格写死 `Ctrl` 说明按仓库其它 PRIMARY 快捷键行的惯例格式写）；补一句命令面板默认绑定可通过 `keybindings.jsonc` 的 `"command-palette"` 键自定义，与 View 菜单「命令面板」入口等价。
   - 不改 `docs/02-feature-matrix.md` 的 `FR-CMD-005` 行（保持 Step 10 统一改），全量测试确认 §2.17 无变动。
5. [exact] 新建 `tests/suite_palette.c` 并注册到 `tests/CMakeLists.txt` 与 `tests/test_main.c`（本步一次完成注册，Step 10 只加 `k_cases`）。编号 `TC-CP-001` 起，描述与函数体注释带 `FR-CMD-005`：
   - 命令表与名称：`yamd_cmd_find(YAMD_CMD_COMMAND_PALETTE)` 非空，`yamd_cmd_name(YAMD_CMD_COMMAND_PALETTE)` 为 `"command-palette"`；枚举插入位置未改变原有命令数值（用编译期/运行期抽验已知稳定命令的相对顺序或直接与 `YAMD_CMD_COUNT` 比较，断言所有表内项 id 唯一）；View 菜单可见项中能找到该命令。
   - 默认快捷键绑定：`yamd_keymap_default_binding`（按 `keymap.h` 真实签名调用）对 `YAMD_CMD_COMMAND_PALETTE` 返回非零/有效，`yamd_keymap_format_combo` 格式化为 `"Ctrl+Shift+P"`（Linux/Win 下格式串按现有 `keymap` 测试期望核对；macOS 或 PRIMARY 格式按项目测试惯例断言），且 `yamd_keymap_parse_combo("Ctrl+Shift+P")` 与之相等；断言 `yamd_keymap_binding` 对该命令非空，而 `Ctrl+P` 仍绑定 `YAMD_CMD_QUICK_OPEN`（Grep 既有 keymap 测试辅助 `key_cmd` 或 `tests/suite_settings.c` 模拟 accelerator 的写法，用真实 accelerator 路由模拟按 Ctrl+Shift+P 断言路由产出 `YAMD_CMD_COMMAND_PALETTE`）。跑 `TC-CMD-005` 既有遍历测试确认全绿。
   - 用户改键持久化兼容：用 `yamd_keymap` 加载/解析含 `"command-palette": "Ctrl+Alt+P"` 的 keybindings JSONC（参照 `tests/suite_settings.c` 测 keymap override 的现成函数）后 binding 更新为新组合，且 `"Ctrl+Shift+P"` 不再映射该命令（恢复默认后还原）。
   - 打开/模态/快捷键抑制与输入隔离（无头窗口多帧驱动真实 `yamd_app_frame`）：
     - 初始 `palette_open == 0`，用真实 accelerator 路径模拟 `Ctrl+Shift+P`（如 `yamd_ui_ctx(ui)` 先查 `ui_cui.h` 中拿 `cui_ctx*` 的函数名，已知是 `yamd_ui_ctx(ui)`，`cui_input_key(ctx, CUI_KEY_P, true, CUI_MOD_CTRL | CUI_MOD_SHIFT)`，随后释放 key 并跑 `yamd_app_frame`——参照 `tests/suite_io.c:10993` 附近或 `suite_settings.c` 现有快捷键模拟代码原样写法）→ 断言 `palette_open == 1` 且 View 菜单包含该项。
     - 打开后输入框获得焦点：向聚焦输入框发送文本（用 `cui_input_text(ctx, "open")` 或测试直接对 `shell.palette_query` 之外走真实 `cui_input` 输入路径——参照现有测试如何向 `quick_open` 的 input 塞字符串：搜 `quick_open_query` 在 `tests/` 中的用法，若现有测试是直接写 `shell.quick_open_query` 则同时验证「`cui_input` 焦点下普通字符与快捷键按键不会改文档正文」用 `cui_input_text` 与 `cui_input_key(Ctrl+B)` 驱动真实帧）：断言 `app.doc` 文本字节**没有**因输入查询或 Ctrl+B/Ctrl+Z/Ctrl+V 而改变（即打字进 query 不进画布、快捷键被 modal 抑制不误触文档加粗/撤销/粘贴），文档 `revision` 保持不变。
     - 中文输入进输入框：`cui_input_text(ctx, "保存")`（模拟中文 IME 上屏到聚焦 input 的标准 CUI 路径——`cui_input_text` 注释说过滤 ASCII 控制字符，UTF-8 中文可正常进入 input）驱动帧后断言 `shell.palette_query` 为 `"保存"` 而 `app.doc` 正文未变。
     - Esc 关闭 palette 后 `palette_open == 0`，下一帧画布快捷键恢复（再按 Ctrl+B 或发送快捷键 accelerator 能正常生效，证明 `take_shortcut` 不再被抑制且焦点归还逻辑正常）；多光标下打开 palette 再 Esc 关闭，多光标集保留未丢。
     - 菜单/命令触发 `yamd_app_command`（`yamd_app_command`）：其它 modal（如 `quick_open_open = 1`）打开时调用 `YAMD_CMD_COMMAND_PALETTE` 不会叠开 palette。
   - 本步基础执行冒烟（Step 10 做全量）：搜索一个不依赖文件路径的安全视图命令（如打开 About/Help 面板或切换侧边栏类已存在命令——选一个执行后无副作用且状态可断言的命令，如 `YAMD_CMD_SIDEBAR_BACKLINKS` 或切换行号的命令，先查表选可用命令），模拟选中执行后断言 `palette_open == 0` 且对应状态已改变，走的是 `yamd_app_command` 路径。

**Rollback**:
- 已本地提交：`git revert --no-edit <step09_commit>`。未提交：精确恢复 `cmd.h/.c`、`keymap.c`、`shell.h/.c`、`app.c`、`i18n_zh.inc`、`docs/03-interaction-layout.md`、`tests/CMakeLists.txt`、`tests/test_main.c`（确认无用户先前未提交改动），删除本步新建 `tests/suite_palette.c`，重跑构建测试确认恢复。

**Verification** (minimum coverage — executing agents should add boundary, round-trip, and edge-case tests beyond this list):
- [ ] Automated: `cmake --build build-release --parallel`
- [ ] Automated: `build-release/bin/yamd_tests.exe --filter TC-CP-`
- [ ] Automated: `build-release/bin/yamd_tests.exe --filter TC-CMD`（含 `TC-CMD-005` 全默认快捷键真实窗口遍历）
- [ ] Automated: `ctest --test-dir build-release --output-on-failure`

**Exit criteria**:
- `YAMD_CMD_COMMAND_PALETTE` 枚举/命令表/`yamd_cmd_name`/View 菜单/默认 `Ctrl+Shift+P` 快捷键全部接线且 `TC-CMD-005` 全绿；`palette_open` 已进 `shell_table_modal` 与 `take_shortcut` 守卫，打开时输入（含中文 UTF-8）只进 `palette_query` 不改正文、Ctrl+B/Ctrl+Z 等快捷键不误触文档；基础弹窗能搜到并执行命令（先关自己再返回 chosen 走 `yamd_app_command`），Esc 关闭后画布快捷键恢复；全量 `ctest` 通过并独立本地提交（本步不留「菜单点了没反应」的半成品项）。

---

### Step 10: 命令面板全命令收录、动态标签、禁用态/执行闭环与中文搜索精修 [>]

**Size**: M
**Agent**: default

**Context** (cold-start brief):
- Step 09 已落地可用的基础命令面板：`YAMD_CMD_COMMAND_PALETTE` 在 `yamd_cmd_table`（`label "Command Palette"`，View 菜单）、`keymap` 默认 `Ctrl+Shift+P`（macOS `Cmd+Shift+P`）、`palette_open` 进 `shell_table_modal` 与 `take_shortcut` 守卫、`yamd_app_command` 打开 case、`shell.c` 的 `build_command_palette` 基础版（`cui_dialog_begin` + `cui_input_ex` + `cui_box` + list item）和基本选中执行链路、`tests/suite_palette.c` 已注册。字段：`palette_open`、`palette_focus`、`palette_query[256]`、`palette_selected`、`palette_count`。
- 本步把基础版升级为最终完整版。已核实的现有基础设施（先读源码确认精确签名）：
  - `src/shell/shell.c`：
    - `static int cmd_disabled(const shell..., cui_ctx *ui, const yamd_doc *doc, const yamd_cmd_entry *entry)`（约 490–515 行，先 Read 该函数拿到精确参数类型）：处理只读 `yamd_cmd_modifies`、各 `AVAIL_*`（含 `AVAIL_EXPORT_ITEM` 检查导出格式是否显示在自定义导出菜单、`AVAIL_LATER` 未实现禁用等）。
    - `static int cmd_checked(...)` 紧随其后；`shell->cmd_shortcut_label[cmd]` 由 `yamd_keymap_binding(&shell->keymap, cmd)` + `yamd_keymap_format_combo` 动态生成（约 321 行）。公开接口 `yamd_shell_command_enabled(shell, ui, doc, cmd)`（`shell.c:8573` 附近）包装 `!cmd_disabled`。
    - `build_cmd_item`（约 655–685）展示菜单项标签+快捷键+勾选的写法可参考。
  - `yamd_cmd_table` / `yamd_cmd_table_count()`：本步后表内条目数 = 原 98 + Step 06 反向链接 + Step 09 命令面板 = **100**（以运行时 `yamd_cmd_table_count()` 动态值为准，测试里禁止写死 100 常量，用函数返回值算期望）。内部命令 `YAMD_CMD_SET_CACHE_DIR` 不在表内天然排除。
  - `src/core/cmd.c` / `src/service/i18n.h`（或 `i18n.c`）：`YAMD_T` 宏/函数声明所在头文件；`yamd_cmd_name(id)` 返回 kebab-case；`yamd_cmd_label`（若存在）与 `YAMD_T(entry->label)` 的关系先查 `cmd.c`/`shell.c` `build_cmd_item` 实际怎么取标签（命令面板必须与菜单项中文显示完全一致）。
  - `yamd_workspace_fuzzy_score(query, text)`（`workspace.h`）：`shell.c` 同库可调用，但注意 `yamd_workspace_fuzzy_score` 期望非空字符串且 query 非空（读 `workspace.c:92–121` 确认空 query 行为，空 query 我们在匹配函数里前置短路直接给基准分不调它）。
  - 跨步注意（冷启动完整清单）：
    - 命令面板不收录 `YAMD_CMD_COMMAND_PALETTE` **自身**（在 `docs/03` 写明「命令面板不收录自身以避免无意义递归」，其余表内命令**全部收录**，包括只在上下文菜单的表格行列操作命令、不在自定义导出菜单显示但 `AVAIL_EXPORT_ITEM` 有真实实现的导出格式命令）。
    - `yamd_cmd_table` 中**是否真实存在** `YAMD_CMD_AVAIL_LATER` 条目要先 Grep `YAMD_CMD_AVAIL_LATER` 在 `src/core/cmd.c` 的出现情况——如果表内没有 `LATER` 行，测试里**不要硬编码找一个不存在的命令 id**，而是对 `cmd_disabled_palette` 传入一个栈上构造的 `yamd_cmd_entry`（`avail = YAMD_CMD_AVAIL_LATER`）测纯函数禁用规则（同时验证它也被收录逻辑一视同仁处理或明确 LATER 显示为禁用灰项——本计划统一规则：**表内所有非自身项都收录进列表（含禁用项原位置灰），LATER 项若在表中则收录但禁用**）。
- 真机门禁：命令面板是用户可见的第 4 个新功能，本步完成后必须做 Windows Release 真机走查并写验证文档（快捷键 `Ctrl+Shift+P` 弹出、中文/英文搜索、动态改键标签、执行命令与菜单行为一致、禁用态灰显不误执行、关闭后焦点回画布）。

**Tasks**:
1. [guided] 在 `shell.c` 实现独立的 `cmd_disabled_palette`（**不改菜单原用的 `cmd_disabled`**，避免改变顶部菜单/右键菜单既有显示行为）：
   - 以 `cmd_disabled` 的逻辑为蓝本逐条复制/调用再覆盖：大部分可用性规则直接复用——若 `cmd_disabled` 不便复用内部检查，可调用 `int base_dis = cmd_disabled(shell, ui, doc, entry)`，然后仅对 `entry->avail == YAMD_CMD_AVAIL_EXPORT_ITEM && base_dis` 的项做进一步判断：它返回 disabled 是否**仅仅**因为「未显示在自定义导出菜单」？如果 `AVAIL_EXPORT_ITEM` 的禁用条件只有这一个，直接当 `entry->avail == YAMD_CMD_AVAIL_EXPORT_ITEM` 时跳过 `cmd_disabled` 对该 avail 的检查、改跑其余可用性检查（如只读不适用导出、未保存路径若该导出需要路径则按其原检查处理——读 `cmd_disabled` 源码确认 `AVAIL_EXPORT_ITEM` 分支是否还叠了其它条件，若分支只有导出菜单勾选判断，则 palette 版对该类型直接视为**不禁用**（除非其它通用 modal/只读条件也拦，按源码实际逻辑对齐））；若导出命令本身还需要文件已保存而 `cmd_disabled` 另靠 `AVAIL_PATH` 标记，按表内 entry 的 `avail` 字段自然处理。把这个精确分支条件写进注释。
   - 保持只读禁修改、`AVAIL_LATER`、`AVAIL_PATH`/`SELECTION`/`UNDO`/`REDO`/`CLIPBOARD` 等其余规则与 `cmd_disabled` 一致（除非源码显示某命令虽有 `AVAIL_*` 但在菜单中可用而 palette 误禁——以 `cmd_disabled` 主体逻辑为基准保证「与菜单行为一致」）。
2. [guided] 匹配与排序逻辑（放 `shell.c` static 纯函数 `palette_score_entry(shell, entry, query)` 与稳定排序收集 `palette_collect(shell, ui, doc, results_out)`，便于直接单测）：
   - 收录范围：`results_out` 容量按 `YAMD_CMD_COUNT` 分配（固定数组成员放 `yamd_shell` 或函数栈上 `int results[YAMD_CMD_COUNT]`，`YAMD_CMD_COUNT` 是编译期常量约 102，栈上数组极小无压力）。**排除 `entry->id == YAMD_CMD_COMMAND_PALETTE`**，其余 `yamd_cmd_table` 项全部生成候选并计算分数（`yamd_cmd_table` 可能只含部分上下文命令？前面核实「`yamd_cmd_table` 共 98 条而枚举非 NONE/COUNT 有 99 个，唯一差集是 `SET_CACHE_DIR`」——即上下文专用命令也都在表里，确认无误）。
   - query 预处理：复制 `shell->palette_query` 到局部 `char q[256]`，trim 首尾 ASCII 空格/tab，内部连续空格合并或保留做单串匹配 + 按空格拆成多个 term 全部命中（AND 语义，例如用户输 `table insert` 或 `插入 表格` 也能找到——实现多 term AND：每个 term 对 entry 得分取最高，任一 term 不匹配（分数 <0）则整条命令不匹配，最终总分为各 term 得分之和；query 全空白视为空 query）。多 term AND 实现只多十几行循环，搜索体验大幅提升，测试加一例 `"insert table"` 或中文双词（确认词序颠倒如 `"table insert"` 也能命中「插入表格」）。
   - 每个 term 的候选匹配串（ASCII 大小写不敏感、UTF-8 中文按字节原样匹配）：
     a) 本地化显示标签（与菜单一致的中文/英文标签字符串）；
     b) 英文原始 `entry->label`（中文界面也能用英文搜到）；
     c) `yamd_cmd_name(entry->id)`（kebab-case）及把 `-` 替换为空格后的字符串；
     d) 静态少量别名表（在 `shell.c` 定义 `static const struct { yamd_command cmd; const char *keys; } k_palette_aliases[]`，覆盖常用高频别名：Bold `"b bold 加粗"`、Italic `"i italic 斜体"`、Save `"save 保存"`、Save As `"另存 另存为"`、Quick Open `"quick open 快速打开 快速切换"`、Preferences `"settings preferences 设置 偏好"`、Table `"table biaoge 表格"`（`YAMD_CMD_TABLE` 以实际表项 id 为准）、Backlinks（Step 06 的 `YAMD_CMD_SIDEBAR_BACKLINKS`）`"backlink fxl 反向链接"` 等 10–20 条即可，key 必须与真实存在枚举对应，编译器检查枚举有效）。
   - 打分函数对单个 `(term, 候选串)` 计算（UTF-8 安全的大小写不敏感前缀/子串查找 helper 可放 `shell.c` static 或复用 Step 04 写好的匹配 helper——若 Step 04 的 helper 是 static 在 `app.c` 或放在 core `md_link.c`/`wiki_index.c`，**优先把纯字符串匹配 helper 放在 core 共享**避免 shell.c 再抄一份；若抄小 helper 也可接受但要写单测）：
     - 忽略大小写完全相等 1000；前缀匹配 800（减去剩余长度微调或保持 800 同级稳定）；子串匹配 `600`（可按 `600 - min(pos, 100)` 让靠前命中排前）；静态别名命中视同子串档或前缀档（给 780）；都不中则 `yamd_workspace_fuzzy_score` 对英文 label/name 模糊匹配非负时映射到 `1..199`（把 score 夹到 `0..199` + 1 保证小于子串最低分）；完全不匹配返回 `-1`。
   - 排序：score 降序；**同分时按 `yamd_cmd_table` 原下标升序稳定排列**（用插入排序处理 ≤ 命令表规模百余个元素 O(n²) 仅一万次简单比较，微秒级完成，天然稳定，比写 `qsort` 上下文比较器简单安全）。query 为空（trim 后空串）直接按原表顺序收录全部非自身项，分数不排。把 `palette_count` 设为结果数，`palette_selected` 夹到 `[0, palette_count - 1]`。
3. [guided] 完善 `build_command_palette` 显示与交互（基于 Step 09 函数扩展）：
   - 列表项显示（用 `cui_box` 行容器自定义绘制或 `cui_list_item` label 拼接，注意 `cui_list_item` 右侧快捷键布局）：
     - 主文本：本地化标签（中文环境显示中文名），`entry->checked`（`cmd_checked`）为真时行首或 label 内加勾选标识（如 `"✓ "` 前缀，CUI 内嵌字体支持 Unicode ✓ 先用测试或截图确认字体字形不缺字——若缺字改用 ASCII `"[x] "` 或 CUI 勾选图标；在真机走查确认显示正常）；
     - 右侧或副文本：快捷键标签用当帧 `yamd_keymap_binding(&shell->keymap, entry->id)` + `yamd_keymap_format_combo` 实时生成（无绑定则为空串不显示占位乱码），另用 muted 小字显示所属菜单组名（`entry->menu` 对应 `File`/`Edit`/`View`/`Format`/`Export`/`Help` 的 `YAMD_T` 翻译，`YAMD_CMD_MENU_NONE` 时不显示菜单组标签或统一显示通用工具类——为简洁，`MENU_NONE` 不显示菜单组标签）。如果 `cui_list_item` 不支持双栏副文本，参照 `build_cmd_item` 菜单项怎么画右侧 shortcut（菜单项本身就有 label + 右侧 shortcut 布局），直接复用其 CUI 控件参数（如 `cui_list_item_opts` 的 `shortcut`/`hint` 字段或 `cui_menu_item`——**先读 `build_cmd_item` 和 `cui.h` 里 `cui_list_item_opts` 结构字段**，用 CUI 原生支持的字段画右侧快捷键最美观不挤在一起）。
     - disabled 项用 muted 颜色（`cui_color_of` 后再调 alpha 或直接用 CUI disabled 状态接口——CUI 有 `cui_disabled`/`cui_is_disabled` 作用域机制则优先用它，这样按钮自带禁用样式与不可点击保护！查 `cui.h` 中 `cui_begin_disabled`/`cui_disabled` 实际函数名使用），且点击/Enter 执行前一律再调 `cmd_disabled_palette` 做二次拦截。
   - 导航与选中细节：
     - query 改变（`input_flags & CUI_CHANGED`）：重算过滤结果并把 `palette_selected` 重置为第一个 enabled 项的位置（若全部 disabled 则置 0 但执行守卫拦截）。
     - Up/Down：**跳过 disabled 项**循环移动（从当前位置向方向 ±1 步进，跳过所有 `cmd_disabled_palette` 为真的项，直到找到下一个 enabled 项为止；最多循环一圈 `results_count` 次仍未找到说明全 disabled，保持原 `palette_selected` 不动）。自动确保选中行在 `cui_box` 可视滚动区域内（CUI `cui_list_item` 若支持 `scroll_into_view` 或 selected 自动滚动参照 `build_quick_open` 现有处理——若 quick_open 没处理超过 300px 列表的选中滚动，在 palette 中选中项位于列表末尾下方时要能滚到可见，查 CUI list/scroll 是否提供自动滚入选项）。
     - 鼠标点击某 enabled 行：执行与 Enter 完全相同的 `commit_palette_cmd(cmd)` 逻辑；点击 disabled 行无任何效果。
   - 执行闭环（关键顺序）：
     1. 取目标 `target_cmd`，二次检查 `!cmd_disabled_palette(...)`，disabled 直接 return（不关弹窗）；
     2. **先关闭命令面板**：按 `build_quick_open` 关闭自身并清理 CUI dialog 状态的方式（`shell->palette_open = false`，确保本帧 `cui_dialog_end` 正常配对执行；若 quick_open 用 `cui_close_dialog` 或返回后由主循环下一帧关闭，严格按它的实际模式来，绝不在 dialog 半开状态直接返回 chosen 留下悬空 modal）；
     3. 令 `chosen = (yamd_shell_command)target_cmd`（用与菜单点击相同的类型），从 `yamd_shell_build` 返回（确认 `yamd_app_frame` 原样把 chosen 透传返回给 `main.c` 的 `yamd_app_command`）。
   - 焦点恢复：在 `yamd_app_frame` 或命令执行完返回主循环后，若执行该命令未打开新的 modal/picker（检查 `yamd_shell_modal_open(&app->shell)` 且 `!shell_picker_open` 类条件）则设 `shell->canvas_focus_pending = 1`（或菜单执行命令后现有的焦点归还路径），确保例如面板里搜「加粗」执行 Bold 后用户马上接着打字能写进文档。若 `yamd_app_frame` 已有菜单命令执行后的统一焦点归还逻辑，把 palette 返回的 chosen 与菜单点击 chosen 汇入同一个出口即自动获得一致焦点处理（优先汇入统一出口，不另写分叉逻辑！检查 `app.c` 里 `yamd_shell_build` 返回值 `cmd` 后续处理代码块确认）。
4. [guided] 跨功能与菜单状态同步检查：
   - 确认 Step 06 新增的 `YAMD_CMD_SIDEBAR_BACKLINKS` 自动出现在命令面板中（中文环境标签为「反向链接」，执行后侧边栏切到反链面板）；
   - 确认 `yamd_cmd_table` 内所有命令都无需在 `yamd_app_command` 新增额外 case（它们本来就在菜单/右键菜单表里由 `yamd_app_command` 处理）——但**抽查几个从未在主菜单显示过的表内命令**（如 `place == YAMD_CMD_IN_CONTEXT` 只在右键菜单出现的命令、`AVAIL_EXPORT_ITEM` 导出格式命令、`menu == YAMD_CMD_MENU_NONE` 的命令）在 `yamd_app_command` 里是否真有对应 case 实现：写一个小审计脚本/测试遍历表内全部命令检查它在 `app.c` 的 `yamd_app_command` 处理覆盖情况。若发现表内存在「只在表里有占位但 `yamd_app_command` 没实现」的命令（除 `AVAIL_LATER` 外），记录其 id 并在 `cmd_disabled_palette` 中按实际不可执行禁用或补接线（改动大则先记录 Review Log 并禁用占位项，同时在 Progress Log 说明，不让用户点了毫无反应）。这正好呼应「所有命令都能搜到」且「点了都有效」的质量目标。
5. [exact] i18n 与文档更新：
   - `src/service/i18n_zh.inc` 补齐新增词条（如菜单分组名若还没有对应键则复用菜单栏已有 File/Edit/View/Format/Help 键，`"No matching commands"` 若 Step 09 未加则补上，所有新键按 `strcmp` 有序、不重复）。
   - `docs/02-feature-matrix.md`：更新既有 `FR-CMD-005` 行的第 3 列（`YaMD 设计要点`，按表头列序核对第 3 列就是设计要点列）为准确描述，例如把原「提供命令面板，作为键盘用户的补充入口」更新为「提供命令面板（Ctrl+Shift+P / 菜单入口），支持中文/英文/命令名搜索全部已实现命令（含未显示在菜单中的格式与导出项）、动态快捷键标签、与菜单一致的可用性状态」——**保持该行对标 `增强`、优先级 `P2`、里程碑 `M10` 和其它列不变**（Typora 列「命令面板：没有」是描述 Typora 的不动），用 Python 核对 §2.17 与 §2.17.1 统计完全不变。
   - `docs/03-interaction-layout.md`：§3.8.1 附近补充命令面板完整行为小节（打开方式 `Ctrl+Shift+P`/`Cmd+Shift+P` 与 View 菜单项；不收录自身但收录全部其它表内命令含仅上下文菜单命令与自定义导出菜单隐藏的导出格式；匹配源为中英文标签+命令名 kebab/空格形式+常用别名；排序层级；禁用态灰显与 Up/Down 跳过规则、隐藏导出格式在面板可执行的差异说明；执行时先关闭面板再走与菜单完全相同的命令路径并归还焦点；不打开时快捷键被抑制；支持 `keybindings.jsonc` `"command-palette"` 改键）。
6. [exact] 扩展 `tests/suite_palette.c` 追加 `TC-CP-1xx` 用例（全部带 `FR-CMD-005`，TC 编号在本文件内唯一）：
   - 收录数量与排除自身：query 为空时无过滤 `palette_count` 等于 `yamd_cmd_table_count()` 减去「表内自身项数（1）」（遍历表精确统计 id != `YAMD_CMD_COMMAND_PALETTE` 的条目数断言相等）；结果数组不含 `YAMD_CMD_COMMAND_PALETTE`；包含 `YAMD_CMD_SIDEBAR_BACKLINKS`。
   - 上下文与隐藏菜单项收录：选一个 `place == YAMD_CMD_IN_CONTEXT` 的表格命令（先遍历表找一个真实存在的 `IN_CONTEXT` 项 id 不硬编码猜）在 query 输其英文或中文标签关键词断言能搜到；对 `AVAIL_EXPORT_ITEM` 项，临时修改 `shell` 中控制导出菜单显示的字段（先读 `cmd_disabled` 里判断导出菜单显示的字段名如 `shell->export_menu[]` 或 settings 结构）把某导出格式设为不在菜单显示，断言：它在菜单原 `cmd_disabled` 下 disabled，但在 `cmd_disabled_palette` 下**不禁用**（若它无其它禁用条件），且命令面板搜索其名称能搜到。测完恢复该设置字段原值。
   - 未实现/可用性禁用规则：若表内有 `AVAIL_LATER` 项断言被禁用；若无表内 `LATER` 项用栈上构造的 `yamd_cmd_entry{ .avail = YAMD_CMD_AVAIL_LATER, ... }` 调 `cmd_disabled_palette`（在 `shell.c` 内实现非 static 薄包装 `int yamd_shell_palette_command_enabled(const yamd_shell *shell, const yamd_ui *ui, const yamd_doc *doc, yamd_command cmd)` 并声明在 `shell.h`（内部调用 palette 禁用判定，便于测试直接断言任意命令在 palette 中的可用性及 `AVAIL_LATER`/只读状态）。只读文档（`yamd_doc_set_readonly` 或现有只读开关 API）下 Bold（`YAMD_CMD_BOLD`）等修改命令在 palette 禁用，Up/Down 跳过它，对它强制 Enter/点击不改变文档且 palette 保持打开；Undo 在 `can_undo` 为假时禁用。
   - 搜索匹配与排序：英文 query `"quick open"`（或表内 Quick Open 实际 label/name 对应词）首项为 `YAMD_CMD_QUICK_OPEN`；搜索英文 `entry->label`（即使当前是中文语言环境也能搜到）；搜 kebab 去连字符（例如某命令 name 是 `insert-code-block` 时搜 `"codeblock"` 与 `"code block"` 均命中对应项）；搜中文标签关键词（切中文环境用 `YAMD_T` 取中文 label 的一段子串查询）命中对应命令。多 term AND（如 `"table insert"` 词序颠倒或双词）命中预期命令。同分顺序稳定（连续两次收集结果顺序一致）。
   - 动态快捷键标签：通过修改 `shell->keymap` 的绑定（用公开 keymap 覆盖 API）把某命令快捷键改掉并刷新一帧后，断言 palette 内该项右侧显示串（若 `shell` 有缓存数组或生成函数）与 `yamd_keymap_binding` + format 结果一致。
   - 执行闭环与多 modal 衔接（无头 `app` 驱动真实帧）：
     - 搜 Bold（`"Bold"` 或中文「加粗」）：文档选中文本，执行后断言 `palette_open == 0`、文档出现粗体 `**...**`、undo 一次恢复原状；随后下一帧直接向画布推文本 `yamd_ui_push_text` 确认焦点已回画布、字符正常插入正文。
     - 搜 Quick Open 并执行：断言 `palette_open == 0` 且 `shell->quick_open_open != 0`（新弹窗没被 modal 守卫挡掉，证明先关 palette 再返回 chosen 生效）；关掉 Quick Open。
     - 搜 Preferences 并执行：断言 `palette_open == 0` 且 `preferences_open` 打开；关闭之。
     - 搜 Step 06 的「反向链接 / Backlinks」并执行：断言 `app->sidebar.panel == YAMD_SIDEBAR_BACKLINKS` 且 `app->sidebar.visible != 0`（跨功能集成验证）。
     - 在 palette 里选中/点击 disabled 命令（只读下的 Bold）：断言文档无变化且 `palette_open` 仍为 1（不关闭弹窗）。
   - 别名/kebab 词条与 i18n 有序性测试：`i18n_zh.inc` 依然严格 `strcmp` 递增无重复。
7. [exact] Windows 真机走查（Release `build-release/bin/yamd.exe`）：
   - 打开 `realtest/docs/wf-feature-test/palette-test.md`（含几段文本与一个表格用于测试上下文命令）：
     a) 按 `Ctrl+Shift+P` 弹出命令面板（弹窗宽约 560pt、输入框自动聚焦有光标），直接中文输入（微软拼音）「表格」能看到表格相关命令，输入「反向链接」找到反链面板命令；
     b) 不打字滚列表或清空 query 抽查：表格行列操作（右键菜单里才有的操作）、未勾选进自定义导出菜单的某个导出格式也能搜到并选中执行（执行导出格式会弹正常导出保存对话框，取消对话框即可验证执行入口有效且不静默写文件）；
     c) 选中一段文字后 `Ctrl+Shift+P` 输入「加粗」回车：面板关闭、文本变为粗体，紧接着继续键盘输入文字进入正文（焦点归还正确）；
     d) 只读模式（或只读打开文件）下打开命令面板搜「保存/加粗」确认修改命令灰显不可执行，方向键自动跳过灰项；只读下搜「反向链接」切换面板仍可执行；
     e) 进入设置/快捷键自定义（或直接编辑沙箱测试配置中的 `keybindings.jsonc` 把 Bold 改成 `Ctrl+Alt+B`，测后恢复原文件字节！）后重开 palette 查看 Bold 行右侧快捷键标签同步显示新组合，且按新组合与面板内执行行为一致；测试期间默认配置若未改自定义则核对 `%APPDATA%\YaMD\config.jsonc` 与 `keybindings.jsonc` 哈希与测前一致（若临时改了 `keybindings.jsonc` 必须还原原字节）；
     f) `Ctrl+Shift+P` 与 `Ctrl+P`（Quick open）互不串台，View 菜单里「命令面板」项也可点击打开；执行 Quick Open 或 Preferences 命令后 palette 关闭且新窗口正常打开。
   - 记录写入 `docs/verification/wf-palette-manual.md`，附截图路径与 exe mtime。

**Rollback**:
- 已本地提交：`git revert --no-edit <step10_commit>`。未提交：精确恢复 `shell.h/.c`、`app.c`（若动过）、`i18n_zh.inc`、`suite_palette.c`、两份 docs（确认无用户先前未提交改动），重跑全量构建测试。回滚后若 `build-release` 正常编译且 `TC-CP` 与 `TC-CMD` 旧测试通过即完成恢复。

**Verification** (minimum coverage — executing agents should add boundary, round-trip, and edge-case tests beyond this list):
- [ ] Automated: `cmake --build build-release --parallel`
- [ ] Automated: `build-release/bin/yamd_tests.exe --filter TC-CP-`（注意可执行文件正确名是 `build-release/bin/yamd_tests.exe`，照此行命令字面执行正确写法：`build-release/bin/yamd_tests.exe --filter TC-CP-`）
- [ ] Automated: `build-release/bin/yamd_tests.exe --filter TC-CMD`
- [ ] Automated: `ctest --test-dir build-release --output-on-failure`
- [ ] Manual: 按任务 7 在 Windows Release 真机完成命令面板快捷键/菜单打开、中英文搜索、隐藏命令收录、动态快捷键标签、只读禁用态与执行后焦点归还走查，写入 `docs/verification/wf-palette-manual.md`。

**Exit criteria**:
- 除自身外的全部 `yamd_cmd_table` 命令均可在命令面板搜索到（含上下文专用命令和未显示在自定义导出菜单的导出格式项，表内数量断言动态精确），命令面板不收录自身且表内无「点了完全无反应」的非 LATER 占位命令；中英文标签/英文原 label/kebab name 与别名均可命中，排序稳定；右侧快捷键标签随用户改键动态更新；禁用态与菜单一致（除刻意放宽的导出菜单可见性差异并有测试与文档说明），Up/Down 跳过 disabled 且执行前二次拦截；选中执行先关闭 palette 再走 `yamd_app_command` 统一路径，新 modal 正常衔接、执行后焦点回画布可继续打字；`FR-CMD-005` 设计要点更新而 `增强`/P2/M10 及统计不变；全量 `ctest` 通过、真机走查落盘并独立本地提交。

---

### Step 11: 跨功能联合回归、Windows 真机全场景走查、文档/i18n/FR 追溯与发布门禁收口 [x]

**Size**: L
**Agent**: strongest

**Context** (cold-start brief):
- 前 10 步已全部在本地 `main` 各自提交，新增模块已存在：
  - `src/core/caret_set.{h,c}`（多光标集合、`YAMD_MULTI_CARET_MAX`）、`yamd_doc_replace_many`、光标集快照撤销与 `YAMD_MERGE_MULTI_INPUT`；
  - `src/core/md_link.{h,c}`（共享标题锚点、标准链接序列化/编码、`yamd_md_link_refs_extract`、`yamd_md_link_is_external`、`yamd_wiki_score`）与 `src/support/path.{h,c}` 的 UTF-8 路径解析/比较/相对路径；`md_html.c` 已复用共享锚点；
  - `src/service/wiki_index.{h,c}`（独立任务队列 `[[` 索引不可变快照）与 `app->shell` 的 `wiki_*`；
  - `src/service/backlink_index.{h,c}`（独立专属任务队列、`(mtime,size)` 缓存、override 覆盖、反链查询）与 `YAMD_SIDEBAR_BACKLINKS = 4` 第 5 侧边栏面板、命令 `YAMD_CMD_SIDEBAR_BACKLINKS`（name `"sidebar-backlinks"`）；session 面板范围已放宽至 `0..4`；
  - `src/core/slash_menu.{h,c}`（14 项目录、触发/片段/拼接纯函数）与 `slash_open` 浮层、`FR-CMD-006`；
  - 命令面板 `YAMD_CMD_COMMAND_PALETTE`（name `"command-palette"`）与 `Ctrl+Shift+P` 默认快捷键、`palette_open` 弹窗、`FR-CMD-005` 已更新为最终实现描述；`FR-WYS-024`/`FR-MD-026`/`FR-FILE-024`/`FR-CMD-006` 四个新矩阵行均为 `增强` P1 M8（故 P0=111、`●/◐` S1 口径不变，`增强` 行总数为 5、总计 163、P1 36、P2 12——以 `docs/02-feature-matrix.md` 当前实际脚本重算为准）。
- 相关门禁脚本与工作流（已核实真实存在，动手前读脚本头注释确认参数格式）：
  - `tools/verify/m11_traceability.py`：用法 `python tools/verify/m11_traceability.py --run-log <全量测试日志路径> --out <json路径，如 out/fr-tc-traceability.json> --md docs/verification/fr-tc-traceability.md`（先 Read 脚本 argparse 段确认 `--out` 与 `--md` 是否必填及默认值、`--run-log` 解析哪种格式——若 `--run-log` 期望的是 `yamd_tests` 直接输出格式而非 `ctest` 摘要格式，需先直接运行 `build-release/bin/yamd_tests.exe` 把完整 stdout/stderr 重定向到日志文件再传给 `--run-log`；**不要猜参数格式，读脚本源码确认它怎么解析日志行**）。
    - 它的 `parse_matrix` 扫描 `docs/02-feature-matrix.md` 所有 `| FR-` 行（`len(cells) >= 6`）；`parse_tests` 扫 `tests/suite_*.c` 里普通字面量 `k_cases` 项与函数体，FR 正则 `FR-[A-Z]+-\d+`。只有描述或函数体内显式写了 `FR-...` 才算显式覆盖；对标 `●`/`◐` 与所有 P0 行进入 S1/P0 统计，`增强` 行不进 S1/P0 统计但会被解析矩阵行与生成追溯文档行。`GAP_NOTES` 当前为空 `{}`。
    - 若 `yamd_tests` 有**计时敏感抖动失败**，失败用例在追溯里会被标为未通过——所以跑生成 run-log 的全量测试必须干净通过；若个别既有性能计时测试在并行构建负载下抖动，单独在无并行负载时重跑该过滤项确认通过，再在无并行负载下重跑完整 `yamd_tests` 生成干净 run-log 供追溯脚本使用（记录进 Review Log）。
  - CI `.github/workflows/ci.yml`：7 个 job（windows-msvc VS 17 2022 `-A x64` RelWithDebInfo NSIS 安装卸载验证、linux-gcc、linux-clang（带 `fonts-wqy-microhei`）、macos-clang（arm64、`YAMD_TEST_TIMING=0`）、Linux ASan+LSan+UBSan sanitizer、linux/windows 两个 performance gate）。本机没有 Linux/macOS 环境也无法在本地复跑它们，**严禁声称跨平台 CI 已通过**——只能在用户批准 push 后由 GitHub Actions 实跑验证。本步本地职责是把所有跨平台编译隐患静态排除：
    - 头文件原型不包 `#ifdef _WIN32`（lessons 210）；
    - POSIX 分支函数（`getcwd`、`stat`、`dirent` 等若用了）头文件在 `.c` 对应 `#else` 分支正确 `#include`（`<unistd.h>`、`<sys/stat.h>` 等）且无 Windows 专有 API 泄漏到非 `_WIN32` 分支；
    - 无未使用 static 函数/变量、无隐式声明、无符号/指针符号不匹配（MSVC `/W4 /WX` 已通过，GCC `-Werror` 对 `-Wunused-function`、指针符号类型等也要检查——逐个人工审查本计划新增 `.c` 文件中的条件编译分支）。
  - `release.yml` 与版本号文件（`src/core/version.h`、`CMakeLists.txt` project VERSION、`.github/workflows/ci.yml:186`、两个 `packaging/windows/yamd.nsi` 与 `tools/release/yamd.nsi`、10 个 `README*.md`）——**本计划不含发版，严禁改版本号或打 tag**，只在 Progress Log/最终汇报写明后续发布时需要同步哪些点供用户发版时参考。
  - 台账与经验：`tasks/todo.md` 按既有轮次格式追加本轮记录；`tasks/lessons.md` 只追加本次新沉淀的可复用经验（如：`app->tasks` 队列在 destroy 时默认全部按 `yamd_ws_job` 释放、混入自定义 job 类型会崩，新 job 必须独立队列；CUI `ui->mods` 在无头测试中用 `cui_input_key(ctx, CUI_KEY_NONE, true, mods)` 注入后鼠标事件继承 mods；不可嵌套事务中用显式外层 begin + 内层替换后设 caret 再 end 保证撤销后光标精确恢复；GitHub Alerts `> [!X]` 必须独占一行）。若这些经验已在前面步骤写过则去重不重复写。
  - README 其它 9 个语种文件（先 `Glob` `README*.md` 列出全部实际文件名，确认共 10 个左右）：Grep 各语种中描述左栏 4 个面板（Outline/File list/File tree/Search 或对应翻译）的行，把含反向链接的 5 面板描述同步更新；不改动许可证表述（当前 MIT，记忆要求宣传物料可称 MIT 但不要引申永久免费/商用无限制）。
  - `docs/01-product-scope.md` 若列出了非目标（如「不做双向链接/wiki 语法」），检查是否与本功能冲突：若原文把「双链」列为明确非目标（基于文件内链还是 wiki 双链语义），做最小精确修订说明「支持以标准 Markdown 链接落盘的文档互链与反向链接面板，不引入私有 wiki 格式或数据库」——**先 Grep 阅读原文再决定改不改，不盲目动产品原则文档**。
  - 用户真机全场景要求：本步做四项功能联动的完整真机回归，并复核 Step 02/04/06/08/10 各自验证文档里遗留的「待用户目视确认」项清单，如实汇总给用户（特别是微软拼音自动化无法覆盖的部分，提醒用户亲手试一下）。

**Tasks**:
1. [exact] **跨平台编译与代码卫生静态审计**（不依赖非 Windows 机器实跑）：
   - 列出本计划新增/修改的全部 `src/` 文件（`git diff --name-only` 从 Step 01 基线 commit 到 HEAD 获取准确列表），逐个检查：
     - `.h` 中跨平台函数原型无条件可见；`.c` 中 `#ifdef _WIN32` 平台专有代码（`windows.h`、`MultiByteToWideChar`、`GetFullPathNameW`、`GetKeyState` 等）只在 Windows 分支，POSIX 分支使用 `<unistd.h>`/`<sys/stat.h>`/`stat` 等并包含对应头；
     - 新增 `.c` 中没有任何未使用 static helper（在 Linux GCC `-Wunused-function -Werror` 下会失败——对于只在某平台使用的 static 函数要么删除要么包平台宏，非平台限定的 static 函数必须在代码中被引用）；检查所有 `size_t` 与 `int` 格式化占位符（`%zu` 在 MSVC 现代版本支持、项目已用则可用，保持与项目现有格式串一致），检查 `snprintf` 截断边界，检查 `malloc` 失败处理与所有 error 分支释放无 double-free。
     - 检查新增源码符号命名一致（公开函数/类型均 `yamd_` 前缀）、无未声明标识符或拼写笔误、无 TODO/FIXME 占位逻辑或调试 `printf`/`MessageBox` 残留。
   - 确认 `third_party/cui` 子模块/目录未被本计划修改（`git status --short third_party/cui` 干净，无 submodule 指针变动）。
2. [exact] **其它语种 README 与文档一致性收口**（文件数超 15 时分两次提交：先一次「docs(readme)」专门提交 9 个 README，再做主收口提交——本计划允许 Step 11 内部拆成 2 个连续本地提交，各自 diff ≤15 文件，在 Progress Log 记两个 commit sha）：
   - 检查所有 `README*.md`（10 种语言）中对左栏面板数量的描述（英文版 `README.md` 已在 Step 06 改过，核对一致；其余 9 个语种含 4 面板列表的改为包含「反向链接 / Backlinks」的 5 面板自然表述；若某语种原文没有写死 4 面板列表则不强改）。
   - 检查 `docs/01-product-scope.md`、`docs/04-architecture.md`（分层说明、§4.4.7 撤销事务模型段落）是否需要最小增补：若 §4.4.7 描述了撤销事务合并规则，补一句「多光标批量编辑作为单个撤销步（快照恢复光标集），连续多光标纯插入按槽位相邻合并」；`docs/01-product-scope.md` 若有无数据库/标准格式非目标冲突按 Context 最小澄清（强调反向链接为纯内存索引不写 sidecar、双链落盘为标准 Markdown 链接）。
   - 检查 `tasks/todo.md` 当前最新轮次格式，按同款格式追加本轮四项功能实现与测试台账（记录各功能 FR 编号、测试套件 `suite_caret`/`suite_links`/`suite_backlinks`/`suite_slash`/`suite_palette`、真机验证文档路径、全量测试结果实测数字与提交范围）。`tasks/lessons.md` 去重追加本次 3–4 条新经验。
3. [exact] **干净 Release 构建与全量门禁测试（无并行负载跑计时项）**：
   - 核对 `build-release/CMakeCache.txt` 为 `Release` 构建；执行 `cmake --build build-release --parallel` 确保最新代码全部编译链接成功。
   - 运行 `ctest --test-dir build-release --output-on-failure` 全量通过。若出现个别计时门禁受机器后台负载影响失败，用 `--rerun-failed --output-on-failure` 在无并行任务时复跑确认，并在台账写明抖动项与复跑结果（功能断言失败绝不允许放过，必须定位修复源码并补回归测试后重跑全量）。
   - 直接用 `build-release/bin/yamd_tests.exe`（在确认其命令行无并发参数、单进程运行方式与 CTest 一致后）运行完整套件并将完整输出用 PowerShell 重定向保存到工作区临时路径（如 `$env:TEMP\yamd-wf-tests-full.log`；注意 PowerShell `>` 默认编码可能是 UTF-16 或 UTF-8，Python 脚本读日志若按 UTF-8 解码遇 BOM/UTF-16 会乱码——用 `cmd` 禁用，改用 `& build-release/bin/yamd_tests.exe | Out-File -FilePath ... -Encoding utf8` 并检查脚本读取编码是否兼容 BOM，或用 `python -c` 子进程 `subprocess.run` 捕获 bytes 写纯 UTF-8 文件最稳妥！推荐写一个一行 Python 命令跑 exe 并把 stdout/stderr 原始 bytes 写入 UTF-8 log 并返回 exe 退出码，既无编码坑又能严格检查退出码非 0）。
   - 确认全量日志内测试退出码为 0 且全部用例通过后，运行 FR 追溯生成：
     `python tools/verify/m11_traceability.py --run-log <utf8日志路径> --out <临时或out下json路径> --md docs/verification/fr-tc-traceability.md`
     （具体参数名先 Read 脚本 `argparse` 定义按实际填写）。生成后阅读 `docs/verification/fr-tc-traceability.md` 汇总与新增 `FR-WYS-024`、`FR-MD-026`、`FR-FILE-024`、`FR-CMD-006`、`FR-CMD-005` 对应行，确认无脚本解析失败/格式错误警告；**绝不手改生成文档里的统计数字**（发现数字不对只能去修矩阵行或测试 FR 标注格式后重跑脚本）。若脚本还有 `--check` 或测试内调用的 traceability 测试目标，一并跑绿。
4. [exact] **四项功能跨特性交互补漏测试（若前步遗漏则本步补齐到对应 `suite_*.c`）**：
   - 检查以下交叉场景是否已有测试覆盖，缺哪个补哪个（直接追加到对应已注册的 suite 文件，不改 `test_main.c`）：
     a) Alt 多光标放置后：输入 `/` 不弹斜杆菜单；输入 `[[` 不弹双链选择器；Ctrl+Shift+P 打开命令面板再 Esc 关闭后多光标集保留；用命令面板执行 Bold 等多光标外命令按既定规则收敛主光标不乱写 N 份。
     b) `[[` 浮层打开期间输入 `/`：slash 菜单不弹，query 正常过滤；slash 菜单打开期间输入 `[[`：wiki 不弹（斜杆查询词里出现 `[` 按字面过滤不影响）；两者任何时刻最多开一个。
     c) 反向链接面板打开且显示某文档反链时，在另一文档里通过 `[[` 新插入一条指向该文档的链接：插入后源文档的链接可被反链索引刷新捕获（含源文档未保存的内存链接——测试：在**未保存的内存文档**里插入链接到目标文档、目标文档打开在另一 tab，调 `yamd_app_backlinks_flush`（`yamd_app_backlinks_flush` 内部若尚未自动同步全部有 path 打开 tab 的 override，本步在 `yamd_app_backlinks_flush` 和面板刷新调度里确认**已把所有有 path 打开 tab 的当前内存文本作为 override 传入索引**！这是让「刚在别 tab 插了 `[[` 链接（即使还没 Ctrl+S 保存）切回目标 tab 就能看到反链」的关键体验闭环。若 Step 05/06 只在编辑后低频定时器同步 override，测试里 `yamd_app_backlinks_flush` 应强制同步所有有 path tab 的最新 override 再 flush 队列——检查并确保这一点，写好跨 tab 未保存反链联动测试）。反之源文档内新插入的链接指向自身小节（自链）不会出现在面板里刷屏。
     d) 在命令面板中执行 `[[` 无专门命令不需要；验证命令面板能搜到并执行「反向链接面板」与 View 菜单新入口行为完全一致，执行斜杆插入后的文档再执行命令面板 Bold 等命令撤销栈顺序正常（斜杆一次事务、Bold 一次事务，各自独立 Ctrl+Z）。
     e) 多光标批量编辑发生在含链接、表格、Mermaid 图表、GitHub Alerts 的大文档中时：一次 Ctrl+Z 后文档全文与原文逐字节相等、Markdown 树与原文解析一致（核心已在 Step 01 测，本步在集成层用真实窗口驱动一次全量回归）。
5. [exact] **Windows Release 真机四项联合走查**（使用刚重编的 Release 产物 `D:\projects\YaMD\build-release\bin\yamd.exe`，启动前核对 mtime）：
   - 准备真实多文档测试目录 `realtest/docs/wf-feature-test/final-suite/`（内建 `首页.md`、`设计 规范.md`（含重名标题、中文小节、表格与图）、`sub/实现记录.md` 链接回首页与小节），不碰用户既有测试文档。
   - 用最新 Release 构建走一遍完整用户故事（Python 脚本 DPI awareness `-4` 或 gcu，必要时结合键盘快捷键与文本注入；真实微软拼音环节能自动化的自动化，不能的如实记录待用户目视确认项）：
     1. 打开 `首页.md` 切到第 5 面板「反向链接」，看到 `sub/实现记录.md` 链过来的条目并点击跳回源文档对应行；回到 `首页.md`。
     2. 在 `首页.md` 顶层空行输入 `/` 用中文输入「流程」插入流程图，再输入 `/提示` 选一个提示块插入正文；切到源码模式确认存下来的是干净标准 Markdown（无 `/` 菜单残留、无 `[[` 残留）。
     3. 在段落末尾输入 `[[` 用中文挑 `设计 规范.md` 的其中一个重名小节插入链接（检查落盘为标准 `[小节](编码路径.md#anchor-1)` 无多余括号）；Ctrl+Click 该链接跳到目标文档正确小节；保存后在「反向链接」面板对目标文档刷新能看到刚建立的反向链接（测试「刚插入链接立即切去目标文档看反链」的未保存/已保存两种时序）。
     4. 在多段长短不一列表/段落间按住 Alt 拖动放多光标，中文输入法连续上屏短语，检查各行同列同时出现文字、候选窗跟主光标、Ctrl+Z 恢复；随后选中多行各一个选区按 Ctrl+Shift+P 打开命令面板搜「加粗」执行（按白名单/收敛规则预期行为与文档一致——多光标下非白名单修改命令收敛主光标执行是 D7 明确规则，验证现象与文档描述一致，或者如果用户期待多光标一起加粗属于非目标，真机确认它不会崩或写坏文档即可）。
     5. 关闭 YaMD 再重开同一工作区/文件：会话恢复到「反向链接」面板状态正常（不拒载 session），插入的标准链接在重启后 Ctrl+Click 仍能跳转，命令面板 `Ctrl+Shift+P` 快捷键正常。
   - 核对 `%APPDATA%\YaMD\config.jsonc`、`keybindings.jsonc` 与 session 文件：若测试用例临时改过配置已还原原字节；正常 session 位置记忆更新属应用正常行为，在报告中说明。测试结束后关闭本任务启动的测试实例，保留测试目录路径在验证文档中供用户复查（或按用户习惯清理本 agent 自建临时子目录——建议保留 `realtest/docs/wf-feature-test/` 方便用户亲手复测微软拼音待确认项，并在最终回复中告诉用户该目录路径）。
   - 把联合走查过程、环境（OS、显示器 DPI 200%、exe mtime、测试提交号）、逐项结果与「待用户亲手目视确认的微软拼音 IME 细节清单」（若有）写入 `docs/verification/wf-features-e2e-manual.md`。
6. [exact] 发布门禁交接说明（**只写说明，绝不执行发布动作**）：
   - 在最终提交说明/台账记录中写明：当前版本仍为 `0.3.23`（未改版本号、未 push、未打 tag）；未来用户确认发版时需要按项目既有流程同步版本号的 6 类位置（`src/core/version.h`、`CMakeLists.txt` `project(... VERSION ...)`、`.github/workflows/ci.yml` NSIS `/DYAMD_VERSION=...`、`packaging/windows/yamd.nsi` 与 `tools/release/yamd.nsi`、10 个 `README*.md` 版本徽章/下载链接），跑全量测试，经用户确认后推 `main` 等 GitHub Actions 7 个 job 全绿，再打**附注 tag**（不移动已发布 tag），产出并核对 Windows NSIS 安装包 `YaMD-<ver>-win64-setup.exe` 与便携包 `YaMD-<ver>-win64-portable.zip` 及 SHA256。这些写入交接说明供后续发版直接引用，不在本计划执行。

**Rollback**:
- Step 11 主要是测试补充、文档/README 同步与少量跨特性 bugfix（若有 bugfix，**必须为新发现的 bug 补防回归测试**再本地提交）。每个本地提交独立可 `git revert --no-edit <sha>` 回滚；`docs/verification/fr-tc-traceability.md` 若重跑脚本产生变化可用 `git restore --source=HEAD -- docs/verification/fr-tc-traceability.md` 在提交前还原；绝不触碰用户工作区原有未跟踪文件。

**Verification** (minimum coverage — executing agents should add boundary, round-trip, and edge-case tests beyond this list):
- [x] Automated: `cmake --build build-release --parallel`
- [x] Automated: `ctest --test-dir build-release --output-on-failure`（8/9 通过，仅既有基线环境项 `yamd_ac_m9_3` 缺参考浏览器工具失败）
- [x] Automated: 完整 `build-release/bin/yamd_tests.exe` 运行退出码为 0（日志以纯 UTF-8 保存），随后 `python tools/verify/m11_traceability.py --run-log <log> --out <json> --md docs/verification/fr-tc-traceability.md` 成功退出且生成文档无异常告警
- [x] Manual: 按任务 5 完成 Windows Release 真机四项联合走查并落盘 `docs/verification/wf-features-e2e-manual.md`（场景 1–5 已用 Win32 消息驱动真实 Release 窗口实测，中文以 `WM_CHAR` 提交；真实微软拼音物理候选窗等人工目视项已如实保留未勾选，不宣称 IME 真机通过）。

**Exit criteria**:
- 四项功能跨特性互斥、跨 tab 未保存反链联动、session 重启恢复全部有自动化测试与真机证据；全量 `ctest` 与单次完整 `yamd_tests` 全绿，FR↔TC 追溯文档由官方脚本重新生成且未手改统计；全部 10 个 README（适用者）与 `docs/03`、`docs/04`（适用小节）、`tasks/todo.md`、`tasks/lessons.md` 同步一致；代码静态检查无跨平台原型包裹错误、无未使用 static 函数与命名拼写笔误、无 `third_party/cui` 改动；用户既有未跟踪/未提交文件（含 `.gitignore` 本地修改）原样未动；未执行任何 push/tag/Release；所有提交为干净的本地线性提交（Step 11 若拆 2 个文档/测试提交则各自 ≤15 文件并在 Progress Log 记录全部 sha）。

---

## State Snapshot

下表是各步骤完成后的结构锚点（模块、导出符号、命令/面板枚举、测试套件与矩阵 FR 行）。执行每一步后将其与真实代码对照，若发现漂移先排查是否执行漏项，再决定是否更新本计划（更新需记 Progress Log）。

| 完成后 | 新增核心/服务模块与关键接口 | 枚举 / 常量 / `yamd_doc` 字段变化 | 测试套件与 TC 前缀 | 文档与矩阵锚点 |
|---|---|---|---|---|
| 基线（计划创建时） | `src/core/doc.c` 单 `caret/anchor`；`md_html.c` 静态 slug + `app.c` `app_link_slug` 两套不一致；无反链索引、无斜杆模块、无命令面板命令 | `yamd_command` 非 NONE/COUNT 共 99 个；`yamd_cmd_table` 98 条（基线快照记录数，未含后续新增）；`YAMD_SIDEBAR_*` 为 0..3；版本 `0.3.23` / CUI `1.6.0` | 既有 24 个左右 suite（以 `tests/test_main.c` `k_suites[]` 实测数为准）；无 `TC-MC-/DL-/SL-/CP-` 前缀 | `FR-WYS` 最大 023、`FR-MD` 最大 025、`FR-FILE` 最大 023、`FR-CMD` 最大 005（`FR-CMD-005` 已存在，`增强` P2 M10，总计约 159、`增强` 1、P0 111） |
| Step 01 | `src/core/caret_set.{h,c}`：`yamd_caret_set`、`yamd_caret_range`、`YAMD_MULTI_CARET_MAX=4096`；`yamd_doc` 含 `cursors` 且 `caret/anchor` 为主光标镜像；`yamd_doc_replace_many`；事务光标集前后快照与 `YAMD_MERGE_MULTI_INPUT` | 新增 merge key `YAMD_MERGE_MULTI_INPUT`（追加值，不改旧 key 数值） | 新建 `suite_caret`，`TC-MC-0xx`（纯核心） | 不改 FR 矩阵 |
| Step 02 | `doc_view` 纯查询 `yamd_doc_view_column_offset`（含隐藏前缀标记纵向容差过滤）；`editor_view` 的 `yamd_editor_column_offset`/`yamd_editor_offset_rect`；`shell` 的 Alt 拖动状态机、预览与 `yamd_mc_drag_carets`；渲染态/源码态次光标与预览绘制；`app` 的 TEXT/Backspace/Delete/Enter/方向键/粘贴分发/Copy/Cut；`yamd_multicaret_paste_plan`（`caret_set`） | 多光标命令白名单 `yamd_app_command_preserves_multi` 在 `yamd_app_command` 入口生效（含 UNDO/REDO/COPY/CUT/PASTE/PASTE_PLAIN/SAVE/视图切换，不含 BOLD/LINK 等） | `suite_caret` 注册 `TC-MC-016/017/018/091` 与 `TC-MC-101..116`，共 35 用例（`TC-MC-` 过滤） | 矩阵加 `FR-WYS-024`（`增强` P1 M8）及统计：160 项、增强 2、P1 33、M8 22，并用转义感知脚本校正等级分布为 ●114/◐32/○8/—4；`docs/03` §3.3.1 多光标小节；`docs/verification/wf-multicaret-manual.md` |
| Step 03 | `src/core/md_link.{h,c}`：`yamd_md_heading_anchors_build`/free + `yamd_md_slug_from_text`（共享 slug、-N 冲突、递归含 blockquote/list/item、UTF-8 原样保留、行首 start/content_offset）；`yamd_md_percent_decode`、`yamd_md_link_escape_label`、`yamd_md_link_encode_dest_path`、`yamd_md_link_format`、`yamd_md_link_is_external`、`yamd_md_link_refs_extract`/free；`path.{h,c}` 新增 `yamd_path_resolve_full_utf8`（Windows 宽字符 GetFullPathNameW 独立输出缓冲 + `\`→`/`；POSIX 词法规范化）、`yamd_path_same_file_utf8`、`yamd_path_relative_to_utf8`（跨盘符回退绝对）、`yamd_path_dirname_utf8`；`app_find_heading_offset` 改用动态解码 + 共享锚点（D8 三级匹配），`app_handle_link_click` 不再经 `slug[512]` 截断；`app_same_path` 委托路径接口 | `md_html.c` 删除全局 `g_headings/g_anchors/g_heading_cursor` 与旧 slug/TOC 收集实现，改为单次渲染局部 `yamd_md_anchor_list` + `md_render_ctx` 沿渲染递归传递 | 新建 `tests/suite_links.c`（注册 `yamd_suite_links`）`TC-DL-001..007` 共 7 用例 6262 checks | 矩阵新增 FR-MD-026（增强/P1/M8）并重算统计：总 161、对标 158、增强 3、P1 34、M8 23（P0 111）；`docs/03` 新增 §3.9.7.1 锚点/落盘/路径契约 |
| Step 04 | `src/service/wiki_index.{h,c}`：不可变快照 + 独立队列 wiki 候选索引与 flush；`yamd_wiki_score`；`build_wiki_picker` 与 `wiki_open` 会话；`[[` 提交插标准链接 | `yamd_shell` 有 `wiki_open/wiki_selected/wiki_match_count/wiki_query/wiki_trigger_start/wiki_query_start/wiki_auto_closers/wiki_match_indices`（及 `slash_open` 预留字段与 `wiki_chosen` 回传字段）；wiki 队列与 `app->tasks` 隔离 | `suite_links` 扩 `TC-DL-1xx`；`docs/verification/wf-wikilink-manual.md`（2027-01-02 Release 真机走查已回填；真实微软拼音物理候选窗待人工） | 核对 `FR-MD-026` 行（行数不新增），更新 `docs/03` `[[` 交互规则 |
| Step 05 | `src/service/backlink_index.{h,c}`：独立队列磁盘 `(mtime,size)` 缓存 + 打开 tab override + 反链查询 + flush；`yamd_app_backlinks_refresh`/`flush`；`app->backlinks` 生命周期 | `yamd_app` 新增 `backlinks` 指针（在 `app->tasks` destroy 段之前销毁）；专属任务队列 | 新建 `suite_backlinks`（本步完成注册），`TC-DL-3xx` | 不改 `shell.c`；矩阵未加 `FR-FILE-024` 时测试 FR 标注按脚本孤儿规则处理 |
| Step 06 | `build_backlinks_panel`、`YAMD_SIDEBAR_BACKLINKS` 命令与跳转消费、session `0..4` 兼容 | `YAMD_SIDEBAR_BACKLINKS = 4`；`YAMD_CMD_SIDEBAR_BACKLINKS`（name `"sidebar-backlinks"`，插在 `YAMD_CMD_COUNT` 前）；所有侧栏范围上限改 `YAMD_SIDEBAR_BACKLINKS` | `suite_backlinks` 扩 `TC-DL-32x`（`TC-DL-306` 增 `L3 → #Sec to target` 副行断言）；`docs/verification/wf-backlinks-manual.md` 必选 1–8 真机通过（2027-01-02，可选 5000 项未构造） | 矩阵加 `FR-FILE-024`（`增强` P1 M8）及统计再 +1；`docs/03` 侧栏 5 面板；`README.md` 5 面板 |
| Step 07 | `src/core/slash_menu.{h,c}`：14 项目录、`yamd_slash_filter`、`yamd_slash_trigger_check`、`yamd_slash_build_fragment`、`yamd_slash_build_replacement`（图表模板经 `diag` 探针定稿） | `yamd_slash_kind` 14 个 kind | 新建 `suite_slash`（本步完成注册），`TC-SL-0xx` | 矩阵加 `FR-CMD-006`（`增强` P1 M8）及统计再 +1（4 行新增完毕：总计 163、`增强` 5、P1 36、P0 111）；`docs/03` 斜杆规格 |
| Step 08 | `build_slash_popup`（surface 卡片 + ghost 左对齐行、语义图标、宽度按最长菜单项实测自适应 128..320pt）；`slash_open` 会话、`app_slash_commit` 单事务替换恢复光标；GitHub Alert 绘制：`yamd_box.admonition`、`yamd_theme_admonition_*`、26pt 图标/标题头 | `yamd_shell` 有 `slash_open/slash_selected/slash_match_count/slash_match_indices/slash_commit_index`；`yamd_box` 增 `admonition`（1..5，视觉用）；`yamd_theme` 增 `alert-note/tip/important/warning/caution` 5 令牌 | `suite_slash` 扩 `TC-SL-1xx`；`suite_render` 增 `TC-REN-008`（5 种 Alert 绘制）；`docs/verification/wf-slash-manual.md` 8 项真机通过 | 核对 `FR-CMD-006` 描述，更新 `docs/03` §3.9.14 交互与 GitHub Alerts 绘制细节 |
| Step 09 | 基础可用 `build_command_palette`（`cui_dialog_begin`+`cui_input_ex`） | `YAMD_CMD_COMMAND_PALETTE`（name `"command-palette"`，插 `YAMD_CMD_COUNT` 前）进 `yamd_cmd_table`；`k_default` 加 `PRIMARY\|SHIFT+P`；`palette_open` 进 `shell_table_modal` | 新建 `suite_palette`（本步完成注册），`TC-CP-0xx` | `docs/03` §3.8.1 核对 `Ctrl+Shift+P`/`Cmd+Shift+P`；`FR-CMD-005` 行暂不改 |
| Step 10 | 完整 `build_command_palette`、`cmd_disabled_palette`（隐藏导出格式放行差异）、多 term 匹配与稳定排序、跳过 disabled 导航、禁用行 45% 灰显、先关再执行统一走 `yamd_app_command`；补回 Step 06 遗漏的 View 菜单 `Backlinks` 表行 | `yamd_shell` 增 `palette_results[YAMD_CMD_COUNT]`；`YAMD_CMD_CHECK_SIDEBAR_BACKLINKS`；公开 `yamd_shell_palette_entry_enabled`/`_command_enabled`/`_shortcut_text` | `suite_palette` 扩 `TC-CP-101..108`（13 cases/615 checks）；`docs/verification/wf-palette-manual.md` 6 项待人工 | `FR-CMD-005` 设计要点已更新，`增强` P2 M10 与统计不变；`docs/03` §3.9.15 完整规格；`TC-WYS-017` 菜单项 74 |
| Step 11 | 静态审计修复（删除未用 static/未用变量、补齐 `md_link.h` 公共原型）、4 个跨特性测试、全量门禁与追溯重生成、9 个语种 README + `docs/04` §4.4.7 + 台账收口；真机走查发现并修复 `md_link.c` `ml_utf8_trim()` 反链中文摘要末字截断缺陷 | 版本仍 `0.3.23`（未改版本号、未打 tag/未发 Release） | `TC-CP-109`/`TC-SL-106`/`TC-DL-312`/`TC-MC-117`/`TC-DL-313` 全绿；完整 `yamd_tests.exe` 621 cases / 61,948 checks / 0 failed；`ctest` 8/9（仅基线环境 `yamd_ac_m9_3` 失败）；P0 111/111、S1 146/146 | README×9（`6e75d42`）、`docs/04`、`tasks/todo.md`、`tasks/lessons.md`、`fr-tc-traceability.md` 脚本重生成、`wf-features-e2e-manual.md` 场景 1–5 实测通过并保留微软拼音物理候选窗人工项；`[x]` |

## Dependency Graph

```text
Step 01 (多光标核心/撤销内核)
   └──> Step 02 (Alt 拖动 UI / 输入 / 粘贴 / IME 接线，FR-WYS-024)
            │
            │  （跨功能互斥锚点：wiki/slash 触发检查多光标抑制）
            ▼
Step 03 (锚点 / UTF-8 路径 / 链接纯模型 + FR-MD-026)
   ├──> Step 04 ([[ 选择器与标准链接落盘，wiki_open)
   │          └──> Step 06 之后的跨功能反链联动测试（Step 11 验证）
   └──> Step 05 (反链内存索引与任务队列) ──> Step 06 (第 5 反链面板 + FR-FILE-024)

Step 07 (斜杆纯目录/片段/落点 + FR-CMD-006)
   └──> Step 08 (斜杆浮层 / 中文 IME / 互斥接线；依赖 Step 04 的 wiki_open 互斥字段)

Step 09 (命令面板枚举 / Ctrl+Shift+P / 基础弹窗闭环)
   └──> Step 10 (全命令精修 / 隐藏导出放行 / 禁用态 / 动态标签，FR-CMD-005)
            └── 在 Step 06 之后执行（已自动收录 YAMD_CMD_SIDEBAR_BACKLINKS 并在测试中验证）

Steps 02, 03(已排), 04, 05, 06, 07, 08, 09, 10 全部完成
   └──> Step 11 (跨特性联合测试 / 真机 E2E / README×10 / 台账 / FR 追溯脚本收口)
```

**推荐执行顺序（本机默认主链，严格串行）**：

`01 → 02 → 03 → 04 → 05 → 06 → 07 → 08 → 09 → 10 → 11`

选择严格串行的理由与可并行性边界说明：

- **本机直接在当前工作树 `main` 线性提交，单工作区并发改共享热文件必然冲突**。以下热文件被多个步骤修改：`src/shell/app.c`（Steps 02,03,04,05,06,08,09,10,11）、`src/shell/shell.c`（02,04,06,08,09,10,11）、`src/service/i18n_zh.inc`（02,04,06,08,09,10）、根 `CMakeLists.txt`（01,03,05,07）与 `tests` 注册文件（01,03,05,07,09）。因此默认按上面主链一个接一个串行执行。
- **理论上的独立分支并行机会**（仅当执行者明确在相互隔离的 git worktree/分支开发并承担合并责任时才可用，本机普通串行执行忽略此段）：
  - 纯核心 `Step 07`（只碰新 `slash_menu.*`、新 `suite_slash` 和注册/矩阵文件）与 `Step 03→04→05` 链在业务代码上几乎正交，合并时只需手工解决 `CMakeLists.txt`、`tests/CMakeLists.txt`、`tests/test_main.c` 和 `docs/02-feature-matrix.md` §2.17 统计的追加冲突（统计数字必须合并后用脚本重算，不能直接取某一边）。
  - `Step 09`（只依赖 `cmd.h/.c`、`keymap.c` 与 shell modal 基础）与 `Step 07/08` 的纯菜单部分相对独立，但都改 `shell.c`/`shell.h`/`app.c`/`i18n_zh.inc`，合并成本不低，**不建议为了并行而并行**，本计划主链串行最稳。

**跨步代码重构与引用显式清单（审查项 14 要求）**：

1. Step 03 重构 `src/core/md_html.c` 内的锚点生成（静态 `md_anchor_base`、`md_build_anchors`、`md_collect_headings`/`md_heading_text` 及 `g_headings`/`g_anchors` 等静态变量在锚点/TOC 上的使用）迁移/委托到新的 `src/core/md_link.c` 纯局部状态函数——保持 HTML 输出逐字节不变，golden 测试兜底。
2. Step 03 修改 `src/shell/app.c` 的 `app_find_heading_offset` 内部实现（弃用只扫顶层块与 512 字节固定缓冲的 `app_link_slug` 方案），并把 `app_same_path`（`app.c:755`）与 `app_link_percent_decode`/`app_link_is_external` 的内部实现改为调用共享纯函数（签名不变，调用方零改动）。
3. Step 04 在 `shell.h` 预留 `int slash_open;` 字段（若 Step 04 已预留，Step 08 不得重复声明，直接复用）；Step 04 把 `slash_open` 写进 wiki 触发互斥检查（若 Step 04 未写，Step 08 在 `app.c` wiki 触发条件 helper 里补 `!shell->slash_open` 条件并在 `emoji_refresh` 入口补 `slash_open || wiki_open || 多光标` 守卫）。
4. Step 05 修改 `src/support/path.c`（若需把 `yamd_path_resolve_full_utf8` 的 Windows 盘符字母统一规范为大写）或仅在比较层做不敏感比较——若改 `path.c` 需补 `suite_links.c`/`suite_backlinks.c` 盘符大小写测试，并确认不破坏 Step 03 已有路径断言。
5. Step 06 在 Step 02 写入 `app.c` `yamd_app_command` 前的多光标「视图/面板白名单」中补充 `YAMD_CMD_SIDEBAR_BACKLINKS`（保持切面板不折叠多光标）。
6. Step 09 在 Step 02 的同一多光标白名单中补充 `YAMD_CMD_COMMAND_PALETTE`（打开/取消面板不丢多光标；面板里执行普通修改命令仍走白名单外折叠主光标规则）。

## Progress Log

This table is the single source of truth for execution state. 状态标记约定：`[ ]` 未开始、`[>]` 进行中、`[x]` 已完成、`[SKIP]` 跳过（须写理由，永不删除行）。

| Step | Status | Notes |
|------|--------|-------|
| 01   | [x]    | 代码提交 `31a1b35`（feat(core): 多光标核心模型与批量事务/撤销内核；仅 8 个本步文件，未裹挟用户既有 `.gitignore` 改动与未跟踪文件）。基线实测：`yamd_tests` 534 cases / 44045 checks，3 failed（TC-LAY-014、TC-IO-014、TC-WYS-018，均 D-L 性能计时预算环境相关）；ctest 9 项 3 失败（yamd_tests、yamd_bench_gate、yamd_ac_m9_3 均为基线既有失败）。实现：新建 `src/core/caret_set.{h,c}`（`yamd_caret_range`/`yamd_caret_set`、`YAMD_MULTI_CARET_MAX=4096`、init/free/reserve/clear_to_single/clone/sort_ranges/`normalize(set,text,len,preserve_primary)`：钳制、UTF-8 回退、稳定插入排序、按 `[lo,hi)` 去重、空集补 `(0,0)`、保留主光标）；`yamd_doc` 增加 `cursors`（`items[0]` 与 `caret/anchor` 双向镜像：`yamd_doc_cursors`/`yamd_doc_set_cursors`/内部 `doc_cursors_collapse`），全局 grep `memcpy`/`malloc(sizeof(yamd_doc))` 确认无按值拷贝 `yamd_doc` 的点；`src/core/doc.c` 拆出零分配 `pieces_replace_prepared` 与 `doc_record_edit`，新增 `yamd_doc_replace_many`（预检、内部拷贝排序去重、重叠/选区内插入点拒绝、一次性预分配 nodes/pends/added、右到左应用、合并脏区 `edit_start/edit_end_old/edit_new_end`、按输入顺序输出并 normalize(preserve_primary=1)、own_txn 处理、失败零改动）；txn 增加 before/after 光标集快照（仅在 `count>1` 时分配，单光标零额外分配以保留 TC-TXT-M1-OOM 的分配序列，无快照时走 `caret_before/after` 单光标旧路径）并计入 `txn_recount`/`txn_absorb` 转移；undo/redo 循环前预分配并用 `stage_cursors_restore`/`adopt_staged_cursors` 恢复快照；新增 `YAMD_MERGE_MULTI_INPUT`（追加值），`txn_can_merge_multi` 槽位相邻判定修正为 `ne.start == le.start + le.inserted_len + left_shift`（edits 按原始坐标降序存，`left_shift` 为右侧已插入字节和），`txn_absorb` 转移 after 快照；测试钩子 `yamd_doc_test_fail_alloc_after` 覆盖预分配/快照路径。测试：新建 `tests/suite_caret.c`（导出 `yamd_suite_caret`，注册进根 CMakeLists/tests/CMakeLists/test_main），TC-MC-001..015 共 15 用例 8355 checks 全绿（模型、批量替换、拒绝、撤销重做、输入合并与超时、删除不合并、分配失败原子、单光标 1500 步随机对照、增量解析等价、4096/4097 上限、快照失败与大光标集 2048 行、别名与折叠、混合 CRLF/中文/emoji 五光标、双实例与旧接口守卫、固定种子 300 轮多光标差分随机）；`--filter TC-WYS` 41 cases / 8309 checks / 1 failed（仅基线 TC-WYS-018 计时预算）；全量 ctest：`yamd_tests` 549 cases / 52400 checks / 3 failed（失败集合与基线逐项一致：TC-LAY-014、TC-IO-014、TC-WYS-018），9 项中 yamd_bench_gate、yamd_ac_m9_3 为既有失败，无新增失败。未改 FR 矩阵（`FR-WYS-024` 入矩阵按计划在 Step 02）。日志：`build/verify/baseline-ctest.log`、`after-step01-ctest.log`、`mc.log`、`wys.log`。 |
| 02   | [x]    | 含 `FR-WYS-024`。实现：`src/core/caret_set.{h,c}` 追加多光标粘贴分发规划 `yamd_multicaret_paste_plan`（按行分发/广播/释放）；`src/shell/doc_view.{h,c}` 新增非修改式 `yamd_doc_view_column_offset` 与坐标 helper，并在真机走查后修复列表隐藏前缀标记跨行误映射（以内容末端参考行做纵向容差过滤）；`src/shell/editor_view.{h,c}` 新增源码态 `yamd_editor_column_offset`/`yamd_editor_offset_rect` 与次光标/选区绘制；`src/shell/shell.{h,c}` 实现 Alt 拖动状态机、预览集 `yamd_mc_drag_carets`、渲染态次光标/预览绘制与 `frame_doc`；`src/shell/app.{h,c}` 接入多光标 TEXT、Backspace/Delete/Enter/方向键/Home/End、IME 一次提交、粘贴分发/广播、Copy/Cut、Esc/点击折叠、命令白名单 `yamd_app_command_preserves_multi`（真机走查发现 `YAMD_CMD_SAVE` 缺失致 Ctrl+S 折叠光标集，已加入白名单并导出函数供测试）；`src/service/i18n_zh.inc` 增补“Too many carets (limit %d)”中文词条。文档：`docs/02-feature-matrix.md` 新增 FR-WYS-024（增强/P1/M8），§2.17/2.17.1 更新为总计 160、增强 2、P1 33、M8 22，并用转义管道感知脚本重算全表：发现原汇总等级分布与逐行不一致（原 111/34/9，逐行 114/32/8），已校正为 ●114/◐32/○8/—4（优先级与里程碑逐行核对一致）；`docs/03-interaction-layout.md` 新增 §3.3.1；新建 `docs/verification/wf-multicaret-manual.md`。测试：`tests/suite_caret.c` 注册 TC-MC-016/017/018/091 与 101..116 共 35 用例；最终构建 `--filter TC-MC-` **35 cases / 8791 checks / 0 failed**、`--filter TC-CMD` 5/1584/0、`--filter TC-WYS` 41/8309/0；全量 `ctest` 9 项中 8 项通过（`yamd_tests` 全量 Passed，含 fuzz 与 bench gate），仅基线环境失败 `yamd_ac_m9_3`（缺参考浏览器工具）。日志：`build\verify\mc-step02.log`、`cmd-step02.log`、`wys-step02.log`、`after-step02-ctest.log`。真机：Release `yamd.exe` mtime 2027-01-02 16:44:23，PostMessage+全局键态驱动，渲染态 Alt 拖动 6 光标/短行夹取/松 Alt 不误开菜单通过，输入 XY→保存→撤销、X→Backspace、Delete、Enter、6 行粘贴分发、单行广播、Ctrl+C、各步读盘核对全部通过；真实微软拼音 IME 上屏、源码模式完整真机流程及次级 modal/tab 流程未自动化，已在验证文档如实列为待人工目视确认项；`%APPDATA%\YaMD\config.jsonc` SHA256 测前后一致，测试进程已关闭，样本已还原。 |
| 03   | [x]    | 含 `FR-MD-026` 建项；HTML golden 零期望值修改通过。实现：`src/core/md_link.{h,c}` 纯函数无全局；`md_html.c` 去除静态锚点数组，`yamd_md_anchor_list` 与 `md_render_ctx` 局部传递；`src/support/path.{h,c}` UTF-8 路径规范化/同文件/相对/目录名；`app.c` 接入共享锚点、移除交互层 `slug[512]` 截断、`app_same_path` 走宽字符规范化。测试：`TC-DL-` 7 cases/6262 checks/0 failed（含 700 字=2100 字节中文标题锚点与 HTML 一致性、交替 1000 次双文档构建、中文路径/相对路径/跨盘符、链接序列化往返、提取计数/偏移/skip_external、重名 -1/中文百分号/嵌套/超长 fragment 跳转与跨文件跳转），`TC-MD` 44 cases/4941 checks/0 failed（HTML golden 零改动）；全量 ctest 9 项中 8 项通过（`yamd_tests`、4 个 fuzz、version、dataset_repeat、bench_gate 全部 Passed，仅基线环境 `yamd_ac_m9_3` 缺参考工具失败）。日志：`build\verify\dl-step03.log`、`md-step03.log`、`after-step03-ctest.log`。统计经转义管道感知脚本重算：161 项、●114/◐32/○8/增强3/—4、P0 111/P1 34/P2 12/—4、M8 23，Excel 行列和一致。 |
| 04   | [x]    | 实现已提交（`56714f3` 主实现、`b505af4` 滚动窗口标签修复/无头交互/走查清单、`e8f7a4e` 补上下文与未保存守卫用例、打开期间同根重扫及保存提示保留）。实现：`src/service/wiki_index.{h,c}` 独立 `yamd_task_queue` + worker 不可变快照（>10000 文档/50000 小节/截断标志/协作取消/`request/poll/flush`，不在 `app->tasks`）；`md_link.c` 追加 `yamd_wiki_find_ci`/`yamd_wiki_score`（空 0、精确 1000、前缀 800、主串 `700-pos`、副串 `500-pos`、模糊映射 ≤199、不匹配 -1，pos 为字节偏移）；`shell` `build_wiki_picker` 无模态浮层宽 340、12 行滚动窗口、点击回传 `wiki_chosen` 绝对 rank；`app` 触发探测（转义/代码围栏/行内代码/公式/Front Matter/表格/链接 label 排除，多光标/只读/模态/emoji/slash 守卫）、Esc dismiss 抑制、Backspace 刷新、`[[` 字面 query、中文/空格文件名 `%20` 标准链接一次替换、消费右侧最多 2 个 `]`、无路径保存守卫、`wiki_chosen=-1` 初始化修复；`i18n_zh.inc` 5 词条。修复：`shell.c` 滚动窗口 `wiki_window_start>0` 时标签/详情误用绝对 rank 索引；详情冗余格式化；未闭合 Front Matter 排除。测试：`TC-DL-` **12 cases / 6341 checks / 0 failed**（`TC-DL-103`：`[[` 自动配对 `[[]]`、中文 query、Enter 落盘 `[目标 笔记](目标%20笔记.md)` 无残留且光标在末尾、Esc 保留原文多帧不重开；`TC-DL-104`：围栏/行内代码、转义、表格、未闭合 Front Matter、公式内不触发，`[[#安装` 仅查本文小节并落 `[安装](#安装)`；`TC-DL-105`：无路径文档提交不写链接、保留原文并显示先保存提示）；回归 `TC-MC-` 35/8791/0、`TC-MD` 44/4941/0；全量 `ctest` 9 项 8 通过（`yamd_tests` 等全部 Passed，仅基线环境 `yamd_ac_m9_3` 缺参考工具失败，日志 `build\verify\after-step04-ctest.log`）。真机走查（2027-01-02，Release mtime 19:57:22、SHA256 `C3D9CA2E...09CF0F8E`）：自建 `realtest/docs/wf-feature-test/wikidir/` 样本，`[[` 浮层约 340pt 不横贯画布；`WM_CHAR` 提交中文「目标」过滤并 Enter 落盘 `[目标 笔记](目标%20笔记.md)`（源码/预览一致、无方括号残留）；「重名」Down×1 选另一篇第二个同名小节落盘 `[重名标题](另一篇.md#重名标题-1)`，Ctrl+Click 打开 `另一篇.md` 第 7 行第 1 列第二个 `## 重名标题`；Esc 保留 `[[]]` 等 2.2s 不重弹；代码块内与 Alt 双光标输入 `[[` 均不弹；`Ctrl+N` 未命名文档选择候选弹原生另存为、取消后仍为字面 `[[目标]]` 且提示「请先保存文档再插入链接」；截图 `step04-*.png`。`config.jsonc` 仅正常更新 `recent_files_json`、`keybindings.jsonc` 不变；测后终止进程并还原 `%APPDATA%\YaMD`（config/keybindings/session 哈希与测前一致）和 `wikidir` 初始四文件。真实微软拼音物理候选窗/key 时序未验证，已在 `docs/verification/wf-wikilink-manual.md` 如实列为待用户目视确认。 |
| 05   | [x]    | 主实现 `147027a`。`src/service/backlink_index.{h,c}`：独立 `yamd_task_queue` 与不可变快照（UI poll 交换），`(mtime,size)` 增量缓存（未变文件零重解析；worker 使用 job 私有旧条目深拷贝避免无锁竞态），`yamd_backlink_parse_text` 复用 `yamd_md_link_refs_extract` 排除图片/代码/外链并拆分百分号解码 fragment、预计算行号；自链排除；`open_overrides` 按 `revision` 判脏覆盖磁盘条目且不改盘，清除恢复；查询按源路径/偏移排序、5000 上限、NULL 安全；`app` 接入 `backlinks` 生命周期（`app->tasks` 销毁前 shutdown）与 `yamd_app_backlinks_refresh/flush` 同步打开 tab override。测试：新增 `tests/suite_backlinks.c`（注册）`TC-DL-301..304`，`TC-DL-` 过滤 **16 cases / 6396 checks / 0 failed**（含正反链/引用式/fragment 解码/行号/点路径、增量 parsed 计数、override 不改盘、app 生命周期、空根与非法 UTF-8 边界）。待 Step 06：矩阵 `FR-FILE-024` 行、侧边栏面板与真机走查。 |
| 06   | [x]    | 主实现与自动化已提交至 `b140b71`（`ee121c8` 主实现、`b0ac3e2` 矩阵/命令用例、`e68e88e` 跳转/文档、`5f24c6c` 未保存与 session、`9c47745` 缓存/截断/删除守卫、`add3df9` 面板自动刷新、`b140b71` 覆盖同步移出每帧路径）。`app_backlinks_tick` 每帧 poll、进入面板 400ms 防抖、到期同步打开 tab override 并请求扫描、每 2 秒轻量重扫、关闭复位；新增 `TC-DL-310` 窄屏 700pt overlay 渲染与点击、`TC-DL-311` 防抖/2 秒节拍/关闭复位。`TC-DL-` **23 cases / 6462 checks / 0 failed**；`TC-WYS-018` 1/22/0；全量 ctest 9 项 **8 通过**（`yamd_tests` 全量 Passed，仅基线环境 `yamd_ac_m9_3` 缺参考工具失败；日志 `build/verify/after-step06-ctest3.log`）。**2027-01-02 真机走查（Release，Windows 11 10.0.26300 DPI 200%）**：自建 `realtest/docs/wf-feature-test/backlinkdir/`（`target.md`、`sub/source.md`、`unlinked.md`），View 菜单切到第 5 项「反向链接」，列表列出 `source.md` 两条（`L3 目标首页`、`L4 → #小节一 小节链接`）并排除自链/图片/外链/代码块；走查发现副行缺少片段信息，修复 `build_backlinks_panel` 为 `L<n> → #<fragment> <link_text>` 且改用 `cui_muted` 副行样式，并在 `TC-DL-306` 新增 `L3 → #Sec to target` 文本断言，修复后全量 `yamd_tests.exe` **621 cases / 61,949 checks / 0 failed**；点击两条分别跳 `source.md` 第 3 行第 11 列 / 第 4 行第 11 列，原 `target.md` 未保存 `UNSAVED` 与圆点在跳走再切回后保留；临时移除 `sub/source.md` 后点击缓存条目状态栏提示「源文件已不存在」且当前文档不变；无入链 `unlinked.md` 显示「未找到反向链接」，未保存新文档显示「打开已保存的文件以查看反向链接」；窗口缩到 1200×1400 物理像素（<900pt）时侧栏 overlay 面板不破版且点击跳转正常；停留反向链接面板 WM_CLOSE（未保存弹窗选不保存）后无参数重启恢复 3 个 tab 且侧栏仍选中反向链接；第 9 项 5000 截断提示为可选构造项未构造。真机结果已写 `docs/verification/wf-backlinks-manual.md`（必选 1–8 `[x]`，可选 9 `[ ]` 注明原因；截图 `bl-02/04/05/06/07/08/10/13/14/15/16/19/20-*.png`）；测后从 `appdata-backup-step06` 与 `backlinkdir-initial` 还原，无残留进程。 |
| 07   | [x]    | 提交 `3c6749e`。新增 `src/core/slash_menu.{h,c}`：14 项目录（key/en_title/keywords 与 D11 一致）、`yamd_slash_filter`（空串原序全量；英文标题/token/中文整串精确1000>前缀800>子串600>ASCII 子序列模糊0..199，同分目录序）、`yamd_slash_trigger_check`（行首可选空白+`/`、query 无首空格且 ≤64B、caret 在行内容末端、CRLF/孤立 CR 精确边界、仅 -1 或 PARAGRAPH 允许）、`yamd_slash_build_fragment`（14 种片段无尾 EOL、内部 EOL 统一）、`yamd_slash_build_replacement`（整行替换+前后非空行空行分隔+固定主体换行+光标相对偏移；DIVIDER 落点为 `---` 后空行行首）。图表模板经 `yamd_diag_parse` 探针确认：`graph TD\n  A --> B` → FLOW（2 节点 1 边）；`sequenceDiagram\n  A->>B: Hello` → SEQUENCE（actor/message 非空）；`pie\n  "A" : 1\n  "B" : 2` → PIE（2 节点）；三者 md Typora 解析为 `YAMD_MD_DIAGRAM_BLOCK`。测试新增 `tests/suite_slash.c` 并注册（`TC-SL-001..006`）：目录 14 项/过滤/触发正反例/14 项×LF·CRLF×6 邻接场景共 1653 checks 真实 `yamd_md_parse` 与 `yamd_diag_parse` 校验，表格片段与 `yamd_edit_insert_table(3,3)` 一致。回归：`TC-SL-` 6/1653/0、`TC-MD` 44/4941/0；全量 ctest 9 项 **8 通过**（`yamd_tests` 全量 Passed，仅基线环境 `yamd_ac_m9_3` 缺参考工具失败；日志 `build/verify/after-step07-ctest.log`）。文档：`docs/02` 加 `FR-CMD-006`（增强 P1 M8）并同步统计为总 163、对标 158、增强 5、P1 36、M8 25（交叉增强 P0 0/P1 4/P2 1，全表脚本重算核对）；`docs/03` 新增 §3.9.14 斜杆菜单规格。 |
| 08   | [x]    | 主实现/测试/文档已提交 `b610bca`（`feat(editor): slash menu overlay, IME filtering and mutex rules`）。实现：`shell.{h,c}` 增 `slash_selected/slash_match_count/slash_match_indices[64]/slash_visible_count/slash_commit_index` 与浮层矩形；`build_slash_popup` 初版固定 320pt 宽（`b8cc945` 已改为按最长菜单项实测自适应 128..320pt、卡片+图标）、每行显式 `30pt` 高（修复 CUI 默认 36pt 行高与记录/点击坐标不一致）、最多 10 行窗口、高度 64..380 夹取、光标下方/上方翻转与画布内夹取、空态 `No matching blocks`、底部 `Enter to insert, Esc to close`、中文主标签+英文副标签，行按钮采用 CUI 稳定 ID 分隔符 `###slash-<rank>`（`##` 会被当作可见文本截断但不会稳定哈希 ID，已实测并修正）；`shell_slash_popup_contains` 在画布点击外层与 render pressed 分支豁免浮层内点击。`app.{h,c}`：新增 `app_slash_match_context/close/update_matches/revalidate/after_text/commit`；`slash_session_tab/id/slash_start` 防切 tab/串台；单字符 `/` 触发且粘贴不触发，打开期间 TEXT 字面插入（中文 IME 直接过滤）跳过自动配对/智能标点/emoji，KEY 拦截 Esc/Up/Down/Enter/Tab，Backspace 放行后重算，`yamd_app_frame` 在 wiki 刷新后 revalidate 并处理 `slash_commit_index`；提交单事务 `[line_start,line_end_full)` 替换并设落点光标，回画布焦点。i18n 新增 12 条按字节序排序词条。测试 `tests/suite_slash.c` 增 `TC-SL-101..105`（触发/中文过滤/表格提交与 3 次撤销、粘贴/URL/代码块/多光标/wiki/emoji/Quick Open 互斥、Esc/Tab/Backspace/无匹配、math/note/warning/flowchart/divider 落点、中文词条、真实 move/down/up 鼠标点击第 3 行 Important 并续写、宽度断言（初版 320pt，`b8cc945` 改为自适应））。实测：`TC-SL-` **11 cases / 1834 checks / 0 failed**、`TC-MC-` **35 cases / 8791 checks / 0 failed**；全量 ctest 9 项 **8 通过**（`yamd_tests`、4 fuzz、version、dataset_repeat、bench_gate Passed；仅基线环境 `yamd_ac_m9_3` 缺参考工具失败；日志 `build/verify/sl-ui-12.log`、`mc-step08.log`、`after-step08-ctest.log`）。文档：`docs/03` §3.9.14 补浮层/键盘/互斥/鼠标/事务撤销细节；新建 `docs/verification/wf-slash-manual.md`（8 项待人工真机走查，含微软拼音与 config.jsonc 核对）。走查发现并修复缺陷：5 种提示块初版均渲染成同一浅粉底 + 暗红引用条、无标题/图标；`src/core/display.h` 增 `yamd_box.admonition`（视觉字段），`src/core/layout.{h,c}` 透传并为 Alert 预留 26pt 头部（普通引用几何不变），`src/core/theme.{h,c}` 增 5 个 `alert-*` 主题令牌与 `yamd_theme_admonition_accent/background/title`（六套主题补齐），`src/core/render.c` 按类型绘制强调条/混色底、14pt 徽章图标（i/对勾/感叹号/三角/叉）与加粗标题（Note/Tip/Important/Warning/Caution），`src/service/pdf.c` 同步 PDF 导出；`tests/suite_render.c` 新增 `TC-REN-008`（5 种 Alert 面板高度 71.6pt、强调/底色像素、图标徽章、标题映射、色值两两不同、深色主题独立取值）。**真机走查（2027-01-02，Release `yamd.exe` 4,814,848 B mtime 21:34:33 SHA256 `D3F96569D9BCF8D49CA48D6CD55C83F5452634F457C965F51657FF7A9095D0A5`，Windows 11 DPI 200%）**：`docs/verification/wf-slash-manual.md` 8 项全部 `[x]`——第 1 项中文菜单卡片+语义图标+自适应约 145pt；第 2 项 `WM_CHAR` 模拟「表」过滤/表格中文表头、磁盘无 `/表`；第 3 项块公式渲染 `E=mc²`；第 4 项流程图/时序图静态渲染且「在画布中查看图表」模态可开，饼图静态样式为数据盒 `A (1)/B (2)` 且无报错；第 5 项 5 种提示块修复后 `s08-27-alert-*.png` 显示蓝/绿/紫/琥珀/红五色、图标、标题和中文正文；第 6 项 Esc 保留 `/表` 不重弹（磁盘 `/表x`）、Backspace 清空关闭、代码块内 `/` 无菜单（磁盘围栏保留 `/`）、Alt 三光标 `/` 无菜单（磁盘三处斜杠）；第 7 项真实 move/down/up 点击 `/提示` 第 3 行插入 `[!IMPORTANT]` 并续写「落点文字」；第 8 项 Ctrl+Z 一次恢复 `/备注` 原文与第 3 行第 4 列、二次回退 `/备注` 查询输入保留「前置」。修复后全量 `yamd_tests.exe` **622 cases / 62,119 checks / 0 failed**（`build/verify/after-alert-fix-yamd-tests-full.log`）；`ctest` **8/9**（仅基线环境 `yamd_ac_m9_3` 缺参考工具失败，`build/verify/after-alert-fix-ctest.log`）；追溯重生成 `FR-MD-017` 显式关联新增 `TC-REN-008`（P0 111/111、S1 146/146）。文档：`docs/verification/wf-slash-manual.md` 重写并回填 8 项结果/截图/缺陷修复/未验证的微软拼音物理候选窗；`docs/03` §3.9.14 补 GitHub Alerts 绘制规格；计划 Step 08 `[x]`、State Snapshot 与任务 7a/Exit criteria 同步自适应宽度。测后终止进程、`%APPDATA%\YaMD` 从 `appdata-backup-step08` 还原（config/keybindings SHA256 与备份一致）、`slash-test.md` 恢复 0 字节；版本仍 `0.3.23`，未打 tag/未发 Release；本轮提交见随后 git log。 |
| 09   | [>]    | 主实现/测试/文档已提交 `4744ff2`（`feat(command): add command palette modal with Ctrl+Shift+P`）。命令与键位：`cmd.h` 在 `YAMD_CMD_DIAGRAM_BOARD` 后追加 `YAMD_CMD_COMMAND_PALETTE`（保持旧 id 稳定）；`cmd.c` View 菜单 group 2 新增 `Command Palette`/`Ctrl+Shift+P`/`AVAIL_ALWAYS`，`yamd_cmd_name` 映射 `command-palette`；`keymap.c` 默认 `PRIMARY|SHIFT + P`，`TC-CP-001` 验证默认键位零冲突；`shell.c` `cmd_icon` 映射 `CUI_ICON_COMMAND`（修复 `TC-WYS-017d` 图标 ink 检查），同步把 `TC-WYS-017` 菜单命令总数期望 72→73。UI：`shell.h` 增 `palette_open/palette_query[256]/palette_selected/palette_count/palette_focus`；`palette_open` 计入 `shell_table_modal` 并阻断 `take_shortcut`；`build_command_palette` 为宽 560pt CUI 对话框（标题/占位/无关闭按钮），输入 `CUI_CHANGED` 复位高亮，遍历 `yamd_cmd_table` 排除自身，ASCII 不区分大小写 + 非 ASCII 精确 UTF-8 子串匹配当前语言标签与英文标签，0 匹配显示 `No matching commands`；`Up/Down` 循环并夹取，`Enter`（`CUI_SUBMITTED`）与真实鼠标点击均按 `cmd_disabled` 仅执行 enabled 项，选中项经 `cui_scroll_reveal` 滚入 300pt 滚动盒；`Esc`/遮罩关闭不执行；选中后先置 `palette_open=false` 再让 `yamd_shell_build` 返回命令 id；`app.c` 新增命令 case（重复调用只置 `palette_focus=1` 不清空 query；`yamd_shell_modal_open` 阻断叠开），加入 `yamd_app_command_preserves_multi`，Quick Open/Preferences 打开前检查 `palette_open`。i18n 新增 `Command Palette→命令面板`、`Type a command...→输入命令…`、`No matching commands→没有匹配的命令`（按字节序插入）。测试新增 `tests/suite_palette.c` 并注册 `yamd_suite_palette`：`TC-CP-001` 目录/稳定名/键位/零冲突；`TC-CP-002` 真实 `Ctrl+Shift+P` 加速键打开、全量计数、中文 IME 仅改 query 不改文档与光标、无匹配提示、Esc 关闭、重开重置；`TC-CP-003` Up/Down 边界循环、query 变化复位、Enter 返回 `Focus mode` 并真实切换；`TC-CP-004` 无撤销历史时 Undo 禁用 Enter 无操作且不关闭，真实 CUI 指针点击 `Focus mode` 行返回命令；`TC-CP-005` 中文词条/本地化标签匹配、重复调用聚焦、多光标不折叠、与 Quick Open 双向互斥。实测：`TC-CP-` **5 cases / 115 checks / 0 failed**、`TC-CMD-` **5 cases / 1597 checks / 0 failed**、`TC-WYS-017` **6 cases / 3357 checks / 0 failed**；全量 ctest **9 项 8 通过**（`yamd_tests` 608 cases/61298+ checks 通过；仅基线 `yamd_ac_m9_3` 缺参考工具失败；日志 `build/verify/cp-3.log`、`cmd-step09.log`、`wys017-step09.log`、`after-step09-ctest2.log`）。文档：`docs/03` 新 §3.9.15 命令面板规格并补 §3.10 对话框表；新建 `docs/verification/wf-palette-manual.md`（8 项待人工真机走查与 config/keybindings SHA256 核对）。**真机走查未完成故保持 `[>]`。** |
| 10   | [>]    | 主实现/测试/文档已提交 `09c9d6f`（`feat(command): complete command palette search, availability and dispatch`），**真机走查未完成故保持 `[>]`**。实现：`cmd.h` 追加 `YAMD_CMD_CHECK_SIDEBAR_BACKLINKS`；`cmd.c` 补回 Step 06 遗漏的表内 View 菜单行 `Backlinks`（`sidebar-backlinks`，`IN_MENU`、`AVAIL_ALWAYS`，无默认快捷键），使命令表条目变为动态 99 条（不含内部 `SET_CACHE_DIR`）；`shell.c` 新增 `cmd_disabled_palette`（与菜单 `cmd_disabled` 同规则，仅 `AVAIL_EXPORT_ITEM` 只检查存在真实导出格式、不要求显示在自定义导出菜单，菜单行为不变）、`cmd_checked` 反向链接勾选、`cmd_icon` `CUI_ICON_LINK`；公开 `yamd_shell_palette_entry_enabled`/`yamd_shell_palette_command_enabled`/`yamd_shell_palette_shortcut_text`（`shell.h` 声明，`shell` 增 `palette_results[YAMD_CMD_COUNT]`）；`build_command_palette` 升级：`palette_collect` 排除自身动态收录全部其它表项、空查询保持原序；`palette_score_entry` 支持 trim/多关键词 AND，候选为本地化标签、英文原 label、kebab 名、空格名、27 条静态别名（Bold `b bold 加粗`、Save、Quick Open、Preferences、Table/行列操作、Backlinks 等）与 `yamd_workspace_fuzzy_score` 映射 1..199，分层 1000/800/600-pos/780/760，同分按原表下标稳定插入排序；行主文本本地化标签、`cmd_checked` 加 `[x] ` 前缀、`subtitle` 显示 File/Edit/View/Format/Export/Help 菜单组译文（`MENU_NONE` 不显示）、`trailing` 当帧 `yamd_keymap_binding`+`yamd_keymap_format_combo` 实时生成（未绑定为空）；查询变化复位到首个可用项，Up/Down 循环跳过 disabled（一圈后保持），0 匹配空态；禁用行用 45% 不透明度 `cui_box` 包裹并置于 `cui_push_disabled`/`cui_pop_disabled` 作用域（未改 `third_party/cui`），Enter/点击二次 `cmd_disabled_palette` 拦截；选中先置 `palette_open=false`/配对 `cui_dialog_end` 再返回命令，提交或 Esc 置 `canvas_focus_pending` 归还画布焦点。审计：`TC-CP-108` 解析 `cmd.h` 枚举名并扫描 `yamd_app_command` 函数体，确认全部非导出表项均有真实 `case`（导出走 `yamd_cmd_export_format` 默认分支），无除 `LATER` 外的占位命令；同时断言 `i18n_zh.inc` 键严格 `strcmp` 递增无重复。测试扩展 `tests/suite_palette.c` 新增 `TC-CP-101..108`：全量收录/原序/不含自身/含 backlinks、仅上下文与隐藏导出格式差异、栈上 `AVAIL_LATER`/`SELECTION`、只读禁用灰显与方向键跳过及 Enter/真实点击拦截、中英文/别名/kebab/多词 AND/中文片段与稳定排序、改键标签 `Ctrl+Alt+B` 与解绑隐藏、Bold 执行关闭→`**hello**`→Undo 恢复→下一帧 `yamd_ui_push_text` 进入正文、Quick Open/Preferences/Backlinks 执行闭环；原有 `TC-CP-002` 中文输入隔离改用无匹配串、`TC-CP-004` 适配「查询变化选首个 enabled」改为强制选中禁用 Undo 验证拦截，`TC-WYS-017` 菜单项数 73→74。实测：`TC-CP-` **13 cases / 615 checks / 0 failed**、`TC-CMD-` **5 cases / 1601 checks / 0 failed**、`TC-WYS-017` **6 cases / 3394 checks / 0 failed**；全量 ctest 首次 9 项 7 通过（`yamd_tests` 137.86s Passed；`yamd_bench_gate` 的 `line_count_1m` 受本机并行负载抖动 32.3% 慢失败，单独重跑 `ctest -R yamd_bench_gate` Passed；仅基线环境 `yamd_ac_m9_3` 缺参考工具失败，日志 `build/verify/after-step10-ctest.log`）。文档：`docs/02` 更新 `FR-CMD-005` 第 3 列设计要点，保留 `增强`/P2/M10 与统计不变；`docs/03` §3.9.15 更新完整收录/匹配源与排序/禁用灰显跳过/隐藏导出格式差异/先关后执行与焦点归还/改键同步；`docs/verification/wf-palette-manual.md` 重写 Step 09/10 合并 6 项（a-f）待人工真机走查与 SHA256 核对，尚未执行。`third_party/cui` 保持干净。 |
| 11   | [x]    | 自动化与文档收口完成；Windows Release 真机四项联合走查已用 Win32 消息驱动实测并修复反链中文摘要缺陷（真实微软拼音物理候选窗仍保留人工项）。提交：README 独立 `6e75d42`（9 个语种第 5 面板反向链接，9+/9-）；主收口提交 `86f8915`（静态修复、`TC-CP-109`/`TC-SL-106`/`TC-DL-312`/`TC-MC-117`、追溯重生成、`docs/04`、台账/计划/走查文档）；真机走查修复提交见 `git log` 紧随其后（`src/core/md_link.c` `ml_utf8_trim()` 仅达 256 字节上限时按 UTF-8 完整码点回退，新增 `TC-DL-313` 短中文标签与 100 个三字节汉字截到 85 整字边界；重建 Release SHA256 `C3D9CA2E04DFC538B6AB31A52BF4B76BC73FE166E62BA14B9BC9691809CF0F8E`）。真机走查（初测 `041F5BEF…`、修复后复测 `5A8B4D60…`、最终重建二进制复核 `C3D9CA2E…` 截图 `step11-47-final-backlink-labels.png`）：场景 1 反链面板与点击跳转、场景 2 `/` 中文过滤插入 Mermaid+重要提示块并存源码核对干净 Markdown、场景 3 `[[` 重名小节落盘 `[安装](设计%20规范.md#安装-1)`+Ctrl+Click+未保存跨 tab 反链刷新、场景 4 Alt 三光标经 `WM_CHAR` 同步提交「联调」一次 Ctrl+Z 恢复/命令面板 Esc 保留光标集/Bold 收敛主光标仅写主光标不写坏文档、场景 5 `WM_CLOSE` 重启恢复 4 tab+反向链接第 5 面板+Ctrl+Click 仍可跳转+`Ctrl+Shift+P` 正常，全部有截图 `step11-*.png` 记录；全量 `yamd_tests.exe` 退出码 0，**621 cases / 61,948 checks / 0 failed**（`build/verify/after-step11-backlink-fix-yamd-tests-full.log`）；`ctest` 8/9 通过（仅基线 `yamd_ac_m9_3` 缺参考工具失败；`build/verify/after-step11-backlink-fix-ctest.log`）；追溯重生成：P0 111/111、S1 146/146、621 例通过。文档：9 个 README、`docs/04` §4.4.7、`tasks/todo.md` 第 220/221 轮、`tasks/lessons.md` 第 220/221 轮、`docs/verification/fr-tc-traceability.md`、`docs/verification/wf-features-e2e-manual.md`（场景 1–5 实测勾选 + 微软拼音物理候选窗/目视项保留未勾选）；测后已还原 `%APPDATA%\YaMD`（config/keybindings/session SHA256 与测前一致）及 `final-suite` 原三文件、移除临时样例；版本仍 `0.3.23`，未打 tag/未发 Release。 |

## Review Log

- **2027-01-02**: 主 agent（Doubao Work，无 gh 环境、未委派子 agent）— 完成 Phase 1 代码级侦察与预检、Phase 2/3 设计写作，并按 `blueprint/references/review-checklist.md` 15 项做结构化自审。审查方式说明：blueprint skill 推荐「最强模型 subagent 审查」，但当前运行环境规则要求未经用户明确要求不自行委派子 agent，且本机无独立更强模型子 agent 调用链，故采用当前模型对照 `review-checklist.md` 逐项自审并如实记录降级。侦察与自审中发现并已写入计划的关键问题/修正：
  1. **多光标撤销与增量同步契约经源码核实后精确化**：原思路「循环每片 `replace_range` 后只把 `edit_serial` 加 1」无必要且易错——实际 `yamd_doc_undo`/`apply_raw` 本来就每片递增 `edit_serial`/`revision`，外部守卫按「不等 + 长度恒等式」判断；只要循环后统一覆写合并 dirty 区间 `[edit_start=min_start, edit_end_old=max_end, edit_new_end=max_end+delta_sum]` 即严格满足 `source_len - (end_old-start) + (new_end-start) == doc->len`（`doc_view.c` 已核读）。另核实 `yamd_doc_replace` 走 `move_caret=0` 用 `map_offset` 映射光标、`yamd_doc_end_transaction` 在 `doc.c:561` 读取当时光标写入 `caret_after`，因此斜杆块插入需用「显式外层 begin → replace → 设 landing → end」模板才能在撤销/重做后光标位置也精确。
  2. **任务队列类型安全大坑（新增发现）**：`app.c:286–293` `yamd_app_destroy` 会把 `app->tasks` 里 poll 出的 `user` 强转 `yamd_ws_job*` 并调 `yamd_workspace_free(&job->scanned)`。任何自定义 job 混入 `app->tasks` 都会导致退出崩溃或堆破坏。已把 wiki 索引与反链索引统一改为**自持专属任务队列**，并在 Constraints 和 Step 04/05 写明先 shutdown 再释放 `app->tasks`。
  3. **CUI Alt 修饰键测试注入机制（已核实源码，消除原计划开放疑问）**：`cui_input_mouse_button` 只有 3 参且不改 `ui->mods`；`ui->mods` 由 `cui_input_key(ctx, key, down, mods)` 写入且跨帧保留。因此无头测试用 `cui_input_key(ctx, CUI_KEY_NONE, true, CUI_MOD_ALT)` 即可在无快捷键副作用下真实驱动 `cui_key_mods(ctx) & CUI_MOD_ALT` 的鼠标拖拽路径；同时把「松 Alt 是否误触发菜单助记态」保留为 Step 02 真机硬门禁而非假设已验证。
  4. **中文 IME MVP 契约对齐真实 CUI 能力**：核实 CUI Win32 后端只取 `GCS_RESULTSTR`，中间拼音串不在画布内联渲染，因此诚实地把契约定为「候选窗跟随主光标、IME 上屏结果文本广播到所有光标」，不承诺虚高的每光标拼音串内联，并要求真机如实记录微软拼音人工观察项。
  5. **锚点两套规则不一致（已核实）**：HTML 导出 `md_anchor_base`（折叠连续连字符、重名 `-1` 后缀、含嵌套容器标题）与跳转 `app_find_heading_offset` 的 `app_link_slug`（不折叠连字符、只扫顶层块、512 字节固定缓冲）不一致；设计提取纯核心共享锚点模块并让 HTML 渲染复用，以 HTML golden 逐字节不变兜底。`[[` 自动配对产生 `[[]]` 的处理用「替换右端逐字节验证消费最多 2 个紧邻 `]`」兜底。
  6. **Esc 重开骚扰与跨帧指针悬空防护（自审新增）**：wiki/斜杆触发串在按 Esc 关闭后仍留在文档中，若每帧自动重检触发会立即重弹；计划明确只在 TEXT/Backspace 事件后触发开启并加 dismiss 抑制，wiki 跨帧只存整数下标和 query 字符串、提交时按当前快照/AST 当场重建匹配项取值，杜绝 `yamd_md_node*` 跨帧悬垂指针。
  7. **矩阵与追溯脚本细节核对**：纠正早期误读——`FR-CMD-005` 对标等级已是 `增强`（P2/M10），不是 `○`，描述「命令面板：没有」是 Typora 列；新 4 行全为 `增强` P1 M8，故 P0=111 与 S1 口径不变。`m11_traceability.py` 要求 6 列 `FR-` 行、FR 正则 `FR-[A-Z]+-\d+`（新 FR 全符合）、`k_cases` 普通字面量形式；把 `FR-MD-026` 与 `FR-CMD-006` 建项放在各自纯模型步骤（03/07）以便测试可同步标 FR 编号；`FR-FILE-024` 在 Step 05 测试标注上写明按脚本孤儿规则处理的条件分支。
  8. **文件数与依赖一致性（15 项清单核对结论）**：
     - 完整性：4 个需求全部分解并有明确非目标与验收口径 → 通过。
     - 粒度：11 步，每步单一逻辑意图；文件清单经核对均 ≤15（Step 06 若含 README×10 会超 15，已把其它 9 个 README 移到 Step 11，Step 11 内部若超 15 允许拆成两个 ≤15 文件的连续本地提交）→ 通过。
     - 依赖正确性：共享热文件串行主链，并行只作隔离分支条件说明并点名 CMake/tests/矩阵统计冲突点 → 通过。
     - 冷启动可读性：每步 Context 列出符号与核实过的行号区间、跨步字段名与函数名固定 → 通过。
     - 回滚具体性：每步有 `git revert --no-edit <sha>` 或精确到文件清单的恢复方法，且明确保护用户既有未提交改动、禁止整目录 clean/checkout → 通过。
     - 不变量与可测退出条件：每步 Verification 用真实存在的 `cmake --build build-release`、`yamd_tests --filter`（核实 `test_framework.c` 支持）与 `ctest` 命令 → 通过。
     - 工作流合规（direct）：无 `gh` 不伪造 PR/CI 绿门禁，push/tag/Release 全部归入 User-confirmed → 通过。
     - 风险评估：最高风险多光标撤销合并与 IME（Step 01/02 strongest）、锚点重构（Step 03 strongest）配手动真机验证 → 通过。
     - 项目规则与 lessons：worker 禁 `YAMD_T`/CUI、原型不包 `_WIN32`、overlay 显式宽高、`cui_color_of` 后调 alpha、paint 不 redraw、同步 flush 队列（不赌线程调度）、200% DPI 感知与配置还原均写入 → 通过。
     - 反模式扫描（mega-step、模糊退出、通用复制验证、缺回滚、未声明重构范围等）均已逐项规避；跨步重构范围在第 1–6 条单独列出 → 通过。
     - State Snapshot 覆盖：包含从基线到 Step 11 逐里程碑结构表 → 通过。

---

## Operational References

### 常用命令速查（PowerShell 7 直接运行）

```powershell
# 工作目录：D:\projects\YaMD（git -C D:\projects\YaMD ... 或先 Set-Location D:\projects\YaMD）
git status --short
git diff --cached --stat

# 增量 Release 构建与过滤测试
cmake --build build-release --parallel
if ($LASTEXITCODE -ne 0) { throw "build failed" }
& "D:\projects\YaMD\build-release\bin\yamd_tests.exe" --filter TC-MC-
& "D:\projects\YaMD\build-release\bin\yamd_tests.exe" --filter TC-DL-
& "D:\projects\YaMD\build-release\bin\yamd_tests.exe" --filter TC-SL-
& "D:\projects\YaMD\build-release\bin\yamd_tests.exe" --filter TC-CP-

# 全量 CTest 门禁
ctest --test-dir build-release --output-on-failure

# 如需干净重配（切勿 clean 后不重新 configure 就 build）
cmake --build build-release --target clean
cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-release --parallel

# 本地提交（禁止 git add -A）：显式列出本步文件
git add -- src/core/caret_set.c src/core/caret_set.h
git commit -m "feat: ..."
```

### 无头测试输入注入速查（已对照源码/头文件核实）

- 项目公开 C API 前缀均为 `yamd_`。`src/shell/ui_cui.h` 接口：
  - `yamd_ui_push_event(ui, const yamd_ui_event *ev)`、`yamd_ui_push_key(ui, yamd_ui_key key, int ctrl, int shift, int alt)`、`yamd_ui_push_text(ui, const char *utf8)`、`yamd_ui_push_mouse(ui, kind, x, y)`（`kind` 为 `int`）、`yamd_ui_dispatch(ui, route, user)`、`yamd_ui_ctx(ui)` 返回 `cui_ctx *`；普通字符（含 `/`、`[`、中文上屏串）经 `yamd_ui_push_text` 走 `route_input` 的 `YAMD_UI_EVENT_TEXT` 路径。
  - 拿底层 CUI 上下文：`yamd_ui_ctx(ui)` 返回 `cui_ctx *`。
  - 快捷键模拟：`cui_input_key(ctx, CUI_KEY_P, true, CUI_MOD_CTRL | CUI_MOD_SHIFT)` + 后续释放键与帧推进（参照 `tests/suite_settings.c` 的 `key_cmd` 辅助和 `tests/suite_io.c` 现有快捷键测试写法）。
  - Alt+drag 修饰键模拟（已核实 `ui->mods` 机制）：`cui_input_key(ctx, CUI_KEY_NONE, true, CUI_MOD_ALT)` → 若干 `cui_input_mouse_move(ctx, x, y)` + `cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true/false)` 与帧推进 → `cui_input_key(ctx, CUI_KEY_NONE, false, 0)` 收尾清 `ui->mods`。
  - 命令面板 `cui_input` 文本注入：向聚焦的 CUI input 用 `cui_input_text(ctx, "...")`（UTF-8 中文可用）+ 跑 `yamd_app_frame` / `yamd_ui_begin/end` 驱动真实 input 控件处理，参照现有测试对 `quick_open` input 的驱动方式。
- CUI 组件与样式速查：
  - 隐藏唯一 id 后缀：`"显示文本##唯一key"`（CUI 惯例，与 tab `##tab%u` 相同）。
  - `cui_color_of(ctx, CUI_COLOR_...)` 返回实际颜色后再传给 `cui_alpha`；不透明颜色直接传给绘制函数。
  - `cui_overlay_begin(ctx, id, x, y, w, h, &opts)` 显式传正 `w`/`h`；`cui_dialog_begin` 返回 true 后所有分支都必须配对一次 `cui_dialog_end`。

### Plan Mutation

执行过程中若计划与实际结构偏离，修改本计划并记录：

- **Split（拆步）**：把 `Step N` 改名为 `Step Na`，新建 `Step Nb`；带字母后缀的步骤需再拆时用数字（`05a` → `05a1`、`05a2`）。同步更新 Dependency Graph、State Snapshot 和 Progress Log 表，在 Progress Log 写明拆分原因。
- **Insert（插步）**：用字母后缀（如 `Step 05a`）避免重新编号；若该后缀已存在则用下一个可用字母。新步骤必须满足冷启动测试（Context 自包含，不依赖“你应该记得上一步怎么做的”）。
- **Skip（跳过）**：把标题与 Progress Log 标记改为 `[SKIP]` 并写明原因。永不删除步骤行——跳过记录是防止后续 agent 重试已失败方案的历史凭证。
- **Reorder（重排）**：只在 Dependency Graph 允许且不产生隐式跨步读写依赖的前提下重排。重排前确认没有更早执行的步骤引用更晚执行步骤产出的符号/文件。
- **Abandon（放弃整个计划）**：在文件标题下加 `## Status: ABANDONED — {reason}`，在 Review Log 记录教训，不删除计划文件。
- **Scope change（范围变化）**：若超过 50% 剩余步骤受影响，先问用户是继续修改本计划还是另立新计划，不擅自扩大范围。

### Resumption（新会话恢复协议）

新会话接续执行一个跑了一部分的本计划时：

1. 先读本计划的 Objective、Constraints、Invariants、Design Decisions、Dependency Graph 和 State Snapshot，再读 Progress Log。
2. 在 Progress Log 找到最后一个 `[x]` 步骤与所有 `[>]` 步骤，并读 Review Log 了解既有问题与决策。
3. 若存在 `[>]` 步骤：先 `git log --oneline -15` 与 `git status --short` 检查其本地提交是否已存在、工作区是否留有半成品改动，对照该步 Exit criteria 判断完成度；未完成则从断点继续该步（若已完成代码和提交但忘改表，把状态补成 `[x]` 并写明 commit sha）。恢复前同样保护 Constraints 列出的用户既有未跟踪/未提交文件。
4. 从第一个 `[ ]` 或 `[>]` 步骤继续，**不重做** `[x]` 或 `[SKIP]` 步骤。
5. 每完成一步：运行该步 Verification 全部命令，确认 Invariants 全成立 → 只 `git add --` 本步明确文件并做本地提交 → 把 Progress Log 标 `[x]` 并填 commit sha 与关键实测数据（测试总数/真机记录路径），同步 State Snapshot 如有偏差 → 进入下一步。遇到无法在自主边界内解决的外部阻塞（例如必须 push 才能验证的远端 CI），跳过阻塞项并在 Progress Log 与最终汇报中清楚说明，不擅自执行需用户确认的操作。
