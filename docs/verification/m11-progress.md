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
| **AC-M11-1**：05 的全部门槛指标在基准机上达标，实测数据写入验收报告 | **未达成** | 仍存在实测红项与未做满长时项：`NFR-MEM-001..004` 在软件渲染器私有工作集口径下第 187 轮 5×60s 实测全部达标（中位 6.60/6.79/20.86/145.10 MiB，门槛 25/35/60/150 MiB），但本机默认 OpenGL 路径因 AMD 独显驱动私有缓冲仍超预算（PWS 中位 94.95/94.10/109.09/233.42 MiB，非 REF-A 机器）；`NFR-SIZE-001` 0.3.11 Release `yamd.exe` 已由 5,310,976 B 瘦身至 **4,457,984 B**（-16.06%）仍 > 2.5MB（见 §17）；外部进程启动 `WaitForInputIdle` 代理 P50≈230.8ms / P99≈298.0ms 超 `PERF-002`；`NFR-MAINT-001` 核心覆盖率第 186 轮同口径重测为 **88.50% 行 / 67.64% 分支**（40,645/45,929 与 26,593/39,318，门槛 ≥90% / ≥80%，`out/m11/coverage-r186/summary.json`），仍未达标；72h/24h 浸泡、K2S 外部设备、外部读取器模糊、非 REF-A 基准机等边界不变。子项进展：`NFR-MAINT-004`（“单元测试与规范测试”即 L1+L2，`--max-level 2`）第 186 轮实测 **201 例 / 16,335 断言 / 0 失败，墙钟 2.181s ≤ 30s（该子项达标）**；全量 L1–L6（含基准/模糊/IO 大用例）498 例 / 42,393 断言 / 0 失败墙钟 **86.280s**（若按全量口径解释仍 >30s，两种口径均如实列出，未删任何计时断言）。 |
| **AC-M11-2**：02 中标为 1.0 门槛的功能项全部有通过的验收用例（01 的 S1） | **达成（第 186 轮闭环）** | 第 185 轮基线为 P0 99/111、S1 119/146；第 186 轮以真实代码与真实断言测试补齐全部剩余缺口后，用最终源码在计时断言开启的 Release 全量日志 `out/m11/r186-release-timed.log`（**498 例 / 42,393 检查 / 0 失败**，MSVC `/W4 /WX` 0 告警，墙钟 86.280s）核对：**P0 门槛 111/111（100%）显式关联且通过；S1（全部 `●`/`◐`，146 项）146/146（100%）显式关联且通过，`s1_full_no_candidate` 为空，全文提及 P0 亦达 111/111**（`out/m11/trace-r186-final.json`，追溯表 [`docs/verification/fr-tc-traceability.md`](fr-tc-traceability.md)）。关键词猜测不计覆盖；关联通过只证明已测子行为通过，残余子项差异（如部分数学重音命令、偏好面板内嵌报告页 UI、CSS 几何复刻限制等）逐条写入追溯表说明列，平台级项 `FR-SYS-001/002/004` 明确区分本地结构/编译/配置断言与 CI 实装、Apple Silicon arm64 原生和 `dpkg -i` 实装证据（不虚报本机跑过 macOS/Linux）。 |
| **AC-M11-3**：01 的 S3、S4、S5 达标 | **未达成**（S5 通过；S4 按颜色主题导入与默认快捷键默认可用口径达标、差异已正式登记；S3 未达标） | **S3 未达标**：仍缺 ≥50 篇许可确认的真实用户对照文档语料和 Typora 对照评审记录（字节级往返由 `TC-FILE-002` 等验证通过）。**S4（第 180 轮补测、第 185 轮复核）**：内置 6 主题已补齐；Typora 官方 6 个 CSS 经颜色子集导入实测 6/6 成功且正文对比度 ≥4.5（兼容性报告见 §11），几何排版与 `night.css` 的 `@import` 子文件不导入属明确兼容限制；Typora 默认快捷键经 `TC-CMD-001-TYPORA`、`TC-CMD-005-TYPORA` 实测映射零冲突可执行，F11 差异已按 `FR-CMD-001` 条款在 `03` §3.8.3 正式登记（已更正 §11 末尾残留的旧 `TC-CMD-005` 未完全达标表述）。S4 按“颜色主题导入 + 默认快捷键默认可用”口径达标（差异如实登记），未把几何排版完全复刻算作通过。**S5 实测通过**：`TC-FILE-008` 等通过。因 S3 未达标，AC-M11-3 整体仍为未达成。 |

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
| 第 180 轮 MSVC Release 全量（**计时断言开启**，高性能电源，新功能合入后） | `build-release/bin/yamd_tests.exe`，默认计时开启（`YAMD_TEST_TIMING` 未设），测后恢复“平衡”电源 | **403 / 35,136 / 0 失败**（exit 0） | **78.93s** | `out/r180/release-timed-full.log` |
| 第 185 轮 MSVC Release 全量（**计时断言开启**，默认电源方案未改） | `build-release/bin/yamd_tests.exe`，默认计时开启（`YAMD_TEST_TIMING` 未设） | **411 / 35,251 / 0 失败**（exit 0） | 约 **104s**（PowerShell Tee 管道墙钟） | `out/m11/r185-release-timed.log` |
| MSVC Debug 全量（功能回归，计时关闭） | `build/bin/yamd_tests.exe`，PE 栈保留设为 8MB，`YAMD_TEST_TIMING=0` | **395 / 34,301 / 0 失败**（exit 0） | 123.97s | `out/m11/debug-full-tests.log` |
| Clang-cl ASan+UBSan 全量（计时关闭） | `build-san2/bin/yamd_tests.exe`（MSVC `link.exe`、`MultiThreadedDLL`、PE 栈保留 64MB），`YAMD_TEST_TIMING=0`，`ASAN_OPTIONS=halt_on_error=1:abort_on_error=1:detect_leaks=0`，`UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1` | **395 / 34,301 / 0 失败**（exit 0） | **155.33s**，0 条 ASan/UBSan 报告行 | `out/m11/asan-ubsan-full-tests-3.log` |
| LLVM 源码覆盖率全量（`lld-link`，计时关闭） | `out/cov3/bin/yamd_tests.exe`（clang-cl `-fprofile-instr-generate -fcoverage-mapping` + `lld-link` 链 `clang_rt.profile`），`YAMD_TEST_TIMING=0` | **395 / 34,301 / 0 失败**（exit 0） | 124.92s | `out/m11/cov3-tests.log`；LCOV `out/m11/coverage3/all.lcov` |

- MSVC 告警门禁（`NFR-MAINT-006` 本机证据）：Release 重新构建 `yamd` 与 15 个测试/基准/工具目标，脚本启用 `/W4 /WX /utf-8`，全部 exit 0，`warning`/`error` 行扫描 **0 条**（`out/m11/rel-build-*.log`）。Debug 全量重编 `BUILD=0`。
- 用例数变化：基线 392 例基础上本轮新增 3 个测试，合计 **395 例**：`TC-IO-025-MWLIST`（导出修复）、`TC-VIEW-010`（视图纹理 UAF 修复）、`TC-TBL-001-PIPEPOS`（管道表回车光标修复）。
- **第 180 轮用例与构建变化（在 395 例之上再增 8 例至 403 例）**：新增 `TC-THEME-001`（6 内置主题）、`TC-THEME-002`（Typora CSS 颜色子集）、`TC-THEME-003`（官方 6 CSS 文件层叠实测，外部目录可选启用）、`TC-CMD-001-TYPORA`（Typora 快捷键端到端）、`TC-CMD-005-TYPORA`（默认键位全表核对零冲突）、`TC-IO-026-IMG`（DOCX 图片内嵌）、`TC-IO-027-IMG`（ODT 图片打包）、`TC-IO-028-IMG`（EPUB 图片内嵌）。第 180 轮 MSVC Release 全部目标（`yamd` 与测试/基准/导出工具）重新构建 **`/W4 /WX` 0 告警**（`out/r180/all-targets-build.log`），功能全量（`YAMD_TEST_TIMING=0`）**403 例 / 35,108 检查 / 0 失败**（`out/r180/full-after-img.log`），计时开启全量 **403 例 / 35,136 检查 / 0 失败、78.93s**（`out/r180/release-timed-full.log`）。上表中第 179 轮的 Debug、ASan+UBSan 与覆盖率 395 例行是**第 179 轮二进制结果，第 180 轮新增代码未重跑这三项构建配置**（如实区分，不冒充已在新代码上重测）；预算阈值与计时断言未做任何改动，`NFR-MAINT-004` 仍如实记未达标。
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

注：测试包内 NSIS 压缩的是不含全部安装目录附加资源的基础 staging（`yamd.exe`、`vcruntime140.dll`、`README.md`、`third_party/THIRD_PARTY.md` 复制为 `THIRD_PARTY.md`），与正式发布 CI 产物的最终安装包字节数会有少量差异（量级都在 ~2MB，距离 12MB 余量很大）。自 2026-12-31 起 staging 与安装包另附 `LICENSE`（MIT），体积只增加约 1.1KB，上述体积与结论不变。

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

## 10. AC-M11-2 与 S1 追溯核对明细（第 185 轮建链、第 186 轮闭环）

- **脚本与解析修正**（`tools/verify/m11_traceability.py`）：
  - 旧正则 `TC-[A-Z0-9-]+` 漏掉 `TC-FILE-011c`、`TC-FILE-010b` 等小写后缀用例；现改为 `[A-Za-z0-9-]+`。静态解析得到 **412 个唯一注册 TC ID**，与二进制 `yamd_tests.exe --list` 的 **412 个 ID 完全一致**（无遗漏无多出）。正常全量运行执行 **411 例**：唯一不执行的是 `TC-INFRA-001-SELFTEST`（`test_framework.c` 有意保留的失败自测探针，仅被框架自身测试精确按名触发）。
  - 旧花括号匹配把字符串/字符字面量里的 `{` 当代码括号，导致 `case_auto_pair` 等含 `'{'` 的测试函数体被截断为提取失败；现跳过字符串/字符字面量与行/块注释，**412/412 注册用例函数体全部提取成功**。
  - `parse_run_log` 改为按真实输出格式（`  TC-ID L<级> 描述` 进入新用例、`-> FAILED` / `FAIL ` 记失败、校验汇总行 `0 failed`）核对。旧稿“●+◐ 全优先级 145 项”系漏算 P2 `◐` 3 项的笔误，真实 S1 `●`/`◐` 合计 **146 项**（P0 ●95/◐16、P1 ●19/◐13、P2 ◐3）。
- **显式引用原则与追溯表交付物**：只把**显式标注了该 FR 编号**（测试函数体注释 `/* FR-... */` 或注册描述）且对应 TC 在全量日志中通过的项计为覆盖；关键词相似度候选绝不计入覆盖证据。4 组只读审计 agent 逐函数核对了 146 项 S1 的候选 TC 断言，主会话对映射做了 TC 存在性校验、函数断言计数检查与抽样正文核对后统一写入注释，未盲信未核对的编号。仓库内生成文档：**[`docs/verification/fr-tc-traceability.md`](fr-tc-traceability.md)**（含逐项 TC ID、全量通过状态、部分覆盖子项差异与无覆盖缺口原因，可用下方命令重生成）：
  - `python tools/verify/m11_traceability.py --run-log out/m11/r185-release-timed.log --out out/m11/traceability-r185.json --md docs/verification/fr-tc-traceability.md`
   - 第 186 轮最终重生成命令：`python tools/verify/m11_traceability.py --run-log out/m11/r186-release-timed.log --out out/m11/trace-r186-final.json --md docs/verification/fr-tc-traceability.md`
