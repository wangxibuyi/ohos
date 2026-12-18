# 新会话提示词（2026-11-16 R469 已目视否证并关闭；R471 只读复核无新差异）

> 直接复制本文件全部内容到新会话作为第一条消息。
> 本文件是 `HANDOFF.md` §0 的精简派生入口，不是独立事实源。
> 当前状态与决策以 `HANDOFF.md` §0 为准；实验证据以 `EXPERIMENT_LOG.md` 为准。

---

Use plugin: trae-remote-official:staff-engineer-mode 继续，手机不卡死别叫我。

【任务与交互边界】
- 继续 Redmi Note 7 Pro（violet / SM6150 / 6GB eMMC）上的 OpenHarmony 5.0.3 + Linux 6.6 显示移植。
- 最终目标是 shenchao NT36672A DSI 面板真实出图：1080×2340、60Hz、4 data lanes、video BURST。
- 原厂 Android 下屏幕正常，故障只出现在自建内核。
- 授权自主执行“最小补丁 → 双门构建 → 单轮启动 → 串口采集 → 判读 → 追加实验日志 → 自动回 Android”闭环。
- 用户明确没有物理测量条件；不得要求拆机、示波器、逻辑分析仪或面板 pad 测压。普通构建/刷机/USB 波动自主处理，只有设备卡死或最终看图才打扰用户。
- 所有思考、分析和实验判读使用中文。

【当前交接状态】
1. R467 已由最终 bind 和 NVT/FTS 交叉确认真实面板为 shenchao NT36672A，不重跑选屏。
2. R468 原始采集取得可信原厂亮屏 ctrl/CMN 基线；扩展采集进一步取得 ctrl `0x100–0x1f0`、五条 lane `0x100–0x3f0`、PLL `0x400–0x580`，见 `dump/r468_extregs.txt` 与三份 `r468_ext_dsi_*` 文件。
3. **R469 当时的唯一变量**：vendor 物理 `0x4fc PLL_ICP_SET` 原厂为 `0x3f`，mainline 为 `0x24`；vendor `pll_icpmset=7/pll_icpcset=7`，直接配置 PLL 电荷泵电流。实验仅对 SM6150 改为 `0x3f`，用 `R469_ICP` commit/stable 双阶段读回验证；该假设现已被目视否证。
4. 排除 `CLK_STATUS` bit15、约 3.3 kHz 的 PLL 小数分频差、VCO/KVCO/lock comparator、lane、BIST/MISR；不得混入 R469。
5. 实时树残留的已证伪 R463 已精确回退，`tools/r469_source_gate.sh` 为 GREEN；不得使用会重新叠加 R463 的旧 `r462_build.sh`。
6. **R469 构建与单轮运行已完成**：三项 verification 全 GREEN，`boot-r469.img` sha256 `f3f5a58d1efe62ca2fd3b2271080ff27f6dfb956bce22a4af58bc57e52727685`；commit/stable 均读回 `icp=0000003f`，stable `ready=0000002f`。设备已自动回 Android，未写 boot 分区。
7. **R469 已由用户目视否证并关闭**：用户明确仍是黑屏/仅背光，因此 `ICP_SET` 对齐不是充分修复条件。实验补丁已回退，`tools/r469_source_gate.sh` 复验 GREEN；不得重复 R469。既有 BTA 仍无响应，其余 DSI/CRTC 状态不变，这些均不能代替目视出图。最终真实显示目标仍未完成。

【必读文件】
1. `d:\trae\ophm\HANDOFF.md` §0 与 `d:\trae\ophm\EXPERIMENT_LOG.md` 末尾 R468 扩展/R469 判据。
2. `d:\trae\ophm\dump\r468_extregs.txt` 及 `r468_ext_dsi_ctrl_100_100.txt`、`r468_ext_dsi_phy_lane_100_300.txt`、`r468_ext_dsi_phy_pll_400_188.txt`。
3. `d:\trae\ophm\tools\r469_patch.sh`、`r469_build.sh`、`r469_source_gate.sh`。
4. mainline live 源码（WSL）：`/root/ohos50/OpenHarmony-v5.0.3-Release/OpenHarmony/kernel/linux/linux-6.6/`。

