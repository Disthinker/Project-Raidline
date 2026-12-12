# 门口火焰 v1.1 · 与出击页 v3 联合试玩

2026-12-12。**用户已在游戏内验收**。桌面 **Project Raidline Debug** 使用联合程序 `f6e485c0a02a`。主菜单按 **F8 → 起爆与燃烧瓶 → 门口**，靠近门洞后上下平移，再关门、开门。分别观察普通画面和瞄镜。另可重播墙角、重叠场景。

## 修复与依据

- `VFX-MAIN-DOOR-B11-20261212-02` · `vfx-integration-b11` · `RL-VFX-INTEGRATION-v1.1` · `af19ba6e5e65 / 31275bd70da0b5c28d10b67693adefdb41635215`。特效线程 `01a224b4-6eca-7be2-b30f-ebe775c9c50a` 用户反馈分割线和视角不随站位变化，在回合 `01a269fd-310d-7b32-9425-51d6b0609b72` 批准本次视觉修复。出击页另见[联合接线记录](ui-deployment-integration-v3.md)。
- 主控在 `codex/vfx-integration-b11` 恢复 B1 原候选源文件，逐字节接入[七份冻结文件](vfx-ignition-b11.md)，指纹 `8124a83b5087c9e785b8a7023a21bdd76f4f0a160492fa3fcd302446f2c004cd`。只在普通或镜内实际裁剪信息层时传本帧观察投影，室外直绘沿用原可见性回调。保留原火区、伤害、视线和遮挡。没有新增照明。
- 固定同一火焰时刻，玩家从门上侧移到下侧。测量门后上、下两条带中有火与无火的差异像素，普通画面 0/97 → 95/0，低倍 0/60 → 125/0，高倍 0/36 → 101/0。关门后测区无火焰差异，回位或重开恢复原样。自动对照使用固定采样。动态观感已随联合版验收，未测实机帧率。

## 封存与回滚

`E:/RaidlineBuild/verification/vfx-integration-b11` 保留 `vfx-only.zip`、`joint-review.xml`、`package-frames-compare.json` 和两套独立补丁。加入 UI 前后及包内资源回放的 37 个特效画面完全一致。Windows 定向 214/214，全量 3775/3775，门槛未改。候选程序 SHA-256 为 `f6e485c0a02ad978c708a885696d8386e02e12f9693b625e852e1fb17ff75018`。

当前包在 `E:/Raidline/Build/candidates/vfx-integration-b11-f6e485c0a02a`，使用包内 `test-profiles/lighting-console-v6`。保留原 B1 程序 `af19ba6e5e65`、原试玩进度和已合入的上一版程序。回滚按 `desktop-before.json` 和 `rollback.json` 核对后恢复同一快捷方式。切换以 `desktop-after.json` 回读为准。主控未代玩家启动游戏。

## 人工验收与交付

2026-12-12，用户在主控会话对这份联合程序确认「验收通过，请提交推送并合并」。验收覆盖本批起爆、燃烧瓶及门口修正，出击页另行登记。此后仅更新三份主控记录，源码、资源和性能检查未变。试玩后的主档、备份均在隔离副本验证可读，保留最新进度。

验收时源码集合 `d50dd9156a8a2a5630a0e2cac9e009779449e0a2e87618d3727b650d66caeb74`。本次交付的本地提交、远端分支、双平台检查、合并和清理证据分阶段保存在 `E:/RaidlineBuild/verification/vfx-integration-b11/release/`。

---

以下是修正前的 B1 记录。

# 第一批起爆与燃烧瓶 · 游戏候选

**待用户原速复验。** 2026-12-12，主控已把两项特效接入正常对局和 F8。桌面切换以本次交付记录 `desktop-after.json` 为准。未代玩家启动游戏，未获本版人工验收、提交或远端交付授权。

## 试玩

在桌面打开 **Project Raidline Debug**，停在主菜单按 **F8 → 起爆与燃烧瓶**。点击场景后自动播放。再按 F8 可重置当前场景或选择另一项。

| 场景 | 请观察 |
| --- | --- |
| 手雷、油桶 | 分别约 2.3 秒、0.6 秒后起爆一次，短闪后烟尘继续，油桶另有地火。 |
| 空地、墙角 | 落地破碎，火焰向外铺开，墙边收住。 |
| 门口 | 默认开门。火焰穿过门洞后按 F8，选「关闭门扇」再点「继续观察」，门后火面应消失。 |
| 双区重叠 | 两处先后铺开，重合处不加倍发亮。第一处先熄，第二处继续。按右键观察镜内是否重播。 |

