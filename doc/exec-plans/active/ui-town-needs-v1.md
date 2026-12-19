# 物资清单 · ui-town-needs-v1

MAIN-ECO-UI-20261219-01 / home-town-economy-v1 / RL-HOME-TOWN-ECONOMY-v1 / ui-designer

主控转达用户批准「完成商店 v5、物资清单、真实交易与关联素材的联合开发」。仅清单的显示与输入。主线 #249 ad2d4448d598c69da3733828105018c8bdc1c2d4，codex/ui-town-needs-v1，独立树 C:/Users/Administrator/.codex/worktrees/ui-town-needs-v1/Project Raidline。按登记文件移入主控树，退回时撤去这三份源码及主控对应调用，无存档改动。

D12 与背包 v1.1。只处理主控提供的全量可选物资投影，每个稳定 ID 一行。基地已有量和临时随身量不重叠，需求和手动储备取较大值。带足隐藏缺口、丢弃恢复，不推算未选配方或带回结算。清除仅针对手动储备。按 ID 交还一次意图，不保存模拟数据。

1280×720 逻辑画面，背包上覆盖暗色夹册。左侧名称、数字列右对齐，标签页分开缺口、手动储备、全部物资，八行一屏。编辑只展示当前物品。12 像素字为辅助，正文 18，标题 24。窄窗共用逻辑坐标与裁剪，长名在编辑页完整展开。沿用项目像素字和低饱和暖灰，焦点加形状，缺口不依赖颜色。UI/UX Pro Max 对照键盘、焦点、反馈及可撤销操作，Frontend Design 对照内容优先与视觉层次。无需新贴图或运行时。

先核实登记、D12、整合及旧封存边界，再完成接口、可见结果、专项测试和版本交接。主控负责真实数据、存档、角标、N、输入隔离、CMake、桌面、联合复验。验收前不提交、发布或改旧商店。

## 交接与复验

- 登记 ui-town-needs-v1。主控在 CMakeLists.txt 的 SDL 客户端加入 src/ui_town_needs.cpp，在 cmake/RaidlineTests.cmake 的 RaidUiTests 加入 tests/test_ui_town_needs.cpp。保留头文件 src/ui_town_needs.h。界面类默认可构造，不持有存档引用。
- 背包 N 非重复按下时 open() 并消费该事件。开着时一律独占输入，鼠标按事件所在位置投影至 1280×720，视口外传 std::nullopt。包含失焦、离窗、滚轮及释放的事件交 handle(event,rows,pointer)。在背包上层同一逻辑画布 draw(renderer,text,rows,pointer)。不要透传 None、关闭按键、释放或拖拽到背包或世界。切档、切场景时收起。
- 接口 Row{id,name,base,carried,required,reserve}。主控在制树 src/town_needs.cpp 的 projectTownNeeds 只列有关联的 ID，按可选物资全集补零并提供本地化名称与稳定顺序，否则零库存无需求物品无法主动设目标。保持 ID 唯一非空。缺口按 max(required,reserve) 扣除 base 和 carried 后截到零。
- Action.kind 为 UiTownNeeds::Kind。Close 关闭清单，Set 与 Clear 交 SetSupplyTargetCommand 按 id 和 target 提交，成功后重新投影。主控在制 src/economy_domain.cpp 拒绝 pendingRaid 与超过 9999 的目标。储备 1 至 9999，清除单独返回 0。需要主控根据真实可写状态控制入口及反馈拒绝，不给玩家虚假保存成功提示。菜单关闭不清除储备。
- 鼠标点击标签、整行、加减与保存。Tab 或左右切页，滚轮、分页键、首页、末页和上下键浏览。Enter 编辑或确认，数字键改量，退格修正，超限不可保存。编辑中右键或 Esc 撤销本次，N 整体收起。余量足够时储备页保留该条，缺口页隐藏。清除手动储备后若尚有实际需求，缺口仍在。

## 专项结果

E:/RaidlineBuild/verification/ui-town-needs-v1/ 为隔离验证目录，复现用其 CMakeLists.txt 与 capture.cpp。MSVC x64 Debug，模块与测试 /W4 /WX，原生 SDL3 软件渲染、项目 UiTextRenderer 与 Fusion Pixel。Windows 下将 E:/RaidlineBuild/dependencies/vcpkg_installed/x64-windows/debug/bin 加入 PATH 后，在验证目录执行 cmake --build windows-debug，再运行 ctest --test-dir windows-debug --output-on-failure，或运行 windows-debug/NeedsTests.exe。Probe.exe 以独立树 assets 绝对路径为唯一参数，在工作目录写 PNG。

专项 12/12，CTest 1/1。覆盖缺口、目标取大、供给带足和移走、取消与重复、按下后重排、失焦、越界释放、外部更新、滚动、极值、键鼠切换、双语绘图和绘制状态恢复。见 test.log、tests.xml、ctest.log。离屏八状态各五档宽 960、1280、1366、1600、1920，40 张均核对四角遮罩与中心内容。初次截图工具在小窗重复缩放视口，已按逻辑尺寸修正并重出。重点对照 needs-1280.png、edit-960.png、catalog-1366.png、long-1280.png。sha256.json 记录实际源码、探针、字库及取图指纹，字体 61238f5225e9。未用旧占位图。

以上为实际控件、构造数据和隔离底色。尚未验证真实物资全集、背包叠层、N 与拖放互斥、存档重开、真实购买与撤离失败后刷新、真实角标或性能门槛。主控联合时从无库存条目设目标，带足再移出，检查清除不抹实际需求，失败不转入基地，验证满仓与拒绝后无虚增。未启动游戏、未改商店、入口或存档，未提交或发布。
