# 动态照明与照明弹 B2 · 人工验收通过

2026-12-12。主控回合 `01a26a5e-836f-7c62-b563-2bfc4f2da1af` 及特效回合 `01a26a5d-94c4-7162-8246-a7448b5f154a` 已确认 B2 候选 `2ab80125bb8e` 人工验收。用户指定等待 UI 完成后统一提交合并。已保留程序、进度和源码快照，验收证据在 `E:/RaidlineBuild/verification/vfx-integration-b2/release/acceptance.json`。后续见[联合版](search-v4-light-b2.md)。

## 以下为原始交付记录

2026-12-12。桌面 **Project Raidline Debug**，主菜单按 **F8**，点击右上角 **动态照明与照明弹**。场景默认开门、关闭手电。选择后自动原速播放。

## 三步复验

1. 分别选手雷、油桶和燃烧瓶。观察短闪、爆闪后的地火和逐渐铺开的火光，墙面和地面应随火势变化。
2. 播放中按 **F8 → 关闭门扇 → 关门重播**。门后应恢复暗场，近侧仍有光。再打开门扇重播，比较普通画面和瞄镜。
3. 选 **照明弹 · 临熄三闪**，等约 20 秒。留意燃芯、火星和浅烟，最后三闪逐次减弱，光熄后只剩短暂余烟。

## 接入范围与授权

- `VFX-MAIN-LIGHT-B2-20261212-02` · `vfx-integration-b2` · `RL-VFX-INTEGRATION-v1 / B2` · `e7fa503f66829abc238de33643612a06933dcb3d`。第一批门口修正和出击页 v3 已通过人工验收，[#242](https://github.com/Disthinker/Project-Raidline/pull/242) 的提交 `9bfb2d173995598bfbbaf80cdc87d33d32e8f72c` 在 Windows、Ubuntu 通过后合入此基线。
- 特效会话 `01a224b4-6eca-7be2-b30f-ebe775c9c50a`，回合 `01a26a1e-ab72-7db1-9148-cbbbe761997d`，用户「验收通过，请继续下一批特效的接入。」主控在 `codex/vfx-integration-b2` 登记联合接入 [vfx-light-b2](vfx-light-b2.md)，七文件指纹 `92132cb868a13c31318d64b2bbd7767b7c02d911138f614e4945627c56e3d2ef`。仅本地第二批，未启动游戏、未代验收，未提交推送或合并本批。
- 普通画面与瞄镜从当前空间读取相同的起爆、地火、火区和照明弹时钟。照明弹只调制原有一组受光，燃芯、火星和余烟随模拟更新，重绘不推进。切换空间及重置清理表现，原观察、伤害、碰撞和存档规则不变。仅调试暗室允许室内油桶。第一批「起爆与燃烧瓶」入口保留。

## 联合验证

- Windows Debug 定向 172/172，全量 3791/3791。首轮一项旧测试在落地瞬间检查稳态照明。分开检查了落地时的观察权限和零亮度、0.5 秒的照明和墙后遮挡，保留三种窗口的原断言与全部门槛。
- 隔离目录使用候选资源与独立试玩档执行 4 项 SDL 软件渲染测试。64 张画面与构建目录一致，其中第二批 27 张。四种场景在普通、低倍、高倍下共 12 组对照。门后地面 10×7 采样区红通道均值开门 107.33–185.71，关门 58.10–59.23。四组关门地形受光增量均为 0。暂停恢复、临熄三闪、回暗、余烟回收与无持枪图的普通夜间场景通过。
- 专项独立 Direct3D 11 记录在 [特效模块](vfx-light-b2.md)。双火区和横风照明弹同时出现时模块 CPU 提交 P95 为 3.299 ms。未测 GPU 完成时间和游戏整帧，原速观感、基地与实战仍待玩家确认。

## 封存与回滚

- 程序 SHA-256 `2ab80125bb8eed9c26014b5f83c95bb92342ac816a14c83aacd9f6898d6e352b`，源码与测试集合 `71393f9d353d6160d84daf73fc25fd68ba0e966eaee47f517411fd81a2121c3c`。候选目录 `E:/Raidline/Build/candidates/vfx-integration-b2-2ab80125bb8e`，内含独立 `test-profiles/lighting-console-v6`。复制上一版最新进度，主备各 86 件、200 资金，设置保持原样。
- 证据 `E:/RaidlineBuild/verification/vfx-integration-b2`。以 `candidate.json`、`runtime.json`、`door-light-pixels.json`、`package-frames-compare.json`、`full.log` 与 `verified-delivery.json` 核对。上一版 `f6e485c0a02a` 保留在原目录，回退按 `rollback.json` 和 `desktop-before.json` 校验程序、资源及档案，再按入口保护流程恢复同一个快捷方式。
