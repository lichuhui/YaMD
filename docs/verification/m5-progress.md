# M5 文件、工作区与会话：进度与验证

> 对应 docs/06 §6.5.6（17 个红-绿循环）。状态：**循环 1–11 与侧边栏控件完成（文件服务、外部修改、恢复快照与自动保存、标签页、会话、侧边栏控件）**——
> 换行符多数识别、三种编码 × 三种换行的逐字节往返、保存中途终止的原子性、
> 只读目录/磁盘写满的失败处理与临时文件清理、文件身份与 2 秒轮询自动重新载入、
> 保存前冲突检测与三选项对话框、每 10 秒恢复快照与崩溃后启动恢复、可配置定时自动保存、
> 多标签页与关闭未保存标签的三选项询问、标签拖动（含鼠标拖拽与 API 重排）与槽位状态随行、
> 退出时写会话/重启恢复文档列表、活动标签与各视图滚动位置、侧边栏控件（显示隐藏、面板导航与快捷键、
> 宽窗口分栏/窄窗口覆盖、宽度拖动与会话恢复）已落地；
> 文件树、文件列表、大纲与搜索面板的内容、快速打开、命令行与只读模式待做。
> 会话在每次变化后（标签打开/关闭/切换/重排、滚动、窗口位置大小、侧边栏状态）延迟 2 秒由后台写线程原子写盘，退出前等待在途写并同步写最终态；
> 会话容器 v2 保存标签、活动标签、两视图滚动位置、窗口位置/大小/最大化状态与侧边栏可见/宽度比例/当前面板，并兼容 v1 旧会话；启动时窗口按会话几何创建并恢复侧边栏状态。
> 已知未达标/限制：恢复快照与自动保存仍是 UI 线程同步写盘，NFR-PERF-034 的后台线程与 UI 线程 ≤ 2 ms 尚未实现/测量（本轮的会话写线程不改变这两项）；
> 侧边栏控件已完成（默认启动隐藏，菜单/快捷键/Ctrl+Shift+L 显示；四个面板入口与选中状态可用），但面板内容仍是空壳，
> 大纲/文件列表/文件树/搜索的实际条目与交互属于循环 12–15；未命名标签依靠恢复快照而非会话标签列表恢复；
> 窗口位置/大小的真实平台恢复通过 CUI `cui_app_desc.placement`/`cui_app_placement` 接线，本机自动化用例只验证无头状态与序列化。
> 最近更新：2026-12-16（第六十八轮：侧边栏控件、分栏/覆盖与导航，TC-FILE-011c）。

## 已实现（循环 1–5）

