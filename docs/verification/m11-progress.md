# M11 加固与发布门槛验收报告（2026-12-24 实测）

对应 `docs/06-tdd-plan.md` §6.5.12（M11）与 `docs/05-nfr.md` v1.4、`docs/01-product-scope.md` S1–S5、`docs/02-feature-matrix.md` 的 1.0 门槛（P0）。

## 0. 阅读本报告前必须知道的口径与边界

- **代码与发布状态**：本轮在分支 `main`（HEAD `910cba1`）的工作区上进行，包含上一轮**未提交**的 M7 非阻塞扩展改动（`math.*`、`layout.c`、`suite_vis.c`、`suite_layout.c`、`m7_reference_fixture.h`、`vis_fuzz.c` 等），本轮在其上叠加了 M9 抽检修复与 M11 验证修复。**未执行 git commit / push / tag / GitHub Release，未升版本号，未修改任何性能/内存预算阈值，未删除任何计时断言**。
- **基准机口径（重要）**：`05` 定义的基准机 REF-A 是 i5-8250U / 8GB / 1080p 100% / Win10 22H2。**本轮实测机器不是 REF-A**，而是 **AMD Ryzen 7 6800H（8 核 16 线程）、15.19GB 内存、Windows 11 专业版 Build 26300**，屏幕 1080p 窗口（`1080x720` 测试窗口）。笔记本交流电供电（`BatteryStatus=2`）。计时基准、L6 与全量计时测试在临时切换的**高性能**电源方案 `8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c` 下运行（`bench/summary.json`、`fault/summary.json` 内已落盘记录），测完均已恢复**平衡**方案 `381b4222-f694-41f0-9685-ff5bb260df2e`。因非 REF-A，下列数据不能替代 REF-A 上的正式验收签字，但实测未达标的项在更快的硬件上已不达标，结论只会更严。
- **代理指标口径**：`yamd_startup` 是 CUI 窗口外壳首帧基准（非完整编辑器首帧）；`yamd_measure run` 与 `yamd_measure` JSON 的 `startup_ms` 测的是 `CreateProcess` 到 `WaitForInputIdle`（不是“首帧提交合成器”）；`yamd_open_bench` 的 `first_frame_median_ms` / `ready_median_ms` 是 bench 内部测得的视图帧代理（D-S/D-M/D-L 各 10 次中位数，D-XL 3 次）。这些代理值在表中都明确标注了“代理”二字。
- **时长与硬件限制项不冒充通过**：72 小时浸泡、24 小时 ASan+UBSan、1h/24h 资源漂移、20 人累计 500h 外部试用、光电管/高速摄像外部键到屏（K2S）、Valgrind 堆泄漏（Windows 无 Valgrind，本轮 ASan 配置 `detect_leaks=0`，未做 LSan 泄漏检测）均未做满时长或未测，只提供明确标注了实际时长/次数的有界代理数据。所有“红”（实测未达标）保留原始测量值。

## 1. 总体结论

