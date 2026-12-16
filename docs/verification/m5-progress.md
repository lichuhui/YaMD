# M5 文件、工作区与会话：进度与验证

> 对应 docs/06 §6.5.6（17 个红-绿循环）。状态：**循环 1–7 完成（文件服务、外部修改与冲突）**——
> 换行符多数识别、三种编码 × 三种换行的逐字节往返、保存中途终止的原子性、
> 只读目录/磁盘写满的失败处理与临时文件清理、文件身份与 2 秒轮询自动重新载入、
> 保存前冲突检测与三选项对话框已落地；恢复快照、自动保存、标签页、会话、文件树、
> 大纲、快速打开、命令行与只读模式待做。
> 最近更新：2026-12-16（第六十三轮：外部修改检测与冲突对话框，TC-FILE-006/007）。

## 已实现（循环 1–5）

| 模块 | 内容 |
|---|---|
| `text_util` | `yamd_text_detect_eol` 统计 CRLF、LF、CR 三种换行，CRLF 算一次而不是 CR+LF；多数者胜出，平局按固定顺序落到 LF（LF 与 CRLF 平局→LF，CR 与 LF 平局→LF）。对混合换行的文件只记录风格，不改写缓冲里的字节，无修改保存仍然逐字节一致 |
| `service/file` | `yamd_file_open`/`open_encoding` 识别 BOM 与编码、剥离 BOM、记录换行风格；`yamd_file_save` 经 `write_temp`→`replace` 两步原子替换，临时文件与目标同目录、写后 fsync/`_commit` 再 `MoveFileEx`/`rename`。**写临时文件失败时调用 `discard` 清理可能留下的半写临时文件**（此前只在 `replace` 失败时清理），只读目录与磁盘写满都不会留下残片；失败路径不改 `doc->modified`，文档保持未保存状态，原文件不变 |
| `service/file` + `doc`（循环 6–7） | `yamd_file_identity`（上次打开/保存时文件的大小、修改时间戳、FNV-1a 内容摘要）记在文档里；`yamd_file_open`/`save` 记录或刷新它。`yamd_file_check_external` 先比较大小与修改时间戳（快路径，没变时不读文件），只有变化才读文件算摘要确认，相同内容的重写不算修改。`yamd_file_save` 在写之前检查身份，外部已改时拒绝并报 `changed on disk`；`yamd_file_save_overwrite` 供用户选择覆盖；`yamd_file_reload` 保留路径、重新读入并夹住光标/选区、清修改标记与撤销历史；`yamd_file_save_copy` 另存副本不动原路径与修改标记；`yamd_file_copy_path` 选 `<文件名> (copy).md` / `(copy 2).md` 第一个空闲名。`yamd_fs` 增加 `stat_file`（Windows `GetFileAttributesExA` 的 FILETIME 100ns、POSIX `st_mtim`/`st_mtimespec`、`memfs` 的递增时钟） |
| `shell`/`app`（循环 6–7） | 外部修改：`yamd_app_frame` 用共享时钟每 2 秒轮询一次（`yamd_clock_now`，测试用夹具时钟推进），文档无未保存修改时自动 `yamd_file_reload` 并把提示写进 `app.message`、状态栏显示（`yamd_shell_frame.status`）；有未保存修改时不自动重载。保存命令在 `yamd_file_save` 之前检查外部修改：无修改时自动重载，有修改时打开模态冲突对话框（`cui_dialog_begin`，三个按钮 `Keep My Edits` / `Reload from Disk` / `Save a Copy`），选择前磁盘不变；Esc/点击外部取消。三种选择分别调用覆盖保存、重新载入磁盘版本、选空闲副本名另存一份（保留原文件与文档修改状态）。`app_apply_conflict_choice` 在按钮帧之后执行并把结果写进状态消息与标题 |
| 测试替身 | `memfs` 新增两种故障：`YAMD_MEMFS_FAULT_ACCESS`（目标只读，`write_temp` 返回 access denied）与 `YAMD_MEMFS_FAULT_PARTIAL`（写出截断的临时文件后返回 no space）；修正 `mem_replace` 成功后临时文件计数未递减、覆盖遗留临时文件时重复计数的记账问题，使 `temp_count()` 真正表示“留下的临时文件数” |
| 端到端终止夹具 | 新增 `tests/fixtures/save_crash.c`（可执行文件 `yamd_save_crash`）：以真实磁盘为底包一层文件系统接口，`temp` 模式写完完整临时文件后、`partial` 模式只写一半后调用 `_exit(77)`，对应“临时文件写完之后、替换之前”的两个注入点；父进程用真实子进程验证原文件完整，再用 `normal` 模式续存覆盖遗留临时文件 |

