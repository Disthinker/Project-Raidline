# 出击页 v3 · 联合试玩

2026-12-12。**用户已验收游戏内出击流程**。从桌面 **Project Raidline Debug** 继续游戏，在基地打开「对局出击」。选择地图并进入「整备」，在胸挂和背包之间拖放整叠物品。确认配装后选随行情报，再返回换图查看携带状态。遇到风险提示时须另行确认。

## 授权与版本

- `UI-MAIN-JOINT-REVIEW-20261212-01` · `ui-deployment-board-v3` · `RL-UI-DEPLOYMENT-BOARD-v3` · `31275bd70da0b5c28d10b67693adefdb41635215`。UI 会话 `01a2255d-86fc-7d80-a7bb-da91b630ef0c` 用户在 `01a269fb-16e4-7320-99a6-1f296c7fe628` 验收独立模块，在 `01a26a09-b73a-7a12-810b-92bb22010707` 批准联合试玩和分项验收。原始凭据见 `E:/RaidlineBuild/verification/ui-deployment-board-v3/native/acceptance-ui-v3-20261212.json`。两项的人工结论分别记录。
- 主控沿用 `codex/vfx-integration-b11`，登记 `--include vfx-ignition-b11 --include ui-deployment-board-v3`。[原 UI 模块](ui-deployment-board-v3.md)十个文件的指纹为 `b6f45f3a7df8668bb0c3e066ee8b5e57e9b8126e06ec5127c58671f473aff062`，保持冻结。联合程序 `f6e485c0a02ad978c708a885696d8386e02e12f9693b625e852e1fb17ff75018`。[特效验收及回滚](vfx-integration-b1.md)单独跟踪。
- 复用真实出击投影、情报交易、编队与库存落盘。整叠移动只接受胸挂或背包的可用空位。保留 Tab 背包、F1 编队、原出击限制及资源不可用时的原页面。未修改存档结构和经济规则。

## 验证与独立交付范围

Windows Debug 定向 214/214，全量 3775/3775。测试覆盖连续回车、风险提示、编队输入、拖放回读、情报审价、失焦、扣款和换图清空。使用 SDL 软件渲染测试进程回放，四张页面与初次渲染逐字节相同。首次复跑外部设置了 SDL 视频驱动，阻止测试夹具设置同一驱动，在初始化时停止。移除外部设置、沿用测试自己的 dummy 驱动后 3/3 通过，未改断言。UI 夹具读取源码资源，已与封包资源逐项核对。

证据在 `E:/RaidlineBuild/verification/vfx-integration-b11`。共享修改涉及两个 CMake 文件、`app.h`、`app.cpp` 和 `app_update.cpp`。两份补丁用 LF 统一行尾，剔除主控联合记录。各自能从精确基线单独应用，顺序互换后得到相同联合源码。UI 单项 13 个编译单元通过 MSVC 语法检查。分支单独链接、全量回归和独立候选仍须在拆分交付时进行。

## 联合验收

2026-12-12，用户在主控会话对联合版 `f6e485c0a02a` 回复「验收通过，请提交推送并合并」。本项记录出击页 v3 游戏接入通过，门口火焰 v1.1 同批交付。两项验收凭据见 `E:/RaidlineBuild/verification/vfx-integration-b11/release/acceptance.json`。

主控未启动游戏。试玩后保留最新独立进度，主备档通过副本读取验证，均有 86 件资产、200 资金。个人进度、桌面入口和回滚包保持原样。
