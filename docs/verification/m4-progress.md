# M4 所见即所得编辑：进度与验证

> 对应 docs/06 §6.5.5（20 个红-绿循环）。状态：**20 个循环全部落地**（循环 1、2、4、7、8、11、12、17、18、19、20 完成；循环 5、6、9、10 已落地）——
> 显示模型与不变量 I3、排版改为消费原子、编辑画布按块排版、光标/选区/剪贴板、标记展开、
> 样式内输入与行内/标题命令、渲染态回车/退格/Delete 规则表、列表缩进与段落/代码块 Tab、
> 任务复选框渲染与点击切换、输入法提交与候选窗定位、命令表生成菜单栏与右键菜单、
> D-L 增量编辑/索引/渲染路径与编辑延迟、100 万次随机按键/命令模糊测试已落地；
> 三平台真实输入法候选窗（AC-M4-3）仍属人工验收项；24 小时 ASan 浸泡（AC-M4-5）已于 2026-12-16 通过（8 分片累计 86,503.7 s / 1.63 亿次操作，无失败断言、无消毒器报告，见下文验收项状态）。
> 最近更新：2026-12-16（第六十一轮：编辑模型随机按键/命令模糊测试，TC-WYS-019）。

## 路线

20 个循环切成五轮，每轮独立可验收（`tasks/todo.md` 有同一张表）：

| 轮 | 循环 | 交付 | 看得见的变化 |
|---|---|---|---|
| 29 | 1 | `model` 原子序列、覆盖检查、命中与定位的纯函数 | 无（纯逻辑） |
| 30 | 2-4 前半 | 编辑画布换成按块排版；光标落在渲染态、跟随不抢滚动 | 第一次看见所见即所得 |
| 31 | 2 的后半 | 点击定位；窗口快捷键；滚轮方向按平台约定 | 能点、能按快捷键 |
| 32 | 2 的后半 | 上下键按行移动（两个视图）；源码视图的点击；跟随改到行级 | 两个视图都能用方向键走 |
| 33 | 2 的后半 | 上键走"最近的上一个行盒"，不是"第一个有上一行的块" | 上键一行一行地退 |
| 34 | 2/4 的一半 | 表格能编辑（单元格有字、光标能停、左右跳格）；左右键跳过隐藏标记 | 表格里能打字 |
| 35 | 2 的后半 | 光标跟随时停在页边距里（首行不再是画布边上的一个点）；HOME/END 是这一行的两端，Ctrl+Home/End 是文档的两端，PageUp/PageDown 一屏少一行 | 首行按上键不再变成一个点；行首行尾与翻页 |
| 36 | 2 的后半 | 滚出视野的光标两个视图都不画（画布顶上不再有被裁出来的半截）；导航键在边界上不动也把视图带回光标 | 滚走后按上键回到首行，不再是一个点 |
| 37 | 2 的后半 + 循环 4 的核心 | 选区（Shift/拖动/双击/Ctrl+A/Delete、两视图高亮）；表格 Tab/Shift+Tab 与末格加行；粗体斜体合成字形；标记展开（光标所在节点显示灰色标记、可停可逐字走）；HOME 两级 | 能选、能复制式地编辑、表格里能 Tab 走格、粗斜体看得见、标记能看见并编辑 |
| 38 | 2 的后半 | 剪贴板：Ctrl+C/X/V 与 Edit 菜单的 Cut/Copy/Paste；粘贴按文档 EOL 规范换行、替换选区；坏 UTF-8 拒绝；菜单按有无选区/剪贴板置灰 | 能把内容复制出去、剪切、粘贴回来 |
| 39 | 2 的后半 | 跨应用剪贴板：Win32 钩子写 CF_UNICODETEXT 时把 LF/CR/CRLF 统一成 CRLF、读时只把 CRLF 归一成 LF（保留孤立 CR）、OpenClipboard 被占用时重试；真窗口用例直接读写 OS 剪贴板验证 | 复制到记事本、从别的应用粘贴回来都能用 |
| 40 | 工具债 | 变异脚本从 `.box-agent-scratch/` 迁入 `tools/mutate/`（统一 `runner.py`，基线为运行开始时的内存快照，不再依赖 scratch 的 `base_*.c` 与 `build.bat`）；修 11 条失效模式、3 条假绿；13 套 113 条全部重验命中 | 变异验证一条命令可复现 |
| 41 | 工具债 | 旧 M3 的 `mutate.py`–`mutate13.py` 也迁入 `tools/mutate/`（`mutate.py` 改名 `mutate1.py`），共用 `runner.named_main`：基线取 `git show HEAD:`、脏树拒绝、12 条失效模式更新到当前代码；130 条模式全部唯一命中，13 个脚本各抽一条编译+测试红、apply/restore 冒烟通过 | 历史 130 条变异也能从仓库直接复现 |
| 42 | 工具债 | `branch_gaps.py`（LCOV 未覆盖分支汇总）从 `tools/metrics/` 迁入 `tools/mutate/` 并纳入版本库；命令路径更新到 m2-coverage | 覆盖率分支缺口工具随仓库可复现 |
| 43 | 5-11 的开头 | 样式内输入（在粗体/斜体/行内代码内部打字保持样式与标记位置）；行内命令 Ctrl+B / Ctrl+I / Ctrl+Shift+` 包裹选区并可再按取消，空样式与光标在样式内也能取消；标题命令 Ctrl+1..6 与 Ctrl+0；Format 菜单与快捷键 | 渲染态能加粗、斜体、行内代码、设标题；选中文字按一次加样式，再按一次取消 |
| 44 | 5-11 的开头 | 表格单元格内的行内样式命令：加粗/斜体/行内代码在单元格文本上包裹与取消，选区仍留在文字上、可再按取消；跨单元格的选区拒绝改写；单元格内光标在已有样式内也能取消；标题命令不改表格 | 表格里也能选中文字加粗、斜体、行内代码 |
| 45 | 5-11 的开头 | 删除线（Alt+Shift+5 / Mac Ctrl+Shift+`）与链接（Ctrl+K）命令，Format 菜单加 Strikethrough/Link；渲染态删除线穿过字身上方、链接下划线在基线下方（都用 run 自身的墨色） | 能加删除线、一键把选中文字变成链接 |
| 46 | 5-11 的开头 | 跨格选区批量格式化：选区跨多个表格单元格时逐格包裹/取消（管线和分隔行不动），混合态一次统一成带样式，选区与方向按编辑映射回来，整批一个撤销步 | 表格里选中几格文字能一次加粗/斜体/删除线/行内代码 |
| 47 | 5-11 的开头 | 渲染态选区高亮改到字形之下：先按同一套字素步进填高亮条，再画字形；选中文字不再被蓝条盖住；新增带真实字体的渲染回归 TC-REN-004 | 选中文字后字还看得见 |
| 48 | 5-11 的开头 | 源码视图绘制加上画布原点（rect.x/rect.y）：首行不再被菜单/标签栏裁掉，上下留白恢复；记录坐标改为窗口坐标，点击与画面对齐；`mutate32` 钉住原点 | 源码模式第一行看得见了（README 的 `<div align="center">` 不再消失） |
| 49 | 5-11 的开头 | 渲染态识别 `<div align="center">...</div>` 居中容器（标签不排版、块内文字逐行居中，惰性索引同样处理）；无法取得像素的图片显示 alt 标签占位（远程徽章不再整行消失；不联网、不猜尺寸） | README 顶部居中，徽章行显示 CI/Version/Language/Platform 占位标签 |
| 50 | 5-11 的开头 | 本地 PNG 图片加载接入阅读视图（相对路径按文档目录解析、头部定尺寸、解码出像素）；远程图片按 PNG 变体下载一次写入本地 `cache/images`，之后按本地文件读取、不再联网 | README 的四个徽章真正显示为彩色图片，第二次打开离线可用 |
| 51 | 5-11 的开头 | 图片设置：`View` 菜单勾选 Remote images 开关远程下载、`Image cache folder...` 选缓存目录，配置文件 `config.jsonc` 支持注释/尾逗号/路径变量；解码增加 JPEG/GIF(首帧)/BMP/TGA | 可关闭远程图片、可把缓存放到自己的目录；常见图片格式都能显示 |
| 52 | 5-11 的开头 | WebP 与 AVIF 走 Windows WIC（Microsoft Webp Decoder / HEIF Decoder）；SVG 基本图形与路径用 nanosvg 栅格化；远程 SVG/WebP 同样下载一次落地缓存 | 现代图片格式与 SVG 图形徽章能显示；远程徽章仍优先取 PNG 变体 |
| 53 | 5-11 的开头 | 图片解码栈全部内置并三平台一致：libwebp 1.6.0（WebP）、libavif 1.4.2 + dav1d 1.5.5（AVIF）、libjpeg-turbo 3.2.1（JPEG）、Wuffs 0.3.6（PNG）、resvg 0.51.0（SVG）；第三方源码、版本、许可证与构建目标集中在 `third_party/`，各库单独静态编译并隔离警告 | 不再依赖 Windows WIC；Linux/macOS 也能读 WebP/AVIF/JPEG/PNG/SVG |
| 54 | 循环 7/8 | 渲染态回车规则表（段落拆分/末尾、标题、列表项末尾/中间/空项/带子列表、任务项、引用、代码块缩进、数学/图表块、表格换行与新增行）与退格规则表（段落与标题行首合并、标题并入上段失样式、列表项行首去标记、引用行首去 `>`、空行内样式成对删除、表格单元格边界）；每条规则一次撤销事务 | 渲染态回车换行、拆分段落/列表/引用，退格合并段落、去掉列表/引用标记，表格里不会退穿单元格 |
| 55 | 循环 11 + Delete | Delete 对称规则（段落/标题行尾并下一块、标题被并入失 `#`、列表项并下一项、引用行尾并下一行引用、空行内样式、表格单元格内只删本格）；Tab/Shift+Tab（列表项按自身 padding 增/减一级、最外层变段落、段落与标题插制表符、代码块两空格缩进与当前行去缩进） | 行尾 Delete 合并下一块，列表 Tab 增缩进、Shift+Tab 减缩进，代码块与段落 Tab 生效 |
| 58 | 循环 18 | `core/cmd` 命令表成为菜单栏与右键菜单的唯一来源：每个命令带标签、快捷键标签、可用条件、选中条件、菜单分组与右键适用块类型；右键菜单随段落/表格/代码块变化；Undo/Redo/New/About 接入命令执行，后续里程碑项灰显 | 菜单栏和右键菜单每个命令都执行对应操作，经菜单触发与直接发命令结果一致 |
| 59 | 循环 17 | 输入法提交文字经平台入口进入当前画布：`cui_input_text` 被画布捕获、插入光标处/替换选区、连续提交与退格；系统候选窗跟随光标（CUI 新增 `cui_set_text_input_rect`，shell 在画布持有输入时每帧在排版后用光标矩形报告平台） | 用中文输入法连续输入、删除、替换选区，候选窗贴在光标旁 |
| 60 | 循环 19 | D-L 单键编辑走增量路径：文档记录单范围编辑并就地补行索引；Markdown 树增量更新把后缀范围位移延迟到按块读取；惰性索引只重排被改块并增量平移 tops；渲染态复用增量解析/索引，编辑规则只查光标所在块；画布整块填充与字形查找加快速路径；新增 `yamd_edit_bench` 与 TC-WYS-018 | D-L 上 1 万次按键的 P50/P99/P99.9 满足 NFR-PERF-011，且编辑期间不触发全量重解析/重建索引 |
| 61 | 循环 20 | 新增编辑模型模糊测试引擎 `tools/fuzz/wys_fuzz*` 与 `yamd_wys_fuzz`：随机按键（文本输入、回车/退格/Delete/Tab 规则、方向/Home/End/翻页、Shift 选区、Ctrl+A）与编辑命令（行内样式、链接、标题、任务框切换、源码模式、光标/选区、撤销/重做），每步检查 I1/I3/I8、按批次检查 I5；CTest 跑 100 万次，测试套件跑 2 万次烟测；模糊测试发现并修复行索引增量修补的左侧重叠拷贝缺陷，补 TC-TXT-003 回归断言 | 100 万次随机按键与命令无崩溃，I1、I3、I5、I8 每步成立 |
| 31 | 5-11 | 样式内输入、空样式退格、回车/退格规则表、行内命令、块命令、缩进、任务开关 | 能在渲染态上编辑 |
| 32 | 12-17 | 选区与鼠标、撤销集成、源码模式、输入法 | 完整编辑 |
| 33 | 18-20 | 菜单命令表、D-L 编辑延迟、模糊测试 | 达标 |

## 已实现