## 用例

| 编号 | 断言 | 状态 | 钉住的点 |
|---|---|---|---|
| TC-FILE-001 | 27 | 通过 | 混合换行识别：3×CRLF+1×LF 判为 CRLF（CRLF 不被拆成 CR+LF），2×LF+2×CRLF 等平局判为 LF，CR 多数判为 CR，无换行判为 LF；文件路径（UTF-8 混合换行、GB18030 混合换行、LF/CRLF 平局文件）打开后的 `doc->eol` 与原文缓冲逐字节保留；无修改保存仍与原字节一致 |
| TC-FILE-002 | 130 | 通过 | 三种编码（UTF-8、GB18030、Big5）× 三种换行符（LF、CRLF、CR）共 9 组：写入编码后的样本，打开不修改，检查编码/无 BOM/换行风格/未修改标记与代表性文字，再保存并逐字节比较；UTF-8 走自动检测入口，非 UTF-8 走指定编码入口 |
| TC-FILE-003 | 20 | 通过 | 真实子进程在保存的两个注入点被强制终止（`temp`：临时文件已完整、替换未发生；`partial`：临时文件只写了一半）：退出码 77、原文件逐字节不变、临时文件留在原处且内容符合注入点（完整新内容 / 新内容的严格前缀）；随后正常保存覆盖遗留临时文件成功、文件变成新内容、临时文件消失 |
| TC-FILE-004 | 21 | 通过 | 目标只读：`yamd_file_save` 失败并给出 access denied，原文件不变，`doc->modified` 保持 1，无临时文件；权限恢复后同一文档保存成功；经 `yamd_app_command(YAMD_CMD_SAVE)` 走应用路径时同样失败、`app->message` 含 access denied、修改标记与窗口标题的 ` *` 保留 |
| TC-FILE-005 | 15 | 通过 | 磁盘写满：替身写出半截临时文件后返回 no space，`yamd_file_save` 失败且调用 `discard`，临时文件数为 0、临时文件不存在、原文件不变、`doc->modified` 保持 1；下一次保存成功写入完整新内容 |
| TC-FILE-006 | 45 | 通过 | 外部修改（无冲突）：先用手动时钟与内存文件系统验证身份检查——同内容重写（时间戳变化）摘要确认后不算修改、改字节算修改、普通保存拒绝覆盖外部版本并报 `changed on disk`、重新载入取回磁盘内容并清修改标记/撤销历史；再在真实磁盘 + 夹具时钟的帧循环里验证 1 秒内不重载、跨 2 秒后自动重新载入并写入提示、重载后身份刷新（第二次外部修改也能检出）、有未保存修改时轮询不重载且磁盘上的外部版本保持 |
| TC-FILE-007 | 64 | 通过 | 外部修改（有冲突）：有未保存修改且文件被外部修改后保存，先返回失败并打开冲突对话框、尚未写盘；Esc 取消后磁盘/文档/修改标记不变；从全新状态分别用 Tab/Enter 选择三个按钮：`Keep My Edits` 覆盖文件并清修改标记、刷新身份（`changed=0`）、标题 ` *` 消失且消息含 overwrite；`Reload from Disk` 文档变为磁盘版本、清撤销历史；`Save a Copy` 原文件保持外部版本、文档仍修改且路径不变、同目录生成 `<stem> (copy).md` 内容为我的编辑，再次调用 `yamd_file_copy_path` 返回 `(copy 2).md` |

