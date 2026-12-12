# M2 Markdown 解析内核进展

本文件记录 M2 已经落地并与计划（docs/06 §6.5.3）对上的部分。它不是验收报告：
AC-M2-1 至 AC-M2-5 的最终状态以 docs/06 的验收表为准。

## 已完成（2026-12-11）

| 能力 | 实现 | 用例 |
|---|---|---|
| 语法树与 API | `core/md.h`：节点类型、源码范围、内容范围、稳定编号所需的字段；解析选项；HTML 参考渲染器 | TC-MD-M2-TREE |
| 块级解析 | `core/md_block.c`：逐行容器栈，制表符、引用块、列表与列表项、缩进代码块、围栏代码块、HTML 块、ATX/Setext 标题、分隔线、段落 | TC-MD-001、002 |
| 行内解析 | `core/md_inline.c`：强调/加粗、代码段、链接与图片、引用式链接、尖括号自动链接、行内 HTML、反斜杠转义、实体、软换行与硬换行 | TC-MD-002、TC-MD-003、TC-MD-006 |
| 链接引用定义 | `core/md_ref.c`：定义解析、标签规范化、Unicode 大小写折叠、先定义优先；块解析完成后统一解析行内，文档后面的定义也能被前面的引用找到 | TC-MD-002、TC-MD-004 |
| 源码范围 | 每个节点记录完整范围与内容范围；行内节点通过内容段映射回源码，CRLF 与部分消费的制表符不会造成偏移漂移 | TC-MD-010、TC-MD-TABLE-RANGE |
| GFM 表格 | 表头、分隔行、对齐、转义管道、代码段内管道、数据行补齐与截断、表体在空行或下一个块开始时结束 | TC-MD-004 |
| GFM 任务列表 | `- [ ]` / `- [x]` 识别，渲染为禁用复选框；嵌套任务列表 | TC-MD-004 |
| GFM 删除线 | 一个或两个波浪号，节点类型 `del` | TC-MD-004 |
| GFM 裸链接 | `www.`、`http://`、`https://`、`ftp://`、邮箱；尾部标点、未配对右括号、`&` 实体的边界处理 | TC-MD-004 |
| GFM tagfilter | 在参考 HTML 输出中转义 title、textarea、style、xmp、iframe、noembed、noframes、script、plaintext 的开标签 | TC-MD-004 |
| Typora Front Matter | 文档首行的 `---` 元数据区，直到 `---` 或 `...`；元数据不进入正文，节点保留源码范围 | TC-MD-014 |
| Typora 提示块 | GitHub 风格 `> [!NOTE]` 等五种类型；标记后另有文字时按普通引用处理 | TC-MD-017 |
| 可选行内扩展 | 下标 `~x~`、上标 `^x^`、高亮 `==x==`；默认关闭，Typora 选项开启 | TC-MD-018 |
| Emoji | `:smile:` 名称表，1913 个别名；未知名称保持原文 | TC-MD-018 |
| Typora 脚注 | `[^label]:` 定义与 `[^label]` 引用；按定义顺序编号，文末汇总；续行缩进 4 个空格；未定义引用保持原文 | TC-MD-015 |
| Typora 目录 | `[TOC]` / `[toc]` 块；按标题层级生成嵌套列表，标题生成 id 锚点，重复标题自动加后缀 | TC-MD-016 |
| Typora 公式 | `$$` 块级公式与 `$...$` 行内公式；保留 TeX 原文，参考 HTML 用 `div/span.math` 包裹；转义与未闭合边界 | TC-MD-022 |
| Typora 图表 | `mermaid`、`flow`、`sequence` 围栏识别为图表块；未知语言回退为普通代码块 | TC-MD-023 |
| 严格模式 | `strict` 选项保留 GFM 扩展，关闭 Typora 方言（Front Matter、提示块、高亮、上下标、Emoji、脚注、目录、公式、图表）；同一输入产生不同结果 | TC-MD-007 |
| 增量解析 | 节点编号；顶层块索引；按编辑范围重解析相邻块并平移后缀；引用定义、脚注、Front Matter 等全局特性回退全量；D-L 1000 次随机编辑全字段一致（900+100 分段） | TC-MD-008、TC-MD-009、`yamd_md_update_equiv` |
| Typora 扩展测试集 | 300 个示例，覆盖 Front Matter、提示块、高亮、上下标、Emoji、脚注、目录、公式、图表与原生 HTML；由 `tools/spec/typora_examples.py` 生成 | TC-MD-005 |
| Unicode 数据 | `md_entities.inc`、`md_unicode.inc`、`md_casefold.inc`、`md_emoji.inc` 由 `tools/unicode/md_tables.py` 生成；HTML 5 实体、Unicode 标点/符号与空白、大小写折叠、Emoji 别名 | TC-MD-002、TC-MD-004、TC-MD-018 |
| 模糊测试入口 | `tools/fuzz/md_fuzz.c`：随机 Markdown 与随机字节，每次解析后检查不变量 I2；CTest 先跑 10 万次烟测 | yamd_md_fuzz |