| 模块 | 内容 |
|---|---|
| `text_util` | `yamd_text_detect_eol` 统计 CRLF、LF、CR 三种换行，CRLF 算一次而不是 CR+LF；多数者胜出，平局按固定顺序落到 LF（LF 与 CRLF 平局→LF，CR 与 LF 平局→LF）。对混合换行的文件只记录风格，不改写缓冲里的字节，无修改保存仍然逐字节一致 |
| `service/file` | `yamd_file_open`/`open_encoding` 识别 BOM 与编码、剥离 BOM、记录换行风格；`yamd_file_save` 经 `write_temp`→`replace` 两步原子替换，临时文件与目标同目录、写后 fsync/`_commit` 再 `MoveFileEx`/`rename`。**写临时文件失败时调用 `discard` 清理可能留下的半写临时文件**（此前只在 `replace` 失败时清理），只读目录与磁盘写满都不会留下残片；失败路径不改 `doc->modified`，文档保持未保存状态，原文件不变 |
| `service/file` + `doc`（循环 6–7） | `yamd_file_identity`（上次打开/保存时文件的大小、修改时间戳、FNV-1a 内容摘要）记在文档里；`yamd_file_open`/`save` 记录或刷新它。`yamd_file_check_external` 先比较大小与修改时间戳（快路径，没变时不读文件），只有变化才读文件算摘要确认，相同内容的重写不算修改。`yamd_file_save` 在写之前检查身份，外部已改时拒绝并报 `changed on disk`；`yamd_file_save_overwrite` 供用户选择覆盖；`yamd_file_reload` 保留路径、重新读入并夹住光标/选区、清修改标记与撤销历史；`yamd_file_save_copy` 另存副本不动原路径与修改标记；`yamd_file_copy_path` 选 `<文件名> (copy).md` / `(copy 2).md` 第一个空闲名。`yamd_fs` 增加 `stat_file`（Windows `GetFileAttributesExA` 的 FILETIME 100ns、POSIX `st_mtim`/`st_mtimespec`、`memfs` 的递增时钟） |
| `shell`/`app`（循环 6–7） | 外部修改：`yamd_app_frame` 用共享时钟每 2 秒轮询一次（`yamd_clock_now`，测试用夹具时钟推进），文档无未保存修改时自动 `yamd_file_reload` 并把提示写进 `app.message`、状态栏显示（`yamd_shell_frame.status`）；有未保存修改时不自动重载。保存命令在 `yamd_file_save` 之前检查外部修改：无修改时自动重载，有修改时打开模态冲突对话框（`cui_dialog_begin`，三个按钮 `Keep My Edits` / `Reload from Disk` / `Save a Copy`），选择前磁盘不变；Esc/点击外部取消。三种选择分别调用覆盖保存、重新载入磁盘版本、选空闲副本名另存一份（保留原文件与文档修改状态）。`app_apply_conflict_choice` 在按钮帧之后执行并把结果写进状态消息与标题 |
| 测试替身 | `memfs` 新增两种故障：`YAMD_MEMFS_FAULT_ACCESS`（目标只读，`write_temp` 返回 access denied）与 `YAMD_MEMFS_FAULT_PARTIAL`（写出截断的临时文件后返回 no space）；修正 `mem_replace` 成功后临时文件计数未递减、覆盖遗留临时文件时重复计数的记账问题，使 `temp_count()` 真正表示“留下的临时文件数” |
| 端到端终止夹具 | 新增 `tests/fixtures/save_crash.c`（可执行文件 `yamd_save_crash`）：以真实磁盘为底包一层文件系统接口，`temp` 模式写完完整临时文件后、`partial` 模式只写一半后调用 `_exit(77)`，对应“临时文件写完之后、替换之前”的两个注入点；父进程用真实子进程验证原文件完整，再用 `normal` 模式续存覆盖遗留临时文件 |
| `service/recovery`（循环 8–9） | 新增 `src/service/recovery.c`（接口在 `service/file.h`）：每个有未保存修改的文档在 `<配置目录>/recovery/<16位路径哈希>.snap` 一份快照。固定 64 字节小端头 + 原始路径字节 + UTF-8 正文，头里存版本、编码、BOM、换行风格、光标/选区、快照时间与两段长度；写入用同目录临时文件 + `fflush`/落盘 + 原子替换，POSIX 目录 0700、文件 0600。`yamd_recovery_write`/`remove`/`find`/`dir_from_config`/`dir_default`；`find` 给指定路径时只找该路径的快照，启动无参数时扫描目录取最新一份；损坏或非 UTF-8 的快照被跳过。 |
| `settings`/`app`（循环 8–9） | 设置新增 `auto_save_interval`（秒，默认 300，0 关闭；JSONC 整数键）。`yamd_app_frame` 在输入派发之后调用同一套文件定时器：恢复快照在文档首次变脏的同一帧就写一份、之后每 10 秒刷新，保存/重新载入/新建/自动保存成功后删除快照；`yamd_app_start` 先按当前路径或“任意最新”查找恢复快照，命中后以原路径（或未命名）打开为已修改文档、标题带 `(Recovered)`、状态消息提示，用户保存后清除标记与快照。定时自动保存按配置间隔到期调用普通 `yamd_file_save`（外部已改时跳过且不弹冲突对话框、保留修改标记），成功后清除恢复快照并更新标题/状态消息；恢复出来但尚未保存的草稿不自动保存。 |
| `app`/`shell`（循环 10） | 多标签页：`yamd_app_tab` 保存非活动文档及每标签自己的恢复快照/自动保存/外部轮询状态与视图滚动位置，活动文档仍在 `app->doc`（切换时与占位文档交换）；`yamd_app_open` 打开新标签并按路径去重，`yamd_app_select_tab` 切换并恢复各视图滚动（`doc_view` 增加 `invalidate`，修复切换后同地址/同修订号复用旧解析树），关闭保持至少一个未命名标签。标签条由 app 传入的真实标签列表构建（`title##tab<id>` 稳定键区分同名文档），CUI 的点击选择/Ctrl+Tab/Ctrl+Shift+Tab/Ctrl+W 结果回传给 app；`shell_build` 的键过滤器把 Ctrl+W/Ctrl+Tab/Ctrl+PageUp/Down 留给 CUI。标签条启用拖动重排（`no_reorder` 默认关闭），CUI 返回的 `move_from`/`move_to` 与最终选中索引经 shell 请求字段回传；`yamd_app_move_tab` 整槽搬移文档及其恢复/自动保存/外部轮询状态、滚动位置与标签 id，按与 CUI 相同的规则更新活动槽位索引，移动后的选中请求由 app 在重排后应用，活动文档不变时视图不重解析。关闭有未保存修改的标签弹模态询问框（`Save` / `Don't Save` / `Cancel`，Esc 取消），选择前标签与磁盘不变：Save 走普通保存成功后关闭，无路径或保存失败保留标签并提示，Don't Save 关闭并清恢复快照；关闭对话框每帧提交给 CUI 以便关闭后归还焦点并重置模态状态。会话变化按每帧签名检测（标签列表/顺序/活动/滚动/窗口/侧边栏），变化后延迟 2 秒提交 `yamd_session_writer` 后台写线程，退出/显式保存先等在途写再同步写最终态；窗口几何由 CUI `cui_app_placement` 每帧回填到 app，`main` 以会话几何填 `cui_app_desc.placement` 打开窗口，侧边栏状态由 `yamd_app_set_sidebar` 保存。侧边栏控件本身（第六十八轮）由 `yamd_shell_sidebar` 传入 shell 构建：宽窗口 `cui_split` 分栏、窄窗口覆盖，导航点击经 `sidebar_panel_request` 回传，菜单/加速键切换；默认启动隐藏，会话恢复可显示 |
| `service/session`（循环 11/67） | 新增 `src/service/session.c/.h`：配置目录下 `session` 文件（`<config>` 同目录），v2 为 64 字节小端头（`YAMDSES1` + 版本 2/count/active + 窗口位置大小/最大化/是否有位置 + 侧边栏可见/面板/宽度比例）后跟逐标签 32 字节条目（路径长度、渲染滚动 double、源码滚动 float）与路径字节；仍读取 v1 的 24 字节头（窗口默认无效、侧边栏默认可见/0.25/大纲）。原子写（同目录临时文件、flush/落盘/替换、创建父目录、POSIX 0600），缺失/截断/坏魔数/坏版本/越界窗口或侧边栏值/超量标签/非法路径视为无会话并清零结果。新增 `yamd_session_writer` 后台单工作线程（Win32 线程/临界区/条件变量，POSIX pthread）：提交时在调用线程编码快照并替换待写项，工作线程执行原子替换或删除；提供 flush、错误取出与释放。`yamd_app_start(NULL)` 恢复标签/活动/滚动/窗口几何/侧边栏状态并在每标签打开前检查恢复快照；传命令行路径不恢复旧会话。空标签列表也写入窗口与侧边栏状态容器，启动时忽略空标签列表并继续未命名草稿恢复 |

