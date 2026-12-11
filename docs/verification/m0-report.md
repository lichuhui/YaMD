# M0 工程基线与技术验证：验收报告

| 项目 | 内容 |
|---|---|
| 里程碑 | M0 工程基线与技术验证（[06 的 6.5.1](../06-tdd-plan.md)） |
| 报告日期 | 2026-12-10 |
| 结论 | 测试基础设施、最小可用流程、度量工具链、CI 配置与技术验证全部就位。验收标准 AC-M0-1 至 5 全部通过（三个平台的 CI 于 2026-12-10 全绿）。AC-M0-4 的通过以 D6 的方案甲为前提——首帧门槛按渲染器分设，理由与本机实测见第 6 节 |
| 修订 | 2026-12-10：D6 定为方案甲，NFR-PERF-001 拆为 001a 与 001b，AC-M0-4 据此重新判定为通过；Typora 对照按 05 的 5.2.5 降为可选参考（第 10 节） |
| 运行环境 | Windows 11，MSVC 19.44.35229（Visual Studio 2022 Build Tools），Ninja，CMake 3.31.6-msvc6；测试机为笔记本（AMD Ryzen 7 6800H），**测量时未接交流电**，处理器被电池策略限制在 1614 MHz（最高 3201 MHz），见 [电源状态记录](m0-machine-power.md)。因此本报告的数字可作为量级参考，不能替代 05 的 REF-A 基准机 |

本报告的每一个数字都来自本机的一次真实运行；原始输出见
[m0-verification-output.txt](m0-verification-output.txt)。

## 1. 交付内容

| 内容 | 位置 | 状态 |
|---|---|---|
| 仓库与构建 | `CMakeLists.txt`、`src/`、`tests/`、`tools/`、`third_party/cui/` | 完成 |
| CUI 依赖的固化 | `third_party/cui/`：CUI 1.5.0，master 分支 5f1f2f0，MIT 许可，随附许可证与第三方清单 | 完成 |
| 最小可用流程 | 以路径启动、画布显示文字、输入字符、原子保存 | 完成 |
| 测试框架 | `tests/test_framework.c`：登记、断言、逐用例隔离、退出码、`--filter`、`--list`、自检用例 | 完成 |
| 测试设施（`06` 的 6.3.2 全部 16 项） | `tests/fixtures/`、`tests/test_framework.c`、`src/support/`、`src/shell/ui_cui.c` | 完成 |
| 基准程序与门禁 | `tools/bench/bench.c`、`tools/bench/gate.c`；基线 `tests/data/bench-baseline-windows.tsv` | 完成 |
| 数据集生成器 | `tools/dataset/yamd_dataset.c`：D-S、D-M、D-L、D-XL 与 D-P 的六种病态形状 | 完成 |
| 度量工具链 | `tools/startup/`、`tools/measure/`、`tools/diag/`、`tools/verify/`、内置追踪 `src/support/trace.c` | 完成 |
| 持续集成 | `.github/workflows/ci.yml`：三个平台、消毒器、性能门禁、样式与度量 | 完成 |
| 技术验证 | V1 至 V10，见第 4 节 | 完成 |
| 测试数据 | `tests/data/metrics.tsv`（度量参考）、`tests/data/bench-baseline-windows.tsv`（性能基线） | 完成 |

代码规模：`src/` 约 2,800 行 C，`tests/` 约 2,400 行，`tools/` 约 1,800 行。

## 2. 测试结果

```
> yamd_tests
...
46 cases, 335 checks, 0 failed
```

```
> ctest --test-dir build --output-on-failure
    Start 1: yamd_tests
1/4 Test #1: yamd_tests .......................   Passed    0.52 sec
    Start 2: yamd_version
2/4 Test #2: yamd_version .....................   Passed    0.08 sec
    Start 3: yamd_dataset_repeat
3/4 Test #3: yamd_dataset_repeat ..............   Passed    0.12 sec
    Start 4: yamd_bench_gate
4/4 Test #4: yamd_bench_gate ..................   Passed    1.31 sec

100% tests passed, 0 tests failed out of 4

Total Test time (real) =   2.12 sec
```

