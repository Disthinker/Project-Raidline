# Project Raidline 构建与测试

2026-12-17 更新了候选全量验证、CI 缓存与合并复核说明。

## Windows 支持环境

- Visual Studio：`E:\WorkPlace\VS 2022\IDE`
- Developer Shell：`E:\WorkPlace\VS 2022\IDE\Common7\Tools\Launch-VsDevShell.ps1`
- `VCPKG_ROOT`：`E:\WorkPlace\VS 2022\IDE\VC\vcpkg`
- Preset：`windows-debug`
- Generator/配置/目标：Ninja / Debug / `x64-windows`
- 代码页：UTF-8

在本次工作树的根目录初始化开发环境，保留当前路径。

```powershell
& 'E:\WorkPlace\VS 2022\IDE\Common7\Tools\Launch-VsDevShell.ps1' -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
chcp 65001
$env:VCPKG_ROOT = 'E:\WorkPlace\VS 2022\IDE\VC\vcpkg'
```

## 配置、构建与测试

```powershell
cmake --preset windows-debug
cmake --build --preset windows-debug
ctest --test-dir build/windows-debug --output-on-failure -j 8
```

## 如何只跑一个模块

按 `cmake/RaidlineTests.cmake` 中的源文件找到所属程序，再按用例名过滤。以下命令在已配置并完整构建过的目录中使用，示例只跑固定小镇的建家与读档用例。

```powershell
cmake --build --preset windows-debug --target BaseServiceTests
ctest --test-dir build/windows-debug -R '^HomeFoundingTest[.]FixedTown' --no-tests=error --output-on-failure
```

- 新测试源优先加入同一层、依赖相同的已有程序。各源文件单独编译，每个用例仍由 CTest 单独启动，失败可以独立重跑。
- 有耗时上限的程序标记 `TIMED`，在 `cmake/GameplayTimingTests.cmake` 核对需要独占运行的用例。普通功能用例继续并行。
- 调整分组后，在完整构建目录运行 `ctest --test-dir build/windows-debug --show-only=json-v1`，核对 `--gtest_filter` 没有遗漏或重复，计时用例保留 `RUN_SERIAL`。使用自定义预设时，把示例里的预设和构建目录一并换成实际值。

## 验收前跑全量，验收后核对同一份结果

在 Windows 开发环境和对应工作树根目录运行。使用 Python 3.12 以上版本、Ninja Debug 以及同一个配置好的构建目录，证据目录独立于源码、构建和试玩包。将示例变量换成本任务的绝对路径。构建与检查统一用同一路径拼写，避免目录联接导致 Ninja 的相对依赖失效。

```powershell
$build = 'E:/Raidline/Build/work/<task>/windows-debug'
$proof = 'E:/Raidline/Build/verification/<task>/preflight'
python -B -X utf8 tools/raidline_preflight.py run --build $build --evidence $proof -j 8
python -B -X utf8 tools/raidline_preflight.py verify --build $build --evidence $proof
```

- 在候选冻结时运行 `run`。有独立试玩包时，两条命令都加 `--candidate $package`，仍按原流程核验实际发布依赖、主备档与快捷方式。工具不会运行游戏或复制存档。
- 确认远端主线和授权，提交前与推送前各运行一次 `verify`。从当前主线或刚同步当前主线的双亲合并提交重新冻结，仅允许在该冻结点上追加一次候选提交。核查源码、依赖、构建配置、程序、资源、测试名单与结果。仅说明文字可以补录。发现漂移、漏测、失败或中断，重新冻结并全量验证。
- 正常功能用例按耗时优先级并行。CI 先跑功能组，再单独跑 `raidline_timing`，两组都要与 CTest 发现的完整名单一致。开发机全量仍可使用单次 CTest，计时项保持 `RUN_SERIAL`。

## CI 缓存与复核

双平台使用独立编译缓存。启用前在临时工程检查冷编译、热编译和间接头文件失效。缓存不可用时使用原编译器。服务器的 Debug 构建保留调试信息，MSVC 使用内嵌调试信息，Linux 使用拆分调试信息。不要把含有零条头文件依赖的构建当成有效增量结果。

只有功能组完整通过、独占组完整运行且仅识别到耗时断言失败时，才上传该组失败程序及报告，保留两天。失败如实记录。先诊断，再按授权使用 GitHub 的失败任务重跑。仅紧邻的前次尝试、同一运行、提交、平台和环境可复用，逐个原样运行失败用例。资格不符自动全量，复核仍失败则维持失败。复核结果不产生主线复用证明。

主线沿用范围检查作业的完整检出，比较本次推送前后的 Git 对象，禁用重命名推断，检查迁移前后两条路径。文件数量不再受单页接口限制。只认可同仓、同双亲、同树、同一运行的两平台完整构建、功能与独占计时结果。失败重跑保留的成功任务须与原任务的执行时段、执行器、全步骤记录及原轮次的有效凭证一致。任意关联存疑时退回全量，不下载或执行 PR 程序。仅重跑计时用例不能签发完整凭证。

