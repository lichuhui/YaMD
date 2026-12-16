# M5 文件、工作区与会话：进度与验证

> 对应 docs/06 §6.5.6（17 个红-绿循环）。状态：**循环 1–17 的功能循环全部落地，AC-M5-1 至 AC-M5-4 验收项均有自动化与基准证据（AC-M5-2 网络断开为注入模拟），并补齐打开/另存为图形文件对话框与重新打开已关闭标签（文件服务、外部修改、恢复快照与自动保存、标签页、会话、侧边栏控件、工作区树与筛选、大纲、搜索面板、快速打开、命令行启动、只读模式、Open/Save As 文件选择器、Ctrl+Shift+T 重开）**——
> 换行符多数识别、三种编码 × 三种换行的逐字节往返、保存中途终止的原子性、
> 只读目录/磁盘写满的失败处理与临时文件清理、文件身份与 2 秒轮询自动重新载入、
> 保存前冲突检测与三选项对话框、每 10 秒恢复快照与崩溃后启动恢复、可配置定时自动保存、
> 多标签页与关闭未保存标签的三选项询问、标签拖动（含鼠标拖拽与 API 重排）与槽位状态随行、
> 退出时写会话/重启恢复文档列表、活动标签与各视图滚动位置、侧边栏控件（显示隐藏、面板导航与快捷键、
> 宽窗口分栏/窄窗口覆盖、宽度拖动与会话恢复）已落地；
> 文件树/文件列表、大纲与搜索面板的实际内容与交互已落地；快速打开（Ctrl+P 模糊匹配）、
> 命令行参数（存在/不存在路径、`--new`、`--reopen-file`）与只读模式（只读文件自动进入、Ctrl+Alt+R 切换、修改命令与输入拦截）已落地。
> 会话在每次变化后（标签打开/关闭/切换/重排、滚动、窗口位置大小、侧边栏状态）延迟 2 秒由后台写线程原子写盘，退出前等待在途写并同步写最终态；
> 会话容器 v2 保存标签、活动标签、两视图滚动位置、窗口位置/大小/最大化状态与侧边栏可见/宽度比例/当前面板，并兼容 v1 旧会话；启动时窗口按会话几何创建并恢复侧边栏状态。
> 恢复快照已由后台写线程落盘（NFR-PERF-034）：帧内只序列化（1 MB D-M 中位 0.248 ms，提交 0.010 ms），后台线程执行临时文件+落盘+替换（中位 5.51 ms，≤ 50 ms 预算），保存/重载/关闭清理会先等在途快照再删除；大文档（≥64 KiB）手动保存走后台写线程（NFR-PERF-033：10 MB 文档 UI 中位 7.64 ms ≤16.7、总耗时中位 38.82 ms ≤300）；小文档保存、另存为、定时自动保存与冲突“保留我的编辑”仍为 UI 线程同步写盘；
> 四个面板内容已落地：文件树/文件列表按自然/名称/修改时间/创建时间排序、隐藏/全部文件/通配符过滤、2 秒重扫保持展开；
> 大纲从解析树提取标题层级、点击移动光标并把标题滚到视口顶部（源码模式同步滚动行）；大纲默认可折叠（带子标题的行有折叠按钮，隐藏更深层标题，折叠状态按标题身份（级别+文字+出现序）跨重建保留、插入/删除其他标题不错位、切换标签重置），`Flat` 开关切换为无缩进的扁平列表并保留折叠状态且随会话保存/恢复；拖动大纲标题到另一项的上半/下半部会剪切该标题整节源码并插到目标之前/目标小节之后（顶格小节移动在块边界保留空行分隔与文档原尾换行，嵌套在引用/列表内的标题按整行连同容器标记剪切粘贴，单次可撤销编辑，光标落在移后标题，只读文档拒绝）；搜索面板跨文件字面搜索（区分大小写/全词/截断 500 条）、点击结果打开文件并定位匹配。
> 文件树操作（FR-FILE-012）已落地：新建文件/文件夹、重命名、复制（文件与文件夹递归）、移到废纸篓（YaMD 配置目录下的 trash，支持撤销移回）、复制路径、在文件管理器中显示、在新窗口打开、撤销最后一次可逆操作；
> 已知未做：搜索正则（FR-FIND-003 的 M8 部分）；
> 打开（Ctrl+O）与另存为（Ctrl+Shift+S）已接入 CUI 文件选择器：选择结果打开新标签或写到新路径并更新文档路径/标题/保存状态，原文件不变；Open 的 `All files` 复选可列出非 Markdown 文件，Save As 覆盖已有目标需切到 `Replace` 二次确认（Esc 取消不写）；重新打开已关闭标签（Ctrl+Shift+T）按后进先出重开；新建窗口（Ctrl+Shift+N / `--new-window`）启动独立进程（同一可执行文件带 `--new-window`），新窗口为全新未命名文档且不读不写共享会话文件；新建（Ctrl+N）与新建标签页（Ctrl+Alt+T / macOS Cmd+T）在现有标签旁开未命名标签，不丢弃当前文档；
> 目录扫描、搜索、快速打开索引与大纲重建都已移到后台任务队列（`service/task` 单工作线程、协作取消与过期结果丢弃）：工作区扫描结果在工作线程完成后由帧内轮询合并，搜索/快速打开索引在 shell 自己的任务队列上运行，大纲重建在独立的大纲队列上运行（帧内只快照文本并按标签 id + 修订号提交；后台对快照解析自己的语法树、只对标题解析行内并收集标题；一次只保留一个任务，采用新结果后才提交最新修订；切标签取消旧任务；源码模式下大纲面板不再触发 UI 线程同步视图），请求变化会取消旧任务并丢弃其结果；未命名标签依靠恢复快照而非会话标签列表恢复；
> AC-M5-2 故障矩阵五项全部有自动化覆盖（保存中途终止 TC-FILE-003、磁盘写满 TC-FILE-005、目录只读 TC-FILE-004、文件被独占锁定 TC-FILE-025（Windows 真实共享锁）、网络磁盘断开 TC-FILE-025（替换阶段注入 I/O 失败模拟）），任一情况原文件完整且无临时残留；AC-M5-4 的 NFR-STAB-010/011/012 已映射到 TC-FILE-008/024、TC-FILE-006/007、TC-FILE-001/002/026；AC-M5-3：NFR-PERF-033 大文档保存 UI 中位 7.64 ms / 总耗时中位 38.82 ms、NFR-PERF-034 恢复快照后台写 1 MB UI 0.248 ms / 后台 5.51 ms、NFR-PERF-035/036 由 TC-FILE-006/001/002/026 覆盖；
> 窗口位置/大小的真实平台恢复通过 CUI `cui_app_desc.placement`/`cui_app_placement` 接线，本机自动化用例只验证无头状态与序列化。
> 最近更新：2026-12-16（第八十一轮：修复大纲折叠/重排全部已知限制、Flat 随会话持久化、浸泡状态文件分批续跑，TC-FILE-030/011/011b）。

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
| `service/workspace`（循环 12–13） | 新增 `src/service/workspace.c/.h`：从文档路径推导文件夹（裸文件名退化为 `.`）；递归扫描为预序扁平数组（`name/rel/path`、`is_dir`、`depth`、`subtree_end`、`size/modified/created`、`expanded`），每层文件夹优先，自然顺序（内嵌数字按数值比较）、名称（大小写不敏感）、修改时间/创建时间（新到旧）四种排序；隐藏文件默认跳过（点文件或 Windows 隐藏属性），默认只列 Markdown 扩展名（`.md/.markdown/.mdown/.mkd/.qmd`，大小写不敏感），通配符 `*?` 过滤文件名，空目录（过滤后没有可见文件）剪枝，深度上限 16、条目上限 4000。展开状态存在 `expanded` 相对路径列表里，`set_root` 换文件夹时清空、`refresh` 重扫保留。`yamd_workspace_walk_markdown` 按名称顺序遍历可见 Markdown 文件（隐藏跳过，最多 10000 个，访问回调返回 0 可提前停止），供搜索与后续快速打开复用 |
| `service/search`（搜索面板） | 新增 `src/service/search.c/.h`：在文件夹下对 Markdown 文件做字节级字面搜索，ASCII 大小写折叠由 `case_sensitive` 控制，`whole_word` 要求匹配两侧不是 ASCII 字母数字或下划线；结果按文件分组（`path/rel/count/matches`），每个匹配记录 1 起始行号、文件内字节偏移（供跳转）与修剪/截断到 160 字节（UTF-8 边界）的行文本；总匹配上限 500 并置 `truncated`；文件读取失败或无权限跳过，不产生半截结果。当前同步执行（后台任务队列属 M8） |
| `shell`/`app` 面板内容（循环 12–15） | 大纲：shell 缓存 `yamd_outline_cache`（键为标签页 id、文档 revision、视图解析树指针），从当前解析树递归收集标题（引用/列表/脚注内的标题也收集），用模型原子拼接解码后的可见标题文字并去掉标记，`cui_nav_item_ex` 按标题级别左缩进；当前章节按光标位置高亮；点击经 `outline_jump_pending` 交 app 移动光标并把块顶滚到视口顶部（源码模式滚到对应行）；视图在源码模式下且大纲面板可见时也同步解析。文件列表/文件树：CUI select 选排序、输入框输入过滤器、Hidden/All files 复选（改动即重扫工作区），滚动列表用 `cui_tree_begin/end` 渲染可展开树或顶层平铺文件；点击叶子写 `file_open_pending` 交 app 打开/切换标签，文件夹展开状态写回 workspace。搜索面板：`cui_search_ex` 输入、Case sensitive/Whole word 复选、结果摘要与分组列表（`cui_list_item_ex`），点击结果携带偏移交 app 打开文件并定位。app：每帧把活动文档路径对应文件夹同步进 `yamd_workspace`（在当前根内打开的子文件夹文件不换根，外部文件才加载其文件夹），文件/树面板可见时首帧扫描并每 2 秒重扫（共享可注入时钟），而后处理文件打开/大纲跳转/搜索结果跳转；新开标签的首次滚动在下一帧补做。`doc_view`/`editor_view` 增加按源码偏移滚动定位；`outline` 跳转与搜索跳转共用光标+滚动路径 |
| `shell`/`app` + 服务（第七十轮，循环 15–17） | 快速打开：`workspace` 新增模糊评分（大小写不敏感子序列、连续/前部/基名加权、越短越好，空查询匹配全部）；`shell` 新增快速打开模态 `cui_dialog_begin("Quick Open")`，打开时按当前工作区根 `walk_markdown` 建索引（最多 10000 项），输入框过滤按分数稳定排序并最多保留 100 个候选，支持上下键循环选择、回车提交、Esc 关闭、点击命中（`cui_list_item_ex`，显示文本折叠 `##`）；选定路径经既有 `file_open_pending` 交 app 打开/切标签。命令行：`cli` 新增 `--new`（跳过会话与恢复，启动空白未命名文档）与 `--reopen-file <path>`（跳过恢复快照从磁盘重开；与路径组合校验，错误报 BAD_ARG）；`main` 映射到 `yamd_app_start_mode`（DEFAULT/NEW/REOPEN）；缺失路径启动为新文档（保留路径、清空状态提示、不写盘直到保存）；`yamd_app_open` 去重比较对分隔符与 Windows 大小写归一（`app_same_path`）。只读：`doc` 新增 `file_readonly`/`readonly_user` 与 `yamd_doc_readonly`；`service/file` 新增 `yamd_file_path_readonly`（Windows 只读属性 / POSIX 写位全无），打开与重载写入文件只读标志（重载先读属性再替换路径，修复 ASan 发现的释放后使用）；`cmd` 新增 `Quick open...`（Ctrl+P）、`Read only mode`（Ctrl+Alt+R，勾选）与 `yamd_cmd_modifies`；菜单禁用、命令层、键盘输入/文本/任务复选框统一拦截修改，保留导航、选区与复制；只读文件上 Ctrl+Alt+R 拒绝离开只读；手动只读可切换；`yamd_shell_command_enabled` 公开菜单可用判定 |
| `shell`/`app`/`session` 大纲限制修复与浸泡分批（第八十一轮） | 大纲限制清零：① 折叠状态改为按标题身份键（`outline_heading_key` 以级别+标题文字哈希并加同键出现序号，`outline_prepare_items` 计算），shell 保存键列表而非按下标标志；切标签清空、新游标缓存采用时 `outline_collapse_prune` 修剪已消失标题的键。② `outline_prepare_items` 把每个标题 `start` 归到所在行行首（含向下容器标记），嵌套标题拖动携带 `> ` 等标记；`outline_move_top_level` 区分顶层/嵌套，顶层移动由 app 在四段拼接时保证段间空行分隔并按原文尾部换行数规范文件尾，嵌套移动保持原始逐行剪切粘贴，跨顶层/嵌套目标拒绝落点。③ `Flat` 写入会话 v2 头部 offset60 保留字段（`yamd_session_sidebar.outline_flat`，读校验 0/1，旧 v1/v2 文件默认 0），app 在会话构建/签名/恢复中接入并在每帧把 shell 复选框同步回 sidebar 状态触发延迟写。④ 浸泡工具新增 `--state FILE [--target N]`：状态文件原子记录基础种子、下一块序号、累计耗时与累计统计，每次调用按 `--seconds` 跑一批、继续全局块号与种子链、达到累计目标即完成，关机后重跑同一命令续跑，失败块不写入状态可原样重放。`mutate64.py` 按新实现更新后 10 条仍全红，新增 `mutate65.py` 7 条全红 |
| `shell`/`app` 大纲折叠/扁平与拖动重排（第八十轮） | `shell` 大纲条目新增 `start`（标题块起始偏移，供整节源码移动）；`build_outline_panel` 重写为带控制行的面板：顶部 `Flat` 复选切换扁平/可折叠视图（扁平模式全部标题显示、无缩进、无折叠按钮，保留折叠标志）；可折叠模式按标题层级渲染（`has_children` 由下一项层级判定，行首折叠按钮 `▾`/`▸` 用 `cui_button_ex` 配 `###fold<i>` 隐藏键保持唯一 id，无子标题行用等宽占位保持缩进对齐），折叠后隐藏所有更深层级直到同级/更浅标题，`outline_visible` 记录可见行数，折叠标志按标题索引存动态数组并在重建后保留、切标签时清零与重置拖动状态。拖动重排由 `outline_handle_drag` 在帧内用 `cui_mouse_pos`/`cui_mouse_down`/`cui_mouse_clicked` 与上一帧导航项矩形做命中测试：按在标题行导航项上超过 4 px 进入拖动，释放时落点在目标行上半为“之前目标标题”、下半为“之后目标小节”，计算源小节 [start, 下一同级或更浅标题 start 或文末) 与插入点 `p`，若落点在源内或边界无变化则忽略；`outline_move_*` 请求交 app。拖动期间抑制行点击跳转；只读文档不开始拖动。`app` 新增 `app_apply_outline_move`：校验范围、以一次 `yamd_doc_replace` 合并“中间 + 被移小节”（前移）或“被移小节 + 中间”（后移），保留单步撤销；成功后刷新标题、把光标放在移后标题起点并滚动定位；只读时直接拒绝（含直接注入请求）。新增 `TC-FILE-030` |
| `shell` 大纲后台重建（第七十九轮） | 大纲重建移出 UI 线程：`shell` 新增第三条任务队列 `outline_tasks` 与 `outline_job`（与搜索/快速打开分开，避免每次编辑触发的重建排在长搜索后或挡住搜索）。`ensure_outline` 命中缓存（标签 id + 修订号）直接复用；未命中时若同标签已有在途任务则等待（不堆叠新解析），切标签则取消旧任务；随后在帧内取文本快照并提交 `shell_outline_work`，提交失败/无线程时回退同步解析。worker 用 `outline_build` 对快照 `yamd_md_parse`（`typora` 选项 + `defer_inlines=1`，只对标题调用 `yamd_model_block` 取可见文字），把结果缓存挂回 job；`shell_tasks_poll` 对当前 `outline_job` 的结果经 `outline_cache_move` 换入并更新 `outline_count`（旧任务/取消任务只释放），`yamd_shell_wait_idle`/`shell_tasks_shutdown` 覆盖两条 shell 队列。等待首次结果时面板显示 `Building outline...`；缓存不再依赖视图解析树，`yamd_shell_build` 去掉为大纲强制同步阅读视图的 `need_outline` 分支（源码模式编辑不再触发 UI 线程整篇解析）。新增 `TC-FILE-029` 并把 `TC-FILE-013` 改为显式等待后台结果 |
| `service/task` + `workspace`/`search` + `shell`/`app`（第七十八轮） | 后台任务队列（docs/04 §4.5.2）：新增 `service/task` 单工作线程 FIFO 队列（submit/poll/wait_idle/free，Win32 条件变量与 POSIX pthread，完成队列由 UI 线程轮询）；`workspace` 新增 `refresh_interruptible`（协作取消检查在每个目录与条目循环）、`clone_settings`（复制 root/排序/显示开关/过滤/展开路径）与 `adopt`（把工作线程扫描结果并入主工作区并按当前展开列表重新同步 expanded 标志）；`search` 新增 `search_run_interruptible`（按文件/按行检查取消，取消返回 0）。`app` 持有自己的任务队列：`app_workspace_tick` 改为提交后台扫描（文件/树面板可见时首次及每 2 秒、`workspace_rescan_request` 排序/过滤/显示开关变化、文件操作后），每帧 `app_workspace_poll` 取回结果——根已变化/被取消的结果直接丢弃，与当前根一致才 adopt；`yamd_app_flush_tasks` 等待并应用。`shell` 持有第二个任务队列：搜索面板在查询/选项/根变化时提交后台搜索（旧任务标取消并在到达时丢弃，面板显示 `Searching...`），快速打开在打开/根变化时后台构建索引（旧索引释放，加载中显示 `Scanning files...`），`shell_tasks_poll` 在每帧 `yamd_shell_build` 开头应用结果；`yamd_shell_wait_idle` 只等待不应用（结果由下一帧 poll 落地）。`app_free`/`shell_free` 取消并回收任务与上下文。新增 `TC-FILE-028` 并把工作区/搜索/快速打开用例改为显式等待后台结果（`file_settle`） |
| `service/file` 保存写线程 + `app` + `main`（第七十七轮） | 大文档后台保存（NFR-PERF-033）：`service/file` 新增 `yamd_file_prepare_payload`（编码负载到内存）、`yamd_file_apply_save_result`（记录身份并按需清 modified）与 `yamd_save_writer` 单工作线程队列（`submit` 转移负载所有权、worker 调 `write_atomic` 临时文件+落盘+替换并计算 FNV 摘要与 stat、`poll` 非阻塞取结果、`flush` 等待队列清空、`free`）；阈值 `YAMD_BG_SAVE_MIN_BYTES`（64 KiB）。`app` 新增 `save_writer`/`save_pending`/`save_last_ok` 与 `yamd_app_flush_save_writes`：SAVE 命令先照旧做外部修改检查与冲突处理，文档 ≥64 KiB 时只编码并提交、返回 1 并写 `Saving <name>`；每帧 `app_save_poll` 取回结果，若目标标签仍在且路径与 revision 未变则清 `modified`、移除恢复快照并刷新标题，若保存期间有新编辑则只更新文件身份、保持 `modified`；失败写错误消息并保持未保存；`app_free` 先 flush 后台保存再清理；`main` 每帧同步窗口标题（异步完成也能去掉 `*`）；小文档保持同步保存，线程创建失败回退同步写。新增 `yamd_save_bench` |
| `tests/suite_file` 故障矩阵与无损往返（第七十六轮） | AC-M5-2 补齐两项：`TC-FILE-025` 在真实临时目录上注入“替换阶段 I/O 失败”的文件系统包装（模拟网络共享在写完临时文件后断开）与 Windows 真实独占锁（`CreateFileA` 共享模式 0 锁住目标文件）：两种失败下保存均报错（`cannot replace ... I/O error` / `access denied`）、原文件内容不变、不残留 `.yamd-tmp` 临时文件、文档保持 modified 与标题 ` *`，故障解除后同一文档保存成功；`TC-FILE-026` 验证 NFR-STAB-012 单处编辑无损往返：UTF-8+BOM+CRLF 文档在中文段落处插入一个字节并保存后 BOM、CRLF、其余正文逐字节不变；GB18030+LF 文档同样验证编码与非编辑字节保持；覆盖 `decode`/BOM/编码路径上的偏移与截断变异 |
| `service/file` 恢复写线程 + `app`（第七十五轮） | 恢复快照后台写（NFR-PERF-034）：`service/file` 新增 `yamd_recovery_file_path`、`yamd_recovery_serialize`（帧内只构建头部+路径+正文的单个缓冲区）与 `yamd_recovery_writer`（单工作线程队列：提交转移缓冲区所有权、worker 建目录并原子写临时文件/落盘/替换；`flush` 等待队列清空；`remove` 先 flush 再删除；`take_error` 取出后台错误；Win32 条件变量/POSIX pthread，线程创建失败回退同步写）。`app` 新增 `recovery_writer` 字段与 `yamd_app_flush_recovery_writes`：恢复定时器改为序列化+提交，`app_free` 先 flush 再清理未修改快照并在末尾释放线程，所有保存/重载/关闭/另存为的快照删除统一走 `app_snapshot_remove`（有 writer 时经其排队删除，避免迟到写复活已删除快照）；`tests/fixtures/recovery_crash.c` 在 `_exit(77)` 前 flush 后台快照。新增基准 `yamd_recovery_bench` |
| CUI 文件选择器补丁 + `shell`/`app`/`cmd`（第七十四轮） | CUI 第四处本地补丁：`cui_file_picker_opts` 新增 `all_files_toggle`（Open 页脚显示 `All files` 复选，勾选时丢弃 filter，重新列出全部文件）与 `confirm_overwrite`（保存目标已存在时首次点击/回车只把按钮改为 `Replace` 并显示 `File exists`，再次确认才写出；目标改名会解除已确认状态），两者默认关闭不影响其他调用；Open 选择器启用 `all_files_toggle`、Save As 启用 `confirm_overwrite`。`cmd` 新建命令语义修正：`New`（补 `Ctrl+N` 与菜单标注）与新增 `New tab`（`Ctrl+Alt+T`，macOS `Cmd+T`）都经 `yamd_app_open(app, NULL)` 在现有标签旁开未命名标签，不再覆盖活动文档内容；`YAMD_CMD_NEW` 不属修改类命令，只读模式下仍可用 |
| `service/fileops` + `service/process` + `shell`/`app`（第七十三轮） | 文件树操作（FR-FILE-012）：新增 `service/fileops`（`new_file`/`new_folder`/`rename`/`move`/`duplicate`/`remove`/`trash`/`trash_dir_from_config`；名称校验拒绝空、`.`/`..`、分隔符、控制字符与 Windows 非法字符；不覆盖已有项；文件夹递归复制/删除深度上限 16、条目上限 4000；副本命名 `<stem> (copy).md`/`(copy 2)`，文件夹 `<name> (copy)`；废纸篓移到配置目录下 `trash/`，重名用 `name.2`/`name.3`）。`service/process` 扩展 `--new-window <path>` 与 `reveal`（Windows Explorer `/select`、macOS `open -R`、Linux `xdg-open` 目录）；CLI 允许 `--new-window` 带一个文件，`YAMD_START_WINDOW` 打开该文件且不读写会话。`shell` 文件面板新增 `New file`/`New folder` 按钮与 `Actions` 菜单（Rename.../Duplicate/Move to Trash/Copy path/Reveal in file manager/Open in new window/Undo last file operation）及名称输入模态（Esc 取消、Enter/按钮提交、空名称禁用确认），点击树/列表节点记录选中项，请求经 `fs_request_*` 交 app。`app` 新增 `yamd_app_fs_operation`/`yamd_app_fs_undo`/`yamd_app_open_in_new_window`/`yamd_app_reveal_in_file_manager` 与启动器注入 setter；可逆操作记录到 `fs_undo`（新建/复制→删除、重命名→改回、移入废纸篓→移回），重命名同步更新已打开文档路径/恢复键/标题，操作后刷新工作区并更新选中项；Copy path 写剪贴板 |
| `service/process` + `shell`/`app` + CLI（第七十二轮） | 新建窗口（FR-FILE-016）：`service/process` 新增 `yamd_process_spawn_window`（Windows `GetModuleFileNameA` + `CreateProcessA` 启动自身带 `--new-window`，POSIX `fork`+`execl` 自身路径来自 `/proc/self/exe` 或 `_NSGetExecutablePath`）；CLI 新增 `--new-window`（不与文件、`--new`、`--reopen-file` 组合，`--new-window` 单独有效）；`app` 新增启动模式 `YAMD_START_WINDOW`（全新未命名文档、清空 `session_path` 使该进程不读不写共享会话文件，恢复快照保持独立）；命令表新增 `New window`（Ctrl+Shift+N，File 菜单，只读模式仍可用），app 命令通过可替换的启动器（`yamd_app_set_window_spawner`）调用平台启动，失败时写状态消息并返回 0，成功写 `Opened a new window`；`main` 映射 `--new-window` 到 `YAMD_START_WINDOW` |
| `service/file` + `shell`/`app`（第七十一轮） | 打开与另存为：`service/file` 新增 `yamd_file_save_as`（按当前编码/BOM/换行构建负载并原子写入目标，成功后复制路径到文档、记录文件身份、清修改标记与只读标志）；`shell` 接入 `cui_file_picker`：`Open...` 以当前文档目录（或无路径时工作区根/`.`）为起始目录、Markdown 扩展名过滤，选择结果经 `file_open_pending` 交 app 打开/切标签；`Save As...` 以当前文件名/`Untitled.md` 为默认名，选择结果经 `save_as_pending` 交 `yamd_app_save_as`（成功后清理原恢复快照、清 `recovered`/自动保存状态、刷新标题）；三个文件选择器（含既有缓存目录选择器）改为每帧调用 `cui_file_picker`，让 CUI 在关闭帧复位模态状态与焦点（重复打开后 Esc 才正常关闭）。重新打开已关闭标签：`yamd_app` 维护最多 16 条关闭标签路径栈，关闭任意标签（含关闭最后一个标签重置为未命名、丢弃修改后关闭）前入栈；`Reopen closed tab`（Ctrl+Shift+T）弹出最新路径并经 `yamd_app_open` 重开，失败时放回；`Open...`/`Save As...`/`Reopen closed tab` 从 LATER 启用并加入 Ctrl+O/Ctrl+Shift+S/Ctrl+Shift+T；Save As 归入修改类命令，只读模式禁用 |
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
| TC-FILE-011 | 125 | 通过 | 会话恢复：会话容器路径含空格/中文、滚动值逐位往返、窗口位置/大小/最大化/是否有位置与侧边栏可见/比例/面板往返，活动标签保留；截断、坏版本、坏魔数都被拒绝且结果清零；v1 旧格式（24 字节头）仍可读取且窗口默认无效、侧边栏取默认；三文档用真实阅读视图滚到互不相同的偏移，切回各自恢复位置；退出写 `session`（路径列表、活动中间标签与三个滚动值）；无路径新启动恢复三标签、中间标签活动、内容与滚动值；带命令行路径启动只打开该路径不恢复旧会话；损坏会话文件启动为单个空白未命名文档 |
| TC-FILE-011b | 79 | 通过 | 会话延迟后台写盘与窗口/侧边栏：后台 writer 直接提交写与删除作业；夹具时钟下标签变化在 t=0 标记 dirty 并约到 t=2，t=1 仍无文件；t=1 窗口几何与侧边栏变化把到期时间重置到 t=3.0，t=2.9 仍无文件，t=3.1 到期提交后台写，flush 后读出两标签/活动标签/窗口 x,y,w,h,maximized,has_position/侧边栏 visible,ratio,panel；再改活动标签与侧边栏在 t=5.0 文件仍是旧态、t=5.2 写新态；退出时未到期的最终侧边栏面板变化由 `app_free` 立即写盘；新启动恢复标签、活动标签、窗口几何与侧边栏状态 |
| TC-FILE-011c | 81 | 通过 | 侧边栏控件：默认隐藏；真实快捷键 Ctrl+Shift+L 显示后宽窗口 1200 点为左侧分栏（侧边栏矩形在画布左、画布缩窄、宽度≈比例×窗宽）；真实鼠标点击导航项 File list 切换面板；Ctrl+Shift+3/F/1 依次切到 File tree / Search / Outline；拖动 `sidebar-split` 分隔条右移后 app 的 ratio 增大、侧边栏矩形变宽、画布右移；退出写会话后重启（无命令行路径）恢复文档、标签与侧边栏可见/面板/比例；800 点窄窗口画布保持全宽，侧边栏覆盖在画布矩形高内：导航点击切到 File tree，拖动 `sidebar-overlay-split` 分隔条仍能改宽且画布仍全宽，点击侧边栏底部空白区域光标保持不动（覆盖捕获），点击侧边栏右侧画布光标移动（第二栏透明），隐藏后画布全宽，再执行面板命令可重新显示侧边栏 |
| TC-FILE-012 | 128 | 通过 | 工作区与文件面板：根路径推导与 Markdown 扩展名判定；扫描预序树 8 项（文件夹优先、子目录层级/子树范围、隐藏与非 Markdown 默认排除、空目录剪枝）；名称/修改时间/创建顺序；`file*.md` 与 `inner*` 过滤剪枝；Show hidden / All files；展开状态跨重扫保留且关闭后清除；Markdown 遍历 6 个文件且不含隐藏。真实 UI：1200 宽窗口树面板点击 `beta.md` 开新标签、点 `sub` 展开并保留、点子目录 `inner.md` 开第三标签且工作区根不变；切文件列表后真实下拉框选 Name 生效、点 Hidden 显示 `.hidden.md`、点击过滤框输入 `file*` 只剩 file2/file10 |
| TC-FILE-012b | 22 | 通过 | 文件树变更检查（夹具时钟）：首帧扫描后新建 `new.md` 在 1.9 秒仍不出现、2.1 秒到期帧出现并生成树行；已展开的 `sub` 跨刷新保持展开；删除 `new.md` 后下一个 2 秒周期从树中消失 |
| TC-FILE-013 | 30 | 通过 | 大纲：5 个标题全部列出，h3 缩进大于 h2；点击 Delta 后光标等于标题内容偏移、滚动偏移>100 且 Delta 块顶与滚动位置相差 <60；追加 Epsilon 后大纲变 6 项并可点击跳到底部；切源码模式保留大纲，点击 Beta 滚到对应源码行；源码模式下插入 Zeta 后大纲更新为 7 项且可点击跳转 |
| TC-FILE-029 | 39 | 通过 | 大纲后台重建：首帧只提交任务（`outline_job` 非空、计数仍为 0），等待后落地 2 项；同修订号切到另一标签按标签键重建为 1 项；连续两次编辑后收敛到 4 项（Three/Four 均在）；在途时切标签只显示新标签标题；源码模式编辑刷新大纲为 2 项且阅读视图 `source_revision` 未被 UI 线程推进（未触发同步解析） |
| TC-FILE-030 | 85 | 通过 | 大纲折叠/扁平与拖动重排：折叠隐藏子标题、重建后保持、展开恢复、扁平显示全部且无缩进并保留折叠、切标签重置；真实拖动 C 到 B 前/B 到 C 后整节源码移动、文本精确匹配（块边界空行分隔与文末换行规范）、光标在移后标题、单步撤销还原；只读时拖动与直接注入请求均不改文档；在折叠标题前插入新标题后折叠仍留在原标题（按身份保存）；引用内标题拖动保留 `> ` 容器标记并交换整节源码 |
| TC-FILE-017 | 38 | 通过 | 搜索面板：服务对 600 行文件截断为 500 条并标记 truncated；真实搜索框输入 needle 得 5 个匹配/3 个文件（忽略 .txt）；Case sensitive 后 3/2、Whole word 后 2/2、取消 Case sensitive 后 4/3；重新聚焦搜索框清空查询（0 条）再输入 another 得 1 个匹配/1 个文件，点击结果打开 long two.md 第二标签、光标等于匹配偏移、阅读视图滚动>100 |
| TC-FILE-014 | 55 | 通过 | 快速打开：模糊评分大小写不敏感/子序列/否定/空查询；真实 Ctrl+P 打开模态列出 4 个 Markdown 文件；输入 `rea` 过滤到 1 个并回车打开 readme.md 新标签；Esc 关闭不打开；空查询下 Down 选中第二项并回车切到已打开的 alpha 标签（路径分隔符不同也不重复开标签）；`sub/deep` 命中并打开子目录 deep.md 新标签 |
| TC-FILE-015 | 49 | 通过 | 命令行启动：存在路径打开文件且标题/内容正确；无路径启动恢复会话；`--new` 启动空白未命名并跳过会话；不存在路径启动为带路径的新文档、保存前不落盘、输入并保存后创建文件；默认启动 re.md 会从恢复快照显示草稿，`--reopen-file` 跳过快照读磁盘版本且未修改 |
| TC-FILE-016 | 56 | 通过 | 只读模式：只读文件打开自动只读并支持重载后保持；菜单中 Bold/标题/Save/Save As/Undo 不可用而 Read only 可用；真实 Ctrl+B 产生命令但执行失败且文档不变；输入文本/退格不生效，右键导航与 Ctrl+A 选区仍可用；只读文件上 Ctrl+Alt+R 拒绝并保持只读、Save 被拒且文件不变；可写文档上 Ctrl+Alt+R 进入只读（输入被拦、Bold 禁用）再退出后输入生效且文档标脏 |

