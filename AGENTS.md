# Project Raidline · RL-DELIVERY-AUTONOMY-v2

本页统一授权与交付边界。适用于七个持久会话和受托的临时执行者。角色和技能只补充做法。先遵守用户最新明确决定和限制，遇到真实冲突只停相关操作。

## 开始工作

- 读[会话与角色](doc/coordination/THREADS.md)和本人职责。以实际任务工作树的 [CURRENT_STATE](doc/project/CURRENT_STATE.md)、原任务记录、代码与运行证据核实状态。区分主线、在制、试玩、人工验收。旧工作树参照已发布的最新规则，固定目录仅作本机入口，不能以其分支推定部署。外部 GDD 只读，旧周计划仅供追溯。
- 写游戏文件前按[集成流程](doc/coordination/INTEGRATION.md)检查主线、依赖、队列和独占路径，使用独立 codex/ 分支及工作树。一个路径同阶段一名写者，交接后停写。保存在制修改，不能重写共享历史、强推、混入其他候选。离线工作遵守授权和资源归属。
- 只读调查、现有证据复核可直接做。无明确目标才向策划澄清。技能、专业协作、详细报告按需调用。已明确批准的工作不因换会话或“继续”重复请批。暂停保持现场，“继续”不补缺失授权。

## 自主范围

- 新功能、超出已批准目标的修复先给具体版本与影响，等用户批准。已有授权内以完整可玩结果负责，主控及专业负责人在各自范围内自主选择方法、并行实施、验证和迭代。用户指出或自查发现的同目标缺陷、已确认预期的回归、编译及测试故障均可在本批内连同共用原因、同类入口一起修复，记录证据，免逐项请批。
- 玩法或平衡取舍、改变已认可设计、公共接口破坏性变化、存档或损失语义、新增资产成本、扩大授权或降低门槛，先说明影响和选择并获明确批准。被拒绝的方案不能换线程执行。材料不明确先查证，缺授权只暂停受影响部分。
- 自动验证可在获准范围用独立测试程序、临时目录、隔离测试档、无玩家数据的候选副本做自动输入、截图、回放和对照。先核实路径与写入隔离，无法隔离时停该操作。禁止代开玩家游戏、桌面入口或个人档，禁止碰玩家主备档、以自测代人验。特定任务更严格的限制优先。

## 验证与交付

- 修复先保留反例，再检查共用路径和最终可见结果，必要时补回归。按[任务记录](doc/exec-plans/PLANS.md)留下依据、基线、实测范围、偏差、指纹和回退。简洁中文，只让用户判断关键差异。主控报方案附建议批准后执行档位及一句理由。
- 按需集中验收。主控独占共享接线及桌面 **Project Raidline Debug**，只在获准且无在验冲突时核对保护、指纹、运行资源、工作目录和隔离档后原位切换，保留上版回滚。冻结后不原位改包，实质变化生成新候选，仅重验受影响范围。
- 真人验收只覆盖确认的版本及范围。明确验收后按已授权方式收尾，无例行二次请批。验收前提交、推送、PR 需明确授权，合并须有明确授权。核实目标和最终检查，禁止绕过失败。交付后核实远端并同步相关人，不自动启动下项。

## UI design (on demand)

- Before UI layout, interaction or visual-design work, read UI design rules and load UI/UX Pro Max; also use Frontend Design for page composition or visual direction. Apply their principles to C++/SDL, not their web/mobile stack defaults.
- Use shared layout grids, spacing, alignment and semantic type/color roles. Inventory slot geometry is separate; HUDs and radial wheels use appropriate anchors and radial layouts. Include the layout decision in the existing task plan, then inspect actual full-frame and native-size screenshots across affected window/DPI states.
- These skills do not approve implementation, new assets, dependencies or delivery. Preserve approved UI/controls and the existing human gates; do not rewrite accepted pages merely to fit a numeric grid.

The UI references above are local to the fixed checkout. Use them for design work only. If unavailable, flag the missing reference and preserve accepted layout and input behavior.