| `shell`/`app` + CUI（第六十八轮） | 侧边栏控件：`yamd_shell_sidebar` 每帧传入 `visible/panel/ratio`（ratio 为指向 `app->sidebar.ratio` 的借用指针），CUI 的 `cui_split` 分隔条直接改写它；`build_sidebar_contents` 用 `cui_box`（id `sidebar`，surface 底）承载 `cui_nav_section` + 四个 `cui_nav_item_ex`（Outline / File list / File tree / Search，同组高亮），点击结果写 `shell->sidebar_panel_request` 由 app 在帧后应用并确保显示。宽窗口（`cui_viewport_size.x >= 900`）用 `sidebar-split` 把侧边栏放左栏、画布放右栏，画布随之收窄；窄窗口用新增的 CUI 覆盖容器 `cui_overlay_begin/end` 盖在画布矩形上（根透明），内部再放 `cui_split` 且启用新增 `first_hit_opaque` 选项：首栏（侧边栏）捕获整块区域点击、空白区不落到画布，空的第二栏透明让栏外点击继续到画布，分隔条在覆盖模式下也能拖动改宽。命令表新增 Outline（Ctrl+Shift+1）、File list（Ctrl+Shift+2）、File tree（Ctrl+Shift+3）、Sidebar（Ctrl+Shift+L，勾选可见）四个 View 菜单项与隐藏的 Search panel 快捷键命令（Ctrl+Shift+F）；`cmd_checked` 增加侧边栏/当前面板勾选状态；app 命令切换可见/面板并保证切面板时显示侧边栏；默认启动侧边栏隐藏。各面板正文仍为空壳（循环 12–15 落地内容）。CUI 第三个本地补丁（前两个为 Win32 剪贴板与 `cui_set_text_input_rect`）新增公开覆盖容器与 `cui_split_opts.first_hit_opaque`，记录在 `third_party/THIRD_PARTY.md` |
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
| TC-FILE-008 | 53 | 通过 | 恢复快照：夹具时钟下文档变脏当帧即写（CRLF 文件的 eol 保留），5 秒后未刷新，跨 10 秒边界刷新为最新 `AB`；真实子进程 `yamd_recovery_crash` 打开文件、插入文字、跑一帧后 `_exit(77)`，原文件仍是旧内容、快照包含编辑；新 app 启动同路径恢复为已修改文档、标题含 `(Recovered)` 与 ` *`、消息含 Recovered、UI 帧渲染恢复内容，Ctrl+S 保存写回文件并删除快照/清除标记；无路径的非命名草稿也能在空启动时恢复（标题 `Untitled (Recovered)`） |
| TC-FILE-009 | 42 | 通过 | 定时自动保存：默认间隔 300 秒；配置 `"auto_save_interval": 4` 时帧 t=0 变脏写恢复快照但文件未动，t=3.9 仍未写，t=4.1 写入文件、清修改标记、消息 Autosaved、标题 ` *` 消失并删除快照；干净两秒后再次编辑重新按完整 4 秒间隔计时；外部把文件改成 `EXTERNAL` 后到期自动保存跳过（文件保持外部版本、文档仍修改、不弹冲突对话框、消息含 changed on disk）；配置间隔 0 时推进 1000 秒也不写文件 |
| TC-FILE-010 | 93 | 通过 | 标签页：打开两文件出现两标签、打开已开路径切回原标签不重复；CUI 真实 Ctrl+Tab/Ctrl+Shift+Tab 经标签条结果切换活动标签，切换后文档与阅读视图解析长度都更新到新文档；同名（不同目录的 `note.md`）两个文档能同时打开、切换并显示各自内容；关闭干净标签立即关闭不再弹窗；修改后 Ctrl+W 弹出关闭询问且选择前标签/磁盘不变；Esc 取消保持标签与编辑；三个按钮经真实 Tab/Enter 选择：Don't Save 关闭标签且原文件不变，Save 写回文件再关闭，关闭最后一个标签得到空白未命名标签 |
| TC-FILE-010b | 62 | 通过 | 标签拖动排序：3 个长文档各自滚到不同偏移；真实 CUI 鼠标按下/移动/松开把首标签 A 拖到末尾 C 的位置，顺序变为 B/C/A、被拖标签成为活动且保持自己的滚动偏移，其余标签切换后内容与滚动各自保持；再把 C 从中间拖到首位，顺序 C/B/A；直接 API 校验非法索引失败、原位移动成功不改顺序、移动活动标签右侧的非活动标签跨过活动标签时活动标签索引右移一位且文档不变；拖拽中槽位文档、元数据与滚动位置随行 |
| TC-FILE-011 | 123 | 通过 | 会话恢复：会话容器路径含空格/中文、滚动值逐位往返、窗口位置/大小/最大化/是否有位置与侧边栏可见/比例/面板往返，活动标签保留；截断、坏版本、坏魔数都被拒绝且结果清零；v1 旧格式（24 字节头）仍可读取且窗口默认无效、侧边栏取默认；三文档用真实阅读视图滚到互不相同的偏移，切回各自恢复位置；退出写 `session`（路径列表、活动中间标签与三个滚动值）；无路径新启动恢复三标签、中间标签活动、内容与滚动值；带命令行路径启动只打开该路径不恢复旧会话；损坏会话文件启动为单个空白未命名文档 |
| TC-FILE-011b | 74 | 通过 | 会话延迟后台写盘与窗口/侧边栏：后台 writer 直接提交写与删除作业；夹具时钟下标签变化在 t=0 标记 dirty 并约到 t=2，t=1 仍无文件；t=1 窗口几何与侧边栏变化把到期时间重置到 t=3.0，t=2.9 仍无文件，t=3.1 到期提交后台写，flush 后读出两标签/活动标签/窗口 x,y,w,h,maximized,has_position/侧边栏 visible,ratio,panel；再改活动标签与侧边栏在 t=5.0 文件仍是旧态、t=5.2 写新态；退出时未到期的最终侧边栏面板变化由 `app_free` 立即写盘；新启动恢复标签、活动标签、窗口几何与侧边栏状态 |
| TC-FILE-011c | 81 | 通过 | 侧边栏控件：默认隐藏；真实快捷键 Ctrl+Shift+L 显示后宽窗口 1200 点为左侧分栏（侧边栏矩形在画布左、画布缩窄、宽度≈比例×窗宽）；真实鼠标点击导航项 File list 切换面板；Ctrl+Shift+3/F/1 依次切到 File tree / Search / Outline；拖动 `sidebar-split` 分隔条右移后 app 的 ratio 增大、侧边栏矩形变宽、画布右移；退出写会话后重启（无命令行路径）恢复文档、标签与侧边栏可见/面板/比例；800 点窄窗口画布保持全宽，侧边栏覆盖在画布矩形高内：导航点击切到 File tree，拖动 `sidebar-overlay-split` 分隔条仍能改宽且画布仍全宽，点击侧边栏底部空白区域光标保持不动（覆盖捕获），点击侧边栏右侧画布光标移动（第二栏透明），隐藏后画布全宽，再执行面板命令可重新显示侧边栏 |

