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
| Unicode 数据 | `md_entities.inc`、`md_unicode.inc`、`md_casefold.inc` 由 `tools/unicode/md_tables.py` 生成；HTML 5 实体、Unicode 标点/符号与空白、大小写折叠 | TC-MD-002、TC-MD-004 |
| 模糊测试入口 | `tools/fuzz/md_fuzz.c`：随机 Markdown 与随机字节，每次解析后检查不变量 I2；CTest 先跑 10 万次烟测 | yamd_md_fuzz |

## 验证

```
> yamd_tests
75 cases, 1090 checks, 0 failed（Windows，MSVC RelWithDebInfo）

> ctest --test-dir build --output-on-failure
100% tests passed, 0 tests failed out of 6
```

规范测试：

```
CommonMark 0.31.2: 652/652 examples pass
Emphasis: 132/132 examples pass
GFM extensions: 23/23 examples pass
```

GFM 的 23 个示例覆盖表格 8、任务列表 2、删除线 2、裸链接 11。GFM 0.29 的
Disallowed Raw HTML（tagfilter）扩展尚未实现，因此 GFM 扩展测试集还差 1 个示例。

消毒器：`build-asan`（MSVC AddressSanitizer，Debug）下 75 个用例全部通过；
`yamd_md_fuzz --iterations 100000` 同样无报告。普通构建下另跑过 100 万次随机输入，
无失败；夜间任务的 1 亿次尚未执行。

解析吞吐的一次性测量：D-L（10,485,887 字节）用 GFM 选项全量解析三次，
438.8 / 443.0 / 445.9 毫秒，中位数 445.9 毫秒，低于 TC-MD-012 的 1 秒。
该数字尚未纳入基准门禁，增量解析的 2 毫秒门槛没有测量。

## 与计划循环的对应

| 循环 | 状态 |
|---|---|
| 1 规范首例 | 完成；TC-MD-001 |
| 2 通过率不低于 30% | 完成；实际 652/652 |
| 3 CommonMark 全集 | 完成；TC-MD-002 |
| 4 行内强调边界 | 完成；TC-MD-003，132/132 |
| 5 不变量 I2 | 完成；TC-MD-010 |
| 6 GFM 扩展 | 部分完成；表格、任务列表、删除线、裸链接通过，tagfilter 未做 |
| 7 Typora 扩展 | 未开始 |
| 8 中文相邻强调 | 完成基础用例；TC-MD-006 |
| 9 严格模式 | 选项已留出，行为未实现 |
| 10 增量解析 | 未开始 |
| 11 模糊测试 1 亿次 | 入口已就绪；1 亿次夜间运行与 D-P 样本待跑 |
| 12 D-L 解析吞吐 | 全量解析已测（中位数 445.9 ms）；增量耗时未测 |

## 已知限制

1. **表格单元格的行内解析时机**：表格在块解析阶段就解析单元格内容，因此文档后面才出现的
   链接引用定义不会在表格单元格内生效。CommonMark 与 GFM 扩展示例不涉及这一组合；
   后续把单元格也纳入延迟行内解析，作为重构项。
2. **严格模式**：`yamd_md_options.strict` 目前不改变解析结果。FR-WYS-020 的差异需要先
   确定 Typora 严格模式的具体规则，再补 TC-MD-007。
3. **增量解析**：当前每次都是全量解析。TC-MD-008、TC-MD-009 与 AC-M2-3 尚未开始。
4. **性能**：D-L 全量解析中位数 445.9 毫秒，满足 TC-MD-012 的 1 秒；单次增量解析
   尚未实现，AC-M2-3 的 2 毫秒门槛没有证据，且该测量尚未固化为基准用例。
5. **覆盖率与变异测试**：`md` 模块的 AC-M2-5 尚未测量。
6. **Unicode 版本**：数据表由当前 Python 的 `unicodedata` 生成（Unicode 15.0.0）；
   M1 的字素簇数据是 Unicode 17.0.0。CommonMark 全集在本组合下通过，版本对齐记入
   后续维护项。
## 复现命令

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build --parallel
ctest --test-dir build --output-on-failure

build/bin/yamd_tests --filter TC-MD
build/bin/yamd_md_fuzz --iterations 100000 --seed 20261211
```

`build-asan` 需要把 MSVC 的 `clang_rt.asan_dbg_dynamic-x86_64.dll` 所在目录加入 `PATH`。

## 下一步

1. Typora 扩展测试集（不少于 300 例）：Front Matter、脚注、目录、提示块、公式、上下标、
   高亮、Emoji、下划线；先补测试数据，再按扩展逐项实现。
2. tagfilter 扩展与 TC-MD-004 的 24/24。
3. 严格模式规则与 TC-MD-007。
4. 增量解析：以块为单位的重解析、节点编号稳定、TC-MD-008/009。
5. D-L 吞吐与增量耗时基准，补 AC-M2-3 的证据。
6. 夜间 1 亿次模糊测试与覆盖率、变异测试。
