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
- 50 个变异（seed 42，skip 0）：28 killed / 17 survived / 4 timeout，
  得分 62.2%；批次正常结束，源文件恢复，`yamd_tests` 88/5242 全通过。
- 该得分仍低于 70% 门槛，AC-M2-5 未关闭；剩余变异需要用同样的小批次继续跑完，
  并补分支覆盖用例。