`file` 套件当前 40 例 / 1990 断言，`cli` 套件 11 例 / 46 断言；全套 241 例 / 15402 断言（`YAMD_TEST_TIMING=0` 口径，0 失败）。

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


## 第六十九轮（四个侧边栏面板内容与交互，循环 12–15）

- **工作区树与过滤**：`service/workspace` 扫描活动文档所在文件夹，输出带层级/子树末尾的预序条目，文件夹优先；自然/名称/修改时间/创建时间排序，隐藏、Markdown-only、通配符过滤与空文件夹剪枝；展开状态按相对路径保存在工作区对象里，换根清空、刷新保留。`app` 每帧同步根（在当前根内的文件打开不换根，根外文件才加载其文件夹），仅在文件/树面板可见时首帧扫描并每 2 秒重扫，隐藏侧边栏时不扫描文件系统。
- **大纲**：shell 缓存标题索引（键含标签 id、revision、解析树指针），从当前解析树收集标题（含容器内标题），用模型原子拼出解码后的显示文本；按级别缩进，当前章节按光标高亮；点击交 app 设置光标并把标题块滚到视口顶部；源码模式在打开大纲时也同步解析，保证源码编辑后大纲更新与跳转正确。
- **搜索面板**：字面跨文件搜索，区分大小写（ASCII）、全词（ASCII 字母数字/下划线边界），按文件分组，记录行号与字节偏移，500 条上限带 `truncated`；面板有真实搜索框、两个复选、摘要与分组列表，点击结果打开/切换文件并定位匹配（新开标签的首帧后补滚）。
- **文件面板控件**：排序真实下拉框、过滤输入框、Hidden/All files 复选均接到工作区设置并即时重扫；文件树可展开/折叠、点击文件打开/切换标签；文件列表展示顶层可见文件；树/列表超出高度可滚动。
- **测试**：`TC-FILE-012`（128 断言）、`TC-FILE-012b`（22）、`TC-FILE-013`（30）、`TC-FILE-017`（38），覆盖服务层排序/过滤/展开与真实控件点击/输入、夹具时钟 2 秒刷新、大纲点击滚动与源码模式、搜索选项与点击定位/滚动。`file` 套件 24 例 / 1105 断言。
- **验证**：MSVC 全量构建 0 警告；全套 222 例 / 13986 断言（`YAMD_TEST_TIMING=0`，0 失败）；ASan 与 Clang 通过 `TC-FILE`（24 例 / 1105 断言）；`mutate53.py` 27 条变异全部被测试捕获（无构建失败项）。
- **附带修复（24 小时浸泡发现）**：后台 ASan 浸泡运行到约 4.8 小时 / 4345 万次操作时报告 `edit_rules.c` 的 `shift_item_lines` 堆释放后使用：多行列表项缩进逐行调用 `yamd_doc_replace`，每次都可能重分配物化缓冲，循环却继续用旧的 `src` 指针读下一处断行（`break_before`）与判断空行。修复为每次替换后重新取 `yamd_doc_text` / `doc->len`，有序编号改写改变长度后重算当前行范围，循环末尾再取新源找上一行；`TC-WYS-010` 增加文档长度 62（缩进插入越过 64 字节缓存容量、触发重分配）的多行列表项回归（缩进两格/回退逐字节还原）。ASan 下 `TC-WYS-010` 与 30 秒浸泡冒烟通过；24 小时浸泡已用修复后的 ASan 可执行文件重新计时，旧失败日志保存在 `build/soak_wys_asan_24h_failed_20261216.log`。
- **已知限制**：目录扫描、大纲提取与搜索仍同步在 UI 线程（文档计划的 2 秒后台扫描、搜索延迟/工作线程与可取消未实现）；文件树的新建/重命名/复制/移动/删除等文件操作、大纲拖动重排与折叠/扁平切换、搜索正则与“无匹配/更多结果”细节属后续；搜索读取磁盘文件而非未保存缓冲。