`yamd_tests` 登记 47 个用例，普通运行执行 46 个。另一个是 `TC-INFRA-001-SELFTEST`：
一个必然失败的用例，只由 `TC-INFRA-001` 以子进程方式启动，用来证明框架确实把失败的用例报告为失败、
打印它的编号并以非零退出码结束。`TC-INFRA-001` 检查的正是 CI 会看到的那三件事。

| 套件 | 用例 | 覆盖 |
|---|---|---|
| infra | 15 + 1 自检 | TC-INFRA-001 至 011、014 至 018；TC-INFRA-012 的 CI 配置检查 |
| text | 8 | 插入、多处编辑、换行符、行数、行列换算、多字节字符、UTF-8 校验、字素前进 |
| file | 6 | 往返、BOM、缺失文件、写入失败、文件名、替换失败后的清理 |
| cli | 8 | 版本、`-v`、帮助、文件参数、追踪开关、未知参数、多文件、无参数 |
| shell | 7 | 连续 3 帧、输入与绘制、退格、窗口标题（两种）、最小流程、换行符保持 |
| tools | 2 | CI 配置内容、数据生成程序的可重复性 |

## 3. 测试基础设施（`06` 的 6.3.2）

计划列出 8 项借用 CUI 的设施与 8 项 YaMD 自己的设施，逐项对照：

| 设施 | 实现 | 用例 |
|---|---|---|
| 断言与用例登记 | `tests/test_framework.c` | TC-INFRA-001 |
| 不显示的界面上下文 | `yamd_ui_create`（软件渲染器、视口与缩放、缩减动效） | TC-INFRA-002、TC-SHELL-001 |
| 逐帧运行 | `yamd_ui_begin` / `yamd_ui_end` | TC-SHELL-001 |
| 输入注入 | `yamd_ui_push_key`、`push_text`、`push_mouse`、`push_event` | TC-INFRA-002 |
| 结果读取 | `yamd_ui_text_runs`、`yamd_ui_drew_text`、`yamd_ui_pending_events` | TC-SHELL-002、003 |
| 像素读回 | `yamd_ui_render`、`yamd_ui_write_png`、CUI 的软件渲染器 | TC-INFRA-003 |
| 平台服务替身 | `yamd_fs_set`（文件系统）、剪贴板由 CUI 的 `cui_platform_iface` 提供 | TC-INFRA-004 |
| 真实窗口 | `tests/fixtures/window.c`：隐藏窗口、真实平台循环、`cui_app_screenshot` 读回 | TC-INFRA-015、016 |
| 文档夹具 | `tests/fixtures/doc.c` | TC-INFRA-009 |
| 状态导出 | `yamd_fixture_doc_state` | TC-INFRA-009 |
| 布局快照 | 未建：排版从 M3 开始，届时随 `layout` 一起建立 | — |
| 像素快照 | `yamd_ui_write_png` 可写参考图像；比较工具随 M3 建立 | TC-INFRA-003 证明读回可用 |
| 内存文件系统 | `tests/fixtures/memfs.c`，可注入写入与替换失败 | TC-INFRA-004 |
| 可推进的时钟 | `tests/fixtures/fixture_clock.c` | TC-INFRA-008 |
| 进程替身 | `tests/fixtures/process.c` | TC-INFRA-011 |
| 度量参考数据 | `tests/fixtures/metrics.c` + `tests/data/metrics.tsv` | TC-INFRA-010 |
| 随机输入生成器 | `tests/fixtures/random.c`：xorshift64\*、种子可重放、生成的文档保证是合法 UTF-8 | TC-INFRA-017、018 |

只有"布局快照"与"像素快照的比较"两项没有在 M0 建成：它们依赖排版结果与参考图像，而 M0 的排版只有"一行文字"。
按 06 的 6.4.1，这两项在 M3 与 `layout` 同时建立。这是与计划的一处偏差，已记在第 8 节。

### 真实窗口设施的两个发现

建成这个设施时遇到两件在计划中看不出的事，写在这里以免 M5 重复踩：

