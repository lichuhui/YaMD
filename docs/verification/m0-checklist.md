# M0 目标逐项核对

本文件把目标里列出的每一项与仓库中的实际文件、用例和运行结果对上，作为"M0 已达成"的证据清单。
运行证据见 [m0-report.md](m0-report.md) 与 [m0-verification-output.txt](m0-verification-output.txt)。

## 1. 仓库与 CMake 构建

| 项 | 位置 | 证据 |
|---|---|---|
| 仓库 | `CMakeLists.txt`、`src/`、`tests/`、`tools/`、`third_party/cui/`、`.github/` | 三个提交；`git status` 干净 |
| CMake 构建 | `CMakeLists.txt`，`core`/`cli`/`shell` 三个库加六个可执行目标 | `cmake --build build` 全部链接成功 |
| 严格警告并把警告视为错误 | `yamd_set_warnings`：MSVC `/W4 /WX`，GCC/Clang `-Wall -Wextra -Wpedantic -Wshadow -Werror` | 构建无警告（06 的 6.3.6） |
| 消毒器 | `YAMD_SANITIZE` | `build-asan` 下 5 个 CTest 全通过（含 M1 的 yamd_text_fuzz） |
| CUI 固定版本 | `third_party/cui/`，1.5.0，MIT | `tests/data` 之外无动态依赖 |

## 2. 测试基础设施（目标点名的 15 项）

| 目标点名 | 实现 | 用例 |
|---|---|---|
| 断言与用例登记 | `tests/test_framework.c` | TC-INFRA-001 |
| 不显示界面上下文 | `yamd_ui_create` | TC-INFRA-002、TC-SHELL-001 |
| 逐帧运行 | `yamd_ui_begin` / `yamd_ui_end` | TC-SHELL-001 |
| 输入注入 | `yamd_ui_push_key` / `push_text` / `push_mouse` / `push_event` | TC-INFRA-002 |
| 结果读取 | `yamd_ui_text_runs` / `yamd_ui_drew_text` / `yamd_ui_pending_events` | TC-SHELL-002、003 |
| 像素读回 | `yamd_ui_render` / `yamd_ui_write_png`；`cui_app_screenshot` | TC-INFRA-003、016 |
| 平台替身 | `yamd_fs_set`、内存文件系统、进程替身、可推进时钟 | TC-INFRA-004、008、011 |
| 真实窗口 | `tests/fixtures/window.c` | TC-INFRA-015、016 |
| 文档夹具 | `tests/fixtures/doc.c` | TC-INFRA-009 |
| 状态导出 | `yamd_fixture_doc_state` | TC-INFRA-009 |
| 内存文件系统 | `tests/fixtures/memfs.c` | TC-INFRA-004 |
| 可推进时钟 | `tests/fixtures/fixture_clock.c` | TC-INFRA-008 |
| 进程替身 | `tests/fixtures/process.c` | TC-INFRA-011 |
| 度量参考数据 | `tests/fixtures/metrics.c` + `tests/data/metrics.tsv` | TC-INFRA-010 |
| 随机输入生成器 | `tests/fixtures/random.c` | TC-INFRA-017、018 |

`06` 的 6.3.2 另列了"布局快照"与"像素快照的比较"两项，目标没有点名；它们依赖排版结果（M3），
按 6.4.1 在 M3 建立。两者都已在报告中说明，不是遗漏。

TC-INFRA-010 的参考值来自系统中文回退字体：CUI 只提供拉丁字体，中文由 `src/shell/ui_cui.c`
从系统加载。参考值是"全角 1 em 加光学字距"：微软雅黑与文泉驿已实测为同一组数字，苹方与 Noto CJK 的中文字同为全角 1 em；
没有中文字体时量到的是缺字框（`.notdef`），用例会失败并指出没有找到回退字体。
Windows 与 macOS 自带中文字体，Linux CI 在测试前安装 `fonts-wqy-microhei`（见 `ci.yml`）。

## 3. 最小可用流程

| 环节 | 实现 | 用例 |
|---|---|---|
| 以路径启动 | `src/app/cli.c` + `src/main.c` | TC-CLI-004、TC-SHELL-004 |
| 画布显示文字 | `src/shell/editor_view.c` | TC-SHELL-002（文字经 `yamd_ui_drew_text` 读回） |
| 输入 | `yamd_ui_dispatch` → `yamd_editor_key` / `yamd_editor_text` | TC-SHELL-002、003 |
| 保存 | `src/service/file.c`，临时文件加原子替换 | TC-INFRA-007、TC-FILE-M0-004、TC-SHELL-006 |