### 第六十九轮变异（TC-FILE-012/012b/013/017）

| 变异 | 结果 |
|---|---|
| 自然序数字比较方向反 | 红（012：file10 排在 file2 前） |
| 修改时间排序改为最旧优先 | 红（012：文件顺序不符） |
| 忽略通配符过滤 | 红（012：过滤后仍 8 项） |
| Show hidden 条件写反 | 红（012：勾选 Hidden 后仍看不到 .hidden.md） |
| 忽略 Markdown-only | 红（012：note.txt/readme.txt 混入） |
| 不剪枝空目录 | 红（012：条目数与顺序不符） |
| 重扫不恢复展开状态 | 红（012：sub 不再展开） |
| 裸文件名根路径推导错误 | 红（012：根路径断言失败） |
| Markdown 遍历包含隐藏文件 | 红（012：计数/隐藏检查失败） |
| 点击树文件不发起打开 | 红（012：标签数仍 1） |
| 点击文件夹不保存展开 | 红（012：sub 未展开/子项点不到） |
| 排序下拉不改 workspace.sort | 红（012：选 Name 后仍 Natural） |
| 过滤输入不重扫 | 红（012：过滤后条目数未变 2） |
| Hidden 复选不置位 | 红（012：show_hidden 仍 0） |
| 2 秒到期不重扫 | 红（012b：新文件一直不出现） |
| 每帧都重扫 | 红（012b：2 秒前新文件已出现） |
| 大纲不收集标题 | 红（013：outline_count 为 0） |
| 大纲级别压平 | 红（013：h3 缩进不增加） |
| 大纲缓存忽略 revision | 红（013：追加标题后仍 5 项） |
| 源码模式不同步解析 | 红（013：源码模式插入 Zeta 后大纲仍 6 项） |
| 大纲点击不滚动 | 红（013：滚动偏移未变/块顶不接近视口顶） |
| 搜索忽略区分大小写 | 红（017：初始 5 匹配变为其它/大小写计数失败） |
| 搜索忽略全词 | 红（017：needleman 计入，2/2 失败） |
| 搜索去掉 500 条上限 | 红（017：服务 600 行未截断到 500） |
| 结果偏移写成 0 | 红（017：点击后光标非匹配偏移） |
| Markdown 遍历包含非 Markdown | 红（017：ignored.txt 命中使计数变化） |
| 区分大小写复选框不写选项 | 红（017：Case sensitive 后计数不变） |


