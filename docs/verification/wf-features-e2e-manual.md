# Windows Release 四项工作流联合真机走查（Step 11）

- 日期：2027-01-02
- 状态：**待人工真机执行**（本步未在真实窗口/微软拼音下完成联合目视走查，以下逐项保留未勾选，不宣称“真机通过”）
- 被测程序：`D:\projects\YaMD\build-release\bin\yamd.exe`
  - Release，4,809,216 字节，mtime `2027-01-02 19:16:52`
  - SHA256：`041F5BEFF697527DBF0033322F13B1555C1658B0E564C87A4A12C09B401A4BD3`
- 源码基线：`2327325`（Step 10 计划更新）之上的 Step 11 工作树；最终提交 SHA 见 git 历史
- 环境：Microsoft Windows 11 专业版 `10.0.26300`，系统 DPI 192（200%）
- 测试目录（自建、未跟踪、未提交）：`realtest/docs/wf-feature-test/final-suite/`
  - `首页.md`：首页与两个入口链接（设计 规范、sub/实现记录）
  - `设计 规范.md`：含表格、Mermaid 流程图和两个重名 `## 安装` 小节（共享锚点应为 `安装` 与 `安装-1`）
  - `sub/实现记录.md`：通过相对链接 `../首页.md` 与 `../设计%20规范.md#安装` 链回首页与设计规范小节（供反向链接面板捕获）
  - 未触碰同目录既有 `mc-notes.md`、`mc-sample.md` 及用户其它文件
- 配置保护：本步未启动 GUI 实例，未改动 `%APPDATA%\YaMD\`。测前记录：
  - `config.jsonc` SHA256 `1E197FF9D3D6BD842967EE409D4FB412B7E4AE2156180B4009B40918AD1B67C4`
  - `keybindings.jsonc` SHA256 `C59998B905B43641FD02EA3752FE5B6A634093A2C8CDB36BA10AB34A710D1947`
  - `session` SHA256 `A9EBA52B8E806229582C39A65BF565CD6B9B3D75817E31CBDFF4B95CECFC45FB`

## 自动化前置证据（已通过）

- `cmake --build build-release --parallel`：通过（Release）。
- 直接运行完整 `build-release/bin/yamd_tests.exe`（原始 UTF-8 日志 `build/verify/after-step11-yamd-tests-full.log`）：退出码 0，**620 cases / 61,939 checks / 0 failed**。
- `ctest --test-dir build-release --output-on-failure`（日志 `build/verify/after-step11-ctest.log`）：`yamd_tests`、`yamd_version`、四组 fuzz、`yamd_dataset_repeat`、`yamd_bench_gate` 全部通过；仅基线环境项 `yamd_ac_m9_3` 因参考浏览器/外部工具缺失失败（与既有基线一致，非本步引入）。
- 跨特性专项回归：`TC-CP-109`（命令面板多光标/撤销栈）、`TC-SL-106`（斜杠/双链互斥）、`TC-DL-312`（跨 tab 未保存 `[[` 反链联动）、`TC-MC-117`（富文档多光标撤销）全部通过。
- FR↔TC 追溯由 `tools/verify/m11_traceability.py` 用上述全量日志重新生成到 `docs/verification/fr-tc-traceability.md`：P0 门槛 111/111 显式关联且通过，S1 146/146 显式关联且通过，全量日志 620 例通过、0 失败。

## 联合用户故事走查清单（待执行）

以下步骤按计划任务 5 在 Release 真机窗口执行；每项完成后填写实际观察与截图路径，未执行前保持 `[ ]`。

### 1. 反向链接面板与跨文件跳转

- [ ] 用 Release `yamd.exe` 打开 `realtest/docs/wf-feature-test/final-suite/首页.md`。
- [ ] 切到第 5 侧栏面板「反向链接」：应看到 `sub/实现记录.md` 链接过来的条目（目标片段为首页/首页链接），自链不出现。
- [ ] 点击条目：应跳转到 `sub/实现记录.md` 对应链接行，光标位于链接偏移；返回 `首页.md` 后未保存内容（若修改）保留。

### 2. 斜杆流程图与提示块

- [ ] 在 `首页.md` 顶层空行输入 `/`，用微软拼音输入「流程」过滤并回车插入流程图。
- [ ] 再输入 `/提示` 选择并插入一个提示块，输入中文正文。
- [ ] 切到源码模式核对：为标准 Markdown，无 `/` 菜单查询残留、无 `[[` 残留；图表/提示块可渲染。

### 3. `[[` 重名小节、Ctrl+Click 与反链刷新

- [ ] 在段落末尾输入 `[[`，用中文选择 `设计 规范.md` 的第二个重名 `安装` 小节插入链接。
- [ ] 核对落盘为标准 `[安装](编码路径.md#安装-1)` 形态，无多余括号；Ctrl+Click 能打开目标文档并跳到第二个同名标题。
- [ ] 分别在“刚插入后立即切到目标文档（源尚未保存）”与“保存后”两种时序查看目标文档反向链接面板，确认都能看到刚建立的链接。

### 4. Alt 多光标 + 微软拼音 + 命令面板

- [ ] 在多段长短不一的列表/段落之间按住 Alt 拖动放置多个光标，用微软拼音连续上屏中文短语。
- [ ] 观察各行同列同时出现文字、候选窗跟随主光标、Ctrl+Z 一次恢复原文与光标集。
- [ ] 选中多行各一个选区，按 `Ctrl+Shift+P` 打开命令面板搜「加粗」执行：确认按白名单/收敛规则只折叠到主选区执行且不崩、不写坏文档。
- [ ] 验证多光标状态下打开命令面板再 Esc 关闭后光标集仍保留。

### 5. 重启会话与快捷键

- [ ] 关闭 YaMD 再重开同一工作区/文件：会话恢复到「反向链接」面板状态，不拒载 session；已插入的标准链接重启后 Ctrl+Click 仍可跳转；`Ctrl+Shift+P` 打开命令面板正常。
- [ ] 测后核对 `config.jsonc`、`keybindings.jsonc` 未因测试临时改动；正常 session 位置记忆更新属应用正常行为。

## 微软拼音/人工目视确认清单（自动化不可替代）

- [ ] 微软拼音真实候选窗上屏：`[[` 查询、`/` 斜杆查询、命令面板查询、正文多光标同时上屏；候选窗位置与主光标关系、拼音串不内联到各光标、撤销合并符合预期。
- [ ] 源码模式 Alt 拖动/输入完整回归（Step 02 `wf-multicaret-manual.md` d 组）+ 次级流程 e 组（Ctrl+Click、图片放大、偏好设置、切 tab、Esc/点击折叠）。
- [ ] Step 06 `wf-backlinks-manual.md` 第 1–9 项（含删除源文件提示、空态中文、窄屏 overlay、5000 截断提示）。
- [ ] Step 08 `wf-slash-manual.md` 第 1–8 项（含 5 种提示块颜色/标题/图标、图表交互画布入口、鼠标点第 2/3 行、撤销两步）。
- [ ] Step 09/10 `wf-palette-manual.md` a–f 六项（含隐藏导出格式、只读禁用、改键还原与配置哈希一致、模态互斥）。

> 说明：以上真机项尚未执行，不标记为通过；后续由用户按本清单在真实 Windows 桌面与微软拼音下走查并补填结果。自动化测试已覆盖的等效逻辑见 `tests/suite_caret.c`、`suite_links.c`、`suite_backlinks.c`、`suite_slash.c`、`suite_palette.c` 与 `docs/verification/fr-tc-traceability.md`。
