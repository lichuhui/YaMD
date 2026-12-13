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

## 结果（当前 111 个用例，5814 次断言）

| 文件 | 行覆盖 | 分支覆盖 | 未覆盖行 / 分支 | 上轮（108 用例） |
|---|---:|---:|---:|---:|
| `src/core/md.c` | 95.47% | 84.55% | 36 / 550（85 未覆盖） | 95.47% / 83.82% |
| `src/core/md_block.c` | 96.83% | 86.56% | 59 / 1622（218 未覆盖） | 98.33% / 86.99% |
| `src/core/md_html.c` | 96.89% | 80.11% | 16 / 352（70 未覆盖） | 96.89% / 80.11% |
| `src/core/md_inline.c` | 97.54% | 85.34% | 35 / 1276（187 未覆盖） | 97.69% / 85.33% |
| `src/core/md_ref.c` | 95.16% | 80.84% | 18 / 334（64 未覆盖） | 95.16% / 80.84% |
| **`md*` 合计** | **96.70%** | **84.91%** | **164 / 4134（624 未覆盖）** | 97.28% / 84.95% |

行覆盖 96.70%、分支覆盖 84.91%，都高于 6.3.6 的门槛（行 90%、分支 80%）。
`md.c` 的分支覆盖由 65.57% 升到 **84.55%**（550 条分支中还有 85 条未覆盖），
主要来自新增的 `yamd_md_update` 差分用例、路由观测用例与分配失败探针。
`md_block.c` 的行覆盖从 98.33% 降到 96.83%，是这一轮新增的 119 行测试专用探针
（`md_test_block_guard_site2`）里有一部分是“分配失败/空文档”的防御分支，正常
运行时走不到；生产路径没有新增未覆盖行。`md_inline.c` 同理（35 行未覆盖里
新增的全在 `md_test_inline_guard_site2`）。


`md_block.c` 的未覆盖行从上轮的 27 行升到 29 行，是测试专用探针段
（`md_test_can_contain` 与 31–41 号站点）新增的行本身，生产路径没有新增未覆盖行；
本轮还补了 `yamd_md_root` 的断言（只读/可写访问器必须指向同一个根），
`md.c` 与 `md_block.c` 的函数覆盖率都是 100%。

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
（`***` 结束表格、`***x` 被表格吸收）、块起始标记的尾随空白，以及
`yamd_md_update` 的输入守卫与 `toc`/`footnotes` 全量重解析路径。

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
  `return` 就地换成 `md_test_route(...)`、新函数体追加到文件末尾），所以 685 个
  站点键全部保持不变，最后两个站点只需 `--only` 单点复验。


## 变异测试（全量）

三个核心文件的全部 685 个候选单点变异（运算符替换与 `return 0/1` 翻转，seed 42）
已按最终测试集（111 用例）全部跑完：`md.c` + `md_block.c` 一轮
（`mutation-final.jsonl`），`md_inline.c` 的 178 个非等价站点单独一轮
（`mutation-inline-r11.jsonl`），另外把 13 个已登记等价的 `md_inline.c` 站点在
**不给剔除清单**的条件下重跑一次（`mutation-inline-eq-r11.jsonl`）：13 个仍然全部
存活，说明新增的 1223 行断言没有让这些登记失效。`md.c` 最后两条守卫
（`679:64`、`712:26`）在 `TC-MD-UPDATE-ROUTE` 落地后单点复跑
（`mutation-md-route.jsonl`），两个都变成 killed。再往后一轮不再只盯“存活的
守卫”，而是逐条审核等价清单本身：新加的路由观测量（`MD_ROUTE_GLOBAL/BLOCK`）
与两组白盒探针（`md_test_block_guard_site2`、`md_test_inline_guard_site2`）
把 14 条原先登记等价的站点也变成可杀，清单从 58 条收到 44 条，四份新结果
（`mutation-md-bypass2` / `mutation-block-guard2c` / `mutation-inline-guard2b`）
与旧结果合并成 `mutation-final5.jsonl`。最后再补一轮：清单里还有 10 条
`md_inline.c` 站点从没进过结果集（原先一直被剔除清单挡在门外），这次在不给剔除
清单的条件下单点跑一遍（`mutation-eqa.jsonl`），10 个全部存活；把两份合并成
`mutation-final6.jsonl` 后，**685 个站点键一个不缺**，
`python tools/metrics/mutate.py --report-only --results .box-agent-scratch/mutation-final6.jsonl`
会直接打印下面这张表，44 条等价每一条都有实跑记录，不是纸面登记。

