# 野战整备台 · 像素字与装备剪影

## 当前候选 · RL-UI-FIELD-KIT-NEUTRAL-v4

用户要求物品占用后沿用空格的底色和框线。独立试玩候选为 `ebfa6b4c3894`，用户已于 2026-12-03 体验验收通过并明确要求合入主线。装备槽保留原框，胸挂、背包及仓储直接在原网格上绘制物品。图像透明处可以看到跨格线。物品名和数量沿用像素字，悬停、选中、拖放及耐久反馈继续显示。

[调整前](<E:/美术资源生成/output/ui-field-kit-type-v3/slots-idle.png>) · [调整后](<E:/美术资源生成/output/ui-field-kit-neutral-v4/slots-idle.png>) · [18 秒实机录屏](<E:/美术资源生成/output/ui-field-kit-neutral-v4/field-kit.mp4>) · [独立试玩](<E:/Raidline/Build/candidates/ui-field-kit-neutral-v4-ebfa6b4c3894/试玩野战整备台.cmd>) · [比较工作台](<E:/美术资源生成/output/ui-field-kit-neutral-v4/review/打开方案比较.cmd>)。

Windows x64 Debug 的 119 项聚焦回归通过。11 处取样确认占用时可见格底和格线的 RGB 与对应空格一致。三个窗口尺寸通过拖放拒绝、转移与存档重读；另验八个装备槽位和主副槽转移。比较工作台在两种渲染器分别核对八个端点；独立串行复验时，导出的微调样式在原生窗口与预览逐像素一致。[像素取样](<E:/RaidlineBuild/verification/ui-field-kit-neutral-v4/pixel-check.json>) · [回归日志](<E:/RaidlineBuild/verification/ui-field-kit-neutral-v4/ctest.log>) · [包清单](<E:/RaidlineBuild/verification/ui-field-kit-neutral-v4/package-manifest.json>)。

## 上一候选 · RL-UI-FIELD-KIT-TYPE-v3

RL-UI-FIELD-KIT-TYPE-v3。上一版末日配色已经由用户验收，作为[后续页面视觉基准](../../project/UI_VISUAL_BASELINE.md)。用户另行要求像素风格字体，并减少左侧栏的常驻文字，使用对应装备的剪影。改动集中在原生基地整备页。本轮候选 SHA-256 为 ddd1b98b0e5e7d7074f2fbe941d11b230cb2d98fe7aa2557eba4f1a5ae36a89f，等待用户体验验收。

## 画面与试玩

[已验收的配色版](<E:/美术资源生成/output/ui-field-kit-ash-v2/field-1280-normal.png>) · [当前整备页](<E:/美术资源生成/output/ui-field-kit-type-v3/field-1280-normal.png>) · [悬停背包](<E:/美术资源生成/output/ui-field-kit-type-v3/slots-hover-4.png>) · [18 秒运行录屏](<E:/美术资源生成/output/ui-field-kit-type-v3/field-kit.mp4>) · [独立试玩](<E:/Raidline/Build/candidates/ui-field-kit-type-v3-ddd1b98b0e5e/试玩野战整备台.cmd>)。在主菜单选择「继续游戏」，回到基地按 Tab。把鼠标移到上排护甲或已装备的背包，观察槽位下方的名称。也可以将仓储里的 MP5 拖到 1 号槽，再移到 2 号槽。F2 可对照原版，F3 可切换低动效。

八个槽位采用四格穿戴区、两条长枪槽以及并列的手枪和近战槽。空位使用灰色剪影，已装备槽增加实心边与实物图或亮色剪影；仅武器槽常显原有快捷键。悬停时显示槽位及装备名称。槽位正式坐标来自 RCSS，绘制、弹匣子槽与命中沿用同一组布局框。

字体为 Fusion Pixel 12px 比例简体中文版本，采用原始 OpenType 文件，在页面标题、动态物品名、数量、提示与菜单文字上共用。字号较大的标题以原始字格的整数倍排版。动态文本使用 FreeType 缓存 12px 单色字形并以最近邻绘制，保持原有翻译、换行与裁剪。字库覆盖扫描到的项目 src 下 CPP 文件中全部 1,023 种基本区汉字。字体及上游授权文本位于 assets/ui/fonts。发布包摘要 287f40992540e25f11fea7498e7ffff1f4c1da745695be2a584a4575598c6c5b，随游戏分发的 OTF 摘要 61238f5225e9625110e253ec901133d48b945ff30529b4af98b2f0e320ede4fe。[字体原始发布](https://github.com/TakWolf/fusion-pixel-font/releases/tag/2026.11.10)

## 验证

- Windows x64 Debug 的 119 项聚焦回归通过。原生游戏窗口验证八个互不重叠的槽位、悬停提示、MP5 从仓储装备到主长枪槽、转入副长枪槽及读档后的真实位置。[回归日志](<E:/RaidlineBuild/verification/ui-field-kit-type-v3/ctest.log>) · [装备实机检查](<E:/美术资源生成/output/ui-field-kit-type-v3/slots-1280.log>)
- 1280×720、1600×900、1920×1080 三档在 Windows D3D11 窗口复测打开、拒绝落位、成功拖入背包和重新读档。另验空仓、英文满仓、长名称、详情模态、失焦和 F2/F3。系统显示缩放为 100%。视频用真实游戏客户端库和标准 SDL 事件队列录制。
- 工作台包含当前候选、已验收版的对照及状态预览。D3D11 和软件渲染分别通过八个端点的像素比对；详情牌微调导出、新样式加载及画面对照通过。[审阅入口](<E:/美术资源生成/output/ui-field-kit-type-v3/review/打开方案比较.cmd>) · [复验输出](<E:/RaidlineBuild/verification/ui-field-kit-type-v3/review.log>)
- 打包独立测试档、外置运行资源、字体和随附许可。上一版试玩包可独立回看。本轮未测试真实高 DPI 系统及 Linux 构建。[文件清单](<E:/RaidlineBuild/verification/ui-field-kit-type-v3/package-manifest.json>)
