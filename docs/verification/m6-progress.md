# M6 表格、图片与代码块：进度与验证

> 对应 docs/06 §6.5.7（16 个红-绿循环）。状态：**进行中**。循环 1–6
> （表格创建、单元格导航、单元格内编辑、行列增删、列宽拖动、行移动）
> 在第八十三、八十四轮落地；第八十五轮补齐 FR-TBL-003 悬停工具栏与
> FR-TBL-006 行列拖动排序（TC-TBL-007/008）；第八十六轮落地循环 7–10
> 与 16（TC-CODE-001 至 005：高亮引擎、30 种核心语言、用户语法定义、
> 语言清单、增量会话、5000 行高亮性能）；第八十七轮把增量与后台高亮
> 接入阅读视图；第八十八轮解决该接线的剩余限制（嵌套代码块缓存、
> 分片可取消后台任务、待处理编辑增量接管、按路径重映射跨块编辑缓存
> 与按可见范围淘汰，TC-CODE-006 至 008）。循环 11–15
> （图片粘贴/缩放/引用更新/上传/损坏占位）、行/列头悬浮增删按钮与
> 超过 6 列 10 行改输入数量（第九十八轮，TC-TBL-009/010）已落地；
> 代码块语言输入框/复制按钮（TC-CODE-009）、更深词法与
> 主题文件自定义代码颜色仍待做。第八十九轮补齐循环 11–15 的图片工作流
> （插入/复制/相对路径、拖角缩放、重命名引用更新、上传命令与确认、
> 损坏占位；用例编号 TC-IMG-101 至 105，因早期解码/缓存用例已占用
> TC-IMG-001..007）；第九十轮补齐图片操作面板、全部图片移动/复制、
> `typora-root-url` 根路径与上传后台化（TC-IMG-106 至 109）；第九十一轮补齐
> 上传工具预设与“测试上传”（Upload Settings 对话框、PicGo-Core / PicGo / uPic
> 默认命令、内置测试 PNG、首次确认与结果地址，TC-IMG-110）；第九十二轮解决
> 上传命令限制（`%s` 占位与预览/执行同源、日志 URL 提取、独立测试结果对话框、
> Save 关闭、默认上传命令可取消与 POSIX 超时，TC-IMG-111）；第九十三轮补齐
> iPic 内置桥（`iPic:///upload` + localhost 回调、预设与配置、命令框禁用与预览，
> TC-IMG-112）；第九十四轮 Windows 取消改用 Job Object 终止整棵进程树；第九十五轮
> 加 Toolhelp32 进程树快照兜底，覆盖 Job 失败与 BREAKAWAY 后代（TC-IMG-111）。第九十六轮
> 加环境标签清扫（对抗 `PROC_THREAD_ATTRIBUTE_PARENT_PROCESS` 父 PID 伪造）与
> `SeDebugPrivilege` 启用后重试 OpenProcess（TC-IMG-111 扩至 83 断言）。
> 第九十八轮落地行/列头悬浮增删按钮与超过 6 列 10 行改输入数量
> （TC-TBL-009/010）；第九十九至一百零一轮修复行头按钮高度并按行高自适应、
> 改用加号/减号图标并验证多档 DPI 点击区域（TC-TBL-011）；第一百零二轮把网络
> 图片下载接入“全部移动/复制图片”（TC-IMG-113）；第一百零三轮置入废纸篓及撤销时
> 更新所有打开文档的图片引用（TC-IMG-114）；第一百零四轮新增 Preferences 对话框的
> 图片页（TC-IMG-115）；第一百零五轮补齐文档级图片设置覆盖（Front Matter 优先、Preferences
> 全局/本文档范围、单事务写入与清除，TC-IMG-116）；第一百零六轮补齐 Preferences
> 其余七个分区（General/Appearance/Editor/Markdown/Files/Export/Spelling，
> TC-PREF-001 至 003）；偏好设置的主题/键位/语言等 M10 内容仍待做；
> 代码块语言输入框与复制按钮已落地（TC-CODE-009）；第一百零七轮补齐代码块行号与
> 自动换行偏好、默认语言与上次语言、Ctrl+Shift+K 插入命令与语言补全下拉
> （TC-CODE-010 至 012）；第一百零八轮补齐更深词法（块注释嵌套、JS/TS 模板插值、
> HTML 内嵌 JS/CSS）与主题文件自定义代码配色（TC-CODE-013/014）；第一百零九轮补齐
> Python f-string、Ruby `#{}` 插值、HTML `type` 属性 MIME 识别、8 层插值栈、
> 全部文档颜色令牌主题选择器、渐变、变量两遍收集、浅色/深色主题名偏好与热重载
> （TC-CODE-015、TC-CODE-014/TC-PREF-001/003 扩展）；第一百一十轮推进 M10，
> 落地自定义键位（`keybindings.jsonc`、Preferences Shortcuts 页、冲突检测，
> TC-CMD-003/004/005）；第一百一十一轮进入 M8 编辑效率，落地自动配对
> （FR-WYS-017，TC-FIND-011）。
> 图片解码与缓存（PNG/JPEG/WebP/AVIF/SVG/GIF/BMP/TGA、远程下载一次）
> 已在 M3/M4 提前落地，见 m3-progress / m4-progress 的 TC-IMG-001..007。

## 第八十三轮：TC-TBL-001 / 002 / 003

### 实现

| 位置 | 内容 |
|---|---|
| `core/edit_rules.c` | `enter_paragraph` 在段落为单行管道表头时转换为 GFM 表格：支持 `\| a \| b \|` 与 `a \| b`、可带首尾空白、外层空格去掉后重建表头；要求单行且至少两列（单列/纯文本/多行段仍走普通分段）；输出表头行 + 分隔行（每列 `---`）+ 一行空表体，换行符取文档换行风格，光标落在表体首格冒号后（`body_start + 2`），整次替换一个事务可撤销；段落节点起点在缩进之后，所以替换按行首开始。`yamd_edit_insert_table(doc, rows, cols)` 构造 `rows` 行（表头 + rows−1 空表体）`cols` 列空表：空文档或空段落占位整体替换；其它块之后插入并保证块间空行（块尾无换行时前置两个换行，后面紧跟内容时补空行）；行 1..64、列 1..32；单事务，光标在表头首格。 |
| `core/cmd.h/.c` | 新增 `YAMD_CMD_TABLE`（Format 菜单 `Table`，快捷键标签 `Ctrl+T`，归入 `yamd_cmd_modifies`，只读时菜单禁用、命令层拒绝）。 |
| `shell/shell.c` | 新增 `Insert Table` 模态（`build_table_dialog`，每帧调用）：Rows（1..64）与 Columns（1..32）两个数字输入，默认 3×3；打开时聚焦 Rows；Enter（在字段内）或 Insert 按钮确认，Esc/Cancel 关闭不插入；确认后把行列数写入 `shell->table_pending_rows/cols` 与 `table_insert_pending`。快捷键表加入 Ctrl+T（macOS 为 Cmd+Option+T）；模态打开期间不取窗口快捷键。 |
| `shell/app.c` | `YAMD_CMD_TABLE` 打开对话框（已有模态时拒绝并复位默认值）；帧后处理 `table_insert_pending` 调 `yamd_edit_insert_table`（只读兜底拒绝）并刷新标题。 |
| `shell/doc_view.c` | 未改动；Tab 导航仍走 `yamd_doc_view_table_next_cell`（落点取单元格首个非空白字节，末格由 app 追加一行）。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-TBL-001 | 65 | 管道行 Enter 转换（精确源码、光标在表体首格、解析为 TABLE 2 列 2 行）、单步撤销还原文本与光标；缩进/尾随空格规范；CRLF 文档保持 CRLF；非转换边界（纯文本、单列 `\| a \|`、两行段落）走普通段落规则；Ctrl+T 经真实快捷键返回 `YAMD_CMD_TABLE`；对话框打开/默认 3×3 经 Enter 确认插入并单步撤销；改 Rows=2、Columns=4 后 Enter 插入 2×4；文本块中间按 Ctrl+T 在块后空行分隔插入（无尾换行时两个换行）；Esc 取消不改文档；只读拒绝打开对话框并提示。 |
| TC-TBL-002 | 26 | Tab 依次走过 a→b→c→d（落内容起点），末格 Tab 追加 `\|  \|  \|` 行并落新行首格、解析为 3 行 2 列、单步撤销；Shift+Tab 反向落上一格文本末尾，首格停留不动；双空格单元格 `\| a \|  b \|` 的 Tab 落到 b（区分 `seg_start+1` 与内容起点）。 |
| TC-TBL-003 | 29 | 单元格输入 `X`/`2`/`中` 只改该单元格源码，表头与分隔行逐字节不变、表格仍 2 列 2 行；选区在格内替换只影响该格；撤销恢复；UTF-8 合法。 |

### 变异（`tools/mutate/mutate66.py`，15 条全部断言捕获）

| 变异 | 结果 |
|---|---|
| 单列管道行也被转换 | 红（001：`\| a \|` 应保持段落） |
| 多行段落被转换 | 红（001：两行段落应普通拆分） |
| 缩进管道行从 `para->start` 替换 | 红（001：留下前导缩进） |
| 表体光标 `+1` | 红（001：光标不在首格） |
| 插入表格只生成 rows−1 行 | 红（001：3 行少一行表体） |
| 块后插入只补一个换行 | 红（001：无尾换行文本块后未空行分隔） |
| 插入表格光标 `+1` | 红（001：表头首格位置错） |
| Ctrl+T 默认行数改 2 | 红（001：默认 3×3 不符） |
| 对话框 Enter 不确认 | 红（001：文档仍为空） |
| 对话框列数写死 3 | 红（001：2×4 用例列数不符） |
| 打开对话框不聚焦 Rows | 红（001：键入 2 未落在 Rows） |
| TABLE 不计入修改类命令 | 红（001：只读仍打开对话框） |
| 末格追加行少一列 | 红（002：新行宽度不符） |
| Tab 落点取 `seg_start+1` | 红（002：双空格单元格落错一字节） |
| 文本输入截断多字节尾字节 | 红（003：`中` 未插入/文本不符） |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **244 例 / 15604 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- ASan 构建 244 例 / 15604 断言 0 失败、无消毒器报告；Clang `-Werror` 构建 244 例 / 15604 断言 0 失败。
- 顺带修复 `tests/suite_shell.c` 中 `TC-SHELL-001`/`TC-SHELL-003` 未清零的 `yamd_shell_frame` 栈变量（新增字段后栈布局变化使 ASan 在 `build_sidebar_overlay`/`cui_split_begin` 读到野 `ratio` 指针崩溃）；两处改为 `memset(&frame, 0, sizeof frame)`。

### 已知限制

- 管道行转换只处理单个顶层段落且仅认当前行；表格内已有单元格不使用此规则。输入少于 2 列或带多行时不转换。
- `Ctrl+T` 对话框是数字输入而非 Typora 的 6×10 网格选择；行列上限 64×32；只支持 Enter/Insert 确认与 Esc/Cancel（没有“更多行列”入口）。
- Ctrl+T 在非空块中插到该块之后而非光标所在字符处；在嵌套容器（引用/列表）内没有特例。
- 行列增删（Ctrl+Enter / Ctrl+Shift+Backspace / 右键菜单列增删，TC-TBL-004）、拖动列宽写回破折号个数（TC-TBL-005）、Alt+上下移动行（TC-TBL-006）、悬停工具栏、表格单元格间跨格选区已由早前 WYS 用例覆盖部分，但 M6 对应循环与用例待后续。
- 追加行逻辑在 `edit_rules.c`（Enter 末行）与 `app.c`（Tab 末格）各有一份，等做行列操作统一重建后再合并。


## 第八十四轮：TC-TBL-004 / 005 / 006

### 实现

| 位置 | 内容 |
|---|---|
| `core/table.c/.h`（新增，编入 `yamd_core`） | 表格编辑源码模型：从光标所在顶层表格块按行拆出 header / delimiter / body 行，按与解析器相同的规则拆格（转义竖线与代码段内竖线不拆格、外层竖线不产生空格、单元格文本去首尾空白）。`yamd_edit_table_insert_row(above)`：在当前数据行上/下插空行，表头之上插入时新空行成为表头、旧表头变首正文行；`yamd_edit_table_delete_row()`：删当前行，删表头时首正文行晋升为新表头，唯一表头行拒绝（返回 0）；`yamd_edit_table_insert_col(right)`：每行（含分隔行）在光标列左/右插格子，新分隔格为 `---`，光标留在原单元格；`yamd_edit_table_delete_col()`：从每行删当前列，保留对齐冒号，最后一列拒绝；`yamd_edit_table_move_row(dir)`：正文行与相邻正文行交换（表头不移动、首末行外为 no-op），光标随单元格保留列与格内偏移；`yamd_edit_table_resize_col(table_pos, col, dx, width)`：由列边界水平位移 `dx` 和布局表宽 `width` 换算破折号单位（`dx * total / width`），边界两侧列共享原破折号总数（3/3 拖 1/6 表宽 → 4/2，超过邻列下限时夹到 1 与 total−1），只重写分隔行并保留左右对齐冒号，光标/锚点由文档替换的偏移映射跟随长度变化。行列操作统一经规范输出 `| cell | cell |` 重建整表（保持文档换行风格与末尾换行有无），每步单事务可撤销，光标落点由构建时的目标单元格内容起点计算（按 UTF-8 边界回退）。 |
| `core/cmd.h/.c` | 新增 6 个命令：`YAMD_CMD_TABLE_INSERT_ROW`（Insert row below，Ctrl+Enter）、`YAMD_CMD_TABLE_DELETE_ROW`（Delete row，Ctrl+Shift+Backspace）、`YAMD_CMD_TABLE_INSERT_COL`（Insert column right）、`YAMD_CMD_TABLE_DELETE_COL`（Delete column）——均为 `YAMD_CMD_IN_CONTEXT` 且只对新增的 `YAMD_CMD_CTX_TABLE` 可见；`YAMD_CMD_TABLE_MOVE_ROW_UP/DOWN`（Alt+Up / Alt+Down）为纯快捷键命令（不进菜单/右键）。全部纳入 `yamd_cmd_modifies`（只读禁用并拒绝）。`INLINE_CTX`/`ANY_CTX` 掩码包含 `CTX_TABLE`，表格右键菜单保留 Cut/Copy/Paste 与行内样式并追加表格增删项。 |
| `shell/shell.c` | `shell_context_kind` 对表格返回 `YAMD_CMD_CTX_TABLE`；快捷键表加入 Ctrl+Enter、Ctrl+Shift+Backspace、Alt+Up、Alt+Down；画布鼠标处理加入列边界拖动：渲染态在只读外按下命中列边界（5 pt 容差）则进入拖动并跳过选区/光标处理，按住帧跟踪指针，释放帧把 `dx`、表起始、列号、表宽写入 `table_resize_pending` 交 app。 |
| `shell/doc_view.c/.h` | 新增 `yamd_doc_view_table_boundary(view, x, doc_y, tolerance, &index, &column, &width, &boundary_x)`：在可见顶层块中找包含 `doc_y` 的表格块，按行盒单元格的 `x + w`（加画布左内边距 24 pt）得到各列边界并返回容差内最近的一条；末列右边不算边界。 |
| `shell/app.c` | 6 个表格命令分别调用上述核心操作，成功刷新标题，失败写状态提示（不在表格/无可删行或列）；帧后处理 `table_resize_pending` 调 `yamd_edit_table_resize_col`（只读兜底拒绝）。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-TBL-004 | 105 | Ctrl+Enter 在正文行下插空行（文本、光标列、解析 3 行 2 列、单步撤销）；在表头行下插到首正文行；Insert row above 正文/表头两个分支（含表头晋升交换）；Ctrl+Shift+Backspace 删唯一正文行后只剩表头行；删表头时首正文晋升；唯一表头行拒绝；删中间正文行保留其它行且光标回上一行同列；真实右键菜单 Insert column right（3 列文本、光标、解析形状、撤销）；带对齐表插入列保留 `:---`/`:---:`/`---:` 且新格为 `---`；真实右键菜单 Delete column 保留其它列对齐；删到单列与最后一列拒绝；Insert column left 核心分支；CRLF 文档增行保持 CRLF 并撤销还原；只读拒绝增行/删列。 |
| TC-TBL-005 | 41 | 真实鼠标按下-移动-释放拖动边界：3/3 分隔行拖 1/6 表宽变 `| ---- | -- |`，表头/正文行逐字节不变，布局列宽比 2:1 且首列变宽，单步撤销；拖远左夹到 `| - | ----- |`（比 0.2）；拖远右夹到 `| ----- | - |`（比 5.0）；原地按放不改文档；只读拖动无效；核心接口保留对齐冒号（`:----`/`--:`）；零位移与非法列返回 0；带多余空白的非规范分隔行缩短时光标在正文中随长度变化移动、撤销回原位。 |
| TC-TBL-006 | 30 | 真实 Alt+Down 把第二正文行下移到第三正文行（文本精确、光标随单元格到新位置同列同格内偏移、解析 4 行 2 列）、单步撤销、Alt+Up 移回；首正文行 Alt+Up、末正文行 Alt+Down、表头行均 no-op；只读拒绝并保持文本。 |

### 变异（`tools/mutate/mutate67.py`，21 条全部断言捕获）

| 变异 | 结果 |
|---|---|
| 正文行行号定位偏移 | 红（004：行操作定位错行） |
| 重建光标偏移 +1 | 红（004：光标不在单元格内容起点） |
| 重建丢弃表尾换行 | 红（004：文本末尾换行丢失） |
| 下插行槽位 r−1 | 红（004：新行插到当前行之上） |
| 表头上方插入保留旧表头 | 红（004：旧表头行丢失） |
| 删表头不晋升正文 | 红（004：旧表头被保留） |
| 删正文行光标不回相邻行 | 红（004：光标错行） |
| 右插列变左插列 | 红（004：插入位置错） |
| 新列表分隔格为空 | 红（004：分隔行缺 `---`） |
| 删列复制错列 | 红（004：邻列内容被删列覆盖） |
| 移行不交换 | 红（006：行序未变） |
| 移行方向取反 | 红（006：Alt+Down 变上移） |
| 列宽拖动 delta 取反 | 红（005：方向相反） |
| 分隔行丢弃左对齐冒号 | 红（005：`:----` 变 `----`） |
| 最大破折号夹取缺失 | 红（005：邻列 0 个破折号） |
| 列边界命中忽略左边距 | 红（005：点不中边界） |
| shell 提交 dx 取反 | 红（005：拖动方向相反） |
| 表格右键上下文降为 INLINE | 红（004：右键菜单缺表格项） |
| Delete column 未计入修改命令 | 红（004：只读仍能删列） |
| Ctrl+Enter 绑定到删行 | 红（004：快捷键命令不符） |
| app 下移命令传 −1 | 红（006：Alt+Down 变上移） |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **247 例 / 15780 断言**（`YAMD_TEST_TIMING=0`，0 失败；新增 3 例 176 断言）。
- ASan 全量 247 例 / 15780 断言 0 失败、无消毒器报告；Clang `-Werror` 构建 247 例 / 15780 断言 0 失败。
- `tools/mutate/mutate67.py` 21 条变异全部由断言失败捕获。
- 既有 `TC-WYS-017c` 更新：表格右键菜单末项由 Link 改为 Delete column。

### 本轮发现并修复

- 重建后光标计算把 `tbl_utf8_floor` 返回的绝对位置又加了一次 `cell_off`，导致光标翻倍越界；由新用例在 `yamd_app_command` 后立即断言光标发现并修正。
- 列宽重写先手动移动光标再调 `yamd_doc_replace` 会再次被 `map_offset` 平移（双重位移）；改为交由文档替换统一映射，并用带多余空白的非规范分隔行缩短用例钉住。

### 已知限制

- 列宽拖动按“边界两侧列共享原破折号总数”换算，移动粒度是 `表宽 / 总破折号数`（默认 3+3 时约 125 pt 才进一格）；没有实时拖动预览，松手才写回分隔行且无拖动光标形状。
- 表格右键菜单只提供 Insert row below / Delete row / Insert column right / Delete column；没有 Insert row above、Insert column left 的右键入口（核心 API 已支持）与 Delete table；~~悬停工具栏~~、~~行列拖动排序~~、~~超过 6 列 10 行改为输入数量的交互~~已分别由第八十五、九十八轮补齐（见该轮说明）。
- 表格操作只识别顶层表格块，嵌套在引用/列表里的表格返回失败；表格内跨行选区、Alt+Up/Down 在源码模式的表现未定义。
- 重建会规范化表头/正文行的空白为 `| cell | cell |`（单元格内容原样保留，转义竖线与代码段内竖线不拆格）；对齐冒号仅由分隔行原样保留，不支持新增对齐。


## 第八十五轮：悬停工具栏与拖动排序（TC-TBL-007 / TC-TBL-008）

### 实现

| 位置 | 内容 |
|---|---|
| `core/table.c/.h` | 新增 `yamd_edit_table_set_align(doc, table_pos, col, align)`（1 左 `:---`、2 中 `:---:`、3 右 `---:`、0 清空；保留破折号个数与其它列对齐，仅重写分隔行，单事务，重复设置同一对齐返回 0）；`yamd_edit_table_delete_table(doc, table_pos)`（删除整块表格，单事务，光标夹到表原起点）；`yamd_edit_table_move_body_row(doc, table_pos, from_body, to_body)` 与 `yamd_edit_table_move_col(doc, table_pos, from_col, to_col)`（共用的 `tbl_move_index` 移除-插入下标映射，列移动带上分隔行对齐格，光标落移动后的行/列表头首格，单事务）；`yamd_table_cell_position(doc, table_pos, row, col, &pos)`（把悬停目标单元格换算为光标位置，供 app 复用既有行/列增删操作）。`resize_col` 与 `set_align` 共用 `tbl_load_delim`/`tbl_rewrite_delim`，删除重复的分隔行重建代码。 |
| `shell/doc_view.c/.h` | 新增 `yamd_doc_view_table_hit(view, x, doc_y, &index, &row, &col, &left, &top, &width, &height)`：在可见顶层表格块内按行盒 y 与单元格 x/w 命中数据行（0 表头、1.. 正文）与列，返回表格在画布局部视口坐标的矩形。 |
| `shell/shell.c/.h` | 新增 `yamd_table_op` 请求枚举与悬停状态：每帧 `update_table_hover` 找指针下的表格与单元格（指针停在上一帧工具栏矩形内时保持原目标）；`build_table_toolbar` 在表格上方（无空间时下方）以 CUI overlay 建紧凑工具栏，按钮 `Left`/`Center`/`Right`/`Add row`/`Delete row`/`Add column`/`Delete column`/`Delete table`（按钮 id 作用域 `table-toolbar`），点击写入 `table_op_pending` 及表起点/行/列/对齐参数。拖动排序：按下表头单元格顶部 6pt 留白条（`rely<=6`）进入列拖动；按下正文行第一列左侧 10pt 留白条（`relx<=10`）进入行拖动；超过 4px 阈值激活，用 `table_hit` 更新目标行/列（表头行不可作为行拖动源），释放时写入 `MOVE_ROW`/`MOVE_COL` 请求。拖动/缩放激活帧与释放帧抑制光标选区处理；只读文档不显示工具栏且不启动拖动。 |
| `shell/app.c` | 帧后处理 `table_op_pending`：对齐/删表/移动行/移动列直接调核心；行/列增删先用 `yamd_table_cell_position` 定位悬停单元格再调既有 `insert_row/delete_row/insert_col/delete_col`，失败时恢复原光标/锚点；成功后刷新标题，只读兜底拒绝。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-TBL-007 | 75 | 悬停正文格后 `hover_valid=1`、目标 row=1/col=0、工具栏显示；真实点击 `Left` 把当前列 `---` 改 `:---` 并撤销；`Center`→`:---:`、`Right`→`---:` 各撤销；悬停第二列点击 `Center` 对齐第 1 列并撤销；`Add row`/`Delete row`/`Add column`/`Delete column` 作用于悬停行列并撤销；`Delete table` 清空文档并撤销恢复；指针移出表格隐藏；只读不显示悬停/工具栏；直接核心对齐：同值重复返回 0、align 0 清冒号、越界列返回 0；有上文的表格工具栏在表格上方；表格在文首时工具栏落到下方（不遮表头）。 |
| TC-TBL-008 | 54 | 真实鼠标拖拽：正文行 1 左侧条下拖到行 2（文本、解析 4 行 2 列、光标移到行首格、单步撤销还原文本与光标）；末行上拖到首正文行（向上分支）；拖表头行/移动 2px 不到阈值不编辑；列拖动：对齐表 3 列拖列 1 到列 2（表头/正文/分隔对齐 `:---`,`:---:`,`---:` 随列移动、光标在移动列表头格、撤销还原）；列 2 拖到列 0（向左分支、光标 2）；表头留白条原地点击不改文档；只读拖动无效。 |

### 变异（`tools/mutate/mutate68.py`，21 条全部断言捕获）

| 变异 | 结果 |
|---|---|
| 居中丢失左冒号 | 红（007：`Center` 未得 `:---:`） |
| 右对齐丢失冒号 | 红（007：`Right` 未得 `---:`） |
| 同值对齐不幂等 | 红（007：重复设置应返回 0） |
| 删除表格替换区间为空 | 红（007：表格源码仍在） |
| move_index 下移不移位 | 红（008：行/列下移覆盖邻居） |
| move_index 上移不移位 | 红（008：行/列上移覆盖邻居） |
| 移动行后光标行号错 | 红（008：光标落错行） |
| 移动列后光标用旧列 | 红（008：光标落旧列） |
| 单元格定位总退到行尾 | 红（007：工具栏行列操作目标错） |
| 表格命中忽略行 y | 红（007：悬停行识别错） |
| 工具栏永不显示 | 红（007：按钮矩形为 0） |
| Center 按钮发 Left 操作 | 红（007：居中列变左对齐） |
| 工具栏目标列写死 0 | 红（007：第二列对齐/删列错误） |
| 指针移到工具栏清悬停 | 红（007：按钮消失点击无效） |
| 行拖动条过窄 | 红（008：留白 3pt 按压不启动） |
| 列拖动条过窄 | 红（008：表头 2pt 按压不启动） |
| 拖动阈值永达不到 | 红（008：拖动无效） |
| 行拖动目标不更新 | 红（008：仍为源行） |
| 列拖动目标不更新 | 红（008：仍为源列） |
| 行拖动数据行号未转正文下标 | 红（008：移动错行） |
| app 移行参数 a/b 互换 | 红（008：移动方向相反） |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **249 例 / 15909 断言**（`YAMD_TEST_TIMING=0`，0 失败；新增 2 例 129 断言）。
- ASan 全量 249 例 / 15909 断言 0 失败、无消毒器报告；Clang `-Werror` 构建 249 例 / 15909 断言 0 失败。
- `tools/mutate/mutate68.py` 21 条变异全部由断言失败捕获；上一轮 `mutate67.py` 仍 21/21。
- 既有 `TC-WYS-017c`/`TC-TBL-001..006` 全部保持通过。

### 已知限制

- 工具栏位置：表格上方有空间时浮在表格上方，表格贴近视口顶部时落到表格下方（避免遮住表头拖动条与右键）；不随主题换图标，使用文字按钮（Left/Center/Right/…）。
- 行/列拖动把手是隐藏的留白条：正文行第一列左内边距 10pt 内按下可上下拖行；表头单元格顶部 6pt 内按下可左右拖列；没有可见的把手图标/拖动插入线，表头行不可作为行拖动源，拖到表外时目标保持最后命中的行/列。
- 工具栏的行/列增删作用于悬停单元格所在行列（Add row 等价于下方插入，Add column 等价于右侧插入）；~~行/列首独立的“添加/删除”悬浮按钮与 FR-TBL-004“超过 6 列 10 行改为输入数量”未做~~ → 第九十八轮已落地（见第九十八轮一节）。
- 工具栏在指针离开表格与工具栏后立即消失；没有延迟淡出动画；嵌套在引用/列表内的表格不参与悬停与拖动；对齐只改光标/悬停列，无多列批量对齐。


## 第八十六轮：代码语法高亮（TC-CODE-001..005）

### 实现

| 位置 | 内容 |
|---|---|
| `core/syntax.c/.h`（新增，编入 `yamd_core`） | 自研数据驱动词法引擎。语言定义是数据行：关键字/字面量/类型名、行注释与块注释标记、引号、扫描标志（`CI` 忽略大小写、`TRIPLE` Python 三引号、`BACKTICK` 跨行模板/原始字符串、`PROP_COLON` 键/属性前冒号、`PHP` 标签、`HASH_WORD` 预处理指令、`MARKUP` HTML/XML 模式、`MARKDOWN` 模式）。`yamd_syntax_lookup` 按首词匹配名称/别名，ASCII 不区分大小写，接受 `python title=x`、`lang-js` 与首尾空白；内置 30 种核心语言（C、C++、C#、Java、JavaScript、TypeScript、Python、Go、Rust、Ruby、PHP、Swift、Kotlin、Scala、Dart、Objective-C、Shell、PowerShell、SQL、HTML、CSS、XML、JSON、YAML、TOML、Lua、Perl、R、Haskell、Markdown）带完整词法定义，另补齐 Typora 清单其余语言（ASP、Groovy、Julia、Elixir、Erlang、Clojure、Lisp、Scheme、OCaml、F#、VB、COBOL、Fortran、Pascal、Prolog、Tcl、Awk、Sed、Vim、Nginx、Dockerfile、Makefile、CMake、Diff、LaTeX、GraphQL、Protobuf、Vue、Svelte、Handlebars、EJS、Pug、Stylus/SCSS/Sass/Less、CoffeeScript、MATLAB、Solidity、Verilog/VHDL/SystemVerilog、Assembly、Zig、Nim、Crystal、D、Ada、GLSL/HLSL/WGSL、CUDA、Text/CSV/TSV、reStructuredText、AsciiDoc、Org、HTTP、INI/Properties、Batch、Mermaid/Flow/PlantUML/Graphviz 等），`yamd_syntax_alias_count/alias` 暴露完整名称清单。`yamd_syntax_define(text,len)` 解析用户语法定义（`name`/`alias`/`extends`/`keyword`/`literal`/`type`/`line_comment`/`block_comment`/`flags`，`extends` 把基语言规则前置合并），`yamd_syntax_load_file` 读取单个 `.lang` 文件，`yamd_syntax_load_dir` 扫描 `*.lang`（Windows `FindFirstFileA` / POSIX `dirent`，按名排序，缺失目录返回 0），`yamd_syntax_clear_user` 只清除用户定义。逐行扫描 `yamd_syntax_scan_line` 携带跨行状态 `yamd_syntax_state`（块注释、三引号/模板字符串、标记标签内、括号嵌套深度），输出覆盖整行的不重叠 span（相邻同类合并），支持转义字符串、数字前缀/小数/指数/后缀、CSS `#rrggbb`、通用标识符、`@interface` 等 `@` 关键字、`$true` 字面量。`yamd_syntax_highlight` 扫描整段文本（换行以 TEXT 覆盖）。增量会话 `yamd_syntax_session` 为每行缓存结束状态与 token；`session_update(text, changed_line)` 从改动行起扫描，遇结束状态等于该行旧缓存状态即停；行数变化（插入/删除行）时禁用提前停止并重扫到末尾以保证移位后的缓存正确。 |
| `core/display.h`、`core/theme.h/.c` | `yamd_box` 新增 `yamd_syntax_kind syntax`（0 = TEXT，不影响既有盒子快照）。主题新增六个不透明且浅/深不同的代码 token：`code-comment`、`code-keyword`、`code-string`、`code-number`、`code-literal`、`code-type`（浅色 #57606A/#CF222E/#0A3069/#0550AE/#8250DF/#953800，深色 #8B949E/#FF7B72/#A5D6FF/#79C0FF/#D2A8FF/#FFA657；对代码背景对比度 4.74–12.03）；`yamd_theme_foreground` 按 `box->syntax` 解析对应 token，普通 `code-text`/行内代码行为不变。 |
| `core/layout.c/.h` | `yamd_layout_options.highlight_code`（默认 1；置 0 时布局只产生无色单 run，可先显示纯文本）。`lay_code_block` 从 info 字符串取语言，`lay_code_line` 按 `yamd_syntax_scan_line` 切分：行号 gutter 不变，代码列按 span 逐段生成 `YAMD_FONT_MONO` run 并写入 `run->syntax`，每段 src 范围仍连续覆盖该行字节，空行保留零宽 run；未知语言/未标语言/plaintext 保持单 run。行宽与块高不随着色改变。 |
| `tools/bench/highlight.c`（新增 CMake 目标 `yamd_highlight_bench`） | 5000 行 C 代码全文高亮与第 100 行单行编辑周期（30 轮）的计时探针，输出 median/P95/max 与重扫行数；记录数字的一条可复现命令。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-CODE-001 | 1047 | 30 种核心语言各一段样例：高亮 span 覆盖整段且相邻不同类；每段预期 token 的 kind、起始偏移与**精确长度**（关键字、字面量、类型、注释、字符串、数字、标签/属性、Markdown 标题/列表/代码段、HTML 注释、PHP/CSS/模板字符串、Python 跨行三引号）。带 `c` 标记的代码块布局切出关键字/数字/注释/文本 run 且 `run->syntax` 正确、run 连续铺满代码列（末段右缘 == 行宽）、行宽/块高与不开启高亮时逐项一致；主题浅/深解析出对应 token 且浅深不同；无标记围栏仍为行号 + 单文本 run（旧路径不变）。 |
| TC-CODE-002 | 43 | 自定义语法定义（`extends: c` + 自有 `keyword`/`literal`/`line_comment`）：自身关键字、继承的 C 关键字/块注释/行注释、字面量、自有 `;;` 注释分别着色；别名 `MY-LANG`/`ml`/`MyLang` 不区分大小写解析到同一定义；写 `.lang` 临时文件 `yamd_syntax_load_file` 加载、目录 `yamd_syntax_load_dir` 扫描、`clear_user` 后内置保留而自定义消失；畸形定义（无 `name`）拒绝且不留注册；增量会话在同一自定义语法上工作。 |
| TC-CODE-003 | 1181 | 显式 Typora 语言/别名清单（150+ 项）逐项解析成功且全大写仍解析到同一定义；注册表自身 `yamd_syntax_alias_count` ≥ 125，每个名字可查且与 `yamd_syntax_language` 规范名互相覆盖；info 字符串取首词、`lang-` 前缀、首尾空白、大小写不敏感；未知/空/NULL 拒绝；30 种核心语言均非 plaintext，`text` 为 plaintext。 |
| TC-CODE-004 | 49 | 200 行 C：改第 100 行（0-based 99）只重扫 1 行，结果 token 与新全量扫描逐行逐 span 相等，第 100 行之后的旧行 token 摘要不变；块注释内改一行重扫 1 行且仍为单个 COMMENT；删除块注释起始行后只重扫 5 行（到原结束行恢复 `comment=0` 即停），后续行不再处理且等于全量；插入一行时因行号移位重扫 151 行（到末尾）并等于全量、新行/旧行 token 正确；改首行仅重扫 1 行。 |
| TC-CODE-005 | 27 | 5000 行 C 代码块：`highlight_code=0` 布局得到 5000 个行盒、每行行号 + 单 TEXT run（首尾行文本正确），即先显示纯文本；全文 `yamd_syntax_highlight` 覆盖 87,780 字节、20,000 span（关键字/数字/注释计数断言）；计时（非 `YAMD_TEST_TIMING=0` 且非 ASan 构建时判定）≤ 50 ms；开启高亮后布局仍 5000 行、行宽/行高逐行与纯文本一致、块宽高一致，首行有 COMMENT run、第二行有关键字 run。 |

### 变异（`tools/mutate/mutate69.py`，27 条全部由断言捕获）

| 变异 | 结果 |
|---|---|
| 关键字输出为 TEXT | 红（001） |
| 字面量输出为 TEXT | 红（001） |
| 类型名输出为 TEXT | 红（001） |
| 行注释输出为 TEXT | 红（001） |
| 当行闭合块注释仍留状态到下一行 | 红（001：CSS 后续行被当注释） |
| 字符串不含闭合引号 | 红（001：精确长度不符） |
| 数字丢掉小写后缀（10px） | 红（001） |
| 反引号模板串不按字符串扫描 | 红（001：JS） |
| 三引号跨行状态被丢弃 | 红（001：Python 第二行） |
| 忽略大小写关闭 | 红（001 SQL 小写 / 003 大写别名） |
| PHP 标签标志移除 | 红（001：`<?php`/`?>`） |
| Markdown 标题判断失效 | 红（001） |
| 标记名输出为 TYPE | 红（001：HTML/XML） |
| 标记属性输出为 KEYWORD | 红（001） |
| 冒号前键名判断失效 | 红（001：CSS/YAML） |
| `lang-` 前缀不剥离 | 红（003） |
| 别名比较区分大小写 | 红（003） |
| `extends` 不继承规则 | 红（002） |
| `clear_user` 保留旧定义 | 红（002） |
| 增量更新不继承上一行状态 | 红（004：块注释内行） |
| 状态相等恒为真（每行即停） | 红（004：删除注释起始应扫 5 行） |
| 增量永不提前停止 | 红（004：应只扫 1 行） |
| 行号移位仍提前停止 | 红（004：插行应扫 151 行且缓存一致） |
| `highlight_code` 取反 | 红（001：着色布局无语法 run） |
| 语法 run 的 `syntax` 被清为 TEXT | 红（001） |
| 语法 run 的 x 不前进 | 红（001：run 不连续铺满行） |
| 关键字 run 解析成普通代码色 | 红（001：主题 token 断言） |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **254 例 / 18292 断言**（`YAMD_TEST_TIMING=0`，0 失败；新增 `suite_code.c` 5 例 2347 断言；主题新增 6 个 token 使 `TC-LAY-011` 断言由 160 增至 196）。
- ASan 全量 254 例 / 18292 断言 0 失败、无消毒器报告；Clang `-Werror` 构建 254 例 / 18292 断言 0 失败。
- `tools/mutate/mutate69.py` 27 条变异全部由断言失败捕获；此前表格用例与全量 254 例保持通过。
- 性能探针（可复现）：`./build/bin/yamd_highlight_bench.exe 30`（5000 行 / 87,780 字节 / 20,000 span）输出 `full_median_ms=6.118, full_p95_ms=6.940, full_max_ms=7.442; inc_median_ms=0.0861, inc_p95_ms=0.1218, inc_max_ms=0.2082; inc_rescanned_lines=1`，即首次全文高亮中位 6.1 ms（≤50 ms），单行增量更新中位 0.086 ms（≤2 ms）；`TC-CODE-005` 在默认计时构建下同样按 50 ms 判定通过。

### 已知限制

- **增量高亮与后台高亮接入视图**：见第八十七、八十八轮；会话缓存现已覆盖嵌套在引用/列表里的 fenced 代码块，后台按 256 行分片并可取消，待处理块编辑会接管已扫描的完整/部分会话增量更新，块数变化只平移后缀缓存并按可见范围淘汰（完整重解析仍会清空缓存；路径深度超过 16 层或超过 20000 行的待处理编辑分别回退同步内联/重新后台排队；后台任务没有 UI 进度条，只暴露 chunks/cached/pending 诊断）。词法深度、代码块交互与主题文件代码配色仍未做（见下方条目）。
- **词法深度**：数据驱动通用扫描器不做嵌套块注释（OCaml/Haskell 的嵌套注释只按最近结束标记）、不解析 C++ 原始字符串/JS 模板 `${}` 插值/Rust 生命周期/Perl 正则与 heredoc、C#/PHP 等字符串插值；HTML 注释不跨行、`<script>`/`<style>` 内不切到 JS/CSS；Markdown 只高亮标题/围栏/列表标记/行内代码；SQL 关键字与类型按词表匹配而非语法；用户语法格式是 YaMD 自己的行式 key/value 文本（`grammars/*.lang`），不是 TextMate/CodeMirror 语法文件，也尚未在应用启动时自动扫描配置目录（`load_dir` 能力已测但未接到 app 初始化）。
- ~~**代码块交互未做**~~：左上角语言输入框与补全、复制按钮、行号/自动换行偏好的运行时开关、默认语言偏好（FR-CODE-001/003/004/005/007）→ 第九十七、一百零六、一百零七轮已落地（TC-CODE-009 至 012）；默认布局仍为行号开、不换行（沿用 TC-LAY-006）。语言名称列表覆盖 Typora 清单及大量常用别名（注册表 ≥125 项），但未逐一做 CodeMirror 级别的分词等价对照：TC-CODE-001 的 30 份样例是本项目定义的词法参考结果。
- **主题/颜色**：新增 6 个代码颜色 token 已通过浅/深不透明与差异检查，并在 TC-CODE-001 核对了背景对比度（4.74–12.03，均 ≥ AA 4.5）；尚未支持 FR-CODE-008 的主题文件自定义代码颜色加载（属 M10 主题系统）。


## 第八十七轮：增量与后台高亮接入阅读视图（TC-CODE-004/005 视图级）

### 实现

| 位置 | 内容 |
|---|---|
| `core/syntax.h/.c` | 新增 `yamd_syntax_session_matches(session, def, text, len)`：校验缓存会话属于当前语言定义且文本逐字节等于当前源码字面量；布局与视图用它拒绝过期缓存。 |
| `core/layout.h/.c` | `yamd_layout_options` 新增 `code_session(ctx, node, &session)` 回调与上下文（默认 NULL，直接布局调用保持同步扫描）：返回 1 时，`*session` 非空且通过 `session_matches` 就用缓存的逐行 span 生成语法 run，`*session` 为空按“待高亮”处理只画纯文本单 run；返回 0 退回原有同步扫描（嵌套代码块/未知语言）。`lay_code_line` 新增预计算 span 路径：不再扫描，直接按 `yamd_syntax_session_spans(session, line_index)` 切 run，空行仍保留零宽 run，行宽/块高与旧路径一致。 |
| `shell/doc_view.h/.c` | 视图持有每块高亮缓存 `syntax_entries`（顶层下标、语言定义、会话/待处理文本、job id）与后台队列 `syntax_tasks`（首个需要高亮的块才创建 `yamd_task_queue`）。布局回调 `doc_view_code_session` 只处理顶层 fenced 且已知非 plaintext 的代码块：缓存命中返回会话；后台任务进行中返回空会话让本帧画纯文本；首次出现则在堆上复制字面量与语言定义、提交 `doc_view_hl_run` 后台任务；无队列时退回同步高亮。`yamd_doc_view_paint` 帧首 `doc_view_syntax_poll` 收割完成任务：校验 generation/job id 仍匹配、接管会话、记录耗时并 `yamd_lazy_invalidate_block` 使该块下一帧按缓存 span 重排正好着色；过期/失败任务只释放结果。`yamd_doc_view_sync` 增量路径在 `yamd_md_update` 后调 `doc_view_syntax_on_edit`：同一块数变化下对改动区间内的缓存块，若字面量未变则保留；变了且编辑点落在内容范围内，用 `doc_view_syntax_line_of` 算出改动行号调 `yamd_syntax_session_update`（只重扫受影响行），失败/换语言/块数变化则清缓存等下次后台重算；待处理块文本变了丢弃旧条目（旧任务完成时因 job id 不匹配丢弃）。`doc_view_parse`/`invalidate` 清缓存并递增 generation；`doc_view_free` 等待后台队列空闲、释放所有任务与缓存。新增查询 API：`yamd_doc_view_syntax_wait`（等空闲并收割，测试不 sleep）、`syntax_pending`、`syntax_rescanned`、`syntax_updates`、`syntax_last_ms`。 |
| `tests/suite_code.c` | TC-CODE-004 增加真实 `yamd_app`/视图片段：渲染 200 行 C 代码块并等后台完成，把第 100 行 `int v99 = 99;` 改成 `return 99;`，一帧后断言 `syntax_updates==1`、`syntax_rescanned==1`、`syntax_pending==0`，第 100 行 run 变为 `return` 关键字与 `99` 数字（不是重新排队的后台任务）。TC-CODE-005 增加真实视图 5000 行代码块：首帧 `syntax_pending==1` 且块内没有任何非 TEXT 语法 run；强制 `yamd_lazy_invalidate_block` + `yamd_lazy_update` 重排仍保持纯文本（钉住待处理路径不能偷跑同步扫描）；`syntax_wait` 后 pending 0、记录的后台任务耗时 >0 且按 50 ms 预算判定；下一帧块内出现 COMMENT/KEYWORD run，块宽高与首末行宽较纯文本阶段保持不变。 |

### 变异（`tools/mutate/mutate70.py`，9 条全部断言捕获）

| 变异 | 结果 |
|---|---|
| `syntax_wait` 不等完/不收割 | 红（005：pending 仍为 1 / 无着色） |
| 待处理块回调返回 0 退回同步扫描 | 红（005：强制重排后首帧已有语法 run） |
| 帧首 poll 的 generation 判断取反 | 红（005：完成的任务被当过期丢弃，pending 不降） |
| 收割后不 invalidate 块 | 红（005：纯文本框继续缓存，下一帧仍无色） |
| 视图增量编辑清空缓存代替更新会话 | 红（004：updates 不增、pending 变 1） |
| 增量更新条件永不成立 | 红（004：updates/rescanned 不符、行仍旧色） |
| 改动行号恒为 0 | 红（004：第 100 行 token 不更新） |
| 布局 `session_matches` 判断取反 | 红（005：就绪会话被拒，块保持纯文本） |
| 布局忽略预计算 span | 红（005：缓存 span 不生成着色 run） |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **254 例 / 18326 断言**（`YAMD_TEST_TIMING=0` 全过；相对上一轮新增 34 断言：TC-CODE-004 49→65，TC-CODE-005 27→45）。
- ASan 全量 254 例 / 18326 断言 0 失败、无消毒器/线程报告；Clang `-Werror` 全量 254 例 / 18326 断言 0 失败。
- `tools/mutate/mutate70.py` 9 条变异全部由断言捕获；`mutate69.py` 27 条仍全部捕获（布局高亮开关模式随新代码更新）；既有表格/视图/布局/WYS 全套通过。
- `TC-CODE-005` 默认计时构建下后台任务耗时按 ≤50 ms 判定通过；`yamd_highlight_bench 30` 仍给出引擎层全文高亮中位约 6.1 ms / 单行增量约 0.085 ms。

### 已知限制（第八十八轮已解决前三条，保留作历史记录）

- ~~后台任务整块一次扫描、不可取消；待处理块编辑不是增量路径~~ → 第八十八轮分片/取消/待处理增量更新。
- ~~缓存以顶层块下标索引并在块数变化时整表清空、没有可见范围淘汰~~ → 第八十八轮路径键 + 后缀平移 + 可见范围淘汰。
- ~~嵌套代码块不入缓存、没有后台进度诊断~~ → 第八十八轮嵌套路径解析，增加 chunks/cached/evictions 诊断（仍无 UI 进度条）。
- 词法深度、代码块交互（语言输入框、复制按钮、行号/换行偏好、默认语言）、主题文件自定义代码颜色等第八十六轮列出的其余限制仍未做。


## 第八十八轮：解决视图高亮接线的剩余限制（TC-CODE-004/005/006/007/008）

### 实现

| 位置 | 内容 |
|---|---|
| `core/syntax.h/.c` | 增量会话新增分片接口：`yamd_syntax_session_begin` 拷贝文本、拆行、预留状态但不扫描（空文本直接完成，`complete` 标志）；`yamd_syntax_session_scan_some` 从已扫描前缀继续最多 `max_lines` 行并返回本次行数；`yamd_syntax_session_complete` 查询完成。会话新增 `scanned`/`complete` 字段；`set_text` 标记完整；`session_update` 支持部分会话：起始行取 `min(changed_line, scanned)`（编辑在未扫描尾部时从已扫描前缀边界继续，不能跳过未扫描的行），只有旧会话完整且行数未变才允许按旧结束状态提前停止，更新后补齐剩余行；`session_matches` 等 API 不变。 |
| `core/md.h`、`core/md_block.c` | 新增 `yamd_md_source_to_raw(node, src)`：用解析器保留的 `inline_segs` 段表把叶子内容里的源码偏移映射到 literal 原始偏移；顶层块 1:1，嵌套在引用/列表里的代码块 literal 剥掉了每行前缀，编辑行号映射必须经过该表。 |
| `service/task.h/.c` | 新增 `yamd_task_queue_cancel(q, user)`：排队中的任务直接摘除并释放队列节点，返回 1（调用方仍拥有 user，任务永不运行）；正在运行的任务：调用方先设自己的取消标志，队列等待该回调返回（记录并清除 `busy_user`）后返回 0，完成结果留在完成队列由 poll 回收；已完成的返回 0。 |
| `shell/doc_view.h/.c` | 高亮缓存条目改以「包含它的顶层块下标 + 子节点序号路径（顶层为空）」为键，`doc_view_code_session` 接受任意深度的 fenced 代码块；后台任务以 256 行一块循环 `scan_some` 并检查原子取消标志，累加 `chunks`；任务对象由 pending 条目持有，取消/淘汰时排队任务直接释放、运行任务等其返回后从完成队列回收。`on_edit`：完整重解析清缓存；否则前缀条目保留、旧区域之后的后缀条目按 `new_count-old_count` 平移下标；区域内的条目经路径解析到新节点（文本未变保留；文本变了用 `yamd_md_source_to_raw` 算改行调 `session_update` 增量；待处理块取消任务并从完成队列收割其完整/部分会话，`session_update` 后同帧接管，队列中尚未运行或超过 20000 行的块退回同步/下次后台）。`paint` 在滚动之后按 lazy 可见范围淘汰范围外条目（取消任务、释放会话并累计 `syntax_evictions`）。新增诊断 API `yamd_doc_view_syntax_cached/chunks/evictions`。 |
| `tests/suite_code.c` | TC-CODE-004 增加分片会话（50 行一块、部分会话编辑行 99 重扫 101 行、编辑行 150 从 120 起重扫 80 行、结果与全量一致）与任务队列取消（排队任务被摘除且不运行、运行任务取消等待回调结束）断言；TC-CODE-005 增加 `cached==1`、`chunks>=2` 断言；新增 TC-CODE-006（引用内嵌套代码块后台待处理、等待后着色、改第 100 行增量重扫 1 行且 run 变为 return 关键字+99 数字）、TC-CODE-007（首段拆成两块后代码块顶块下标后移仍缓存就绪、无 pending/无新 chunks/仍着色；滚到底部淘汰首块、滚回顶部重新分片高亮且缓存数保持 1）、TC-CODE-008（200 行块首帧 pending 后立即编辑，一帧后 updates=1/pending=0/着色正确）。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-CODE-006 | 18 | 引用内嵌套 C 代码块首帧 pending=1、cached=1、等待后着色且第 100 行 `int` 为关键字；编辑第 100 行为 `return 99;` 后 `updates=1`、`rescanned=1`、`pending=0`，第 100 行出现 `return` 关键字与 `99` 数字。 |
| TC-CODE-007 | 28 | 三长段落后代码块（总长 >1024）首帧 pending 后缓存 1；拆分首段增加一个顶层块，代码块下标后移后 `pending=0`、`cached=1`、`chunks` 不变、`updates=0`、仍着色；100 行代码块+120 填充段落+JS 代码块，滚到底部 `evictions` 增、`cached=1` 且 pending 归零，滚回顶部 `evictions`/`chunks` 再增、缓存 1、首块重新着色。 |
| TC-CODE-008 | 15 | 200 行块首帧 pending=1 且 cached=1；未等 poll 即替换第 100 行，一帧后 `updates=1`、`pending=0`、`cached=1`，`rescanned` 在 1..200，块内出现 `return` 关键字与 `99` 数字。 |
| TC-CODE-004（扩展） | 110 | 原增量断言不变；新增 `begin` 不完成、`scan_some(50)` 只扫 50 行不完成、继续分块到 200 行与全量逐 token 相等；部分会话扫 120 行后改行 99 重扫 101 行且与全量相等；改行 150 从 120 重扫 80 行且与全量相等；任务队列排队取消返回 1 且任务不运行、运行中取消设置标志后等待回调完成返回 0 且只 poll 到运行任务。 |
| TC-CODE-005（扩展） | 47 | 原 5000 行两阶段与预算断言不变；视图等待后 `cached=1`、`chunks>=2`（证明后台按 256 行循环分片而非一次扫完）。 |

### 变异（`tools/mutate/mutate71.py`，20 条全部由断言捕获）

| 变异 | 结果 |
|---|---|
| `scan_some` 忽略行数上限 | 红（004：50 行后已 complete） |
| `begin` 直接标记完成 | 红（004：未扫描即 complete/结果不等） |
| 部分会话更新跳过未扫描前缀 | 红（004：行 150 只扫 50 行、结果不等） |
| 部分会话更新允许提前停止 | 红（004：未扫描尾部的旧状态不可信） |
| 取消排队任务不摘除 | 红（004：j2 被 worker 执行） |
| 取消运行任务不等待 | 红（004：返回时 j3 尚未完成） |
| worker 未记录 busy_user | 红（004：取消运行任务立刻返回） |
| 嵌套块不走缓存回调 | 红（006：pending 为 0，首帧已同步着色） |
| 嵌套编辑直接用源码偏移 | 红（006：改行行号算错，第 100 行未变色） |
| source→raw 映射总返回首段 | 红（006：改行被当成第 0 行） |
| 块数变化清空全部缓存 | 红（007：移位后 pending=1） |
| 后缀条目不随块数平移 | 红（007：cached/pending 不符，着色丢失） |
| 淘汰关闭 | 红（007：cached 保留 2） |
| 淘汰误删可见块 | 红（007：首块无缓存/无色） |
| 待处理编辑直接丢条目 | 红（008：updates=0） |
| 收割完成队列取错任务 | 红（008：pending 与 updates 不符） |
| 后台单块上限改成百万行 | 红（005：chunks=1） |
| worker 只扫一块就停 | 红（005：会话不完整，块保持纯文本） |
| 接管会话不失效块盒 | 红（005：下一帧仍纯文本） |
| 待处理布局退回同步扫描 | 红（005：强制重排时块已有语法 run） |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **257 例 / 18434 断言**（`YAMD_TEST_TIMING=0`，0 失败；相对上一轮 +3 例 +108 断言：004 65→110、005 45→47、新增 006/007/008 共 61）。
- ASan 全量 257 例 / 18434 断言 0 失败、无消毒器/线程报告；Clang `-Werror` 全量 257 例 / 18434 断言 0 失败。
- `tools/mutate/mutate71.py` 20 条变异全部由断言捕获；`mutate69.py` 27 条（部分会话模式随新代码更新）与 `mutate70.py` 9 条（新缓存结构模式更新）均全部捕获。

### 已知限制

- 完整重解析（front matter 编辑、定义所在区域、超过 2 MiB 区域等）仍清空全部高亮缓存并在下一次布局重新后台高亮；嵌套路径超过 16 层退回布局同步扫描；超过 20000 行的待处理块收到编辑时不同步等待，丢弃条目后下一次布局重新排队。
- 后台高亮没有 UI 进度条，只提供 `syntax_pending/chunks/cached/evictions/last_ms` 诊断；后台任务仍是单 worker 队列，与其它后台任务共享。
- 词法深度、代码块交互（语言输入框与补全、复制按钮、行号/自动换行偏好、默认语言）与主题文件自定义代码颜色等第八十六轮列出的其余限制仍未做。


## 第八十九轮：M6 图片插入、缩放、引用更新、上传与损坏占位（TC-IMG-101..105）

### 实现

| 位置 | 内容 |
|---|---|
| `core/image_md.c/.h`（新增，编入 `yamd_core`） | 原始 HTML `<img>` 标签解析 `yamd_img_tag_parse`（大小写不敏感属性名、单双引号/无引号值、`width`/`height` 数字或 `px`、自闭合）；`yamd_img_tag_scale` 保留其它属性并重写 `width`/`height`；`yamd_img_tag_build` 生成 `<img src="..." alt="..." width="..." height="..." />`（转义 `"`/`<`/`>`）；`yamd_img_tag_block_range` 识别“整块只有一个 `<img>` 标签”的 HTML 块。 |
| `core/model.c`、`core/layout.c` | 行内 HTML `<img>` 与整块 `<img>` 的 HTML 块在显示模型中输出图片 WIDGET 原子（HTML 块外围空白仍是隐藏 MARK，覆盖不变量不变）；布局 `lay_push_html_image` 读取属性里的源地址/替代文字/显式宽高，只给一边时按自然尺寸比例推导，仍受列宽适配约束；无法读取头信息时回退占位标签（alt 优先，空 alt 显示路径）。Markdown 图片的占位回退同样在空 alt 时显示路径，图片盒记录 `src_start/src_end` 供点击/缩放使用。HTML 块在 `lay_one_block` 中对单独 `<img>` 走文本块布局。 |
| `service/image.c` | 本地图片路径解析前对 Markdown 目标做 `%HH` 百分号解码（空格/括号转义后的路径能打开真实文件）。 |
| `service/settings.h/.c` | 新增配置字段与 JSONC 读写：`image_insert_rule`（`keep`/`copy`/`upload`，默认 `copy`）、`image_folder`（空时用文档目录下 `assets`，加载时做路径展开/相对配置目录解析）、`image_relative_path`（默认开）、`image_dot_prefix`（默认关）、`image_upload_command`、`image_upload_confirmed`（NFR-SEC-003 首次确认持久化）。 |
| `service/image_manage.h/.c`（新增，编入 `yamd_core`） | 图片格式扩展名嗅探（PNG/JPEG/GIF/WebP/AVIF/BMP/SVG）、图片扩展名判断、路径绝对/规范化/相对计算、URL 百分号转义与反转义、创建目录的图片写文件与 64 MiB 读文件。`yamd_image_prepare`：按规则处理文件或字节（KEEP 链接原文件；COPY 复制到配置目录或 `<文档目录>/assets`，重名加 `-1`、`-2`；UPLOAD 保留源文件或保存字节后交 app 上传），alt 取目标文件名去掉扩展名的部分，按设置生成相对/绝对且转义的 Markdown 目标。`yamd_image_markdown_path` 生成相对路径并按需加 `./` 前缀。`yamd_image_collect_refs` 收集 Markdown 行内图片、行内 `<img>` 与整块 `<img>` 引用的目标范围与解析后的本地路径。`yamd_image_resize_in_doc` 把范围对应的 Markdown 图片重写为 `<img ... width height />`，已有 `<img>` 仅重写宽高，单事务。 |
| `service/process.h/.c` | 新增 `yamd_process_capture`：以路径为参数运行外部命令并捕获 stdout 首段、去尾部换行；Windows `CreateProcessA` + 管道 + 30 秒超时终止，POSIX `popen` 简化实现。 |
| `core/cmd.h/.c`、`shell/shell.h/.c`、`shell/app.h/.c` | 新增命令 `YAMD_CMD_IMAGE`（Format 菜单 `Image`，Ctrl+Shift+I / macOS Cmd+Ctrl+I，修改类）与 `YAMD_CMD_UPLOAD_IMAGES`（Format 菜单 `Upload images`）。图像命令打开 CUI 文件选择器（图片过滤器，起点文档目录/工作区）；shell 读取 CUI 拖放路径中第一张图片交 app；app 新增剪贴板图片平台接缝 `yamd_app_set_clipboard_image`（粘贴时优先取图片字节）、上传命令替身接缝 `yamd_app_set_upload_runner`、公开插入/上传/引用更新函数。插入在光标/选区处写 `![alt](dest)` 单事务；上传规则与上传全部命令在首次未确认时打开 `Run Upload Command` 模态显示完整命令行，确认后持久化并执行；上传全部收集本地图片引用逐个运行命令、去空白取首行、从后向前替换 Markdown 与 `<img>` 目标（单事务），任一失败不改源码。文件树重命名图片后自动更新所有打开文档的引用（保持相对/`./`/绝对风格与 `./` 前缀，单事务），撤销重命名同样更新。图片点击命中与矩形查询 `yamd_doc_view_image_at`/`image_rect`；shell 选中图片画四角手柄，按角拖动按比例计算新尺寸（8..8192，最小按 8）、释放帧交 app 重写源码，只读禁止。 |
| `tests/suite_imgm6.c`（新增） | 新增套件 `imgm6`（用例编号 TC-IMG-101..105，说明见文件头：早期解码/缓存用例已占用 TC-IMG-001..007）：插入（剪贴板字节、复制目录、相对/`./`、空格转义、百分号解码可读、重名、KEEP、Ctrl+Shift+I 打开/关闭选择器、拖放、配置往返）、缩放（点击选中+手柄、拖右下角把 Markdown 图片变 `<img>` 宽高并更新布局、已有标签只改宽高、撤销、只读拒绝）、重命名引用（Markdown/`./`/`<img src>` 同步改写与文件撤销、文档单步撤销）、上传（首次完整命令行确认、按钮确认写配置、替身命令输出去空白替换两种引用、二次不再询问、取消不执行、失败不改源码）、损坏占位（Markdown 空 alt 与 `<img>` 空 alt 显示路径、有 alt 显示 alt、缓存失败计数、绘制不崩溃）。更新 `TC-WYS-017` 菜单遍历为 39 条命令与图片选择器快照。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-IMG-101 | 54 | 120×80 合成 PNG 字节经剪贴板接缝 `Ctrl+V` 复制到配置目录 `pics` 并写 `![clip](./pics/clip.png)`、文件字节一致、光标位置、单步撤销；同名再粘贴得 `clip-1`、`![clip-1](./pics/clip-1.png)`；带空格文件名插入 `![my pic](pics/my%20pic.png)` 且缓存可解析 `%20` 为 120×80；KEEP 不复制并写同目录相对路径；Ctrl+Shift+I 返回 `YAMD_CMD_IMAGE` 打开选择器起始文档目录、Esc 关闭；拖放图片路径下一帧插入 `![dropped](./pics/dropped.png)` 并复制文件；`image_insert_rule/image_folder/image_relative_path/image_dot_prefix/image_upload_command/image_upload_confirmed` 配置加载与保存往返。 |
| TC-IMG-102 | 29 | 文档 `![pic](pic.png)` 120×80；点击中心后 `image_selected=1` 且选中范围 0..15；从右下角手柄拖动 +60/+40 后源码为 `<img src="pic.png" alt="pic" width="180" height="120" />`、布局图片盒 180×120、单步撤销恢复并回 120×80；已有 `<img ... width="60" height="40" />` 拖角 +30/+20 只改宽高为 90×60 保留 src/alt；只读拖角源码不变。 |
| TC-IMG-103 | 17 | 图片 `assets/pic.png` 经文件树重命名 `new.png` 后 `![a](assets/pic.png)`→`assets/new.png`、`![b](./assets/pic.png)` 保持 `./assets/new.png`、`<img src="assets/pic.png">` 只改 src 保留 alt/宽高；文档单步撤销恢复全部旧引用；文件重命名撤销把文件移回且引用仍为原样。 |
| TC-IMG-104 | 39 | 上传命令 `yt-upload --flag`、未确认时 `YAMD_CMD_UPLOAD_IMAGES` 打开模态显示完整命令行、替身 0 次调用；点击对话框 Upload 后替身调用 2 次、命令名正确、Markdown 与 `<img src>` 都换成去空白后的 `https://cdn.example/u.png`、`image_upload_confirmed=1` 且 config.jsonc 写入 true；撤销恢复后再次上传不再弹窗直接执行；重新未确认时点击 Cancel 不调用命令且源码不变；替身失败返回 0、源码不变、消息含 failed。 |
| TC-IMG-105 | 20 | 损坏文件 `broken.png` 的 `![](broken.png)` 布局产生图片占位盒（宽高 >0、alt 为 `broken.png`）、缓存 failures>0、画布存在；`<img src="broken.png" alt="" ...>` 空 alt 同样显示路径；`![missing](broken.png)` 显示 alt `missing`；全程绘制不崩溃。 |

### 变异（`tools/mutate/mutate72.py`，30 条全部由断言捕获）

| 变异 | 结果 |
|---|---|
| 重写 `<img>` 宽度少 1 | 红（102：源码宽度不符） |
| 生成 `<img>` 丢掉 alt | 红（102：alt 变空） |
| 独立 `<img>` 块识别反向 | 红（102/105：图片不识别） |
| HTML 块不输出图片原子 | 红（102：退为文本） |
| `<img>` HTML 块不布局 | 红（102：没有图片盒） |
| 布局忽略 `<img>` 显式宽度 | 红（102：布局宽 10 而非 180） |
| 损坏 Markdown 图片空 alt 不显示路径 | 红（105：alt 为空） |
| 损坏 `<img>` 空 alt 不显示路径 | 红（105：alt 为空） |
| 本地图片路径不百分号解码 | 红（101：`my%20pic.png` 读不到） |
| 空格不转义 | 红（101：期望 `%20`） |
| 重名覆盖 | 红（101：第二次不生成 `clip-1`） |
| 不加 `./` 前缀 | 红（101：路径不符） |
| KEEP 仍复制 | 红（101：路径变 `pics/keep.png`） |
| alt 保留扩展名 | 红（101：alt 变 `clip.png`） |
| 不收集 HTML 块 `<img>` 引用 | 红（103/104：`<img>` 未更新） |
| 粘贴忽略图片接缝 | 红（101：未插入） |
| 插入后光标不移动 | 红（101：光标位置不符） |
| 首次上传跳过确认 | 红（104：模态未开、调用数不符） |
| 确认后不持久化 | 红（104：confirmation 仍为 0） |
| 上传输出不去前导空白 | 红（104：地址带空白） |
| 重命名不更新引用 | 红（103：源码不变） |
| 重命名丢 `./` 风格 | 红（103：`./assets/new.png` 变 `assets/new.png`） |
| 缩放未应用 | 红（102：源码不变） |
| Image 命令不开选择器 | 红（101/WYS-017：选择器未开） |
| 拖放忽略图片 | 红（101：未插入） |
| 角部按压不启动拖动 | 红（102：resize_active 不为 1） |
| 拖动方向取反 | 红（102：尺寸缩小） |
| 拖动结束不交新尺寸 | 红（102：源码不变） |
| 配置 `image_dot_prefix` 加载忽略 | 红（101：设置值不符） |
| 保存 KEEP 规则写成 copy | 红（101：往返规则不符） |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **262 例 / 18704 断言**（`YAMD_TEST_TIMING=0`，0 失败；新增 `suite_imgm6.c` 5 例 159 断言，既有 `TC-WYS-017` 菜单遍历更新为 39 条命令与图片选择器快照）。
- Clang `-Werror` 全量 262 例 / 18704 断言 0 失败；ASan 全量 262 例 / 18704 断言 0 失败、无消毒器报告。
- `tools/mutate/mutate72.py` 30 条变异全部由断言失败捕获。

### 已知限制

- ~~上传命令同步执行~~ → 第九十轮改为后台任务队列、状态栏进度条与 Cancel 项（取消不中断在飞外部命令）；~~仍无内置预设与“测试上传”~~ → 第九十一轮已补齐（见第九十一轮限制）。
- **剪贴板图片读取是平台接缝**：窗口当前只通过 `yamd_app_set_clipboard_image` 接缝注入图片字节（测试注入 PNG），真实系统剪贴板的 CF_DIB/PNG 读取需要平台层实现，尚未接到真窗口（CUI 仅提供文本剪贴板）。
- **图片规则/路径风格配置目前只通过 config.jsonc 与 `yamd_settings`**：没有偏好设置界面的“图片”页、没有文档级覆盖设置；~~`typora-root-url` 尚未作为相对路径起点接入~~ → 第九十轮已接入（仅本地文件夹根，见第九十轮限制）；插入的路径仍只支持文档相对路径/绝对路径、`./` 前缀与百分号转义，不支持 `<...>` 尖括号写法或标题属性。
- ~~图片操作面板未做、全部移动/复制未做~~ → 第九十轮已落地；~~下载网络图片~~ → 第一百零二轮已接入全部移动/复制；~~置入废纸篓时的引用更新~~ → 第一百零三轮已落地；引用式图片定义与多标签 HTML 块内 `<img>` 仍未做（重命名钩子覆盖 Markdown 行内图片、行内 `<img>` 与整块 `<img>`，只更新当前打开文档不扫描未打开文件）。
- **缩放交互**：点击选中只在渲染态生效，四角手柄用主题选区色块绘制，无拖动中实时预览/光标形状；释放后按比例同时写 `width` 和 `height` 整数像素（最小 8、最大 8192），Markdown 图片会转换成 `<img>` 标签（不保留标题属性），不识别 `style="zoom:..."` 与百分比宽高；损坏占位框也可被命中选中但缩放后仍是占位。


## 第九十轮：图片操作面板、全部移动复制、图片根路径与上传后台化（TC-IMG-106..109）

### 实现

| 位置 | 内容 |
|---|---|
| `service/image_manage.h/.c` | 新增 `yamd_image_root_url`（解析文档开头闭合 YAML Front Matter 的 `typora-root-url`，去首尾空白与成对引号，未闭合围栏不算 Front Matter）、`yamd_image_base_dir`（文档目录拼接相对根或前导 `/` 根，盘符/UNC 根按绝对路径）、`yamd_image_set_root_url`（单事务设置/更新/清除键；只清键保留块、无其它内容时整块删除并顺带去掉其后一个空行；CRLF 文档沿用 `\r\n`，值不接受换行）。新增 `yamd_image_markdown_path_from`（以显式基准目录生成相对目标与 `./` 前缀）、`yamd_image_target_folder`（配置文件夹或 `<文档目录>/assets`）、`yamd_image_prepare_with_base`；`yamd_image_relocate_all`（全部图片复制/移动：按归一化路径去重、目标已存在同名文件避让 `-1/-2`、缺失文件跳过并计数、远端跳过、已在目标文件夹不搬、复制成功后再删除源、单事务从后往前改写 Markdown 与 `<img>` 目标，返回 copied/moved/skipped/rewritten 报告）。 |
| `shell/doc_view.c` | 相对图片解析基准改由 `doc_view_set_image_base` 计算：文档路径 + 当前源文本的 `typora-root-url`；在 `yamd_doc_view_sync` 的版本号短路之前以及 `doc_view_parse` 中调用，因此只改 Front Matter 根路径也会使缓存失效并重解析图片；`yamd_doc_view_set_source` 同样生效。 |
| `core/cmd.h/.c`、`shell/shell.h/.c` | 新增命令 `YAMD_CMD_IMAGE_OPS`（Format 菜单 `Image operations...`，不归入修改类：只读可开面板但编辑按钮禁用）。新增 `Image Operations` 模态：`Insert local image...`、保存规则下拉（Keep/Copy/Upload，改动立即持久化且不关闭面板）、`Image root path (typora-root-url)` 输入 + `Set root path`、`Folder for all images` 输入 + `Browse...` 文件夹选择器、`Upload all images`、`Copy all images`、`Move all images`、`Close`；面板字段由 app 打开时预填（当前规则、根路径、默认目标目录），操作经 `image_op` 请求在帧后交 app；只读时修改类按钮 `disabled`。状态栏在保存状态位置显示 `Uploading done/total` 进度条与可点击 `Cancel` 项。 |
| `shell/app.h/.c` | 图片路径计算统一走 `app_image_base_dir`（根路径感知）：插入文件/字节、上传收集、重命名引用更新、全部移动复制均使用基准目录。上传改为后台 `yamd_task_queue` 作业（`yamd_upload_job`：命令、运行器接缝、去重路径表、原子 done/cancel、总项数；worker 每个命令前后检查取消标志并聚合地址；`app_upload_poll` 每帧开头收割；完成时按当前文档重新收集引用、按归一化路径匹配作业地址、单事务从后往前替换；作业绑定发起时标签页 id，关闭标签则丢弃）。上传规则插入改为先写本地路径再把该引用后台替换；首次确认仍由 `Run Upload Command` 模态保护。公开 `yamd_app_upload_progress` / `yamd_app_cancel_upload` / `yamd_app_flush_upload`；`yamd_app_free` 取消并回收队列。 |
| `tests/suite_imgm6.c`、`tests/suite_wys.c` | 新增 TC-IMG-106（76 断言）、107（63）、108（57）、109（54）；TC-IMG-104 适配后台化（40 断言）；`TC-WYS-017` 菜单遍历 39→40 条命令与面板快照。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-IMG-106 | 76 | `yamd_image_root_url` 引号/空格/CRLF/未闭合/空键/非 Front Matter 边界；`yamd_image_base_dir` 相对与前导 `/` 根归一化到文档目录、无路径无根返回 0；`yamd_image_set_root_url` 空文档插入、同值返回 0、更新、撤销、清除、有其它键保留块、仅该键时整块与空行删除、无 Front Matter 插入正文前、已有块插键、CRLF、非法换行拒绝；渲染：Front Matter 根 `./assets` 下 `pic.png` 解析为 120×80 加载图（alt 为 NULL），空 alt 占位显示路径，仅把根改为 `./other` 后同一 `alt.png` 变为加载图；根下插入 `newpic.png` 复制到 `<doc>/assets` 而源码写 `newpic.png`，撤销还原文本。 |
| TC-IMG-107 | 63 | 真实打开面板：字段初始化为当前规则 Copy、根空、默认目标 `<doc>/assets`，10 个控件矩形存在；`Insert local image...` 关闭面板并打开选择器、Esc 关闭且文档不变；点击下拉 + Up + Enter 选 Keep，`image_insert_rule` 与 config.jsonc 变 keep 且面板保持打开；点击 root 输入键入 `./pics` 后点击 `Set root path`：Front Matter 新增键、消息 root path set、单步撤销；点击 `Copy all images`：源码改写为 `assets/...`、文件复制到 `<doc>/assets`、原图保留、消息 Copied 2 images、单步撤销；`Browse...` 打开文件夹选择器、Esc 关闭、Close 关面板；只读下点击 `Insert local image...` 无效且面板不关。 |
| TC-IMG-108 | 57 | 全部复制：重复引用（`pics/one.png` 与 `./pics/one.png`）去重、空格 `%20` 保留、`<img src>` 改写、远端与缺失跳过（skipped=1）、目标已有同名不同内容文件生成 `two-1.png` 且原文件保持 `keep`、字节一致、单步撤销源码；全部移动：copied=0/moved=3/skipped=1、原图删除、目标存在、源码核对、撤销恢复源码；根路径相对复制（`typora-root-url: ./pics`、`![x](one.png)` → `../relocated/one.png`）；`./` 前缀设置生成 `./dotted/one.png`；目标文件夹内已有图片不改写不移动（报告全 0）。 |
| TC-IMG-109 | 54 | 阻塞上传替身：上传全部 2 张图，worker 卡在首个命令时视图帧仍运行，`upload_progress` active/0 of 2，状态栏 `Cancel` 项有矩形，文档仍是本地路径；release 后 flush 应用，进度结束、调用 2 次、文档两处变 `https://cdn.example/<name>.png`、消息 Uploaded 2 images、单步撤销；真实点击状态栏 `Cancel` 后 release+flush：调用 1 次、文档不变、消息 Upload cancelled；上传规则插入：立即写 `![new](inbox/new.png)`、后台完成替换为 `https://cdn.example/new.png`、撤销回本地；单文件在飞命令期间取消（现 API）丢弃结果保持本地路径；首次未确认时插入弹确认框、取消不插入不运行。 |
| TC-IMG-104（适配） | 40 | 首次确认保存配置后命令在后台执行（flush 后断言）；两个引用同一文件只调用一次命令；已确认直接后台执行；确认取消不调用；失败命令后台完成后消息含 failed 且源码不变。 |

### 变异（`tools/mutate/mutate73.py`，30 条全部由断言捕获；`mutate72.py` 30 条仍全红）

| 变异 | 结果 |
|---|---|
| 引号保留在根值里 | 红（106） |
| 行尾空格未去（改真 `im_line_trim`） | 红（106） |
| 未闭合 `---` 当 Front Matter | 红（106） |
| 基准目录不拼根 | 红（106） |
| `markdown_path_from` 丢 `./` | 红（108） |
| 目标文件夹忽略配置 | 红（101） |
| 同值设置根仍报变更 | 红（106） |
| 清除唯一键不移除空块 | 红（106） |
| 全部复制不去重 | 红（108） |
| 重名覆盖已存在文件 | 红（108） |
| 移动不删除源文件 | 红（108） |
| 缺失文件不跳过 | 红（108） |
| 改写目标忽略根基准 | 红（108） |
| 改写计数恒 0 | 红（108） |
| `doc_view` 忽略根路径 | 红（106） |
| `sync` 只改根不重解析 | 红（106） |
| 面板 Insert 发错操作 | 红（107） |
| 面板规则固定 Copy | 红（107） |
| 面板根提交空值 | 红（107） |
| Copy all 发成 Move | 红（107） |
| 只读仍启用 Insert | 红（107） |
| 状态栏 Cancel 不提交 | 红（109） |
| app 基准忽略根 | 红（106） |
| 插入文件不传基准 | 红（106） |
| 上传路径不去重 | 红（104） |
| 取消检查失效 | 红（109） |
| 上传规则不先插本地路径 | 红（109） |
| 上传规则绕过首次确认 | 红（109） |
| 完成替换成空字符串 | 红（109） |
| 进度 total 固定 1 | 红（109） |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **266 例 / 19041 断言**（`YAMD_TEST_TIMING=0`，0 失败；新增 4 例 250 断言，TC-IMG-104 39→40，命令表新增 1 条使菜单遍历同步）。
- Clang `-Werror` 全量 266 例 / 19041 断言 0 失败；ASan 全量 266 例 / 19041 断言 0 失败、无消毒器报告。
- `tools/mutate/mutate73.py` 30 条全部由断言捕获；`tools/mutate/mutate72.py` 仅更新 `image_command_no_picker` 模式后 30 条全部捕获。
- 首轮变异发现 `im_fm_scan` 里重复的尾部空格循环是死守卫（行 trim 已去掉空格，删掉行为不变），已删除死循环并把变异目标改到实际起作用的 `im_line_trim`；另发现取消上传测试在绕过确认变异下因阻塞替身未释放导致 `app_free` 等待超时，已在用例末尾释放替身后重跑全部断言捕获。

### 已知限制

- **上传协议与预设**：仍只支持“命令 + 路径参数、取输出首行（trim 后）作为地址”的自定义命令协议；~~没有 PicGo-Core/PicGo/uPic/iPic 参数预设与“测试上传”按钮~~ → 第九十一轮已加 PicGo-Core / PicGo / uPic 预设与测试上传，第九十三轮补齐 iPic URL-scheme 桥；~~偏好设置图片页未做~~ → 第一百零四轮已新增 Preferences 的 Image 页；规则仍可通过面板下拉即时写 `config.jsonc`。取消只设标志：worker 在命令执行前后检查，不能中断正在运行的外部进程；结果在命令完成后的下一帧 poll 应用，`yamd_app_free` 会取消并丢弃未应用结果（本地路径保留）。Windows 外部命令 30 秒超时终止，POSIX `popen` 实现无超时。
- **`typora-root-url` 范围**：只识别文档开头、以独立 `---` 行闭合的简单 YAML 行式 `typora-root-url: value`（不处理 UTF-8 BOM、多行折叠 YAML、行尾 `#` 注释或环境变量展开）；仅本地文件夹根：相对路径与前导 `/` 都按文档目录相对解析，Windows 盘符/UNC 根作为绝对路径；`http(s)://` 远程根尚未接入（会被当相对路径拼接）。清除键时若该块另有注释行会保留空块（只计非空白内容）。
- **面板形态**：是模态对话框而非 Typora 的下拉子菜单/浮层；字段修改只有点击对应按钮（或输入框回车）才生效，规则下拉立即生效；目标文件夹选择器已接但只通过测试打开/关闭，未在自动化中驱动选目录回调（代码直接写回文件夹输入框）。
- **全部移动/复制**：只处理 Markdown 行内图片、行内 `<img>` 与整块 `<img>`；引用式图片定义（`![a][ref]`）、多标签 HTML 块内 `<img>` 与未打开文档不处理；不下载远端图片（跳过）；目标文件夹已有同名文件即使字节相同也会新建 `-1` 名；移动后撤销文档不会把文件移回，文件复制/移动中途失败时已处理的文件不回滚。
- **其他既有未做**：真实系统剪贴板图片读取（仍是 `yamd_app_set_clipboard_image` 平台接缝），偏好设置图片页与文档级规则覆盖，删除/置入废纸篓的引用更新，缩放交互无实时预览/不支持 `style="zoom:..."` 与百分比宽高，`<img>` 插入不支持尖括号写法/标题属性，图片缓存远程下载仅在开启时一次落地。

## 第九十一轮：上传工具预设与测试上传（TC-IMG-110）

### 实现

| 位置 | 内容 |
|---|---|
| `service/settings.h/.c` | 新增 `yamd_upload_preset`（`CUSTOM`/`PICGO_CORE`/`PICGO`/`UPIC`）、`yamd_upload_preset_name`/`from_name`/`label`/`command` 与 `settings.image_upload_preset`。配置键 `image_upload_preset` 存 `"custom"`/`"picgo-core"`/`"picgo"`/`"upic"`，未知值忽略并按默认 Custom；默认命令：PicGo-Core `picgo upload`，PicGo（桌面）按平台 `PicGo.exe upload` / `/Applications/PicGo.app/Contents/MacOS/PicGo upload` / `PicGo.AppImage upload`，uPic `uPic -o url -u`（macOS 完整 `.app` 路径）；Custom 空命令。 |
| `shell/shell.h/.c`、`shell/app.h/.c` | Image Operations 面板新增 `Upload settings...` 按钮，打开新的 `Upload Settings` 模态（`upload-settings` 作用域）：上传工具下拉（选中非 Custom 时填入该工具默认命令，Custom 保留手改命令）、命令输入框（示例提示随预设显示）、`Test upload`、`Save`、`Close`。请求经 `YAMD_IMAGE_OP_OPEN_UPLOAD_SETTINGS` / `SAVE_UPLOAD` / `TEST_UPLOAD` 在帧后处理；设置与测试不编辑文档，只读下可用。`app` 保存设置时会 trim 命令、拒绝换行/超长、Save 允许空命令而 Test 拒绝空命令；命令字符串变化重置 `image_upload_confirmed=0` 并写回 `config.jsonc`。 |
| 测试上传（`shell/app.c`） | 内置 70 字节 1×1 PNG 常量写入配置目录 `upload-test.png`；测试上传复用后台上传队列（`job->kind=3`）：未确认时先出 `Run Upload Command` 完整命令行确认（kind 3 pending），确认后提交单文件作业，成功消息 `Test upload OK: <地址>` 并写入 `app->last_upload_url`（公开 `yamd_app_last_upload_url`），失败消息 `Test upload failed: <原因>`；每次开始测试先清空上次地址，取消/失败不再显示旧地址；状态栏进度与 Cancel 同样适用于测试作业。 |
| `tests/suite_imgm6.c` | 新增 TC-IMG-110（144 断言）：预设名/标签/默认命令与 `from_name`、未知配置值回退 Custom；面板入口、设置对话框控件、空命令拒绝、选择 PicGo-Core 填 `picgo upload`、Save 写配置且 confirmed=false、Test 上传确认框文本含命令与 `upload-test.png`、确认后后台输出地址、测试图 70 字节 PNG 且解码为 1×1、改命令（追加 `--fast`）Save 清 confirmed、Test 再次要求确认、Cancel 不运行且清旧地址、失败显示 `Test upload failed`、已确认命令直接运行成功、切回 Custom 保留手改命令、只读可开设置对话框；TC-IMG-101 增加预设往返断言。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-IMG-110 | 144 | 见上；覆盖上传工具预设与测试上传从对话框、配置、首次确认、后台执行到结果/失败/取消展示的完整链路。 |
| TC-IMG-101（扩展） | 2 | `image_upload_preset`: `upic` 读取与保存往返。 |

### 变异（`tools/mutate/mutate74.py`，27 条全部由断言捕获）

| 变异 | 结果 |
|---|---|
| 配置忽略 `image_upload_preset` | 红（101） |
| 保存预设置为 custom | 红（101） |
| PicGo-Core 名称/ PicGo 名称改错 | 红（110） |
| PicGo-Core 预设命令丢 `upload` | 红（110） |
| 已知预设解析不存储 | 红（101） |
| Upload settings 按钮发错操作 | 红（110） |
| 预设选择不填命令 / Custom 清空手改命令 | 红（110） |
| 捕获命令为空 | 红（110） |
| Test upload 发成 Save / 对话框不关 | 红（110） |
| Save 发成重开 / Save 不写盘 | 红（110） |
| 空命令不拒绝 | 红（110） |
| 改命令不重置确认 | 红（110） |
| 测试图文件名错 / 写截断 | 红（110） |
| 测试跳过首次确认 / pending 当成 Upload all / pending 不提交 | 红（110） |
| 失败消息丢前缀 | 红（110） |
| 结果地址不保存 / 成功消息错 / 成功分支走替换文档 | 红（110） |
| 新测试不清旧地址 | 红（110） |
| 重开设置对话框重置预设为 Custom | 红（110） |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **267 例 / 19187 断言**（`YAMD_TEST_TIMING=0`，0 失败；新增 1 例 144 断言，TC-IMG-101 增 2 断言）。
- Clang `-Werror`：`yamd_tests` 全量 **267 例 / 19187 断言** 0 失败；ASan 全量 **267 例 / 19187 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate74.py` 27 条全部由断言捕获（0 green）。首轮在无 MSVC 环境的 shell 里跑导致全部 `caught(build)`，已用显式 INCLUDE/LIB/PATH 重跑；`empty_command_not_rejected` 的 `if (0 && ...)` 触发 MSVC C4127 `/WX`，改为运行时可达的恒假条件后由断言捕获。

### 已知限制

- **上传工具预设**：~~只覆盖真实 CLI~~ → 第九十三轮为 iPic 增加内置 URL-scheme 桥；PicGo-Core（`picgo upload`）、PicGo 桌面版（平台可执行文件 + `upload`）、uPic（`-o url -u`）填默认命令，用户可在输入框改成绝对路径或追加参数；iPic 选预设后命令框禁用，由内置 `iPic:///upload` + localhost 回调桥接（仅 macOS）。预设命令假设可执行文件在 PATH 或标准安装路径。
- **测试上传落盘位置**：`upload-test.png` 写在 `config.jsonc` 所在目录每次覆盖；~~没有独立测试结果对话框，地址通过状态栏消息与 `last_upload_url` 展示；`Save` 不关闭对话框；命令格式仍为 `command + "路径"`、取输出首行，不支持 `%s` 替换或参数数组~~ → 第九十二轮已加独立 `Test Upload Result` 对话框、`Save` 关闭、`%s` 占位与日志中 URL 提取（仍非参数数组、每次覆盖测试图）。
- **无偏好设置页**：上传设置只在 Image Operations 面板弹窗中编辑，规则下拉仍即时写 `config.jsonc`；没有文档级覆盖。
- ~~第九十轮原有限制仍有效：取消不能中断正在运行的外部命令，结果在完成后的下一帧应用。~~ → 第九十二轮上传默认执行器可取消并终止外部命令（Windows 直接子进程，POSIX 进程组），结果仍在完成后的下一帧 poll 应用。

## 第九十二轮：解决上传命令已知限制（TC-IMG-110 扩展 / TC-IMG-111）

### 实现

| 位置 | 内容 |
|---|---|
| `service/process.h/.c` | 新增 `yamd_process_format_command`：命令含 `%s` 时把所有占位替换为平台原生引号路径（Windows `"..."` 并转义 `\"`，POSIX `'...'` 并把 `'` 写成 `'\''`），不含占位时非空路径追加到末尾，空路径不给命令补参数，结果超长返回 0；`app_upload_preview` 与真实执行共用这一格式化，首轮确认框显示的就是将执行的命令。新增 `yamd_process_capture_ex`（带取消回调）：Windows 捕获循环每轮检查回调，true 时 `TerminateProcess` 并报 `the upload command was cancelled`；POSIX 去掉 `popen`，改用 `fork` + `setpgid` + 管道 + 非阻塞 `poll`/`read` 捕获 stdout+stderr，超时或取消向进程组 `SIGKILL` 并 `waitpid`，同时补齐 POSIX 超时；原 `yamd_process_capture` 保留为无取消包装。 |
| `shell/app.c` | 默认上传执行器把作业指针传给 `yamd_process_capture_ex` 及取消检查 `app_upload_cancel_check`，状态栏 Cancel 可在命令运行中终止默认外部命令（自定义替身 runner 仍按原接缝由替身返回后丢弃结果）。输出地址提取改为扫描全部输出中的首个 `http(s)://`（跳过 `[PicGo SUCCESS]` 等日志前缀，截止空白/引号/尖括号并去掉尾部 `.,;`），没有 URL 时保留首行 trim 结果。测试上传成功/失败分别填充并打开 `Test Upload Result` 模态（`upload_result_open` / `ok` / `text`，成功显示返回地址，失败显示 `Test upload failed: ...`；用户取消不开结果框），模态期间命令被阻止；`Upload Settings` 的 Save 关闭对话框。 |
| `shell/shell.c` | 新增 `build_upload_result_dialog`（标题 `Test Upload Result`，内部 id 作用域 `upload-result`，Close 或 Esc 关闭）；`Save` 保存后关闭上传设置对话框；结果对话框纳入模态表、快捷键拦截与 `image_ops` 互斥；清理空命令 `%s` 预览边界。 |
| `tests/suite_imgm6.c` | TC-IMG-110 扩到 169 断言（+25）：Save 关闭对话框、测试上传成功后结果框打开/含地址/阻止面板、关闭结果框、失败结果框含错误前缀与原因、取消不开结果框、带 `[PicGo SUCCESS]` 前缀的输出仍提取纯 URL；TC-IMG-111（35 断言）：`%s` 多个占位替换与无占位追加路径、空/NULL 参数不加、超长返回 0 且不截断写入、真实命令输出、超时终止、取消回调终止，以及默认上传执行器经真实子进程取消（marker 证明命令已启动、Cancel 后 done 不产生、flush 小于 2 秒），首轮预览含格式化路径且不残留 `%s`。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-IMG-110（扩展） | 169 | 上传预设/测试上传全链路 + 独立结果对话框（成功/失败/取消）、Save 关闭、日志前缀 URL 提取、结果模态阻止命令。 |
| TC-IMG-111（新增） | 35 | `yamd_process_format_command` 占位/追加/引号/超长；`yamd_process_capture_ex` 成功/超时/取消；默认上传执行器取消终止真实子进程；首轮确认预览与执行共用格式化。 |

### 变异（`tools/mutate/mutate75.py` 新增 15 条全部断言捕获；`mutate74.py` 更新后 27 条仍全红）

| 变异 | 结果 |
|---|---|
| 无 `%s` 不追加路径 / `%s` 不替换 / 第二个占位后多复制字符 / 超长报成功 | 红（111） |
| 首轮预览不走格式化（保留 `%s`） | 红（111） |
| 日志前缀 URL 不提取 | 红（110） |
| 成功/失败结果框不打开、成功文本丢 URL、Close 不关、模态不拦 | 红（110） |
| Save 不关设置框 | 红（110） |
| 默认执行器不传取消回调 / Windows 捕获忽略取消 / Windows 捕获不超时 | 红（111） |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **268 例 / 19247 断言**（`YAMD_TEST_TIMING=0`，0 失败；TC-IMG-110 169、TC-IMG-111 35）。
- Clang `-Werror`：`yamd_tests` 全量 **268 例 / 19247 断言** 0 失败；ASan 全量 **268 例 / 19247 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate75.py` 15 条全部由断言捕获；`tools/mutate/mutate74.py` 更新 `save_upload_not_dispatched` 与 `test_failure_message_generic` 的锚点后 27 条仍全部由断言捕获（0 green）。首轮 `runner_cancel_not_passed` 因变异把 `user` 变成未用参数触发 `C4100 /WX` 构建失败，已改成仍引用 `user` 但传 NULL 给取消检查后由断言捕获。

### 已知限制（更新后）

- ~~**iPic 仍无预设**：iPic 只有 macOS URL scheme 回调、没有命令行入口，仍只能通过自定义包装命令接入；`%s` 可替换路径但不带 URL 回调读取。预设仍假设工具在 PATH/标准安装路径。~~ → 第九十三轮已加内置 iPic 桥（`service/ipic`，URL-scheme 预设 + localhost 回调）；预设命令仍假设其他工具在 PATH/标准安装路径。
- **取消粒度**：~~Windows 只终止直接子进程（未用 Job Object 终止整棵进程树）~~ → 第九十四轮已用 Job Object（`CREATE_SUSPENDED` + `AssignProcessToJobObject` + `TerminateJobObject`/关闭 Job 句柄）终止整棵进程树，POSIX 终止进程组；替身 runner 仍不能中断（其返回后丢弃）。结果仍在命令结束后下一次 frame poll 应用；测试上传图仍每次覆盖配置目录的 `upload-test.png`。
- **POSIX 分支**：本机为 Windows，`build` / `build-clang` / `build-asan` 验证的是 Windows 路径；POSIX `fork/poll/进程组 kill` 与超时分支已实现但本机未实际编译运行，Linux/macOS CI 需补跑。
- **无偏好设置页**：上传设置仍在 Image Operations 面板的 Upload Settings 对话框里，规则下拉即时写 `config.jsonc`，无文档级覆盖；偏好设置图片页归后续 M10/偏好设置工作。
- **命令协议仍非参数数组**：仍把整条命令交给系统 shell/`CreateProcess`，`%s` 是文本替换并以平台引号包住路径；没有 `{path}` JSON 参数数组或输出 JSON 解析（只从输出提取首个 http(s) URL）。

## 第九十三轮：iPic 内置 URL-scheme 桥（TC-IMG-112）

### 实现

| 位置 | 内容 |
|---|---|
| `service/ipic.h/.c`（新增，编入 `yamd_core`） | iPic 没有命令行程序，但公开 URL-scheme 上传服务：`iPic:///upload?filePath=<编码路径>&callback=<URL>`，完成后回调 `...?filePath=...&url=<地址>`。新增 `yamd_ipic_urlencode`（保留字母数字与 `-._~/`，其余字节 `%HH` 大写）；`yamd_ipic_build_url`（拼 `iPic:///upload?filePath=...&callback=...`）；`yamd_ipic_upload`：在 `127.0.0.1` 临时端口监听 HTTP（`socket/bind/listen/select/accept/recv`，Windows Winsock / POSIX 同一实现），`callback=http://127.0.0.1:<port>/ipic-result`，macOS 默认用 `fork`+`exec /usr/bin/open -g <url>` 交给 iPic，等回调请求（轮询取消回调与 `timeout_ms`），解析请求行 `url=` 参数并做百分号解码，返回 200 小页面关闭连接；缺 `url` 报 `iPic did not return an image address`，超时报 `iPic upload timed out`，取消报 `iPic upload cancelled`。非 macOS 默认启动器报 `iPic is only available on macOS`；`yamd_ipic_set_launcher` 提供测试启动器接缝（可模拟 iPic 发起真实 localhost HTTP 回调）。 |
| `service/settings.h/.c` | 新增 `YAMD_UPLOAD_PRESET_IPIC`（配置名 `"ipic"`，标签 `iPic (macOS URL scheme)`，默认命令空串）；JSONC 读写经既有预设名自动支持 `"ipic"`。 |
| `shell/app.c` | 上传作业记录提交时的 `preset`；`YAMD_UPLOAD_PRESET_IPIC` 且使用默认 runner 时走 `yamd_ipic_upload`（同时传入作业取消检查），自定义测试替身 runner 仍优先；`app_upload_settings_store` 对 iPic 预设清空并忽略命令文本，不要求命令即可 Save/Test；`app_upload_configured` 让空命令的 iPic 预设计为可上传；首轮确认预览显示 `iPic URL scheme: iPic:///upload?filePath=<编码路径>&callback=http://127.0.0.1:<port>/ipic-result`。 |
| `shell/shell.c` | Upload Settings 预设下拉加入 `iPic (macOS URL scheme)`；选择后命令输入框禁用、占位 `Built-in iPic URL scheme`，hint 说明 macOS 仅支持与 localhost 回调；选中 iPic 清空旧命令。 |
| `tests/suite_imgm6.c` | 新增 TC-IMG-112（61 断言）：`urlencode` 空格/`&`/`?`/`#`、`build_url` 精确 URL、`yamd_ipic_available` 平台值、预设名/标签/空命令；假启动器通过真实 loopback socket 发回调请求（百分号编码地址与查询 `&`），断言解码地址、启动 URL 中路径编码与 callback；缺 `url`、80ms 超时、取消回调三条失败路径；非 macOS 默认启动器错误；应用默认 runner 端到端上传全部（文档路径替换为回调地址、Uploaded 1 image、进度清零）；UI 打开 Upload Settings、按 4 次 Down + Enter 选 iPic、命令框禁用且点击输入不改变、Save 持久化 `"ipic"` + 空命令、Test upload 预览含 `iPic:///upload?filePath=`/`upload-test.png`/`callback=http://127.0.0.1:<port>/ipic-result`，取消不运行。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-112（新增） | 61 | 见上；iPic URL 编码/构建、loopback 回调服务器成功与失败/超时/取消、预设与配置、默认 runner 端到端、UI 选择与首轮预览。 |

### 变异（`tools/mutate/mutate76.py` 15 条全部断言捕获）

| 变异 | 结果 |
|---|---|
| 空格不编码 / 启动 URL 回调参数加前缀 / `url=` 不识别 / 不百分号解码 / 缺 url 错误文案 | 红（112） |
| 等待超时文案写成取消 / 等待忽略取消 | 红（112） |
| 预设名/标签/命令错 | 红（112） |
| iPic 预设被当成需要命令 / 保存测试要求命令 / 预览退回空命令 | 红（112） |
| 默认 runner 不派发到桥 / 命令框未禁用 | 红（112） |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **269 例 / 19308 断言**（`YAMD_TEST_TIMING=0`，0 失败；TC-IMG-112 61 断言）。
- Clang `-Werror`：`yamd_tests` 全量 **269 例 / 19308 断言** 0 失败；ASan 全量 **269 例 / 19308 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate76.py` 15 条全部由断言捕获；`mutate74.py` 27 条与 `mutate75.py` 15 条更新后仍全部捕获（0 green）。

### 已知限制（更新后）

- **真实 iPic 行为未在本机验证**：本机为 Windows，macOS 默认启动器 `open -g iPic:///...` 分支未编译运行；端到端测试使用假启动器经真实 loopback HTTP 回调验证协议。假设 iPic 能把 `http://127.0.0.1:...` 作为 callback 打开（会唤起默认浏览器一个本地确认页）；若 iPic 拒绝非自定义 scheme 或回调参数未按 URL 解析，需要真实 macOS + iPic 人工验收（AC-M6-3）。
- **回调协议边界**：只接受第一个回调请求并即关闭监听；`url` 值若含未编码的 `&`/空白会被截断；只处理 `url=` 查询参数，不解析 JSON 响应；测试图仍写配置目录 `upload-test.png`。
- **其他工具预设**仍要求 CLI 在 PATH 或标准安装路径；~~Windows 取消只终止直接子进程、POSIX 进程组~~ → 第九十四轮 Windows 用 Job Object 终止整棵进程树，POSIX 终止进程组；无偏好设置页；命令协议非 JSON 参数数组；取消/结果仍在命令结束后下一次 frame poll 应用。

## 第九十四轮：Windows 取消终止整棵进程树（第九十二轮限制补齐）

### 实现

| 位置 | 内容 |
|---|---|
| `service/process.c`（Windows） | `yamd_process_capture_ex` 在启动命令前创建 Job Object 并设置 `JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`；`CreateProcessA` 增加 `CREATE_SUSPENDED`，创建成功后先 `AssignProcessToJobObject` 再 `ResumeThread`，避免子进程在加入 Job 前先创建后代逃逸；Job 创建/设置或分配失败时退回直接 `TerminateProcess`。新增 `process_win_kill_tree`：取消或超时时 `TerminateJobObject`、关闭 Job 句柄并兜底 `TerminateProcess` + 等待；正常完成后也关闭 Job 句柄（`KILL_ON_JOB_CLOSE` 清理残留后代）。 |
| `tests/fixtures/upload_tree.c`、`tests/CMakeLists.txt` | 新测试夹具 `yamd_upload_tree`：`--parent <started> <done>` 启动自身 `--child`（写 started、等约 2 秒、写 done）并等待；父被取消后若只杀直接子进程，后代会在约 2 秒后写出 done。 |
| `tests/suite_imgm6.c` | TC-IMG-111 的 Windows 取消用例改用夹具：命令 `"<fixture>" --parent "<started>" "<done>" --ignore=%s`，等 started 后调用 `yamd_app_cancel_upload`，断言 flush < 2 秒、done 立即不存在；再等 2.6 秒后仍不存在 done（证明后代已被 Job Object 终止）。 |
| `tools/mutate/mutate75.py` | `process_cancel_check_disabled` 锚点适配 `process_win_kill_tree`，新增 `windows_job_tree_not_killed`（取消时不杀 Job 只留直接子进程）→ TC-IMG-111 断言捕获。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **269 例 / 19309 断言**（`YAMD_TEST_TIMING=0`，0 失败；TC-IMG-111 36 断言）。
- Clang `-Werror`：`yamd_tests` 全量 **269 例 / 19309 断言** 0 失败；ASan 全量 **269 例 / 19309 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate75.py` **16 条全部由断言捕获**（0 green）；`mutate74.py` 27 条与 `mutate76.py` 15 条不受本轮影响仍全红。

### 已知限制（更新后）

- ~~Windows 进程树终止依赖 Job Object：Job 创建/分配失败（例如宿主环境限制嵌套 Job）时退回只杀直接子进程；显式以 `CREATE_BREAKAWAY_FROM_JOB` 脱离 Job 的后代无法被约束（常规上传工具不会这样做）。~~ → 第九十五轮新增 Toolhelp32 快照进程树兜底（Job 前后各扫一次后代），Job 不可用和已脱离 Job 的后代均由快照按父 PID 链终止；仍限制见第九十五轮。
- 本机仍为 Windows；POSIX `fork/poll/进程组 kill` 分支未在本机实际编译运行，Linux/macOS CI 需补跑；iPic `open -g` 默认启动器未真机验证。
- 其他第九十二/九十三轮限制保持：替身 runner 不可中断、结果在命令结束后的下一次 frame poll 应用、无偏好设置图片页、命令协议非 JSON 参数数组、iPic 回调仅首个请求且 URL 含未编码 `&`/空白会截断。

## 第九十五轮：Windows Job 失败与 BREAKAWAY 后代的进程树兜底

### 实现

| 位置 | 内容 |
|---|---|
| `service/process.h/.c`（Windows） | 新增测试接缝 `yamd_process_set_job_object(int enabled)`（返回旧值；POSIX no-op）。`process_win_collect_tree` 用 `CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS)` 按 `th32ParentProcessID` 链从根 PID 收集后代（动态数组，最多 8 轮固定点，直到没有新 PID）；`process_win_kill_descendants` 对快照列表逆序（后代优先）`OpenProcess(PROCESS_TERMINATE|SYNCHRONIZE)` + `TerminateProcess` + 等待 200ms，最多重复 4 轮以清掉扫描期间新生的后代。`process_win_kill_tree` 顺序改为：快照杀后代 → `TerminateJobObject`/关闭 Job + `TerminateProcess` 根 → 再快照杀一次后代；因此 Job 创建/分配失败时不再只杀直接子进程，显式 `CREATE_BREAKAWAY_FROM_JOB` 脱离 Job 的后代也按父 PID 链终止。Job 能创建时仍以 `KILL_ON_JOB_CLOSE` 为主，快照兜底。 |
| `tests/fixtures/upload_tree.c` | 子进程等待改为 1.2 秒；新增 `--parent-breakaway <started> <done> <escaped>`：首次用 `CREATE_BREAKAWAY_FROM_JOB` 启动子进程，成功时写 `<escaped>` 标记，失败则回退正常启动。 |
| `tests/suite_imgm6.c` | TC-IMG-111 的 Windows 取消场景改为两次运行：① Job 启用（嵌套 Job 宿主中 breakaway 可能成功，但快照必须杀掉越狱后代）；② `yamd_process_set_job_object(0)` 关闭 Job 强制走快照兜底，断言 `escaped` 存在证明 breakaway 成功、取消后立即与 1.5 秒后 `done` 均不存在。两次都断言 `Upload cancelled`、进度清零、文档不变。 |
| `tools/mutate/mutate75.py` | 更新 `process_cancel_check_disabled` 锚点；把旧 `windows_job_tree_not_killed` 换成 `windows_snapshot_tree_not_killed`（从 `process_win_kill_tree` 中删去前后两次 `process_win_kill_descendants` 调用，只保留 Job/直接终止）→ TC-IMG-111 断言捕获。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **269 例 / 19326 断言**（`YAMD_TEST_TIMING=0`，0 失败；TC-IMG-111 53 断言）。
- Clang `-Werror`：`yamd_tests` 全量 **269 例 / 19326 断言** 0 失败；ASan 全量 **269 例 / 19326 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate75.py` **16 条全部由断言捕获**（0 green）；`mutate74.py` 27 条与 `mutate76.py` 15 条不涉及本轮 Windows 路径，保持上次全红结果。

### 已知限制（更新后）

- ~~**Toolhelp32 兜底依赖父 PID 链**：后代若用 `PROC_THREAD_ATTRIBUTE_PARENT_PROCESS` 伪造父进程且同时脱离 Job，快照链可能看不到；`OpenProcess` 被拒绝（不同权限/更高完整性级别进程）也无法终止。~~ → 第九十六轮增加创建者环境标签清扫与 `SeDebugPrivilege` 启用后重试；普通未提升账户对更高完整性进程仍受 Windows 权限边界限制，见第九十六轮限制。
- **嵌套 Job 宿主**：本机测试显示即使 Job 仅设 `KILL_ON_JOB_CLOSE`，在宿主外层 Job 嵌套下 `CREATE_BREAKAWAY_FROM_JOB` 仍可能成功；现在由快照兜底按父 PID 终止，不依赖 Job 拒绝 breakaway。
- 本机仍为 Windows；POSIX `fork/poll/进程组 kill` 分支未实际编译运行；iPic `open -g` 默认启动器未真机验证；替身 runner 不可中断、结果在下一次 frame poll 应用、无偏好设置图片页、命令协议非 JSON 参数数组、iPic 回调 URL 未编码 `&`/空白截断等限制保持。

## 第九十六轮：父 PID 伪造与高完整性子进程的取消兜底（TC-IMG-111 扩展）

### 实现

| 位置 | 内容 |
|---|---|
| `service/process.c`（Windows 环境标签） | 根进程启动时生成唯一 `YAMD_UPLOAD_TAG=<pid>-<tick>-<序号>`（`InterlockedIncrement` 跨线程递增），`process_win_env_with_tag` 复制当前环境、替换已有同名项并按变量名不区分大小写有序插入，经 `CreateProcessA` 的 `lpEnvironment` 传给上传根进程。子进程即使使用 `PROC_THREAD_ATTRIBUTE_PARENT_PROCESS` 伪造父 PID 并继承目标进程的 Job，其环境块仍来自创建者，因此带标签。`process_win_has_tag` 用 `NtQueryInformationProcess(ProcessBasicInformation)` 读目标 PEB（x64 原生偏移 0x20/0x80，WOW64 偏移 0x10/0x48），`ReadProcessMemory` 按 `VirtualQueryEx` 区域边界分块读取环境块，按字符串起始边界精确匹配完整的 `YAMD_UPLOAD_TAG=<值>` 项；`process_win_kill_tagged` 枚举 Toolhelp32 进程、跳过自身/根/系统 PID，杀掉带标签进程（最多 4 轮，无匹配提前停）。`process_win_kill_descendants` 每轮先做标签清扫再做父 PID 快照树清扫；`process_win_kill_tree` 前后各清扫一次；取消/超时路径已由 `cleaned` 标记清理过，其他退出路径（正常结束、失败、读管道提前断开）在关闭 Job 后补一次标签清扫。`OpenProcess` 访问被拒绝时不中断其它进程清理。 |
| `service/process.c/.h`（Windows 权限重试） | 新增 `process_win_enable_debug_privilege`：`OpenProcessToken(TOKEN_ADJUST_PRIVILEGES|TOKEN_QUERY)` + `LookupPrivilegeValueA(SE_DEBUG_NAME)` + `AdjustTokenPrivileges(SE_PRIVILEGE_ENABLED)`，仅在实际启用成功时返回 1。统一终止入口 `process_win_open_terminate` 首次 `OpenProcess(PROCESS_TERMINATE|SYNCHRONIZE)` 返回 `ERROR_ACCESS_DENIED` 时尝试启用 `SeDebugPrivilege` 并重试一次；`process_win_kill_pid` 复用该入口，树清扫与标签清扫都走它。新增测试接缝 `yamd_process_set_deny_open_once(pid)`（返回旧 PID，POSIX no-op 返回 0）：让指定 PID 的下一次打开模拟被拒绝，只有重试成功后清除模拟，若重试缺失则后续所有打开持续失败。`CMakeLists.txt` 的 Windows 链接补 `advapi32`。 |
| `tests/fixtures/upload_tree.c` | 新增 `--parent-pidfile <started> <done> <pidfile>`（父进程写子 PID 后等待）与 `--parent-spoof <started> <done> <escaped>`（通过 `PROC_THREAD_ATTRIBUTE_PARENT_PROCESS` 把子进程父进程指向夹具自己的父进程即测试进程，成功写 `escaped`；子进程 PPID 在树外并继承测试进程的 Job，只带创建者环境标签）。 |
| `tests/suite_imgm6.c` | TC-IMG-111 从 53 扩到 **83 断言**（+30）：① 父 PID 伪造场景（Job 启用）断言 `escaped` 存在（伪造成功）、取消后立即与 1.5 秒后 `done` 均不存在、`Upload cancelled`、进度清零、文档不变；② 访问被拒绝重试场景（Job 关闭强制走快照/标签路径）读取子 PID、设置拒绝接缝、断言取消后立即与 1.5 秒后 `done` 均不存在、接缝复位；两场景后恢复 Job 接缝状态。 |
| `tools/mutate/mutate75.py`、`mutate77.py` | 更新 `mutate75.py` 的取消/快照锚点，16 条仍全部捕获；新增 `mutate77.py` 7 条：标签值置空、标签未随环境传入、标签前缀拼错、扫描时不带值、精确项条件反转、树清扫跳过标签清扫、拒绝后移除重试 OpenProcess，全部由 TC-IMG-111 断言捕获。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **269 例 / 19356 断言**（`YAMD_TEST_TIMING=0`，0 失败；TC-IMG-111 83 断言）。
- Clang `-Werror`：`yamd_tests` 全量 **269 例 / 19356 断言** 0 失败；ASan 全量 **269 例 / 19356 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate77.py` **7/7 断言捕获**；`mutate75.py` **16/16 断言捕获**；更新后 `mutate74.py` 27/27、`mutate76.py` 15/15 仍全部捕获（0 green）。

### 已知限制（更新后）

- **环境标签的覆盖边界**：只终止继承了创建者环境块的后代；若工具显式清空/自建全新环境（`CreateProcess` 传入自定义 `lpEnvironment`）、或跨到更高完整性级别导致无法打开读取环境，则标签清扫发现不了。此时仍依赖 Job Object 与父 PID 快照树。WOW64 32 位目标的环境偏移已按常见布局支持但本机没有 32 位夹具验证，可能退化到树清扫。
- **高完整性进程的权限边界**：取消/超时仍以 Job Object（`TerminateJobObject` 不受目标进程 DACL 限制）为主；一旦子进程脱离 Job 且完整性高于 YaMD 所在进程，`OpenProcess` 会被 Windows 拒绝。若 YaMD 令牌带 `SeDebugPrivilege`（如以管理员身份提升运行），新增的启用+重试可终止；未提升的普通账户按 Windows 安全模型无法终止经 UAC 提升后脱离 Job 的进程，需要用户以管理员身份运行或由系统策略授予调试权限，代码不会绕过此边界。测试接缝只能验证拒绝后的重试路径，无法在普通账户下真实制造高完整性目标（同用户常规上传工具不受影响）。
- 第九十五轮原有限制中“Toolhelp32 兜底依赖父 PID 链”已由环境标签补齐（继承默认环境时）；“`OpenProcess` 被拒绝后无法终止”已由 `SeDebugPrivilege` 启用+重试在具备该特权的令牌上补齐，普通未提升账户的更高完整性进程仍属系统权限边界。
- 本机仍为 Windows；POSIX `fork/poll/进程组 kill` 分支未实际编译运行；iPic `open -g` 默认启动器未真机验证；替身 runner 不可中断、结果在下一次 frame poll 应用、无偏好设置图片页、命令协议非 JSON 参数数组、iPic 回调 URL 未编码 `&`/空白截断等限制保持。

## 第九十七轮：代码块语言输入框与复制按钮（TC-CODE-009）

### 实现

| 位置 | 内容 |
|---|---|
| `core/edit_rules.h/.c` | 新增 `yamd_edit_set_code_language(doc, block_index, language)`：只处理顶层围栏代码块，按顶层块索引定位当前围栏行；去除语言首尾空格/制表符，拒绝换行、控制字符与反引号围栏内出现反引号；把开围栏后到行尾替换为语言文本（空串清除），已是该值返回 0，单事务提交，保留块内容与光标映射；每次调用重新解析文档（语言编辑频率低）。 |
| `shell/doc_view.h/.c` | 新增 `yamd_doc_view_code_block_box`（按顶层块索引返回已布局代码块在画布局部文档坐标的 left/top/height）与 `yamd_doc_view_code_block_at`（在可见懒加载范围按指针命中顶层 `YAMD_BOX_ROLE_CODE` 块）。 |
| `shell/shell.h/.c` | 新增代码块控件状态与 `build_code_controls`：渲染态且无模态/文件选择器时，优先取光标所在顶层代码块（激活），否则取指针悬停的代码块；在块上方浮出 238×34 控件栏，顶部无空间时落到块下方，不遮住代码与右键命中；激活时用 `cui_input_ex` 展开语言输入框（占位 `language`，只读文档禁用），悬停非空块时收起为 `<语言>###code-language-label` 按钮（空信息显示 `text`）；点击标签把待处理光标移到块起点并请求下一帧聚焦语言输入框；输入变化写入待处理语言/块索引；`Copy` 按钮把代码块字面量（不含围栏）原样写入剪贴板并置消息请求；指针移出/模态打开隐藏控件，旧控件矩形内保持悬停目标稳定。 |
| `shell/app.c` | 帧后处理新增 pending：`code_lang_pending` 调 `yamd_edit_set_code_language`（只读拒绝并刷新标题）、`code_copy_pending` 写状态消息 `Copied code`、`code_focus_pending` 把光标/锚点移到代码块起点（夹到文档长度）。 |
| `tests/suite_code.c` | 新增 TC-CODE-009（**49 断言**）：激活代码块显示语言输入框与 `Copy`；复制字面量 `print("hi")\n` 到剪贴板、消息 `Copied code`、文档不变；点击输入框获得键盘焦点，Ctrl+A 后输入 `rust` 把围栏改为 ` ```rust `、标记修改并可撤销/重做；核心函数验证首尾空白归一（已存在值返回 0）、换行/反引号/非代码块/越界拒绝、改写为 `js` 与清空；移出光标悬停显示语言标签而不是输入框；点击标签把光标放回代码块起点、展开输入框并聚焦；移出隐藏控件；只读时输入框不可聚焦、复制仍可用、文档不变。 |
| `tools/mutate/mutate78.py`（新增） | 14 条变异覆盖：语言去首尾空白、换行/反引号拒绝、相同值无操作判定、围栏保留、收起/展开条件、标签点击焦点、复制清空剪贴板、只读禁用、`editing` 标志、待处理块索引、复制消息与焦点目标；全部由 TC-CODE-009 断言捕获。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **270 例 / 19405 断言**（`YAMD_TEST_TIMING=0`，0 失败；TC-CODE-009 49 断言）。
- Clang `-Werror`：`yamd_tests` 全量 **270 例 / 19405 断言** 0 失败；ASan 全量 **270 例 / 19405 断言** 0 失败、无消毒器报告。

### 已知限制（更新后）

- **控件位置与范围**：语言输入框/复制按钮作为浮层放在代码块上方（顶部无空间时放在下方），不占用代码块排版高度，因此不是 Typora 那样内嵌在块内顶部留白区；只支持顶层围栏代码块，引用/列表内的嵌套代码块没有语言/复制控件，缩进或嵌套路径需后续补齐。
- **语言输入与补全**：输入框按回车或逐键提交有效语言，没有下拉补全列表、语言名校验/自动纠正或“默认语言”偏好；非法输入（换行、反引号围栏内反引号）被拒绝，下一次刷新会回到文档当前值。每次修改都重新解析文档定位围栏（大文档上有性能余量未测）。
- **偏好与快捷键**：~~`Copy` 按钮控件出现即显示，没有行号/自动换行/复制按钮显隐偏好；Ctrl+Shift+K 插入代码块命令与默认语言偏好仍未做~~ → 第一百零六轮增加 Markdown 偏好页（代码高亮/行号/换行/默认语言/严格模式），第一百零七轮落地行号与换行运行时开关、默认/上次语言与 Ctrl+Shift+K 插入命令；`Copy` 按钮仍无显隐偏好；主题文件自定义代码颜色与更深词法仍未做。
- **可见性交互**：控件仅在光标位于代码块内或指针悬停块时出现；指针停在控件矩形内保持目标，点击标签先移动光标一帧再聚焦输入框；模态对话框/图片选择器打开时隐藏控件；测试使用平铺无缩放的无头上下文，未做高 DPI 像素快照。

## 第九十八轮：行/列头悬浮增删按钮与超限输入数量（TC-TBL-009 / TC-TBL-010）

### 实现

| 位置 | 内容 |
|---|---|
| `core/table.c/.h` | 新增 `yamd_edit_table_insert_rows(doc, above, count)` 与 `yamd_edit_table_insert_cols(doc, right, count)`：按悬停/光标所在行列一次插入 `count` 个空行或空列（`above`/`right` 支持前/后；列超过 64 拒绝、非正数拒绝；整表单事务重建，保留对齐/换行风格与光标列内偏移；多行插入时首新行成为光标落点，表头上方插入多行时首新行为表头、其余入正文、旧表头随正文后移）；原单行/单列函数改为 `count=1` 包装。新增 `yamd_table_shape_at(doc, table_pos, &rows, &cols)`（`rows` 为表头 + 正文行数，不含分隔行）。 |
| `shell/doc_view.c/.h` | 新增 `yamd_doc_view_table_cell_rect(view, index, row, col, ...)`：返回指定表格单元格在画布局部视口坐标的 left/top/width/height（含列 `cell->x`、行 `rb->y` 与滚动偏移），供行/列头按钮定位与测试验证。 |
| `shell/shell.h/.c` | 新增行/列头状态与 `build_table_heads`：悬停表格时，悬停行左侧 24pt 页边槽内显示竖排 `+`/`-`（`###row-add`/`###row-delete`）按钮，悬停列头显示横排 `+`/`-`（`###col-add`/`###col-delete`）按钮；工具栏与列头同时在上方有空间时列头在表上方、工具栏叠在其上，空间不足时列头落到表下方、工具栏按原规则在表上方或跟随列头下方；按钮点击分别添加/删除悬停行列（行加在下方、列加在右侧）。`table_add_request` 在表已达 10 行（表头+正文）或 6 列时改为打开数量对话框。`update_table_hover` 将上一帧行/列头矩形纳入悬停保持命中，并在模态打开时先清空悬停状态；模态表加入 `table_count_dialog_open`，数量对话框期间隐藏表格悬停控件与工具栏。新增 `build_table_count_dialog`（标题 `Insert Rows` / `Insert Columns`，数字输入 `table-count` 1..64 默认 1，Enter/Insert 确认、Esc/Cancel 取消）；工具栏 Add row/Add column 也走同一 `table_add_request`。 |
| `shell/app.c` | 帧后处理 `table_count_pending`：定位悬停单元格后按数量调用 `yamd_edit_table_insert_rows(..., 0, count)` 或 `yamd_edit_table_insert_cols(..., 1, count)`，失败恢复光标/锚点，成功刷新标题；只读拒绝。所有模态守卫（图片命令/图片操作/上传、Ctrl+T 表格命令）加入 `table_count_dialog_open`。 |
| `tests/suite_table.c` | 新增 TC-TBL-009（**112 断言**）：核心多行/多列（下方/上方、表头上方多行、右侧/左侧、0/负数、64 列上限、光标落点）、形状查询与非表格；UI 行/列头按钮可见/几何与表格/工具栏不重叠（文首表下方方案与推高后上方叠放方案）、行加/减、列加/减、指针从单元格移到按钮保持悬停、离开隐藏、只读隐藏；列头按钮中心对齐悬停列。TC-TBL-010（**68 断言**）：9 行 Add row 直接加 1 达 10 行、10 行 Add row 弹数量框（默认 1、输入 3 得 13 行、单步撤销）、行头 `+` 在 10 行时同样弹框、Esc 取消、6 行 6 列时 Add row 仍直接而 Add column 弹框且 Cancel 取消、列头 `+` 输入 2 得 8 列、对话框期间 Ctrl+T 被阻断、悬停控件隐藏。 |
| `tools/mutate/mutate79.py`（新增） | 23 条变异：行插入位置/表头上方旧表头位置/光标行、列数量与源列偏移/光标偏移、形状行数、单元格列偏移、行列阈值、行/列头按钮增删目标、行头保持悬停、工具栏叠放、模态隐藏、默认数量、Esc/Cancel、应用 kind 颠倒/数量忽略、Ctrl+T 阻断；全部由断言捕获。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-TBL-009（新增） | 112 | 核心多行多列与形状查询；行/列头按钮显隐、位置、悬停保持、增删行为、只读与离开隐藏。 |
| TC-TBL-010（新增） | 68 | 10 行/6 列阈值、数量对话框默认/输入/确认/Esc/Cancel、两种入口、单步撤销、模态阻断与控件隐藏。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **272 例 / 19588 断言**（`YAMD_TEST_TIMING=0`，0 失败；TC-TBL 10 例 605 断言）。
- Clang `-Werror`：`yamd_tests` 全量 **272 例 / 19588 断言** 0 失败；ASan 全量 **272 例 / 19588 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate79.py` **23/23 条全部由断言捕获**（0 green）；既有 `mutate74`–`mutate78` 未涉及本轮改动路径，保持上次全红结果。

### 已知限制（更新后）

- **阈值条件与入口范围**：“超过 6 列 10 行改输入数量”落在按钮路径：表已有 ≥10 行（表头+正文）或 ≥6 列时，行/列头 `+` 与工具栏 Add row/Add column 弹数量框询问**还要添加多少个**（1..64，列总数上限 64、行数无固定上限）；键盘 Ctrl+Enter、右键 Insert column right 与核心单次 API 仍直接加 1；进入阈值本身不提示（10 行/6 列仍可直接增加）。数量框不显示当前行列总数、无实时预览。
- **按钮方向与外观**：行头按钮固定“下方插入行”、列头固定“右侧插入列”，没有上方/左侧插入的独立按钮（核心 API 与 `above/right` 已支持）；~~按钮用文字 `+`/`-` 加 tooltip，不随主题换图标~~ → 第一百轮改用 `CUI_ICON_PLUS`/`CUI_ICON_MINUS` 图标按钮（tooltip 保留）；~~行头竖排与相邻短行可能纵向重叠在页边槽内~~ → 第九十九轮按行高自适应按钮高度，按钮对严格落在悬停行纵向范围内（见第九十九轮一节）。
- **放置条件**：列头按钮仅当表格上方能同时放下列头（30pt）与工具栏（30pt）时置于表上方，否则落到表下方并让工具栏跟随；表格贴近视口顶部时悬停工具栏与列头都在表下（可能遮挡下方内容，与既有工具栏行为一致）；固定像素尺寸，未做高 DPI 快照验收。
- **嵌套与只读边界**：多行/多列与行列头按钮只作用于顶层表格，引用/列表内嵌套表格仍无悬停与操作；只读文档不显示悬停控件、不接受改动；数量对话框期间命令被阻断，关闭后不恢复原悬停目标。
- 既有第二轮限制保持：命令协议非参数数组、iPic 回调 URL 未编码 `&`/空白截断、POSIX 分支未在本机运行等与表格无关项见前轮说明。

## 第九十九轮：行头竖排按钮按行高自适应（修复短行纵向溢出）

### 实现

| 位置 | 内容 |
|---|---|
| `third_party/cui/include/cui/cui.h`、`third_party/cui/src/cui_widgets.c` | `cui_button_opts` 新增可选字段 `cui_size height`（注释标明固定高度覆盖，默认仍按 `size` 取主题高度）；`cui__button_impl` 在 `height` 为正值固定尺寸时用其覆盖 `cui__control_height(ui, o->size)`，文本仍垂直居中。既有调用不填该字段，行为不变（局部补丁，与 `first_hit_opaque` 同类）。 |
| `src/shell/shell.c` | `build_table_heads` 行头按钮高度按悬停行矩形计算：`rbh = (row_h - gap) / 2`，夹到 10..30pt，总高 `2*rbh + gap` 等于行高（超过 62pt 的极高行时按 30pt 封顶并居中）；overlay 与两个按钮使用该高度（`cb.height = CUI_PX(rbh)`），使按钮对在单行短行内也不溢出到相邻行的页边槽；列头按钮保持 30pt 不变。 |
| `tests/suite_table.c` | TC-TBL-009 增加 5 条断言（117 断言）：读取悬停行单元格矩形，断言行头 `+` 顶部不低于行顶、`-` 底部不高于行底、两按钮不重叠（`-` 在 `+` 下方）、短行按钮高度小于默认 30pt。 |
| `tools/mutate/mutate79.py` | 新增两条变异：`shell_row_head_pair_overflows_row`（把行头按钮高度改回 30pt）与 `cui_button_height_ignored`（让 CUI 高度覆盖失效），均由 TC-TBL-009 断言捕获；总数 23 → 25。 |

### 验证

- MSVC 全量构建通过（仅 CUI 既有 `cui_planning.c` C4456 提示，非本轮引入）；`yamd_tests` **272 例 / 19593 断言** 0 失败（TC-TBL-009 117 断言）。
- Clang `-Werror` 全量 **272 例 / 19593 断言** 0 失败；ASan 全量 **272 例 / 19593 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate79.py` **25/25 条全部由断言捕获**（0 green）。

### 已知限制（更新后）

- 行头按钮在常规单行行高下高度约 16pt，点击区域比列头 30pt 按钮小；极高行（>62pt）按 30pt 封顶并居中，不再占满整行但仍在行内。文字 `+`/`-` 仍使用 SM 字号，未做高 DPI 视觉快照验收。
- 其余限制同第九十八轮：行/列头仅顶层表格、只支持下方/右侧插入、数量框仅按钮路径触发且录入“还要添加的数量”、嵌套表格无悬停控件。

## 第一百轮：行/列头按钮改用加号、减号图标

### 实现

| 位置 | 内容 |
|---|---|
| `third_party/cui/include/cui/cui.h`、`third_party/cui/src/cui_widgets.c` | 新增公开局部接口 `cui_icon_button_id_ex(ui, id_str, icon, opts)`：标签为 NULL 的纯图标按钮（按钮布局走 icon-only 分支，无左右文本内边距），但组件 id 由调用方给出的字符串经 `cui_make_id` 决定，便于稳定查找；原 `cui_icon_button_ex` 保持不变。 |
| `src/shell/shell.c` | `build_table_heads` 的行头与列头四枚按钮改用 `cui_icon_button_id_ex`：`###row-add`/`###col-add` 配 `CUI_ICON_PLUS`，`###row-delete`/`###col-delete` 配 `CUI_ICON_MINUS`；tooltip 保留（Add row below / Delete row / Add column right / Delete column）。行头按钮继续按行高自适应高度，列头保持 30pt，宽度仍为 20pt；组件 id 与旧文字按钮一致，TC-TBL-009/010 的几何与点击断言无需改键。 |
| `tools/mutate/mutate79.py` | 更新四条按钮目标变异锚点以匹配图标按钮调用；新增 `cui_icon_button_id_ignored`（把显式 id 改为按图标字符串生成）→ TC-TBL-009 断言捕获；总数 25 → 26。 |

### 验证

- MSVC 全量构建通过（仅 CUI 既有 `cui_planning.c` C4456 提示）；`yamd_tests` **272 例 / 19593 断言** 0 失败（TC-TBL-009 117、TC-TBL-010 71 断言）。
- Clang `-Werror` 全量 **272 例 / 19593 断言** 0 失败；ASan 全量 **272 例 / 19593 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate79.py` **26/26 条全部由断言捕获**（0 green）。

### 已知限制（更新后）

- 按钮外观为 Lucide 字体图标（14pt，SM 控件），不再显示可见的 `+`/`-` 文本字符；无图标的主题或字体回退仍取决于 CUI 图标字体；未做新图标的高 DPI 像素快照验收。
- 行头按钮高度仍随行高缩短（常规单行约 16pt），图标在 14pt 下几乎占满按钮，点击区域比列头 30pt 按钮小。
- 其余限制同第九十八、九十九轮：仅顶层表格、只支持下方/右侧插入、数量框仅按钮路径触发、录入“还要添加的数量”、行/列头页边槽位置固定。

## 第一百零一轮：高 DPI 下的行列头按钮点击区域（TC-TBL-011）

### 实现

| 位置 | 内容 |
|---|---|
| `tests/suite_table.c` | 新增 TC-TBL-011（**140 断言**）：在 `yamd_ui_create(800, 600, scale)` 的 1.0 / 1.25 / 1.5 / 2.0 四种缩放下分别跑悬停与点击流程：① 断言 `yamd_ui_scale` 与创建缩放一致，行/列头按钮可见；② 逻辑矩形尺寸不随 DPI 变化（行/列头按钮宽 20pt、列头高 30pt、行头按钮高在 10..30pt 且上下不重叠、列头两按钮间距 ≤3pt）；③ 点击列头 `+` 的右下内侧 2pt、列头 `-` 的左上内侧 2pt、行头 `-` 的右上内侧 2pt、行头 `+` 的左下内侧 2pt，均触发对应增删并单步撤销；④ 点击列头 `+` 与 `-` 之间 2pt 宽间隙由 overlay 接住、文档不变。返回平台指针事件在 CUI 输入层按逻辑点处理（各平台后端已把物理像素除以 DPI 缩放），因此物理点击区按比例放大而逻辑命中矩形不变。 |
| `tools/mutate/mutate79.py` | 新增 `shell_col_head_button_width_doubled`（把列头 `+` 按钮宽度改成 40pt）→ 由 TC-TBL-011 的 20pt 逻辑宽度断言捕获；总数 26 → 27。 |

### 验证

- MSVC 全量构建通过（仅 CUI 既有 `cui_planning.c` C4456 提示）；`yamd_tests` **273 例 / 19733 断言** 0 失败（新增 TC-TBL-011 140 断言）。
- Clang `-Werror` 全量 **273 例 / 19733 断言** 0 失败；ASan 全量 **273 例 / 19733 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate79.py` **27/27 条全部由断言捕获**（0 green）。

### 已知限制（更新后）

- 高 DPI 测试在逻辑点坐标系下验证命中（与 CUI 平台后端把物理坐标除以缩放的契约一致），未做逐像素截图比对，也未覆盖各平台后端的物理→逻辑坐标转换本身（该转换在 CUI 平台层，由既有平台层测试/实机覆盖）；1.25/1.5 的亚像素取整未做像素级断言。
- 其余限制同前轮：图标为 SM 14pt、行头按钮高随行高约 16pt、仅顶层表格、数量框仅按钮路径触发、行/列头仅支持下方/右侧插入。

## 第一百零二轮：全部移动/复制图片时下载网络图片（TC-IMG-113）

### 实现

| 位置 | 内容 |
|---|---|
| `service/image.h/.c` | 新增 `yamd_image_fetch_bytes(url, fetch, user, &data, &len)`：先清空输出并以 `image_is_remote` 拒绝非 http(s)（不调用下载器）；有注入 `fetch` 则调用，否则走内置 WinHTTP 抓取器（3s 连接/接收超时、仅接受 HTTP 200、响应体完整读入内存）。返回字节不经过 PNG 变体改写，供调用方自行嗅探格式。 |
| `service/image_manage.h/.c` | `yamd_image_reloc_report` 新增 `downloaded`（成功写入目标目录的远程图片数）与 `failed`（抓取失败或响应不是图片的 URL 数）；新增 `yamd_image_relocate_all_ex(..., fetch, fetch_user, ...)` 支持注入下载器，原 `yamd_image_relocate_all` 作为 `fetch=NULL` 包装。本地图片仍先去重并按原逻辑复制/移动；仅当 `settings->remote_images` 开启时收集唯一远程 URL（按完整 URL 字符串相等去重）。每个 URL 只抓取一次：失败或 `yamd_image_format_ext` 不认识字节（非图片）则 `failed++` 并跳过，不中断其余下载与本地操作；成功则从 URL 路径最后一段（去 `?`/`#` 查询与片段、百分号解码、去掉原扩展名、非字母数字/`-`/`_` 折叠为 `_`，空名退化 `image`）生成基名，扩展名取嗅探结果，目标目录同名时尝试 `-1`、`-2`… 避让，写入后 `state=5`、`downloaded++`。最后在与本地文件同一单事务中从后往前改写 Markdown 图片与 `<img>` 目标；本地 `move` 删除源文件的语义不适用于远程下载（只写入目标目录）。 |
| `shell/app.c` | 全部复制/移动结果消息把 `rep.downloaded` 计入图片总数（`Copied/Moved N images`），`rep.failed > 0` 追加 `(remote downloads failed)`；全部失败且无改写时显示 `Some remote images could not be downloaded`；成功条件包含 `rep.downloaded > 0`。 |
| `tests/suite_imgm6.c` | 既有 TC-IMG-108 显式设 `settings.remote_images = 0` 保持本地语义；新增 TC-IMG-113（**44 断言**）：① 注入下载器，两个引用指向同一远程 URL 只抓取一次（`calls=4`：两个成功、一个 404 失败、一个文本非图片），响应为 GIF 字节时扩展名嗅探为 `.gif`，目标已有 `remote.png` 时另存 `remote-1.png` 且原文件保持 `keep`，坏 URL 与非图片保留原引用，`downloaded=2`/`failed=2`/`copied=1`/`rewritten=4`，单步撤销恢复源码；② `remote_images=0` 时下载器零调用、远程引用原样保留、本地图片仍复制并可撤销；③ 仅含远程图片的文档在移动模式下下载到目标目录并改写为相对路径，撤销恢复；④ `yamd_image_fetch_bytes` 对 `file://` 输入返回失败、不调用下载器并清空输出缓冲区。 |
| `tools/mutate/mutate80.py`（新增） | **17 条变异**：关闭远程收集、URL 不去重、远程误当本地、basename 保留查询串/原扩展名、扩展名硬编码 `.png`、单次失败终止后续、失败未计数、非图片计入已下载、重名从 `-2` 开始、覆盖已有文件、移动模式不下载、状态未标为已下载、下载数不计、远程不改写、非 http(s) 未拒绝、失败时未清空输出；全部由 TC-IMG-113 断言捕获。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-IMG-113（新增） | 44 | 远程去重单次抓取、按字节嗅探扩展名、URL 命名与重名后缀、失败/非图片跳过计数、`remote_images` 关闭不抓取、移动下载与单步撤销、非 http(s) 拒绝。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **274 例 / 19777 断言**（`YAMD_TEST_TIMING=0`，0 失败；TC-IMG-113 44 断言）。
- Clang `-Werror` 全量 **274 例 / 19777 断言** 0 失败；ASan 全量 **274 例 / 19777 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate80.py` **17/17 条全部由断言捕获**（0 green）；既有 `mutate74`–`mutate79` 未涉及本轮改动，保持上次全红结果。

### 已知限制（更新后）

- **仅在“Copy all / Move all images”路径下载**：单张插入（本地上传/剪贴板）、单图上传与重命名引用更新不抓取远程图片；下载同步发生在 UI 命令处理中（内置 WinHTTP 每地址连接/接收各约 3s 超时），URL 多时界面会停顿，未接入后台任务队列/进度与取消。
- **去重与命名**：只按完整 URL 字符串精确去重（同一资源不同查询串算两个）；文件名只取路径末段，不含主机名，不同主机相同末段会走 `-N` 后缀；百分号解码后非法字符折叠为 `_`，无扩展名/空名退化 `image`；响应体一次性读入内存，无大小上限。
- **错误与回滚**：下载失败或非图片仅计入 `failed` 并保留原远程引用，不报错；若中途写文件失败（磁盘满/无权限），文档事务不提交但此前已下载写入的文件留在目标目录不回滚（与既有本地复制中途失败相同）。
- **开关语义**：`remote_images` 关闭时完全不发网络请求，远程引用保持不变（不当作缺失跳过）；“全部移动/复制”不修改缓存目录，也不把缓存里的旧图当作已下载文件复用。

## 第一百零三轮：图片置入废纸篓与撤销时的引用更新（TC-IMG-114）

### 实现

| 位置 | 内容 |
|---|---|
| `shell/app.c` | 文件树 `YAMD_FSOP_TRASH` 成功把文件移入废纸篓后，立即调用 `yamd_app_update_image_refs(app, path, out)`：所有打开标签页（活动文档与后台 `tabs[i].doc`）中指向被移走文件的 Markdown 行内图片与 `<img src>` 改写到废纸篓中的新路径，保持原相对/`./` 前缀风格与其余属性，每个文档一个撤销事务；`yamd_app_fs_undo` 恢复废纸篓文件后反向调用 `yamd_app_update_image_refs(app, to, from)` 把引用改回原路径。复用现有引用收集/路径生成器，无需新增服务接口。 |
| `tests/suite_imgm6.c` | 新增 TC-IMG-114（**26 断言**）：两个标签页同时打开并含同一图片引用（活动页 `![d]`，后台页 `![a]`、`![b](./...)`、整块 `<img src>` 与一个无关图片 `![z](assets/other.png)`）；置入废纸篓后断言文件移入 `<doc>/trash/`、消息 `Moved to Trash`、活动页与后台页引用均改为 `trash/pic.png`（`./` 风格保留），无关图片引用不变；活动页单独撤销恢复源码后重置；文件操作撤销后废纸篓文件移回原路径、两个标签页引用全部恢复，且 `other.png` 始终保持不动。 |
| `tools/mutate/mutate81.py`（新增） | **6 条变异**：置入废纸篓不更新引用、撤销置入废纸篓不更新引用、改写时不核对旧路径（把无关引用也改写）、丢失 `./` 前缀、强制绝对路径、只改写活动标签页跳过后台文档；全部由 TC-IMG-114 断言捕获。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-IMG-114（新增） | 26 | 置入废纸篓与撤销时活动/后台标签页 Markdown 与 `<img src>` 引用更新、路径风格保留、无关图片引用不受影响、撤销恢复。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **275 例 / 19803 断言**（`YAMD_TEST_TIMING=0`，0 失败；TC-IMG-114 26 断言）。
- Clang `-Werror` 全量 **275 例 / 19803 断言** 0 失败；ASan 全量 **275 例 / 19803 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate81.py` **6/6 条全部由断言捕获**（0 green）；既有 `mutate74`–`mutate80` 未涉及本轮改动锚点，保持上次全红结果。

### 已知限制（更新后）

- **引用改写到废纸篓路径而非删除引用**：置入废纸篓后文档图片仍指向 `<配置目录>/trash/<name>` 的相对或绝对路径，图片继续可显示；不自动从源文档移除 Markdown 图片语法，也不区分“用户想保留引用”与“用户想清理引用”，未提供独立“删除图片并移除引用”命令。只有原引用指向被移走文件时才改写，同目录其他图片与远程引用不变。
- **仅覆盖应用内“移到废纸篓”**：通过外部文件管理器删除/移动、或未来若新增的文件树“移动”入口尚未挂钩；删除已打开文档本身、清理废纸篓目录或跨卷移动不在本轮范围。
- **撤销语义**：撤销文件操作会恢复文件并反向改回引用，但两次改写各自是独立撤销事务；文档撤销只改文字不移回文件（与既有重命名行为一致）。若废纸篓目标路径与原文档目录跨盘符，相对路径回退为规范化绝对路径。

## 第一百零四轮：偏好设置图片页（TC-IMG-115）

### 实现

| 位置 | 内容 |
|---|---|
| `core/cmd.h/.c`、`shell/shell.c` | 新增命令 `YAMD_CMD_PREFERENCES`（File 菜单 `Preferences...`，快捷键 `Ctrl+,`，在快捷键表中绑定，不属修改类命令因此只读可用）。`shell.h` 新增 `preferences_*` 工作字段与 `preferences_save_pending` / `preferences_refocus`。新增模态 `build_preferences_dialog`（标题 `Preferences`，内部 id 域 `preferences`）：单页标签 `Image`（`tabs`），控件依次为 `Remote images` 开关、`insert-rule` 保存规则下拉（与 Image Operations 共用 Keep/Copy/Upload 语义）、`image-folder` 输入、`Relative paths` 与 `./ prefix` 复选框、`upload-tool` 预设下拉（选预设填入默认命令）、`upload-command` 输入（iPic 预设禁用）及底部 `Close` / `Save`。打开时由 app 从 `yamd_settings` 预填工作字段；Close 与 Esc 丢弃修改并关闭；Save 置 `preferences_save_pending` 后关闭；关闭后下一帧请求把组件焦点还给编辑画布，避免快捷键失效。 |
| `shell/app.c` | `YAMD_CMD_PREFERENCES` 拒绝在其他模态打开时进入，预填工作字段并打开面板。新增 `app_preferences_apply`：校验规则、目录（去首尾空白、拒绝控制换行、空值合法）与上传命令（复用 `app_upload_settings_store` 的校验/命令变更重置 `image_upload_confirmed`）；更新 `remote_images`、`image_insert_rule`、`image_folder`、`image_path_relative`、`image_path_dot_prefix`、上传预设与命令；应用远程图片开关到视图并写入 `config.jsonc`，消息 `Preferences saved`。其他打开对话框/图像上传/表格等命令的模态守卫加入 `preferences_open`。 |
| `tests/suite_imgm6.c` | 新增辅助 `imgm6_pref_rect_xor`/`imgm6_pref_click_xor`/`imgm6_pref_replace`（外层对话框 id 哈希、内层 `preferences`、开关/复选框 id 盐值）与 TC-IMG-115（**102 断言**）：初始 `yamd_settings` 设非默认值后打开面板断言全部字段预填与控件矩形存在；修改开关/规则/目录/路径风格/上传工具（预设自动填命令）与命令后 Close 丢弃，断言内存设置与磁盘 `config.jsonc` 不变；重新打开断言回到已保存值，再修改并 Save，断言消息、内存与磁盘字段、上传命令变更重置确认、远程开关写回；Esc 丢弃修改；Ctrl+, 经真实快捷键返回 `YAMD_CMD_PREFERENCES` 并打开；只读文档仍可打开/关闭。 |
| `tools/mutate/mutate82.py`（新增） | **14 条变异**：打开时忽略远程/规则/目录/命令、选预设不填默认命令、Close/Esc 误保存、Save 反转远程/忽略规则/目录/相对路径/`./` 前缀、保留旧上传确认、跳过写盘；全部由 TC-IMG-115 断言捕获。 |
| `tests/suite_wys.c` | TC-WYS-017 的命令遍历计数 40 → 41，并对 `YAMD_CMD_PREFERENCES` 直接命令断言打开 `preferences_open`。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-IMG-115（新增） | 102 | 图片页预填、控件几何、Close/Esc 丢弃、Save 校验与持久化、上传预设联动命令、上传确认重置、只读可用与 Ctrl+, 快捷键。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **276 例 / 19936 断言**（`YAMD_TEST_TIMING=0`，0 失败；TC-IMG-115 102 断言）。
- Clang `-Werror` 全量 **276 例 / 19936 断言** 0 失败；ASan 全量 **276 例 / 19936 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate82.py` **14/14 条全部由断言捕获**（0 green）；既有 `mutate74`–`mutate81` 未涉及本轮改动，保持上次全红结果。

### 已知限制（更新后）

- **只新增了 Image 页**：Preferences 对话框目前只有一个 `Image` 标签页（通用/外观/编辑器/Markdown/文件/导出/拼写等其余分区归后续偏好设置工作）；没有文档级图片规则/路径覆盖，仍为全局 `yamd_settings`。
- **路径与命令保存语义**：图片目录按输入去首尾空白写入 `config.jsonc`，相对路径在下次加载时会按配置目录展开（与既有 `yamd_settings_load` 行为一致），对话框不显示解析后的绝对目录；上传命令变更才重置首次确认，未提供“测试上传”按钮（仍在 Image Operations → Upload settings...）；iPic 预设下命令框禁用且保存时清空命令。
- **Esc 与溢出**：按下 Esc 时关闭面板并丢弃未保存字段且不处理其他对话框的取消；面板内字段较多时依赖 CUI 对话框布局，本机测试只验证 900×700 默认缩放下的控件矩形，未做小窗口滚动/高 DPI 视觉快照验收。

## 第一百零五轮：文档级图片设置覆盖（TC-IMG-116）

### 实现

| 位置 | 内容 |
|---|---|
| `service/image_manage.h/.c` | 新增 `yamd_image_doc_settings_read`：解析文档开头闭合 YAML Front Matter 的 `yamd-image-rule`（keep/copy/upload）、`typora-copy-images-to`（空值/引号 `""` 合法，表示覆盖为默认 `<doc>/assets`）、`yamd-image-relative-path`、`yamd-image-dot-prefix`（true/false/yes/no/on/off/1/0）；非法值忽略、缺键继承。新增 `yamd_image_effective_settings` 把全局 `yamd_settings` 与文档覆盖合并。新增 `yamd_image_set_doc_settings`：单事务写入/更新/删除带标志的覆盖键，保留 `title` 等其他 Front Matter 行；清空最后键且无其他内容时整块移除（含其后一个空行）；空文件夹写 `typora-copy-images-to: ""`；返回 1 变更 / 0 相同 / -1 非法或失败。 |
| `shell/app.c` | 新增 `app_image_settings_for_doc` 取得当前文档有效设置，插入文件/剪贴板字节、`app_insert_prepared` 规则判断、上传后替换插入路径、全部移动/复制目标目录与重定位、Image Operations 面板初始规则/目录均改用有效设置（上传命令/预设与确认仍是全局）。Preferences 打开时区分全局副本与文档副本：有覆盖则默认进入 This document 范围；`app_preferences_apply_doc` 校验规则/目录并写文档覆盖（不动全局配置）；`app_preferences_clear_doc` 清除覆盖；只读拒绝文档范围保存；消息区分 `Document image settings saved/unchanged` 与 `Document image overrides cleared`。 |
| `shell/shell.h/.c` | Preferences Image 页新增 `Apply to` 下拉 `scope`（Global defaults / This document）与两个范围的独立工作字段。切换范围时保存离开范围的当前字段并载入目标范围字段；本文档范围显示 `Clear document overrides` 按钮，禁用仅全局的 Remote images / upload tool / upload command 控件，只读文档在本文档范围禁用规则/目录/路径/前缀与 Save/Clear。保存时按 scope 路由到 app 的全局或文档应用路径，清空按钮置 `preferences_clear_pending`；关闭仍归还编辑画布焦点。 |
| `tests/suite_imgm6.c` | 新增 TC-IMG-116（**116 断言**）：服务侧解析全部四键（含引号、空文件夹、非法 rule/bool 忽略）、有效设置合并四项、空文档写入精确文本、重复保存返回 0、撤销、空文件夹引号往返与清除移除块；应用侧全局 KEEP/globalpics/无 `./`，打开 Preferences 断言默认 Global 与清空按钮隐藏；切到 This document 断言字段以全局起步、全局控件禁用（点击 Remote images 无效）、改规则 COPY/文档目录/开 `./` 并保存，断言 Front Matter 精确保留 `title` 且插入四键正确、全局内存与 `config.jsonc` 不变、单步撤销/重做；带覆盖插入 `a.png` 断言复制到 `docpics`（不在 globalpics）且链接 `./docpics/a.png`；重新打开默认 This document、切 Global/回本文档验证两范围字段独立保留；`Clear document overrides` 断言四键消失、`title`/正文/已插入图片保留、单步撤销恢复、再撤销/重做后前缀精确；清理后插入 `b.png` 走全局 KEEP 不复制并链接 `src/b.png`；只读文档在本文档范围点击 Save 无效且文档不变。 |
| `tools/mutate/mutate83.py`（新增） | **19 条变异**：有效合并忽略 rule/folder/relative/dot、keep 解析为 copy、非法 rule 被接受、空文件夹被忽略、保留其他键条件反转、空文件夹不加引号、写入漏 folder 键、清除留空块、打开忽略文档 scope/规则、范围切换载入全局规则、文档保存路由到全局、文档应用忽略 rule/folder/dot、插入忽略有效设置；全部由 TC-IMG-116 断言捕获。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-IMG-116（新增） | 116 | Front Matter 图片覆盖解析/生效/写入/清除与保留其他键；Preferences 范围切换、字段隔离、只读禁用；插入按有效设置走目录/规则/`./` 前缀；单步撤销。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **277 例 / 20052 断言**（`YAMD_TEST_TIMING=0`，0 失败；TC-IMG-116 116 断言）。
- Clang `-Werror` 全量 **277 例 / 20052 断言** 0 失败；ASan 全量 **277 例 / 20052 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate83.py` **19/19 条全部由断言捕获**（0 green）；既有 `mutate74`–`mutate82` 未涉及本轮改动，保持上次全红结果。

### 已知限制（更新后）

- **覆盖键与作用范围**：文档级覆盖只包含插入规则、图片目录、相对路径与 `./` 前缀，不含远程图片开关、上传工具/命令或缓存目录；仅读取文档开头闭合的简单行式 Front Matter（无 BOM/多行折叠 YAML/行尾注释剥离）；同一键重复出现时最后一个生效。插入/剪贴板/上传后替换/全部移动复制与 Image Operations 面板初始值使用有效设置，Image Operations 面板的规则下拉与 Preferences Global 范围仍写全局配置。
- **Front Matter 写入格式**：目录值按去空白后的原文写入（不自动加引号/转义内部引号或 `#`），写入后可能被严格的 YAML 解析器按注释/转义解释；空目录写 `""`。清除覆盖在仍有其他 Front Matter 行时保留块；所有键清空且无其他行时整块及后随一个空行移除。
- **Preferences 范围**：其余偏好分区（外观/编辑器/Markdown/文件/导出/拼写）仍未实现，Preferences 仍只有 Image 页；本文档范围只改当前活动文档，不改未打开文档或全局默认；只读文档只能查看/编辑 Global defaults，不能保存本文档覆盖。

## 第一百零六轮：偏好设置其余分区（TC-PREF-001/002/003）

### 实现

| 位置 | 内容 |
|---|---|
| `service/settings.h/.c` | 新增设置字段与默认值：`restore_session`（默认 true）、`dark_mode`（false）、`font_size`（10–32，默认 16）、`show_status_bar`（true）、`default_eol`（`lf`/`crlf`/`cr`，默认 `lf`）、`code_highlight`（true）、`markdown_strict`（false）；JSONC 读写这些键，越界字号/未知换行名忽略并保留默认值，`save` 写出全部键。 |
| `shell/doc_view.h/.c` | 新增 `yamd_doc_view_set_font_size`（改字号并丢弃高度索引触发重排）、`yamd_doc_view_set_code_highlight`（清语法缓存并重排）、`yamd_doc_view_set_markdown_strict`（置 `md_strict`、丢弃解析身份/保留源码并清缓存，`doc_view_parse` 将 `options.strict` 传入 Markdown 解析器）；`yamd_doc_view` 新增 `md_strict`。 |
| `shell/shell.h/.c` | `yamd_pref_page` 枚举 8 页；Preferences 对话框按标签页分派：General（恢复上次会话开关）、Appearance（Dark mode、Body font size 数字框、Show status bar）、Editor（默认换行下拉 LF/CRLF/CR）、Markdown（Highlight code blocks、Strict mode）、Files（Autosave interval 数字框 0–86400s）、Image（原图片页）、Export/Spelling（未实现说明）；`preferences_save_page` 记录保存时页面；`shell.show_status_bar` 控制状态栏构建，`status_bar_built` 供诊断。 |
| `shell/app.c` | 新增 `app_apply_display_settings`（主题/字号/状态栏/代码高亮/严格模式）与 `app_apply_new_doc_eol`；启动加载配置后应用显示设置；新文档（无路径启动、`--new`、`--new-window` 无文件、缺失路径新建、新建标签页）按 `default_eol` 设置换行；`restore_session` 关闭时跳过会话恢复；`app_preferences_apply` 改读 shell 全部工作字段，统一校验字号/换行/自动保存间隔/目录/命令，先写候选设置再提交并应用（自动保存间隔变化重置计时器）；Image 页文档范围保存也先保存全局页；`YAMD_CMD_TOGGLE_DARK` 写 `dark_mode` 并落盘。 |
| `tests/suite_settings.c` | 新增 TC-PREF-001（**40 断言**：新字段默认值、JSONC 读写往返、`cr`/`lf`/`crlf`、越界字号与未知换行名回退默认）；TC-PREF-002（**37 断言**：启动应用主题/字号/状态栏隐藏/代码高亮/严格模式/CRLF 新文档、Enter 按 CRLF 插入、`restore_session` 关闭跳过会话与开启恢复）；TC-PREF-003（**142 断言**：8 页控件存在、仅改字号触发重排高度增加、Close/Esc 丢弃、Save 持久化全部字段并实时生效、自动保存计时器重新武装、深色菜单切换落盘、严格模式关闭后同字节重解析恢复 Front Matter、`set_source` 视图切严格模式重解析、越界字号/自动保存间隔被 app 拒绝）；TC-IMG-115/116 在打开对话框后选择 Image 页。 |
| `tools/mutate/mutate84.py`（新增） | **36 条变异**：新默认值、加载/保存各字段与越界回退、视图三 setter（重排/高亮/严格重解析与丢源码）、启动应用、会话恢复开关、新文档换行、Preferences 各字段保存/校验、自动保存计时器、深色菜单持久化、文档范围全局路由、状态栏显隐、各页控件接线；全部由 TC-PREF-001/002/003 或 TC-IMG-116 断言捕获。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-PREF-001（新增） | 40 | 新设置默认值、JSONC 读写、非法字号/换行名回退。 |
| TC-PREF-002（新增） | 37 | 启动应用显示/编辑器设置、状态栏隐藏、新文档换行与 Enter、会话恢复开关。 |
| TC-PREF-003（新增） | 142 | 8 页控件、字号重排、Close/Esc 丢弃、Save 校验与持久化、实时效果、自动保存计时器、深色切换落盘、严格模式重解析、非法值拒绝。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **280 例 / 20272 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `-Werror` 全量 **280 例 / 20272 断言** 0 失败；ASan 全量 **280 例 / 20272 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate84.py` **36/36 条全部由断言捕获**（0 green）；既有 `mutate74`–`mutate83` 未涉及本轮改动，保持上次全红结果。

### 已知限制（更新后）

- **Export 与 Spelling 页只是占位说明**：导出（M9）与拼写检查尚未实现，两个标签页显示“尚未提供”的说明文字，没有可保存的设置；没有导出目录/格式、词典/语言开关。
- **字号只作用于阅读视图**：`font_size` 改变渲染视图的排版字号，源码视图仍使用编辑器默认字号；字号为整数 10–32 磅，不随主题缩放；只改当前窗口，不重排其他已打开窗口（单窗口模型）。
- **严格模式范围**：`markdown_strict` 只影响阅读视图的 Markdown 解析（GFM-only，关闭 Typora 扩展）；源码视图与图片 Front Matter 读取等辅助解析仍按原逻辑；切换严格模式会整篇重解析并丢弃代码高亮缓存。
- **自动保存间隔**：单位秒、范围 0–86400；改变后重置计时器，使新间隔立即重新计时，但不会立刻触发一次保存；恢复快照与 10 秒节奏不受影响。
- **深色模式**：仅一个 `dark_mode` 开关，没有独立的浅色/深色主题选择或跟随系统；`View > Dark mode` 菜单与偏好设置共享同一开关并写配置。
- **会话恢复开关**：关闭只跳过启动时的会话标签恢复（窗口几何/侧边栏也不再从会话恢复）；关闭状态下正常退出仍会用当前标签覆盖 session 文件；未保存草稿的恢复快照不受影响。
- **状态栏与界面**：状态栏显隐立即生效；其余通用页（界面语言、更新检查）、编辑器页（自动配对、复制内容、打字机模式）等 M10 偏好项未实现。

## 第一百零七轮：代码块行号/换行、默认语言、Ctrl+Shift+K 与语言补全（TC-CODE-010/011/012）

### 实现

| 位置 | 内容 |
|---|---|
| `service/settings.h/.c` | 新增 `code_line_numbers`（默认 true）、`code_wrap`（默认 false）、`code_default_language`、`code_last_language`（64 字节，去首尾空白、拒绝控制字符/反引号）；JSONC 读写，非法语言值忽略保留默认；导出 `yamd_settings_clean_language` 供偏好与应用共用。 |
| `core/layout.h/.c` | `yamd_layout_options` 新增 `code_line_numbers`（默认 1）与 `code_wrap`（默认 0）。`lay_code_block` 按选项隐藏行号槽（无槽时 `code_x = LAY_CODE_INSET`）或把超宽代码行按可用列宽在字素边界拆成多条视觉行（续行不重复编号、每行保留正确源码偏移）；`lay_code_row` 将整行语法 span 按视觉段切片，`lay_code_wrap_end` 以等宽字宽累计断行；默认行为与 TC-LAY-006 一致。 |
| `shell/doc_view.h/.c` | 新增 `yamd_doc_view_set_code_line_numbers` 与 `set_code_wrap`：更新布局选项并丢弃高度索引触发重排。 |
| `core/edit_rules.h/.c` | 新增 `yamd_edit_insert_code_block(doc, language)`：空白文档/空白段落替换、其他块后空行分隔、围栏块内拒绝嵌套、语言 token 去空白并拒绝控制字符/反引号/过长，光标落在空内容行，单步撤销。`yamd_edit_set_code_language` 改写围栏信息串后按替换区间映射回原光标/锚点，编辑语言字段不会把光标拉出代码块。 |
| `core/cmd.h/.c`、`shell/shell.c` | 新增 `YAMD_CMD_CODE_BLOCK`（Format 菜单 `Code Block`，快捷键 `Ctrl+Shift+K`，属修改类命令只读禁用）。`shell.c` 语言补全：`code_suggestions_for` 对已知语言名/别名做 ASCII 大小写不敏感前缀匹配（排除精确匹配）；聚焦语言输入框时在下方浮层列出（最多 8 项），点击写入语言并记录上次语言；选完后抑制列表直到再次聚焦语言输入框；编辑导致索引失效的那一帧沿用上一帧代码块几何，避免控件与输入焦点闪断。`shell.h` 新增补全状态与上次代码块几何字段。 |
| `shell/app.c` | `app_apply_display_settings` 同时应用行号/换行开关；`YAMD_CMD_CODE_BLOCK` 使用 `code_default_language`，为空时回退 `code_last_language`，失败提示；语言字段修改成功且非空时记录 `code_last_language` 并写入 config.jsonc；Preferences 打开预填、`app_preferences_apply` 校验默认语言并保存行号/换行/默认语言；Markdown 偏好页新增 `Code line numbers`、`Wrap code blocks` 开关与 `Default code language` 输入框。 |
| `tests/suite_code.c`、`tests/suite_settings.c`、`tests/suite_wys.c` | 新增 TC-CODE-010（**50 断言**：核心插入规则/空白与段落/围栏拒绝/语言校验/空白文档替换、设置默认与往返、命令默认语言与上次语言、Ctrl+Shift+K 快捷键、只读拒绝）；TC-CODE-011（**31 断言**：聚焦输入框显示前缀补全、排除精确匹配、不区分大小写、点击应用 python 并记录/持久化上次语言、撤销回前缀编辑、未匹配/清空隐藏、编辑字段保持光标）；TC-CODE-012（**67 断言**：行号关闭无槽位与 8pt 起始、换行按列宽 6/8 字符分行且仅首行编号、语法 span 跨行切片与源码偏移连续、窗口加载配置并实时 setter 重建索引）；TC-PREF-001 扩至 59 断言、TC-PREF-003 扩至 166 断言（新字段读写/非法语言回退、Markdown 页控件与保存/校验）；TC-WYS-017 命令计数 42。 |
| `tools/mutate/mutate85.py`（新增） | **44 条变异**：布局行号/换行选项、槽位/续行编号/语法 span 切片/断行宽度/源码偏移；设置默认/加载/保存/语言清洗；视图 setter 失效；插入代码块（嵌套/光标/反引号/空白文档）与语言编辑光标保持；命令只读判定/快捷键/默认与上次语言/上次语言记录与落盘；启动应用行号换行；偏好保存与校验/控件接线；补全精确匹配/大小写/点击值/抑制/未聚焦显示；全部由 TC-CODE-010/011/012、TC-PREF-001/003 断言捕获。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-CODE-010（新增） | 50 | Ctrl+Shift+K 插入空代码块、默认/上次语言、快捷键、只读与配置往返。 |
| TC-CODE-011（新增） | 31 | 语言补全前缀匹配、点击应用、上次语言持久化、隐藏条件与光标保持。 |
| TC-CODE-012（新增） | 67 | 代码块行号/自动换行布局、语法切片、配置加载与实时 setter 重排。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **283 例 / 20494 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `-Werror` 全量 **283 例 / 20494 断言** 0 失败；ASan 全量 **283 例 / 20494 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate85.py` **44/44 条全部由断言捕获**（0 green）；既有 `mutate74`–`mutate84` 未涉及本轮改动，保持上次全红结果。

### 已知限制（更新后）

- **自动换行与行号**：换行按等宽字宽在字素簇边界拆行，续行不重复行号且不缩进到原行首；超宽单字素仍会超出列宽；不保留源码前导空格的可视缩进；行号/换行只作用于阅读视图代码块，源码视图仍为普通文本；偏好变更即时重排但未测超大文档重排性能。
- **默认/上次语言**：上次语言在通过代码块语言输入框/补全成功改写且非空时记录并写 config.jsonc，撤销语言编辑不会回退上次语言；默认语言只校验去空白后的单个 token（不含空格分隔的多词 info 串）；不自动纠正拼写或未知语言名。
- **Ctrl+Shift+K**：在空白文档或空白段落替换、其他块后追加空行分隔；光标在已有围栏代码块内时拒绝（不嵌套）；仅顶层块定位，不处理选区替换；不插入代码模板。
- **语言补全**：只列内置语言规范名与别名（最多 8 项，按别名表顺序），不包含用户自定义语法；仅聚焦语言输入框且非只读时出现；大小写不敏感前缀匹配，精确输入不列自身；选完后抑制直到再次聚焦语言输入框；无键盘上下选择（需点击）。
- **偏好页**：行号/换行/默认语言在 Markdown 页；`Copy` 按钮仍无显隐偏好；更深词法（嵌套注释、模板插值、HTML 内嵌 JS/CSS）与主题文件自定义代码颜色仍未做。

## 第一百零八轮：更深词法高亮与主题文件代码配色（TC-CODE-013/014）

### 实现

| 位置 | 内容 |
|---|---|
| `core/syntax.h/.c` | 状态新增 `embed`（1 script / 2 style）、`tag_embed`、`template_depth` 与 4 层嵌套模板栈；`block_comment` 改为嵌套深度。`SYN_F_NESTED_COMMENT`：块注释按开始/结束标记配对计数（rust/swift/kotlin/scala/haskell/ocaml/fsharp/nim/scheme；同时把 scheme 原先反置的 `|#`/`#|` 修正为 `#|`/`|#`），用户语法 `flags: nested_comment`。`SYN_F_TEMPLATE`：反引号模板字符串内 `${` 切入代码扫描、`}` 按花括号深度配平后回到模板文本，支持跨行、反斜杠转义、嵌套模板（栈）；状态比较包含嵌套栈；javascript/typescript/vue/svelte 启用，Go 原始字符串不插值，用户语法 `flags: template`。HTML：`<script>`/`<style>` 开始标签（含属性、跨行 `>`、自闭合不进入）后分别用 javascript/css 定义扫描正文直到大小写不敏感的 `</script`/`</style`（允许标签后空白/`>`），行内闭合后恢复标记扫描，正文内注释/模板状态跨行延续。 |
| `service/theme.h/.c`（新增） | 主题文件 CSS 子集解析器：注释、规则、选择器列表、`:root` 自定义属性、`var(--x[, fallback])`（含嵌套回退与 `!important` 剥离）、`#rgb/#rgba/#rrggbb/#rrggbbaa`、`rgb()/rgba()`（整数/百分比/alpha）、`hsl()/hsla()`、CSS 命名颜色表；选择器取最后一个复合选择器（去伪类），映射 `.cm-keyword`/`.cm-comment`/`.cm-string[-2]`/`.cm-number`/`.cm-atom`/`.cm-literal`/`.cm-bool`/`.cm-type`/`.cm-def`/`.cm-builtin` 及 `.code-*` 到代码令牌，`.md-fences`/`.CodeMirror`/`.code-block` 的 `color`/`background`/`background-color` 到代码文字与代码块背景；未知选择器/声明/颜色忽略，`@media`/`@import` 等 at-rule 整块跳过。`yamd_theme_load_cascade` 按 `<name>.css` → `base.user.css` → `<name>.user.css` 顺序叠加（默认浅色 `github`/深色 `night`，拒绝含 `/`、`\`、`:`、`..` 的主题名）；`yamd_theme_dir_from_config` 从 `config.jsonc` 派生 `<配置目录>/themes`。 |
| `shell/doc_view.h/.c` | 视图新增 `theme_dir`、`theme_name`、`theme_dirty`：`set_theme` 在主题种类相同且未标脏时直接返回（shell 每帧调用不重复读文件），否则 `yamd_theme_init` 后按级联加载；新增 `yamd_doc_view_set_theme_files` 设置路径并立即重载。 |
| `shell/app.c` | `app_apply_display_settings` 从 `settings_path` 派生 `themes/` 目录并传给视图（主题名传 NULL，按 kind 选默认名），启动与偏好保存共用；深色切换时 shell 下一帧换 kind 触发级联重载，保存时 dirty 标志触发重载。 |
| `tests/suite_code.c` | 新增 TC-CODE-013（157 断言）：嵌套块注释（rust 一行/跨行/多层深度/内层关闭、C 不嵌套对照、8 种语言与 scheme 标记方向、`nested_comment` 语法）、模板插值（跨行、嵌套模板、对象花括号、转义 `\${`、Go 不插值、TypeScript、`template` 语法、增量会话嵌套栈提前停止）、HTML 内嵌 JS/CSS（跨行/行内/大小写/自闭合/属性标签跨行、正文注释与模板跨行、布局 run 着色）。TC-CODE-014（79 断言）：CSS 解析与颜色/变量/回退/hsl/rgba/命名色、非法值/未知选择器忽略、`@media` 跳过且其后规则仍生效、级联顺序与默认主题名、危险主题名与缺失文件、目录派生、应用启动着色与每帧保持、深色切换、偏好保存重载。 |
| `tools/mutate/mutate86.py`（新增） | **57 条变异**：嵌套注释各分支/深度保存/内层关闭/语法旗标/scheme 标记；模板旗标/入口/`${`/转义/外层引用/嵌套栈/花括号/闭合/跨度/栈比较；HTML script/style 判定、自闭合、闭合大小写、embed 清除/行尾误清除/定义错/未进入/跨行 tag_embed；主题默认名/hex/alpha/百分比/alpha/hsl/命名色/var/fallback/`!important`/`:root`/变量存取/选择器/关键字映射/背景/属性大小写/at-rule 跳过范围；级联顺序/主题名/派生目录；视图缓存/文件加载/级联；应用接线/主题名/目录派生。全部由 TC-CODE-013/014 断言捕获。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-CODE-013（新增） | 157 | 嵌套块注释（含用户语法 `nested_comment`）、JS/TS 模板插值（含用户语法 `template`）、HTML 内嵌 JS/CSS 与视图 run 着色。 |
| TC-CODE-014（新增） | 79 | 主题 CSS 子集解析、颜色格式/变量/选择器、级联顺序与默认主题名、应用启动/深色切换/偏好保存重载。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **285 例 / 20730 断言**（`YAMD_TEST_TIMING=0`，0 失败；TC-CODE-013 157 断言、TC-CODE-014 79 断言）。
- Clang `-Werror` 测试目标全量 **285 例 / 20730 断言** 0 失败；ASan 全量 **285 例 / 20730 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate86.py` **57/57 条断言捕获**（0 green）。

### 已知限制（更新后）

- **更深词法**：嵌套块注释仅对启用旗标的内置语言与用户语法生效（C/C++/Java/C# 等按规范不嵌套）；模板插值只覆盖反引号模板字符串（javascript/typescript/vue/svelte 与 `template` 语法），Python f-string、Ruby `#{}`、shell 展开仍按普通字符串；嵌套模板栈上限 4 层（更深的嵌套会提前恢复外层状态）；HTML 内嵌只识别 `<script>`（按 JavaScript）与 `<style>`（按 CSS），不区分 `type` 属性、不处理 `<template>`/内联事件属性，行内 `<script>` 结束标签按文本扫描（不感知 JS 字符串/注释，与浏览器 HTML 解析一致）。
- **主题文件范围**：本轮只解析代码配色相关声明（`.cm-*`/`.code-*`/`.md-fences` 等的 `color`/`background`），不是 docs/04 §4.10.3 的完整 CSS 子集（字体、盒模型、边框、分页、其余选择器与样式规则仍未实现，也没有主题兼容性报告）；`<theme>.css` 只按默认主题名 `github`/`night` 查找，尚未提供浅色/深色主题选择偏好（FR-UI-004 的其余部分待 M10）；变量按文档顺序解析（`:root` 需写在引用它的规则之前）；`var()` 解析深度上限 4；不支持渐变背景（按普通颜色解析失败忽略）。
- **重复解析与缓存**：`theme_dirty` 只在启动、偏好保存与主题种类变化时重载；直接用外部编辑器改主题文件不会热更新（下次保存偏好或切换深浅色时生效）。

## 第一百零九轮：解决更深词法与主题文件已知限制（TC-CODE-015、TC-CODE-014/TC-PREF 扩展）

### 实现

| 位置 | 内容 |
|---|---|
| `core/syntax.h/.c` | 状态新增 `fstring`（1/2 Python f-string 单/三引号、3 Ruby 插值字符串）、`quote_stack`/`fstring_stack`（插值栈上限 8）、`tag_attr_type`/`tag_mime`（HTML `type` 属性）。Python f-string：识别 `f`/`F`/`rf`/`fr` 前缀（前一字节非标识符字符），单/双/三引号，`{...}` 切入代码扫描（`{{`/`}}` 保持字符串文本），单引号行尾结束、三引号跨行延续；用户语法 `flags: fstring`。Ruby 双引号字符串 `#{...}` 切入代码扫描（单引号不插值），支持嵌套字符串（压栈恢复外层 `quote`/`fstring`）与跨行延续；用户语法 `flags: hash_interp`。HTML `script`/`style` 开始标签读取 `type` 属性值，按 MIME 判定（script 接受空/`text/javascript`/`application/javascript`/`text|application/ecmascript`/`module`，style 接受空/`text/css`，允许 `;charset=...`）；不支持的 MIME 进入纯文本内嵌模式（embed 3/4，只输出 TEXT 直到对应闭合标签），`tag_mime`/`tag_attr_type` 在 `>` 处复位不串标签。 |
| `service/theme.c` | 解析拆成两遍：`collect_only` 预扫全部 `:root` 变量（后定义覆盖先定义，与规则位置无关），应用遍只解析颜色/背景/边框声明；`var()` 深度上限 16（自引用循环最终解析失败而不崩溃）。渐变值（`linear-gradient`/`radial-gradient` 等含 `gradient` 的函数）取首个可解析颜色参数（支持方向参数、hex/rgb/hsl 带停靠点与命名色）。选择器扩展到文档颜色令牌：`body`/`#write`/`.markdown-body`（TEXT/BACKGROUND）、`h1`–`h6`（HEADING）、`a`（LINK）、`p`（TEXT）、`code`/`tt`（CODE_TEXT/INLINE_CODE_BACKGROUND）、`mark`/`.code-* mark`（HIGHLIGHT_BACKGROUND）、`th`（TABLE_HEAD_BACKGROUND/TABLE_BORDER）、`td`/`table`（TABLE_BORDER）、`blockquote`（TEXT_MUTED/QUOTE_BAR）、`hr`（RULE）、`::selection`（SELECTION_BACKGROUND）；新增 `border-color`/`border-left/top/right/bottom-color` 属性类。 |
| `service/settings.h/.c` | 新增 `light_theme`（默认 `github`）与 `dark_theme`（默认 `night`）；`yamd_settings_clean_theme_name` 去首尾空白、要求 1–63 字节、拒绝控制字符、`/ \ : < > " \| ? *` 与 `..`；JSONC 读取非法值忽略保留默认，保存写出两键。 |
| `shell/shell.h/.c` | Appearance 页新增 `Light theme`（`light-theme`）与 `Dark theme`（`dark-theme`）文本输入框及说明，工作字段 `preferences_light_theme`/`preferences_dark_theme`。 |
| `shell/doc_view.h/.c` | `set_theme_files(view, themes_dir, light_name, dark_name)` 保存两个主题名；`doc_view_theme_name_for` 按 kind 选择；`theme_stamp` 对三个级联文件（`<name>.css`、`base.user.css`、`<name>.user.css`）的 mtime 与 size 做哈希，`set_theme` 在 kind 相同且未标脏时只有 stamp 未变才跳过——外部修改主题文件在下一帧自动重载。 |
| `shell/app.c` | `app_apply_display_settings` 传递两个主题名；Preferences 打开预填两字段、Save 清洗校验（错误 `Invalid light theme name` / `Invalid dark theme name`）并写入设置；启动、保存与深浅色切换按所选主题名加载。 |
| `tests/suite_code.c`、`tests/suite_settings.c` | 新增 TC-CODE-015（**65 断言**）：Python f-string（前缀/插值/`{{` 转义/raw 前缀/三引号跨行/单引号状态复位/普通字符串对照）、Ruby `#{...}`（单引号不插值/嵌套字符串/跨行/行注释）、HTML `type` 属性（json 纯文本、module 与带 charset 的 JS、text/css 与 text/less、div 的 type 不泄漏）、6 层嵌套模板与用户语法 `fstring`/`hash_interp` 旗标。TC-CODE-014 扩至 **118 断言**：全部文档令牌选择器与计数 17、边框属性、渐变取首色、`::root` 变量后置与 3 条变量解析/循环变量、浅色/深色主题名启动与切换、外部编辑文件热重载。TC-PREF-001 扩至 87 断言（主题名默认/清洗/非法回退/往返），TC-PREF-003 扩至 185 断言（Appearance 主题名控件、Close 丢弃、Save 持久化、非法名拒绝）。 |
| `tools/mutate/mutate87.py`（新增） | **64 条变异**：f-string 旗标/前缀/raw/`{{`/三引号/闭合/插值深度、Ruby 旗标/插值/单引号/跨行/嵌套压栈、HTML type 检测/MIME 判定/纯文本模式/闭合名字/标志泄漏、插值栈上限；主题变量深度/两遍收集/变量存储、渐变识别与首色、全部选择器映射、边框属性；主题名默认/清洗/读写/应用接线/Preferences 控件/视图主题名与 stamp 热重载。全部由 TC-CODE-014/015、TC-PREF-001/003 断言捕获（0 green，无编译失败）。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-CODE-015（新增） | 65 | Python f-string、Ruby `#{...}` 插值、HTML script/style `type` MIME、6 层嵌套模板、两个用户语法旗标。 |
| TC-CODE-014（扩展） | 118 | 全部文档颜色令牌选择器/边框/渐变/变量两遍收集、浅色与深色主题名、外部修改热重载。 |
| TC-PREF-001 / 003（扩展） | 87 / 185 | `light_theme`/`dark_theme` 默认、清洗校验、JSONC 往返；Appearance 两个主题名输入、丢弃、保存与非法名拒绝。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **286 例 / 20886 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `-Werror` 测试目标全量 **286 例 / 20886 断言** 0 失败；ASan 全量 **286 例 / 20886 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate87.py` **64/64 条断言捕获**（0 green）。

### 已知限制（更新后）

- **更深词法**：f-string 格式说明符（`f"{x:>10}"`）中的说明文字仍按普通代码着色（只插值花括号内表达式）；Python 三引号 f-string 的单行转义/续行组合与嵌套 f-string 的栈深度上限 8 层共用；Ruby 仅双引号字符串与本引擎已有的嵌套字符串支持 `#{}`，`%` 字符串/heredoc 未做；HTML 只按 `type` 区分 JS/CSS/纯文本，仍不处理 `<template>` 内部脚本、内联事件属性、JSON-LD 等特殊语义，纯文本内嵌按 `</script`/`</style` 字节查找闭合。
- **主题文件**：仍是 CSS 子集，不是完整 CSS 引擎——只覆盖颜色/背景/边框颜色令牌，字体、字号/行高、盒模型、内外边距、圆角、分页、阴影与兼容性报告等版式规则未实现（M10 范围）；选择器仍是"最后一个复合选择器 + 简单类/标签/id"，不支持 `nth-child`、`:not()` 等组合；渐变仅取首色；`var()` 不支持运行时循环检测（靠 16 层深度上限安全失败）；主题热重载靠每帧对三个文件各做一次 `stat`，未做文件监控；`light_theme`/`dark_theme` 只是文件基名，跟随系统与主题下拉列表（FR-UI-004 其余部分）仍待 M10。

## 第一百一十轮：自定义键位（keybindings.jsonc、Shortcuts 偏好页与冲突检测，TC-CMD-003/004/005）

### 实现

| 位置 | 内容 |
|---|---|
| `core/cmd.h/.c` | 新增哨兵 `YAMD_CMD_COUNT`；新增 `yamd_cmd_name`/`yamd_cmd_from_name`：每个命令的稳定 kebab-case 名（`save`、`heading-1`、`toggle-dark`…），作为 `keybindings.jsonc` 的键，未知 id/名字返回 NULL / `YAMD_CMD_NONE`。 |
| `service/keymap.h/.c`（新增） | 自带修饰键与按键枚举（与 CUI 解耦）；`yamd_keymap` 保存每命令绑定 + `known`/`overridden` 标志；`yamd_keymap_init` 安装与 docs/03 §3.8.1/3.8.2 一致的默认表（37 个默认绑定，含平台差异：macOS Cmd+T / Cmd+Option+T / Cmd+Ctrl+I / Control+Shift+`），Redo 额外保留 Ctrl+Y 别名，用户改绑后别名失效；`yamd_keymap_parse_combo` 解析大小写不敏感修饰键（Ctrl/Primary/Cmd/Mod → Primary；Control 真实 Control；Alt/Option/Opt；Shift；Win/Super/Meta）与按键名、支持 `Ctrl + Shift + K` 空白、空串清除、无修饰键只允许 F1–F12、拒绝缺键/未知键/多键/键后修饰符；`yamd_keymap_format_combo` 输出 `Ctrl+Alt+Shift+K` 规范形式（空绑定输出空串）；`yamd_keymap_load_text` 解析 JSONC 对象（注释、尾逗号、字符串转义、null/`""` 清除、未知命令/非法组合/非字符串值忽略），失败原子回滚；`yamd_keymap_load_file` 缺失保持现状返回 1、坏文件返回 0；`yamd_keymap_save_file` 只写出 overridden 行（清除写成 `""`）、转义反斜杠/引号、临时文件+删除替换；`yamd_keymap_path_from_config` 派生同目录 `keybindings.jsonc`；`yamd_keymap_binding/is_known/set`、`command_hotkeys`（含别名）、`has_hotkey`、`lookup`（按命令 id 顺序，冲突取首个）、`conflict_partner`/`conflict_count`（互报对方）、`default_binding`。 |
| `shell/shell.h/.c` | 移除静态 `k_shortcuts` 表；新增 CUI 键/修饰键与 keymap 的双向转换（`PRIMARY`/`CTRL`/`ALT`/`SHIFT`/`SUPER` 平台映射）；`shell_wants_key` 用 `yamd_keymap_has_hotkey` 判断加速键并留给 CUI，`take_shortcut` 遍历命令绑定与别名用 `cui_shortcut` 匹配；菜单标签按活动绑定格式化（`cmd_shortcut_label/show`，`yamd_shell_set_keymap` 重算；未绑定命令不显示标签，无默认命令仍回退命令表标签）；Preferences 新增第 9 个标签页 `Shortcuts`：滚动区列出命令表全部命令，每行 `cui_shortcut_recorder`（id `shortcut-<name>`）录制/清除，实时更新 `preferences_keymap`，冲突行标注 `Conflicts with <label>` 并计数 `preferences_conflicts`。 |
| `shell/app.c` | `yamd_app_start_mode` 读取同目录 `keybindings.jsonc`（缺失/坏文件回退默认）并 `yamd_shell_set_keymap` 安装；`YAMD_CMD_PREFERENCES` 打开时复制当前 keymap 为工作副本；`app_preferences_apply` 保存设置后写 `keybindings.jsonc`（失败提示 `cannot write <path>` 并拒绝提交），再安装工作副本使改绑立即生效；Close/Esc 不触碰 live keymap。 |
| `tests/suite_settings.c` | 新增 TC-CMD-004（**366 断言**）：命令名全表唯一与往返、组合键解析/格式化（大小写/空白/标点/反斜杠/F 键/Control/Option/清除/非法输入/短缓冲）、默认表查询与别名、JSONC 覆盖（注释/尾逗号/null/空串/未知命令/非法组合/错误类型/无默认命令改绑）、冲突三命令互报与解析、坏文本与非法值、原子性、缺失/坏文件、保存只写覆盖行/清除/转义/回读、路径派生。TC-CMD-003（**100 断言**）：真实 app 加载 keybindings.jsonc 改绑与清除、旧键与新键真实加速键、Redo 别名失效、菜单标签刷新、Preferences Shortcuts 页控件与录制、Close/Esc 丢弃、冲突标注与解决、Save 持久化全部覆盖并立即生效、Backspace 清除、重开回填、坏文件回退默认。TC-CMD-005（**389 断言**）：全部默认键位格式/解析/查找往返、文档化具体默认（Save/Bold/New/Redo/Heading 6/Code Block/Table Delete Row/Table Move Row Down）、36+ 个默认绑定逐个经真实窗口加速键返回对应命令、无默认 F8/F9 不触发。 |
| `tools/mutate/mutate88.py`（新增） | **55 条变异**：命令名映射；默认表键位/修饰键/重复/查询；解析大小写/Option/裸键/空串/多键/键后修饰/Control 语义；格式化分隔符/Alt/空绑定/缓冲上限；加载 null 清除/命令名/未知值类型/尾随垃圾/逗号/缺失文件/坏文件；保存写默认/跳过清除/反斜杠转义/覆盖替换；路径派生；known/overridden 标志、Redo 别名、查找顺序、冲突自查/计数；shell 加速键匹配/修饰键转换/按键映射/标签显隐与刷新/捕获过滤；Shortcuts 页录制/id/截断/冲突标注/页面构建；app 启动加载/安装/打开副本/保存文件/即时应用。预期全部由 TC-CMD-003/004/005 断言捕获。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-CMD-003（新增） | 100 | 文件与偏好页改绑/清除、旧键失效、Save 持久化并立即生效、Close/Esc 丢弃、冲突标注与解决、坏文件回退默认。 |
| TC-CMD-004（新增） | 366 | keymap 解析/格式化/默认表/JSONC 原子加载/保存回读/冲突检测/路径派生。 |
| TC-CMD-005（新增） | 389 | 默认键位映射与文档化具体默认，全部默认组合经真实窗口加速键逐个触发。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **289 例 / 21741 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `-Werror` 测试目标全量 **289 例 / 21741 断言** 0 失败；ASan 全量 **289 例 / 21741 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate88.py` **55/55 条断言捕获**（0 green）。

### 已知限制

- **键位表达**：`+` 本身不能作为按键（组合键分隔符）；组合键解析与格式化以 `Ctrl` 表示平台主修饰键（macOS 上为 Cmd），真实 Control 用 `Control` 记法（`format_combo` 在 macOS 将 `YAMD_HOTKEY_MOD_CTRL` 输出为 `Control`）；不校验与 CUI 保留键（F10 菜单栏、Alt 助记键、Ctrl+W/Tab/PageUp/PageDown 标签栏）的冲突，绑定这些组合不会生效。
- **冲突策略**：重复组合保留两个绑定并在 Shortcuts 页互报，分发取命令 id 最小者；没有自动解绑或替换提示。
- **键位文件**：只写回被用户改过的行（`""` 表示清除），不保留用户手写的注释与排版；未知命令名/非法组合静默忽略不回显错误；`keybindings.jsonc` 与 `config.jsonc` 分开保存，不存在版本号/迁移。
- **Shortcuts 页**：滚动区固定 360 点高，命令按命令表顺序列出（非分类/搜索）；录制后立即写入工作副本，没有逐命令重置默认按钮；关闭对话框丢弃未保存录制依赖 app 通过 `preferences_keymap` 复制实现。
- **启动/热更新**：键位文件只在启动与 Preferences Save 读取，外部编辑不会热更新（下次启动生效）；`Preferences` 第 9 个标签页超出 FR-PREF-001 八个分区之外的独立入口（按 docs/03 §3.8.4 快捷键页）。

## 第一百一十一轮：自动配对（FR-WYS-017，TC-FIND-011）

### 实现

| 位置 | 内容 |
|---|---|
| `core/edit_rules.h/.c` | 新增 `yamd_edit_auto_pair(doc, text, len, brackets, markdown)`：仅处理 UTF-8 单字节输入；空光标下括号 `( [ {`（配 `) ] }`）及引号 `" '` 插入成对字符且光标落在中间，Markdown 符号 ``* ~ ` _`` 插入同字符双连；闭合符/对称符在下一字节为同一字符时仅移动光标跳过（不产生撤销事务）；非空选区按匹配符包裹（括号配对应闭合、引号与已启用的 Markdown 对称符/`= $ ^` 双写同字符），保留原选区为 `[start+1, start+1+len)`，单事务可撤销；关闭对应开关组时既不插入也不跳过，未知字符/多字节/多字符输入返回 0 交回普通插入。 |
| `service/settings.h/.c` | 新增 `auto_pair_brackets`、`auto_pair_markdown`（默认均为 1，即 `true`）；JSONC 读写两键。 |
| `shell/shell.h/.c` | Preferences Editor 页新增 `Auto pair brackets`（`preferences_auto_pair_brackets`）与 `Auto pair markdown`（`preferences_auto_pair_markdown`）两个开关及说明。 |
| `shell/app.c` | `YAMD_UI_EVENT_TEXT` 在只读检查后先调用 `yamd_edit_auto_pair`（传入当前设置两项开关），命中则消费该输入，否则回退 `yamd_editor_text` 普通插入；Preferences 打开预填两开关、Save 校验并写入 `config.jsonc`（随 `app->settings` 提交，输入路径立即生效）、重启后加载生效。 |
| `tests/suite_settings.c` | 新增 TC-FIND-011（**411 断言**）：核心五类括号/引号与四类 Markdown 符号插入、光标/锚点/撤销、关闭组不消费、9 类闭合符跳过、不匹配不消费、选区括号与引号包裹、多行反引号包裹、`= $ ^` 仅 Markdown 且有选区时包裹、开关全关不包裹、仅 Markdown 包裹 Markdown 符不包裹括号、空光标 `= $ ^` 不动作、闭合符不包裹选区、多字节/多字符/未知字符/空参数返回 0、真实 app 默认打字配对与跳过、撤销、Editor 页两开关控件与预填、关闭任一开关 Save 即时生效并写入配置、重启后加载生效。TC-PREF-001 扩至 **101 断言**：两开关默认值、JSONC 读写、保存回读与相互独立取值；TC-PREF-003 Editor 页两开关控件存在。 |
| `tools/mutate/mutate89.py`（新增） | **40 条变异**：括号闭合映射/插入光标与锚点/单字符限制、未知字符选区误包裹、包裹丢闭合符/选区位置/括号开符、Markdown 选区包裹字符与 `^`/`~` 缺失、开括号不插入、引号与闭合符及 Markdown 符号跳过条件与光标、开关组被忽略、选区开关条件；设置默认值/读取/独立值/保存写出；Editor 页开关缺失/写错字段；app 预填错误/交换、保存保留旧值、文本输入禁用/交换/两开关恒开。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-FIND-011（新增） | 411 | 自动配对核心规则（两类开关、插入、跳过、选区包裹、撤销）与真实输入路径、Editor 开关持久化及重启生效。 |
| TC-PREF-001（扩展） | 101 | `auto_pair_brackets`/`auto_pair_markdown` 默认、JSONC 往返、独立取值。 |
| TC-PREF-003（扩展） | 187 | Editor 页两个自动配对开关控件存在。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **290 例 / 22168 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `-Werror` 测试目标全量 **290 例 / 22168 断言** 0 失败；ASan 全量 **290 例 / 22168 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate89.py` **40/40 条断言捕获**（0 green）。

### 已知限制

- **范围**：自动配对只作用于单字节 ASCII 文本输入；输入法组合/粘贴/多字符输入不配对；不识别代码块、行内代码或链接地址等上下文，所有可编辑位置一视同仁；没有智能标点（智能引号/破折号/省略号，FR-WYS-021 P2）与 Emoji 冒号补全（FR-WYS-018）。
- **配对语义**：Markdown 对称符 `* ~ \` _` 插入单个双连（`*|*` 而非 `**|**`），`= $ ^` 仅在选中文本时包裹、空光标不插入；引号按普通对称字符配对，不做“单词内撇号不配对”的上下文判断；被包裹选区保持原文本选中（正向选区），反向选区包裹后方向归一化。
- **开关**：`auto_pair_brackets` 管理 `()[]{}"'''`，`auto_pair_markdown` 管理 ``* ~ ` _` 与选区包裹 `= $ ^`；两者默认开启，Preferences Editor 页可分别关闭并写入 `config.jsonc`；未在切换后恢复已输入内容。

## 第一百一十二轮：智能标点（FR-WYS-021，TC-WYS-036）

### 实现

| 位置 | 内容 |
|---|---|
| `core/edit_rules.h/.c` | 新增 `yamd_edit_smart_punct(doc, text, len, flags, pair_quotes)` 与带解析树的 `yamd_edit_smart_punct_md`；标志 `YAMD_SMART_QUOTES`/`YAMD_SMART_DASHES`/`YAMD_SMART_ELLIPSIS` 可独立启用。仅处理单字节 ASCII 文本输入：智能引号按光标前一个码点决定开/合（文本开头、空白含 NBSP/全角空格、开括号与破折号/省略号等开标点开引号，其余合引号），`'` 在词尾/词中落为右单引号；非空选区用弯引号包裹并保持原选区选中；`pair_quotes` 开启时开引号一次插入弯引号对且光标居中，合引号紧邻对应闭合弯引号时只移动光标跳过（不产生撤销）；奇数个反斜杠前的引号按字面直引号插入并消费输入（避免自动配对成对）。`-` 在前一字符为未转义单个 `-` 时把 `--` 替换为短破折号（U+2013），在短破折号后再输入 `-` 时替换为长破折号（U+2014），已有的连字符串与转义串不转换；`.` 在前两个字节为未转义且前一个不是 `.` 的 `..` 时替换为省略号（U+2026）。替换类转换单事务可撤销，插入引号走普通输入合并事务。代码/数学/图表/HTML 块、Front Matter，以及行内代码/行内公式/行内 HTML 内部（严格内部边界）不转换；多字节/多字符/未知字符、关闭标志组返回 0。 |
| `service/settings.h/.c` | 新增 `smart_quotes`、`smart_dashes`（默认均为 0，即关闭，与 Typora 默认一致）；JSONC 读写两键。`smart_dashes` 在应用层同时启用破折号与省略号转换。 |
| `shell/shell.h/.c` | Preferences Editor 页新增 `Smart quotes`（`preferences_smart_quotes`）与 `Smart dashes`（`preferences_smart_dashes`）两个开关及说明。 |
| `shell/app.c` | `YAMD_UI_EVENT_TEXT` 在只读检查后、自动配对之前，仅当渲染视图（`shell.render`）且任一智能标点开关开启时调用 `yamd_edit_smart_punct_md`（传入 `rendered_md(app)`、对应标志及 `auto_pair_brackets` 作为 `pair_quotes`）；源码视图不转换。Preferences 打开预填两开关、Save 写入并随 `app->settings` 立即生效、重启后加载生效。 |
| `tests/suite_settings.c` | 新增 TC-WYS-036（**428 断言**）：空参数/多字节/多字符/未知字符/标志组独立；弯引号起止、空白/NBSP/全角空格/开括号/破折号/角括号上下文、词中撇号；成对插入与光标/锚点/撤销、闭合跳过与撤销不产生、配错开关时退回插入；转义奇数/偶数反斜杠；选区包裹双/单引号与选区保留/撤销、短横/点不包裹选区；`--`/`---`（逐键模拟）、转义短横/转义短破折号、已有连字符串、仅破折号标志；`...` 逐键、单/双/四点、转义、仅省略号标志；代码/公式/图表/HTML 块、Front Matter、行内代码/公式/HTML 忽略与行内代码边界、给定解析树 `_md` 路径；真实窗口默认关闭、Editor 页两开关控件/独立点击/非对称保存、渲染视图引号成对与跳过/破折号/省略号/转义、代码块不转换、源码视图不转换、关闭开关 Save 即时生效、重启加载与再次关闭。TC-PREF-001 扩至 **115 断言**（默认值、JSONC 往返、两开关独立取值）；TC-PREF-003 扩至 **189 断言**（Editor 页两开关控件存在）。 |
| `tools/mutate/mutate90.py`（新增） | **77 条变异**：三个标志组门控与长度限制；双/单引号弯引号方向；开头/空白/NBSP/全角空格/开标点/长破折号/角括号上下文；转义奇偶、转义引号消费；成对开关、开引号顺序与光标、闭合跳过条件/字符/光标；选区闭合方向/非引号误包裹/锚点；短破折号前一字符、已有连字符串、转义、码点、光标；短破折号→长破折号、转义、码点、起点；省略号第二个点、连点守卫、转义、码点、光标；开头前驱；块类型五种、围栏内容边界、Front Matter/HTML 范围、内联树补全与三类节点/计数、严格边界；设置默认值/读取/独立值/保存写反；Editor 页开关缺失/错字段；app 预填置零/交换、保存保留旧值/字段互换、文本入口禁用/渲染视图门控/两个标志缺失/破折号跟随引号/配对参数错误。预期全部由 TC-WYS-036/TC-PREF-001 断言捕获。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-WYS-036（新增） | 428 | 智能标点输入转换（引号/破折号/省略号、选区、配对与跳过、转义、代码区忽略）、Editor 开关持久化与即时/重启生效、源码视图不转换。 |
| TC-PREF-001（扩展） | 115 | `smart_quotes`/`smart_dashes` 默认值、JSONC 往返、独立取值。 |
| TC-PREF-003（扩展） | 189 | Editor 页两个智能标点开关控件存在。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **291 例 / 22612 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `-Werror` 测试目标全量 **291 例 / 22612 断言** 0 失败；ASan 全量 **291 例 / 22612 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate90.py` **77/77 条断言捕获**（0 green）。

### 已知限制

- **仅输入时转换**：FR-WYS-021 的“渲染时转换”（源文件保持 ASCII、只在渲染视图显示弯引号/破折号/省略号）未实现，没有 `Convert on input/on render` 模式选择；“解析时重映射 Unicode 标点”（解析阶段将 Unicode 破折号/引号映射回 Markdown 语法）未实现。
- **仅渲染视图**：源码视图（`shell.render == 0`）与未通过文本事件进入的路径（输入法提交、粘贴、拖放、程序插入）不进行智能标点转换；只处理单字节 ASCII 输入。
- **引号规则**：只按光标前一个码点判断开合，不做后文语法或语言分析（如英文缩写、嵌套引号配对）；在代码区/公式区之外不做链接地址、标签属性等上下文区分；`pair_quotes` 跟随 `auto_pair_brackets`（自动配对关闭时智能引号只插入单个弯引号，不跳过闭合弯引号）；被自动配对插入的弯引号对是一次替换事务，不与其他输入合并撤销。
- **破折号与省略号**：逐键即时转换，`--` 立刻变短破折号，输入第三个 `-` 时再把短破折号替换为长破折号；已有的 `--`/`---`/`...` 文本只在继续输入时触发，不做全文转换；`....` 与已转成的省略号/破折号不重复转换；转义反斜杠保留在源文本中；`smart_dashes` 同时控制破折号与省略号，没有单独省略号开关。
- **开关**：`smart_quotes`/`smart_dashes` 默认关闭，Preferences Editor 页可分别开启并写入 `config.jsonc`，仅对新输入生效、不回溯修改已有文本。

## 第一百一十三轮：M9 HTML 导出（TC-IO-001/002，FR-IO-002，NFR-SEC-004）

### 实现

| 位置 | 内容 |
|---|---|
| `core/md.h`、`core/md_html.c` | 新增 `yamd_md_render_html_export(doc, out, options)` 与 `yamd_md_html_export_options`（`outline`、`image_url` 回调）；导出模式下原始 HTML 块/行内标签按文本转义；链接与图片 URL 做协议检查（忽略大小写与开头控制/空白，拒绝 `javascript:`/`vbscript:`，`data:` 仅允许图片上的 PNG/JPEG/JPG/GIF/WebP/BMP/AVIF 栅格 data URL，链接与 SVG data URL 置 `#`）；导出模式始终生成标题锚点 id，`outline` 在正文前输出 `<nav class="outline">` 嵌套列表；图片 URL 可经回调改写（返回 1 用改写值，0 保留原值），普通参考渲染器行为不变。 |
| `service/io.h/.c`（新增） | `yamd_html_export_options`（`title`/`css`/`outline`/`head_extra`/`body_extra`/`embed_images`/`base_dir`/`strict`）与默认初始化；`yamd_export_html` 解析 Markdown（默认 Typora 方言，`strict` 走严格 GFM）并生成完整 HTML 文档（DOCTYPE、utf-8/viewport、转义 title、可选 `<style>`、head 附加、正文、body 附加）；`embed_images` 回调把本地相对/绝对路径（支持百分号解码与 `base_dir` 拼接）按文件内容嗅探 MIME 并 base64 编码为 data URI，缺失/远端/非图片/SVG 保留原 URL；`yamd_export_html_file` 通过活动文件系统临时文件+原子替换写盘，替换失败丢弃临时文件并报错。 |
| `service/file.h/.c` | 新增 `yamd_fs_active()` 暴露当前活动文件系统，供导出写入使用，测试可注入替身。 |
| `tests/suite_io.c`（新增，注册到 `yamd_tests`） | TC-IO-001（**126 断言**）：全块类型文档（Front Matter 跳过、标题、段落行内、引用、提示块、无序/有序/任务列表、围栏代码、表格对齐、分隔线、公式块、图表块、脚注）与文档壳/样式/大纲/head/body 附加/顺序；最小选项、空 CSS、严格模式与严格模式标题 id、空文档、NULL markdown、参数错误；图片内嵌（PNG/JPEG/GIF/WebP/BMP/AVIF、`%20` 文件名、缺失/远端/非图片/SVG 回退、关闭内嵌保留相对路径）；内存与文件输出一致、覆盖旧文件、不可写目录失败、注入文件系统写失败/替换失败丢弃临时文件与成功路径；导出后普通渲染器不泄漏。TC-IO-002（**37 断言**）：标题/正文/大纲转义、原始 HTML 块与行内标签转义且 `<script` 不出现、`javascript:`/`vbscript:`/`data:`（含大小写与 data:image 链接）置 `#`、安全链接（http/相对/锚点/mailto/纯相对）保留、安全 data:image 图片保留、SVG data 图片置 `#`、标题与大纲文本转义。 |
| `tools/mutate/mutate91.py`（新增） | **54 条变异**：原始 HTML 导出转义、协议大小写、javascript/vbscript/data 链接、data 图片 MIME 白名单与 SVG、相对/无斜杠 URL、URL 安全判断取反、图片回调跳过/回退清空/安全标志、导出标题锚点构建、大纲开关/类名/标题转义、导出入口忽略选项；标题默认/转义、五种 HTML 转义字符、charset/viewport、样式空串/非空、head/body 附加互换、块换行、严格模式、NULL 空 markdown、内嵌开关/基准目录、大纲转发、选项初始化；base64 首字符/步进/两字节尾/一字节尾、PNG/JPEG/GIF/WebP/BMP/AVIF 嗅探与未知字节；百分号解码开关/半字节；原子写入临时写条件/替换条件/丢弃临时文件/活动文件系统注入。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-IO-001（新增） | 126 | HTML 导出全部块类型、文档壳、主题 CSS、大纲、附加内容、严格模式、图片内嵌/相对路径与原子文件写入。 |
| TC-IO-002（新增） | 37 | 导出安全：文本与原始 HTML 转义、脚本不进入输出、危险链接/图片协议置 `#`、标题与大纲转义。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **293 例 / 22775 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `-Werror` 测试目标全量 **293 例 / 22775 断言** 0 失败；ASan 全量 **293 例 / 22775 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate91.py` **54/54 条断言捕获**（0 green）。

### 已知限制

- **范围**：本轮完成 M9 循环 1–2（TC-IO-001/002）；PDF、图片导出、DOCX/ODT/RTF/ePub/LaTeX/MediaWiki 导出、导入、外部命令、导出取消与性能门禁尚未实现；尚无 File > Export 菜单命令、导出对话框与 Preferences Export 页设置（仍为占位说明），主题 CSS 需由调用方传入。
- **HTML 导出**：使用核心 Markdown 参考渲染器（Typora 方言/严格模式），原始 HTML 一律转义为文本而非白名单保留（原始 `<img>`/`<video>` 等不会渲染）；`head_extra`/`body_extra` 与 `css` 按调用方提供的原文写入（可信主题/调用方内容，不做二次转义）；大纲仅由标题组成（嵌套 `<ul>`），不含文档标题或侧栏交互；图片内嵌只嗅探六种栅格格式，SVG 保留相对路径；`data:` 图片白名单不校验 base64 内容合法性；`base_dir` 拼接使用 `/` 且不做路径逃逸限制；HTML 导出在主线程同步执行，未接入后台任务队列/取消/进度与 NFR-PERF-037 性能测量。

## 第一百一十四轮：File > Export 菜单命令（TC-IO-015，FR-IO-002）

### 实现

| 位置 | 内容 |
|---|---|
| `core/cmd.h/.c` | 新增 `YAMD_CMD_EXPORT`：File 菜单 `Export...` 行（group 1，紧随 Save As，菜单栏可用、始终可用）；稳定命令名 `export`；不属于修改命令（只读模式可用）。 |
| `shell/shell.h/.c` | 新增导出文件选择器状态 `export_picker_open/start/name/pending/path`；在 `yamd_shell_build` 中调用 CUI 保存选择器（id `export-picker`，标题 `Export HTML`，保存模式、HTML 过滤器 `*.html;*.htm`、覆盖确认），选中后记录路径并置 `export_pending`；导出选择器纳入表格模态与快捷键抑制守卫。 |
| `shell/app.c/.h` | `YAMD_CMD_EXPORT` 计算默认目录（文档工作区根/工作区根/`.`）与默认文件名（当前文档基名去扩展名加 `.html`，未命名文档为 `Untitled.html`），打开选择器；已有对话框或导出选择器已打开时拒绝再次打开。帧循环处理 `export_pending` 调用新增 `yamd_app_export_html`：以文档基名（去扩展名）为 `<title>`、当前文本为内容调用 `yamd_export_html_file`，成功消息 `Exported <文件名>`，失败消息记录日志且不修改文档路径/修改标志；只读文档可导出。 |
| `tests/suite_io.c`、`tests/suite_wys.c` | 新增 TC-IO-015（**65 断言**）：命令表行/名称/菜单/可用性；真实窗口打开选择器默认目录与 `note.html`；重复打开被拒；Esc 取消不写文件；通过真实选择器输入 `out.html` 导出并校验 HTML 内容/标题/正文、消息、文档未被改动；覆盖已有文件先要求 Replace 且确认前不改文件；只读可导出；直接导出错误路径/空路径/NULL 参数消息；未命名文档默认 `Untitled.html` 且导出标题 `Untitled`。TC-WYS-017 菜单遍历覆盖新增 Export 行（快照加入 `export_picker`，菜单项计数 42 → 43）。 |
| `tools/mutate/mutate92.py`（新增） | **30 条变异**：菜单行标签/菜单归属/不在菜单/可用条件、命令名、误判为修改命令；选择器标题/id/保存标志/覆盖确认/起始目录/路径丢弃/未置 pending；命令不打开选择器/重复打开守卫/默认目录/未命名基名/去扩展名/扩展名/长度守卫/待处理路径丢失/未清 pending/忽略待处理；导出错误消息/标题基名/标题去扩展名/选项标题/空内容/失败消息/成功消息。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-IO-015（新增） | 65 | File > Export 命令、HTML 保存选择器默认名/取消/覆盖确认、只读导出、未命名默认名、导出内容与错误路径。 |
| TC-WYS-017（扩展） | 1875（3 例合计） | 菜单栏遍历新增 Export 行并比较直接/菜单入口快照（含导出选择器状态）。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **294 例 / 22934 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `-Werror` 测试目标全量 **294 例 / 22934 断言** 0 失败；ASan 全量 **294 例 / 22934 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate92.py` **30/30 条断言捕获**（0 green）。

### 已知限制

- **直接导出 HTML**：本轮 File > Export 直接打开 HTML 保存选择器并导出，尚无 docs/03 §3.9.11 的多格式导出对话框（左侧格式/右侧选项/按上次设置导出）；因此暂时没有主题 CSS、大纲、图片内嵌等选项入口，统一使用默认 HTML 导出选项（无内嵌样式、不内嵌图片、无大纲）。
- **默认文件名**：仅去掉最后一个扩展名并追加 `.html`（隐藏文件保留原名加 `.html`）；没有单独的导出目录偏好或上次设置记忆；覆盖确认依赖 CUI 保存选择器（先按进入 Replace 再确认）。
- **范围**：PDF、图片导出、DOCX/ODT/RTF/ePub/LaTeX/MediaWiki、导入与外部命令仍未实现；导出仍为主线程同步执行，未接入后台任务队列/取消/进度与 NFR-PERF-037 性能门禁。

## 第一百一十五轮：多格式导出对话框（TC-IO-016，FR-IO-002/008，docs/03 §3.9.11）

### 实现

| 位置 | 内容 |
|---|---|
| `service/io.h/.c` | 新增导出格式枚举 `yamd_export_format`（HTML、PDF、Image、Word (DOCX)、OpenDocument (ODT)、RTF、ePub、LaTeX、MediaWiki，共 9 项）、格式信息表（存储名/标签/默认扩展名/是否可用，仅 HTML 可用）与查询函数 `yamd_export_format_name/label/extension/from_name/available`；新增用户级导出选项 `yamd_export_options`（format、include_theme、outline、embed_images、strict、head_extra[256]、body_extra[256]）与默认值（HTML、主题 CSS 开启、其余关闭、附加为空）。 |
| `service/theme.h/.c` | 新增 `yamd_theme_read_cascade(themes_dir, theme_name, &out, &len)`：按 `<name>.css` → `base.user.css` → `<name>.user.css` 顺序读取存在的级联文件，以换行分隔拼接到 malloc 缓冲区，供 HTML 导出嵌入当前主题 CSS；主题名按纯文件名校验，缺失文件跳过，一个文件都没有时返回 0。 |
| `service/settings.h/.c` | `yamd_settings` 新增 `export_opts`（上次成功导出的格式与选项）；JSONC 新增键 `export_format`、`export_include_theme`、`export_outline`、`export_embed_images`、`export_strict`、`export_head_extra`、`export_body_extra`；未知格式名保持默认 HTML，过长的附加内容被忽略但不拒绝整个文件，读写做 JSON 转义。 |
| `shell/shell.h/.c` | 新增 `export_dialog_open`、`export_work`（工作副本）与 `export_request_pending`（1 = Export，2 = Export with last settings）；新增 `build_export_dialog`：左列为 9 个格式按钮（当前格式高亮），右列为 HTML 选项（Include theme styles / Outline sidebar / Embed local images / Strict GFM 四个开关与 Extra `<head>`/`<body>` 两个输入框），不可用格式显示 “<格式> export is not available yet…” 并禁用 Export；底部 Close / Export with last settings / Export。同帧内切换格式即刷新右列与 Export 禁用状态。对话框纳入表格模态与快捷键抑制守卫；Preferences Export 页占位文案更新为指向 File > Export 对话框。 |
| `shell/app.c/.h` | `YAMD_CMD_EXPORT` 改为复制上次导出设置（非法格式回退 HTML）并打开导出对话框；帧循环处理 `export_request_pending`：模式 2 先用 `settings.export_opts` 覆盖工作副本，模式 1 保留对话框编辑，再打开 HTML 保存选择器（默认名按工作格式扩展名生成、默认目录沿用文档目录/工作区根/`.`）；`export_pending` 调用 `app_export_html_with(..., &shell.export_work, 1)`：按选项生成 `<title>`、主题 CSS（按当前浅/深模式选主题名）、大纲、内嵌图片（base_dir 为文档目录）、严格模式与 head/body 附加，原子写盘成功后把选项写入 `settings.export_opts` 并保存 config.jsonc，失败不记忆；`yamd_app_export_html` 改为使用已保存的上次设置；不可用格式在请求路径与导出函数两处均拒绝并给出带格式名的消息。 |
| `tests/suite_io.c`、`tests/suite_settings.c`、`tests/suite_wys.c` | 新增 TC-IO-016（**290 断言**）：格式表/默认值/越界与查询；主题级联读取（顺序、换行分隔、深色主题、缺失主题仅 base.user、危险名/空名拒绝）；真实窗口对话框控件、9 个格式切换与不可用格式禁用 Export、HTML 选项开关与输入、导出后文件内容（主题 CSS 三段顺序、大纲、内嵌 PNG data URI、严格模式去掉提示块、head/body 附加位置）与 config.jsonc 记忆、重新打开预填、按上次设置导出忽略编辑、取消保存选择器不改设置、深色模式选 night.css、关闭主题样式去掉 `<style>`、Close 按钮与非法格式回退、重启恢复、不可用/非法格式在请求路径与直接导出被拒。TC-IO-015 更新为“命令 → 对话框 → Export → 选择器”流程（**85 断言**）。TC-PREF-001 扩至 **150 断言**（导出键默认值、往返、独立开关、未知格式与过长附加回退）。TC-WYS-017 快照加入 `export_dialog` 并改为检查导出对话框打开与工作副本默认值（1935 断言）。 |
| `tools/mutate/mutate93.py`（新增） | **90 条变异**：格式表与选项默认值/查询；主题级联顺序/路径/安全名/失败标志/分隔符/拷贝/长度；设置默认值/读键/写键/格式回退/附加长度与字段；对话框标题/作用域/构建调用/格式点击/同帧刷新/选项门控/四个开关/两个输入/Export 禁用/三种按钮请求模式与关闭；app 命令守卫/复制设置/格式回退/打开对话框/请求清除与模式/打开选择器/选项来源/记忆标志；导出文档格式守卫/消息/各选项转发/base_dir/主题门控与主题名/CSS 赋值/标题/错误消息/记忆/写配置/成功消息；选择器不可用守卫/消息/扩展名/未命名/去扩展名/起始目录/打开标志。全部由 TC-IO-015/016 与 TC-PREF-001 断言捕获。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-IO-016（新增） | 290 | 多格式导出对话框：格式列表与不可用格式、HTML 选项到导出文件、主题 CSS 级联、上次设置记忆与重启、按上次设置导出、取消不改设置、不可用格式拒绝。 |
| TC-IO-015（更新） | 85 | 命令打开导出对话框、Export 按钮进入选择器、Esc 取消、覆盖确认、只读导出、未命名默认名。 |
| TC-PREF-001（扩展） | 150 | `export_format`/`export_include_theme`/`export_outline`/`export_embed_images`/`export_strict`/`export_head_extra`/`export_body_extra` 默认值、JSONC 往返、非法与过长回退。 |
| TC-WYS-017（更新） | 1935（3 例合计） | 菜单栏遍历覆盖 Export 行并比较直接/菜单入口快照（含导出对话框状态与工作副本默认值）。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **295 例 / 23339 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `-Werror` 测试目标全量 **295 例 / 23339 断言** 0 失败；ASan 全量 **295 例 / 23339 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate93.py` **90/90 条断言捕获**（0 green）。

### 已知限制

- **格式范围**：对话框列出 9 种格式，但只有 HTML 可导出；PDF、图片、DOCX/ODT/RTF/ePub/LaTeX/MediaWiki 选中时显示未实现说明并禁用 Export（FR-IO-001/003/004 的生成器与导入、外部命令尚未实现）。
- **导出执行**：仍为主线程同步写盘，未接入 docs/03 §3.9.11 要求的后台生成、状态栏进度与取消；“按上次设置导出”仍打开保存选择器选路径，而不是复用上次输出路径。
- **选项范围**：HTML 选项为二元开关与单行附加片段；没有按格式另选主题（主题名只能通过偏好设置浅/深主题与 themes 目录文件控制）、没有导出目录偏好、没有多行 head/body 编辑器，也没有导出菜单自定义（FR-IO-010）与从 Front Matter 读取导出设置（FR-IO-011）；head/body 附加按原文写入（调用方/用户自担）。
- **主题 CSS**：导出嵌入的是 themes 目录下当前主题名的 CSS 级联文件原文，不是应用内颜色表；主题目录不存在或没有文件时不生成 `<style>`；`base.user.css` 对不存在的主题名也会生效（与界面主题级联一致）。
- **保存选择器**：选择器标题/过滤器固定为 HTML（`*.html;*.htm`），默认文件扩展名取当前格式（HTML 为 `.html`）；覆盖确认仍由 CUI 保存选择器提供。

## 第一百一十六轮：导出流程限制（TC-IO-013/017/018，FR-IO-002/008/011，NFR-STAB-013）

### 实现

| 位置 | 内容 |
|---|---|
| `service/io.h/.c` | `YAMD_EXPORT_EXTRA_MAX` 扩至 2047（多行附加）；`yamd_export_options` 新增 `theme[64]`（空 = 当前浅/深主题，非空为 themes 目录主题名）；新增 `yamd_export_write_file(html, len, path, cancelled, user, err)`：临时文件+原子替换，写前与替换前各轮询取消，取消时丢弃临时文件并报 `cancelled`，`yamd_export_html_file` 复用；严格模式导出在解析前跳过起始闭合 Front Matter 块（`io_skip_front_matter`），避免 Front Matter 作为正文渲染；新增 `yamd_export_apply_front_matter`：解析 `yamd-export-format`/`-theme`/`-include-theme`/`-outline`/`-embed-images`/`-strict`/`-head-extra`/`-body-extra`，主题名去空白并校验纯文件名，布尔词 true/yes/on/1 与 false/no/off/0，非法值忽略并返回应用数量。 |
| `service/image_manage.h/.c` | 新增通用 `yamd_doc_front_matter_get(src, len, key, out, cap)`（复用已有闭合 Front Matter 与键值解析），供导出 Front Matter 读取。 |
| `service/settings.h/.c` | 新增 `export_dir[1024]`（默认空，加载时按 `~`/环境变量/配置目录展开）与 JSONC 键 `export_dir`；新增 `export_theme` 键（空清除，否则校验主题名）。 |
| `shell/shell.h/.c` | 状态栏在导出运行时显示 `Exporting <name>` 进度条与 `Cancel export` 项（`export_cancel_request` 由 app 消费）；导出对话框新增 `export-theme` 输入，head/body 附加改为多行 `cui_textarea_ex`（高度 56）；Preferences Export 页实现 `export-dir` 输入（`preferences_export_dir`）。 |
| `shell/app.h/.c` | 新增后台导出任务（独立 `yamd_task_queue`，`yamd_export_job` 保存文本快照/选项/标题/基准目录/主题名/进度/取消标志）：worker 渲染（读主题级联）→ 进度 30/50/70/100 → 取消检查与测试门控 `yamd_app_set_export_gate` → `yamd_export_write_file`；帧轮询 `app_export_poll` 应用结果（`Exported <name>`、`Export cancelled`、失败消息并记日志），成功且 `remember` 时把选项写入 `settings.export_opts` 与 config.jsonc；新增 `yamd_app_export_progress`/`yamd_app_cancel_export`/`yamd_app_flush_export`；运行中拒绝再次导出；`yamd_app_export_html` 保持同步并应用 Front Matter；`YAMD_CMD_EXPORT` 打开对话框时应用 Front Matter 并拒绝运行中重复打开；`Export with last settings` 应用 Front Matter、计算默认路径（`export_dir` → 文档目录 → 工作区根），目标不存在时直接后台导出（不记忆 Front Matter 覆盖），目标存在或无默认目录时回退保存选择器（`export_remember=0`）以确认覆盖；保存选择器起始目录优先 `export_dir`；Preferences 打开预填/保存校验并写入 `export_dir`（去空白、拒绝换行、过长）。 |
| `tests/suite_io.c`、`tests/suite_settings.c` | 新增 TC-IO-013（**57 断言**）：空闲进度/取消、后台导出状态栏进度与 Cancel export、运行中拒绝再次导出、释放门控写盘与消息、状态栏取消不留文件、直接取消 API、门控返回取消、失败路径异步报错、原子写第二次取消丢弃临时文件。新增 TC-IO-017（**83 断言**）：Preferences Export 页预填/Close 丢弃/保存去空白并写配置/非法换行拒绝、选择器起始导出目录、按上次设置直接写导出目录且文档目录不变、已存在目标回退 Replace 确认且确认前保持 OLD、未命名文档无目录开选择器/有工作区根或导出目录直接写。新增 TC-IO-018（**122 断言**）：Front Matter 读取器（缺失键/布尔词/引号/非法值/`..` 主题名/前后空格）、对话框与导出应用全部键、非法值忽略、按上次设置与同步导出应用且不写回配置、已存在目标回退不写回、不可用格式拒绝、严格模式不渲染 Front Matter。TC-IO-015 更新异步等待（**85 断言**）；TC-IO-016 扩展多行文本域、主题输入覆盖与清空、非法主题名拒绝（**325 断言**）；TC-PREF-001 扩至 **165 断言**（export_theme/export_dir 默认/往返/相对展开/非法忽略/多行片段）；TC-PREF-003 扩至 **190 断言**（Export 页 export-dir 输入）。 |
| `tools/mutate/mutate94.py`（新增） | **88 条变异**：严格导出跳过 Front Matter 与边界；原子写两次取消与消息；Front Matter 格式/主题去空白与校验/布尔词/各开关/附加字段；通用读取器缺失键；设置 export_dir 加载/主题清洗与校验/保存；对话框主题输入 id 与字段/文本域/状态栏导出分支与取消/偏好输入 id；worker 文本长度/标题/基准目录/主题目录/主题覆盖/深浅主题/各导出选项/主题门控/CSS/门控条件/进度/取消标志；格式与主题校验及消息/运行消息/取消消息/记忆标志与选项/写配置/轮询清理与应用/取消 API 空闲/进度名称；命令运行中守卫/有效选项/格式回退；请求模式 2 有效选项/已存在回退/直接与回退记忆标志/模式 1 记忆/待处理记忆参数/取消请求消费；有效选项 Front Matter/默认路径各分支与扩展名/路径存在性/同步导出有效选项与渲染/选择器导出目录与未命名名与打开；偏好导出目录非法/去空白/预填。全部由 TC-IO-013/015/016/017/018 与 TC-PREF-001 断言捕获。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-IO-013（新增） | 57 | 后台导出进度、状态栏 Cancel export、运行中拒绝再次导出、取消不留残缺目标、失败异步报错。 |
| TC-IO-017（新增） | 83 | 默认导出目录偏好与按上次设置直接导出、已存在目标回退覆盖确认、未命名文档。 |
| TC-IO-018（新增） | 122 | Front Matter 导出设置读取、应用、非法忽略、不写回配置与不可用格式拒绝。 |
| TC-IO-016（扩展） | 325 | 多行 head/body 文本域、按格式主题覆盖与清空、非法主题名拒绝。 |
| TC-IO-015（更新） | 85 | 异步导出等待与覆盖确认流程。 |
| TC-PREF-001/003（扩展） | 165 / 190 | export_theme/export_dir 配置键、相对目录展开、非法忽略、多行片段往返与 Export 页控件。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **298 例 / 23652 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `-Werror` 测试目标全量 **298 例 / 23652 断言** 0 失败；ASan 全量 **298 例 / 23652 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate94.py` **88/88 条断言捕获**（0 green）。

### 已知限制

- **格式生成器与导入**：PDF、图片、DOCX/ODT/RTF/ePub/LaTeX/MediaWiki 仍只有格式列表与未实现提示；导入（FR-IO-006）与外部命令导入导出（FR-IO-007）未实现；TC-IO-003..012 与 NFR-PERF-037..041 未做。后台导出任务已就绪，后续格式生成器可直接接入 worker 与取消检查。
- **导出菜单自定义（FR-IO-010）**：导出项重命名/排序/移除/加快捷键与菜单中的“按上次设置导出”命令未实现（当前入口为对话框按钮）。
- **后台导出细节**：进度为阶段值（5/30/50/70/100）而非细粒度；取消后不删除已存在的旧目标（写前取消不触碰目标）；导出运行期间不支持同时发起第二个导出；选择器过滤器仍固定 HTML；主题 CSS 为 themes 目录文件原文，非法主题名在开始导出时拒绝。
- **Front Matter**：只读取文档起始闭合块；键值按单行 `key: value`（去掉外层引号），不支持多行 YAML 值；对话框导出成功后会把对话框中的有效值（含 Front Matter 覆盖）记为上次设置，而“按上次设置导出”与同步导出不会把 Front Matter 写回配置；严格模式导出跳过起始 Front Matter 块。
- **导出目录**：保存时按输入原样存储（相对路径与 `~`/环境变量在下次加载时展开）；本次会话内相对路径不立即相对配置目录解析。

## 第一百一十七轮：M9 PDF 导出（FR-IO-001，TC-IO-003/004/005/006/019）

### 实现

| 位置 | 内容 |
|---|---|
| `core/font_file.h/.c`、`core/font_chain.h/.c`、`core/font.c` | 新增 `yamd_face_bytes`/`yamd_face_bytes_len` 暴露原始字体字节供 FontFile2 嵌入；新增 `yamd_font_chain_face_at` 供后台导出任务克隆链；字体全局缓存加轻量自旋锁，后台导出布局与 UI 绘制并发测量时缓存条目保持一致。 |
| `service/pdf.h/.c`（新增） | 自研 PDF 1.7 导出服务：`yamd_pdf_options`（纸张 a3/a4/a5/letter/legal 或 `WxH`、`top,right,bottom,left` 页边距、一级标题前分页、书签、页眉/页脚模板 `{title}`/`{page}`/`{pages}`、Title/Author/Subject/Keywords 元数据、深色主题、严格模式、图片基准目录）；`yamd_pdf_paper_size`/`yamd_pdf_parse_margins` 解析与校验；文档用现有 Markdown 解析与布局内核按内容宽度排版（11pt、1.5 行高、可选字体链与图片缓存），遍历盒树生成填充、文本、图片、复选框、链接下划线等绘制条目；按行盒/分隔线分页，跨页填充矩形按页切片；内容流按页输出背景填充、文本（嵌入 TrueType Type0/Identity-H + ToUnicode，未覆盖字符回退 Helvetica/WinAnsi）、图片 XObject（RGBA 按页面背景合成 RGB 后原样嵌入）、表头/代码块/引用条/表格边框/删除线等表面；标题收集生成锚点 slug 与扁平书签大纲，外链生成 URI 注释（拒绝 javascript:/vbscript:/data:），内部 `#锚点` 生成页面目标；页眉页脚用 Helvetica 9pt；对象分配与经典 xref/trailer 序列化，`yamd_export_pdf` 返回字节、`yamd_export_pdf_file` 走原子写盘并支持取消回调（解析前、布局后、写盘前、替换前）。 |
| `service/io.h/.c` | 格式表 PDF 标记可用；`yamd_export_options` 新增 `pdf_page_break_h1`/`pdf_bookmarks`/`pdf_paper`/`pdf_margins`/`pdf_header`/`pdf_footer`/`pdf_title`/`pdf_author`/`pdf_subject`/`pdf_keywords` 与默认值（a4、57、书签开）；Front Matter 新增 `yamd-export-paper`/`margins`/`page-break-h1`/`bookmarks`/`header`/`footer`/`title`/`author`/`subject`/`keywords` 覆盖（纸张与边距校验后应用，非法忽略）。 |
| `service/settings.c` | JSONC 新增 `export_pdf_paper`/`export_pdf_margins`/`export_pdf_page_break_h1`/`export_pdf_bookmarks`/`export_pdf_header`/`export_pdf_footer`/`export_pdf_title`/`export_pdf_author`/`export_pdf_subject`/`export_pdf_keywords` 读写；非法纸张/边距忽略并保留默认值。 |
| `shell/shell.c` | 导出对话框 PDF 格式页：`Page break before H1`/`Bookmarks` 开关、`Paper`/`Margins (pt)`/`Header`/`Footer`/`Title`/`Author`/`Subject`/`Keywords` 输入框与说明；保存选择器按当前格式切换标题与过滤（PDF：`Export PDF`、`*.pdf`、`PDF`）。 |
| `shell/app.c` | 后台导出任务支持 PDF：克隆视图字体链、按设置创建独立图片缓存（文档目录、缓存目录、远程图片开关），把对话框选项转发为 `yamd_pdf_options` 后调用 `yamd_export_pdf`，错误/取消/写盘复用现有进度与门控流程；PDF 失败保留具体原因，成功后按原有规则记忆 `settings.export_opts` 并写 config.jsonc；同步导出与按上次设置直接导出沿用同一 worker。 |
| `tests/suite_io.c`、`tests/suite_settings.c` | 新增 TC-IO-003（**151 断言**）：PDF 结构解析（头、xref、对象偏移、trailer、Catalog/Pages/Page/MediaBox）、纸张/边距/自定义尺寸解析与错误、元数据、嵌入字体 Type0/CIDFontType2/FontFile2/ToUnicode、背景填充、深色主题、原子写文件与取消。新增 TC-IO-004（**15 断言**）：嵌入 TrueType 的 ToUnicode 反解文本与原文逐行一致（含标题/段落/加粗）、固定字形映射 `<0002> <0041>`、无字体链 Helvetica ASCII 文本。新增 TC-IO-005（**44 断言**）：小纸张长文档自动分页与文本完整性、页眉页脚变量、一级标题前分页与 h2 不分页。新增 TC-IO-006（**42 断言**）：本地 PNG 图片 XObject（去重、尺寸/色彩空间）、缺失图片替代文字、外链 URI 与内部锚点注释计数、javascript/vbscript/data 协议丢弃、书签大纲与元数据、关闭书签无大纲。新增 TC-IO-019（**134 断言**）：PDF 对话框全部控件与默认值、纸张/边距/分页/书签/页眉页脚/元数据输入、PDF 选择器与导出文件内容、上次设置直接写 `note.pdf`、非法纸张异步报错不写文件、Front Matter PDF 覆盖（a5/边距/页眉页脚/元数据/无书签）。TC-IO-018 扩至 **136 断言**（PDF Front Matter 直接读取与非法忽略）；TC-PREF-001 扩至 **202 断言**（PDF 配置键默认、往返、非法忽略、自定义尺寸）；TC-IO-016 调整为 319 断言（PDF 可用后不可用格式循环从 Image 开始）。 |
| `tools/mutate/mutate95.py`（新增） | **115 条变异**：纸张/边距解析与默认值、自定义尺寸、标题锚点小写、链接匹配、危险协议、图片去重/编号/替代文字、H1 分页与溢出、页面归属、字体嵌入与资源编号、字形十六进制、ToUnicode 映射、注释键与模板变量、书签守卫/标题/计数、页面注释、Catalog/Info/Pages/Resources、xref/trailer/版本、取消检查、深色主题、左边距与错误消息、格式可用性与默认值、Front Matter 各 PDF 键校验/复制/开关、设置各 PDF 键解析/写回、对话框分支/控件/开关/选择器标题、worker PDF 分支/各选项/错误消息/空写入/扩展名。全部由 TC-IO-003/004/005/006/018/019 与 TC-PREF-001 捕获。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-IO-003（新增） | 151 | PDF 结构合法、xref/对象偏移、纸张与页边距、自定义尺寸、元数据、嵌入字体与 ToUnicode、深色背景、文件写入与取消。 |
| TC-IO-004（新增） | 15 | PDF 文本提取与原文一致、固定字形映射、Helvetica 回退。 |
| TC-IO-005（新增） | 44 | 自动分页、页眉页脚变量、一级标题前分页与 h2 不分页。 |
| TC-IO-006（新增） | 42 | 图片 XObject、缺失图片替代文字、外链/内链注释、危险协议丢弃、书签与元数据。 |
| TC-IO-019（新增） | 134 | PDF 导出对话框控件、选择器与导出内容、上次设置直接导出、非法选项失败、Front Matter PDF 覆盖。 |
| TC-IO-018（扩展） | 136 | Front Matter PDF 键直接读取与非法值忽略。 |
| TC-PREF-001（扩展） | 202 | `export_pdf_*` 配置键默认值、JSONC 往返、非法纸张/边距忽略。 |
| TC-IO-016（更新） | 319 | PDF 变为可用格式，不可用格式循环从 Image 开始。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **303 例 / 24083 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `-Werror` 测试目标全量 **303 例 / 24083 断言** 0 失败；ASan 全量 **303 例 / 24083 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate95.py` **115/115 条断言捕获**（0 green）。

### 已知限制

- **字体与样式**：PDF 嵌入完整 TrueType 字体文件（不做子集化，字体较大），仅支持 `glyf` 轮廓；CFF/OTF 与无轮廓字体回退 Helvetica；粗体/斜体不切换字重/倾斜（仅保留颜色与下划线/删除线）；无字体链或字体未覆盖的字符按 Helvetica WinAnsi 输出（非 ASCII 变 `?`）；页眉页脚固定 Helvetica 9pt，非 ASCII 标题在页眉页脚中会变 `?`。
- **内容流与图片**：内容流、字体与图片均未压缩（图片以合成背景后的 RGB 原始字节写入 XObject），PDF 体积偏大；图片按盒尺寸拉伸绘制（最近邻语义由 PDF 阅读器决定）；SVG/远程图片依赖图片缓存开关与可用性，缺失时回退替代文字；表格/代码块背景与边框跨页时按填充矩形切片，复杂块内部分页可能不理想。
- **链接与书签**：仅 Markdown 链接节点生成 URI/内部锚点注释；内部锚点只匹配标题 slug，找不到目标则省略注释；书签为扁平大纲（不嵌套层级）；不处理页内脚注链接、图片链接与 PDF 命名目标。
- **主题与选项**：PDF 使用内置浅色/深色主题颜色（按当前模式），对话框 Theme 输入（主题 CSS 文件名）仍只作用于 HTML 导出；纸张/边距通过文本解析（`WxH` 与逗号分隔），不支持横向/双面/装订线等更细选项；每页背景与内容为单层绘制，无 PDF/A、加密、签名或压缩。
- **范围**：图片导出、DOCX/ODT/RTF/ePub/LaTeX/MediaWiki 导出、导入（DOCX/LaTeX/OPML/ePub/HTML）与外部命令（FR-IO-003..007）仍未实现；FR-IO-010 导出菜单自定义未做；NFR-PERF-037..041 性能门禁尚未测量。

## 第一百一十八轮：M9 图片导出与导出/PDF 限制（FR-IO-003，TC-IO-007/020，TC-IO-003/004/016/017/018/019，TC-PREF-001/002）

### 实现

| 位置 | 内容 |
|---|---|
| `core/png.h/.c` | 新增 `yamd_png_encode(pixels, width, height, quality, &out, &len)`：自研 PNG 编码器（8-bit RGBA、IHDR/IDAT/IEND、CRC32/Adler32、filter 0）；`quality <= 50` 用 zlib 存储块，`quality > 50` 用单个固定 Huffman 块 + 贪心 LZ77（32 KiB 窗口、hash 链）；像素始终无损，质量只影响压缩量与文件大小。 |
| `service/image_export.h/.c`（新增） | `yamd_image_export_options`（width 默认 640、font_size 默认 16、quality 默认 90、dark、strict、base_dir、themes_dir、theme_name）与默认初始化；范围校验（宽 96..8192、字号 6..96、质量 1..100、最大高度 16384）与明确错误消息；用 Markdown 解析、布局内核（内容宽 = 图像宽 - 2×24px 边距、行高 1.6、图片缓存与替代文字回退）与渲染器整篇绘制到 RGBA 画布（页背景、块表面、文本、图片、复选框、表格边框），再编码 PNG；支持主题文件级联、深色主题、严格模式跳过 Front Matter、本地/缓存图片；解析前/布局后/渲染后/编码后四阶段取消检查；`yamd_export_image_file` 走原子写盘。 |
| `service/io.h/.c` | 格式表 Image 标记可用（扩展名 `png`）；`yamd_export_options` 新增 `image_width`/`image_font_size`/`image_quality` 默认值（640/16/90）；Front Matter 新增 `yamd-export-image-width`/`-font-size`/`-quality` 整数范围校验与覆盖；把严格模式跳过 Front Matter 的辅助函数公开为 `yamd_export_skip_front_matter`（HTML/PDF/图片导出共用）。 |
| `service/settings.h/.c` | JSONC 新增 `export_image_width`/`export_image_font_size`/`export_image_quality` 读写（越界忽略并保留默认）；新增 `yamd_settings_resolve_export_dir(raw, config_path, out, cap)`，供保存偏好时立即按配置目录展开 `~`/环境变量/相对路径。 |
| `shell/shell.c` | 导出对话框 Image 页：Width（px，96..8192）、Font size（pt，6..96）、Quality（1..100）三个 `cui_number_ex` 与 Theme 输入及说明；保存选择器按格式切换标题/过滤（Image：`Export Image`、`*.png`、`PNG`）。 |
| `shell/app.c` | 后台导出 worker 新增图片分支：转发宽/字号/质量/深色/严格/base_dir/主题目录与主题名，创建独立图片缓存（缓存目录、远程开关），调 `yamd_export_image`，进度 20/60/70/100、取消、门控、原子写盘与失败原因复用 PDF/HTML 流程；PDF 分支转发主题目录与主题名；偏好保存时相对导出目录立即解析；`restore_session` 关闭时退出保存与周期性 session tick 都不再写 session 文件（保留旧会话）。 |
| `service/pdf.h/.c` | `yamd_pdf_options` 新增 `themes_dir`/`theme_name` 并加载主题文件级联；文本绘制支持合成粗体（`Tr 2` 填充+描边，文本仍单次提取）与合成斜体（文本矩阵 `1 0 0.21 1`）；严格模式解析前跳过 Front Matter。 |
| `tests/suite_io.c`、`tests/suite_settings.c` | 新增 TC-IO-007（**133 断言**）：PNG 编码器 1×1 往返与非法参数、导出选项默认/非法宽/字号/质量/输出/路径、640px 背景与内容像素、宽度与字号改变尺寸（同宽 12pt < 16pt）、质量 10/100 解码像素一致且高质量文件更小、深色背景与代码背景、主题文件 CSS 自定义代码背景、严格模式跳过 Front Matter 与禁用高亮、与阅读视图同宽高逐像素一致（含本地 PNG 图片与红色像素）、超高文档报错、四阶段取消与原子写文件/取消不留文件。新增 TC-IO-020（**93 断言**）：Image 对话框控件与默认值、宽度/字号/质量/主题输入、深色主题与自定义主题导出 PNG（尺寸/背景/代码背景/图片像素/文件大小）、记忆 config.jsonc、按上次设置直接写 `note.png`、更大字号增加高度、Front Matter 格式/宽度/字号/质量/主题/严格覆盖且高亮背景不出现。TC-IO-003 扩至 **160 断言**（合成粗斜体内容流与主题级联代码背景）；TC-IO-004 扩至 **25 断言**（严格跳过 Front Matter 与高亮标记关闭）；TC-IO-019 扩至 **137 断言**（Front Matter 主题名到 PDF worker 级联）；TC-IO-017 扩至 **90 断言**（相对导出目录保存即展开并持久化）；TC-IO-018 扩至 **144 断言**（图片 Front Matter 键范围校验）；TC-PREF-001 扩至 **216 断言**（图片配置键默认/往返/非法忽略）；TC-PREF-002 扩至 **41 断言**（关闭会话恢复退出不覆盖 session 文件）；TC-IO-016 调整不可用格式循环跳过 Image。 |
| `tools/mutate/mutate96.py`（新增） | **104 条变异**：PNG 编码器签名/IHDR/过滤/存储块/固定 Huffman/码表/位反转/LZ77 长度距离/Adler/CRC/扫描线/零尺寸守卫；图片导出默认值/范围校验/四阶段取消/严格模式与跳过 Front Matter/深色/主题级联与主题名/内容宽/布局字号宽度与图片/高度取整与上限/渲染位置宽度图片像素与页背景/输出长度/取消消息/质量转发/文件长度；io 格式可用性/图片默认值/Front Matter 三个键与范围/严格跳过 Front Matter 识别；settings 图片键范围与保存/相对目录解析；shell Image 控件值/id/选择器标题；app worker 图片各选项/主题目录与主题名/缓存/截断写盘、PDF 主题转发、会话退出守卫、相对导出目录保存；pdf 主题级联与主题名/粗斜体/严格跳过与标志。全部由 TC-IO-003/004/007/016/017/018/019/020 与 TC-PREF-001/002 捕获。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-IO-007（新增） | 133 | 图片导出 PNG 编码、默认与非法选项、宽度/字号/质量、深色与主题文件、严格模式、与屏幕像素一致（含图片）、取消与原子写文件。 |
| TC-IO-020（新增） | 93 | Image 导出对话框控件、选择器与 PNG 文件、主题与深色、记忆配置、按上次设置直接导出、Front Matter 覆盖。 |
| TC-IO-003/004（扩展） | 160 / 25 | PDF 主题文件级联、合成粗斜体、严格模式跳过 Front Matter 与关闭高亮。 |
| TC-IO-019（扩展） | 137 | PDF Front Matter 主题名经 worker 级联到导出文件。 |
| TC-IO-017（扩展） | 90 | 相对导出目录保存时立即按配置目录展开并持久化。 |
| TC-IO-018（扩展） | 144 | 图片 Front Matter 键读取、范围校验与非法忽略。 |
| TC-PREF-001/002（扩展） | 216 / 41 | `export_image_*` 配置键默认/往返/非法忽略；关闭会话恢复退出不覆盖 session。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **305 例 / 24361 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `-Werror` 测试目标全量 **305 例 / 24361 断言** 0 失败；ASan 全量 **305 例 / 24361 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate96.py` **104/104 条断言捕获**（0 green）。

### 已知限制

- **图片导出**：只生成 PNG（无 JPEG/WebP/SVG 输出与分页/多页图），质量 1..100 仅控制 PNG 压缩努力（始终无损），宽/字号为整数范围（96..8192 / 6..96），最大高度 16384 px 超出报错；导出使用默认代码布局选项（行号开、不折行、代码高亮开），不跟随偏好里的代码行号/换行/高亮设置；不输出数学/图表公式（布局未覆盖块按空处理）；与阅读视图像素一致的前提是相同宽度/字号/主题/字体链与图片可用。
- **PDF 限制**：字体仍完整嵌入无子集化、仅 `glyf`；合成粗体用描边、斜体用矩阵倾斜，不切换真实字重/字形；未覆盖字符与页眉页脚非 ASCII 仍回退 Helvetica 输出 `?`；内容流/字体/图片仍未压缩；书签仍扁平、内部锚点仅标题 slug；图片按盒尺寸拉伸。主题文件级联现在对 PDF 生效（代码/背景颜色令牌），但主题 CSS 只含颜色子集。
- **导出流程**：进度仍为阶段值（图片 20/60/70/100）；同时只允许一个导出；选择器过滤器按格式切换 HTML/PDF/PNG；Front Matter 仍为单行键值；保存相对导出目录会立即展开为绝对路径写入配置；严格模式导出跳过 Front Matter 的规则现已统一到 HTML/PDF/图片。
- **范围**：DOCX/ODT/RTF/ePub/LaTeX/MediaWiki 导出、导入（DOCX/LaTeX/OPML/ePub/HTML）与外部命令（FR-IO-004..007）仍未实现；FR-IO-010 导出菜单自定义未做；NFR-PERF-037..041 性能门禁尚未测量；M10 偏好设置主题选择/语言/拼写等与完整 CSS 版式子集、M8 Emoji 补全与渲染时智能标点、键位 `+` 键等限制仍在。

## 第一百一十九轮：图片导出与阅读视图的公式/图表渲染（TC-LAY-005，TC-IO-007/020，TC-IO-004）

### 实现

| 位置 | 内容 |
|---|---|
| `core/layout.h/.c` | 新增布局选项 `math_diagrams`（默认开，PDF 设 0）；`lay_one_block` 新增 `YAMD_MD_MATH_BLOCK`（`yamd_math_parse` + `yamd_math_layout`）与 `YAMD_MD_DIAGRAM_BLOCK`（`yamd_diag_parse` + `yamd_diag_layout`）两个分支；`lay_scale_visual` 统一缩放位置/尺寸/基线/文字大小，`lay_visual_block` 按字号 `base/16` 缩放并在超宽时按列宽缩小、水平居中、块宽占满列宽并带段后间距；公式/图表解析失败或图表无节点时回退源码代码块（`lay_code_block`），分配失败仍返回 -1。 |
| `core/math.c` | `scale_box` 同步缩放 `box->size`（嵌套分式/上下标/根号文字随比例缩小）；`layout_delim` 左右分隔符分别取源字符并设置字号（解析器现在读取 `\right` 后的右分隔符，`\left[ ... \right]` 左右正确）。 |
| `core/diag.c` | 流程图节点/时序图参与者的 `text` 改为可读标签，`alt` 保存 id；边与消息的 `alt` 保存 `from->to`，渲染器据此在节点盒之间画箭头；图元盒 `size = 14`。 |
| `core/render.c` | 渲染器新增：`YAMD_BOX_TEXT`（数学符号/分隔符按盒内字号与基线绘制）、`YAMD_BOX_RULE`（分式线）、`YAMD_BOX_CANVAS`（`ren_diagram`：先画流程图边/时序图生命线与消息箭头，再画节点/参与者矩形与标签；边端点按节点盒几何求边界并带箭头；文本居中；全部使用主题令牌与 `ren_fill`/`ren_line_px`/`ren_arrow`）；数学容器（ROW/FRAC/SQRT/SCRIPT/BIGOP/DELIM/MATRIX）沿用通用子盒遍历。 |
| `service/pdf.c` | PDF 布局设 `lo.math_diagrams = 0`，暂不为 PDF 无法绘制的公式/图表预留空白。 |
| `tests/suite_layout.c`、`tests/suite_io.c` | TC-LAY-005 扩至 **140 断言**：原“未布局块”缺口用例改用 `[TOC]`；新增公式块（script/frac/text、块宽、居中、分式文字缩小）、流程图块（节点/边、居中）、窄列缩小（宽与文字大小、块高变小）、嵌套分隔符字号、`\left[ ... \right]` 快照、非法公式与空图表回退代码块、`math_diagrams=0` 不生成盒。TC-IO-007 扩至 **161 断言**：像素一致性文档加入公式、流程图与时序图；公式/流程图/时序图单独导出并按主题令牌统计文字、分式线/边框、节点填充与箭头像素；非法公式回退代码块背景。TC-IO-020 扩至 **96 断言**：对话框导出的深色图片含公式与流程图（分式线/边框、节点填充、箭头颜色）。TC-IO-004 扩至 **31 断言**：40 个公式块不占 PDF 版面（1 页且文本完整）。 |
| `tools/mutate/mutate97.py`（新增） | **39 条变异**：布局层公式/图表分支与开关、缩放返回/文字大小/宽高、超宽适配、居中、块宽高与角色、解析回退与空图表回退；math 文字与左右分隔符缩放、左右字符读取；diag 节点/边/参与者/消息 id；渲染器画布/数学文字/分式线/居中文字/线段、时序图检测与生命线/消息箭头、流程图箭头、节点查找与 id 拆分、节点填充与边框；PDF `math_diagrams` 关闭。全部由 TC-LAY-005、TC-IO-007/020、TC-IO-004 捕获。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-LAY-005（扩展） | 140 | 公式/流程图块布局与居中缩放、窄列适配、分隔符字号与字符、回退代码块、开关关闭保持无盒。 |
| TC-IO-007（扩展） | 161 | 图片导出与阅读视图逐像素一致（含公式/流程图/时序图/本地图片）、各视觉元素主题色像素、非法公式回退。 |
| TC-IO-020（扩展） | 96 | Image 对话框导出含公式/流程图的深色 PNG（分式线、节点填充、箭头像素）。 |
| TC-IO-004（扩展） | 31 | PDF 不为公式/图表预留空白，文本与页数保持。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **305 例 / 24452 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `-Werror` 测试目标全量 **305 例 / 24452 断言** 0 失败；ASan 全量 **305 例 / 24452 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate97.py` **39/39 条断言捕获**（0 green）。

### 已知限制

- **公式与图表渲染**：公式排版仍沿用 M7 内核的参考度量（非真实字体度量），渲染时按盒几何与字号绘制，复杂符号/字体覆盖不足时可能留空或轻微偏宽；仅支持 math 内核已有子集（原子、上下标、`\frac`、`\sqrt`、`\left...\right`、`\sum/\int/\prod`、`matrix`）；流程图仅绘制节点、边与箭头，无曲线路由/避让/边标签；时序图只画参与者框、生命线、消息箭头与文本，无激活条/自调用/编号；图表/公式不参与文本选择与光标命中（无可编辑行盒）。
- **PDF 与 HTML**：PDF 仍不输出公式与图表（`math_diagrams=0`，不预留空白）；HTML 导出仍走 Markdown 渲染器的 `<div class="math">`/`<div class="diagram">` 输出，不共享本次图片渲染。
- **其余范围**：上一轮的图片导出限制（仅 PNG、质量仅压缩、整数宽/字号、16384 高度上限、代码布局不跟随偏好）与 M9 其余格式/导入/外部命令/FR-IO-010/性能门禁、M10 主题选择/语言/拼写、M8 Emoji/渲染时智能标点、键位 `+` 等仍未做。

## 第一百二十轮：PDF 导出绘制公式与图表（FR-IO-001，TC-IO-021，TC-IO-004）

### 实现

| 位置 | 内容 |
|---|---|
| `service/pdf.c` 布局与遍历 | PDF 布局改为 `lo.math_diagrams = 1`；`pdf_walk` 把公式/图表视觉块（`BLOCK` 且 `ROLE_NONE`）作为分页流条目，使块在放不下时整体换到下一页；横向分隔线的流条目限制为 `RULE` 角色，避免公式分式线被当成独立分页条目；新增 `YAMD_BOX_CANVAS`（调用 `pdf_add_diagram` 后返回，不递归图元子盒）、`YAMD_BOX_TEXT`（按盒字号与基线输出文本 run）、数学分式线 `YAMD_BOX_RULE`（角色 NONE，按 `YAMD_THEME_RULE` 填充）。 |
| `service/pdf.c` 线条图元 | 新增 `PDF_ITEM_LINE`（起点、终点、线宽、颜色）与 `pdf_add_line`；`pdf_emit_items` 按块起始页输出 `q <w> w r g b RG x0 y0 m x1 y1 l S Q` 矢量描边；`pdf_emit_line_cmd` 负责格式。 |
| `service/pdf.c` 图表绘制 | `pdf_add_diagram` 镜像 `core/render.c` 的 `ren_diagram`：时序图先画参与者生命线与消息箭头（箭头端点按参与者盒中心）、消息文本居中，再画参与者框与标签；流程图按边 `alt`/文本拆分 id，找到节点盒中心、按目标盒边界裁剪箭头（`head = 6`、两翼 `0.6`），再画节点填充、四边 1pt 边框与居中标签；文本宽度/上升/下降优先取字体链度量，无字体链回退盒宽估算；颜色全部来自主题令牌（边框 `TABLE_BORDER`、填充 `INLINE_CODE_BACKGROUND`、文本 `foreground`、连线 `TEXT_MUTED`），经 `pdf_color` 与页背景合成。 |
| `tests/suite_io.c` | 新增 TC-IO-021（**56 断言**）：公式 `\frac{A}{B}` 提取文本精确为 `A\nB\nPDF Hello\n`、分式线/文本颜色计数、无描边；流程图文本、3 条箭头描边（含主杆与两翼精确坐标）、节点填充/边框/文本颜色计数；时序图 5 条描边（2 生命线 + 3 消息箭头）、填充/边框/文本计数；23 段落后流程图整体换到第 2 页（第 1 页无节点标签、第 2 页有）；非法公式回退代码块背景；深色主题下分式线/边框/填充/描边颜色计数。TC-IO-004 原“40 个公式块不占版面”改为断言多页且最后一页包含 `PDF Hello`（31 断言）。 |
| `tools/mutate/mutate98.py`（新增） | **33 条变异**：PDF `math_diagrams` 关闭、视觉块分页流条目、画布/数学文本/分式线绘制与颜色、数学文字颜色；线条图元 alpha 守卫/图元类型/线宽/颜色/描边操作符/输出跳过；箭头丢弃、主杆、两翼角度、id 查找、端点拆分、时序图判定、连线/边框/填充颜色、生命线/消息箭头/流程箭头、节点填充与四边边框、节点与消息标签。全部由 TC-IO-021 捕获。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-IO-021（新增） | 56 | PDF 公式文本与分式线、流程图/时序图矢量绘制与主题色、图表整体分页、非法公式回退、深色主题。 |
| TC-IO-004（更新） | 31 | 数学块占据版面并参与分页，末页文本完整。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **306 例 / 24508 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `-Werror` 测试目标全量 **306 例 / 24508 断言** 0 失败；ASan 全量 **306 例 / 24508 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate98.py` **33/33 条断言捕获**（0 green）。

### 已知限制

- **PDF 公式与图表**：图表块作为一个分页条目，整体高于单页时不会缩放或拆页，超出页面部分会落到页外（渲染器与 PDF 都不裁切）；公式仍用 M7 参考度量，缺字形按 Helvetica 回退或 `?`；图表只有节点/边/参与者/生命线/消息箭头与标签，无曲线路由、边标签、激活条；PDF 描边为直线段，箭头为三条线段，无抗锯齿与虚线样式。
- **其余范围**：HTML 导出公式/图表仍走 Markdown 渲染器的 `div` 输出；图片导出仍仅 PNG；M9 其余格式（DOCX/ODT/RTF/ePub/LaTeX/MediaWiki）、导入、外部命令、FR-IO-010、性能门禁与 M10/M8 待办未变。

## 第一百二十一轮：PDF 超高图表缩放与 HTML 公式/图表内联 SVG（TC-LAY-005，TC-IO-021，TC-IO-022）

### 实现

| 位置 | 内容 |
|---|---|
| `core/layout.h/.c` | `yamd_layout_options` 新增 `max_visual_height`（默认 0 表示不限）；`lay_visual_block` 在宽度适配后再按 `max_visual_height / root->h` 缩小，取与字号比例、列宽适配中更小者，不放大已适合的块；PDF 布局设 `lo.max_visual_height = ctx.content_h`，超高公式/图表缩放到一页内容高度内。 |
| `core/visual_svg.h/.c`（新增） | `yamd_svg_render_math(root, out)` / `yamd_svg_render_diagram(canvas, out)`：从已布局的数学/图表盒树生成内联 SVG（`viewBox`、`max-width:100%;height:auto`）；数学绘制 TEXT（按盒字号与基线）与 RULE（`fill-opacity=0.35`）；流程图绘制节点框（`fill-opacity=0.08`/`stroke-opacity=0.25`）、居中标签、按目标盒裁剪的带两翼箭头；时序图绘制参与者生命线、消息箭头与标签；全部使用 `currentColor` 与透明度，由导出页面 CSS 决定深浅色；标签文本做 XML 转义。 |
| `core/md_html.c` | 导出模式（`g_export`）下公式块与图表块优先调用 `md_export_math_svg`/`md_export_diagram_svg`，保留外层 `<div class="math">`/`<div class="diagram mermaid">` 包装（公式编号仍输出）；解析失败或空布局返回 0 时保持原有转义源码回退；非导出渲染器（编辑器 HTML 预览）仍输出 div 源码。 |
| `tests/suite_layout.c`、`tests/suite_io.c` | TC-LAY-005 扩至 **156 断言**：`max_visual_height` 默认 0、超高时序图缩到 60pt 且文字字号变小、宽度仍受列宽约束、限制大于自然高度时不放大。TC-IO-021 扩至 **65 断言**：30 条消息的高时序图（自然高度约 1254pt）缩放后保持 1 页、92 条描边、所有文本矩阵 y 为正（`io_pdf_min_text_y`）。新增 TC-IO-022（**30 断言**）：HTML 导出公式为 `<svg class="math">`（A/B 文本、分式线填充透明度）、流程图/时序图为 `<svg class="diagram">`（标签转义 `ABC&amp;`、8 条线、节点/边框透明度、居中标签计数）、合法源码不泄漏、非法公式回退 `\frac{C}{D` 源码、非导出渲染器仍输出 div 且无 SVG。 |
| `tools/mutate/mutate99.py`（新增） | **33 条变异**：布局高度上限默认/条件/比例/生效、PDF 高度上限；SVG 转义（&、文本）、居中锚点、数学文本/分式线跳过、公式/图表 SVG 类名、描边透明度、箭头主杆与两翼、节点填充/边框透明度、节点文本、时序图判定、生命线、消息箭头/文本、id 查找、端点拆分、流程箭头、节点框；`md_html` 导出专用守卫、SVG 调用翻转、解析失败回退。全部由 TC-LAY-005、TC-IO-021、TC-IO-022 捕获。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-LAY-005（扩展） | 156 | 视觉块高度上限默认、缩放与文字同步缩小、不放大。 |
| TC-IO-021（扩展） | 65 | 超高时序图缩放后保持单页、描边完整、文本 y 不越界。 |
| TC-IO-022（新增） | 30 | HTML 导出公式/图表内联 SVG、主题适配、转义、回退源码、非导出保持 div。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **307 例 / 24563 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `-Werror` 测试目标全量与 ASan 全量 **307 例 / 24563 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate99.py` **33/33 条断言捕获**（0 green）。

### 已知限制

- **PDF 超高块**：缩放只按页内容高度整体缩小，不拆页；极端高的图表会缩得很小（文字同步缩小但不会重新排字）；公式仍用 M7 参考度量，缺字形回退 Helvetica 或 `?`；图表无曲线路由、边标签、激活条；PDF 描边为直线段无抗锯齿。
- **HTML SVG**：图表/公式 SVG 用 `currentColor` 与透明度而非主题精确色值（公式线、节点边框/填充为近似透明度）；SVG 文本由浏览器字体渲染，不嵌入字体，数学符号依赖查看器字体覆盖；无 MathML/可选中公式源码；非导出渲染器仍为 div 源码。
- **其余范围**：图片导出仍仅 PNG；M9 其余格式（DOCX/ODT/RTF/ePub/LaTeX/MediaWiki）、导入、外部命令、FR-IO-010、性能门禁与 M10/M8 待办未变。

## 第一百二十二轮：PDF 超高视觉块分页、HTML SVG 精确主题色与图表边标签/自消息（TC-LAY-005，TC-IO-007/021/022）

### 实现

| 位置 | 内容 |
|---|---|
| `service/pdf.c` | PDF 不再用 `max_visual_height` 缩小超高视觉块；`pdf_walk` 对 `BLOCK/ROLE_NONE` 视觉块在内容高度整数倍处追加切片流条目（`h=0.02` 以触发边界分页），块本身作为首个条目保证先换页再切片；`PDF_ITEM_LINE` 恢复逐页裁剪（水平线段按页范围过滤，斜线段按参数 `t0/t1` 求交），跨页生命线等描边在每页输出裁剪后的线段。 |
| `core/visual_svg.h/.c` | 公式/图表 SVG 颜色改为从 `yamd_theme` 令牌取精确 RGB（`#rrggbb`），不再使用 `currentColor` 与透明度近似；`yamd_svg_render_math`/`yamd_svg_render_diagram` 接受主题指针（NULL 回退内置浅色）；SVG 根增加 `font-family` 栈（公式 Cambria Math/STIX Two Math/Latin Modern Math/serif，图表 system-ui/…/sans-serif）；流程图绘制边标签（垂直边放线右侧、水平边放线上方），时序图支持自消息回环（右侧 24pt 回环 + 返回箭头，标签在回环右侧）。 |
| `core/md.h`、`core/md_html.c`、`service/io.h/.c`、`shell/app.c` | `yamd_md_html_export_options` 与 `yamd_html_export_options` 新增 `theme` 调色板指针；`md_html` 导出模式把主题传给 SVG 渲染；HTML 导出 worker 按当前浅/深主题初始化 `yamd_theme` 并加载主题目录级联后传入，主题 CSS 读取逻辑不变。 |
| `core/diag.c` | 流程图边盒 `text` 改为真实边标签、`alt` 保留 `from->to`、字号 12；时序图自消息（`from==to`）消息盒放到参与者右侧（`x=from*160+148`，`w=120`）以预留回环与标签宽度。 |
| `core/render.c` | 流程图在箭头后绘制边标签（居中，按垂直/水平偏移）；时序图 `a==b` 绘制右侧回环（两条线段 + 返回箭头）并在回环右侧居中画标签。 |
| `tests/suite_layout.c`、`tests/suite_io.c` | TC-LAY-005 扩至 **168 断言**：边标签盒 `text`/`alt`/字号 12、自消息盒位置与宽度及画布宽度。TC-IO-007 扩至 **171 断言**：图片导出中边标签增加文字像素、自消息增加连线与文字像素。TC-IO-021 扩至 **77 断言**：30 条消息超高时序图跨 2 页（92 条自然描边 + 2 条生命线跨页各拆成 2 段 = 94 条）、文本最小 y 为正、两页均含标签；新增边标签精确文本与自消息 7 条描边。TC-IO-022 扩至 **44 断言**：浅色精确色值计数（#24292f/#d0d7de/#eff1f3/#57606a）、字体栈、边标签 `LBL`、自消息回环后 13 条线/9 个文本、深色主题色值计数、无 currentColor/透明度属性。 |
| `tools/mutate/mutate100.py`（新增） | **46 条变异**：PDF 切片条件/切片高度/首个切片、水平与斜线裁剪、自消息分支/线段/箭头、边标签；SVG 十六进制大小写、转义、锚点、数学文本/分式线、浅深回退、各颜色令牌、字体栈、线段/箭头/节点文本/边标签/自消息；`md_html` 与 `io` 主题传递；diag 边标签/端点/字号/自消息位置宽度；renderer 边标签/自消息分支/线段/箭头/标签。全部由 TC-LAY-005、TC-IO-007/021/022 捕获。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-LAY-005（扩展） | 168 | 边标签盒元数据、自消息布局与画布宽度。 |
| TC-IO-007（扩展） | 171 | 图片导出的边标签与自消息像素增量。 |
| TC-IO-021（扩展） | 77 | 超高时序图切片分页与跨页描边裁剪、边标签与自消息 PDF 绘制。 |
| TC-IO-022（扩展） | 44 | HTML SVG 精确浅/深主题色、字体栈、边标签与自消息、转义与回退。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **307 例 / 24611 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `-Werror` 测试目标全量与 ASan 全量 **307 例 / 24611 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate100.py` **46/46 条断言捕获**（0 green）。

### 已知限制

- **PDF 图表**：切片分页按内容高度硬切，图形（如跨页节点或文字）可能被页边界截断；公式仍用 M7 参考度量，缺字形回退 Helvetica 或 `?`；图表无曲线路由/激活条；PDF 描边为直线段无抗锯齿。
- **HTML SVG**：使用主题令牌精确色值与字体栈，但仍不嵌入字体，数学符号依赖查看器字体；无 MathML；非导出渲染器仍为 div 源码。
- **其余范围**：图片导出仍仅 PNG；M9 其余格式（DOCX/ODT/RTF/ePub/LaTeX/MediaWiki）、导入、外部命令、FR-IO-010、性能门禁与 M10/M8 待办未变。

## 第一百二十三轮：PDF 数学字形 Symbol 回退与时序图激活条（TC-IO-004，TC-LAY-005，TC-IO-007/021/022）

### 实现

| 位置 | 内容 |
|---|---|
| `service/pdf.c` | `pdf_font` 新增 `symbol` 标记与 `pdf_font_get_symbol`；内置 Type1 `/BaseFont /Symbol` 字体对象；`pdf_symbol_code` 把约 90 个常见数学/希腊字符（希腊大小写、±×÷≤≥≠≈∞→←↑↓↔⇒⇐⇔∑∏√∂∈∉∩∪⊂⊃⊆⊇∇∠·∝≡∼∫∴∀∃∅¬∧∨′″°⊥⊕⊗）映射到 Adobe Symbol 编码；嵌入字体链或 Helvetica 缺失的字符优先走 Symbol 字体，未映射字符仍回退 `?`；Helvetica 查找跳过 Symbol 条目。 |
| `core/display.h/.c` | 新增盒类型 `YAMD_BOX_DIAGRAM_ACTIVATION`（名称 `diagram_activation`）。 |
| `core/diag.c` | 时序图解析 `activate <id>`/`deactivate <id>`，按消息序号记录激活区间（解析结束自动关闭未 deactivate 的区间），`yamd_diag_dump` 输出 `activation <id> <start> <end>`；`layout_sequence` 为每个区间生成 8pt 宽激活条盒（居中于参与者生命线，覆盖首尾消息，空区间 24pt 高，`alt` 存参与者 id），并扩展画布高度。 |
| `core/render.c`、`service/pdf.c`、`core/visual_svg.c` | 时序图在生命线之后、消息之前绘制激活条：屏幕/PDF 为填充色块 + 四边 1pt 边框（PDF 5 个填充项），SVG 为同色 `<rect>`；主题令牌与节点框一致。 |
| `tests/suite_layout.c`、`tests/suite_io.c` | TC-LAY-005 扩至 **178 断言**：激活条盒位置/尺寸/alt/空文本与数量。TC-IO-004 扩至 **62 断言**：无字体链时 `α + β → ∑` 与 `≤ ≥ ≠ ∞` 走 Symbol 字体（`/BaseFont /Symbol` 与编码字节存在、无 `?`）、未知中文字符仍 `?` 且不建 Symbol 字体、嵌入字体链时 `A α B` 保留 Type0 与 Symbol 回退。TC-IO-007 扩至 **177 断言**：激活条相对同消息无激活文档增加填充 >150 像素与边框 >60 像素。TC-IO-021 扩至 **84 断言**：激活条 PDF 填充 3 项（2 参与者 + 1 激活条）、边框 12 项、5 条描边。TC-IO-022 扩至 **44 断言**：SVG 激活条 `<rect>` 计入填充/边框色值计数。 |
| `tools/mutate/mutate101.py`（新增） | **21 条变异**：Symbol 标记/字体对象/α 映射/箭头映射/≤ 映射/未知字符返回/选择分支/字节写入/Helvetica 查找守卫；diag 激活解析/起点/区间几何/x 居中；渲染器激活跳过/填充/左边框；PDF 激活跳过/填充/左边框；SVG 激活跳过/填充色。全部由 TC-LAY-005、TC-IO-004/007/021/022 捕获。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-LAY-005（扩展） | 178 | 激活条盒几何与元数据。 |
| TC-IO-004（扩展） | 62 | PDF Symbol 回退映射、未知字符 `?`、嵌入字体与 Symbol 混排。 |
| TC-IO-007（扩展） | 177 | 图片导出激活条填充/边框像素增量。 |
| TC-IO-021（扩展） | 84 | PDF 激活条填充/边框计数与描边。 |
| TC-IO-022（扩展） | 44 | HTML SVG 激活条矩形与精确主题色。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **307 例 / 24665 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `-Werror` 测试目标全量与 ASan 全量 **307 例 / 24665 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate101.py` **21/21 条断言捕获**（0 green）。

### 已知限制

- **PDF 字形与图表**：Symbol 映射只覆盖约 90 个常见数学/希腊字符，其他非 ASCII 仍为 `?`；公式仍用 M7 参考度量；图表无曲线路由；PDF 描边为直线段无抗锯齿；切片分页可能截断跨页图形。
- **时序图激活条**：只支持顺序 `activate`/`deactivate` 区间，同一参与者嵌套/重叠激活会合并为外层区间；激活条不随消息层级缩进。
- **HTML SVG 与其余**：SVG 不嵌入字体、无 MathML；图片导出仍仅 PNG；M9 其余格式、导入、外部命令、性能门禁与 M10/M8 待办未变。

## 第一百二十四轮：Symbol 映射扩充、嵌套激活条与曲线边路由（TC-LAY-005，TC-IO-004/007/021/022）

### 实现

| 位置 | 内容 |
|---|---|
| `service/pdf.c` | `pdf_symbol_code` 新增 14 个映射：`ϑ`(0x4A)、`ς`(0x56)、`ϕ`(0x6A)、`ϖ`(0x76)、`ϒ`(0xA1)、Unicode 减号 U+2212(0x2D)、`ℵ`(0xC0)、`ℑ`(0xC1)、`ℜ`(0xC2)、`℘`(0xC3)、`⇑`(0xDD)、`⇓`(0xDF)。新增 `PDF_ITEM_CURVE`（三次贝塞尔控制点）与 `pdf_add_curve`/`pdf_emit_curve_cmd`，按块起始页输出 `m ... c S Q`。 |
| `core/diag.c` | 激活区间结构新增 `level`，`active_start` 改为按参与者×8 层的栈、`active_depth` 记录当前深度；`activate` 压栈、`deactivate` 弹栈并记录对应层级的区间，解析结束逐层闭合；`yamd_diag_dump` 输出 `activation <id> <start> <end> <level>`；布局激活条 `x` 增加 `level*8` 偏移。 |
| `core/render.c`、`service/pdf.c`、`core/visual_svg.c` | 流程图边：当竖向边 `|dy|>110` 或回退（`dy<=0`），或横向边 `|dx|>200` 或回退（`dx<=0`）时改画二次贝塞尔曲线（控制点位于中点并向右侧/下方偏移 48pt）。渲染器采样 16 段折线 + 两翼箭头；PDF 转三次贝塞尔 `c` 路径 + 两条箭头线；SVG 输出 `<path d="M ... Q ...">` + 两条箭头线。边标签放在曲线 t=0.5 处（`0.25P0+0.5C+0.25P2`），竖边标签中心改为 `lx+20`（原 `lx+64`），避免 SVG viewBox 裁剪。 |
| `tests/suite_layout.c`、`tests/suite_io.c` | TC-LAY-005 扩至 **188 断言**：嵌套激活条外层 `x=56,y=42,h=80`、内层 `x=64,y=82,h=40` 与数量 2。TC-IO-004 扩至 **69 断言**：`ϑ ⇑ −` 走 Symbol 映射（J、0xDD、`-`）。TC-IO-007 扩至 **184 断言**：跨层边相对基线增加 >100 描边像素且最右边缘外扩 >10px（曲线向右弓起），并收紧曲线像素下限 235。TC-IO-021 扩至 **91 断言**：跨层边 PDF 为 1 条 `c S Q` 曲线 + 8 条直线描边（两直边各 3 + 曲线两翼 2），标签文本存在。TC-IO-022 扩至 **52 断言**：SVG 跨层边为 1 条 `<path Q>` + 8 条 `<line>`，标签精确位于曲线中点 `<text x="94.00" y="101.60">LBL</text>`。 |
| `tools/mutate/mutate102.py`（新增） | **17 条变异**：新 Symbol 映射 3 条；嵌套激活压栈/弹栈/层级偏移；渲染器曲线条件/控制点偏移/采样/箭头翼；PDF 曲线条件/曲线输出/箭头翼；SVG 曲线条件/路径输出/箭头翼/标签中点。全部由 TC-LAY-005、TC-IO-004/007/021/022 捕获。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-LAY-005（扩展） | 188 | 嵌套激活条层级与几何。 |
| TC-IO-004（扩展） | 69 | 新 Symbol 映射（希腊变体、Unicode 减号、双箭头）。 |
| TC-IO-007（扩展） | 184 | 曲线边像素增量与右弓范围。 |
| TC-IO-021（扩展） | 91 | PDF 曲线路径、箭头翼与标签。 |
| TC-IO-022（扩展） | 52 | SVG 曲线路径、箭头翼与标签中点坐标。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **307 例 / 24704 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `-Werror` 测试目标全量与 ASan 全量 **307 例 / 24704 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate102.py` **17/17 条断言捕获**（0 green）。

### 已知限制

- **PDF 曲线与字形**：曲线图元按块起始页输出，未按页边界裁剪跨页曲线；Symbol 映射仍为有限子集（约 100 字符），其他非 ASCII 仍为 `?`；公式仍用 M7 参考度量；PDF 描边为直线段无抗锯齿；切片分页可能截断跨页图形。
- **激活条**：嵌套最多 8 层，超过 8 层的 `activate` 被忽略；同一参与者的重叠（非嵌套）区间未建模。
- **HTML SVG 与其余**：SVG 不嵌入字体、无 MathML；图片导出仍仅 PNG；M9 其余格式、导入、外部命令、性能门禁与 M10/M8 待办未变。


## 第一百二十五轮：PDF 跨页曲线裁剪、动态激活嵌套、时序图编号与 JPEG 图片导出（TC-LAY-005，TC-IO-004/007/016/018/020/021/022，TC-PREF-001）

### 实现

| 位置 | 内容 |
|---|---|
| `service/pdf.c` | 新增 `pdf_emit_curve_item`：单页内曲线保持原控制点直出；跨页曲线把 y(t)-页边界化为三次多项式，按导数临界点切分单调区间并二分求根（根数组按跨越页数动态分配），再用 de Casteljau 在每个交点分段，按段中点所在页以局部坐标输出 `m ... c S Q`。`pdf_symbol_code` 新增 6 项：U+2126 `Ω`(0x57)、U+22C5 `⋅`(0xD7)、U+27E8/U+27E9 `⟨⟩`(0xE1/0xF1)、U+2329/U+232A `〈〉`(0xE1/0xF1)。 |
| `core/diag.c` | 激活条从固定 8 层表改为每参与者 `diag_active` 链表栈，`push_activation` 动态记录层级、`pop_activation` 弹栈生成区间（解析结束逐层闭合，释放剩余栈）；新增 `autonumber` / `autonumber off` 指令，消息记录 `number`（从 1 递增），`yamd_diag_dump` 输出 ` number=N`，布局消息文本加前缀 `N. `（空消息为 `N.`）。 |
| `service/image_jpeg.h/.c` | 新增 `yamd_jpeg_encode`：用 TurboJPEG 将 RGBA8 编码为基线 JPEG（4:2:0、质量 1..100），参数/尺寸校验与 `tjCompress2` 错误处理，返回 malloc 缓冲区。 |
| `service/image_export.h/.c` | 新增 `yamd_image_format`（PNG/JPEG）、`yamd_image_format_name`（`png`/`jpeg`）、`yamd_image_format_extension`（`png`/`jpg`）、`yamd_image_format_from_name`（接受 `png`/`jpeg`/`jpg`，不区分大小写）；`yamd_image_export_options.format` 默认 PNG，非法格式报 `invalid image format`，JPEG 走新编码器，质量对 JPEG 为真实有损质量。 |
| `service/io.h/.c`、`service/settings.c` | `yamd_export_options` 新增 `image_format` 默认 PNG；Front Matter 新增 `yamd-export-image-format`；config.jsonc 新增 `export_image_format` 读写（未知值忽略）。 |
| `shell/shell.c`、`shell/app.c` | 导出对话框 Image 页新增 Format 下拉（PNG/JPEG，保持工作副本不重置）；JPEG 保存选择器标题 `Export JPEG`、过滤 `*.jpg;*.jpeg`、标签 JPEG；app 校验格式、worker 传递 `image_format`、默认路径/选择器使用 `.jpg`。 |
| `tests/suite_layout.c`、`tests/suite_io.c`、`tests/suite_settings.c` | TC-LAY-005 扩至 **207 断言**：10 层嵌套激活条数量/最深层 x=128,y=402,h=40；`autonumber` dump 与布局消息文本 `1. ABCD`/`2. ABCD`/`ABCD`。TC-IO-004 扩至 **77 断言**：`⟨⟩⋅Ω〈〉` 的 Symbol 字节计数与 `W`/`0xD7`。TC-IO-007 扩至 **218 断言**：JPEG 格式名/扩展名/解析、非法格式拒绝、JPEG 签名/解码尺寸/背景容差、质量 20 比 95 小、编码器非法参数。TC-IO-016 扩至 **317 断言**：默认 `image_format=PNG`。TC-IO-018 扩至 **146 断言**：Front Matter 图片格式覆盖与非法值忽略。TC-IO-020 扩至 **127 断言**：Format 控件/默认值、切 JPEG 后选择器 `Export JPEG`/`note.jpg`、导出 `out.jpg` 可解码、配置记忆与按上次设置直写 `note.jpg`。TC-PREF-001 扩至 **219 断言**：`export_image_format` JSONC 往返与非法值回退。TC-IO-021 扩至 **113 断言**：26 节点高流程图跨 3 页，曲线为 3 条 `c S Q` 且每页 1 条，三段精确坐标（首尾保持原端点、页界为内容上下边）；`autonumber` PDF 文本 `1.`/`2.` 且无 `3.`。TC-IO-022 扩至 **58 断言**：SVG 消息标签 `1. ABCD`/`2. ABCD` 与关闭后 `ABCD`。 |
| `tools/mutate/mutate103.py`（新增） | **38 条变异**：新 Symbol 映射 4；PDF 曲线快速路径/根跳过/二分/两次分段/页归属/仅首边界/页基坐标 8；动态激活层级/8 层上限/弹栈 3；autonumber 开关/起点/递增/dump/布局前缀/标点 7；JPEG 初始化/格式名/扩展名/解析/校验/分派/质量/长度 8；默认格式/Front Matter/配置读写 4；对话框选择/选择器/worker/扩展名 4。全部由对应用例断言捕获。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-LAY-005（扩展） | 207 | 10 层嵌套激活条、`autonumber` dump 与消息编号布局。 |
| TC-IO-004（扩展） | 77 | `⟨⟩⋅Ω〈〉` Symbol 映射。 |
| TC-IO-007（扩展） | 218 | JPEG 格式 API、编码/解码、质量差异与非法参数。 |
| TC-IO-020（扩展） | 127 | JPEG 对话框选择、保存选择器、导出与配置记忆。 |
| TC-IO-021（扩展） | 113 | 跨 3 页曲线裁剪精确坐标、autonumber PDF 文本。 |
| TC-IO-022（扩展） | 58 | autonumber SVG 标签。 |
| TC-IO-016/018、TC-PREF-001（扩展） | 317 / 146 / 219 | 图片格式默认值、Front Matter 与配置往返。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **307 例 / 24830 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `-Werror` 测试目标全量与 ASan 全量 **307 例 / 24830 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate103.py` **38/38 条断言捕获**（0 green）。

### 已知限制

- **PDF 曲线与字形**：跨页曲线按页边界裁剪已实现，但切片分页仍可能在页边界硬切节点/文字；Symbol 映射仍为有限子集（约 106 字符），其他非 ASCII 仍为 `?`；公式仍用 M7 参考度量；PDF 描边无抗锯齿。
- **激活条与编号**：嵌套深度现仅受内存限制，但同一参与者仍按 LIFO 栈匹配 `deactivate`，非嵌套重叠区间未建模；`autonumber` 只支持裸指令与 `autonumber off`（无起始值/步长参数，也不给 Note 等其它元素编号）。
- **图片导出**：新增 JPEG（基线 4:2:0、质量 1–100 有损），仍无 WebP/AVIF；PNG 质量仍是压缩努力（无损）；整数宽/字号与 16384 高度上限、代码布局不跟随代码偏好仍在。
- **HTML SVG 与其余**：SVG 不嵌入字体、无 MathML，非导出渲染器仍输出 div 源码；M9 其余格式/导入/外部命令/性能门禁与 M10/M8 待办未变。


## 第一百二十六轮：LaTeX 导出与时序图 autonumber 起始值/步长（TC-IO-016/023，TC-LAY-005）

### 实现

| 位置 | 内容 |
|---|---|
| `service/export_latex.h/.c`（新增） | `yamd_export_latex(markdown, len, strict, &out, &out_len, err, cap)` 与 `yamd_export_latex_file`：解析 Markdown 后输出独立 LaTeX 文档（`article`、`inputenc`/`fontenc`/`hyperref`/`graphicx`/`amsmath`/`ulem`/`soul`）；特殊字符转义 `\\ { } $ & # ^ _ % ~`；行内 EMPh/STRONG/DEL/HIGHLIGHT/SUB/SUP/CODE/LINK/IMAGE/MATH/FOOTNOTE_REF 与换行；块级标题（section/subsection/subsubsection/paragraph/subparagraph）、段落、引用与提示框、无序/有序列表（`\setcounter{enumi..iv}` 处理起始值、任务框标记）、代码块与图表源码 `verbatim`、行内/块公式、对齐表格（列对齐与表头 `\hline`）、分隔线、TOC、原始 HTML 行注释；严格模式跳过 Front Matter 并关闭 Typora 扩展；`_file` 走临时文件+原子替换。 |
| `core/diag.c` | `autonumber` 指令扩展为 `autonumber <start> [step]`：裸指令重置为 1/1，`autonumber off` 关闭，带参数时解析起始值与可选步长（拒绝 step 0 与越界值，非法行忽略）；`add_message` 按步长递增编号。 |
| `service/io.c/.h` | 格式表 `latex` 标为可用（`available=1`）。 |
| `shell/shell.c`、`shell/app.c` | 导出对话框 LaTeX 选项页显示说明；保存选择器 `Export LaTeX` / `*.tex` / `LaTeX`；后台 worker 新增 LaTeX 分支（调用导出、取消/门控、原子写盘、成功/失败消息、记忆格式）。 |
| `tests/suite_io.c`、`tests/suite_layout.c` | 新增 TC-IO-023（**80 断言**）：完整 LaTeX 输出内容（转义、行内格式、脚注、标题、引用/提示、列表起始计数、代码块、公式、图表源码、表格对齐/表头线、分隔线、TOC、HTML 注释、严格模式）、非法参数/文件路径、对话框 LaTeX 选择/选择器标题与 `.tex` 默认名/导出/配置记忆/按上次设置直写。TC-LAY-005 扩至 **224 断言**：`autonumber 10 5` 编号 10/15、`autonumber 3` 编号 3/4、`autonumber 5 0` 保持无编号。TC-IO-016 格式可用性断言加入 LaTeX。 |
| `tools/mutate/mutate104.py`（新增） | **42 条变异**：autonumber 裸指令步长/起点、起始值/步长参数、step 0 校验、步长递增、第二参数解析 7；LaTeX 转义 6、行内格式 10、标题/表格/列表/提示/引用/verbatim/公式/TOC/HTML 注释/严格模式/文档壳/结尾 20；格式可用性、选择器与 worker 接线 3。全部由 TC-LAY-005、TC-IO-016、TC-IO-023 捕获。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-IO-023（新增） | 80 | LaTeX 文档生成、转义与全部块/行内类型、严格模式、对话框/选择器/后台写盘/记忆。 |
| TC-LAY-005（扩展） | 224 | `autonumber <start> [step]` 编号与非法参数。 |
| TC-IO-016（扩展） | 317 | LaTeX 格式可用性。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **308 例 / 24921 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `-Werror` 测试目标全量与 ASan 全量 **308 例 / 24921 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate104.py` **42/42 条断言捕获**（0 green）。

### 已知限制

- **LaTeX 导出**：不调用 LaTeX 编译验证；图片仅输出 `\includegraphics` 路径不内嵌文件；代码块无语言高亮（统一 `verbatim`）；公式原样输出 TeX，图表输出源码 `verbatim` 而非转换为 TikZ；不生成标题/作者元数据；脚注每次引用重复内联；原始 HTML 仅注释保留；表格无列宽/跨行单元格；嵌套列表超过 4 层不设置起始计数。
- **其余 M9**：DOCX/ODT/RTF/ePub/MediaWiki 仍不可用；导入、外部命令、FR-IO-010、性能门禁未做。
- **既有**：PDF 切片硬切、Symbol 子集与参考度量、图片无 WebP/AVIF、HTML SVG 无嵌字体/MathML、M10/M8 待办未变；`autonumber` 已支持起始/步长，但仍不给 Note 等元素编号。


## 第一百二十七轮：RTF 与 MediaWiki 导出（TC-IO-016/024/025）

### 实现

| 位置 | 内容 |
|---|---|
| `service/export_rtf.h/.c`（新增） | `yamd_export_rtf`/`_file`：解析 Markdown 后输出 RTF 1.x 文档（`ansicpg1252`、字体表 Helvetica/Courier New、颜色表黑/黄/灰、`\uN?` Unicode 转义含 >0x7FFF 有符号值与 UTF-16 代理对）；段落/标题（`fs40..22` 与 `\b`）、行内强调/粗体/删除/高亮/上下标/等宽代码/链接 HYPERLINK 字段/图片 INCLUDEPICTURE 字段/脚注、列表（`\li`/`\fi-180`、`\bullet\tab` 与递增编号）、引用/提示框缩进、代码/公式/图表/HTML 预格式化块、`\trowd\cellx` 等宽表格与列对齐/表头加粗、分隔线、TOC 字段、严格模式跳过 Front Matter 并关闭 Typora 扩展；`_file` 走临时文件+原子替换。 |
| `service/export_mediawiki.h/.c`（新增） | `yamd_export_mediawiki`/`_file`：解析后输出 MediaWiki 维基标记（HTML 转义 `& < >`、`=..=` 标题、`''`/`'''`/`<s>`/`<mark>`/`<sub>`/`<sup>`/`<code>`/`<br />`、`<math>`、`[url text]` 外链、`[[File:url|alt]]` 图片、`<ref>` 脚注、`*`/`#` 列表与 `<ol start>`、`<blockquote>` 引用/提示、`<pre class="language-…">` 代码、`<pre class="mermaid">` 图表、`<math display="block">` 公式、`<pre>` HTML 块、`{| class="wikitable" ... |}` 表格（对齐与表头 `!`）、`----` 分隔线、`__TOC__`、严格模式与原子写盘。 |
| `service/io.c/.h` | 格式表 `rtf` 与 `mediawiki` 标为可用（`available=1`）；注释更新为 HTML/PDF/Image/RTF/LaTeX/MediaWiki 已实现，DOCX/ODT/ePub 仍不可用。 |
| `shell/shell.c`、`shell/app.c` | 导出对话框为 RTF/MediaWiki 显示说明；保存选择器 `Export RTF`/`*.rtf`/`RTF` 与 `Export MediaWiki`/`*.mediawiki`/`MediaWiki`；后台 worker 新增 RTF/MediaWiki 分支（导出、取消/门控、原子写盘、成功/失败消息、记忆格式）。 |
| `tests/suite_io.c` | 新增 TC-IO-024（**83 断言**）：RTF 文档壳/字体色表、转义、Unicode（中文/é/面）、全部行内与块级结构、表格、严格模式、非法参数/文件路径、对话框选择/选择器/导出/记忆/按上次设置直写。新增 TC-IO-025（**76 断言**）：MediaWiki 转义与全部行内/块级标记、列表、表格、严格模式、非法参数/文件路径、对话框与后台写盘。TC-IO-016 格式可用性断言加入 RTF 与 MediaWiki（当前 **299 断言**，因不可用格式循环项减少）。 |
| `tools/mutate/mutate105.py`（新增） | **66 条变异**：RTF 文档壳/转义/Unicode/行内格式/标题/分隔线/预格式化尾部换行/表格/列表/引用/提示/TOC/严格模式/结尾 31；MediaWiki 转义/行内/标题/分隔线/代码/公式/图表/表格/列表/引用/提示/TOC/严格模式 28；格式可用性、选择器与 worker 接线 7。全部由 TC-IO-016/024/025 捕获。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-IO-024（新增） | 83 | RTF 文档生成与对话框/选择器/后台写盘/记忆。 |
| TC-IO-025（新增） | 76 | MediaWiki 维基标记与对话框/选择器/后台写盘/记忆。 |
| TC-IO-016（扩展） | 299 | RTF/MediaWiki 格式可用性。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **310 例 / 25068 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `-Werror` 测试目标全量与 ASan 全量 **310 例 / 25068 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate105.py` **66/66 条断言捕获**（0 green）。

### 已知限制

- **RTF 导出**：图片仅输出 `INCLUDEPICTURE` 字段引用路径不内嵌二进制；代码/图表统一等宽文本，无语法高亮/图表转换；公式以等宽 TeX 源码输出；HTML 块以等宽文本保留；表格等宽固定 3000 twips/列，无合并单元格/列宽自适应；不生成页面设置/页眉页脚/元数据；不调用 Word/LibreOffice 验证显示效果。
- **MediaWiki 导出**：依赖 MediaWiki 的 `<math>`/`<ref>`/`<pre class="mermaid">` 等扩展与皮肤；图片仅引用路径无上传；原始 HTML 仅以 `<pre>` 转义保留；代码块仅 `class="language-…"` 不保证高亮；表格无合并单元格/列宽；无模板/分类/命名空间处理。
- **其余 M9**：DOCX/ODT/ePub 仍不可用；导入、外部命令、FR-IO-010、性能门禁未做；既有 PDF/图片/HTML SVG/M10/M8 待办未变。


## 第一百二十八轮：ZIP 写入、共享导出辅助与 DOCX/ODT/ePub 导出（TC-IO-016/018/026/027/028）

### 实现

| 位置 | 内容 |
|---|---|
| `core/zip.h/.c`（新增） | 存储型 ZIP 写入器：`yamd_zip_create/add/finish/free`；UTF-8 名称标志 `0x0800`、本地头/中央目录/EOCD、固定 DOS 日期、CRC32；拒绝空名、重复名、NULL 数据配非零长度、超过 65535 项或 4 GiB 的限制；导出缓冲 NUL 结尾。 |
| `service/export_util.h/.c`（新增） | 共享 `yamd_export_xml_escape`（文本/属性两档）、`yamd_export_url_safe`（跳过前导空白后拒绝 `javascript:`/`vbscript:`/`data:`，大小写不敏感）、`yamd_export_plain_text`（标题/图片 alt/书名提取）。 |
| `service/export_docx.h/.c`（新增） | `yamd_export_docx`/`_file`：WordprocessingML 包共 9 部分（`[Content_Types].xml`、`_rels/.rels`、`word/document.xml`、`styles.xml`、`numbering.xml`、`footnotes.xml`、`word/_rels/document.xml.rels`、`docProps/core.xml`、`app.xml`）；头部样式 Heading1–6、段落/引用边框缩进、提示框标题、代码/公式/图表块、分隔线、TOC 域、表格（`tblHeader`、网格列宽、对齐与表头加粗）、列表编号（bullet/decimal 9 级、numId 与 `lvlOverride/startOverride`）、任务标记；行内强调/粗体/删除/高亮/上下标/等宽代码/Cambria Math 数学/换行；超链接外部关系（首个 rId4）与 `INCLUDEPICTURE` 字段；脚注部件（separator/continuationSeparator、引用与内容内联）；严格模式；`_file` 临时文件+原子替换。 |
| `service/export_odt.h/.c`（新增） | `yamd_export_odt`/`_file`：ODF 1.2 包 5 部分（`mimetype` 首位无压缩、`META-INF/manifest.xml`、`content.xml`、分四段拼接的 `styles.xml`、`meta.xml`）；`text:h` 标题、`text:p` 段落/引用、行内样式（Emphasis/Strong/Strike/Highlight/Subscript/Superscript/CodeInline/MathInline）、`text:a` 链接、`draw:frame` 图片框与 `svg:title`、`text:note` 脚注、列表（ListBullet/ListNumber 与起始值自定义自动 `L<N>` 样式）、提示框、预格式化代码/公式/图表（显式 `<text:s>` 保留连续/首尾空格）、对齐表格与表头行、分隔线、`text:table-of-content`；严格模式与原子写盘。 |
| `service/export_epub.h/.c`（新增） | `yamd_export_epub`/`_file`：EPUB 3 包 8 部分（`mimetype` 首位无压缩、`META-INF/container.xml`、`OEBPS/content.opf`、`nav.xhtml`、`toc.ncx`、`style.css`、按一级标题分章的 `chapterN.xhtml`）；章节标题取首个 H1、书名取首个标题、标题锚点 `sec-N` 与扁平 nav/NCX 条目；XHTML 行内格式/链接/图片/脚注引用与章末 `aside` 回链/列表（有序起始 `<ol start>`）/引用/提示框/代码公式图表/表格（居中右对齐内联样式）/分隔线/严格模式；`[TOC]` 标记不重复输出（nav.xhtml 即目录）。 |
| `service/io.c/.h`、`shell/shell.c`、`shell/app.c` | 格式表 `docx`/`odt`/`epub` 标为可用（九种全部可用）；导出对话框三格式说明；保存选择器 `Export DOCX`/`*.docx`、`Export ODT`/`*.odt`、`Export ePub`/`*.epub`；后台 worker 新增包导出分支（三格式分派、取消/门控、原子写盘、成功/失败消息、记忆格式）。 |
| `tests/suite_io.c` | 新增 ZIP 解析校验辅助（EOCD/中央目录/本地头/CRC/方法/标志/名称/大小/偏移、损坏拒绝）与三格式用例。TC-IO-026（**181 断言**）：ZIP 直接参数/重复名/空名验证、DOCX 全部部件与内容、严格模式、原子写盘、对话框/选择器/记忆/按上次设置直写。TC-IO-027（**136 断言**）：ODT 全部部件与内容、自动列表样式、脚注、表格、严格模式、对话框与写盘。TC-IO-028（**134 断言**）：ePub 全部部件、分章、导航/NCX、脚注、表格、严格模式、对话框与写盘。TC-IO-016（**279 断言**）与 TC-IO-018（**143 断言**）因九种格式全部可用而改为验证越界格式拒绝与 Front Matter 选择 DOCX。 |
| `tools/mutate/mutate106.py`（新增） | **125 条变异**：ZIP 写入 14、共享辅助 5、DOCX 27、ODT 28、ePub 40、接线 11；全部由 TC-IO-026/027/028 捕获。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-IO-026（新增） | 181 | ZIP 参数、DOCX 包结构与正文/脚注/编号/表格/严格模式、对话框/写盘/记忆。 |
| TC-IO-027（新增） | 136 | ODT 包结构、mimetype 首位、样式/自动列表/脚注/表格、对话框/写盘/记忆。 |
| TC-IO-028（新增） | 134 | ePub 包结构、mimetype 首位、分章/导航/NCX/脚注/表格、对话框/写盘/记忆。 |
| TC-IO-016、TC-IO-018（调整） | 279 / 143 | 九种格式全部可用下的对话框、越界格式拒绝与 Front Matter 格式选择。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **313 例 / 25496 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `-Werror` 测试目标全量与 ASan 全量 **313 例 / 25496 断言** 0 失败、无消毒器报告。
- 外部校验三格式示例包：Python `zipfile.testzip()` 无错误、全部 XML/XHTML/OPF/NCX 部件可被 XML 解析器解析、`unzip -t` 无错误。
- `tools/mutate/mutate106.py` **125/125 条断言捕获**（0 green）。

### 已知限制

- **ZIP 写入器**：仅存储（method 0）不压缩，因此 DOCX/ODT/ePub 体积大于 deflate；不支持 ZIP64（单文件/包 >4 GiB 或 >65535 条目）、数据描述符、加密与时间戳（固定 1980-01-01），未做 ZIP 溢出/极端大小测试。
- **DOCX**：图片仅输出 `INCLUDEPICTURE` 字段引用路径，不嵌入媒体部件；不生成页眉页脚/页面尺寸自定义/文档属性编辑；公式为 Cambria Math 文本而非 OMML，图表为代码文本；表格每列固定 3000 twips、无合并单元格/列宽自适应；脚注为单段内联；未用 Microsoft Word 实际打开验证。
- **ODT**：图片用 `draw:frame` 链接外部路径，不嵌入 `Pictures/` 与清单；`styles.xml` 固定 A4 页面与内置样式；列表样式固定 10 级；自定义起始只设置当前深度层；表格列宽固定 2.16in、无跨行跨列；公式/图表为预格式化文本；meta 标题固定 `Document`；未用 LibreOffice 实际打开验证。
- **ePub**：图片仅 `src` 引用，未嵌入包目录/清单，相对图片可能缺失；无 `epubcheck` 验证；书名取首个标题、标识符固定 `urn:yamd:document`、语言固定 `en`、修改时间固定为常量；章节只按一级标题分章，导航/NCX 平铺（层级仅以 class 标记），无封面/Media Overlays/页码列表；`[TOC]` 标记不写入正文；公式/图表为文本/代码块，脚注为章末 `aside`；样式表为最小集合。
- **其余 M9**：导入（DOCX/LaTeX/OPML/ePub/HTML）、外部命令、FR-IO-010 导出菜单自定义、NFR-PERF-037..041 性能门禁仍未做；既有 PDF 切片/字体映射、图片 WebP/AVIF、HTML SVG 字体/MathML、M10/M8 待办未变。


## 第一百二十九轮：内置导入（HTML/LaTeX/OPML/DOCX/ePub）与 ZIP/DEFLATE 读取（TC-IO-029..034）

### 实现

| 位置 | 内容 |
|---|---|
| `core/inflate.h/.c`（新增） | 原生 raw DEFLATE 解码：存储块、固定 Huffman、动态 Huffman（code-length 码表/重复 16/17/18）、长度/距离表与重叠回拷；输出上限 256 MB、输入位访问边界检查、错误/截断返回 0。 |
| `core/zip.h/.c`（扩展） | 新增 `yamd_zip_reader_open/close/count/name/extract/read`：EOCD 扫描与 CD 边界校验、拒绝加密/ZIP64、本地头签名/方法/名称/CRC 校验、stored 与 deflate 解压、CRC32 验证、NUL 结尾返回；修复中央目录 flags 用 32 位读取导致 deflate 包被拒的 bug。 |
| `service/import.h/.c`（新增） | 公共导入入口：`yamd_import_format_for_path`（`.html/.htm/.xhtml/.docx/.tex/.latex/.opml/.epub`，大小写不敏感）、`yamd_import_format_name/label`、`yamd_import_markdown` 分派、`yamd_import_file` 经活动文件系统读取并分派。 |
| `service/import_html.h/.c`（新增） | 容错 HTML/XHTML 解析树 + HTML 实体与数字实体解码；跳过 head/script/style/title/svg/template/noscript 与注释/PI；Markdown 输出：标题/段落/换行/强制换行、strong/em/del/mark/sub/sup/code（含 `class="math"` 数学与 `a` 内反引号围栏）/链接/图片（拒绝危险协议）、ul/ol（含 start、嵌套）、blockquote、pre/code 语言围栏、div.math 块公式、对齐表格、hr、未知标签递归；`<code class="math">` 与 `div.math` 还原为 `$...$`/`$$...$$`。 |
| `service/import_latex.h/.c`（新增） | 跳过导言与注释（verbatim/lstlisting 内保留 `%`）；`\begin{document}` 提取；标题/转义 `\% \& \# \_ \$ \{ \} \textbackslash{}` 等、文本格式、`\href/\url/\includegraphics`、`\footnote` 收集定义、quote/列表中转与起始计数、verbatim/lstlisting 语言围栏、行内/行间/环境公式、tabular 对齐表格（跳过空行）、`\rule` 分隔线与 TOC。 |
| `service/import_opml.h/.c`（新增） | 解析 `<title>` 为 H1；outline 属性 text/_note/htmlUrl/xmlUrl 实体解码；嵌套深度缩进列表、htmlUrl/xmlUrl 链接与 feed 后缀、_note 续行、Markdown/HTML 转义、危险 URL 回退文本、无 `<opml`/空 outline 报 `invalid opml`。 |
| `service/import_docx.h/.c`（新增） | 轻量 XML DOM（本地名小写、实体解码、CDATA/注释/PI 跳过、深度/节点上限）；关系映射、编号 abstractNum/num/lvlOverride startOverride、脚注表；段落样式 Heading1-6/Title/Quote/Code，行内 rPr 粗斜/删除/高亮/上下标/等宽/Cambria Math，超链接关系、INCLUDEPICTURE 字段、脚注引用、TOC 域；列表计数与种类切换空行、代码段落合并围栏（保留前导空格）、居中 Cambria Math 块公式、GFM 表格对齐；非法包/缺失 document.xml 报 `invalid docx`。 |
| `service/import_epub.h/.c`（新增） | 读取 `META-INF/container.xml` rootfile → OPF manifest/spine；百分比解码与 `.`/`..` 路径规范化；按 spine 顺序读取 XHTML 章节并复用 HTML 导入、章节间空行；无 spine 时回退全部 html/xml manifest 项；无章节时回退标题 H1；非法包报 `invalid epub`。 |
| `shell/app.c`、`shell/shell.c` | `app_import_into_doc` 将导入结果写入未命名且 `modified=1` 的文档（`path=NULL`，防止保存覆盖源格式）；`yamd_app_open` 新标签、`yamd_app_start_mode` 启动路径与默认路径均支持导入格式，消息 `Imported <file>`；导入失败不建标签并显示错误；Open 选择器过滤包含全部导入扩展名。 |
| `tests/suite_io.c` | 新增 TC-IO-029（**48 断言** HTML）、TC-IO-030（**22** LaTeX）、TC-IO-031（**8** OPML）、TC-IO-032（**34** DOCX，含 deflated 夹具）、TC-IO-033（**39** ePub，含自定义 OPF 路径夹具）、TC-IO-034（**70** inflate fixed/dynamic、ZIP reader/CRC/非法包、文件分派、HTML 启动/新标签导入、坏文件不建标签）。 |
| `tools/mutate/mutate107.py`（新增） | **92 条变异**：DEFLATE 10、ZIP reader 12、分发/文件 7、HTML 19、LaTeX 18、OPML 7、DOCX 16、ePub 5、app 5；全部由 TC-IO-029..034 捕获。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-IO-029..034（新增） | 48 / 22 / 8 / 34 / 39 / 70 | 五种格式转换、ZIP/DEFLATE 解码、文件分派、HTML 直接打开与新标签导入、错误处理。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **319 例 / 25717 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `-Werror` 测试目标全量与 ASan 全量 **319 例 / 25717 断言** 0 失败、无消毒器报告（ASan 曾发现测试中 OPML 空输入硬编码长度 28 越过 27 字节字面量，改为 `strlen` 后通过）。
- `tools/mutate/mutate107.py` **92/92 条断言捕获**（0 green）。

### 已知限制

- **ZIP/DEFLATE**：读取仅支持单卷非加密 stored/deflate，不支持 ZIP64、多卷、加密/密码、bzip2/lzma；解压输出硬上限 256 MB；未做字典压缩流。
- **HTML**：仅语义子集转换，丢弃 head/script/style/svg/template/noscript/注释与 CSS/class（`math`、代码语言、表格对齐、`ol start` 除外）；未知标签递归内容；不重建 emoji/脚注语义，ePub 的脚注/noteref 以链接与正文文本保留；畸形 HTML 容错有限。
- **LaTeX**：仅 article 常用子集，不展开自定义宏、`\input/\include`、宏包；references/citations 等未知命令仅保留花括号内文本；表格仅简单 tabular（无 multirow/multicolumn/单元格内块）；列表起始仅识别 `enum*` `\setcounter`；公式原样保留 TeX；脚注定义单行化。
- **OPML**：仅 title/outline 的 text/_note/htmlUrl/xmlUrl，其他属性忽略；_note 作为缩进续行纯文本。
- **DOCX**：仅 WordprocessingML 结构子集，不读取内嵌 DrawingML/图片（仅 INCLUDEPICTURE 字段）、页眉页脚、批注、文本框、OMML 公式；样式名仅识别 Heading1-6/Title/Quote/Code/等宽字体，编号仅依据 numbering.xml 的 bullet/其他与 startOverride；表格无合并单元格/列宽；修订删除文本忽略、插入按普通内容展开。
- **ePub**：仅按 spine 读取 XHTML，不含 nav/TOC、CSS、封面、媒体资源与 DRM（加密 ZIP 拒绝）；章节内脚注/导航锚点按普通链接文本保留；相对资源不重写。
- **其余 M9**：外部命令（FR-IO-007）、导入其余格式（reStructuredText/Org/MediaWiki/DokuWiki/Textile，1.x）、FR-IO-010 自定义导出菜单（矩阵归 M10）、NFR-PERF-037..041 性能门禁/TC-IO-014 未做；既有 PDF/图片/HTML SVG/M10/M8 待办未变。

## 第一百三十轮：外部命令导出（FR-IO-007，TC-IO-012）

### 实现

| 位置 | 内容 |
|---|---|
| `service/process.h/.c`（扩展） | 新增 `yamd_process_format_external`：把 `{input}`/`{output}`/`{dir}` 替换为按平台 shell 引用的路径，未知花括号与普通文本原样保留，空模板/缺路径/超长返回 0；新增 `yamd_process_run_line` 执行已格式化命令行（不再做 `%s` 替换），复用超时/取消/进程树终止并输出 `external` 错误标签；`yamd_process_capture_ex` 与共享内部 `process_capture_line` 复用，上传命令消息不变。 |
| `service/export_external.h/.c`（新增） | `yamd_external_temp_paths` 在目标旁生成唯一输入/输出临时路径；`yamd_external_export` 写 Markdown 快照、格式化并运行命令（支持注入 runner 替身）、检查退出码与输出文件、取消/失败清理临时文件且保留原目标，成功后经活动文件系统原子替换目标；`{dir}` 缺省 `.`；超时 `YAMD_EXTERNAL_TIMEOUT_MS` 120 秒；错误含 `cancelled`、`the external command did not produce an output file`、`cannot replace …`。 |
| `service/settings.h/.c`（扩展） | 配置键 `export_command` 与 `export_command_confirmed` 的默认值/读取/写出。 |
| `shell/shell.h`、`shell/shell.c` | Export 对话框页脚新增 `External command` 按钮；外部输出选择器标题 `External Command Output`/全文件过滤；`Run External Command` 确认对话框显示完整命令行（Cancel/Run/Esc），模态屏蔽表格工具栏、悬停与快捷键；Preferences Export 页新增 External command 输入与占位符提示。 |
| `shell/app.h`、`shell/app.c` | Preferences 校验并裁剪模板（拒绝换行/超长）、命令变更重置确认、写回 config.jsonc；Export 对话框模式 3 打开选择器（默认 `<基名>.out`，起始导出目录或文档目录），选中后准备快照、文档目录、临时路径与预览命令行：未确认时挂起任务并弹出确认，确认后写 `export_command_confirmed=true` 入后台导出队列，后续直接运行；外部任务复用进度/取消/错误日志与消息 `Exported <file>`；新增 `yamd_app_set_external_runner` 测试接缝。 |
| `tests/fixtures/external_tool.c`（新增）、`tests/CMakeLists.txt` | 外部命令替身：解析 `--in/--out/--dir`（未知参数或拆分参数直接失败以验证引号）、`--fail N`、`--no-output`、`--sleep ms`，输出含输入内容与目录的确定性文件；注册为 `yamd_external_tool` 目标并以 `YAMD_EXTERNAL_TOOL_PATH` 暴露给测试。 |
| `tests/suite_io.c` | 新增 TC-IO-012（**194 断言**）：模板格式化/平台引号/缺路径/超长/未知花括号、唯一临时路径、真实命令成功采用输出/失败保留旧目标/缺输出拒收陈旧临时文件/超时终止/取消、配置键存取、Preferences 配置与换行拒绝及首尾空格裁剪、导出对话框按钮与选择器默认名/起始目录、首次确认完整命令行（含未展开占位符检查）与取消不运行、确认持久化与后续免确认、变更命令重置确认、runner 替身参数与输出采用、取消分支消息、未配置/非法模板提示、`{dir}` 在独立导出目录下仍为文档目录。 |
| `tools/mutate/mutate108.py`（新增） | **62 条变异**：模板格式化与进程 9、外部命令服务 18、设置 5、shell UI 6、app 偏好/流程/worker 24；全部由 TC-IO-012 捕获（0 构建捕获、0 green）。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-IO-012（新增） | 194 | 配置并运行外部命令：占位符参数与引号、输入/输出文件、结果采用、失败/超时/取消不留残缺、首次确认与持久化。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **320 例 / 25911 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `-Werror` 测试目标全量与 ASan 全量 **320 例 / 25911 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate108.py` **62/62 条断言捕获**（0 green；首轮 3 条占位符长度变异实际仍匹配前缀、1 条 `{dir}` 回退因输出与文档同目录不可区分，分别改为指针前移变异与独立导出目录用例后全红；常量条件变异在 `/W4 /WX` 下触发 C4127 构建失败，改为行为变异）。

### 已知限制

- **范围**：外部命令仅覆盖导出方向（Markdown 快照 → 外部输出文件），不提供外部命令导入、把选区交给外部程序或命令列表；仅一个模板（无命名多命令），只识别 `{input}`/`{output}`/`{dir}` 三个变量，不展开环境变量、不支持 `%s` 形式；输出格式/扩展名完全由命令决定，默认名 `<基名>.out`；超时固定 120 秒；取消/失败依赖临时文件清理并保留原目标；模板与确认标志可在 config.jsonc 手写，换行模板在运行时被拒。
- **其余 M9**：导入其余格式（reStructuredText/Org/MediaWiki/DokuWiki/Textile，1.x）、FR-IO-010 自定义导出菜单（矩阵归 M10）、NFR-PERF-037..041 性能门禁/TC-IO-014 未做；既有 PDF/图片/HTML SVG/M10/M8 待办未变。

## 第一百三十一轮：内置导入（reStructuredText/Org/MediaWiki/DokuWiki/Textile，1.x）

### 实现

| 位置 | 内容 |
|---|---|
| `service/import_common.h/.c`（新增） | 共享导入辅助：`yamd_import_error`、`yamd_import_line`（LF/CRLF）、`yamd_import_plain`（数字十进制/十六进制实体与 20 个命名实体解码）、`yamd_import_text`（Markdown 特殊字符转义）、`yamd_import_code_span`（按内容最大反引号串动态加长围栏并处理首尾空格/反引号填充）、`yamd_import_link`/`yamd_import_image`（`yamd_export_url_safe` 拒绝 javascript/vbscript/data，空/危险 URL 回退标签文本；含空格/括号 URL 用 `<...>` 包裹）、`yamd_import_finish_block`、`yamd_import_code_block`（语言清洗、动态围栏、补尾换行）。 |
| `service/import_rst.c`（新增） | reStructuredText：上/下划线标题（`= - ~ ^ " '` 六级）；`.. _name: url` 目标收集与 `` `label <url>`_ `` / `` `name`_ `` / `name_` 引用；`**`/`*` 强调；`:math:`/`:code:`/`:literal:`/`:sub:`/`:sup:`/`:strong:`/`:emphasis:` 角色；```` ``...`` ```` 字面、`` `...` `` 解释文本；`[name]_`/`.. [name]` 脚注；嵌套与有序列表（`#`/数字）；`code-block::`/`code::`、`math::`、`image::`/`figure::`（`:alt:`）、note/warning/tip/important/caution/attention/danger/error/hint 与 `admonition::`、未知指令跳过缩进体；缩进引用、`::` 字面块、分隔线、注释/目标/元数据跳过；实体解码。 |
| `service/import_org.c`（新增） | Org-mode：`*..******` 标题；`#+` 元数据/注释、`:PROPERTIES:`/`:LOGBOOK:` 抽屉跳过与 `:END:` 终止（上限 4096 行）；`#+BEGIN_SRC lang`/`EXAMPLE`/`VERSE`/`QUOTE`/`CENTER`/`COMMENT`/未知块收集与跳过；行内 `*` 粗体 `/` 斜体 `_` 下划线 `+` 删除线 `=`/`~` verbatim、`^`/`_` 上下标（`^{}`/`_{}`）、`[[url][desc]]`/`[[file:...]]`/裸图片路径、`[fn:name]` 引用与 `[fn:name]` 定义；嵌套/有序/`[ ]`·`[X]` 任务列表；表格（分隔行跳过、首行加粗）；`-----` 分隔线、行尾 `\\` 硬换行。 |
| `service/import_mediawiki.c`（新增） | MediaWiki wikitext：预处理剥离 `<!-- -->`（保留换行）与平衡 `{{...}}` 模板；`=..=` 标题；`''`/`'''`/`'''''` 强调；HTML 标签 b/strong/i/em/s/del/u/sub/sup/code/tt/math/nowiki/pre/ref/br（自闭合跳过，`<ref name=.../>` 复用）；`[[page|label]]`、`[[File:/Image:/文件:|alt]]`、Category 链接跳过；`[url label]` 与 `[url]`；命名/匿名 ref 与脚注定义；`* # ; :` 列表；`{| ... |}` wikitable（`|-`、`|+`、`!` 表头/`|` 单元格、属性 `|` 分离与 center/right/left 对齐）；缩进预格式化块；多行 `<pre>/<source>/<syntaxhighlight>/<blockquote>`；`__TOC__` 与魔术字跳过；分隔线；表头加粗改由单元格 `header` 标志驱动。 |
| `service/import_dokuwiki.c`（新增） | DokuWiki：`=`..`======` 标题；`**` 粗体、`//` 斜体、`__` 下划线、`''` 等宽、`~~` 删除线、`^` 上标、`,,` 下标；`[[url|label]]`/`[[page]]`、`{{img|alt}}` 媒体；`((footnote))` 脚注；`<code>/<tt>/<nowiki>/<del>/<s>/<u>/<sub>/<sup>/<b>/<strong>/<i>/<em>/<br>` 标签；`<code lang>`/`<file>` 块与 `<html>/<php>` 跳过；缩进栈嵌套列表与 `-` 有序列表；`|`/`^` 表格（首行加粗、对齐）；`>` 引用块；`----` 分隔线；反斜杠转义。 |
| `service/import_textile.c`（新增） | Textile：`h1..h6.` 标题与 `(.class)`/`{...}`/`[...]` 属性跳过；`p.`、`bq.`、`bc.`/`pre.`、`notextile.`、`fn<label>.` 块签名；行内 `*粗*`、`_斜_`、`??cite??`、`-删除-`、`+下划线+`、`^上标^`、`~下标~`、`@代码@`；`"label":url` 链接、`!url(alt)!` 图片、`[1]`/`[fn1]` 脚注引用；`*`/`#` 前缀嵌套列表（按深度缩进）；`|_. header |` 表头表格；`bq.` 续行块、`>` 引用块；`----` 分隔线；notextile 内容转义保留。 |
| `service/import.h/.c`（扩展） | 格式枚举新增 `YAMD_IMPORT_RST/ORG/MEDIAWIKI/DOKUWIKI/TEXTILE`；`yamd_import_format_for_path` 增加 `.rst/.rest/.org/.mediawiki/.wiki/.dokuwiki/.doku/.textile`（ASCII 不区分大小写）；`yamd_import_format_name/label` 返回 `rst`/`org`/`mediawiki`/`dokuwiki`/`textile` 与 `reStructuredText`/`Org`/`MediaWiki`/`DokuWiki`/`Textile`；`yamd_import_markdown` 分发到五个转换器。 |
| `shell/shell.c`、`CMakeLists.txt` | Open 选择器过滤器补充五格式扩展名；构建加入 `import_common.c` 与五个转换器源文件。 |
| `tests/suite_io.c` | 新增 **TC-IO-035（22 断言，RST）**、**TC-IO-036（18，Org）**、**TC-IO-037（19，MediaWiki）**、**TC-IO-038（16，DokuWiki）**、**TC-IO-039（14，Textile）**；TC-IO-029 扩充格式探测/名称/标签（48→66）；TC-IO-034 扩充文件分派与新标签导入（70→92）；断言锚定标题前缀、`ID: abc` 不泄漏、`<br>` 后继文本、`&#8212;` 多字节数字实体、`` `named`_ `` 目标引用与 Textile 分隔线 `\n\n---\n\n`。 |
| `tools/mutate/mutate109.py`（新增） | **169 条变异**：共享辅助 18、格式探测/名称/标签/分发 16、RST 28、Org 27、MediaWiki 29、DokuWiki 26、Textile 25；全部由对应 TC 用例捕获（0 绿；`org_end_block` 首轮因替换后参数未使用触发 C4100 构建失败，改为缩短 end_prefix 匹配长度后单独复跑捕获，最终 0 构建捕获）。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-IO-035（新增） | 22 | RST：上/下划线标题、强调/角色/链接/目标/脚注、嵌套与有序列表、code-block/math/note/image 指令、字面块、分隔线、注释与实体（`&#8212;` 多字节数字实体）。 |
| TC-IO-036（新增） | 18 | Org：标题/抽屉与元数据、行内强调/代码/链接图片/上下标、脚注、嵌套与任务列表、有序列表、src/quote/comment 块、表格与分隔线。 |
| TC-IO-037（新增） | 19 | MediaWiki：注释模板剥离、标题、引用强调、行内标签/公式/代码、内链外链图片、命名引用复用、嵌套列表、wikitable 对齐、pre/blockquote 块、TOC 与分类跳过。 |
| TC-IO-038（新增） | 16 | DokuWiki：标题、行内强调/代码/链接媒体/脚注/标签、嵌套列表、code/html 块、引用、表格与分隔线。 |
| TC-IO-039（新增） | 14 | Textile：带属性标题、行内强调/cite/上下标/代码/链接图片、脚注引用与定义、嵌套列表、表头表格、bc/bq/notextile 与分隔线。 |
| TC-IO-029（扩充） | 66 | 五新格式扩展名/名称/标签映射断言。 |
| TC-IO-034（扩充） | 92 | 五新格式文件分派与 Org 新标签导入。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **325 例 / 26040 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `-Werror` 测试目标全量与 ASan 全量 **325 例 / 26040 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate109.py` **169/169 条断言捕获**（0 green；首轮 16 条绿：9 条格式/名称断言归属用例写错（实际在 TC-IO-029）、3 条断言过松（`# Main` 匹配 `## Main`、`---\n\n` 匹配 `----`、`ID: abc` 未断言）、1 条未覆盖多字节数字实体、1 条变异等价（`target_len>=6` 仍成立）、1 条只测到冗余分支后的弱断言、1 条死字段（`mw_cell.header` 未用于加粗）；逐项修正后二轮全红；`org_end_block` 改为 `b - a - 1` 保持参数使用并单独验证捕获）。

### 已知限制

- **共享层**：命名实体仅 20 个常用 HTML 实体（不查完整 HTML5 表）；无 URI 规范化或协议补全；行内解析为单遍有限嵌套，不支持复杂嵌套强调；代码围栏不解析语言属性；无输入字节上限/嵌套深度上限（沿用调用方内存分配）。
- **RST**：仅常用指令子集（无 table/list-table、replace/include/raw 等）；`:role:` 仅 math/code/literal/sub/sup/strong/emphasis，未知角色回退普通文本；不支持多行指令选项（除 image `:alt:`）与字段列表/定义列表；不解析嵌套目标/匿名目标；引用块与字面块按缩进近似。
- **Org**：`#+NAME`/`#+CAPTION` 等关键字全部跳过；块仅 SRC/EXAMPLE/VERSE/QUOTE/CENTER/COMMENT；无 `#+BEGIN_EXPORT` 原样输出、无 org-babel 执行；只处理星号标题与单行段落，不处理脚注内联定义的多行内容；表格无跨列/合并/公式列；列表仅缩进归层。
- **MediaWiki**：模板整段删除而非展开，解析器函数/魔术字只识别少量；不加载 wiki 页面/文件页面；表格不支持嵌套表、`rowspan`/`colspan`；HTML 标签属性只识别表格对齐；`<gallery>`、`<timeline>` 等不处理；分类/跨语言链接丢弃；外部链接不补协议类。
- **DokuWiki**：不解析插件/包含语法（`{{page}}` 当普通媒体/文本）、无命名空间链接解析；表格无对齐/合并；`<file>` 块与 `<code>` 同处理无下载链接；脚注仅内联 `(())`；标题不生成锚点。
- **Textile**：块属性 `() {} []` 只跳过不应用（无 class/style/id/align）；表头仅 `_.`，无列对齐/跨列；不支持脚注续行复杂格式；链接 URL 终止于空白/`)`/`]`/`,`，不含括号平衡；不处理 `==` 等笔记标记；不解析 HTML 实体扩展。
- **其余 M9**：FR-IO-010 自定义导出菜单（矩阵归 M10）、NFR-PERF-037..041 性能门禁/TC-IO-014 未做；既有 PDF/图片/HTML SVG/M10/M8 待办未变。

## 第一百三十二轮：导出性能门禁（TC-IO-014 / NFR-PERF-037..041）与图片选区导出（TC-IO-040）

### 实现

| 位置 | 内容 |
|---|---|
| `service/pdf.c`（优化） | 1）每个 `pdf_font` 增加按 glyph id 索引的 `glyph_seen` 位图（`pdf_font_get` 按 `yamd_face_glyph_count` 分配、`pdf_ctx_free` 释放），`pdf_font_note` 的首次字形登记由线性扫描 `maps` 改为 O(1)；2）新增每导出 `pdf_glyph_cache`（1024 项直接映射，键 `cp` + 仅无字体链时的 mono 标志，缓存字体槽、嵌入标志、编码字节与每 em 步进），`pdf_emit_run` 一次解析字形并分块写入，保持与逐字符调用相同的字体/ToUnicode/定位结果；3）热路径 `pdf_emit_fill_cmd`/`pdf_emit_text_op` 改用栈缓冲定点格式化 `pdf_b_puts/pdf_b_u64/pdf_b_fixed` 后单次追加，替代每文本 run 的多次 `printf`；4）`pdf_page_for` 改为二分查找，`PDF_ITEM_FILL` 与 `PDF_ITEM_LINE` 仅遍历跨越的页范围，消除按页数线性扫描造成的 D-L 二次复杂度。 |
| `service/image_export.h/.c`（扩展） | `yamd_image_export_options` 新增 `size_t range_start, range_end`（0/0 整篇）；非空范围校验 `rs < re && re <= len`，失败报 `invalid image range`；范围起点回退到行首、终点扩到行尾换行，再只对切片解析/布局/渲染，严格模式与 Front Matter 跳过作用于切片；保留 16384px 最大高度与原有默认值。 |
| `shell/app.c` | 导出任务新增 `range_start/range_end`；`app_export_job_new` 在格式为 Image 且当前选区非空（`sel_start < sel_end <= len`）时捕获当前文档选区；worker 把范围传给 `yamd_image_export`，无选区时仍导出整篇。 |
| `tools/bench/export.c`（新增）、`CMakeLists.txt` | 新增 `yamd_export_bench <file.md> [runs] [font.ttf|-] [range_start range_end]`：按默认导出选项经公开服务入口加 `yamd_export_write_file` 原子写盘测量 HTML/PDF/PNG/JPEG/DOCX/ODT/RTF/ePub 的渲染与总耗时（中位/P95/最大，JSON 行），系统字体候选与应用一致，空图片缓存以输入目录为基目录；给定范围时 PNG/JPEG 渲染区间，其余格式仍测量整篇；每次删除临时输出。 |
| `tests/suite_perf.c` | 新增 **TC-IO-014（22 断言；开启计时判定 38 断言）**：从 `yamd_dataset` 生成 D-M/D-L（seed 1）；每个格式跑 3 次取中位数，校验输出签名/最小长度（PNG/JPEG 为固定选区范围 `[262089,264192)`，并在 D-M 与 D-L 之间比较哈希与长度以证明仅渲染切片），在 `PERF_TIMED && perf_timing_enabled()` 时按 NFR-PERF-037..041 判定；`YAMD_TEST_TIMING=0` 或消毒器下只跑 1 次并只保留结构校验。 |
| `tests/suite_io.c` | 新增 **TC-IO-040（40 断言）**：图片范围语义（行首/行尾扩张、与按整行导出逐字节一致、从 0 起范围、空/反向/越界/缺 end 报 `invalid image range`）及应用选区导出（先整篇导出，再用文档选区选中 `BBB` 经 Export 对话框导出 PNG，宽度 640、选区高度小于整篇一半、文件与直接 API 同范围输出逐字节相同）。 |
| `tools/mutate/mutate110.py`（新增） | **21 条变异**：PDF 定点格式化/文本定界/斜体/字形编码/分块/页查找/跨页线段 10、图片范围校验与切片 6、应用选区捕获与 worker 传递 5；全部由 TC-IO-003/004/005/021/040 捕获（0 绿、0 构建失败）。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-IO-014（新增） | 22 / 计时 38 | D-M 与 D-L 的 HTML/PDF/图片范围（PNG·JPEG）/DOCX/ODT/RTF/ePub 输出合法性与 NFR-PERF-037..041 耗时门禁，D-M/D-L 同一范围图片哈希一致。 |
| TC-IO-040（新增） | 40 | 图片范围切片行扩张/错误校验/逐字节等价，应用选区经后台导出仅输出选区。 |

### 实测（MSVC，`yamd_export_bench`，默认选项，SimHei，3 次中位总耗时）

| 格式 | D-M 实测 | D-M 门槛 | D-L 实测 | D-L 门槛 |
|---|---|---|---|---|
| HTML | 141.9 ms | ≤ 200 ms | 1085.5 ms | ≤ 2 s |
| PDF | 564.7 ms | ≤ 1 s | 5668.1 ms | ≤ 10 s |
| PNG（选区范围） | 57.3 ms | ≤ 500 ms | 56.7 ms | 仅选区/当前可见范围（≤ 500 ms） |
| JPEG（选区范围） | 27.3 ms | ≤ 500 ms | 23.8 ms | 仅选区/当前可见范围（≤ 500 ms） |
| DOCX | 147.6 ms | ≤ 500 ms | 1198.7 ms | ≤ 5 s |
| ODT | 114.9 ms | ≤ 500 ms | 2246.4 ms | ≤ 5 s |
| RTF | 135.4 ms | ≤ 500 ms | 1301.5 ms | ≤ 5 s |
| ePub | 105.1 ms | ≤ 700 ms | 1150.7 ms | ≤ 7 s |

- 优化前 D-L PDF 中位 **12.0 s**（超出 10 s），D-L 发射阶段约 7 s 随页数线性扫描；字形登记线性扫描 + 每字符缓存查询 + 每页扫描修复后 D-L PDF 降至 **5.7 s**，整篇 D-L PDF 仍约 99 MB 输出流。
- 整篇 D-M/D-L 图片导出仍因单图 16384px 高度上限报 `image is too tall`；图片门禁按选区/屏幕级范围测量（应用选区自动传入；范围按整行扩张，非像素级裁剪，无独立“仅可见范围”命令）。
- 复现命令：`yamd_dataset --kind D-M --seed 1 --out dm.md`（或 `D-L`），`yamd_export_bench dm.md 3 C:/Windows/Fonts/simhei.ttf 262089 264192`；`yamd_tests --filter TC-IO-014`（计时判定启用时 38 断言）。

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **327 例 / 26102 断言**（`YAMD_TEST_TIMING=0`，0 失败）；`TC-IO-014` 开启计时判定 **38 断言 0 失败**。
- Clang `-Werror` 全量 **327 例 / 26102 断言** 0 失败；ASan 全量 **327 例 / 26102 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate110.py` **21/21 捕获**（0 green）；开发中曾发现 7 条绿变异（未匹配的 `Q` 运算符、粗体 `Tr` 模式、小 fixture 字形 id 高位、移除 mono 键、重复字体登记无法经字形缓存到达、advance 只移动坐标而测试不检查坐标、跨页填充分支未被测试输入触发）与 1 条构建失败（改后 `hi_y` 未使用触发 C4189），已删除不可观测/等价变异并改为影响输出或裁剪范围的语义变异；最终 0 构建失败。

### 已知限制

- **图片导出**：单张图片仍受 16384px 高度上限约束，整篇 D-M/D-L 报 `image is too tall`；选区导出按行扩张（可能包含选区内外的整行），不支持像素级选区、多页/分片图片；选区捕获只在有非空文档选区时生效，无显式“导出当前可见范围”菜单项；应用选区测试只验证 PNG 默认选项。
- **PDF 优化**：PDF 内容流未压缩（D-L 输出约 99 MB），字体/页共享结构未进一步压缩；定点格式化对负零/平局舍入与 printf 的边界差异未单独建用例（当前只用非负坐标/颜色/字号）；字形缓存为 1024 项直接映射，冲突只影响速度不影响正确性。
- **性能门禁**：TC-014 的绝对阈值依赖本机与系统字体，CI 共享机通过 `YAMD_TEST_TIMING=0`/消毒器关闭计时判定；导出仍为整篇一次性后台任务（取消在阶段间轮询），未实现按块流式导出；AC-M9-3 各格式人工在参考软件中打开抽检仍未由自动化覆盖。
- **M9 剩余**：FR-IO-010 自定义导出菜单（矩阵归 M10，尚未做）；既有 PDF 切片硬切/字体映射、图片 WebP/AVIF、HTML SVG 字体/MathML、M10/M8 待办未变。

## 第一百三十三轮：PDF 内容流压缩与长图分片导出（TC-IO-041/042）

### 实现

| 位置 | 内容 |
|---|---|
| `core/zlib.h/.c`（新增） | 共享 zlib（RFC 1950/1951）写入器 `yamd_zlib_compress(raw, len, effort, &out, &out_len)`：effort 0 写 stored 块，1..100 写单 fixed-Huffman 块 + 贪心 LZ77（哈希链长 `16 + effort`），带 Adler-32；从 `core/png.c` 抽出，PNG 编码与 PDF 内容流共用。 |
| `core/png.c`（重构） | `yamd_png_encode` 改调 `yamd_zlib_compress`（quality > 50 用 `effort = quality`，否则 0），删除本地重复的 zlib/deflate 代码与不再使用的 `png_out_u8`；PNG 字节输出与旧实现一致。 |
| `service/pdf.c` | 页内容流长度 ≥ `PDF_CONTENT_COMPRESS_MIN`（256 字节）且 `packed_len + 16 < raw_len` 时以 `effort = 2` 压缩并写 `/Filter /FlateDecode`；压缩未显著变小或失败则保留原文；写页前轮询取消并置 `cancelled`。 |
| `tests/suite_io.c`（PDF 助手） | `io_pdf_load` 把每个 `/Filter /FlateDecode` 对象流解压回逐对象负载，并构造 `logical` 逻辑文档（保留头部、对象字典、`endobj`、xref/trailer/EOF）；`io_pdf_obj/page_content/page_text/has/count/min_text_y/find_obj` 透明读取解压后的操作符与文本。 |
| `service/image_export.h/.c` | 选项新增 `max_height`（0 为默认 16384；有效值 64..16384，否则 `invalid image max height`）；新增 `yamd_image_page`、`yamd_export_image_pages`（按像素行分片：每片独立画布、`origin_y = 片顶`、多片时 `viewport = 片高`，PNG/JPEG 逐片编码，可取消并清理）、`yamd_image_pages_free`、`yamd_image_page_path`（单片写原路径；多片 `<stem>-<index+1><ext>`，保留目录与最后一个扩展名）；`yamd_export_image` 调分片接口，多片时仍报 `image is too tall`，单片输出逐字节不变；`yamd_export_image_file` 保持单图语义。 |
| `shell/app.c` | 图片导出 worker 改用 `yamd_export_image_pages`，逐片 `yamd_export_write_file` 原子写盘；单片消息不变，多片把 `job->name` 记为 `<首片名> (+N more)`；写入失败/取消删除本次已写分片；其余格式分支不变。 |
| `tests/suite_io.c` | 新增 **TC-IO-041（14 断言）**：大页内容流含 `/Filter /FlateDecode`、原始 PDF 不再含明文文本与 ` Tj ET`、输出显著小于输入上界、测试助手解压后可检索首尾行且文本反解正确；**TC-IO-042（80 断言）**：`max_height` 非法值/空输出拒绝、单片与 `yamd_export_image` 逐字节相同、页路径命名与容量、多片（PNG）逐行拼回与整图逐字节相同（含跨片行/代码块背景）、单片接口对多片报 `image is too tall`、JPEG 分片魔数校验、应用导出 900 行代码块生成 `tall-1.png`（高 16384）/`tall-2.png`（更矮）且不写 `tall.png`、消息 `Exported tall-1.png (+1 more)`。 |
| `tools/mutate/mutate111.py`（新增） | **39 条变异**：zlib 头/块类型/字面量/长度/距离/Adler/effort 分发 13、PNG 质量分派 1、PDF 阈值/过滤器/压缩采用/指针/长度/写出 6、图片分片校验/页数/顶端/高度/编码/单图包装/输出重置/路径 12、应用 worker 分片写出/循环/命名/数据/消息 7；全部由 TC-IO-007/041/042 捕获（39/39，0 green，0 构建失败）。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-IO-041（新增） | 14 | PDF 内容流 FlateDecode 压缩、原始流无明文、解压后文本可反解、显著减小输出。 |
| TC-IO-042（新增） | 80 | 图片分片导出：选项校验、单页逐字节一致、多片逐行拼回整图相等（PNG/JPEG）、页路径命名、应用长文档多文件写出与消息。 |

### 实测（MSVC，`yamd_export_bench`，默认选项，SimHei）

| 指标 | 修改前 | 修改后 |
|---|---|---|
| D-M PDF 输出 | 18,692,260 B | 11,340,093 B（约 −39.3%） |
| D-L PDF 输出 | 99,212,123 B | 25,713,566 B（约 −74.1%） |
| D-M PDF 中位耗时 | 565 ms | 680–810 ms（effort 2，单次测得） |
| D-L PDF 中位耗时 | 5.67 s | 7.44 s（effort 2，单次测得） |

- 压缩降低文件体积但增加编码时间（D-L 增加约 1.7 s）；在宿主机繁忙时全部格式都会按比例变慢（复测一轮 D-L 所有格式约为空闲时的 1.8–2.3 倍，TC-IO-014 计时判定依赖主机负载，`YAMD_TEST_TIMING=0` 或消毒器下仍关闭阈值比较并保留结构与输出签名校验）。
- 复现：`yamd_dataset --kind D-M --seed 1 --out dm.md`（或 `D-L`），`yamd_export_bench dm.md 3 C:/Windows/Fonts/simhei.ttf 262089 264192`；`yamd_tests --filter TC-IO-014`。

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **329 例 / 26196 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `-Werror` 全量 **329 例 / 26196 断言** 0 失败；ASan 全量 **329 例 / 26196 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate111.py` **39/39 捕获**（0 green、0 构建失败）；首轮 `img_origin_y` 为绿，原因是 TC-IO-042 只用段落且 `fonts = NULL`，没有绘制任何前景填充，分片偏移不可观测；在 fixture 中加入围栏代码块（主题代码背景填充）后，跨片渲染位置变化可由逐行拼回比较捕获。

### 已知限制

- **PDF 压缩**：只实现 fixed-Huffman + 贪心 LZ77（无动态 Huffman/最优解析/预置字典），effort 2 换取速度；小于 256 字节或未明显变小的内容流保持原文；D-L PDF 仍约 25.7 MB（页文本为十六进制字形编号，未做流级对象去重或图像重压缩）；压缩增加约 1.7 s/D-L。
- **图片分片**：按像素行切分，可把一行文字或代码行切到相邻两张图的两半，不按块边界避让；分片文件彼此独立、无拼接元数据或 HTML 容器；应用对话框未暴露自定义 `max_height`（固定 16384），多文件命名固定 `<stem>-N<ext>`；应用侧测试只覆盖 PNG，JPEG 分片只校验魔数未解码像素。
- **既有与剩余**：选区/可见范围导出仍按整行扩张而非像素级裁剪，且无独立“仅导出当前可见范围”菜单项；AC-M9-3 参考软件人工抽检仍未自动化；FR-IO-010 自定义导出菜单归 M10 尚未做；既有 PDF 切片硬切/字体映射、图片 WebP/AVIF、HTML SVG 字体/MathML、M10/M8 待办未变。

## 第一百三十四轮：可见范围导出与选区像素级裁剪（TC-IO-043/044）

### 实现

| 位置 | 内容 |
|---|---|
| `service/image_export.h/.c` | 选项新增 `crop_selection` 与 `YAMD_IMAGE_EXPORT_SELECTION_PADDING`（4 px）。设置范围且 `crop_selection` 非零时，沿布局树累加坐标计算选区像素包围盒：`YAMD_BOX_RUN` 按与渲染选区相同的源码→文本映射与字素簇步进求选中簇的水平跨度；`YAMD_BOX_IMAGE`/`CHECKBOX`/`TEXT` 与选区相交时计入整个盒；包围盒外扩 4 px 并向左右/上下画布夹紧，分片高度改按裁剪高度计算；渲染时以 `origin_y = 裁剪顶 + 片顶`、根 x 偏移 `PADDING − 裁剪左`、画布宽为裁剪宽，仅绘出裁剪区域；无任何绘制内容相交时回退未裁剪整行切片；无范围时忽略该标志。 |
| `shell/doc_view.h/.c` | 新增 `yamd_doc_view_visible_range(view, &start, &end)`：按 `[scroll_y, scroll_y + viewport)` 与 lazy 索引的块顶/块高二分求首个底部越过视口顶与首个顶部越过视口底的块，返回这些块源码范围的最小起点/最大终点；图片未加载/无块/视口为空返回 0。 |
| `core/cmd.h/.c` | 新增命令 `YAMD_CMD_EXPORT_VISIBLE`（名称 `export-visible`，File 菜单标签 `Export visible range...`，无默认快捷键，不修改文档）。 |
| `shell/shell.h/.c` | 新增 `shell.export_visible` 标志；正视口导出模式下在 Export 对话框选项区显示 `Visible range only...` 提示；Close 按钮清标志；Esc/自带关闭后在下一次对话框构建或关闭分支清标志；普通 Export 命令将标志置 0。 |
| `shell/app.c` | `YAMD_CMD_EXPORT_VISIBLE` 打开同一 Export 对话框并置位标志；`app_export_job_new` 消费标志，调用 `yamd_doc_view_visible_range` 后只把该源码切片复制进任务快照（不可用时设 `No visible range to export` 并清理），可见模式忽略当前选区；普通图片选区捕获额外设置 `job->crop_selection = 1` 并传入 worker；`app_export_start`/外部命令/同步导出保留 job 新建时设置的可读错误消息。 |
| `tests/suite_io.c` | 新增 **TC-IO-043（40 断言）**：无字体 fixture 下对比未裁剪整行图与裁剪图的像素子矩形（内边距 4 px、允许画布填充舍入 1 px）、部分选区 `CO`/`OC` 宽度一致且窄于整段、代码块两处行内代码跨选区、隐藏标记回退整行、图片盒计入包围盒、无范围忽略裁剪。更新 **TC-IO-040（44 断言）**：应用选区导出自动请求裁剪，宽度小于 640、高度小于整篇，并与直接裁剪 API 逐字节相同；未裁剪模式仍宽 640。新增 **TC-IO-044（78 断言）**：空索引无范围、滚动前后可见范围随视口变化并用 lazy 块顶/块高独立核对首末块范围、File 命令标签/名称、可见 HTML 仅含可见段且包含最末可见块文本、普通导出恢复整篇、可见图片不被选区裁剪、Esc/Close/关闭残留清理标志、空文档报错且不写文件。 |
| `tests/suite_wys.c` | 菜单/快捷键命令遍历计数更新为 44，并为新命令断言对话框打开且可见标志置位、普通 Export 标志清零。 |
| `tools/mutate/mutate112.py`（新增） | 最终 **39 条变异**：选区裁剪范围/标志/包围盒/簇跨度/盒遍历/裁剪矩形与渲染偏移 20、应用裁剪捕获与传递 2、可见范围二分/首末块/边界/错误 5、命令元数据 2、对话框与 worker 标志生命周期/快照/选区隔离/错误消息 9 等；全部由 TC-IO-040/043/044 捕获（39/39，0 green，0 构建失败）。开发中首轮 12 条绿与 1 条构建失败经 fixture/断言收紧与代码/变异修正后全红。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-IO-043（新增） | 40 | 选区字符包围盒像素级裁剪、部分选区、跨行内代码、隐藏标记回退、图片盒、无范围忽略。 |
| TC-IO-044（新增） | 78 | 精确视口可见块范围、可见导出命令与对话框、HTML/图片仅含可见块、选区隔离、正常导出恢复、Esc/Close/残留清理、空文档错误。 |
| TC-IO-040（更新） | 44 | 应用选区自动裁剪与直接 API 逐字节一致，未裁剪仍全宽。 |
| TC-WYS-017（更新） | 1971 | 菜单栏全部 44 个命令经真实菜单与直接调用一致。 |

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **331 例 / 26358 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `-Werror` 全量 **331 例 / 26358 断言** 0 失败；ASan 全量 **331 例 / 26358 断言** 0 失败、无消毒器报告。
- `tools/mutate/mutate112.py` **39/39 捕获**。首轮 41 条中 12 条绿（另 1 条因未使用变量触发 `/W4 /WX` 构建失败）：裁剪 fixture 只有单个代码 run/单行导致 min/max 与纵向裁剪及 `ts=0` 不可区分，改为折行文档 + 两个行内代码区间 + 中段选区 `OC` 并收紧偏移搜索；`origin_y + 1` 被 ±2 偏移容差吸收；图片盒断言误用 `<320` 而完整宽度是 200；可见范围初版用 `yamd_lazy_visible_range`（含上下文屏幕）而不是严格视口，测试据此改为按 lazy 块顶/块高独立核对；对话框标志清理用多帧检查掩盖了同帧清理分支，改为单帧后立即断言并补关闭残留清理；删除 2 条等价/冗余变异后 39 条全部由测试捕获。

### 已知限制

- **选区像素裁剪**：包围盒按布局 run 盒/字素前进宽度加 4 px 内边距计算（非扫描实际墨迹），多行选区取外接矩形并包含行间空白与完整行内代码/图片盒背景；仅隐藏标记选区回退整行全宽；裁剪后不再重排/换行，分片仍按裁剪高度继续切分；图片盒与任务复选框按整盒计入。
- **可见范围导出**：范围由与视口相交的顶层块决定（块内超出视口的行仍包含），按源码块/行切片，不按像素裁剪；可见模式复用到全部导出格式的快照切片，因此 PDF 页码/书签、HTML 独立文档等均从切片起算；空文档/索引未建立时报 `No visible range to export`；无独立“可见范围只有选区”组合模式（可见模式忽略选区）。
- **剩余**：AC-M9-3 各格式在参考软件中的人工抽检未自动化；FR-IO-010 自定义导出菜单（矩阵归 M10）未做；既有 PDF 切片硬切/字体映射、图片 WebP/AVIF、HTML SVG 字体/MathML、M10/M8 待办未变。

## 第一百三十五轮：自定义导出菜单（FR-IO-010）与 AC-M9-3 抽检包（TC-IO-045）

### 实现

| 位置 | 内容 |
|---|---|
| `service/io.h/.c` | 新增 `yamd_export_menu`（`order[9]`/`shown[9]`/`label[9][64]`）与 API：`yamd_export_menu_init`（默认全部显示、enum 顺序、内置标签）、`normalize`（修复非排列顺序与 shown 归一）、`is_shown`、`label`（自定义优先）、`clean_label`（去首尾空白、拒绝控制字符、长度 ≤63）、`set_label`、`move`（相邻交换并检查边界）、`set_order`（逗号分隔格式名，去空白/去重/忽略未知，未列出的格式保留在末尾并隐藏）、`order_string`（仅输出显示项、容量检查）。 |
| `service/settings.h/.c` | 新增 `export_menu` 字段；加载 `export_menu_order` 与 `export_menu_label_<格式>`（未知键忽略；非法标签忽略并回退内置标签，不拒绝整个配置文件）；保存时写 `export_menu_order` 与全部 `export_menu_label_*`（空字符串表示默认）。 |
| `core/cmd.h/.c` | 新增 `YAMD_CMD_EXPORT_LAST`（`export-last`，"Export with last settings"）与连续 9 个格式命令 `YAMD_CMD_EXPORT_HTML`…`YAMD_CMD_EXPORT_MEDIAWIKI`（`export-html`…`export-mediawiki`），以及 `YAMD_CMD_MENU_EXPORT`、`YAMD_CMD_AVAIL_EXPORT_ITEM`、`yamd_cmd_export_format`/`yamd_cmd_for_export_format`；Export 菜单固定项组 1、格式项组 2。 |
| `shell/shell.h/.c` | 新增 `shell.export_menu` / `preferences_export_menu` 与 `yamd_shell_set_export_menu`（规范化后安装）；菜单栏新增 Export 菜单：固定项后按 `export_menu.order` 生成可见格式项并跳过隐藏项，`build_cmd_item` 使用自定义标签；`cmd_disabled` 处理 `EXPORT_ITEM`；导出对话框左侧格式列表按顺序/自定义标签/显隐生成；Preferences Export 页新增九行编辑器（Show 复选框、标签输入、Up/Down 按钮；移动延迟到循环结束后应用，避免重复作用域 id 在渲染循环内重复触发）。 |
| `shell/app.c` | 启动加载配置后同步 shell 菜单；导出对话框打开时若上次格式已被移除则选第一个显示项；`app_export_last_start` 统一对话框按钮与 `export-last` 命令（应用 Front Matter、目标不存在直接写默认导出目录、存在则开选择器）；`app_export_format_start` 处理格式菜单项（校验显隐、强制该格式、校验主题、打开选择器并 `remember=1`）；新增命令分发；Preferences 打开复制工作副本，保存时校验/清理九项标签、写回配置并把菜单同步到 shell；隐藏项命令返回 `Export item is hidden`。 |
| `tests/suite_io.c` | 新增 **TC-IO-045（328 断言，L5）**：菜单模型/标签清理/排序/顺序字符串/归一；命令表名称/标签/菜单/组/可用性/修改属性与映射；配置文件顺序/标签/非法/未知/保存回读；启动后 shell 同步、隐藏项拒绝、快捷键 `export-pdf` 触发、格式项保存 PDF 并记忆、`export-last` 直接写默认目录与已存在回退选择器；偏好 Export 页 Down/Show/标签/非法标签拒绝后重开/保存写回与实时生效；导出对话框顺序/标签/移除与首个可见回退；真实 Export 菜单顺序与移除。 |
| `tests/suite_wys.c` | TC-WYS-017 遍历命令数 44→54，补充 `export-last` 与 9 个格式命令的直接/菜单一致断言。 |
| `tools/verify/export_samples.c`、`tools/verify/ac_m9_3_fixture.md`、`tools/verify/ac_m9_3.py`（新增） | AC-M9-3 抽检包：`yamd_export_samples <md> <out> [font]` 导出 HTML/PDF/PNG/JPEG/DOCX/ODT/RTF/ePub/LaTeX/MediaWiki；Python 脚本生成彩色 PNG、复制 fixture、调用样例工具，用标准库独立校验 HTML 解析/PDF xref 与 Flate 文本流/PNG CRC+反滤波/JPEG 标记/DOCX·ODT·ePub ZIP+XML/RTF 括号与字段/LaTeX 括号与环境栈/MediaWiki 标记，检测 Edge/LibreOffice/pandoc/XeLaTeX/Calibre/poppler 时自动调用，生成 `report.md`/`report.json` 与人工清单；CTest 可选注册 `yamd_ac_m9_3`（找到 Python 时）。`docs/verification/ac-m9-3.md` 记录本次结果。 |
| `tools/mutate/mutate113.py`（新增） | **57 条变异**：io 菜单模型 18、settings 读写 7、cmd 表/映射 7、shell 菜单/可用性/对话框/偏好 10、app 导出流程/偏好/启动 15；全部由 TC-IO-045 捕获（57/57，0 green、0 构建失败）。开发中修正 5 条常量条件构建失败（改运行期条件）与 6 条首轮绿（补真实菜单/对话框顺序、已保存菜单打开偏好、标签键偏移、容量变异），详见 lessons。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-IO-045（新增） | 328 | 导出菜单模型、配置键、命令与快捷键、隐藏拒绝、`export-last` 直写/回退、偏好页编辑保存、对话框与真实菜单顺序/标签/显隐。 |
| TC-WYS-017（更新） | 2320 | 全部 54 个菜单命令经真实菜单与直接调用结果一致。 |
| CTest `yamd_ac_m9_3`（新增） | 33 自动检查 | 十份产物存在与独立结构校验；可用参考工具（本机 Edge headless 渲染 HTML）；缺失参考工具记 SKIP。 |

### AC-M9-3 抽检结果

- 命令：`python tools/verify/ac_m9_3.py --samples build/bin/yamd_export_samples.exe --out out/ac-m9-3`（CTest：`ctest --test-dir build -R yamd_ac_m9_3 --output-on-failure` 通过，4.58 s）。
- 33 项自动检查 0 失败、12 项 SKIP（本机无 LibreOffice/pandoc/XeLaTeX/Calibre/poppler，PDF 无外部阅读器渲染工具）。独立校验全部 10 个产物通过；Edge headless 渲染 HTML 并核对 DOM 文本通过；PNG（900×982，58,197 B）与 JPEG（900×982，59,833 B）由抽检人打开目视确认标题/行内格式/列表/表格/代码高亮/公式/流程图/图片排版正常。PDF 9,766,330 B（嵌入 SimHei，2 页，22 对象，ToUnicode，图片 XObject）经独立 xref/流解析通过。
- 参考软件人工确认状态：DOCX/ODT/RTF（Word/LibreOffice）、ePub（Calibre）、LaTeX（XeLaTeX）、MediaWiki 在本机没有对应软件，脚本明确标记 SKIP 并输出人工清单，未记为通过；详见 `docs/verification/ac-m9-3.md`。

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **332 例 / 27075 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `--target yamd_tests` 全量 **332 例 / 27075 断言** 0 失败（完整 `--parallel` 构建中 `yamd.exe` 的 WinMain 链接失败为既有环境/配置问题，不在本轮变更范围）。
- ASan `--target yamd_tests` 全量 **332 例 / 27075 断言** 0 失败，无消毒器报告；首次全量运行中 TC-IO-012 两条绝对时间（<2s）断言在重负载下偶发失败，隔离重跑与第二次全量均通过，属于已有计时断言的环境波动。
- `tools/mutate/mutate113.py` **57/57 捕获**（0 green、0 构建失败）。
- CTest `yamd_ac_m9_3` 通过；`out/ac-m9-3/report.md` 生成。

### 已知限制

- **导出菜单**：格式项命令使用全局保存的导出选项（同一组 `export_opts`，仅强制 format），不按格式分别记忆选项；自定义标签只影响 Export 菜单与导出对话框列表，Preferences Shortcuts 页仍显示命令表内置名；隐藏项的快捷键仍会返回命令但 `yamd_app_command` 拒绝并提示 `Export item is hidden`（不会导出）；`export-last`/格式项需要 Front Matter 的合法值，非法值按既有规则回退；Preferences Export 页九行列表在 140px 滚动区内需滚动查看全部行。
- **AC-M9-3**：自动化只覆盖独立结构/解析与可用参考工具；Word/LibreOffice/Calibre/XeLaTeX/MediaWiki 的目视抽检仍需在装有对应软件的机器完成并签字；`yamd_export_samples` 使用默认导出选项（PDF 嵌入系统 SimHei 导致 9.7 MB；图片 900px 宽；HTML 使用内置示例 CSS），不代表所有选项组合；PDF 9.7 MB 为嵌入完整中文字体所致；PNG 中上下标字形受系统字体覆盖限制（夹具行内 `H~2~O`/`x^2^` 在图片导出中显示为替代字形）。
- **既有**：PDF 切片硬切/字体映射、图片 WebP/AVIF、HTML SVG 嵌字体/MathML、M10/M8 其余待办（主题选择、语言、拼写、渲染时智能标点、Emoji 补全等）未变。

## 第一百三十六轮：高 DPI 文本发虚与字形缓存扩容闪退（TC-VIEW-005/006）

### 问题与根因

- **文字发虚**：`yamd_doc_view_paint` 把按设备像素渲染好的文档画布纹理按逻辑矩形 `(x,y,w,h)` 交给 CUI；CUI 用 `ui->scale` 把矩形映射到物理像素后做双线性采样。高 DPI（用户为 200%，另覆盖 125%/150%）或画布矩形/尺寸含小数时，物理矩形起点或尺寸与纹理像素尺寸不重合（纹理尺寸是 `round(w*scale)×round(h*scale)`，而四边形宽度是 `w*scale`），每个像素都取相邻纹素的加权平均，整页文字和色块边缘发虚。新测试在修复前发现 100%/125%/150%/200% 下分别有 554/64/756/1110 个像素与视图画布不一致。
- **突然自动关闭**：`core/glyph_cache` 的快捷 memo 保存 `yamd_glyph_slot`，其中 `bitmap` 指向槽表数组内的 `entry->bitmap`。`cache_rehash` 扩容时只把 entry 复制到新槽表并释放旧槽表，`generation` 只在 `cache_clear` 增加，未在 rehash 增加；memo 命中后继续返回指向已释放旧槽表的指针。README.md 这类含 384 个以上（字形, 字号）组合的大文档在打开/滚动触发首次扩容后再画前面出现过的字形即读取已释放内存（ASan：`yamd_canvas_glyph_sheared` heap-use-after-free，free 自 `cache_rehash`），发布构建中表现为随机/突然退出。

### 实现

| 位置 | 内容 |
|---|---|
| `shell/doc_view.c` | 绘制文档画布纹理前把逻辑矩形对齐设备像素：`px0 = floor(x*scale+0.5)`、`py0 = floor(y*scale+0.5)`，以 `px0/scale, py0/scale, pw/scale, ph/scale` 调用 `yamd_ui_image_paint`（`pw=floor(w*scale+0.5)` 等），使 CUI 映射出的物理矩形与纹理 1:1，双线性采样落在纹素中心。 |
| `core/glyph_cache.c` | `cache_rehash` 释放旧槽表时 `cache->generation++`，与 `cache_clear` 一样让全部直接映射 memo 失效；下一次查询在原槽表/新表重新定位并返回新 `&entry->bitmap`。 |
| `tests/suite_view.c` | 新增 **TC-VIEW-005（32 断言）**：1.0/1.25/1.5/2.0 缩放，矩形位置与宽高均带小数（7.3, 5.6, 300.5, 200.25），读回 UI 帧缓冲逐像素与视图画布比对（同时断言画布尺寸取整）；修复前 4 个缩放全部失败，修复后 0 差异。新增 **TC-VIEW-006（405 断言）**：用合成字体面按不同 (字形, 字号) 填到跨过 512 槽表 3/4 扩容（并避开初始字形的 memo 槽，保证 memo 仍存在），扩容后重查原字形必须返回新表位图地址（与旧地址不同）、像素/原点不变且不增加 miss；回退失效行或扩容丢条目均失败。 |
| `tools/mutate/mutate114.py`（新增） | **9 条变异**：画布对齐（x/y 截断、保留小数、不取整起点的两种写法、宽/高沿用逻辑值）6、字形缓存（去掉 rehash generation、扩容丢条目、memo generation 条件反转）3；全部由 TC-VIEW-005/006 捕获（9/9，0 green、0 构建失败）。 |

### 用例

| 编号 | 断言 | 覆盖点 |
|---|---|---|
| TC-VIEW-005（新增） | 32 | 100%/125%/150%/200% 且矩形位置、宽高带小数时窗口像素与文档画布逐像素一致。 |
| TC-VIEW-006（新增） | 405 | 字形缓存跨扩容后重查早先字形返回新槽有效位图、像素与原点一致、扩容保留条目且无额外 outline miss。 |

### 验证

- ASan 复现：修复前 `build-asan/bin/yamd_open_bench README.md 1 1080 720` 报 `heap-use-after-free`（`yamd_canvas_glyph_sheared` ← `ren_draw_glyphs`，freed by `cache_rehash`）；修复后同一命令通过（`ready_min_ms` 约 583 ms，ASan 下无报告）。
- MSVC 全量构建 0 警告；`yamd_tests` **334 例 / 27512 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `--target yamd_tests` **334 例 / 27512 断言** 0 失败。
- ASan `--target yamd_tests` 全量 **334 例 / 27512 断言** 0 失败（见下方验证记录更新），无消毒器报告。
- `tools/mutate/mutate114.py` **9/9 捕获**（修正 2 条因删除变量触发 C4189 的构建失败变异为保留小数坐标的行为变异）。
- 实际运行验证：`yamd.exe --new-window README.md --trace` 独立进程运行 35 秒未退出（约 2900 帧，帧耗时 <1.3 ms）；`yamd_open_bench README.md`（含跳到文末再回顶部）在 ASan 下通过；高 DPI 对齐由像素级测试覆盖。

### 已知限制

- 文档画布对齐以整设备像素为边界：逻辑矩形与非整数物理尺寸最多产生不足 0.5 设备像素的位置取整差异（画布内部文本仍以 `w×h` 逻辑宽度排版，CUI 采样 1:1 显示纹理像素，不重排）；鼠标命中/滚动仍使用原逻辑矩形，未修改 CUI 坐标。
- 字形缓存仍保留 512 项直接映射 memo（冲突只影响速度），字形栅格仍为无 hinting 灰度覆盖（边缘抗锯齿）、无 ClearType 子像素渲染；200% 下字体笔画比系统 ClearType 略软属于现有自研栅格器的能力范围，本轮修复的是整页纹理被双线性重采样造成的系统性发虚。
- 真实窗口交互（拖动窗口跨不同比例显示器）未做截图验收；本轮以软件渲染帧缓冲逐像素断言覆盖 4 档缩放。

## 第一百三十七轮：表格悬停控件重做与悬停保持（TC-TBL-012）

### 问题与根因

- **`+`/`−` 图标不美观**：行/列头删除按钮使用 `CUI_BUTTON_DANGER` 实心变体，列头按钮又沿用了 30pt 的 SM 高度、宽仅 20pt，红色按钮被画成竖长胶囊，与旁边透明底的黑色加号完全不同风格；行头在短行里被压成 20×15.8 的扁胶囊。工具栏卡片高 26pt 却放 30pt 的默认按钮，按钮底部溢出卡片 7pt；八个灰色填充按钮 + 整块红色 Delete table 显得笨重。
- **鼠标还没到按钮就消失**：`update_table_hover` 只在指针正好落在上一帧的工具栏/行头/列头矩形内时保持悬停，且工具栏记录高度 26pt 小于实际按钮 30pt。指针从单元格移向按钮要穿过卡片之间的间隙（2–4pt）或按钮超出 overlay 的 7pt 底边，中间任意一帧不在这些矩形内就把 `table_hover_valid` 清零，控件随即消失。此外整块表格也在“表格+控件”包围盒里，若简单在包围盒内提前返回会让指针在单元格间移动时不再更新目标行列。

### 实现

| 位置 | 内容 |
|---|---|
| `shell/shell.c` | 新增 `table_hover_bridge`：取悬停表格矩形与可见工具栏/行头卡片/列头卡片的包围盒并外扩 `TABLE_HOVER_BRIDGE 8pt`；`update_table_hover` 改为**先对指针做表格单元格命中**（在表格上始终实时更新目标行/列），未命中表格时才用包围盒冻结上次目标，离开包围盒立即清零；模态/只读仍先清空。 |
| `shell/shell.c` | 行/列头重做为浮动卡片：`table_head_card`（`CUI_COLOR_SURFACE` 底、1pt 边框、圆角 10、`CUI_ELEVATION_RESTING` 阴影、内边距 1pt、间距 2pt），按钮 `table_head_button_opts` 统一 20×20 方形、`CUI_BUTTON_GHOST`、SM 图标 14pt；删除仅设 `CUI_COLOR_DANGER` 染红图标，不再用实心 Danger 变体。行卡竖排（22×44）居中于悬停行、靠页面左侧留白钳制不盖住单元格左拖拽条；列卡横排（44×22）居中于悬停列，桌面上方放不下“列卡+工具栏”时改放表格下方；两卡记录矩形改为整张卡片的窗口矩形。 |
| `shell/shell.c` | 工具栏重做为 640pt 居中浮动卡片（`TABLE_TOOLBAR_H 30`、圆角 10、`CUI_ELEVATION_RAISED` 阴影、内边距 3pt、间距 2pt），宽度取 `min(640, canvas_w - 4)` 并居中于表格；按钮 `table_toolbar_action` 为 SM 高 24pt 的 ghost 按钮，删除项（Delete row/Delete column/Delete table）仅文字染红；`table_toolbar_divider` 在三处插入 1×16pt 竖线分组（对齐 \| 行操作 \| 列操作 \| 删除表格）；overlay 矩形与卡片完全一致，包住全部按钮；工具栏上下放置与列卡叠放规则保持并同步用新高度。 |
| `tests/suite_table.c` | 更新 TC-TBL-009（行头按钮改为 20×20 方形卡、按行中心对齐、允许短行上下各约 5pt 超出且不越过表格左缘）与 TC-TBL-011（高 DPI 下四档缩放按钮逻辑尺寸均为 20×20，间隙 ≤3pt、边缘命中与间隙不触发仍成立）。新增 **TC-TBL-012（140 断言）**：① 1pt 步进滑行（每步一帧）从单元格到行头加号、列头减号、工具栏 Delete column 按钮并原路返回，经过所有间隙与卡片内边距时悬停目标/三处控件均不丢失；② 样式：行/列头按钮均为 20×20 方形、卡片矩形包住按钮；八个工具栏按钮全部落在 `30pt` 卡片内且高度 ≤ `h-2`；工具栏宽 640 < 表宽 752 且水平居中；渲染帧缓冲后，行头加/减按钮背景像素相同且非红、工具栏 Left 与 Delete table 背景都等于卡片表面（ghost 非灰底 chip）、红像素只出现在删除图标/文字的小块区域（<35% 按钮面积）而加号/对齐/行头加号无红；③ 指针移出包围盒立即隐藏；④ 五段段落后的表格（工具栏在列卡上方、列卡在表格上方）从单元格斜向滑到 Delete table 按钮不丢，点击确能删表并撤销恢复；⑤ 八列表格悬停最右列并滑到其列头删除按钮不丢，覆盖右缘列卡。 |

### 变异

`tools/mutate/mutate115.py`（新增）：**20 条全部捕获（20/20，0 green、0 构建失败）**。覆盖包围盒桥接（整体禁用、漏工具栏、漏行头、工具栏高度只算 1pt）、离开不隐藏、桥接内跳过单元格命中（对应本轮修复的“目标不更新”回归）、行头尺寸/内边距/高度/删除实心红/删除不红/上报卡片宽、列头上报高度、工具栏 ghost→灰底 secondary、按钮高 30、卡片高 26、卡片宽 800、宽度改成表宽、删除实心红/不红。首版用“表格宽减半/列头宽减半”两条变异为等价（包围盒另由工具栏与列头/表格覆盖，测试不可观测），已替换为工具栏纵向扩展截断与其他行为变异并复跑 20/20。

### 验证

- MSVC 全量构建 0 警告；`yamd_tests` **335 例 / 27656 断言**（`YAMD_TEST_TIMING=0`，0 失败）。
- Clang `--target yamd_tests` **335 例 / 27656 断言** 0 失败。
- ASan `--target yamd_tests` 全量 **335 例 / 27656 断言** 0 失败，无消毒器报告。
- `tools/mutate/mutate115.py` **20/20 捕获**。
- 渲染帧目视核对：800×600 下工具栏为居中白底细边圆角卡片、ghost 文字按钮与分隔线、删除项红字；行/列头为 22×44 / 44×22 白色圆角小卡，黑色加号与红色减号，无红色胶囊。

### 已知限制

- 悬停保持依赖包围盒：指针在表格与控件包围盒内的空白处（例如工具栏上方与表格同宽的空白带）仍保持控件显示，离开包围盒立即隐藏；卡片阴影不扩展命中区（命中矩形为卡片本体）。
- 行头卡片高 44pt 会超出默认单行行高（33.6pt）上下各约 5pt，但只位于页面左侧留白内，不遮挡表格或相邻行内容；页面左边距很窄时行卡仍会被钳到画布边缘并可能压住表格左缘（与旧版窄边距行为一致）。
- 工具栏固定最小宽 640pt（八项英文标签 + 分隔线约 628pt）；窗口宽度小于 644pt 时卡片按画布宽度收缩，按钮可能溢出卡片右缘（现有布局约束，未做换行或图标化）。
- 工具栏按钮仍为英文文字按钮（无对齐/行列操作图标可用的 CUI 图标集受限）；仅组内 ghost 与分隔线、红字删除样式重做，未新增可切换的选中态（当前列对齐状态未显示为选中按钮）。

## 第一百三十八轮：偏好设置对话框溢出与页面主体滚动（TC-PREF-004）

### 问题与根因

- **Image 页按钮超出边界**：CUI 模态面板高度上限为 `vh - 48`，但对话框内容并不滚动也不裁剪；页面内容高于上限时面板停在最大高度而子节点继续向下排。900×700 下实测 `Preferences` 面板 y=24..676，Image 页 Close/Save 在 y=667.5..703.5（超面板底 27.5pt、超窗口底 3.5pt）；720×520 等较小逻辑高度下更严重。
- **Export 页显示不全且没有滚动条**：Export 页字段 + 9 行菜单编辑器（旧为 140pt 内嵌滚动区）加上页脚总高超过窗口；外层页面主体不可滚动，内嵌滚动条又只在滚轮/悬停时短暂显示，用户看到内容被截断且无滚动条。
- **标签页越出对话框**：九个标签页实测宽 654.2pt，而 640pt 对话框内宽只有 592pt，`tabs` 右侧超出面板 38pt。

### 实现

| 位置 | 内容 |
|---|---|
| `third_party/cui/include/cui/cui.h`、`src/cui_internal.h`、`src/cui_widgets.c` | 本地扩展 `cui_scroll_opts.always_bar` + `cui_scroll_state.always_bar`：`cui_scroll_begin` 记录该选项，`cui__scroll_begin_ex` 在内容溢出（`max_y > 0.5`）时 `show` 恒为真，滚动条 thumb 不再只靠最近活动/悬停出现；无溢出时仍隐藏。 |
| `shell/shell.h`、`shell/app.c` | 新增 Preferences 页面主体测量状态 `preferences_body_need`（上一帧自然内容高）、`preferences_body_page`、`preferences_body_ready`；`YAMD_CMD_PREFERENCES` 打开时重置为 `-1/0/0`，保证首次与重新打开都从完整预算开始。 |
| `shell/shell.c` `build_preferences_dialog` | 对话框宽度 640→**720pt**（内宽 672pt 容纳 654pt 标签条）。标签页之后包入 `cui_scroll_begin`（id `preferences-body`，`always_bar=true`、`fade_edges=true`、高度 `body_h`），内部列 `preferences-body-content`（`gap=12`、`pad_right=10` 留出滚动条槽）。`body_h`：面板上限 `vh-48`，扣除面板上下内边距 48、标题 24、三处 16pt 间距 48、页脚 44 与上一帧实测标签高 `tabs_h`，得到本轮主体上限 `max_body = vh - 48 - (164 + tabs_h)`（钳最小 60）；页面切换时重置滚动到顶部、丢弃旧页测量并用满额上限；之后按上一帧 `preferences-body-content` 高度取 `min(need, max_body)`，短页自动收紧、长页占满预算。页脚固定为面板最后子节点，始终留在面板与窗口内。 |
| `shell/shell.c` `pref_page_export` / `pref_page_shortcuts` | 去掉两处内嵌固定高度滚动区：导出菜单九行改为普通列 `export-menu-list`（`gap=6`），快捷键列表改为 `shortcuts-list`（`gap=6`），统一由页面主体单一滚动条滚动，避免与外层滚动条重叠；Export 页编辑保存逻辑不变。 |
| `tests/suite_settings.c` | 新增 **TC-PREF-004（43 断言）**，800×520 逻辑窗口：General 短页主体按内容收紧、无溢出且滚动条槽像素为 0；Image 页面板与页脚全部在窗口/面板内、主体高度不超预算、内容溢出、静止时右侧槽可见滚动条（渲染帧缓冲像素计数 >30，滚轮停止 36 帧后仍可见）、`insert-rule` 右缘与滚动条槽保持 ≥9pt 间距、`upload-command` 初始在折叠下、滚轮 -20 行后进入可视区并可直接点选改值、切到 General 再回 Image 以及 Export→Image 两个长页互切都回到顶部；Export 页页脚/标签适配、静止滚动条可见、`export-dir` 留出滚动条槽、最末行 MediaWiki 的 `Up` 按钮初始在折叠下、滚轮 -50 行后进入视野并点击把 MediaWiki 上移到第 8 位（LaTeX 落到第 9 位）；Close 正常关闭。目录既有 GUI 测试（900×700 的 TC-IMG-115/116、TC-IO-017/045、TC-CMD-003 等）不改断言全部通过。 |
| `tools/mutate/mutate116.py`（新增） | **12 条变异全部捕获（12/12，0 green、0 构建失败）**：CUI 强制显示滚动条逻辑与选项存储 2；对话框宽度回 640 2；主体预算过宽、永不紧凑、忽略测量、禁用测量、滚动区高度误用 max、关闭 always_bar、去掉滚动条槽 padding、去切页重置各 1。首轮 `pref_no_gutter_padding` 绿，因为 General 页控件本身不贴右缘；补 Image/Export 字段右缘 <= body 右缘 -9 的断言后捕获。 |

### 验证

- 渲染目视（800×520）：对话框圆角面板完整、标签页一行放下；Image/Export 主体右侧显示细长滚动条 thumb，字段右缘与滚动条之间有干净留白；页脚 Close/Save 在面板内且固定；导出菜单滚到底显示 MediaWiki/LaTeX/ePub/RTF/ODT 行，滚动后位置正确；General 短页对话框紧凑无滚动条。
- MSVC 全量构建：`yamd_tests` **336 例 / 27699 断言** 0 失败（`YAMD_TEST_TIMING=0`）。运行中的旧 `yamd.exe` 占用导致首次链接 LNK1168，将旧进程映像改名 `build/bin/yamd.prev.exe` 后重新链接出新的 `build/bin/yamd.exe`（旧实例继续运行旧映像，重启应用即用新版本）。
- Clang `--target yamd_tests`：336 例 / 27699 断言 0 失败。
- ASan `--target yamd_tests`：336 例 / 27699 断言 0 失败，无消毒器报告。
- `tools/mutate/mutate116.py`：**12/12 捕获**。

### 已知限制

- 主体高度由上一帧内容实测值决定：从高页面切到短页面（或窗口高度变化）时第一帧仍按可用上限排布，第二帧收紧；从短到高则第一帧已用上限，第二帧按需测量后稳定。常规交互在 1 帧内完成对齐。
- 对话框宽度固定 720pt；窗口窄于约 752pt 时面板按 `vw-32` 收缩，标签条可能横向滚动或截断（CUI 标签条自身处理），页面主体仍随高度滚动。
- `always_bar` 只保证溢出时竖滚动条常显，不改变 CUI 滚动条的颜色/宽度/淡入动画；滚动条槽固定预留 10pt 右内边距，页面字段宽度比旧版窄 10pt。
- Export 与 Shortcuts 页改为整页滚动后，不再有独立的内嵌列表滚动条；Shortcuts 的 54 行与说明一起滚到底部，Export 的九个菜单行与字段统一滚动。超窄窗口（高度 < 约 278pt）下主体最小高度 60pt 会让页脚重新接近/超出面板，属极端窗口限制。

## 第一百三十九轮：中文路径读写、视图文字清晰度与光标闪烁（TC-FILE-031 / TC-VIEW-007 / TC-LAY-016 / TC-REN-006 / TC-WYS-037）

### 问题与根因

- **中文文件存在却报“文件不存在”**：程序全部路径是 UTF-8，但 Windows 的 C 运行时 `fopen`、`_mkdir`、`remove`、`rename` 与窄版 Win32 API（`GetFileAttributesA`、`FindFirstFileA`、`MoveFileExA`、`CreateFileA`、`DeleteFileA`）按系统 ANSI 代码页解释窄字符串；中文路径到达这些调用时变成错误字节序列，`fopen` 失败被统一报告成 `file not found`。同时 `main(int,char**)` 收到的命令行参数是 ANSI，中文路径在启动参数阶段就已不是 UTF-8。
- **视图模式文字仍发虚**：三层原因叠加。① `yamd_ui_create_for_ctx` / `yamd_ui_create_in_app` 把适配器的 `scale` 固定为 **1.0**，而真实 CUI 上下文的 DPI 缩放是 2.0（本机 200%）：文档画布按 1080×720 逻辑像素绘制后被 CUI 线性放大到 2160×1440，整页二次采样发虚；旧测试都用 `yamd_ui_create(..., scale)` 显式传缩放，没有覆盖真实窗口路径。② `lay_make_line` 生成的行内 run `size` 留为 0，渲染器回退用 `run->h`（字体 ascent+descent）；微软雅黑为 1.32em，导致字形按 21.12pt 绘制而布局按 16pt 计宽，字重变大并互相重叠。③ 视图字体此前因 sfnt 读取器不支持 `.ttc` 只能用 SimHei，而源码模式/CUI 用 Microsoft YaHei；且自研画布栅格没有 CUI 文字图集的 0.82 gamma，抗锯齿边缘灰度偏浅、偏软。
- **光标不闪动**：渲染视图 `paint_caret` 与源码视图 `yamd_editor_paint` 只要在视口内就始终画光标，没有时间相位。

### 实现

| 位置 | 内容 |
|---|---|
| `src/support/path.h/.c`（新增，接入 `yamd_core`） | UTF-8 路径文件层：Windows 端 `path_wide`（`MultiByteToWideChar` UTF-8→UTF-16，失败回退 ACP）驱动 `_wfopen`、`_wremove`、`_wmkdir`、`_wrmdir`、`GetFileAttributesW`、`GetFileAttributesExW`、`MoveFileExW`（替换/不替换两个语义）、`CreateFileW(CREATE_NEW)`、`FindFirstFileW/FindNextFileW`（返回 UTF-8 名、目录/隐藏位、大小与 mtime/ctime 秒）；POSIX 直接转发标准调用，错误码保持 `errno`（ENOENT/EACCES/EEXIST/ENOSPC）。 |
| `src/main.c` | Windows 入口用 `CommandLineToArgvW(GetCommandLineW())` 取 UTF-16 参数并逐项 `WideCharToMultiByte(CP_UTF8)`，再交给原 `yamd_main`；失败时回退窄参数。非 Windows 直接转发。 |
| 全仓库路径调用（`service/file.c`、`fileops.c`、`image.c`、`image_manage.c`、`export_external.c`、`recovery.c`、`session.c`、`settings.c`、`keymap.c`、`search.c`、`theme.c`、`core/font_file.c`、`core/syntax.c`、`shell/doc_view.c`、`shell/ui_cui.c`、`support/log.c`） | `fopen`/`remove`/`rename`/`_mkdir`/`_rmdir` 统一走 `yamd_path_*`；`service/file.c` 的读/写临时/原子替换/stat（错误码映射）/只读位，`fileops.c` 的存在/目录/创建/删除/移动/独占新建/目录列表，`image_manage.c` `im_path_exists`，`doc_view.c` 主题文件 stamp，`syntax.c` 语法目录、`recovery.c` 快照目录扫描、`workspace.c` 文件树（名称/隐藏/大小/时间）均改用宽 API 或 helper；`fileops` 的 move 使用 `yamd_path_move`（不覆盖），其余原子替换使用 `yamd_path_replace`。 |
| `src/shell/ui_cui.c` | 新增 `ui_set_viewport_fields`：从 `cui_viewport_size` / `cui_dpi_scale` 取上下文真实视口与 DPI；`yamd_ui_create_for_ctx` 与 `yamd_ui_create_in_app` 均使用它。`yamd_ui_scale` 每次向 `ui->ctx` 查询 `cui_dpi_scale`，窗口跨显示器 DPI 变化即时跟随。 |
| `src/core/layout.c` | `lay_make_line` 的行内 run 设置 `run->size = options->font_size`，渲染器不再用 ascent+descent 当字号。 |
| `src/core/font_file.c/.h` | 新增 `ttcf` 集合读取：校验版本/字体数/目录边界，取第一个 face 的偏移，将其表目录重建为独立 sfnt（表数据按偏移复制、目录 offset 重写为相对新文件起点、4 字节对齐补零）；坏头部/越界目录/截断表分别报告 `NOT_SFNT`/`TOO_SHORT`/`TABLE_TRUNCATED`，不越界读取。`yamd_face_bytes` 因此始终是合法单面 sfnt（PDF `FontFile2` 也可直接嵌入）。 |
| `src/shell/app.c` | 视图字体候选改为 `msyh.ttc`、`msyh.ttf`、`simhei.ttf`、`simkai.ttf`、`arial.ttf`：视图与源码/UI 使用同一套微软雅黑，SimHei 退为回退。 |
| `src/core/raster.c`、`src/core/canvas.c` | 垂直子采样 `RASTER_SUB` 4→16（1/256 覆盖率台阶，横向覆盖率本为精确积分）；`yamd_canvas_glyph` 与 `yamd_canvas_glyph_sheared` 查 256 项 0.82 gamma 查找表后再合成（0/255 保持精确），与 CUI 文字图集曲线一致。 |
| `src/shell/shell.h/.c` | 光标闪烁状态（相位起点、亮/灭、模式、文档指针、caret/anchor/len/scroll）与 `shell_caret_blink_step`：任一状态变化或左/右/中键点击把相位重置为可见；静止时按 CUI 时间每 0.53s 切换亮/灭，并 `cui_request_wakeup` 预约下一边界（不持续重绘）。`paint_caret` 在灭相位不画覆盖层；源码视图绘制前把 `editor.caret_visible` 同步为相位。 |
| `tests/` | 新增 **TC-FILE-031（45）**：中文目录/文件名文件的创建、存在/目录/stat、目录扫描、开源文件、改写并原子保存、重新打开、独占新建 EEXIST、移动/删除、应用启动打开、另存为中文路径、再保存与缺失中文路径。新增 **TC-LAY-016（39）**：合成单面 TTF 包装成 TTC 后加载，family/upem/glyph/光栅像素与单面逐项一致、内部字节为独立 sfnt、4 类坏 TTC 与截断表错误码、行内 run 的 `size == font_size`。新增 **TC-REN-006（9）**：128 覆盖率按 0.82 得 145（非线性 128）、0/255 精确、斜切路径同曲线。新增 **TC-VIEW-007（7）**：`yamd_ui_create_for_ctx` 读取上下文 DPI=2.0，`cui_set_viewport` 改为 1.25/1.5/2.0 后 `yamd_ui_scale` 实时跟随。新增 **TC-WYS-037（20）**：视图/源码两模式下静止 33 帧转灭、再 33 帧转亮，活动重置并持续下一帧仍亮，`cui_next_wakeup` 落在半个周期，源码 `caret_visible` 同步。 |
| `tools/mutate/mutate117.py`（新增） | **24 条变异全部捕获（24/24）**：路径 helper 的 fopen/mkdir/replace/move/exists/stat/create_new/remove/文件名编码 9；UI scale 读缓存的 scale / 固定 1.0 2；run size 归零 1；TTC 检测/目录基址/表偏移未重定位/截断状态 4；gamma 普通/斜切路径 2；光标半周期、相位反转、重置未重启周期、视图仍画、源码仍画、未调度 wakeup 6。首轮斜切 gamma 变异绿因测试用 shear=0 走了普通分支，改为 shear=0.21 后捕获；`path_exists` 变异模式少了 `static` 修正后捕获。 |

### 验证

- 真窗口 200% DPI 截图核对：`yamd.exe --new-window` 打开中文段落文档，标题/正文/粗体/斜体文字清晰、加粗与斜体间距不再重叠、视图文字与源码模式笔画粗细接近；打开 `D:/projects/YaMD/out/中文目录/测试文件 名字.md` 标题栏与正文正确显示（命令行中文路径）；`Preferences` 相关布局由前轮测试覆盖。
- 全量：MSVC `yamd_tests` **341 例 / 27819 断言** 0 失败；Clang `--target yamd_tests` **341 例 / 27819 断言** 0 失败；ASan `--target yamd_tests` **341 例 / 27819 断言** 0 失败，无消毒器报告。
- `TC-IO-014` 导出耗时门禁（未关闭计时）通过；`tools/mutate/mutate117.py` **24/24 捕获**。

### 已知限制

- 路径修复只在 Windows 走 UTF-16 转换；POSIX 路径本来就是字节串，转发标准调用。`path_wide` 对非合法 UTF-8 回退 ANSI 代码页，混合编码路径（如 UTF-8 正文 + ANSI 环境变量）未做跨编码拼接归一。
- TTC 仅取首个 face，不提供按 family/索引挑选；提取时复制整套表数据，峰值内存约为原文件两倍加表数据（加载瞬间，测试字体很小）；CFF（`OTTO`）轮廓仍不支持绘制（沿用既有状态）。
- 视图文字仍使用自研无 hinting 栅格器 + 0.82 gamma；`RASTER_SUB=16` 只改善纵向抗锯齿精度，非 ClearType 子像素渲染；微软雅黑 TTC 让视图与源码用同一字体，但垂直 hinting/像素对齐细节与 stbtt 不完全相同。
- 光标闪烁只在 shell 帧构建时按状态/点击重置：按键但既不移动光标也不改文档（如按下修饰键、无选区 Ctrl+C）不会重置；失焦窗口仍按周期调度 wakeup；闪烁周期固定 0.53s，未提供偏好项，也无淡入淡出插值（硬亮灭）。

## 第一百四十轮：表格悬停控件随滚动/编辑重定位与失效（TC-TBL-013）

### 问题与根因

- **滚动后按钮跑到其它位置**：悬停命中时把表格与三处控件矩形缓存在**窗口坐标**里，桥接函数每帧拿指针和这份旧坐标做包围盒判断。滚轮把文档向上滚走后，指针停在原处不动，仍落在旧包围盒内，于是 `table_hover_valid` 被保留，工具栏与 `+`/`−` 行头卡片继续画在旧屏幕位置——此时那里已经是无关段落；行头卡片还混用了旧 `table_hover_x/y` 与按新滚动算出的 `table_cell_rect`，进一步错位。
- **编辑/删表后残留**：表格被删除或被普通段落替换后，旧块索引/旧矩形同样能通过包围盒桥接，工具栏会悬在替换后的正文上；表格增删行后缓存的表高也不会更新，工具栏仍按旧高度摆放。
- **编辑后的过渡帧**：表格内编辑走增量解析，`yamd_doc_view_sync` 之后惰性索引要到下一次画布绘制才重建；在这一帧 `table_cell_rect` 暂时无几何，旧实现会把行/列头卡片丢掉，工具栏因缺少列头卡片改按另一套规则下移，指针随之落到桥接框外而丢失悬停。

### 实现

| 位置 | 内容 |
|---|---|
| `src/shell/shell.h` | 悬停状态新增视口印记：命中时的 `table_hover_scroll`、`table_hover_doc` 与 `table_hover_canvas_x/y/w/h`；新增 `table_hover_pending` 标记“编辑后惰性索引待重建的一帧”。 |
| `src/shell/doc_view.h/.c` | 新增 `yamd_doc_view_table_rect(view, index, ...)`：按顶层块索引返回表块整矩形（画布局部视口坐标，top 已减 `scroll_y`），非 TABLE 块或未排版返回 0。 |
| `src/shell/shell.c` `update_table_hover` | ① 命中单元格时记录上述视口印记并清 pending；② 未命中单元格时，只有 `table_hover_view_same()`（文档、滚动偏移、画布矩形均与命中时一致）才允许走桥接；③ 桥接前调用 `table_hover_refresh_rect()`：按存储的块索引/起始偏移校验块仍存在且起点未变，再从当前视图重读表矩形刷新 `table_hover_x/y/w/h`；块被段落替换或起点变化返回 0 直接隐藏；惰性索引尚未重建返回 2（pending）暂留旧几何；④ 返回 0/桥接失败即清 `table_hover_valid` 与 pending。 |
| `src/shell/shell.c` `build_table_heads` | 保存上一帧行/列头卡片矩形与 shown 状态；`table_hover_pending` 帧若 `table_cell_rect` 暂无几何，则按旧矩形重建同一卡片（保持 overlay 与工具栏摆放稳定）；其余帧仍按当前单元格矩形重算。 |
| `tests/suite_table.c` | 新增 **TC-TBL-013（93 断言）**：① 滚离表格——指针不动滚一格，第一帧按新滚动评估即隐藏（不等旧屏位残留），继续滚到表格整体在指针上方后仍隐藏；指针移回滚动后的表格重新出现且 `table_hover_y/h` 等于当前表矩形、工具栏不压表；再滑到工具栏按钮，跨帧桥接与刷新后的表矩形仍锚定。② 长表内滚动——悬停第 5 行，滚一格后目标行前移、`table_hover_y` 随滚动量等量上移、行头卡片中心落在新目标行、工具栏上移且不压表，点击行头删除确实删掉新目标行（撤销恢复）。③ 工具栏编辑——`Add row` 后仍保持悬停、行/列头与工具栏都在、表高更新为 4 行；`Delete table` 后两帧内（含待重建帧）悬停与三处控件全部清零且不残留旧卡片；同时直接断言 `yamd_doc_view_table_rect` 对段落块返回 0、对表块返回 1。 |
| `tools/mutate/mutate118.py`（新增） | **9 条变异全部捕获（9/9）**：滚动印记比较失效、跳过刷新返回值检查、完全不刷新、刷新后不写回矩形、pending 返回 0、pending 不沿用旧几何、列头 pending 回退失效、`table_rect` 不校验 TABLE 角色、`table_rect` 忘记减 `scroll_y`。首轮 `table_rect` 角色变异绿因删表后尾段落起点比旧表起点多 1 字节，补直接 API 断言后捕获；删表隐藏断言改为在索引重建后的第二帧检查，使“跳过刷新检查”也能区分。 |

### 验证

- 全量：MSVC `yamd_tests` **342 例 / 27912 断言** 0 失败（多次运行稳定）；Clang `--target yamd_tests` **342 例 / 27912 断言** 0 失败；ASan `--target yamd_tests` **342 例 / 27912 断言** 0 失败，无消毒器报告。
- `tools/mutate/mutate118.py` **9/9 捕获**。

### 已知限制

- 滚动时若指针仍落在表格单元格上，悬停目标会随滚动更新为新滚动位置下的单元格（行列头与工具栏跟随表格重新定位）；若滚出表格范围则隐藏，需把指针移回表格才重新出现。
- 表格内编辑（增删行列/对齐）后若惰性索引需要整表重建，会有一帧沿用旧卡片矩形等待新索引；该帧卡片位置与按钮命中仍指向编辑前目标，下一帧按新几何刷新。
- 悬停桥接仍是“表格 + 三处控件的凸包围盒”，包围盒内空白处仍保持显示；窗口/画布尺寸或文档切换后旧的窗口坐标桥接失效，需重新命中单元格。编辑后行/列目标沿用原 `row/col` 数值（未做按源码偏移重定位），例如删除上方行后原数值可能指向下一行。

## 第一百四十一轮：中文标点邻接强调（CJK-friendly 分隔符规则，TC-MD-006 / TC-LAY-017）

### 问题与根因

- **`**产品结论：**后续` 在视图模式显示字面星号**：CommonMark 的右贴合（right-flanking）规则规定，闭合分隔符前一个字符若是标点，则后一个字符必须是空白或标点；中文句子没有空格，`：` 后直接跟汉字 `后续`，闭合 `**` 被判为不能闭合，整段退化为字面文本。对称地，`这是**（重点）**内容` 中开分隔符后紧跟中文标点 `（`、前面是汉字，也会被左贴合规则拒绝。源码模式直接显示源码，所以看起来“只有视图模式”失效。
- **规范与产品目标**：FR-MD-024 要求中文排版中强调等样式正确渲染；Typora 的 CJK 支持也覆盖该场景。上游 CommonMark issue 650 至今未合并，社区已有 CJK-friendly 修订规范（tats-u/markdown-cjk-friendly）：区分 CJK 标点与非 CJK 标点，CJK 字符/标点邻接时放宽贴合判定，纯 ASCII/拉丁内容与 CommonMark 0.31.2 完全一致。

### 实现

| 位置 | 内容 |
|---|---|
| `tools/unicode/md_tables.py`、`src/core/md_unicode.inc` | 新增 `k_md_cjk_ranges`（64 段）：按 CJK-friendly 规范的 Unicode 18 范围表收录 CJK 字符（East Asian Width W/F/H 且非默认 emoji 呈现，加 Hangul）；生成器同步输出该表，并在文件头注明来源。 |
| `src/core/md.c`、`src/core/md_internal.h` | 新增 `md_is_cjk_char(cp)`（ASCII 直接返回 0，其余二分查 `k_md_cjk_ranges`）。 |
| `src/core/md_inline.c` `md_handle_delimiter` | 按 CJK-friendly 修订实现贴合：`before_nonpunct/after_nonpunct` 只把“Unicode 标点且非 CJK 字符”算作标点；左贴合在 2b 分支增加前邻为 CJK 字符或 IVS（U+E0100–E01EF）的放宽，右贴合增加后邻为 CJK 字符的放宽；`_`/`__` 的开合附加规则仍用原 Unicode 标点判定（CJK 标点视为标点），保持拉丁词内下划线不生效的 CommonMark 行为。 |
| `tests/suite_md.c` TC-MD-006 | 中文相邻强调用例扩充到 **23 条**：`**产品结论：**后续`、`**产品结论：**`、`**abc：**def`（全角冒号后接拉丁词）、`**结论。**后文`、`**注意！**请勿关闭`、`这是**（重点）**内容`、`a**（重点）**后续`、`**（重点）**a`、`中文**"quoted"**后续`、`中文**“引用”**后文`、日文 `日本語**注意：**後続`；反向用例覆盖 `中文**“引用”**English`、`**注意:**word`（ASCII 标点+拉丁保持字面）、`中文_斜体_。`、`中文__产品结论：__后续`、`__产品结论：__后续`（下划线词内限制保持），以及 `__产品结论：__` 行尾可加粗。CommonMark 强调示例仍 **132/132** 通过。 |
| `tests/suite_layout.c` TC-LAY-017 | 新增 **11 断言**：`**产品结论：**后续` 排版后得到粗体 run `产品结论：` 与普通 run `后续` 且无字面 `**`；`这是**（重点）**内容` 得到粗体 run `（重点）`；`**注意:**word` 无粗体 run 且保留字面星号。直接覆盖视图模式所用排版链路。 |
| `tools/mutate/mutate119.py`（新增） | **9 条变异全部捕获（9/9）**：`md_is_cjk_char` 恒 0、ASCII 误判为 CJK、全角冒号从区间表移除、`before_nonpunct`/`after_nonpunct` 未排除 CJK 标点、左贴合去掉前邻 CJK 放宽、右贴合去掉后邻 CJK 放宽、`_` 开合附加规则各去掉一条。首轮下划线两条变异绿因原用例 `中文_下划线_不生效` 同时被开合限制拦住，补 `中文_斜体_。`（开限制单独可观测）与 `__产品结论：__后续`（闭限制单独可观测）后捕获；全角冒号变异需 `**abc：**def` 才与“后接 CJK 字符”分支区分。 |

### 验证

- 全量：MSVC `yamd_tests` **343 例 / 27941 断言** 0 失败；Clang `--target yamd_tests` **343 例 / 27941 断言** 0 失败；ASan `--target yamd_tests` **343 例 / 27941 断言** 0 失败，无消毒器报告。
- `tools/mutate/mutate119.py` **9/9 捕获**；CommonMark 0.31.2 强调示例 132/132。

### 已知限制

- 按单码点做邻接分类：未实现带非 emoji 变体选择符（U+FE00–U+FE0E）的 CJK/非 CJK 标点序列回看，以及 CJK 歧义标点序列（弯引号 + U+FE01）；IVS（U+E0100–U+E01EF）只按单码点计入左贴合 2bδ。
- `_`/`__` 的闭合仍保留 CommonMark 的词内限制（`中文__产品结论：__后续` 不生效，行尾或后接标点/空白时生效）；`*`/`**`/`~~`/`==` 共用放宽后的贴合判定。
- CJK 区间表采用 CJK-friendly 规范的 Unicode 18 列表，而标点/空白表仍来自本机 Python 的 Unicode 15.0 数据；Unicode 15.1–18 新增的标点若未出现在标点表内，不会被视为标点（也不影响其作为 CJK 字符的放宽）。


## 第一百四十二轮：界面语言与语言包（FR-PREF-003，TC-I18N-001 / TC-PREF-005）

### 需求与设计

- **规格**：FR-PREF-003 要求 1.0 内置简体中文与英文，更多语言通过语言包扩展；docs/03 §3.12 要求界面全部文字来自语言包且与文档内容无关；docs/04 §4.11.1/4.11.3 定义 `<配置目录>/lang/` 语言包扩展点。
- **英文原文作消息 id**：所有界面文案经 `YAMD_T(s)` → `yamd_i18n_tr(s)` 查询，翻译表按 `src` 字节序排序后二分查找，缺失项回退英文原文，因此部分翻译的语言包合法。英文表是恒等表，默认语言保持 `en`，既有测试与英文界面文案不受影响。
- **内置语言**：`src/service/i18n.c` 注册 `en`（English，恒等）与 `zh-CN`（简体中文，425 条译文表 `src/service/i18n_zh.inc`，覆盖菜单、命令表、偏好九页、对话框、按钮、提示、错误消息、状态栏、导出格式名、上传预设名）。
- **语言包**：启动时扫描 `<配置目录>/lang/<id>.json`（`{"id","name","strings":{...}}`），文件按文件名排序读取（≤1 MB）；支持 UTF-8 BOM、字符串转义与 `\uXXXX` 代理对、未知顶层字段跳过；校验 id 字符集/长度、name 可打印/长度、strings 键值长度与控制字符、重复键去重；非法文件、非法 id、缺字段与重复 id 的包被跳过；最多 64 种语言。
- **配置**：`yamd_settings.ui_language[32]` 默认 `"en"`；`ui_language` 键 JSONC 读写，`yamd_settings_clean_ui_language` 只接受 `[A-Za-z0-9_.-]` 并裁剪首尾空白；启动加载配置后调用 `yamd_i18n_load_packs` 并按保存的 id 切换，未安装或非法 id 回退并写回 `"en"`。
- **偏好设置**：General 页新增语言下拉（列出内置语言与已加载语言包的原生名称），`shell->preferences_language` 是工作副本；Save 时 `app_preferences_apply` 清洗并校验已安装，未知 id 报 `Unknown interface language` 且不落盘；成功写入 `config.jsonc` 后即时 `yamd_i18n_set_language`，同帧刷新标题、状态消息、菜单/命令/对话框文字、文件树/大纲/状态栏标签，重启后恢复。
- **覆盖范围**：`shell.c` 约 220 处界面字面量与结构体字段（菜单、面板、文件树操作/排序/提示、搜索摘要、表格悬停控件与工具栏、代码块语言/复制、导出对话框与文件选择器标题、偏好页签与控件、快捷键页冲突标注、状态栏 `Ln/Col/Exporting/Uploading` 等）；`app.c` 190 处状态消息及标题 `Untitled`/`(Recovered)`；命令表 `entry->label`、导出格式标签与上传预设标签在显示处经 `YAMD_T` 翻译（自定义导出标签保持用户原文）。

### 实现文件

| 位置 | 内容 |
|---|---|
| `src/service/i18n.h/.c`（新增） | 语言注册表、二分翻译查询、内置中英文、JSONC 语言包解析与扫描加载、`yamd_i18n_*` API 与 `YAMD_T` 宏。 |
| `src/service/i18n_zh.inc`（新增） | 425 条简体中文译文，按 `strcmp` 升序生成（脚本校验格式占位符与 `{title}` 等变量一致）。 |
| `src/service/settings.h/.c` | `ui_language` 字段、默认值、清洗函数、JSONC 读写（非法值保留默认）。 |
| `src/shell/shell.h/.c` | `preferences_language[32]`、General 页语言下拉、全量界面文案 `YAMD_T` 包装、导出菜单自定义标签保留原文、安全 `%s` 格式包装。 |
| `src/shell/app.c` | 启动初始化语言与语言包、未知 id 回退、Preferences 打开复制语言/应用校验/持久化/即时切换/标题刷新、状态消息与标题翻译。 |
| `tests/suite_settings.c` | 新增 TC-I18N-001（80 断言）与 TC-PREF-005（55 断言）。 |
| `tools/mutate/mutate120.py`（新增） | 17 条变异覆盖翻译查找/回退、未知语言、语言包 BOM/重复 id/非法 id、配置读写与清洗、General 下拉、启动恢复与未知回退、应用校验/切换/持久化。 |

### 验证

- 全量：MSVC `yamd_tests` **345 例 / 28076 断言** 0 失败；Clang `--target yamd_tests` **345 例 / 28076 断言** 0 失败；ASan `--target yamd_tests` **345 例 / 28076 断言** 0 失败（首跑 1 例失败复跑两次 0 失败，未复现），无消毒器报告。
- `tools/mutate/mutate120.py` **17/17 捕获**（全部行为捕获，无构建失败）。
- 新增用例验证：偏好 General 语言下拉选择语言包/中文后保存，标题与消息同帧切换（中文对话框标题与“保存”按钮在渲染树中按译名可查到），配置写回 `ui_language`，重启按保存语言恢复；未知语言被拒绝且不落盘；未安装语言包 id 启动回退英文。

### 已知限制

- 启动时扫描语言包，运行期间新增/删除 `lang/` 文件需重启生效；语言列表最多 64 项。
- 内置简体中文覆盖 shell/app 全部界面文案、命令与格式/预设标签；下层 service 模块返回的部分错误字符串（文件打开/保存/导入等 `err` 文本）仍为英文原文，缺失时按设计回退英文。
- 语言包只读数据不执行代码；~~暂不支持按系统语言自动选择（未保存 `ui_language` 时默认英文）~~ → 第一百四十三轮：默认语言跟随系统（Windows 界面语言 / POSIX 的 `LC_ALL`/`LC_MESSAGES`/`LANG`，可由 `YAMD_LANG` 覆盖），未保存或未知 id 时回退系统语言（无匹配回退英文）。

## 第一百四十三轮：默认界面语言跟随系统（FR-PREF-003，TC-I18N-001 / TC-PREF-005）

### 需求与设计

- **需求**：默认界面语言从用户当前系统读取并自动设置（未保存 `ui_language` 时不再固定英文）。
- **系统语言检测**：`yamd_i18n_system_language()` 优先使用 `YAMD_LANG` 环境变量（测试与临时覆盖），其余读取 OS 界面语言：Windows 用 `GetUserDefaultUILanguage()` + `LCIDToLocaleName()`（失败回退 `GetUserDefaultLocaleName()`）转 UTF-8 locale；其他平台依次读 `LC_ALL`/`LC_MESSAGES`/`LANG`。没有覆盖或无法读取时返回 `"en"`。
- **locale 映射**：`yamd_i18n_match_locale()` 规范化 locale（去掉 `.UTF-8`/`@modifier`、`_`→`-`、转小写；拒绝空值、内嵌空白与 `C`/`POSIX`），按序匹配：精确 id（忽略大小写）→ 中文分支（`zh-TW/zh-HK/zh-MO/zh-Hant` 优先已安装繁体包，否则内置 `zh-CN`；简体和 `zh` 均回退 `zh-CN`）→ 同 base 语言的首个已安装语言（`de_DE`→`de`，`fr_FR`→`fr-CA`）。无匹配返回 NULL，由系统语言回退 `en`。
- **默认与回退**：`yamd_settings_defaults` 的 `ui_language` 取 `yamd_i18n_system_language()`；配置里缺少或非法 `ui_language` 保留该系统默认，合法保存值优先于系统；启动改为先扫描语言包再加载配置，因此系统语言可直接选中 `<配置目录>/lang/` 里的语言包；已保存但未安装的 id 回退系统语言（无匹配仍英文）。保存偏好后仍写入显式 `ui_language`。
- **测试隔离**：测试框架 `run_case_sandboxed` 为每个用例临时设置 `YAMD_LANG=en`（原值恢复），既有英文断言与控件 ID 保持确定；语言相关用例自行改/清 `YAMD_LANG` 验证系统路径。

### 实现文件

| 位置 | 内容 |
|---|---|
| `src/service/i18n.h/.c` | 新增 `yamd_i18n_match_locale`、`yamd_i18n_system_language` 与内部规范化/忽略大小写/同 base 匹配、Windows `GetUserDefaultUILanguage`+`LCIDToLocaleName` / POSIX 环境变量读取。 |
| `src/service/settings.h/.c` | `ui_language` 默认值改为 `yamd_i18n_system_language()`；注释同步（缺省/非法保留系统默认，显式保存优先）。 |
| `src/shell/app.c` | 启动顺序改为 `yamd_i18n_init` → 加载语言包 → 加载配置；未知保存 id 回退系统语言；Preferences 打开复制/保存即时切换沿用。 |
| `tests/test_framework.c` | 每个用例沙箱设置 `YAMD_LANG=en` 并恢复。 |
| `tests/suite_settings.c` | TC-I18N-001 扩到 143 断言（locale 规范化/大小写/编码、中文繁简与 `YAMD_LANG` 覆盖、系统语言无覆盖可解析、默认与显式/非法配置优先级）；TC-PREF-005 扩到 81 断言（未配置按系统中文启动并显示偏好语言、显式 en 覆盖、未知 id 回退系统、系统德语选中语言包并渲染德语对话框）。 |
| `tools/mutate/mutate121.py`（新增） | 13 条变异覆盖大小写折叠、`_`/编码规范化、繁简分支、同 base 匹配、`YAMD_LANG` 覆盖与回退、默认值、启动顺序、未知 id 回退。 |

### 验证

- 全量：MSVC `yamd_tests` **345 例 / 28165 断言** 0 失败；Clang `--target yamd_tests` **345 例 / 28165 断言** 0 失败；ASan `--target yamd_tests` **345 例 / 28166 断言** 0 失败（含消毒器专项断言；首跑在 CPU 争用下 2 个计时断言 `TC-IMG-111`/`TC-IO-012` 失败，单独复跑与空载全量复跑均通过），无消毒器报告。
- `tools/mutate/mutate121.py` **13/13 捕获**（全部行为捕获，无构建失败）。
- 本机 Windows 界面语言为 `en-US`，无 `YAMD_LANG` 时检测为 `en`；`YAMD_LANG=zh_CN.UTF-8` 等覆盖用例验证中文自动生效（本机无法切换系统 UI 语言，中文系统路径由覆盖与 locale 映射用例覆盖）。

### 已知限制

- 默认只区分已安装语言：未安装对应语言包的非中英文系统回退英文；同一系统语言有多个区域包时，优先精确 id（忽略大小写），否则取加载顺序中首个同 base 语言的包。
- 用户保存过显式 `ui_language` 后系统语言变化不会自动跟随（与偏好设置显式选择一致）；未保存配置时每次启动按系统语言解析。
- 繁体中文在未安装 `zh-TW/zh-HK/zh-MO/zh-Hant` 语言包时回退内置简体中文而非英文。
- `YAMD_LANG` 是覆盖入口（测试/临时切换），优先级高于 OS 界面语言；平台检测只读 UI 语言，不读区域格式。