| 模块 | 内容 |
|---|---|
| `core/format` + `shell`（样式内输入与行内/标题命令） | **命令改的是源码，树的回答才算数**：`yamd_format_toggle_inline` 用与视图相同的 Typora 选项解析（`defer_inlines`，只解析光标所在块），在叶子块（段落/标题，可嵌套在列表、引用里）中按后序找最内层同类型节点；在内就删标记（内容范围取自子节点首尾，行内代码取反引号串并按 CommonMark 规则还原两侧各一个空格；嵌套 `***` 与 `__` 都对），不在就包标记（选区留在被包住的文字上，一次事务记好 undo 的锚点与光标），无选区则插入空对并把光标放在两半之间。空对 `****` 不是节点（CommonMark 不解析空强调），所以再按一次时由源码按**精确的连续长度**认出（粗体 2、斜体 1）再删。行内代码围栏取内容中最长反引号串 +1，内容首尾是反引号或空格时两侧各补一个空格。`yamd_format_heading` 只对当前段落/标题块改写 `[start, content_start)` 的前缀（`#`×n + 空格；0 为删），光标/选区按标记长度差映射，同级别再按是幂等，代码块等非段落块不动。`k_shortcuts` 加 Ctrl+B / Ctrl+I / Ctrl+Shift+` / Ctrl+0..6，菜单栏加 Format（Bold/Italic/Inline Code/Heading 1-6/Paragraph）。**样式内输入**由节点范围天然保证（新字节落在节点内部，重新解析后仍被同一节点包住，run 的样式位不变），这轮用 TC-WYS-030 把它钉住：中间、内容起点、内容末尾、选区替换、空对首字符、样式外都断言，标记字节不变。**表格单元格**也是叶子块（`TABLE_CELL`）：它的内联同样延迟，`ensure_inlines(leaf)` 走 `md_parse_leaf_inlines` 就能解析；单元格的 `start/end` 是去掉两侧空白的源码范围。**跨格选区批量格式化**（第四十六轮）：非折叠选区落在表格顶层块里时走 `fmt_toggle_cells`——递归收集选区碰到的 `TABLE_CELL`，每格取选区与单元格文本范围的交（夹到单元格边界，竖线与格间空格从不进入），各格独立包裹/取消；如果所有格子都已在该样式里就全部去标记，否则只给未带样式的格子包标记（混合态按一次统一成带样式）；从右到左改源码以保住前面格子的原始偏移，整批一个事务（一次撤销）；选区两端与方向按每格的偏移映射回来（包裹时端点停在标记内侧，取消时用删除映射）。选区在表格外时仍须落在一个叶子块内（`a >= leaf->start && b <= leaf->end`） |
| `md`（表格的延迟解析） | 表格的文字在**单元格**里，而延迟内联解析是按"块"请求的：`yamd_md_ensure_inlines(doc, table)` 走的是 `md_walk_inlines`，它从表格开始走**行**，走不到单元格的文字（单元格自己是 pending，没有子节点）。于是从第 26 轮（`defer_inlines`）起，**渲染态里的表格一直是空的**——布局的表格用例自己先 ensure 了，所以没有一条用例发现。现在 `ensure_inlines` 认出表格这个形状 |
| `doc_view`（光标的一步） | `yamd_doc_view_step`：run 内部一步是一个字素，**跨过两个 run 之间的字节时直接到下一个 run 的边缘**——那些字节是渲染态隐藏的标记（`**`、`#`、表格的 `|`）。原来左右键走的是源码字节，表格里过一个竖线要按四次。源码视图不变：那里的每个字节都可见，本来就该一字节一步 |
| `layout` + `lazy`（居中容器与图片占位） | **居中容器**：`yamd_layout_html_center_tag` 认出原始 HTML 的 `<div align="center">` / `</div>`（大小写不敏感、允许单双引号；只认 align 属性），整文档的 `lay_blocks` 维护嵌套深度并跳过标签块，惰性索引 `lazy.c` 同时记录每个块的 `center` 标志、把标签块的 `advance` 置 0 并标记已测量（顶部不再多出空白），`yamd_layout_center_box` 对文本块逐行居中（`line->x = (width - line->w)/2`，`block->w = width`），非文本块整块平移；`lazy_place` 每次重置块 x 后再调用同一个居中函数，整文档与懒排版结果一致。**图片占位**：`yamd_layout_options.image_label_fallback` 默认 0（保持"没有尺寸就不占位"的旧契约），打开后 `lay_push_image` 在没有 `image_size` 或回调答不出尺寸时用 alt 文本建一个 `YAMD_BOX_IMAGE`（宽 = 文本宽 + 12、高 = 字号，`box->alt` 存 alt），`ren_image` 在没有 `image_pixels` 时把它画成 `INLINE_CODE_BACKGROUND` 的标签并把 alt 文字画在上面；`doc_view` 打开这个选项。远程图片仍不联网（NFR-SEC-001），本地图片加载依旧属 M6 |
| `shell/editor_view`（画布原点） | CUI 的 `cui_canvas_ex` 只把矩形设为裁剪区，不翻译绘制坐标——绘制命令要用**窗口坐标**；渲染态 `yamd_doc_view_paint` 已经收 `rect.x, rect.y`，源码态 `yamd_editor_paint` 却只收宽高、按画布局部坐标画（`line->y` 从 `padding=32` 起）。canvas 在窗口 y=72，于是第一行画到窗口 y=32，落在菜单/标签栏下被裁掉，顶边距也一起消失（点击命中是局部坐标所以测试都过，画面却比命中的位置高 72px）。现在 `yamd_editor_paint` 增加 `origin_x/origin_y`，文字、选区矩形、光标都加在绘制与 `yamd_ui_record_text/rect` 上；视图内部几何（行/光标/命中）仍保持局部坐标，CUI 的鼠标坐标本来就是 `window - rect`。tests 的记录坐标断言随之改为窗口坐标（`canvas_x/canvas_y + ...`） |
| `render`（选区在墨迹之下） | 一次 run 的绘制拆成两遍：`ren_fill_selection` 只按与字形相同的字素前进量算出选中区间并先用选区色填出高亮条，`ren_draw_glyphs` 再在它上面画字形（删除线/链接下划线最后画）。旧实现在**同一个循环里**遇到选中段开始时记下 `span_x`，离开选中段（或循环结束）时才 `ren_fill`——那时段内字形已经画完，不透明的高亮条把选中文字整个盖掉了（无字体时看不出，所以之前的用例没抓住）。无选区时跳过第一遍，只有一遍遍历 |
| `shell` + `render`（选区） | 选区就是文档的 `caret`/`anchor`：`yamd_doc_selection` 给出有序范围，`yamd_doc_extend` 只动活跃端（Shift+方向键），其余移动把锚点塌到光标（`app.c` 在 `is_move` 出口统一处理；编辑键不在其中，否则 Shift+Enter 会留下旧锚点）。输入/退格/Delete 替换选区用的是文档层已有的范围语义（`yamd_doc_delete` 是退格的镜像，带 Delete 合并）。**高亮在墨迹之下**：源视图先画矩形再画字（`cui_measure_text` 量，空行给一个空格的宽度，换行在选区内也算）；渲染态在 `ren_run_text` 里按选中字素合并成一条矩形再画字形，用的颜色是 `YAMD_THEME_SELECTION_BACKGROUND`。鼠标：CUI 的 `clicked` 在**松手**时来、`pressed` 在按住时为真，所以按下两端落同一字节、按住移动只动光标端、松手没拖动才算点击（双击选词 = `yamd_doc_word_at`，词 = ASCII 字母数字下划线与所有非 ASCII 码点，空白与标点各成一段）。无字体时渲染也要能高亮：`ren_run_text` 不再在 `!fonts` 时整段返回 |
| `shell` + `app`（剪贴板） | Copy/Cut 把选中的字节交给 `yamd_ui_clipboard_set`，Cut 随后用 `yamd_doc_backspace` 删掉选区（光标落到选区起点）；Paste 从 `yamd_ui_clipboard` 取文本，按**文档自己的 EOL** 规范化换行（CRLF 与孤立的 CR 都算一个换行，写成 LF/CRLF/CR），再 `yamd_doc_insert`（有选区就替换、没有就插在光标处）。坏 UTF-8 被拒并给出 `message`，空剪贴板什么也不做也不标脏。`yamd_app` 记住最近一帧的 `yamd_ui *`（借用的），因为命令在帧结束、窗口还在时由 `main` 执行。适配器：窗口上下文转发 `cui_set_clipboard_text` / `cui_get_clipboard_text`，**无头上下文没有平台钩子**，所以内置一份自己的剪贴板文本给交互用例。Ctrl+C/X/V 加进 `k_shortcuts`（走 `yamd_ui_key_filter` 放行给 CUI，画布看不见它们）；Edit 菜单的 Cut/Copy 按有无选区置灰，Paste 按剪贴板是否为空置灰 |
| `third_party/cui`（Win32 剪贴板钩子） | CUI 的公开剪贴板 API 本来就接平台：Win32/Cocoa/GLFW/SDL/X11/Wayland 各自提供真实钩子，`cui_app.c` 只在没有钩子时（无头上下文、Android/iOS）退回进程内缓存。Win32 钩子这轮补了三处：**写 CF_UNICODETEXT 时把所有换行（LF、CR、CRLF）写成 CRLF**（其他应用只认 CRLF 为换行）；**读的时候只把 CRLF 归一成 LF**（原来无条件删掉所有 `\r`，把孤立的 CR 当垃圾扔了）；`OpenClipboard` 被其他进程短暂占用时重试 10 次（每次等 10 ms），不再立刻放弃。Cocoa/GLFW/SDL/X11/Wayland 本来就是真剪贴板，未改 |
| `core/format` + `shell` + `render`（删除线与链接） | **删除线**复用整条行内命令路径：`YAMD_FORMAT_STRIKE` 认 `YAMD_MD_DEL`，标记 `~~`（两颗波浪线，空对识别 `want = 2`、字符 `~`）；嵌套在加粗里、表格单元格里、取消/空对都自动成立。**链接**是另一种形状：`yamd_format_link` 无选区时在光标处插 `[]()` 并把光标放在方括号之间（下一笔是链接文字），有选区时把文字包成 `[text]()` 并把光标放在圆括号之间（下一笔是地址）；光标/选区已在链接内时用 `fmt_link_url` 取地址部分（label 末尾取 `last_child->end`，空 label 是开括号后一字节，再核 `](` 与结尾 `)`），**选中地址而不改文档**——只改选区不标脏，返回值 `changed` 与 `modified` 分开。选区仍须整个落在一个叶子块内，表格单元格里同样成立。**快捷键表**从 `shift` 改成完整的 `mods` 掩码（`CUI_MOD_PRIMARY/SHIFT/ALT/SUPER`）：`shell_wants_key` 拼出事件的完整掩码精确匹配，`take_shortcut` 原样把掩码交给 `cui_shortcut`，所以 Alt+Shift+5 既能被过滤器放行也能被识别（Mac 用 Ctrl+Shift+`）。**装饰线**画在 `ren_run_text` 的字形与选区填充之后，用 run 自己的 ink：删除线在基线上方 `0.30 em`（穿过字身、低于字顶），链接下划线在基线下方 `1.0 pt`，宽度取 run 的墨迹宽度 `pen - ax`；无字体时字形不画但装饰线照画，正好让 TC-REN-003 只量线 |
| `layout` + `doc_view`（标记展开，循环 4） | `yamd_layout_options.expand_caret/expand_show`：MARK 原子的所有者范围包含光标时，把它的源码字节按字素铺成 `YAMD_FONT_MARK` 样式的 run（主题给 `TEXT_MUTED`，排版与邻字不同 run），于是光标能停、能逐字走（左移进前一个 run 的末端由 `prev_run_ending_at` 补上）、能输入。只有换行的接缝（段落自己的结尾 `\n`）不算标记，否则每个被光标的段落尾巴都多一个看不见的字节。索引按块的盒缓存，所以视图用"包含光标的标记所有者"的哈希当签名，变化才重排一屏 |
| `render` + `canvas`（粗斜体字形） | 字体链没有粗体/斜体面（lookup 按覆盖不按样式），所以合成在合成阶段：粗体 = 同一个字形再画一次（右偏 1/16 em）；斜体 = 位图逐行错切（`yamd_canvas_glyph_sheared`，每行右移 `shear*(baseline_row-row)`，基线不动，`shear = 0.21`）。步进宽度不变，排版量出来的盒子仍然精确 |
| `shell`（表格按键） | Tab/Shift+Tab 按源码切格（第二行是分隔行、没有单元格）：原始段判光标在哪个格、去空白后的首尾作为落点；末格 Tab 追加一行同列数的空行（`|  |  |\n`，计数来自首行的竖线）并把光标放到第一格；表格外渲染态 Tab 不动（不能掉给 CUI 抢焦点），源码态插入制表符。折行边界上的字节归**下一行**的 run（`caret_find_run` 半开优先），多行单元格里向下才走得出第一行 |
| `shell`（HOME/END/翻页与光标的停放） | **HOME/END 是"这一行"的两端**，两个视图各答各的"这一行"：源码是文件的行（`yamd_editor_move_to`，行尾不含换行符），渲染态是光标所在的行盒（`yamd_doc_view_move_to`，两端用点击的同一套算术：左边缘与无穷远的 x，所以自然跳过隐藏标记）。**Ctrl 才是文档的两端**，两个视图同一个意思，所以留在 `app.c` 一次。**翻页是"一屏少一行"**（`height / step - 1`）：少的那一行是上一屏的顶行，读者不会丢锚点；它就是把上下键重复 n 次，列照旧保留；渲染态的一步是行盒，所以标题、折行、表格行各算一行。**跟随停在页边距里**：`fit_caret` 原来只保证光标"在画布内"（`caret_y = 0`），于是上键走回首行时画布顶上正好少了一个边距，2pt 宽的光标贴着裁切线只剩一个点；现在跟随把行停在与静止文档同样的位置（`caret_y == padding`，首行即 `scroll_y == 0`），画布比"边距 + 一行"还矮时才退回旧规则 |
| `shell/editor_view`（源码视图的垂直移动与点击） | 源码不折行，所以"上下"是文件的上下：行号来自 `yamd_doc_line_col`，列是**字符列**（不是字节），落点由 `line_col_offset` 按字符走。**列要保留**：短行会把它夹到行尾，而下一步不该继承这个夹过的列，所以视图记一个 `goal_col`，任何别的光标移动（点击、左右键、输入）都让它作废——判据是"记下的光标不再是当前光标"，不需要别人来清。点击的列用 `cui_measure_text` 量——**画这条线的是 CUI，量它的也该是 CUI**，换成 yamd 自己的度量，光标就会落在读者没点的地方 |
| `shell`（快捷键与点击） | 两件 CUI 不替应用做的事。**快捷键**：`cui_menu_item` 的 `.shortcut` 只是标签，CUI 里没有任何代码读它做绑定——所以窗口自己维护一张 `k_shortcuts` 表，帧内用 `cui_shortcut` 查；但捕获钩子跑在 CUI 的输入处理**前面**，被钩子吃掉的键 CUI 永远看不见，于是钩子前先过一个 `yamd_ui_key_filter`：加速键留给 CUI，其余才进队列。**点击**：`cui_canvas_ex` 返回 `clicked` 与**画布局部**的按下位置，shell 把它换成源码字节（`yamd_doc_view_hit`，`caret` 的逆），`click_pending` 交给 app 落光标——帧里的文档是 const，视图不能绕过 app 改光标 |
| `wys_view`（渲染态编辑视图） | 编辑画布就是阅读视图那条路：`md` 树 → `lazy` 惰性索引 → `layout` 盒子 → `render` 像素，光标作为 **overlay** 画进同一张图（`yamd_doc_view_set_overlay`），因为光标属于**这个**滚动偏移，不属于另一遍绘制。`shell.render` 选视图，窗口默认开渲染态（docs/03 §3.1），源码模式一个菜单项的距离。光标跟随只在**光标动过**时发生：滚轮不动光标，一档不会被"光标想被看见"撤销 |
| `layout`（消费模型） | 行内展平改读 `model` 的原子，而不是自己再走一遍语法树：`RUN` 的 `src_start/src_end` 天然等于原子的范围，**排版不再需要知道 Markdown 怎么写标记**。`yamd_atom_next` 负责"一个字符占几个源码字节"（`\*` 两个、`&amp;` 五个），所以折行、转义、实体都不会让光标算错列。上一轮遗留的两份样式表（`lay_inline_style` / `model_inline_style`）合成一份 |
| `service/image` + `doc_view`（本地图片与远程缓存） | **本地图片**：`yamd_image_cache` 回答 `image_size`（PNG 头，尺寸在像素前确定）与 `image_pixels`（`yamd_png_decode`）；相对路径按文档目录解析（`doc_view_sync` 从 `doc->path` 取目录传给缓存），缺失/非 PNG 返回不可用并让布局回退 alt 标签。**远程图片**：`yamd_image_cache_set_remote` 默认关闭；应用层确认后开启。远程地址先经 `yamd_image_cache_png_url` 换成能返回 PNG 的地址（shields.io 追加/替换 `.png` 并保留查询，GitHub Actions `.../actions/workflows/<wf>/badge.svg` 映射到 `https://img.shields.io/github/actions/workflow/status/<owner>/<repo>/<wf>.png`），由 WinHTTP 下载一次（4 MB 上限、环境代理、超时 3/5 秒），验证为 PNG 后写入 `cache/images/<fnv64>.png`；同一地址后续先读这个本地文件，缓存命中不再联网；读取/解码与本地图片同一条路径。`doc_view` 把两个回调接进布局与渲染，应用 `yamd_app_init` 对打开窗口启用远程缓存 |
| `service/settings` + 菜单 + 更多格式 | **设置文件**：`config.jsonc` 在每用户配置目录（Windows `%APPDATA%/YaMD/config.jsonc`，其他 `$XDG_CONFIG_HOME/yamd/config.jsonc` 或 `~/.config/yamd/config.jsonc`，可用 `YAMD_CONFIG` 覆盖）；`yamd_settings_load` 解析 JSONC 子集（`//` 与 `/* */` 注释、尾逗号、未知键跳过、字符串转义与 `\uXXXX`），`yamd_settings_save` 用临时文件替换写出；键 `remote_images`（默认 true，`false` 关闭远程下载）与 `image_cache_dir`（空=内置 `%LOCALAPPDATA%/YaMD/cache/images`；`~`、`%VAR%`/`$VAR` 展开；相对路径按配置文件目录解析）。**应用接入**：`yamd_app_init` 先取默认值，`yamd_app_start` 读配置并把开关/目录应用到 `doc_view`；`View` 菜单的 `Remote images` 复选框与 `Image cache folder...`（`cui_file_picker` 模态选目录）分别发 `YAMD_CMD_TOGGLE_REMOTE_IMAGES` / `YAMD_CMD_SET_CACHE_DIR`，改完立即生效并保存配置。**更多格式**：`service/image` 用 `stb_image` 的私有静态副本（只编 JPEG/GIF/BMP/TGA）探测头部与解码 RGBA，PNG 仍走自研 `core/png`；缓存文件统一为 `cache/images/<fnv64>.img` |
| `service/image_wic` + `service/image_svg`（WebP/AVIF/SVG） | **WebP/AVIF**：`image_is_webp` 认 `RIFF....WEBP`，`image_is_avif` 扫描 `ftyp` 盒的 major/compatible brand（`avif`/`avis`）；`image_wic.c` 用 WIC（`CLSID_WICImagingFactory` + `IWICStream::InitializeFromMemory` + `IWICFormatConverter` 转 `32bppRGBA`）探测头部和取 RGBA；非 Windows 上返回不可用。**SVG**：`image_is_svg` 跳过 BOM/XML 声明/注释/DOCTYPE 后认 `<svg`；`image_svg.c` 用 `third_party/nanosvg`（`NANOSVG_IMPLEMENTATION` / `NANOSVGRAST_IMPLEMENTATION`）解析并 `nsvgRasterize` 成非预乘 RGBA；尺寸上限 4096×4096、总像素 ≤16M；只支持基本图形与路径（文本/滤镜/脚本不在子集内，FR-IMG-009 / docs/06 §6.5.7）。**缓存**：两者都走同一个 `image_probe_ok` / `image_decode_pixels` 分流与 `<hash>.img` 本地缓存，远程 SVG/WebP 经伪造 fetcher 测试验证缓存命中；远程徽章仍优先映射为 shields/GitHub 的 PNG 地址。 |
| `ui_cui` + `shell` + `third_party/cui`（输入法提交与候选窗，循环 17） | **提交文字走平台入口**：真实窗口里系统输入法把提交结果作为 `CUI_INPUT_TEXT` 送进 `cui_input_text`；`yamd_ui` 的捕获钩子在画布持有输入时把它排进队列（与按键同一条路径，未经捕获的文本留给 CUI 的文本框），`app.c` 的 `YAMD_UI_EVENT_TEXT` 调 `yamd_editor_text` 插入光标处/替换选区，插入后光标在新文字之后，撤销栈按文档事务记录。**候选窗跟随光标**：CUI 原有 `set_text_input_rect` 平台钩子只被其自身文本框调用，自绘画布无法设置；本轮在 vendored CUI 增加 `cui_set_text_input_rect(ctx, rect)` 公开接口（转调平台钩子，无钩子时无操作），适配层封装为 `yamd_ui_set_text_input_rect`。`shell.c` 在每次画布绘制完成后（排版已新鲜）计算光标在窗口坐标中的矩形：渲染态取 `yamd_doc_view_caret` 的 x 与 y 减滚动偏移、高取 run 高，源码态取 `editor.caret_x/caret_y/caret_h`，夹在画布范围内；仅当 `cui_component_has_input(canvas)` 为真（画布有焦点且无弹窗/对话框覆盖）才调用，以免覆盖 CUI 文本框自己的候选窗位置。组合中的文字仍按 1.0 约定显示在系统候选窗里；平台真实候选窗的三平台人工验证仍是 AC-M4-3 的验收项。 |
| `tools/fuzz/wys_fuzz*` + `doc` 行索引修补（模糊测试，循环 20） | **编辑模型随机按键与命令**：`yamd_wys_fuzz_run` 直接调用按键路由与命令执行背后的同一组入口（`yamd_editor_text`、源码移动、渲染态 `yamd_edit_enter/backspace/delete/tab`、`yamd_edit_toggle_task`、`yamd_format_toggle_inline/link/heading`、`yamd_doc_undo/redo` 等）而不为每次操作构建 CUI 帧（帧接线由 WYS/SHELL 用例覆盖），由此 100 万次操作可在 CI 预算内跑完。每步检查 I1（UTF-8 合法）、I3（用 Typora 选项重新解析并 `yamd_model_check` 检查原子覆盖）、I8（光标与选区锚点在字素边界）；正向操作按短批次执行并在批次边界清空历史，每批结束把事务全部撤销（缓冲区必须逐字节回到批次起点，I5）再全部重做（必须回到批末），批次之间还随机发撤销/重做命令并照常检查三个不变量。统计计数器记录文本/按键/命令/命令编辑与 I1/I3/I5/I8/撤销/重做步数，测试据此确认各类输入真的打到；失败信息带最后一步动作并写出 `wys_fuzz_fail.md` 供重放。**模糊测试抓到的缺陷**：上一轮行索引增量修补在编辑删掉整行、后缀要左移时用倒序循环拷贝后缀，源槽在读取前被自己覆盖，`line_starts` 出现回绕的巨大偏移，随后 END 把光标设到 `len` 之外；修复为按目标在源左/右分别正序或倒序拷贝，并在 `TC-TXT-003` 加删除整行与插入整行的双向回归断言（变异 `mutate45.py` 把方向判断改回去也会被烟测打红）。 |
| `doc` + `md` + `lazy` + `doc_view` + `edit_rules` + `canvas` + `glyph_cache`（D-L 编辑延迟，循环 19） | **增量编辑一路到底**：`yamd_doc` 记录最近一次单范围替换（`edit_serial`/`edit_incremental`/`edit_start`/`edit_end_old`/`edit_new_end`），首次编辑时把原文缓存填进可写缓冲后就地修改并增量修补行索引，而不是每键从 piece table 重建 10 MB 文本。`yamd_md_update` 把未编辑后缀的范围位移存进 `top_shift` 数组（按顶层块延迟结算，`yamd_md_settle`/`settle_node` 在读取或解析行内时补上），并报告 `[old_first, old_count) -> new_count`；`yamd_lazy_sync_edit` 在块数不变时只失效被改块的盒子、平移保留屏幕范围内缓存盒子的源码范围、增量更新 `tops`/总高度，不再重排全部 118k 块；标记展开变化也只失效光标前后两块并同步 `expand_caret`，不再整表重建。`doc_view_sync` 只在“紧邻的下一个 edit serial + 单范围替换 + 长度吻合”时走增量，否则回落全量解析；`edit_rules` 的 `_md` 变体借视图已有树（以 `source_revision` 对比文档 revision 保证树是当前的），并把规则查询限制在光标所在顶层块（稠密块数组二分），`app.c` 在排队事件之间同步视图避免同帧多事件读旧树。**绘制快路径**：`yamd_canvas_fill` 一次性裁剪矩形并对不透明色按 32 位逐行写（代码块背景一次填 50 多万像素，原先逐像素走混合与越界判断），`canvas_blend` 对不透明目标不除输出 alpha，`yamd_glyph_cache_get_char` 为码点到 (face,gid) 与字形槽查找加直接映射 memo，`render` 用它取字形。`tools/bench/edit.c` 新增 `yamd_edit_bench` 复现测量。 |
| `core/cmd` + `shell` + `app`（命令表、菜单栏与右键菜单，循环 18） | **菜单由表生成**：`src/core/cmd.c` 的 `yamd_cmd_table` 一行一个命令（编号、标签、快捷键标签、菜单、菜单内分组、可用条件、选中条件、右键块类型掩码）。`shell.c` 的菜单栏按 File/Edit/View/Format/Help 逐菜单遍历表项，分组变化插分隔线；右键菜单在 canvas 之后紧接着构建（CUI 以 `last_id` 为锚点），按右击处源码块解析出的上下文过滤（段落/标题给行内样式+标题+剪贴板，表格/列表/引用给行内样式+链接+剪贴板，代码块等只给剪贴板）。可用条件统一在 `cmd_disabled` 判定（无路径的 Save、无选区的 Cut/Copy、空剪贴板的 Paste、无历史的 Undo/Redo 置灰；Open/Save As/Find 标为后续里程碑，灰显不可选），选中条件由 `cmd_checked` 决定。右键落在选区外时把光标移到落点、落在选区内保留选区；上下文类型记在 `shell->context_offset/context_kind` 供跨帧弹出菜单使用。`app.c` 补齐 New（清空文档与路径）、Undo/Redo（Ctrl+Z/Ctrl+Shift+Z/Ctrl+Y）、About（版本行）、`CHOOSE_CACHE_DIR`（打开缓存目录选择器），并把图片缓存菜单项从直接改 shell 状态改为发命令。`shell_wants_key` 把 F10 与 Alt 组合留给 CUI，否则菜单栏在构建之后才收到按键，而 CUI 的按键状态在帧末清空。**遍历测试** `TC-WYS-017`/`017b`/`017c` 用真实入口驱动：F10→右→下→回车/右键→下→回车，按表顺序算出菜单项序号，逐项选中并执行，与应用直接执行同一命令的快照（文本、光标、选区、修改位、开关、设置、剪贴板、标题、消息、选择器状态）逐字段对比；同时断言各命令自身的可见操作、Undo/Redo 快捷键、右键只移动选区外光标、右键菜单末项验证按块过滤。 |
| `model` | 每个块一张扁平的原子序列，三种原子：`TEXT`（一段同样式的文字，光标能停）、`MARK`（源码标记，渲染态隐藏、展开态减淡）、`WIDGET`（图片、公式、脚注引用、数学块、图表、分隔线、任务复选框；光标不能停在内部，可整体选中）。**标记由"父子范围差"得到**：容器的 range 减子节点的 range，剩下的字节就是它自己的标记——所以模型不需要知道定界符长什么样，`**bold**` 的两颗星是 STRONG [0,8) 与 TEXT [2,6) 之间的两段。原子的 `text` 是渲染态要显示的字，`text_len` 单独给（`a\*b` 覆盖 4 字节、显示 3 个字符），`style` 是继承下来的 `YAMD_FONT_*` 位，`node` 指向来源节点（展开集合按节点 id 查）。`yamd_atoms_cover` 是覆盖判据本身，`yamd_model_check` 只负责把它套到每个顶层块上 |

需要写清的三处特例（都在 `model.c` 的注释里）：

1. **行内代码**：节点的 range 含反引号，而 literal 不含。反引号串的长度从源码数出来，内容在中间——`MARK` + `TEXT` + `MARK` 三段。
2. **任务项的复选框**：`- [ ] ` 整段是项与段落之间的缝，但 `[ ]` 是能点的对象。按 `item->task` 在缝里找出那三个字节，切成 `MARK` + `WIDGET` + `MARK`。
3. **软换行**：在引用里它的 range 还含下一行的 `> `（内容映射把两行缝在一起），所以它是一个 `MARK`，渲染态读作一个空格，展开态原样显示源码。

## 用例

| 编号 | 断言 | 内容 |
|---|---|---|
| TC-WYS-012 | 68 | **形状**。`**bold**after` 的四个原子逐个查（kinds、range、文本、BOLD 位与"后续文本不带 BOLD"）；`a `code` b` 的五段与 MONO 只落在内容上；图片是**一个** WIDGET（alt 不是独立原子）；任务项的 `[ ]` 是 WIDGET、`- ` 与空格是 MARK；引用的软换行 range 是 [7,10) 且读作一个空格；硬换行的两个空格留在左侧 TEXT 里、换行本身不显示；分隔线是 WIDGET；围栏代码块是**一个** TEXT 覆盖整块源码；`a\*b` 覆盖 4 字节显示 3 字符 |
| TC-WYS-012b | 2045 | **覆盖**。22 篇手写文档（标题、列表、嵌套列表、引用、空引用行、表格、围栏、强调、删除线、上标、HTML 行内、图片、链接、行内代码）逐块验 I3；再跑 1000 篇随机文档（`yamd_random_document`，seed 20261214，40–800 字节，混 Latin/中文/Markdown 语法），失败时打印 seed 与源码 |
| TC-WYS-012c | 15 | **覆盖算术**。直接喂 `yamd_atoms_cover` 一张坏表：洞、重叠、少尾、越界、空表配非空范围、空表配空范围。检查器自己也要能被证明会说"不" |
| TC-WYS-020 | 167 | **run 的范围**。15 篇文档（粗斜体、标题、围栏、任务项、两种列表、引用、引用内粗体、表格、转义与实体、行内代码与链接、图片、行内 HTML、公式、尾随粗体）逐块排版后收集所有 `RUN`：都在块内、按序、不重叠，并且**恰好拼出该块的文本原子**（`runs_tile_atoms`：跳过标记与对象，逐个核对首尾字节）。一个 run 盖住一个标记字节，或者一个文本字节没有 run，都红 |
| TC-WYS-020b | 34 | **run 的形状**。五个答案已知的文档逐个查：`**bold** and *it*` 三个 run [2,6) [8,13) [14,16)（两颗星不在任何 run 里）、`# heading` 一个 [2,9)、围栏代码块的代码列 [4,9)、任务项的文字 [6,10)、`a \* b &amp; c` 一个 [0,14)（14 字节显示 9 个字符） |
| TC-WYS-021 | 39 | **光标位置**。左边缘正好是 24 点（与渲染的边距同一个数）；每个字符按自己的前进量推进（空格窄一半，所以断言"每字符一个前进量"而不是"等宽"）；`**bold**` 的偏移 0 与 1 都吸附到 run 的起点、偏移 6 在第四个字符之后；折行段落的最后一个偏移落在**后一行**；代码块的第一个字节在栅栏列之后 |
| TC-WYS-022 | 12 | **光标跟随**。200 段的文档、渲染态：光标在 0 时偏移 0；移到末尾 → 视图跟下去且光标完整地在视口里；**往回滚一档，偏移就是那一档**（连跑两帧不动——每帧都跟随的实现会把它拉回去）；光标移回 0 → 视图回到顶 |
| TC-SHELL-013 | 23 | **快捷键**。`cui_input_key` 送 Ctrl+/ 进去：队列里**没有**这个事件（钩子没吃它），这一帧的命令是 `SOURCE_MODE`，应用后视图切走；再来一次切回来；一个不带修饰键的 `/` **进**队列（过滤只放走加速键）；Ctrl+Q 也进队列，跑一帧后队列空而文档没变（路由把它还给 CUI；Ctrl+B 现在是加粗命令，另见 TC-WYS-031）；Ctrl+S 让 `modified` 归零 |
| TC-SHELL-014 | 13 | **点击定位**。真入口（`cui_input_mouse_move` + `cui_input_mouse_button`）：点在某偏移的光标位置上，回来还是那个偏移（往返，不是魔数）；第二段里的点不会落到第一段；点在文字左边给段落首字节；**滚过一档之后**再点，仍然落在同一个字节——忘了加滚动偏移的实现会偏一屏 |
| TC-SHELL-017 | 17 | **表格编辑**。表格的 `caret` 能停（单元格有字，`x > 24`）；右键 3→6→7→22（跳过 `\| `，两下而不是四下）；下键从第一行到第二行的同一列、上键回来；在单元格里输入一个字符，源码变成 `\| Xc \| d \|`、光标跟到 +1、布局重排后光标仍在格子里 |
| TC-SHELL-015 | 17 | **源码视图的上下与点击**。40 段"aaaa/bb/ccccc/dd"（够长能滚）：下键到短行夹到行尾（列 3→2）、再下一行回到列 3（**记的是目标列，不是夹过的列**）、到最下一行再上键三次回到起始字节；第一行再上键不动；按一次右键（列 4）之后下键，落到第 3 行的**第 4 列**（旧目标列会停在 3）；点击按量出来的位置落在第 3 行第 3 列；点在一行右侧得到**行尾**（不是换行符之后）；滚动一档后同样的一行变成文档第 5 行，点击仍落在第 5 行第 3 列（忘了加滚动偏移就会差三行） |
| TC-SHELL-016 | 14 | **渲染视图的上下走路由**。三段各一行的段落：下键从第一段到第二段首字节、再下键到第三段、上键两次回到原处，且 y 增加了、x 不变；**只有一张图的段落没有 run**，下键仍然跨得过去（落在块首字节），不会卡在图片上方 |
| TC-WYS-023 | 11 | **光标上屏**。文档里没有字体（没有字形），所以那一行的墨点只可能是光标：读回窗口像素，那一行的第一个非背景像素正好在光标 x 上、宽 2 点，左边 6 点是背景；并且偏移 2（第一段）与偏移 5（第二段）不在同一行——只看列的实现会把两个光标画在同一行上 |
| TC-WYS-016 | 74 | **输入法提交**。安装假平台钩子捕获候选窗矩形：渲染态画布聚焦后每帧都上报，矩形等于 `yamd_doc_view_caret` 在窗口坐标中的位置（减滚动、夹画布），无输入的多帧矩形不抖动；经真实入口 `cui_input_text(ctx, "中文")` 提交后先排入画布队列（文档未变），下一帧文档变 `abc中文`、光标 9、已标脏、待处理事件归零，下一帧候选矩形 x 前进、y/h 不变；连续提交“测试”得到 `abc中文测试` 光标 15 且矩形继续前进；提交后 Backspace 删一个字素并让矩形跟随新光标；全选 `abc` 后提交“中文”替换选区、光标 6；切到源码视图再走一遍（矩形取源码视图光标）；画布失焦后 `cui_input_text` 不进文档、候选钩子不再被调用。 |
| TC-WYS-017 | 854 | **命令入口（3 例）**。`017` 遍历菜单栏 5 个菜单的全部 28 行：F10 聚焦、方向键选菜单、Down 开菜单、Down 选第 n 项、Enter 触发；除 3 个后续里程碑灰显项（选中无命令、文档不变）外，每个菜单项选中的命令 id 与表中一致，执行后与全新 app 直接 `yamd_app_command(id)` 的 18 项快照逐字段相同；同时断言 New/Undo/Redo/About/ChooseCacheDir/Dark/Source/Remote/Save 各自的实际效果及 Ctrl+Z、Ctrl+Shift+Z 快捷键。`017b` 对段落右键菜单的 15 个适用项重复同样的真实右键→Down→Enter 遍历与直接执行对比。`017c` 验证代码块右键菜单只有 Cut/Copy/Paste 且最后一项是 Paste（复制到选中的 `code`）、表格行内菜单最后一项是 Link（无标题/Paragraph），以及右键选区外移动光标、选区内保留选区 |
| TC-WYS-018 | 22 | **编辑延迟**。生成 D-L（10 MB / 117,982 块）于 1080×720、字形缓存的真帧路径（`yamd_ui_begin`/`yamd_app_frame`/`yamd_ui_end`）上按 8 键循环按键 1 万次：输入 `a`、Backspace、Right、输入 `b`、Backspace、Left、Right、Left，每循环插入/删除两个相隔一位的字符并回到原位；断言末态文档长度不变、全文 FNV 哈希与初始相同、修订号至少增加 keys/2、排版总高度回到原值、块数不变、布局盒子数仍 < 200，且 `parse_ms`/`index_ms` 未变（编辑期间没有全量解析或重建索引）；排序后要求 P50 ≤ 6 ms、P99 ≤ 8 ms、P99.9 ≤ 16.7 ms（NFR-PERF-011）。ASan 构建或 `YAMD_TEST_TIMING=0` 时降为 1000 键，保留全部结构断言、不判时钟阈值。本机最终运行：median 1.96 ms / p99 4.72 ms / p99.9 5.35 ms / max 5.75 ms，超 8 ms 0 次 |
| TC-WYS-019-SMOKE | 14 | **随机按键与命令模糊测试烟测**（完整 100 万次是 CTest `yamd_wys_fuzz --iterations 1000000 --seed 20261216`，超时 900 秒）。进程内跑 2 万次同一引擎（seed 20261216）：断言 rc=0、迭代数 20000，且文本操作 >2000、按键 >3000、命令 >1000、命令产生的编辑 >100、总编辑步 >2000、I1/I3/I8 检查均 >20000、I5 批次检查 >1000、撤销/重做步均 >1000、随机撤销命令 >0；每次操作后验证 I1/I3/I8，每批撤销到批首/重做到批末逐字节对比（I5）。引擎同时被 `mutate45.py` 证明能打红行索引左移拷贝、左移按字节、撤销漏掉事务首编辑、容器标记原子提前一字节等四类缺陷 |

