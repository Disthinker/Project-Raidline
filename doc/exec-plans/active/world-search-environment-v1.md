# 三类箱体、搜索提示 U1.2 与 B4 环境特效联合试玩

2026-12-15。主控 01a0ddf7-3cbe-7403-8f5b-92e2a0cab9ad，用户已通过游戏内联合验收。桌面交付快照在 E:/RaidlineBuild/verification/world-search-environment-v1/verified-delivery.json，验收及发布记录另存于同目录的 release 下。

- request_id `PLAN-RESTART-MAIN-20261215-01`，上游 task_id `RL-DEV-PLAYABLE-WORLD-FOUNDATION-v1`，plan_version `RL-PRODUCTION-RESTART-v1.0`。本次工单 `world-search-environment-v1`，主控负责共享接线、获准四张原始 PNG 及清单、构建、验证、独立档与唯一入口。
- baseline `b3f1e8ebf36964a3074ed7571d4ec95383fd6d80`（#243），branch `codex/world-search-environment-v1`。工作树位于 C:/Users/Administrator/.codex/worktrees/world-search-environment-v1/Project Raidline。
- approval_source 为主控会话用户原话「验收通过，请将三类箱体、搜索提示 U1.2 和 B4 环境特效统一接入游戏，完成后通过桌面 Project Raidline Debug 交我联合验收。」专项验收覆盖 A1、U1.2、B4。
- acceptance_source 为同一会话随后收到的「三类箱体、搜索提示 U1.2 和 B4 环境特效联合验收通过，请提交、推送并创建 PR，等 Windows 和 Ubuntu CI 都通过后合并。」accepted_candidate_id 与下列 candidate_id 一致。原队列指纹 `55196f99e58a`，41 个文件和桌面包已逐项校验。收尾仅更新本记录、CURRENT_STATE 和 A1 清单的验收状态。
- candidate_id 为 Windows Debug SHA-256 `9d624bdc01fabe10274488b31b9d56de1c5fd61fc750c79522f12910bd14a770`。仅在独立目录使用 --test-profile lighting-console-v6 保留原调试入口。单独准备既有试验档副本，装备灯、电池、撬锁工具和跨图钥匙，空出远征背包。未搬写原玩家存档，未变更存档协议。原 B3 r3 b5024c1019fe、原工作树和主备档保留，验收状态不变。商店 v5 8a6adbd3b6cd 仍独立封存。

## 接入与边界

**【开发实验占位场景】边境交换站、交易所办公室、货运装卸间。** 依 PLAN-PLACEHOLDER-MAIN-20261215-01 验收通用表现和功能，名称、摆位、布局、剧情及物资不定稿。

- 原样引用 playable-world-foundation-v1（fe392b4725c7）和 vfx-environment-b4（41dbb4e61eb8）。只在普通出击的指定空间投影。CT06、CT22、CT23 使用 RL-ART-SEARCHABLE-WORLD-v1 原生图集与接触影。画布 64×64，底边锚点 (32,58)，按旧中心进行视野采样并容纳抬高的盖子，原 48×36 观察及交互几何不变。装卸间左侧普通箱与其他场景维持原有显示。
- U1.2 沿用已验收组件。锁定、未开、翻找中、尚有物资、已空分开。中断不清已辨识物品，打开后灰色「搜索」可重开。按已提交的实际转移更新单局取空记录，成功取走最后一件才有「空」，放回即清除。未知不展示名称，静止指针在物品揭晓时刷新。未改访问、掉落、撬锁时长和失败规则。
- 室外复用场景风，室内用真实手电、门墙索引、烟幕与当前观察。普通与镜内取同一份状态，切换真正空间清理。没有窗孔或太阳方向的数据，未从交互框推断日照。未增加调试场景、音频、B5、商店、近战与破拆候选或结算改版。

## 可复验记录

- 证据目录 E:/RaidlineBuild/verification/world-search-environment-v1。先配置 Windows Ninja Debug，再增量编译完成。首轮并行构建在箱体绘制源写完前链接，缺少 SearchBoxArt::load，补全同一实现后正常链接。实测发现格内名称行高不足，保留 12 px 字号并将行框调至 17 px，重新构建、回放与复验。
- Windows 定向 CTest 978/978，domain.xml 291、ui.xml 255、more.xml 432。覆盖原有场景、货运、视野、风尘、搜索、库存、持久化和延迟。三类箱体六态逐个对照不透明像素，另测部分显露、烟幕与实墙。封装资源的额外重放 packed.xml 24/24，未重复计数。search-check/checks.json 为 1280×720 SDL 软件离屏提示与面板。trial/final/verification.json 为实际服务库的出击、开锁、取空与开关灯探针。使用内存定位及清场隔离敌人，装卸间绕行使用实际移动输入，试玩档保留正常站位和敌人。
- 试玩交付阶段未代用户启动游戏，未用 F9 测整帧。历史医院密集护送 P95 3.275 ms 对 3 ms 超限保留，未调整门槛。原档副本及新档均验证 Continue、主备和再次保存读取。
- 回退先核对 previous.json、previous.lnk.bak、B3 原包和当前最新进度，经协作检查器按入口保护流程恢复目标。不得用快照覆盖更新过的存档。

## 验收后交付

Windows x64 Ninja Debug 复用原构建目录，全目标增量构建后程序 SHA-256 与人工验收一致。2026-12-15 全量 CTest 注册 3849，3849 通过，0 失败，0 跳过，耗时 399.11 秒。医院密集护送用例本次按原阈值通过。主备档副本均已读回，未覆盖最新进度。交付证据在 E:/RaidlineBuild/verification/world-search-environment-v1/release 下，含 acceptance.json、full.xml 和后续远端记录。须以同一 PR 提交的 Windows 和 Ubuntu 检查成功作为合并前提。

## 联合验收

1. 桌面 Project Raidline Debug → 继续游戏 → 边境交换站普通出击。室外观察随风飘动和墙边效果，进屋对照室外风停止。
2. 交易所办公室下方储物箱按 F，立即收起重开。确认灰色「搜索」和箱盖，取完显示「空」，放回后留白。
3. 办公室上方普通锁箱长按 F 4 秒，失败可重试。货运装卸间沿底边绕到右侧封存箱，持钥匙长按 F 2 秒。辨认箱型和盖态。
4. 室内点按 U 开关手电，移动光束，检查墙边截光、暂停及进出房间。同一地点的已取物资不回刷。
