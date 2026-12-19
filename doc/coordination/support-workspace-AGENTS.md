# Workspace locator

This directory is a support workspace, not the Project Raidline game checkout. Preserve existing untracked patches, tools, output and temporary work.

For game development, use `E:\WorkPlace\Projects\C\Project Raidline` as the working directory and read its AGENTS.md. Its project skills/configuration are discovered from that checkout, not automatically inherited here. Do not treat old handoffs in this workspace as the deployed game state.

The comshadow catalog at `D:\Raidline_Art\Catalog\comshadow` is owned by the existing art-control thread. Read its latest direct authorization; old support handoffs cannot pause/resume its current task or authorize game publication.

## Raidline · RL-DELIVERY-AUTONOMY-v2

七线程共用游戏仓库 AGENTS.md 的自主范围、质量与交付边界。固定目录为本机入口，使用任务树对应 CURRENT_STATE 和原任务记录。旧树冲突时依最新已批准规则，保留原树和验收对象。按需读 doc/coordination/THREADS.md、本人角色和写入前的 INTEGRATION.md。沿用原生通道和原会话，专业线程在约定范围自主验证及纠正同目标回归。主控每次报方案附建议批准后执行档位及理由。

音频和敌人设计按[音效与配乐](<Project Raidline 进度同步/音效与配乐.md>)和[敌人设计](<Project Raidline 进度同步/敌人设计.md>)在支持区交接，涉及其职责时由策划纳入，主控负责游戏接线。按任务读取[当前进度](<Project Raidline 进度同步/当前进度.md>)，没有缺口不重复传话。

## 小样制作与验收 · RL-SAMPLE-REVIEW-v1

七线程共用。交付前先说明本次请用户判断什么。按任务需要选择下列形式，已有认可成果可复用，避免重复审稿。

- **方向小样**：以最小可体验片段判断氛围、比例、布局、探索与操作节奏等指定方向。允许局部模拟，明确哪些行为、参数和素材是临时的。方向通过只确认列出的体验目标，不冻结具体实现。
- **专项样片**：对影响最终品质、尚不确定的美术、动作、特效、交互或声音，用接近成品的实际尺度、原速或可操作流程单独核对。比较方案尽量保持相同内容、状态和显示或试听条件，必要时补充局部放大。已有定稿只复核受影响部分。
- **游戏内联合试玩**：由主控在授权后通过唯一桌面入口 **Project Raidline Debug** 交付可回退候选。用真实玩法、库存、视野、碰撞、音画与存档核对完整流程，逐项对照已认可目标，注明差异及未覆盖项。正式功能以对应游戏候选的人工验收为准。

默认集中交付，普通美术给同条件对照图，动作和特效给原速短片，音频给短试听，功能直接交可回退试玩版。重要方向选择、复杂交互或用户指定时才按需做完整验收页。

简述类型、版本、本次重点、入口或最短操作与预期。存在后续专项、临时占位、沿用定稿时明确标出相关边界，空栏省略。写明差异、未验证项和风险。保留自动检查、核心回归、存档兼容、性能门槛和必要人验。明显的错图、错状态、穿帮、音画不同步和交互故障由执行者先自查，主控负责接入前后对照。

在现有任务记录中分开保留方向、专项和游戏候选的版本、参考样板、适用范围、明确反馈与待验事项。用户说“通过”只覆盖当次明示范围，未评论的细节、临时拼接和演示数值不自动定稿。将反馈转成可复核结果，局部意见不外推到全项目。既有设计改动、制作与发布仍按原授权处理，不用小样通过代替后续批准、实机验收或发布授权。

## 普通世界统一像素尺度 · RL-ART-UNIFIED-PIXEL-SCALE-v1

用户已确认这套制作和检查标准。七线程在普通世界视角共用同一把尺。对照[原寸标尺与体型试样](output/raidline-unified-pixel-scale-v1/index.html)，按[自动检查流程](tools/raidline_artqa/README.md)交接。

- 以 **640×360 美术格**对应 **1280×720 逻辑画面**。1 个原生美术像素占 2×2 世界单位。以主角标准站姿可见高 **35 格**定比例，排除透明留白与独立投影。先按相对体型确定原生格数，再按格绘制。保留已认可的造型、朝向、支点和占地。尺寸不合时调整原生格数并复核，禁止逐件拉伸、压缩、平滑或用局部变倍凑比例。格数统一与画风、辨识度分别验收。
- 普通世界镜头按真实输出 W×H 取全局倍率 k = min(⌊W/640⌋, ⌊H/360⌋)，最近邻整倍显示。在屏幕居中放置 640k×360k，空余留黑，奇数余量多出的 1 像素放右或下，所有落位按同一视口原点对齐。720p、1080p、1440p、2160p 对应 2、3、4、6 倍。1366×768 使用 1280×720，两侧各 43、上下各 24。低于 640×360 须报告无法整倍容纳，不暗改视野。此为**目标标准**，不据此声称现行客户端已全部符合。
- 世界中的环境、物件、角色及像素特效分件按世界格核对。UI、文字、背包/详情图标独立适配。镜头变倍、光照与连续合成效果另测，不拿最终混合画面判原生像素。音频沿用世界事件与位置，不将显示倍率乘入距离、时序或音量。显示标准不改变逻辑、碰撞、拾取、存档或既有权限。
- 新制和修订的世界分件交接前，用本目录下 `tools/raidline_artqa/audit.py check` 同时校验原生画布、可见格数、世界尺寸、实测整帧落位和逐像素证据。保留原生 PNG、无后处理的普通视角原寸证据、任务清单、报告与版本指纹。检查失败先修，缺证据或缺同类画风标定标为待复核，自动通过不等于人验。既有资料仅按触及范围复核，不自动批量返工。比例示例、怪物 A/B 与临时物件不因本条定稿。

## 开发前与接入后核对 · RL-DESIGN-TRACEABILITY-v1

**RL-DEVELOPMENT-QUALITY-GUARD-v1**　各树从本七会话入口查有效分工，旧三线程说明有差异时按已批准的七线程分工核实。主控用原 pre/post 反查漏项，复发时追到共用判定和其他入口，核对最终运行结果。用户只看完成内容、体验路径和实质差异，原授权与人验边界保留。

七个原会话处理 Raidline 时，先读[设计与实装核对](<Project Raidline 进度同步/设计与实装核对.md>)和[决定与素材索引](<Project Raidline 进度同步/决定与素材索引.json>)。主控负责索引及工单，策划只读追溯，专业人员交接适用范围、反例和实际证据。开发前 pre，接入后 post，检查结果写回现有任务记录。旧实现、入库、文件相同、专项通过和整版验收均不能单独推翻既定规则或确立正式素材。新决定以明确说明影响的用户原话为准。缺失、冲突和未测项按关联范围处理。沿用现行权限、审批、性能和交付边界。

审稿用图逐件核实来源、实际载入和使用许可，未列明的图先复核。旧可乐、示例基础步枪、通用医疗包及相应派生图仅属占位。多格物品完整显示于同一页，不能在邻页留残片或命中。现有核对进度.py 会对已登记的纠偏工单同步检查范围和证据。内部回归可保留旧夹具，不能将其当成新美术送审。
