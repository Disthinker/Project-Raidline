# 便利店首次补给 · 正式制作与联合接入

- task_id `home-town-first-supply-formal`，plan_version `RL-HOME-TOWN-FIRST-SUPPLY-FORMAL-v1`，state 专项通过，已完成本地接入，待联合试玩。下方首段为专项阶段记录，最新候选见文末。
- approval_source 2026-12-17 主控会话 `01a0ddf7-3cbe-7403-8f5b-92e2a0cab9ad` 本轮用户要求「协调各专业线程完成便利店首次补给的正式制作与接入。剩余专项集中展示一次，我验收通过后再通过桌面 Project Raidline Debug 交我联合试玩」。同轮要求设计线程加入，当前主要负责敌人设计。
- baseline `codex/home-town-first-supply-formal` 对应 origin/main `b3b14566f6102e85d2d88491f6b273a6c893b0ef`（#244）。固定目录旧工作副本未用作开发基线。独立树已登记，主控负责游戏仓库，专业候选仅在支持区加载复核。
- candidate_id 本地专项样片 `0a4c93e8b19c9e84682ace3e2e62848d25a37a74a1c6fa7cf4618d480ab1c98f`。游戏源及构建测试文件共 54 项，按排序路径到 SHA-256 的紧凑 JSON 计算 `cbb98bda39c6560e4a0c5e7f5d1126dd8f66700fb06e68578b09bd5399efe18b`。Windows 验证构建 `8ed4bac1eb41d8dc89a5238b62816a9ee6de273b7b96ca1871b6df0b93439fc5` 未装入桌面。
- accepted_candidate_id 与 acceptance_source 暂无。此前的布局、人物比例、搜索 U1.2 与玻璃老化 v1.1 各按原范围保留。设计、动作、画风及音色需本人复验。

## 玩家路径与接线

- 原始稳定标识 food，显示名便利店。外门按 F 进入，保留原家址与其他房间。营业厅两座中岛、冷柜、收银台，后仓完整纸箱与右仓架共六个搜点。仅已打开的标灰，取空和放回由实际余量驱动。
- 操作经 InputSystem、GameFlow 和 GameSession 提交。左上后仓门在同一空间内以工具或有效近战、弹道命中处理，打开或破损不直接授予仓内视野和取物权限。相机居中，人物及武器按遮挡层裁剪，不把未受光原图贴回。室内不允许透过地图或掉落交互绕过门槛。
- 任一家址只交一份合规餐食，不要求开仓或搜空。旧进度按原消耗及交粮状态迁移。满包、满仓、写盘失败、重复输入和位置修正单测覆盖，未碰实际玩家档。
- 美术、UI、特效、敌人设计、音频各自交付，策划只读核对。窗外用双向中性底模的姿态序列，掌击各消费一次。没有新增敌种、翻窗入侵、配乐或更改全图营业规则。拍窗、雨水与柜台物资安排只在此店检验。
- pending_request/reply 六份 MAIN-SUPPLY 请求均已收回并核对原会话 turn，见支持区 Project Raidline 进度同步/便利店首次补给-七线程回执-20261217.json。原设计线程按 enemy-designer 分工参与，本次未改变游戏写入权限。

## 证据和下一步

- 支持区 output/raidline-home-town-first-supply-formal-v1 的 index.html 为唯一集中复验页。qa/集中复验清单.json 记录专项输入、构建与测试，qa/encoded.json 核对编码音画，qa/native-*.png 来自临时档的实际 App 软件渲染。样片含定时剪接、站姿及界面示意，画面右侧是复核用局部放大。
- Windows Debug 执行 BaseServiceTests、BaseSimulationTests、SessionServiceTests、ClientUiTests、BaseUiTests、GameAudioTest、CombatSimulationTests、RaidWorldSimulationTests。按 qa/build10.log 的构建，在独立 windows-debug 目录设置 RAIDLINE_TOWN_SUPPLY_ROOT、RAIDLINE_TOWN_SUPPLY_ART_ROOT、RAIDLINE_TOWN_SUPPLY_AUDIO_ROOT 指向上述支持包和 art、audio 子目录，执行 `ctest -E '_NOT_BUILT$' -j 3 --output-on-failure`。qa/coverage.xml 共 1337 项通过，0 跳过。八组以外的目标、双平台 CI、实机整帧性能与人验均未执行。
- 专项通过后复核素材指纹、正式打包及清单，复查 UI、光照与雨水实景覆盖、窗声衰减、持枪和低高倍镜，实测返家读档、性能与回退。再用独立档通过原 Project Raidline Debug 交用户联验。原包 world-search-environment-v1-9d624bdc01fa、快捷方式与进度保留，未切换前无需回退。