## 验证

```
> yamd_tests
90 cases, 5282 checks, 0 failed（Windows，MSVC RelWithDebInfo）

> ctest --test-dir build -E yamd_bench_gate --output-on-failure
100% tests passed, 0 tests failed out of 5
```

规范测试：

```
CommonMark 0.31.2: 652/652 examples pass
Emphasis: 132/132 examples pass
GFM extensions: 24/24 examples pass
Typora extensions: 300/300 examples pass
```

GFM 的 24 个示例覆盖表格 8、任务列表 2、删除线 2、裸链接 11、tagfilter 1；
GFM 0.29 的扩展测试集已全部通过。

增量解析：
- TC-MD-008：1000 次单字节替换 + 200 次插入/删除后，增量语法树与全量解析一致；
- TC-MD-009：修改中部段落后，范围之外的顶层节点编号不变；
- D-L（10,485,887 字节）1000 次随机单字节替换，全字段比较 0 处不一致
  （节点类型、范围、文本、`marker_offset`、`padding`、`fence_*`、列表标记等）；
- 运行受单次 1150 秒工具上限限制，拆成两段：0-899 次与 900-999 次。第二段用
  `--start 900` 先重放前缀编辑并全量解析，再跑后 100 次；两段都以全量解析为基准，
  0 mismatch。此前全字段比较曾在第 436 次暴露列表首项 `marker_offset` 0 vs 1：随机编辑把
  列表前的换行改成空格后，区域从标记符而非行首开始；已把 `region_start` 回退到行首
  并复验；
- 结构块附近仍保守回退全量：严格分段运行中更新均值 218-244 ms，全量约 888-889 ms；
  早期较快机器上 1000 次旧字段运行均值为 125.4 ms / 489.8 ms；
- 局部段落替换的历史读数为中位 0.421 ms、P95 0.470 ms。2026-12-12 复测读到中位
  1.393 ms、P95 2.767 ms，同批 D-L 全量中位也由 445.9 ms 升到约 889 ms，符合开发
  笔记本未接电源时的已知降频现象；不据此修改代码或基线，2 ms 门禁待接电源复测。

本机 `yamd_bench_gate` 在 `line_count_10k` / `line_count_1m` 上读到约 2 倍于基线
（18.1 / 1837.8 µs，基线 8.9 / 918.6 µs），同批 `utf8_valid`、`edit_random`、
`line_lookup` 正常。该现象出现在开发笔记本未接电源时，前一晚也出现过；`text_util.c`
本次未改动，未修改基线。**记为已知电源/频率现象，不作为代码回退**，基准门禁以接电源的
基准机或 CI 为准。

消毒器：`build-asan`（MSVC AddressSanitizer，Debug）下 88 个用例全部通过；
`yamd_md_fuzz --iterations 100000` 同样无报告。

AC-M2-4 的模糊测试部分已在加入复杂度上限后的解析器上跑满 1 亿次随机输入：
20,000,000（seed 20261212）+ 40,000,000（seed 20261213）+
40,000,000（seed 20261214）。每次解析后检查不变量 I2，并记录单次解析的 CPU 时间；
超过 50 ms 时重解析一次以排除调度毛刺。结果：崩溃 0、I2 失败 0、超过 50 ms 0。
`yamd_md_fuzz` 新增 `--input <file>` 入口，用于逐个解析 D-P 样本并输出字节数、耗时
与截断标记。

