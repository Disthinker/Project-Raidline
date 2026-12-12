# 随身背包与野战整备台统一 v4

2026-12-12 用户在主控会话确认背包 v4 试玩验收通过，授权与工程整顿版联合验证并合并。验收程序为 `b32a51c78d84`，联合版验证、程序指纹及回滚说明见[整合记录](engineering-consolidation-v1.md)。

## v4 单独交付时的记录

任务 `ui-field-kit-continuity-v1`，本轮视觉修订 `RL-UI-FIELD-KIT-CONTINUITY-v4`。2026-12-12 用户在已委托本线程设计并接入的同一页上反馈右侧仓储设计较丰富，建议统一画风。以 v3 候选 `6643d4d75e2b` 为对照，仅调整装备与随身区域的呈现。保留 v3 包和记录，不视为验收、提交或合并授权。

- 暗红图章、米色标题、暖灰底色和细格线沿用仓储。左侧缝制装备袋，中间装订清单，右边原账本。用窄皮边和铜件区分材质，标题和页内清单各有统一的对齐线。保留纹理低对比和像素字体。
- 保持原装备、随身格和操作坐标，保留仓外首帧无账本、开合 0.6 倍速及高刷呈现。只复用已有素材和程序绘制，无玩法、存档、依赖或正式美术资源变更。
- 检查中英文、悬停、切换、大小背包与三档窗口，复核仓储及物品布局，候选待人工体验。

## v4 试玩和画面

桌面 **Project Raidline Debug** → 继续游戏，西口按 Tab。左侧袋盖上有铜扣，鼠标移到绷带时原位显示详情，移开后恢复。中间随身清单和右侧仓储共用暖灰格线。收起后按 D 走约一秒，停下再打开，右侧直接露出场景。装备和背包格保持原位。

[新旧画面及悬停对照](<E:/美术资源生成/output/ui-field-kit-continuity-v4/native/compare.html>) · [西口原速](<E:/美术资源生成/output/ui-field-kit-continuity-v4/native/west.mp4>) · [四分之一慢放](<E:/美术资源生成/output/ui-field-kit-continuity-v4/native/west-quarter-speed.mp4>)。录制使用独立西口试验档，SDL 输入驱动本版 App 和 D3D11 离屏渲染，无声。120 Hz 是采样频率，未实测桌面持续帧率。

- 基线 `57d1d6d195b073de5e2d92382ae4e550ec540e04`，分支 `codex/ui-field-kit-continuity-v1`。新增视觉调整限于 `field.rml`、`field.rcss`、`src/app_field_kit.cpp`、`src/ui_field_canvas.cpp`、`src/ui_field_ledger.h`。静态材质只生成一次。工作区代码、样式及测试摘要 `61936f5ad419`。候选程序 SHA-256 `b32a51c78d84e395c04cfc284e678ab71f8879182a3ca48080c77eebc68fd326`。
- [13 组原生采集](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v4/record/recordings.json>) 共 2603 帧。中英文、两种背包、1280×720、1600×900 和 1920×1080 的悬停详情均能显示和收回。仓内外随身区像素保持一致。[对照 v3](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v4/record/comparison-v3-static.json>) 右侧及格子几何一致。西口第 500 帧仓外重开即无仓储，开关分别 43、31 个不同的中间帧。没有调整系统 DPI。
- Windows Debug 全目标构建成功，[功能回归](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v4/functional.log>) 567/567，[性能与延迟](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v4/performance.log>) 5/5。未跑全量 CTest 或远端 CI。
- [试玩包与画面清单](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v4/package.json>) 和[桌面入口回读](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v4/shortcut-after.json>) 已核对。独立档 `--test-profile ui-field-kit-continuity-v4`，上一候选及其独立档、原玩家目录 40 个文件哈希未变。保留[原入口记录](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v4/shortcut-before.json>)。待人工验收，尚未提交、推送、开 PR 或合并。

## v3 历史记录

