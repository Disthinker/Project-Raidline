# 动态火光与照明弹燃烧 · 第二批

2026-12-12，特效模块已通过专项验证，交主控整合。游戏候选另行封存并等待人工复验。

## 范围和版本

- task_id `vfx-light-b2`，plan_version `RL-VFX-INTEGRATION-v1 / B2`，role `vfx-designer`。工作树 `C:/Users/Administrator/.codex/worktrees/vfx-light-b2/Project Raidline`，分支 `codex/vfx-light-b2`。依赖首批修正版及出击页联合交付 #242。PR 提交 `9bfb2d173995598bfbbaf80cdc87d33d32e8f72c` 双平台通过，合并后基线 `e7fa503f66829abc238de33643612a06933dcb3d` 的文件与其一致。
- 特效线程 `01a224b4-6eca-7be2-b30f-ebe775c9c50a`，用户此前「批准，请按 RL-VFX-INTEGRATION-v1 启动第一批，协调主控线程接入…」，本轮 `01a26a1e-ab72-7db1-9148-cbbbe761997d`「验收通过，请继续下一批特效的接入。」第一批验收对象为 `f6e485c0a02a`。本次仅本地第二批和联合复验。无第三批、资源发布、玩法、存档、人物动作或音效改动。
- 原计划 `E:/美术资源生成/output/raidline-vfx-integration-plan-v1/接入方案.md`。离线原速样片 blast-fire-light-v1 SHA-256 前缀 `f21f7a248193`、flare-burn-v1 `8c14df911ddc` 已按 review.json 复核。
- 固定游戏目录五线程检查器已扫描，按合并 SHA 用 start --requires 登记。独占范围为 src/vfx_fire_light、src/vfx_flare 各自的 .h、.cpp、同名 tests/test_vfx_*.cpp 和本记录。冻结指纹由 queue 在记录封存后生成，联合候选附实际指纹。

## 画面与共享接入

- 在地表环境与投掷照明之后、视野遮罩之前，按每次绘制的视口、环境亮度、遮挡索引和 V6 实例构造 VfxFireLight。读取第一批非桶起爆的实际时钟、HybridGroundFire 活动油桶及其各簇时间和当前空间的火区。手雷脉冲 10 帧，油桶橙闪过渡至地火。三片能量加权成一个灯位，色阶使用现有火焰图集的抽样亮度。遮挡墙的受光面约 3 单位，门边半影向通光侧收，贴墙也不穿透。邻近光源限制叠亮，隔墙互不压暗。仅绘制受光，不扩展可见、伤害或交互范围。
- VfxFlare 按实际照明源身份、落点和 elapsed 同步，火星、燃芯和烟卷上限为 32、20、96。背景只调制原有照明一次，power 在实际余时 1.40、0.97、0.38 秒给出递减复燃，保持原 20 秒和夜视眩光判定。自然结束停止发光，仅余烟继续飘散。暂停和多视口不推时，晚回房间最多预热 0.4 秒。切换真实活动空间、F8 重置及销毁 renderer 前 clear。飞行替换方点，倒计时保留。
- 主控 `01a0ddf7-3cbe-7403-8f5b-92e2a0cab9ad` 的接口回执 `VFX-MAIN-LIGHT-B2-20261212-01`，task `vfx-integration-b2`，同版本，基线 `f6e485c0a02a / #242@9bfb2d173995598bfbbaf80cdc87d33d32e8f72c`，main-controller 已核对，无接线冲突。合并后交接 `VFX-MAIN-LIGHT-B2-20261212-02`，任务和版本同上，新基线为本记录合并 SHA。共享 App、暴露只读视图、F8 暗室、CMake 和桌面入口由主控写。

## 验证与回滚

- 证据 `E:/美术资源生成/output/raidline-vfx-integration-plan-v1/b2-20261212`。在 VS 2022 x64 Debug 下运行该目录 probe.ps1 -Repo $root -Module "$root/src" -Unit -Review，沿用与合并树同源码的 #242 基础库，独立编译本批六个文件，哈希见 source.json。专项 13/13，另加软件离屏回放 1/1，results.xml、profile.txt 及 14 张 BMP 可复核。测试程序 SHA-256 前缀 `ccd92491ce29`。此为独立模块验证。
- 60 Hz 的 4,288 个软件渲染样本中，手雷、油桶、双区关门后远室漏光像素均为 0。静风与横风的上方烟雾亮度重心偏移为 +2.46、−39.90 像素。20 秒光强为 0，停止后 3 秒无空中残留。另测门扇切换、正切墙面、双面限亮、观察者移动、暂停、重复绘制、30/60 Hz 一致性和恢复。
- direct.ps1 -Repo $root -Module "$root/src" -Review 使用独立隐藏的 SDL Direct3D 11 渲染目标和 V6 观察，1280×720、每项去除预热后 180 帧。关闭、单区、双区、手雷、横风照明弹、双区加照明弹的 CPU 更新及提交 P95 分别为 0.0002、1.021、1.721、1.087、1.922、3.299 ms。只计本模块，未等待 GPU 完成，未计场景及原照明弹环境光，不等同于 F9 实机整帧。
- 主控复核实战投掷、暗室开关门、镜内外、暂停和切空间。人工原速观察火势变化、照明弹临熄及熄灭后环境恢复。本记录未启动游戏或提交、推送、合并。保留上一通过包、独立进度和桌面回滚信息，若有问题仅撤本批模块及对应接线。