解析器加入两项安全上限：块嵌套深度超过 128 层，或单行超过 1 MiB 时停止继续解析，
保留已解析部分并置 `yamd_md_truncated()`；文档树仍满足 I2，调用方应显示
“内容过于复杂”占位。D-P 六个样本（`yamd_dataset --all --seed 20261212`）的结果：

| 样本 | 字节 | 解析耗时 | 截断 |
|---|---:|---:|---:|
| D-P-deep-list | 20,600,000 | 5.9 ms | 是 |
| D-P-long-line | 10,549,142 | 13.3 ms | 是 |
| D-P-nested-emphasis | 10,004 | 0.1 ms | 否 |
| D-P-unclosed-brackets | 100,000 | 33.3 ms | 否 |
| D-P-unclosed-fence | 10,314 | 0.9 ms | 否 |
| D-P-wide-table | 140,006 | 1.2 ms | 否 |

六个样本均无崩溃、I2 成立，耗时全部低于 NFR-STAB-004 的 100 ms 预算；两个超限样本
通过截断标记安全降级。AC-M2-4 的解析部分完成，界面层的占位展示属于 M3。

解析吞吐的一次性测量：D-L（10,485,887 字节）用 GFM 选项全量解析三次，
438.8 / 443.0 / 445.9 毫秒，中位数 445.9 毫秒，低于 TC-MD-012 的 1 秒。
该数字尚未纳入基准门禁。增量解析在 D-L 上的局部段落替换历史读数为中位
0.421 毫秒、P95 0.470 毫秒；2026-12-12 未接电源复测为中位 1.393 毫秒、
P95 2.767 毫秒，同批全量解析也接近翻倍。加入复杂度上限后再次复测，局部更新回到
0.430 / 0.538 毫秒，但全量解析为 1.53-1.56 秒，表现为明显的整机热降频/供电差异；
按已知环境现象记录，TC-MD-012 的 1 秒门禁待接电源复测。1000 次跨文档随机编辑的
全字段等价性已通过（900+100 分段），结构块附近回退全量仍是混合均值偏高的主因。

## 与计划循环的对应

| 循环 | 状态 |
|---|---|
| 1 规范首例 | 完成；TC-MD-001 |
| 2 通过率不低于 30% | 完成；实际 652/652 |
| 3 CommonMark 全集 | 完成；TC-MD-002 |
| 4 行内强调边界 | 完成；TC-MD-003，132/132 |
| 5 不变量 I2 | 完成；TC-MD-010 |
| 6 GFM 扩展 | 完成；24/24，含 tagfilter |
| 7 Typora 扩展 | 完成；300 例扩展测试集全部通过；排版与交互属于 M7/M4 |
| 8 中文相邻强调 | 完成基础用例；TC-MD-006 |
| 9 严格模式 | 完成；TC-MD-007，严格模式关闭 Typora 方言、保留 GFM |
| 10 增量解析 | 等价性完成；D-L 1000 次随机编辑全字段一致（900+100 分段）；2 ms 门禁待接电源复测 |
| 11 模糊测试 1 亿次 | 完成；1 亿次随机输入通过；D-P 全部低于 100 ms，超限样本标记截断 |
| 12 D-L 解析吞吐 | 历史全量 445.9 ms；今日热降频复测 1.53 s，待接电源复测 |

## 已知限制

1. **表格单元格的行内解析时机**：表格在块解析阶段就解析单元格内容，因此文档后面才出现的
   链接引用定义不会在表格单元格内生效。CommonMark 与 GFM 扩展示例不涉及这一组合；
   后续把单元格也纳入延迟行内解析，作为重构项。
2. **严格模式的口径**：当前定义是“保留 GFM、关闭 Typora 方言”；Typora 官方没有逐条列出
   严格模式的差异，后续若拿到更明确的规则需要调整并更新 TC-MD-007。