`file` 套件当前 20 例 / 887 断言；全套 218 例 / 13761 断言（`YAMD_TEST_TIMING=0` 口径，0 失败）。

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

## 第六十四轮（M5 循环 8–9）

- **恢复快照容器与目录**：新增 `src/service/recovery.c`（接口在 `service/file.h`）。恢复目录为配置文件目录下的 `recovery/`（`YAMD_CONFIG` 或默认配置路径都能推出，手工找回也在同一目录）。每个文档按“原路径字符串的 FNV 哈希”命名 `.snap`，无路径的未命名草稿用空字符串的哈希。文件是 64 字节小端定长头（魔数 `YAMDREC1`、版本、编码、BOM、换行风格、光标、选区、快照时间、路径长度、正文长度）+ 路径字节 + UTF-8 正文；写入经同目录 `.tmp`、落盘后原子替换，POSIX 权限 0600（目录 0700）。`yamd_recovery_find` 指定路径时只取该路径的快照，`NULL` 时扫描目录取 `saved_at` 最新的一份（未命名草稿/空启动恢复），损坏或非 UTF-8 的快照跳过。
- **调度**：`yamd_app_frame` 在输入派发之后调用 `app_file_timers`，恢复快照与自动保存共用 `yamd_clock_now()` 和同一个到期判断帮助函数。文档首次变脏的当帧立即写快照，之后每 10 秒刷新；保存、重新载入、新建、冲突选覆盖、自动保存成功都会删除快照并清调度。这样按键处理与快照在同一帧完成，强杀不会丢刚输入的内容；最多损失 10 秒内的后续输入（TC-FILE-008 的 5 秒/10 秒边界即验证这一点）。
- **启动恢复**：`yamd_app_start` 加载配置后先查恢复目录：有匹配快照就打开为工作副本，保留原路径/编码/BOM/换行/光标（夹在正文边界内），标为已修改并在标题前加 `(Recovered)`，状态消息提示；用户保存后写回文件、清除标记与快照。未命名草稿也能在空启动时恢复。正常关闭（`yamd_app_free`）时干净文档清掉遗留快照，仍有未保存修改的文档保留快照作为兜底。
- **定时自动保存**：`settings` 增加 `auto_save_interval`（秒，默认 300，0 关闭），从 `config.jsonc` 读取并写回。`app_file_timers` 在文档有修改、有路径且不是未保存的恢复草稿时按间隔调用普通 `yamd_file_save`；成功后清恢复快照、更新标题与状态消息（`Autosaved <name>`）。外部已改时自动保存不覆盖（普通保存自身拒绝覆盖），只记录 `Autosave skipped: the file changed on disk` 并保留修改标记，也不会擅自弹出冲突对话框。间隔 0 完全不运行。
- **测试与隔离**：`TC-FILE-008`（53 断言）覆盖快照格式/CRLF 保留/即时写入与 10 秒刷新、真实子进程 `yamd_recovery_crash` 编辑后被 `_exit(77)` 强杀后原文件不变与新进程恢复并保存、未命名草稿恢复；`TC-FILE-009`（42 断言）覆盖配置间隔、到期写入、重复周期重新计时、清除快照、外部修改跳过、间隔 0 关闭。为不触碰真实用户配置目录，测试框架在每个用例前把 `YAMD_CONFIG` 指向该用例独立临时目录并清理；“恢复”类测试显式设置 `settings_path`；`TC-WYS-018` 清空 `settings_path` 并关闭自动保存，避免周期文件写入混入编辑延迟测量。
- **已知限制**：恢复快照/自动保存写盘目前同步执行在 UI 线程，NFR-PERF-034 的“后台写、UI 线程 ≤ 2 ms”尚未实现和测量；后续接入后台任务队列时再补基准。

