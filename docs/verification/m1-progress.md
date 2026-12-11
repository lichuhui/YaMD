# M1 文本内核进展

本文件记录 M1 已经落地并与计划（docs/06 §6.5.2）对上的部分。它不是验收报告：
各 AC 的最终状态以 docs/06 的验收表为准；本轮收口 AC-M1-4，并为 AC-M1-5 补上矩阵用例。

## 已完成（2026-12-10）

| 能力 | 实现 | 用例 |
|---|---|---|
| 行索引 | `yamd_doc_line_count` / `yamd_doc_line_start` / `yamd_doc_line_col`；数组索引，编辑后惰性重建；CRLF、LF、CR 都算一个换行 | TC-TXT-003 |
| 编辑器取行 | `src/shell/editor_view.c` 改用行索引，CRLF/CR 文件不再显示成一行，换行字节不绘制；换行结尾时光标仍在最后一行末尾 | TC-SHELL-002、003、008 |
| 状态栏行列 | `yamd_text_line_col` 与行索引使用同一套换行定义 | TC-TXT-M0-005 |
| 事务 | `yamd_doc_begin_transaction` / `yamd_doc_end_transaction`，一个事务可含多处修改 | TC-TXT-006 |
| 撤销与重做 | `yamd_doc_undo` / `yamd_doc_redo`，恢复执行前后的选区；新事务清空重做栈 | TC-TXT-006 |
| 输入合并 | 同一合并键、1 秒内、位置连续的输入或退格合并为一步撤销 | TC-TXT-007 |
| 位置映射 | `yamd_doc_replace` 不移动光标，按规则平移或夹取选区端点 | TC-TXT-008 |
| 历史上限 | 默认 2000 步或 32 MB，先到者为准；`yamd_doc_set_undo_limit` 供测试收紧 | TC-TXT-009 |
| 偏移合法性 | 编辑边界必须落在字符边界上；落在多字节字符中间的请求被拒绝，缓冲区不变 | TC-TXT-005 |
| 片段表 | 原文与追加段两段存储，片段以 treap 组织并带子树字节数；查找、拆分、合并都是 O(log n)，编辑不再搬移全文；`yamd_doc_text` 按需物化缓存 | TC-TXT-010-SMOKE |
| 编辑性能基准 | `tools/bench` 的 `edit_random_1m`：1 MB、每轮 1 万次随机单字节替换；基线 5.8892 µs/次，25% 门禁，目标 20 µs | TC-TXT-011 |
| 行定位基准 | `tools/bench` 的 `line_lookup_10m`：10 MB、索引建一次、每轮 10 万次随机偏移→行列；基线 1.0596 µs/次（三次中最慢），25% 门禁，目标 2 µs | TC-TXT-012 |
| 随机对照 | 2 万次随机插入/删除/替换后，片段表与朴素数组逐字节一致 | TC-TXT-010-SMOKE |
| 字素簇 | `core/grapheme.c`：UAX #29 的 GB3 至 GB13，含 Unicode 17 的 GB9c（InCB 连写辅音）；属性表由 `tools/unicode/grapheme_data.py` 从 UCD 17.0.0 生成 | TC-TXT-004、TC-TXT-004-UAX |
| 字素导航 | 光标左右、退格按字素簇移动；编辑器右方向键接上 `yamd_doc_right` | TC-TXT-004 |
| 编码往返 | `core/encoding.c`：POSIX 用 iconv，Windows 用代码页 API（GB18030 54936、Big5 950、Shift_JIS 932）；`yamd_doc.encoding` 记录原编码，保存按原编码写回 | TC-TXT-014 |
| 编码分配失败 | 转换器的缓冲区分配走测试钩子，逐点失败 UTF-8 副本、空输入、宽字符、输出与回读校验缓冲区 | TC-TXT-014-OOM |
| 无修改往返 | 打开后不修改直接保存；UTF-8、GB18030、Big5、Shift_JIS 与 LF/CRLF/CR 的 12 组组合逐字节一致 | TC-TXT-014-EOL |
| Win32 API 失败 | 逐次失败 `MultiByteToWideChar` / `WideCharToMultiByte` 的第一次和第二次调用，清理部分缓冲区 | TC-TXT-014-WINAPI |
| 文本模糊测试 | `tools/fuzz/text_fuzz.c`：1000 万次随机编辑，逐步检查 I1（UTF-8 合法）、I8（选区在字素边界）并与朴素数组逐字节对照；CTest `yamd_text_fuzz`，种子 20261211 | TC-TXT-010 |
| 正式编号映射 | TC-TXT-001/002 复用 M0 的插入与多处编辑用例，TC-TXT-013 复用 M0 的 BOM 用例，均以 M1 编号登记 | TC-TXT-001、002、013 |
| 文档分配失败 | `doc.c` 的 `malloc`/`calloc`/`realloc` 走测试钩子，逐点失败编辑、事务、撤销/重做、行索引与路径副本；文档保持旧内容或完成编辑，不留下半更新状态 | TC-TXT-M1-OOM |