## 第七十轮（快速打开、命令行参数与只读模式，循环 15–17）

- **快速打开**：`yamd_workspace_fuzzy_score` 做大小写不敏感子序列匹配，连续命中、靠前命中、落在基名内加权，越短路径略优，空查询匹配全部；shell 的快速打开模态在打开时从工作区根遍历 Markdown 文件建索引，按分数稳定排序取前 100，输入框复用 `cui_input_ex`，Down/Up 循环移动选择，Enter/提交打开选中项，Esc 关闭，点击结果也打开；结果经既有 `file_open_pending` 交 app 打开或切换标签。
- **命令行**：`--new` 跳过会话与恢复快照启动空白未命名文档；`--reopen-file <path>` 跳过恢复快照从磁盘重开；`--new` 与文件同用、或 `--reopen-file` 缺文件都报参数错误；`main` 使用 `yamd_app_start_mode`。不存在路径启动为新文档：保留路径、不再保留旧的“读取失败”状态消息、文件在首次保存时才创建；`yamd_app_open` 的路径去重对分隔符与 Windows 大小写归一，修复从工作区树/快速打开得到的分隔符风格与命令行路径不同导致的重复标签。
- **只读模式**：文件只读属性/写位在打开与重载时检测并写入文档（`file_readonly`），用户菜单/快捷键用 `readonly_user` 切换；有效只读为两者之一。菜单项通过 `cmd_disabled` 与 `yamd_cmd_modifies` 在只读时禁用修改类命令（保存/撤销重做/剪切粘贴/样式/标题/段落）；命令层同样拒绝并写状态消息；输入路由在白名单内保留方向/翻页/Home/End/Ctrl+A 与 Tab 焦点导航，其余键消费不执行，文本事件直接忽略；任务复选框点击在只读时忽略；自动保存跳过只读文档；只读文件上切换命令拒绝离开只读，手动只读可开可关。
- **验证**：新增 `TC-FILE-014`（55 断言）、`TC-FILE-015`（49）、`TC-FILE-016`（55）与 `TC-CLI-009/010`；`TC-WYS-017` 命令遍历更新到 31 条并把只读/快速打开状态纳入快照比较。MSVC 全量构建 0 警告；全套 227 例 / 14294 断言（`YAMD_TEST_TIMING=0`，0 失败）；`file` 套件 27 例 / 1264 断言；ASan 与 Clang 通过 `TC-FILE`（27 例 / 1264 断言）；`mutate54.py` 19 条变异全部由断言失败捕获。
- **附带修复**：ASan 运行 `TC-FILE-006` 抓到 `finish_open` 的释放后使用——`yamd_file_reload` 把 `doc->path` 作为 `path` 传入，`yamd_doc_set_path` 释放旧路径后再用 `path` 检查只读属性。修复为先读只读属性再替换路径，并在 `TC-FILE-016` 增加只读文件重载后标志保持的断言。
- **已知限制**：快速打开只覆盖当前打开的文件夹（未含最近文件/固定文件夹）；目录扫描/索引仍同步在 UI 线程；`--reopen-file` 语义为本项目定义的“跳过恢复快照、从磁盘重开”，文档未给出更细规范；打开/另存为文件选择对话框、文件树文件操作、新建窗口仍未做；AC-M5 的性能/稳定性/完整故障矩阵尚未验收。

### 第七十轮变异（TC-FILE-014/015/016 + TC-CLI-009）

| 变异 | 结果 |
|---|---|
| 模糊匹配不再折叠查询大小写 | 红（014：`REA` 无法匹配） |
| 空查询直接判为不匹配 | 红（014：打开后候选为 0） |
| Quick open 命令不打开对话框 | 红（014：`quick_open_open` 为 0） |
| 快速打开列表忽略查询（分数恒 0） | 红（014：输入 `rea` 后仍 4 个候选） |
| 忽略 Down 键选择 | 红（014：选择不前进到 1） |
| 提交改为聚焦标志（打开即选） | 红（014：打开后立刻选走第一项） |
| `--new` 解析不记录标志 | 红（009：`--new` 单独不置位） |
| `--new` 启动仍走会话恢复 | 红（015：启动恢复出已有文档） |
| `--reopen-file` 仍套用恢复快照 | 红（015：打开显示草稿而非磁盘版本） |
| 缺失路径不保留路径 | 红（015：标题/路径与断言不符） |
| 打开去重退回逐字节比较 | 红（014：分隔符风格不同导致重复打开/多出标签） |
| 打开只读文件不检测只读 | 红（016：只读标志为 0） |
| 菜单忽略只读禁用条件（仅对 LATER 生效） | 红（016：Bold 菜单变为可用） |
| 保存不再算修改类命令 | 红（016：只读时 Save 菜单可用/命令执行） |
| 命令层只读守卫失效 | 红（016：Ctrl+B 修改只读文档/消息不同） |
| 文本事件绕过只读拦截 | 红（016：输入 X 写入文档） |
| 只读时一并拦截右方向键 | 红（016：导航后光标仍为 0） |
| 只读切换只能打开不能关闭 | 红（016：关闭只读后输入仍不生效） |
| 只读文件上切换命令未拒绝 | 红（016：Ctrl+Alt+R 返回 1） |


