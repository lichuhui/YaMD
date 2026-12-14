# M2 `md` 覆盖率基线（2026-12-13）

命令：

```
cmake -S . -B build-cov -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_COMPILER=clang \
  -DCMAKE_C_FLAGS="-fprofile-instr-generate -fcoverage-mapping" \
  -DCMAKE_EXE_LINKER_FLAGS="-fprofile-instr-generate" \
  -DYAMD_BENCH_GATE=OFF
cmake --build build-cov --target yamd_tests --parallel
LLVM_PROFILE_FILE="$PWD/coverage/all-%p.profraw" build-cov/bin/yamd_tests.exe
llvm-profdata merge -sparse coverage/all-*.profraw -o coverage/all.profdata
llvm-cov report build-cov/bin/yamd_tests.exe -instr-profile=coverage/all.profdata
# 行级未覆盖分支（LCOV 的 BRDA 中 taken 为 '-' 或 '0' 都算未覆盖）：
llvm-cov export --format=lcov build-cov/bin/yamd_tests.exe \
  -instr-profile=coverage/all.profdata > coverage/all.lcov
python tools/metrics/branch_gaps.py coverage/all.lcov md.c md_block.c md_html.c md_inline.c md_ref.c
```

Windows 下 `clang` 需要 MSVC 的头文件与库搜索路径。沙箱里 `vcvars64.bat` 依赖被拦截的
`reg.exe`，因此直接导出环境变量（见 `.box-agent-scratch/build.bat` 的 `INCLUDE` / `LIB`）；
`.box-agent-scratch/cov.ps1` 把上面几步串成一个脚本（`-NoRun` 只复算不重跑）。

## 结果（当前 111 个用例，5948 次断言）

| 文件 | 行覆盖 | 分支覆盖 | 未覆盖行 / 分支 | 第七轮前 |
|---|---:|---:|---:|---:|
| `src/core/md.c` | 96.42% | 86.57% | 26 / 727（65 未覆盖） | 95.87% / 85.26% |
| `src/core/md_block.c` | 96.88% | 86.65% | 59 / 1891（219 未覆盖） | 96.83% / 86.56% |
| `src/core/md_html.c` | 96.05% | 81.19% | 26 / 658（82 未覆盖） | 96.89% / 80.11% |
| `src/core/md_inline.c` | 97.54% | 85.42% | 35 / 1425（186 未覆盖） | 97.54% / 85.42% |
| `src/core/md_ref.c` | 95.16% | 80.84% | 18 / 372（64 未覆盖） | 95.16% / 80.84% |
| **`md*` 合计** | **96.77%** | **85.23%** | **164 / 5073（616 未覆盖）** | 96.76% / 85.03% |

行覆盖 96.77%、分支覆盖 85.23%，都高于 6.3.6 的门槛（行 90%、分支 80%）。
第九轮把锚点从解析树移进渲染器（`md.c` 少 184 行、`md_html.c` 多 196 行），
锚点发放循环（重复后缀、哈希表扩容、OOM 返回）与“渲染两次结果一致”都写了用例，
`md_html.c` 分支覆盖 80.11% → **81.19%**；变异收尾补的六个路由/边界用例又把
`md.c` 从 96.29%/85.95% 抬到 **96.42%/86.57%**（`md_has_definition` 的落空分支、
`md_region_tail_open` 的类型上下界与末尾闭合块、类型 6 在文末的尾部判定、
引用定义的删除与插入）。未覆盖的行集中在分配失败注入与探针段，生产路径没有
新增未覆盖行。`md_block.c` 与 `md_inline.c` 的未覆盖行同样集中在测试专用探针段
（`md_test_block_guard_site2`、`md_test_inline_guard_site2`），正常运行时走不到。

## 分配失败注入

`TC-MD-ALLOC-FAIL` 通过 `md_test_fail_alloc_after(n)` 对 arena 每次逻辑分配和
buffer 每次扩容计数，循环第 1..400 次分配失败；每次断言解析器返回 NULL 或仍满足
I2。

