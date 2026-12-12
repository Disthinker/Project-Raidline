# 局内搜索与翻找 · RL-UI-SEARCH-RUMMAGE-v4

2026-12-12。用户已验收离线设计并指示「验收通过，请接入游戏」。本记录限 UI 原生模块和专项测试，联合游戏待主控集成和实机复验。对应设计文件 E:/美术资源生成/output/ui-search-rummage-v4/Raidline-Search-v4.html。

## 范围与基线

以 origin/main e7fa503f66829abc238de33643612a06933dcb3d 为起点。独立分支 codex/ui-search-rummage-v4，路径通过固定目录的协作脚本登记。只改 UI 文件和专项测试，不改共享接线、存档、正式资源或验收入口。回滚时由主控同时撤下调用与模块，独立候选不改原版。

- 白色折角落在可见容器前沿及门槛外。仅对本帧可见目标绘制。多目标合并为一个无底板列表，按键、动作与名称共用 18 号像素字体与基线，白色未搜、暖金选中、灰色搜完。靠边时避让角色及边界，过长列表随选中行滚动。
- 开锁、撬锁和失败采用真实状态回执，铁丝无底板。单件翻找不画进度条。未知物品按完整占格绘制、按当前页裁剪，活动格使用固定 20×20 空心放大镜。统一局内右侧托盘，保留来源标题、左侧装备、背包位置和翻页操作。
- 共享游戏逻辑须持有可操作目标、工具资格、解锁成败、物品身份与辨认状态，并在查看及转移处校验。自动逐件，中途关闭只清零正在搜的单件，已完成与主动放入的保留，不允许通过快捷键或悬停提前得知物品。

## 验证

检查目标切换和消失、屏幕边缘、中英文、开锁及失败、物品占位与裁剪、减少动效、SDL 状态恢复及各类容器托盘一致性。正式验收仍须在游戏内走过滚轮选择、开锁失败后重试、翻找到一半退出、重新开箱、放入和取走的过程。

## UI 交接

真实授权来自本 UI 线程的 v4 审稿后原话。工作树 C:/Users/Administrator/.codex/worktrees/ui-search-rummage-v4/Project Raidline，任务 ui-search-rummage-v4。固定目录 E:/WorkPlace/Projects/C/Project Raidline/tools/raidline_integration.py 记录独占范围，指纹以队列为准。

已实现 src/ui_raid_search.h 的选择与显示接口、src/ui_raid_search.cpp 的文字与布局、src/ui_raid_search_marks.cpp 的像素绘制。UiFieldCanvas::drawLoot 继续接收来源，复用一张钢制底图。ui_field_ledger.h 去掉局内箱体分支，基地账册与随身袋绘制保持原样。缩小可用空间时优先减行，滚轮移动后选中行保持可见。页边只裁剪完整占格，不重造物品边界。

### 主控接入点

- 在 CMakeLists.txt 的 raidline_sdl_client 下登记 src/ui_raid_search.cpp、src/ui_raid_search_marks.cpp 和 src/ui_raid_search.h，在 cmake/RaidlineTests.cmake 的 RaidUiTests 加入 tests/test_ui_raid_search.cpp。先重新配置。未接线时仓库的源文件唯一归属检查会主动阻止完整构建，日志见 native-build.log。本 UI 工作树没有修改共享构建文件。
- 在 game_session_raid_interactions.cpp 及所属规则层提供当帧各可见目标的稳定 ID、合法动作、缺件提示、已搜状态及进度。普通容器即开，钥匙与工具按锁规则产生独立动作，禁止用工具的锁不产生撬锁行。撬锁失败保持上锁，重新按下从零开始。钥匙 2 秒、撬锁 4 秒、失败反馈约 0.79 秒以及五档 0.30/0.45/0.60/0.85/1.20 秒为 v4 样例；样稿的 33% 失败率不代表正式数值。工具物品与来源、锁资格、分档和概率由主控核准。
- 在 app_events.cpp、app_update.cpp 中，在世界交互有焦点时才给 ui_raid_search::select 传递滚轮步数。输入列表按距离与稳定 ID 排列，相同目标的动作相邻。Choice 按目标与动作双重匹配。选中不是执行许可。失焦、离开范围和切换空间须清理长按及旧反馈，旧按下不能自动转交新对象。背包、地图、轮盘、入口操作沿用已有优先级。
- 在 app_raid_scene.cpp 的 renderAlphaRaidLoot、renderRaidSpacePortal 以当前世界视口提供物体框、玩家框和可见区域，制成 Row，名称先本地化。对合法可见的容器和门槛外落点逐个调用 drawGroundMark。同一目标多个动作只画一次。不能穿透视野或透过遮挡显示标记。信息层只调用一次 drawWorld，保留原实体，替换重叠的旧文字与旧 HUD 条。Feedback 使用真实时长和结果，保持失败时原目标，并传入减少动效选项。
- 场景容器打开后按本局稳定物品身份顺序辨认。关闭或失权不继续后台计时，保留已辨认的物品，取消当前单件时间。存入与移动成功后保留已知状态。空箱和全部已知的容器直接灰显，再次打开不重复。单件进度不显示百分比。
- 在 app_field_kit.cpp 的物品循环中，在 renderFieldKitItem 和 accentItem 之前对未辨认物品调用 drawUnknown(renderer_,item.bounds,c,active,elapsed,reducedMotion) 并跳过正常绘制。保留几何和占位，不暴露图标、数量和信息。app_profile_render.cpp 的回退格区、app_inventory_layout.cpp 的命中、app_inventory_presentation.cpp 的悬停、app_inventory_actions.cpp 的右键、快捷转移与自动合堆须同步过滤，领域查询与执行端也必须校验。已知物品继续可取放。失物回收、特殊容器的真实权限仍由原规则控制。

## 实测记录

2026-12-12。独立构建目录 E:/RaidlineBuild/work/ui-search-rummage-v4/windows-debug，Windows x64 Debug，项目 windows-debug-local 本地预设。固定安装脚本默认目标已被其他任务占用，因此改用本工作树专属预设，复用已安装依赖，未重绑共享输出。基线客户端静态库编译成功。原生新增模块及托盘修改用同一环境独立编译、链接专项与既有测试，未绕过主工程的归属检查用于发布。

证据目录 E:/RaidlineBuild/verification/ui-search-rummage-v4/native/。native-tests.xml 中 10 项通过。regression.xml 包含这 10 项和既有场景容器、封存箱、遗物与最终容器界面共 32 项，全部通过。compile.ps1、regression.ps1 供复核。独立测试用 SDL 软件绘制，1280×720、1366×768、1600×900、1920×1080 分辨率，另有英文与窄视口。native-ui.mp4 记录原生绘制和预置状态，使用 v4 布景及既有左侧布局参照，非正式实机录屏。系统 DPI、真实游戏规则、共享事件接入、联合回归及用户实机验收尚未完成。未更改入口、启动游戏、写入用户存档、提交或推送。