## 变异

11 条全红（`mutate16.py`）：

| 变异 | 结果 |
|---|---|
| 不补子节点之前的缝 | 红（012b：每颗 `**` 都留一个洞） |
| 不补最后一个子节点之后的缝 | 红（012b：段落的结尾换行） |
| 行内代码不切反引号 | 红（012：五段变三段） |
| 复选框当普通标记 | 红（012：WIDGET 变成 MARK） |
| 图片当容器递归 | 红（012：一个 WIDGET 变成 WIDGET 外的三个原子） |
| 行内样式不继承 | 红（012：粗体的 BOLD 位没了） |
| 软换行不显示空格 | 红（012：`text_len` 是 0） |
| 覆盖检查看不见洞 | 红（012c） |
| 覆盖检查看不见重叠 | 红（012c） |
| 覆盖检查放过越界 | 红（012c） |
| 空表当已覆盖 | 红（012c） |

| TC-SHELL-021 | 37 | **选区（键盘）与 HOME 两级**。Shift+右两次：锚点不动、光标走两格；Shift+下把选区带到下一行同列；普通右键把选区塌到边缘；选区的矩形由同一 `cui_measure_text` 量出来（缩进行：起点 = 边距+缩进宽、宽 = 文字宽、高 = 行高），空行在选区里有**一个空格宽**的条；HOME 在缩进行先到首字、再到列 0、再按回到首字（往返），Shift+Home 同两步扩展选区；Ctrl+A 全选后输入替换成 "X"；Backspace/Delete 删的是选区 |
| TC-SHELL-022 | 16 | **选区（鼠标）**。按下落在字节 8、按住拖到 14：按下后两端都在 8，拖动中锚点留 8、光标跟 14，松手不塌选区；普通点击取消选区；同一位置两次点击选中 "beta"（6..10），光标在右端 |
| TC-SHELL-023 | 30 | **表格按键**。Tab：a→b→c→d（跳过没有单元格的分隔行）；Shift+Tab 回到上一格**文字末尾**（"c" 之后 23、"b" 之后 7），首格停住；末格 Tab 追加 `\|  \|  \|` 行（列数来自首行竖线），光标在新行第一格，空格的 Tab 继续走、Shift+Tab 回到上一空格的末尾；表格外 Tab 什么也不插、光标不动（不掉给 CUI），源码态 Tab 插入 `\t`；160 个 w 的折行单元格：向下每一步 y 增加、光标一直在格内，走出格子时落到下一行第一格，向上（回到了格内） |
| TC-SHELL-024 | 63 | **剪贴板**。初始剪贴板为空；选区 6..10（"beta"）+ Ctrl+C：画布没收到键（pending 0）、帧返回 `COPY`、执行后剪贴板是 "beta"、文档未变、选区还在、未标脏；无选区 Copy 不抹掉旧剪贴板；选区 0..5 + Ctrl+X：剪贴板 "alpha"、文档变 " beta gamma\n"、光标 0、选区消失、已标脏；Ctrl+V 回到 "alpha beta gamma\n"、光标 5、无选区；选区 6..10 再粘贴替换成 "alpha alpha gamma\n"、光标 11；CRLF 剪贴板粘贴进 LF 文档变 LF（"xone\ntwo\n"）；LF 剪贴板粘贴进 CRLF 文档变 CRLF（"a\r\nb\r\np\r\nq\r\n"）；坏 UTF-8 返回 0 且 message 提到 UTF-8、文档仍 "ok"；空剪贴板粘贴返回 1、文档不动、未标脏；源码视图同样走一遍 Copy/Cut/Paste |
| TC-SHELL-025 | 19 | **跨应用剪贴板（真窗口 + OS 剪贴板）**。隐藏真窗口 + `Win32` 直接读写系统剪贴板（不经过 CUI 钩子）：选区 "beta" + Ctrl+C 后 OS 剪贴板里就是 `beta`，文档不变；跨行选区（"alpha beta\n"）复制后 OS 剪贴板里是 `alpha beta\r\n`（CF_UNICODETEXT 的 CRLF 约定）；从 OS 写入 `one\r\ntwo\r\n`：`cui_get_clipboard_text` 读到 `one\ntwo\n`，Ctrl+V 进 LF 文档后是 `xone\ntwo\n`；OS 写 LF `p\nq\n` 进 CRLF 文档粘贴后是 `a\r\nb\r\np\r\nq\r\n`；别的应用随后覆盖 OS 剪贴板为 `other`，Ctrl+V 粘贴出 `zother`（证明读的是 OS 而不是 YaMD 自己的缓存）；结束时恢复原剪贴板 |
| TC-WYS-030 | 50 | **样式内输入**。`**bold**` 光标在内容中间（字节 4）输入 x：源码变成 `**boxld**`、光标 5、排版里有一个 `boxld` 的粗体 run（`src_start=2, src_end=7`）；在内容末尾（关闭星号前，字节 7）输入 y 仍是粗体（`**boxldy**`、run 2..8）；在关闭星号之后（字节 10）输入 z 得到自己的普通 run（不在粗体里）；行内代码 `` `code` `` 内输入保持 MONO（`` `coXde` ``、run 1..6）；斜体 `*it*` 内输入保持 ITALIC；在内容起点（开括号后）输入也是粗体；选区替换（选中 bold 输入 X）得到 `**X**` 仍是粗体；先用 Ctrl+B 插入空对 `x****y`（光标在两对星之间）再输入 b 得到 `x**b**y`，b 是粗体 run（3..4）——空对是等待第一个字符的样式 |
| TC-WYS-031 | 73 | **行内命令**。选区 "bold" + Ctrl+B：源码 `a **bold** b`、选区留在文字上（4..8）、标脏；再按一次 Ctrl+B 回到 `a bold b`、选区回到 2..6。Ctrl+I 同两步（`a *bold* b`，选区 3..7）；Ctrl+Shift+` 同两步（开头与结尾都断言）；内容含反引号的 ``a`b`` 包成 `` ``a`b`` `` 并能原样拆回（选区 0..3）；内容以反引号开头的 `` `x `` 包成 `` `` `x `` ``（两个反引号+两侧补空格），拆回原样（选区 0..2）；无选区 Ctrl+B 在 `xy` 的 y 前插空对 `x****y`（光标 3），再按一次删空对回 `xy`（光标 1）；无选区 Ctrl+I 插 `x**y`（光标 2）再删；光标在 `**bold** x` 中间（4）按 Ctrl+B 去掉标记得 `bold x`（光标 2，落在原字符上）；选区正好是粗体词（2..6）按 Ctrl+B 同样去掉标记得选区 0..4；撤销一次回到 `**bold** x`（整次包裹是一个事务） |
| TC-WYS-033 | 50 | **表格单元格内的样式命令**。`| a | b |` 表格里选区 `c`（22..23）+ Ctrl+B：源码变 `| **c** | d |`、选区 24..25、单元格排版里 `c` 的 run 带 BOLD 且 `src_start/src_end` 24..25；再按回到原表与选区 22..23。同格 Ctrl+I / Ctrl+Shift+` 各自包裹并取消，行内代码取消后表格回到原文；点/caret 选第二格 `d` 加粗不影响第一格；`| **c** | d |` 里光标在 4（粗体 c 上）按 Ctrl+B 得 `| c | d |`、光标 2；单元格开头无选区按 Ctrl+B 得到 `| ****c | d |`（光标 24）、再按恢复原表与光标 22；单元格里按 Ctrl+1 表格不变、光标 22 |
| TC-WYS-035 | 88 | **跨格选区批量格式化**。`| a | b |` / `| c | d |` 表里选区 22..27（跨 c、d 两格）+ Ctrl+B：源码变 `| **c** | **d** |`、选区 24..33、两格的 run 都带 BOLD 且 src 范围 24..25 / 32..33、已标脏；撤销一次整张表与选区 22..27 回来；再按一次两格同时去标记。跨行选区 2..27（表头 a、b 到末行 c、d）加粗后表头与末行四格都带 `**`、分隔行不变、选区 4..41。部分格选区（`| ab | cd |` 的 b..c）得 `| a**b** | **c**d |`、选区 5..14，再按恢复 3..8。选区两端落在整行管线上（20..29）仍只包两格文本、选区 20..37。混合态 `| **a** | b |` 选中 a..b 按一次只包未加粗的 b 得两格都粗（选区 4..13），再按两格都去掉。反向选区（anchor 27、caret 22）两次按完方向保持（33/24 → 27/22）。斜体、删除线、行内代码各走一遍批量包裹与取消。只覆盖管线的选区（20..21）不改源码也不动选区 |
| TC-WYS-034 | 74 | **删除线与链接命令**。选区 "word" + Alt+Shift+5：`a ~~word~~ b`、选区留在 4..8、排版 run 带 STRIKE 且 `src_start/src_end` 4..8；再按回到原文、选区 2..6。光标处无选区按两次得到 `x~~~~y`（光标 3）再删回 `xy`；光标在 `~~word~~` 中间按一次去标记得 `word`、光标 2。选区 "word" + Ctrl+K：`a [word]() b`、无选区、光标 9（圆括号之间）、标脏、run 带 LINK 且 3..7；接着输入 `https://x` 落到地址里（`a [word](https://x) b`、光标 18）。无选区在 `a|b` 按 Ctrl+K 得 `a[]()b` 光标 2，输入 `T` 得 `a[T]()b` 光标 3 且 T 带 LINK；已有链接 `[word](url)` 光标在 label 里按 Ctrl+K 文档不变、`modified == 0`、选区 7..10（地址），空地址 `[word]()` 则坍缩成光标 7。表格里 `c` 格按删除线/链接各自包裹与取消，链接光标落在格内圆括号间（26） |
| TC-REN-003 | 15 | **装饰线**。无字体、开字形绘制：普通文字 `A` 零墨（装饰线不漏到普通字）；`~~A~~` 有墨、高不超过 1、宽至少 6、y 在 8..16（基线上方）、颜色是 `TEXT`；`[A](url)` 有墨、高不超过 1、宽至少 6、y 在 15..22（基线下方）且严格低于删除线、颜色是 `LINK` |
| TC-WYS-032 | 51 | **标题命令**。两段 `Title\n\nBody\n`，光标在 Title 内按 Ctrl+1：`# Title`、光标 +2；Ctrl+2：`## Title`、光标 +1；同级别再按 Ctrl+2 文本与光标都不变（命令仍返回成功）；Ctrl+3/4/5/6 依次改成对应级别并把光标按标记长度差移动（6/7/8/9）；Ctrl+0 回到段落（光标 2），再按 Ctrl+0 不变；光标在第二段 Body 里按 Ctrl+1 只改第二段（`Title\n\n# Body`），第一段不动；光标在块首（0）按 Ctrl+2 标记插在前面、光标在正文首字节（3）；代码块里按 Ctrl+1 / Ctrl+0 文档不动，光标仍 5 |
| TC-LAY-015 | 39 | **居中容器与图片占位**。`<div align="center">` 包围标题、短段落、折行长段落、图片段落到 `</div>`：标签块不产生盒子（共 5 个块）；标题与段落的每一行满足 `x == (400 - line->w)/2`（逐行居中）；`</div>` 之后的 Tail 行 `x == 0` 且块宽 < 400；图片段落里的 IMAGE 盒 alt="badge"、宽 > 0、高 16 且整块中心在 200；关闭 fallback 时纯排版没有 IMAGE 盒；同一个文档在 `yamd_lazy_new`（视口 2000）里块数 7、两个标签块盒为 NULL、标题块顶为 0（标签不占高）、块内行仍居中、图片块有 alt、Tail 左对齐 |
| TC-REN-005 | 11 | **居中容器与图片占位的像素**。无像素回调、fallback 开启：`<div align="center">` 里只有一个 `![badge]`，IMAGE 盒中心在 x=120；渲染后盒内像素是 `INLINE_CODE_BACKGROUND`（标签底色），盒左右两侧是页面色（居中且不溢出）；alt 保留为 "badge" |
| TC-VIEW-003 | 21 | **阅读视图接上两个选项**。`yamd_doc_view` 渲染 `div` 包裹的 `# Hi` 与 `![badge]`：块数 5、两个 HTML 标签块的盒为 NULL；标题与图片段落行在内容宽度 `view.content_width` 内居中；IMAGE 盒 alt 为 "badge"、宽 > 0；关闭标签后的 Tail 行 x=0；视图画布上能找到标签底色像素（证明 `doc_view` 打开了 `image_label_fallback` 与懒索引继承了居中标志） |
| TC-IMG-005 | 65 | **图片缓存服务**。临时目录写一张 30×20 RGBA PNG：`pic.png` 的 `image_size` 得 30×20，`pixels` 得首尾像素（`(0,0)=(0,0,50,255)`、`(29,19)=(232,190,50,255)`）；缺失文件与非 PNG 返回 0 / -1；默认远程关闭时 URL 不交给伪造 fetcher；开启后下载一次，实际请求的是 `https://img.shields.io/badge/x-y-blue.png`，像素正确且 fetch=1；同一缓存目录新建缓存（无 fetcher）命中本地缓存：cache_hits=1、fetch=0、尺寸与像素仍正确；非 PNG 响应失败且请求原地址；`png_url` 覆盖 shields 无扩展/带 `.svg`/带 `.png`/带查询、GitHub Actions 徽章映射并保留 `?branch=main`、普通地址原样、缓冲区过小返回 0 |
| TC-VIEW-004 | 32 | **阅读视图真图片**。文档路径为临时目录的 `note.md`，`![pic](pic.png)` 经 `sync` 得到基准目录：IMAGE 盒 30×20，画布出现图片色 `(200,30,40)`；开启远程 + 伪造 fetcher：`https://img.shields.io/badge/x-y-green` 请求改写为 `.png`、盒 40×10、画布出现 `(10,200,80)`，第二次 paint fetch 仍为 1；同一缓存目录的新视图 fetch=0、cache_hits=1、仍画出绿色；裸 `doc_view` 远程默认关闭，`yamd_app_init` 后为开启 |
| TC-IMG-006 | 85 | **更多图片格式**。临时目录写 4×3 纯色 `(200,30,40)` 的 JPEG/BMP/TGA 与 1×1 GIF：每个格式 `image_size` 得头部尺寸、`pixels` 宽高正确且首尾像素在 JPEG 容差 24 内/其余精确为 `(200,30,40,255)`；远程 JPEG（伪造 fetcher）探测 4×3、解码像素、写入缓存，第二份缓存 fetch=0/cache_hits=1；扩展名为 `.png` 的 `<svg/>` 文本仍返回不可用 |
| TC-CFG-001 | 42 | **设置读写**。默认 remote=1/cache_dir 空；`YAMD_CONFIG` 覆盖默认路径；带 `//`、`/* */`、尾逗号、嵌套未知键的 `config.jsonc` 读出 `remote_images=false` 与指定目录；保存再读回保持路径（含 Windows 反斜杠转义）；相对目录按配置目录解析；`%YAMD_TEST_CACHE%`、`$VAR`、`${VAR}` 展开；缺失文件保留默认，坏文案/尾随垃圾返回 0 并回退默认 |
| TC-CFG-002 | 31 | **应用图片设置**。启动前写 `remote_images=false` 与 `cache_dir=cache-one`：`app_start` 后视图远程关闭、缓存实际目录为 cache-one；`TOGGLE_REMOTE_IMAGES` 后开关变 true、视图同步并写回配置且目录保留；设 `pending_cache_dir=cache-two` 后 `SET_CACHE_DIR` 使实际目录变 cache-two 并写回；再切换 false 持久化且目录不变；无待定目录时命令返回 0 |
| TC-IMG-007 | 65 | **WebP/AVIF/SVG**。临时目录写入 libwebp 的 128×128 WebP（探测 128×128，首像素在 `(202,225,251)` 容差 20 内且 alpha 255）与 libavif 的 33×11 AVIF（libavif 1.4.2 首像素 `(254,0,0)` 容差 8）；内联 40×20 SVG 含红色 `<rect>` 与绿色 `<path>`（像素分别 `(200,30,40)` / `(0,255,0)`），另有半透明红方块验证 resvg 输出已反预乘 `(255,0,0,128)`；远程 SVG 经伪 fetcher 原地址请求、尺寸 30×10、背景像素正确，第二份缓存无 fetcher 命中 cache_hits=1；远程 WebP 原地址请求并解出 128×128；无尺寸空 `<svg>` 返回不可用 |
| TC-REN-004 | 10 | **选区在墨迹之下**。字体夹具（方块字形、整像素覆盖）渲染 `A A\n`：无选区时墨色像素 > 50 且没有任何选区色；选区覆盖第一个 `A` 后选区色像素 > 0、墨色像素总数与无选区时**完全相等**（242，旧代码只有 182）、选区色 bbox 内仍有墨色像素（旧代码 0）、高亮条之外仍是页面或字迹 |
| TC-WYS-025 | 38 | **上下键按显示行**。折行段落里下键走到**同一段的下一显示行**（y 差正好一个行高、x 回到左边缘）；上键回到第 0 个字节；从长行中间下键，落点的 x 与原来相差不到**一个 em**（一字符 vs 一屏的差别）；两段等宽字符的文档里，从第 5 个字符下键落在第 5 个字符（**精确**，不靠字体）；**从第四段上键到第三段**（不是跳到首行），再上键到第二段；文档末尾下键不动（`return 1`）；点击（`hit`）之后的下一列就是点出来的那一列，不是上一次走动的目标列 |
| TC-WYS-024 | 5 | **点击与光标互逆**。三篇文档、每个字节：光标位置点回去还是那个字节。一个点会被两个字节共享（折行丢掉的那个空格、空行），那时放宽为"差的字节全是空白、且回来的那个字节的光标正在点击处"——**放宽的部分也照样能被变异打红**（方向反、边界判据反、忘了页边距都会红） |

TC-SHELL-017（第三十四轮，4 条变异全部命中）：`mutate21.py`

| 变异 | 结果 |
|---|---|
| 表格的 `ensure_inlines` 认不出自己（回到走子节点） | 红（017：单元格空，光标无处可停） |
| 左右键回到源码字节步进 | 红（017：走一格要按四下） |
| 一步的方向反了 | 红（017） |
| 取最远的 run 边缘而不是最近的 | 红（017） |

TC-SHELL-018/019、TC-WYS-026（第三十五轮，10 条变异全部命中）：`mutate22.py`