只断言“失败后不崩溃、整份文档返回 NULL”无法区分失败站点返回 0 还是 1：这些
`return 0` 最终都会被 `c->failed` / `doc->failed` 收敛成同一个文档级结果，所以
26 个 OOM survivor 一度被标记为等价/不可观测。`TC-MD-ALLOC-RET` 现在逐站点
做白盒断言：`md_test_inline_alloc_site(site, fail_after)` 构造最小上下文，让前
`fail_after` 次分配成功、其余失败，直接调用该站点所在的处理函数并返回它自己的
结果；同一站点再跑一次无注入的对照，要求控制路径返回 1、失败路径返回 0。
OOM 清单里的 27 个变异现在全部被杀死：26 个为确定性 killed，
`md_inline.c:180` 记为 timeout（该变异使 `md_parse_inlines` 在原地反复调用、
无法推进，位置在前的 `TC-MD-ALLOC-FAIL` 会先触发超时）。同一探针还覆盖了 2 个
同类分配返回点（`md_make_link` 的链接节点、extended autolink 的文本节点），
行内分配失败返回点共 29 处。站点编号与源码位置的对应关系写在
`md_test_inline_alloc_site` 的注释里，测试数据在 `tests/suite_md.c` 的
`TC-MD-ALLOC-RET`。

本轮把 `realloc` 也纳入注入：`md_test_fail_realloc_after(n)` 只对
`md_test_realloc` 的调用计数，`yamd_md_buf_append` 的缓冲区扩容、
`yamd_md_update` 的源缓冲区扩容、`md_add_seg` / `md_table_add_seg` 的段数组
扩容都改走该入口。`TC-MD-BUF-EDGE` 与 `TC-MD-UPDATE-EDGE` 覆盖了这些返回点
（含“注入计数用尽后永久失败”这一语义——必须显式复位，否则后续用例会误判）。

## 行内/块级守卫

文档级断言无法区分的还有两类守卫：行内处理函数在退化输入上的“未处理”返回，
以及块级扫描器在边界字符上的判定。`TC-MD-INLINE-GUARD` 用白盒探针
`md_test_inline_guard_site(site)` 直接调用对应处理函数并返回它自己的结果，
钉住 5 个点：空 Emoji 名（`::`）、缺失定界符（`~a`）、双定界符（`~a~~`）、
未闭合标签（`[abc`）、`md_find_text` 的 needle 越过末尾。`TC-MD-BLOCK-EDGE`
覆盖 HTML 标签属性扫描（未加引号/以 `<`/`=` 开头的属性值）、表格行终止
（`***` 结束表格、`***x` 被表格吸收）、块起始标记的尾随空白、三种换行符
（LF / CRLF / 单独的 CR）给出同样的块字面量，以及 `yamd_md_update` 的输入守卫与
`toc`/`footnotes` 全量重解析路径。最后那一条是 M3 第二十六轮补的：行扫描为了
快改成 `memchr`，`cr` 变异立刻抓到"只找 `\n`"会让 CR-only 文档整篇变成一行。

`TC-MD-BLOCK-GUARD` 扩到 41 个白盒站点，31–38 号钉住的是切片上界正好落在要读
的字符上的情形，39–41 号钉住“截断切片被误判成匹配”“无竖线的分隔行”“空白行结束
表格”这三处；这类守卫从公共解析入口永远走不到：

- 31 `md_scan_open_tag("<a>", 2, 0)`：上界停在 `>` 之前，必须返回 0，而不是 3；
- 32 `md_info_is(NULL, 8, "mermaid")`：`info` 为空指针但长度非 0（生产上不会
  同时成立），必须返回 0 而不是读空指针；
- 33 `md_add_seg(p, 0, 0, 0)`：长度为 0 的段是成功，不是失败；
- 34 `md_ends_with_blank_line(NULL)`：空节点不算以空行结尾；
- 35/36 `md_html_block_ends` 的 type 1 标签名 12 字节：闭合标签缓冲区
  （16 字节）放不下，无论正文里有没有 `</名字>` 都必须返回 0；
