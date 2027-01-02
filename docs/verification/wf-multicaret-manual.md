# 真机走查记录：多光标与列选择（FR-WYS-024，Step 02）

- 日期：2027-01-02
- 被测程序：`D:\projects\YaMD\build-release\bin\yamd.exe`，Release，mtime **2027-01-02 16:44:23**
- 测试文档：`realtest/docs/wf-feature-test/mc-sample.md`（8 个 Markdown 列表项，中英文混排，含短项 `- four`、`- 七 short`），测后已恢复原文
- 配置保护：`%APPDATA%\YaMD\config.jsonc` 测前测后 SHA256 均为 `1E197FF9D3D6BD842967EE409D4FB412B7E4AE2156180B4009B40918AD1B67C4`
- 截图：`.screenshots/wf-mc-02-alt-drag-preview.png`、`.screenshots/wf-mc-03-alt-drag-rendered.png`（本轮最终构建重取）；目录未跟踪，仅本地留证
- 驱动方式：桌面被其他窗口占满且 SendInput 不能稳定置前，因此用 Python ctypes 将窗口固定到主屏 (100,100)、客户区 1600×1200，使用 `PostMessage` 发送 `WM_MOUSEMOVE/WM_LBUTTONDOWN/WM_LBUTTONUP/WM_KEYDOWN/WM_KEYUP/WM_CHAR`，Alt/Ctrl 用全局 `keybd_event` 设置系统键态，`PrintWindow(PW_RENDERFULLCONTENT)` 截图，`Ctrl+S` 后直接读取磁盘文件核对字节。脚本位于 `build/verify/`（未跟踪）：`mc_launch.py`、`mc_postdrag.py`、`mc_real_b.py`。

## 自动化（最终构建）

- `cmake --build build-release --parallel`：通过
- `yamd_tests.exe --filter TC-MC-`：**35 cases / 8791 checks / 0 failed**（`build/verify/mc-step02.log`）
- `yamd_tests.exe --filter TC-CMD`：5 cases / 1584 checks / 0 failed（`build/verify/cmd-step02.log`）
- `yamd_tests.exe --filter TC-WYS`：41 cases / 8309 checks / 0 failed（`build/verify/wys-step02.log`）
- `ctest --test-dir build-release --output-on-failure`：结果见 `build/verify/after-step02-ctest.log`（本机缺参考浏览器的 `yamd_ac_m9_3` 为基线环境失败，其余见日志）

## 真机走查结果（最终构建实跑）

### a) Alt 拖动、渲染与菜单助手态 — 通过

- 8 行列表中从第 2 行拖到第 7 行同列，松开左键再松开 Alt：6 个次光标落在第 2/3/4/5/6/7 行对应列，主光标在终点行行尾（状态栏“第7行，第10列”）。
- 短行 `- four`、`- 七 short` 正确夹取到自身行尾，没有出现光标跑到上一行行尾的串行。
- 松 Alt 后菜单栏未进入助记高亮/捕获态。
- 走查发现并修复两处真实缺陷：
  1. `yamd_doc_view_column_offset` 对含隐藏前缀标记的短列表项，行首偏移经 `yamd_doc_view_caret` 误映射到上一块行尾，远列目标时光标画到上一行。已在 `src/shell/doc_view.c` 以内容末端参考行做纵向容差筛选；回归用例并入 `TC-MC-016`。
  2. `YAMD_CMD_SAVE` 不在 `app_cmd_preserves_multi` 白名单，真机 Ctrl+S 后仅剩单个光标。已加入白名单并暴露 `yamd_app_command_preserves_multi` 供 `TC-MC-116` 断言。

### b) 多光标输入、删除、Enter、粘贴/复制、撤销 — 通过（按键为 PostMessage/全局键态合成，非物理键盘）

`mc_real_b.py` 全流程退出码 0，逐项 `Ctrl+S` 读盘核对：

| 操作 | 实测结果 |
|---|---|
| 直接输入 `XY` | 6 个光标处同时插入 `XY`（如 `lXYonger`、`fourXY`、`七 shortXY`） |
| `Ctrl+Z` 一次 | 恢复 8 行原文，光标集仍为 6 个 |
| 输入 `X` 一次 | 6 处各得到一个 `X` |
| `Backspace` 一次 | 6 个 `X` 全部删除，恢复原文 |
| `Delete` 一次 | 各光标删除后一字符（`lnger`、`ad`、`four- 第五行…` 等），一次撤销恢复原文 |
| `Enter` 一次 | 各光标处插入换行（`l\nonger`、`a\nnd`、`four\n\n` 等，换行总数 +6），一次撤销恢复原文 |
| 粘贴 6 行 | 按文档顺序逐光标分发 `L1..L6`；一次撤销恢复原文 |
| 粘贴单行 | 同一字符串广播到全部 6 个光标；一次撤销恢复原文 |
| `Ctrl+C` | 剪贴板得到纯文本（本次为 `- 七 short\r\n`），文档不被修改 |

### c) 中文输入法（微软拼音） — 部分通过 / 真实 IME 上屏待人工目视确认

- 自动化 `TC-MC-112` 已覆盖一次 `YAMD_UI_EVENT_TEXT` 提交多个中文字符到全部光标并一次撤销/重做。
- 真机**未**用物理微软拼音完成候选窗上屏验证；真机中文仅通过 `WM_CHAR` 文本提交路径间接覆盖同一 TEXT 分发代码。真实 IME 候选窗跟随主光标、拼音串不内联到各光标、连续输入撤销合并，需人工用微软拼音目视确认。

### d) 源码模式重复 a–b — 自动化通过 / 真机未逐项执行

- `TC-MC-017/018/113` 已覆盖源码模式列映射、Alt 拖动与渲染/源码切换保留光标集。
- 本轮真机时间花在修复并复测渲染态的 a/b，未在源码模式重跑完整拖拽/输入流程，留待人工目视或后续走查补录。

### e) Ctrl+Click、图片放大、偏好设置、切 tab、Esc/点击折叠 — 自动化通过 / 真机未逐项执行

- 自动化覆盖 Esc 折叠、普通点击收敛、白名单外命令折叠、只读和视图切换；真机本轮未逐项操作这些次级流程，如实记录为未完成人工项。

## 结论

渲染态 Alt 拖动、短行夹取、不误触菜单助记、多光标输入/删除/Enter/粘贴分发与广播/Ctrl+C/一次撤销在最终 Release 构建上通过，两处真机缺陷已修复并有回归测试。真实微软拼音 IME 上屏、源码模式完整真机流程及 e 组次级流程尚未人工目视确认，不作“全部真机通过”结论。