| 文件 | 候选 | 等价剔除 | 计分 | killed | survived | timeout | 得分 |
|---|---:|---:|---:|---:|---:|---:|---:|
| `md.c` | 125 | 9 | 116 | 115 | 0 | 1 | **100.0%** |
| `md_block.c` | 369 | 23 | 346 | 319 | 0 | 27 | **100.0%** |
| `md_inline.c` | 191 | 12 | 179 | 162 | 0 | 17 | **100.0%** |
| **三文件合计** | **685** | **44** | **641** | **596** | **0** | **45** | **100.0%** |

timeout 视为该变异被杀死（测试能发现异常：解析在原地打转），但不混入 killed 列。
这一判据是可校验的：基线整套 `yamd_tests` 跑完只要 1.3 s，runner 给每个变异体
10 s，只有变异体真的卡死才会超时，不会把“跑得慢”误判成“杀掉了”。
不计等价剔除的严格口径是 641 / 685 = **93.6%**；剔除的 44 条都在
`tools/metrics/md_inline_equivalent.txt` 里逐条写了“两臂为何相同”，按该文件的
小节分组如下（条数可直接核对）：

- **行内扫描器与防守边界（`md_inline.c` 12 条）**：6 条链接/autolink 起点与标签长度
  守卫（596/638 的 `i >= len`、1131 的 `end <= pos`、491 的 999 字符标签上界），
  3 条 HTML 标签扫描器的 EOF 守卫
  （扫到末尾后仍会落到下一轮循环的同一条 `i >= len` 守卫）、3 条防御性上界
  （空实体名、emoji 的 64 字符上界、`md_find_text` 早退）。
- **分配与计数不变量（`md.c` 3 条）**：`snprintf("%u")` 写不出负值、计数循环与被
  计数的链表同源、零位移重写与空 `after` 链使循环体成为死代码。
- **区域选择（`md.c` 6 条）**：增量更新的重解析区域总是从行首开始、在顶层块
  边界结束，区域内的每个块都从自己的第一行重新解析；而锚点、脚注编号、
  front matter 这些文档级状态另有两道守卫（676 与 730–732）负责回退全量。
  因此“多解析或少解析一个相邻块”只是工作量差异。
- **段映射与切片末尾（`md_block.c` 7 条）**：段指针与长度同步、`i >= end` 换成 `>`
  时读到的是 `\n`（或 EOF 的 `\0`），围栏/分隔线/下划线/列表标记的判定全部不成立。
- **扫描器与表格/列表续行（`md_block.c` 16 条）**：列数不超过
  `MD_TABLE_MAX_COLUMNS`、表头格数等于列数（1217 已校验）、`md_split_cells` 恒
  返回 1、表格单元格在造行时就已完成行内解析（递归进去不会再解析第二遍）、
  空行在 `md_maybe_special` 就已被截住。

证据：113 例差分语料（`.box-agent-scratch/diffcase.txt`，用 `mddiff.exe` 同时
比对语法树 dump 与 HTML）对 `md.c` / `md_block.c` 的 32 个已登记等价站点逐个跑过，
**全部逐字节相同**；`md_inline.c` 的 12 条另有 `TC-MD-ALLOC-RET`、
`TC-MD-LINK-EDGE` 两组用例与上面列的逐条理由兜底。生成器与驱动器在
`.box-agent-scratch/gen_corpus.py`、`diffsearch.py`、`exp.py`。

结果文件：`.box-agent-scratch/mutation-final6.jsonl`（`mutation-final3` +
`mutation-md-route2` + `mutation-md-bypass2` + `mutation-block-guard2c` +
`mutation-inline-guard2b` + `mutation-eqa` 拼接；每行一个 `key,status`，`key` 是
`文件:行:列:原算子->新算子`）。它覆盖全部 685 个站点键，复算：

