# 便利店首次补给 · 专项原件入库

- task_id: town-supply-runtime-art；plan_version: RL-HOME-TOWN-FIRST-SUPPLY-FORMAL-v1；request_id: MAIN-SUPPLY-ART-RUNTIME-20261217-02。状态：专项已验收，独立本地资源候选，联合试玩待主控。
- baseline: codex/town-supply-runtime-art @ b3b14566f6102e85d2d88491f6b273a6c893b0ef（#244，主线 CI 49463561998 成功）。工作树 C:/Users/Administrator/.codex/worktrees/town-supply-runtime-art/Project Raidline。art-controller 019f7e6c-12be-7a22-8d03-490e83dc8236 经集成工具 start、check 独占 assets/maps/town_supply/v1、art/ASSET_MANIFEST.yaml 和本记录。冻结指纹见同任务队列与交接回执。
- approval_source / acceptance_source: 2026-12-17 主控 01a0ddf7-3cbe-7403-8f5b-92e2a0cab9ad，01a28297-5ca0-78f2-88ab-222b586db806 要求专业协作；01a282c9-43ed-7c33-a610-7fc2e9a4597c「专项验收通过，请完成便利店首次补给的正式接入，通过桌面 Project Raidline Debug 交我联合试玩。」仅覆盖专项，未验收游戏版。
- accepted_candidate_id: 专项片 0a4c93e8b19c9e84682ace3e2e62848d25a37a74a1c6fa7cf4618d480ab1c98f。来源 E:/美术资源生成/output/raidline-home-town-first-supply-formal-v1/qa/集中复验清单.json，supportByPath 1473 项回读一致。美术、敌人设计、音频既有项目交付限本店使用；索引内送审状态为历史信息，不改原件，不导入审稿音画或候选目录。
- candidate_id: town_supply_v1，运行文件 SHA-256 e78efc8e52385dc01b91eb93d5874520dc59c9d5af8e43dec4409bf021e1df6b，算法见清单。按主控 src/town_supply_{art,weather,sound}.cpp 读取子集：56 环境图（仅遮蔽后街景），1080 帧时间线按姿态首次出现保留右119、左121张，19 事件24段原声，三份原始索引。包内 .gitattributes 仅保护三索引原字节，不计作运行文件；其他离线索引字段不是加载入口。
- 验证：逐文件 SHA-256 和字节、296 PNG 解码与尺寸、重复姿态同图、24 WAV 采样数/单声道 PCM16 48 kHz/循环范围、六点映射、YAML 旧条目等价与重算包指纹均通过。pytest 不可用，runpy 直接执行 tests/test_phase1_assets.py 三项通过。无代码、存档改动，未构建、启动、提交或推送。
- 主控接线和复验：在独立档进入便利店、检查遮窗拍击、开门跨槛、搜取并返家；保护 world-search-environment-v1 桌面。回退时撤下本包和登记并配套恢复主控接线，旧版与原件不变。