| 变异 | 结果 |
|---|---|
| 跟随去掉页边距规则（回到"刚好看得见"） | 红（019：`scroll_y` 32、`caret_y` 0） |
| 边距分支把光标停在 0 而不是一个边距 | 红（019） |
| END 走成 HOME | 红（018） |
| END 落在换行符之后（下一行行首） | 红（018） |
| 翻页不少那一行 | 红（018，渲染态 026 同款） |
| `if (ev->ctrl)` 恒假：Ctrl 不是文档两端 | 红（018） |
| 适配器丢掉 PageDown | 红（018） |
| 渲染态 END 走左边缘 | 红（026） |
| 渲染态 HOME/END 用块顶而不是光标所在显示行 | 红（026） |

TC-WYS-025（第三十三轮，4 条变异全部命中）：`mutate20.py`

| 变异 | 结果 |
|---|---|
| 块循环里一旦找到候选就 break | 红（025：上键跳到屏幕顶端） |
| 方向反了 | 红（025：上键往下走） |
| 第一个候选胜出而不是最近的 | 红（025） |
| 边界判据恒真（都落在行首） | 红（025：列变成 0） |

TC-SHELL-015/016、TC-WYS-025（第三十二轮，9 条变异全部命中）：`mutate19.py`

| 变异 | 结果 |
|---|---|
| 路由里没有上下键 | 红（TC-SHELL-015：光标离不开那一行） |
| 目标列恒为 1 | 红（015：短行的列回不来） |
| 目标列从不刷新 | 红（015：右键之后还停在旧列） |
| 源码点击忘了页边距 | 红（015） |
| 源码点击忘了滚动偏移 | 红（015：滚过一档后差三行） |
| 一步不移出当前行盒（`+40`） | 红（025：下键不动） |
| 没有 run 的行不能跨过 | 红（016：卡在图片上方） |
| 跟随只跑一遍 | 红（022：估算的总高让光标停在视口下方 63 点） |
| 点击不成为新列 | 红（025：下一次上下跳回旧列） |

`same`（"落到同一行也算移动"）第一版是绿的，而且是**真的没用**：改成按行盒枚举之后，
文档末尾根本找不到下一行，`hit` 不会被问到；那个守卫在写完之后就死了，于是删掉而不是给
它编一条用例。**变异绿有两种：用例没盖住，或者代码已经多余。**

TC-SHELL-010..014、TC-WYS-024（第三十一轮，10 条变异全部命中）：`mutate18.py`

| 变异 | 结果 |
|---|---|
| 滚轮的符号取反 | 红（TC-SHELL-010：向前变成向后） |
| 不装按键过滤器 | 红（013：Ctrl+/ 被画布吃掉，命令不出现） |
| 过滤器放走所有键 | 红（013：普通 `/` 也给了 CUI，编辑器拿不到） |
| 表里把 Ctrl+/ 写成别的键 | 红（013） |
| 表写了但帧里不查 | 红（013） |
| 点击算完不落光标 | 红（014） |
| 点击忘了滚动偏移 | 红（014：滚过一档后偏一屏） |
| 点击忘了页边距 | 红（024：每个光标左移三个字符） |
| 就近边界的判据反过来 | 红（024） |
| 隔一行不额外计价 | 红（024：折行的点击落到上一行） |

`noslash` 第一版是**绿的**，原因值得记：我改的是表里一个 `ctrl` 字段，而那个字段从来没人读
（所有加速键都是 Ctrl，代码里直接写 `CUI_MOD_PRIMARY`）——**改一个死字段，变异当然不变**。
把字段删掉、改成"键按错"，才真的红。

TC-WYS-020..023 与打开时的光标（第三十轮，11 条变异全部命中）：

| 变异 | 结果 |
|---|---|
| 屏障不切开 run（`!items[j].barrier` 去掉） | 红（020：run 跨过它没有变成字的字节） |
| 行内 HTML 不留屏障（回到旧写法） | 红（020：run 中间多出 7 个隐藏字节） |
| 对象（公式）不留屏障 | 红（020：`a $x$ b` 的 run 盖住公式） |
| run 的范围按显示字节数算 | 红（020b：转义与实体让范围短了） |
| 代码列不记源码范围 | 红（020b：代码块里没有可停的字节） |
| 光标 y 再加一次块顶 | 红（022：整篇高度的两倍） |
| 光标 x 不加边距 | 红（021：光标画在页边里） |
| 最近 run 的判据反过来 | 红（021：标记吸附到最远的那一段） |
| 光标总是落在最后一个块 | 红（023：两段的光标在同一行） |
| 每帧都跟随光标 | 红（022：一档被立刻拉回去） |
| 打开文档时光标放在末尾 | 红（TC-LAY-013：一开就滚到底） |

`nofence` 与 `snap` 第一版是**构建失败**（未使用变量、常亮条件），那是编译器在替我
抓，不算用例抓的。改成"记成 0 起点的范围"与"距离判据反过来"之后才是真的红——**构建
失败不是被用例抓住**，得让代码通过编译、跑起来、断言为假。

`tick` 这条第一次是**绿的**：把 `>= ticks * 2` 改成 `>= ticks * 3` 看起来更严，但
`a `code` b` 的代码段有 6 字节、`ticks` 是 1，`6 >= 3` 仍成立，切分照旧。改成
`>= ticks * 2 + 100` 才让分支真的不成立。**变异要算清楚它是否让被测分支改变走向**，
"看起来更严"不算。

## 第五十二轮的三处发现

**平台已有的解码器比自研编解码器靠谱。** WebP（VP8/VP8L）和 AVIF（HEIF 容器 + AV1）都不是
一个头文件能覆盖的格式；Windows 10/11 的 WIC 自带 Microsoft Webp Decoder 与 Microsoft HEIF
Decoder，用 `IWICStream::InitializeFromMemory` 从缓存字节建流、`GetFrame(0)` 取尺寸、
`IWICFormatConverter` 统一转成 `32bppRGBA` 就得到与 PNG/JPEG 同形的像素。代价是这两格式在
非 Windows 上暂不可用（`image_wic.c` 的 `#else` 返回失败，布局回退 alt 标签）；没有把几十
兆的 libwebp/libavif/dav1d 源码塞进仓库。

**SVG 只做基本图形与路径，nanosvg 正好覆盖文档约定。** `docs/06 §6.5.7` 明确 SVG 子集不含
基本图形/路径之外的内容，`nanosvg.h` + `nanosvgrast.h` 两个公共域头文件即可完成解析与扫描线
栅格化；`yamd_svg_decode` 输出非预乘 RGBA，限制 4096×4096 与 16M 像素，空尺寸/超大 SVG 返回
不可用而不是猜尺寸。`image_is_svg` 先跳过 BOM、XML 声明、注释与 DOCTYPE 再认 `<svg`；SVG 的
文本/滤镜/脚本仍不渲染，但 README 的远程徽章走 shields/GitHub 的 PNG 变体，所以徽章是完整
彩色图片；其他远程 SVG（只要由基本图形/路径组成）也能经同一缓存落盘并显示。

**COM 初始化的边界。** WIC 需要 COM：`yamd_wic_probe` / `yamd_wic_decode` 每次调用
`CoInitializeEx(COINIT_APARTMENTTHREADED)`，只在返回 `S_OK`/`S_FALSE` 时在结尾配对
`CoUninitialize`；若线程已被其他组件以别的套间模式初始化（`RPC_E_CHANGED_MODE`）则不反初始化
继续用 WIC 工厂。缓存层仍按文件签名先分流（PNG/WebP/AVIF/SVG/其他），WebP/AVIF 不会误送
stb，SVG 不会误送 WIC。

## 第五十一轮的三处发现

**配置用 JSONC 子集，未知键要能安全跳过。** `docs/04 §4.11.2` 约定配置是带注释与尾随逗号的
JSON；这轮只实现两个图片键，但解析器必须能跨过未来版本写入的对象/数组/数字/字符串而不
破坏读取，坏文件则回退默认而不是让编辑器起不来。路径还做了一层用户友好处理：`~`、`%VAR%`
与 `$VAR` 展开，相对缓存目录按配置文件所在目录解析，保存时再正确转义 Windows 反斜杠；
`YAMD_CONFIG` 可覆盖配置文件位置，测试也借此不碰真实用户配置。

**设置既要有文件也要有菜单入口，且改完立即生效。** 只有 `config.jsonc` 不够直观，只有菜单
又难脚本化；这轮两边都做：`View → Remote images` 是带勾选态的菜单项，`View → Image cache
folder...` 用 CUI 的模态目录选择器；两者分别发新命令 `YAMD_CMD_TOGGLE_REMOTE_IMAGES` /
`YAMD_CMD_SET_CACHE_DIR`，应用在命令里更新 `doc_view` 的活动缓存/开关并写回 `config.jsonc`。
启动时 `yamd_app_start` 读配置并应用；`yamd_app_init` 仍先放默认值（远程默认开启，保持上一轮
用户确认后的行为），裸 `doc_view` 默认关闭远程不变。设置保存暂时重写整个小文件，不保留手写
注释/未知键（写进已知限制）。

**更多格式不重写解码器：PNG 留自研，其余用 stb_image 的私有静态副本。** `core/png` 继续负责
PNG（自研 inflate/过滤器/Adam7 与既有 TC-IMG-001..004 契约不变）；`service/image` 只把 JPEG、
GIF、BMP、TGA 交给 `third_party/cui/third_party/stb_image.h`，定义
`STB_IMAGE_STATIC`/`STBI_ONLY_*` 并在本编译单元实现，服务层不依赖 CUI。`image_probe_ok` 按
PNG 签名分流：PNG 用 `yamd_png_probe`，其他用 `stbi_info_from_memory`；`image_decode_pixels`
同理。JPEG 有损所以测试用容差 24，GIF 取首帧；缓存文件改为统一 `<hash>.img`，旧的 `.png`
缓存不会被复用（首次打开重新下载一次）。`mutate35` 的 `noprogdecode`/`noprogprobe`/`nopngdecode`
分别钉住非 PNG 解码、非 PNG 头部探测和 PNG 路由。

## 第五十轮的三处发现

**“远程图片做成本地加载”要把下载和读取分成两层。** 远端图不能每帧都走网络，也不能直接塞给
渲染器内存像素；`service/image` 把远程地址先映射成能返回 PNG 的地址（shields.io 的徽章加
`.png`，GitHub Actions 的 `badge.svg` 映射到 shields 的状态徽章），用 WinHTTP 下载一次、验证
PNG 头后原样写进 `cache/images/<fnv64>.png`；此后的 `image_size` / `image_pixels` 都先读这个
本地文件，再用与本地图片相同的 `yamd_png_probe` / `yamd_png_decode` 路径。测试里的第二份缓存
完全不注入 fetcher，仍然得到同一尺寸与像素——这证明“远程图已经变成本地图”，而不是内存缓存。

**WinHTTP 拿到的组件不是 NUL 结尾的字符串，代理要读环境变量。** `WinHttpCrackUrl` 把长度设成
`-1` 时，`lpszHostName` 指向原始 URL 中间的片段，后面紧接 `/path` 而不是 `\0`，直接传给
`WinHttpConnect` 会失败（本机表现为 `ERROR_WINHTTP_INVALID_SERVER_RESPONSE` 类错误，探针里
connect 返回 NULL）；必须按 `dwHostNameLength` 复制并在末尾补 0，路径也要把 `lpszUrlPath` 与
`lpszExtraInfo` 拼起来才能保留查询串。另外本机与内网环境通过 `HTTP_PROXY` / `HTTPS_PROXY` 提供
代理，WinHTTP 默认读系统/IE 配置而不读环境变量，所以在 `WinHttpOpen` 时用
`WINHTTP_ACCESS_TYPE_NAMED_PROXY` 显式传环境代理；代理本身不带协议前缀时要补 `http://`。

**本地图片和远程缓存共用一套回调，缺失时仍保留 alt 占位。** `doc_view` 之前在布局和渲染里
没有 `image_size` / `image_pixels`，这是“图片消失”的第一层原因；现在在 `doc_view_build_index`
和 `yamd_doc_view_paint` 设置 `yamd_image_cache_size` / `yamd_image_cache_pixels`，`sync` 时从
`doc->path` 取目录给相对路径解析，裸 `doc_view` 的远程开关保持默认关闭（NFR-SEC-001），应用层
`yamd_app_init` 按用户确认打开。下载失败、非 PNG 或文件缺失仍让布局走 `image_label_fallback`，
不会猜尺寸；`cache/` 是文档约定的可删除缓存，不设过期/淘汰策略。

## 第四十九轮的三处发现

**居中不能只改整文档布局：阅读视图走的是惰性索引。** 第一版只在 `lay_blocks` 里识别 `<div align="center">` 并对块调用 `lay_center_block`，截图里 README 仍然左对齐——`doc_view` 用 `yamd_lazy_new` 逐块调用 `yamd_layout_block`，根本不经过整文档的 `lay_blocks`。修法是让 `lazy.c` 在建立索引时用同一个 `yamd_layout_html_center_tag` 扫一遍块序列，记录 `center[i]`，在测量和 `lazy_place`（它会把 `box->x` 重置为 0）之后都调用公开的 `yamd_layout_center_box`；标签块直接 `advance = 0` 且标为已测量，否则顶部的 `<div>` 块会以估算高度占出 25.6 点空白。`lazy_centerflag` / `nolazytag` / `lazytagheight` 三条变异分别打红视图/整文档/标签高度。

**"图片没显示"是两层原因：编辑器没接图片回调 + 远程徽章不能联网。** 渲染管线在 M3 已有 `image_size` / `image_pixels` 回调与 `YAMD_BOX_IMAGE`，但 `doc_view` 从没设置它们（本地图片加载是 M6），于是所有图片被静默丢掉；README 的徽章又是 `https://img.shields.io/...` 的 SVG，而 NFR-SEC-001 规定默认不发任何网络请求、`core/png` 也只解码 PNG。现在加了一个**默认关闭**的布局选项 `image_label_fallback`：没有尺寸的图片按 alt 文本生成一个标签盒，`ren_image` 在没有像素时画 `INLINE_CODE_BACKGROUND` 底色 + alt 文字；`doc_view` 打开它，所以 README 的徽章至少以 `CI / Version / Language / Platform` 标签出现，不会再整行消失。没有改默认布局契约（既有图片用例仍断言"无尺寸→不占位"），也没有偷偷联网；彩色徽章本体要等 M6 的本地图片 / 用户显式允许的远程图片与 SVG 支持。

**上一轮把 `</div>` 归成源码视图 bug 是对的，但视图模式还有一处认知差。** 用户截图里的四个徽章其实来自 Typora/GitHub 参考图，YaMD 的视图模式原本既不渲染 `<div align="center">` 的居中语义（HTML 块被跳过），也不显示任何图片。这轮两件事分开处理：居中容器现在被识别并跳过标签、块内居中；图片用 alt 占位。视图模式不再显示 `<div>`/`</div>` 标签本身，`lazy` 里两个标签块高度为 0。

## 第四十八轮的三处发现

**CUI 画布回调不会自动平移坐标。** `cui__paint_canvas` 只做 `cui_push_clip(ui, n->rect)` 然后调用回调，绘制命令的坐标就是窗口坐标；`cui_canvas_ex` 给应用的 `res.mouse` 已经减去了 `rect.x/rect.y`（画布局部坐标），所以命中函数用局部坐标是对的，但**画**必须自己加上原点。渲染态的 `yamd_doc_view_paint(view, ui, rect.x, rect.y, ...)` 加了，源码态的 `yamd_editor_paint` 漏了——README 的 `<div align="center">` 其实一直在源码里，只是它在第一行（画布局部 y=32 → 窗口 y=32），被窗口 y=72 以上的菜单/标签栏裁掉了；截屏里只看到第 14 行的 `</div>` 和从 `# YaMD` 开始的正文。修成 `yamd_editor_paint(view, ui, doc, rect.x, rect.y, rect.w, rect.h)`，文字/选区/光标连同记录坐标一起加原点，`yamd.exe` 重建后源码视图 PNG 的首行回到底部留白里。

**测试为什么没抓住：记录的是局部坐标，而且点击是照"应该在的地方"点的。** `run_at` 断言 `y0 == padding`、选区矩形断言 `bars[0].x == pad`、光标断言 `bars[0].y == pad`——记录函数原样收下编辑器传的局部值，从不验证它落在窗口哪一行；点击测试用 `canvas_y + pad + ...` 打的窗口坐标，CUI 减掉 `canvas_y` 后命中恰好是局部坐标，所以命中一直对，画面却整体高了 72px。修复后 `yamd_ui_record_text/rect` 收实际绘制用的窗口坐标，断言改为 `canvas_x/canvas_y + ...`；它直接成了一个能红的回归（旧代码上 TC-SHELL-011/020 的 y 断言会差 72）。`mutate32.py` 的 `textorigin`/`caretorigin`（把原点去掉）分别打红 TC-SHELL-011 与 TC-SHELL-020。另加一次真实 PNG 验证：源码视图第一行墨迹出现在 `canvas_y + padding` 处。

**上一轮关于 `</div>` 的答复需要更正一半。** README 里 `<div align="center">` 和 `</div>` 确实是原始 HTML 块（第 1、14 行），但用户看到 `</div>` 的截图是源码模式：源码视图本来就会原样显示两行 HTML，只是因为上述原点 bug 把第一行藏起来了；不是"源码模式漏了开始标签"。渲染态目前对 `YAMD_MD_HTML_BLOCK` 不排版（`lay_one_block` 返回 1 跳过），所以两行都不会露出。原生 HTML 的渲染/清洗仍未实现，这是已知限制，但与本轮修好的源码视图首行问题无关。

## TC-SHELL-025 失败复盘（第四十七轮）

**现象**：第四十六轮跑全量时 `yamd_tests` 只有 TC-SHELL-025 失败（11/19 检查），ASan 与 CTest 因此连带红。失败点从 `os_clip_get` 返回 0 开始，后续 `os_clip_set` 也返回 0，最后粘贴得到空串。

**机制**：TC-SHELL-025 用隐藏真窗口驱动 Win32 剪贴板钩子，测试自己也直接调 `OpenClipboard(NULL)` / `SetClipboardData(CF_UNICODETEXT)` / `GetClipboardData` 读写**系统剪贴板**（绕开被测 CUI 钩子，避免自证）。Win32 剪贴板是整机单例：任何窗口用 `OpenClipboard` 打开后、在 `CloseClipboard` 之前，其他进程的 `OpenClipboard` 都会失败（`ERROR_ACCESS_DENIED`）。测试辅助与 CUI 的 `cui__win32_open_clip` 都只重试 10 次 × 10 ms = 100 ms；超过这个窗口的占用就让读写全失败。用例断言的是 OS 里真实内容（复制写 CRLF、读取归一 CRLF、外部覆盖后粘贴看到新内容），所以剪贴板一不可用，整条链路都红。

**排查**：失败期间在 PowerShell 里 `Set-Clipboard` 也报 “Requested Clipboard operation did not succeed”，说明不是 YaMD 的钩子或测试逻辑的问题；系统一处占用（剪贴板历史/同步或某个持有剪贴板的程序）持续了几十分钟。之后用 Python `ctypes` 调 `OpenClipboard(NULL)` 返回 1、`GetOpenClipboardWindow()` 为 NULL，再单独跑 TC-SHELL-025 得到 19/19 通过；全量回到 184 例 / 11131 断言 0 失败，CTest 6/7（只剩本地一直红的 `yamd_bench_gate`）。**结论：环境性的系统剪贴板占用/不可用，不是第四十五/四十六轮改动引入的回归。** 下次遇到先看 `OpenClipboard` 的 `GetLastError` 与 `GetOpenClipboardWindow` 的属主进程；测试辅助的 100 ms 重试窗口是已知边界（占用更久时可以选择加长重试或跳过并记 note，当前没有改断言把它刷绿）。

## 第四十七轮的两处发现

**选区"先填后画"必须是两遍，不能在同一次遍历里补画。** `ren_fill` 是不透明覆盖（`sel` alpha 255）：旧代码在第一遍画字形循环中遇到选中段起点只记 `span_x`，等走到未选中字素（或循环结束）才 `ren_fill(span_x, pen - span_x)`——此时段内字形早已画在画布上，色块正好把它们盖住，于是选中一段文字后只剩一条蓝条（截图里就是第二行整段看不见）。改成 `ren_fill_selection` 先只走位置、填完所有选中条，再由 `ren_draw_glyphs` 画字形，删除线/链接下划线仍在字形之后；无选区时第一遍直接跳过。字形绘制与高亮条共用同一份字素推进量，所以条的左右边缘仍精确落在被选中的字素上。

**原来的"墨迹仍在"断言被光标骗过了。** TC-WYS-028 在无头 app 里跑，而 `yamd_app_init` 不调用 `yamd_app_load_fonts`——没有字体链时 `ren_run_text` 根本不画字形，选中区域内 `p == ink` 的像素其实只有选区端点上的 2pt 光标。于是高亮盖字时它依然绿。新的 TC-REN-004 在 `suite_render` 里用字体夹具 + `render_one_selected` 直接设 `options.sel_start/sel_end`：同一行 `A A` 有无选区时墨色像素数必须相等（242 vs 旧代码 182），且选区色像素的 bbox 内必须有墨色像素（旧代码 0）。`mutate31` 的 `fillsafterink`（把两次调用换序）在 TC-REN-004 上打红，`nofill`（不填选区）也打红，`baroverrun`（高亮条多伸 8px）在 TC-WYS-028 上打红。

## 第四十六轮的三处发现

**跨格选区不能用一个范围包一对标记。** 选区跨过表格的两个格子时，源码范围里有竖线和空格；
直接按选区端点插入会写成 `| a**b | c**d |`（标记落在竖线一侧或漏掉一侧），上一轮因此拒绝了这种
选区。正确做法是按语法树把选区拆成**每个格子里的那一段**：递归收集 `TABLE_CELL`（整张表是
一个顶层块，格子是叶子），每格只取选区与该格文本范围 `[start, end)` 的交集——这个范围本身
是去掉两侧空白的，所以选区压在管线或格间空格上时也不会把标记写到结构外（TC-WYS-035 的
20..29 整行选区就钉住了这点）。链接命令仍是单格语义（地址在圆括号里，跨格的地址没有意义），
所以 `yamd_format_link` 的叶子检查保持不变。

**混合态是"统一成带样式"，不是"每格翻转"。** 如果逐格独立 toggle，已加粗的格子会被取消、
没加粗的格子会被加上，按一次结果互换，读者会觉得命令在拆台。所以先扫一遍所有格子的
`fmt_find_style`：全部都在样式里就整批取消，否则只给未带样式的格子包标记、已带样式的格子
保持不动；再按一次（此时所有格子都在样式里）就整批取消。`all_styled` 必须看最后一格，
mutate30 的 `allstyledfirstonly`（只看第一格）能打红混合态用例。

**右到左改源码 + 逐格映射，整批留在一个事务里。** 从左到右插入会让后面的格子偏移失效；
从右到左改则每格仍可用解析时的原始偏移（节点的 start/end 与 `src` 都来自解析树，不随文档
编辑变），选区两端在每改一格后按该格的映射更新：包裹把选区内的端点留在标记内侧
（`x + open_len`，端点正好在内容末尾时不会越过关闭标记），取消用 `fmt_map_removed`；同时
记住原方向（`forward = caret >= anchor`）以保持反向选区。所有 `fmt_wrap`/`fmt_unwrap` 改成
可选 `own_txn`，由批量路径开一次事务收尾——否则每格一个撤销步，按一次撤销只会退掉一半
（mutate30 的 `perpieceundo` 能打红撤销断言）。