验证：MSVC 全量构建 0 警告；`yamd_tests` 213 例 / 13250 断言（共享机浸泡负载下仅 TC-WYS-018 的 P99 时钟判定超预算；`YAMD_TEST_TIMING=0` 下 213 例 / 13241 断言 0 失败）；ASan 与 Clang 均通过 `TC-FILE`（15 例 / 454 断言）；`mutate48.py` 11 条变异全红。

### 第六十四轮变异（TC-FILE-008/009）

| 变异 | 结果 |
|---|---|
| 首次变脏不立即写快照（推迟 10 秒） | 红（008：脏帧后找不到快照） |
| 快照写完把下次刷新推到 1000 秒 | 红（008：跨 10 秒后仍只有旧的 `A`） |
| 快照头里的正文长度只写一半 | 红（008：恢复的文本被截断） |
| 恢复后不标已修改（`modified = 0`） | 红（008：期望 modified 1） |
| 标题不显示 `(Recovered)` | 红（008：标题断言失败） |
| 保存后不删除快照文件 | 红（008：保存后仍能查到快照） |
| 间隔 0 仍运行自动保存 | 红（009：间隔 0 的文件被写入） |
| 自动保存计时器立即到期（首次 `next = now`） | 红（009：3.9 秒时文件已被提前写入） |
| 自动保存成功只清内存标志不删快照文件 | 红（009：快照文件仍在） |
| 自动保存改用无条件覆盖保存 | 红（009：外部版本 `EXTERNAL` 被覆盖） |
| 配置解析忽略 `auto_save_interval`（保持默认 300） | 红（009：读到的间隔不是 4） |


## 第六十五轮（M5 循环 10–11）

- **标签模型**：`yamd_app` 持有固定上限的 `yamd_app_tab` 数组，活动标签的文档仍在 `app->doc`，非活动标签文档放在各自槽位，活动槽位的 `doc` 是空占位；切换时活动槽保存自己的元数据（恢复键/快照与自动保存状态/外部轮询状态/恢复标记/两套视图滚动请求值）并与目标槽交换文档、加载目标状态，然后应用到视图。外部修改轮询、恢复快照与自动保存在每个帧按**全部标签**遍历，活动标签的字段在循环前写入槽、循环后写回，后台标签同样会轮询、写快照和定时自动保存。
- **视图解析的身份**：`yamd_doc_view_sync` 原来只在 `source_revision == doc->revision` 时早退，而标签切换把新文档换到同一个 `app->doc` 地址上，两个刚打开的文件修订号又常常相同，于是会继续显示旧解析。除了在同步里记录文档指针，`doc_view` 增加 `invalidate`：切换/恢复/重置文档前清掉旧文档身份、同步失效位、展开签名与光标跟随记忆，随后的同步必然整篇重解析；`app_apply_tab_scroll` 在同步后设置存档偏移并标记光标“已跟随”，避免存档的滚动位置被“把光标带进视口”的首次逻辑拉回顶部。应用切走的滚动保存读 `requested_scroll` 而不是上一帧的 `scroll_y`，防止切换后还没绘制新标签时把旧偏移写回新标签。
- **关闭询问**：`cui_doc_tabs` 的 `res.close` / 选中结果存入 shell 请求字段，由 `yamd_app_frame` 在 shell 构建后回传给 app；`Ctrl+W`、`Ctrl+Tab`、`Ctrl+Shift+Tab`、`Ctrl+PageUp/Down` 在按键过滤器里放行给 CUI，由标签条报告结果。修改过的标签走 `cui_dialog_begin` 三按钮询问（`Save` / `Don't Save` / `Cancel`），`app_save_tab_for_close` 保存特定标签（活动或后台）并清理其恢复快照，失败或无路径时保留标签并把原因写到状态消息；Discard 直接关闭（关闭动作按标签清理恢复快照），关闭最后一个标签重置为空白未命名标签并绕过旧修订号冲突。关闭对话框**每帧都调用** `cui_dialog_begin`（不再只在 `close_prompt_open` 为真时调用）：CUI 在关闭后的一帧需要看到 `was_open` 变 false 才把焦点还给 opener 并复位模态状态，否则第二次打开时焦点停在上次消失的按钮上，Tab/Enter 会落到 Cancel。
- **会话容器**：`service/session` 用与恢复快照同样的原子写模式把有路径的标签、活动标签、渲染与源码滚动位置写进配置文件同目录的 `session`。读取严格校验魔数、版本、标签数、路径长度与 NUL，任何失败返回 0 并清空结果；滚动值非有限时归零。`app_restore_session` 在启动无路径时先读会话，每个路径先查恢复快照再 `yamd_file_open`，缺失的标签跳过，活动标签映射到保留下来的对应索引，最后把占位文档与活动槽文档交换并应用滚动；所有标签都缺失时保留单个空白未命名标签。带路径启动不读会话（文档要求命令行路径就是本次打开的文件），退出时再把该标签写成新会话；没有路径标签（未命名草稿）的会话写盘会删除旧 `session`，避免挡住未命名草稿的恢复快照路径。
- **测试**：`TC-FILE-010`（93 断言）与 `TC-FILE-011`（101 断言）覆盖上述行为，并用真实 CUI 键盘（Ctrl+W/Ctrl+Tab/Tab/Enter/Esc）驱动标签条与关闭询问；`TC-FILE-010` 另有不同目录同名 `note.md` 的双标签场景；`TC-FILE-011` 同时在容器层验证含空格/中文路径与滚动值往返以及截断/坏版本/坏魔数拒绝。`file` 套件 17 例 / 648 断言。
- **顺带修正**：`TC-FILE-010` 验证关闭对话框重复打开时暴露的 CUI 焦点复位问题，按“每帧调用 `cui_dialog_begin`”修掉；`TC-FILE-011` 的滚动恢复同时验证切换标签与退出重开两条路径，保证 `requested_scroll` 捕获与视图 `invalidate` 两处改动互相覆盖。