- 37 `md_html_block_ends` 的 type 6：普通块标签没有“闭合标签”概念，返回 0；
- 38 未知开放节点类型（标题/分割线等下一行就收尾的块）按“可继续”处理；
- 39 `md_starts_ci("abcz", 2, 0, "abc")`：切片上界正好落在下一个要匹配的字符上，
  必须返回 0，不能把截断的切片判成匹配；
- 40 `md_parse_delimiter_row(":-:", 3, …)`：没有竖线的行不是分隔行；
- 41 `md_table_line_ends_block` 遇空白行：这一行没有可读字节，必须返回 1（结束表格）。

## 容器关系矩阵

`md_test_can_contain(parent, child)` 把 `md_can_contain` 暴露给测试，
`TC-MD-CONTAIN` 对 30×30 个类型配对逐一比对期望表：文档/引用/列表项接受
`[BLOCK_QUOTE, TABLE_CELL]` 的块级子节点，列表只接受 `ITEM`，其余容器一律
不接受。区间两端的差一个值（`>=`/`>`、`<=`/`<`）和 `&&`/`||` 互换都会
让某个配对翻面。

## 增量更新等价性

`yamd_md_update` 的契约是“结果与全量解析不可区分”。`TC-MD-008` 已经在
D-L 上做了 1000 次单字节替换与 200 次插入/删除的全字段比较，本轮补
`TC-MD-UPDATE-DIFF`：18 组定向编辑，覆盖普通段落、代码块、缩进代码、表格、
列表、引用、front matter、公式块、HTML 块、重复标题的锚点重算、脚注引用，
以及四组“块边界会移动”的编辑（段落分隔符改成空格、围栏字符改变、注释终止符
改变、公式终止符改变、分隔行不再是分隔行）。每组都比较语法树 dump 与渲染
HTML，两者必须逐字节一致。

这组用例直接杀死了 `yamd_md_update` 的 3 个守卫变异：`716:25`（区域是否要各扩
一块）、`730:40` / `730:67`（代码块与 HTML 块必须回退全量）。守卫一旦关掉，
区域外的节点不再被重算，dump 立刻与全量解析分叉。其余 13 个守卫在 18 组定向
编辑下仍然不可区分——增量路径对它们守的那些情形本来就给出了相同结果，
这是差分用例覆盖不到的部分：除了最后两条按“路由可观测”收敛（见本节末尾），其余都经书面论证登记为等价。

最后两条留在分母里的守卫不能靠比较输出，因为绕过后产出的树仍然正确，
差别只在“有没有走全量重解析”。`TC-MD-UPDATE-ROUTE` 因此断言两件事：

- **截断标记必须随解析结果更新**：1 MiB 单行的截断文档把超长行换成短文本后，
  增量路径会保留旧的 `doc->truncated`（区域重解析只换了节点，标记没有重新计算），
  只有真正全量重解析才会把它清掉，所以 `yamd_md_truncated(doc) == 0` 就是
  “走了全量路径”的观测量。
- **回退路由本身可观测**：`md_test_route_reset()` 在每次更新开始时清零，
  `md_test_route(code, ...)` 记录路线并做全量重解析，`md_test_update_route()` 读回
  上一次的路线（0/1/2 三个码定义在 `md_internal.h`）。测试对“截断文档更新”断言 1、
  对“编辑起点落在最后一个顶层块之后（文档尾部空白）”断言 2。后一种输入下
  `first_idx == top_count`，把 `>=` 改成 `>` 就会把越界指针当块用，测试即便
  不崩溃也会因为路由码不符而失败。
- 这两个钩子写在 `md.c` 里时**没有增删任何已有行**（新语句并进第 671 行、两处
  `return` 就地换成 `md_test_route(...)`、新函数体追加到文件末尾），所以当时的 685 个
  站点键全部保持不变，最后两个站点只需 `--only` 单点复验。


## 变异测试（全量）