工作流、依赖或构建逻辑改变，证据不全，或手动派发时，双平台都走全量。仅允许向既有源码列表追加字面量 .cpp 文件，以及在既有测试段新增私有测试源或向同一目标末尾追加字面量测试路径。改目标、调整原顺序和删除源文件不复用。核对实现见 [verify_merge.py](../../ci/verify_merge.py)。各平台再独立核对运行环境，环境变化的平台执行全量。手动触发可强制全量并补充主线编译缓存。

GoogleTest 列举名单的等待上限为 30 秒。该上限只覆盖启动和列举，不改变测试执行时间限制、性能断言或失败处理。

vcpkg 缓存按锁定版本、清单、平台和执行环境区分。旧缓存仅作恢复起点，始终执行安装和校验。Linux 预取当前 libmount 所需的 util-linux 文件，验证原始 SHA512 后才更新下载目录，版本变化遵从 vcpkg。Windows CI 为 RmlUi 关闭阻碍逐文件缓存的预编译头，保留 Debug 和运行检查。冷、热缓存分别看配置、编译和命中率，不能仅凭恢复缓存判定加速。

在仓库根目录运行 python -B -m unittest discover -s ci 和 python -B -m unittest discover -s tools -p "test_raidline_*.py"。新建 SDL 测试更换或销毁外部渲染器前统一调用 App::releaseRenderResources()，不要手列部分纹理。

## 历史验证记录

`codex/core-extraction-alpha-slice-0` 的精确代码提交 `d046753` 在重新配置和完整增量构建后注册 550 个 CTest，550/550 通过。射击/命中/GameplayWorld/GameSession/GameFlow 专项 102/102 通过；GitHub 范围检测、Windows 和 Ubuntu CI 全部成功。真实窗口与手感验收由用户在自动化完成后统一执行，开发代理不自行打开游戏，也不把进程存活冒烟当作人工验收。

`codex/rl-inv-003-ammo-stack-merge` 吸收 `origin/main@c7a3931` 后重新配置并完成 55 步增量全目标构建；RL-INV-003 精确新增行为 8/8、广义库存/鼠标 37/37、全量 CTest 558/558 通过。精确 merge head `0523b3d` 的范围检测、Windows 和 Ubuntu CI 全部成功。

`codex/build-module-foundation` 从 `origin/main@5bbddc3` 重新配置并完成 68 步全目标构建。四个生产库生成成功，31/31 个非 main 业务 `.cpp` 各有且仅有一条生产库编译规则；跨层 focused 133/133、全量 CTest 558/558 通过。最终 feature head `ef66dbd` 的范围检测、Windows、Ubuntu CI 全部成功，PR #56 已以 merge commit `1837928` 进入 main。该迁移不改变可见行为，人工窗口验收不适用。

`codex/content-registry-v1` 从 `origin/main@1837928` 引入锁定的 `nlohmann-json` 3.12.0 header-only overlay，绕开旧 VS vcpkg 对已下线 MSYS2 runtime 的 pkg-config 下载，不更新其他依赖。Windows Debug 重新配置和 70 步全目标构建成功；DefinitionId/Registry/物品/Loot/GameplayWorld/GameSession/GameFlow focused 134/134、全量 CTest 574/574 通过。发布资源逻辑引用与物理文件存在性均由自动化覆盖；Draft PR #57 实现/初始证据 head `3a12385` 的范围检测、Windows、Ubuntu CI 全部成功。本迁移不改变可见行为，开发代理不启动游戏，人工窗口验收不适用。

`codex/core-alpha-persistent-base` 从已包含 PR #57 的 `origin/main@14cf79b` 重新配置并完成 120 步全目标构建。Content/Profile/Inventory/Economy/Base/Persistence/PersistentSession/Input focused 70/70、存档恢复专项 9/9、全量 CTest 601/601 通过，0 失败；精确 head CI 与用户 6/6 真实窗口验收通过，PR #58 已以 merge commit `b1ea3c3` 进入 main。开发代理未启动游戏。

`codex/core-alpha-extraction-loop` 从 `origin/main@b1ea3c3` 创建。领域合同提交 `2d9b96d` 与端到端实现提交 `66f3120` 已通过 Windows Debug 构建；InventoryDomain/RaidLifecycle/AlphaExtractionSession focused 17/17、全量 CTest 620/620 通过，0 失败。PR #59 head `0b495f7` 的范围检测、Windows 与 Ubuntu CI 全部成功。用户使用当前 Windows Debug 可执行文件完成第 8 节集中真实窗口验收，7/7 通过且未报告偏差；开发代理未启动游戏。