验证：MSVC 全量构建 0 警告；`yamd_tests` 全套 215 例 / 13435 断言（`YAMD_TEST_TIMING=0`，0 失败；共享机同时运行 ASan 24 小时浸泡，含时钟判定的完整计数未在安静机器上重测）；ASan 与 Clang 均通过 `TC-FILE`（17 例 / 648 断言，ASan 无泄漏/无越界）；`mutate49.py` 14 条变异全红。

### 第六十五轮变异（TC-FILE-010/011）

| 变异 | 结果 |
|---|---|
| 切换标签不使旧解析失效（删 `yamd_doc_view_invalidate` 调用） | 红（010：解析长度仍停在上一个文档） |
| 打开已存在路径不切回旧标签（改为 break） | 红（010：标签数变 3） |
| 关闭修改标签不弹询问（条件加 `len == 0`） | 红（010：`close_prompt_open` 未置位） |
| Cancel 也关闭标签（条件放过 CANCEL） | 红（010：Esc 取消后标签消失） |
| 关闭询问 Save 不写盘（跳过 `yamd_file_save`） | 红（010：原文件仍为旧内容） |
| 关闭最后一个标签不重置文档（删 free/init） | 红（010：标题/内容仍是旧文档） |
| Don't Save 按钮报告 SAVE（选项映射反了） | 红（010：应丢弃的编辑被写入） |
| 退出不写会话（`app_free` 不调保存） | 红（011：会话文件缺失/旧内容） |
| 活动标签滚动捕获恒 0 | 红（011：切换标签与保存的滚动值不符） |
| 会话保存的活动标签恒为 0 | 红（011：读回 active 与中间标签期望不符） |
| 恢复会话丢弃滚动值（置 0） | 红（011：重开后滚动偏移为 0） |
| 读取容器忽略 active 字段 | 红（011：容器往返与恢复活动标签失败） |
| 读取容器忽略版本号（接受未来版本） | 红（011：坏版本文件被接受） |
| 魔数只比较前 4 字节 | 红（011：第 5 字节被破坏的会话被接受） |


## 第六十六轮（标签拖动排序接线）

- **接线**：`build_tabs` 不再设 `no_reorder = true`，每帧把 CUI `cui_doc_tabs_ex` 返回的 `move_from` / `move_to` 存入 `shell->tab_move_from/to`，并在 `res.changed || res.move_from >= 0 || active != frame->active_tab` 时把返回的最终选中索引存入 `tab_select_request`（拖动前按下的标签可能使最终选中索引与上帧数值相同但已指向新位置，所以数值相同也要回传）。`yamd_app_frame` 先应用 move、再处理选择请求；`yamd_app_move_tab` 对外公开，便于测试与后续命令面板使用。
- **槽位整搬**：和选择交换不同，重排直接搬移 `yamd_app_tab` 槽位：文档、恢复键/快照/自动保存/外部轮询字段、渲染与源码滚动位置、稳定 tab id 一起移动；活动槽位保存的是 `app->doc` 的占位文档与活动元数据，所以活动槽位也随搬移走，活动文档本身不动，旧活动索引按与 CUI 选择一致的规则更新（`from == active` 直接到 `to`；跨过活动槽位的搬移按方向 `--`/`++`）。随后若选择请求指向另一新索引，`yamd_app_select_tab` 照常交换文档并恢复该标签滚动；目标就是活动槽位时无需切换，因此拖动活动标签或按下已活动标签不会触发多余重解析。
- **测试**：新增 `TC-FILE-010b`（62 断言），用 `cui_make_id`（`"tabs"` 作用域下）与 `cui_get_rect` 取真实标签矩形，经 `cui_input_mouse_move`/`cui_input_mouse_button` 走 CUI 的 hover→press→move→release 流程完成两次左右拖动，验证顺序、活动标签、三份文档内容及各标签滚动偏移全部随槽位走；再用直接 API 验证非法索引、原位 no-op、跨活动槽位的索引更新和滚动保持。`file` 套件 18 例 / 710 断言。
- **验证**：MSVC 全量构建 0 警告；全套 216 例 / 13497 断言（`YAMD_TEST_TIMING=0`，0 失败）；ASan 与 Clang 通过 `TC-FILE`（18 例 / 710 断言）；`mutate50.py` 6 条变异全红。