`file` 套件当前 13 例 / 359 断言；全套 211 例 / 13155 断言。

## 第六十二轮（M5 循环 1–5）

- **换行多数规则**：实现早已在 `yamd_text_detect_eol`，本轮补齐 `TC-FILE-001` 把“CRLF 算一次、多者胜、平局落 LF、混合字节无修改往返保留”逐条钉住；对 GB18030 文件也验证了识别发生在解码后的文本上。
- **无修改往返**：`TC-FILE-002` 覆盖 3 编码 × 3 换行共 9 组，打开、检查元数据、保存后逐字节一致（NFR-PERF-036、NFR-STAB-012）。UTF-8 用自动检测入口；GB18030/Big5 自动检测存在歧义（GB18030 几乎接受所有字节序列），因此用指定编码入口，与 M1 的编码矩阵一致。
- **原子保存的进程级验证**：只靠内存文件系统无法证明“进程在两步之间死掉”时磁盘上是什么样。新增 `yamd_save_crash` 子进程夹具，在 `write_temp` 包装里写完完整/半截临时文件后直接 `_exit(77)`，父进程用真实临时目录检查原文件完整、临时文件内容与注入点一致，再用正常保存续存成功。
- **写失败清理**：`yamd_file_save` 原先在 `write_temp` 失败分支只返回错误、不调用 `discard`，依赖底层自己清理；对留下半写临时文件的实现（`memfs` 的 `PARTIAL` 故障、部分驱动/写满场景）会残留残片。现在 save 在写失败分支也调用 `discard`，并保留 `doc->modified`，失败后重试可以成功。
- **测试替身记账**：`memfs` 的 `temp_count()` 原先在成功替换后不递减、覆盖遗留临时文件时又重复递增，导致“保存成功后残留临时文件数”不是 0；修正后 `TC-FILE-004`/`005` 的零残留断言才有意义。

验证：MSVC 全量构建 0 警告；`yamd_tests` 209 例 / 13046 断言（共享机同时跑 ASan 浸泡时两条时钟判定超预算；`YAMD_TEST_TIMING=0` 下 209 例 / 13037 断言 0 失败）；ASan 构建通过 `TC-FILE`（11 例 / 250 断言）；Clang 构建通过 `TC-FILE`；`mutate46.py` 9 条变异全红。

### 第六十二轮变异（TC-FILE-001 至 005）

| 变异 | 结果 |
|---|---|
| CRLF 多数时返回 LF | 红（001：3×CRLF+1×LF 识别成 LF） |
| LF/CRLF 平局判为 CRLF（`>` 改 `>=`） | 红（001：平局文件期望 LF） |
| 非 UTF-8 文件读入时把 `bom` 记为 1 | 红（002：保存时多出 BOM 字节，长度不符） |
| 保存成功后不清 `modified`（设为 1） | 红（002：期望未修改标记为 0） |
| 保存跳过 `replace` 直接返回成功 | 红（003：子进程退出 0 但原文件没变） |
| `write_temp` 失败分支不调用 `discard` | 红（005：半写临时文件残留，`temp_count` 为 1） |
| 写失败分支把 `modified` 清零 | 红（004：目录只读后文档被当成已保存） |
| 写失败清理时对原路径调用 `discard` | 红（005：原文件被删掉） |
| access denied 文案变成 I/O error | 红（004：失败原因丢失） |

## 第六十三轮（M5 循环 6–7）