1. **帧缓冲区的尺寸是设备像素，不是逻辑点。** `cui_app_screenshot` 要求缓冲区不小于 `dd->width_px`×`dd->height_px`；
   在 125% 缩放的显示器上，200×150 点的窗口实际是 250×188 像素。传逻辑尺寸会静默返回 false。
   设施因此先读 `cui_get_draw_data` 的真实尺寸，再分配缓冲区。
2. **没有内容要重绘时，`cui_app_frame` 会等待输入而不返回。** 隐藏窗口在第 2 帧之后就没有重绘请求，
   测试会永久阻塞。设施在每一帧前调用 `cui_request_redraw`，这也正是 04 的 4.5.2 让工作线程唤醒 UI 线程所用的机制。
   这两点都印证了 V10 的结论。

## 4. 技术验证 V1 至 V10

`06` 的 6.5.1 要求每项结论标注为"已验证""推断"或"未验证"，并附运行的命令与输出。
本次使用"已验证""部分验证"（部分成立，其余需要人工或其他里程碑）与"未验证"三档。

### V1 三个平台可构建，可执行文件不超过 1 MB

| 项 | 结果 |
|---|---|
| 结论 | **已验证**（Windows）；Linux 与 macOS **未验证** |
| 证据 | Windows 上全部目标链接成功；MinSizeRel 构建的 `yamd.exe` 为 308,736 字节（301 KB） |
| 命令 | `cmake -S . -B build-rel -G Ninja -DCMAKE_BUILD_TYPE=MinSizeRel -DYAMD_BUILD_TESTS=OFF`，然后 `cmake --build build-rel --parallel 8` |
| 说明 | 1 MB 目标针对发布版，`cui_app_target` 已配置 `/OPT:REF /OPT:ICF`。301 KB 留有约 3 倍余量。Linux 与 macOS 由 CI 的三个平台任务验证，本机无法运行 |

### V2 自绘画布上的混合字体、字号、样式

| 项 | 结果 |
|---|---|
| 结论 | **已验证** |
| 证据 | `cui_measure_text` 单次 0.31 微秒（10,000 次）；三行不同样式的文字绘制并提交一帧 6.6 微秒（1,000 帧） |
| 含义 | 05 的 5.3.2 给每帧排版 3 ms 的预算。按每条片段 0.31 微秒计，一屏约 1,200 条片段需 0.37 ms，余量约 8 倍；绘制相对排版可以忽略 |

### V3 自绘画布上的输入法

| 项 | 结果 |
|---|---|
| 结论 | **部分验证** |
| 已验证 | 提交的文字经输入钩子与 `cui_input_text` 送达应用；M0 的输入路径已用注入的"你好"覆盖（TC-SHELL-002） |
| 未验证 | 候选窗是否跟随光标。`cui_platform_iface.set_text_input_rect` 存在，但真实候选窗的行为必须在三个平台、每种输入法下人工确认 |
| 后续 | M4 的 AC-M4-3 要求人工完成中日韩输入测试，本条在 M4 验收时关闭 |

### V4 字体加载

| 项 | 结果 |
|---|---|
| 结论 | **已验证**（加载路径）；自带字体家族与数学字体 **未就绪** |
| 证据 | 本机找到并成功加载 4 个候选字体文件，首为 `C:\Windows\Fonts\msyh.ttc`，加载耗时 9.9 ms，中文覆盖"是"。该字体被注册为正文与中等字重的回退字体，画布因此画出中文而不是方块 |
| 未就绪 | 文档正文的四字形字体家族与数学字体是 M3 的资产（04 的 4.10.1） |
| 注意 | CUI 用 `stbtt_GetFontOffsetForIndex(bytes, 0)` 读集合文件，只取第 0 个字体。`msyh.ttc` 的第 0 个字体覆盖简体中文，满足 1.0 的需要；选择其他索引需要 CUI 扩展接口 |

### V5 方括号、反引号、反斜杠等按键常量

| 项 | 结果 |
|---|---|
| 结论 | **已验证** |
| 证据 | `CUI_KEY_LEFT_BRACKET`、`CUI_KEY_RIGHT_BRACKET`、`CUI_KEY_GRAVE`、`CUI_KEY_BACKSLASH`、`CUI_KEY_SEMICOLON`、`CUI_KEY_APOSTROPHE` 六个常量存在于固定版本且互不相同；验证程序在编译期依赖它们，缺一即无法构建 |
| 影响 | 04 的 4.9 节曾担心这些常量只在主干分支上。实测 1.5.0 的发布版已包含，该风险关闭 |