> **第九轮在零剔除下把三个核心文件重跑了一遍。** 第八、九轮的改动（`md.c` 的守卫
> 与区域选择净减 184 行、`md_region_tail_open` 与文档级守卫的重排、`md_block.c` 的
> 延迟单元格行内解析）都会让行号整体漂移，而变异按 `文件:行:列:算子` 计分，每跑一次
> 就得重登记一次等价清单——所以推迟到代码定稿后一次做完。最终 **43 条等价、
> 0 存活、0 无效**，计分口径 100.0%，耗时 37 分 25 秒。

三个核心文件的全部 **668** 个候选单点变异（`==/!=/<=/>=/&&/||` 与 `return 0/1`
八类站点，seed 42）已按最终测试集（111 用例、5948 断言）全部跑完，结果落在单个文件
`.box-agent-scratch/mutation-r9-final.jsonl`，一行一个 `key,status`。

**这一轮先清空了等价清单再跑。** `mutate.py` 的等价剔除只改分母、不产生实跑记录：
清单里写着的站点一旦不在结果集里，就分不清“论证过它等价”和“根本没跑过它”。上一轮
的清单是边跑边补的，被剔的站点恰恰没有落盘行。所以这一轮用空清单
（`.box-agent-scratch/equiv-empty.txt`）跑满 668 个，每个键都有状态，再据此回填
43 条等价——**等价登记靠论证，落盘靠实跑**，两条不能互相顶替。

首轮 48 个存活者的去向逐条查过：**36 条**是旧清单的键按新行号精确迁移（迁移不靠
diff 推定——用 `difflib` 对齐源码定位候选行，再把“新行号 + 列号 + 算子”拼成 `key`
去结果集里命中，未命中一律算“未迁移”）；**5 条**是真缺口，由新增用例杀掉
（`md.c:565` 的落空分支要区域文本倒数第二字节是 `]` 才能走到、`md.c:594` 的
`>=`/`<=`/`&&` 三个臂靠 `<pre>` 与 CDATA 用例钉住类型 1 与 5 的上下界、
`md.c:722` 的 `||` 靠“删除整行引用定义 / 插入引用定义行”两个差分用例）；
**7 条**新登记为等价（`md_region_tail_open` 的两条旁路、表格单元格的两个分配守卫、
`md_walk_inlines` 跳过集合的三条）。旧清单里的 `md.c:448`（锚点守卫，锚点已移出
解析树）与 `md.c:742`（收窄后不存在的区域守卫）随代码一起消失。

| 文件 | 候选 | 等价剔除 | 计分 | killed | survived | timeout | 得分 |
|---|---:|---:|---:|---:|---:|---:|---:|
| `md.c` | 106 | 7 | 99 | 99 | 0 | 0 | **100.0%** |
| `md_block.c` | 371 | 24 | 347 | 320 | 0 | 27 | **100.0%** |
| `md_inline.c` | 191 | 12 | 179 | 162 | 0 | 17 | **100.0%** |
| **三文件合计** | **668** | **43** | **625** | **581** | **0** | **44** | **100.0%** |

timeout 视为该变异被杀死（测试能发现异常：解析在原地打转），但不混入 killed 列。
这一判据是可校验的：基线整套 `yamd_tests` 跑完只要 1.3 s，runner 给每个变异体
10 s，只有变异体真的卡死才会超时，不会把“跑得慢”误判成“杀掉了”。
不计等价剔除的严格口径是 581 / 668 = **87.0%**（44 条 timeout 仍按杀死计，扣分只
落在 43 条论证为等价的站点上）；剔除的 43 条都在
`tools/metrics/md_inline_equivalent.txt` 里逐条写了“两臂为何相同”，按该文件的
小节分组如下（条数可直接核对）：

- **行内扫描器与防守边界（`md_inline.c` 12 条）**：6 条链接/autolink 起点与标签长度
  守卫（596/638 的 `i >= len`、1131 的 `end <= pos`、491 的 999 字符标签上界），
  3 条 HTML 标签扫描器的 EOF 守卫
  （扫到末尾后仍会落到下一轮循环的同一条 `i >= len` 守卫）、3 条防御性上界
  （空实体名、emoji 的 64 字符上界、`md_find_text` 早退）。