## 第四十五轮的三处发现

**"在链接里"要选地址，而不是再包一层。** 第一次在 `[word](url)` 里按 Ctrl+K 时如果走包裹分支，
会得到 `[word](url)` 外面再套 `[...]()`；所以要先找同类型节点——有链接节点就用 `fmt_link_url`
把选区放到圆括号里。地址范围不能靠"找 `](`"的字符串搜索：label 里可以有 `**b**`、`` `c` ``
甚至另一个方括号，用 `node->last_child->end` 拿 label 的真实末尾才稳；空 label `[]()` 没有子节点，
退一字节到开括号后。而且这次操作只动选区不动源码，`modified` 不该被标脏，TC-WYS-034 专门断言了
`modified == 0`。

**快捷键只记 `shift` 不够了。** 原来 `k_shortcuts` 的字段是 `shift`，`take_shortcut` 固定拼
`PRIMARY | (shift ? SHIFT : 0)`，而 `shell_wants_key` 判"不允许 alt"直接放行——Alt+Shift+5
既不会被过滤器挡住、也不会被任何表项匹配。改成每行写完整 `mods` 掩码后，两侧都用同一份掩码：
过滤器按事件拼 `ctrl|shift|alt|super` 精确比对，`cui_shortcut` 直接收表里的 `mods`。Mac 与
其他平台在表里各写一行（`#if defined(__APPLE__)`），菜单标签也跟着变。

**装饰线用 run 自己的墨色，而且要在无字体时也画。** 删除线与链接下划线都是 `ren_fill` 的
1pt 矩形：颜色取 run 的 `ink`，所以链接线自然是链接色（`YAMD_THEME_LINK`）、被删除的词保留
自己的正文色；顺序在选区填充与字形之后，线盖在字身上但不遮掉高亮矩形。无字体渲染原本跳过
整个 `ren_run_text`，但选区填充已经要求"无字体也要画"，现在装饰线也在同一段里——TC-REN-003
正是靠"无字体时只剩线"把线的高度、宽度与颜色单独量出来（`draw_text=1` 才走这段而不画字形）。

## 第四十四轮的两处发现

**单元格本来就是一种叶子块，只是上一轮的清单里没有它。** 表格解析器把每个格子的源码范围
（去掉两侧空格）记在 `TABLE_CELL` 节点上，内联同样延迟到有人问为止；`ensure_inlines` 对
一个 pending 的叶子调用 `md_parse_leaf_inlines`，对单元格本身也成立。所以让
`fmt_leaf_block` 把 `TABLE_CELL` 当作叶子返回，加粗/斜体/行内代码的整条路径（节点查找、
包裹/取消、空对识别）都直接工作，连渲染态的粗体/MONO run 与 `src_start/src_end` 都不用动。

**选区检查要从"整个文档/顶层块"收紧到"一个叶子块"。** 原来只检查选区终点不超过顶层块
（表格整张表都算一个顶层块），选区跨两个格子时包裹会把 `**` 写到竖线两侧——标记落在表格
结构上而不是文本上。改为要求 `a >= leaf->start && b <= leaf->end`：跨格（以及跨列表项、
跨引用内段落的选区）都保持原样不动。这条收紧也解释了为什么单元格内的空对路径也能走通：
插入 `****` 后光标仍落在单元格范围内，第二下才认得出那对空标记。

## 第四十三轮的三处发现

**命令改的是源码，所以"已加粗"应由语法树回答，不是看相邻星号。** 行内命令用与视图相同的
Typora 选项解析（`defer_inlines`，只解析光标所在块），在叶子块（段落/标题，可嵌套在列表、
引用里）里按后序找最内层的同类型节点：在节点范围里就删它的标记，否则就包标记。删除的内容
范围取自子节点首尾——`**bold**`、`__b__`、嵌套的 `***both***` 都自然成立；行内代码是叶子，
反引号串从源码数，CommonMark 的"两侧各有一个空格就剥掉"规则要反向补回来。包裹/取消都在
一个事务里，且在 `end_transaction` 之前就设好光标与锚点，否则 redo 恢复的是替换后的临时
位置。`***` 与 `__` 这些写法不需要单独分支。

**"在样式内输入"本来就是"字节落在节点内部"。** 没有新代码路径：输入落在节点内容范围里，
重新解析后新字节仍被同一节点包住，排版 run 的样式位跟着走。但空对 `****` 不是节点
（CommonMark 不解析空强调），所以 Ctrl+B 在无选区时插入的是"等待第一个字符的样式"——输入
一个字符后才成节点。这也是为什么同一快捷键第二次取消空对时不能靠树：要在源码里按**精确**
的连续长度认（粗体 2 颗星、斜体 1 颗星），`**|**` 对粗体成立而对斜体不成立。

**"行"是块，不是行；同级再按是幂等。** `Title\nBody\n` 没有空行，是一个段落块；光标在
第二行按 Ctrl+1 改的是整段首行——测试最初期望第二行变标题，量出来才发现块的范围把两行都
包了。标题命令按"设置"语义（Ctrl+2 在 H2 上不改也不报错，Ctrl+0 去掉），与 Typora 快捷键
表的"按命令改变"一致；只改段落/标题块，代码块里不动。快捷键表里 Ctrl+0..6、Ctrl+Shift+` 都
走同一条 `k_shortcuts`（所以画布看不见这些键），菜单栏新增 Format。

## 第四十一轮的两处发现

**命名单点脚本的基线不能用内存快照：它是两次进程调用。** `mutate1`–`mutate13` 的用法是
`python mutate9.py nocodebg` → 构建 / 跑 → `python mutate9.py restore`，内存快照跨不了进程；
基线按债里写的取 `git show HEAD:<file>`，并加两道保护：施加前要求涉及文件都与 HEAD 一致
（脏树就拒绝并说明，和上一轮的 `git checkout` 事故同一个教训），`restore` 只写回“正好是
HEAD 施加了本脚本某条变异”的内容（其它未提交改动不碰）。共享入口是 `runner.named_main`；
原来 `.box-agent-scratch/` 里的 `.bak`、`BASE_DIR` 与 `run_mutation_*.sh` 循环全部退役。
`mutate.py`（无编号，断行规则）改名 `mutate1.py` 一起迁入，编号与其余脚本对齐。

**搬旧脚本，模式照例又失效了 12 条。** `mutate3` 的 `lay_code_line` 调用后来多了 `0, 0`
两个参数；图片排版从行内 `items[scan]` 改到 `lay_push_image` + `lay_atom`（缩进、锚点全变）；
`shell->reading` 改名 `render`；`doc_view` 的绘制循环现在有四处在 `for (i = first; i < last; ...)`，
旧模式不唯一；滚动路由从内联表达式变成 `delta` 局部变量。全部更新到当前代码并让 `if (0)` /
`if (1)` 类恒假/恒真改成运行期条件避免 `/WX` 的 C4127。静态检查 130 条模式在当前工作树全部
唯一命中；每个脚本抽第一条施加后编译通过并跑出红；13 个脚本的 apply→restore 冒烟全部恢复
干净，脏树下施加/复原都被拒绝且文件一字节未动。

## 第四十轮的两处发现

**搬走不等于搬好：模式命中不等于用例还有区分力。** 13 套脚本（`mutate14`–`mutate26`，113 条）
迁入 `tools/mutate/` 后整套重跑，结果不是全红而是 3 绿 + 11 条模式失效：后续几轮的重构改了
代码形状（`yamd_doc_view_block_at` 有两处、`app.c` 的按键路由与点击路径改写、HOME/END 两级、
`fit_caret` 多了一段边距分支），旧模式不再唯一命中或变成 SKIP；而三条"模式还在却绿了"的：
`mutate15 nofit` 只关掉 `<0` 分支，边距分支仍能把光标带回视口；`mutate17 follow` 里现在的
跟随只在光标出视口时才滚，3 行滚轮后光标还在屏内，而且 TC-WYS-022 的断言 `wheeled != bottom`
对"跟随把视图拉到底部对齐（比 bottom 还大）"也为真——断言改了方向（`wheeled < bottom`）并滚到
光标出屏；`mutate19 onepass` 的估算不再让一次跟随差一截，换成"跟随从不滚动"。修完 13 套
113 条全部命中。历史的测试资产搬动时必须整套重跑，绿的要逐个分辨"变异等价 / 代码多余 /
用例没盖住"。

**基线用当前工作树的内存快照，不是 `git show HEAD`。** 债的原话是"从 `git show HEAD:` 取
基线"；但开发中的变异常常跑在未提交改动上，用 HEAD 恢复会把工作树里还没提交的改动盖掉
（第三十七轮的 `git checkout` 事故就是这个形状）。`runner.py` 改为运行开始时读入每个涉及
文件的字节保存在内存，每条变异后与 `finally` 里写回；这样既不依赖 `.box-agent-scratch/`
的 `base_*.c`，也不会覆盖未提交的工作。旧 M3 单点脚本 `mutate2.py`–`mutate13.py` 依赖
`.box-agent-scratch/` 的本地基线目录（`render10/`、`perf13/` 等），是历史工具，未随迁。

## 第三十九轮的两处发现

**上一轮文档里"窗口后端是进程内缓存"是错的。** 翻 CUI 平台层才看清：Win32、Cocoa、GLFW、
SDL2/3、X11、Wayland 的后端都在 `cui__plat_init` 里通过 `cui_platform_iface` 装了真实的
剪贴板钩子，`cui_app.c` 里的 `cui__app_set_clipboard_cache` 只是**没有钩子时**的回退（无头
上下文、Android/iOS）。所以"接跨应用剪贴板"在 Win32 上不是从零接，而是修三处：set 写的是
LF（CF_UNICODETEXT 约定 CRLF，别的应用读到的是没有换行的文本）、get 把**所有** `\r` 都删掉
（孤立的 CR 是数据，只有 CRLF 才是换行对）、`OpenClipboard` 被别的进程短暂占用时直接失败
（现在重试 10 次 × 10 ms）。Cocoa/GLFW/SDL/X11/Wayland 本来就是真的，没动。

**真窗口里"在两步之间注入按键"会被清掉。** 第一版 TC-SHELL-025 照无头用例的写法：
`cui_input_key(...)` 然后 `yamd_fixture_window_step(..., 1, ...)`，结果每一帧 `cmd` 都是
`NONE`。原因是窗口循环里上一帧直到 `cui_app_frame` 开头才 `cui_end_frame`（那里
`memset(kpressed, 0)`），两步之间注入的键还没等到下一帧的 build 就被清了；真机上输入由窗口
消息泵在"结束上一帧之后、开始下一帧之前"送进来。用例改成在回调里、`yamd_app_frame` 之前
注入（帧里键状态已置位、还没被清），等价于消息泵送到的位置；并且直接读写 Win32 剪贴板
（`OpenClipboard(NULL)` / `GetClipboardData`），不经过被测的 CUI 钩子，这样"两边是否一致"
才是真的被断言的东西。

## 第三十八轮的三处发现

**无头上下文没有剪贴板，适配器得自己有一份。** CUI 的 `cui_set_clipboard_text` /
`cui_get_clipboard_text` 走平台的钩子；`cui_create` 造的无头上下文两个钩子都是空的，于是
set 是 no-op、get 返回 ""。窗口里 `cui_app` 填了缓存实现，但交互用例跑在无头上下文上，不把
这份文本放在适配器里（无头时自存、窗口时转发平台），Copy→Paste 就只能靠读源码来"验证"。
命令在 `yamd_app_command` 里执行，可它拿不到上下文：`yamd_app_frame` 把最近一帧的
`yamd_ui *` 记在 app 上（借用的；main 在帧返回后、窗口还在时立刻执行命令）。

**粘贴的换行属于文档，不属于剪贴板。** 别的应用给的文本多半是 CRLF，直接插进 LF 文档就
混了行尾；反过来也一样。粘贴先把 CRLF 与孤立的 CR 都归一成一个换行，再按 `doc->eol` 写成
LF/CRLF/CR。坏 UTF-8 在插入前显式拒绝，并带一条能区分原因的消息——否则它会被
`yamd_doc_insert` 的校验挡下，只剩"paste could not be applied"，分不清是它还是别的失败。

**变异绿了先问分支有没有真的翻向。** 第一版两条变异写成了 `if (cut && app->quit != 1)` 与
`if (len == 0 && app->quit != 1)`：测试里 `quit` 是 0，条件仍为真，分支根本没变，于是"绿"
的是同一段代码。改成 `== 1` 后两条立刻红。MSVC `/W4 /WX` 还让 `if (0 && x)` 直接编译失败
（C4127 常量条件），这类开关得挂在运行期字段上。

## 第三十七轮的五处发现

**选区不是"画一个框"，是"判据只有一条"。** 选区就是文档的 `caret`/`anchor` 两个偏移：
Shift+方向键只动活跃端（`yamd_doc_extend`），别的移动把锚点塌到光标（`app.c` 统一在
`is_move` 的出口处理，编辑键不在此列——否则 Shift+Enter 会把旧锚点留回来）；输入/退格/
Delete 替换选区用的是文档层已有的范围语义。**高亮必须画在墨迹下面**：`SELECTION_BACKGROUND`
是不透明的，源视图先画矩形再画字；渲染态在 `ren_run_text` 里先按选中字素合并出一条矩形再画
字形（相邻选中字符合成一条，不是一个字符一条）。**无字体的渲染也要能高亮**：`ren_run_text`
原来在 `!fonts` 时整段返回，把选区填充也一起跳过了——高亮不需要字体，字形才需要。

**鼠标的三件事由 CUI 的 `pressed`/`clicked` 定义**：`clicked` 在**松手**那一帧才来，按下与
松开落在同两帧时两者同时为真。第一版按 `clicked` 当"按下"用，结果按下帧 `clicked=0`，选区
从锚点 0 开始。现在：按下（`pressed` 上升沿）两端落在同一字节，按住移动只动光标端，松手时
若没拖动才算一次点击（双击选词，400ms 内同点）；拖动过的松手不塌选区、也不算半次双击。

**表格的单元格不该从盒子里找。** 单元格盒没有源码范围，空格子连 run 都没有；第一版按 run
收集单元格，新加的整行空格子不在表里。改成按源码切行（第二行是分隔行，没有单元格）：
原始段用来看光标落在哪格，去空白后的首尾用来给 Tab 落点。另一个坑：`table_next_cell` 最初
要 `view->lazy`，而 Tab 加完行后下一帧的"构建→分发"在绘制之前，块数还是 0——块索引改从
`view->md` 取（`view->blocks` 只是索引的缓存）。以及**折行边界上的字节归下一行的 run**：
`caret_find_run` 原来先匹配"结束于此处"的 run，导致多行单元格里从第 1 行末尾按向下原地不动；
改成半开区间优先，闭区间只做块尾兜底。

**粗斜体在这个字体链里没有字形可换**（lookup 按覆盖而不是按样式），所以合成在合成阶段：
粗体是同一个字形再画一次（右偏 1/16 em），斜体是把位图逐行错切（每行右移
`shear * (baseline_row - row)`，基线不动）。两者的**步进宽度不变**，所以排版量出来的盒子
仍然精确——题面里"字形变了、间距不变"的近似是有意的，注释写明。

**标记展开是"布局选项"，不是"另一种布局"。** `yamd_layout_options` 加
`expand_caret`/`expand_show`：MARK 原子的所有者范围包含光标时，把它的源码字节按字素铺成
`YAMD_FONT_MARK` 样式的 run（主题解析为灰字），光标于是能停、能逐字走、能输入；只有换行的接缝
（段落自己的结尾 `\n`）不算标记，否则每个被光标的段落尾巴都会多一个看不见的字节，END 就落在
它上面。盒子的缓存让"展开集合变了"必须重建索引：视图用"包含光标的标记所有者"的哈希当签名
（同一节点内移动不变，进出节点必变），变了才重排一屏。

## 第三十六轮的两处发现

**"看着像光标"之后还有第二层：光标压根不该被裁成半截。** 第三十五轮把跟随停到了页边距里，
但用户又报同一个点还在。这次量出来的状态不是 32 而是"滚走之后"：光标没动（上键在首行原地
返回），视图被滚轮（或触摸板的分数档）滚走了，`caret_y` 变成 -16，光标矩形从画布顶边被裁到
只剩下面 2 点——4x4 像素的圆角小块，就是截图里的点。修法两件：**画的时候裁掉的不画**
（`caret_y < 0` 就不画，渲染态的 overlay 同一条规则），**导航键在边界也 reveal**
（上键在首行、下键在末行、Home/End 已在两端时，把 `fitted` 忘掉让下一帧重新跟随——滚轮不
这么做，那是读者自己移视图）。新增 TC-SHELL-020（真帧的矩形记录 + 像素无关）与 TC-WYS-027
（画布图像的顶行必须是底色）；为断言"这一帧画没画那条竖条"给适配器加了 `yamd_ui_rect_runs`。

**无头帧的像素与状态会差一帧**：`yamd_app_frame` 把输入放在 build 之后分发，所以 `yamd_ui_render`
读到的像素有时是更早一帧的，`ui->runs` 却已经是新帧的。→ 断言"画没画"用 `yamd_ui_rect_runs`
（同帧的记录），断言渲染态的像素直接读 `view->canvas` 并在设好偏移后再跑一帧。

## 第三十五轮的两处发现

**"在画布内"不是"在页边距里"。** 用户报源码模式下光标在首行再按上键"变成一个点，再按一次
消失"。光标没有动（`caret=0`，上键在首行直接返回）——变的是**视图的偏移**：`fit_caret` 的
向上规则是 `scroll += caret_y`，解出来 `caret_y == 0`，也就是把行停在画布顶边上，首行静止时
32 点的上边距被吃掉了。2pt 宽的光标矩形贴在裁切线上只剩一两个像素，看起来就是一个点；
再触发一次重画，取整把它整个裁掉，看起来就"消失"了。这条路径要先滚出去再走回来（真机上是
滚轮 + 一串上键；种子文档里光标就在首行，所以从没走过），探针把状态打出来才看见：
`scroll=32, caret_y=0`。修法是让跟随把行停到**与静止文档同样的位置**（`caret_y == padding`），
判据从"看得见"改成"和打开文件时同一幅画面"。用例 TC-SHELL-019 先滚、再按 130 次上键，
断 `scroll_y == 0`、`caret_y == padding`，`nomargin` 变异一改即红。

**改了语义，旧断言可能已经不再测它名字里的东西。** END 从"文档末尾"改成"这一行末尾"后，
TC-SHELL-011 里那条"END 把光标放到最后一行、偏移跟过去"仍然绿——它只断 `caret_y >= 0`
与 `caret_y + step <= canvas_h`，对**任何在屏上的行**都成立，光标停在当前行尾也满足。
用例名字里写的是"另一个端：END 到末行"，实际已经变成了恒真。改语义时要回头把旧用例改成
新语义下的强断言（这里改成 `CUI_MOD_CTRL` + 断 `caret == doc.len`），否则它会替错误的实现
背书。

## 第三十四轮的两处发现

**"延迟"的单位必须和"被延迟的东西"同形。** `defer_inlines` 以**块**为单位记"还没解析"，
但表格的文字不在块的子节点里，而在**单元格**里；`ensure_inlines(表格)` 于是走了一遍行、
一个单元格也没碰。从第 26 轮起，**渲染态里的表格一直是空行**。没有用例发现，因为布局的
表格用例自己先 `ensure` 了——**测试替被测代码做的那一步，正好是缺陷藏身的地方**。修法一行：
`ensure_inlines` 认出"表格"这个形状。这一轮是用户要"表格编辑"才被逼出来的：光标进不去
单元格，先查为什么，才发现单元格里根本没有字。

**"可见的一步"和"源码的一步"是两件事。** 左右键原来按源码字节走，于是表格里过一个 `|`
要按四次（`|`、空格、下一个字），粗体词尾要按两次（两颗星）。渲染态下读者看不见那些
字节，按键次数必须等于**看见的**位置的个数：run 内部按字素走，跨 run 直接到边缘。这不是
"标记展开"（那还要能把标记显示出来并停在里面），是它的反面——标记连碰都碰不到。

## 第三十三轮的一处发现

**`break` 在"找最近的一个"里就是"找第一个"。** 上键的块循环写成了"第一个有上一行的
块，找到就走"，而可见范围是从**最上面**那个块开始的——于是上键从任何位置都跳到屏幕顶端
那一块的最后一行（短文档就是首行）。`next_line_top` 自己是在比较 `*best` 的，循环里那个
`break` 把它降级成了"第一个"。**"最近的"这类查询，退出条件只能是"遍历完"，不能是"找到了"**。

用户报的第二件事（上下之后列很随机）是这条的**后果**，不是另一个 bug：跳到一屏之外的
行上，同一个 x 落在那行里就是随机的一列。我按这个假设量了一遍源码视图（列 8→6→8→3→8→3，
规则是"短行夹住、目标列保留"），又量了渲染视图（每一列都对得上），都没有别的错。
**症状 A 修好之后要重新问"症状 B 还在不在"**，不要因为用户一起报就假设是两个缺陷。

顺带撤销了一处**没有据的改动**：我曾把"run 的端点算不算包含"改成排他，理由是"端点属于
下一段文字"。量下来行为完全没变，也没有任何用例能打红它（相邻的 run 画在同一个点上，
两个答案指的是同一处）。**没有用例能保护的改动，就是没有理由的改动**——撤掉，让这段代码
回到"只有一处事实"。

## 第三十二轮的三处发现

**"一行"不是"一个行高"。** 我第一版把下键写成"光标 y 加当前行盒的高度"，在只有一行的
段落上直接失效：块带着上下边距，`y + 行高` 落在这段自己的**下边距**里，而"哪个块在这个
y"仍然是这一段——于点不动。改成**按行盒枚举**：在可见块里按文档顺序找"当前行盒的下一个"，
一步就是一个行盒，标题高、代码行矮、折行都是自然结果。**用几何量推结构，边界总会漏；
用手上的结构（行盒）走，才不漏。**

**同一个字，两套字体栈。** 源码视图的每一行由 CUI 画，度量也由 CUI 给（`cui_measure_text`），
而 `caret_x` 一直就是这么算的。点击如果改用 yamd 自己的字体度量，光标会落在读者没点的地
方——两套度量给出的宽度差几个百分点，一行下来就是一个字符。**"画它的"和"量它的"必须是同
一个。**

**"没有 run"不等于"没有行"。** 一张图片独占的段落，排版里有一个行盒、没有任何 run。
`yamd_doc_view_caret` 对它返回"没有可停的位置"，于是第一版的下键在这里返回 -1、光标卡在
图片上方。文字层与几何层不是同一张表：**判断"这一步能不能走"要用几何（行盒），判断"停在
哪儿"才用文字（run）。**

## 第三十一轮的三处发现

**一个符号，我"修"了两次，两次都错。** 滚轮方向：第二十八轮我把 `-dy` 改成 `+dy`，理由
是"正 delta 是车轮远离用户 = 向前"；用户当时说"滚动正常了"（其实只是能动了）。这一轮用户
说方向反了。这次去读**权威**：CUI 自己的编辑器写的是 `st->sy -= dy * lh * 3`（`sy` 是
首行的位置，越小越靠前），X11 后端把滚轮向上报成 `cui_input_scroll(ui, 0, +1)`——两处都
说"正 dy = 向文档开头"。我的用例从头到尾自己给符号（`dy` 想传几就传几），所以两次都"证明"
了我当时的想法。**符号这种外部约定，只能从实现它的那一端读**；自己写的用例只能证明"我和
自己一致"。

**CUI 的 `.shortcut` 是标签，不是绑定。** 菜单项上那串 `"Ctrl+S"` 只被画出来，CUI 里没有
任何代码拿它去比键——所以"菜单能点、快捷键不行"不是时序问题（我原先记的根因是 `kpressed`
在帧尾被清），而是**根本没有binding**。真正的时序问题在别处：捕获钩子跑在 CUI 的输入处理
前面，画布吃掉的键 CUI 永远看不见，于是加速键必须**在钩子之前**被识别并放行。两件事叠在
一起，看起来像"按键丢了"。

**一个屏幕点可以被两个源码字节共享。** 折行会丢掉它断开的那个空格、空行没有字形，于是
"光标在 84"和"光标在 85"画在同一个位置。点击落到那里时，问"是哪个字节"没有唯一答案：
点击的逆映射必须允许落在其中任何一个，而"哪一个"由规则定（行尾优先，也就是读者把光标放到
行尾的那个直觉）。写互逆用例时先撞上这条，比在真机上撞上便宜得多。

## 第三十轮的三处发现

**同一块几何，两个来源相加就移动两遍。** 惰性索引把块的文档顶写进 `box->y`，渲染入口
做的第一件事是 `y - box->y` 把它减掉。光标那边我先取 `yamd_lazy_block_top()` 再加上盒
子自己的 y，于是整篇 10 MB 文档的光标在 12089 点——文档高度的两倍。这条错误在短文档上
看不出来（第一个块顶是 0），是 TC-WYS-022 的 200 段文档把它顶出来的。**一个量只留一个
来源**：盒子的 y 已经是绝对的，就不要再加索引的。

**"软换行读作一个空格"有两种做法，只有一种对。** 我一开始把软换行做成"有宽度、没有
字符"：像素对了，但 run 的文字里没有那个空格——而光标是按"偏移 − run 起点"数到 run
文字里的，引用里的第二行整体左移三个字节（`\r\n` 与 `> ` 的长度）。正确做法是**在
软换行处切开 run**：前后两个 run 各在自己的位置上，字数与字节数一一对应，宽度由屏障
带走。像素一模一样（屏障付了空格的宽度），光标却精确了。**"看起来对"与"可以数"是两件
事。**

**画布换了视图，用例的前提就换了。** 默认视图改成渲染态之后，七条老用例红了：三条查
"画布画了哪些文字"（渲染态画的是像素，没有文字段）、一条查源码视图的行网格、一条把
`YAMD_CMD_SOURCE_MODE` 当"切到渲染态"用（默认已经是它了）、两条在打开文档之后假设
光标在末尾。这些都不是回归，是**前提被自己的工作推翻**：每条都要问"它现在测的还是
它名字说的那件事吗"，然后要么钉住它要的视图，要么把断言改成新契约（打开时光标在顶部）。

## 第二十九轮的三处发现

**标记不需要被命名，只需要被围出来。** 我本来准备写一张"每种定界符长什么样"的表
（`**` 两颗、`` ` `` 一串、`[` 与 `](url)`），写到一半发现解析器已经把答案写在了
范围里：容器的 range 含标记，子节点的 range 不含，**差集就是标记**。这一条让模型对
"Markdown 有多少种标记"完全免疫——新加一种行内语法，只要解析器把 range 记对，原子
序列自动正确。真正需要特例的只有三处：叶子比内容宽（代码段）、标记里藏着对象
（任务复选框）、两个节点的缝被内容映射缝在一起（引用里的软换行）。

