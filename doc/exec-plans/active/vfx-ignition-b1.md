# 起爆与燃烧瓶 · 第一批专业模块

- task_id `vfx-ignition-b1`，plan_version `RL-VFX-INTEGRATION-v1 / B1`，实施中。联合任务由主控负责。
- baseline `codex/vfx-ignition-b1` @ 31275bd70da0b5c28d10b67693adefdb41635215，经 fetch 核实 main CI 通过。依赖为当前主线的 C 版爆炸烟、混合地火图集和 RaidFireZoneRuntime。
- approval_source 为 2026-12-12 特效设计线程 `01a224b4-6eca-7be2-b30f-ebe775c9c50a` 用户原话「批准，请按 RL-VFX-INTEGRATION-v1 启动第一批，协调主控线程接入手雷与油桶起爆、燃烧瓶破碎与火焰铺展。我在 F8 里原速复验单次起爆、墙角、门口和两片火区重叠的效果。」
- 依据为 E:/美术资源生成/output/raidline-vfx-integration-plan-v1/接入方案.md 第一批、raidline-blast-onset/preview.py、raidline-fire-bottle/{impact,film}.py。手雷与油桶先出不同起爆前段，玻璃只在落地产生，双区共享同一地面火簇。排除新素材、玩法、环境受光和后续批次。
- request_id `VFX-MAIN-INTEGRATION-B1-20261212-01`，task_id `vfx-integration-b1`，同版本与基线。主控 `01a0ddf7-3cbe-7403-8f5b-92e2a0cab9ad` 原回合 `01a269b0-8de4-7f23-a386-82c866e0ce76` 已确认接线和 F8 分工，等待模块冻结。
- 候选与人工验收暂空。主控负责联合构建、正常局及 F8 复验、独立试玩档和入口保护。回滚时撤下本批接线和两个专用模块，保留原版烟尘、油桶地火、原火区与原候选。

## 专业交接 · 2026-12-12

状态为专业验证通过，待联合构建。候选以检查器 vfx-ignition-b1 的 7 文件冻结指纹为准，入队后不得改写。用户尚未验收游戏版。无提交、推送、PR、候选 CI 或桌面切换。

- 起爆样片 SHA-256 为 de0b92546510bb43a1d81222b0bd035f51d70c48bcbf847d8cc022d0c7139650，铺火样片为 7af1f066be278157543989493bcf4c39f59c2e67e30c88bf52465d12cda8719f。只复用 assets/vfx/hybrid_fire_v1 与既有 C 版烟尘，未添加或改写正式资源。
- 主控将两个 cpp 注册到 raidline_sdl_client，将两个 test cpp 注册到现有 SDL 测试组。在 HybridGroundFire 私有区加 `friend class VfxFireBottle;`，让其只读既有 tiles_、clusters_、accents_。
- VfxIgnition 在 explosionSmoke_ 相同生命周期 clear、advance(dt)，只对本空间已提交事件 accept(id,point,barrel)。手雷 7 个 60 Hz 样本，油桶前芯 13 样本并保留外焰。单次提交按既有编号去重，最多并发 16 组。在既有烟尘前后分别 draw(renderer,walls,visible,false/true)，撤掉重复爆点图示，飞行与瞄准保留。
- VfxFireBottle 持久化一个对象，随空间切换 clear。用 draw(renderer,world,hybridGroundFire_,visible) 替代旧扇面，保留视野过滤。落地后由已提交区域的 durationSeconds 减 remainingSeconds 确定唯一相位。未落地无效果，不改 Runtime、存档或编号。两区合并每个世界坐标的火根，地面取较强值，按覆盖扇面缓存可见行段，门墙改变会换覆盖，过期后无危险区残影。
- 样片与实机差别在于地表按分块和限色绘制，火苗精灵沿用原图集。烟前亮芯不产生环境照明。片中仅供提示的空中瓶体、火区结束后的长时焦痕未新增。

## 验证

本机证据保存在 `E:/美术资源生成/output/raidline-vfx-integration-plan-v1/b1-20261212-check`。probe-sha.json 含模块、测试及现有图集哈希；result.log 为最终结果，profile.txt 为逐场景软件绘制毫秒，probe0 到 probe5 依次为空地、墙角、门口、重叠、手雷、油桶。原片程序同场景抽帧为 approved0 至 approved3。

- x64 VS 2022 Developer Shell，UTF-8，windows-debug。默认 vcpkg 注册表缺失端口清单，复用 E:/Raidline/Build/dependencies/vcpkg_installed 并指定已有 Freetype_ROOT，依赖基线库已构建。共享 CMake 注册与友元仍待主控，独立阶段不改共享文件。在 build/windows-debug 用临时同版头文件添加所需友元，直接 cl /std:c++20 /MDd /Od /RTC1 链接同一预设主线库和 SDL/GTest，按 build/probe.ps1 -Review 编译测试，临时编译的燃烧瓶 cpp 与交接源码字节一致。
- 5 项起爆与 4 项燃烧瓶测试全部通过。另 1 项本地离屏探针按 60 Hz 累计绘制 1640 帧，复核起爆、真实墙角及门缝、重叠与槽位前移。初测重叠后循环变相导致 6 像素差，已改为按原火根相位播放，原断言复测通过。核对遮挡时按火区可达性逐像素检查取样帧。
- 软件表面 344×232，开启全可见回调，单场景抽样 360 / 360 / 360 / 480 / 40 / 40 帧。采用分批纹理网格和色阶批绘后，P95 依次 4.34 / 3.17 / 3.67 / 6.08 / 1.11 / 1.76 毫秒。只测模块绘制，起爆含烟尘和更新。未测真实 F9 整帧、玩家视野查询和游戏内双视口开销，仍需主控联合验证与用户原速复验。
- 验收标准为每次起爆仅一组碎屑和烟，空地向外铺展，墙角无穿墙，门口只由实际开口延伸，重叠不双倍增亮，先熄灭的区域不清除另一片。普通局和 F8 均复验。暂停与开镜不重播。下一批不启动。