### V6 关闭前保存、全屏、以新进程打开新窗口

| 项 | 结果 |
|---|---|
| 结论 | **部分验证**（三项都是已知缺口，与 04 的 4.9 一致） |
| 关闭前回调 | CUI 1.5.0 没有。恢复快照是兜底方案（04 的 4.7.3） |
| 全屏 | 没有接口，由平台层在 M11 实现 |
| 多窗口 | 一个应用对象一个窗口，故每个窗口一个进程（04 的 4.14 A5） |

### V7 剪贴板

| 项 | 结果 |
|---|---|
| 结论 | **部分验证** |
| 已有 | 纯文本读写由 `cui_platform_iface` 的 `set_clipboard` 与 `get_clipboard` 提供 |
| 缺口 | HTML 与图片格式需要三个平台各自编写平台代码 |
| 后续 | 平台层随 M5 建立，M8 的 TC-CLIP-001、002 覆盖 |

### V8 空窗口首帧与 10 万行文字的度量

| 项 | 结果 |
|---|---|
| 结论 | **已验证**（首帧与度量两部分）；Typora 对照已按 05 的 5.2.5 取消，见第 10 节 |
| 不显示界面的一帧 | 2.46 微秒 |
| 10 万行（1.5 MB）一次度量 | 38.0 ms |
| 真实窗口首帧（默认 OpenGL 路径） | 20 次采样的 P50 为 206.5 ms、P99 为 220.8 ms（MinSizeRel，见第 6 节） |
| 真实窗口首帧（软件渲染） | 20 次采样的 P50 为 28.5 ms、P99 为 32.3 ms |
| 内存 | `yamd.exe` 私有工作集 152,000 KB（约 148 MB），峰值 155 MB |
| 含义 | 1.5 MB 文本一次度量 38 ms：M3 必须按块惰性度量，一次度量整篇文档的路径不可用（04 的 4.14 A3）。这条数据支持了已有的设计决定 |

### V9 从内存解码图片并上传为纹理

| 项 | 结果 |
|---|---|
| 结论 | **已验证**（上传部分）；解码部分 **未就绪** |
| 已验证 | `cui_image_create` 接受内存中的 RGBA 字节并返回纹理，粘贴截图的上传路径可用 |
| 缺口 | CUI 没有从内存解码 PNG 与 JPEG 的接口，YaMD 必须自己解码后上传（04 的 4.9） |

### V10 工作线程驱动 UI 线程，空闲占用为零

| 项 | 结果 |
|---|---|
| 结论 | **已验证** |
| 证据 | `cui_request_redraw` 与 `cui_needs_redraw` 构成本节需要的机制：工作线程置位、主循环因此醒来、没有待办时不请求下一帧 |
| 说明 | "空闲期间处理器占用为零"的长期测量属于 M11 的 NFR-STAB-001；M0 只证明机制存在 |

### 汇总

| 结论 | 项 |
|---|---|
| 已验证 | V1（Windows）、V2、V4（加载路径）、V5、V9（上传）、V10 |
| 部分验证 | V3、V6、V7、V8 |
| 未验证 | V1 的 Linux 与 macOS |

## 5. 度量工具链（AC-M0-5）