`codex/core-alpha-hardening` 从已包含 PR #59 的 `origin/main@ed45baa` 创建。Windows Debug 全目标重建成功；库存/角色返工、Raid 压卸弹、进程退出回滚、奔跑和空栏位快速装备的全量 CTest 645/645 通过，0 失败；最新快捷转移/快速装备 head 等待精确 CI。自动化覆盖 10 局混合结果、至少 3 次重载、三配置/三路线、出击前精确回滚、旧 pending 迁移、双损坏存档、Deploy 保存失败、Raid 动作中断、弹药守恒及快速装备的查询不变性；既有功能 head `db0935d` 的范围检测、Windows 和 Ubuntu CI 全部成功（run `31919983014`）。`Project_Raidline.exe` 已生成但开发代理未启动游戏；最终人工验收由用户执行。

`codex/combat-spread-model-v3` 从已包含 PR #69 的 `origin/main@f593719` 创建。PR #71 第一轮公共 `WeaponFireState` 头变更后重建全部消费者成功；130/130 定向回归、全量 CTest 778/778 和 head `5381a87` exact-head Windows/Ubuntu CI 通过。第二轮 147/147 定向回归、778/778 CTest 与 head `13176d9` exact-head CI 通过（run `32469515548`）。第三轮新增奔跑散布配置后完成 116 步全目标重建、149/149 定向回归、780/780 CTest 与 head `067e024` exact-head CI（run `32471351205`）。第四轮将动态可读半径迁入 simulation 权威弹道抽样并移除 App 160px 截断，再次重建全部头文件消费者；WeaponAim/WeaponFire/GameplayWorld/GameplayWorldRaid/ItemDefinition/AlphaExtractionSession 定向 150/150、全量 CTest 781/781 通过。512-seed 测试证明随机射线不越过准星权威半径且最远样本覆盖 90% 以上。head `77d2826` exact-head Windows/Ubuntu CI 通过（run `32472839747`），用户正常游玩验收通过，并以 merge commit `33da892` 进入 main；开发代理未启动游戏。

`codex/combat-feedback-finish` 从已包含 PR #71 的 `origin/main@33da892` 创建。新增 simulation 射击表现状态和 SDL 客户端火光、短烟、柔边局部闪光及世界 viewport 轻微抖动后，重新配置并完成全目标重建；ShotFeedback/GameplayWorld focused 79/79、全量 CTest 788/788 通过。`Project_Raidline.exe` 已生成但开发代理未启动游戏；exact-head CI 与用户正常游玩验收待完成。

## 按风险选择证据

- 修改纯领域类：构建对应测试目标，跑 focused tests，再跑全量 CTest。
- 修改头文件或类布局：重建所有消费者；不能只看单个测试目标。
- 修改 CMake：重新运行 `cmake --preset windows-debug` 后构建。
- 修改 App/SDL 投影：构建主程序，跑领域/流程回归；自动化与 CI 完成后由用户正常游玩验收，开发代理不启动游戏，也不用进程存活替代验收。
- 修改资产管线：只有艺术包重新授权后，才运行相应 `tools/art_pipeline` 与 `tests/test_phase1_assets.py`；这些命令可能写 QA 输出，运行前先确认边界。

## stale binary 与 MSVC 头依赖

### 本机 vcpkg 工具缓存失配排查（2026-09-07）

PowerShell 版本改变也可能使既有 vcpkg ABI 缓存失效，不一定是 C++ 源码或依赖版本变化。若重新安装相同版本依赖时，旧 MSYS2 runtime 下载返回 404，先检查本机已缓存且 SHA 校验匹配的原生 pkgconf 工具；本次使用 pkgconf 2.3.0 的 `pkg-config.exe` 和配套 DLL，在配置子进程中设置 `PKG_CONFIG`、`VCPKG_KEEP_ENV_VARS=PKG_CONFIG` 后恢复构建。该临时绝对路径不是仓库或 CI 合同，工具不入库；不应升级依赖、关闭未完成的依赖安装或使用旧二进制绕过失败。

CMakeLists 中保留了 MSVC 中文 `/showIncludes` 前缀修正。若出现源码与行为不一致或 `gtest_ar_` 栈损坏：

1. 检查 Ninja 是否记录受影响头文件依赖。
2. 检查目标对象时间戳与编译命令。
3. 重建全部消费者，必要时只删除明确受影响的对象/目标后重建。
4. 重新运行 focused/full tests。

不得把旧二进制结果当作新代码证据，也不得用破坏性清理替代依赖诊断。

## 证据记录格式

每次交付记录：分支与提交、Preset、重新配置与否、构建目标、registered/passed/failed 数、focused tests、启动/真实窗口验收、Windows/Ubuntu CI、未验证风险。