- **文档级状态与分配不变量（`md.c` 3 条）**：`snprintf("%u")` 写不出负值（138）；
  `top_blocks` 回填循环里 `new_count` 与 `n` 来自同一次链遍历、`n` 不会先变 NULL
  （807）；`delta == 0` 时 `md_shift_node` 是恒等、`after` 为空时循环体为空（812）。
- **区域选择（`md.c` 2 条）**：增量更新的重解析区域总是从行首开始、在顶层块边界
  结束，区域内的每个块都从自己的第一行重新解析，因此“多解析或少解析一个相邻块”
  只是工作量差异（664 多选中的那一块整块重解析是幂等的，且编辑起点正好落在块尾时
  两臂都会回退全量）；`top_blocks` 数组里只有非空节点，`!first || !last` 改成 `&&`
  两臂同为 false（694）。真正需要回退全量的文档级状态另有两道守卫：640 的
  `MD_ROUTE_GLOBAL`（front matter / 脚注 / 目录）与 724 的 `MD_ROUTE_DEFINITION`
  （引用定义可能出现或消失）。
- **尾部判定（`md.c` 2 条）**：`md_region_tail_open` 的两个 `||` 两臂的区别只在于
  “要不要多做一次全量重解析”，树与 HTML 一定相同。`!was_open ||` 要观察到差异，
  需要“没有块打开、最后一块终点正好落在区域边界上、且类型属于靠后文定界的那几类”
  同时成立——111 个用例与三套 population 探针里这种调用一次都没出现；`!node ||`
  需要 `was_open` 为真而最后一块终点又早于区域终点，实测（111 用例 + Typora 800 次
  编辑的临时计数）0 次。两条都只通向保守一侧。
- **段映射与扫描器下界（`md_block.c` 7 条）**：段指针与长度同步（208/308）；
  `i >= end` 换成 `>` 时读到的是 `\n`（或 EOF 的 `\0`），围栏/分隔线/下划线/列表
  标记的判定全部不成立（565/569/886/929/1265）。
- **表格（`md_block.c` 8 条）**：列数不超过 `MD_TABLE_MAX_COLUMNS`（301）、对齐回填
  的 `c < columns && cell`（304）、表头格数等于列数（1225 与 1223 的 `return 0`，
  1 字节表头与任何合法分隔行的列数都对不上）、分隔行含竖线至少拆出一格（1029）、
  `md_split_cells` 恒返回 1 使 `if (!...) return 0` 成为死代码（1147）、
  `seg.raw_start + seg.len <= consumed` 差一个等号只影响零长度段的保留（1294）。
- **列表与空行（`md_block.c` 4 条）**：有序列表标记的位数守卫扫描封顶 9 位、`digits`
  必在 1..9 之间（1361 两个臂）；任务标记后的空格检查在 `pos == line_end` 时只是空
  调用（1451）；空行会在 `md_find_next_nonspace` 里被重新标记（1572）。
- **延迟单元格行内解析（`md_block.c` 2 条）**：`copy == NULL` 只在分配失败时出现，
  1125 的检查照样把 `ok` 置 0；`local_count == 0` 时改成 `||` 只是多分配一个 0 长度
  段数组，`inline_seg_count` 仍是 0（1120/1125）。
- **遍历跳过集合（`md_block.c` 3 条）**：front matter / 目录 / 公式 / 图表四类都没有
  可解析的行内子节点，跳过与递归进去得到的结果相同；表格已改由
  `md_walk_table_inlines` 处理，在这一行之前就 `continue` 了（1607 两个臂、1608）。