## 第七十一轮（打开/另存为文件对话框与重新打开已关闭标签）

- **Open / Save As 对话框**：`Open...`（Ctrl+O）与 `Save As...`（Ctrl+Shift+S）从不进菜单的 LATER 改为可用命令；Open 的起始目录取当前文档所在文件夹（无路径取工作区根，仍无则 `.`），过滤 Markdown 扩展名；Save As 以当前文件名（未命名 `Untitled.md`）与同目录启动。选择结果经 shell 请求字段交给 app：Open 复用 `file_open_pending` 打开或切换标签；Save As 调用 `yamd_app_save_as`，后者通过新增 `yamd_file_save_as` 写目标、切换到新路径、记录身份、清脏并清恢复快照状态。
- **文件选择器每帧提交**：沿用关闭对话框的教训，三个 `cui_file_picker` 调用（打开、另存为、缓存目录）不再只在打开时调用，而是每帧调用；否则 CUI 看不到关闭边沿，第二次打开后模态状态残留，Esc 无法关闭。
- **重新打开已关闭标签**：`yamd_app` 增加最多 16 条路径的关闭栈；关闭活动/后台标签与关闭最后一个标签（重置为未命名）都先记录原路径；`Reopen closed tab`（Ctrl+Shift+T）弹出最新路径调用 `yamd_app_open`，失败放回并提示；写盘/丢弃修改两种关闭都记录，丢弃后重开读磁盘版本。
- **验证**：新增 `TC-FILE-018`（50 断言，真实 CUI 文件选择器：Ctrl+O/Esc、点击行+回车打开、Save As 改名保存、后续保存写新路径、再次 Esc 取消）与 `TC-FILE-019`（59 断言）；`TC-FILE-016` 增加 Save As 只读禁用断言；`TC-WYS-017` 命令遍历 34 条（仅 Find 仍为 LATER）并把打开/另存为/关闭栈纳入快照。MSVC 全量构建 0 警告；全套 229 例 / 14615 断言（`YAMD_TEST_TIMING=0`，0 失败）；`file` 套件 29 例 / 1374 断言；ASan 与 Clang 通过 `TC-FILE`（29 例 / 1374 断言）；`mutate55.py` 18 条变异全部由断言失败捕获。
- **已知限制**：文件选择器测试按无头窗口固定几何点击文件行与名称框（布局变化需同步测试坐标）；打开只按 Markdown 扩展名过滤，未提供“所有文件”切换；另存为覆盖已有文件由选择器确认，未额外做外部修改冲突检测；新建窗口（Ctrl+Shift+N）、文件树文件操作与性能/稳定性验收仍未做。

### 第七十一轮变异（TC-FILE-018/019 + 只读）

| 变异 | 结果 |
|---|---|
| Save As 写回旧路径而不是新路径 | 红（018：saved.md 未创建/原文件被改） |
| Save As 不清路径（置 NULL） | 红（018：标题/路径仍为未命名） |
| Save As 后仍标修改 | 红（018：`modified` 期望 0） |
| Open 命令不打开选择器 | 红（018：`open_picker_open` 未置位） |
| Save As 命令不打开选择器 | 红（018：`save_as_picker_open` 未置位） |
| Open 起始目录退化为 `.` | 红（018：起始目录断言不符） |
| Save As 默认名不取当前文件名 | 红（018：默认名断言不符） |
| Open 选择结果不回传 app | 红（018：选文件后未开新标签） |
| Save As 选择结果不回传 app | 红（018：saved.md 未写出） |
| app 不处理待定 Save As 路径 | 红（018：未保存且原路径不变） |
| 关闭后台/非活动标签不记录路径 | 红（019：重开无记录） |
| 关闭最后一个标签不记录路径 | 红（019：最后标签无法重开） |
| 重开取最旧而非最新路径 | 红（019：LIFO 顺序断言失败） |
| 重开后不从栈中移除 | 红（019：`closed_count` 期望 0 失败） |
| Ctrl+O 映射错命令 | 红（018：命令 ID 不符） |
| Ctrl+Shift+S 映射到 Save | 红（018：命令 ID 不符） |
| Ctrl+Shift+T 映射错命令 | 红（019：命令 ID 不符） |
| Save As 不算修改类命令 | 红（016：只读时 Save As 菜单仍可用） |

## 第七十二轮（新建窗口：Ctrl+Shift+N / `--new-window`）

- **独立进程**：`service/process` 新增 `yamd_process_spawn_window`，Windows 用 `GetModuleFileNameA` 取自身路径并 `CreateProcessA` 以 `"<exe>" --new-window` 启动；POSIX 用 `fork` + `execl`（Linux `/proc/self/exe`，macOS `_NSGetExecutablePath`）。`fork` 失败与找不到自身可执行文件都返回错误消息。
- **新窗口不碰共享会话**：CLI 新增 `--new-window`（单独有效，与文件、`--new`、`--reopen-file` 组合报 `BAD_ARG`）；`app` 新增 `YAMD_START_WINDOW` 启动模式：全新未命名文档、把 `session_path` 置空，因此既不恢复第一窗口的会话，退出与延迟写盘也不会覆盖第一窗口的会话文件；恢复快照仍按路径独立工作。
- **命令与菜单**：命令表新增 `New window`（`YAMD_CMD_NEW_WINDOW`，File 菜单第 2 项，`Ctrl+Shift+N`，`YAMD_CMD_AVAIL_ALWAYS`，不属于修改类命令，只读模式下仍可用）；app 命令通过可替换启动器（默认平台启动器，测试用 `yamd_app_set_window_spawner` 注入）启动新进程，失败写状态消息并返回 0，成功写 `Opened a new window` 且不改当前文档/标签/标题。
- **验证**：新增 `TC-FILE-020`（36 断言：命令表标签/快捷键/菜单/非修改类、真实 Ctrl+Shift+N 触发命令并调用启动器、当前窗口保持不变、启动器失败上报且不改状态、只读模式仍可用、`YAMD_START_WINDOW` 新窗口为空白未命名且退出后第一窗口会话文件逐字节不变）与 `TC-CLI-011`（12 断言）；`TC-WYS-017` 命令遍历更新到 35 条并把启动器调用次数纳入快照。MSVC 全量构建 0 警告；全套 231 例 / 14740 断言（`YAMD_TEST_TIMING=0`，0 失败）；`file` 套件 30 例 / 1410 断言；`cli` 套件 11 例 / 45 断言；`mutate56.py` 10 条变异全部由断言失败捕获。
- **已知限制**：平台启动器本身（`CreateProcessA`/`fork+execl`）只做编译验证，自动化用例通过注入启动器验证命令层与接线；新窗口退出不写会话，因此两个窗口不同步标签列表；`--new-window` 是新窗口内部参数，普通用户入口是菜单/快捷键。

### 第七十二轮变异（TC-FILE-020 / TC-CLI-011 / TC-WYS-017）

| 变异 | 结果 |
|---|---|
| CLI 不记录 `--new-window` | 红（011：`new_window` 期望 1 得 0） |
| CLI 允许 `--new-window` 与其他参数组合 | 红（011：组合未报 BAD_ARG） |
| 命令表把 New window 标为 LATER | 红（017：遍历计数/禁用状态不符） |
| 把 New window 算作修改类命令 | 红（020：只读模式下菜单不可用） |
| Ctrl+Shift+N 映射到 New | 红（020：命令 ID 不符） |
| NEW_WINDOW 不调用启动器即报成功 | 红（020：启动器调用次数为 0） |
| NEW_WINDOW 成功返回 0 | 红（020：执行命令返回 0） |
| NEW_WINDOW 失败返回 1 | 红（020：失败路径未返回 0） |
| WINDOW 模式保留 session_path | 红（020：退出后会话文件被改写） |
| WINDOW 模式仍恢复会话 | 红（020：新窗口不是空白未命名） |

## 第七十三轮（文件树操作与撤销）

- **文件服务**：新增 `src/service/fileops.c/.h`：`yamd_fileop_new_file`（独占创建，防覆盖）、`new_folder`、`rename`、`move`、`duplicate`（文件与文件夹递归复制、`copy_path` 风格命名）、`remove`（递归）、`trash`（配置目录下 `trash/`，重名 `name.2`）、`trash_dir_from_config`；所有名称经校验，错误消息可读。
- **进程与启动**：`service/process` 的窗口启动改为可选路径参数（`--new-window <path>`）；新增 `yamd_process_reveal` 平台实现；CLI 允许 `--new-window` 带一个文件并拒绝与 `--new`/`--reopen-file` 组合；`YAMD_START_WINDOW` 带路径时从磁盘打开该文件且仍不读写会话文件。
- **面板与交互**：`shell` 文件面板在排序/过滤行下新增 `New file`/`New folder` 按钮和 `Actions` 菜单（Rename.../Duplicate/Move to Trash/Copy path/Reveal in file manager/Open in new window/Undo last file operation）；名称输入模态复用 CUI 对话框（每帧提交、Esc 取消、空值禁用确认）；点击树/列表任意节点记录 `file_selected_path`；请求经 `fs_request_*` 交 app。
- **应用与撤销**：`app` 实现 `yamd_app_fs_operation`（含 COPY_PATH/REVEAL/NEW_WINDOW/UNDO）、`yamd_app_fs_undo`、`yamd_app_open_in_new_window`、`yamd_app_reveal_in_file_manager`；可逆操作记入 `fs_undo`（新建/复制→删除、重命名→改回、移入废纸篓→移回），重命名同步更新所有匹配标签的路径与恢复键，完成后刷新工作区并更新选中项；窗口与文件管理器启动器可注入供测试捕获。
- **验证**：新增 `TC-FILE-021`（129 断言：服务层新建/校验/重命名/复制文件与文件夹/回收站重名/递归删除/路径推导；真实面板点击 `New file` 按钮+输入名字回车创建、真实 `Actions` 菜单触发撤销、Esc 取消；app 层新建/撤销、重命名同步活动文档并保存新路径再撤销、复制/回收站/撤销、复制路径到剪贴板、注入式文件管理器与在新窗口打开含失败路径；`--new-window <file>` 打开文件且不写会话）；`TC-CLI-011` 更新（`--new-window a.md` 合法，46 断言口径）。MSVC 全量 0 警告；全套 232 例 / 14870 断言（`YAMD_TEST_TIMING=0`，0 失败）；`file` 31 例 / 1539 断言；ASan 与 Clang 通过 `TC-FILE`（31 / 1539）；`mutate57.py` 20 条全部由断言失败捕获。
- **已知限制**：“移到废纸篓”移到 YaMD 配置目录下 `trash/` 而不是系统回收站（为了跨平台与可撤销，支持移回；系统回收站集成未做）；移动仅支持同卷原子重命名，跨卷移动未做复制+删除回退；文件夹复制/删除深度上限 16、单目录条目上限 4000；复制路径/文件管理器显示/新窗口打开需要文件面板选中项或当前文档有路径。

