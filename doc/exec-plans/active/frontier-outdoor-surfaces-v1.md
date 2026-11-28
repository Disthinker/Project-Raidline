# 边境交换站室外地表 v1

美术主控移交 ART-PROC-SURFACES-20261128-01，任务 RL-ART-PROC-OUTDOOR-SURFACES，版本 RL-ART-PROC-OUTDOOR-SURFACES-v1。用户在美术主控会话 019f7e6c-12be-7a22-8d03-490e83dc8236 的消息 01a22293-1e40-7153-b8fd-afc5bd7fb697 批准本地普通新出击验证。开发基线 d38ea12e711e0611dc6cf4830c016e01082ea161 已包含验收道路 e458d9b5。游戏仓库的功能分支为 codex/frontier-outdoor-surfaces-v1。

**显示范围**　边境交换站普通新出击冻结可选地表版本。旧存档缺字段、特殊任务、其他地图和缺包时保留原显示。草、土、混凝土按既有语义铺设；道路、标线、积水、通行和存档布局哈希沿用原规则。灰砖限于混凝土上的路边与服务、交通区域，并避开锚点和建筑。非对角贯裂随候选一起评审。美术主控负责版本化地表包与素材清单；接入索引 SHA-256 为 a4358a6368b92453a2108e07afd2e2b64331458f60e3e658db7b694fc2c8e4cc。

**验证**　以种子 2、910223、910224 对照上一版道路布局和存档重开。离屏渲染验证地表分图、路沿方向、场景确定性、遮挡与缺包回退。Windows 全量检查沿用既有门槛。主线在本次开发前的 Windows 基地存档检查为 8.3286 ms，超过 8 ms；Ubuntu 主线通过。来源为 [主线 CI](https://github.com/Disthinker/Project-Raidline/actions/runs/46143485247)。

[三步试玩](../../acceptance/frontier-outdoor-surfaces-v1.md)。构建和实测记录位于 E:/RaidlineBuild/verification/frontier-outdoor-surfaces-v1。
最终候选 4f7112c06465 待人工验收。Windows Debug 全量 3597/3597 通过；Windows 与断网 Ubuntu 26.04 原生软件渲染固定路口的 1024×768 RGBA 全部像素一致（指纹 9600151596807140367）。三个代表种子均保存重开并重现原道路布局、封路与种子哈希。医院、河畔、工业地图普通出击与重开均走原显示。实测三个新出击准备为 0.52～0.65 秒；两个可见路口缓存提交 P95 为 0.26～0.30 ms，上一版同探针为 0.08～0.12 ms，不含呈现。未运行远端候选 CI。
用户已通过地表和大地图视口联合复验，批准将候选 7310e51e57fc 提交、推送并创建 PR，双平台 CI 通过后合并。