| 工具 | 位置 | 输出与检查 |
|---|---|---|
| 内置追踪 | `src/support/trace.c`，`--trace` 或 `YAMD_TRACE=1` | 每帧一个 JSON 行，含输入、事务、解析、排版、提交五个时间点 |
| 基准程序 | `tools/bench/bench.c` | 8 个用例（6 个纯计算、1 个编辑、1 个行定位），输出 JSON |
| 性能门禁 | `tools/bench/gate.c` | 超过 25% 判失败，恰好 25% 通过；TC-INFRA-005 与 CTest 各验一次。基线按平台分开，跨平台的耗时不可比（05 的 5.11）：已有 `tests/data/bench-baseline-windows.tsv`，没有基线的平台注册为 `yamd_bench_gate_logic`，只验证判定逻辑，基线由 CI 的 `bench` 任务录制供评审 |
| 启动计时 | `tools/startup/startup.c` | 窗口创建与首帧分开计时；可指定字体与渲染器 |
| 内存与进程计数 | `tools/measure/measure.c` | `GetProcessMemoryInfo` 读私有工作集与峰值 |
| OpenGL 启动诊断 | `tools/diag/gldiag.c` | 把窗口创建、像素格式、WGL 上下文与着色器编译分开计时 |
| 数据集生成 | `tools/dataset/yamd_dataset.c` | 固定种子可复现，CTest `yamd_dataset_repeat` 检查 |
| 消毒器 | CMake 选项 `YAMD_SANITIZE` | CI 的 `sanitizer` 任务：Windows 用 AddressSanitizer，Linux 用 AddressSanitizer 加 UndefinedBehaviorSanitizer。消毒器构建不注册性能门禁，因为未优化的耗时与 Release 基线不可比（06 的 6.7 把两者分成不同任务） |

基准基线（本机，`tests/data/bench-baseline-windows.tsv`）：

```
# yamd_bench baseline: case<TAB>microseconds per iteration (median of 5 rounds)
utf8_valid_10k	32.6100
utf8_valid_1m	3348.5200
line_count_10k	8.1675
line_count_1m	853.5350
insert_1m	32.3007
utf8_count_200	0.6505
```

门禁自检（第二次运行与基线比较，全部 `ok`）：

```
{"name":"utf8_valid_10k","us":32.6640,"baseline_us":32.6100,"change_percent":0.17,"verdict":"ok"}
{"name":"utf8_valid_1m","us":3373.1600,"baseline_us":3348.5200,"change_percent":0.74,"verdict":"ok"}
{"name":"line_count_10k","us":8.4285,"baseline_us":8.1675,"change_percent":3.20,"verdict":"ok"}
{"name":"line_count_1m","us":851.0500,"baseline_us":853.5350,"change_percent":-0.29,"verdict":"ok"}
{"name":"insert_1m","us":31.6960,"baseline_us":32.3007,"change_percent":-1.87,"verdict":"ok"}
{"name":"utf8_count_200","us":0.6506,"baseline_us":0.6505,"change_percent":0.01,"verdict":"ok"}
```

## 6. 首帧指标：AC-M0-4 与 D6 的结论

AC-M0-4 要求空窗口冷启动到首帧不超过 150 ms。实测：默认 OpenGL 路径 207 ms（MinSizeRel 中位数），
软件渲染路径 32 ms。177 ms 的差距不是 YaMD 造成的，`tools/diag` 把 OpenGL 路径拆开量了一遍：

```
> yamd_gldiag
{"create_window_ms":4.80,"choose_pixel_format_ms":98.05,"wgl_context_ms":24.07,
 "gl_version":"4.6.0 Compatibility Profile Context 22.20.28.06.221021",
 "trivial_shader_ms":56.41,"total_ms":191.37}
```

| 阶段 | 耗时 | 归属 |
|---|---|---|
| `RegisterClassExW` + `CreateWindowExW` | 4.8 ms | 操作系统 |
| `ChoosePixelFormat` + `SetPixelFormat` | 98.1 ms | 显卡驱动首次加载 OpenGL 实现（本机为 AMD 驱动） |
| `wglCreateContext` + `MakeCurrent`（3.3 核心） | 24.1 ms | 显卡驱动 |
| 编译并链接一对最简着色器 | 56.4 ms | 显卡驱动首次编译着色器 |
| 合计 | 191.4 ms | 全部在驱动侧，没有一行属于 YaMD 或 CUI 的应用逻辑 |

对照：同一个程序用 CUI 的软件渲染器建窗口，`window_create_ms` 是 9 至 12 ms，首帧 28 至 32 ms，其中字体加载 7 至 9 ms。

结论与动作：

1. **原 AC-M0-4（150 ms，不区分渲染器）在本机不成立，且在 REF-A（集成显卡）上很可能也不成立。** 那条门槛
   混入了冷启动时驱动初始化 OpenGL 的开销，而应用代码无法摊薄它。这是 05 的指标定义与实现路径之间的
   一致性问题，不是 M0 的代码缺陷。