- **文件身份与摘要确认**：`yamd_doc` 增加 `yamd_file_identity`（有效位、大小、修改时间戳、FNV-1a 摘要）；打开与保存成功都记录它。`yamd_file_check_external` 先 stat 比较大小和时间戳，没变直接返回；变了才读文件算摘要，相同字节的重写（只动了时间戳）不算外部修改，避免“touch 一下就重新载入”。`yamd_fs` 增加 `stat_file`；`memfs` 每次写入/替换递增自己的时间戳，让测试能确定地驱动检测。
- **2 秒轮询与自动重载**：`yamd_app_frame` 用 `yamd_clock_now()` 每 2 秒检查一次；文档无未保存修改且外部确实变了，调用 `yamd_file_reload` 并更新标题/提示（状态栏经 `yamd_shell_frame.status` 显示）。有未保存修改时轮询不做任何事——保存前的冲突对话框负责让用户选。
- **保存前冲突保护**：`yamd_file_save` 本身也检查身份，外部已改时拒绝覆盖（`changed on disk; not overwritten`）；应用保存命令先检测，无修改则自动重载，有修改则打开冲突对话框。对话框用 CUI 模态 `cui_dialog_begin`，三个按钮按 spec 顺序排列（`Keep My Edits`、`Reload from Disk`、`Save a Copy`），Esc/点外部取消，取消不写盘。
- **三种选择**：保留我的修改调用 `yamd_file_save_overwrite`（覆盖并刷新身份）；放弃我的修改调用 `yamd_file_reload`（清修改标记与撤销历史）；另存副本由 `yamd_file_copy_path` 选同目录第一个空闲的 `<stem> (copy).md` / `(copy N).md`，`yamd_file_save_copy` 原子写入副本而不动原文件与当前文档的路径/修改状态。
- **测试**：`TC-FILE-006`（45 断言）与 `TC-FILE-007`（64 断言）覆盖内存文件系统的身份/摘要规则、真实磁盘 + 夹具时钟的 2 秒轮询（1 秒不重载、跨 2 秒重载并提示、重载后身份刷新、脏文档不重载），以及弹窗出现/取消/三个按钮经真实 Tab/Enter 各自生效与选择前磁盘不变。测试通过真实帧、真实 CUI 对话框与键盘焦点遍历驱动。

验证：MSVC 全量构建 0 警告；`yamd_tests` 211 例 / 13155 断言（`YAMD_TEST_TIMING=0` 下 211 例 / 13146 断言 0 失败；共享机浸泡负载下时钟判定随负载浮动）；ASan 与 Clang 均通过 `TC-FILE`（13 例 / 359 断言）；`mutate47.py` 12 条变异全红。

### 第六十三轮变异（TC-FILE-006/007）

| 变异 | 结果 |
|---|---|
| 轮询间隔变成每帧检查（`external_check_at = now`） | 红（006：1 秒时提前重载） |
| 首次重载后不再检查（`external_check_at = 1e30`） | 红（006：第二次外部修改没有重载） |
| 只重载有修改的文档（`if (!modified) return` 反写） | 红（006：未修改文档不重载 / 脏文档被重载） |
| 摘要不确认、stat 变化即算改变 | 红（006：同内容重写被当成外部修改） |
| 快路径忽略时间戳只比大小 | 红（006：同样大小的外部修改检不出） |
| 保存不检查外部修改 | 红（006：普通保存覆盖了外部版本） |
| 保存成功不刷新身份 | 红（007：Keep Mine 后再次检查仍显示 changed） |
| 冲突时 Save 不打开对话框 | 红（007：`conflict_open` 为 false） |
| `Keep My Edits` 分支误调重新载入 | 红（007：文档变成磁盘版本） |
| `yamd_file_save_copy` 写到原路径 | 红（007：原文件被我的编辑覆盖） |
| 第三个按钮映射成覆盖选择 | 红（007：Save a Copy 场景覆盖了原文件） |
| 重新载入后仍标记已修改 | 红（007：Reload 分支 `modified` 为 1） |