任务 `ui-field-kit-continuity-v1`，方案 `RL-UI-FIELD-KIT-CONTINUITY-v3`。2026-12-12 用户在 UI 设计线程要求开合速度降至 0.6、提高帧率、分开仓库与背包并委托具体设计。沿用已授权接入游戏的工作树，替代 v2 待验收候选。仅本地修订，等待本版人工体验后再决定提交与合并。

- 卷动保持原方向，时长约 367 / 267 毫秒。高刷新率下在原模拟时钟内复用当前画面合成额外卷动帧，低动效沿用瞬开瞬关。
- 背包保留原装备及格子坐标。独立木背板活页账本承载仓库，以旧纸边、金属环和布签区分材质。权限变化即时生效，仓外没有仓储进退动画。
- 验证西口进出、反转、低动效、防守过界、不同分辨率和分页，核对帧时序、独立试玩档和桌面入口。保留 v2 回滚依据。

## v3 体验与画面

原候选 `6643d4d75e2b` 已被 v4 取代。桌面 **Project Raidline Debug** → 继续游戏。西口按 Tab 开合，在仓库内用 PgDn / PgUp 看页码与红色页标。收起后按 D 向右走约一秒，停下再按 Tab，右边应从第一帧起一直显示场景。返回西口重开，右边应有木背账本，左边的装备、胸挂和背包应始终在原位。中途再按 Tab 可以反向，F3 低动效取消过渡。

- [上下对照](<E:/美术资源生成/output/ui-field-kit-continuity-v3/native/comparison.mp4>) 上为 v2，下为 v3。两次 Tab 按键按帧对齐，保留原速，裁短停顿后重复一次。上方原始 60 fps 帧重复用于上下同屏，无运动插帧。下方是 120 fps 游戏画面。
- [西口原速](<E:/美术资源生成/output/ui-field-kit-continuity-v3/native/west.mp4>)、[逐帧四分之一慢放](<E:/美术资源生成/output/ui-field-kit-continuity-v3/native/west-quarter-speed.mp4>)、[快速反向](<E:/美术资源生成/output/ui-field-kit-continuity-v3/native/rapid.mp4>)、[防守连续过界](<E:/美术资源生成/output/ui-field-kit-continuity-v3/native/defense.mp4>)。原速用 1/120 秒固定步长与 SDL 输入驱动本版 App，原生 D3D11 离屏读回，无音轨。防守使用已建基地独立测试档。未启动桌面游戏代玩。
- [仓内](<E:/美术资源生成/output/ui-field-kit-continuity-v3/native/west1920-inside.png>) 与 [仓外](<E:/美术资源生成/output/ui-field-kit-continuity-v3/native/west1920-outside.png>)。随身页保留冷灰帆布和原格线。右侧是独立硬板账本，用暖灰格、黄铜护角、三组双环、旧纸层和红布签区分材质。折角和装订环不响应输入。仓内开包时账本在原地显现，帆布单独卷起。占用线与格数同源，返还或旧档按钮需要位置时让出该行。低动效与仓储权限变化均即时生效。

## v3 验证边界

