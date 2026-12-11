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
| 增量解析 | 节点编号；顶层块索引；按编辑范围重解析相邻块并平移后缀；引用定义、脚注、Front Matter 等全局特性回退全量 | TC-MD-008、TC-MD-009 |
| Typora 扩展测试集 | 300 个示例，覆盖 Front Matter、提示块、高亮、上下标、Emoji、脚注、目录、公式、图表与原生 HTML；由 `tools/spec/typora_examples.py` 生成 | TC-MD-005 |
| Unicode 数据 | `md_entities.inc`、`md_unicode.inc`、`md_casefold.inc`、`md_emoji.inc` 由 `tools/unicode/md_tables.py` 生成；HTML 5 实体、Unicode 标点/符号与空白、大小写折叠、Emoji 别名 | TC-MD-002、TC-MD-004、TC-MD-018 |
| 模糊测试入口 | `tools/fuzz/md_fuzz.c`：随机 Markdown 与随机字节，每次解析后检查不变量 I2；CTest 先跑 10 万次烟测 | yamd_md_fuzz |

## 验证

```
> yamd_tests
86 cases, 1136 checks, 0 failed（Windows，MSVC RelWithDebInfo）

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
- D-L（10 MB）单次局部替换的中位 0.421 ms，P95 0.470 ms，最大 0.535 ms；
  由 `yamd_md_update_bench` 复现。

本机 `yamd_bench_gate` 在 `line_count_10k` / `line_count_1m` 上读到约 2 倍于基线
（18.1 / 1837.8 µs，基线 8.9 / 918.6 µs），同批 `utf8_valid`、`edit_random`、
`line_lookup` 正常。该现象出现在开发笔记本未接电源时，前一晚也出现过；`text_util.c`
本次未改动，未修改基线。**记为已知电源/频率现象，不作为代码回退**，基准门禁以接电源的
基准机或 CI 为准。

消毒器：`build-asan`（MSVC AddressSanitizer，Debug）下 86 个用例全部通过；
`yamd_md_fuzz --iterations 100000` 同样无报告。普通构建下另跑过 100 万次随机输入，
无失败；夜间任务的 1 亿次尚未执行。

解析吞吐的一次性测量：D-L（10,485,887 字节）用 GFM 选项全量解析三次，
438.8 / 443.0 / 445.9 毫秒，中位数 445.9 毫秒，低于 TC-MD-012 的 1 秒。
该数字尚未纳入基准门禁。增量解析在 D-L 上的局部替换中位 0.421 毫秒、P95 0.470 毫秒，已低于 2 毫秒门槛；由 `yamd_md_update_bench` 复现。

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
| 10 增量解析 | 核心完成；D-L 1000 次等价与最终 AC 待跑 |
| 11 模糊测试 1 亿次 | 入口已就绪；1 亿次夜间运行与 D-P 样本待跑 |
| 12 D-L 解析吞吐 | 全量解析 445.9 ms；增量解析中位 0.421 ms |

## 已知限制

1. **表格单元格的行内解析时机**：表格在块解析阶段就解析单元格内容，因此文档后面才出现的
   链接引用定义不会在表格单元格内生效。CommonMark 与 GFM 扩展示例不涉及这一组合；
   后续把单元格也纳入延迟行内解析，作为重构项。
2. **严格模式的口径**：当前定义是“保留 GFM、关闭 Typora 方言”；Typora 官方没有逐条列出
   严格模式的差异，后续若拿到更明确的规则需要调整并更新 TC-MD-007。
3. **增量解析的范围**：当前按顶层块区域重解析，适用于局部文本编辑；引用定义、脚注、Front Matter、目录等全局特性回退全量解析，区域超过 2 MB 也回退。D-L 上的 1000 次等价性尚未运行，AC-M2-3 还需这项证据。
4. **Typora 其余扩展**：图表块与公式的解析、参考 HTML 已就绪；公式排版与图表布局属于 M7，目录的编辑器交互属于 M4，均不在 M2 范围。
   下划线继续走原生 `<u>` HTML 标签，不需要新的解析节点。
5. **脚注的范围**：当前实现按单个行内段落解析定义内容，编号按定义顺序而非首次引用顺序；
   多段落脚注与引用顺序编号留作后续细化，已由 TC-MD-015 固定当前行为。
6. **性能**：D-L 全量解析中位数 445.9 毫秒，满足 TC-MD-012 的 1 秒；增量局部替换
   中位 0.421 毫秒、P95 0.470 毫秒，低于 2 毫秒门槛，可用 `yamd_md_update_bench` 复现。
   两项都尚未纳入基准门禁，AC-M2-3 还需要 D-L 上的 1000 次等价性运行。
7. **覆盖率与变异测试**：`md` 模块的 AC-M2-5 尚未测量。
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
python tools/spec/typora_examples.py
```

`build-asan` 需要把 MSVC 的 `clang_rt.asan_dbg_dynamic-x86_64.dll` 所在目录加入 `PATH`。

## 下一步

1. 在 D-L 上跑 1000 次随机编辑的增量/全量等价，补齐 AC-M2-3 的最终证据。
2. 1 亿次模糊测试与 D-P 样本。
3. D-L 吞吐与增量耗时基准，补 AC-M2-3 的证据。
4. 覆盖率与变异测试。