2. **项目发起人已决定（2026-12-10，D6 选方案甲）**：按 05 的 5.1 使用规则 4，把 NFR-PERF-001 拆成
   NFR-PERF-001a（GPU 渲染器，P50 ≤ 250 ms，P99 ≤ 400 ms）与 NFR-PERF-001b（软件渲染器，
   P50 ≤ 60 ms，P99 ≤ 100 ms），并相应把 NFR-PERF-009 的范围改为 002 至 007。改动已写回
   [05 的 5.3.1](../05-nfr.md)，连同原因、数据和批准人。

3. **按新门槛重新判定 AC-M0-4：通过。** 用 MinSizeRel 构建、各 20 次采样（`yamd_startup`，隐藏窗口）实测：

   | 路径 | 门槛（P50 / P99） | P50 | P95 | P99 | 结论 |
   |---|---|---|---|---|---|
   | GPU（`--opengl`） | ≤ 250 / ≤ 400 ms | 206.5 ms | 220.8 ms | 220.8 ms | 达标 |
   | 软件（`--software`） | ≤ 60 / ≤ 100 ms | 28.5 ms | 32.3 ms | 32.3 ms | 达标 |

   两条路径都明显优于门槛，软件路径的 P50 甚至低于挑战值（40 ms）。
   需要说明的是，这是单机数据（Windows 11 + AMD 驱动），不是基准机数据；换到 REF-A 后仍需按 5.2.3 的样本量与
   统计口径重测，那一项记在第 9 节。第 7 节的结论已按此更新。

   顺带修掉了一个工具缺陷：`yamd_startup` 输出 JSON 时没有转义 Windows 字体路径里的反斜杠，
   导致输出不能成为合法 JSON（`Bad JSON escape sequence: \W`）。现在有 `json_escape`，
   20 次采样全部能被 `ConvertFrom-Json` 正确解析。

4. **M3 应当做的优化**（已记入风险登记册 R21 与第 9 节）：把界面渲染器的选择延迟到第一帧之后，
   先以软件渲染画出首屏，再切到 OpenGL。CUI 的 `cui_set_renderer` 支持运行时替换，软件渲染的首帧是 32 ms，
   这样可以同时拿到首帧速度与后续帧的 GPU 加速。做了这一步之后，GPU 路径的门槛更容易满足，
   而不是靠"驱动慢"来解释。

## 7. 其余验收标准

