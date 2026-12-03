# 枪械详情页 · RL-UI-WEAPON-DETAILS-v7

用户要求空挂位围着枪摆放，装入配件后仍留在原位，并要求同枪实机对照和独立试玩包。Windows 候选 `547cc35158bb` 已通过用户验收，用户要求提交并合并。

详情页按挂位类型在枪图四周预留固定位置，以当前枪型、护木和挂载条件决定显示哪些卡片。已标定的引线跟随枪械像素图上的锚点，电池随所属设备卡片显示。展开换电区时，四周卡片进入对应的紧凑布局。

在同一份隔离存档中，资产 9 的 M14 连续完成三次正常改装。四张实机截图对应存档修订 1 至 4。默认的瞄具位和特殊组件位在四张实机截图中坐标相同。护木开放的五个附加位置在随后安装手电时保持原位。试玩包使用第一次操作前的那份存档。

像素验证覆盖八种已配置图示的枪型和一种后备显示枪型，检查空挂位、具备护木、已装设备、换电以及中英文窗口。Windows 定向测试 26/26 通过。

[同枪实机对照](<E:/美术资源生成/output/ui-weapon-details-slot-layout-v7/same-rifle/同枪装配前后.png>) · [试玩说明](<E:/美术资源生成/output/ui-weapon-details-slot-layout-v7/试玩与验证.md>) · [同枪坐标记录](<E:/RaidlineBuild/verification/ui-weapon-details-slot-layout-v7/same-rifle-check.json>) · [包清单](<E:/RaidlineBuild/verification/ui-weapon-details-slot-layout-v7/package-manifest.json>)

---

# 枪械详情页 · RL-UI-WEAPON-DETAILS-v6

用户取消 v5 侧栏设计，指定在手电与激光指示器的安装位旁显示手机样式的电池图标。v5 开发已停止。v6 Windows 独立试玩候选 `934c6e00e219` 等待玩家体验验收。

每个已安装的用电设备在自己的部件卡右端显示一枚电池。小尺寸横向外框用两阶像素处理圆角，右侧留出电池正极。剩余电量连续映射到 28 个逻辑像素，30% 及以下为红色，耗尽时红色空框轻微呼吸。低动效显示固定亮度。玩家点击该图标可独立换电，紧凑布局在电池旁显示设备名称。

点击区域由当帧的安装位卡片生成，并绑定设备实例。详情页通过已有领域投影读取电量。旧侧栏位置的点击不触发换电。试玩档有 70% 的主手电、满电副手电和 30% 的激光。验证覆盖三个窗口尺寸、无设备、分设备卸电及换电。

[试玩说明](<E:/美术资源生成/output/ui-weapon-details-mount-battery-v6/试玩与验证.md>) · [原生录屏](<E:/美术资源生成/output/ui-weapon-details-mount-battery-v6/设备电量-实机录屏.mp4>) · [包清单](<E:/RaidlineBuild/verification/ui-weapon-details-mount-battery-v6/package-manifest.json>)

---

# 枪械详情页 · RL-UI-WEAPON-DETAILS-v4

用户在 v3 独立试玩后要求三格铺满设备图案，并重画耗尽闪电。Windows 体验候选为 `fa3cccfbbfac`，等待体验验收。

电量从左到右直接填入设备剪影，灯头、筒身、激光开关和底座都参与填色。两个单像素分隔贯穿外形。耗尽时使用镂空红壳和带尖端、转角、亮面与暗面的实心像素闪电。沿用 1.6 秒呼吸周期，F3 低动效显示固定亮度。

继续游戏后按 Tab，右键仓储左上角的 M14，选择「枪械详情」。三设备从上往下为 70%、100%、30%。卸下一节电池后收起换电层，即可观看空壳与闪电。实机检查覆盖 1280×720、1600×900 英文低动效和 1920×1080。

[试玩记录](<E:/美术资源生成/output/ui-weapon-details-device-power-v4/试玩与验证.md>) · [录屏](<E:/美术资源生成/output/ui-weapon-details-device-power-v4/设备电量-实机录屏.mp4>) · [校验清单](<E:/RaidlineBuild/verification/ui-weapon-details-device-power-v4/package-manifest.json>)。独立试玩包与上一版分别保留。

---

# 枪械详情页 · RL-UI-WEAPON-DETAILS-v3

用户要求取消常驻武器手电栏，在枪图右侧从上到下排列每台设备的电量图标。2026-12-03 用户明确选择「同时接入装备、兼容挂位和独立电池」。Windows 体验候选 `8d6e6953b3f5`，等待玩家验收。

## 体验与行为

继续游戏后在基地按 Tab，从仓储右键 M14，选择「枪械详情」。试玩档从上至下装有 70% 的武器手电、100% 的副手电和 30% 的激光指示器。AKM 可检查无设备状态。点击一个图标可展开该设备的换电操作，再次点击收起。低动效设置沿用基地整备台 F3。

