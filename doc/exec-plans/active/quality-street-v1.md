# RL-QUALITY-STREET-v1 · 工程整顿与车树前景联合复验

按用户恢复正常模式后的明确指令，在 #251 的基础上逐文件包含 quality-architecture-v1 和 town-street-reveal-v1。两份原树、进度与回滚包保留。只作本机联合复验，未获准发布。
- Windows Debug 联合构建 169.912 秒，CTest 4042/4042，302.0 秒。原 4000 项及 38 项独占保持，preflight verify 通过。
- Direct3D 11 街景车树与前景版 79 张同机位一致，室内、双镜、烟幕、开盖及门槛另测。离开仓储区权限、交易、搜索、首枪与无线电重载用同包资源和隔离档回归。
- Project Raidline Debug 使用独立档 quality-street-v1，原 street-reveal-v1 主备档不动。程序 SHA256 68bcf736c172b493e4a6bc5f384bc30696041c7c0e89a1a57010f8b948e4a5c1。
- 支持记录 E:/美术资源生成/outputs/RL-QUALITY-ARCHITECTURE-v1/joint-post.json，测试 E:/Raidline/Build/verification/quality-architecture-v1/joint/。待游戏内人验，未执行远端 CI。