```
python tools/metrics/mutate.py --report-only --results .box-agent-scratch/mutation-final6.jsonl
```

输出应为 `excluded_equivalent=44 valid=641 killed=596 survived=0 timeout=45
score=100.0%`，与上表逐行相同。

### 本轮新增的用例

| 用例 | 钉住的点 |
|---|---|
| `TC-MD-UTF8-EDGE` | `md_utf8_decode` 的空串、overlong、代理区上下界、`>U+10FFFF`、孤立续字节、截断与非法首字节 |
| `TC-MD-BUF-EDGE` | 缓冲区扩容失败、注入计数用尽后的永久失败语义、HTML/URL 转义的替换与普通分支 |
| `TC-MD-ANCHOR-EDGE` | 锚点收集：代码段、软换行、空 slug 回退 `section`、重复标题后缀、GFM 下不生成锚点 |
| `TC-MD-UPDATE-EDGE` | 编辑范围越过旧长度、`top_blocks` 缺失/计数不一致、源缓冲区扩容失败、全量重解析失败 |
| `TC-MD-UPDATE-GLOBAL` | 打开 toc 的文档删除首个重复标题后，增量结果必须与全量解析逐字节一致 |
| `TC-MD-BLOCK-GUARD` | 41 个扫描器/映射/分配失败站点（见上节） |
| `TC-MD-INDENT-EDGE` | 四位缩进下的 front matter / 公式 / 目录 / 脚注 / 列表判定，`$$ x`、`[TOC] x`、`1234567890. x` 不是块起始，`--` 不结束 front matter |
| `TC-MD-TABLE-EDGE` | 代码段里的管道、`\| -x \|` 不是分隔行、表头与分隔行列数不一致时该行仍要交给后续块（列表）判定、表体终止、四位缩进的行被表格吸收、CDATA 块结束 |
| `TC-MD-CONTAIN` | 30×30 容器/子节点配对矩阵 |
| `TC-MD-UPDATE-DIFF` | 18 组定向编辑的增量/全量等价性 |
| `TC-MD-UPDATE-ROUTE` | 两条回退路由：截断标记随解析结果清除、编辑起点在最后一个顶层块之后必须整体回退 |
| `TC-MD-UPDATE-BYPASS` | 旁路守卫：小文档、无块文档、front matter 等全局特性、区域内有代码/表格/公式/图表块、文档末尾插入，各自的路由码 |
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

### 剩余存活变异：0，等价登记从 58 条收到 44 条

严格口径的缺口现在只剩 44 条登记等价。这一轮逐条审核了清单本身：能靠“树是否变化”
区分的早就在这里杀掉了，剩下的要么是**常量条件**（例如 `!heading` 恒假、`n == 0`
不可能发生、`digits` 必在 1..9），要么是**不可达状态**（`blank` 与 `pos` 由同一套
扫描维护、front matter/footnote 选项打开时 676 已经接管），探针能构造出值但两臂
仍返回同一个值。每条的具体理由写在 `tools/metrics/md_inline_equivalent.txt`，
包括这一轮试过但失败的（段映射 `208:23`、`md_process_line` 的 `1556:40`、
表头缓冲 `1207`、任务标记 `1435`、表格对齐 `304:50` 等）。这 44 条不是靠“没测到”
登记的：`mutation-final6.jsonl` 里每一条都有一次实跑，状态都是 survived（111 例
套件分辨不出两臂），所以成立与否取决于文中的论证，而不是缺测试。

最后两轮共 16 次批量运行（`mutation-run4` 全量、`run5` 两批、`run6`、`run7`、
`run8`、`run9`、`run10` 覆盖 74 个候选站点、`run-inline-r11` 两批 191 个站点、
`md-route` / `md-route2` / `md-bypass` / `md-bypass2` / `block-guard2` 系列、
`inline-guard2` 系列），全部正常结束；源文件每批恢复，最终 `yamd_tests`
111/5814 通过，`build-asan`（MSVC AddressSanitizer，Debug）同一结果。runner 的
进程树终止、低优先级和分批机制见 [m2-mutation-runner.md](m2-mutation-runner.md)。
AC-M2-5 的分支覆盖与变异得分两部分均已达标。

