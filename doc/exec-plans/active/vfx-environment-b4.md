# B4 · 环境风场、飘散杂物、室内浮尘与光束

## 接管记录

- task_id `RL-VFX-ENVIRONMENT-RESUME-v1`，队列名 `vfx-environment-b4`，plan_version `RL-PRODUCTION-RESTART-v1.0`，专项 `RL-VFX-ENVIRONMENT-RESUME-v1 / B4`。state 为实施中，专业模块与独立验证完成，待主控集成。
- request_id `PLAN-RESTART-VFX-20261215-01`，占位纠正 `PLAN-PLACEHOLDER-VFX-20261215-01`，role `vfx-designer`，专业线程 `01a224b4-6eca-7be2-b30f-ebe775c9c50a`。
- baseline `b3f1e8ebf36964a3074ed7571d4ec95383fd6d80`（#243），分支 `codex/vfx-environment-b4`，独立工作树 `C:/Users/Administrator/.codex/worktrees/vfx-environment-b4/Project Raidline`。仅依赖该基线，与 B3 r3 试玩候选和商店分开。
- approval_source 为策划会话 `019feff4-477c-75c2-bf31-3f09ff1e3891`，2026-12-15 联合任务书 turn `01a27532-8b41-7ab3-8601-a5dff535f986`，用户 turn `01a27547-9b3c-7d21-8e78-de0ebc87354b` 原话「批准」。本批专项仅含 B4，主控安排共享接入。
- 用户 turn `01a27550-fdf1-7b81-aa92-b3f2d920e9e9` 明确占位边界。边境交换站、交易所办公室、货运装卸间均为【开发实验占位场景】。本轮只验通用功能与资源，示例名、点位、布局、灯位、剧情、截图都不构成正式设定。
- 专项目录 `E:/美术资源生成/output/raidline-vfx-integration-plan-v1/b4-20261215/`，下文文件名均相对该目录。candidate_id 以队列 `frozen.json` 和回检 `checked.json` 的七文件内容指纹为准，外部索引 `handoff.json`。游戏候选及 accepted_candidate_id、acceptance_source 均无。未提交、推送、合并、部署或改变存档。
- pending_request 为主控 `01a0ddf7-3cbe-7403-8f5b-92e2a0cab9ad` 按上列首轮四元组读取队列及本文，决定联合接线时点和试验点位。未代主控确认已接线。

## 交付边界与依据

依据 `E:/美术资源生成/output/raidline-vfx-integration-plan-v1/` 下的接入方案与 inventory。两份原始 review 为离线视觉验收，保持源文件、样片与已有素材不变。

- `raidline-wind-debris` 的 wind、litter、haze。wind-debris-v1-60fps.mp4 SHA-256 为 `0ddc5df5c896d16764bc658818d60ce9a0d4535fc2db3627cda5c45d92b519e4`。
- `raidline-sunbeams` 的 daylight、torch、motes。indoor-dust-v1-60fps.mp4 SHA-256 为 `8e2dc43a6ee8334d342ccfcc5f6bb7e6976c5c762c06b0bd594ed5e855d4909d`。
- 交接范围仅 `src/vfx_wind.h`、`src/vfx_wind.cpp`、`src/vfx_motes.h`、`src/vfx_motes.cpp`、`tests/test_vfx_wind.cpp`、`tests/test_vfx_motes.cpp` 和本文。演示底图与验证程序不进入游戏资源。
- 效果只读当前空间、环境风速、几何、灯和观察结果。无领域写入，不增加视野、听觉、照明判定、烟幕密度、天气、碰撞、物品或存档。B3 继续待复验，不启动 B5 或破坏规则。

## 主控接线