- **第 185 轮实测结果**（运行日志 411 例 / 35,251 断言 / 0 失败，167 个注册用例含显式 FR 标注）：
  - **P0 门槛口径**（`priority=P0` 且 `●`/`◐`）：**99 / 111** 项有显式关联 TC，且这 99 项的所有关联 TC 均在全量日志中通过（`explicit_failed_tests=0`、`explicit_missing_from_log=0`）。未显式覆盖的 **12 项 P0**：`FR-WYS-016`、`FR-WYS-018`、`FR-WYS-022`、`FR-MD-004`、`FR-TBL-008`、`FR-MATH-002`、`FR-MATH-003`、`FR-DIA-001`、`FR-FIND-004`、`FR-CLIP-001`、`FR-CLIP-003`、`FR-SYS-002`（具体缺口原因见追溯表 `GAP_NOTES` 列，其中 `FR-WYS-022` 的复制代码按钮已有测试但选区/整块自动缩进未实现，按宁缺毋滥不标整项）。
  - **S1 全量口径**（所有 `●`/`◐`）：**119 / 146** 项显式关联且全量通过；未显式覆盖 **27 项**（上述 12 项 P0 加 15 项 P1/P2 缺口：`FR-WYS-006`、`FR-TBL-007`、`FR-IMG-004`、`FR-DIA-004`、`FR-DIA-007`、`FR-FILE-008`、`FR-FILE-009`、`FR-FILE-018`、`FR-CLIP-002`、`FR-IO-009`、`FR-UI-007`、`FR-UI-009`、`FR-SYS-001`、`FR-SYS-004`、`FR-SYS-006`）。
  - 关联 TC 通过只证明**已测试子行为通过**；审计确认的部分子项差异（如全局搜索正则未实现、裸链接关闭开关未单独断言等）已逐条写入追溯表说明列，不将显式关联夸大为“子功能 100% 实现”。
- **结论**：追溯表与显式引用证据链已建立（旧稿“85 项零显式引用、无追溯表”已消除），但因 12/111 个 P0 门槛项及 27/146 个 S1 项仍无显式通过用例覆盖（多源于功能未实现），AC-M11-2 **仍未达成**。
- **第 186 轮闭环结论**：上述 12 项 P0 与 15 项其余 S1 缺口已全部以真实实现和显式测试补齐（另含原无显式 TC 的 `FR-IMG-004`、`FR-FILE-009`、`FR-UI-007`、`FR-SYS-001`、`FR-SYS-004`），最终 P0 **111/111**、S1 **146/146** 显式通过且无候选缺失（`GAP_NOTES` 已清空，`COVERAGE_NOTES` 如实保留子项边界）。AC-M11-2 **达成**。

## 11. AC-M11-3（S3、S4、S5）逐项核对明细

- **S3（≥50 真实用户对照文档，排版正确且保存逐字节一致）**：**未达标**。
  - 已有证据：字节级无修改往返由 `TC-FILE-002`（UTF-8 无 BOM / 有 BOM / UTF-16 等三种编码 × CRLF/LF/CR 换行）与 `TC-FILE-026` 等实测通过；解析/渲染正确性由 CommonMark/GFM/Typora 扩展规范 JSON 套件与全量测试支撑。
  - 缺口：仓库 `tests/data` 没有 ≥50 个经许可确认、覆盖公式/图表/表格/代码/中文的真实用户 Markdown 语料，也没有对照 Typora 逐篇人工评审记录。未拿合成测试文件冒充真实用户文档。
- **S4（Typora 6 个官方主题可导入使用，Typora 默认快捷键默认可用）**：**局部达标（颜色主题导入与默认快捷键核心项通过；几何排版复刻和 `night` 的 `@import` 子文件属已登记兼容差异）**。
  - 主题：① 内置 6 主题 `github`/`newsprint`/`night`/`pixyll`/`whitey`/`gothic` 已补齐并可在 Preferences → Appearance 选择、切换亮暗时加载、叠加用户 CSS。② 官方 6 个主题 CSS 的颜色声明均可经 `yamd_theme_apply_file` / `yamd_theme_load_cascade` 导入（正文/背景、标题、链接、引用条、代码、表格边框、分割线、选区等颜色令牌）；`service/theme.h` 头注释已更正为真实的文档颜色令牌映射范围。按设计不导入字号/字体/行高/边距等几何排版规则，`@import` 与 `@media` 块跳过。下方给出 S4 交付物“主题导入的兼容性报告”。
  - 快捷键：对照 `docs/03-interaction-layout.md` §3.8.1 表补齐默认键位（`k_defaults` 在原有基础上按非 Apple/Apple 分支新增 18 个主键绑定，`k_aliases` 新增 Copy/Paste 别名，每命令最多 1 主键 + 1 别名，用户改绑后别名自动失效）。新增命令枚举追加在尾部不动旧编号（`UNDERLINE`、`QUOTE`、`MATH_BLOCK`、有序/无序列表、缩进/反缩进、标题升/降级、`CLEAR_FORMAT`、选行/选词/删词/选样式范围、跳到选区、缩放重置/放大/缩小），`yamd_cmd_modifies` 区分修改类与非修改类（只读保护正确），中文翻译已同步 `i18n_zh.inc`。
    - 实测：`TC-CMD-001-TYPORA`（真实窗口加速键选择 + `yamd_app_command` 执行，108 项断言覆盖下划线、引用、数学块、有序/无序列表与第二项缩进/反缩进、标题升降级、清除格式、选词/删词/选样式范围/跳到选区/缩放及只读文档保护）通过；`TC-CMD-005-TYPORA`（68 组 `03` §3.8.1 键位核对、默认绑定 `conflict_count == 0`、原生路径与窗口别名检查）通过。
    - 差异如实登记（`docs/03` §3.8.3 按 `FR-CMD-001`“差异见 03 的 3.8 节”条款记录）：
      - `F11` 全屏：CUI 1.5.0 无无边框全屏 API，保持不绑定，作为正式差异登记（非漏绑）。
      - 原生路径处理：`Ctrl+W`（关标签）、`Ctrl+Tab`/`Ctrl+Shift+Tab`（切标签）由 CUI 标签栏原生处理；Enter/Shift+Enter/Tab/Shift+Tab 由编辑视图原生处理（无修饰普通键不走加速键）；`Ctrl+Home`/`Ctrl+End` 在 `app.c` 原生处理；列表第二项 `Ctrl+]`/`Ctrl+[`（及 Tab）缩进遵循首项无父项不缩进的既有契约。
      - `Ctrl+Shift+C` / `Ctrl+Shift+V`：登记为 `YAMD_CMD_COPY`/`YAMD_CMD_PASTE` 别名（与既有复制为 Markdown/粘贴纯文本的菜单分工以当前实现为准，已在 `03` §3.8.3 写明；`Ctrl+\` 绑定 `YAMD_CMD_CLEAR_FORMAT`，`TC-CMD-004` 自定义冲突测试键相应调整为 `Ctrl+Alt+\`）。

**Typora 官方 6 主题 CSS 导入兼容性报告（第 180 轮实测，S4 交付物）**

实测方法：下载 Typora 官方 `typora/typora-default-themes` 仓库 `themes/` 下 6 个原始 CSS（因仓库根无开源 LICENSE 文件，样本仅置于被 `.gitignore` 忽略的 `out/typora-themes/` 做实测，不整文件拷入 `tests/`）。测试 `TC-THEME-003` 设置 `YAMD_TYPORA_THEMES_DIR` 后调用正式接口 `yamd_theme_load_cascade(&t, dir, name)`（与 `yamd_theme_apply_file` 声明计数逐项相等断言 `n == nf`）从各内置色板基线叠加导入，实测 6/6 返回声明数 ≥5、所有令牌 alpha=255、正文/背景对比度全部 ≥4.5（`out/r180/official-css-measure.log`，3 例 / 242 检查 / 0 失败）。官方 CSS 仓库未附带 LICENSE 文件，报告只引用颜色和统计数值，不整文件分发其源码。

| 官方 CSS | 文件大小 (B) | `@import` / `@media` / `var()` / `!important` 出现次数 | 应用的颜色声明数 `decls` | 实测正文对比度 | 实测关键令牌色值（BG / TEXT / LINK / CODE_BG / QBAR） | 导入后视觉一致性说明 |
|---|---:|---|---:|---:|---|---|
| `github.css` | 31,917 | 0 / 0 / 0 / 0 | 9 | 12.63:1 | BG `#ffffff` / TEXT `#333333` / LINK `#4183c4` / CODE_BG `#f8f8f8` / QBAR `#555555` | 正文白底深灰字、代码底与链接蓝均生效（标题色 `HEAD #777777`）；字号/行距/最大栏宽/边框下划线等几何与非颜色属性不导入 |
| `newsprint.css` | 24,916 | 0 / 0 / 7 / 0 | 7 | 17.02:1 | BG `#f3f2ee` / TEXT `#1f0909` / LINK `#065588` / CODE_BG `#dadada` / QBAR `#bababa` | 米色纸面背景、酒红正文、深蓝链接、灰色代码底均与官方一致；衬线字体与字号排版属几何属性未导入 |
| `night.css` | 26,749 | **3** / 0 / 0 / 3 | 17 | 6.09:1 | BG `#363b40` / TEXT `#b8bfc6` / LINK `#ffffff` / CODE_BG `#333333` / SEL `#4a89dc` | 背景/文字/选区蓝色等生效；**3 个 `@import` 子文件被跳过**（`mermaid.dark.css`、`codeblock.dark.css`、`sourcemode.dark.css`），因此代码语法高亮细色（关键字/字符串/注释）未随 `night.css` 自动带入，停留在基底色板 |
| `pixyll.css` | 13,725 | 0 / **2** / 0 / 0 | 5 | 12.63:1 | BG `#ffffff` / TEXT `#333333` / LINK `#463f5c` | 白底与紫灰链接色生效；部分颜色规则位于 `@media` 内（2 处 `@media` 块整体跳过）或复杂选择器中故命中声明最少（5 条），正文粗体字号与页面留白不复刻 |
| `whitey.css` | 18,998 | 0 / 0 / 0 / **10** | 7 | 12.53:1 | BG `#fefefe` / TEXT `#333333` | `!important` 声明已支持；白底、正文字色、标题/引用颜色生效；字体/字号/间距不导入 |
| `gothic.css` | 19,957 | 0 / 0 / 0 / 0 | 6 | 4.90:1 | BG `#fcfcfc` / TEXT `#6f6f6f` / HEAD `#111111` / LINK `#990000` / QBAR `#999999` | 浅灰白底、灰正文、暗红链接、黑色标题与灰引用条均匹配官方签名色；正文对比度 4.90 刚好高于 4.5 门槛；几何排版不导入 |