### 第七十三轮变异（TC-FILE-021）

| 变异 | 结果 |
|---|---|
| 名称校验接受路径分隔符 | 红（021：`a/b.md` 未报 invalid name） |
| 名称校验接受 `..` | 红（021：`..` 未报 invalid name） |
| 重命名不移动文件却报成功 | 红（021：旧路径仍在/文件内容） |
| 第二个副本名缺少空格 | 红（021：`(copy2)` 不符） |
| 复制文件夹跳过子文件夹 | 红（021：副本内文件缺失） |
| 回收站重名编号格式错 | 红（021：`renamed.md-2` 不符） |
| 移入回收站不移动却报成功 | 红（021：原文件仍在） |
| 删除文件夹不递归 | 红（021：非空目录删除失败） |
| 回收站目录名推导错 | 红（021：`/trsh` 不符） |
| 撤销新建不删除条目 | 红（021：文件仍在） |
| 撤销后不清记录 | 红（021：第二次撤销未返回 0） |
| 重命名不更新已打开文档路径 | 红（021：标题仍为旧名） |
| 回收站操作不可撤销 | 红（021：文件未移回） |
| 复制路径不写剪贴板 | 红（021：剪贴板断言失败） |
| 文件管理器显示传空路径 | 红（021：捕获路径不符） |
| 在新窗口打开丢失路径 | 红（021：捕获路径为空） |
| 新窗口启动忽略文件参数 | 红（021：标题仍是 Untitled） |
| New file 按钮不打开输入框 | 红（021：`fs_prompt_open` 为假） |
| Actions 菜单撤销不发请求 | 红（021：文件仍存在） |
| Esc 不关闭名称输入框 | 红（021：`fs_prompt_open` 仍为真） |

## 第七十四轮（文件选择器 All files/覆盖确认与新建/新建标签页）

- **文件选择器**：CUI 第四处本地补丁（记录在 `third_party/THIRD_PARTY.md`）：Open 对话框页脚 `All files` 复选（`all_files_toggle`）勾选后把浏览器过滤清空，非 Markdown 文件可被选择与打开；Save As 启用 `confirm_overwrite`：目标已存在时首次 Save/回车不会写盘，页脚显示 `File exists`、主按钮变 `Replace`，再次确认才写出；换名后重新判定是否已确认；聚焦名称框时第一次 Esc 离开输入框、第二次 Esc 关闭对话框且不写盘。
- **新建/新建标签页**：`YAMD_CMD_NEW`（菜单标注 `Ctrl+N`）与新增 `YAMD_CMD_NEW_TAB`（`Ctrl+Alt+T`，macOS `Cmd+T`）统一调用 `yamd_app_open(app, NULL)` 打开新的未命名标签，保留其他标签及其未保存修改（旧实现把活动文档内容直接清空）；`TC-WYS-017` 遍历更新到 36 条并把标签数纳入快照。
- **验证**：新增 `TC-FILE-022`（45 断言：真实 Ctrl+O 打开选择器、点击 `All files` 复选、点击第三行 `note.txt` 并回车打开非 Markdown 文件；真实 Ctrl+Shift+S 改名为已存在的 `b.md` 后首次回车只进入确认态且磁盘/文档不变，点击 `Replace` 才写出并切换文档路径，再次 Save As 回车确认后两次 Esc 取消不写）与 `TC-FILE-023`（30 断言：`New`/`New tab` 行标签与快捷键、真实 Ctrl+N 与 Ctrl+Alt+T 新建未命名标签、原标签内容/修改状态保留且磁盘文件不变；`TC-WYS-017` 36 命令含新命令直/菜单一致）；MSVC 全量 0 警告；全套 234 例 / 15026 断言（`YAMD_TEST_TIMING=0`，0 失败）；`file` 33 例 / 1614 断言；ASan 与 Clang 通过 `TC-FILE`（33 / 1614）；`mutate58.py` 11 条全部由断言失败捕获。
- **已知限制**：`--new-window` 新窗口与文件选择器仍不记忆上次目录（除当前文档目录/工作区根）；Save As 覆盖确认只判断目标是否已存在，不检测目标是否被其他程序外部修改。

### 第七十四轮变异（TC-FILE-022 / TC-FILE-023 / TC-WYS-017）

| 变异 | 结果 |
|---|---|
| `All files` 勾选后不清空过滤 | 红（022：note.txt 未出现/打开错文件） |
| `All files` 复选不记录选择 | 红（022：过滤仍生效） |
| Open 选择器不启用 `all_files_toggle` | 红（022：找不到复选/对话框被误关） |
| Save As 不启用 `confirm_overwrite` | 红（022：首次回车直接覆盖 b.md） |
| 覆盖确认永不进入确认态 | 红（022：首次回车后对话框已关闭） |
| 覆盖确认永不完成 | 红（022：点击 Replace 后对话框仍在） |
| 不检测目标是否存在 | 红（022：未确认就覆盖） |
| `New` 行丢失 Ctrl+N 标注 | 红（023：快捷键文本断言失败） |
| Ctrl+Alt+T 映射到 New 而非 New tab | 红（023：命令 ID 不符） |
| `New` 清空活动文档而非开新标签 | 红（023：标签数/原标签内容断言失败） |
| `New tab` 标为 LATER | 红（017：遍历计数/LATER 数不符） |

## 第七十五轮（恢复快照后台写线程与 NFR-PERF-034 测量）

- **服务**：`yamd_recovery_serialize` 把头部/路径/文本组装成单个 malloc 缓冲区，`yamd_recovery_write` 复用同一序列化结果与原子写；`yamd_recovery_writer` 以单工作线程按 FIFO 处理 `submit`/移除：提交时转移缓冲区，worker 创建缺失父目录、写 `<snap>.tmp`、flush/fsync、原子替换；`flush` 等待队列与在途写清空，`remove` 先 flush 再删除，`take_error` 读取后台失败消息。POSIX 用 pthread、Windows 用临界区+条件变量，线程创建失败时 app 回退同步写。
- **app**：恢复定时器从 `yamd_recovery_write` 改为 `app_snapshot_submit`（序列化+提交；每标签仍每 10 秒刷新）；`app_free` 先 `yamd_app_flush_recovery_writes` 再清理未修改快照并释放写线程；所有快照删除（保存/重载/关闭/新建/另存为/自动保存成功）改走 `app_snapshot_remove`，经 writer 排队等待在途写后再删除，杜绝迟到写复活；`yamd_app_flush_recovery_writes` 公开给测试与崩溃夹具（夹具在 `_exit(77)` 前 flush）。
- **测量（NFR-PERF-034）**：新增 `yamd_recovery_bench`（`tools/bench/recovery.c`），1 MB D-M 文档、7 次后台写：UI 序列化中位 **0.248 ms**（最大 0.290 ms，预算 ≤ 2 ms），提交中位 **0.010 ms**，后台写（提交→flush 含落盘）中位 **5.51 ms**（最小 5.05 / 最大 6.35 ms，预算 ≤ 50 ms）。复现：`cd build && ./bin/yamd_recovery_bench.exe 1 7`。
- **验证**：新增 `TC-FILE-024`（62 断言，计时模式 63：序列化/路径助手、两脏标签快照经一次 flush 各自落盘且可解码、保存与排队写竞争时快照不会复活、writer 移除等待队列、1 MB 序列化中位 ≤ 2 ms 的计时判定）；`TC-FILE-008/009` 在读取快照前调用 flush；`recovery_crash` 夹具 flush 后在 `_exit` 前验证。MSVC 全量 0 警告；全套 235 例 / 15093 断言（`YAMD_TEST_TIMING=0`，0 失败；`TC-FILE-024` 计时模式下通过）；`file` 34 例 / 1681 断言；ASan 与 Clang 通过 `TC-FILE`（34 / 1681）；`mutate59.py` 6 条变异全部由断言失败捕获。
- **已知限制**：定时自动保存与手动保存/另存为仍是 UI 线程同步写盘，NFR-PERF-033（总耗时 ≤ 300 ms、UI ≤ 16.7 ms）未达标也未测量；快照删除会等待在途写完成，若恰有快照在写，保存命令可能阻塞一次后台写入时间；崩溃发生在上次快照落盘之后仍最多丢失 10 秒内的输入。

### 第七十五轮变异（TC-FILE-024）

| 变异 | 结果 |
|---|---|
| 序列化魔数错误 | 红（024：快照无法解码） |
| 序列化 header 正文长度多 1 | 红（024：读取失败） |
| worker 不写文件却继续 | 红（024：flush 返回失败/快照缺失） |
| writer 移除不删文件 | 红（024：移除后文件仍在） |
| 快照路径助手总返回失败 | 红（024：路径助手断言失败） |
| app 提交不真正入队 | 红（024：快照未写盘） |

## 第七十六轮（AC-M5-2 故障矩阵补全与 AC-M5-4 无损往返）

- **AC-M5-2 故障注入矩阵**：
  - 保存中途终止：`TC-FILE-003`（真实子进程在临时文件写完后/写一半后 `_exit(77)`）；原文件完整、残留临时文件可被下次保存覆盖。
  - 磁盘写满：`TC-FILE-005`（memfs 写出半截临时文件后返回 no space）；失败清理临时文件、原文件不变。
  - 目录只读：`TC-FILE-004`（memfs 写临时文件失败返回 access）；原文件不变、`modified` 保留、临时文件不残留。
  - 文件被锁定：`TC-FILE-025`（Windows 用 `CreateFileA(GENERIC_READ|GENERIC_WRITE, share=0)` 独占锁住目标，保存的 replace 返回 access denied；锁释放后原文件内容未被破坏，再次保存成功并写入新内容）。
  - 网络磁盘断开：`TC-FILE-025`（包装真实磁盘的 `yamd_fs`：`write_temp`/`discard`/`stat` 委托磁盘，`replace` 注入 `YAMD_FS_IO` 并在替换阶段失败；行为同断线——临时文件已写完但无法替换，报 `I/O error`，原文件完整、临时文件被 discard、再次保存成功）。真实 SMB 断线无法在无网自动化环境复现，注入点选在与断线相同的“替换阶段 I/O 失败”语义。