## 4. 基准与数据集工具

| 工具 | 位置 | 检查 |
|---|---|---|
| 基准程序 | `tools/bench/bench.c` | 8 个用例（6 个纯计算、1 个编辑、1 个行定位），输出 JSON |
| 25% 门禁 | `tools/bench/gate.c` | TC-INFRA-005；CTest `yamd_bench_gate`，无平台基线时注册为 `yamd_bench_gate_logic` |
| 按平台基线 | `tests/data/bench-baseline-windows.tsv`；Linux 与 macOS 尚未记录 | 有基线时比对（超过 25% 失败）；无基线时不伪造比对，只验证判定逻辑，并由 `bench` 任务（Linux、Windows）或手工 `--write-baseline` 记录一份供评审 |
| 数据集生成器 | `tools/dataset/yamd_dataset.c` | TC-INFRA-014；CTest `yamd_dataset_repeat` |
| 启动计时 | `tools/startup/startup.c` | 报告第 6 节 |
| 内存计数 | `tools/measure/measure.c` | 报告 V8 |
| OpenGL 诊断 | `tools/diag/gldiag.c` | 报告第 6 节 |

## 5. CI 配置

| 要求（06 的 6.7） | `.github/workflows/ci.yml` |
|---|---|
| 三个平台 | `windows-2022`、`ubuntu-22.04`、`macos-latest`（macOS 14 镜像已于 2026-11 退役） |
| 两类编译器 | Linux 上 GCC 与 Clang 各一个矩阵项 |
| 消毒器 | `sanitizer` 任务，`-DYAMD_SANITIZE=ON` |
| 性能比较 | `bench` 任务，按平台取基线，`--max-regression 25` |
| 测试环境的中文字体 | Linux 的构建与消毒器任务在测试前安装 `fonts-wqy-microhei`，供 TC-INFRA-010 的中文度量 |
| 配置不被悄悄削弱 | TC-INFRA-012 逐项检查 |

已在 GitHub Actions 上运行。Linux 的首次结果暴露两处环境问题：测试机没有中文字体（TC-INFRA-010 量到缺字框），
以及 CTest 在 Linux 上要求一份尚未记录的性能基线。两处修正后，又依次修正了 Windows 基准程序的路径、
已退役的 `macos-14` 标签、消毒器报出的测试泄漏与 macOS 自检路径。2026-12-10 的运行 48563276474 中
7 个任务全部通过，AC-M0-1 改为"通过"，见报告第 7 节。

## 6. 十项技术验证

| 编号 | 结论 |
|---|---|
| V1 | 已验证（Windows，301 KB）；Linux 与 macOS 未验证 |
| V2 | 已验证 |
| V3 | 部分验证 |
| V4 | 已验证（加载路径） |
| V5 | 已验证，R01 关闭 |
| V6 | 部分验证 |
| V7 | 部分验证 |
| V8 | 首帧部分已验证，按分设后的门槛达标（第 6 节）；Typora 对照按 05 的 5.2.5 降为可选参考，不参与验收（第 10 节） |
| V9 | 已验证（上传） |
| V10 | 已验证 |

## 7. TC-INFRA-001 至 007

| 用例 | 内容 | 结果 |
|---|---|---|
| TC-INFRA-001 | 框架把失败用例报告为失败 | 通过 |
| TC-INFRA-002 | 输入注入按顺序到达 | 通过 |
| TC-INFRA-003 | 像素读回等于绘制颜色 | 通过 |
| TC-INFRA-004 | 文件系统替身的故障注入 | 通过 |
| TC-INFRA-005 | 劣化超过 25% 判失败 | 通过 |
| TC-INFRA-006 | 同一种子两次结果相同 | 通过 |
| TC-INFRA-007 | 最小可用流程 | 通过 |

## 8. 总计

`yamd_tests` 登记 47 个用例，普通运行执行 46 个、335 项断言，0 失败；5 个 CTest 全部通过，
消毒器构建下 3 个全部通过（性能门禁不在未优化且消毒的构建中注册）。

AC-M0-4 在 D6 按渲染器分设门槛后判定为通过：GPU 路径 207 ms ≤ 250 ms，软件路径 32 ms ≤ 60 ms，
见报告第 6 节。AC-M0-1 已通过：2026-12-10 的 CI 运行 7 个任务全绿。Typora 对照已按 05 的 5.2.5 降为可选参考，不再是待办项。