【下一步：R469 已关闭；无新证据则不启动实验】
1. 用户已明确本轮仍是黑屏/仅背光，R469 已目视否证；不得再次询问本轮目视结果，也不得用 `CRTC_OK_BACKLIGHT_OK`、PLL ready、BTA 或软件 marker 代答出图。
2. R469 实验补丁已回退，`tools/r469_source_gate.sh` 复验 GREEN；历史 `boot-r469.img` 仅归档，不重复启动。
3. 不重复 R469；**R469 后的全窗口静态复核（只读离线）已完成**：PLL 区 `0x400–0x580` 除 `0xfc` 外全部对齐，控制器 video 通路寄存器全部对齐，唯一新增差异 `ERR_INT_MASK0`（原厂 `0xffffffff` vs mainline `0x13ff3fe0`）只影响错误中断屏蔽、不改变数据通路。因此当前**不存在满足门槛的新差异，不建立 R470**，不构建、不刷机。
4. **R463/R457 结论已更正**：原厂运行态 `0xb0` 从未采集，此前"HANDOFF 称原厂 `LANE_SWAP_CTRL=0x1`"是误把 mainline 自身 `R376_DSI` 读回当原厂值。原厂只有 dtsi 声明 `lane_map_0123`；原厂 v2.0 用 4-bit/lane（`0x8421`），mainline 只有 3-bit，编码不兼容。但 **R438 已穷举 0–7 全部 `id=0x00`、零 BTA**，写 0 同样无应答，故 lane 映射已被独立排除，不构成新实验依据。
5. **面板初始化命令序列本轮已逐条比对（只读）**：原厂 `dsi-panel-nt36672a-shenchao-fhd-video.dtsi` 的 on-command 与 mainline `shenchao_fhd_video_on_cmds[]` + `nt36672a_panel_prepare()` **完全一致**——33 条命令逐项相同，`0x29` 先于 `0x11` 的反常顺序与 70 ms 延迟一致，时序与 mode flags `0x803` 也一致。命令序列不是差异源。
6. 构建与运行证据已归档到 `dump/r469_build.txt`、`dump/r469_runtime.txt`，原始串口为 `out_r469_serial_c1.txt`；本轮新增只读参考 `dump/laneswap_ref.txt`、`dump/ctrl_prog_ref.txt`。
7. 设备已回 Android 且未写 boot 分区；最终真实出图目标仍未完成，只有用户实际看到图像才能宣布成功。
8. **曾拟的 R470（clock lane / lp11-init）已撤回**：本轮一度据原厂 `qcom,mdss-dsi-lp11-init`、SM6150 v2.0 PHY 不消费 `force-clock-lane-hs`、mainline 写 `REG_DSI_CLKLN_HS_FORCE_REQUEST=1`，提出给 shenchao `.mode_flags` 加 `MIPI_DSI_CLOCK_NON_CONTINUOUS`。核实"禁止重复的路线"后确认：**R436 已把 clock lane 从 force-HS 切入 LP-11 窗口（`R436_LP11 before=10000000 lp11=00000000 hs=10000000`，寄存器真实生效）且面板仍无响应；R437 在窗口内补 reset 同样无响应**。该假设已被运行证据否证，不得重复。建立候选前必须先读本清单。
9. **当前无可区分且未被否证的实验**：寄存器/PHY/PLL/lane map/供电/初始化序列/时序/时钟/寄存器偏移全部对齐或已被穷举否证。不建立新补丁轮次，不构建、不刷机、不要求物理测量。若后续有新的运行态证据，必须先对照"禁止重复的路线"再立项。
10. `EXPERIMENT_LOG.md` 历史段落编码损坏，中文不可直接阅读；当前权威状态与结论以 `HANDOFF.md` §0 为准。
11. **R471 只读复核（本轮新增，未构建未刷机）**：
    - 原厂设备此前只是灭屏（`mWakefulness=Asleep`、`dpms=Off`、`backlight=0 0`）；两次 `su -c 'input keyevent 224'` 后恢复 `mScreenState=ON` / `dpms=On`，**"原厂正常"前提成立**。
    - 原厂 `dsi-ctrl-0/state_info`（软件侧可信）：`BYTE_CLK=137442960`、`PIXEL_CLK=183257280`、`ESC_CLK=19200000`，视频模式 `CTRL/VIDEO engine ON / COMMAND engine OFF`；mainline `R369_EN` 为 `19200000 / 137442750 / 183257000`，差 ≤210 Hz。**时钟维度无差异。**
    - **`io_offset=4` 已生效**：`dsi_host.c` 执行 `ctrl_base += cfg->io_offset`（SM6150 走 6G 路径）。因此 `R451_CT` 的 `0xa8` 实际是物理 `0xac`，与原厂 `LANE_CTRL=0x11000000` 一致。**不存在"mainline 偏移少 4 字节"的根因，此怀疑已撤回。**
    - 原厂 `dsi-ctrl-0/reg_dump` 读数自相矛盾（`DSI_CTRL=0`、`CLK_CTRL=0`、`ACTIVE_H=0` 却屏幕点亮），**不得作为对比基准**；一律以 R468 直接内存 dump 为准。
    - 外部检索：postmarketOS 仅 `xiaomi-lavender`（sdm660），**无 violet / SM6150 mainline 端口**，无可借用的社区成功配置。
    - 结论：**本轮没有可立项的新差异**；不构建、不刷机。证据见 `dump/r471_stock_regdump.txt`、`r472_dsi_hdr.txt`、`r473_offset.txt`、`r474_iooff.txt`、`r475_cfgmatch.txt`、`r476_ctrl_en.txt`。