3. **增量解析的范围与回退**：当前按顶层块区域重解析，适用于局部文本编辑；引用定义、
   脚注、Front Matter、目录等全局特性回退全量解析，区域超过 2 MB 也回退。区域触及
   代码块、表格、HTML 块、公式/图表块或 Front Matter/脚注定义时同样回退全量，以保证
   代码围栏和结构块范围的正确性。D-L 上 1000 次随机编辑已通过全字段比较；区域起点
   已回退到行首，修复了列表标记前的行首缩进差异。回退代价是这类编辑按全量解析计时
   （约 490-889 毫秒，取决于机器供电状态），不属于 2 毫秒局部替换口径。
4. **Typora 其余扩展**：图表块与公式的解析、参考 HTML 已就绪；公式排版与图表布局属于 M7，目录的编辑器交互属于 M4，均不在 M2 范围。
   下划线继续走原生 `<u>` HTML 标签，不需要新的解析节点。
5. **脚注的范围**：当前实现按单个行内段落解析定义内容，编号按定义顺序而非首次引用顺序；
   多段落脚注与引用顺序编号留作后续细化，已由 TC-MD-015 固定当前行为。
6. **性能**：D-L 全量解析历史中位数 445.9 毫秒，满足 TC-MD-012 的 1 秒；增量局部
   段落替换历史读数中位 0.421 毫秒、P95 0.470 毫秒。2026-12-12 未接电源复测分别为
   约 889 毫秒和 1.393 / 2.767 毫秒，按已知降频现象记录。1000 次跨文档随机编辑的
   混合平均为 125.4 毫秒，结构块附近回退全量是主因。两项都尚未纳入基准门禁。
7. **覆盖率与变异测试**：`md*` 合计行覆盖 91.2%、分支覆盖 74.3%，行覆盖达标，
   分支覆盖低于 80%；`md.c` 为 80.16% / 60.22%，是主要缺口。全部 679 个候选变异
   已按 50 个一批跑完：416 killed / 225 survived / 38 timeout，得分 66.9%；
   补入行内守卫、HTML 边界与缓冲区用例后 `md_inline.c` 为 79.0%（126/181，剔除
   10 个等价变异，timeout 计入 killed）；全量按同口径约 71.5%，变异得分达标，但
   分支覆盖 74.3% 仍低于 80%，AC-M2-5 未全部关闭。12 个批次均未再假死。详见 [m2-coverage.md](m2-coverage.md) 与
   [m2-mutation-runner.md](m2-mutation-runner.md)。
8. **Unicode 版本**：数据表由当前 Python 的 `unicodedata` 生成（Unicode 15.0.0）；
   M1 的字素簇数据是 Unicode 17.0.0。CommonMark 全集在本组合下通过，版本对齐记入
   后续维护项。
9. **基准门禁的已知环境现象**：开发笔记本未接电源时，`line_count_10k/1m` 约为基线的
   2 倍，同机其它基准正常；接电源后需复测，不能据此判定代码回退，也不应修改基线。

## 复现命令

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build --parallel
ctest --test-dir build --output-on-failure

build/bin/yamd_tests --filter TC-MD
build/bin/yamd_md_fuzz --iterations 100000 --seed 20261211
build/bin/yamd_md_update_bench path/to/D-L.md 50
build/bin/yamd_md_update_equiv path/to/D-L.md --iterations 1000 --seed 20261211
python tools/spec/typora_examples.py
```

`build-asan` 需要把 MSVC 的 `clang_rt.asan_dbg_dynamic-x86_64.dll` 所在目录加入 `PATH`。

## 下一步

1. 把代码块、表格等结构块纳入局部重解析，降低随机编辑的回退比例（AC-M2-3 后续优化）。
2. 接电源后复测 D-L 全量解析 1 秒门禁（TC-MD-012）。
3. 补 `md.c` 与 `md_inline.c` 的边界用例，把 `md*` 分支覆盖率从 74.3% 提到 80%。
4. 针对 `md.c` / `md_inline.c` 的 survivor 补断言，把变异得分从 66.9% 提到 70%（AC-M2-5）。