- 电量大于 70% 时亮三格绿灯，30% 以上至 70% 亮左边两格绿色，有电且不超过 30% 时亮左边一格红灯。电池耗尽或未供电显示红色空轮廓，贯穿轮廓的红闪电以 1.6 秒为周期呼吸。低动效下闪电保持常亮。
- 图标按手电在前、激光在后排列，同类用稳定的设备实例顺序。分格、耗电和换电分别读取各自的已装电池。收起时保留底部属性和部件说明，换电层仅在选中设备时显示。
- 正式补给增加副手电、激光指示器，各沿用基础枪灯的 150 购价，均使用通用电池。沿用原有的两种游戏枪型和已有配件前置条件，新增两个独立挂位。原有装配、拆卸、携行、清障、丢失与存档合同沿用现有领域命令。活动中 U 联动枪上设备开关，各电池按各自真实状态耗电。世界照明继续选取正在输出的手电；激光本次交付设备供电与详情显示。
- 原生设备命中区与绘制共用布局。基于 1280×720 逻辑坐标，右侧留出 120 单位宽的图标列和 12 单位间隔。正常模式与低动效模式使用同一命中区。UI 仅读取实例与实时电量。

## 验证与交付

[试玩与验证](<E:/美术资源生成/output/ui-weapon-details-device-power-v3/试玩与验证.md>) · [实机录屏](<E:/美术资源生成/output/ui-weapon-details-device-power-v3/设备电量-实机录屏.mp4>) · [独立包清单](<E:/RaidlineBuild/verification/ui-weapon-details-device-power-v3/package-manifest.json>)。v2 原试玩包单独保留，桌面光照入口沿用用户指定的配置。

---

# 枪械详情页 · RL-UI-WEAPON-DETAILS-v2

用户选定「部件围绕枪摆放，属性退到次层」的修订稿并授权接入游戏。野战整备台的低像素材质、点阵字体和暗色基调作为视觉基准。本阶段 Windows 原生候选等待体验验收。程序 SHA-256 为 `5dba7a7ffadc5b53f82398665039aa1a915c96d5ab562ce7a71a83c4e4b189e1`。

## 从整备台进入

独立包内运行「试玩枪械详情.cmd」，选「继续游戏」，基地按 Tab 打开整备台。从右侧仓储中右键武器，选「枪械详情」。AKM 在仓储第四行，自第三列起。带手电的 M14 在左上角。按 Esc 或右上角返回按钮回到原仓储位置。试玩包使用自己的测试档。

## 页面与输入

枪身沿用游戏合成图，在整数倍率下以最近邻采样显示。部件标签沿枪身四周排列，连接点来自美术数据；缺少点位时单独显示标签。开页时引线在 160 毫秒内展开。鼠标指向标签时标签和引线同时提亮。基地整备台内可按 F3 切换低动效，随后进入详情会直接显示完整引线。

页底六项属性、已装部件、手电状态和电量来自当前物品实例。带手电时展开换电区，沿用原有分页、拖入、取消和卸下操作。布局由整备台使用的 RmlUi 实例加载，游戏投影、渲染和命中区来自同一客户端。RmlUi 资源缺失时走已有详情视图。

## 体验与工程验证

- 实机前后对照使用同一型号、同三件配置的 AKM。另录制默认配置、悬停、换电和返回状态。覆盖 1280×720、1600×900 英文低动效与 1920×1080。独立测试档内的 M14 配有手电及 12 个可用电池物品，供复验翻页和换电。[改前](<E:/美术资源生成/output/ui-weapon-details-design-v2/已装部件-现状实机.png>) · [改后](<E:/美术资源生成/output/ui-weapon-details-native-v2/standard-1280/screen-1280-gun.png>) · [实机录像](<E:/美术资源生成/output/ui-weapon-details-native-v2/枪械详情-实机.mp4>)
- Windows 本地相关测试 119/119 通过，包含绘制位置与拖放目标一致性。采集宿主链接同一游戏客户端库，通过游戏输入路径验证右键进入、分页、丢弃拖动、装入与卸下、失焦、存档及返回。视频光标为录制辅助。此候选的验证范围为 Windows。[测试日志](<E:/RaidlineBuild/verification/ui-weapon-details-native-v2/focused.log>) · [输入验证](<E:/RaidlineBuild/verification/ui-weapon-details-native-v2/standard-1280.log>) · [程序与采集宿主指纹](<E:/美术资源生成/output/ui-weapon-details-native-v2/native-fingerprints.json>)
- [独立试玩包](<E:/美术资源生成/output/ui-weapon-details-native-v2/枪械详情-部件环绕-Windows.zip>) · [包内逐文件校验](<E:/RaidlineBuild/verification/ui-weapon-details-native-v2/package-manifest.json>)