- **AC-M5-4 稳定性映射**：NFR-STAB-010 恢复点 → `TC-FILE-008`（崩溃子进程恢复）、`TC-FILE-024`（10 秒刷新与后台落盘）；NFR-STAB-011 外部修改保护 → `TC-FILE-006`（无冲突自动重载、保存拒绝）、`TC-FILE-007`（三选项冲突对话框）；NFR-STAB-012 无损往返 → `TC-FILE-001/002`（换行/编码 3×3 逐字节往返）与新增 `TC-FILE-026`（单处编辑后除插入字节外逐字节一致，UTF-8+BOM+CRLF 与 GB18030+LF 各一组）。
- **验证**：新增 `TC-FILE-025`（37 断言）与 `TC-FILE-026`（28 断言）；MSVC 全量 0 警告；全套 237 例 / 15158 断言（`YAMD_TEST_TIMING=0`，0 失败；`TC-FILE-024` 计时模式下仍通过）；`file` 36 例 / 1746 断言；ASan 与 Clang 通过 `TC-FILE`（36 / 1746）；`mutate60.py` 7 条变异全部由断言失败捕获。
- **剩余**：AC-M5-3 的 NFR-PERF-033（保存/另存为后台线程、总耗时 ≤300 ms、UI ≤16.7 ms）仍未实现与测量；后台化扫描/搜索与 M6 工作未开始。AC-M5-1（TC-FILE-001 至 016）全部通过。

### 第七十六轮变异（TC-FILE-025 / TC-FILE-026）

| 变异 | 结果 |
|---|---|
| I/O 错误文本被改掉 | 红（025：消息不含 `I/O error`） |
| 替换失败不清理临时文件 | 红（025：`discard_calls`/临时文件不存在断言失败） |
| 替换失败误报为写失败 | 红（025：消息不含 `cannot replace`） |
| 保存失败清掉 `modified` | 红（025：失败后修改标记断言失败） |
| BOM 写入偏移写错 | 红（026：BOM 后的正文字节不符） |
| 写出负载丢掉最后一字节 | 红（026：文件长度/末字节不符） |
| 保存成功仍保留 `modified` | 红（025：成功后修改标记断言失败） |

## 第七十七轮（大文档后台保存与 NFR-PERF-033 测量）

- **服务**：`yamd_save_writer` 单工作线程 FIFO 队列（Win32 条件变量/POSIX pthread）：提交转移编码负载，worker 用 `write_atomic` 写临时文件、fsync、原子替换，成功时计算负载 FNV 摘要与文件 mtime，结果进入完成队列由 `poll` 取走；`flush` 等待队列与在途写清空；`yamd_file_prepare_payload` 复用 `build_payload` 在调用线程编码。
- **应用**：`yamd_app_command(SAVE)` 在外部修改检查/冲突逻辑之后，文档 `len >= 64 KiB` 时改为后台保存：`prepare_payload` → `submit` → 记录 `save_pending {tab_id, revision, path}` 并返回 1（消息 `Saving <base>`）；每帧 `app_save_poll` 消费完成结果：
  - 成功且标签仍在、路径相同、`doc->revision` 未变：记录身份、清 `modified`、删除恢复快照、清自动保存/恢复状态、刷新标题，消息 `Saved <base>`；
  - 成功但保存期间有新编辑：只更新文件身份（磁盘内容=提交时负载），保持 `modified` 与标题 `*`，下一次保存写新内容；
  - 失败：写错误消息并保留未保存状态与原文件，日志记录错误。
  `yamd_app_flush_save_writes`（`app_free` 调用，测试与基准可调用）等待并应用结果；线程创建失败回退同步保存；小文档保存路径不变。`main` 每帧调用 `cui_app_set_title`，异步完成时窗口标题同步去掉 `*`。
- **测量（NFR-PERF-033）**：新增 `tools/bench/save.c`（`yamd_save_bench`），10 MB D-L 大小 UTF-8 文档（保存路径只做外部检查/编码缓冲/写盘，成本与块类型无关）、5 次保存：UI 线程中位 **7.64 ms**（最大 8.26 ms；预算 ≤16.7 ms），总耗时中位 **38.82 ms**（最大 42.80 ms；预算 ≤300 ms）。复现：`cd build && ./bin/yamd_save_bench.exe 10 5`。
- **验证**：新增 `TC-FILE-027`（63 断言：200 KB 文档 Save 命令立即返回且 `save_pending` 激活，flush 后文件/长度/内容正确、`modified` 清零、消息与标题正确、恢复快照删除；保存期间再编辑时磁盘保留提交时版本、文档仍 modified、再次保存写入新文本；注入 replace I/O 失败时异步报告错误、保留 modified、无临时残留、恢复后可保存；`app_free` 自动冲刷在途保存）。MSVC 全量 0 警告；全套 238 例 / 15221 断言（`YAMD_TEST_TIMING=0`，0 失败；`TC-FILE-024` 计时模式下通过）；`file` 37 例 / 1809 断言；ASan 与 Clang 通过 `TC-FILE`（37 / 1809）；`mutate61.py` 8 条变异全部由断言失败捕获。
- **已知限制**：后台保存阈值 64 KiB，以下文档仍同步保存；另存为、定时自动保存、冲突框“Keep My Edits”覆盖路径仍同步写盘；同一时刻只跟踪一个后台保存（再次保存前先冲刷上一次，可能等待一次后台写）；后台写读取全局文件系统接口，测试替换 `yamd_fs_set` 时需在 flush 后再恢复。

### 第七十七轮变异（TC-FILE-027）

| 变异 | 结果 |
|---|---|
| worker 不写文件却报告失败 | 红（027：flush 返回 0） |
| worker 失败结果标成成功 | 红（027：失败路径清掉了 modified/消息不符） |
| 帧内永不消费完成结果 | 红（027：flush 后仍 pending、返回 0） |
| flush 不应用结果 | 红（027：flush 返回 0/modified 未清） |
| 保存期间的新编辑被当作已保存 | 红（027：保存中编辑后 modified 期望 1 得 0） |
| 异步保存完成不移除恢复快照 | 红（027：快照仍存在） |
| 大文档走同步保存路径 | 红（027：save_pending 未激活） |
| 应用保存结果不清 modified | 红（027：保存后 modified 期望 0） |

## 第七十八轮（目录扫描/搜索/快速打开索引后台化）

- **任务队列**：新增 `service/task`（`task.h/.c`，加入 `yamd_core`）：单工作线程按提交顺序执行闭包，完成后把 `user` 指针放入完成队列；UI 线程用 `poll` 非阻塞取走结果，`wait_idle` 等待队列与在途任务清空；取消由调用方上下文中的 `volatile int cancelled` 协作完成，结果是否过期由调用方比较上下文指针判定。无新线程池/第三方依赖，Win32 与 POSIX 各一套锁/条件变量实现。
- **工作区扫描**：`workspace` 新增 `refresh_interruptible`/`clone_settings`/`adopt`。`app_workspace_tick` 不再在帧内 `yamd_workspace_refresh`：文件/树面板可见时提交后台扫描副本，排序/过滤/Hidden/All files 变化由 shell 置 `workspace_rescan_request` 交 app 提交新扫描，文件树操作后也走同一路径；每帧 `app_workspace_poll` 在任务完成后仅在根未变且未被取消时 `adopt`（保留当前设置与展开列表并重算 expanded 标志），旧根或已取消的结果释放丢弃；线程创建/提交失败回退同步扫描。
- **搜索**：`search` 新增 `search_run_interruptible`（按文件与逐行检查取消旗标）。`shell` 搜索面板记录上次请求的根/查询/选项：变化时取消旧任务、清空结果并提交后台搜索；完成后仅当仍是当前任务才交换结果并更新 `search_files/search_matches`；面板在等待期间显示 `Searching...`。
- **快速打开索引**：快速打开改为 `quick_open_ensure`：打开或根变化时取消旧索引任务并提交后台 `walk_markdown` 构建，加载中列表为空并显示 `Scanning files...`；完成且仍是当前请求（`quick_req_root` 一致）才换上索引并置 `quick_open_built`；关闭/取消的旧索引任务释放。
- **测试**：新增 `TC-FILE-028`（50 断言：任务队列顺序与轮询、`search_run_interruptible`/`workspace_refresh_interruptible` 取消返回与空结果、工作区根切换后旧根扫描丢弃/新根 adopt、搜索首查询被新查询取代后只显示新结果并正确跳转）；更新 `TC-FILE-012/012b/014/017/021` 用 `file_settle`/`yamd_app_flush_tasks` 显式等待后台结果。MSVC 全量 0 警告；全套 239 例 / 15271 断言（`YAMD_TEST_TIMING=0`，0 失败）；`file` 38 例 / 1859 断言；ASan 与 Clang 通过 `TC-FILE`（38 / 1859）；`mutate62.py` 8 条变异全部由断言失败捕获。
- **已知限制**：`workspace` 的展开/折叠仍同步修改展开列表（不触发扫描）；大纲重建仍同步 UI 线程；任务队列按子系统分两条（app 扫描一条、shell 搜索+快速打开一条），同一队列内长搜索会排队挡住快速打开索引；取消是协作式（检查点之间的一次目录读取/单个文件读取不可中断）；未做 UI 线程耗时的定量基准。

### 第七十八轮变异（TC-FILE-028 / TC-FILE-012 / 014 / 017）

| 变异 | 结果 |
|---|---|
| 完成的任务不进入轮询队列 | 红（028：poll 取不到完成项） |
| 搜索被取消仍报告完成 | 红（028：取消搜索返回 1） |
| 工作区刷新被取消仍报告完成 | 红（028：取消刷新返回 1） |
| 工作区扫描结果不并入主工作区 | 红（028：新根条目为空） |
| 忽略排序/过滤触发的重扫请求 | 红（012：过滤后条目数未更新） |
| 快速打开索引 worker 不遍历文件 | 红（014：候选为 0） |
| 搜索 worker 不执行搜索 | 红（017：匹配数为 0） |
| 帧构建不轮询 shell 任务完成队列 | 红（017：结果不出现） |

## 第七十九轮（大纲重建后台任务队列与源码模式免同步解析）

