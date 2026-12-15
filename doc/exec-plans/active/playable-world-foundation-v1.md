# 通用箱体与环境 · 首轮接入准备

**【开发实验占位场景】边境交换站、交易所办公室、货运装卸间。** 只用这条路线验证通用箱体、交互反馈和环境表现。名称、布局、坐标、布景、剧情均不定稿。依据为 `PLAN-PLACEHOLDER-MAIN-20261215-01` 与策划会话用户原话 `01a27550-fdf1-7b81-aa92-b3f2d920e9e9`。占位清单由策划维护。

2026-12-15 上海时间。主控 `01a0ddf7-3cbe-7403-8f5b-92e2a0cab9ad`，首轮主控准备件已验证，联合接入待专业专项验收。接入准备与游戏候选分开记录。

- request_id `PLAN-RESTART-MAIN-20261215-01`，task_id `RL-DEV-PLAYABLE-WORLD-FOUNDATION-v1`，plan_version `RL-PRODUCTION-RESTART-v1.0`。
- baseline `b3f1e8ebf36964a3074ed7571d4ec95383fd6d80`，已核对远端 main 与 #243。工作树 `C:/Users/Administrator/.codex/worktrees/playable-world-foundation-v1/Project Raidline`，分支 `codex/playable-world-foundation-v1`。
- approval_source 为策划原会话 `019feff4-477c-75c2-bf31-3f09ff1e3891`。已回读联合任务书 `01a27532-8b41-7ab3-8601-a5dff535f986` 和用户 `01a27547-9b3c-7d21-8e78-de0ebc87354b` 原话「批准」。首轮限定主控准备三箱与室内外环境联验，专业专项验收后合流。
- 登记 `playable-world-foundation-v1`，start 和首次 check 通过。主控只写本记录、`src/frontier_scene_projection.h` 和现有 `tests/test_raid_search_session.cpp`、`tests/test_raid_search_locks.cpp`。主控负责后续共享接线和交付。此阶段不占用 B3 的 App、GameSession、构建或 CURRENT_STATE，不写专业包。
- candidate_id、accepted_candidate_id、acceptance_source 均无。B3 r3 `b5024c1019fe` 受保护，商店 v5 `8a6adbd3b6cd` 继续独立封存。保持原档、回退版和入口。无开游戏、切桌面、提交、推送、合并权限。

## 联合工单与交接顺序

| 工作 | 独占范围与依赖 | 接入核对 |
|---|---|---|
| 主控 | 此树只读投影和两个原生测试文件。通过后先按无程序包的独立件冻结 | 专项验收和字节指纹一致后再按现行主线登记联合树，逐件 `--include`。B3 r3 未释放的共享路径保持原样 |
| A1 美术 | 原美术主控负责 CT06、CT22、CT23 三对开关主体与比例预览。正式资源路径与清单待授权后单写 | 要求方向、原生尺寸、底部中心锚点、透明留白、分离阴影、来源和哈希。现有 48×36 为观察矩形，不据贴图更改交互或碰撞 |
| U1 界面 | 原 UI 设计负责搜索状态专项。U2 仅离线修订，不引用结算和商店代码 | 以五态呈现。只对可见、可达目标显示提示，未知物不暴露名字、价值或余量。原有排序、焦点及失败反馈继续有效 |
| B4 环境 | 原特效设计登记 `vfx-environment-b4`，独占 `src/vfx_wind.{h,cpp}`、`src/vfx_motes.{h,cpp}`、两项同名专项测试及其记录 | 等冻结接口、专项验收、风尘对照和耗时证据。共享更新、两视图、构建和联验由主控接手。无需等待 U2 |

三个专业的原会话已分别确认占位边界。没有将离线稿、在制源、B3 或商店带入本树。若基线改变，复核依赖、重新登记和验证后再合流。

## 当前只读接口

