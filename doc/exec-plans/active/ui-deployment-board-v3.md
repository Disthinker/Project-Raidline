# 对局出击 · RL-UI-DEPLOYMENT-BOARD-v3

2026-12-12。用户在本 UI 线程要求方向选定后完成原生动态页，指定「选完图以后，请玩家确认配装，确认配装之后显示与地图相关的情报、地图之类的是否装备」，对三稿明确回复「验收通过」。这确认了 v3 方向。未验收原生候选，未授权本线程改动桌面入口或发布。v1 已退回，v2 的单独整备提醒已撤下。

## 交付边界

基线 origin/main 31275bd70da0b5c28d10b67693adefdb41635215，PR 241 已合，基线 CI 通过。工作树 codex/ui-deployment-board-v3。登记 ui-deployment-board-v3，仅新增 src/ui_deployment_board、ui_deployment_kit、ui_deployment_scene、ui_deployment_paint 的头文件与源文件、tests/test_ui_deployment_board.cpp 和本记录。保留原出击页，交给主控完成 App 和 CMake 接线。无新增游戏素材文件、清单、三方依赖、存档字段或玩法改动。程序绘制采用已选定的 v3 像素场景与既有字库和图标。

选图可查看简报或进入整备。装备、胸挂和背包读当前角色，取消配装参考。整理仅返回现有容器间移动意图。确认配装后才允许选择地图相关情报，保留原有即时购买、撤销选用、永久室内图纸与风险确认边界。未持有先审价，提交后以新投影为准。保持地图、编队、失物和区域入口。1280×720 布局，整备两列起点 80 和 400，上下标题 140、376，容器与快捷栏从 176、412 开始。情报每行 108，名称左对齐，持有数和携带状态分别居中。画笔按中文与英文实测宽度适配。选择与命中共用坐标。

## 验证与撤回

独立构建 SDL 专项模块与测试，真实内容数据驱动验证顺序、输入、交易失效、库存及回退，单独渲染对照。联调时还需检查共享路由、焦点、游戏投影刷新、异步提交及真实存档。撤回可直接取消本任务入选，主控保留原页面和固定入口。


## 原生模块交接 · 2026-12-12

本次为独立 UI 模块，角色 ui-designer。任务 ui-deployment-board-v3，版本 RL-UI-DEPLOYMENT-BOARD-v3，用户直接验收对应 E:/美术资源生成/output/ui-deployment-board-v3/index.html。未将这次验收扩展到后续游戏包。工作树 C:/Users/Administrator/.codex/worktrees/ui-deployment-board-v3/Project Raidline。脚本以工作树的 10 个增量文件封存，未提交、未推送、未申请合并。指纹以共享队列的冻结条目为准。

### 主控接线

1. CMakeLists.txt 的 raidline_sdl_client 与原 ui_base_deployment_presentation 并存登记四对 ui_deployment_{board,kit,paint,scene} 源文件。cmake/RaidlineTests.cmake 同 UiBaseDeploymentTest 添加 raidline_add_tests(UiDeploymentBoardTest raidline::sdl_client SOURCES tests/test_ui_deployment_board.cpp)，MSVC 沿用 /bigobj。新源文件有完整性检查，联合树应先补齐目标清单再配置。专业树尚未进行这一步，独立测试不代表 CMake 已可产出新版游戏。
2. src/app.h 中持有单个 UiDeploymentBoard。渲染器和素材目录就绪时 init，销毁渲染器前 release。进入、关闭 RaidGate 与更换角色时随 resetBaseDeploymentUi 调 reset。资源接入失败使用原出击页。UI 为 SDL 原生绘制，复用 assets/ui/fonts/fusion-pixel-12px-proportional-zh_hans.otf、assets/ui/field_kit/slot-guides.png 和物品目录现有贴图。Art.item 接实例 ID 和边界，找不到返回 false，由 Art.guide 绘制相应剪影。无额外运行时或美术依赖。
3. src/app_ui_base_deployment.cpp 继续使用 refreshBaseDeploymentUi 的真实投影。同一角色和版本生成 projectUiDeploymentKit(profile, content, language)，以 {deploymentProjection_, kit, deploymentUi_, 短时本地化反馈} 组成 View。每帧 draw(view, art, elapsedSeconds)。切页清除已过期回执。画布 1280×720，缩放沿用宿主坐标变换，画面叠化 155 ms、地图 190 ms。不支持目标纹理时回退为直接绘制。编队面板沿用原渲染和操作，覆盖层独占输入。
4. 在原 App::handleBaseDeploymentEvent 的状态、焦点、保存与拦截检查之后分流。主页面只调用 board.pointer，保留现有编队子面板。窗口失焦、进入覆盖层、取消指针捕获时调用 cancelPointer。src/app_base_update.cpp 中将非重复的确认、返回、方向、焦点和地图索引键交给 board.key，保留原背包和编队快捷键，不允许旧快捷键再直接出击。按下、松开、离散键和操作回执均须刷新投影。一个输入只分发一次。
5. 将旧 handler 从 const auto control = hit->control 开始的业务处理提为公共分发，复用 Result.action 的稳定地图 ID、情报类别或图纸 ID。换图原有分支清空所选情报和寻回目标，同图后退保留。如 Result.clearWarning，清除 deploymentWarningArmed_ 和确认键。Deploy 只进 App::handleBaseDeploymentConfirm，保留一帧一次、库存落盘屏障和风险二次确认。原有 profile 交易未结束时禁止重复提交，成功后按游戏回执刷新。购买流程继续走 App::handleRaidIntelligenceSelection 或 handleRaidInteriorIntelligencePurchase。前者成功后由 App 选用，后者永久解锁。
6. Result.move 只表示胸挂和背包间或内部整叠移至空位。先用最新库存查询，再用现有带版本约束的库存服务提交，失败显示服务回执，不手改投影或存档。装备区只读，详细穿脱仍由原背包负责。Result.feedback 为本次阻断的本地化短反馈。回执可能替换 profile，不得保留此前引用。