| 验收标准 | 本轮结论 | 核心依据 |
|---|---|---|
| **AC-M11-1**：05 的全部门槛指标在基准机上达标，实测数据写入验收报告 | **未达成** | 存在多条实测红项：`NFR-MEM-001..004` 内存全面超预算（稳定 60s 工作集 163.75–303.33MB，私有字节 157.70–311.83MB，门槛 25/35/60/150MB）；`NFR-SIZE-001` `yamd.exe` **5,201,408 B** > 2.5MB；外部进程启动 `WaitForInputIdle` 代理 P50≈230.8ms / P99≈298.0ms 超 `PERF-002`（≤40/80ms）；`NFR-MAINT-001` 核心覆盖率 88.40% 行 / 67.63% 分支（门槛 ≥90% / ≥80%）；`NFR-MAINT-004` 全量测试 68.71s > 30s。另有 72h/24h 长时项、K2S、50 人 72h 抖动、外部 6 类读取器各 1 亿次模糊等客观未做满或未测项。且实测机非 REF-A。 |
| **AC-M11-2**：02 中标为 1.0 门槛的功能项全部有通过的验收用例（01 的 S1） | **未达成** | `02` 的 1.0 门槛即 P0，共 **111 项**（`●` 95 + `◐` 16）；S1 原文未限定优先级，`●`+`◐` 全优先级合计 **145 项**。仓库内没有 FR↔TC 逐项验收追溯表（`m11_traceability.py` 实测：111 个 P0 项中 **75 项在 `tests/` 全文本中零显式 `FR-` 引用**，测试函数体内显式含 FR 编号的仅 4 个用例）。更实质的是，P0 `●` 项 **`FR-UI-001`（内置 6 个主题 GitHub/Newsprint/Night/Pixyll/Whitey/Gothic）客观未按规格实现**：`src/` 只有 `github`/`night` 两套配色，`Gothic`/`Pixyll`/`Whitey`/`Newsprint` 在 `src/` 和 `tests/` 中零出现，`TC-LAY-011` 验证的是“两主题”。 |
| **AC-M11-3**：01 的 S3、S4、S5 达标 | **未达成**（S5 通过，S3/S4 未达标） | **S3 未达标**：缺 ≥50 篇许可确认的真实用户对照文档语料和 Typora 对照评审记录（字节级往返本身由 `TC-FILE-002` 等验证通过）。**S4 未达标**：6 主题只内置 2 套配色，主题 CSS 导入仅识别代码块配色子集（`service/theme.c` 头注释明确非完整 CSS 引擎）；默认快捷键 `keymap.c` 的 `k_defaults` 只有约 55 条（`TC-CMD-005` 只断言 `bound >= 36`），缺 `Ctrl+U`（下划线）、`Ctrl+Shift+M`（数学块）、`Ctrl+Shift+Q`（引用）、`Ctrl+\`（清除格式）等多项 `03` §3.8.1 所列 Typora 默认键位。**S5 实测通过**：`TC-FILE-008` 通过（首脏帧立即快照、每 10s 刷新、`_exit(77)` 强杀后重启恢复、原盘文件未破坏）。 |

### TC-NFR-001..009 结论

| 编号 | 内容 | 结论 | 本轮实测摘要 |
|---|---|---|---|
| TC-NFR-001 | 指标清单（05 全指标基准达标） | **实测未达标（部分实测）** | 6 个 L6 用例全过；内部基准多项达标；但内存、SIZE-001、全量时长（MAINT-004）及多个代理指标超预算，多个指标（K2S、排版预算 022/023、批量 019/020/025–032 等）无计时断言或未测。详见 §3–§5、§12。 |
| TC-NFR-002 | 72 小时浸泡（崩溃/未响应 = 0） | **未测（时长受限）** | 单次会话未跑 72h。代理：300s `wys_fuzz` 连续操作 10,080,000 次 0 失败；全量 395 例 0 失败。 |
| TC-NFR-003 | 24 小时 ASan+UBSan（报告 = 0） | **部分实测（时长与工具受限）** | 单次会话未跑 24h。有界代理全绿：ASan+UBSan 全量功能测试 **395 例 / 34,301 断言 / 0 失败、0 条消毒器报告**；模糊器 ASan+UBSan **1,440 万次 0 报告** + `wys_fuzz` ASan **90 万次操作 0 报告**。报告不含 LSan 泄漏检测（`detect_leaks=0`），Valgrind 未测。 |
| TC-NFR-004 | 模糊测试 1 亿次，崩溃与超时 0 | **部分实测（仅 Markdown 达 1 亿）** | Release：`md_fuzz` **1 亿次**（167.47s，0 崩溃 0 超时，Markdown 解析器单项达标）；`vis_fuzz` 1 亿次（93.66s，0/0）、`text_fuzz` 1 亿次（52.27s，0/0）。`NFR-STAB-003` 要求的其余 5 类读取器（配置、主题、YAML、字体、图片文件头）**没有专用模糊器**（仓库仅 `md_fuzz`/`text_fuzz`/`vis_fuzz`/`wys_fuzz` 四个模糊器），未达各类各 1 亿次。 |
| TC-NFR-005 | 资源漂移（内存、句柄、线程在范围内） | **部分实测（5 分钟有界代理）** | 24h 未测。300s 连续 WYSIWYG 浸泡（10,080,000 操作）：工作集漂移 +0.98%，私有字节 +9.29%（绝对 +0.086MB，0.91–1.02MB 区间波动），句柄 46→46（0 增长），线程稳定 1。非 1h/24h 证明。 |
| TC-NFR-006 | 安装、升级、卸载成功，卸载不留文件 | **实测通过（隔离命名空间）** | 隔离脚本 `tools/verify/m11_install_sandbox.py` **21/21 检查通过**（详见 §8）。 |
| TC-NFR-007 | 故障注入矩阵原文件完好 | **实测通过（5.6.2 中可自动化的部分）** | `m11_fault_run.py` **27/27 过滤全过，覆盖 32 个用例、1,884 条断言、0 失败**（计时断言开启）。详见 §7。 |
| TC-NFR-008 | 对照文档保存后逐字节一致 | **部分实测（机制通过，缺真实 50 篇语料）** | 无修改往返字节一致已由 `TC-FILE-002`（三种编码 × 三种换行）、`TC-TXT-014-EOL` 等实测通过；缺 ≥50 篇真实用户语料，不能判 S3/TC-NFR-008 全量通过。 |
| TC-NFR-009 | 外部键到屏延迟达标（PERF-013） | **未测（缺外部测量设备）** | 无光电管/高速摄像设备；内部键到绘制 `TC-WYS-018` 与 `edit_bench` 达标（PERF-010/011 代理达标）。 |

## 2. 全量测试、消毒器与覆盖率实测

| 运行方式 | 命令/配置要点 | 用例 / 断言 / 失败 | 墙钟时长 | 日志路径 |
|---|---|---|---|---|
| MSVC Release 全量（**计时断言开启**，高性能电源） | `build-release/bin/yamd_tests.exe`，默认计时开启（`YAMD_TEST_TIMING` 未设） | **395 / 34,329 / 0 失败**（exit 0） | **68.71s** | `out/m11/release-full-tests.log` |
| MSVC Debug 全量（功能回归，计时关闭） | `build/bin/yamd_tests.exe`，PE 栈保留设为 8MB，`YAMD_TEST_TIMING=0` | **395 / 34,301 / 0 失败**（exit 0） | 123.97s | `out/m11/debug-full-tests.log` |
| Clang-cl ASan+UBSan 全量（计时关闭） | `build-san2/bin/yamd_tests.exe`（MSVC `link.exe`、`MultiThreadedDLL`、PE 栈保留 64MB），`YAMD_TEST_TIMING=0`，`ASAN_OPTIONS=halt_on_error=1:abort_on_error=1:detect_leaks=0`，`UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1` | **395 / 34,301 / 0 失败**（exit 0） | **155.33s**，0 条 ASan/UBSan 报告行 | `out/m11/asan-ubsan-full-tests-3.log` |
| LLVM 源码覆盖率全量（`lld-link`，计时关闭） | `out/cov3/bin/yamd_tests.exe`（clang-cl `-fprofile-instr-generate -fcoverage-mapping` + `lld-link` 链 `clang_rt.profile`），`YAMD_TEST_TIMING=0` | **395 / 34,301 / 0 失败**（exit 0） | 124.92s | `out/m11/cov3-tests.log`；LCOV `out/m11/coverage3/all.lcov` |

- MSVC 告警门禁（`NFR-MAINT-006` 本机证据）：Release 重新构建 `yamd` 与 15 个测试/基准/工具目标，脚本启用 `/W4 /WX /utf-8`，全部 exit 0，`warning`/`error` 行扫描 **0 条**（`out/m11/rel-build-*.log`）。Debug 全量重编 `BUILD=0`。
- 用例数变化：基线 392 例基础上本轮新增 3 个测试，合计 **395 例**：`TC-IO-025-MWLIST`（导出修复）、`TC-VIEW-010`（视图纹理 UAF 修复）、`TC-TBL-001-PIPEPOS`（管道表回车光标修复）。
- **工具链经验（供后续复现）**：LLVM profile 覆盖率在 Windows 上用 MSVC `link.exe` 链接 `clang_rt.profile` 会导致所有进程退出刷写时 `0xC0000005` 崩溃、profraw 版本不一致；改用 **`lld-link`** 后链接与 profraw 合并完全正常。clang-cl ASan+UBSan 构建必须用短横线 `-fsanitize=address,undefined`、静态单进程运行库 `MultiThreadedDLL`、`CMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY`，并把 `clang_rt.asan_dynamic_runtime_thunk` / `clang_rt.asan_dynamic` / `clang_rt.ubsan_standalone` / `clang_rt.builtins` 四个库一起传给链接器。

### 覆盖率（NFR-MAINT-001 / NFR-MAINT-002，实测）

计算规则：行覆盖率 = `DA hits>0` 行数 / `DA` 行数；分支覆盖率 = `BRDA` 中 taken 不为 `-`/`0` 的分支数 / `BRDA` 分支数（与 `docs/verification/m2-coverage.md` 规则一致；分支数按 LLVM 分支区域计数，数值较保守）。结果文件 `out/m11/coverage3/summary.json`：

| 模块组 | 纳入文件数 | 行覆盖率（门槛 ≥90%） | 分支覆盖率（门槛 ≥80%） | 组内判定 |
|---|---|---|---|---|
| 解析（`src/core/md*.c`） | 5 | **96.52%** (5,602/5,804) | **85.21%** (4,092/4,802) | 两项达标 |
| 文本模型（doc/model/edit_rules/format/table/cmd/utf8/text_util/grapheme/encoding） | 10 | **93.85%** (4,960/5,285) | **74.75%** (3,349/4,480) | 分支未达标 |
| 布局（layout/display/lazy/render/math/visual_svg/font*/glyph_cache/canvas/raster/syntax/theme） | 14 | 88.16% (7,689/8,722) | 66.38% (4,708/7,092) | 两项未达标 |
| 序列化（`service/io`、`file`、`recovery`、`session`） | 4 | 85.64% (2,069/2,416) | 62.04% (1,118/1,802) | 两项未达标 |
| 配置（`service/settings`、`keymap`、`i18n`、`theme`） | 4 | 83.04% (2,947/3,549) | 62.97% (2,234/3,548) | 两项未达标 |
| 导入导出（`service/export_*`、`import*`、`pdf`、`image*`、`core/png`、`zip`、`zlib`、`inflate`） | 28 | 85.54% (14,415/16,852) | 61.93% (8,791/14,196) | 两项未达标 |
| **六组并集去重合计** | **65** | **88.40%**（<90%） | **67.63%**（<80%） | **NFR-MAINT-001 未达标** |

不做分组裁剪的目录合计同样显示分支未过 80%：全部 `src/core`（43 文件）行 92.03% / 分支 73.67%；全部 `src/service`（58 文件）行 83.60% / 分支 60.70%；两者合并（101 文件）行 87.19% / 分支 66.03%。分组清单已固化在 `tools/verify/m11_cov_summary.py` 中可复查。

**界面层（NFR-MAINT-002，行覆盖率 ≥70%）**：全部 `src/shell/*.c`（9 文件）行覆盖率 **87.04%**（12,684 / 14,572）→ **实测达标**。界面层分支覆盖率实测为 67.57%（05 对界面层只规定行覆盖率）。

### 变异测试（NFR-MAINT-003）

`05` 要求核心模块变异分数 ≥70%。本轮通过 `tools/verify/m11_mutation_sample.py` 做了**严格有界的抽样验证**：只从 `tools/mutate/mutate*.py` 既有变异清单中挑选 git 完全干净的文件（绝不触碰本轮未提交改动的文件）且 `src.count(old)==1`、对应纯逻辑 `TC-MD-*`/`TC-TXT-*` 用例的变异。满足全部条件的既有变异共 **9 条**（分布：3 文件 `src/core/doc.c`、`src/core/md.c`、`src/core/md_inline.c`）。在独立构建目录 `out/mut-build`（Release，`YAMD_TEST_TIMING=0`）中运行：

- 基线：所有目标用例变异前全绿；
- 结果：**9 mutations, 9 caught, 0 green**（本抽样捕获率 100%）；结束后 8 个候选源文件 `git diff HEAD` 全为 0（恢复逐字节干净，`MUT_CLEAN_GIT_DIFF_EXIT=0`）。
- 日志：`out/m11/mutation-run.log`，JSON `out/m11/mutation-sample.json`。
- 判定：**仅作局部抽样证据**，9 个样本不能证明全核心模块变异分数 ≥70%，NFR-MAINT-003 整体记“部分实测/未全量测量”。

## 3. 外部启动与打开基准（代理口径）

| 指标 | 门槛（05） | 本轮实测（n=50 或 n=10） | 状态 |
|---|---|---|---|
| `NFR-PERF-001a` GPU 冷启动 | P50≤250ms，P99≤400ms | `yamd_startup` CUI 窗口代理：P50 **139.607ms**、P99 **184.09ms**（n=50，热缓存）。真实 `yamd.exe` 进程 `WaitForInputIdle`（`app_measure_empty`）：P50 **230.8ms**、P99 **298.0ms**（代理口径） | 部分实测（CUI 与进程启动代理数值均在预算内，但非“首帧提交合成器”冷启动直测） |
| `NFR-PERF-001b` 软件启动 | P50≤60ms，P99≤100ms | `yamd_startup --software` CUI 窗口代理：P50 **23.211ms**、P99 **28.48ms**（n=50） | 部分实测（CUI 代理达标） |
| `NFR-PERF-002` 热启动 | P50≤40ms，P99≤80ms | 真实进程 `WaitForInputIdle` 代理：空文档 P50 **230.8ms** / P99 **298.0ms**，D-S P50 **233.9ms** / P99 **282.3ms**（各 n=50） | **实测代理未达标**（代理口径非合成器首帧） |
| `NFR-PERF-003` 启动到可交互 | P99≤120ms | `WaitForInputIdle` P99 代理 282.3–298.0ms | 实测代理未达标（同口径） |
| `NFR-PERF-004` 恢复上次会话 | 恢复 10 标签页（含 1 个 D-M）：首帧≤150ms、全部完成≤1s | 未跑会话恢复基准（`TC-FILE-011` 会话恢复功能通过） | 未测（预算） |
| `NFR-PERF-005` D-S 首屏 | ≤30ms | `open_bench` `first_frame_median_ms` = **4.391ms**（ready 7.954ms）；L6 `TC-LAY-013` 通过 | 达标（bench 代理） |
| `NFR-PERF-006` D-M 首屏/全文 | ≤100ms / ≤300ms | `first_frame_median_ms` = **17.61ms**，`ready_median_ms` = **23.88ms** | 达标（bench 代理中位数，未单独取 P95） |
| `NFR-PERF-007` D-L 首屏/全文 | ≤300ms / ≤1500ms | `first_frame_median_ms` = **95.818ms**，`ready_median_ms` = **129.025ms** | 达标（bench 代理中位数）；L6 `TC-LAY-014` 通过 |
| `NFR-PERF-008` D-XL 首屏/冻结/提示 | ≤1.5s；冻结≤100ms；“大文档模式”提示 | 首屏 `first_frame_median_ms` = **508.295ms**（ready 651.974ms，n=3）。源码中未检索到“大文档模式”文案；冻结≤100ms 无独立断言 | 首屏代理达标，冻结与提示部分未验证 |
| `NFR-PERF-009` 软件渲染降级 | REF-S 上 `PERF-002` 至 `007` 为门槛值的 1.5 倍 | 未在 REF-S 下逐项测 `002`–`007`（仅 `yamd_startup --software` CUI 外壳启动代理达标） | 未测（预算） |

## 4. 编辑、滚动、高亮、保存、快照与导出基准

L6 计时断言（计时开启、高性能电源）全部通过：`TC-WYS-018`、`TC-LAY-013`、`TC-LAY-014`、`TC-IO-014`、`TC-CODE-005`、`TC-INFRA-005`（共 6 个 L6 用例，全库也只有这 6 个 L6 用例）。`yamd_bench --baseline tests/data/bench-baseline-windows.tsv --max-regression 25` 相对 CI 基线 25% 门禁通过。分项数值：

| 指标 | 门槛（05） | 本轮实测 | 状态 |
|---|---|---|---|
| `NFR-PERF-010` 编辑延迟 D-S/D-M | P50≤4ms，P99≤8ms | `edit_bench` 各 10,000 次：D-S median **0.519ms** / P99 **1.477ms**；D-M median **0.693ms** / P99 **1.786ms**；`over8`（>8ms 次数）均 0；L6 `TC-WYS-018` 通过 | 通过 |
| `NFR-PERF-011` 编辑延迟 D-L | P50≤6ms，P99≤8ms，P99.9≤16.7ms | D-L median **1.671ms**、P99 **4.691ms**、P99.9 **5.46ms**，`over8=0`；`TC-WYS-018` 通过 | 通过 |
| `NFR-PERF-012` 输入法提交/删除/选区替换（D-L） | P99≤8ms | 无单独针对 IME 提交/选区替换场景的 L6 预算断言（内部键路径 `TC-WYS-018` 通过） | 部分实测 |
| `NFR-PERF-013` 外部键到屏（K2S，D-L 60Hz） | P50≤35ms / P99≤50ms | 需光电管/高速摄像外部设备，未测 | 未测 |
| `NFR-PERF-014` D-L 单键单帧处理总耗时 | ≤8ms | D-L `edit_bench` max **6.165ms**、>8ms 为 0（bench 代理） | 通过（bench 代理） |
| `NFR-PERF-015` 块命令响应（D-L） | ≤16.7ms 内完成一帧 | 块命令功能测试全量通过，无单独毫秒预算断言 | 未测（预算） |
| `NFR-PERF-016` 撤销与重做（D-L） | ≤16.7ms 内完成一帧 | `wys_fuzz` 大量 undo/redo 不变量校验 0 失败；毫秒预算未单独测 | 未测（预算） |
| `NFR-PERF-017` 连续滚动 D-L（60Hz） | P99≤16.7ms，掉帧率≤0.1% | 3,600 帧 `scroll_bench` D-L：布局帧 P99 **0.134ms**、软件光栅 P99 **1.276ms**，`dropped` 0（掉帧率 0%）；`TC-LAY-013` 通过。软件光栅口径，非 GPU 合成上屏 | 通过（bench 代理） |
| `NFR-PERF-018` 连续滚动 D-M（60Hz） | P99≤16.7ms，掉帧率≤0.05% | D-M：布局帧 P99 **0.120ms**、软件光栅 P99 **1.198ms**，`dropped` 0（掉帧率 0%）；`TC-LAY-013` 通过 | 通过（bench 代理） |
| `NFR-PERF-019` 视图/主题切换、窗口宽度改变 | D-M≤100ms；D-L 首屏≤200ms | 视图与主题切换功能测试通过，无 L6 毫秒预算断言 | 未测（预算） |
| `NFR-PERF-020` 字号缩放 | 响应≤50ms | 缩放功能测试通过，无毫秒预算断言 | 未测（预算） |
| `NFR-PERF-021` 代码高亮 | 文本立即可见；高亮≤50ms；增量≤2ms | `highlight_bench` 5000 行（50 轮）：全量 median **2.938ms**、增量 median **0.0556ms**（重扫 1 行）；`TC-CODE-005` 通过 | 通过 |
| `NFR-PERF-022` 公式首次排版 | 常规≤2ms；矩阵/大型分隔符≤10ms；缓存命中≤0.1ms | 无对应 L6 预算断言（`render_bench` 测 HTML 字符串生成非该项） | 未测 |
| `NFR-PERF-023` 50 节点图表首排 | ≤16.7ms；超限转后台显示占位 | 无对应 L6 预算断言 | 未测 |
| `NFR-PERF-024` 图片显示 | 解码后提交≤16.7ms；解码全程不在 UI 线程 | 无对应毫秒级 L6 预算断言 | 未测 |
| `NFR-PERF-025` 大段粘贴 1MB 到 D-M | 冻结≤50ms，其余后台分片、期间可继续输入 | 粘贴功能测试通过，无冻结预算断言 | 未测（预算） |
| `NFR-PERF-026` 拖入 20 个 Markdown 文件 | 冻结≤50ms | 功能测试通过，无冻结预算断言 | 未测（预算） |
| `NFR-PERF-027` D-L 替换 10,000 处 | ≤500ms，单次可撤销事务 | 替换与单次撤销功能测试通过，未单独核对毫秒预算 | 未测（预算） |
| `NFR-PERF-028` 大纲与字数刷新 | ≤16.7ms 内显示新值 | 功能测试通过，无毫秒预算断言 | 未测（预算） |
| `NFR-PERF-029` 字面搜索 D-L | 首个结果≤100ms；全部结果≤300ms | 无对应 L6 预算断言 | 未测（预算） |
| `NFR-PERF-030` 增量搜索 D-L | 每次击键后≤50ms 刷新结果计数 | 无对应 L6 预算断言 | 未测（预算） |
| `NFR-PERF-031` 正则搜索 D-L | ≤1s；期间可取消、不阻塞输入 | 正则功能与病态正则安全（`TC-FIND-002/003`）通过，1s 预算未测 | 未测（预算） |
| `NFR-PERF-032` 文件夹搜索（5,000 文件） | 首批结果≤500ms，其余流式返回 | 无对应 L6 预算断言 | 未测（预算） |
| `NFR-PERF-033` D-L 保存总耗时/UI 耗时 | ≤300ms / ≤16.7ms | `save_bench`：total median **24.14ms**，UI median **4.21ms** | 实测通过（bench） |
| `NFR-PERF-034` 快照后台写/UI 提交 | ≤50ms / ≤2ms | `recovery_bench`：后台写 median **2.25ms**，UI 提交 median **0.004ms**（序列化 UI median 0.157ms） | 实测通过（bench + `TC-FILE-024`） |
| `NFR-PERF-035` 外部修改提示 | ≤2s | `TC-FILE-006` 外部修改检测与重载/冲突用例通过 | 实测通过（功能计时断言） |
| `NFR-PERF-036` 无修改保存字节一致 | 逐字节一致 | `TC-FILE-002`（3 编码 × 3 换行）与 `TC-TXT-014-EOL` 通过 | 实测通过 |
| `NFR-PERF-037` 导出 HTML（D-M/D-L） | ≤200ms / ≤2s | `export_bench` median：D-M **46.1ms**、D-L **392.1ms**；`TC-IO-014` L6 通过 | 实测通过 |
| `NFR-PERF-038` 导出 PDF（D-M/D-L） | ≤1s / ≤10s | median：D-M **301.0ms**、D-L **3043.6ms**；`TC-IO-014` 通过 | 实测通过 |
| `NFR-PERF-039` 导出图片（D-M / D-L） | D-M≤500ms / D-L 仅支持导出选区或当前可见范围 | `TC-IO-014` 的图片范围预算通过；但 `export_bench` 整篇 D-M 与整篇 D-L 调用均返回 `error: "image is too tall"`（超单张位图最大高度拒绝，另有分片导出 `TC-IO-042` 与可见范围导出 `TC-IO-044` 通过），D-M 整篇预算未能测量 | 部分实测（选区范围通过） |
| `NFR-PERF-040` DOCX/ODT/RTF 导出（D-M/D-L） | ≤500ms / ≤5s | median：D-M **46.9–56.4ms**、D-L **413.0–511.4ms**（三种格式各自 median 均低于预算）；`TC-IO-014` 通过 | 实测通过 |
| `NFR-PERF-041` ePub 导出（D-M/D-L） | ≤700ms / ≤7s | median：D-M **52.7ms**、D-L **379.7ms**；`TC-IO-014` 通过 | 实测通过 |

## 5. 内存占用与漂移实测

### 60 秒稳定真实 `yamd.exe` 进程内存（`m11_startup_mem.py`，n 各点采样于 t≈60s）

4 个真实 `yamd.exe` 最小化并发静置 60s 后读取（WorkingSet / PrivateUsage，进程句柄与线程数同步采集）：

| 场景 | 预算（05） | 实测 WorkingSet | 实测私有字节 | 句柄 / 线程 | 状态 |
|---|---|---|---|---|---|
| 空文档（`MEM-001`） | 私有工作集中位 ≤25MB（上限 30MB） | **163.75 MB** | **157.70 MB** | 209 / 7 | **实测未达标（红）** |
| D-S（`MEM-002`） | ≤35MB | **164.36 MB** | **157.84 MB** | 209 / 7 | **实测未达标（红）** |
| D-M（`MEM-003`） | ≤60MB | **178.76 MB** | **171.69 MB** | 209 / 7 | **实测未达标（红）** |
| D-L（`MEM-004`） | ≤min(15×文件大小, 200MB)（10MB 文件对应 150MB） | **303.33 MB** | **311.83 MB** | 209 / 7 | **实测未达标（红）** |

注：`05` 文字写“私有工作集”，表中同时给出 `WorkingSetSize` 与 `PagefileUsage`（私有字节）两种数值，即使按其中最小口径（空文档 157.70MB）也远超 25MB 门槛数倍，超标结论不受口径差异影响。另有启动早期 `yamd_measure` 读取 `early_working_set_mb` P50 ≈ 211.2MB（含进程刚唤醒时的驻留页）。

### 有界 300 秒资源漂移代理（`m11_drift.py`，`yamd_wys_fuzz --seconds 300`）

- 参数：300s（墙钟 **300.08s**）、20 次采样（每 15s）、种子 `20261224`。退出码 **0**，日志 `no failure`：**504 chunks、10,080,000 次 WYSIWYG 操作**。
- 内存：首 20% 样本 median WS **4.406MB** → 末 20% median **4.449MB**，漂移 **+0.98%**；私有字节首末 20% median **0.926MB → 1.012MB**（**+9.29%**，绝对增量仅 0.086MB，曲线在 0.91–1.02MB 之间往复）。
- 句柄：**46 → 46**（全程 46 零增长）。线程：启动采样 3 → 第 32s 后稳定 **1**（末值 1）。
- 判定：`MEM-007`（1h ≤10%）、`MEM-008`（24h ≤5%）、`MEM-011`（24h 句柄线程无增长）的**时长未测满**，本数据仅证明 300 秒窗口内未见失控增长。

### 其余内存项

- `MEM-005`（同时打开 10 个 D-M 标签 ≤300MB）：标签页功能用例通过，但 10 个 D-M 标签同时打开的内存峰值预算未实测。
- `MEM-006`（图片缓存预算 128MB 与 LRU 淘汰）：图片缓存下载落地功能（`TC-IMG-005`）通过；未检索到 128MB 预算上限与 LRU 淘汰逻辑断言，预算淘汰未验证。
- `MEM-009`（关闭文档后内存释放比例 ≥95%）：文档关闭功能用例通过，但无内存释放比例测量断言。
- `MEM-010`（ASan+Valgrind 0 泄漏）：ASan 内存安全项全绿（全量 395 例与 1,440 万模糊、90 万 WYS 操作 0 报告），但 **LSan 关闭（`detect_leaks=0`）且 Windows 无 Valgrind**，泄漏检测未做 → **部分实测（内存错误项达标，泄漏检测未测）**。

## 6. 模糊测试明细

Release 模糊运行器：`tools/verify/m11_fuzz_run.py`（16 分片并行，参数仅用模糊器支持的 `--iterations`/`--seed`/`--quiet`，超时由脚本 `taskkill` 清理）。

| 批次 | 二进制与目标 | 实际完成迭代 | 墙钟耗时 | 崩溃分片 | 超时/不变量失败 | 消毒器报告 |
|---|---|---|---|---|---|---|
| Release 大批次（`out/m11/fuzz-release/summary.json`） | `md_fuzz` 1 亿 | **100,000,000** | 167.468s（~597k/s） | 0 | 0 | （非 sanitizer 构建） |
| 同上 | `vis_fuzz` 1 亿 | **100,000,000** | 93.664s（~1.07M/s） | 0 | 0 | — |
| 同上 | `text_fuzz` 1 亿 | **100,000,000** | 52.268s（~1.91M/s） | 0 | 0 | — |
| ASan+UBSan 有界批次（`out/m11/fuzz-asan/summary.json`） | `md_fuzz` 480 万 | **4,800,000** | 86.475s | 0 | 0 | **0** |
| 同上 | `text_fuzz` 480 万 | **4,800,000** | 15.412s | 0 | 0 | **0** |
| 同上 | `vis_fuzz` 480 万 | **4,800,000** | 153.272s | 0 | 0 | **0** |
| WYSIWYG ASan+UBSan 浸泡（修复后） | `yamd_wys_fuzz --seconds 60` × 4 并行（独立子目录、全新种子 7771000–7774000） | **合计 900,000 次操作**（各分片 200k/220k/200k/280k） | 各 60s | 0（退出码均 0） | **0**（I1/I3/I5/I8 共约 1.47 亿次校验） | **0** |
| WYSIWYG Release 有界浸泡（修复后） | `yamd_wys_fuzz --seconds 300` | **10,080,000 次操作** | 300.0s | 0（退出码 0） | **0** | （非 sanitizer 构建） |

重要说明：在修复 §9 第 3 项的 `edit_rules.c` 回车光标缺陷**之前**，首轮 4 个 `wys_fuzz` ASan 浸泡分片曾全部触发 `I8: caret ... is not a grapheme boundary` 不变量失败（种子 `20261203` 等确定性复现），修复后同样 4 个种子单独复跑（Release 与 ASan 各 20,000 迭代）及上述全新种子浸泡全部归零失败。本节红绿过程未删改原始证据，红日志保留在 `out/m11/fuzz-asan/wys-soak-shard*.log` 与 `out/m11/wys-repro/`。

## 7. 故障注入矩阵（TC-NFR-007）与 D-P 病态文档

`m11_fault_run.py` 在计时断言开启、高性能电源下运行 **27 个测试过滤组，全部 exit 0，对应 32 个用例、1,884 条断言、0 失败**（纯测试执行墙钟合计 4.33s，日志与逐项 JSON 在 `out/m11/fault/`）：

- 杀进程/原子写/原文件保护：`TC-FILE-M0-004`、`TC-FILE-M0-006`、`TC-FILE-003`（保存中途杀子进程）、`TC-FILE-008`（恢复快照强杀恢复，同时支撑 S5）。
- 权限与资源类：`TC-FILE-004`（只读）、`TC-FILE-005`（磁盘满模拟）、`TC-FILE-025`（网络断开 I/O 失败与目标被独占锁定，原文件完整、无临时残留、修改状态保留）。
- 外部修改与冲突：`TC-FILE-006`、`TC-FILE-007`。
- 导出失败不留半文件与取消：`TC-IO-001`、`TC-IO-003`、`TC-IO-007`。
- 关闭保护与会话/快照时序：`TC-FILE-035`（关闭提示）、`TC-FILE-024`（后台快照 UI ≤2ms）、`TC-FILE-009`（自动保存间隔）。
- 编码/换行/状态往返：`TC-FILE-M0-001`、`TC-FILE-002`、`TC-FILE-026`、`TC-TXT-014-EOL`、`TC-TXT-014`。
- OOM / 分配失败安全（`STAB-006` 的内存安全部分）：`TC-MD-ALLOC-FAIL`、`TC-MD-ALLOC-RET`、`TC-MD-BLOCK-GUARD`、`TC-TXT-M1-OOM`、`TC-TXT-014-OOM`。
- 复杂度上限与病态正则：`TC-MD-LIMIT`、`TC-FIND-003`。

未完全覆盖项（如实列出）：
- `NFR-STAB-006` 要求 OOM 时**保存恢复快照并弹出提示**——现有分配失败测试验证了内存/文档状态安全与不变量 I2，但没有专门断言“UI 弹出 OOM 恢复提示且生成恢复副本”的端到端用例 → 部分覆盖。
- 5.6.2 中依赖物理环境的部分（真实磁盘硬件坏道、真实拔出外置盘等）用软件替身模拟，未做物理硬件拔盘。
- `NFR-STAB-007`（崩溃转储生成与清理）：未找到专门崩溃转储用例，未测。

**D-P 病态文档**（`yamd_open_bench` 每档 3 次，超时上限 120s，6/6 正常打开退出码 0 不崩溃，修复后的 open_bench 不再写用户目录）：

| 文档 | 首帧中位 (ms) | ready 中位 (ms) | 备注 |
|---|---|---|---|
| `D-P-deep-list.md` | 85.533 | 180.396 | 正常打开 |
| `D-P-long-line.md` | 20.767 | 57.074 | 正常打开 |
| `D-P-nested-emphasis.md` | 4.585 | 7.978 | 正常打开 |
| `D-P-unclosed-brackets.md` | 100.671 | 124.254 | 正常打开；首帧代理略高于 100ms 参考线 |
| `D-P-unclosed-fence.md` | 4.100 | 7.199 | 正常打开 |
| `D-P-wide-table.md` | 3.949 | 7.907 | 正常打开 |

`NFR-STAB-004` 的不崩溃部分实测通过（6/6 + `TC-MD-LIMIT` 安全截断通过），但单次操作冻结 ≤100ms 预算与“内容过于复杂”界面占位文案/占位 UI 未验证 → **部分实测**。

## 8. 安装、升级、卸载隔离测试（TC-NFR-006）

工具：`tools/verify/m11_install_sandbox.py`（结果 JSON：`out/m11/install_sandbox.json`，生成时间 2026-12-24 20:50:40，`pass: true`）。为避免触碰用户本机已安装的 v0.3.6，脚本基于 `tools/release/yamd.nsi` 做整行宏替换生成测试脚本：把 `APP_NAME` 改为 `YaMDNfrTest`，**`UNINSTALL_KEY` 改为 `...\Uninstall\YaMDNfrTest`**，升级目标 `APP_VERSION` 改为 `0.3.7`，并在编译前断言脚本中不含真实 `Uninstall\YaMD` 字面量。

实测 **21/21 项检查通过**，且“用户真实 `HKCU\Software\YaMD` 与 `HKCU\...\Uninstall\YaMD` 两个键的全部值字典在安装前后完全相等”也是其中通过项：
1. 安装测试包 A（模拟已装版本，`yamd.exe` 用本机 v0.3.6 二进制）：静默安装成功，注册表卸载键/开始菜单项/桌面快捷方式落位正确；
2. 原位升级测试包 B（当前最新 Release `yamd.exe`）：安装目录内 `yamd.exe` SHA256 确实变为新二进制，`DisplayVersion` 更新为 `0.3.7`，升级后 `--version` 可运行；
3. 静默卸载后：安装目录、开始菜单目录、桌面快捷方式、`HKCU\...\Uninstall\YaMDNfrTest` 与 `HKCU\Software\YaMDNfrTest` 零残留；
4. 测试安装包体积：A 包 **2,125,104 B**、B 包 **2,127,099 B**（约 2.03 MiB）→ **`NFR-SIZE-002`（≤12MB）实测通过**。

注：测试包内 NSIS 压缩的是不含全部安装目录附加资源的基础 staging（`yamd.exe`、`vcruntime140.dll`、`README.md`、`third_party/THIRD_PARTY.md` 复制为 `THIRD_PARTY.md`），与正式发布 CI 产物的最终安装包字节数会有少量差异（量级都在 ~2MB，距离 12MB 余量很大）。

## 9. 本轮抽检与加固中发现并修复的产品缺陷（均走 TDD 红→绿）

本轮测试未放宽任何断言或预算，相反通过加强真实测试手段找出了 3 个此前全量测试漏掉的真实产品缺陷，并全部以“先写失败测试跑出红，再最小修复转绿”修复：

1. **MediaWiki 导出嵌套列表被多余空行拆断（`src/service/export_mediawiki.c`）**
   - 红：新增 `TC-IO-025-MWLIST`（`tests/suite_io.c`），修复前 5 条断言失败（嵌套列表后多出的 `\n` 使 `* Third` / `# Three` 与外层列表断开）。Wikipedia 官方 `action=parse` 实测确认断档。
   - 绿：`mw_list` 仅在顶层列表结束（`list_len` 递减回 0）时输出列表分隔空行。修复后 `TC-IO-025` 过滤 2 例 / 83 断言全绿，并在 Wikipedia `action=parse` + Edge 渲染上复查列表连续。
2. **阅读视图在旧窗口 `ui` 销毁后仍解引用悬空 `view->image_ui`（heap-use-after-free，`src/shell/doc_view.c`）**
   - 发现过程：首次对整套 `yamd_tests` 链接 ASan+UBSan 运行，在 174.64s 时被 ASan 中止：`heap-use-after-free` 于 `ui_cui.c:704` `yamd_ui_image_destroy`，调用栈 `doc_view.c:3145` ← `case_export_pdf_dialog`（`suite_io.c:4351`）。原因是 `view->image_ui` 缓存了旧 `ui` 指针；当窗口关闭（`ui` 销毁）后视图换尺寸重绘或直接释放，`doc_view.c:3145` 和 `yamd_doc_view_free` 会对已释放的 `ui` 调纹理销毁（虽然 3198 行注释本意是旧 context 句柄直接丢弃，但尺寸变化分支绕过了该守卫）。真实窗口销毁/重建或异常关闭顺序下同样存在该 UAF。
   - 红：新增 `TC-VIEW-010`（`tests/suite_view.c`），不改产品代码，在 ASan 构建下单独运行立即以完全相同的 UAF 栈中止（exit 3，日志 `out/m11/tdd-view010-red.log`）。
   - 绿：在 `ui_cui.h`/`ui_cui.c` 增加不解引用的存活查询 `yamd_ui_is_registered()`（只比对内部已注册上下文指针数组）；`doc_view.c` 尺寸变化时仅在 `view->image_ui == ui`（同一存活上下文）销毁旧纹理，跨上下文直接丢弃旧句柄（与 3198 行既定策略一致）；`yamd_doc_view_free` 先确认 `yamd_ui_is_registered(view->image_ui)` 再销毁。修后 `TC-VIEW-010` 1 例 9 断言 0 失败（`out/m11/tdd-view010-green.log`），随后整套 ASan+UBSan 全量 395 例全绿（首轮 395 例曾以 exit 3 中止于此）。
3. **非零偏移处“管道行回车转表格”光标算成缓冲相对偏移导致写错位置（`src/core/edit_rules.c:762` `enter_pipe_table`）**
   - 发现过程：修复 UAF 后跑 `yamd_wys_fuzz` ASan 浸泡，4 个并行分片全部因 `I8` 字素边界不变量失败（如 `caret 48 is not a grapheme boundary [after key 3 shift 0 rendered 1]`，key 3 即 `YAMD_UI_KEY_ENTER`）。用保存的失败样本定位到 `caret=48` 落在前面第 41–49 字节处的 `👍🏽` emoji 内部，而新转换的表格实际位于偏移 138 处。
   - 根因：`enter_pipe_table` 算出的 `caret = body_start + 2` 是相对于本地缓冲 `buf` 的偏移，传给以**文档绝对偏移**为语义的 `replace_with(doc, ls, end, buf, n, caret)` 时漏加了段落起始 `ls`。原有测试（`case_table_create`）都把管道行放在文件第 0 字节（`ls=0`），所以从未暴露。
   - 红：新增 `TC-TBL-001-PIPEPOS`（`tests/suite_table.c`，表头不在第 0 字节且前文含多字节 emoji，走真实 UI 回车 `table_tap`），先在 MSVC Release 下跑出红：`(int)app.doc.caret: expected 82, got 48`（`pipe_ls=34` + `48`），且随后输入的 `x` 落进了前面的旧段落而非新表格格内（日志 `out/m11/tdd-tbl-pipepos-red.log`）。
   - 绿：改为 `caret = ls + body_start + 2`。`TC-TBL-001` 过滤 2 例 74 断言全绿；原失败的 4 个种子在 Release 与 ASan 下各自 20,000 操作全部通过；后续 90 万次 ASan 浸泡和 1008 万次 Release 浸泡均 0 失败。
   - 同行核对：同文件其余使用本地缓冲调用 `replace_with` 的两处（1707、1820 行）均已正确加 `start`，仅此一处遗漏。

**非产品代码修复（工具与抽检脚本）**：
- 抽检工具 `export_samples.c` 补字体回退链（Arial / Segoe UI Symbol 作为 SimHei 后回退，解决 SimHei 无 U+2022 导致 PDF 圆点变 `?`、PNG/JPEG 圆点消失）与 `.admonition` CSS；抽检夹具从 `sample.png` 改名 `fig.png` 避免与整页图片导出同名覆盖形成递归截图；`ac_m9_3.py` 同步更新断言与参考软件清单。修后自动校验 **33 项 0 失败**（2026-12-24 最新 Release 复跑再次确认）。
- **基准工具防写用户会话目录修复**：本轮发现不带环境隔离运行 `yamd_open_bench` / `yamd_edit_bench` / `yamd_scroll_bench` 时，它们调用 `yamd_app_free`（`app.c:229` 在 `settings_path` 非空时自动保存 session）会向真实 `%APPDATA%\YaMD` 写入测试 `session` 与恢复快照。已按既有 `tools/bench/save.c:46` 的做法，在这三个基准源文件中补上 `app.settings_path[0] = '\0';`，并用运行前后 `%APPDATA%\YaMD` 全文件 SHA256 快照实测验证：`BENCH_USER_APPDATA_IDENTICAL=True`（见 §14 披露）。

## 10. AC-M11-2 与 S1 追溯核对明细

- 运行工具：`tools/verify/m11_traceability.py`（解析 `docs/02-feature-matrix.md` 正确处理转义 `\|` 后：159 个 `FR-` 数据行；P0 `●`=95、P0 `◐`=16，**P0 合计 111** 精确对上 `02` 的 1.0 门槛计数；`●`+`◐` 全优先级共 145 行）。
- 显式引用现状：`tests/` 中 380 个正则直接匹配到的单条注册用例 ID（全量运行总数为 395 个注册实例，含部分跨行/变体注册），仅 **4 个测试函数体**内部显式含 `FR-` 字符串；111 个 P0 项中，**36 项**的 FR 编号在 `tests/` 全文本（含注释）中出现，**75 项**完全未出现（完整 75 项清单见 `out/m11/traceability.json` 的 `p0_fr_not_mentioned_in_tests`）。
- 关键词自动匹配不能作为“有通过的验收用例”证明：测试用中文描述与 FR 描述用词差异大，关键词打分容易错配，因此报告只把“显式引用缺失”和“客观实现缺口”作为硬证据，不硬凑 111/111 映射。
- 抽查到的硬缺口（足以独立判定 AC-M11-2 未达成）：
  - `FR-UI-001`（P0 `●`，内置 6 个官方主题）：`src/core/theme.h` 只有 `YAMD_THEME_LIGHT` / `YAMD_THEME_DARK` 两套颜色表，`service/theme.c` 默认名只有 `"github"` / `"night"`；`Newsprint`/`Pixyll`/`Whitey`/`Gothic` 在 `src/` 与 `tests/` 均为 0 命中。`service/theme.c` 的 CSS 解析器只提取代码块配色（头注释：“Only the colour declarations that name a code surface are understood ... no full CSS engine here”），无主题字体/页边距/正文排版导入能力。
- 结论：AC-M11-2 **未达成**。建议后续若要闭合 S1/AC-M11-2，应在测试注册或专门追溯表中显式维护 `FR ↔ TC` 映射（每条 FR 至少一个明确验收用例 ID，并排除仅有关键词相似但语义不对应的项），同时补齐 `FR-UI-001` 主题实现或调整对标矩阵等级。

## 11. AC-M11-3（S3、S4、S5）逐项核对明细

- **S3（≥50 真实用户对照文档，排版正确且保存逐字节一致）**：**未达标**。
  - 已有证据：字节级无修改往返由 `TC-FILE-002`（UTF-8 无 BOM / 有 BOM / UTF-16 等三种编码 × CRLF/LF/CR 换行）与 `TC-FILE-026` 等实测通过；解析/渲染正确性由 CommonMark/GFM/Typora 扩展规范 JSON 套件与全量测试支撑。
  - 缺口：仓库 `tests/data` 没有 ≥50 个经许可确认、覆盖公式/图表/表格/代码/中文的真实用户 Markdown 语料，也没有对照 Typora 逐篇人工评审记录。未拿合成测试文件冒充真实用户文档。
- **S4（Typora 6 个官方主题可导入使用，Typora 默认快捷键默认可用）**：**未达标（部分覆盖）**。
  - 主题：见上节——只内置 2 套配色，主题 CSS 导入只读代码配色子集。6 个官方主题 `.css` 若放入主题文件夹，其正文/标题/字体/背景色规则不会被应用。6 个主题完整导入兼容性报告无法出具（如实记未达标）。
  - 快捷键：`src/service/keymap.c` 的 `k_defaults` 默认表共约 55 条映射（`Ctrl+S`、`Ctrl+N`、`Ctrl+Shift+N`、`Ctrl+O`、`Ctrl+Shift+S`、`Ctrl+P`、`Ctrl+Shift+T`、`Ctrl+B/I`、`Ctrl+Shift+\``、`Ctrl+K`、`Ctrl+0..6`、`Ctrl+/`、`F8`、`F9` 等）。对照 `03` §3.8.1 表，未在默认表中找到的典型 Typora 默认键位包括：`Ctrl+U`（下划线）、`Ctrl+D`（选词）、`Ctrl+J`（跳到选中处）、`Ctrl+[`/`Ctrl+]`（列表缩进/减少缩进的方括号绑定，仅 Tab/Shift+Tab 绑定在默认表可见）、`Ctrl+Shift+[`/`Ctrl+Shift+]`（无序/有序列表的快捷键绑定）、`Ctrl+\`（清除格式）、`Ctrl+Shift+M`（数学块）、`Ctrl+Shift+Q`（引用）、`Ctrl+Shift+0`/`Ctrl+Shift+=`/`Ctrl+Shift+-`（缩放默认项）、`F11`（全屏）、`Ctrl+W`（关闭窗口）、`Ctrl+Tab`（切换标签）、`Ctrl+Shift+C`（复制为 Markdown）、`Ctrl+Shift+V`（粘贴纯文本）。上述部分快捷键在 `src/shell` 菜单加速键字符串中也未检索到对应绑定；若个别功能通过菜单项以外的特殊分支处理，仍需逐个真实窗口按键验证。
  - 现有测试 `TC-CMD-005` 通过，但它只断言 `bound >= 36`、Typora 分类数量阈值和约 10 组具体键位，不能证明“Typora 默认快捷键 100% 默认可用”。因此 S4 快捷键部分记**部分实测、未完全达标**。
- **S5（任意崩溃/强退后未保存内容丢失 ≤10 秒输入）**：**实测通过（已有测试证据）**。
  - 依据：`TC-FILE-008`（`tests/suite_file.c:1265`）明确断言首脏帧立即产生恢复快照、10 秒周期刷新快照（未达刷新间隔不重复重写）、未达间隔内容保存最近快照；子进程执行 `_exit(77)` 模拟强制退出且原盘文件内容未被修改，重启后恢复文档存在且恢复快照可正确加载；`TC-FILE-024` 验证后台快照不阻塞 UI（≤2ms）。本轮 Release 计时开启与 ASan+UBSan 全量及 `m11_fault_run.py` 三次独立运行中该用例均通过。

## 12. 05 全部指标对账总表

状态图例：**通过**＝本轮有实测数据且达门槛（注明口径）；**未达标**＝本轮实测超预算（红，保留原值）；**部分实测**＝只覆盖了该指标的一部分口径/时长/组件；**未测**＝本轮没有测量或缺外部设备/环境。表中编号省略公共前缀 `NFR-`，对应 05 的 `NFR-PERF-*` 等。

### 性能（NFR-PERF）

| 编号 | 门槛摘要（05 原文口径） | 本轮实测与口径 | 状态 |
|---|---|---|---|
| PERF-001a | 冷启动到首帧 GPU：P50≤250ms，P99≤400ms（重启/清缓存） | CUI 外壳窗口代理 P50 139.607 / P99 184.09ms（热缓存 n=50）；进程 `WaitForInputIdle` 代理 P50 230.8 / P99 298.0ms；非 REF-A、未重启清缓存 | 部分实测 |
| PERF-001b | 冷启动到首帧软件渲染：P50≤60ms，P99≤100ms | CUI `--software` 窗口代理 P50 23.211 / P99 28.48ms（n=50） | 部分实测（CUI 代理达标） |
| PERF-002 | 热启动到首帧：P50≤40ms，P99≤80ms | 真实进程 `WaitForInputIdle` 代理 P50 230.8 / P99 298.0ms（非合成器首帧口径） | 未达标（代理口径） |
| PERF-003 | 启动到可交互（首键可处理）：P99≤120ms | 进程 `WaitForInputIdle` P99 代理 282.3–298.0ms | 未达标（代理口径） |
| PERF-004 | 恢复 10 标签页（含 1 个 D-M）会话：首帧≤150ms、全部完成≤1s | 未跑会话恢复预算基准（`TC-FILE-011` 会话恢复功能测试通过） | 未测（预算） |
| PERF-005 | 打开 D-S 到首屏 ≤30ms | `open_bench` 首帧 median 4.391ms（bench 代理）；L6 `TC-LAY-013` 通过 | 通过（bench 代理） |
| PERF-006 | 打开 D-M 首屏≤100ms、全文≤300ms | `open_bench` 首帧 median 17.61ms、ready median 23.88ms（中位数口径） | 通过（bench 代理） |
| PERF-007 | 打开 D-L 首屏≤300ms、全文≤1.5s | `open_bench` 首帧 median 95.818ms、ready median 129.025ms；L6 `TC-LAY-014` 通过 | 通过（bench 代理） |
| PERF-008 | D-XL 首屏≤1.5s、界面冻结≤100ms、显示“大文档模式”提示 | 首帧 median 508.295ms（n=3）；冻结≤100ms 未测，源码未检索到“大文档模式”提示文案 | 部分实测 |
| PERF-009 | 软件渲染降级：REF-S 上 PERF-002 至 007 为门槛的 1.5 倍 | 未在 REF-S 下逐项测 002–007（仅软件 CUI 外壳启动代理达标） | 未测（预算） |
| PERF-010 | 键到屏内部（D-S、D-M）：P50≤4ms，P99≤8ms | `edit_bench` D-S P50(median) 0.519 / P99 1.477ms，D-M 0.693 / 1.786ms；L6 `TC-WYS-018` 通过 | 通过 |
| PERF-011 | 键到屏内部（D-L）：P50≤6ms、P99≤8ms、P99.9≤16.7ms | D-L `edit_bench` median 1.671ms、P99 4.691ms、P99.9 5.46ms；`TC-WYS-018` 通过 | 通过 |
| PERF-012 | 键到屏内部（输入法提交、删除、选区替换，D-L）：P99≤8ms | 无单独覆盖这三类输入形态的 L6 预算断言 | 部分实测 |
| PERF-013 | 外部键到屏（D-L 60Hz）：P50≤35ms，P99≤50ms | 需高速摄像或光电管外部设备，未测 | 未测 |
| PERF-014 | D-L 任意单键 UI 线程单帧总处理 ≤8ms | D-L `edit_bench` max 6.165ms、>8ms 为 0（bench 代理） | 通过（bench 代理） |
| PERF-015 | 块命令响应（加粗/标题/表格行，D-L）≤16.7ms 完成一帧 | 功能测试通过，无单独毫秒预算断言 | 未测（预算） |
| PERF-016 | 撤销与重做单步（D-L）≤16.7ms 完成一帧 | `wys_fuzz` undo/redo 不变量校验大量通过，毫秒预算未单独测 | 未测（预算） |
| PERF-017 | 连续滚动 D-L（60Hz）：P99≤16.7ms、掉帧率≤0.1% | 3,600 帧软件光栅代理 P99 1.276ms、布局 P99 0.134ms，`dropped` 0（0%）；非 GPU 合成上屏 | 通过（bench 代理） |
| PERF-018 | 连续滚动 D-M（60Hz）：P99≤16.7ms、掉帧率≤0.05% | D-M 软件光栅代理 P99 1.198ms、布局 P99 0.120ms，`dropped` 0（0%）；`TC-LAY-013` 通过 | 通过（bench 代理） |
| PERF-019 | 视图切换/主题切换/宽度改变：D-M≤100ms；D-L 首屏≤200ms | 功能测试通过，无 L6 毫秒预算断言 | 未测（预算） |
| PERF-020 | 字号缩放响应 ≤50ms | 功能测试通过，无 L6 毫秒预算断言 | 未测（预算） |
| PERF-021 | 5,000 行代码高亮：文本立即可见；高亮≤50ms；增量≤2ms | 全量 median 2.938ms、增量 median 0.0556ms；`TC-CODE-005` 通过 | 通过 |
| PERF-022 | 单公式首排：常规≤2ms、矩阵/大分隔符≤10ms、缓存命中≤0.1ms | 无对应 L6 预算测试 | 未测 |
| PERF-023 | 50 节点流程图首排≤16.7ms，超限转后台显示占位 | 无对应 L6 预算测试 | 未测 |
| PERF-024 | 图片解码后提交显示≤16.7ms、解码不在 UI 线程 | 无对应 L6 预算测试 | 未测 |
| PERF-025 | 向 D-M 粘贴 1MB：冻结≤50ms、后台分片且期间可输入 | 粘贴功能测试通过，冻结预算未测 | 未测（预算） |
| PERF-026 | 拖入 20 个 Markdown 文件：冻结≤50ms | 无冻结预算断言 | 未测（预算） |
| PERF-027 | D-L 替换 10,000 处 ≤500ms、单次可撤销事务 | 替换与单步撤销功能测试通过，500ms 预算未测 | 未测（预算） |
| PERF-028 | 大纲与字数刷新 ≤16.7ms 显示新值 | 功能测试通过，无毫秒预算断言 | 未测（预算） |
| PERF-029 | 字面搜索 D-L：首个≤100ms、全部≤300ms | 无对应 L6 预算断言 | 未测（预算） |
| PERF-030 | 增量搜索 D-L：每次击键后≤50ms 刷新计数 | 无对应 L6 预算断言 | 未测（预算） |
| PERF-031 | 正则搜索 D-L：≤1s、可取消不阻塞输入 | 正则功能及病态安全（`TC-FIND-002/003`）通过，1s 预算未测 | 未测（预算） |
| PERF-032 | 文件夹搜索 5,000 文件：首批≤500ms、其余流式 | 无对应 L6 预算断言 | 未测（预算） |
| PERF-033 | D-L 保存总≤300ms、UI 线程占用≤16.7ms | `save_bench` total median 24.14ms、UI median 4.21ms | 通过 |
| PERF-034 | D-M 快照后台≤50ms、UI≤2ms | `recovery_bench` 后台 median 2.25ms、UI median 0.004ms；`TC-FILE-024` 通过 | 通过 |
| PERF-035 | 外部修改后编辑器提示 ≤2s | `TC-FILE-006` 通过 | 通过 |
| PERF-036 | 无修改直接保存输出与原文件逐字节相同 | `TC-FILE-002`（3 编码×3 换行）等通过 | 通过 |
| PERF-037 | 导出 HTML：D-M≤200ms，D-L≤2s | median D-M 46.1ms、D-L 392.1ms；`TC-IO-014` 通过 | 通过 |
| PERF-038 | 导出 PDF：D-M≤1s，D-L≤10s | median D-M 301.0ms、D-L 3043.6ms；`TC-IO-014` 通过 | 通过 |
| PERF-039 | 导出图片：D-M≤500ms；D-L 仅支持导出选区或当前可见范围 | `TC-IO-014` 图片范围预算通过；`export_bench` 整篇 D-M 与 D-L 均返回 `image is too tall` 拒绝，D-M 整篇预算未测到 | 部分实测（选区范围通过） |
| PERF-040 | 导出 DOCX/ODT/RTF：D-M≤500ms，D-L≤5s | median D-M 46.9–56.4ms、D-L 413.0–511.4ms；`TC-IO-014` 通过 | 通过 |
| PERF-041 | 导出 ePub：D-M≤700ms，D-L≤7s | median D-M 52.7ms、D-L 379.7ms；`TC-IO-014` 通过 | 通过 |

### 内存、体积、稳定性（NFR-MEM / SIZE / STAB）

| 编号 | 门槛摘要 | 本轮实测与口径 | 状态 |
|---|---|---|---|
| MEM-001 | 空文档：中位≤25MB、上限≤30MB（私有工作集） | 60s 稳定私有字节 157.70MB（工作集 163.75MB） | **未达标** |
| MEM-002 | 打开 D-S ≤35MB | 私有字节 157.84MB（工作集 164.36MB） | **未达标** |
| MEM-003 | 打开 D-M ≤60MB | 私有字节 171.69MB（工作集 178.76MB） | **未达标** |
| MEM-004 | 打开 D-L ≤文件大小 15 倍且 ≤200MB | 预算 150MB；实测私有字节 311.83MB（工作集 303.33MB） | **未达标** |
| MEM-005 | 同时打开 10 个 D-M 标签页 ≤300MB | 未做 10 标签 D-M 内存预算测量 | 未测 |
| MEM-006 | 图片缓存默认预算 128MB（可配 32MB–1GB），超出 LRU 淘汰 | `TC-IMG-005` 图片缓存落地测试通过，但未检索到预算 LRU 淘汰与 128MB 阈值断言 | 部分实测 |
| MEM-007 | D-L 每秒 10 键编辑 1h，内存增长≤10% | 300s `wys_fuzz` 代理（非 D-L 固定文档、速率不同）：WS +0.98%、私有 +9.29%（绝对 +0.086MB） | 部分实测（非 1h） |
| MEM-008 | 24h 脚本操作相对第 1h 末增长≤5% 且末 4h 无上升 | 仅 300s 代理 | 未测（非 24h） |
| MEM-009 | 关闭文档后相关内存释放比例 ≥95% | 无释放比例测量断言 | 未测 |
| MEM-010 | 全量测试在 ASan 与 Valgrind 下确定泄漏为 0 | ASan 下全量 395 例 0 内存错误报告；LSan 关闭（`detect_leaks=0`），Windows 无 Valgrind，泄漏未测 | 部分实测 |
| MEM-011 | 24h 后文件句柄、线程数、图形对象数相对第 1h 末无增长 | 仅 300s 代理：句柄 46→46、线程稳定 1；图形对象数与 24h 未测 | 部分实测（非 24h） |
| SIZE-001 | 可执行文件（发布版）≤2.5MB | Release `yamd.exe` **5,201,408 B**（≈4.96 MiB） | **未达标** |
| SIZE-002 | 默认安装包（含三套内置字体与中英文界面）≤12MB | `yamd.nsi` 仅打包 `yamd.exe`（内嵌资源）+ `vcruntime140.dll` + README/THIRD_PARTY 共 4 项；隔离安装包 A 2,125,104 B、B 2,127,099 B，结构与默认安装一致 | 通过（本机 NSIS 构建结构） |
| SIZE-003 | 磁盘缓存目录（语法/词典/恢复快照）默认上限 200MB、超时淘汰 | 缓存目录选择与配置读写（`TC-CFG-002`）通过，200MB 上限与时间淘汰未验证 | 部分实测 |
| STAB-001 | 72h 脚本随机操作崩溃 0、未响应 0 | 300s 连续 WYSIWYG 浸泡 10,080,000 操作 0 失败（非 72h） | 未测（非 72h） |
| STAB-002 | 24h ASan+UBSan 报告 0 条 | ASan+UBSan 全量 395 例 0 报告 + 模糊 1440 万次 + WYS 90 万操作 0 报告（非 24h） | 部分实测（非 24h） |
| STAB-003 | 6 类（Markdown/配置/主题/YAML/字体/图片头）各 ≥1 亿次，崩溃 0、超时 0（单次>50ms 记超时） | Markdown `md_fuzz` 完成 1 亿次 0 崩溃 0 超时；`vis_fuzz`/`text_fuzz` 也各 1 亿 0/0；其余 5 类读取器无专用模糊器未覆盖；超时为分片级看门狗，未逐输入做 >50ms 计时 | 部分实测（仅 Markdown 达 1 亿） |
| STAB-004 | D-P 不崩溃；单次操作冻结≤100ms；超预算显示“内容过于复杂”占位 | 6 个 D-P 文件打开退出 0 不崩溃，`TC-MD-LIMIT` 截断通过；单次操作冻结≤100ms 预算与“内容过于复杂”占位 UI 未验证 | 部分实测 |
| STAB-005 | 任何操作 UI 连续阻塞≤100ms（模态除外），违例记录追踪日志 | 部分 L6 计时测试覆盖特定路径（`TC-WYS-018` 等通过），全操作冻结监控与追踪日志违例未验证 | 部分实测 |
| STAB-006 | 模拟分配失败保存恢复快照并提示用户、不崩溃不丢内容 | 5 个分配失败内存/状态安全测试通过；UI 生成恢复副本并提示用户流程无专门断言 | 部分实测 |
| STAB-007 | 每次崩溃写崩溃转储（版本/平台/最近命令，不含正文），写出率 100% | `src/`/`tests/` 未检索到 `MiniDumpWriteDump`/崩溃转储写出代码，亦未测试 | 未测（且未见实现代码） |
| STAB-008 | ≥20 名试用者、累计 ≥500h 真实使用、崩溃 0 反馈闭环 | 需外部用户试用活动 | 未测 |
| STAB-009 | 原子保存（杀进程/断电模拟/盘满/只读）无混合状态，通过率 100% | `TC-FILE-003`（杀进程）、`004`（只读）、`005`（盘满模拟）、`025`（网络/独占锁）全部通过 | 通过（自动化覆盖场景） |
| STAB-010 | 崩溃/强退恢复点：恢复未保存内容、最多丢最近 10s、成功率 100% | `TC-FILE-008` 通过（本轮多轮独立全量均通过） | 通过 |
| STAB-011 | 外部修改保护：保存前检测询问不覆盖外部修改 | `TC-FILE-006`、`TC-FILE-007` 通过 | 通过 |
| STAB-012 | 无损往返：不改逐字节一致；改一处未编辑部分逐字节一致 | `TC-FILE-002` 等无损往返用例通过；单处编辑逐字节比对由 `TC-FILE-M0-001` 等往返测试覆盖 | 通过（测试覆盖口径） |
| STAB-013 | 导出失败/中断不留残缺目标文件 | `TC-IO-001`、`TC-IO-003`、`TC-IO-007`（原子写/失败/取消清理）通过 | 通过 |
| STAB-014 | CUI 固定到经全量测试的发行版 | `yamd.exe --version` = `CUI 1.5.0` 与 vendored `CUI_VERSION_STRING "1.5.0"` 一致；本轮基于当前固定版本跑全量通过 | 通过 |
| STAB-015 | 每个第三方组件登记来源/版本/许可证/用途，清单 100% | `third_party/THIRD_PARTY.md` 覆盖全部 9 个顶层组件目录；`cui` 版本列写 `vendored copy` 未写数字版本（建议补 `1.5.0`），resvg 子依赖许可证见各自 vendor 目录 | 部分实测（9/9 目录已登记，细节小改进项见注） |

### 兼容性、安全、维护性（NFR-COMPAT / SEC / MAINT）

| 编号 | 门槛摘要 | 本轮实测与口径 | 状态 |
|---|---|---|---|
| COMPAT-001 | 操作系统：Win10 1809+、macOS 12+、Ubuntu 20.04+ | 本机 Windows 11 Build 26300 通过全量测试；Win10 1809 具体版本、macOS、Ubuntu 未在本机测试 | 部分实测 |
| COMPAT-002 | 处理器：x86-64 与 ARM64 | 仅 x86-64（Ryzen 7 6800H）实测，ARM64 未测 | 部分实测 |
| COMPAT-003 | 高分屏 100%–400% 缩放清晰、跨缩放显示器尺寸正确 | `TC-SHELL-021`（100%/150% DPI）等测试通过；200%–400% 与跨屏实机未测 | 部分实测 |
| COMPAT-004 | 分辨率 1280×720–3840×2160、最小 800×600 不重叠不截断 | `TC-SHELL-018`（1920×1080）等布局测试通过；1280×720、3840×2160、800×600 最小窗口边界未逐一专门复测 | 部分实测 |
| COMPAT-005 | 微软拼音+第三方拼音等真实输入法中日韩连续输入/删改/候选窗跟随 | 测试替身模拟文本提交用例通过，未用真实微软拼音/第三方 IME 在多个 OS 上做人工输入测试 | 未测（真实输入法） |
| COMPAT-006 | 任意 UTF-8 打开保存；中日韩与表情正常显示 | UTF-8 编码用例与 emoji/多文种测试在全量通过（含本轮 `👍🏽` 编辑测试） | 通过（测试覆盖范围） |
| COMPAT-007 | 从右到左文字显示不乱序（编辑不在 1.0 承诺） | `TC-SHELL-020` 有阿语界面文案切换测试，但未检索到 RTL/bidi 文本排版测试，亦未做 RTL 语料人工评审 | 未测（RTL 排版） |
| COMPAT-008 | 文件编码：UTF-8 BOM/无 BOM、GB18030、Big5、Shift_JIS 等 | `suite_file` 编码测试含 `gb18030.txt`、`shift_jis.txt` 及 `YAMD_ENC_BIG5`/`GB18030` 编码断言并通过；`Big5` 往返样本较少，配置扩展编码未全面实机测 | 部分实测 |
| COMPAT-009 | 换行符 LF、CRLF、CR 保存保持原样 | `TC-TXT-014-EOL`、`TC-FILE-002`（CRLF/LF/CR）通过 | 通过 |
| COMPAT-010 | 美式、中文、德文、日文键盘布局快捷键可用 | `TC-CMD-004/005` 基于默认 VK 映射测试通过；德文/日文实体键盘布局未实机切换逐一按键 | 部分实测 |
| SEC-001 | 默认不发起网络请求、不含遥测、远程图片逐项开启 | 远程图片默认关闭与配置开关（`TC-CFG-002`）通过；未做全网卡流量抓包验证零默认网络请求与零遥测 | 部分实测 |
| SEC-002 | 预览文档不执行脚本/加载本地可执行内容，HTML 块只显示 | `TC-IO-002`（脚本不进输出、危险协议置 `#`）等通过；HTML 块预览不执行测试在全量通过 | 通过（自动化覆盖） |
| SEC-003 | 外部程序调用须用户明确配置，首次执行前显示完整命令行 | `TC-IO-012`（外部命令导出首次确认）、`TC-IMG-104`（上传首次显示完整命令行确认）通过 | 通过 |
| SEC-004 | 导出对动态内容转义防止变成可执行页面 | `TC-IO-002`（HTML 转义）等导出安全用例通过 | 通过（测试覆盖格式） |
| SEC-005 | 崩溃报告与日志不含文档内容（只有操作类型/耗时/错误码） | 未找到专门断言日志不含正文的测试；崩溃转储功能本身未检索到（见 STAB-007） | 未测 |
| SEC-006 | 不修改文档权限位；恢复快照与备份仅当前用户可读 | 未检索到权限位/ACL 断言测试，未测 | 未测 |
| MAINT-001 | 核心 6 类行覆盖≥90%、分支覆盖≥80% | 六组并集行 **88.40%** / 分支 **67.63%**（分组明细见 §2，全目录口径亦未过） | **未达标** |
| MAINT-002 | 界面层行覆盖 ≥70% | `src/shell` 行覆盖率 **87.04%**（12,684/14,572） | 通过 |
| MAINT-003 | 核心模块变异分数 ≥70% | 抽样 9 个变异 9/9 捕获（抽样内 100%），未跑全量变异套件 | 部分实测 |
| MAINT-004 | 单元测试与规范测试全量运行时间 ≤30s | Release 计时全量墙钟 **68.71s**（395 例）；Debug 功能全量 123.97s | **未达标** |
| MAINT-005 | 一次完整提交的三平台 CI 总时间 ≤15 分钟 | 未跑三平台 CI（本地单平台测量） | 未测 |
| MAINT-006 | 三平台编译器严格警告选项下警告数为 0 | 本机 MSVC Release `/W4 /WX` 与 Debug 构建 0 告警；clang-cl ASan/覆盖率构建关闭了 `YAMD_WERROR` 未计入；其他平台编译器未测 | 部分实测 |
| MAINT-007 | 静态分析高严重度问题数为 0 | 本轮未运行静态分析器（如 clang-tidy / MSVC `/analyze`） | 未测 |
| MAINT-008 | 每个修复的缺陷都带有先失败后通过的测试 | 本轮修复的 3 个产品缺陷全部配有先跑出红（失败日志留存）再转绿的测试（`TC-IO-025-MWLIST`、`TC-VIEW-010`、`TC-TBL-001-PIPEPOS`） | 通过（本轮修复范围） |

## 13. 原始数据、脚本与复现命令索引

所有原始日志与 JSON 保存在 `out/m11/`（已被 `.gitignore` 忽略，不污染版本库）。仓库新增验证脚本（均可显式传参复跑）：

| 脚本 | 作用 | 主要复现命令（仓库根目录执行） |
|---|---|---|
| `tools/verify/m11_bench_run.py` | Release L6/基准顺序测量与保存 JSON | `python tools/verify/m11_bench_run.py --bin-dir build-release/bin --out out/m11/bench --data-dir out/m11/data`（高性能电源下跑） |
| `tools/verify/m11_startup_mem.py` | CUI/进程启动代理与 4 档 60s 内存采样 | `python tools/verify/m11_startup_mem.py --bin-dir build-release/bin --out out/m11/startup_mem.json --settle-sec 60` |
| `tools/verify/m11_install_sandbox.py` | 隔离 NSIS 安装/升级/卸载（保护真实 HKCU 键） | `python tools/verify/m11_install_sandbox.py --nsis <makensis.exe路径> --out out/m11/install_sandbox.json` |
| `tools/verify/m11_fault_run.py` | 故障矩阵 27 组过滤 + 6 个 D-P 打开测量 | `python tools/verify/m11_fault_run.py --bin-dir build-release/bin --data-dir out/m11/data --out out/m11/fault`（电源高性能） |
| `tools/verify/m11_fuzz_run.py` | 多进程并行分片模糊（支持 `--sanitizers`） | 普通：`... --fuzzers md_fuzz:100000000 vis_fuzz:100000000 text_fuzz:100000000 --shards 16 --out out/m11/fuzz-release --label release_1e8_each`；消毒器：加 `--bin-dir build-san2/bin --sanitizers` 并缩小迭代数 |
| `tools/verify/m11_drift.py` | `yamd_wys_fuzz --seconds` 浸泡期间 ctypes 采样内存/句柄/线程 | `python tools/verify/m11_drift.py --exe build-release/bin/yamd_wys_fuzz.exe --seconds 300 --sample-sec 15 --out out/m11/drift-300s.json` |
| `tools/verify/m11_traceability.py` | `02` P0 门槛与测试用例显式 FR 引用核对 | `python tools/verify/m11_traceability.py --out out/m11/traceability.json` |
| `tools/verify/m11_cov_summary.py` | LCOV 行/分支覆盖率按六类与目录汇总 | 覆盖率构建：`clang-cl -fprofile-instr-generate -fcoverage-mapping` 编译 + `lld-link` 链 `clang_rt.profile-x86_64.lib`，运行设 `LLVM_PROFILE_FILE=.../test-%p.profraw`、`YAMD_TEST_TIMING=0`；合并导出后 `python tools/verify/m11_cov_summary.py --lcov out/m11/coverage3/all.lcov --out out/m11/coverage3/summary.json` |
| `tools/verify/m11_mutation_sample.py` | 干净源文件上的有界变异抽样（保护未提交改动） | 先配 `out/mut-build` 独立 Release 构建目录，设 `YAMD_BUILD=out/mut-build`、`YAMD_TEST_TIMING=0` 后运行 `python tools/verify/m11_mutation_sample.py --max 12 --out out/m11/mutation-sample.json` |
| `tools/verify/ac_m9_3.py` | 10 格式抽检样例与独立结构校验 | `python tools/verify/ac_m9_3.py --samples build-release/bin/yamd_export_samples.exe --out out/ac-m9-3` |

## 14. 测试副作用披露与恢复经过（如实汇报）

测试过程中发生了以下对用户机器状态的副作用，均已处理并核验，原过程在此如实记录，不做隐瞒：

1. **NSIS 测试卸载器误删真实卸载注册表键（已完整恢复）**
   - 原因：`tools/release/yamd.nsi` 第 16 行的 `UNINSTALL_KEY` 是硬编码字面量 `Software\Microsoft\Windows\CurrentVersion\Uninstall\YaMD`，不包含 `${APP_NAME}`。第一版隔离脚本只替换了 `APP_NAME` 和路径，未替换 `UNINSTALL_KEY`，导致隔离测试包执行卸载时 `DeleteRegKey` 把用户本机真实的 `HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\YaMD` 键删掉了。
   - 恢复：立即根据真实安装路径（`C:\Users\komos\AppData\Local\Programs\YaMD`）与原 `yamd.nsi` 的 11 个卸载项完整重建该键（`DisplayName=YaMD`、`DisplayVersion=0.3.6`、`Publisher=lichuhui`、`DisplayIcon`、`InstallLocation`、`UninstallString`、`QuietUninstallString`（含 `/S`）、`NoModify=1`(DWORD)、`NoRepair=1`(DWORD)、`EstimatedSize=5281`(DWORD，按真实安装目录字节数/1024 计算)）。核验真实 `yamd.exe` 与 `Uninstall.exe` 文件仍在且 SHA256 未变。
   - 加固：随后给 `m11_install_sandbox.py` 加上 `UNINSTALL_KEY` 正则隔离替换、编译前拒绝真实 `Uninstall\YaMD` 字面量的 guard，并把“用户真实 `HKCU\Software\YaMD` 与 `Uninstall\YaMD` 两键全部值字典在测试前后完全相等”写进测试断言。最终测试 **21/21 通过**，此后多次单独核验真实键值（`DisplayVersion=0.3.6`、`EstimatedSize=5281`、`UninstallString` 指向真实路径等）均完整在位。
2. **基准进程写入真实 `%APPDATA%\YaMD` 的 session 与恢复快照（已清除并修复源头）**
   - 原因：如上 §9 所述，`open/edit/scroll` 三个基准工具在进程退出 `yamd_app_free` 时默认保存 session。`m11_bench_run.py` 与 `m11_fault_run.py` 未对子进程做 `APPDATA` 隔离，导致这些基准进程往真实 `%APPDATA%\YaMD` 写了测试 `session` 和 3 个测试快照（对应 D-S/D-M/D-L 文件大小）。`m11_startup_mem.py` 做了环境变量隔离，其自记录 `user_appdata_unchanged: True`，真实配置目录未被它改动。
   - 清理：测试产生的 `session`（内容仅为 `D:\projects\YaMD\out\m11\data\...` 测试路径）与 3 个测试快照文件（哈希名 `.snap`，共约 10.4MB/1.0MB/10KB 三个）已全部删除；第一次清理后故障脚本重跑 D-P 基准又生成了一个 143B 的 `session`（内容仅 `D:\projects\YaMD\out\m11\data\D-P-wide-table.md`），确认内容后也已于本次收尾删除（进回收站）。
   - 源头修复：给 `open.c`、`edit.c`、`scroll.c` 补了与 `save.c:46` 相同的 `app.settings_path[0] = '\0';` 防写入行并重编验证，运行前后 `%APPDATA%\YaMD` 全文件 SHA256 完全一致（`BENCH_USER_APPDATA_IDENTICAL=True`）。
   - 用户文件核验：用户原有的 `config.jsonc`（1949B，时间戳 2026/12/24 14:29:36）与 `keybindings.jsonc`（87B，14:29:36）及 `updates\` 目录自始至终大小与时间戳未变；`recovery\` 目录当前为空。
   - **遗留不可恢复风险（如实告知）**：如果用户在本次测试开始前（20:39 之前）在 `%APPDATA%\YaMD` 已经有一个非空的旧 `session` 文件（保存的是上次关闭 YaMD 时的标签列表），它可能在第一次基准进程退出时被测试会话覆盖，原内容无法找回；`config.jsonc` 与 `keybindings.jsonc` 偏好设置文件本体没有被覆盖。
3. **外部软件与窗口状态**
   - 未安装任何外部软件（下载 TinyTeX 被工具安全审核以“未经批准安装外部软件”拦截，已停止该路径；WPS COM 批量导出脚本被拦截后亦未执行或绕过）。
   - AC-M9-3 抽检期间打开过我们导出的文档：WPS 可见文档窗口已全部关闭（当前仅残留一个无窗口句柄的 `wps.exe` PID 25756 后台进程，启动于 20:28:33，`MainWindowHandle=0`，非本次可见文档窗口，保留未杀）；SumatraPDF 中我们只关闭了自开的 `sample.*` 标签，只读 UIA 已复核 SumatraPDF 当前窗口停在用户自己的 PDF：`SO10175726111918101-20261119-粤EFQ9855.pdf`。
   - 早期间歇截屏时曾因上层窗口遮挡把桌面其他窗口画面误截进两张临时截图——那两张图已识别并作废丢弃，未混入 `docs/verification/ac-m9-3/` 证据目录；现存 9 张归档证据图全部来自 computer-use 原生窗口截图、WinRT PDF 引擎渲染、Edge 渲染或 Wikipedia 页面。
   - 电源方案已恢复为 **平衡**（`381b4222-f694-41f0-9685-ff5bb260df2e`），进程检查确认无残留 `yamd.exe` 或 `yamd_tests.exe`。