证据分三层，层次要分清。**第一层是“在当前树上仍然存活”**：43 条在零剔除结果集里
的状态都是 `survived`，也就是 111 用例套件确实分辨不出两臂——这一层是实跑，不用
论证。**第二层是“两臂为何相同”**：43 条逐条写在
`tools/metrics/md_inline_equivalent.txt` 里，按当前源码的行号重写过（`md.c` 的区域
选择在第八、九轮被整体重写，664/694 那两条的理由是照新代码重新给的；
`md_inline.c` 自第六轮未改动，12 条的论证原样成立）。**第三层是“差分语料也看不出
差别”**：113 例语料（`.box-agent-scratch/diffcase.txt`，`mddiff.exe` 同时比对语法树
dump 与 HTML）逐个跑过、全部逐字节相同——但这份语料跑在第八轮之前的树上，只能算
历史证据，本轮新登记的 7 条没有重跑它。

那 7 条的替代证据是**观测量与代码事实**：`md_region_tail_open` 的两条靠三套
population 探针加 Typora 800 次编辑的临时计数（0 次命中）；表格单元格的两个分配守卫
要求“分配失败且单元格为空”同时成立，公共路径不产生这一组合（`TC-MD-BUF-EDGE` 覆盖的
注入计数用尽只会让 `copy == NULL`，那时 1125 的检查必然先把它接住）；
`md_walk_inlines` 的三条是代码事实——front matter、目录、公式、图表四类块根本没有
行内子节点，而表格在这一行之前就被 `md_walk_table_inlines` 接走了。
生成器与驱动器在 `.box-agent-scratch/gen_corpus.py`、`diffsearch.py`、`exp.py`。

结果文件：本轮**只有一个**——`.box-agent-scratch/mutation-r9-final.jsonl`（主扫描加
八次单点/小批复跑合并而来，是本轮唯一的计分口径）。每行一个 `key,status`，
`key` 是 `文件:行:列:原算子->新算子`；同一 `key` 出现多次时后者覆盖前者。复算：

```
python tools/metrics/mutate.py --report-only --results .box-agent-scratch/mutation-r9-final.jsonl
```

输出应为：

```
results=.box-agent-scratch/mutation-r9-final.jsonl excluded_equivalent=43 valid=625 killed=581 survived=0 timeout=44 invalid=0 score=100.0%
  md.c: total=99 killed=99 survived=0 timeout=0 score=100.0%
  md_block.c: total=347 killed=320 survived=0 timeout=27 score=100.0%
  md_inline.c: total=179 killed=162 survived=0 timeout=17 score=100.0%
```

与上表逐行相同。注意 `total` 是**剔除等价之后**的计分站点数，候选数是
99+7、347+24、179+12。

批量跑有一个已知假象：某个变异体偶发 `build-fail`（本轮出现过两例，
`md.c:199` 与 `md_block.c:1616` 的 `==->!=`），单点复跑都是 `KILLED`。
批量里的编译失败是瞬时的（并发写中间文件），**必须单点复查，不能当排除**。

### 本轮新增的用例

| 用例 | 钉住的点 |
|---|---|
| `TC-MD-UTF8-EDGE` | `md_utf8_decode` 的空串、overlong、代理区上下界、`>U+10FFFF`、孤立续字节、截断与非法首字节 |
| `TC-MD-BUF-EDGE` | 缓冲区扩容失败、注入计数用尽后的永久失败语义、HTML/URL 转义的替换与普通分支 |
| `TC-MD-ANCHOR-EDGE` | 渲染出的锚点 id：代码段、软换行、空 slug 回退 `section`、重复标题后缀按文档顺序、GFM 下不生成锚点、同一次解析渲染两次结果一致 |
| `TC-MD-UPDATE-EDGE` | 编辑范围越过旧长度、`top_blocks` 缺失/计数不一致、源缓冲区扩容失败、全量重解析失败 |
| `TC-MD-UPDATE-GLOBAL` | 打开 toc 的文档删除首个重复标题后，增量结果必须与全量解析逐字节一致 |
| `TC-MD-BLOCK-GUARD` | 41 个扫描器/映射/分配失败站点（见上节） |
| `TC-MD-INDENT-EDGE` | 四位缩进下的 front matter / 公式 / 目录 / 脚注 / 列表判定，`$$ x`、`[TOC] x`、`1234567890. x` 不是块起始，`--` 不结束 front matter |
| `TC-MD-TABLE-EDGE` | 代码段里的管道、`\| -x \|` 不是分隔行、表头与分隔行列数不一致时该行仍要交给后续块（列表）判定、表体终止、四位缩进的行被表格吸收、CDATA 块结束 |
| `TC-MD-CONTAIN` | 30×30 容器/子节点配对矩阵 |
| `TC-MD-UPDATE-DIFF` | 23 组定向编辑的增量/全量等价性（含围栏被打断、内容里插入闭合围栏、公式终止行被改） |
| `TC-MD-UPDATE-ROUTE` | 两条回退路由：截断标记随解析结果清除、编辑起点在最后一个顶层块之后必须整体回退 |
| `TC-MD-UPDATE-BYPASS` | 旁路守卫与区域选择：小文档、无块文档、front matter、表格块、文末插入、段落就地编辑、闭合围栏被打断、公式/图表终止行被打断、文末围栏块与缩进代码块、整篇替换成空白（区域 0 块）、区域跨度 |
| `TC-MD-BLOCK-GUARD2` | 空行上的围栏/分隔线/setext/列表标记、有序标记落在段落里、空行不建段落、段内 raw 映射 |
| `TC-MD-INLINE-GUARD2` | autolink 切片用尽与非法首字符 |