- `raidline::frontier::environment(session, sceneWind)` 仅取普通出击当前空间的标识、只读墙门索引、环境光和风。风沿用场景值，室内置零。借用数据只在本步内有效。室外只驱动风场，室内只驱动浮尘。后续每模拟步推进一次，暂停冻结，切空间清理，普通与镜内按各自可见性绘制。
- `box(session, id)` 只向遮罩前的画面提供试验范围内实体的外观、矩形、盖态和搜索状态。三类共用同一物品定义，按本局真实根实例与空间区分。封存货箱与普通锁箱开锁后保持原造型。装卸间另有一个普通箱，沿用原路径，不能套封签。实体缺失不补造。
- `SearchTargets` 每次菜单投影只取一次原有交互列表。`prompt(id, exposed)` 还要通过当前视图的曝光检查。锁具分别沿用撬锁工具和跨图钥匙。未开不读出余量，中断保留已认出的一部分，搜索完成后按实际存放位置区分有余和取空。打开外观不授予操作权。
- 后续画面接线沿用 `App::renderAlphaRaidLoot` 的物品遮罩、`App::renderRaidSearchMenu` 的曝光与菜单条件以及 `App::samplePlayerMuzzle` 同步的场景风。两个占位室内的原生数据有传送区与遮挡体，无独立采光窗几何。不能把传送区当常开光源，先以真实手电和遮挡联验，有正式可用开口时再给透光线段。

## 联验检查 · 【开发实验占位场景】

1. 普通出击从室外进办公室再返回，室外风不带入室内。手电扫过浮尘，核对墙后无透光、暂停稳定与普通和镜内一致。
2. 办公室下箱中途关闭，返回继续辨认。搜完保留物品、取空、再放回，盖态和提示分别正确。上箱无工具、失败、重试和成功后均不提前泄露物品。
3. 装卸间封存货箱不能用撬锁工具，跨图钥匙有效。核对锁定与打开两图、旁侧普通箱、遮挡和返回原房间的状态。
4. 评审按通用功能和资源分别记录。只确认试验可用性，不将地图、摆位或本次物资样例定为正式内容。

## 主控准备件验证

- Windows x64，VS 2022，Ninja Debug。以 `windows-debug` 单独配置到 `E:/Raidline/Build/work/playable-world-foundation-v1/windows-debug`，复用已安装的 vcpkg、RmlUi 和 FreeType。仅构建服务与三个测试目标。证据、命令和文件哈希见 [验证记录](E:/RaidlineBuild/verification/playable-world-foundation-v1/verification.json)，入队后回读见 [冻结校验](E:/RaidlineBuild/verification/playable-world-foundation-v1/checked.json)。
- 最终源 CTest 共 226/226。场景服务 191、货运运行时 10、光照可见性 25。与三个目标的注册用例逐项比对，两个最终结果文件分别为 `joint-prep.xml` 175 项和 `activities.xml` 51 项。较早的 14 项、77 项开发检查不累加。
- 新增五项并补充现有断言。用内存档普通出击、测试夹具定位与真实过门输入核对空间和墙体、错误工具、开锁成功、开箱中断、取空放回、附近列表、不可见时屏蔽提示、医院和基地排除。实际用例保留原时间、掉落和库存提交路径。现有旧锁箱存档、可见性与耗时断言按原值通过。
- 未构建或运行玩家程序，未验证最终贴图、遮罩像素、B4 运动与整帧性能。未运行全仓测试及新代码远端 CI。#243 主线 [Windows 与 Ubuntu 检查](https://github.com/Disthinker/Project-Raidline/actions/runs/48991109048) 已通过。原医院密集护送本机 P95 3.275 ms 超出 3 ms 仍单列，未复测或放宽。
- 工作树扫描 25 处未登记历史差异，未发现与这四个路径重叠。撤回本准备件只需在未被联合引用时按登记流程释放，保留原工作树与证据。当前无程序部署改动。