- 速度为原来的 0.6 倍。卷边和可见区域用目标纹理的物理像素对齐。游戏沿用原有最高 60 Hz 的事件与模拟节奏。在 120 Hz 及以上显示器的开合帧中，复用本次更新的场景、页面与上层通知纹理，按屏幕刷新与剩余时间最多增加一至两次合成呈现。跳过迟到帧，不补算模拟。无硬件持续帧率结论。
- [九组检查](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v3/record/recordings.json>) 共 6309 帧。1280×720、1600×900、1920×1080 下普通与小背包进出前后，装备和随身格区域逐像素相同。中英文先导画面无标题溢出。西口普通开合各有 43 / 31 个不同的中间帧，低动效为 0。西口第 500 帧仓外重开即无仓储投影和命中，防守第 249 帧离开、第 577 帧返回。防守初验沿用 v2 比较区域时包含新留出的场景缝隙，改为对比同一录制中不透明的木板、活页环和布签，全部一致。
- [120 Hz 补绘](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v3/record/probe120-1280-result.json>) 和 [180 Hz 补绘](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v3/record/probe180-1280-result.json>) 另以 60 Hz 真实逻辑步进后调用合成路径，分别产生 108、216 个变化的中间帧，恢复原进度逐像素一致，进度、访问、角色位置、档案和输入状态未改变。这项检查不覆盖实际显示器扫描与交换链等候。
- 基线 `57d1d6d195b073de5e2d92382ae4e550ec540e04`，分支 `codex/ui-field-kit-continuity-v1`。本地十个源码、样式及测试文件的工作区摘要 `e61c44f82a47`。SHA-256 `6643d4d75e2ba3c4873c1ffa926773ac37c5dd83cfda8a8a2597d585688b12d2`。[试玩包清单](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v3/package.json>) 含 387 个文件。独立 `--test-profile ui-field-kit-continuity-v3` 使用与西口录像相同的起始档。
- [翻至第 2 页](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v3/paging/preview-page-second.png>) 后仓储 2 / 6 的第二格页标亮起，占用数量仍为全仓 26 / 384。按 PgUp 回到第一页，整帧 PNG 与翻页前哈希相同。

- Windows Debug 全目标构建通过。[功能回归](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v3/functional.log>) 567/567，[性能和延迟](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v3/performance.log>) 5/5，原负载及门槛，合计 572 项。包括[五项开合专项](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v3/fieldkit-final.log>)。未跑全量 CTest 或远端 CI。
- [桌面入口回读](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v3/shortcut-after.json>) 已确认。替换前后哈希核对原玩家目录 40 个文件、v2 包与隔离存档均未变化。回滚可恢复[原入口](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v3/shortcut-before.json>)。未提交、推送、开 PR 或合并。

## v2 历史记录

任务 `ui-field-kit-continuity-v1` 沿用同一工作树。方案 `RL-UI-FIELD-KIT-CONTINUITY-v2` 在 v1 候选 `577f9ebeed06` 上修订。用户 2026-12-12 在 UI 设计线程要求“离开仓库后再打开背包，直接不显示仓库，不需要动画”，并将背包开合的具体设计与实现交由本线程负责。原候选 `ad9de78f74a8` 已被 v3 取代，v1 的横移动效及其验收清单已作废。尚未提交、推送、开 PR 或合并。

- 仓储背景、物品、翻页、提示和命中均根据当前权限直接切换。取消旧仓储退场缓存。随身与装备锚点、格线和文字大小不动，仓库外露出世界。
- 打开用 220 毫秒由下向上卷开，关闭用 160 毫秒反向收起。仅在开合期间合成像素布边。关包立即释放交互，快速反向沿用当前进度，低动效跳过过渡。继续遵守保存确认和地面容器的边界。
- 采集西口完整开合和防御经过仓储边界的实机帧，核对动态帧、普通与低动效、回点和原位置。保留 v1 包与存档以备回滚。

## v2 试玩与实机录像

从桌面 **Project Raidline Debug** 选择「继续游戏」，起点是小镇西口。按 Tab 看整备台沿像素布边向上展开，再按 Tab 向下收起。按 D 向右走约一秒，停下再按 Tab，第一帧就没有仓储格。收起后按 A 走回再开，仓储和其余页面一同出现。F3 切换低动效，开合均无过渡。

