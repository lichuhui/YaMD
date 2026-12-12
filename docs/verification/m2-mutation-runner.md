# 变异测试 runner 假死排查（2026-12-12）

## 现象

两次交互假死都发生在一次运行 100/200 个变异的长批次期间，表现为工具调用长时间不返回、
界面无响应。普通测试、D-P 解析和 1 亿次模糊测试未出现同类现象。

## 原因

旧版 `tools/metrics/mutate.py` 有三个叠加风险：

1. **只杀父进程**：`subprocess.run(..., timeout=60)` 在 Windows 上超时后只终止
   `yamd_tests.exe`，而测试框架会为 CLI/工具用例启动子进程；变异导致子进程挂起时，
   子进程会残留并继续占用 CPU。
2. **全核构建**：每个变异都调用 `cmake --build ... --parallel`，200 个变异连续编译，
   会占满所有核心，和交互界面争抢 CPU。
3. **单批过长**：一次前台调用承载 100-200 个变异，每个变异又包含构建和完整测试，
   任何一个挂起都会把整批拖到调用上限；没有中间结果，无法安全续跑。

## 加固

`tools/metrics/mutate.py` 现在：

- 用 `taskkill /F /T /PID` 终止测试/构建的完整进程树；单个测试默认 10 秒超时；
- 构建和测试都使用 `BELOW_NORMAL_PRIORITY_CLASS`，并以
  `CMAKE_BUILD_PARALLEL_LEVEL=2` 限制并行度；
- 变异前把源文件快照到 `.box-agent-scratch/mutation-backup`，下次启动先自动恢复；
- 每个变异结果写入 `.box-agent-scratch/mutation-results.jsonl`，支持
  `--skip`/`--mutants` 分批续跑，已完成的站点不会重复执行；
- 建议一次 50 个，前台调用控制在数分钟内。

## 验证与当前得分

- 5 个变异：3 killed / 2 survived，无残留进程。
- 全部 679 个候选变异按 50 个一批跑完：416 killed / 225 survived / 38 timeout，
  得分 66.9%；12 个批次全部正常结束，没有再假死。
- 支持 `--file src/core/md_inline.c` 只跑单文件；`--equivalent` 读取等价变异清单，
  `--report-only` 可直接按清单重算已有结果。
- 补入 `TC-MD-INLINE-MUT` 与 bare `http://` 用例后，`md_inline.c` 的 191 个变异中
  7 个等价变异被剔除，184 个计分：122 killed / 47 survived / 15 timeout，
  得分 74.5%。
- 每批结束都恢复源文件；最终 `yamd_tests` 90/5282 全通过。
- 得分仍低于 70% 门槛，AC-M2-5 未关闭；下一步补 `md.c` / `md_inline.c` 的断言。