- 导入器实际能力边界（以源码与测试为准）：支持 `!important`、`var()`（CSS 变量解析在支持范围内）、`rgba()` 透明度、`background`/`background-color`、`color`、`border-*-color` 等颜色属性；选择器覆盖 `body`/`#write`/`markdown-body`、`h1`–`h6`、`a`、`blockquote`、`code`/`tt`、`.md-fences` 代码块背景、`.cm-*` 语法类、`th`/`td`/`table`、`hr`、`::selection`。**不支持**：字号/字体/行高/页边距/最大宽度/圆角等几何与字体属性（`theme.h` 契约只存颜色令牌），`@import` 外部/子文件展开（`night` 代码语法色需用户把 `night/codeblock.dark.css` 内容拼接进自定义 CSS 才能一并导入），`@media` 条件块展开。`yamd_theme_apply_css` 会保留带 alpha 的颜色（如 `rgba(...,0.5)`，受 `suite_code` 既有用例锁定）。
  - 快捷键核对更新（更正本行旧表述）：旧 `TC-CMD-005` 确只断言 `bound >= 36` 与部分键位；第 180 轮已新增 `TC-CMD-005-TYPORA`（68 组 `03` §3.8.1 键位全表核对、默认冲突数 `conflict_count == 0`）与 `TC-CMD-001-TYPORA`（真实窗口加速键 + `yamd_app_command` 执行断言），第 185 轮计时全量中二者均通过。故 S4 快捷键按“`03` §3.8.1 默认可用”口径达标，`F11` 全屏未绑定作为正式差异登记在 `03` §3.8.3（依 `FR-CMD-001` 差异条款），不冒充与 Typora 逐键 100% 一致。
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
| MEM-001 | 空文档：中位≤25MB、上限≤30MB（私有工作集） | 第 187 轮 5×60s `Working Set - Private`（`m11_mem_nfr.py`）：软件渲染中位 **6.60 MiB** / 上限 **6.62 MiB**（WS 17.09 MiB，达标）；默认 OpenGL（本机 AMD 独显驱动 `atio6axx.dll`）PWS 中位 94.95 MiB / 上限 95.98 MiB（WS 124.79 MiB，未达标）。注：早期轮次该列写的是私有字节 PagefileUsage（157.70MB），非 PWS | 软件渲染 **通过**；默认 OpenGL（非 REF-A 独显）未达标 |
| MEM-002 | 打开 D-S ≤35MB | 第 187 轮 5×60s PWS：软件渲染中位 **6.79 MiB** / 最大 6.81 MiB（WS 17.37 MiB，达标）；默认 OpenGL PWS 中位 94.10 MiB（WS 123.98 MiB，未达标） | 软件渲染 **通过**；默认 OpenGL 未达标 |
| MEM-003 | 打开 D-M ≤60MB | 第 187 轮 5×60s PWS：软件渲染中位 **20.86 MiB** / 最大 20.88 MiB（WS 31.44 MiB，亦达标）；默认 OpenGL PWS 中位 109.09 MiB（WS 138.97 MiB，未达标） | 软件渲染 **通过**；默认 OpenGL 未达标 |
| MEM-004 | 打开 D-L ≤文件大小 15 倍且 ≤200MB | 第 187 轮 5×60s PWS：软件渲染中位 **145.10 MiB**（=152.19 MB 十进制，≤15×D-L 文件 157.29 MB 与 ≤150 MiB，亦 ≤200MB）达标；WS 中位 155.67 MiB（WS 口径略超 150 MiB）。默认 OpenGL PWS 中位 233.42 MiB（WS 263.30 MiB，未达标） | 软件渲染 **PWS 通过**（WS 略超）；默认 OpenGL 未达标 |
| MEM-005 | 同时打开 10 个 D-M 标签页 ≤300MB | 未做 10 标签 D-M 内存预算测量 | 未测 |
| MEM-006 | 图片缓存默认预算 128MB（可配 32MB–1GB），超出 LRU 淘汰 | `TC-IMG-005` 图片缓存落地测试通过，但未检索到预算 LRU 淘汰与 128MB 阈值断言 | 部分实测 |
| MEM-007 | D-L 每秒 10 键编辑 1h，内存增长≤10% | 300s `wys_fuzz` 代理（非 D-L 固定文档、速率不同）：WS +0.98%、私有 +9.29%（绝对 +0.086MB） | 部分实测（非 1h） |
| MEM-008 | 24h 脚本操作相对第 1h 末增长≤5% 且末 4h 无上升 | 仅 300s 代理 | 未测（非 24h） |
| MEM-009 | 关闭文档后相关内存释放比例 ≥95% | 无释放比例测量断言 | 未测 |
| MEM-010 | 全量测试在 ASan 与 Valgrind 下确定泄漏为 0 | ASan 下全量 395 例 0 内存错误报告；LSan 关闭（`detect_leaks=0`），Windows 无 Valgrind，泄漏未测 | 部分实测 |
| MEM-011 | 24h 后文件句柄、线程数、图形对象数相对第 1h 末无增长 | 仅 300s 代理：句柄 46→46、线程稳定 1；图形对象数与 24h 未测 | 部分实测（非 24h） |
| SIZE-001 | 可执行文件（发布版）≤2.5MB | 0.3.11 Release `yamd.exe` **4,457,984 B**（≈4.25 MiB；较第 186 轮 5,310,976 B 减少 852,992 B / -16.06%，仍 >2.5MB） | **未达标** |
| SIZE-002 | 默认安装包（含三套内置字体与中英文界面）≤12MB | `yamd.nsi` 仅打包 `yamd.exe`（内嵌资源）+ `vcruntime140.dll` + README/THIRD_PARTY/LICENSE 共 5 项（LICENSE 于 2026-12-31 补入）；隔离安装包 A 2,125,104 B、B 2,127,099 B，结构与默认安装一致 | 通过（本机 NSIS 构建结构） |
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
| STAB-014 | CUI 固定到经全量测试的发行版 | 第 189 轮升级至 vendored CUI 1.6.0（提交 `29d34e4`）：`yamd.exe --version` = `CUI 1.6.0` 与 vendored `CUI_VERSION_STRING "1.6.0"` 一致，基于该固定版本全量测试通过 | 通过 |
| STAB-015 | 每个第三方组件登记来源/版本/许可证/用途，清单 100% | `third_party/THIRD_PARTY.md` 覆盖全部 9 个顶层组件目录；第 189 轮已将 `cui` 版本列补为 `1.6.0（上游提交 29d34e4）` 并更新本地补丁说明，resvg 子依赖许可证见各自 vendor 目录 | 通过（9/9 目录已登记且版本齐全） |

### 兼容性、安全、维护性（NFR-COMPAT / SEC / MAINT）

| 编号 | 门槛摘要 | 本轮实测与口径 | 状态 |
|---|---|---|---|
| COMPAT-001 | 操作系统：Win10 1809+、macOS 12+、Ubuntu 20.04+ | 本机 Windows 11 Build 26300 通过全量测试；Win10 1809 具体版本、macOS、Ubuntu 未在本机测试 | 部分实测 |
| COMPAT-002 | 处理器：x86-64 与 ARM64 | 仅 x86-64（Ryzen 7 6800H）实测，ARM64 未测 | 部分实测 |
| COMPAT-003 | 高分屏 100%–400% 缩放清晰、跨缩放显示器尺寸正确 | `TC-SHELL-021`（100%/150% DPI）等测试通过；200%–400% 与跨屏实机未测 | 部分实测 |
| COMPAT-004 | 分辨率 1280×720–3840×2160、最小 800×600 不重叠不截断 | `TC-SHELL-018`（1920×1080）等布局测试通过；1280×720、3840×2160、800×600 最小窗口边界未逐一专门复测 | 部分实测 |
| COMPAT-005 | 微软拼音+第三方拼音等真实输入法中日韩连续输入/删改/候选窗跟随 | 测试替身模拟文本提交用例通过，未用真实微软拼音/第三方 IME 在多个 OS 上做人工输入测试 | 未测（真实输入法） |
| COMPAT-006 | 任意 UTF-8 打开保存；中日韩与表情正常显示 | UTF-8 编码用例与 emoji/多文种测试在全量通过（含本轮 `👍🏽` 编辑测试） | 通过（测试覆盖范围） |
| COMPAT-007 | 从右到左文字显示不乱序（编辑不在 1.0 承诺） | 新增 `TC-COMPAT-007`（`tests/suite_layout.c`）实测：纯阿语与阿/英/数字混排经排版后 UTF-8 字节与码点序列逐字节一致无乱码、run 拼接保持逻辑序且 `x` 单调非降。但代码确认布局内核**未实现 UAX#9 双向视觉重排与阿语 GSUB 上下文 shaping**，run 按逻辑序从左往右摆放（测试已如实锁定该边界），因此“视觉 RTL 不乱序”未达到 | 部分实测（UTF-8/逻辑序完整；视觉 RTL 显示重排未实现） |
| COMPAT-008 | 文件编码：UTF-8 BOM/无 BOM、GB18030、Big5、Shift_JIS 等 | `suite_file` 编码测试含 `gb18030.txt`、`shift_jis.txt` 及 `YAMD_ENC_BIG5`/`GB18030` 编码断言并通过；`Big5` 往返样本较少，配置扩展编码未全面实机测 | 部分实测 |
| COMPAT-009 | 换行符 LF、CRLF、CR 保存保持原样 | `TC-TXT-014-EOL`、`TC-FILE-002`（CRLF/LF/CR）通过 | 通过 |
| COMPAT-010 | 美式、中文、德文、日文键盘布局快捷键可用 | `TC-CMD-004/005` 基于默认 VK 映射测试通过；德文/日文实体键盘布局未实机切换逐一按键 | 部分实测 |
| SEC-001 | 默认不发起网络请求、不含遥测、远程图片逐项开启 | 远程图片默认关闭与配置开关（`TC-CFG-002`）通过；未做全网卡流量抓包验证零默认网络请求与零遥测 | 部分实测 |
| SEC-002 | 预览文档不执行脚本/加载本地可执行内容，HTML 块只显示 | `TC-IO-002`（脚本不进输出、危险协议置 `#`）等通过；HTML 块预览不执行测试在全量通过 | 通过（自动化覆盖） |
| SEC-003 | 外部程序调用须用户明确配置，首次执行前显示完整命令行 | `TC-IO-012`（外部命令导出首次确认）、`TC-IMG-104`（上传首次显示完整命令行确认）通过 | 通过 |
| SEC-004 | 导出对动态内容转义防止变成可执行页面 | `TC-IO-002`（HTML 转义）等导出安全用例通过 | 通过（测试覆盖格式） |
| SEC-005 | 崩溃报告与日志不含文档内容（只有操作类型/耗时/错误码） | 新增 `TC-SEC-005` 先红后绿：修复前 `app.c` 链接日志把完整 URL 写入日志且 `yamd_ui_open_url` 返回值判断反写（`== 0` 判成功，成功反而报 Could not open link），红日志 `link:` 断言失败；修复后日志只写 `link: opened external url`、返回逻辑改为 `!= 0` 成功提示 `Opened link`，正文与 URL canary 均不在运行日志/崩溃备注中。OS 级 MiniDump 崩溃转储仍未实现（见 STAB-007） | 通过（运行日志/崩溃备注代码路径口径） |
| SEC-006 | 不修改文档权限位；恢复快照与备份仅当前用户可读 | 新增 `TC-SEC-006` 先红后绿：原 `write_atomic` 临时文件替换后继承目录默认 DACL/umask 权限，冲突备份与快照在共享目录下可被 Everyone 读（红日志 3 处 Everyone ACL 断言失败）。新增 `yamd_path_copy_permissions`（POSIX 保留 `st_mode & 07777`、Windows 复制 DACL 并保留 `SE_DACL_PROTECTED`）与 `yamd_path_restrict_user_only`（POSIX `0600`、Windows 仅当前用户 SID 的受保护 DACL）；普通保存恢复目标原权限、备份与恢复快照强制仅本人可读。Windows 全量通过；POSIX `0640/0600/0755` 断言由本轮三平台 CI 复核 | 通过（自动化测试覆盖，POSIX 由 CI 复核） |
| MAINT-001 | 核心 6 类行覆盖≥90%、分支覆盖≥80% | 六组并集行 **88.40%** / 分支 **67.63%**（分组明细见 §2，全目录口径亦未过） | **未达标** |
| MAINT-002 | 界面层行覆盖 ≥70% | `src/shell` 行覆盖率 **87.04%**（12,684/14,572） | 通过 |
| MAINT-003 | 核心模块变异分数 ≥70% | 抽样 9 个变异 9/9 捕获（抽样内 100%），未跑全量变异套件 | 部分实测 |
| MAINT-004 | 单元测试与规范测试全量运行时间 ≤30s | 第 185 轮 Release 计时全量 **411 例 / 35,251 检查 / 0 失败**、墙钟约 **104s**（Tee 管道）；第 180 轮为 78.93s（403 例） | **未达标** |
| MAINT-005 | 一次完整提交的三平台 CI 总时间 ≤15 分钟 | 未跑三平台 CI（本地单平台测量） | 未测 |
| MAINT-006 | 三平台编译器严格警告选项下警告数为 0 | 本机 MSVC Release `/W4 /WX` 与 Debug 构建 0 告警；clang-cl ASan/覆盖率构建关闭了 `YAMD_WERROR` 未计入；其他平台编译器未测 | 部分实测 |
| MAINT-007 | 静态分析高严重度问题数为 0 | 第 185 轮用 clang-cl `--analyze`（core/unix/security checker）扫描 `compile_commands.json` 中全部 **96 个 `src/` 翻译单元**（不含 third_party），`tool_errors=0`：高严重度由首轮 **81 → 0**（脚本 `tools/verify/m11_static_analyze.py`，最终报告 `out/m11/static-analyze-final.json`）。口径公开在脚本内：空指针解引用/算术、数组越界 `security.ArrayBound`、未初始化值、无界 `strcpy/strcat/sprintf`、double free/UAF 等为 high；带真实容量参数的 C99 `memcpy/memset/memmove/snprintf/fprintf/strncat` 等 `DeprecatedOrUnsafeBufferHandling` 属可移植性提示归 low（1820 条），3 处潜在泄漏（`unix.Malloc` leak）与 1 处浮点循环变量（`FloatLoopCounter`）为 medium（共 4 条未清零中危，不混入高危计数） | 通过（`src/` 高严重度 0） |
| MAINT-008 | 每个修复的缺陷都带有先失败后通过的测试 | 第 185 轮：① SEC-005/006 修复有 Release 先红（4 处断言失败）后绿日志 `out/m11/sec-tdd-red.log`/`sec-tdd-green.log`；② 静态分析确认的 4 处真实缺陷（MediaWiki `text=NULL,len>0` 越界读字面量、DOCX 五重样式写溢出 `open[8]/close[8]` 1 字节、公式 `pmatrix` 环境名 `math_strndup` OOM 后 NULL 写 `matrix->rows`、`yamd_edit_table_resize_col` 传 `col=INT_MAX` 有符号溢出越界读 `dashes`）在 ASan+UBSan 构建临时还原修复下全部触发真实消毒器报告（`global-buffer-overflow`/`stack-buffer-overflow`/UBSan 两处，`out/m11/sa-tdd-red.log`），恢复修复后全绿（`out/m11/sa-tdd-green.log`）；③ 新增 `TC-MATH-OOM-SWEEP` 在 CI `sanitizer` 的 LSan 下又抓出第 5 处真实泄漏：`split_matrix_rows` 包装数组 `rs`/`re` 分配失败时漏释放 `starts`/`ends`（6 块共 80 字节），修复后 CI `sanitizer` 转绿。新增测试 `TC-IO-MW-NULL`、`TC-IO-DOCX-STYLE5`、`TC-MATH-OOM-SWEEP`、`TC-TBL-RESIZE-INTMAX`。其余 SA 项属跨 TU 不变量误报的防御性 guard，已如实区分未伪称缺陷红测。 | 通过（可复现缺陷修复范围；纯防御收敛项单列） |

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
| `tools/verify/m11_traceability.py` | `02` P0/S1 门槛与测试用例显式 FR 引用核对、解析全量运行日志并生成 Markdown 追溯表 | `python tools/verify/m11_traceability.py --run-log out/m11/r185-release-timed.log --out out/m11/traceability-r185.json --md docs/verification/fr-tc-traceability.md` |
| `tools/verify/m11_static_analyze.py` | clang-cl `--analyze` 扫描 `src/`（排除 third_party）并输出分级 JSON | VsDevShell 下：`python tools/verify/m11_static_analyze.py --build-dir build-analyze --out out/m11/static-analyze-final.json --jobs 12` |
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