12. **R471-b bootloader/dtbo 只读反查（2026-11-17，未构建未刷机）**：
    - 9008/EDL 不可行：不运行驱动，DSI 未上电读不到运行态；进入门槛需授权或短接。
    - `abl`/`ablbak` = 136 KB Xiaomi attestation ELF，**不是 LK**；`xbl` 含 BootDisplayLib 与 6 个 demo 面板，**不含 shenchao**。
    - **`dtbo` 才是关键**：17 个 DTB 中 8 个含 `nt36672a_shenchao`，完整反编译在 `dump/r483_dtbo_dts/`。
    - 新提取字段：`t-clk-post=0x0f`、`t-clk-pre=0x37`、`panel-phy-timings`（data `0x2621090b` / clock `0x26200a0b`）、`rgb_swap_rgb`、供电时序。
    - **逐字节比对 `R458_LN` 与原厂 lane dump：data lane 与 clock lane 全部一致**（含 clock lane `0x20/0x0a`）⇒ `t-clk-pre/post` 与 `panel-phy-timings` 不是差异。
    - 唯一新候选 `rgb_swap_rgb` 只影响颜色，不解释黑屏，不立项。
    - 结论：bootloader/dtbo 路线已穷尽，仍无根因；不构建、不刷机。

【禁止重复的路线】
- 面板型号排查：R467 已确认 shenchao NT36672A，不切换其他面板变体。
- clock lane 持续 HS：已有 `lane_ctrl=0x11000000`，bit28/bit24 均置位，R452 已恢复 bit24；面板无 `MIPI_DSI_CLOCK_NON_CONTINUOUS`。
- LP-11 窗口与窗口内 reset：R436/R437 已否证。
- PHY CMN/PLL 时钟：R462 已与 vendor 工作态对齐；注意 R461 早期采样发生在 PLL 启动前，不能代表运行态。
- v2 16-bit lane map：R463 写 `0x8421` 只回读 `0x1`，不得继续该编码假设。
- LCDB/dummy regulator/LAB/IBB：R464/R465 已闭环 mainline LCDB 驱动和 ±5.5V 状态。
- DCS read/RDBK/BTA：该模组读通道无响应是已知特性，不得用全零 ID 推断新根因。
- 旧 `r450f` 寄存器表缺少可信的原厂亮屏 provenance，只能参考，不能替代 R468。
- DSI 寄存器"偏移少 4 字节"：`io_offset=4` 已由 `dsi_host.c` 的 `ctrl_base += cfg->io_offset` 生效，并经 R451_CT 与原厂物理 dump 交叉确认；R471 已撤回该怀疑，不得再立项。
- 外部案例检索：postmarketOS 无 violet / SM6150 mainline 端口，不得以"找社区配置"为由重复检索；必须有新的运行态证据才能推进。
- 原厂 `dsi-ctrl-0/reg_dump`：读数自相矛盾（`DSI_CTRL=0` 却屏幕亮），不得作为对比基准。
- 9008/EDL 与 bootloader 反编译：EDL 读不到运行态；`abl` 是 attestation、`xbl` 无 shenchao、`dtbo` 已完整提取并逐字节对齐，R471-b 已穷尽，不得重复。
- `t-clk-pre/post` 与 `panel-phy-timings`：已由 `R458_LN` 与原厂 lane dump 逐字节确认一致（含 clock lane `0x20/0x0a`），不得作为新差异立项。
- DSI_CTRL 的 CMD_MODE_EN：R478-R480 三轮单变量已否证——CMD_MODE_EN 残留（video `0x1f7`）不是根因，且 mainline 命令 DMA 依赖 CMD_MODE_EN（R480 去掉后命令 `ret=-110` 超时）。不得再改 CMD_MODE_EN 对齐 vendor，不得重复该方向。

【硬性工程纪律】
1. 所有 WSL 操作必须先写 `.sh`，再通过 `wsl -d Ubuntu-22.04 bash /mnt/d/...` 执行；禁止内联 `wsl bash -c`，重定向写在脚本内部。
2. 构建必须显示 `R355/R356/R357 verification: GREEN`，且 Image 门必须命中本代 marker；同一失败假设最多重试 3 次。
3. 新实验保持单变量、最小补丁；没有可区分运行差异时不为了“继续”而制造补丁。
4. 每轮实验后追加实验日志，并同步交接文档和本提示词。
5. `fastboot boot` 单轮实验后必须自动回 Android；设备卡死或必须物理操作时才请求用户介入。

【不可突破的证据边界】
- 背光亮、`SETCRTC ret=0`、控制器/lane 状态正常、`ENGINE_BUSY=1`、DCS write `DMA_DONE` 或软件 marker 命中，都不等于显示成功。
- DCS read `ret=0` 不等于读到有效数据；该模组全零读值不能用于定位根因。
- 必须区分：源码契约成立 / Image 包含补丁 / 运行探针命中 / 硬件实际响应 / 用户目视出图。
- **只有用户实际看到图像，才能宣布最终显示完成。**