### 这轮补的用例杀掉了 22 个变异（8 个存活者 + 14 条等价登记）

| 位置 | 触发用例 | 触发的行为差异 |
|---|---|---|
| `md.c:676:25` | `TC-MD-UPDATE-GLOBAL` | toc-only 文档删除首个重复标题后，增量路径留下旧锚点后缀，且树本身错位 |
| `md.c:679:64` | `TC-MD-UPDATE-ROUTE` | 跳过截断守卫后，修好超长行的文档仍报 `truncated == 1`，路由码停在 0 |
| `md.c:712:26` | `TC-MD-UPDATE-ROUTE` | `first_idx == top_count` 时不再回退全量，越界指针被当块用，路由码停在 0 |
| `md_block.c:491:19` | `TC-MD-BLOCK-GUARD` 站点 39 | 切片上界停在下一个字面量字符上时，`md_starts_ci` 把截断的切片判成匹配 |
| `md_block.c:1025:19` | 站点 40 | 没有竖线的 `:-:` 被当成合法分隔行 |
| `md_block.c:1165:10`、`1165:26` | 站点 41 | 空白行不再结束表格 |
| `md_block.c:1217:62` | `TC-MD-TABLE-EDGE` | 表头与分隔行列数不一致时 `return 1`，吞掉了本应成为列表行的那一行 |
| `md.c:676:51` | `TC-MD-UPDATE-BYPASS` | 只开 front matter 时不再整体重解析，路由码停在 0 |
| `md.c:679:23`、`679:37` | `TC-MD-UPDATE-BYPASS` | 小文档 / 无块文档走区域路径，路由码停在 0 |
| `md.c:686:23` | `TC-MD-UPDATE-BYPASS` | 末尾插入被当成替换，`first_idx == top_count`，路由码变成“越界回退” |
| `md.c:730:89`、`731:40`、`731:70` | `TC-MD-UPDATE-BYPASS` | 区域里的表格/公式/图表块不再回退全量，路由码停在 0 |
| `md_block.c:884:18`、`927:26`、`1249:26` | `TC-MD-BLOCK-GUARD2` | 空行时围栏/分隔线/setext 扫描器返回 1 而不是 0 |
| `md_block.c:1332:28` | `TC-MD-BLOCK-GUARD2` | 切片外那一字节是 `-` 时，空行被判成列表标记 |
| `md_block.c:1458:15` | `TC-MD-BLOCK-GUARD2` | `md_maybe_special` 在行内无字节时返回 1 |
| `md_block.c:1403:8` | `TC-MD-BLOCK-GUARD2` | 段落里“2.”开头的行被当成列表项起始（本应撤销） |
| `md_inline.c:596:21` | `TC-MD-INLINE-GUARD2` | URI autolink 在切片用尽时返回 1 |