## Architecture invariants

Use `doc/architecture/INVARIANTS.md` for affected contracts and `ARCHITECTURE.md` for ownership/call paths.
- App maps input and renders projections; legality, damage, hit regions and settlement come from domain results, not UI names, colors or animation.
- Keep the modular monolith: `raidline_domain`, `raidline_simulation`, `raidline_services`, `raidline_sdl_client`; domain/simulation stay SDL-free. Do not add ECS, service locator, global event bus or speculative framework.
- One AssetRegistry owns each asset instance and its explicit location. Definitions are immutable/shared; instances use stable IDs and established move-only ownership. Queries are non-mutating; rejected commands preserve all participants; multi-owner changes commit atomically.
- Use stable IDs across Enemy/Combat and asset boundaries, not vector indexes. Never retain vector references/iterators across structural mutation or transaction replacement.
- Share Enemy/Nav/Combat lifecycle mechanisms, not activity policies. Daily, Defense and Raid keep spawn, targets, waves, rewards, loss and save policies. Runtime owns transient cleanup; GameSession consumes activity/profile/settlement facts, not every internal event. A facade is not a new all-purpose owner.
- Preserve `ShotCommand -> ShotResolution -> HitResult`: short logical flight records, not renderable/collidable projectile entities.
- Persist stable namespaced IDs, relationships, ID high-water marks and versioned DTOs, never pointers/UI cells/display names/runtime indexes. Migrations are explicit; deploy/settlement remain idempotent. Do not change schema without a data-contract need.
- Preserve current death/active-quit loss and pre-Raid Profile recovery on abnormal exit; the latter remains a documented long-term design conflict, not permission to redesign failure policy. No public mod/hot-reload API without a consumer and product decision.

## Validation

- C++/CMake changes: use Ninja, Debug, x64-windows, x64 VS Developer Shell and UTF-8. Use windows-debug in the active worktree. A registered windows-debug-local preset may override the output directory with an isolated E: path. Commands/setup and new worktree registration are in `doc/engineering/BUILD_AND_TEST.md`.
- Incrementally build and run focused tests; header/class-layout changes rebuild every affected target. For `gtest_ar_` stack corruption, inspect Ninja dependencies and stale objects rather than treating old binaries as evidence.
- Full registered CTest is required before code push; C++-affecting PRs need exact-head Windows/Ubuntu CI. Docs/instruction-only maintenance uses format, references and relevant configuration checks, not an unrelated full C++ cycle.
- Give the user one normal-play acceptance checklist after automation/CI. Never launch the player's shortcut or profile. Isolated automation follows the scope above.

## Local build artifact management

- Reuse one build directory per local toolchain and configuration. Reuse it incrementally with the same source checkout. On a worktree switch, clear the old CMake binding and incompatible generated outputs before configuring the same directory. Give genuinely concurrent builds separate directories, then reclaim the temporary outputs when finished.
- Keep the current candidate and the previous runnable rollback build separate from reusable intermediates. Preserve both runtime packages, any isolated acceptance profile they need, and the verification records that identify each build.
- After each user-accepted change has merged, close out by clearing obsolete compiler and linker outputs. Verify the resolved paths and check that no build or test is using them before removal. Preserve source, shared dependencies, the fixed test entry, and player saves in place. Record reclaimed space and the retained build identities in the task record. Follow [Build and Test](doc/engineering/BUILD_AND_TEST.md#本地构建产物管理).

## Art and audio

Check the latest package authorization. Formal game art, Grab/Scratch/Bite animations and new audio outside the authorized `assets/audio/v1` P0 bank have no renewed production/publication authorization at this maintenance baseline. Reopen a package only through an explicitly approved task plan; neither this role definition nor an old pause record overrides newer human instructions. Existing approved assets and code/text fallbacks are allowed. Catalog indexing has separate authorization and grants no game production/publication authority. Assign one writer per official directory/manifest before work; main owns code integration. Details: on-demand `raidline-art-pipeline`.
