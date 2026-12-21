# 39 款枪械及改装预设 · RL-GUNSMITH-39-INTEGRATION-v1

**v1.3 瞄准高度微调**　013d69f2fa15 完全瞄准比 v1.2 提高一美术格，中间按抬枪进度插值。SDL 离屏 39 款普通持枪像素相同，78 个双向瞄准样本枪身采样区最佳匹配均上移 2 逻辑像素。Windows 定向 110/110、封包 47/47、隔离 F8 切换通过，主备档保持，11e1e3a2c367 可回退。对照 E:/Raidline/Build/verification/gunsmith-39-v1/aim-review.png。待游戏复验。

**v1.2 姿势高度修正**　用户要求下调持枪与瞄准。11e1e3a2c367 由统一上身姿态下移枪和双手，普通 2 美术格、完全瞄准 4 格，取枪按进度过渡。未改尺寸及玩法。Windows 定向 110/110、封包 47/47、F8 独立档全枪切换通过，主备档不变。39 枪三阶段与双向离屏取样，对照 E:/Raidline/Build/verification/gunsmith-39-v1/pose-review.png。待游戏复验，678914ad90ef 可回退。

**v1.1 持枪尺寸修正**　用户反馈部分枪械过小。候选 678914ad90ef 使 M14、S12K、M4A1 默认持枪使用原生图层和握点，保留五款独立标定。原生 SDL 同姿势 39 款双向逐像素对照仅三款六格变化。Windows 定向 78/78、封包 47/47、独立档 F8 全枪切换通过，待人验。证据 E:/Raidline/Build/verification/gunsmith-39-v1/size-fix/visual/compare.png。旧包与原档保留。

主控统一交付，用户决定整套一次完成。源基线 #252 86c85351b82bf0fccd11e77b9f822402b0343544。策划对照物品范围，美术主控交付 v4.1 和派生图，UI 交付预设模块。游戏内待玩家联合复验，未获准远端发布。

- 源包 RL-ART-39-HANDOFF-v4.1，ZIP SHA256 28e0e28d9503f561287157e11cdd48a1b41b5423d821193723d3eb9fbcbde6cf。以 index.json 及其图层顺序、分类单选和双向互斥为准。AKM 使用 AK47 外观，M14 套件不增枪种。原有八款稳定身份及专用姿态保留。39 款含 31 个新增武器身份，另保留六种兼容武器。新增 228 个组件、71 个弹匣和 12 个标准弹药定义。299 个素材键与玩法物品不逐个等同，挂载按 1993 个组件与平台关系核对。五种固定供弹不伪造独立弹匣，保留 G17 和 MP5 旧默认匣。原有物资与装备图不替换。
- 真实商店与供给合计货单 388 项。小镇首枪后无线电联络规则不变，未给新档赠品，不扩充随机掉落。新增定价、参数和属性为本地候选。100 个美术预设用于重组对照。个人预设每枪型三格，按已知组件及射击模式记录，不复制实物、弹药或弹匣。原有同枪多件库存、拆卸空间、缺件、冲突及失败回退按实际实例检查。
- 生成器 tools/build_gun_catalog.py 以本任务基线的 assets/content/v1/core.json 副本作参数，从 native39 目录重建内容与数据表。务必使用未扩展的原始输入，别使用已展开目录。五个弹匣和十五个机匣库存图为原画派生，R93 小匣复用同系图、新口径使用同类库存图。M14、M4A1、S12K 在原有持枪与新件组合间有尺度差异，重点人验。
- Windows Debug 最终 CTest 4076/4076（含 38 个原独占计时用例）。第一次校验发现失效弹药贴图与旧默认匣差异，修复后医院百敌 P95 曾为 3.1592 ms，独占复测 3.0602 ms。保留模拟、几何、可见性和 3 ms 断言，复用单个敌人同一步对玩家的视线，连续访问静态阻挡表和预分配三角形槽。镜内外侧面与墙后像素、存档和战斗重测。最终报告见 E:/Raidline/Build/verification/gunsmith-39-v1/delivery.xml。
- 封包资源与源树共 6304 文件。复测 47 项，另用独立 App 探针在 SDL dummy 启动后从主菜单 F8 → 昼间室外 → F8 → 下一把枪，45 种均实际装备且有膛内弹，退出回主菜单，复制测试档主备字节未变。主界面档名和场景权限须一致，使用现有 lighting-console-v6，候选根目录独立。未启动玩家游戏，未跑远端 CI。
- 程序 2935fc1d0fd65927c7ce2259ff79552d913027b8a8e0a8f1bd6ee38f52572155，独立候选 E:\Raidline\Build\candidates\gunsmith-39-v1-2935fc1d0fd6。原程序 E:\Raidline\Build\candidates\quality-street-v1-68bcf736c172 与主备档保留。回退用 E:/美术资源生成/outputs/RL-GUNSMITH-39-INTEGRATION-v1/previous.lnk.bak 及 previous-index.json，核对入口保护后按项目流程恢复。支持证据为同目录 pre.json、post.json、runtime.json、saves.json、delivery.json，专项位于 E:/Raidline/Build/verification/gunsmith-39-v1/verified-package。

独立对照 v4.1 的 100 个宿主、5169 条冲突索引及角色。550 条是同物品的不同槽位，余 4619 条按实物组合正反序调用游戏求解器，与原表可用位置枚举结果相同（4230 条可改挂位，389 条无合法位置）。本项覆盖物理位置约束，其他前置、库存和物品互斥仍按游戏规则。原始证据见 E:/Raidline/Build/verification/gunsmith-39-v1/pairs.json、fit-proof.txt。


联合验收通过，用户要求双平台 CI 通过后合并。39枪 v1.3 联合人验通过。提交钩子要求修正离线生成器格式和类型注解，已验证三份输出字节相同，程序、资源、入口不变。 原始测试与产物等价验证见 publish13-resume/catalog-fix。交付重验见 publish13-fixed。


PR #253 Ubuntu GCC 11 编译遇到常量求值循环上限，改用数组实际长度构造 string_view。仅编译兼容，原验收包和入口不变。 失败日志见 publish13-fixed/ubuntu-full.txt，生成字面量逐字节对照和完整注册 CTest 见 publish13-gcc。