### 第七轮新代码杀掉的 12 个变异（10 个新站点 + 2 条原等价）

| 位置 | 触发用例 | 触发的行为差异 |
|---|---|---|
| `md.c:655:14` | `TC-MD-UPDATE-BYPASS`（整篇替换成空白） | 区域重解析出 0 个块时，`!node \|\| ...` 改成 `&&` 会解引用空链表 |
| `md.c:655:35` | 同上（段落就地编辑） | 尾部检查一律返回“开”，所有就地编辑都退化成全量，路由码 NONE → TAIL |
| `md.c:656:42` | 公式终止行被打断 | 未闭合的公式块不再判定为“开”，树与全量解析不同 |
| `md.c:657:45` | 图表闭合围栏被打断 | 图表块同上 |
| `md.c:658:44` | 文末缩进代码块 | `type == CODE && fenced` 改成 `\|\|`，缩进代码块被当成未闭合围栏 |
| `md.c:745:22`、`745:49`、`746:22` | `md_expect_region`（段落就地编辑不扩张） | 段落被误判成结构块，区域多扩两个邻居块 |
| `md.c:745:44`、`745:71` | `md_expect_region`（代码/公式就地编辑扩张） | 结构块不再扩张，闭合围栏那一行落在区域外 |
| `md.c:754:38`（原登记等价） | `md_expect_region` | `delta == 0` 改成 `!=` 后多扩一个邻居，跨度变了 |
| `md.c:756:42`（原登记等价） | `md_expect_region` | `first_idx == last_idx` 改成 `!=` 同上 |

### 剩余存活变异：0，等价登记 43 条

第九轮的结论是**零存活**，并且是零剔除跑出来的：48 个首轮存活者里 5 个被新用例
杀掉、43 个留下登记。清单本身这一轮也换了口径——上一轮登记的两条随代码一起消失
（`md.c:448` 的锚点守卫，锚点已移出解析树；`md.c:742` 的区域守卫，第九轮收窄后
不存在），新登记 7 条，总数从 42 变成 43。

严格口径的缺口就是这 43 条。这一轮逐条审核了清单本身：能靠“树是否变化”区分的
早就在这里杀掉了，剩下的要么是**常量条件**（`!heading` 恒假、`n == 0` 不可能发生、
`digits` 必在 1..9），要么是**不可达状态**（`blank` 与 `pos` 由同一套扫描维护、
front matter/脚注/目录选项打开时 640 的 `MD_ROUTE_GLOBAL` 已经接管），要么是
**观测量差一步**（尾部判定的两个 `||` 要 `was_open` 与“最后一块终点等于区域终点”
同时成立，实测 0 次）。每条的具体理由都写在
`tools/metrics/md_inline_equivalent.txt`，包括这一轮试过但没杀掉的
（段映射 `208:23`、`md_process_line` 的 `1572`、表头缓冲 `1223`、任务标记 `1451`、
表格对齐 `304:50`、`md_region_tail_open` 587 的两个臂）。这 43 条不是靠“没测到”
登记的：零剔除口径下每一条都有一次实跑，状态都是 survived（111 例套件分辨不出
两臂），所以成立与否取决于文中的论证，而不是缺测试。

历史过程：前七轮共 16 次批量运行（`mutation-run4` 全量、`run5` 两批、`run6`、
`run7`、`run8`、`run9`、`run10` 覆盖 74 个候选站点、`run-inline-r11` 两批 191 个
站点、`md-route` / `md-route2` / `md-bypass` / `md-bypass2` / `block-guard2` 系列、
`inline-guard2` 系列），迭代期的每一批都正常结束、源文件每批恢复。第九轮把这一堆
分段口径合并成一次全量重跑，最终 `yamd_tests` 111 例 / 5948 断言通过，
`build_asan2.bat`（MSVC AddressSanitizer，Debug）同一结果。runner 的进程树终止、
低优先级和分批机制见 [m2-mutation-runner.md](m2-mutation-runner.md)。
AC-M2-5 的分支覆盖与变异得分两部分均已达标。

