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

## 结果（全部 88 个用例）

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

## 变异测试

已用临时 runner 对 `md.c`、`md_block.c`、`md_inline.c` 做 100 个单点变异
（运算符替换与 `return 0/1` 翻转，seed 2）：

- valid 100，killed 67，survived 33，score 67.0%；
- 低于 6.3.6 的 70% 门槛。survivors 集中在错误返回和少见边界分支。

runner 已加固为小批次运行：进程树超时终止、低优先级、双线程构建、源文件备份恢复、
JSONL 断点续跑；详见 [m2-mutation-runner.md](m2-mutation-runner.md)。加固后的两个
50 变异批次（seed 42，skip 0 与 50）合计 100 个：61 killed / 34 survived /
10 timeout，得分 64.2%；两个批次均正常结束，没有假死。AC-M2-5 仍未关闭。
