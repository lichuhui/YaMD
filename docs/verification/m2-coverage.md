# M2 `md` 覆盖率基线（2026-12-12）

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
```

Windows 下需在 `vcvars64.bat` 环境中构建，`clang` 才能找到 MSVC 头文件。

## 结果（覆盖率基线测量时 88 个用例；当前 94 个）

| 文件 | 行覆盖 | 分支覆盖 | 未覆盖行 / 分支 |
|---|---:|---:|---:|
| `src/core/md.c` | 80.16% | 60.22% | 152 / 214 |
| `src/core/md_block.c` | 94.20% | 76.38% | 87 / 342 |
| `src/core/md_html.c` | 96.89% | 79.26% | 16 / 73 |
| `src/core/md_inline.c` | 91.78% | 75.38% | 93 / 292 |
| `src/core/md_ref.c` | 92.47% | 78.74% | 28 / 71 |
| **`md*` 合计** | **91.2%** | **74.3%** | **376 / 992** |

行覆盖率合计约 91.2%，达到 6.3.6 的 90% 门槛；分支覆盖率约 74.3%，低于 80%。
主要缺口在 `md.c`（80.16% / 60.22%），其次是 `md_inline.c` 与 `md_block.c` 的
错误/边界分支。新增的 4096 种选项组合用例只把 `md_block.c` / `md_inline.c` 的
分支覆盖提高了约 0.2 个百分点；剩余缺口大量是分配失败等防御分支，需要故障注入
或调整统计口径。AC-M2-5 尚未关闭。

## 分配失败注入

`TC-MD-ALLOC-FAIL` 通过 `md_test_fail_alloc_after(n)` 对 arena 每次逻辑分配和
buffer 每次扩容计数，循环第 1..400 次分配失败；每次断言解析器返回 NULL 或仍满足
I2。27 个 OOM survivor 中 1 个被超时杀死、26 个仍为等价/不可观测，说明单靠
“失败后不崩溃”不足以区分返回 0 与 1。

## 变异测试（全量）

对 `md.c`、`md_block.c`、`md_inline.c` 的全部 679 个候选单点变异（运算符替换与
`return 0/1` 翻转，seed 42）按 50 个一批跑完：

| 文件 | 候选 | 普通 killed | survived | timeout | 计入 killed 后得分 |
|---|---:|---:|---:|---:|---:|
| `md.c` | 119 | 64 | 54 | 1 | 54.6% |
| `md_block.c` | 369 | 246 | 99 | 24 | 73.2% |
| `md_inline.c` | 191（181 计分） | 126 | 38 | 17 | 79.0% |
| **合计** | **679** | **416** | **225** | **38** | **66.9%** |

timeout 视为该变异被杀死（说明测试能发现异常），但不混入普通 killed 列。
全量得分 **66.9%**，低于 6.3.6 的 70% 门槛。补入 `TC-MD-INLINE-MUT` 与 bare `http://` 用例后，
`md_inline.c` 的 191 个变异中 7 个被确认是等价变异（清单见
`tools/metrics/md_inline_equivalent.txt`），从分母剔除；剩余 184 个为
126 killed / 38 survived / 17 timeout，得分 **79.0%**。按同一口径替换，全量 679 个
候选剔除 10 个等价后为 **71.5%**，变异得分达到 70% 门槛；但分支覆盖仍为 74.3%，
AC-M2-5 仍未全部关闭。主要缺口仍是 `md.c`
（54.6%）与 `md_inline.c` 的错误/边界分支。

12 个批次全部正常结束，没有再出现假死；源文件每批恢复，最终 `yamd_tests`
90/5282 通过。runner 的进程树终止、低优先级和分批机制见
[m2-mutation-runner.md](m2-mutation-runner.md)。AC-M2-5 仍未关闭。
