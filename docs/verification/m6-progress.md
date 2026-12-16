# M6 表格、图片与代码块：进度与验证

> 对应 docs/06 §6.5.7（16 个红-绿循环）。状态：**进行中**。循环 1–6
> （表格创建、单元格导航、单元格内编辑、行列增删、列宽拖动、行移动）
> 已在第八十三、八十四轮落地；循环 7–13（代码高亮）与 14–16
> （图片粘贴/缩放/引用更新/上传/损坏占位）及表格悬停工具栏待做。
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
- 表格右键菜单只提供 Insert row below / Delete row / Insert column right / Delete column；没有 Insert row above、Insert column left 的右键入口（核心 API 已支持）与 Delete table；悬停工具栏、行列拖动排序、超过 6 列 10 行改为输入数量的交互未做。
- 表格操作只识别顶层表格块，嵌套在引用/列表里的表格返回失败；表格内跨行选区、Alt+Up/Down 在源码模式的表现未定义。
- 重建会规范化表头/正文行的空白为 `| cell | cell |`（单元格内容原样保留，转义竖线与代码段内竖线不拆格）；对齐冒号仅由分隔行原样保留，不支持新增对齐。
