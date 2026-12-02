# A 野战整备台 · 低像素原生样板

方案 RL-UI-LOADOUT-UPGRADE-v1，候选 ui-field-kit-pixel-v1。用户在 UI 专项会话选定 A 并要求适配低像素游戏，随后指定保留桌面光照入口，使用独立试玩包。用户已验收 e0443172e641 的整体功能，要求按现代丧尸末日氛围调整配色。用户于 2026-12-03 明确通过 RL-UI-FIELD-KIT-ASH-v2（c07c0e335832）视觉验收。后续页面以本版的低像素轮廓、黑蓝帆布、炭灰金属、干血材质和状态色为基准。[新版画面、试玩与验证](<E:/美术资源生成/output/ui-field-kit-ash-v2/视觉复验.md>)。以下保留功能验收版记录。母版为 origin/main 的 fda6fa3d7ad7821cad0f32d1b5679ef2fa9ff01e。本地 Windows Debug 程序 SHA-256 为 e0443172e6417bfe3ded17110b031dcff66caed9a2764d06a63dbeed2e2ce565。游戏源与打包文件逐项指纹见[候选清单](<E:/RaidlineBuild/verification/ui-field-kit-pixel-v1/package-manifest.json>)。

## 试玩与对照

[直接试玩](<E:/Raidline/Build/candidates/ui-field-kit-pixel-v1-e0443172e641/试玩野战整备台.cmd>) · [完整 Windows 包](<E:/美术资源生成/output/ui-field-kit-pixel-v1/野战整备台-A-低像素-Windows.zip>)。解压后从同名脚本启动，选择「继续游戏」，在出生基地按 Tab 打开整备台。入口使用程序旁的 test-profiles/ui-field-kit-a 独立存档。点仓储左上角的可乐看纸签，拖到长枪槽查看拒绝原因，再拖入背包医疗包右侧的空格查看落位、占格和负重变化。F2 对照旧页，F3 减少动效，Tab 收起。

[相同数据的原版画面](<E:/美术资源生成/output/ui-field-kit-pixel-v1/legacy-1280-normal.png>) · [新版普通态](<E:/美术资源生成/output/ui-field-kit-pixel-v1/field-1280-normal.png>) · [选中可乐](<E:/美术资源生成/output/ui-field-kit-pixel-v1/field-1280-detail.png>) · [18 秒实际窗口录屏](<E:/美术资源生成/output/ui-field-kit-pixel-v1/field-kit.mp4>)。只有基地可访问仓储时走这套呈现；地面箱子、突袭背包及其他页面沿用项目已有路径。试用包适用于当前装有 MSVC Debug 运行环境的 Windows x64 机器。

## 页面与动作