1. 主控在独立联合工作树按冻结清单引入四个源文件与两份测试，将源和测试加入对应 CMake 目标。App 每个活动空间持有一组 `VfxWind`、`VfxMotes`。共享构建、主循环、场景和调试入口归主控。
2. 复用 `app_world_presentation.cpp` 的 `App::samplePlayerMuzzle` 已取到的风速和当前墙门几何，更新位置放在武器提前返回前，核实徒手也能更新。每个世界步只调用一次，dt 为游戏秒。稳定空间键用当前活动空间 ID 并区分基地、室内与局内，门开合只刷新几何和光源。换空间清理不活动的一侧，离局、重置和开发靶场重建时均 clear。暂停传 0 或跳过更新。
3. 室外调用 `wind.advance(space, dt, meanWind, ordinaryRegion, walls)`。取同一帧烟雾有符号的 X 风速，单位为世界单位每秒，正向向右，输入限幅 ±48。室内判断独立于风速，基地用 townRoom 状态，局内用 inOutdoorRaidSpace。沿用烟雾气流函数，各材质滑移、翻转、鼓起和落地各异。固定步 1/120 秒，单次最多补 0.1 秒。普通相机周围最多 56 件与 48 个扬尘粒子，亦可用 reset 注入固定测试种子。只做近景池，远离后可再分布，无跨空间持久性。
4. 室内调用 `motes.advance(space, dt)`。用固定世界位置和空间时钟生成漂移，相同时间的多束光照到同一群尘粒。传 `Aperture{start,end,direction,reach,power}`，起止点在室内净空侧，方向指向室内，power 为含日照的 0 至 1 透过量。关门立即移除，开门按净缝缩放，窗格分段。每视图最多 6 个有效透光段，每段最长 256，射程上限 480。另传 `Lamp{origin,direction,groundDistance,reach}`，取自 uiFlashlightAim 和实际灯程，关灯传空。原手电负责地面光，本模块只补空气与光点。
5. #243 尚无统一的窗孔与太阳投射方向。没有可靠数据时传空 openings，只保留手电。不得从入口触发范围、可交互框或阻挡物外形推断窗户。主控可提供明确的测试透光段与实际门状态，所有样例点位保留占位标识。二维阻挡轮廓保守截光，不推算箱体三维高度。窄遮挡附近可能提前收光。
6. 每视图用当前世界矩形、最新 RaidSpaceBlockerIndex 和可见性回调。室外 `wind.draw(renderer, view, walls, visible)` 放在 fieldPixelEffects_.drawGround 后、角色与环境光之前。室内 `motes.draw(renderer, view, walls, visible, openings, lamp)` 放在手电地面光后、视野遮罩之前。局内使用当前 UiRaidVisibilityV6::visiblePoint 或该视图真实观察规则，不能把空回调用于有遮挡的玩法视图。室外用落点筛选并按墙体裁剪，光带用截断网格采样，尘粒逐像素检查。
7. 共享落点见 `app_raid_visibility.cpp`、`app_base_scene.cpp`。核对 `app_weapon_optics.cpp` 与 `app_raid_smoke.cpp` 重绘，不在同一遍叠画，不在镜内重推时间。切空间与重置核对 `app_update.cpp`、`app_developer_range.cpp`。不改既有烟幕风速或瞄镜逻辑。

## 专项验证与复验条件

- 执行 `pwsh -NoProfile -File "E:/美术资源生成/output/raidline-vfx-integration-plan-v1/b4-20261215/verify.ps1"`。Windows x64 Debug，独立 B4Check，链接 #243 的几何、视野和手电实现。复跑前复制验证目录并指定新的独立构建目录，保留封存证据。未运行玩家游戏。
- `tests.xml` 16/16，含 13 项随包回归、2 项场景抓帧、1 项成本采样。见 `对照.html`、`captures/capture.cpp`、`captures/check-*.png`。底图取自旧离线布景的无特效层，344×232，街道不含旧井盖。核对最后一次局部遮挡优化前后 23 张 PNG 哈希一致，留证 `before-local-cull/frames.txt`。
- 同一组 25 件纸片、落叶与薄袋，直街和墙角各推进 900 帧，步长 1/60 秒。直街最高停积 0，墙角第 400 帧停积 9，改向后第 900 帧归零，两边始终保留 25 件。反向风由测试输入，当前 F8 不承诺负风档位。停风允许自然落地，暂停冻结。
- 室内在 134/60 秒固定尘粒，门关闭、10 单位缝、65 单位全开的新增像素依次为 0、1138、5800。使用原手电向上与向下扫，关灯恢复底图。覆盖薄墙、远离障碍物、视野全遮、局部裁切、换空间、重复绘制、1.0 / 0.8 / 0.9 投影与输入上限。
- `performance.cpp`、`performance.txt` 记录 D3D11 1280×720、41 个测试障碍、30 帧预热及各 180 次采样。模块 CPU 更新至 SDL_FlushRenderer 的 P95，常风 0.377 ms，强风 0.397 ms，手电 0.665 ms，门光与手电 0.762 ms，双视图门光与手电 1.388 ms，六段窗光与手电 2.382 ms。无 GPU 同步，不含整帧或复杂场景的成本。早期诊断仅用于调优。
- 待主控联合验证构建与回归、F8 原速手感和 F9 整帧成本，随后用户复验。重点看正常风与强风、贴墙停积、门开关断光、灯扫过同一群尘粒、普通视图与镜内位置、暂停、切换空间和烟幕隔离。不得用本次专项通过替代游戏验收或主线 CI。
- 回滚只在联合树移除 B4 的构建和共享调用，释放两组临时状态，保留冻结原稿与既有 B3 桌面。无存档迁移。