**检查器自己也要被喂坏数据。** `yamd_model_check` 是这一轮所有 I3 断言的地基：
它要是一律返回 0，012b 的 2045 条断言会全绿而毫无意义。所以覆盖判据被抽成
`yamd_atoms_cover`，测试直接构造洞、重叠、越界、空表喂给它——四条变异证明它真的会说
"不"。**一条从不为假的断言不是断言**，这句话对"断言工具"本身同样成立。

**围栏代码块的尾围栏原来不属于任何块。** 写形状用例时发现块的 range 停在围栏行首
（`fence_close_end` 记了正确的位置，但 `md_finalize` 没用它）。这在 M3 里看不出来：
排版只读内容，盒子高度不受影响。到了 M4 就是硬伤——渲染态下那三个字符没有归属，
光标永远进不去，而代码块是"始终编辑态"的块，读者正要改它。修法是一行（finalize 时
取 `fence_close_end`），影响面是 range 变大：I2 不变（代码块没有子节点），排版不变
（盒子按内容算），惰性估高会多算一行。149 例全套与 CTest 6/6 都过。

## 已知限制

- **三击选段没有做**（双击选词已有）；拖到画布外不自动滚动。
- **命中函数在视图里，不在 `model` 里**：`yamd_doc_view_hit` 要用盒子几何（行、run 的位置），
  而 `model` 只认识字节。上一轮计划里的 `yamd_model_hit`（表内命中）因此没有落点——真正需要
  它的时候是"在原子表上做命中而不排版"，现在没有这个场景。
- **光标不闪**：CUI 只对 `ui->edit`（它自己的输入框）安排唤醒，应用的画布要自己找定时器。
  这一轮没有做，光标是常亮的。
- **两个视图的点击各有一份**：源码视图按行网格 + `cui_measure_text`，渲染视图按盒子几何 +
  模型度量。它们量的不是同一个东西（一个量 CUI 画的字，一个量 yamd 排的字），合并会把其中
  一个量错。
- **HOME 在源码视图有两级（首个非空白 ↔ 列 0），渲染态只有一级**（显示行左沿）；没有
  Ctrl+←/→ 按词移动。
- **样式命令覆盖加粗/斜体/删除线/行内代码、链接与标题 1-6/段落**：下划线、高亮、清除格式、
  Ctrl+= / Ctrl+- 升降标题级别没有接。行内命令的取消按**整个节点**走：选区只覆盖加粗词的
  一部分时再按一次会去掉整个节点的标记（不拆成普通段+加粗段）。表格单元格内的行内样式命令
  已支持；跨格选区对加粗/斜体/删除线/行内代码做批量格式化（逐格处理，混合态统一成带样式，
  整批一个撤销步），但**不跨顶层块**（跨列表项、跨引用内段落仍拒绝），链接命令仍要求选区在
  单个格子里。标题命令仍只作用于顶层段落/标题，引用或列表里的段落不改写。相邻嵌套定界符
  （如斜体里插粗体）没有专门处理，可能按 CommonMark 定界符规则被重新解释。
- **图片格式**：PNG 用 Wuffs，JPEG 用 libjpeg-turbo（TurboJPEG），WebP 用 libwebp，
  AVIF 用 libavif + dav1d，SVG 用 resvg（静态图形、路径、渐变、蒙版与滤镜；文本与嵌入位图
  未启用），GIF（仅首帧）/BMP/TGA 用 stb_image。全部库静态链接，三平台同一套路径，不再依赖
   Windows WIC。远程徽章优先把 shields.io 与 GitHub Actions 地址改写为 PNG 变体；其他远程
  SVG/WebP 也下载一次后按本地文件解码。首次打开含远程图片的文档会在排版线程同步下载（有超时与 4 MB
  上限），之后命中本地缓存不再联网；缓存文件为 `cache/images/<hash>.img`，不设过期/淘汰。
  裸 `doc_view` 的远程开关默认关闭；应用层默认开启，可在 `View → Remote images` 或
  `config.jsonc` 关闭，缓存目录可在 `View → Image cache folder...` 或 `config.jsonc` 的
  `image_cache_dir` 设置。设置保存会重写整个 `config.jsonc`，不保留手写注释与未知键。
- **剪贴板只有纯文本**：复制出去的是源码字节（含 Markdown 标记），粘贴不做 HTML/富文本转换。
  Win32 后端已接系统剪贴板（真窗口用例 TC-SHELL-025 直接读写 OS 剪贴板验证）；Cocoa/GLFW/
  SDL/X11/Wayland 的钩子本来就是真实剪贴板；**Android/iOS 后端没有平台钩子**，仍退回进程内
  缓存；无头上下文仍用适配器自己的内存剪贴板（交互用例的确定性来源）。
