# 烟幕弹 · 第四批 · 人工验收通过

2026-12-09 · `RL-VFX-DYNAMIC-SMOKE-v1 Batch 4`

用户在特效设计聊天验收离线样片，并要求接入游戏后在 F8 原速复验。交接 `VFX-DYNAMIC-SMOKE-B4-GAME-20261209-01`，任务 `smoke-screen-live`。基线 `9ab8d0c04d06deaf3f6ebdaae50fc4833b6a8bb0`，分支 `codex/dynamic-smoke-batch4`。特效设计负责烟幕模块和该模块的专项测试，主控负责游戏接线与本地候选。

用户在游戏内复验桌面候选后回复「验收通过，请提交并合并。」交付协调记录 `VFX-DYNAMIC-SMOKE-B4-MERGE-20261209-01` 绑定本页候选指纹。

## 三步复验

1. 桌面 **Project Raidline Debug** → 主菜单按 **F8** →「门口烟幕」。进场后按 **F8** →「开始三源烟幕」。三股烟会依次出现、合成一片，门默认关闭。
2. 待烟幕成形，按 **F8 → 打开门扇 → 继续观察**。看烟从门洞向另一侧推进。关门后核对新增烟量不再穿门，并按住右键检查镜内位置。
3. 按 **F8 → 停止供烟**，看余烟逐渐散开。测试烟源也会在第 11 秒自动停供，可用「重置当前场景」重复。普通出击用胸挂中的「烟雾弹」按 **4** 选择，再投掷观察同一效果。

## 实施与核验

Windows 提交前全量 CTest 3702/3702 通过。

- 正式烟幕从已落地的烟区持续取出点。两枚烟幕弹的活动上限、道具消耗、八秒供烟和视线阻断仍由现有玩法判定。烟区到期后，画面继续播放余烟。普通画面与瞄镜共用当前空间的烟幕缓存，暂停时保持当帧，换空间或重置清空。
- F8 专用暗室复用真实墙门和观察逻辑。三个调试烟源沿用离线相对位置和启动时序。它们只驱动画面，已有暗室、爆炸烟尘和其他调试入口继续可用。控件与原三列网格共用对齐线和命中位置。
- Windows 定向 130/130 通过，另核对打包加载及试玩档主备回读。定向覆盖正式投掷和消耗、两烟区上限、到期余烟、暗室墙门、暂停、换空间与普通／瞄镜一致。爆炸 3 ms、武器操控 5 ms 和满编护送既有性能检查通过。软件渲染验了开门通烟、停供和扩散，用户已通过游戏内复验。实机 GPU 帧耗未单独计量。
- 程序 `05dceb78eba7128bf947b50ee42bf6e54bab1bfad5ae4bf14c7f0be6018f1009`。源码指纹 `61e3c177c8738116f209b59dfe43afb78ebaa14b7a74f996e63e744f73945df1`。试玩档使用独立副本，上一版回滚程序 `ec167eebd41b` 保持可用。

[候选记录](E:/Raidline/Build/verification/dynamic-smoke-batch4/candidate.json) · [F8 画面](E:/Raidline/Build/verification/dynamic-smoke-batch4/smoke-f8-controls.png) · [墙门与消散取样](E:/Raidline/Build/verification/dynamic-smoke-batch4/visual/exact-render.json)