## 验证

```
> yamd_tests
67 cases, 1063 checks, 0 failed（Windows；POSIX 少一个 Windows 专用 API 用例）

> ctest --test-dir build --output-on-failure
100% tests passed, 0 tests failed out of 5
```

`yamd_text_fuzz` 正常构建下 10,000,000 次约 50 秒；MSVC AddressSanitizer 下约 6 分 25 秒，
无内存报告。

UAX #29 的官方 `GraphemeBreakTest.txt`（767 条）全部通过；该文件放在 `tests/data/`，
由 TC-TXT-004-UAX 逐行读取。MSVC AddressSanitizer 的 Debug 构建同样通过。

基准门禁仍然通过；`make_input` 已改为复制 17 字节的完整行（含换行），`line_count_10k/1m` 因此真正统计换行，
重新录制为 8.8815 / 918.645 µs（三次中位数）；`edit_random_1m` 也在同一门禁里，录制中位数为 5.8892 µs/次：

```
line_count_10k  8.8815 us  baseline 8.8815 us  0.00%  ok
line_count_1m 918.6450 us baseline 918.6450 us 0.00%  ok
line_lookup_10m 0.51 us baseline 1.0596 us (slowest of three recordings) ok
```

TC-TXT-011 已作为 `edit_random_1m` 进入 bench 程序与 CTest 门禁。三种录制运行的中位数
为 5.8892 µs/次（1 MB，每轮 1 万次随机单字节替换），写在
`tests/data/bench-baseline-windows.tsv`；`yamd_bench_gate` 以 25% 为上限。

TC-TXT-012 已作为 `line_lookup_10m` 进入同一门禁：10 MB 文档、行索引只建一次、每轮
10 万次随机偏移→行列查询。三次录制在 0.56–1.06 µs 之间，基线记录最慢的 1.0596 µs，
避免 25% 门禁被这台笔记本的时钟状态触发；目标 2 µs。
```

## 与循环顺序的偏差

计划把片段表（循环 3）、平衡树行索引（循环 5）、字素簇（循环 6）、编码（循环 13）
排在事务与位置映射之前。本轮先做了行索引与事务（循环 4、8 至 11），随后补上片段表（循环 3）；原因有两条：

1. 它们是编辑器和状态栏立刻要用的能力，先落地可以让 M1 的后续循环在真实编辑路径上验证；
2. 片段表与字素簇会改变缓冲区和导航的内部表示，放在功能语义稳定之后做，返工面更小。

这是有意识的顺序调整，不是把未完成的循环记为完成；AC-M1-1 仍要求 001 至 014 全部通过。
编码转换用系统转换（iconv / Win32 代码页）而不是自带表：Windows 的 GB18030 不接受
`WC_NO_BEST_FIT_CHARS`，所以编码后再反解码校验，保证不可映射字符仍然失败，往返不静默替换。

## AC-M1-4 与 AC-M1-5 收口

M1 的 TC-TXT-001 至 014 都已用正式编号登记并通过。AC-M1-4 已测量，见
[M1 覆盖率](m1-coverage.md)：`text` 模块行 98.51%、分支 91.15%；`model`（doc.c）
行 97.87%、分支 85.02%。按分模块口径两个模块都过线，按两模块合计为行 98.11%、
分支 88.03%，两种口径均达标。

AC-M1-5 已补 TC-TXT-014-EOL：四种受支持编码 × LF/CRLF/CR 共 12 组，
执行打开 → 不修改 → 保存 → 逐字节比较。Windows 本地与 Linux GCC/Clang、
sanitizer 的 CI 运行均通过（运行 48736163463）。

`doc.c` 剩余未覆盖分支主要是公共 API 已提前校验的内部前置条件与不可达防御分支，
OOM 清理路径已由 TC-TXT-M1-OOM 覆盖。`encoding.c` 已由 TC-TXT-014-OOM 与
TC-TXT-014-WINAPI 提升到行 100.00%、分支 98.98%，按单文件行覆盖也过线。