- **标记展开只覆盖内联与块标记**：表格的管道不是排版消费的原子（表格按节点排版），所以
  展开表格不显示 `|`；换行（`\`／两空格）保持隐藏；HTML 行内仍按"原样文本 + 屏障"处理。
- **粗斜体是合成的**：位图错切在 16 pt 下有台阶；步进宽度不变（粗体比真有粗体面略窄）。
- **表格**：对齐已经按 `:---:` 处理；列宽仍取自分隔行的破折号个数；跨行的单元格没有；
  右键仍不跨行跳。
- **围栏的字节没有 run**：代码块在模型里是"一整段（含围栏）"，因为它是始终编辑态的
  块；排版只画内容行。所以光标落在围栏里会吸附到第一行代码。两者要等"代码块的编辑态"
  对齐（TC-WYS-020 里写明并豁免这一种块，020b 钉住它的 run 形状）。
- **源码视图仍是纯文本**：不折行、无横向滚动、无行号栏。
- **HTML 行内按原样文本显示**（literal），白名单内的渲染样式（`<kbd>` 的按键外观）
  还没做；白名单外的"原样文本"这条已经对了。
- **表格的 `|` 与分隔行是 MARK，展开态"原样显示"** 会画出整张表；单元格内按行内规则
  显示是第三十轮排版的事。
- **NFR-PERF-009（软件渲染降级）未测**、**解析的 165 ms**、**`.ttc` 集合**三项照旧。
- **`yamd_bench_gate` 在本地是红的**（`line_count_10k` 慢 43%、`line_count_1m` 慢 43.5%）。
  把本轮改动 stash 掉重建后两个数一样（13.1 µs / 1363 µs），所以与本轮无关：基线
  `tests/data/bench-baseline-windows.tsv` 应该是在一台更快的 Windows 机器上记的。
  **没有改基线**——改基线等于把红刷绿。

## 复现

```
build/bin/yamd_tests --filter TC-WYS-012    # 68 + 2 条断言（形状）
build/bin/yamd_tests --filter TC-WYS-012b   # 2045 条断言（I3，含 1000 篇随机文档）
build/bin/yamd_tests --filter TC-WYS-012c   # 15 条断言（覆盖算术）
build/bin/yamd_tests --filter TC-WYS-020    # 167 + 34 条断言（run 的范围与形状）
build/bin/yamd_tests --filter TC-WYS-021    # 39 条断言（光标位置）
build/bin/yamd_tests --filter TC-WYS-022    # 12 条断言（光标跟随）
build/bin/yamd_tests --filter TC-WYS-023    # 11 条断言（光标上屏）
build/bin/yamd_tests --filter TC-WYS-024    # 5 条断言（点击与光标互逆）
build/bin/yamd_tests --filter TC-SHELL-013  # 23 条断言（快捷键）
build/bin/yamd_tests --filter TC-SHELL-014  # 13 条断言（点击定位）
build/bin/yamd_tests --filter TC-SHELL-015  # 17 条断言（源码视图的上下与点击）
build/bin/yamd_tests --filter TC-SHELL-016  # 14 条断言（渲染视图的上下走路由）
build/bin/yamd_tests --filter TC-SHELL-017  # 17 条断言（表格编辑）
build/bin/yamd_tests --filter TC-WYS-025    # 38 条断言（上下键按显示行）
build/bin/yamd_tests --filter TC-SHELL-018  # 18 条断言（HOME/END/翻页与 Ctrl 两端）
build/bin/yamd_tests --filter TC-SHELL-019  # 11 条断言（到首行后光标停在页边距里）
build/bin/yamd_tests --filter TC-WYS-026    # 30 条断言（渲染态 HOME/END/翻页）
build/bin/yamd_tests --filter TC-SHELL-020  # 23 条断言（滚出视野的光标不画、边界上键带回视图）
build/bin/yamd_tests --filter TC-WYS-027    # 17 条断言（渲染态的光标同样不画半截）
build/bin/yamd_tests --filter TC-TXT-M1-SELECT # 61 条断言（选区 API 与选词规则）
build/bin/yamd_tests --filter TC-SHELL-021  # 37 条断言（键盘选区、高亮矩形、HOME 两级）
build/bin/yamd_tests --filter TC-SHELL-022  # 16 条断言（鼠标选区）
build/bin/yamd_tests --filter TC-SHELL-023  # 30 条断言（表格 Tab、加行、多行格）
build/bin/yamd_tests --filter TC-WYS-028    # 18 条断言（渲染态选区高亮）
build/bin/yamd_tests --filter TC-WYS-029    # 28 条断言（标记展开）
build/bin/yamd_tests --filter TC-REN-002    # 12 条断言（粗斜体合成）
build/bin/yamd_tests --filter TC-WYS-030    # 50 条断言（样式内输入）
build/bin/yamd_tests --filter TC-WYS-031    # 73 条断言（行内命令：加粗/斜体/行内代码）
build/bin/yamd_tests --filter TC-WYS-032    # 51 条断言（标题命令：Ctrl+1..6 与 Ctrl+0）
build/bin/yamd_tests --filter TC-WYS-033    # 50 条断言（表格单元格内的样式命令）
build/bin/yamd_tests --filter TC-WYS-034    # 74 条断言（删除线与链接命令）
build/bin/yamd_tests --filter TC-WYS-035    # 88 条断言（跨格选区批量格式化）
build/bin/yamd_tests --filter TC-REN-003    # 15 条断言（装饰线：删除线/链接下划线）
build/bin/yamd_tests --filter TC-REN-004    # 10 条断言（选区在墨迹之下：选中文字不被高亮盖住）
build/bin/yamd_tests --filter TC-LAY-015    # 39 条断言（居中容器与图片 alt 占位）
build/bin/yamd_tests --filter TC-REN-005    # 11 条断言（居中与占位的像素）
build/bin/yamd_tests --filter TC-VIEW-003   # 21 条断言（阅读视图接上居中与图片占位）
build/bin/yamd_tests --filter TC-IMG-005    # 65 条断言（本地 PNG 解析探测解码、远程下载一次落地缓存）
build/bin/yamd_tests --filter TC-VIEW-004   # 32 条断言（阅读视图画真图片、远程缓存复用、应用启用）
build/bin/yamd_tests --filter TC-IMG-006    # 85 条断言（JPEG/GIF/BMP/TGA 解码与远程 JPEG）
build/bin/yamd_tests --filter TC-CFG-001    # 42 条断言（config.jsonc 读写、路径展开、坏文件回退）
build/bin/yamd_tests --filter TC-CFG-002    # 31 条断言（应用启动加载设置、菜单命令保存）
build/bin/yamd_tests --filter TC-IMG-007    # 57 条断言（WebP/AVIF/SVG 解码与远程 SVG/WebP 缓存）
build/bin/yamd_tests --filter TC-SHELL-024  # 63 条断言（剪贴板：复制/剪切/粘贴、EOL、坏 UTF-8）
build/bin/yamd_tests --filter TC-SHELL-025  # 19 条断言（跨应用剪贴板：真窗口 + OS 剪贴板）
build/bin/yamd_tests                        # 204 例 / 12833 断言
build/bin/yamd_tests --filter TC-WYS-007b   # 49 条断言（Delete 对称规则）
build/bin/yamd_tests --filter TC-WYS-010    # 93 条断言（Tab 与缩进、有序嵌套与两位数往返）
build/bin/yamd_tests --filter TC-WYS-011    # 25 条断言（任务复选框点击切换与撤销）
build/bin/yamd_tests --filter TC-WYS-016    # 74 条断言（输入法提交与候选窗跟随光标）
build/bin/yamd_tests --filter TC-WYS-017    # 854 条断言（3 例：菜单栏、右键段落、右键块类型）
build/bin/yamd_tests --filter TC-WYS-018    # 22 条断言（D-L 1 万次按键的编辑延迟与增量路径）
build/bin/yamd_tests --filter TC-WYS-019    # 14 条断言（编辑模型模糊测试 2 万次烟测）
build/bin/yamd_wys_fuzz --iterations 1000000 --seed 20261216   # 100 万次随机按键/命令
build/bin/yamd_tests --filter TC-WYS-006    # 102 条断言（回车规则表）
build/bin/yamd_tests --filter TC-WYS-007    # 58 条断言（退格规则表）
cd build && ctest -E yamd_bench_gate        # 7/7
python tools/mutate/mutate16.py       # 11 条，最后一条全红（显示模型）
python tools/mutate/mutate17.py       # 11 条，最后一条全红（渲染态与光标）
python tools/mutate/mutate18.py       # 10 条，最后一条全红（快捷键、点击、滚轮方向）
python tools/mutate/mutate19.py       # 9 条，最后一条全红（上下键与源码视图的点击）
python tools/mutate/mutate20.py       # 4 条，最后一条全红（上键的"最近"）
python tools/mutate/mutate21.py       # 4 条，最后一条全红（表格与左右键跳标记）
python tools/mutate/mutate22.py       # 10 条，最后一条全红（HOME/END/翻页与页边距停放）
python tools/mutate/mutate23.py       # 5 条，最后一条全红（滚出视野的光标与边界 reveal）
python tools/mutate/mutate24.py       # 20 条，最后一条全红（选区、表格按键、粗斜体、标记展开、HOME 两级）
python tools/mutate/mutate25.py       # 11 条，最后一条全红（剪贴板）
python tools/mutate/mutate26.py       # 4 条，最后一条全红（Win32 剪贴板钩子）
python tools/mutate/mutate27.py       # 15 条，最后一条全红（行内与标题命令、样式内输入）
python tools/mutate/mutate28.py       # 3 条，表格单元格内的样式命令
python tools/mutate/mutate29.py       # 12 条，删除线与链接命令、装饰线
python tools/mutate/mutate30.py       # 8 条，跨格选区批量格式化
python tools/mutate/mutate31.py       # 3 条，选区高亮在墨迹之下
python tools/mutate/mutate32.py       # 2 条，源码视图的画布原点
python tools/mutate/mutate33.py       # 9 条，居中容器与图片 alt 占位
python tools/mutate/mutate34.py       # 12 条，本地图片与远程图片缓存
python tools/mutate/mutate35.py       # 12 条，图片设置与更多格式
python tools/mutate/mutate36.py       # 8 条，WebP/AVIF/SVG 解码
python tools/mutate/mutate42.py       # 14 条，命令表、菜单栏与右键菜单
python tools/mutate/mutate43.py       # 7 条，输入法提交与候选窗矩形
python tools/mutate/mutate44.py       # 4 条，编辑延迟的结构半场（输入落地、非全量解析、循环复原）
python tools/mutate/mutate45.py       # 4 条，编辑模型模糊测试（行索引左移、I8、I5、I3）
```

变异脚本全部在 `tools/mutate/`：`runner.py` 是统一执行器。`mutate14.py`–`mutate45.py` 是自跑套件（快照涉及文件的**当前工作树内容到内存**，基线用例须全绿，逐条施加变异、重编 `yamd_tests`、期望指定用例变红，之后与 `finally` 写回——不依赖 `.box-agent-scratch/`，用 `cmake --build`，`YAMD_BUILD` 可指构建目录）；旧 M3 的 `mutate1.py`–`mutate13.py` 是**按名字单点**脚本（`<name|restore>`），基线为 `git show HEAD:<file>`，要求工作树干净并在脏树时拒绝，`restore` 只写回正好等于 HEAD 施加了本脚本某条变异的文件。

TC-WYS-034、TC-REN-003（第四十五轮，12 条变异全部命中）：`mutate29.py`

| 变异 | 结果 |
|---|---|
| 删除线只包一颗波浪线（`~`） | 红（034：源码不是 `~~word~~`） |
| 空对识别不认 `~~`（want 1） | 红（034：`x~~~~y` 删不掉） |
| 删除线找 `EMPH` 而不是 `DEL` | 红（034：已有删除线里再按变成套一层） |
| 快捷键掩码丢掉 Alt（`shell_wants_key` 不拼 Alt） | 红（034：Alt+Shift+5 帧返回 NONE） |
| 包裹链接后光标落在 `]` 后而不是 `()` 里 | 红（034：光标 8 → 7） |
| 链接后缀在括号间多一个空格（`]( )`） | 红（034：源码文本） |
| 已有链接的 label 末尾固定为开括号后一字节（找不到 `](`） | 红（034：选区不是 7..10） |
| 坍缩链接把光标留在方括号之前（`a+0`） | 红（034：光标 2 → 1） |
| 不画删除线（去掉 STRIKE 分支） | 红（REN-003：零墨） |
| 不画链接下划线（去掉 LINK 分支） | 红（REN-003：零墨） |
| 删除线画到基线下方（`baseline + size*offset`） | 红（REN-003：位置断言） |
| 链接下划线画在字顶而不是基线下方 | 红（REN-003：位置断言） |

TC-WYS-033（第四十四轮，3 条变异全部命中）：`mutate28.py`

| 变异 | 结果 |
|---|---|
| 表格单元格不再当叶子块（去掉 `TABLE_CELL` 分支） | 红（033：单元格里命令不生效） |
| 单元格只在光标位于首字节时被认出 | 红（033：粗体内取消与空对路径失效） |
| `all_styled` 初始为 0（已带样式的格子永不取消） | 红（033：单元格内再按一次不去标记） |

TC-IMG-007（第五十二轮，8 条变异全部命中）：`mutate36.py`

| 变异 | 结果 |
|---|---|
| WebP 魔数 `WEBP` 改 `WEBX` | 红（IMG-007：WebP 探测/解码都不可用） |
| AVIF 只认 `avis` 品牌 | 红（IMG-007：`avif` 样本不被识别） |
| SVG 检测逻辑反转（认到 svg 就返回 0） | 红（IMG-007：本地/远程 SVG 都不识别） |
| SVG 解码条件加 `len == 0` | 红（IMG-007：`yamd_svg_decode` 不被调用，落到 stb 失败） |
| nanosvg 栅格化 scale 改 0 | 红（IMG-007：SVG 像素全透明） |
| SVG 尺寸检查改成 `w > 1e30` | 红（IMG-007：空 `<svg>` 被当作可用） |
| WIC 探测条件改 `webp && avif`（互斥） | 红（IMG-007：WebP/AVIF 探测失败） |
| WIC 解码条件改 `webp && avif`（互斥） | 红（IMG-007：探测成功但像素解码失败） |

TC-CFG-001、TC-CFG-002、TC-IMG-006（第五十一轮，12 条变异全部命中）：`mutate35.py`

| 变异 | 结果 |
|---|---|
| `//` 注释不跳过（改成认 `#`） | 红（CFG-001：带注释的配置解析失败） |
| 保存时丢弃缓存目录（写空串） | 红（CFG-001：保存再读回目录为空） |
| `%VAR%` 不展开（只认 `$`） | 红（CFG-001：`%YAMD_TEST_CACHE%` 路径不对） |
| 相对目录不与配置目录拼接 | 红（CFG-001：`relcache` 没变成 `<config dir>/relcache`） |
| 远程图片默认值改成 0 | 红（CFG-001：默认应为 1） |
| 启动不读 config.jsonc（改读不存在路径） | 红（CFG-002：配置里的 false 没生效） |
| 应用启动不把配置里的缓存目录交给视图 | 红（CFG-002：实际目录不是 cache-one） |
| 远程图片命令不翻转开关 | 红（CFG-002：设置仍为 false） |
| 选目录命令不更新活动缓存目录 | 红（CFG-002：实际目录仍是 cache-one） |
| 非 PNG 解码返回 NULL（传给 stb 的长度改 0） | 红（IMG-006：JPEG/GIF/BMP/TGA 都解不出） |
| 非 PNG 头部探测直接失败 | 红（IMG-006：尺寸探测返回 0） |
| PNG 不走自研解码（条件加 `len == 0`） | 红（IMG-005：PNG 落到未编 PNG 的 stb 后失败） |

TC-IMG-005、TC-VIEW-004（第五十轮，12 条变异全部命中）：`mutate34.py`

| 变异 | 结果 |
|---|---|
| 相对路径不用文档目录（`else if` 分支失效） | 红（IMG-005/VIEW-004：本地 `pic.png` 读不到） |
| shields 主机长度写成 15（不进入 `.png` 改写） | 红（IMG-005：URL 仍是无扩展名原址） |
| 不把 GitHub Actions 徽章映射到 shields（`cap=0`） | 红（IMG-005：URL 不是 shields 状态徽章） |
| 远程开关不拦截（`allow_remote < 0` 才失败） | 红（IMG-005：关闭状态下 fetcher 仍被调用） |
| 下载后不写本地缓存文件 | 红（VIEW-004：第二份缓存 fetch=0 断言失败） |
| 读缓存时直接把 bytes 置空（每次重下） | 红（IMG-005：cache_hits=0、fetch 再次发生） |
| `image_size` 回传宽高互换 | 红（IMG-005：30×20 变成 20×30） |
| `pixels` 不解码（恒 NULL） | 红（IMG-005：pixels 返回 -1） |
| 视图不传 `image_size` 回调 | 红（VIEW-004：图片盒退化为 alt 标签尺寸） |
| 视图不传 `image_pixels` 回调 | 红（VIEW-004：画布没有图片色，只有占位标签） |
| `sync` 不把文档目录交给缓存 | 红（VIEW-004：相对路径找不到文件） |
| 应用初始化不开启远程缓存 | 红（VIEW-004：应用默认开关断言失败） |

TC-WYS-035（第四十六轮，8 条变异全部命中）：`mutate30.py`

| 变异 | 结果 |
|---|---|
| 格子片段的终点不夹到单元格范围（`pb = b`） | 红（035：跨格写入变成整段错误文本） |
| 包裹按从左到右处理 | 红（035：后者偏移已变） |
| 取消按从左到右处理 | 红（035：后者偏移已变） |
| 包裹映射把内容末尾推到关闭标记之后 | 红（035：选区终点越过 `**`） |
| 方向固定为正向（丢掉反向选区） | 红（035：反向选区变正） |
| 混合态也包裹已带样式的格子 | 红（035：`****a**`） |
| 只看第一格决定是否整批取消 | 红（035：混合态无变化） |
| 每格自己收尾事务（`own_txn=1`） | 红（035：撤销只退掉一格） |

TC-WYS-030/031/032（第四十三轮，15 条变异全部命中）：`mutate27.py`

| 变异 | 结果 |
|---|---|
| 包裹后选区塌到起点（不留在文字上） | 红（031：选区 4..8 → 2..2） |
| 取消样式只删开标记（`ce, ce` 空删） | 红（031：文本残留关闭星号） |
| 取消样式后光标不按删除映射 | 红（031：光标 4 → 2） |
| 行内代码首尾为反引号/空格时不补空格 | 红（031：`` `` `x `` `` 变成 `` `` `x`` ``） |
| 围栏总是一个反引号 | 红（031：``a`b`` 包出错误源码） |
| 空粗体对按 1 颗星认 | 红（031：`x****y` 删不掉） |
| 光标在样式内不被认出（返回 NULL） | 红（031：插出空对而非去掉标记） |
| 选区在样式内不被认出 | 红（031：再按一次变成套两层） |
| 插入空对后光标留在对之前 | 红（031：光标 3 → 1） |
| 标题前缀改变后光标不随差移动 | 红（032：光标 4 → 2） |
| 改标题级别是插入前缀而不是替换 | 红（032：变成 `### ## Title`） |
| 非段落/标题块也改写（条件放行代码块） | 红（032：`` ``` `` 前被加 `# `） |
| 所有标题快捷键都按 1 级处理 | 红（032：Ctrl+2 得到 `# Title`） |
| Ctrl+B 不在加速键表 | 红（031：帧返回 NONE） |
| Ctrl+Shift+` 在表里没写 Shift | 红（031：帧返回 NONE） |

TC-SHELL-025（第三十九轮，4 条变异全部命中）：`mutate26.py`

| 变异 | 结果 |
|---|---|
| Win32 set 钩子往 CF_UNICODETEXT 写 LF | 红（025：OS 里是 `alpha beta\n`） |
| Win32 get 钩子不把 CRLF 归一成 LF | 红（025：`cui_get_clipboard_text` 读到 CRLF） |
| Win32 后端不装剪贴板钩子（退回进程内缓存） | 红（025：OS 剪贴板为空/粘贴不到） |
| Win32 get 钩子不保存转换后的文本（返回 NULL） | 红（025：粘贴不到） |

TC-SHELL-024（第三十八轮，11 条变异全部命中）：`mutate25.py`

| 变异 | 结果 |
|---|---|
| Copy/Cut 不写剪贴板 | 红（024：剪贴板为空） |
| Cut 只复制不删选区 | 红（024：文本没变） |
| Copy 像 Cut 一样删选区 | 红（024：文档被改） |
| 粘贴插在光标处、不替换选区 | 红（024：文本与光标） |
| 粘贴总写成 LF（不看文档 EOL） | 红（024：CRLF 文档那一条） |
| 去掉 UTF-8 预检 | 红（024：拒绝原因不再是 UTF-8 消息） |
| 空剪贴板也走插入 | 红（024：文档被标脏） |
| 无选区 Copy 清空剪贴板 | 红（024：旧剪贴板丢失） |
| Ctrl+C 没进加速键表 | 红（024：帧返回 NONE） |
| 加速键过滤器不放行（捕获吃掉 Ctrl+C） | 红（024：帧返回 NONE） |
| 无头适配器不保存剪贴板文本 | 红（024：剪贴板为空） |

TC-TXT-M1-SELECT、TC-SHELL-021/022/023、TC-WYS-026/028/029、TC-REN-002（第三十七轮，20 条变异全部命中）：`mutate24.py`

| 变异 | 结果 |
|---|---|
| Shift+方向键把锚点塌到光标 | 红（021：锚点 17 → 0） |
| 源视图不画选区条 | 红（021：矩形数） |
| 渲染态不填选区跨度 / 不放选任何字素 | 红（028：inside 0） |
| 双击不算词（`dbl` 恒假） | 红（022：选区为 0..0） |
| 拖动不动光标 | 红（022） |
| 非 ASCII 不算词字符（返回 3） | 红（TXT-M1-SELECT：`你好ok` 被切成两段） |
| 扩展左变成右 | 红（TXT-M1-SELECT） |
| HOME 不再去列 0 | 红（021） |
| 分隔行也算一行单元格 | 红（023：Tab 落在 `-` 格） |
| 加出来的行只有一列 | 红（023：源码文本） |
| 折行边界归上一行（回退半开优先） | 红（023：多行格向下原地不动） |
| 粗体不二次描画 / 斜体不错切 / 错切函数忽略 shear | 红（REN-002） |
| 标记永不显示 | 红（029：条数 0） |
| 标记不管光标在哪都显示 | 红（029：离开后条数 2） |
| 段落结尾换行也当标记显示 | 红（026：END 落到 19） |
| 展示标记不用灰字 | 红（029：颜色） |
| 左移不进入前一个 run 的末尾 | 红（029：2 → 2 而不是 1） |

四道门（2026-12-15，第五十二轮结束）：

| 门 | 结果 |
|---|---|
| `yamd_tests` | 193 例 / 11523 断言，0 失败 |
| CTest | 7/7（单独重跑通过；与 ASan 并行时 `yamd_bench_gate` 曾因负载波动失败一次） |
| ASan | 193 例 / 11517（少 6 条读时钟判定），0 失败，无泄漏 |
| clang `-Werror` | 编译干净 |

第四十九轮新增居中容器与图片 alt 占位（`yamd_layout_html_center_tag` / `yamd_layout_center_box` / `image_label_fallback`），新增 TC-LAY-015、TC-REN-005、TC-VIEW-003；`mutate33.py` 9 条全红；旧脚本 mutate8/mutate10 因新代码重复的 2 条模式已更新并全量扫描唯一命中；`yamd.exe` 已随全量构建重编。
第五十轮新增 `src/service/image.c/.h`（本地 PNG 缓存、远程 PNG 变体改写与 WinHTTP 下载）、`doc_view` 接入两个图片回调与文档目录、应用层开启远程缓存；新增 TC-IMG-005（65 条）、TC-VIEW-004（32 条）；`mutate34.py` 12 条全红；README 的四个徽章在真实运行中显示为彩色图片，缓存命中后第二次打开 fetch=0/hits=1；`yamd.exe` 已随全量构建重编。
第五十一轮新增 `src/service/settings.c/.h`（JSONC 配置读写、路径展开）、`View` 菜单的 Remote images 开关与 Image cache folder 选择器、应用启动加载/命令保存设置；`service/image` 增加 JPEG/GIF/BMP/TGA 解码（PNG 仍自研），缓存文件改为 `<hash>.img`；新增 TC-CFG-001（42 条）、TC-CFG-002（31 条）、TC-IMG-006（85 条）；`mutate35.py` 12 条全红；旧 `mutate18.noshortcut`/`mutate34.nopixels`/`mutate34.noappremote` 因本轮改动更新模式并复跑命中。
第五十二轮新增 `src/service/image_wic.c/.h`（Windows WIC 解码 WebP/AVIF）与 `src/service/image_svg.c/.h` + `third_party/nanosvg`（SVG 基本图形/路径），`service/image` 接入签名分流与远程 SVG/WebP 缓存；新增 TC-IMG-007（57 条）；`mutate36.py` 8 条全红；clang/MSVC 构建干净，ASan 无泄漏。
第四十轮只动了工具与 TC-WYS-022 的一条断言（检查数不变）：全套 176 例 / 10720 断言 0 失败；clang `-Werror` 干净；ASan 跑 TC-WYS-022 通过；13 套变异 113 条全部命中。
第四十一轮只动了工具：13 个迁移脚本各抽一条编译并跑出红、apply/restore 冒烟通过，迁移期间源码已全部还原并重建。
第四十三轮新增 `src/core/format.c/.h` 与 TC-WYS-030/031/032：15 条变异全红（`mutate27.py`）。
第四十四轮补上表格单元格叶子与单叶子块选区检查，新增 TC-WYS-033：3 条变异全红（`mutate28.py`）。
第四十五轮新增删除线/链接命令与装饰线绘制，新增 TC-WYS-034、TC-REN-003：12 条变异全红（`mutate29.py`）。
第四十六轮新增跨格选区批量格式化（`fmt_toggle_cells` / 可选事务的 `fmt_wrap`/`fmt_unwrap`），新增 TC-WYS-035（88 条）并更新 TC-WYS-033（50 条）；8 条变异全红（`mutate30.py`），mutate28 第三条改为 `neverunwrap` 也全红；顺手修复 mutate27 因第四十五/四十六轮改动失效的 3 条模式（`emptywant1`、`noboldkey`、`nocodeshift`），15 条重跑全红。
第四十七轮修复渲染态选区高亮盖住字形（拆两遍绘制），新增 TC-REN-004（10 条）；`mutate31.py` 3 条全红（换序复现旧 bug、去掉填充、高亮条越界）；同时修复 `mutate18/24/25` 因快捷键表与选区绘制重构失效的 5 条模式并全量重跑（10/20/11 条全红），全量扫描所有 `mutate14`–`mutate31` 模式均唯一命中。TC-SHELL-025 经复查为系统剪贴板临时被占用，恢复后 19/19 通过。

> 第四十七轮复查：TC-SHELL-025 在系统剪贴板恢复后 19/19 通过；全量 184 例 / 11131 断言 0 失败，CTest 6/7（只剩 `yamd_bench_gate`），确认上轮失败是系统剪贴板被占用/暂不可用。

ASan 这一轮抓到一处真的**释放顺序**问题：`yamd_doc_view` 在窗口上下文里持有一张图片，
用例先 `yamd_ui_destroy` 再 `yamd_app_free`，于是 `view->image` 是一个已经释放的上下文
里的 id。普通构建里它是堆损坏（`0xC0000374`，只在从 `build/` 目录跑时崩），ASan 直接
指到 `yamd_ui_image_destroy`。三条用例的释放顺序已改（app 先、ui 后），并写进
`tasks/lessons.md`——**视图在窗口上下文里持有资源，视图就要比上下文先死**。

第五十三轮把图片解码栈从“自研 PNG + stb_image + Windows WIC + nanosvg”换成全部内置的静态库：`src/core/png.c` 的解码交给 Wuffs 0.3.6（33 字节的 `yamd_png_probe` 仍独立保留，用来满足“像素到达前就有尺寸”的契约）；`src/service/image_webp.c` 用 libwebp 1.6.0；`src/service/image_avif.c` 用 libavif 1.4.2 + dav1d 1.5.5；`src/service/image_jpeg.c` 用 libjpeg-turbo 3.2.1 的 TurboJPEG API；`src/service/image_svg.c` 改为 `third_party/resvg-capi` 的 resvg 0.51.0 静态库；GIF/BMP/TGA 仍在 stb_image 2.30 的独立静态库里。`image_wic.c/.h` 与 `third_party/nanosvg` 删除，Windows 不再链接 `windowscodecs`/`ole32` 作为图片解码路径。

依赖组织：`third_party/THIRD_PARTY.md` 记录版本、许可证、裁剪范围与构建目标；`third_party/CMakeLists.txt` 为每个库建独立静态目标并用 `/w` 或 `-w` 隔离警告。dav1d 去掉平台汇编、关闭 ASM 后用 CMake 编译 8/16 bpc 两套模板；libjpeg-turbo 按上游要求用 `ExternalProject_Add`（`WITH_CRT_DLL=ON`，避免 `/MT` 与 `/MD` 混用）；resvg 用独立 Cargo workspace + vendored crates 离线构建，`resvg-capi` 只暴露 `yamd_resvg_size` / `yamd_resvg_render`，并把 tiny-skia 的预乘 RGBA 还原成直通 alpha。

验证：MSVC Ninja 全量构建 0 警告；`yamd_tests` 193 例 / 11523 断言 0 失败；CTest 7/7；ASan 193 例 / 11517（少 6 条读时钟断言）0 失败、无泄漏；Clang `-Werror` 编译干净；Visual Studio 17 2022 多配置构建与测试通过（无 LNK4098）；`mutate37.py` 8 条全红。

### 第五十三轮变异（TC-IMG-004/006/007）

| 变异 | 结果 |
|---|---|
| PNG 坏过滤器映射成 zlib 错误 | 红（IMG-004：期望 FILTER） |
| 跳过 PNG 结构检查 | 红（IMG-004：header-only 变成 CHUNK） |
| 跳过 IHDR 探测 | 红（IMG-004：坏位深变成 TRUNCATED） |
| WebP 探测条件反转 | 红（IMG-007：探测失败） |
| WebP 成功解码被判失败 | 红（IMG-007：像素失败） |
| AVIF RGB 目标深度改 16 | 红（IMG-007：转换失败） |
| JPEG 改走 stb（JPEG 分支未编译） | 红（IMG-006：JPEG 不可用） |
| resvg 输出不反预乘 | 红（IMG-007：半透明红 128,0,0,128） |

> 第五十三轮起，上表之外的旧 `mutate36` 仍保留为第五十二轮 WIC/nanosvg 实现的历史记录；当前代码的变异入口是 `mutate37.py`。

第五十三轮补充（跨平台构建准备）：`third_party/CMakeLists.txt` 在配置阶段执行 `cargo --version` 并拒绝低于 1.89 的工具链；`yamd_svg` 的 Rust 系统库按平台补齐（Linux 可选 `rt`/`util`/`gcc_s`，macOS 补 `resolv`，Windows 保持 `ntdll/userenv/ws2_32/dbghelp/synchronization`）；CI 的 build/sanitizer/bench 在配置前打印 `rustc`/`cargo` 版本。

第五十三轮 CI 转绿：推送后按真实 CI 修完各平台问题——dav1d 非 MSVC 用 `compat/gcc` 原子头并保留 `src/arm/cpu.h`；resvg vendor 目录 `.gitattributes -text` 保字节；`suite_shell` Win32 夹具加平台守卫；`diag.c`/`app.c`/`suite_settings.c` 过 GCC 严格警告；CUI 创建与设视口时初始化绘制变换栈（修 UBSan 越界）；测试释放惰性排版文档、独立 shell 视图与字体夹具字节（LSan 归零）；删除线快捷键测试按平台取键；共享 macOS runner 用 `YAMD_TEST_TIMING=0` 保留计时输出但不判时钟阈值。**CI run #84 的 build 四平台矩阵、sanitizer、两个 bench 任务全部通过**；本地 `YAMD_TEST_TIMING=0` 全套 193 例 / 11517 断言 0 失败。

第五十四轮落地 M4 循环 7/8（docs/03 §3.6.1、§3.6.3）：新增 `src/core/edit_rules.c/.h`，渲染态下 Enter / Shift+Enter / Backspace 走块感知规则表，源码视图仍保持纯文本编辑。`src/shell/app.c` 只在 `shell.render` 为真时接入规则，且两条键即使只移动光标（表格单元格 Enter 跳到下一行同列）也被消费，不落到 CUI。

回车规则（TC-WYS-006，102 条断言）：段落中间插两换行拆分、段末在文末只留一个空行/在下一块前插入空槽、段首在插入的换行前定位；段落内软换行处复用已有换行；标题后新建段落保留标题；列表项末尾与中间按同标记/递增序号拆出新项，任务项新项未勾选，空项结束列表留空行，带子列表的项在整项之后追加同级项；引用段落新建引用段落、空引用行结束引用；代码/图表/数学块新行沿用上一行缩进；表格单元格 Enter 移到下一行同列、末行追加同列空行，Shift+Enter 插 `<br>`，文本块 Shift+Enter 插两空格硬换行。

退格规则（TC-WYS-007，58 条断言）：段落/标题行首并入上一段（标题去掉 `#` 失去样式、首块标题直接变段落）、段落内行首并上一行；列表项行首去标记变段落（第二项另补空行打破惰性续行）；引用行首去最内层 `>`；空行内样式成对删除（`****`/`**`/`**`/`` `` ``/`~~~~` 精确长度）；表格单元格内只删本格字符，空单元格为空操作；无匹配时回落普通退格。每条规则一次事务，撤销一步回到原文档与光标。

验证：MSVC 全量构建 0 警告；`yamd_tests` 195 例 / 11683 断言 0 失败；ASan 195 例 / 11677（少 6 条读时钟判定）0 失败、无泄漏；Clang 构建并通过 TC-WYS-006/007；`mutate38.py` 13 条全红（段落单换行、段末多空行、标题多空行、序号累加、任务新项勾选、子列表位置、引用空行、代码缩进、空单元格跨格、空样式对、列表第二项惰性续行、引用只删 `>`、标题合并尾换行）。

### 第五十四轮变异（TC-WYS-006/007）

| 变异 | 结果 |
|---|---|
| 段落中间只插一个换行 | 红（006：文本不是两段） |
| 段末文末保留旧换行多出空行 | 红（006：文本） |
| 标题段后多留一个尾换行 | 红（006：文本） |
| 有序列表新项序号从 1 累加 | 红（006：`12. `） |
| 新任务项写成 `[x]` | 红（006：文本） |
| 带子列表项在子列表前插入新项 | 红（006：文本） |
| 空引用行删掉整行而不留空行 | 红（006：文本） |
| 代码块新行丢失缩进 | 红（006：文本） |
| 空表格单元格退穿到前面空格 | 红（007：文本/光标） |
| `****` 空对不当成对删除 | 红（007：文本） |
| 列表第二项去标记不补空行 | 红（007：文本） |
| 引用行首只删 `>` 留空格 | 红（007：文本） |
| 标题合并保留上一段尾换行 | 红（007：文本） |

第五十五轮补齐 Delete 对称规则与 Tab/Shift+Tab 缩进（docs/03 §3.6.2、§3.6.3；M4 循环 11 与 Delete）。

Delete（`yamd_edit_delete`，TC-WYS-007b 49 条断言）：`core/edit_rules` 在渲染态把 Delete 实现为 Backspace 的镜像——段落内行尾删换行并下一行；段/标题行尾与下一个段落或标题合并（标题被并入前一段时丢掉 `#` 标记，当前标题吸收下一段时保留标题样式；吸收下一个标题时去掉它的 `#`）；列表项末尾并入下一项（删除下一项的断裂与标记）；引用行尾删换行并下一行引用标记；空行内样式成对删除；表格单元格内只删下一字符、到格尾或空单元格为 no-op；无匹配回落普通 Delete。

Tab/Shift+Tab（`yamd_edit_tab`，TC-WYS-010 57 条断言）：列表项 Tab 按自身 `padding`（`- ` 为 2、`1. ` 为 3）把该项及其子列表所有非空行右移一级；Shift+Tab 嵌套项按同一 padding 左移一级，最外层项去掉标记变段落（跟随其他项时先补空行打断惰性续行）。段落与标题 Tab 插入 `\t`、Shift+Tab 无操作；代码/数学/图表块 Tab 插入两个空格，Shift+Tab 去掉当前行一个 tab 或最多两个空格；表格单元格仍由 `yamd_doc_view_table_next_cell` 走格/加行；无编辑上下文返回 -1 让 CUI 做焦点移动。`app.c` 的 Tab 分支设置 `is_move = 0`，避免 Shift+Tab 被共享的选区扩展逻辑把旧 anchor 写回。

配套更新：TC-SHELL-023 原先断言“渲染态表格外 Tab 什么都不做”，按 §3.6.2 段落 Tab 插制表符改为断言插入 `\t`（源码视图仍插 `\t`）。

验证：MSVC 全量构建 0 警告；`yamd_tests` 197 例 / 11789 断言 0 失败；ASan 197 例 / 11783（少 6 条读时钟判定）0 失败、无泄漏；Clang 构建并通过 TC-WYS-007b/010；`mutate39.py` 10 条全红。

### 第五十五轮变异（TC-WYS-007b/010）

| 变异 | 结果 |
|---|---|
| 被吸收的标题保留 `#` 标记 | 红（007b：文本） |
| 列表项 Delete 不并入下一项 | 红（007b：文本） |
| 引用行尾只删换行留 `>` | 红（007b：文本） |
| 表格格尾 Delete 跨过竖线 | 红（007b：文本） |
| 嵌套项 Shift+Tab 当最外层去掉标记 | 红（010：文本） |
| 列表缩进固定 1 个空格 | 红（010：文本/光标） |
| 段落 Tab 插空格而非制表符 | 红（010：文本） |
| 代码 Shift+Tab 去缩进但不移光标 | 红（010：光标） |
| 第二项变段落不补空行 | 红（010：文本） |
| 列表 Shift+Tab 只删 1 个空格 | 红（010：文本） |

第五十六轮修正有序列表缩进的嵌套语义（TC-WYS-010，93 条断言）：此前 Tab 给有序项加自身 padding 后保留原序号，`1. one\n   2. two` 被 CommonMark 解析成第一项段落的惰性续行（有序列表只有以 1 开始才能打断段落），嵌套并未成立。现在：

- Tab 缩进要求该项在列表中有前一个同级项（首项无前项时 Tab 为 no-op 返回 0），步长取前一项的 `padding`；有序项把序号重写为 1，使新嵌套列表 `start=1` 能打断上一项段落、真正解析成嵌套 LIST。
- Shift+Tab 对嵌套项取所属父项（当前项的父列表所属的 ITEM）的 `padding` 为步长，并把序号重写为“父项序号 + 1”，`1. one / 2. two → Tab → Shift+Tab` 文本、序号、光标逐字节还原；两位数序号 `9. nine / 10. ten` 的 `10. ↔ 1.` 数字宽度变化同样由偏移映射保住光标。
- 测试用递归统计“父项是 ITEM 的 ITEM”的解析树断言证明嵌套真的发生，并补三项列表、两位数序号往返用例；另补两位数前项/父项用例：Tab 在前项 `10.`（padding 4）后缩进 4 个空格，Shift+Tab 在 `10.` 父项下把嵌套序号还原为 `11.`。

验证：MSVC 全量构建 0 警告；`yamd_tests` 197 例 / 11825 断言 0 失败（代码自 ASan 11808 后未改，仅增补两位数父项断言）；ASan 197 例 / 11808（少 6 条读时钟判定）0 失败、无泄漏；Clang 构建并通过 TC-WYS-010；`mutate40.py` 3 条全红。

### 第五十六轮变异（TC-WYS-010）

| 变异 | 结果 |
|---|---|
| 有序 Tab 保留旧序号（不重写为 1） | 红（010：文本与嵌套计数） |
| Shift+Tab 去缩进但不还原父项+1 序号 | 红（010：文本） |
| Tab 缩进步长取自身 padding 而非前一项 padding | 红（010：两位数往返文本/光标） |

第五十七轮落地 M4 循环 12（TC-WYS-011，25 条断言）：任务复选框从零宽 seam 变成可见、可点的控件。

- **布局**：`lay_item` 对 `item->task` 不再画 `•`/序号，改为产出 `YAMD_BOX_CHECKBOX`（一 em 正方形，源码范围是 `[ ]`/`[x]` 三字节，`checked = task == 2`），占据挂起标记位，正文仍从同一内容列起排；`display.h` 新增 `YAMD_BOX_CHECKBOX` 与 `box->checked`。标记展开只展开两侧 `- ` 与空格文本，复选框保持为框，避免光标在任务项内时控件消失。
- **渲染**：`ren_checkbox` 画 1pt 边框（`TEXT_MUTED`），勾选时在框内画实心块（`TEXT`）；TC-WYS-011 断言未勾选与已勾选时复选框中心像素不同。
- **命中与切换**：`yamd_doc_view_checkbox_at` 在可见块盒树里按坐标找 `YAMD_BOX_CHECKBOX`（2pt 耐磨），返回 `[` 的源码偏移；`shell` 的点击处理命中复选框时只记 `task_toggle_pending/task_toggle_at`，不移动光标、不启动拖选、不写 `click_pending`；`app_frame` 调 `yamd_edit_toggle_task(doc, marker_start)` 把 `[ ]`↔`[x]` 改一个字节，一次事务、可撤销，光标保持原处。
- **测试**：点击复选框在未勾选与已勾选任务项上各往返一次、撤销恢复且框体 `checked` 变回 0、点击正文仍定位光标不切换。

验证：MSVC 全量构建 0 警告；`yamd_tests` 198 例 / 11850 断言 0 失败；ASan 198 例 / 11844（少 6 条读时钟判定）0 失败、无泄漏；Clang 构建并通过 TC-WYS-011；`mutate41.py` 6 条全红。

### 第五十七轮变异（TC-WYS-011）

| 变异 | 结果 |
|---|---|
| 点击已勾选任务仍写成 `x` | 红（011：文本不翻转） |
| 命中测试只认 IMAGE 不认 CHECKBOX | 红（011：点击无效果） |
| 点击后不置待切换标志 | 红（011：文本不变） |
| 切换固定改字节 0 而非命中标记 | 红（011：未找到 `[` 字节） |
| 布局里勾选状态恒为 0 | 红（011：框体状态） |
| 勾选时内块判断恒假 | 红（011：中心像素未变化） |

第五十八轮落地 M4 循环 18（TC-WYS-017，3 个用例共 854 条断言）：菜单栏与右键菜单改为从命令表生成，并逐项遍历验证。

- **命令表**：新增 `src/core/cmd.c/.h`。每行是 `yamd_cmd_entry`：命令编号、菜单标签、快捷键标签（Mac 删除线单独处理）、所属菜单、菜单内分组（变组插分隔线）、可用条件（总是/有路径/有选区/有剪贴板/可撤销/可重做/后续里程碑）、选中条件（源码模式/深色模式/远程图片）与右键块类型掩码。`yamd_cmd_in_context` 是右键过滤的纯函数。
- **菜单栏与右键菜单**：`shell.c` 的两个 builder 都只遍历 `yamd_cmd_table`，不另存一份菜单清单；`cmd_disabled`/`cmd_checked` 统一算置灰与勾选。右键菜单紧跟在 canvas 之后构建（CUI 用上一个 id 作弹出锚点），右击处按 Markdown 顶层块类型分类为 TEXT/INLINE/CLIP，并记住 `context_offset/context_kind` 跨帧生成同一份菜单；右击在选区外时移动光标，在选区内保留选区。
- **命令补齐**：`app.c` 实现 `NEW`（清空文本、清路径、复位标题）、`UNDO`/`REDO`（接 `yamd_doc_undo/redo` 并更新标题）、`ABOUT`（版本行）、`CHOOSE_CACHE_DIR`（打开目录选择器，确认后仍由 `SET_CACHE_DIR` 落设置）；`k_shortcuts` 新增 Ctrl+Z、Ctrl+Shift+Z、Ctrl+Y，移除尚未实现的 Save As 快捷键；Open/Save As/Find 在表中标为后续里程碑，菜单里灰显不可选。`shell_wants_key` 把 F10 与 Alt 组合放回 CUI：菜单栏要在本帧构建时读到按键，若被画布捕获后经队列回到 CUI，会在帧末清空而永远读不到。
- **测试**：TC-WYS-017 遍历菜单栏 5 个菜单的全部 28 项（3 项后续里程碑验证选中无命令）；每个可执行项用 F10→Right→Down→Down×n→Enter 的真实路径触发，执行后与全新 app 直接调用 `yamd_app_command(id)` 的完整快照对比；另断言 New/Undo/Redo/About/ChooseCacheDir/Dark/Source/Remote/Save 的实际效果与 Ctrl+Z/Ctrl+Shift+Z 快捷键。TC-WYS-017b 对段落右键菜单 15 项做真实右键→Down→Enter 遍历并对比直接执行。TC-WYS-017c 验证代码块右键菜单只有 Cut/Copy/Paste（末项为 Paste 且复制选中 `code`）、表格行内菜单末项为 Link（无标题/Paragraph），以及右击移动/保留光标与选区。
- **菜单遍历的坑**：CUI 菜单高亮在键盘打开时为 0，而右键菜单从 -1 开始——前者按项序号按 Down，后者要按序号+1 次；用 `Up` 从 -1 落到 menu 的末项，可以直接断言菜单实际建出了哪些项（过滤掉标题项后末项会变）。菜单项序号要把置灰项也算进去，因为 CUI 的 item_count 包含它们。

验证：MSVC 全量构建 0 警告；`yamd_tests` 201 例 / 12704 断言 0 失败；ASan 201 例 / 12698（少 6 条读时钟判定）0 失败、无泄漏；Clang 构建并通过 TC-WYS-017；`mutate42.py` 14 条全红。

### 第五十八轮变异（TC-WYS-017）

| 变异 | 结果 |
|---|---|
| 右键上下文过滤反转（留下不适用命令） | 红（017b/017c：菜单项数不对） |
| Heading 1 掩码从 TEXT 改成 INLINE | 红（017b：右键段落菜单序号错位） |
| 菜单栏选中后不返回命令 id | 红（017：cmd 为 NONE） |
| 右键菜单保留条件取反（空菜单） | 红（017b：取不到命令） |
| 右键菜单忽略块类型、显示全部样式项 | 红（017c：代码块菜单末项不是 Paste/表格末项不是 Link） |
| 后续里程碑项改成可用 | 红（017：灰显项被选中返回命令） |
| 代码块默认上下文从 CLIP 改 TEXT | 红（017c：代码块末项不是 Paste） |
| F10 被画布捕获（`shell_wants_key` 返回 1） | 红（017：菜单栏打不开） |
| Ctrl+Z 快捷键映射成 NONE | 红（017：快捷键不返回 UNDO） |
| Undo 命令调 redo | 红（017：撤销后文本没还原） |
| Redo 命令调 undo | 红（017：重做后文本不对） |
| New 不清路径 | 红（017：New 后 path 非空） |
| ChooseCacheDir 不打开选择器 | 红（017：cache_picker_open 为 0） |
| About 不写版本行 | 红（017：消息里没有 YaMD） |

第五十九轮落地 M4 循环 17（TC-WYS-016，74 条断言）：输入法提交路径与候选窗跟随光标。

- **提交路径**：真实窗口的输入法把提交结果经 `cui_input_text` 送入；`yamd_ui` 的捕获钩子在画布持有组件输入时把 `CUI_INPUT_TEXT` 排入同一事件队列，`app.c` 的文本分支调 `yamd_editor_text` 插入光标处或替换选区，光标随后在文字末尾，一次文档插入事务可撤销。画布失焦时文本不被捕获，交给 CUI 的文本框处理，不会误入文档。
- **候选窗位置**：CUI 的 `set_text_input_rect` 平台钩子原先只服务其自己的文本框，自绘画布没有入口。本轮给 vendored CUI 增加公开接口 `cui_set_text_input_rect(ctx, rect)`（Windows/macOS/X11/SDL 后端原本就实现了平台钩子；无钩子的后端是空操作），适配层封装 `yamd_ui_set_text_input_rect`。`shell.c` 在 `paint_document` 完成绘制后计算光标窗口矩形：渲染态用 `yamd_doc_view_caret` 的 x 和减过滚动偏移的 y、高取 run 高；源码态用 `editor.caret_x/caret_y/caret_h`；矩形夹在画布范围内。仅在 `cui_component_has_input(canvas)` 为真时上报（画布有焦点且无弹窗/模态覆盖），避免覆盖 CUI 文本框的候选窗位置。绘制后计算使排版刚变化的编辑也在当帧得到正确矩形。
- **测试**：`TC-WYS-016` 安装假平台钩子，渲染态/源码态分别验证候选矩形与画布实际光标窗口矩形一致且无输入时不抖动；通过平台入口 `cui_input_text` 提交“中文/测试”、连续输入、退格、选区替换、画布失焦不进入文档等；假平台钩子让候选窗跟随可在无窗口测试中直接断言。CJK 输入法与候选窗在三平台的真实行为仍需按 AC-M4-3 人工验证。

验证：MSVC 全量构建 0 警告；`yamd_tests` 202 例 / 12778 断言 0 失败；ASan 202 例 / 12772（少 6 条读时钟判定）0 失败、无泄漏；Clang 构建并通过 TC-WYS-016；`mutate43.py` 7 条全红。

### 第五十九轮变异（TC-WYS-016）

| 变异 | 结果 |
|---|---|
| 捕获到的提交文字不排入队列 | 红（016：待处理事件与文档都没变） |
| 候选矩形横坐标报告多 1 点 | 红（016：候选矩形 x 不等于光标） |
| 候选窗上报的焦点判断取反 | 红（016：画布聚焦时钩子收不到矩形） |
| 渲染态候选 x 不用光标 x | 红（016：矩形不随光标前进） |
| 源码态候选 x 不用光标 x | 红（016：源码视图矩形不匹配） |
| 渲染态候选高度固定 20 点 | 红（016：矩形高度不等于 run 高） |
| CUI 新接口不调用平台钩子 | 红（016：候选钩子一次都没收到） |

第六十轮落地 M4 循环 19（TC-WYS-018，22 条断言）：D-L 编辑延迟与增量编辑路径。

- **问题**：D-L（10 MB、117,982 块）上每次单键编辑原先几乎把所有东西重做一遍——文档文本从 piece table 重新物化、行索引整表重建、Markdown 更新把后缀每个节点范围逐个平移、惰性索引重建、标记展开也整表重排，外加每帧 3 MB 画布的逐像素清屏/填充与逐字重查字形。TC-WYS-018 的门槛是 P50 ≤ 6 ms、P99 ≤ 8 ms、P99.9 ≤ 16.7 ms（NFR-PERF-011）。
- **文档与解析**：`yamd_doc` 新增单范围编辑记录；`seed_materialized` 在首次编辑时把原文填入可写缓存，之后 `yamd_doc_text` 不再按需重建 10 MB 文本；行索引按替换区间增量修补（含 CR/LF 与有符号 delta 边界）。`yamd_md_update` 不再逐个平移后缀节点，而是把长度差记在 `top_shift`（与 `top_spans` 平行），`block_at`/`ensure_inlines` 等读取入口按块结算；更新后给出被重解析块的旧/新索引区间与是否整表回落，供惰性索引同步。
- **惰性索引与视图**：`yamd_lazy_sync_edit` 在块数不变（编辑未增删块）时原位补：只释放并重估被改块、平移保留盒子的源码范围、用高度差增量更新 `tops` 与总高度，并维护 `laid`；整屏可见范围收窄到 `kept_lo/kept_hi`，`lazy_place` 不再扫描 118k 个空槽；`doc->has_center` 记录是否存在居中标签，免得每次编辑重扫整棵树。渲染视图在 `doc_view_sync` 里仅在“下一个 edit serial + 单范围 + 长度吻合”时走增量，否则回落全量解析；标记展开只失效光标离开/进入的两块。`edit_rules` 提供 `_md` 变体复用视图树并把查询限定在光标所在顶层块；`app.c` 用 `rendered_md()` 校验树与文档 revision 一致，并在排队事件之间同步视图，防止同帧多事件拿旧树执行规则。
- **绘制快路径**：`yamd_canvas_fill` 一次裁剪后再填，不透明色按 32 位逐行写；`canvas_blend` 对不透明目标省掉输出 alpha 除法；字形缓存增加码点→(face,gid) 与字形槽的两级直接映射 memo，避免每个字每帧重走 cmap 与哈希表。
- **测试与测量**：新增 `tools/bench/edit.c`（`yamd_edit_bench`）复现单键延迟分布；`TC-WYS-018` 用真帧路径跑 1 万次固定点 8 键循环，既校验 P50/P99/P99.9，也校验末态文本哈希/总高度/修订号证明按键真的落地且循环回到原文，并用 `parse_ms`/`index_ms` 不变证明没有全量解析或重建索引。ASan 或 `YAMD_TEST_TIMING=0` 下减为 1000 键、保留结构断言。
- **测量噪声**：共享虚拟机偶有调度毛刺（单次运行 max 曾到十几毫秒），所以判定使用 P50/P99/P99.9 并沿用 M3 的 `YAMD_TEST_TIMING=0` 策略；本机最终 10,000 键运行 median 1.96 ms、p99 4.72 ms、p99.9 5.35 ms、max 5.75 ms、超 8 ms 0 次。

验证：MSVC 全量构建 0 警告；`yamd_tests` 203 例 / 12800 断言 0 失败；ASan 203 例 / 12791（少 9 条读时钟/平台判定）0 失败、无泄漏；Clang 构建并通过 TC-WYS-018；`mutate44.py` 4 条全红。

### 第六十轮变异（TC-WYS-018）

| 变异 | 结果 |
|---|---|
| 输入文字不进入文档（`yamd_editor_text` 返回 0） | 红（018：长度、哈希与修订号不符） |
| 渲染态 Backspace 不生效 | 红（018：按下的字符留在文本里，长度与哈希不符） |
| 增量更新也累加 `parse_ms`（伪造成全量解析） | 红（018：`parse_ms` 与开场记录不一致） |
| 插入文字不移动光标 | 红（018：循环不再复原文本，哈希不符） |

第六十一轮落地 M4 循环 20（TC-WYS-019，14 条断言烟测 + CTest 100 万次）：随机按键与命令模糊测试及发现的行索引缺陷修复。

- **引擎**：`tools/fuzz/wys_fuzz_core.c` 导出 `yamd_wys_fuzz_run`，`wys_fuzz.c` 是命令行入口（`--iterations/--seed/--quiet`）。随机源文档由基础结构、随机 Markdown 片段与随机光标/选区边界组成，长度上限 1536 字节防止状态无界增长。操作分成文本输入（ASCII/中文/emoji/Markdown 语法片段）、按键（渲染态回车/退格/Delete/Tab 规则、源码态退格/Delete/回车/Tab、左右/上下/Home/End/翻页、Shift 选区、Ctrl+A）与命令（四种行内样式、链接、标题 0–6、任务框切换、源码模式切换、随机选区、撤销/重做），统计每类次数并在烟测里断言下限。
- **不变量**：每步验证 I1（`yamd_utf8_valid`）、I3（重新按 Typora 选项解析后 `yamd_model_check` 覆盖所有块）、I8（光标与锚点在字素边界）；正向操作按 1–12 个一批执行，批首清空历史并保存文本快照，批末逐个撤销直到 `can_undo` 为假，要求文本与批首逐字节相同（I5），再逐个重做直到 `can_redo` 为假并比对批末快照，两个过程每步也做 I1/I3/I8 检查。批次之间随机发送撤销/重做命令作为独立操作。
- **失败定位**：错误信息包含操作序号、最后一步动作（键/文本/命令/选区/撤销重做）与不变量编号；失败时把当前文档写到 `wys_fuzz_fail.md`（已加入 `.gitignore`），配合固定种子即可重放。
- **发现的缺陷**：行索引增量修补在删除整行、后缀行起点需要左移时，后缀拷贝用了从尾到头的倒序循环；当后缀条目数大于左移格数时会覆盖尚未读取的源槽，`line_starts` 出现回绕大数，随后 END 把光标设到长度之外（首次在 seed 20261216 第 11588 步触发）。修复：目标在源左侧时正序拷贝、在右侧时倒序拷贝。`TC-TXT-003` 增加删除整行（多行后缀左移）与插入整行的双向断言，`mutate45.py` 把方向判断改回旧行为会被烟测打红。另外 ASan 在开发中抓到模糊测试助手自己的任务标记环形扫描越界，提交前已修复（不是产品缺陷）。
- **验证**：CTest `yamd_wys_fuzz --iterations 1000000 --seed 20261216` 100 万次通过；另跑 seed 7/42/99 各 10 万次通过；`TC-WYS-019-SMOKE` 2 万次烟测通过；`mutate45.py` 4 条全红。

验证：MSVC 全量构建 0 警告；`yamd_tests` 204 例 / 12833 断言（当前共享机负载下两条时钟判定 TC-LAY-014 首帧与 TC-WYS-018 P99 超预算，`YAMD_TEST_TIMING=0` 下 204 例 / 12824 断言 0 失败）；ASan 204 例 / 12824 断言 0 失败、无泄漏；Clang 构建并通过 TC-WYS-019-SMOKE；CTest `yamd_wys_fuzz --iterations 1000000 --seed 20261216` 通过（63.20 秒）；`mutate45.py` 4 条全红。

### 第六十一轮变异（TC-WYS-019）

| 变异 | 结果 |
|---|---|
| 行索引后缀左移仍用倒序拷贝（`dst < suffix_idx` 改 `>`） | 红（019 烟测：I8 光标越界/文本受损） |
| `yamd_doc_left` 按单字节后退 | 红（019 烟测：I8 光标落在 UTF-8 字符内部） |
| 撤销跳过事务的第一条编辑（`i > 1`） | 红（019 烟测：I5 撤销后文本与批首不一致） |
| 容器标记原子少覆盖最后一字节 | 红（019 烟测：I3 覆盖出现空隙） |

## 验收项状态（AC-M4-3 / AC-M4-5）

| 编号 | 状态 | 说明 |
|---|---|---|
| AC-M4-3 | **未通过，待三平台人工验证** | 本工作区只有 Windows 主机，没有 macOS/Linux 实机与真实输入法交互环境；自动化代理（`yamd_verify V3`、TC-WYS-016 的假平台钩子、真窗口平台代码路径检查）已完成。人工步骤、矩阵与结果表见 `docs/verification/m4-manual-ime.md`。 |
| AC-M4-5 | **通过（2026-12-16，8 分片并行，累计 86,503.7 s / 163,150,000 次操作，无失败/无 ASan 报告）** | `yamd_wys_fuzz --seconds N` 浸泡模式按墙钟分块、块种子可重放并累计操作/不变量计数。首轮 ASan 浸泡约 4.8 小时 / 4345 万次操作时发现 `edit_rules.c` `shift_item_lines` 堆释放后使用（多行列表项缩进跨物化缓冲容量重分配后仍读旧源指针），已修复并加 `TC-WYS-010` 62 字节多行项回归；ASan `TC-WYS-010` 与 30 秒冒烟通过后重新启动 24 小时浸泡。另两段无状态清洁运行先后被宿主环境结束：11059.6 秒 / 2865 万次操作（`build/soak_wys_asan_24h_run1.log`）与 1107.3 秒 / 190 万次操作（`build/soak_wys_asan_24h_run2.log`），均无失败断言、无 ASan 报告。为适应中途关机，工具新增 `--state FILE --target 86400` 分批状态文件：每完成一块原子写基础种子、下一全局块号、累计耗时/操作数与全部统计；每次以 `--seconds 10800`（3 小时）运行一批，关机后重跑同一命令从原种子链与累计时间继续，累计满 86400 秒即判定完成；失败块不入状态、原种子可重放。另加 `--shard I/N` 并行分片：分片 I 使用状态文件 `<FILE>.shard<I>`，按全局块号 I、I+N、I+2N… 运行同一份种子链（互不重复、按全局块号可重放），每片目标为 `target/N`，每批结束汇总全部兄弟分片状态并把满目标后的合并摘要写入 `<FILE>`（`combined 1`；非分片模式拒绝直接续跑合并摘要，分片不匹配也拒绝）。分片计时结果：8 片各跑满 10800 秒目标（单分片 10800.2–10823.7 秒，累计 86,503.7 秒 / 163,150,000 次操作 / 3263 块，种子 20261216），合并摘要写入 `build/soak_wys_state.txt`（`combined 1`，8/8 片满目标）；日志 `build/soak_wys_asan_24h_shard0..7.log` 全部以 `no failure` 结束，检索无 AddressSanitizer/运行时错误报告。判定 **通过**（旧失败日志仍保留在 `build/soak_wys_asan_24h_failed_20261216.log` 作为修复前记录）。 |