## 2026-12-17 专项确认及正式接入

用户在主控会话 01a0ddf7-3cbe-7403-8f5b-92e2a0cab9ad 的 01a282c9-43ed-7c33-a610-7fc2e9a4597c 明确「专项验收通过，请完成便利店首次补给的正式接入，通过桌面 Project Raidline Debug 交我联合试玩。」accepted_candidate_id 对应上方专项片 0a4c93e8b19c 和 qa/集中复验清单.json 82a4953e9341。原件、样片和源文件已逐一回读。专项批准与本次程序的人验分开，未授权提交、推送或合并。

- 仅调用美术主控原会话完成正式资源入库。MAIN-SUPPLY-ART-RUNTIME-20261217-02 的 town-supply-runtime-art 冻结为 bf0e93898564332a3d171297baba596724ac150b05b33324cf847f4d3e192e30。联合登记包含该任务，326 个文件逐字节引入，运行素材 296 PNG、24 WAV、3 JSON。复用 B4 风尘、窗光微尘和现有视野。保持 #244 的街道和原门坐标，室外使用经遮蔽的店面局部，涟漪落在实际北侧道路。样片车位、白车、完整街树和邻铺不覆盖原路网，门外建筑占地仍沿用旧镇示意。降雨和触窗是局部表现。
- 联合候选 Debug 程序 190315a42352dd91d6dfb8c50bea2bde88c02018769a7ed93c1c6e5eafbd539a，独立封装 home-town-first-supply-formal-v1-190315a42352。拟使用原桌面入口 Project Raidline Debug，参数 --test-profile town-supply-v1。玩家进度保留在上一包，试玩主备档用游戏存档接口新建，两支测试步枪分别装低倍镜、高倍镜，不改变新游戏的初始装备。选择继续游戏即在门前，基地 C。另保留初始档 armed 和取完工具面向门的验证档 at-lock。
- Windows 八组回归按上方命令执行，三个素材环境变量指向构建目录 assets/maps/town_supply/v1 及其 art、audio 子目录。1337/1337 无跳过，138.93 秒。切换到封装目录的素材再跑 ctest -R 'TownSupply|HomeTownFirstSupply|AppTownSupply'，34/34 通过。登记中的 CI 整顿任务持有 doc/project/CURRENT_STATE.md，本次沿用此任务记录与共享进度，未改其文件。
- E:/RaidlineBuild/verification/home-town-first-supply-formal 下 registered.xml、pack.xml、runtime.json、run.log、fire.log、revisit.log 为证据。用封包试玩档副本走路搜台、取工具、撬锁、入仓、拿取、存读、左架取粮、出店经西侧往南、绕基地东南抵达 C 点按 F 交粮、读档原路回店，保留右架和水。另一份副本用实弹扣弹破门再重载。App 探针包含 F/E、跨槛前后、真实瞄具、晴雨和停留状态，图见 real。软件渲染和隐藏 Direct3D11 测量分别见 app.log 和 gpu.log。后者 1280×720，固定状态每处去掉前 8 次再测 100 次，晴街、雨街、雨厅、仓内的绘制加提交 P95 分别为 3.18、4.32、3.63、3.86 ms。仅覆盖所测渲染路径，未包含完整帧模拟和真人设备听感，无性能豁免。没有运行玩家客户端，未做双平台 CI。
- 切换前记录 previous.json、rollback.json、previous.lnk.bak 和 previous-profile。上一版 world-search-environment-v1-9d624bdc01fa 的程序、资源、独立进度均保留，旧主备档在副本上分别反序列化成功。最终入口核对以该验证目录 after-switch.json 和 candidate.json 为准。回退时先核对两份入口身份和当前进度，按现有保护流程恢复旧目标、工作目录和 lighting-console-v6 参数，两个版本各自用自己的存档。