- **独立大纲队列**：`shell` 新增 `outline_tasks` 与 `outline_job`（`kind 3` 任务）。与搜索/快速打开队列分开：大纲在面板打开时每次编辑都会重建，不能排在长搜索后面，也不应挤占搜索/快速打开。`shell_tasks_poll` 同时轮询两条队列；`yamd_shell_wait_idle` 与 `shell_tasks_shutdown` 覆盖两条队列；job 释放回收文本快照与失败/过期结果缓存。
- **提交策略**：`ensure_outline` 以 `tab_id + revision` 判断缓存有效；未命中且同标签已有在途任务时直接等待（不堆叠解析），切标签则标记取消并立刻为新标签提交；提交时在帧内复制当前文本快照（`outline_snapshot`），线程/内存失败回退同步解析。首次结果到达前面板显示 `Building outline...`（保留旧列表直到新结果落地）。
- **后台解析**：`shell_outline_work` 用 `outline_build` 对快照调用 `yamd_md_parse`（`yamd_md_options_typora` + `defer_inlines=1`），逐顶层块收集标题，`outline_heading_title` 只对标题触发 `yamd_md_ensure_inlines` 与模型原子；一次性完成整篇块解析与标题文字提取，不触碰 UI 线程的视图语法树。`outline_cache_move` 把结果条目换入 shell 缓存并清空来源。
- **源码模式免同步**：大纲缓存不再依赖 `shell->view.md`，因此 `yamd_shell_build` 去掉 `need_outline` 强制 `yamd_doc_view_sync` 的分支：源码模式下大纲面板可见时，编辑只触发后台大纲重建，阅读视图不再在 UI 线程整篇解析。
- **验证**：新增 `TC-FILE-029`（39 断言：首帧只提交不解析、后台结果落地、同修订号切换标签按标签键重建、连续两次编辑收敛到最新标题（最多两次 settle）、在途切标签只留下新标签标题、源码模式编辑后大纲更新且 `view.source_revision` 保持编辑前值）；`TC-FILE-013` 在打开与三次编辑后显式调用 `file_settle` 等待后台结果。MSVC 全量 0 警告；全套 240 例 / 15310 断言（`YAMD_TEST_TIMING=0`，0 失败）；`file` 39 例 / 1898 断言；ASan 与 Clang 通过 `TC-FILE`（39 / 1898）；`mutate63.py` 10 条变异全部由断言失败捕获。
- **已知限制**：同一标签在途重建期间的新编辑要等当前解析结束后才提交新快照（一次只保留一个任务，避免每键 10 MB 文本快照堆叠）；切换标签或关闭时若旧解析已在运行，其完成后结果被丢弃（解析本身不可中断）；大纲拖动重排与折叠/扁平切换仍属 M5 后续；展开/折叠同步修改展开列表本就不需要扫描。

### 第七十九轮变异（TC-FILE-013 / TC-FILE-029）

| 变异 | 结果 |
|---|---|
| worker 解析空区间不产生标题 | 红（013/029：计数为 0） |
| worker 解析后不交回结果 | 红（029：计数仍为 0） |
| 帧内不提交任务而回退同步解析 | 红（029：`outline_job` 期望非空） |
| 大纲缓存忽略标签与修订号 | 红（013：编辑后不刷新） |
| 大纲缓存只按修订号不按标签 | 红（029：同修订号切换标签后仍是旧标题） |
| 帧轮询不换入完成结果 | 红（029：计数为 0） |
| 采用结果后不清 `outline_job` | 红（029：settle 后任务仍标记在途） |
| 结果修订号写错 | 红（029：settle 后重新提交任务） |
| 不取文本快照回退同步解析 | 红（029：`outline_job` 期望非空） |
| 大纲面板在源码模式强制同步阅读视图 | 红（029：`source_revision` 被 UI 线程推进） |

## 第八十轮（大纲折叠/扁平切换与拖动重排）

- **折叠/扁平视图（FR-FILE-023）**：`build_outline_panel` 顶部新增 `Flat` 复选；默认可折叠树按标题层级显示，有子标题的行在缩进左侧显示折叠按钮（`▾` 展开 / `▸` 折叠），折叠隐藏其所有更深层标题直到遇到同级或更浅标题；无子标题的行用等宽占位，标题缩进仍只由层级决定。`outline_flat` 打开时全部标题显示、无缩进、无折叠按钮；折叠标志（动态字节数组，按标题索引）在切回树模式时仍生效，切标签时清零。`outline_visible` 暴露当前可见行数供状态与测试读取；重建按钮标签用 `###fold<i>` 隐藏键保证每行唯一 id 而显示相同箭头。
- **拖动重排（docs/03 §3.4.1）**：在标题行导航项上按下并移动超过 4 px 进入拖动；释放时按指针在目标行上/下半决定插到目标标题之前或目标小节之后（小节末尾=下一个同级或更浅标题的 `start`，否则文末）。`outline_handle_drag` 用上一帧导航项矩形做命中测试并记录按下的项；拖动期间行点击不触发跳转；只读文档不启动拖动。计算出的源范围 `[start, end)` 与插入点 `at` 写入 `shell->outline_move_*` 交 app。
- **应用一次可撤销编辑**：`app_apply_outline_move` 对前移（`at <= start`）把 `[start,end)` 放到 `at` 前面、对后移（`at >= end`）把 `[start,end)` 放到 `at` 之后，用单次 `yamd_doc_replace` 完成（保留单步撤销），落点在源内/边界无变化时忽略；成功后把光标放到移后标题起点并滚动定位，标题随之刷新；只读文档拒绝（壳层不启动 + app 层兜底）。
- **验证**：新增 `TC-FILE-030`（62 断言：折叠 Beta 隐藏 Gamma 并保留缓存计数、编辑重建后折叠保持、展开恢复、折叠 Alpha 隐藏嵌套、Flat 显示全部且标题同缩进、关闭 Flat 恢复折叠、切标签重置折叠；真实指针拖动 C 到 B 上半/ B 到 C 下半移动整节源码且文本精确匹配、光标位于移后标题、单步撤销还原原文；只读时拖动与直接注入请求均不改文档）。MSVC 全量 0 警告；全套 241 例 / 15372 断言（`YAMD_TEST_TIMING=0`，0 失败）；`file` 40 例 / 1960 断言；ASan 与 Clang 通过 `TC-FILE`（40 / 1960）；`mutate64.py` 10 条变异全部由断言失败捕获。
- **已知限制**：拖动按“源码字节剪切/粘贴”执行，小节边界是标题块起点，空行随所在小节保留（移动末节到中间时可能与相邻标题之间没有空行）；折叠标志按标题序号保存，编辑在某折叠标题前增删标题会错位，切标签会重置；嵌套在引用/列表内的标题移动从标题起点开始，不包含外层容器标记；`Flat` 开关不随会话保存；只读时壳层与 app 层均拒绝移动（两类保护各自独立）。

### 第八十轮变异（TC-FILE-030）

| 变异 | 结果 |
|---|---|
| 折叠按钮不切换状态 | 红（030：Beta 折叠后可见数仍 5） |
| 折叠不隐藏子标题 | 红（030：可见数未减少） |
| Flat 开关不改变视图 | 红（030：Flat 后可见数非 6） |
| 扁平模式保留缩进 | 红（030：Gamma 与 Beta 的 x 不等） |
| 切标签不清折叠标志 | 红（030：切到 b 后可见数非 3） |
| 拖动不进入激活状态 | 红（030：松手后文档未变） |
| 落点忽略上/下半 | 红（030：后移拖放文档未变） |
| 小节末尾比较误用 `<` | 红（030：同级标题后移无效） |
| 后移拼接取错源片段 | 红（030：文档文本不符） |
| app 应用移动不检查只读 | 红（030：只读文档被直接请求改动） |

## 第八十一轮（大纲限制修复、Flat 会话持久化与可分批浸泡）

- **空行分隔与文末换行**：`app_apply_outline_move` 改为四段拼接（前缀、被移/中间小节、后缀）后计算替换串；顶层标题移动时对每个非空段边界确保存在空行（`\n\n`），并按原文档尾部连续换行数规整结果末尾（移动末节到末尾不带出多余空行）；嵌套移动仍保持原始逐行拼接。`TC-FILE-030` 的拖动文本断言更新为带空行分隔的精确字节，单步撤销仍还原原文。
- **折叠身份稳定**：标题条目新增 `key = hash(level, title) + occurrence * golden`（同级别同文字标题按出现顺序区分）；shell 的折叠集合改为键列表（`outline_collapsed` 动态数组 + 计数），折叠/取消按条目键查找，重建后保留，切标签调用 `outline_collapse_clear`，采用新大纲缓存时 `outline_collapse_prune` 移除已不存在标题的键。测试在折叠的 Two 前插入新标题 Zero 后断言 Two 仍折叠（可见 4、展开后 5）；`TC-FILE-030` 切标签用例改用与 a 相同标题的 b，确保未清空会让旧折叠错误生效。
- **嵌套容器标记**：`outline_prepare_items` 把 `start` 归到标题所在行行首，嵌套在引用/列表内的标题剪切范围包含 `> ` 等容器标记；`outline_move_top_level` 区分顶层与嵌套（拖放要求源/目标同为顶层或同为嵌套），嵌套移动不做顶层空行改写，保持原始容器行。测试拖动引用内 Quote B 到 Quote A 前，断言整段文本 `> ## Quote B...\n> ... > # Quote A...` 精确交换且单步撤销还原。
- **Flat 随会话保存**：`yamd_session_sidebar` 与 `yamd_sidebar_state` 增加 `outline_flat`，写入会话 v2 头部原本保留的 offset60（u32 0/1，读取校验 >1 拒绝，v1/v2 旧文件默认 0）；`app_session_build`/`app_session_signature`/`app_apply_session_layout` 接入并在每帧把 `shell.outline_flat` 同步回 `app->sidebar.outline_flat` 触发 2 秒延迟写。`TC-FILE-011` 容器往返断言 Flat=1、v1 默认 0；`TC-FILE-011b` 切换 Flat 后延迟写/退出写均保存 1，重启后 `shell.outline_flat` 与 sidebar 状态恢复 1。
- **可分批的 24 小时浸泡（AC-M4-5）**：`tools/fuzz/wys_fuzz.c` 增加 `--state FILE` 与 `--target N`（仅在 state 模式使用，默认 86400）：状态文件（原子写临时文件+替换）记录 version/seed/next_chunk/elapsed 与全部累计统计；启动时恢复下一全局 chunk 序号、基础种子与累计耗时/操作数，本次按 `--seconds` 跑一批，每完成一块就写状态并输出累计进度；达到 `--target` 打印 `(target reached)`，再次运行输出 already complete；未达目标打印 `(run another batch to continue)`，可任意关机后重跑同一命令继续累计；失败块不写入状态、保留原 next_chunk 与种子以便重放。手工验证 6 秒目标分两批 3 秒（10 块→19 块、5 万→9.5 万操作、累计 3.0→6.1 秒、到目标后第三次运行提示已完成）后清理临时状态。
- **验证**：全套 241 例 / 15402 断言（`YAMD_TEST_TIMING=0`，0 失败）；`file` 40 例 / 1990 断言；MSVC 全量 0 警告；ASan 与 Clang 通过 `TC-FILE`（40 / 1990）；`mutate65.py` 7 条与更新后的 `mutate64.py` 10 条均全部由断言失败捕获。浸泡进程被宿主在 18 分 48 秒结束时已运行 1107.3 秒 / 190 万次操作无失败，日志归档 `build/soak_wys_asan_24h_run2.log`（此前 `run1` 为 11059.6 秒 / 2865 万次操作）；此后按分批状态文件累计计时。

### 第八十一轮变异（TC-FILE-030 / TC-FILE-011 / TC-FILE-011b）

| 变异 | 结果 |
|---|---|
| 顶层拖动不做空行分隔 | 红（030：C 与 B 之间无空行） |
| 移动末节后不裁剪尾部空行 | 红（030：文末多出空行） |
| 折叠键退化为列表下标 | 红（030：前插标题后折叠错位） |
| 嵌套标题起始不归到行首 | 红（030：引用标记重复/文本不符） |
| 会话不写 Flat 标志 | 红（011：读回 Flat 为 0） |
| 恢复会话不应用 Flat 到面板 | 红（011b：重启后 shell 仍未 Flat） |
| 面板 Flat 不同步回会话状态 | 红（011b：sidebar 未变、退出未保存） |
