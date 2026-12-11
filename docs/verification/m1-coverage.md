# M1 覆盖率测量（AC-M1-4）

测量日期：2026-12-11。测量对象是 M1 的 `text` 与 `model` 源文件：

| 范围 | 文件 |
|---|---|
| text | `src/core/utf8.c`、`src/core/text_util.c`、`src/core/grapheme.c`、`src/core/encoding.c` |
| model | `src/core/doc.c`（文档模型与文本缓冲区目前同处一个文件） |

## 工具与命令

Clang 23.1.7 + LLVM 源覆盖率（`-fprofile-instr-generate -fcoverage-mapping`），Debug 构建，
运行完整的 `yamd_tests`（66 cases、1029 checks），不包含单独的 10M fuzz 可执行文件。

```
cmake -S . -B build-cov -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_BUILD_TYPE=Debug \
  -DYAMD_WERROR=OFF -DYAMD_BUILD_BENCH=OFF \
  -DCMAKE_C_FLAGS="-D_CRT_SECURE_NO_WARNINGS -fprofile-instr-generate -fcoverage-mapping" \
  -DCMAKE_EXE_LINKER_FLAGS="-fprofile-instr-generate"
cmake --build build-cov --target yamd_tests --parallel
LLVM_PROFILE_FILE=build-cov/yamd_tests.profraw build-cov/bin/yamd_tests.exe
llvm-profdata merge build-cov/yamd_tests.profraw -o build-cov/yamd_tests.profdata
llvm-cov report build-cov/bin/yamd_tests.exe -instr-profile=build-cov/yamd_tests.profdata \
  src/core/doc.c src/core/text_util.c src/core/utf8.c src/core/grapheme.c src/core/encoding.c
```

## 结果

| 文件 | 行覆盖 | 分支覆盖 |
|---|---:|---:|
| `utf8.c` | 100.00% (103/103) | 89.58% (86/96) |
| `text_util.c` | 100.00% (54/54) | 87.04% (47/54) |
| `grapheme.c` | 95.27% (141/148) | 88.82% (151/170) |
| `encoding.c` | 86.30% (126/146) | 92.22% (83/90) |
| **text 合计** | **94.01% (424/451)** | **89.51% (367/410)** |
| **model (`doc.c`)** | **97.87% (734/750)** | **85.02% (369/434)** |
| **text + model 合计** | **96.42% (1158/1201)** | **87.20% (736/844)** |

## AC-M1-4 判定

AC-M1-4 的原文是"`text` 与 `model` 模块的行覆盖率不低于 90%，分支覆盖率不低于 80%"。

- **按模块分别计算**：`text` 行 94.01%、分支 89.51%；`model` 行 97.87%、分支 85.02%。
  两个模块都过线，**达标**。
- **按两个模块合并计算**：行 96.42%、分支 87.20%，同样**达标**。

本轮结论：按分模块口径，AC-M1-4 已达标。

## 分配失败注入

`model` 之前的分支缺口主要是 OOM 清理路径。`doc.c` 现在把本文件的 `malloc`/`calloc`/`realloc`
统一接到一个测试钩子 `yamd_doc_test_fail_alloc_after`：先成功 n 次，再让下一次分配失败一次，
随后自动恢复。
产品路径默认不启用（计数器为 -1），因此正常分配行为不变。

`TC-TXT-M1-OOM` 用该钩子逐点失败以下位置，并检查内容、撤销/重做栈与行索引保持一致：

- `set_text` 的原文缓冲区增长与根片段分配；
- 隐式/显式事务的 `txn_new`、`txn_reserve`；
- `pending_prepare` 的删除副本与插入副本；
- `pieces_replace` 的两个备用片段、插入片段与 `added` 缓冲区增长；
- 事务提交时撤销栈增长失败（编辑保留、不可撤销）；
- 撤销时片段分配失败、撤销后重做栈增长失败；
- 重做时片段分配失败；
- 行索引的物化、初始表分配与扩容失败；
- `set_path` 的路径副本分配失败。

`line_index_build` 同时补了一个检查：物化失败时直接返回 0，不再带着空指针按 `doc->len`
扫描。该分支此前没有测试可达，属于本轮注入暴露出的防御缺口。

`encoding.c` 也接入了同样的测试钩子 `yamd_encoding_test_fail_alloc_after`。
`TC-TXT-014-OOM` 失败 UTF-8 副本、空输入的非 UTF-8 缓冲区、宽字符缓冲区、UTF-8 输出缓冲区、
编码输出缓冲区以及回读校验缓冲区，检查每次失败后 `*out` 仍为空、部分缓冲区被释放。

`TC-TXT-014-EOL` 另外覆盖 AC-M1-5：UTF-8、GB18030、Big5、Shift_JIS 与
LF/CRLF/CR 的 12 组组合，打开后不修改直接保存，再逐字节比较。

## 剩余缺口

`doc.c` 仍有 65 个分支未覆盖（85.02%），主要不是 OOM 路径，而是公共 API 已经提前校验过的
内部前置条件与不可达的防御分支：

- `byte_at`/`is_boundary` 的越界与非法偏移保护；
- `apply_raw`/`replace_range` 的重复参数校验；
- `split_tree`/`pieces_replace` 在备用片段预分配成功后仍返回失败的路径；
- `txn_pure_insert`/`txn_pure_delete` 的混合事务返回值；
- 选区导航与行索引的空值/越界保护。

另外，按单个文件看，`encoding.c` 的分支覆盖为 92.22%，已过 80%；行覆盖为 86.30%，
仍低于 90%。剩余 20 行集中在 Win32 API 的第二次调用失败与 `ulen/blen <= 0` 防御分支，
正常输入不可达。AC-M1-4 的模块口径下 `text` 合计为 94.01% / 89.51%；如果验收改为
"每个源文件的行覆盖都过线"，`encoding.c` 还需为这些防御分支加 API 级故障注入。