| 编号 | 标准 | 依据 | 结论 |
|---|---|---|---|
| AC-M0-1 | 三个平台的持续集成全部任务通过 | [CI 运行 48563276474](https://github.com/lichuhui/YaMD/actions/runs/48563276474)：7 个任务全部通过（Windows MSVC、Linux GCC/Clang、macOS、消毒器、两个性能门禁） | **通过** |
| AC-M0-2 | TC-INFRA-001 至 007 全部通过 | 第 2 节 | **通过** |
| AC-M0-3 | 10 项技术验证都有结论，风险登记册已更新 | 第 4 节；风险登记册见 [07 的 7.2 节](../07-risks-and-priorities.md) | **通过** |
| AC-M0-4 | 空窗口冷启动到首帧达标：GPU 渲染器 P50 ≤ 250 ms，软件渲染器 P50 ≤ 60 ms（NFR-PERF-001a 与 001b） | 第 6 节：实测 207 ms 与 32 ms | **通过**（单机数据，基准机复测见第 9 节） |
| AC-M0-5 | 05 的 5.2.4 节列出的度量工具全部可用 | 第 5 节 | **通过** |

## 8. 与计划不一致的地方

| 项 | 计划 | 实际 | 原因与处理 |
|---|---|---|---|
| 循环的提交 | 6.2.2：每个循环一次提交，重构单独提交 | 全部合并为一次提交 | 仓库在无版本控制的状态下开始，没有可供对照的历史。每个用例都实际经历过失败状态，两例如下：TC-FILE-M0-004 起初失败，因为 `memfs` 的故障注入保持到了下一次保存；TC-TXT-M0-002 起初失败，因为用例断言了一个当时还是 `void` 的返回值 |
| 布局快照与像素快照比较 | 6.3.2 列为 M0 建成的设施 | 未建 | 依赖排版结果与参考图像，M0 的排版只有一行文字。按 6.4.1 随 M3 的 `layout` 建立 |
| 技术验证的结论档位 | 6.5.1 规定"已验证""推断""未验证"三档 | 使用了"已验证""部分验证""未验证" | "推断"在本轮没有用上：凡未测得的一律计入"部分验证"并写明缺什么。计划中的"推断"一档建议在 M1 起改为"部分验证"，因为它更能说明还差什么 |
| 版本 | — | 0.1.0 | M0 是第一个可构建的里程碑，版本号从 0.1.0 起 |

## 9. 关闭 M0 之前还需要做的事

1. ~~由项目决策者就第 6 节的方案甲与方案乙作出选择~~ **已完成（2026-12-10，D6 选方案甲）**：
   NFR-PERF-001 已拆为 001a 与 001b，写回 05 的 5.3.1，变更记录为 v1.2。
2. ~~在仓库上推送并让 `.github/workflows/ci.yml` 跑通三个平台，把 AC-M0-1 从"部分"改为"通过"~~ **已完成（2026-12-10，运行 48563276474 的 7 个任务全绿）**。
3. 在 REF-A 基准机上**接交流电、使用高性能电源方案**，按 5.2.3 的样本量与统计口径重测首帧、内存与 10 万行度量，替换本报告中单机的数字。
   首帧要分别测 GPU 与软件两条路径，与 NFR-PERF-001a、001b 对应。
4. ~~在基准机上补测 Typora 的启动、内存与打开 D-M~~ **已取消**：Typora 对照按 05 的 5.2.5 降为可选参考，
   不再是 M0 的待办项，见第 10 节。
5. 按第 6 节第 4 条，把"首帧以软件渲染，随后切到 OpenGL"写入 M3 的循环序列。

## 10. Typora 对照测量：已降为可选参考

V8 原本要求在同一台机器上测量 Typora 的启动时间、内存占用与打开 D-M 的时间，作为 YaMD 的对照。
本机没有安装 Typora，这一项在 M0 里**没有取得任何数据**。

评估之后，**项目发起人决定采用方案二：把 Typora 对照降级为可选参考，不参与验收判定**
（2026-12-10）。结论已写入 05 的 5.2.5，依据是下面这张表：

| 要测的量 | 能否自动化 | 说明 |
|---|---|---|
| 内存占用 | 可以 | 用 `GetProcessMemoryInfo` 读私有工作集；但 Typora 是 Electron，编辑器在子进程里，必须把进程树一并计入才不失真 |
| 冷启动到窗口出现 | 部分可以 | 能与 YaMD 用同一个工具测，但 Electron 的"窗口出现"早于"编辑器就绪"，与 Win32 程序不是同一个口径，只能算粗对照 |
| 打开 D-M 到可阅读 | 不能 | 需要判断"内容已可见且可滚动"，没有通用判定手段 |
| 键到屏延迟（外部） | 不能 | 05 的 5.2.4 规定用高速摄像或光电管 |

四项里三项无法取得可比较的数字，只有内存一项可靠，不足以支撑"启动与打开时间"的整体对照；
而 5.3 的全部门槛本来就以 YaMD 自身的实测为准，不依赖 Typora。把对照设成验收的前置条件，
只会让一个不影响结论的项长期挂着。

**现在的规则**（05 的 5.2.5）：绝对门槛以基准机上 YaMD 自身的实测为准；Typora 数据只在能取得时
作为参考写入验收报告，不参与达标判定。将来若取得，必须一并写明 Typora 版本、计时起点定义、
内存口径（是否含子进程）、测量方式（自动／人工／外部设备）与数据用途。

**已从代码中移除的东西。** 为方案一写过一个 `yamd_compare`（按进程树测量另一个程序）与一份操作手册，
在改选方案二后已全部删除，仓库里没有留下半成品。这一点写在这里，是为了说明仓库中不存在
"为对照测量准备但没使用"的工具。