### 第六十六轮变异（TC-FILE-010b）

| 变异 | 结果 |
|---|---|
| 标签条重新禁用重排（`opts.no_reorder = true`） | 红（010b：拖动后顺序与活动标签未变） |
| 不转发 CUI 的 `move_from/move_to`（置 -1） | 红（010b：拖动无效） |
| 帧里只清 move 请求不调用 `yamd_app_move_tab` | 红（010b：顺序不变） |
| 拖活动标签时活动槽位索引不跟随 | 红（010b：活动标签文档/标题错位） |
| 跨过活动槽位的非活动搬移反向调整索引（`++` 改 `--`） | 红（010b：直接 API 后活动索引错误） |
| 搬槽位时清零 `moved.view_scroll` | 红（010b：切回被移动标签滚动偏移丢失） |


## 第六十七轮（会话延迟后台写盘、窗口几何与侧边栏状态）

- **延迟调度**：`yamd_app` 每帧末尾 `app_session_tick` 计算轻量签名（有路径标签的路径/顺序/活动索引/各视图滚动、窗口 valid/x/y/宽/高/最大化/是否有位置、侧边栏 visible/ratio/panel），签名与上次不同则置 dirty 且把到期时间设为 `now + 2.0`（共享可注入时钟），之后每帧只要签名不再变化且在 2 秒内就不写；到期后清零 dirty 并把最新快照编码提交给 `yamd_session_writer`。`yamd_app_start` 的每个成功分支调用 `app_session_mark_clean` 记录基线签名，启动后的打开/关闭/切换/滚动/窗口移动/侧边栏变化都能在下一帧被发现。退出/`YAMD_CMD_EXIT`/`yamd_app_save_session` 先 `flush` 等待在途后台写，再同步写出最终快照，避免旧的在途写覆盖退出态。
- **后台写线程**：`service/session.c` 增加 `yamd_session_writer`（Win32 临界区/条件变量/`CreateThread`，POSIX pthread），提交函数在 UI 线程完成编码后替换待写快照并唤醒；工作线程执行与保存文档相同的同目录临时文件 + flush/落盘 + 原子替换（或删除）。`flush` 等待 pending/writing 清空并返回上次写结果，`take_error` 供 app 帧取走并记录日志，释放先清 pending 并 join。写盘失败不会让 UI 帧阻塞；`submit` 参数非法/内存不足返回 0。CMake 为 `yamd_core` 链接 `Threads::Threads`。
- **会话 v2**：头部扩为 64 字节（版本仍为魔数 `YAMDSES1`、version=2）：窗口 valid/x/y/width/height/maximized/has_position、侧边栏 visible/panel/ratio float bits；读出严格校验范围、有限比例、窗口尺寸上限、侧边栏 0..3 面板等；写入对缺失窗口写 invalid、越界侧边栏归一化。保留 version=1 的 24 字节头读取（v1 无布局字段，窗口默认 invalid、侧边栏默认可见/0.25/大纲）。空标签列表也会写出只含窗口/侧边栏的容器；`app_start(NULL)` 读取后先应用布局再继续未命名草稿恢复，不再删除旧会话文件。
- **窗口与侧边栏接线**：`ui_cui` 新增 `yamd_ui_window_geometry`（真实窗口用当前 CUI app 的 `cui_app_placement`，无头返回 0）；`main` 在创建窗口前把 `yamd_app_window_geometry` 填进 `cui_app_desc.placement`/尺寸，帧回调每帧把当前窗口几何回填 `yamd_app_set_window_geometry`，移动/缩放因此重启 2 秒延迟；`yamd_app_set_sidebar`/`yamd_app_sidebar` 保存可见、宽度比例（钳到 0.05..0.8）与面板。侧边栏控件本身仍属后续工作区循环，本轮只完成状态持久化与恢复。
- **测试**：`TC-FILE-011` 扩到 123 断言（v2 全字段往返、v1 兼容读取）；新增 `TC-FILE-011b`（74 断言）覆盖 2 秒延迟、连续变化重置延迟（直接断言 dirty 与 `session_due_at`）、后台提交与 flush、窗口/侧边栏恢复、退出写最终态，以及 writer 直接写/删除作业。`file` 套件 19 例 / 806 断言。
- **验证**：MSVC 全量构建 0 警告；全套 217 例 / 13593 断言（`YAMD_TEST_TIMING=0`，0 失败）；ASan 与 Clang 通过 `TC-FILE`（19 例 / 806 断言）；`mutate51.py` 8 条变异全红。

### 第六十七轮变异（TC-FILE-011/011b）

