# 七线程协作中的游戏仓库登记

本表仅列五个仓库角色。音频和敌人设计在支持区交接，游戏接线由主控负责。

**RL-MULTI-THREAD-INTEGRATION-v1** · 各专业同时开发，主控按依赖选择就绪任务，统一集成、切换桌面和交付。用户可以继续在任一专业会话提出需求和验收对应作品。核对[线程与角色](THREADS.md)及[游戏指令](../../AGENTS.md)后执行。

## 谁写什么

| 负责人 | 允许登记的路径或任务 |
|---|---|
| 主控 | 核心玩法、共享头文件和事件接线、存档合同、构建、全局状态、联合验证和交付 |
| 策划 | 只读查询队列与现状，给出优先级、依赖和可玩标准 |
| 美术主控 | 获批版本的 `assets/` 子路径、`art/ASSET_MANIFEST.yaml`，指定的 `src/art_*` 和 `tests/test_art_*` |
| 特效设计 | 指定的 `src/vfx_*`、`src/*_vfx.cpp` 或同名头文件及对应 `tests/test_*` |
| UI 设计 | 指定的 `src/ui_*`、`tests/test_ui_*`、获分配的 `assets/ui/` 下 RML、RCSS |

每个执行者写自己的 `doc/exec-plans/active/<task>.md`，将它列入登记范围。共享文件如 `src/app.h`、`src/app_events.cpp` 和 CMake 由主控写。所有权之外的接口先交给主控，协商输入、输出与测试。临时协作者沿用委托方的范围，不能另领持久角色。美术资源和清单仍需对应的生产、发布授权。

**只对游戏仓库的写入登记。** 离线审稿、原型和只读分析继续按原授权进行。在制分支、已在途的交付、旧档和原入口保留，禁止借升级重置他人工作。旧任务下次进入游戏写入或交接时，由原负责人在安全边界补登记。

## 开工与交接

在任务自己的 Git 工作树内运行。旧工作树尚无脚本时，使用下面的本机固定路径。检查器从当前目录识别 Git 工作树，从自身同版的线程表核实会话。新机器合入后使用仓库内的 [脚本](../../tools/raidline_integration.py)。

```powershell
$gate = 'E:\WorkPlace\Projects\C\Project Raidline\tools\raidline_integration.py'
python -B -X utf8 $gate status --scan
```

1. 查用户真实授权、实际分支、HEAD、主线 CI 与依赖。以最新已验收主线为基础建立独立 `codex/` 工作树，按仓库约定执行 `git fetch origin main`。先看扫描项，核实重叠是否属于仍在开发的任务。其他目录有旧差异不能直接判定正在使用，也不能据此清理。
2. 下例为 UI 线程的命令示例。用实际任务、版本和路径替换示例。只登记具体相对路径或专用子目录，不传通配符。依赖已合入的提交可追加 `--requires <40位SHA>`。从首次写入到交接只有一个写者。

```powershell
python -B -X utf8 $gate start kit-ui --version RL-KIT-UI-v1 --owns src/ui_kit.cpp tests/test_ui_kit.cpp doc/exec-plans/active/kit-ui.md
python -B -X utf8 $gate check kit-ui
```

3. 开发者按原计划完成定向测试，在原任务记录写清证据、仍需主控接入的接口、验收范围和回滚点。交接时运行下列命令并停写。程序包可追加 `--package <独立包物理目录> --profile <独立档名>`。将任务、版本、基线、输出指纹及证据位置交主控。不要把输出指纹再写回已冻结的文件。

```powershell
python -B -X utf8 $gate queue kit-ui --evidence '实际专项测试记录路径及结果'
```

## 主控集成

先从 `status` 挑选无冲突的已冻结项。独立项不等齐，有依赖的项先合入前置或同批集成。已进入主线的依赖按 SHA 核实。联合项按下例重复 `--include`。使用另一棵独立工作树，原稿保持冻结，不把其他未验收工作混入。

```powershell
python -B -X utf8 $gate start joint-kit --version RL-JOINT-KIT-v1 --include kit-ui --owns CMakeLists.txt src/app_events.cpp doc/exec-plans/active/joint-kit.md
```

主控按清单引入原模块，再补共享接线。执行 `check joint-kit` 核对每条交接差异，缺件、删除未生效或字节变化都会失败。若接入必须调整原模块，先核实影响，由原负责人改版再冻结。无需因例行技术问题重复索要已给的批准。发生实质变化需重新验收对应版本。

先做联合回归和隔离存档验证，再封存程序。以下使用 PowerShell 变量代表实际路径、档名和日志。纯指令维护可省略包和试玩步骤。

```powershell
python -B -X utf8 $gate queue joint-kit --evidence $log --package $package --profile $profile
python -B -X utf8 $gate check joint-kit
```

每次交付前核对 `check` 的冻结指纹和人工验收记录。按既有授权决定提交、推送、PR 与合并。代码推送前全量 CTest，合并前核实 PR 最终提交的 Windows 和 Ubuntu 检查。主控合入后确认远端及回滚、清理可重建中间物，在原任务记录留证。只读界面图、离线样片、专项试玩、联合候选分别标识。

## 桌面只交给一人

主控先运行 `status`。已有在验版本用 `protect <task> --evidence <入口归属依据>` 登记。保护期间其他任务可以构建、入队和测试，不能预约替换。核实原任务已允许让出入口、回滚程序独立、保存进度有效后，主控以 `unlock <原任务> --evidence <依据>` 解除。原任务、路径或指纹不符时先查明变化。

```powershell
python -B -X utf8 $gate reserve joint-kit --expected $oldExeSha256 --evidence $authorization
python -B -X utf8 $gate before-switch joint-kit
# 主控确认成功后，按已获授权的交付步骤原位切换唯一快捷方式。
python -B -X utf8 $gate after-switch joint-kit
```

只允许主控执行入口操作。预约要求新旧运行目录分离。切换前复查旧目标、参数、快捷方式和候选，回读确认新程序、工作目录与独立档。回读失败立即停止交付，核实实际版本再恢复原入口；回读通过后新版本自动受保护。实际进度文件与快捷方式不由检查器写入，用户手动试玩。

## 检查边界与恢复

- 命令失败返回非零，停止当前交接，不阻塞无关任务。登记和交接核对远端与本机跟踪的 main，离线只能看本地状态。基线前移时保留快照，核实差异，先撤回旧登记，安全同步或另建工作树，重新登记和验证。不得强制覆盖、跳过失败或代用户批准。
- `leave <task> --evidence <原因或交付记录>` 只释放登记。先释放已完成或撤回的联合任务，再释放所引用的子任务。仍占用桌面的任务先处理保护。已封存任务发生变化时按新版重新入队。
- 同一 Git 仓库的工作树共享 `git rev-parse --git-common-dir` 下的 `raidline-integration-v1/queue.json`。它是本机协调索引，原 [ExecPlan](../exec-plans/PLANS.md) 留存授权与历史。写入使用互斥文件和原子替换。异常退出时主控核对 busy 所记进程、备份索引、确认无人写入后才处理残留锁。不同克隆、不同电脑和未登记旧分支不自动互锁。
- 脚本核对 Git 改动、依赖、内容清单、Windows Debug 文件和主备档基本结构。它不能判断玩法是否等价、代替真实读写回归或证明用户授权。角色限制在协作命令中生效，未安装全局 Git 钩子，也不拦截外部手工操作。
- 修改检查器后，在包含脚本的仓库根目录运行 `python -B -X utf8 -m unittest discover -s tools -p 'test_raidline_*.py'`。测试使用临时仓库和模拟桌面，不发起真实发布。
