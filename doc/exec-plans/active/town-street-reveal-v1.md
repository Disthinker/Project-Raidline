# 小镇街景前景点阵 · RL-TOWN-STREET-REVEAL-v1

- 主控 main-controller，town-street-reveal-v1，本地待复验，codex/town-street-reveal-v1，基于 #251 合入的 427a88d47e22d7cb07390797f04429cce451acba。从首枪人验提交 7650b5d0b150948feeb8968bf8adbe2121550b27 隔离重现，合并树与其逐文件一致。独占路径见 registration.json。无需专业模块改稿。
- 用户要求修复角色穿到警车、树木后方仍完整盖住前景的回归。既有墙体问题是室内部分条件停用淡化，本次是街景没有提取遮挡轮廓且仅室内裁剪人物。两者都遗漏了已有显形规则的适用路径。
- 把两棵树、警车及其涂装、警灯登记为有接地行的街景层。按入口坐标定位，身体和脚部实像素触发，4×4 Bayer 世界格与室内共用。先还原场景真实底色再合成角色，所有视角按同一模拟时钟消费。树池及投影不挖孔。无新增美术、碰撞、射击、战术视野、敌情权限或存档变化。仅有占地标记的其他场景不套用矩形贴图。
- 自动验证在临时目录内完成。旧版 3 个后方站位均不触发。Windows 定向 106/106，封包同资源 11/11。Direct3D 11 的 36 对普通及低高倍开收镜样帧中 33 对局部改变、3 对正面逐像素一致。两处遮挡图透明角落与关闭遮挡对照一致。警车连续 33 帧，60Hz 输入下 6 步淡化、9 步恢复。两轮 79 帧逐张一致。含墙后物品、后仓、取枪、无线电、旧档副本及枪匠回归。未运行本次修复的全量 CTest 和远端 CI，未修改性能门槛。
- 证据目录 E:/美术资源生成/outputs/RL-TOWN-STREET-REVEAL-v1，见 review.html、checks.json、job-post.json、runtime.json。原帧 E:/Raidline/Build/verification/town-street-reveal-v1/before 和 release，定点与模拟步回放，不代表人验。
- 复验程序 34ab0a50222fcf9989c573960e7285d49ccacdd246658a78e8703cd1faa47773，独立档 street-reveal-v1 从派出所侧门外开始。走到左右树后及警车北沿，再从侧边绕到南侧，检验局部开孔、恢复和镜内外一致。回退保留原包 f4bc014a4687、town-armament-v1 原主备档与 previous.lnk.bak，按入口保护流程操作。未获发布授权。
