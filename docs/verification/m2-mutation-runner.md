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
  10 个等价变异被剔除，181 个计分：126 killed / 39 survived / 16 timeout，
  得分 78.5%。
- 为 29 个分配失败 `return 0` 站点（OOM 清单 27 个 + `md_make_link` / extended
  autolink 文本节点）补入白盒逐站点断言 `TC-MD-ALLOC-RET`：每个站点用无注入的
  对照要求返回 1，用定点分配失败要求返回 0。重跑后 OOM 清单 26 个 killed、
  1 个 timeout，另 2 个站点也是 killed。
- 再补 `TC-MD-INLINE-GUARD`（空 Emoji 名、缺失/双定界符、未闭合标签、
  `md_find_text` 越界）与 `TC-MD-BLOCK-EDGE`（HTML 属性扫描、表格行终止、
  尾随空白、`yamd_md_update` 守卫）两组白盒/边界断言。`md_inline.c` 的 13 个
  等价变异（含 3 个新确认的防御边界）被剔除，178 个计分为
  161 killed / 0 survived / 17 timeout，得分 **100.0%**；`md_block.c:1174`
  的 4 个存活变异也被 `***` / `***x` 用例杀死。
- 每批结束都恢复源文件；最终 `yamd_tests` 97/5518 全通过。
- `md.c` 的旧记录在分配注入钩子加入后行号失效，尚未重跑；按现有分文件口径全量约
  77.6%，变异得分达到 70% 门槛，`md*` 分支覆盖率 81.2% 也已达标，AC-M2-5 关闭。

## 重跑基线与“陈旧记录”陷阱（2026-12-12 续）

`md.c` 全量重跑时先遇到一个 runner 层面的坑：结果文件按 `key` 去重，`--results`
指向的旧文件里已有同名 `key` 时，`--skip`/续跑会**直接跳过**这些站点，于是用例
改进后仍读到陈旧的 `survived`。核对方式：

```
python tools/metrics/mutate.py --only '^md\.c:683:25:' \
  --results .box-agent-scratch/verify-683.jsonl      # 单点复跑，1/1 KILLED
```

凡是“改动测试后分数应该变却没变”的站点，都用单点复跑确认，再决定是否相信批量
结果。最终口径只认 `.box-agent-scratch/mutation-final.jsonl`（每次新起文件，
不去重跳过）。

重跑流程（本轮用它把 95 个存活者收敛到 42 个）：

1. 从上一份结果里筛出 `survived` 的 `文件:行`，拼成正则交给 `--only`，
   一次只跑这些站点，新开结果文件；
2. `--mutants` 默认 50，跑超过 50 个站点时必须显式给 `--mutants` 或分两批
   （本轮第一批只跑了 50 个，第二批用 `--skip 50` 补完）；
3. 合并新旧结果时按 `key` 覆盖（新文件优先），再用 `--report-only` 复算；
4. 已确认等价的站点写进 `tools/metrics/md_inline_equivalent.txt` 并附理由，
   分母随之变小——等价判定必须有书面理由，不能按“看起来一样”剔除。

## 第二批：同一条目上多个候选与差分判定（2026-12-12 晚）

再跑那 42 个存活者时又踩到同一类截断问题：`--only` 按 `文件:行` 匹配，但一行
往往有**多个**候选站点（`||` 与 `return 0;` 各算一个），实际命中的是 74–85 个
站点而不是 42 个。`--mutants 60` 只跑了前 60 个，剩下的被静默跳过，看起来像
“这些站点没被复跑”。判断方法：

```
# 用 runner 自己的候选生成器数一遍命中数，再决定 --mutants
python - <<'PY'
import importlib.util, re
spec = importlib.util.spec_from_file_location("m", "tools/metrics/mutate.py")
m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m)
pat = re.compile(r'^md\.c:676:|^md_block\.c:491:')
print(sum(1 for f in m.FILES for (ln, col, old, new) in m.candidates(m.ROOT / f)
          if pat.match(f"{m.Path(f).name}:{ln}:{col}:{old}->{new}")))
PY
```

当前基线（第九轮）：只有一个结果文件 `.box-agent-scratch/mutation-r9-final.jsonl`。
`md.c` 100.0%（99 计分 / 99 killed / 0 survived / 0 timeout，另 7 条等价）、
`md_block.c` 100.0%（347 / 320 / 0 / 27，另 24 条等价）、`md_inline.c` 100.0%
（179 / 162 / 0 / 17，另 12 条等价），三文件计分口径 100.0%（625 计分 / 581 killed
/ 44 timeout）、严格口径 581 / 668 = 87.0%，`yamd_tests` 111 例 / 5948 断言全通过。

第九轮是**零剔除重跑**：先把 `--equivalent` 指向空文件跑满 668 个候选，再据此回填
43 条等价。这样每个键都有落盘状态，“登记过等价”和“真的跑过”不会再混在一起——
上一轮边跑边补清单，被剔的站点恰恰没有实跑行，严格口径的分母因此说不清楚。

**改行数就是改基线**：第七轮给 `md_block.c` 加了两行 `fence_close_end` 赋值，
405 行之后的站点整体下移 2 行，`mutation-final6` 里 23 条等价登记有 19 条键失效
（表现为“新出现的存活者”），必须按新行号重新登记；`md.c` 同理整轮重跑。改完代码
先用 `python tools/metrics/mutate.py --report-only --results <旧文件>` 看一眼
`total` 是否与 `candidates()` 的条数一致，对不上就是行号漂移，别急着相信分数。

最后两条 `md.c` 守卫（`679:64`、`712:26`）是**单点复验**收掉的，没有重跑整批：
改动没有动任何已有行，站点键（`文件:行:列:算子->算子`）全部保持不变，所以
`--results` 指向新文件、`--only '^md\.c:(679:64|712:26):'` 就够。给测试加观测量
时优先保证“不增删行”（新语句并进已有行、新函数追加到文件末尾），否则行号漂移会
让整份结果文件作废，那才是真正要重跑一整轮的代价。

把已登记等价的站点再跑一遍是有意义的例行检查：`--equivalent` 指向一个空清单
（`.box-agent-scratch/equiv-empty.txt`）再用 `--only` 限定行号，就能验证“这些站点在
新用例下是否仍然存活”。第九轮干脆整轮都这么做（零剔除），43 条等价因此全部有
`survived` 落盘；如果哪天其中一条被新用例杀掉，等价清单就该删掉那一行。
剔除清单只影响计分，不该让站点缺失实跑记录。

存活者的判定不再只靠“再跑一遍测试集”，而是差分：`mddiff.exe` 对 113 例语料
（`.box-agent-scratch/diffcase.txt`）同时输出语法树 dump 与 HTML，基线保存后逐个
变异重建、比对。`diffsearch.py` 负责打补丁/建库/比对/还原，`exp.py` 用来对单个
变异做定向实验。两个安全细节：

- 打补丁前把源文件复制到 `diff-orig/` 并写 `diff-inflight.json`，下次启动先还原；
  被强杀时不丢源文件（本轮 `TaskStop` 打断过两次，靠这个机制恢复）。
- **不要在差分搜索运行期间手工改/编译源码**：两个进程同时打补丁会互相踩，
  被还原的那个进程会把变异写进“基线”里。