## 15. 第 185 轮复测（2026-12-25）

- **范围**：FR↔TC 显式追溯表与 S4/AC-M11-2 复评、`NFR-SEC-005`/`NFR-SEC-006` 补测与修复、`NFR-COMPAT-007` 真实排版边界测试、`NFR-MAINT-007` 静态分析高严重度清零与真实缺陷回归测试。未升版本号（保持 `0.3.10`），未发新 Release，未做 24h/72h ASan 浸泡、内存/体积红线优化、覆盖率提升或真实 IME 人工测试。
- **用例与构建**：MSVC Release 全目标 `/W4 /WX` 构建 0 告警（`out/m11/r185-all-build.log`）；注册 TC ID **412** 个（二进制 `--list` 与静态解析一致），正常全量执行 **411 例 / 35,251 断言 / 0 失败**（计时断言开启，`out/m11/r185-release-timed.log`；另有 1 例 `TC-INFRA-001-SELFTEST` 为故意失败的框架自测探针按设计不跑）。第 179 轮起未改任何性能预算阈值或删除计时断言。本地 `clang-cl` ASan+UBSan 全量（`build-san2`，`YAMD_TEST_TIMING=0`）**411 例 / 35,223 检查 / 0 失败**（`out/m11/r185-asan-full.log`；注：Windows 下 `TC-CODE-017` 的 `yamd_doc_view` 大栈局部对象在默认 1MB 栈保留的 ASan 插桩帧下会于 `_alloca_probe` 爆栈，属本地栈上限问题，用 `link /EDITBIN /STACK:16777216` 提高测试 exe 栈保留后单例与全量均全绿，Linux CI sanitizer 默认 8MB 栈不受此限）。
- **SEC-005/006 顺带修复的真实产品 bug**：
  1. `src/shell/app.c` 外链打开返回值判断写反（`yamd_ui_open_url` 返回 1 表示成功，代码原判 `== 0`），导致成功打开链接却提示失败；同时链接日志直接记录完整 URL。已改为 `!= 0` 判成功并将日志改为 `link: opened external url`。
  2. 原子保存用临时文件替换目标后未恢复原文件 DACL/`st_mode`，冲突备份与恢复快照在共享目录下继承 Everyone 可读权限。已新增 `yamd_path_copy_permissions` 与 `yamd_path_restrict_user_only` 修复。
- **静态分析确认并修复的真实 bug（其余为防御收敛）**：
  1. `import_mediawiki.c`：调用方传 `text == NULL` 且 `len > 0` 时以 1 字节字面量 `""` 充当输入按 `len` 扫描越界（ASan 证实 `global-buffer-overflow`）。
  2. `import_docx.c`：行内样式 5 重叠加时 `open[8]/close[8]` 需 9 字节含 NUL，原 `strcat` 溢出 1 字节（ASan 证实 `stack-buffer-overflow`）；扩至 16 字节并换用有界 `dx_str_append`。
  3. `math.c`：`parse_matrix` 非 `matrix` 环境名 `math_strndup` OOM 返回 NULL 后把 `matrix` 置 NULL 仍无条件写 `matrix->rows/cols`（新增分配失败钩子 `yamd_math_test_fail_alloc_after` 扫描每个分配点，UBSan 证实 NULL 成员写）。
  4. `table.c`：`yamd_edit_table_resize_col` 传 `col = INT_MAX` 时 `col + 1` 有符号溢出使越界检查失效并越界读 `dashes[col]`（UBSan 证实）。另有多处防御性 NULL guard（如 `file.c` `build_payload` 的 `out`/`out_len` 判空等）一并加固。
  5. `math.c` `split_matrix_rows`：末尾包装数组 `rs`/`re` 用 `math_alloc` 分配失败时把 `*row_starts`/`*row_ends` 写成 NULL，调用方无法释放里面的 `starts`/`ends` 堆块。被 CI Linux LeakSanitizer 在 `TC-MATH-OOM-SWEEP` 下抓出（80 B / 6 次分配），改为盒子分配不全时直接释放全部缓冲并清空输出，修复后 CI `sanitizer` 通过。