| 变异 | 结果 |
|---|---|
| 延迟改为 10 秒（`due_at = now + 10`） | 红（011b：t=3.1 未写出） |
| 新变化不重置延迟（只在未 dirty 时设到期） | 红（011b：窗口/侧边栏变化后 `session_due_at` 仍为 2.0） |
| 到期只清 dirty 不提交后台写 | 红（011b：flush 后仍无会话文件） |
| 编码时把窗口 x 写成 0 | 红（011b：读出窗口 x 不是 120） |
| 编码时把侧边栏面板写成大纲 | 红（011b：读出的面板/恢复状态错误） |
| 恢复会话时跳过窗口几何应用 | 红（011b：重开后窗口几何仍为默认值） |
| 恢复会话时把侧边栏面板重置为大纲 | 红（011b：重开后侧边栏面板不是 Search） |
| v1 旧格式不再读取（版本分支失效） | 红（011：v1 文件被拒绝） |


## 第六十八轮（侧边栏控件）

- **侧边栏视图与构建**：`yamd_shell_sidebar`（visible / panel / ratio 指针）经 `yamd_shell_frame.sidebar` 传入；`shell_build` 开头把可见与面板复制到 shell 供菜单勾选，每帧清空 `sidebar_panel_request`。`build_sidebar_contents` 用 `cui_box`（填充、`CUI_COLOR_SURFACE` 底、内边距 12、裁剪）承载 `cui_nav_section("Panels")` 与四个 `cui_nav_item_ex`（Outline / File list / File tree / Search，`group="sidebar"`、当前面板 `selected`），点击写入 `sidebar_panel_request`；分隔线下显示当前面板标题。面板正文留给循环 12–15，本一轮不伪造条目。
- **宽窗口分栏与窄窗口覆盖**：`cui_viewport_size` 宽度 >= 900 时用 `cui_split_begin("sidebar-split", ratio, min_first=160, min_second=320)` 包住侧边栏（第一栏）与画布（第二栏），分隔条拖动直接写 `app->sidebar.ratio`；< 900 时画布保持全宽，画布构建后（右键菜单锚点之后）用 CUI 新公开的 `cui_overlay_begin("sidebar-overlay", 画布矩形, transparent=true)` 覆盖，内部放 `cui_split_begin("sidebar-overlay-split", ratio, first_hit_opaque=true)`：首栏捕获侧边栏矩形内包括空白处的点击，第二栏留空且透明，栏外点击仍落到画布，分隔条在覆盖模式同样可拖动改宽。矩形取上一帧画布矩形（`cui_get_rect`），恢复后首帧暂时退化为整窗，次帧即对齐。
- **CUI 第三个本地补丁**：`cui_overlay_begin/end` 用内部 `cui__absolute` 建立绝对定位容器，设置 `OVERLAY | CLIP`，可设不透明命中或透明；`cui_split_opts.first_hit_opaque` 让第一栏节点带 `HIT_OPAQUE`。两者都不改变既有控件默认行为，记录在 `third_party/THIRD_PARTY.md`。
- **命令与加速键**：命令表新增 View 菜单 Outline / File list / File tree / Sidebar 四项（组 1，Sidebar 勾选可见、面板项勾选当前面板且仅当侧边栏可见），以及不进菜单的 Search panel（Ctrl+Shift+F）命令；`k_shortcuts` 增加 Ctrl+Shift+L/1/2/3/F，故这些键从画布捕获前就留给 CUI 的快捷键状态。app 命令切换可见/面板；面板命令与导航点击都确保侧边栏显示；启动默认隐藏（与 Typora 一致），会话恢复仍按保存值显示。
- **测试**：新增 `TC-FILE-011c`（81 断言），真实快捷键显示、真实鼠标点击导航、真实分隔条拖动（宽/窄各一次）、会话退出写入与无路径重启恢复、窄窗口空白点击被覆盖拦截而栏外点击仍到画布、隐藏后命令重新显示；`TC-WYS-017` 菜单遍历更新为 29 项并对新命令直接效果加断言。`file` 套件 20 例 / 887 断言。
- **验证**：MSVC 全量构建 0 警告；全套 218 例 / 13761 断言（`YAMD_TEST_TIMING=0`，0 失败）；ASan 与 Clang 通过 `TC-FILE`（20 例 / 887 断言）；`mutate52.py` 12 条变异全红。

### 第六十八轮变异（TC-FILE-011c）

| 变异 | 结果 |
|---|---|
| 可见侧边栏从不构建（`show_sidebar = 0`） | 红（011c：显示后无侧边栏/画布未收窄） |
| 导航点击不回传面板（请求置 -1） | 红（011c：点 File list 后仍为 Outline） |
| 切换命令永不显示侧边栏（置 0） | 红（011c：Ctrl+Shift+L 后 visible 仍 0） |
| 面板命令不把侧边栏显示（删 `visible = 1`） | 红（011c：隐藏后选 Outline 仍不可见） |
| Ctrl+Shift+F 映射到文件列表 | 红（011c：Search 断言失败） |
| 分隔条写本地副本而不是 app 的 ratio | 红（011c：拖动后 app.sidebar.ratio 未变） |
| 窄窗口阈值失效（始终走分栏） | 红（011c：窄窗口画布收窄/侧边栏不在覆盖位置） |
| 覆盖根不透明（挡住栏外点击） | 红（011c：栏外点击画布光标未动） |
| 覆盖首栏不透明选项关闭 | 红（011c：点侧边栏空白处光标被画布移动） |
| CUI split 忽略 `first_hit_opaque` | 红（011c：同上，空白点击穿透） |
| 会话快照总写默认比例 0.25 | 红（011c：退出会话里的比例与拖动结果不符） |
| 会话快照丢弃可见标志 | 红（011c：重启后侧边栏未恢复显示） |