- 左列展示八个装备槽和地面投放区。选中物品时左上方出现详情纸签。中央是动态胸挂和背包分舱，纸面上同时显示短格位索引与物品中文名称。右侧托盘保留仓储分页、暂存返还与旧档整理等条件入口。没有独立图标的既有物品依赖名称显示；同图标的医疗用品通过格位与名称区分。
- 按照用户选择的帆布野战台制作一张无字本地候选材质，按 160×90 降采样、限制调色板、最近邻输出 320×180。只有材质和物品插画采用像素采样，中文、标题、数字独立排版。卡片和选框保留直角。1920×1080 沿用全游戏 1280×720 逻辑画布缩放。资源位于 assets/ui/field_kit。
- 页面打开时约 180 ms 减淡暗层；悬停沿用库存稳定停留门限，单击固定纸签。纸签用约 180 ms 的二次缓出和 2 个逻辑像素为单位的位移展开，更换物品时取消前一目标。开始拖动让出详情区域。网格和命中区固定，关闭即时归还输入。低动效模式直接显示终态。实际业务回执触发短暂边角标记和原有本地化反馈；交互无需等待过渡。F3 为当前会话切换。
- 游戏 App 持有现有 SDL_Renderer。RmlUi 6.3 与 FreeType 2.14.1 静态链接；SDL 3.4.10、SDL3_image 3.4.4。RML/RCSS 定义正式页面锚点和样式，原生库存视图提供分舱、物品、回执和拖动查询。SDL 在同一渲染器及同一组布局框中绘制动态图标、文字并用于命中。只在资料修订、分页、滚动或视图切换时重建可见库存投影。缺失画布关键资源或无法绘制时恢复旧页。本页动效采用既有设备与 UI 时钟，生产依赖中只有 RmlUi 这一套新增页面运行时。[画布生命周期与技术验证](<E:/RaidlineBuild/verification/ui-field-kit-pixel-v1/renderer/原生画布验证.md>)
- [审阅工作台](<E:/美术资源生成/output/ui-field-kit-pixel-v1/review/打开方案比较.cmd>)提供同状态原版/A/B/C 对照、重播、四分之一速和低动效。A 使用本候选的实机端点，B/C 保留设计稿。实际拖放、回执和落盘见上面的试玩入口。工作台还提供十个 A 版实机状态。纸签坐标可在详情状态微调，导出带基线 SHA-256 和稳定选择器 #detail 的补丁，校验通过后写入选定的新 RCSS 副本。[微调验证](<E:/美术资源生成/output/ui-field-kit-pixel-v1/review/qa/detail-tuning/status.txt>)将 (35,104) 改至 (41,96) 后，使用这个 RCSS 的[原生窗口](<E:/RaidlineBuild/verification/ui-field-kit-pixel-v1/final-e0443172e641/tuning-preview/field-1280-detail.png>)与工作台预览的整幅图逐像素相同；同次试验的正常态与原候选相同，拖放和重新读档通过。审阅工作台和可单独运行的游戏包分别存放。[审阅说明](<E:/美术资源生成/output/ui-field-kit-pixel-v1/review/审阅说明.md>)

## 核验记录

- 最终 Windows x64 Debug 编译链接成功。聚焦 11 个目标共 119 项用例通过，覆盖库存布局、容器边界、交互、延迟及命令语义。[构建命令](<E:/RaidlineBuild/work/ui-field-kit-pixel-v1/build.cmd>) · [最终 CTest](<E:/RaidlineBuild/verification/ui-field-kit-pixel-v1/final-e0443172e641/focused-ctest.log>)
- QA 宿主链接候选程序同一组库，在 Windows D3D11 游戏窗口注入 SDL 事件并读取完整游戏帧。1280×720、[1600×900](<E:/美术资源生成/output/ui-field-kit-pixel-v1/field-1600.log>)、1920×1080 三个游戏窗口档位分别验证拖放到错误装备槽、实际拒绝反馈、成功转入背包及重读隔离存档。现场系统显示缩放为 100%。录像为 1280×720、30 fps、540 帧，无音轨。空仓、满仓 384/384、长英文名称、翻页、武器详情模态返回、失焦取消捕获和 F2/F3 往返均已验证。[渲染与输入日志、帧时间、内存](<E:/美术资源生成/output/ui-field-kit-pixel-v1/原生验收记录.md>) · [最终库与采集宿主指纹](<E:/美术资源生成/output/ui-field-kit-pixel-v1/native-fingerprints.json>) · [缺少资源时的回退对照](<E:/RaidlineBuild/verification/ui-field-kit-pixel-v1/final-e0443172e641/fallback.log>)
- 同款 1280×720 静态基地整页，每组预热 90 帧、采样 360 帧。平均/P95/峰值帧时间，原版 8.33/12.61/23.74 ms，A 版 9.14/10.10/12.89 ms，低动效 9.08/10.83/13.47 ms。三个进程工作集峰值分别为 142.70、143.53、143.32 MiB。此为本机 Debug 静态场景整帧采样。
- 系统级高 DPI、多显示器切换、Linux 构建及远程 CI 均未在此候选上验证。此后用户已通过整体功能验收，配色修订及视觉复验见文首新候选。