- **代码提交与 CI 证据**：代码修复分三次提交推送至 `main`：`f7e3b36`（首次代码/测试/追溯表，CI run `51770236954` 中 linux-clang 因 `spell.c` 固定数组多余判空报 `-Werror,-Wpointer-bool-conversion` 失败，Windows MSVC、Linux GCC 含 SEC-006 POSIX 权限断言与性能门禁已过）、`38b90ea`（移除该数组判空，CI run `51771210967` 6/7 通过，含 `sanitizer` 报上述 LSan 泄漏、`macos-clang` 通过）、`89a060d`（修复矩阵行指针包装泄漏；CI run [`51772198898`](https://github.com/lichuhui/YaMD/actions/runs/51772198898) 最终结果 **7/7 success**——其中 `macos-clang` 首次因平台 15 分钟未分配 runner 被自动取消（`runner_name` 为空无 step），通过 GitHub `rerun-failed-jobs` 仅重跑该项拿到 runner 后 `success`，未改动代码或测试阈值）。
- **第 185 轮结束时的未达标项（历史快照，后续变化见 §16）**：AC-M11-1（内存/体积/部分性能代理/覆盖率/全量时长等）、AC-M11-2（P0 显式通过 99/111、S1 119/146，12 项 P0 与 27 项 S1 无显式覆盖）、AC-M11-3（S3 缺 50 篇许可真实语料与 Typora 对照评审）、S4 的 CSS 几何排版/`@import` 复刻（已登记差异）、`NFR-COMPAT-007` 视觉 UAX#9 RTL 重排与阿语 shaping（仅验证编码与逻辑序完整）、`AC-M4-3`（真实输入法人工测试）、`AC-M4-5`（24h ASan 浸泡）保持未达标/未勾。

## 16. 第 186 轮攻坚（2026-12-27）：S1 显式用例 146/146、RTL 视觉重排与测试时长

- **范围与纪律**：本轮针对上一轮未达标/未勾项中能真实编码、自动化测试与 CI 验收的部分集中攻坚。未升版本号（保持 `0.3.10`），未发布新 Release，未删计时断言，未调性能/内存/覆盖率预算阈值，未把人工/许可/超长时浸泡项伪报通过。
- **AC-M11-2 闭环（P0 111/111、S1 146/146）**：在上一轮 99/111、119/146 基础上，补齐 25 个 S1 缺口功能并全部附带显式 `/* FR-... */` 断言用例：
  - **编辑/排版/视图**：无选区整行复制剪切、状态栏词/字/阅读时间与尾随 0.4s 空闲防抖（消除 10MB 文档输入期全量扫描的 p99 尖刺，测试 `TC-WYS-018` 22/22 过）、选区悬浮工具栏（`selection_toolbar` 配置，CUI overlay 按钮+真实鼠标点击加粗验证）、网络图片默认关闭与按文档三态覆盖（`doc->remote_images_mode` + 菜单 `Document remote images`）、Emoji 前缀补全弹窗与键盘交互、全屏（无边框 `WS_POPUP`）与窗口置顶（`HWND_TOPMOST`）。
  - **剪贴板与表格/代码**：多格式剪贴板（纯文本/CF_HTML/RTF）、4 种“复制为…”命令、粘贴 HTML 优先转 Markdown 与纯文本粘贴 `Ctrl+Shift+V` 分离、HTML 表格转 GFM 表格、表格选行 `Ctrl+L`/选单元格 `Ctrl+E`、代码块自动缩进。
  - **解析/数学/图表/导出**：`inline_math`/`math_paren` 选项与导出独立开关、软换行/连续空格保留选项、`\cancel`/`\bcancel`/`\bbox`/`\binom`/`\overline`/`\underline` 绘制、flowchart.js 语法及类图/状态图/甘特图/饼图/ER 图解析绘制、图表另存 SVG/PNG/JPG、PDF 与 HTML 强制分页（`page-break`/`break-*`）。
  - **文件/配置/日志/系统**：跨保存本地版本快照库（`version_history.c`，`versions/<hash>/` 保留最新 20 份）、最近文件持久化与 Windows 跳转列表 `SHAddToRecentDocs(SHARD_PATHW)`、Revert 回到已保存版本、主题 CSS 兼容性分析 API（`theme_analyze_css`）、调试日志导出与脱敏（`yamd_log_export`）、UAX#9 bidi 视觉重排（`layout.c` 行内 L2 交换与原子逻辑索引映射，`TC-COMPAT-007` 40 组混排断言全过；**注：无 GSUB 字形连写，阿语连字字形差异不在本实现内**）。
  - **平台安装与打包**：`packaging/windows/yamd.nsi`（`RequestExecutionLevel user`、HKCU 可选文件关联与 `ShellNew`、标准 `/S` 静默安装卸载）；macOS CI 原生编译并用 `uname -m`+`lipo` 断言 `yamd` 与 `yamd_tests` 为与宿主一致的单一架构切片（`macos-14` 标签在该账户池返回 `The configuration 'macos-14-arm64-us-default' is not supported`，故改回第 185 轮可正常分配 runner 的 `macos-latest` 原生构建，不虚报 arm64）；Linux CI 生成 `TGZ;DEB` 并实跑 `sudo dpkg -i` + `/usr/bin/yamd --version` + `dpkg -r` 卸载断言，tar.gz 解包运行；Windows CI 用 `makensis` 编译安装包并以 `Start-Process -Wait` 实跑 `/S` 安装、`yamd.exe --version` 与 `/S _?=` 同步卸载验证。对应显式 TC `TC-M11S-001..003`（本机未安装 NSIS，单测做脚本结构与 CPack 配置断言，平台实装以 CI 步骤为凭）。
- **顺带修复的真实核心 bug**：
  1. `src/core/math.c` `\underline` 名称长度误写 10（实际 9 字节），导致全部落入 `symbol` 分支。
  2. `src/service/clipboard_html.c` `find_body_tag` 对 `"<body"` / `"</body"` 前缀长度误写 5（实际 5/6），导致 `<body>` 回退查找失败。
  3. `src/service/theme.c` CSS 兼容性分析 selector 未 trim 首尾空白导致精确 `strcmp` 查不到规则。
  4. `app.c` `SELECT_LINE` 把表格行查询失败时的出参清零覆盖到了已取出的逻辑行 `ls`。
  5. `yamd_app`/`yamd_settings` 扩容后默认 1MB 栈在 `TC-PREF-005` 爆栈（`0xC00000FD`）——已把 `/STACK:16777216` 永久写入根与 `tests/` CMakeLists 的 MSVC 链接配置（纯 `clang` 覆盖率构建本地用 `editbin` 同步，不改变预算）。
  6. `tests/test_framework.c` 临时目录清理改为原生 Win32 `remove_tree_win`（去掉每次拉起 `cmd.exe rmdir` 的进程开销）。
- **最终源码实测验证矩阵（本机 Ryzen 7 6800H / Win11，非 REF-A）**：
  - **MSVC Release `/W4 /WX` 全量（计时断言开启）**：**498 例 / 42,393 检查 / 0 失败**，墙钟 **86.280s**，日志 `out/m11/r186-release-timed.log`。
  - **L1+L2（`NFR-MAINT-004` 单元+规范测试口径，`--max-level 2`）**：**201 例 / 16,335 检查 / 0 失败**，墙钟 **2.181s ≤ 30s**，日志 `out/m11/r186-l1l2-timed.log`。
  - **ASan+UBSan 全量（`build-san2`，`YAMD_TEST_TIMING=0`，16MB 栈）**：**498 例 / 42,365 检查 / 0 失败**，`AddressSanitizer`/`LeakSanitizer`/`runtime error` 日志命中 **0**，日志 `out/m11/r186-asan-full.log`。
  - **静态分析 `m11_static_analyze.py`（VsDevShell 环境，100 TU 含新增 `version_history.c`）**：`high=0`、`medium=3`（与基线相同：`unix.Malloc` 2 + `security.FloatLoopCounter` 1）、`low=1916`、`tool_errors=0`，结果 `out/m11/static-r186-final.json`。
  - **覆盖率同口径重测（`llvm-cov export --format=lcov` + `m11_cov_summary.py`）**：六组并集行 **88.50%**（40,645/45,929）/ 分支 **67.64%**（26,593/39,318），仍低于 90%/80% 门槛；`src/shell` 行 **86.93%**（≥70% `NFR-MAINT-002` 达标）。结果 `out/m11/coverage-r186/summary.json`。
  - **体积与 `--version`**：`build-release/bin/yamd.exe` **5,310,976 B**（>2.5MB 红线仍不达标）；`yamd.exe --version` 退出码 0，输出 `YaMD 0.3.10 (CUI 1.5.0)`。
- **第 186 轮后仍诚实保留未达标/未勾的项目（不硬凑、不虚报）**：
  - `AC-M11-1` 整体仍未达标（第 187 轮内存与体积最新实测见 §17）：内存红线（指当时默认渲染路径）、`NFR-SIZE-001` 体积（第 187 轮已降至 4.46MB，仍未达 2.5MB）、`NFR-MAINT-001` 覆盖率 88.50%/67.64%、部分性能代理指标、72h/24h 长时浸泡与外部设备测试、非 REF-A 机器；若按全量 L1–L6 口径解释 `NFR-MAINT-004`，86.101s 也仍 >30s（L1+L2 口径已达标 2.181s）。
  - `AC-M11-3` 整体仍未达成：S3 仍缺 ≥50 篇许可确认的真实用户语料与 Typora 人工对照评审；S4 CSS 几何复刻与 `@import` 等已登记差异保留。
  - `AC-M4-3`（三平台真实输入法人工确认候选窗）、`AC-M4-5`（连续 24h ASan 浸泡，超过单次会话与 GitHub Actions 单 job 6h 上限）保持未勾。
  - `NFR-COMPAT-007` 已实现 UAX#9 行内视觉重排并通过 `TC-COMPAT-007`，但阿语 GSUB 上下文连写字形尚未实现；追溯表 `COVERAGE_NOTES` 中列明的子项差异（如 `\hat`/`\vec` 未实现、主题报告页未做面板 UI、悬浮工具栏/数学开关在 `config.jsonc` 配置而偏好面板未加复选框等）不抹除。

### 第 186 轮首轮 CI（commit `3536cfe`，run [52073974668](https://github.com/lichuhui/YaMD/actions/runs/52073974668)）结果与修复

- **通过 2/7**：`build (windows-msvc)` **通过**（含新增 `Verify Windows NSIS silent install and uninstall` 步骤全部真实成功：NSIS 编译、HKCU 免管理员 `/S` 静默安装、已装 `yamd.exe --version` 退出 0、`/S _?=` 同步卸载后 `yamd.exe` 删除断言通过）；`performance gate (windows)` 通过。
- **Linux 4 job 失败（纯编译告警，均已修复）**：
  1. GCC `-Werror=format-truncation`：`version_history.c` 多处 `snprintf("%s/%s")` 与 `cFileName` 拼接收尾触发截断告警——已改为先校验总长度的 `memcpy` 拼接辅助函数 `vh_join2`/`vh_join3`，只保留纯整数格式化 `snprintf`。
  2. Clang `-Werror,-Wgnu-zero-variadic-macro-arguments`：`cui_button(ctx, "Label")` 宏零可变参数告警——已改为 `cui_button(ctx, "Label", .full_width = true)`，本地 `clang-cl /Zs /W4 /WX -Wpedantic` 验证 0 告警。
- **`macos-clang` 被取消（平台配置不支持，非代码失败）**：job 1 秒即取消、无 runner，官方注解为 `The configuration 'macos-14-arm64-us-default' is not supported`。已改回第 185 轮实测可正常运行的 `macos-latest` 并做原生架构构建与 `uname -m`/`lipo` 单切片一致性断言；若宿主非 arm64 将如实报告宿主架构而不冒充 Apple Silicon 验证。
- **修复后本地最终重测**：MSVC Release `/W4 /WX` 全量 **498 例 / 42,393 检查 / 0 失败（86.280s）**，L1+L2 **201 例 / 16,335 检查 / 0 失败（2.181s ≤ 30s）**，追溯仍为 P0 **111/111**、S1 **146/146**，静态分析 `high=0, medium=3, tool_errors=0`。

### 第 186 轮 CI 推进（runs `52073974668` / `52081202097`）与 `version_history` 真 bug 闭环

- **已稳定通过的平台验收证据**：
  - `windows-msvc`（多次）与 `performance gate (windows)` 通过；NSIS 编译 + HKCU `/S` 静默安装 + 已装 `yamd.exe --version` + `/S _?=` 同步卸载实装链路在 CI 实跑全绿。
  - `macos-clang` 通过：宿主实测 `uname -m: arm64`，`file`/`lipo` 确认 `yamd` 与 `yamd_tests` 均仅含 `arm64` 切片，`YaMD 0.3.10` 运行正常且全量测试在真 Apple Silicon 上通过。
  - `linux-clang` 与 `performance gate (linux)` 通过：Linux deb 由 `sudo dpkg -i` 真实安装、`/usr/bin/yamd --version` 运行正常、`sudo dpkg -r` 卸载后文件消失断言通过，tar.gz 解包运行亦通过。
- **Linux gcc / ASan 仅剩 `TC-M11A-016` 失败并已定位真因**（`VH-DIAG` 日志显示 `v5` 落进 `_000.md`、`paths[0]` 为 `..._003.md` 内容 `v4`）：`version_history_record` 在同一毫秒 `ts_ms` 下每次从 `seq=0` 找第一个不存在文件名；第 4 份写入触发最旧淘汰删掉 `_000` 后，第 5 份（最新 `v5`）复用了空出来的 `_000` 序号，随即被 `vh_prune` 当作最小（最旧）文件名删掉，留下 v4/v3/v2。属于真实业务 bug（负载不同导致毫秒边界分布不同，解释了跨平台偶发/时有时无）。修复为统计目录中该时间戳前缀已有最大序号，新序号从 `max_seq + 1` 单调递增分配、不复用被淘汰的槽位。
- 同时把测试文件两处 `snprintf("%s", cfg)` 改为 `%.1000s` 有界精度（MinGW GCC 本机 `-O2 -Wall -Wextra -Werror` 全部相关文件 0 告警）。
- 修复后本机最终重测：MSVC Release `/W4 /WX` 全量 **498 例 / 42,393 检查 / 0 失败（86.280s）**，L1+L2 **201 例 / 16,335 检查 / 0 失败（2.181s）**，本地 ASan+UBSan 全量 **498 例 / 42,365 检查 / 0 失败、消毒器报告 0**，追溯 P0 **111/111**、S1 **146/146**。

### 第 186 轮最终 GitHub Actions CI 验收（commit `9ebeb68`，[run 52082865371](https://github.com/lichuhui/YaMD/actions/runs/52082865371)）

- **结果：7/7 全部通过（`run_conclusion=success`）**，对应远端 `origin/main` HEAD `9ebeb68a4f9040b76829da567c360e3795c4e8a8`：
  - [`build (windows-msvc)`](https://github.com/lichuhui/YaMD/actions/runs/52082865371/job/161043484283)：MSVC 构建与全量测试通过，`Verify Windows NSIS silent install and uninstall` 真实执行通过（NSIS 编译、HKCU 免管理员 `/S` 安装、`yamd.exe --version` 输出 `YaMD 0.3.10`、`/S _?=` 卸载清理断言）。
  - [`build (linux-clang)`](https://github.com/lichuhui/YaMD/actions/runs/52082865371/job/161043484302)：Clang 全量测试通过；`dpkg -i` 日志显示 `Unpacking yamd (0.3.10)` / `Setting up yamd (0.3.10)`，随后 `/usr/bin/yamd --version` 输出 `YaMD 0.3.10`，`Removing yamd (0.3.10)` 卸载且 `/usr/bin/yamd` 消失断言通过；tar.gz 解包运行亦通过。
  - [`build (linux-gcc)`](https://github.com/lichuhui/YaMD/actions/runs/52082865371/job/161043484252)：GCC `-Wall -Wextra -Werror` 构建与全量测试通过。
  - [`build (macos-clang)`](https://github.com/lichuhui/YaMD/actions/runs/52082865371/job/161043483980)：实测 `uname -m: arm64`，`lipo` 确认 `yamd` 与 `yamd_tests` 均为纯 `arm64` 切片，`--version` 输出 `YaMD 0.3.10` 且全量测试在真 Apple Silicon 上通过。
  - [`sanitizer`](https://github.com/lichuhui/YaMD/actions/runs/52082865371/job/161043484329)：Linux ASan+LSan+UBSan 全量测试通过，无消毒器报告。
  - [`performance gate (linux)`](https://github.com/lichuhui/YaMD/actions/runs/52082865371/job/161043484387) 与 [`performance gate (windows)`](https://github.com/lichuhui/YaMD/actions/runs/52082865371/job/161043484368)：性能门禁均通过。
- 追溯表 `docs/verification/fr-tc-traceability.md` 基于与代码最终状态一致的本机全量 498 例 / 0 失败日志生成，P0 111/111、S1 146/146（`AC-M11-2` 达成）。本文件末尾的 CI 结果补记为纯文档记录，未单独推送以免触发无代码变更的重复 CI（远端 `origin/main` 保持 `9ebeb68`）。
## 17. 第 187 轮（2026-12-27）：字体零拷贝内存映射、二进制瘦身与 v0.3.11 发布

- **任务与纪律**：用户明确指令「提交并推送，发布新release；AC-M11-1 进一步解决内存和体积问题」。版本由 `0.3.10` 升至 **`0.3.11`**（`src/core/version.h`、`CMakeLists.txt`、CI NSIS `/DYAMD_VERSION`、`packaging/windows/yamd.nsi`、`tools/release/yamd.nsi` 与 10 个 README 同步更新，历史轮次文字不改）。未改任何 NFR 阈值、未删任何计时断言、未裁剪产品功能特性（AVIF/JPEG/WebP/PNG/SVG 全部保留，Rust panic `catch_unwind` 保护保留，未启用 `panic=abort`）。本轮实测机器仍为 Ryzen 7 6800H / 15.19GB / Win11 Build 26300（**非 REF-A**，OpenGL 走 AMD 独显驱动 `atio6axx.dll`）。
- **根因定位（VirtualQueryEx 实测定量）**：
  1. 空文档内存大户不是堆碎片而是**整份字体文件被多次复制进私有堆**：`font_file.c` 用 `fopen`/`fread` 把 19.7MB `msyh.ttc` 读进 `malloc` 缓冲，TTC 再经 `face_from_ttc` 抽取复制一份独立 TTF（加载瞬间 2 倍占用、常驻 1 份）；同时 `ui_cui.c` 的 `load_fonts` 调用 CUI `cui_font_load_file` 把同一 CJK 字体又 `fread` 进 CUI 自己的私有堆（`owned=true`）。仅 CJK 字体就吃去约 **37MB 私有提交页**（Glyph 光栅化只访问少量字形页，却把所有页都 `memcpy` 进了工作集与私有提交）。OpenGL 路径额外约 90MB 来自 AMD 独显 ICD（`atio6axx.dll` 的 WRITE_COMBINE 上传堆与私有驱动堆，`VirtualQueryEx` `aprot=0x404` 区域实测）。
  2. 体积构成（map 文件实测）：`yamd.exe` 5,310,976 B 中 `.text` 约 3.88MB、`.rdata` 约 1.24MB。大头包括 Rust `resvg` 静态库（`opt-level` 默认 O、无 LTO，且开了 YaMD 从不支持的 `svgz` 特性引入 `flate2`/`miniz_oxide`——YaMD `image_is_svg` 只接受未压缩 XML/`<svg`，`src/` 无任何 `.svgz` 入口）、Wuffs 全模块（只调用了 `wuffs_png`，却编译了 GIF/BMP/TGA/WBMP 等模块）以及按 `/O2` 编译的静态图像解码库（dav1d、libavif、libjpeg-turbo、libwebp）。
- **真实工程优化（不改阈值、不砍特性）**：
  1. `src/core/font_file.c`：新增只读文件映射加载（Windows `CreateFileMappingW`/`MapViewOfFile` `PAGE_READONLY`，POSIX `open`/`fstat`/`mmap` `PROT_READ, MAP_PRIVATE`；映射成功后立即关闭文件与映射句柄，`face_clear` 在最后一个引用释放时 `UnmapViewOfFile`/`munmap`）。TTC 不抽取复制：目录指针直接落在映射内第一个 sfnt 目录偏移，表项 offset 保持文件内绝对偏移（符合 TTC 规范，所有 `face_require` 边界检查直接对映射长度生效），光栅化/cmap/度量按需换入文件页。映射不可用时回退原 `fread` 路径。`yamd_face_bytes`/`_len`（仅 PDF `FontFile2` 子集/嵌入使用）在首次调用时按需合成一次独立 SFNT（跳过超出文件范围的表项、写表目录用带长度检查的 `face_wr32`），非映射路径行为与 `suite_layout` 的 TTC 断言完全不变。
  2. `src/shell/ui_cui.c`：编辑器 CJK 回退字体改用 OS 只读映射并以 `cui_font_load_memory(ui->ctx, view, size, false)` 借用给 CUI（`owned=false` 使 CUI 析构不 free 映射内存），在 `yamd_ui_destroy`（窗口路径此时 `cui_app_run` 已销毁 context；无头路径在 `cui_destroy` 之后）解除映射。**零改动 vendored CUI 源码**。剩余 2.4MB 私有块来自 CUI emoji 按需读表（非整文件常驻）。
  3. 体积：`third_party/resvg-capi/Cargo.toml` 增加 `[profile.release] opt-level = "z", lto = true, codegen-units = 1`，去掉 `svgz` feature 并离线 `cargo generate-lockfile --offline`（`Cargo.lock` 仅减 1 行 `resvg`→`flate2` 依赖记录，vendor 目录零改动，`--locked --offline` 可复现）；Wuffs 只编译 `PNG/BASE/ZLIB/DEFLATE/ADLER32/CRC32` 模块（`target_compile_definitions(yamd_wuffs PUBLIC ...)` 保证 `png.c` 头视图与实现一致，GCC/MSVC/clang-cl 均验证编译）；`yamd_wuffs`、`yamd_dav1d`、`yamd_dav1d_8/16`、`yamd_avif`、libwebp decoder 库和 libjpeg-turbo ExternalProject 启用体积优化（MSVC `/O1`，GCC/Clang `-Os`）。YaMD 自身 `yamd_core`/`yamd_shell`/`cui` 保持 `/O2`（不影响 CI `bench` 核心解析/排版基准）。
- **体积与安装包实测对比**：
  - `build-release/bin/yamd.exe`：**5,310,976 B → 4,457,984 B**（减少 **852,992 B / -16.06%**）；`yamd.exe --version` 输出 `YaMD 0.3.11 (CUI 1.5.0)`。`NFR-SIZE-001`（≤2.5MB）**仍未达标**（超约 1.96MB）：剩余体积主要是 resvg/tiny-skia/filtra 静态 Rust 代码与只读表（约 1MB）、C 静态图像解码器（dav1d/libjpeg/webp/wuffs/avif 约 0.8MB）与 YaMD/CUI 核心（约 2.2MB）；在不砍功能的前提下压到 2.5MB 需把解码器/SVG 引擎改为外置动态组件或更换后端，会改变部署形态（并增加外部文件），本轮未做此激进架构变更。
  - 官方发布安装包 `YaMD-0.3.11-win64-setup.exe`：**1,907,859 B**（v0.3.10 为 2,136,975 B，缩小约 10.7%）；便携包 `YaMD-0.3.11-win64-portable.zip`：**2,201,939 B**（v0.3.10 为 2,624,521 B，缩小约 16.1%，便携包本身已 <2.5MB）。`NFR-SIZE-002` ≤12MB 继续达标。
- **内存实测（新工具 `tools/verify/m11_mem_nfr.py`，已提交仓库）**：
  - 口径修正与说明：早期轮次把 `GetProcessMemoryInfo` 的 `PagefileUsage`（私有字节）写进了“私有工作集”列。本轮工具通过 CIM `Win32_PerfFormattedData_PerfProc_Process.WorkingSetPrivate`（按精确 PID 匹配）测 NFR 5.2.3 指定的 **私有工作集（PWS，`Working Set - Private`）**，同时记录总工作集 `WS` 和私有字节 `PrivB`；每轮同时起 4 个隔离 APPDATA/工作目录、最小化不抢焦点的进程，稳定 **60s** 后采样，连续 **5 轮**取中位数（附最大值），日志 JSON 在 `out/m11/mem_nfr_sw.json` 与 `out/m11/mem_nfr_auto.json`（单位为 1024² 字节 MiB）。
  - 结果汇总（PWS 中位/最大 MiB；WS 中位 MiB）：
    - **软件渲染器**（`CUI_RENDERER=software`）：空文档 PWS **6.60 / 6.62**（WS 17.09，PrivB 7.51）→ **过 ≤25 中位 / ≤30 上限**（WS 也过 25）；D-S PWS **6.79 / 6.81**（WS 17.37）→ **过 ≤35**；D-M PWS **20.86 / 20.88**（WS 31.44）→ **过 ≤60**；D-L PWS **145.10 / 145.19**（=152.19 MB 十进制，WS 155.67 MiB = 163.23 MB 十进制）→ **PWS 过 ≤15× 文件大小（157.29 MB / 150 MiB）与 ≤200MB**；WS 若按 150 MiB 解释则略超约 5.7 MiB，如实并列记录。
    - **默认 OpenGL 路径**（`CUI_RENDERER` 未设，`CUI_RENDERER_AUTO` → AMD `atio6axx.dll`）：空文档 PWS **94.95 / 95.98**（WS 124.79，PrivB 117.35），D-S PWS **94.10**（WS 123.98），D-M PWS **109.09**（WS 138.97），D-L PWS **233.42**（WS 263.30，PrivB 271.42）。对比第 186 轮默认路径（20s 稳定私有字节 157.70/157.84/171.69/311.83 MB、WS 163.75/164.36/178.76/303.33 MB），总 WS 与私有字节均显著下降（如 D-L 私有字节 311.83→271.42 MiB、空文档 WS 163.75→124.79 MiB），但在本机 AMD 独显 OpenGL 驱动约 90MB 私有驱动缓冲之上，默认路径 4 项内存预算**仍全部未达标**。非 REF-A 硬件，REF-A Intel 核显驱动表现需到 REF-A 实机另测；不据此把 `NFR-MEM` 整体标为通过。
- **验证矩阵（0.3.11 最终源码，本地非 REF-A）**：
  - MSVC Release `/W4 /WX` 全量（计时断言开启）：**498 例 / 42,393 检查 / 0 失败**，墙钟 **82.812s**，日志 `out/m11/r187-release-timed.log`（FR↔TC 关联未变，仍为 P0 111/111、S1 146/146 全过）。
  - L1+L2（`--max-level 2`）：**201 例 / 16,335 检查 / 0 失败**，墙钟 **2.178s ≤ 30s**，日志 `out/m11/r187-l1l2.log`。
  - ASan+UBSan（`build-san2` clang-cl，`editbin /STACK:16777216`，`ASAN_OPTIONS=detect_leaks=0`）：**498 例 / 42,366 检查 / 0 失败**，AddressSanitizer/UBSan 报告 **0**，墙钟 165.2s，日志 `out/m11/r187-asan-tests.log`（Linux CI `sanitizer` 作业另带 LSan 复核 POSIX mmap 释放路径）。
  - 静态分析（`m11_static_analyze.py` 100 TU）：首轮分析在 `face_build_standalone` 新写的表目录序列化处报出 **1 条 high `security.ArrayBound`**（未做表范围保护的裸写 `face_put_u32`），随即改为带长度检查的 `face_wr32` 并在重建独立 SFNT 时跳过越界表记录、加 `table_count` 上限保护；修复后实测 **high=0、medium=3（与基线相同）、low=1918、tool_errors=0**，结果 `out/m11/static-analyze-r187c.json`。Windows 分支另过 MinGW GCC `-Wall -Wextra -Werror` 语法检查。
- **第 187 轮后 `AC-M11-1` 仍诚实保持未达成/未勾**：默认 OpenGL 在本机非 REF-A AMD 独显驱动下内存超预算、`NFR-SIZE-001` 4.46MB > 2.5MB、`NFR-MAINT-001` 覆盖率（本轮未重测，沿用第 186 轮同口径 88.50%/67.64%，未达标）、部分性能代理指标、72h/24h 浸泡与外部设备/Valgrind 项。FR↔TC 覆盖（`AC-M11-2`）不受影响仍为达成。
- **代码提交与 CI 证据**：`main` 推送 `cc62362`（第 186 轮 CI 记录）与本轮提交 [`39dcd50`](https://github.com/lichuhui/YaMD/commit/39dcd500ade4e5f5984027f905212d03c9472ecf)（代码/版本/测试工具/文档）。远端 CI [run 52092074913](https://github.com/lichuhui/YaMD/actions/runs/52092074913) 最终结果 **`run_conclusion=success`，7/7 全部通过**（`origin/main` 对应提交 `39dcd500ade4e5f5984027f905212d03c9472ecf`）：
  - `build (windows-msvc)` 通过（含 NSIS `/DYAMD_VERSION=0.3.11` 编译与 `/S` 实装 `--version` 卸载断言）；`build (linux-clang)`（含 `dpkg -i` 安装 0.3.11、卸载与 tar.gz 实跑）与 `build (linux-gcc)` 通过；`sanitizer`（Linux ASan+LSan+UBSan，验证 mmap 字体释放路径无泄漏/UB）通过；`performance gate (linux)` 与 `performance gate (windows)` 均通过。
  - `build (macos-clang)` 首次与前一次重跑因 macOS runner 长时间未分配被平台自动取消（无 step 空跑，非代码失败），`watch_ci.py` 自动执行 2 次 `rerun-failed-jobs` 后分配到 runner（`1000001889`），原生构建、arm64 `lipo` 架构断言与全量测试 **success**（最终 job 链接见 `https://github.com/lichuhui/YaMD/actions/runs/52092074913` 各 job 页）。
- **v0.3.11 Release 已发布并实测**：带注释 tag `v0.3.11`（tag 对象 `f16ed97`，指向 CI 全绿提交 `39dcd500`）已推送 `origin`。非草稿、非预发布正式 Release：[https://github.com/lichuhui/YaMD/releases/tag/v0.3.11](https://github.com/lichuhui/YaMD/releases/tag/v0.3.11)（`make_latest`）。两个产物已上传并通过 GitHub API `digest` 字段核对远端 SHA256 与本地完全一致：
  - `YaMD-0.3.11-win64-setup.exe`：1,907,859 B，SHA256 `afc0c5c8a63fcc0731dc3c1cda59026e6f5fe5d0aba17df17e7784658f20713b`（[下载](https://github.com/lichuhui/YaMD/releases/download/v0.3.11/YaMD-0.3.11-win64-setup.exe)）。
  - `YaMD-0.3.11-win64-portable.zip`：2,201,939 B，SHA256 `baf6fde41b63d2d6749d86153411ff618047105fb5dd70412a8ca72326e08210`（[下载](https://github.com/lichuhui/YaMD/releases/download/v0.3.11/YaMD-0.3.11-win64-portable.zip)）。
  - 免认证公网端到端复核：`curl -fL` 从公开 Release 下载 URL 下载便携 zip（2,201,939 B，SHA256 与上述值逐字节一致），解压后以隔离 APPDATA 运行 `yamd.exe --version`，退出码 0，输出 `YaMD 0.3.11 (CUI 1.5.0)`。
  - 本节 CI/Release 结果补记作为纯文档提交追加推送至 `main`（不改变 `v0.3.11` tag 指向的已全绿代码提交）。

---

## 18. 第 188 轮：大纲层级标线与折叠/展开图标并发布 v0.3.12

- **缺陷根因**：大纲折叠列原为固定 22px 的文字按钮（`▸/▾`），但 CUI 按钮自带左右各 11px 内边距，内容宽度被压为 0，导致字符三角不渲染；列表仅按标题 level 缩进，没有竖向层级标线。
- **实现**：`src/shell/shell.c` 改为 CUI Lucide 折叠/展开图标按钮（`CUI_ICON_CHEVRON_RIGHT` / `CUI_ICON_CHEVRON_DOWN`，22×22，保留原 `###fold<i>` ID 与折叠状态语义，悬停提示折叠/展开）；按真实祖先栈计算树深度（兼容 H1→H3 跳级），每个祖先栏位绘制 1pt 竖向标线，与父级图标中心精确对齐、相邻可见行首尾相接，折叠子树后对应标线同步隐藏；叶子标题保留同宽占位使同级文字左对齐；Flat 平铺模式无标线、无折叠列、无缩进。
- **测试与真机**：`tests/suite_file.c` 扩展 `TC-FILE-030`（按钮矩形、1pt 标线宽度/中心对齐/行间连续、平铺无缩进标线、跳级标题局部折叠与标线连续断言）。MSVC Release `/W4 /WX` 全量 **498 例 / 42,416 检查 / 0 失败**（首轮与 GUI 并行时 `TC-LAY-014` 首屏计时抖动一次，单独与无并行全量复跑均通过）。已在 Windows 真机用 `gcu` 驱动 `build-release/bin/yamd.exe` 逐项点击验证顶层折叠/展开、二级嵌套折叠/展开、Flat 切换与标题跳转高亮。`docs/03-interaction-layout.md` 同步说明。
- **代码提交与 CI 证据**：`main` 推送并打 tag 于提交 [`4707b50`](https://github.com/lichuhui/YaMD/commit/4707b500b14c45204620097d3befcde08ca4b370)（`4707b500b14c45204620097d3befcde08ca4b370`）。远端 CI [run 52104879844](https://github.com/lichuhui/YaMD/actions/runs/52104879844) 一次性通过，最终 **`run_conclusion=success`，7/7 全部通过**：`windows-msvc`（含 NSIS `/DYAMD_VERSION=0.3.12` 编译与 `/S` 实装/卸载断言）、`linux-clang`（含 `dpkg -i` 实装/卸载）、`linux-gcc`、`macos-clang`（arm64 原生构建与全量测试）、`sanitizer`（Linux ASan+LSan+UBSan）、`performance gate (linux)` 与 `performance gate (windows)` 全部 success。CI 日志本地备份 `out/m11/r188-ci-watch.log`。
- **v0.3.12 Release 已发布并实测**：带注释 tag `v0.3.12`（tag 对象 `cce85150cff28d5cfce5d6246e85f4be7e19a343`，指向 CI 全绿提交 `4707b50`）已同步 `origin`，本地与远端对象 SHA 一致。非草稿、非预发布正式 Release：[https://github.com/lichuhui/YaMD/releases/tag/v0.3.12](https://github.com/lichuhui/YaMD/releases/tag/v0.3.12)（`/releases/latest` 返回 `v0.3.12`）。两个产物远端 `digest` 与本地 SHA256 完全一致：
  - `YaMD-0.3.12-win64-setup.exe`：1,908,507 B，SHA256 `cf4e785bcd4dabfe40801abe46a7185b0dcb6ef5a674a8a659ce8f7216765ea2`（[下载](https://github.com/lichuhui/YaMD/releases/download/v0.3.12/YaMD-0.3.12-win64-setup.exe)）。发布版 `yamd.exe` 为 4,459,008 B（较 v0.3.11 +0.02%，`NFR-SIZE-001` 仍未达标）。
  - `YaMD-0.3.12-win64-portable.zip`：2,208,994 B，SHA256 `ee6f5c7dd1c0472ad7e53303ffdd8f2f7154723649a24ec69db2e923bec272c3`（[下载](https://github.com/lichuhui/YaMD/releases/download/v0.3.12/YaMD-0.3.12-win64-portable.zip)）。
  - 免认证公网端到端复核：不带凭证 `curl -fL` 分别下载安装包与便携 zip，字节数和 SHA256 与上述值完全一致；解压便携包后以隔离 APPDATA 运行 `yamd.exe --version`，退出码 0，输出 `YaMD 0.3.12 (CUI 1.5.0)`（复核脚本 `out/m11/r188_verify_public_dl.py`）。本机未做临时目录 `/S` 卸载，避免误删用户既有安装的开始菜单/桌面快捷方式；`/S` 实装与卸载已由 CI Windows runner 在干净环境实测通过。
  - 本节 CI/Release 结果补记作为纯文档提交追加推送至 `main`（不改变 `v0.3.12` tag 指向的已全绿代码提交）。

---

## 19. 第 189 轮：升级 CUI 1.6.0、接入新特性并发布 v0.3.13（2026-12-27）

- **依赖升级**：vendored `third_party/cui` 由 1.5.0（此前固定提交 `5f1f2f0`）整体升级至 **CUI 1.6.0**（上游提交 `29d34e4ba6194511325eec8626993536b2118cc8`，2026-12-24 发布）；`CUI_VERSION_STRING`、`YAMD_CUI_VERSION_STRING`、CMake 选项版本及 `docs`/`README` 10 语言版本引用同步为 1.6.0；`third_party/THIRD_PARTY.md` 补齐 CUI 数字版本、上游地址与本地补丁说明。
- **本地补丁重放与收敛**：在 v1.6.0 上重新应用 YaMD 全部本地补丁（内置文本翻译钩子 `cui_set_translator`/`cui_translate`/`cui__tr`、`cui_set_text_input_rect` 输入法候选窗定位、`cui_overlay_begin/end` 与 `cui_split.first_hit_opaque` 浮层侧栏、滚动 `always_bar`、按钮 `align_start`/`height`/`cui_icon_button_id_ex`、文件选择器 `all_files_toggle`/`confirm_overwrite`/`on_confirm`/`confirm_user` 与手输路径、Win32 剪贴板换行/重试处理、绘制栈初始化与弹出层滚动钳制）；原本地“关闭前回调”补丁删除，改用 CUI 1.6.0 上游接口。
- **应用 CUI 1.6.0 新特性**：
  1. `F11` 全屏由原 Windows `WS_POPUP` 平台代码改为跨平台 `cui_app_fullscreen` / `cui_app_restore` / `cui_app_window_state == CUI_WINDOW_FULLSCREEN`；`src/shell/app.c` 每帧同步窗口真实全屏状态（标题栏恢复按钮或系统退出全屏时菜单勾选同步）。
  2. 关闭窗口拦截改用 `cui_app_set_intercept_close(NULL, true)` + `cui_app_close_requested(NULL)`，标题栏关闭按钮、Alt+F4 与系统 `WM_CLOSE` 统一进入 `yamd_app_request_quit` 未保存提示流程；干净文档直接退出。
  3. 自动获得 1.6.0 的软件渲染器优化（滚动区域像素平移复用、Windows 持久 32bpp DIB 局部 `BitBlt` 呈现、渲染线程跨帧复用）、输入法/焦点/文件对话框/选择器等修复；已核对输入钩子变更（文本事件不再携带控制字符）不影响画布按键路径。
  4. 未强行套用与 YaMD 当前界面无关的 Board、窗口背景材质、标签徽标等能力，避免增加未验证复杂度；`yamd_ui` 同时修正窗口适配器把哨兵指针 `(cui_app*)1` 传给 CUI 接口的潜在问题，统一经 `ui_app()` 映射为当前应用指针。
- **本地验证**：MSVC Release `/W4 /WX`（`build-release`）重建通过，`build-release/bin/yamd.exe` **4,480,512 B**，`yamd.exe --version` 输出 `YaMD 0.3.13 (CUI 1.6.0)`；`YAMD_TEST_TIMING=0` 全量 **498 例 / 42,388 检查 / 0 失败**（95.2s）。
- **Windows 真机验证**（隔离 APPDATA/LOCALAPPDATA，`build-release/bin/yamd.exe`）：
  - `F11` 全屏：窗口矩形 `(74,74)-(1167,801)` → `(0,0)-(1600,1000)`（铺满 1600×1000 显示器）；再次 `F11` 精确恢复原矩形 `(74,74)-(1167,801)`。
  - 关闭拦截：编辑后标题变为 `hello.md * - YaMD`，发送 `WM_CLOSE` 后 900ms 进程仍存活且窗口可见（未保存提示已打开）；未修改文档发送 `WM_CLOSE` 正常退出。
- **CI 证据**：最终代码提交 `19bfcecd0f11aa54cb3edd38c39864d4227e5f4e`（含前序 `8a03316` CUI 升级与 `19bfcec` 缩进对齐）对应 GitHub Actions [run 52113190341](https://github.com/lichuhui/YaMD/actions/runs/52113190341) 最终 **7/7 全部 success**：`windows-msvc`、`linux-gcc`、`linux-clang`、`macos-clang`、`sanitizer`、`performance gate (linux)`、`performance gate (windows)`。说明：首次运行 `macos-clang` 因 GitHub 队列超时被取消（其余 6 项已成功），对同一 run 执行一次 `rerun-failed-jobs` 仅重跑 macOS job 后通过，代码与阈值未改动。
- **v0.3.13 Release**：带注释 tag `v0.3.13`（对象 `809de085082e721eedcd16bc88c224c17185d9d8` → `19bfcec`）已推送；正式 Release [v0.3.13](https://github.com/lichuhui/YaMD/releases/tag/v0.3.13)（ID `499582606`，非 draft/非 prerelease，`/releases/latest` 返回 `v0.3.13`）。资产远端 digest 与本地 SHA256 一致：
  - `YaMD-0.3.13-win64-setup.exe`：1,887,229 B，SHA256 `5d82d5b85b79ee5cab0beb8b3a7a15154261982f8b301b71cb823804a7aa6251`。
  - `YaMD-0.3.13-win64-portable.zip`：2,292,706 B，SHA256 `8a7d1025d4af19f637d0a68ddb813c99cf59d43e29725c7c7107beb64a09e18a`。
  - 公网免认证下载便携包 SHA256 匹配，解压实跑 `yamd.exe --version` 输出 `YaMD 0.3.13 (CUI 1.6.0)`。

---

## 20. 第 190 轮：补全菜单项 i18n、新增回归测试并发布 v0.3.14（2026-12-27）

- **问题定位**：用脚本比对 `src/core/cmd.c` 命令表标签、菜单栏标题与手写菜单行对 `src/service/i18n_zh.inc` 的覆盖，发现 11 个菜单项没有中文译文（缺失时回退英文）：`Revert to saved`、`Paste as plain text`、`Copy Markdown source`、`Copy as HTML code`、`Copy without theme styles`、`Copy plain text only`、`Fullscreen`、`Always on top`、`Document remote images`、`Auto indent code`，以及右键菜单手写行 `Learn word`。导出格式专名（HTML/PDF/Word (DOCX)/ODF/RTF/ePub/LaTeX/MediaWiki）按原样保留。
- **修复**：按 `strcmp` 字节序向 `src/service/i18n_zh.inc` 插入 11 条 zh-CN 译文（表项 748 → 759，校验无重复、无乱序）：`恢复到已保存版本`、`粘贴为纯文本`、`复制 Markdown 源码`、`复制为 HTML 代码`、`复制时不带主题样式`、`仅复制纯文本`、`全屏`、`窗口置顶`、`本文档远程图片`、`代码自动缩进`、`学习单词`。
- **回归测试**：`tests/suite_settings.c` 新增 `TC-I18N-003`：在 zh-CN 下逐条校验菜单栏标题与 11 个菜单行的精确译文；遍历 `yamd_cmd_table` 中所有 `YAMD_CMD_IN_MENU` 命令（跳过导出格式专名），断言 `yamd_i18n_tr(label)` 与英文标签不同，覆盖率为全部菜单命令；切回 en 后断言回退英文。全量 **499 例 / 42,472 检查 / 0 失败**（新增 1 例 / 84 检查，原 498 例 / 42,388 检查）。
- **版本与发布**：`0.3.13` → `0.3.14`（version.h/CMake/CI NSIS/两份 nsi/10 个 README）；Release 构建 `build-release/bin/yamd.exe` 4,480,512 B，`--version` = `YaMD 0.3.14 (CUI 1.6.0)`。提交 `8849d5cb48766fba3649f6710cc0aa1f094ad6c4` 推送 `main`，GitHub Actions [run 52117903627](https://github.com/lichuhui/YaMD/actions/runs/52117903627) **7/7 全绿**（`windows-msvc`、`linux-gcc`、`linux-clang`、`macos-clang`、`sanitizer`、`performance gate (linux)`、`performance gate (windows)`）。
- **v0.3.14 Release**：带注释 tag `v0.3.14`（对象 `797305fb6e785583bb682c61342a664e98d014f4` → `8849d5c`）已推送；正式 Release [v0.3.14](https://github.com/lichuhui/YaMD/releases/tag/v0.3.14)（ID `499611548`，非 draft/非 prerelease，`/releases/latest` 返回 `v0.3.14`）：
  - `YaMD-0.3.14-win64-setup.exe`：1,887,100 B，SHA256 `1897fcb7b1d8956152ac564afd27cac87f25d9bc5c51e22b815edc2877fd4513`（远端 digest 一致）。
  - `YaMD-0.3.14-win64-portable.zip`：2,292,725 B，SHA256 `1dd41b58abfaf816e6113b36bfca2fbd28f4b13d76836b13f45fca9902d8d7d6`（远端 digest 一致；公网免认证下载 SHA256 匹配、解压实跑 `--version` = `YaMD 0.3.14 (CUI 1.6.0)`）。


---

## 21. 第 191 轮：修复右键菜单继承画布宽度导致过宽并发布 v0.3.15（2026-12-28）

- **问题定位**：`third_party/cui/src/cui_overlay.c` 的 `cui__popup_begin` 在 `width <= 0` 时会把锚点组件上一帧的宽度写入弹层 `min_w`。右键菜单由 `cui_context_menu_begin` 以 `at_mouse = true` 在鼠标位置弹出，但锚点仍传入编辑区画布，导致 1000×700 测试窗口中菜单最小宽度继承约 700pt 以上的画布宽度，面板被撑得接近整窗宽。
- **修复**：宽度继承条件增加 `!p->at_mouse`，仅非鼠标定位的锚定弹层继承锚点宽度；上下文菜单保持原有 180pt 最小宽度并按最宽菜单项内容自适应。菜单关闭判定、键盘导航与点击行为不变。
- **回归测试**：`tests/suite_wys.c` 新增 `TC-WYS-017e`：在 1000×700 窗口打开段落右键菜单，断言面板宽度 180–320pt 且小于画布宽度 100pt 以上，并用 Down×2 + Enter 验证仍能经真实菜单选中 `Copy`。全量 **500 例 / 42,508 检查 / 0 失败**（`YAMD_TEST_TIMING=0`，新增 1 例）。
- **真机验证**：以 `build-release/bin/yamd.exe --version` = `YaMD 0.3.15 (CUI 1.6.0)` 启动应用，在编辑区右键打开菜单，面板紧贴菜单项内容宽度展开，不再横跨画布；Esc 关闭正常。
- **版本与发布**：`0.3.14` → `0.3.15`（version.h/CMake/CI NSIS/两份 nsi/10 个 README）；提交 `bdb67f32423f4b11ca1ef5c2d6ebdcfebe41ed2e` 推送 `main`，GitHub Actions [run 52246531684](https://github.com/lichuhui/YaMD/actions/runs/52246531684) **7/7 全绿**（首轮 run 52236655136 的 Windows runner 测试阶段长时间无响应被取消，重新 `workflow_dispatch` 后通过，代码未改动）。
- **v0.3.15 Release**：带注释 tag `v0.3.15`（对象 `d27c700f1666cba1a2904a5c4ddc6dab781df654` → `bdb67f3`）已推送；正式 Release [v0.3.15](https://github.com/lichuhui/YaMD/releases/tag/v0.3.15)（ID `500502222`，非 draft/非 prerelease，`/releases/latest` 返回 `v0.3.15`）：
  - `YaMD-0.3.15-win64-setup.exe`：1,919,020 B，SHA256 `1b61daa552c0c8f1cd096d3ae986600b60213ee1e52e3bfac7f38ed826724963`（远端 digest 一致）。
  - `YaMD-0.3.15-win64-portable.zip`：2,222,734 B，SHA256 `a0a8fb8d28078ba940d548ef48577442857aa1506f7d5102a1aea76965f7d4c5`（远端 digest 一致；公网免认证下载 SHA256 匹配、解压实跑 `--version` = `YaMD 0.3.15 (CUI 1.6.0)`）。

---

## 22. 第 192 轮：修复左键点击编辑区不关闭右键菜单并发布 v0.3.16（2026-12-28）

- **问题定位**：`third_party/cui/src/cui_overlay.c` 的 `cui__popup_begin` 用 `on_anchor = anchor && ui->hot == anchor` 豁免“点击锚点不关闭”，以支持按钮触发的下拉菜单切换；右键菜单是 `at_mouse` 弹层，锚点只是打开它的编辑区画布，左键点击画布被误判为点击触发按钮，菜单保持打开。
- **修复**：`on_anchor` 仅对非鼠标定位弹层生效（`!p->at_mouse`）。左键点击画布任意位置（以及其它菜单外区域）都关闭右键菜单；点击菜单项、Esc、再次右键与普通按钮下拉行为不变。
- **回归测试**：`tests/suite_wys.c` 新增 `TC-WYS-017f`：右键打开菜单后左键点击编辑区另一位置，等待退出动画后按 Down/Enter 断言不产生任何菜单命令；再次右键仍能打开并选中 `Copy`。已验证修复前该用例失败（Down/Enter 返回菜单命令 24），修复后通过；全量 **501 例 / 42,487 检查 / 0 失败**（`YAMD_TEST_TIMING=0`）。
- **真机验证**：以 `build-release/bin/yamd.exe`（`--version` = `YaMD 0.3.16 (CUI 1.6.0)`）启动，在表格单元格上右键打开菜单，左键点击正文区后菜单立即消失，编辑区恢复光标；Alt+F4 干净退出。
- **版本与发布**：`0.3.15` → `0.3.16`（version.h/CMake/CI NSIS/两份 nsi/10 个 README）；提交 `33a2e1a252647e5d74e152db4d759190d0ff9c29` 推送 `main`，GitHub Actions [run 52251352201](https://github.com/lichuhui/YaMD/actions/runs/52251352201) **7/7 全绿**。
- **v0.3.16 Release**：带注释 tag `v0.3.16`（对象 `5afa2241656e7386d0f4c4412f1e4b9c137166df` → `33a2e1a`）已推送；正式 Release [v0.3.16](https://github.com/lichuhui/YaMD/releases/tag/v0.3.16)（ID `500532767`，非 draft/非 prerelease，`/releases/latest` 返回 `v0.3.16`）：
  - `YaMD-0.3.16-win64-setup.exe`：1,918,939 B，SHA256 `2b9b7b67bca1196af48e72865c8df859dde96f8cdb043699278a633d02627798`（远端 digest 一致）。
  - `YaMD-0.3.16-win64-portable.zip`：2,222,740 B，SHA256 `113698cdae6306bcc6a477f0ba57516423f7c27e7f3ca56d52908d0e063267f9`（远端 digest 一致；公网免认证下载 SHA256 匹配、解压实跑 `--version` = `YaMD 0.3.16 (CUI 1.6.0)`）。