### 独立验证

- 验证目录 E:/RaidlineBuild/verification/ui-deployment-board-v3/native。代码主线基线与本轮增量分别验证。windows-debug-local 基线配置和 UiBaseDeploymentTest 构建在新增文件前完成，60/60 通过，见 base-regression.log 与 old-tests.xml。
- 使用同一基线的 MSVC、SDL、游戏静态库和测试依赖，由目录内 compile.ps1 直接编译四个新源和专项测试。12/12 通过，见 native-build.log 和 native-tests.xml。覆盖占格、整叠移动、异尺寸与失效拖动、丢失输入、换图、确认、余额变化、购买与图纸、风险取消和覆盖层。验证的是 UI 输出和独立领域命令，没有模拟一次正式游戏验收。
- 复核可在该工作树 VS x64 开发环境下运行验证目录的 compile.ps1。设置 SNAP_FRAMES=1 再运行 compile.ps1 -Capture，可从 capture.cpp 在 SDL 软件渲染目标中逐帧导出。使用隔离的内存角色与正式内容，未读写玩家进度。编队、区域、失物等返回宿主的动作仍待联合复测。录制演示的风险待确认标记由验证程序提供，未启动对局。
- 旧版取自 ui-raid-loot-v1 的隔离游戏截图 E:/美术资源生成/output/ui-deployment-board-v1/before.png。此处用于同一地点的版式对比，人物装备来自不同的测试样例。新界面关键帧 map.png、kit.png、kit-after.png、intel-none.png、intel.png、intel-two.png、plans.png、purchase.png、warning.png。中文 960×540、1280×720、1366×768、1920×1080 和英文 1280×720 分别输出整备、情报两页，未覆盖系统 DPI、硬件渲染器与运行时窗口动态拖缩。可乐从背包移至胸挂后，背包占用 7→6，胸挂 3→4，负重保持 12170 克。
- 录制输出 native.mp4 为 1280×720 H.264，955 帧，60 fps，15.92 秒。ffprobe 核对媒体参数，ffmpeg 完整解码通过。以固定步长录制，不能据此判断游戏帧率。验证脚本、媒体和日志指纹在同目录 evidence.json。

### 联合试玩验收范围

仅主控完成接线、回归和入口交付后，使用桌面 Project Raidline Debug。当前仍保护 ui-raid-loot-v1，未切换目标、参数、隔离档或玩家存档。

1. 从基地出击口选择边境交换站。切图时查看地标和场景，确认本页不出现配装参考。
2. 选择整备。核对身上装备和两套随身容器，移动一件物品，核对占格、物品位置和负重。返回或失焦不会误出击。
3. 确认配装。只在此时显示情报持有数和携带勾选。对比全不选、多选、价格确认与撤销。永久图纸单独核对，同图返回保留，新地图不继承。
4. 从随行情报选择出击，验证原有保存屏障、风险取消与再次明确确认。再测编队、区域、失物、英文、窗口切换和持久化。仅当游戏包和用户复验一致才可记录本次集成验收。