- [西口全程](<E:/美术资源生成/output/ui-field-kit-continuity-v2/native/west.mp4>) 11.33 秒。[开合慢放](<E:/美术资源生成/output/ui-field-kit-continuity-v2/native/west-quarter-speed.mp4>) 仅截取仓内、仓外各一次开合，以四分之一速度播放。[防御连续过界](<E:/美术资源生成/output/ui-field-kit-continuity-v2/native/defense.mp4>) 使用另一个已建基地测试档。[快速按 Tab](<E:/美术资源生成/output/ui-field-kit-continuity-v2/native/rapid.mp4>) 检查反向开合。原速录像由 60 Hz 自动输入驱动本次游戏库的 App 更新和原生 D3D11 离屏渲染，无声。未启动桌面游戏代玩。
- 通过 `UiFieldCanvas` 在过渡帧合成与物理视口匹配的卷面。格子不缩放，不借动效判定仓储权限。防守进度收进顶栏并随页面展开。关闭后只绘制剩余的收拢画面，不再接受库存输入。保留原有自动保存屏障、低动效、地面容器和出击流程。
- [九组画面检查](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v2/record/recordings.json>) 覆盖大小背包、三个分辨率、英文低动效、基地防守和快速反向。稳定帧左中区域逐像素一致。西口仓库外第 277 帧重开，仓储投影及命中从第一帧即关闭。在 60 帧下开合分别有 13 和 9 个中间帧，低动效为 0。没有更改系统 DPI。
- 20 格 1600 × 900 并发采集时一次第 132 帧 Tab 未打开，原始原因未确定。另一次诊断看见关闭请求正在等自动保存。等待正常保存完成的检查通过，随后[原时序单独复验](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v2/record/small1600-solo-summary.json>) 320 帧通过，第 132 帧如期打开。未改超时或保存策略。
- 全目标重建通过。专项新增三项通过。核对快速切换前后测试档，差异仅有实际行走后的坐标与朝向以及对应校验值，已按实时角色位置和朝向断言整个档案。Windows [回归首轮](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v2/regression.log>) 550/552，并发负载下防御存档复制 P95 4.5792 ms、夜视照明 P95 3.4558 ms 超出 4 ms、3 ms 门槛。并发编译结束后同版、同负载和原门槛[单独复测](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v2/uncontended.log>) 2/2 通过，无门槛变更。本次未跑全量 CTest 或远端 CI。
- 基线与分支沿用 v1。9 个源码、界面及测试文件的工作区摘要 `05e8736c1e97`，程序 SHA-256 `ad9de78f74a842d60af29189df4bed6c05f1aa703339632821ee6ce35eb39d9e`。[程序、资源与录像清单](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v2/package.json>) 和[桌面入口回读](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v2/shortcut-after.json>) 已核对。新建 `--test-profile ui-field-kit-continuity-v2`，与录像同档。原玩家目录 40 个文件和上一候选及其独立档哈希未变，回滚可恢复[先前入口](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v2/shortcut-before.json>)。尚无人工验收或待收协调请求。

## v1 历史记录

任务 `ui-field-kit-continuity-v1`，方案 `RL-UI-FIELD-KIT-CONTINUITY-v1`。2026-12-12 用户在 UI 设计线程 `01a2255d-86fc-7d80-a7bb-da91b630ef0c` 确认对照稿后要求“就按这版接入游戏，完成后给我看进出仓库时的实机切换效果。” 候选 `577f9ebeed06` 已由 v2 取代。尚未提交、推送、开 PR 或合并。

- 基线为 `origin/main@57d1d6d195b073de5e2d92382ae4e550ec540e04`，本地分支 `codex/ui-field-kit-continuity-v1`。主线已含 #239，构建 48466197477 的 Ubuntu 成功、Windows 失败。未引入其他分支。
- 小镇及基地的随身和仓库采用同一个 1280 × 720 原生整备台。沿用像素标题、正文与剪影，保留装备 x40、随身格 x351、仓储区 x819 及原有容器滚动和裁剪。窗口缩放沿用逻辑视口。右栏连同专属快捷提示在 180 ms 内收放，低动效直接切换。
- 访问权以 BaseWorld 为准。正常 Tab 收起后步行再开，防御移动时实时检查。仓储不可用时移除交互和拖放目标。地面容器、出击、物品所有权、存档与移动规则保持不变。
- 检查同一套装备过界前后的位置、翻页与拖放边界和实际渲染帧。保留前一桌面候选 `678c61dc20ce` 和原档以便回滚。待用户正常验收后再交付源码。