## 审批与范围

- `VFX-MAIN-INTEGRATION-B1-20261212-02` 接续同日 01，`task_id=vfx-integration-b1`，`plan_version=RL-VFX-INTEGRATION-v1 / B1`。主控接线，特效设计交付[七文件模块](vfx-ignition-b1.md)。
- 授权来自特效会话 `01a224b4-6eca-7be2-b30f-ebe775c9c50a` 的用户回合 `01a269ae-2add-7f82-b740-543e04550f75`，原文「批准，请按 RL-VFX-INTEGRATION-v1 启动第一批，协调主控线程接入手雷与油桶起爆、燃烧瓶破碎与火焰铺展。我在 F8 里原速复验单次起爆、墙角、门口和两片火区重叠的效果。」
- `codex/vfx-integration-b1` 基于已合并的 PR #241，`origin/main@31275bd70da0b5c28d10b67693adefdb41635215`。联合树 `C:/Users/Administrator/.codex/worktrees/vfx-integration-b1/Project Raidline`，分支 HEAD 不含本地改动。
- 通过 `--include vfx-ignition-b1` 引入冻结指纹 `c73e55e41fe4edc5137cd2aaae4eb4c7210772dd95300fa8892069a9c669352f`，七个文件字节一致。主控独占应用、构建、试场、测试和记录，具体路径见 `registered-expanded.json`。
- 取本空间已提交的起爆编号，和原烟尘同步推进，在烟前、烟后分层绘制。保留飞行、引信、烟尘与油桶地火。火瓶只读已落地火区的时钟和覆盖，用原图集绘制破碎与铺展。普通和瞄镜读取相同状态。
- F8 使用独立内存场景，按模拟时间安排一次事件。手雷走原试场路径，单桶进入真实起爆队列，燃烧瓶复用落点、飞行及计时火区。正式对局仍按原背包、伤害、碰撞及存档规则处理。未接第二批受光。

## 候选及验证

- 程序 SHA-256 `af19ba6e5e6522a8aeda9b5cbe8c006fb6040bb0a88ddf691cdf4bd7054a67f6`。25 个源码、构建和测试文件的路径与字节摘要 `9a53c0438dd54fb17c5272096da46e395a73a2cb4b8dec62a8e802834800a9d8`。人工验收候选和来源均待填写。
- 证据目录 `E:/RaidlineBuild/verification/vfx-integration-b1`。源码清单 `implementation.json`，七文件核验 `import.json`，运行清单 `runtime.json`，联合入队及复查见 `frozen.json`、`check-frozen.json`。自引用的入队指纹在外部封存记录保留。
- Windows Debug 用 `cmake --preset windows-debug-local` 配置并构建 `all` 和 `RaidlineContinuityProfileVerify`。定向 CTest **135/135**，全量 **3756/3756**，日志 `focused-final.log` 和 `full.log`。未改性能门槛。未提交、推送、开 PR、运行候选 CI 或合并。
- 首次定向 134/135。薄墙测试未加载图集和准备视野，并假定火焰瞬间铺满。补齐夹具后保留四个测点，分别验证落地初期和铺开后。两阶段伤害范围一致，开口远端在铺开后见火。原始日志 `focused.log`、`wall.log`，复核 `wall-phases.log`。
- SDL 软件渲染用真实 F8 事件逐步推进，检查重播、暂停、退场、开关门和重叠先后熄灭。独立封包副本用无窗口测试进程复核，普通与低倍镜等 22 帧逐字节相同。详见 `review.xml`、`package-ui.log`、`visual-check.json` 和 `frames/`。未实测显卡整帧耗时，原速观感待人验。

## 桌面与回滚

原入口对应局内背包与搜刮 v1，已验收合并到 PR #241，UI 线程交还切换权。用户进度、旧程序及其独立档按 `guard.json` 和 `rollback.json` 核对。新包以原进度的独立副本启动，主备档均通过读取校验，F8 返回菜单后恢复原会话。

仅主控按桌面保护流程操作。新包目录 `E:/Raidline/Build/candidates/vfx-integration-b1-af19ba6e5e65`，使用包内 `test-profiles/lighting-console-v6`。回滚时核对 `desktop-before.json` 的程序、工作目录和参数，按原入口恢复 `ui-raid-loot-v1-b1a9917c46cc`。两套存档不相互覆盖。