### v1 试玩与回放（历史）

1. 打开桌面 **Project Raidline Debug**，点「继续游戏」，从小镇西口独立试玩档开始。按 Tab，确认右栏有仓储格和翻页。
2. 按 Tab 收起，按住 D 向右走约 1 秒，松开后再按 Tab。右栏滑出露出街道，装备栏、胸挂和背包保持位置。尝试在原仓储区右击，不能操作仓库。
3. 按 Tab 收起，按住 A 走回相同距离，再打开。右栏滑回。可用 F3 直接切换低动效。

[小镇西口原速录像](<E:/美术资源生成/output/ui-field-kit-continuity-v1/native/west.mp4>) 的第 249 和 472 帧开始收起与展开。[基地防御连续过界](<E:/美术资源生成/output/ui-field-kit-continuity-v1/native/defense.mp4>) 的第 126 和 290 帧开始切换。两段均为 1280 × 720、60 帧每秒、无声。使用自动键盘输入，经同一构建的游戏库、原生 App 更新及渲染路径，从 D3D11 离屏目标采集。没有启动桌面游戏代替用户验收。

西口和录像使用同一份起始数据。防御录像另用已建家测试档。小镇 B 的防御预检未通过，未绕过预检或改变规则。防守中仅在整备台界面将防守进度与来袭方向放入顶栏，保留存档保护和阻塞提示。

### v1 完成与验证（历史）

- `App::updateBase` 在库存输入前和防御移动后核对仓储权限，离开时取消旧交互。原生投影按是否包含仓储重新生成，退场内容只用于绘制。向内滑动完成前不会点击到右侧未就位的格子。物品和装备仍走原来的查询、命令与保存流程。
- 使用上一版小镇的本机预设模板，仅将构建目录切至当前工作树专属目录。共享安装脚本默认绑定其他任务，没有重绑。VS x64 Debug、Ninja、`windows-debug-local` 全目标重建通过。初次新增测试未等待关闭保存完成，补齐实际等待和过界后通过。关闭逻辑也保留等待期间的随身滚动位置。
- [Windows 定向回归](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v1/integration/regression.log>) 552/552 通过，包括三项新增回归，覆盖无仓储命中、双向稳定和拖动中折返。主线 Windows CI 先前失败的夜视性能与照明画面两项也在本次本地通过。候选未跑全量 CTest 和远端 CI。
- [原生采集记录](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v1/integration/record/recordings.json>) 覆盖 20 格与 54 格、720p / 900p / 1080p，以及英文低动效、连续防御。8 组的装备、胸挂及背包区域在稳定帧逐像素一致，常规动效每次 10 个中间帧，低动效无中间帧。没有单独切换系统 DPI。
- [候选程序与源码指纹](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v1/integration/package.json>) 记录 9 个生产与测试文件的工作区摘要 `2722a153d5bc`，程序 SHA-256 为 `577f9ebeed0675f5e2ee3d69b9048deb8c25a0691e33fd23b2877927e459a853`。候选目录 `E:/Raidline/Build/candidates/ui-field-kit-continuity-v1-577f9ebeed06`，参数 `--test-profile ui-field-kit-continuity-v1`。主备试玩档初始 SHA-256 相同，均为 `732ed71777a2…`。
- [桌面入口回读](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v1/integration/shortcut-after.json>) 和程序资源核对正常。保留 `E:/Raidline/Build/candidates/home-town-full-v3-678c61dc20ce`，回滚时恢复[先前快捷方式参数](<E:/RaidlineBuild/verification/ui-field-kit-continuity-v1/integration/shortcut-before.json>)。已有玩家目录 40 个文件和上版程序、试玩档逐一核对哈希未变。暂无外部协调等待，尚无人验结果。
