# 交接文档：OpenHarmony 5.0.3 移植（Redmi Note 7 Pro / violet / SM6150）

- 文档类型：**Explanation + Reference**（操作交接主文档，状态与决策唯一权威）
- 受众：接手本项目的工程师 / AI 会话；任务是从当前证据继续完成真实显示，而不是重复历史实验
- 权威来源：本文档（状态与决策）+ `EXPERIMENT_LOG.md`（实验证据已记录至 R469；当前状态先看 §0）
- 最后核实：**2026-11-16 R469 已由用户目视否证并关闭**。SM6150 `PLL_ICP_SET 0x24 → 0x3f` 在 commit/stable 均真实读回 `0x3f`，stable `ready=0x2f`，但用户明确仍是黑屏/仅背光；该差异不是充分修复条件。
  `boot-r469.img` sha256 `f3f5a58d1efe62ca2fd3b2271080ff27f6dfb956bce22a4af58bc57e52727685`；完整证据见 `dump/r469_build.txt`、`dump/r469_runtime.txt`、`out_r469_serial_c1.txt`。实验补丁已回退，源码门 GREEN；不建立 R470。
- 设备当前状态：R469 单轮结束后已检测到 Android USB 身份恢复；未写 boot 分区。最终真实出图目标仍未完成。
- 自动化：**init 结尾正常 `reboot()` 优先、sysrq-b 兜底；R407-R415、R419、R420、R421 均自动返回 Android**
- **当前唯一未闭环目标**：在 shenchao NT36672A 上获得用户实际可见画面。`CRTC_OK_BACKLIGHT_OK` 只是软件/背光门，不等于出图成功
- 更新触发：每次刷机实验完成后、DTB/内核补丁变更后、验收标准或设备状态变化后
- **刷机纪律**：双门 GREEN 后可自主执行单轮构建、启动、采集、判读和记录；只有设备卡死或最终看图时才打扰用户。用户明确没有物理测量条件，不得要求拆机、示波器、逻辑分析仪或面板 pad 测压
- 过期信号：`EXPERIMENT_LOG.md` 出现本文未覆盖的新轮次、产物时间戳晚于本文档，或任何文档把软件 marker 写成实际图像证据

> **R262 的"触摸控制器无供电"结论已被推翻**：真正原因是 GENI I2C 的 16 字节 RX FIFO
> 无法承担 66 字节整包读（R329/R347）。供电、pinctrl、时钟、中断均为正常。

---

## 项目里程碑总览（2026-11-17，显示和驱动之外已完成）

> 本项目的完整推进顺序（按 EXPERIMENT_LOG 轮次）：M0/M1 基础设施 → 存储（UFS 放弃、eMMC 成功）→ M2（OH init）→ USB gadget → 调试通道 → 触摸 → 显示。
> 显示（R351–R482）是唯一未闭环的里程碑；其余全部完成。

| 里程碑 | 轮次 | 状态 |
|---|---|---|
| M0/M1 基础设施（timer 修复、ramoops 日志、用户态环境） | R1–R18 | ✅ 完成 |
| UFS 存储（L1–L6） | R19–R80 | ❌ 放弃（R81 确认 violet 是 eMMC，无 UFS） |
| eMMC 存储栈（mmcblk0、分区、ext4/f2fs、HS400） | R82–R112 | ✅ 完成 |
| M2（OpenHarmony init / 原生 arm64 OHOS 用户态） | R109b–R110 | ✅ 完成 |
| 完整 OHOS phone 构建（toybox musl / 全量镜像） | R113–R114 | ❌ 放弃（成本超预期） |
| TLMM 0x3000000 根因 + USB gadget | R115–R191 | ✅ 完成 |
| 本地调试通道（shell / init / 远程命令） | R192–R206 | ✅ 完成 |
| I2C / 触摸 bring-up（GENI I2C + Novatek NT36xxx） | R207–R350 | ✅ 完成（R347 核心链路全通，R350 reboot 修复） |
| 显示移植（DSI / NT36672A shenchao） | R351–R482 | ❌ 未闭环（当前唯一未完成） |

**显示之外的未完成项（R347 剩余工作）**
1. `R346 int=0` 恒定不可信（无需再追）。
2. init 的 `reboot()` 卡住（R350 已根治）。
3. MP / EXT_PROC / GESTURE / ESD 与 lct `/proc` 节点仍裁剪（触摸工程收尾，按需恢复）。

**结论：显示和驱动之外的里程碑已全部完成；项目当前只有显示未闭环。**

## 0. 当前交接（R469 已目视否证并关闭；R471 只读复核无新差异，2026-11-16）

### R468 扩展证据与 R469 判据（覆盖旧“物理测量唯一下一步”）

- **真实面板与采集状态已闭环**：R467 最终 bind 为 `dsi_nt36672a_shenchao_vid_display`；R468 原始与扩展采集均校验 Magisk root、真实面板、DRM/Android 亮屏状态、窗口范围、行数和首尾地址。扩展证据为 `dump/r468_extregs.txt` 及三份 `r468_ext_dsi_*` 文件。
- **R469 唯一变量**：SM6150 的 `PLL_ICP_SET` 从 mainline `4<<3|4 = 0x24` 对齐到 vendor `7<<3|7 = 0x3f`。假设是电荷泵电流差异可能影响 PLL 模拟锁定/抖动并导致面板不接收；该假设可证伪，但不预设一定修复。
- **探针**：`tools/r469_patch.sh` 在提交后打印 `R469_ICP stage=commit`，并在既有 R462 延迟工作里打印 `stage=stable icp ready`。既有 `R461_PLL 0f0` 第四字也覆盖 `pll_base+0xfc`。
- **排除项**：`CLK_STATUS` 仅差 bit15 camera-BIST 活动，双方 video PCLK active 且 PLL locked；分频小数差约 3.3 kHz VCO；VCO/KVCO/lock comparator 与五条 lane 已确认一致；BIST/MISR 不建立补丁。
- **源码基线已清理**：实时树曾残留已证伪的 R463，已精确回退并由 `tools/r469_source_gate.sh` 验证 `R463_SWAP/0x8421` 均 absent。不得运行会重新叠加 R463 的旧 `r462_build.sh`。
- 旧 `r450f` 表不能替代 R468；clock lane 持续 HS、LP-11/reset、lane map、LCDB/LAB/IBB、DCS read/RDBK/BTA 均已闭环，不得重跑。

### 接手验收门

| 项目 | 当前证据 | 状态 / 失败响应 |
|---|---|---|
| 真实面板身份 | R467 最终 bind + NVT/FTS 交叉证据 | **已通过**，无需重复 |
| 原厂工作态基线 | R468 原始 + 扩展窗口，DPMS/Android ON 与文件范围校验 | **已通过**；息屏/空表必须拒绝 |
| R469 因果与源码门 | `ICP_SET 0x3f ↔ 0x24` + SM6150 限定 + 双阶段读回；R463 已移除 | **已通过**；出现第二硬件变量即停止 |
| 双门构建 | 三项 verification 全 GREEN；Image 含 `R469_ICP`、排除 R463/R449 | **已通过**；hash 与构建日志已归档 |
| 单轮运行 | commit/stable 均 `icp=0x3f`，stable `ready=0x2f`；63,027 字节串口 | **已通过**；变量生效，未发生 panic，已回 Android |
| 面板响应 | BTA 仍 `bta_us=-1`，其余时钟/视频/CRTC 状态不变 | 无新增软件响应；BTA 已知不可靠，不能代替目视 |
| 最终显示验收 | 用户明确报告 R469 启动期间仍是黑屏/仅背光 | **FAIL / R469 已目视否证并关闭**；`ICP_SET` 对齐不是充分修复条件，最终真实出图目标仍未完成 |
| 用户介入边界 | 无物理测量条件；普通构建/刷机/USB 波动自主处理 | R469 无需再次目视；只有设备卡死、必须物理操作或新的有效实验需要最终看图时才打扰用户 |

### R471 原厂亮屏态复核（2026-11-16，只读，未构建未刷机）

目的：在无物理测量条件下，确认“原厂正常”前提仍然成立、补齐原厂 golden state，并复核 mainline 是否真的与之不一致。

**原厂亮屏 golden state（本次实测）**
- 采集前设备为 `mWakefulness=Asleep`、`dpms=Off`、`backlight=0 0`；两次 `su -c 'input keyevent 224'` 后恢复 `mScreenState=ON`、`dpms=On`、`Awake`。**原厂显示栈正常，前提成立**，此前“无 DSI 日志”只是灭屏所致。
- 原厂 debugfs 资产（root 可读）：`/sys/kernel/debug/dsi_nt36672a_shenchao_vid_display/` 下有 `dump_info`、`misr_data`、`ulps_status`、`esd_trigger`、`esd_check_mode`，以及 `dsi-ctrl-0/{state_info,reg_dump}`。
- `state_info`（软件侧记录，可信）：`BYTE_CLK=137,442,960`、`PIXEL_CLK=183,257,280`、`ESC_CLK=19,200,000`；视频模式 `CTRL_ENGINE=ON / VIDEO_ENGINE=ON / COMMAND_ENGINE=OFF`。
- mainline `R369_EN` 实测 `esc=19,200,000 byte=137,442,750 pixel=183,257,000`，与原厂差 ≤210 Hz（PLL 分频取整），**时钟维度再次确认无差异**。
- `reg_dump` 读数自相矛盾（`DSI_CTRL=0`、`CLK_CTRL=0`、`ACTIVE_H/V=0` 却屏幕点亮），判为读取时寄存器被门控/非实时，**不得作为对比基准**；对比一律以 R468 直接内存 dump 为准。

**寄存器偏移 `io_offset=4` 复核（本轮新增，重要）**
- `dsi_host.c` 初始化时执行 `msm_host->ctrl_base += cfg->io_offset`；SM6150 走 6G 路径，`io_offset = DSI_6G_REG_SHIFT = 4`。
- 因此 `R451_CT` 等探针打印的 `dsi_read(msm_host, 0xa8)` 实际读物理 `0xac`。据此复核：原厂物理 `0xac=0x11000000` ↔ mainline `LANE_CTRL=0x11000000`，`0xb4=0x88888` ↔ `DLN0_PHY_ERR`，`0xbc=0x3fd08` ↔ `HS_TIMER_CTRL`，全部一致；`REG_DSI_CTRL` mainline `0x1f5` / 原厂 `0x1f3` 仅差 `CMD_MODE_EN`，属命令发送瞬间读数。
- **结论：不存在“mainline 偏移少 4 字节”的根因**。本轮曾据 vendor `dsi_ctrl_reg.h` 与 mainline `dsi.xml.h` 的偏移差怀疑全局错位，经 `io_offset` 代码与本条实测交叉确认后**撤回，不建立实验**。

**R457 残留状态再确认**
- 实时树 `dsi_host.c` 仍有 `msm_host->dlane_swap = LANE_SWAP_3012;` 硬编码（已在 §R463 记录）。它会覆盖 DT `data-lanes` 解析结果，使任何“改 DT lane 顺序”的实验静默失效。
- 但 R438 已在完整流程下穷举 `DLN_SWAP_SEL` 0–7（含 0），全部 `id=0x00`、零 BTA，**lane 映射仍被独立排除**；该残留不构成新实验依据，清理由后续需要做 lane 实验时再执行。

**外部参照**
- 检索确认 postmarketOS 仅有 `xiaomi-lavender`（Redmi Note 7 / sdm660），**没有 violet / SM6150 的 mainline 端口**；社区无 SM6150 mainline DSI 成功案例可直接借用。该移植属“无人验证过”的路径。

**R471 判定**
- 未发现新的、可区分且尚未被运行实验否证的显示通路差异；
- **不建立补丁轮次，不构建、不刷机、不要求物理测量**；
- 新增只读证据：`dump/r471_stock_regdump.txt`、`r472_dsi_hdr.txt`、`r473_offset.txt`、`r474_iooff.txt`、`r475_cfgmatch.txt`、`r476_ctrl_en.txt`；只读脚本 `tools/r471_dsi_clk_probe.sh` ~ `r476_ctrl_en_check.sh`；
- 设备已回原厂 Android 且屏幕点亮，未写 boot 分区。

### R471-b bootloader/dtbo 只读反查（2026-11-17，未构建未刷机）

目的：在无物理测量条件下，从 bootloader 侧寻找“原厂能点亮”的 DSI 初始化差异。

**9008（EDL）不可行**
- EDL 只提供存储读写与有限 peek/poke，不运行驱动；DSI 控制器/PLL/PHY 未上电，读不到运行态。
- 小米机进入 9008 通常需授权账号或短接测试点，后者属物理操作，与用户约束冲突。

**分区实读结果**
- `abl`/`ablbak`（mmcblk0p41/42，各 2 MB，md5 相同）= **仅 136 KB 的 Xiaomi attestation ELF**（证书字符串），不含 LK/DSI。
- `xbl`（mmcblk0p54，8 MB，ARM64 ELF，内嵌 2 个 ELF）含 `BootDisplayLib` 与 6 个 demo 面板 XML（VirtioDSI/EBBG_FT8716/JDI_NT35596S/JDI_R63452/LGD_TD4322/LS060R1SX03），**不含 shenchao**；`DSILP11AtInit`/`DSIClockHSForceRequest`/`DSIDataStrengthHS` 等仅作为参数名出现。
- **`dtbo`（mmcblk0p60，8 MB）才是关键**：17 个 DTB 中有 8 个包含 `nt36672a_shenchao`，可完整反编译（`dump/r483_dtbo_dts/`）。

**dtbo 中 shenchao 节点（part_2.dts 1472–1557 行）**
- 关键值：`lane_map_0123`、`lp11-init`、`force-clock-lane-hs`、`burst_mode`、`tx-eot-append`、`bllp-power-mode`/`bllp-eof-power-mode`、`bl_ctrl_wled`、`reset-sequence <1 1 0 1 1 10>`。
- **新提取、此前未对比的字段**：`qcom,mdss-dsi-t-clk-post = 0x0f`、`qcom,mdss-dsi-t-clk-pre = 0x37`；`qcom,mdss-dsi-panel-phy-timings = <0x2621090b 0x60204a0 …>`（data lane）与第 5 组 `<0x26200a0b 0x60204a0>`（clock lane）。
- 色彩顺序：`qcom,mdss-dsi-color-order = "rgb_swap_rgb"`。
- 供电时序：`vddio post-on 1 ms`、`lab post-on 3 ms`、`ibb pre-off 4 ms`；`vddio 1.8 V`，`lab/ibb 4.6–6.0 V`。
- on-command 33 条、`0x29` 先于 `0x11`（70 ms）、时序 1080×2340/60 Hz 与 mainline 逐项一致（再次确认）。

**逐字节验证（决定性）**
- 用 `R458_LN` 运行时 dump 与原厂 `r468_ext_dsi_phy_lane_100_300.txt` 对比：
  - data lane 0x000–0x070 完全一致；
  - **clock lane（mainline 0x200 ↔ 原厂 0x300）完全一致**，包括 `0x10c=0x8f`、`0x118=0x20`、`0x11c=0x0a`、`0x138=0x00`。
- 即 `msm_dsi_dphy_timing_calc_v2()` 的 `clk_zero/clk_prepare` 恰好等于 vendor DT 的 `0x26200a0b` 编码，**`t-clk-pre/post` 与 `panel-phy-timings` 不构成差异**。

**唯一新增差异候选**
- `rgb_swap_rgb`：原厂声明 R/B 交换，mainline panel 未配置该属性。它只影响颜色通道，**不能解释完全黑屏**（且 TPG 棋盘格亦无画面），不立项。

**R471-b 判定**
- bootloader/dtbo 侧已无可解释“完全无画面”的差异；
- 证据：`dump/abl.img`、`ablbak.img`、`xbl.img`、`dtbo.img`、`r477_abl.txt`、`r478_abl_layout.txt`、`r479_xbl.txt`、`r480_xbl_deep.txt`、`r481_xbl_elfs.txt`、`r482_dtbo.txt`、`r483_summary.txt`、`r483_dtbo_dts/*.dts`；
- 不构建、不刷机、不要求物理测量。

### 下一步（R469 已关闭、R471 无新差异：不重复、不自动建立新轮次）

1. 保留 R469 构建、串口与用户目视否证证据；不得把 `CRTC_OK_BACKLIGHT_OK`、PLL ready 或软件 marker 写成出图成功。
2. R469 实验补丁已从实时源码回退，`tools/r469_source_gate.sh` 复验 GREEN；历史 `boot-r469.img` 仅归档，不得作为新实验重复启动。
3. 只有发现新的、可区分且有显示相关因果假设的运行态证据，并设计可证伪探针后，才可建立新单变量最小补丁（R470 编号已撤回，不再复用）；否则不构建、不刷机。
4. 设备已回原厂 Android 且屏幕点亮，未写 boot 分区；最终真实出图目标仍未完成，只有用户实际看到图像才能关闭该目标。
5. R471 只读复核结论：原厂前提成立、时钟与 `io_offset=4` 偏移均无差异；`reg_dump` 不可作基准；R457 的 `LANE_SWAP_3012` 残留仍是已知项（R438 已覆盖）。据此当前**没有可立项的新差异**。
6. 后续若继续，只能先取得新的运行态可区分证据（例如改变可观测的实验条件产生新读数），并先对照 `NEXT_PROMPT.md` 的“禁止重复的路线”；不得用推测补丁代替证据。

### R477 只读核查：video 模式 DSI 命令 DMA 调度（2026-11-16，静态+原厂运行态，关闭/无差异）

目的：核实 mainline 在 video 模式下发送命令时是否缺少 vendor 的“命令 DMA 调度”（`schedule_dma_cmd` / `DSI_DMA_SCHEDULE_CTRL 0x100`）机制，是否存在“DMA 命令已 DMA_DONE 但命令从未真正到达 panel”的可区分差异。

**结论：关闭，无差异，不建立实验。** mainline 确实没有 vendor 的 `schedule_dma_cmd` / `DSI_DMA_SCHEDULE_CTRL(0x100)` 命令调度机制，但这不是可区分的显示通路差异：点亮必需的 33 条 on 命令（含 0x29/0x11）在 video 引擎启动前发送，vendor 的调度机制在该阶段同样不参与（调用条件 `vid_engine_state == ENGINE_ON` 不满足）。

**关键证据（全部只读）**
1. 源码契约：mainline `dsi_host.c` 不存在 `dsi_kickoff_msg_tx` / `dsi_configure_command_scheduling` / `DSI_CTRL_CMD_CUSTOM_DMA_SCHED` / `CMD_DMA_SCHED` / `schedule_dma_cmd` 任何符号（这些属 vendor dsi-staging 的 `dsi_ctrl.c`/`dsi_ctrl_hw_2_2.c`）。mainline 命令发送路径为 `dsi_host_transfer → msm_dsi_manager_cmd_xfer → dsi_cmds2buf_tx → dsi_cmd_dma_tx`，其“调度替代”是软件 `dsi_wait4video_eng_busy()`（等 video done + 延时跳过 BLLP）；mainline `dsi.xml.h` 无 `DSI_DMA_SCHEDULE_CTRL(0x100)` 定义，全树从不写该寄存器。
2. vendor 机制：`dsi_ctrl_hw_22_schedule_dma_cmd()` 写 `DSI_DMA_SCHEDULE_CTRL 0x100 = BIT(28) | (line_no & 0xffff)`；调用条件 `dsi_message_tx` 中 `panel_mode==VIDEO && schedule_dma_cmd && vid_engine_state==ENGINE_ON`；`line_no = dma_sched_line + v_back_porch + v_sync_width + v_active`。
3. 原厂运行态命中：R468 扩展采集 `dsi0_ctrl_off` 物理 `0x100 = 0x10000930`，即 BIT(28)=1（调度使能）+ 低 16 位 `0x930`=2352 = 1(默认 dma_sched_line) + 8(vbp) + 3(vsync) + 2340(vactive)，与 shenchao 时序逐项吻合 ⇒ 原厂在 video 模式下确实启用了命令 DMA 调度。
4. 但该调度不参与点亮：vendor `dsi_display_enable` 顺序为 `dsi_panel_enable`（发 `DSI_CMD_SET_ON`=33 条 on 命令）→ `dsi_display_vid_engine_enable`（置 vid_engine ON）；shenchao dtsi 无 `pre-on`/`post-on` command（只有单一 `on-command`），故 33 条命令在 vid_engine OFF 时发送、不经过 `schedule_dma_cmd`。mainline 侧 R419 已确认 init 命令 10.9127 早于 VID_MODE_EN 10.9160，两方点亮命令发送路径等价。原厂 0x100 的写入来自 video ON 之后的 CABC/CE 等调优命令，不是点亮必需命令。
5. 与已否证路线关系：本候选是 R418“宏观顺序假设”的技术性变体，已被 R419 时序（顺序与 vendor 一致）+ R435 命令通道否证（重放 33 条 ret=0 仍无响应）联合关闭；不重复面板型号/clock-lane/LP-11/ICP_SET/lane-map/LCDB/DCS-read/偏移等路线。
6. 附带否证（video 数据类型寄存器）：vendor `DSI_VIDEO_MODE_SYNC/PIXEL/BLANKING_DATATYPE`（0x14/0x18/0x1C）原厂值 0x31211101/0x3e2e1e0e/0x00001900，但 vendor `dsi_ctrl_hw_2_0.c` 只在 `DUMP_REG_VALUE` 读取、从不写入（该文件唯一写入是 `LANE_SWAP_CTRL`）；mainline `dsi.xml.h` 亦无此三寄存器定义。这些值是 6G 控制器**复位默认值**（0x3e=RGB888、0x2e=RGB666、0x1e=RGB666、0x0e=RGB565 的 datatype 查找表；硬件据 `VID_CFG0.DST_FORMAT` 自动选择），两方都不写、均靠硬件默认 ⇒ **非差异**，不得以“mainline 缺 video datatype 配置”立项。
7. 偏移关系复验：vendor `dsi_ctrl_reg.h` 与 mainline `dsi.xml.h` 逐寄存器确认 `vendor 偏移 = mainline 逻辑 + 4`（`DSI_CTRL` 0x4↔0x0、`VIDEO_MODE_CTRL` 0x10↔`VID_CFG0` 0xc、`CMD_MODE_DMA_CTRL` 0x3C↔`CMD_DMA_CTRL` 0x38、`DMA_CMD_OFFSET/LENGTH` 0x48/0x4C↔`DMA_BASE/LEN` 0x44/0x48、`CMD_MODE_DMA_SW_TRIGGER` 0x90↔`TRIG_DMA` 0x8c、`ERR_INT_MASK0` 0x10C↔0x108 …），与 R471 `io_offset=4` 结论一致，无新增偏移差异。

**判定**：mainline 缺失命令调度是“源码契约层面的事实差异”，但在点亮路径上不产生作用，不构成新的可区分显示通路差异 ⇒ **不建立实验、不构建、不刷机**。

**证据文件**：`tools/r472_sched_probe.sh`、`r472_sched_probe2.sh`、`r472_dump_tx.sh`、`r472_dump_tx2.sh`、`r472_sched_reg.sh`、`r472_sched_order.sh`、`r472_sched_order2.sh`、`r472_sched_panel.sh`、`r472_datatype.sh`、`r472_datatype2.sh`、`r472_reg0.sh`；`dump/r472_sched_static.txt`、`r472_sched_static2.txt`、`r472_mainline_tx.txt`、`r472_mainline_tx2.txt`、`r472_sched_reg.txt`、`r472_sched_order.txt`、`r472_sched_order2.txt`、`r472_sched_panel.txt`、`r472_datatype.txt`、`r472_datatype2.txt`、`r472_reg0.txt`。

### R478-R480 刷机实验：DSI_CTRL 的 CMD_MODE_EN 方向彻底否证（2026-11-16，单变量，已回退）

目的：R477 静态核查发现 mainline 在 video 模式下 DSI_CTRL 出现 `0x1f7`（VID_MODE_EN|CMD_MODE_EN 同时置位）而原厂为 `0x1f3`（仅 VID_MODE_EN）；且 mainline 发命令时置 CMD_MODE_EN（切命令模式）而 vendor 从不置（vendor `dsi_ctrl_hw_cmn.c` 的 `cmd_engine_en` 只用于 command-mode panel，`dsi_message_tx`/`kickoff_command` 只写 CMD_DMA_CTRL/DMA_FIFO/offset/len/trigger）。用三轮单变量刷机验证“CMD_MODE_EN 是否是面板无响应根因”。

**R478（去掉 `xfer_prepare` 的 `DSI_CTRL_CMD_MODE_EN`）**
- 变量生效：video 运行态 `R384_RUN ctrl` 从 `0x1f7 → 0x1f3`（CMD_MODE_EN 残留清除，与原厂一致）。
- 面板仍无响应：`R397_PANEL id=0x00`、`R414_BTA bta_us=-1`、`R438_SWAP i=0..7 id=0x00`。
- 结论：**CMD_MODE_EN 残留（video 0x1f7）不是根因**。`boot-r478.img` sha256 `bd944800…`。

**R479（去掉 `dsi_op_mode_config(false,true)` 的切命令模式）**
- 变量部分生效：`R479_NO_CMDMODE ctrl=0x1f1`、`R368_XFER restore=0x1f1`，但 `xfer_prepare` 仍写 CMD_MODE_EN，故发命令时 `ctrl=0x1f5` 未变（实验设计缺陷，变量未完全落地）。
- 面板仍无响应。结论：`dsi_op_mode_config` 单独去掉不影响（仍无响应），但不构成独立否证。

**R480（同时去掉两个 CMD_MODE_EN 来源：`dsi_op_mode_config(false,true)` + `xfer_prepare` 的 CMD_MODE_EN）**
- 变量完全生效：发命令时 `R480_CMD ctrl=0x1f1`、`R368_XFER ctrl=0x1f1 restore=0x1f1`（发命令全程无 CMD_MODE_EN）。
- **命令 DMA 超时失败**：`R435_CMD_INIT ret=-110`（-ETIMEDOUT）、`prepared=0`、`R438_SWAP ret=-22`、`R397_HOST prepared=0 id_ret=-22` ⇒ 去掉 CMD_MODE_EN 后命令根本发不出去。
- 结论：**mainline 的命令 DMA 架构依赖 CMD_MODE_EN**（与 vendor 的 kickoff 路径不同，vendor 不需要 CMD_MODE_EN 是因为其 kickoff 序列不同，不能直接照搬）。

**综合判定（三条路线均关闭）**
1. CMD_MODE_EN 残留（video `0x1f7`）不是根因（R478）。
2. CMD_MODE_EN 切命令模式不是根因（R479/R480：panel 无响应与 CMD_MODE_EN 无关，且去掉后命令 DMA 超时）。
3. **“命令发送时是否置 CMD_MODE_EN”不是可区分的显示通路根因；mainline 命令 DMA 依赖 CMD_MODE_EN，不得再去掉它对齐 vendor**。
4. 三个补丁均已回退，`tools/r469_source_gate.sh` 复验 GREEN；`boot-r478/r479/r480.img` 仅归档，不重复启动。

**证据文件**：`tools/r478_*.sh`/`r479_*.sh`/`r480_*.sh`、`r478_flash_cycle.ps1`/`r479_flash_cycle.ps1`/`r480_flash_cycle.ps1`；串口 `out_r478_serial_c1.txt`、`out_r479_serial_c1.txt`、`out_r480_serial_c1.txt`。

**R482（架构级补充，否证“写 CMD_DMA_CTRL 可替代 CMD_MODE_EN”）**：R480 已证无 `CMD_MODE_EN` 时命令 DMA 超时（`intr` bit0=0，DMA_DONE 从未触发）。R482 尝试 mainline 照搬 vendor 的“每次命令前重写 `CMD_DMA_CTRL`”（vendor `kickoff_command` 每次都读-改-写 `CMD_DMA_CTRL`），并同时去掉 `CMD_MODE_EN`。
- 变量落地：`R482_NO_CMDMODE ctrl=0x1f1`、`R482_CMD ctrl=0x1f1 cmddma=0x10000000`（无 `CMD_MODE_EN`）。
- 结果：`R368_DMA_TIMEOUT` 仍出现（`intr=0xaa20aa02`，bit0=0），`R435_CMD_INIT ret=-110`，命令 DMA 仍超时。
- 结论：**写 `CMD_DMA_CTRL` 不能替代 `CMD_MODE_EN`**；mainline 的命令 DMA 依赖命令模式引擎，这是 mainline 架构的硬依赖。结合 R478/R479（命令模式路径命令成功但面板无响应），**“非命令模式发送命令”在 mainline 上不可行，选项 ② 架构级实验到此否证**。补丁已回退，源码门 GREEN；`boot-r482.img` sha256 `a8898f94…` 仅归档。

### R481 只读架构审计：mainline vs vendor 命令发送全路径（2026-11-16，静态，无新差异）

目的：在“逐寄存器对齐”之后，系统对比 mainline `dsi_host.c` 与 vendor `dsi_ctrl.c`/`dsi_ctrl_hw_cmn.c` 的**命令发送状态机**（不只比寄存器值，也比等待点、状态检查、使能顺序、复位时序、中断处理），查找“vendor 有、mainline 无”或“时序不同”的可区分差异。

**逐步骤对比结果（均不构成新差异）**
1. **前置检查**：vendor 有 `dsi_ctrl_check_state(DSI_CTRL_OP_CMD_TX)`，mainline 只检查 `msg/power_on`。仅状态校验，不改变发送行为。
2. **时钟/电源**：mainline 每次命令 `pm_runtime_get_sync` + `link_clk_enable/disable`；vendor 命令路径不重做（时钟在 controller enable 时已开）。不影响命令数据。
3. **模式切换**：mainline `xfer_prepare` 置 `CMD_MODE_EN`；vendor 不置。已由 R478–R480 覆盖（否证，且 mainline 依赖它）。
4. **命令 DMA 配置**：vendor `kickoff_command` 每次重写 `CMD_DMA_CTRL`（embedded+use_lpm，清 bit31/30/24/29）；mainline 只在 `dsi_ctrl_enable` 写一次。运行态 `dmac=0x14000000` 与 vendor 一致（R480 `R392_VID` 实测），非差异。
5. **FIFO/地址/触发**：`DMA_FIFO_CTRL`(bit20\|bit16)、`DMA_OFFSET/LENGTH`、`SW_TRIGGER` 的寄存器与地址（mainline 逻辑 0x44/0x48 + io_offset=4 = vendor 0x48/0x4C）全部一致；仅 `wmb()` 位置不同（`writel` 本身有屏障，不产生实际影响）。
6. **命令后置**：vendor 有 `reset_cmd_fifo()`（重置 TPG DMA FIFO，并使 `TEST_PATTERN_GEN_CTRL=0x0`）；mainline 无。但 mainline TPG=`0x35` 的 **bit1(CMD_DMA_TPG_EN)=0**（命令 DMA 不走 TPG），且 TPG 已由 R444 否证，故不影响命令发送。
7. **中断处理**：vendor 在 `DSI_BTA_DONE` 时清 FIFO overflow 错误（`dsi_ctrl_isr`），mainline 无；但 shenchao BTA 从不响应（`bta_us=-1`），该分支不触发。`CMD_DMA_DONE` 两者都 complete，一致。
8. **video 模式调度**：mainline `dsi_wait4video_eng_busy()`（软件等）vs vendor `schedule_dma_cmd()`（硬件调度）。已由 R477 覆盖（点亮阶段 video 未启动，不参与）。
9. **BLLP 检查**：mainline `dsi_cmds2buf_tx` 要求命令 ≤ 一行像素（1080×24/8=3240 B）；33 条命令每条 ≤7 B，远小于阈值，不触发。

**审计结论**：命令发送全路径的**寄存器值与触发语义一致**，剩余编程序列差异（模式切换、调度、reset_cmd_fifo、pm_runtime、BTA 清 FIFO）均已被否证或不产生可观测影响。**未发现新的可区分显示通路差异。**

**架构性根因候选（仅记录，不立项）**：mainline 用“命令模式引擎”（`CMD_MODE_EN`）发送面板初始化命令，vendor 在“video 模式 host engine”（无 `CMD_MODE_EN`）下用“命令 DMA”发送；R480 已证 mainline 去掉 `CMD_MODE_EN` 后命令 `ret=-110` 超时——即 mainline 的命令发送架构**依赖**命令模式引擎。若 shenchao 面板确实要求“video 模式 host engine 下接收命令”，则 mainline 的该架构与面板期望不匹配。**该候选尚未取得可区分的运行态证据，且修改命令发送架构风险高，暂不立项。**

**证据文件**：`tools/r481_kickoff_cmp.sh`、`r481_vendor_sm.sh`、`r481_isr_cmp.sh`；`dump/r481_kickoff_cmp.txt`、`r481_vendor_sm.txt`、`r481_isr_cmp.txt`。

### R470 前静态全窗口复核（2026-11-16，只读离线，未构建未刷机）

目的：在建立任何新实验前，把 R468 已取得的原厂窗口与 mainline 实际写入值逐寄存器对齐，判断是否还存在真实可区分差异。

**PLL 区（物理 `0x400–0x580`，逐字比对）**
- 除 `0x4fc PLL_ICP_SET`（原厂 `0x3f` / mainline `0x24`，R469 已测且目视否证）外，其余全部对齐：
  `IE_TRIM=4`、`IP_TRIM=4`、`IPTAT_TRIM=7`、`CLKBUFLR_EN=1`、`SYSCLK_EN_RESET=0`、`RESETSM_CNTRL=0x30`、`RESETSM_CNTRL2=0x20`、`RESETSM_CNTRL5=5`、`VREF_CFG1=0x10`、`TXCLK_EN=1`、`PLL_CRCTRL=0x12`、`PLL_MISC1=0x10`、`CP_SET_CUR=0x09`、`ICPMSET=0`、`ICPCSET=0`、`PLL_LPF1=0x1b`、`LPF2_POSTDIV=0x03`、`READY_STATUS=0x2f`。
- 分频/VCO/lock：`VCO_DIV_REF=0x5e`、`VCO_COUNT=0x24b`、`KVCO_DIV_REF=0x5f`、`KVCO_COUNT=0x28`、`DEC_START=0x72`、`DIV_FRAC=0x8929f`、`PLLLOCK_CMP=0x474b`、`PLLLOCK_CMP_EN=0x02`，均与 mainline 公式一致。
- **结论：PLL 模拟侧已无未测差异，不得再以 PLL 参数为由建立新轮次。**

**控制器 video 通路（mainline 逻辑 X ↔ 原厂物理 X+4）**
- 已对齐：`VID_CFG0=0x9230`、`VID_CFG1=0`、`ACTIVE_H/V`、`TOTAL`、`ACTIVE_HSYNC/VPOS`、`TRIG_CTRL=0x80000004`、`LANE_STATUS=0x1f00`、`LANE_CTRL=0x11000000`、`LANE_SWAP_CTRL=0x1`、`DLN0_PHY_ERR=0x88888`、`LP_TIMER_CTRL=0xffffffff`、`HS_TIMER_CTRL=0x3fd08`、`TIMEOUT_STATUS=0`、`EOT_PACKET_CTRL=0x1`、`CLK_CTRL=0x23f`、`CLK_STATUS=0x009047c3`。
- 唯一新增差异：`ERR_INT_MASK0`，原厂 `0xffffffff`（全屏蔽），mainline 写 `0x13ff3fe0`。该寄存器只控制**错误中断屏蔽位**，不参与 DCS 组包、时序或 lane 输出，不构成显示数据通路差异，记录为已解释项，不作为补丁依据。
- 原厂 `STATUS0=0x2008`（bit13 未在 mainline 头文件定义）与 `INTR_CTRL=0x02010000` 属于 vendor 运行态状态/中断读数，不是可写配置差异。

**R463 结论纠正（重要）**
- mainline 现源码 `dsi_host.c` 已含 R457：显式 `msm_host->dlane_swap = LANE_SWAP_3012`（写入 3-bit 值 1）。
- **更正上一轮表述**：原厂运行态 `0xb0` 从未被采集（R468 扩展窗口是 `0x100–0x1f0`，不含 `0xb0`），此前"HANDOFF 称原厂实测 `0x1`"属误记——`0x1` 来自 mainline 自身 `R376_DSI swap=` 读回，不是原厂数据。原厂侧唯一可依据的是 dtsi 声明 `qcom,mdss-dsi-lane-map = "lane_map_0123"`。
- 编码方案本就不兼容：原厂 v2.0 用 4-bit/lane 打包（`lane_map_0123` → `0x8421`），mainline 只有 3-bit `DLN_SWAP_SEL`。R463 写 `0x8421` 被掩码截断回读 `0x1`。
- **但不构成新实验依据**：R438 已在完整流程下穷举 `DLN_SWAP_SEL` 0–7，全部 `ret=0 id=0x00 intr=aa20aa00`，写 0（= no-swap，语义上对应原厂 `lane_map_0123`）同样无应答。因此 lane 映射已被独立排除，R457 的 3012 既无原厂运行证据支持、也不构成可区分差异。
- 该纠正不产生新实验：R438 已覆盖 3-bit 全部取值，写 0 与写 1 同样无应答。

**面板初始化命令序列比对（本轮新增，只读静态）**
- 依据：原厂 `driver_src/violet_q_oss/.../dsi-panel-nt36672a-shenchao-fhd-video.dtsi` 的 `qcom,mdss-dsi-on-command`，对比 mainline `panel-novatek-nt36672a.c` 的 `shenchao_fhd_video_on_cmds[]` + `nt36672a_panel_prepare()`。
- 逐条结果：**完全一致**。33 条命令（`FF23 FB01 0720 0804 0900 FF25 FB01 1896 0504 FF27 FB01 D910 FF24 FB01 8213 8431 8813 8A31 8EE4 8F01 9080 9DB0 FF26 FB01 A912 AA10 AE8A 1CFA FF10 B001 51B8 680604 532C 5500`）顺序与参数逐项相同。
- 反常规顺序也一致：原厂 `0x29 display on` 在 `0x11 sleep out` 之前、`0x11` 带 `0x46`(70 ms) 延迟；mainline 同样是 display_on → exit_sleep_mode → `msleep(70)`。
- 时序一致：hfp90/hbp120/hpw2/vbp8/vfp13/vpw3/60 Hz/1080×2340。
- mode flags `0x803` = `VIDEO|VIDEO_BURST|LPM`，无 `CLOCK_NON_CONTINUOUS`，对应原厂 `qcom,mdss-dsi-force-clock-lane-hs`；`EOT_PACKET_CTRL=0x1` 两侧相同。
- **结论：初始化命令序列不是差异源。**

**供电链与 CMN 区补充核对（本轮，只读）**
- 面板三路 regulator 实测：`vddio=1800000`、`vddpos=5500000`、`vddneg=5500000`；`R431_RAIL ldo_ok=80 ncp_ok=83 bst_ok=11 ldo_pd=00`（PMIC 硬件自查）。`R419_PWREN en=1/1/1`。供电链完整，`R429_SET read=5500000` 已确认 selector 生效。
- PHY CMN `0x000–0x0fc` 逐字比对：仅 `0x010/0x014/0x044/0x090/0x094` 不同，而这些是 **R461 早期采样（PLL 未启动）** 的复位值；R462 已用运行时读数确认 `CLK_CFG0=0x32`、`CLK_CFG1=1`、`PLL_CNTRL=1` 与 vendor 逐位一致。**CMN 区无真实差异。**
- TPG 分流实验（R420/R442/R444）已确认：DSI 控制器内部产生 24bpp RGB 棋盘格并持续推流（`TEST_PATTERN_GEN_CTRL=0x35`、`vid_engine_busy=1`），该图案不经过 DPU/MDP，用户仍无画面 ⇒ 面板未接收。

**R470 候选已被否证，撤回（2026-11-16 自我纠正）**

本轮曾据"原厂 `qcom,mdss-dsi-lp11-init` + SM6150 v2.0 PHY 不消费 `force-clock-lane-hs` + mainline 写 `REG_DSI_CLKLN_HS_FORCE_REQUEST=1`"提出 R470：给 shenchao `.mode_flags` 加 `MIPI_DSI_CLOCK_NON_CONTINUOUS`，让 clock lane 回到 LP-11。

**该假设已在 R436/R437 中被运行实验否证，不得重复**：
- R436 直接把 clock lane 从 force-HS 切入 LP-11 窗口，日志 `R436_LP11 before=10000000 lp11=00000000 hs=10000000`，寄存器真实生效（0 再回 1），面板仍无响应；结论"LP-11 缺失不是根因"。
- R437 进一步在 LP-11 窗口内补做物理 reset（`R437_RESET done logical=0 raw=1`），同样无响应。
- `NEXT_PROMPT.md` 的"禁止重复的路线"第 49 行已写明"LP-11 窗口与窗口内 reset：R436/R437 已否证"。

**教训**：建立新候选前必须先读"禁止重复的路线"清单，再判断是否已被运行证据覆盖。本轮顺序颠倒，已撤回。

**静态判定（最终）**
- 现有原厂窗口内没有可区分的、尚未被运行实验否证的显示通路差异；
- 面板初始化命令序列、时序、mode flags 的其余部分逐条对齐；
- 供电链（`vddio` 1.8V / `vddpos` 5.5V / `vddneg` 5.5V / PMIC 自查 OK）与 PHY CMN 区无真实差异；
- 剩余只读观测项（`ERR_INT_MASK0`、`CLKOUT_TIMING_CTRL`、`INTR_CTRL`）不改变输出行为；
- **不建立 R470**，不构建、不刷机、不要求物理测量。

> 记录异常：`EXPERIMENT_LOG.md` 历史段落存在编码损坏（UTF-8 内容被以 CP1252/GBK 双重转码），中文正文不可直接阅读；本轮结论因此写入本文档而非追加到该文件。

### R449-R465 既有结论（保留；与上文冲突时以 R467/R468 状态为准）

- **原厂屏幕已确认为正常**（用户确认）：面板模组、FPC、VSP/VSN 供电通路在 Android 下均可用 ⇒ R442-R448 段"问题域收窄到面板模组侧"的假设**作废**，差异一定在自建内核。
- **R456（里程碑）**：面板三路电源首次真实使能 —— 此前 R392/R442/R444/R445/R448/R449 等所有"否证"结论都是在**没电的面板上**做的，需重新评估。
  `R419_PWREN en=1/1/1`、`R403_POWER vddio=1800000 vddpos=5500000 vddneg=5500000`、`R410_RESX` 物理 1→0→1（1/1/10ms）、`R456_PANELPREP ret=0 prepared=1`。
- **R461（对比窗口纠错）**：vendor `dsi0_phy_reg` debugfs 读的是 PHY **CMN 区**，不是 lane 区。我方 CMN 表与 vendor 几乎逐字一致。
- **R462（决定性，运行态采样）**：
  ```
  R462_RUN clk0=00000032 clk1=00000001 pll=00000001 ctrl0=ff
  ```
  运行态 `CMN_CLK_CFG0/CLK_CFG1/PLL_CNTRL` 与 vendor 工作态**逐位一致**，`R377_UC buf=01`。⇒ 时钟分频、DSICLK_SEL、PLL 启动全部正常，**时钟假设否证**。
  注意：R461 里看到的 `0xf1/0x0` 是 PLL 未启动时的复位值，采样时机错误。
- **R463（lane map 编码）**：vendor SM6150 用 dsi-staging v2.0，`dsi_ctrl_hw_20_setup_lane_map()` 按 4×4-bit 打包（`lane_map_0123 → 0x8421`）；mainline 只写 3-bit v1 枚举。实测写 `0x8421` 回读 **0x1**（`& 0x7`）⇒ 该控制器只接受 3-bit，v2.0 打包在 SM6150 上不成立，**lane map 假设否证**。
- **R464/R465（LCDB 供电）**：mainline **有** `qcom-qpnp-lcdb-regulator.c` 且已 built-in；实读 `R419_LCDB vreg_ok=01 rdy=80 ldo_uv=5500000 ncp_uv=5500000 err=000000`。⇒ VSP/VSN 供电与驱动均正常，**dummy regulator 假设否证**。
- **现状**：DSI 控制器、PHY（CMN/PLL/lane）、时钟、LCDB 供电、复位、pinctrl、DT 全部与 vendor 对齐并有实测证据；面板仍 `id=0x00`、`bta_us=-1`、纯黑（仅背光）。
- **历史下一步（已被 R467/R468 交接覆盖）**：此前列出的物理测量、重编 vendor 插桩、clock lane HS 与 PHY 模拟参数仅作历史候选；当时的“先完成 R468 可信原厂工作态采集”已由本轮有效亮屏采集与对比闭环，clock lane 持续 HS 不得重复实验。

### R442-R448 历史结论（保留，注意其前提已被 R456 推翻）

### R442-R448 最新结论

- **R442（链路速率减半）**：shenchao `mode->clock` 183257→91628，实测 `byte=68721000 pixel=91628000`。视频引擎照常推流、clock+4 data lane 全 HS、PLL 锁定、无 timeout，但**依然零 BTA、`id=0x00`**。⇒ 信号完整性（高频损耗/预加重/驱动强度）假设**否证**。
- **R444（TPG 棋盘格目视）**：R441 镜像本身即 60Hz + TPG 24bpp RGB 棋盘格，实读 `R420_TPG_EN on` / `R386_TPG ctrl=0x00000035 main=0x00000100 video=0x00000005`，与 `dsi.xml.h` 的 `CHECKERED_RECTANGLE_PATTERN` + `24BPP|RGB` 定义逐位吻合（BPP 配置无缺陷）。用户目视：**纯黑，但有背光（发灰）**。
- **R445（离线 DT diff）**：以**大端**解析 `rom/dtbo.img`，首次对比量产 dtbo 的 shenchao 节点与自建 DTB 节点：**80 个属性零差异**（含 `force-clock-lane-hs`、`lp11-init`、`t-clk-post/pre`、`panel-phy-timings`、`reset-sequence`、`panel-supply-entries`）。⇒ DT 不是根因。
- 综合：背光真实发光（WLED 通路）、DSI 内部有确定的 24bpp 棋盘格在推（不依赖 DPU）、链路全绿、DT 与原厂等价，而面板无任何画面 ⇒ **问题域收窄到面板模组侧**（MIPI RX / VSP·VSN 实际到达 / FPC / 本体）。
- **下一步（阻塞项）**：`fastboot boot` 不改 boot 分区，设备重启即回原厂 Android。必须在原厂 Android 下确认屏幕是否正常显示——这是区分"面板硬件故障"与"内核初始化差异"的唯一判据。只读取证脚本 `tools/r443_android_panel.sh` 已就绪。

### R447-R448

- **R447（原厂运行态 device-tree）**：以 root 读 `/sys/firmware/devicetree/base/.../qcom,mdss_dsi_nt36672a_shenchao_fhd_video`。`reset-sequence` 实测为 **6 个 u32 = 3 组**（1/1ms、0/1ms、1/10ms），与我方逐字节一致；原厂日志的 `RESET SEQ LENGTH = 24` 是**字节数**，不是 12 组。`platform-reset-gpio = <0xfc 0x5b 0x00>`（ACTIVE_HIGH），我方 ACTIVE_LOW + 驱动补偿，物理序列等价。⇒ reset 与 phy-timings 均非根因。
- **R448（pinctrl 单变量）**：我方 `panel@0` 此前从未引用 `sde_dsi_active`，本轮注入 `pinctrl-0 = <0x30e>`（gpio91 → function=gpio、8mA、bias-disable）。`boot-r448.img` 双门 GREEN，实测 `id=0x00`、`bta_us=-1`、`STREAMING`、`lanes=00001f00`、`rdy=2f`，与 R444 **完全一致** ⇒ pad mux/drive-strength 不是根因。
- **同轮静态确认**：PHY 实读 `vreg=1d`（=vendor `platform-regulator-settings`）、`strength=(ff,06)`（=vendor）、`lane-cfg=(100f,108f)`（=vendor）；mainline `qcom-rpmh-regulator.c` 支持 `qcom,pm6150-rpmh-regulators`，我方 `qcom,pmic-id="a"` 存在，VDDIO 为真实 regulator（vendor 的 `qcom,set`/`init-voltage`/`proxy-consumer` 是 mainline 不读取的 vendor 属性，不影响）。
- **结论**：软件/DT/PHY 配置/电源/复位/pinctrl 已全部对齐或已否证。面板零 BTA、`id=0x00`、纯黑但背光正常，其余 DSI 指标全绿 ⇒ **继续在同一层面盲调已无收益**。

### 当前事实与证据边界

- **用户从未确认看到实际图像**。背光曾亮、SETCRTC 返回 0、data lane 进入 HS、DCS write DMA_DONE 都不能替代目视出图。
- `R357_DRM RESULT=CRTC_OK_BACKLIGHT_OK` 仅表示真实 SETCRTC 成功后才开背光的软件门通过；旧文中“出图成功”“真实 MDP 画面已打通”“panel 应显示”等推断全部降级为历史假设。
- DCS read 的 `ret=0` 和固定 `dlen=16` 都不等于读取成功。当前有效判据必须同时看实际 TX header、flags、硬件捕获计数、RDBK、返回缓冲和 `Invalid response cmd`；全零捕获/RDBK/缓冲表示失败。
- R395 修复 timing 双缓冲偏移是有效进展：video timing 生效，data lane 状态变为 `0x00001f00`，DMA/video timeout 消失；但这仍不是 panel 已初始化或已显示的证据。

### R396-R415 已完成的收缩

| 轮次 | 已证实结论 | 不得再做的推断 |
|---|---|---|
| R396 | 关闭 TPG 后真实 MDP 路径仍满足 CRTC/背光软件门 | 不得据此宣称用户已看到彩条 |
| R397 | shenchao prepare/init 确实执行；加入 host/panel DCS read | `Invalid response cmd` 与全零缓冲不是正常响应 |
| R399/R400 | command-mode 提前 prepare 后时序改善，但 host/panel 读仍全零；供电实测 1.8V/4.6V/4.6V | R399 早期“read 恢复正常”结论已纠正；供电正常不等于 panel 已回应 |
| R401-R404 | RX 状态与 RDBK 探针齐备；video DMA 状态正常 | `DLN0_PHY_ERR=0x00088888` 不能直接当五类 PHY 错误 |
| R405-R406 | lane/RX 探针与 SM6150 timing 对齐 | data lane HS 与 panel 初始化必须分开判读 |
| R407 | vendor DT 四字节顺序正确映射到 CFG0/1/2/3；五 lane 实测 data=`00 00 10 0f`、clock=`00 00 10 8f` | R391 旧字节序解释已推翻；lane-config 不是 RX 全零的单独根因 |
| R408 | 四次实际 TX header 为 `da-00-06-a0` 或 `0a-00-06-a0`，`flags=02`；BIT7/BIT5 与 LPM 均正确 | 已排除“软件组包没有请求 embedded-BTA”；仍无有效 RX |
| R409 | max-return-size 源码虽补继承 flags，但内部前导包不经过外层 transfer-prepare，未产生假设中的 LPM 切换 | 本轮不是有效 LPM 根因修复，不得继续沿该假设盲调 |
| R410 | 四点 RESX raw/logical 探针命中；既有写值后的 raw IO 为 `1/0/1`，与 vendor physical 序列一致，最终 raw=1 | 仅证明控制器/TLMM IO 读回；`dir_hw=unknown`，不证明 panel 端波形、已初始化或出图；reset 顺序不能统一解释 RX 全零 |
| R411 | 首次命令实测 `dma64=00000000f2b00000`、`dma32=f2b00000`，高 32 位为零且提交值一致 | 否证当前缓冲区高地址截断假设；不证明 panel 收到写命令，RX 仍全零 |
| R412 | 四次均为 `major=3 minor=20030000`、RDBK 清除前后 `00000000`，既有清除路径每次 read 前都执行 | 否证“v2.3 缺少 RDBK 清除”假设；`dlen=16` 不是有效响应计数，RX 仍全零 |
| R413 | `io_offset=4` 后 RDBK 地址与 vendor 一致；shenchao 最大含 header 7 bytes，不命中 non-embedded；运行 `FIFO before=0 after=0x00110000` | 否证 embedded FIFO watermark disable 缺失是 RX 全零的单独根因；不得重试同一配置或宣称 panel 已收到命令 |
| R414 | 四次均为 `R414_BTA bta_us=-1 rx_us=-1 intr=aa20aa02 rdbkctl=00000000 trig=80001004`；原始 RX 结果保持不变 | 否证当前四次 read 在 DMA 完成后 1ms 内出现迟到 BTA/RDBK；不得再用单纯读取延时或 BTA 等待宣称修复，不外推到所有阶段 |
| R415 | 移除 6G `TRIG_CTRL` bit12 后实测 `R415_TRIG trig=80000004`，与 vendor 期望值一致；四次 RX 仍全零、无 BTA/RDBK 捕获 | 否证 bit12 是 RX 全零根因；不得再改回该位或围绕它调参 |
| R416 | 原厂 Android 实测面板为 **shenchao**（`g_lcd_id`、`shenchao_2nd` 固件），`sys.panel.display=EBBG` 为误导属性；HS 读实测 `r1=0 id=00 r2=0 st=00`，与 LP 读一致；`esc=19200000`、`req_pixel=183257000` 与 vendor/DT 吻合 | 面板不是 EBBG，不得再切换变体；DCS read 无响应是模组固有特性，RX/RDBK/BTA 路线彻底关闭，不得再用其推断根因 |
| R417 | 静态否证三项：IRQ 30 已注册并工作（`msm_mdss 4 Edge dsi_isr`）、on/off 命令序列与 vendor 逐字节等价、`cfg0=00009230` 的 BLLP/BURST/RGB888 与 vendor DT 属性一致；新发现 video 引擎先于 panel 上电/init 启动 | 不得再改 DT 中断、不得再比对命令序列、不得再把 `failed to get irq` 当缺陷；顺序差异尚未实验，不得据此宣称已定位根因 |
| R418 | 加 `panel_funcs.enable` 重发 0x11/0x29，`R418_REON` 零次出现，且无 `Skipping enable of already enabled panel` ⇒ **`drm_panel_enable()` 从未被调用**，enable 不是可用注入点；同轮数据给出 `R400_VID`(10.761) < `R397_PANEL`(10.912)，**init 命令本就在 video 推流之后发送**，R417 顺序假设被削弱 | 不得再把 `panel_funcs.enable` 当注入点；不得在未改注入位置的情况下重复“重发 0x11/0x29”；不得再用“panel 在 video 前初始化”解释无响应 |
| R419 | `vddpos/vddneg` 指向 **PM6150L LCDB 的 `ldo`/`ncp`**（`qcom-qpnp-lcdb-regulator`），不是 LAB/IBB；硬件读回 `vreg_ok=01 rdy=80 moden=80 bst=26 ldo=06 ncp=86`、LDO/NCP=4600mV、BST=5650mV ⇒ **LCDB 真实输出，假设否证**；该驱动 `get_voltage` 就是硬件读回 | 不得再怀疑 LCDB/VSP/VSN 供电；不得再用 `regulator_get_voltage` 是“软件声明值”当证据边界；不得再查 LAB/IBB |
| R419（结构，已自我纠正） | `R376_DSI`/`R400_VID` 都在 `dsi_ctrl_enable()`，该函数只写 `ENABLE(0x1)+LANE0(0x10..)+CLK_EN(0x100)`，实测 `ctrl=0x1f1`，**未置 `VID_MODE_EN`**（10.7615）；video 推流由 `msm_dsi_host_enable()` 的 `dsi_op_mode_config(video,true)` 在 10.9160 置位，**晚于** `R397_PANEL` 10.9127 ⇒ 顺序与 vendor 一致 | 先前“DSI 先于 panel init 是必然顺序”的结论**已作废**；不得再去改 `dsi_manager.c` 的 prepare 时序，桥接顺序假设否证 |
| R420 | 恢复 TPG 后 `R386_TPG ctrl=00000035 main=00000100 video=00000005`（`VIDEO_PATTERN_SEL=3` general pattern + checkered + 24bpp RGB）；kickoff 后 `R384_RUN ctrl=000001f7 st0=00000008 fifo=00001010 tout=00000000 clk=0090e7c3 lanes=00001f00` 8 次一致 ⇒ DSI 在 video 模式持续推流、无 timeout、4 data + clock 全 HS | 不得再把“控制器没发数据”当黑洞根因；TPG 图案是**黑白棋盘格**不是彩条 |
| R420（否证） | mainline 全 DSI 目录 `lp11` 零命中、`reset-gpios` 与 vendor `platform-reset-gpio` 同为 TLMM 91 且 raw 序列 `1/0/1` 一致 ⇒ 两者都不是差异 | 不得再改 reset 极性或追 lp11-init |
| R421 | 背光从 `max/4=1023` 提到 `max=4095`，`R357_BL target=4095 actual=4095 ret=0` 全绿，**用户报告 100% 背光下屏幕仍完全没亮** ⇒ sysfs brightness 只是驱动缓存，PM6150L WLED 可能从未真实点亮 | 不得再用 `/sys/class/backlight` 的 `actual` 当作“背光已工作”的证据；此前所有“黑屏=panel 未初始化”的判读前提需重审 |
| R422（已构建未运行） | 静态对照 vendor 原始 DTB：`string-cfg=0x03`≡`enabled-strings={0,1}`、`25000uA`、`cabc-sel=1` 均一致；缺 `auto-calibration`/`switching-freq`/`ovp-millivolt`/`boost-i-limit` 走默认；加只读 SPMI 探针 `R422_WLED %s br=%u`（MOD_EN/OVP/ILIMIT/FREQ/CURR_SINK/MOD_A_EN/MOD_B_EN/brightness/FSC/SRC_SEL + cfg） | 探针未运行，不得据此下结论；不得再靠 DT 猜 WLED，必须看寄存器 |
| R433 | `R433_VID` 从 `STATUS0` 解码 STREAMING/STOPPED 的观测能力就位 | 早期镜像中零命中，是采样窗口问题（见 R440），当时不得据此判断推流状态 |
| R434 | DPU `dpu_encoder_phys_vid` 重入探针 `R434_REON` 未带来任何行为差异，已回退并由构建门禁止再现 | DPU 重入不是根因，不得再打开 |
| R435 | 命令模式下完整重放 34 条 init + `0x29` + `0x11`：`seq/disp_on/sleep_out ret=0`，但 `R435_PANEL id=0x00 st=0x00`、`R414_BTA bta_us=-1` | 命令通道（组包/顺序/DMA）不是根因，不得再重放同一序列 |
| R436 | LP-11 窗口真实生效：`R436_LP11 before=10000000 lp11=00000000 hs=10000000`，面板仍无响应 | `qcom,mdss-dsi-lp11-init` 缺失不是根因 |
| R437 | 在 LP-11 窗口内补物理 reset：`R437_RESET done logical=0 raw=1`，与 vendor `<1 1>,<0 1>,<1 10>` 等价，仍无响应 | reset 波形/时机不是根因 |
| R438 | 8 组 lane 映射穷举全部 `ret=0 id=0x00 intr=aa20aa00` | lane 顺序不是根因 |
| R439 | `R439_ERR status0=0 ctrl=000001f5 dma=14000000 ack=0 dln0=00088888 intr=aa20aa00 clk=0000023f` ⇒ 控制器/4 data lane/clock lane 全使能、时钟全开、无 ACK 错误、无 BTA | `ctrl=0x1f5` 只是命令模式那一刻的读数，不能推断视频模式未启用 |
| R440 | **决定性观测**：串口窗口只有 10.73–11.66s（约 0.93s），此前所有视频快照挂在 enable+2000ms，从未被采集。改为 +150ms 后实测 `ctrl=000001f7`（`VID_MODE_EN`）、`st0=00000008`（`ENGINE_BUSY=1` → STREAMING）、`ah=04b2007a av=092f000b tot=093b050b hsync=00020000 vpos=00030000`（与 1080×2340@60 逐项吻合）、`lanes=00001f00`（5 lane 全 HS）、`gtc=01 pll=01 rdy=2f`、`tout=0`；`R440_PRE` 干净基线 `dln0=00088888` | 控制器/时序/lane/PLL/DPU 已全部证明正常；`dln0=0x88888` 是恒定固定值，不得再当作错误累积；不得再以“控制器没发数据”为根因 |
| R441 | 对齐 vendor 的 `LN_CFG0=PREPARE_DLY(prep_dly)` 后实测 `prep_dly=00`、`R384_LN cfg0=00` ⇒ vendor 写同一表达式同样得 0，**`LN_CFG0` 不是差异点** | lane 配置已与 vendor 逐字节一致（data `00 00 10 0f`、clock `00 00 10 8f`），不得再围绕 lane 寄存器调参 |

### `0x00088888`、timer/BTA、RESX 与 DMA 的最新判读

- 已命名 PHY 错误状态位是 bit0/4/8/12/16；同树 AMD 生成寄存器头给出的五个对应 MASK 位 OR 正好为 `0x00088888`，且实际错误状态位全部为零。该交叉证据不是 Qualcomm SM6150 专属手册确认。
- mainline/vendor 均未发现额外有效 `LP_TIMER_CTRL` 编程，实测 `0xffffffff`；两边 `HS_TIMER_CTRL=0x3fd08` 一致。vendor 的人工 BTA 完成位于 DMA 超时兜底分支，不支持盲目增加 BTA 等待或软件 BTA 触发。
- R410 的 raw GPIO 读取复用既有 `msm_readl_io()` 路径，没有进入危险 TLMM ctl 区；mainline ACTIVE_LOW logical `0/1/0` 与 vendor physical `1/0/1` 已得到运行层交叉验证，不再盲调 reset 顺序。
- R411 否证当前命令缓冲区高于 4GB 导致截断；R412 证明既有 RDBK 清除每次都执行；R413 证明 FIFO bit20/bit16 从 0 变为 1 后四次 RX 仍无捕获；R414 证明额外 1ms 内仍无迟到 BTA/RDBK；R415 证明 trigger 与 vendor 对齐后 RX 仍全零。以上均不证明 panel 收到写命令。
- 文档纠偏：当前 v2.3 实际使用 `msm_dsi_6g_v2_host_ops`，命令缓冲区为 6G GEM/`MSM_BO_WC`/固定 IOVA 路径，不是旧文所述 coherent 分配路径；该纠偏不改变 R411 地址截断结论，也不构成 cache-sync 根因。
- R413 静态复核同时关闭两个表观差异：RDBK 有效地址经 `io_offset=4` 后与 vendor 一致；34 条 shenchao 初始化命令逐条发送，最大含 embedded header 仅 7 bytes，不进入 vendor non-embedded 分支。
- R414 静态复核还关闭了 `wait_ms`、trigger 前后 `wmb()` 和初始化命令/70ms 延时差异。实测 trigger 与 vendor 的表观差异仅为 bit12，但 command DMA 已完成，不能仅凭该位或 WC/UNCACHED 名称差异修改行为。
- R415 静态把命令到达链逐段对齐：命令头 4 字节 mainline 与 vendor **字节级等价**（`[param0, param1, DT, flags]`）；`REG_DSI_DMA_BASE/LEN/TRIG_DMA` 经 `io_offset=4` 后与 vendor `0x48/0x4C/0x90` **完全一致**；`dsi_error()` 已覆盖全部错误/状态寄存器且 `DSI_IRQ_ERROR` 未置位；`dsi_error()` 覆盖范围内不存在未读取的单一错误寄存器。唯一剩余行为差异 bit12 已由 R415 实验否证。
- R416 从原厂 Android 取证纠正面板身份：`g_lcd_id = nt36672a video mode dsi shenchao panel`、`firmware shenchao_2nd`；`sys.panel.display=EBBG` 不可信。原厂启动链为 `dsi_display_prepare` → `dsi_display_enable end` → `panel_initialized=1` → CABC/CE feature。
- R416 静态关闭三条差异：TX EOT append（mainline `dsi_host.c:914-917` 默认开）、force clock lane HS（`dsi_host.c:934-942` 默认开）、LP 命令模式（vendor `on-command-state=dsi_lp_mode`，mainline `flags=0x803`）。
- R416 关键结论：vendor 对所有其它 panel 都声明 `panel-status-check-mode = "reg_read"`，**唯独 shenchao 节点没有**；LP 与 HS 两种模式实测读取均为全零 → 读通道不可用是该模组固有特性，vendor 从不依赖它点亮。
- R417（静态轮）三项否证：
  1. `phandle = <0x277>` 就是 `qcom,mdss_mdp@ae00000`，本身是 `interrupt-controller` + `#interrupt-cells = <0x01>`；mainline `msm_mdss.c:167` 用 `irq_domain_add_linear(..., 32, ...)` + `xlate_onecell`，**vendor 单 cell 格式完全兼容，DT 不需要改**。`failed to get irq, deferring` 只出现 7 次（0.34s–2.468s），2.475520 已 `bound`，`/proc/interrupts` 为 `30: 48 ... msm_mdss 4 Edge dsi_isr` ⇒ **IRQ 已注册且工作，不是缺陷**。
  2. vendor `qcom,mdss-dsi-on-command` 尾部是 `0x29`(delay 0) + `0x11`(delay 0x46=70ms)，与 mainline `set_display_on → exit_sleep_mode → msleep(70)` 完全一致；off 命令 `0x28`(20ms) + `0x10`(120ms) 一致；34 条 init 命令逐条等值（含 `39 ... 03 68 06 04` 对应 `payload_len = 2`）⇒ **不存在“发错命令”根因**。
  3. `R400_VID cfg0=00009230` 解码为 bit15 + bit12（BLLP/EOF BLLP power stop）+ BURST(2) + RGB888(2) + VC0；vendor 同两位由 DT `qcom,mdss-dsi-bllp-eof-power-mode` / `bllp-power-mode` 驱动，shenchao 节点两者都有；`rgb_swap_rgb` ⇒ swap_mode=0 与 `cfg1=0` 一致；`lane_map_0123` 与 `swap=00000000` 一致 ⇒ **VID_CFG0 无差异**。
- R417 新发现（尚未实验）：时间戳 `R376_DSI 10.7617` < `R403_POWER 10.7817` < `R397_PANEL 10.9100`，
  即 **DSI video 引擎在 panel 上电、reset、init 之前就已启动**；vendor 顺序相反（power on/reset → init cmds → video enable），
  且 shenchao DT 声明 `qcom,mdss-dsi-lp11-init`（reset/init 期间 lane 应处于 LP11）。该差异与“panel 对 LP/HS 的 DCS 全无响应、BTA 从不完成”自洽，是当前最强待验证假设。

- R418 实测否证：`R418_REON` 零次出现，且无 `Skipping enable of already enabled panel` ⇒ `drm_panel_enable()` 从未被调用，`panel_funcs.enable` 不是可用注入点。同轮时间线 `R400_VID` 10.761 < `R397_PANEL` 10.912 ⇒ **34 条 init 命令 + 0x29 + 0x11 本就在 video 推流之后发送**，R417 的“顺序假设”不能解释 panel 无响应。
- R418 新收敛：触摸 `[NVT-ts] nvt_r346_func` 持续正常（n=13/14/17/18）只依赖 VDDIO(1.8V)；VSP/VSN(±4.6V) 仅 panel source driver 使用。LCDB 若未真实输出，可同时解释“触摸正常 + 背光正常 + panel 对 LP/HS 全部无响应 ⇒ **LCDB 真实输出是当前最强待验证假设**。
- R403_POWER 读的是 `regulator_get_voltage()` 软件声明值，**不能证明 PMIC 真实输出**；该证据边界此前被低估。

### 历史镜像记录（R441；不是 R468 新产物）

- R441 镜像包含 R395…R441 的诊断与修正；R428（改回 vendor 命令顺序断言）与 R434（DPU 重入）由构建门禁止再现。后续运行与取证轮次以各自串口、`EXPERIMENT_LOG.md` 和本文 §0 为准。
- R441 boot（历史构建）：`C:\Users\wangxi\Documents\Trae-CN\temp_20261108_01\port\out\boot-r441.img`
  - 大小：**7,225,344 B**
  - SHA-256：`5ed4c4e8…`（完整值见 `/mnt/d/trae/ophm/dump/r441_postbuild.txt`）
  - R355/R356/R357 三行 GREEN；Image 门断言含 `R429_SET R431_RAIL R433_VID R435_CMD_INIT R435_PANEL R437_LP11 R437_RESET R438_SWAP R439_ERR R440_PRE R440_LIVE R441_CFG0`
- R441 串口（历史证据）：`d:\trae\ophm\out_r441_serial_c1.txt`（`probe_present=True`，已自动回 Android）
- R439-R441 脚本链：`tools/r439_patch.sh`、`tools/r440_patch.sh`、`tools/r441_patch.sh`，以及各自 `_build.sh` / `_build_run.sh` / `_capture.sh` / `_flash_cycle.ps1` / `_postbuild.sh`；派生入口 `tools/r441_gen.sh`。
- **R468 未构建新内核或 boot 镜像，也没有 R469 补丁**；不得沿用 R441 hash 作为后续新产物身份。
- 纪律：所有 WSL 操作必须先写 `.sh` 再 `wsl -d Ubuntu-22.04 bash /mnt/d/...` 执行；重定向写在脚本内部的 `exec > ... 2>&1`，不得用 PowerShell 重定向。

### 采集窗口（必须记住的工程事实）

- 内核启动串口窗口约为 **10.73s → 11.66s（≈0.93s）**，之后 USB 串口 gadget 退出、`cat` 收到 EOF。
- 因此**任何挂在 `msm_dsi_host_enable()` 之后 ≥1s 的探针都不可见**。R436/R437/R438/R439 之所以可见，是因为它们位于 `dsi_ctrl_enable` 同步路径上（10.7–11.0s）。
- 新增观测点必须落在该窗口内；若必须在更晚时刻采样，应改为较小的 `msecs_to_jiffies`（R440 用 150ms 成功）。

### 历史下一步（R441，已被 R467/R468 交接覆盖）

> 以下条目仅保留当时的推理轨迹，不再作为当前行动顺序；尤其“原厂屏幕是否正常”已由用户确认，当时的 R468 原厂工作态采集也已完成，当前下一步以本节顶部的物理证据门为准。

1. **已彻底关闭的路线（全部有运行证据）**：DCS read / RDBK / BTA 等待 / FIFO watermark / bit12 trigger / 高地址截断 / IRQ / 命令序列与顺序 / VID_CFG0 / `panel_funcs.enable` 注入点 / panel-prepare 顺序 / LCDB 与 VSP/VSN 供电（R431 `ldo_ok=80 ncp_ok=83 bst_ok=11`）/ LP-11 窗口（R436）/ LP-11 内 reset（R437）/ 8 种 lane 映射（R438）/ 控制器使能与时钟（R439）/ 视频模式使能与引擎推流（R440）/ 视频时序寄存器（R440）/ PHY PLL 与 lane 寄存器（R440/R441）。
2. **当前问题定义**：DSI 侧已完整、正确地输出 1080×2340@60 video burst（`ctrl=0x1f7`、`ENGINE_BUSY=1`、`lanes=0x1f00`、时序寄存器逐项吻合、PLL 锁定、无 timeout），而面板零 BTA、`id=0x00`。因此**根因不在 DSI 驱动配置**，只能落在物理层或面板侧。
3. **首要缺口是物理基线**：用户从未确认“这块屏在原厂 Android 下是否正常显示”。这是唯一能区分“驱动差异”与“硬件/FPC”的证据，且只能由用户目视给出。在拿到该答案前，不应再消耗构建轮次去调 DSI 参数。
4. 若原厂显示正常，建议的下一步（按性价比排序）：
   - **同一硬件上的寄存器对照**：用原厂 boot 启动 Android + root，读取运行中的 DSI/PHY 寄存器快照，与我们的 R439/R440 快照逐位 diff；这是唯一能直接暴露“我们与 vendor 在真实运行态差异”的方法。
   - **降低 bitclk 重试**（如 pixel clock 减半）：若低速下开始出现 BTA/图像，则确认是信号完整性（PHY TX 驱动/预加重/共模）问题，而不是配置问题。
   - 检查 `REG_DSI_14nm_PHY_CMN_CTRL_1` 的 ESC 时钟使能路径（R416 已记录 `esc=19200000` 与 vendor 吻合，但“配置值正确”不等价于“ESC 时钟真的输出到 lane”）。
5. 若原厂显示同样不正常：转向硬件（FPC 连接、面板本体、VSP/VSN 实际波形），不再改内核。
6. 保留 R408–R441 全部探针及其证据边界；新补丁必须过双门、Image 新鲜度与 marker 检查后才允许单轮启动。
7. **不得**再用 `/sys/class/backlight` 的 `actual` 当作背光已工作；**不得**把 `ctrl`/`lanes`/`ENGINE_BUSY`/`SETCRTC ret=0` 当作出图证据。只有用户实际看到图像才可宣布显示完成。

---

## H0. 历史状态（R357-R385，仅供查证；当前状态与下一步以 §0 为准）

**当前状态（2026-11-14 R366 / 内核 #221）：触摸与出图硬门均已过——DSI/panel/LCDB/WLED 全链路接通，
R357 #215 双刷均出现 `CRTC_OK_BACKLIGHT_OK`；R356m 回归经 R359、R362 两次实测仍失败（ctrl probe -22）。
R361 的 MDSS runtime PM 假设已被 R362 证伪：MDSS 已是 RPM_ACTIVE 时 DSI 寄存器仍整段读 0。
R363 插桩单刷已排除 GDSC 掉电与 MDSS bulk clocks；根因收缩到 DSI ctrl 自身 DISPCC 时钟/复位。
R364 单刷也已排除 ctrl `bus`/`core` 时钟门控（enable 均成功仍读 0）。
R365 已把 R357 的整棵显示子树（DPU/ctrl graph ports、panel、L13 VDDIO、mainline LCDB/WLED）
装回 R356 生成器，使 DPU 作为 component master 等待 DSI 组件；契约与 image 门全 GREEN。
**单次第一刷已判读通过**：`raw0=20030000`、无 `Invalid version`、无 `-22`，
2.473506 `bound ae94000.qcom,mdss_dsi_ctrl0`（DSI 在 DPU init 前完成 probe），
R356m 兼容性回归关闭。
R366 已修 DSI PLL postdiv 的 zero-divisor WARNING（补 `CLK_DIVIDER_ALLOW_ZERO`），
**单次第一刷已判读通过**：`Zero divisor`=0、全日志 `WARNING:`=0、`raw0=20030000`、
`Invalid version`=0、ctrl `-22`=0、2.473417 DSI 被 DPU 绑定、2.476192 DRM minor 0。
**R371 单次第一刷通过（当前最新）**：DSI PHY `ref` 绑 `xo-board` 后，
`parent=xo_board prate=19200000`、`byte=137442750 pixel=183257000`、
`SETCRTC ret=0`、`R357_BL actual=1023`、`dsi_isr`=41；回归项全清。
DSI 时钟链与中断链已真实工作，**屏幕实际画面待目视确认**。
R367 已修 `shenchao init cmds -22`：panel bridge 在 encoder 链尾，`pre_enable` 逆序遍历
导致 panel 先发 DCS、DSI host 仍 `power_on=false`；现给外部 bridge 置
`pre_enable_prev_first = true`，让 DSI bridge 先 `pre_enable`。契约 3 项 RED→GREEN，
source+image 双门 258 PASS / 0 FAIL。
**当前镜像（boot-r357.img `df82d30e…`，R371 DSI PHY ref 改绑 xo-board）已构建、双门 GREEN，
单次第一刷已通过：**
R369 单次第一刷已定性——`R369_RATE` 请求值被接受但回读 `byte/pixel=0`，
`R369_PARENT byte_p/pixel_p=0` ⇒ 根因在 PHY 输出源而非 DISPCC。
R370 单次第一刷已证实——`locked=1 dec=0x72 pll_ctrl=0x1`（PLL 硬件正常）但
`R370_PREP parent=none prate=0`、`R370_RECALC parent_rate=0 result=0`；早启动
`parent_rate=19200000` 时 `result=2199088000`。⇒ VCO 是 orphan，只差父时钟。
根因：DTS 把 PHY `ref` 指向 `qcom,rpmh-clk-sm6150`，主线 `clk-rpmh.c` 无此 compatible，
provider 永不注册。R371 把 PHY `ref` 改绑 `xo-board`（19.2 MHz fixed-clock，`0x53c`），
只改 DTB 生成器；未改内核 PLL 序列、未改 poll 预算、未加 delay。
**R371 实测结果**：`parent=xo_board prate=19200000 recalc=2199084000`、
`byte=137442750 pixel=183257000 byte_intf=137442750`、`SETCRTC ret=0`、
`R357_BL actual=1023`、**`dsi_isr`=41**（R368 时为 0）、回归项全清
（`raw0=20030000`、`Invalid version`=0、`Zero divisor`=0、`ctrl -22`=0）。
DSI 时钟链与中断链路均已真实工作。**屏幕实际画面是唯一尚未自动化的判据。**

**R373-R378 进展（2026-11-14，DSI 出图取证链）**
- **R373**：`R373_SETCRTC/CHECK/TAIL/ENABLES` + 四组 `R372_*` 全部输出 ⇒
  DPU `crtc→encoder→phys→kickoff` 已完成（`mixers=1 play=1`），kickoff 后
  `dsi_isr` 以 16.67 ms 周期稳定触发。
- **R374**：`R374_ERR ctrl=000001f3 st0=00000008 fifo=dddd1019 tout=00000001
  clk=008047c3 ack=0 ah=04b2007a av=092f000b tot=093b050b`
  ⇒ video 引擎 busy、时序精确匹配 1080x2340、所有时钟 active、PLL 未掉锁；
  仅剩 `HS_TX_TIMEOUT` 与四 lane HS FIFO 清空/溢出/欠载。
- **R375/R376**：PHY `ctrl0=ff ctrl1=0`、lane cfg3 `0f/8f`、`vreg=1d`；
  DSI `lane=0x11000000`（clock lane 强制 HS + PHY 请求）、`lanes=4`、`swap=0`、
  `flags=0x803`（VIDEO+BURST+LPM，无 NON_CONTINUOUS）⇒ 两侧软件配置全部正确。
  `R376_PLL` 零输出 ⇒ `pll_restore_state` 回调未注册（不影响 PLL 配置）。
- **R377/R378**：STANDALONE 下 `CLKBUFLR_EN=0x1`（仅 byte clock buffer）；
  R378 改成 `0x3` 后 `buf=03` 但 `tout/fifo/dsi_isr` 逐项不变 ⇒ **否证**。
- **下一步（R379）**：对比 vendor `dsi_phy_hw_v2_0` 的 sm6150 初始化序列
  （尤其 `CMN_GLBL_TEST_CTRL` bit0 与 PLL 输出使能），并核查 panel reset/VDDIO 是否
  真正释放（contention 可能来自未上电的 panel）。

**R379-R382 进展（2026-11-14，DSI 出图根因逐项收敛）**
- **R379**：回滚 R378（STANDALONE `CLKBUFLR_EN` 回到 `0x1`），并在 `dsi_error()` 用缓存的
  PHY 指针快照运行期寄存器：`clk0=32 clk1=01 glbl=01 c0=ff c1=00 pll=01 ldo=3c buf=01
  ready=2f clkctrl=0000023f pllon=1` ⇒ 出错瞬间 PLL 锁定、分频 n1=2/n2=3 与
  `byte=137442750 pixel=183257000` 完全吻合、四 lane 全部上电
  ⇒ **排除 PHY 配置/掉电/掉锁**。
- **R380**：补写 vendor 的 `DSI_HS_TIMER_CTRL=0x3fd08`（mainline 遗漏）后
  `tout 0x1→0x0`、`status 5→4` ⇒ **HS_TX_TIMEOUT 根因确认并修复**。
- **R381**：补写 `0x1e8=0`（关 timing 双缓冲）+ `0x1e4=1`（flush）后
  `clk 008047c3→009047c3`（DSICLK_ACTIVE 置位）、`fifo dddd1019→dddd1011`
  （MDP FIFO UNDERFLOW 消失）、`R374_ERR` 采样 5→1 次 ⇒ timing 双缓冲确为问题之一。
- **R382**（hold 120s 目视）：数据与 R381 一致，`SETCRTC ret=0`、`R357_BL actual=1023`，
  用户目视**完全黑**；`/proc/interrupts` 中 `dsi_isr` 120 秒仅 37 次（≈0.6 秒）
  ⇒ **video 引擎启动后很早就停摆**。剩余唯一异常：`lanes=00001f0f`，
  clock lane 已离开 STOPSTATE，四条 data lane 恒在 STOPSTATE。
- **下一步（R383）**：逐 lane 回读 PHY `LN_CFG0/1/2/3`，比较 data lane(0-3) 与
  clock lane(4) 的非对称项，定位 data lane 不进 HS 的直接原因。

**R383 判读（2026-11-15，采样地址错位 + 两处推断纠正）**
- `R383_LN`  lane0/1 = `cfg0=02 cfg2=00 cfg3=00`，lane2/3/4 = `cfg0=00 cfg2=10 cfg3=0f`。
  这不是 lane 配置差异：mainline 写的是 **`phy->lane_base`**（DTS `dsi_phy_lane`
  独立 ioremap，`lane_base = base + 0x100`，与 vendor `DSIPHY_DLN0_CFG1=0x104` 吻合），
  而 R383 插桩误用 `phy->base`。lane2/3/4 的读数地址正是真实 DLN0/1/2，
  `cfg2=0x10 cfg3=0x0f` 与 mainline 写入值**逐项一致** ⇒ lane 配置无异常，假设否证。
- **纠正 1**：`dsi_isr` 计数不能当 video 引擎活性判据（video 模式不每帧中断，
  `dsi_error()` 还会临时屏蔽 error 中断），R382 的「引擎 0.6 秒停摆」推断不成立。
- **纠正 2**：panel `vddio/vddpos/vddneg` 均已 enable、`failed to send`=0、
  `R357_BL actual=1023`，panel 供电与 DCS 路径无失败证据。
- **遗留**：所有 DSI 寄存器采样都在 `dsi_error()` 异常路径，缺正常运行路径对照。
- **R384（实测，boot `2c4b9443…`）**：修正 `lane_base` 后，运行期五条 lane 的
  `cfg2/cfg3` 与 mainline 写入逐项一致；`R384_RUN fifo=55551011`，而使能初期
  `R374_ERR fifo=dddd1011`。data lane STOPSTATE 在 burst 帧间隙可能是正常态。
- **R385（cycle 385，boot `1786b770…`）**：首次构建因 `r384_dw` 声明后置失败，
  前置声明后双门 GREEN。时间戳证实 underflow 在 10.891s，早于首次 12.769s 运行期
  样本；其后 8 次 FIFO 全正常、`dsi_pm=mdss_pm=0`。因此不是运行期 runtime suspend
  或 DPU 持续停供帧。**R386 下一实验**：video enable 后打开 DSI 内部棋盘格 TPG，
  绕过 MDP 像素输入；出现图案查 DPU/scanout，仍黑查 DSI→panel。

- **出图链路（R356-R357）**：原厂 violet-q-oss 显示栈已勘察（SDE 5.3.0 / DSI ctrl v2.3 /
  DSI PHY v2.0=14nm / dispcc-sm6150 / pm6150l WLED / panel `nt36672a shenchao 1080x2340`）。
  `dispcc-sm6150`、`mdss_gdsc`、MDSS、DPU、DSI ctrl、DSI PHY、panel、LCDB、WLED 均已 probe。
  R357 #215 双刷：真实 `DRM_IOCTL_MODE_SETCRTC` 先返回 `ret=0 errno=0`，**之后**才
  `R357_BL target=1023 max=4095 ret=0` / `actual=1023 read_ret=0`，最终
  `R357_DRM RESULT=CRTC_OK_BACKLIGHT_OK hold=20s`，随后 sysrq-c 自动回 Android。
  **关键地雷**：原厂 DTB 节点的第二 compatible `"syscon"` 会让 syscon 驱动（postcore_initcall）
  抢绑，导致目标驱动永远不 probe 且无任何日志——必须删掉 `"syscon"`。
- **REFGEN 修复（R357 #215，本轮核心）**：R356 曾手工加入 atoll 参考的
  `refgen-regulator@88e7000`（`qcom,sdm845-refgen-regulator`），导致
  `_regulator_is_enabled()` 首次 `regmap_read(BG_CTRL)` 不返回（#213 hung task）。
  同机 Android dmesg 明确为 `supply refgen not found, using dummy regulator`。
  现改为无 MMIO 的 `regulator-refgen`：`compatible = "regulator-fixed"` +
  `regulator-always-on` + `phandle = <0x53e>`，保持 DSI `refgen-supply = <0x53e>`
  与真实 `regulator_bulk_enable()` 不变。fixed 无 ops，`use=1` 时跳过 `_regulator_is_enabled`，
  两轮串口均无 `refgen_is_enabled_enter` / BG_CTRL 读取。
- **触摸**：原厂 Novatek NT36672A 驱动已 4.14→6.6 移植完成，作为**独立模块** `nvt_nt36xxx.ko`（约 60 KB）
  由 initramfs 的 init 用 `finit_module` 加载，工作区源码在 `driver_src/nvt_touch_f7b/`
- **触摸链路已验证（R347，里程碑）**：I2C → 中断 → 66 字节点包 → input 子系统 → evdev 全通。
  关键在于 **GENI I2C 的 16 字节 RX FIFO 无法做 66 字节整包读**（>16B 会让 SE 永久卡死），
  必须用 `nvt_read_point_packet()` 按 0x00/0x10/0x20/0x30/0x40 **分 5 片、每片 ≤16B** 重组点包
- **中断**：DT 的 `interrupts = <0x59 0x2008>` 是 level-low；驱动强制 `IRQF_TRIGGER_LOW`，
  `gpio_is_valid(irq_gpio)` 时才覆盖 `client->irq`
- **重启问题已根治（R349/R350）**：`reboot()` 卡死**不在 SCM**（`qcom_scm` 三个时钟都是
  `devm_clk_get_optional`，NULL 是安全 no-op）。单变量实验（R349 不加载触摸驱动）证明
  正常 `reboot()` 能成功；根因是 **`nvt_ts_remove` 缺少 `disable_irq` + `cancel_work_sync`**，
  `device_shutdown` 调 remove 时并发 work 仍在访问 `ts`。R350 修复后正常 `reboot()` 直接成功
- **当前裁剪状态**：`NVT_TOUCH_MP/EXT_PROC/PROC/WAKEUP_GESTURE/ESD_PROTECT/BOOT_UPDATE_FIRMWARE` 全部为 0；
  `lct_nvt_tp_info_node_init()` / `init_lct_tp_gesture()` / `init_lct_tp_grip_area()` 仍注释掉
  （flash 读 33 字节 > FIFO 会打死 SE；proc 节点注册不是必需）

**历史事实：本机（量产红米 Note 7 Pro / violet）的 TLMM ctl 寄存器窗口（0x3001000 起）对 APSS 不可访问**——可访问窗口仅 0x0-0x7FF（io/intr 区），0x800+ 读取即总线级硬挂死（`copy_from_kernel_nofault` 无法挽救）。R135 在 `msm_gpio_get_direction()` 处绕过（直接返回 IN），**pinctrl 首次完整 probe 成功**（0.280087s `probe done`）。主线里程碑全部闭环：

| 里程碑 | 证据轮次 | 状态 |
|---|---|---|
| M0 init 进用户态 | M1-V16 HELLO-RAW-SYSCALL | ✅ |
| M1 用户态能力 | fork/exec/pipe/tmpfs 全通过 | ✅ |
| L1 eMMC + 87 分区 | R96 枚举 / R102 pread 全通 | ✅ |
| ext4/vfat/f2fs 挂载 | R104 ext4 / R106 f2fs 只读 / R112 f2fs 读写 | ✅ |
| M2 原生 arm64 用户态 | R110c `uname -m aarch64` | ✅ |
| resident 300s 稳定 | R111 双刷 49987B 完全一致 | ✅ |
| **TLMM 根因闭环 + pinctrl probe** | **R120-R136** | **✅** |
| **内核完整启动到用户态（含 pinctrl）** | **R136** | **✅** |
| **eMMC HS400 Enhanced strobe** | **R141** | **✅** |
| **SMP 8 核全启** | **R144** | **✅** |
| **P1 eMMC 时钟（overclock/switch 异常）** | **R139 双刷归零** | **✅** |
| **USB gadget（内核侧）** | **R180** qusb2 PHY TUNE1=0xc8/CML 时钟/PLL 锁定；DWC3 `state=addressed`、`current_speed=high-speed`；configfs `acm.usb0` 已绑定 | **✅ 内核侧** |
| **USB gadget（主机侧 ACM）** | **R191** `configfs` 空序列号修复（`iSerialNumber` 3→0）；Windows 枚举 `VID_1D6B&PID_0104` + **COM3**，`CM_PROB_NONE` | **✅ 完成** |
| **USB ACM 数据通路** | **R195** 自定义 C init + `cfmakeraw`；`PING` 1:1 回环、**4096B 逐字节一致**；`LOG` 命令可取设备侧日志 | **✅ 数据通路** |
| **可控 ramdisk（C init）** | **R198** 替换不透明二进制 init：configfs 自助配置 + 真实序列号、tty 日志通道、`/data` f2fs 持久化、远程 `REBOOT` | **✅ 完成** |
| **持续传输稳定性** | **R199** 1MB 逐字节完整（0 失败）、30s 连续 928 包 0 丢包 | **✅ 完成** |
| **远程命令通道（EXEC）** | **R205 已否决**：toybox `sh` 在 PID 1 子进程里不退出，父进程 `waitpid` 永久阻塞（D 状态，信号无效）。**放弃 EXEC** | **❌ 不可行** |
| **稳定调试通道（LOG/REBOOT/echo）** | **R206** 无 mount/fork/exec；`LOG` 可重复取日志、`REBOOT` 18s 生效、小包与 4KB 均 1:1；`alarm(240)` 兜底 | **✅ 完成** |
| **GENI I2C 适配下游触摸** | **R325** pinctrl + PINGROUP tile base 修复后 `-110` 消失；R329 确认 66B 整包读会打死 SE | **✅** |
| **触摸驱动模块化加载** | **R345** 补 `return 0`（原缺导致回滚 + UAF）→ `nvts insmod ret=0` | **✅** |
| **触摸出点（evdev）** | **R347** 分块读 40/40 `rd=0`；`p1=0x0a` 随手指变化；`R340 evdev done n=60` | **✅ 里程碑** |
| **`reboot()` 卡死根治** | **R349** 无触摸驱动时 reboot 正常 → **R350** `remove` 补 `disable_irq`+`cancel_work_sync` 后正常重启 | **✅ 完成** |
| **显示时钟控制器（dispcc-sm6150 + mdss_gdsc）** | **R354** `Registered SM6150 display CC clocks`（移除 `syscon` compatible 后才 probe） | **✅ 完成** |
| **MDSS probe（SM6150）** | **R355** `msm-mdss ae00000.qcom,mdss_mdp` probe 成功、无 `-16`（修复 `reg` cell 数） | **✅ 完成** |
| **DPU 初始化 + hardware revision** | **R355i / #189 双刷** `dpu hardware revision:0x50030000`、DRM minor 0；无 Oops/component WARN | **✅ 完成** |
| **DSI ctrl + PHY probe** | **R356m 双刷** `dsi_isr` virq 29、ctrl/phy 双通过（当时 DTB `602d6f08`、内核 13:16） | **✅ 完成（历史基线）** |
| **REFGEN 阻塞根因** | **R357 #213** `refgen_is_enabled_enter` 后 BG_CTRL 读取不返回；Android 对照为 dummy supply | **✅ 定位** |
| **REFGEN fixed 常开替换** | **R357 #215** 双刷 `refgen use=1` 直接 enable，无 MMIO 读取 | **✅ 完成** |
| **DSI + panel + 背光软件门** | `SET_CRTC ret=0` → `R357_BL ret=0` → `CRTC_OK_BACKLIGHT_OK`；不代表实际图像 | **通过（仅软件门）** |
| **R356m 兼容性回归** | R365 起版本读取和 DPU 绑定正常，无 `Invalid version`/ctrl `-22` | **通过，已闭环** |
| **用户实际可见图像** | 至 R409 仍未获得用户目视证据，DCS read 仍全零 | **未通过，当前主目标** |

### 0.1 触摸驱动移植与运行方式（R235-R350）

**构建**：驱动是内核树内的独立模块，源码在 `$K/drivers/input/touchscreen/nvt_touch_f7b/`，
工作区副本 `d:\trae\ophm\driver_src\nvt_touch_f7b\`。构建前先从工作区同步：
```bash
cp /mnt/d/trae/ophm/driver_src/nvt_touch_f7b/*.c /mnt/d/trae/ophm/driver_src/nvt_touch_f7b/*.h "$D/"
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- M="$D" modules
```
产物 `nvt_nt36xxx.ko`（复合模块：`nt36xxx.o nt36xxx_fw_update.o nt36xxx_ext_proc.o
nt36xxx_mp_ctrlram.o lct_tp_info.o lct_tp_work.o lct_tp_gesture.o lct_tp_grip_area.o`）
打进 initramfs，init 用 `finit_module()` 加载。

**4.14→6.6 API 改动**（历史清单，完整）：`proc_ops`、`probe(client)` 单参、`remove` 返回 void、
`class_create(name)` 单参、`of_get_named_gpio(...,0)`、`wakeup_source_register` 指针形式、
`kernel_write`、`fb_notify_work` 移出 `#if CONFIG_FB`、删除 `input_dev->event` 赋值（6.6 无此字段）。

**关键运行参数**：
| 项 | 值 |
|---|---|
| I2C 地址 | `0x01`（固件态）/ `0x62`（bootloader）/ `0xFF` 命令页 |
| 点包长度 | 66 字节（`POINT_DATA_LEN`），MT_PROTOCOL_B |
| 事件缓冲 | `ts->mmap->EVENT_BUF_ADDR`，用 `0xFF hi mid` 设页 |
| 读法 | **必须分块 ≤16B**，见 `nvt_read_point_packet()` |
| IRQ | `IRQF_TRIGGER_LOW`（DT `<0x59 0x2008>` level-low） |
| 点解码 | `p1>>3`=id、`p1&0x07`=action；`x=(p2<<4)\|(p4>>4)`、`y=(p3<<4)\|(p4&0x0F)` |

**踩过的坑：** `scripts/config --disable` 后 `olddefconfig` 会把 `default y` 的符号恢复成 `y`，且 **`include/config/auto.conf` 不会自动同步**——必须 `rm include/config/auto.conf` 再 `make syncconfig`。

### 0.2 下一步

**主线（R360 起）：查清 #215 内核下 DSI ctrl 第三次 probe 读 0 的根因，再谈画面质量。**

| 阶段 | 目标 | 验证判据 | 状态 |
|---|---|---|---|
| R358 | R356 DTB 接入 DISPCC 真实 PHY 时钟源（删除固定 provider `0x49a`/`0x49b`，补 `assigned-clock-parents`） | 12 项契约 RED → GREEN；R357 DTB 字节零差异 | ✅ 静态全绿 |
| R359 | boot-r356.img 单次第一刷回归 | `dsi_isr` virq 29 + ctrl/phy 双通过 | ❌ 仍 `-22`（EXPERIMENT_LOG R359） |
| R360 | 比较 #215 与 13:16 内核在 MDSS/DPU/DSI 三次 probe 上的差异；验证 graph ports 假设 | 静态定位候选根因 | ✅ graph ports 被否定；根因指向 MDSS 电源/带宽时序（EXPERIMENT_LOG R360） |
| R361 | 读版本前持有 MDSS runtime PM（`dsi_get_mdss_pdev` + get/put 配对） | 契约 5 项 RED→GREEN；构建/DTB 门全绿 | ✅ 静态+构建全绿 |
| R362 | boot-r356.img（R361 构建，`963de9be…`）单次第一刷回归 | `mdss_sync>=0` 且 ctrl 读到 `20030000`、probe 成功 | ❌ 假设证伪：2.473s `mdss_sync=1 mdss_status=0` 仍读 `raw0=0`（EXPERIMENT_LOG R362） |
| R363 | 插桩 `msm_mdss_enable/disable` 与 GDSC `enable/disable`，定位 DPU init 中使 DSI 读 0 的电源操作 | 契约 5 项 RED→GREEN；串口时间线定性 | ✅ 已刷：排除 GDSC 掉电与 MDSS bulk clocks；根因收缩到 DSI ctrl 自身时钟/复位（EXPERIMENT_LOG R363） |
| R364 | 读版本前显式使能 ctrl 的 `bus`/`core` 时钟并打印 rate/ret，验证 DISPCC 门控假设 | 契约 5 项 RED→GREEN；串口 `DSI_CLKDBG` + `raw0=20030000` | ❌ 已刷：bus/core enable 均成功仍读 0，门控假设不成立（EXPERIMENT_LOG R364） |
| R365 | 让 R356 显示子树恢复 R357 的 graph ports/component 依赖，使 DPU 等待 ctrl probe | 契约 16 项 RED→GREEN；串口 `raw0=20030000`、probe 无 -22、2.473506 DSI 被 DPU 绑定 | ✅ 单次第一刷通过，R356m 关闭 |
| R366 | `dsi0n1_postdiv_clk`/`dsi0pll` zero-divisor：postdiv 注册补 `CLK_DIVIDER_ALLOW_ZERO` | 3 项契约 RED→GREEN；串口两条 WARNING 消失且出图不回归 | ✅ 单次第一刷通过：WARNING=0、raw0=20030000、DSI 仍先于 DPU probe |
| R367 | `shenchao init cmds -22`：外部 bridge 置 `pre_enable_prev_first`，使 DSI 先于 panel `pre_enable` | 3 项契约 RED→GREEN；双门 258 PASS；串口无 `-22` 且出图不回归 | ✅ 修复生效（`-22`→0，时序反转）；但暴露 `-110` DMA 超时、IRQ30=0 ⇒ **panel init 仍失败** |
| R368 | DSI 命令 DMA 完成中断取证：`xfer_prepare` / `dma_tx` 超时 / `dsi_host_irq` 三处只读插桩 | 6 项契约 RED→GREEN；双门 GREEN；串口 `R368_*` 给出首个断裂点 | ✅ 单次第一刷：`byte=0 pixel=0`、`intr` 有状态位但 `R368_IRQ`=0 ⇒ link 时钟未工作 + 中断未冒泡 |
| R369 | 取证 link clock 树：`dsi_link_clk_set_rate_6g` / `dsi_link_clk_enable_6g` / `xfer_prepare` 父时钟 rate | 4 项契约 RED→GREEN；双门 GREEN（99/268 PASS，0 FAIL） | ✅ 单次第一刷：`req_byte` 被接受但 `byte/pixel=0`，`byte_p/pixel_p=0` ⇒ **PHY PLL 未 lock/VCO 未设频率**（下游全部无时钟） |
| R370 | 取证 DSI PHY VCO：`vco_prepare`/`vco_set_rate`/`vco_recalc` 的 parent 与 PLL 寄存器 | 6 项契约 RED→GREEN；双门 GREEN；Image `324241ee…`、boot `c5a45a27…` | ✅ 单次第一刷：`locked=1 dec=0x72`、`parent=none prate=0` ⇒ PLL 正常但 VCO 无父时钟，根因是 PHY ref 指向无驱动的 `qcom,rpmh-clk-sm6150` |
| R371 | PHY `ref` 改绑 `xo-board`（19.2 MHz fixed-clock），只改 DTB 生成器 | 7 项契约 RED→GREEN；双门 GREEN；Image `14f2180c…`、DTB `a4569b64…`（689,471 B）、boot `df82d30e…` | ✅ 单次第一刷通过：`parent=xo_board prate=19200000 recalc=2199084000`、`byte=137442750 pixel=183257000`、`SETCRTC ret=0`、`dsi_isr`=41；屏幕画面待目视 |
| R370+ | 画面质量：分辨率/刷新/色彩/背光曲线 | panel init 成功 + 无 vblank timeout 后的实际显示效果 | 待定 |

### 0.3 R356m 回归失败（#215 内核，未闭环）

- 现象（R359 复现，与首次 R356m 失败逐项一致）：`DSI_VERDBG raw1f4=03000104 raw0=20030000`
  （0.33-0.49s 多次、2.464s 一次）→ 2.465s `msm-mdss ... deferred probe timeout, ignoring dependency`
  → 2.468s DPU/DRM 初始化 → 2.470s `raw1f4=00000000 raw0=00000000` →
  `dsi_get_config: Invalid version` → ctrl probe `-22`。PHY 侧正常，ctrl 失败。
- 已排除：fixed refgen 不是直接原因；R358 的真实 PHY 时钟源也不是充分原因——
  R359 用修复后 `boot-r356.img`（SHA `141cf3e4…`）单次第一刷，失败序列与修复前完全相同。
- R360 曾把根因指向 MDSS 电源/带宽时序（`msm_mdss_disable()` 关 bulk clocks 并把
  ICC 归零）。该结论**已被 R362/R363 实测推翻**：R362 在 MDSS 已 RPM_ACTIVE 时仍读 0；
  R363 证明 DPU init 窗口内 GDSC 与 MDSS bulk clocks 全程未关闭。
  仍然成立的只有：graph ports 不是直接原因；R357 成功依赖 ctrl 抢在 DPU init 之前 probe。
- R362 实测（R361 镜像 `963de9be…`，内核 #217）：R361 补丁生效，2.473660s
  `DSI_CFGDBG mdss_sync=1 mdss_status=0`（MDSS 已是 RPM_ACTIVE），随后仍
  `DSI_VERDBG raw1f4=00000000 raw0=00000000` → `Invalid version` → `-22`。
  **R360/R361 的“MDSS 电源/带宽时序”假设被证伪**：持有 MDSS runtime PM 不足以恢复寄存器可读性。
  对照 R357 成功轮（`out_r357_serial_c2.txt`）：ctrl 在 2.467013s 第 8 次 probe 读版本成功，
  2.470258s 才 `bound ae94000...dsi_ctrl0`；R356 的第 8 次 probe 被推迟到 2.4726（DPU init 之后）。
  新根因方向：deferred probe 顺序决定 ctrl 是否抢在 DPU init 之前 probe。
- R363 插桩单刷（`83728af6…`，内核 #218）实测：DPU init 窗口（2.466856–2.470323）内
  **无 GDSC disable/enable、无 MDSS disable**；2.472790 读版本时 MDSS ACTIVE、GDSC 使能、
  `R363_MDSS enable clocks=3` 已成功，寄存器仍全 0。因此 GDSC 掉电与 MDSS bulk clocks/ICC
  均被排除，根因收缩到 **DSI ctrl 自身的 DISPCC 时钟（byte/core/bus）或控制器复位状态**。
  注意早期 7 次读成功时 `iface_rate` 也是 0，故不能用 iface 速率判断。
- R364 单刷（`f2e8533…`，内核 #219）：`DSI_CLKDBG bus ret=0 rate=0`、
  `DSI_CLKDBG core ret=0 rate=19200000`，enable 全成功，DPU init 之后仍读 0。
  另外 2.465952 s 那次读成功时 GDSC 恰为 disable，再次证明 GDSC 与可读性无关。
  **排除 DISPCC bus/core 门控**；唯一稳定相关变量仍是 DPU init。
  7.647–7.651 s 有 ~50 组 GDSC enable/disable 高频抖动，登记为线索，未下结论。
- 纪律：已停止，未重试、未重刷；不得把 R359/R362 任一轮算作 R356m 通过。
- 证据：R359 `out_r356_serial_20261114_194104.txt` 75,747 B，SHA256
  `d34a4bf1728c4a5c58aaaf80fbb109ec09a204c2506a3db693b87ef0e0530567`；
  R362 `out_r356_serial_20261114_195733.txt` 76,217 B，SHA256
  `693bf61f15f24caef4ea3f76516c1c2a596d3b5fe86974ae0d06924eee6ed05d`；
  修复前失败原文已归档为 `out_r356_serial_r357regress_c1.txt`（SHA256
  `049501b5b83590e4ffa372e53b8c67b40d8d1fbe48e62ad737b5a319656f3a06`）。
  `r356_capture.sh` 已改为按时间戳输出，不再覆盖历史证据。

**触摸收尾（可选，非阻塞，按需）：**

| 项 | 内容 | 风险 |
|---|---|---|
| A | 恢复 `NVT_TOUCH_EXT_PROC` / `NVT_TOUCH_MP`（`/proc` 调试节点） | 中：flash 读需分块化，否则打死 SE |
| B | 恢复 `WAKEUP_GESTURE`（手势唤醒）/ `NVT_TOUCH_ESD_PROTECT` | 低：需重新验证 suspend/resume |
| C | 恢复 `lct_nvt_tp_info_node_init()`（TP 信息节点） | 中：内部 33B flash 读，需改分块 |
| D | 清理诊断代码：`nvt_r346_func()` 探针、`R342 poll`、`R350 remove` 分段打印 | 低 |
| E | 修 `i2coscope.c` 的 adapter 引用计数泄漏 | 低（仅探测模块） |
| F | `pinctrl-sm6150.c:1617` `late_initcall` → `subsys_initcall` 评估 | 低 |

每轮硬判据：`fastboot boot` 后 90s 内自动回 Android（正常 `reboot()` 或 sysrq-b 兜底），
且触摸 `request irq 26 succeed` / `R346 rd=0` 不回归。

---

## 1. 验收状态矩阵

| 验收项 | 证据 | 出处 | 状态 |
|---|---|---|---|
| init 进用户态 | `M1\| HELLO-RAW-SYSCALL` | M1-V16 | 通过 |
| 用户态能力 | `ls /proc \| wc -l = 86` | M1-V20 | 通过 |
| eMMC 控制器枚举 | `mmcblk0: mmc0:0001 3V6CMB 116 GiB` | R96 | 通过 |
| `/sys/class/block` 出现 `mmcblk0` | 用户态 `L2X-BLOCK` | R97 | 通过 |
| UFS `Controller enable failed` 消除 | 日志零命中 | R99 | 通过 |
| resident + 心跳兜底（300s 双刷一致） | `RESULT=RESIDENT_RUNNING` + 49987B 完全相同 | R111 | 通过 |
| ext4 ×8 只读挂载 + 真实文件枚举 | `L2X-MOUNT done found=8` | R104 | 通过 |
| f2fs userdata 只读挂载 | 根目录 16 项明文 | R106 | 通过 |
| f2fs userdata 读写挂载 + Android 持久 | `marker.txt 73B 完整保留` | R112 | 通过 |
| 原生 arm64 用户态 | `uname -m aarch64` | R110c | 通过 |
| **TLMM 根因定位** | MMIO 级扫描：0x0-0x7FF 可读，0x800+ 硬挂 | R120/R131/R133 | **通过** |
| **rpmh 首次 probe 成功** | `qcom_rpmh PROBE-OK id=2` | R130 | **通过** |
| **pinctrl 完整 probe（含 gpiochip_add）** | `[0.280087] probe done` | R135/R136 | **通过** |
| **mmc0 时钟不超频** | `overclock` 40→0、`unexpected status 0x800900` 10→0 | R139 | **通过** |
| **eMMC HS400 Enhanced strobe** | `mmc0: new HS400 Enhanced strobe MMC card` 双刷一致 | R141 | **通过** |
| **`8804000.sdhci` 噪声消除** | 该节点日志行 0（compatible 阻断） | R143 | **通过** |
| **P0 ctl 写路径兜底** | 4 个写入口全部 no-op / 只写 io；r142b 连续 9452s 无异常 | R142 | **通过** |
| **GENI I2C 可收发** | `nvt_ts_probe` 中 `R347 packet read ret=0` | R347 | **通过** |
| **触摸中断工作** | IRQ 25 计数随触摸增长；`R337 work n=1..10 ret=0` | R347 | **通过** |
| **点包坐标有效** | `p1=0x0a`，`p2/p3/p4` 随手指移动，量级匹配 1080×2340 | R347 | **通过** |
| **evdev 出点** | `D R340 evdev done n=60`（60 个 input_event） | R347 | **通过** |
| **模块加载成功** | `D NVTS insmod ret=0 errno=0` | R345/R347 | **通过** |
| **正常 `reboot()` 自动回 Android** | `R349 try normal reboot` 后无 fallback 标记，`adb devices` 恢复 | R350 | **通过** |
| **dispcc + mdss_gdsc probe** | `Registered SM6150 display CC clocks` | R354 | **通过** |
| **MDSS + DPU 初始化** | `dpu hardware revision:0x50030000`、DRM minor 0 | R355i | **通过** |
| **DSI ctrl + PHY probe** | `dsi_isr` virq 29、ctrl/phy 双通过 | R356m 双刷 | **通过（历史基线）** |
| **REFGEN fixed 常开替换** | 双刷 `refgen use=1 → enable_done ret=0`，无 `refgen_is_enabled_enter` | R357 #215 双刷 | **通过** |
| **真实 SETCRTC 成功** | `R357_DRM SET_CRTC ret=0 errno=0` | R357 #215 双刷 | **通过** |
| **SETCRTC 后才开背光** | `R357_BL target=1023 ret=0`、`actual=1023 read_ret=0` | R357 #215 双刷 | **通过** |
| **SETCRTC/背光软件门 marker** | `R357_DRM RESULT=CRTC_OK_BACKLIGHT_OK`；**不等于实际图像** | R357 起多轮，含 R415 | **通过（仅软件门）** |
| **R356m 兼容性回归** | DSI 正常读版本并由 DPU 绑定，无 `Invalid version`/ctrl `-22` | R365 | **通过** |
| **时钟零分频 WARNING 归零** | `Zero divisor`=0、全日志 `WARNING:`=0 | R366 | **通过** |
| **DSI video timing/data lane HS** | timing 生效、`lanes=00001f00`、DMA/video timeout 消失 | R395 | **通过（仅控制器/PHY 证据）** |
| **panel DCS read 有效响应** | 四次 TX header 正确，但捕获计数/RDBK/返回缓冲全零 | R408-R415 | **未通过** |
| **当前命令 DMA 高地址截断假设** | 首次命令 `dma64=00000000f2b00000`、`dma32=f2b00000`，高 32 位为零且提交值一致 | R411 | **已否证（仅限当前缓冲区）** |
| **v2.3 缺少 RDBK 清除假设** | 四次 `major=3 minor=20030000 before=00000000 after=00000000`，既有清除路径均执行 | R412 | **已否证** |
| **embedded FIFO watermark 缺失假设** | `R413_FIFO before=00000000 after=00110000` 已生效，四次 RX 仍全零 | R413 | **已否证（单独根因）** |
| **DMA 后 1ms 内迟到 BTA/RDBK 假设** | 四次 `R414_BTA bta_us=-1 rx_us=-1`，捕获计数保持零 | R414 | **已否证（仅当前四次 read/1ms 窗口）** |
| **6G TRIG_CTRL bit12 假设** | `R415_TRIG trig=80000004` 与 vendor 一致，四次 RX 仍全零 | R415 | **已否证** |
| **用户实际可见图像** | 用户从未确认看到图像；不能由背光或 CRTC marker 替代 | 至 R415 | **未通过，当前主目标** |
| **RESX raw IO 序列/真实方向** | 既有写值后的 raw=`1/0/1`，与 vendor physical 序列一致；`dir_hw=unknown` | R410 | **部分通过（仅控制器 IO 读回）** |

---

## 2. 环境坐标

| 项 | 值 |
|---|---|
| 设备 | **红米 Note 7 Pro（violet，SM6150，6GB，量产机）**；`adb` 报告 `product:violet model:Redmi_Note_7_Pro device:violet`。注意 `2717:ff08 SM6150-IDP` 只是 bootloader USB 的 iProduct 字符串，DTB `model = IDP` 是高通参考平台标识，**均不代表工程板** |
| 存储 | **eMMC** `7c4000.sdhci`（116 GiB，**HS400 Enhanced strobe**，R141 起；内部 384MHz），**无 UFS 介质** |
| 内核树（WSL） | `/root/ohos50/OpenHarmony-v5.0.3-Release/OpenHarmony/kernel/linux/linux-6.6/` |
| 工作根目录 | `d:\trae\ophm\` |
| 工具目录（Windows） | `d:\trae\ophm\tools\`（.ps1 + .sh 脚本；R3xx 系列：`r3xx_build.sh` / `r3xx_run.sh` / `r346_live.sh`） |
| 实验台账 | `d:\trae\ophm\EXPERIMENT_LOG.md`（唯一实验证据源，已记录至 R468，含 R467/R468） |
| 当前设备状态 | 原厂 Android；R468 最后采样 `1fc7de7c device`、Magisk `su -c` 可用、connector `connected/enabled/DPMS On`；本轮未启动自建内核，无需回滚 |
| usbipd attach | busid 每轮动态发现（插拔后会变化）：`usbipd list` 看 VID:PID，禁止硬编码沿用 |
| 串口 | 我们的 gadget = **`1d6b:0104`** + `/dev/ttyACM0`；`2717:ff08`/`18d1:d00d` 是 Android/fastboot |
| 下次实验前 | `usbipd attach -b <busid>`（Android）→ `adb reboot bootloader` → attach `18d1:d00d` → `fastboot boot` |

### 当前可用镜像

> **当前构建（R416，已启动并自动回 Android）**：`boot-r357.img`（7,225,344 B；SHA-256
> `3d8e472182644c07eda914387c14394967cc0a41028822689ed16bd8f91e5884`）。
> R356/R357 双门 GREEN，fresh host object/Image 含 `R416_HSREAD`、`R415_TRIG`、`R414_BTA`、`R413_FIFO`、`R412_RDBK`、`R411_DMA`、`R410_RESX`、`R409_XFER` 与 `R408_TX`。
> 当前 `out_r357_serial_c1.txt` 属于 R416，独立原文为 `out_r357_serial_r416.txt`；HS 读实测 `r1=0 id=00 r2=0 st=00`，与 LP 读一致，未获得实际图像。
> R416 证明 DCS read 无响应是该模组固有特性，不证明 panel 收到写命令；详见 §0 与 EXPERIMENT_LOG R416。
> 下轮构建前必须重新核对源码/镜像新鲜度，不得沿用本 hash 判断新产物。

| 镜像 | 内核 | DTB | 用途 | 状态 |
|---|---|---|---|---|
| **boot-r357.img（当前 R416）** | live Image 含 R416/R415/R414/R413/R412/R411/R410/R409/R408 标记；HS 读探针、trigger 对齐、BTA/RDBK 时间线、FIFO/RDBK/DMA 地址与 RESX 探针，R409 flags 实验保留 | 当前 R357 DTB；下轮重新核对 | 已启动、采集并回 Android；`R416_HSREAD r1=0 id=00 r2=0 st=00`，与 LP 读一致，无实际图像 | 软件门通过但显示未闭环；SHA `3d8e4721…e5884`，7,225,344 B |
| **boot-r357.img（R370）** | Image `324241ee`（R370：四处 VCO 只读取证） | violet_r357.dtb（`e7c71185…`） | **单次第一刷已执行**：`locked=1 dec=0x72`、`parent=none prate=0` ⇒ PLL 正常但 VCO 无父时钟 | ❌ 未通过（SHA `c5a45a27…`，7,217,152 B） |
| **boot-r357.img（R369）** | Image `65e570cb`（R369：三处 link 时钟取证） | violet_r357.dtb（`e7c71185…`） | **单次第一刷已执行**：`byte/pixel=0` 且父级 `byte_p/pixel_p=0` ⇒ PHY PLL 未工作 | ❌ 未通过（SHA `3326ad6d…`，7,217,152 B） |
| **boot-r357.img（R368）** | Image `c186c643`（R368：三处只读 DMA 取证） | violet_r357.dtb（`e7c71185…`） | **单次第一刷已执行**：`byte/pixel=0`、`R368_IRQ`=0 ⇒ link 时钟未工作 + 中断未冒泡 | ❌ 未通过（SHA `3f7b2fe1…`，7,217,152 B） |
| **boot-r356.img** | 同一 Image #221（R366） | violet_r356.dtb（R365 起 = R357 显示子树：graph ports/panel/LCDB/WLED/1.8V L13） | R366 镜像（SHA `f287c4be…`，7,213,056 B；Image `0e8df309…`） | ✅ 单次第一刷通过：Zero divisor=0、WARNING=0、无回归；R365 版归档 `boot-r356-r365.img` |
| **boot-r355.img** | Image r355i `#189`（DPU catalog + direct-bind + OPP 防护） | violet_r355.dtb（MDSS reg 修正、kgsl 原样） | MDSS/DPU bring-up 基线；触摸不回归 | ✅ R355i 双刷 |
| **boot-r354.img** | Image r354（含 dispcc-sm6150 + R354 probe 打印） | violet_r354.dtb（dispcc 去 syscon + clocks） | **显示时钟基线**（dispcc probe 成功 + 触摸不回归） | ✅ R354 |
| **boot-r350.img** | Image r350（R347 i2c + R350 remove 修复） | violet_r296.dtb | 触摸回退基线（dispcc 未 probe） | ✅ R350 |
| boot-r349.img | Image r349（同 R347） | violet_r296.dtb | 对照：不加载触摸驱动（`-DR328_NO_NVTS`） | ✅ R349 |
| boot-r348.img | Image r348（同 R347） | violet_r296.dtb | sysrq-b workaround 验证 | ✅ R348 |
| boot-r347.img | Image r347（R347 fifo marker） | violet_r296.dtb | 触摸出点里程碑 | ✅ R347 |
| boot-r296.img | Image r296 | violet_r296.dtb（i2c 节点/`__symbols__` 修复） | GENI I2C 首次可收发 | ✅ R296 |
| boot-r350.img 之前 | 见 `EXPERIMENT_LOG.md` R1-R296 | — | 历史镜像（USB/存储/TLMM 各阶段） | 留档 |
| boot-r112-arm64.img | Image_r106（f2fs，无 COMPAT） | violet_emmc_r99.fdt | 原生 arm64 f2fs rw 验证 | ✅ 曾通过 |
| **boot-r136.img** | Image_r136（R135 get_direction 绕过） | violet_r130.dtb（rpmh cmd-db mailbox 三处修复） | **pinctrl probe 成功 + 用户态** | ✅ R136 通过 |
| Image_r136.gz | R135 pinctrl-msm.c 单函数绕过 | — | 历史内核（R139 起被取代）；已从 /tmp 持久化到 out/（md5 bf77d88a…） | ✅ |
| violet_r130.dtb | — | R130 rpmh/cmd-db/mailbox 三处修复 | 上一版 DTB（R138 起被 r137 取代）；md5 d5b8f0ca… | ✅ |
| violet_r137.dtb | — | R130 + P1.5 中断 type 64 处修复 | 上一版 DTB（R141 起被 r141 取代）；md5 024f9d77… | ✅ |
| initramfs_r137.cpio.gz | — | R137 去掉 SELFTEST-PANIC | 历史 ramdisk；md5 b5223559… | ✅ |
| Image_r141.gz / r142 / r143 / r144 | R139 floor ops 内核（`#131`）；R142 起 `#132`（ctl 写路径 no-op）；r143/r144 内核同 `#132` | — | 历史内核 | ✅ R142-R144 |
| violet_r143.dtb | r130 + P1.5 + HS400 ES + `bus-width=8` + `8804000` compatible 阻断 | — | 历史 DTB（缺 USB/I2C） | ✅ R143 |
| boot-r143.img | Image_r143.gz + violet_r143.dtb + initramfs_r137 | — | 上一版（HS400 ES + 8804000 屏蔽，**单核**） | ✅ 回退可用 |
| **boot-r144.img** | Image_r144.gz（`#132`）+ violet_r143.dtb + initramfs_r137，cmdline **无 `maxcpus=1`** | — | 历史可刷镜像（7,778,304 B，8 核 SMP） | ✅ 双刷通过 |
| boot-r141.img | Image_r141.gz + violet_r141.dtb + initramfs_r137 | — | 上一版（HS400 ES 首版） | ✅ 回退可用 |
| boot-r137.img | Image_r136.gz + r137 DTB + r137 ramdisk | — | 上一版（含 overclock 缺陷） | ✅ 回退可用 |
| boot-r145.img | Image_r144.gz + violet_r145.dtb（完整 `qcom,dwc3` + femtophy） | — | USB bring-up 首版 | ❌ 挂死（无用户态） |
| boot-r146a.img | Image_r144.gz + violet_r146a.dtb（仅 PHY 换 femtophy） | — | USB 二分 | ❌ 挂死（PHY probe） |
| boot-r146b.img | Image_r144.gz + violet_r146b.dtb（PHY 时钟全 XO） | — | USB 二分 | ❌ 挂死（非 halt-poll） |
| violet_r145.dtb / r146a / r146b | — | — | USB 实验 DTB | 仅留档，勿再刷 |
| initramfs_r145d.cpio.gz | — | klogctl → f2fs userdata 取证 ramdisk | USB 实验专用 | ✅ 通道可用（用于判定内核是否进用户态） |
| **boot-r147.img** | Image_r144.gz + violet_r147.dtb（PHY ahb=gcc16） | — | USB 二分 | ❌ 挂死 |
| **boot-r148.img** | Image_r144.gz + **violet_r143.dtb** + r145d ramdisk | — | **取证通道对照** | ✅ 常驻，late dump 27,867 B 落盘 |
| **boot-r149a.img** | Image_r144.gz + violet_r149a.dtb（PHY 仅 4 个属性） | — | USB 最小节点二分 | ❌ 挂死（节点改名致 `__symbols__` 悬空） |
| violet_r149a.dtb | femto PHY：compatible+reg+#phy-cells+phandle | md5 89b6a511… | 最小节点 | 留档 |
| **boot-r151d.img** | Image_r144.gz + violet_r151d.dtb（保留节点名 `qusb@88e2000`，只换 compatible） | — | USB 根因确认 | ✅ 常驻（USB 全消失） |
| violet_r151d.dtb | femto PHY，clocks=`0x37/0x30 0x10/0x30 0x97`，无 supply | md5 906993b3… | 留档 | 会 `-EPROBE_DEFER` |
| **boot-r153.img** | Image_r144.gz + **violet_r153.dtb**（ref→xo-board + 三个 supply + por reset） | — | 历史 USB 实验镜像 | ✅ 常驻 |
| violet_r153.dtb | femto PHY 全资源：`clocks=<0x53c 0x30 0x10 0x30 0x97>`、三 supply、`resets=<0x30 0 0x30 1>` | md5 db632d05… | 历史 DTB | ✅ 静态校验通过 |
| **boot-r191.img** | 干净内核（无 R18xDBG）+ configfs `iSerialNumber` 修复 + SM6150 qusb2 | violet_r178.dtb | **USB gadget 最终镜像**（7,970,816 B） | ✅ R191（Windows COM3） |
| **boot-r180.img** | 干净内核（无 R*DBG 插桩）+ SM6150 qusb2（TUNE1=0xc8, CML 时钟） | violet_r178.dtb | USB 内核侧基线（缺 iSerial 修复） | ✅ R180（内核侧） |
| violet_r178.dtb | ssusb `qcom,select-utmi-as-pipe-clk`；qusb `compatible=qcom,sm6150-qusb2-phy`，clocks=cfg_ahb+ref，三 supply | — | 历史 DTB（r296 为其超集） | ✅ R178-R180 |
| initramfs_r167.cpio.gz | — | configfs ACM gadget 脚本（绝对路径 symlink） | 历史 ramdisk | ✅ R167-R180 |

---

## 3. TLMM 根因链（R120-R136 闭环）

### 根因（已证实）

**本机（量产红米 Note 7 Pro / violet）上 TLMM ctl 寄存器窗口（0x3001000 起）对 APSS 不可访问**：

| 地址区间 | 行为 | 证据 |
|---|---|---|
| `0x0-0x7FF` | **可读**（`0x0=0x1`, `0x4=0`, `0x10=0x10f`） | R131/R133 容错扫描 |
| `0x800+`（含整个 ctl 区） | **总线级硬挂死**（`copy_from_kernel_nofault` 无法挽救） | R131/R133 |

对照 `pinctrl-sm6150.c` 宏定义：
```c
.ctl_reg = REG_SIZE * (id + 1);   /* pin0 = 0x1000 */
.io_reg  = 0x4 + REG_SIZE * id;   /* pin0 = 0x4    */
```
**ctl 区与 io/intr 区是两个独立窗口**。io/intr 在 0x0-0x7FF 内可读，ctl 在 0x1000 起完全不可访问。

### 已排除的假设

| 假设 | 排除方式 | 证据轮次 |
|---|---|---|
| rpmh 未 probe → CX 域无 vote → TLMM 掉电 | 修 DT 让 rpmh probe 成功后，读 0x1000 **仍然挂死** | R130 |
| 访问太早（initcall 顺序） | 前移到 `cmd_db_device_init`（0.0746s）、后移到 pinctrl probe（0.28s），0x1000 始终挂死 | R127/R128/R132 |
| 时钟门控 | Android `clk_summary` 中无 `gcc_tlmm_clk`，且 APCS_GLB `0x17c000f0` 已配好 | R133/R134 |
| DT 映射长度/地址错误 | `devm_platform_get_and_ioremap_resource` 成功，且 0x0-0x7FF 可读 | R120/R134 |

### Android 旁证（R134）

- Android 侧 `cat /sys/kernel/debug/gpio`（读 ctl）同样导致设备掉线/重启
- Android 从不主动读 ctl，所有 pin 配置由 bootloader 完成
- 设备是 **量产红米 Note 7 Pro（violet）**，TLMM ctl 限制已在该机实测复现（其他 SM6150 机型是否同样未验证）

### 绕过方案（R135 读路径 + R142 写路径，当前生效）

**内核改动**：`drivers/pinctrl/qcom/pinctrl-msm.c`

| 函数 | 改法 | 轮次 |
|---|---|---|
| `msm_gpio_get_direction` | 直接返回 `GPIO_LINE_DIRECTION_IN` | R135 |
| `msm_pinmux_set_mux` | 开头 `return 0` | R142 |
| `msm_config_group_set` | 开头 `return 0` | R142 |
| `msm_gpio_direction_input` | 开头 `return 0` | R142 |
| `msm_gpio_direction_output` | 保留 io 写（电平），跳过 ctl 的 `oe_bit` 写 | R142 |

```c
static int msm_gpio_get_direction(struct gpio_chip *chip, unsigned int offset)
{
    /* R135: TLMM ctl window (0x1000+) on this violet unit does not respond; read hard-hangs */
    return GPIO_LINE_DIRECTION_IN;
}
```

**为什么不影响功能**：bootloader 已完成全部 pin mux/方向配置，内核侧的这 4 个写入口在本项目里没有真实消费者
（3 个 `gpio-regulator` 一直 `deferred probe pending`）。代价是：将来若有驱动真的改 pin，会静默无效而不是挂死。

### 绕过效果（R135 带插桩实测；R136 为同源清理构建，已无这些打印）

> **R137 修正**：下列四行来自 **R135** 日志（前缀 `R85P`）。R136 构建删除了全部诊断插桩，
> 因此源码与 R136 日志中都不存在 `probe done` / `gpiochip_add ret=` 等字符串。
> 复核 R136 请用 `tools/r137_handoff_verify.sh`，判据见 §7 步骤 5。


```
[0.279780] pinctrl_register err=0
[0.280071] gpiochip_add ret=0
[0.280087] msm_gpio_init ret=0
[0.280092] probe done
[0.9xx]    F2FS-fs (mmcblk0p87): Mounted with checkpoint version = 433fa734
[2.51]      df-userdata /dev/mmcblk0p87 114010056 ... /mnt/userdata
```

### 写路径覆盖情况（R142 已兜底）

| 路径 | 状态 |
|---|---|
| `msm_pinmux_set_mux` / `msm_config_group_set` / `direction_input` / `direction_output` | **已 no-op**（R142，双刷 + 连续 9452s 无异常） |
| `msm_readl_ctl` / `msm_writel_ctl` 的其他调用者 | 仅上述 4 个函数（全量 grep 确认） |
| io / intr 窗口（0x0-0x7FF） | 可正常读写，`msm_gpio_set` 未改动 |

---

## 4. DTB 关键改动

### 当前在用 DTB：`violet_r357.dtb`

> R357 在 r355 基础上叠加 panel/of_graph、真实 DSI PLL parents、LCDB/WLED、
> shenchao NT36672A，并把 REFGEN 改为 fixed 常开 dummy。
> **USB、I2C、dispcc、MDSS、DPU、DSI、panel 都在这一份里**。
> 生成入口为 `tools/r357_make_dtb.sh`（内部先调 `r356_make_dtb.sh`），
> **不要只手改生成的 DTS**，否则下次重建即被覆盖。
> SHA-256：`1fb765b8436faaa1f52a029da45606da43fbbe7f5819fb1d08cc1d4ffb8b36e6`（689,475 B）。

| 节点 | 改动 | 原因 |
|---|---|---|
| `/soc/regulator-refgen` | `compatible = "regulator-fixed"`、`regulator-always-on`、`phandle = <0x53e>`，**无 `reg`** | R357 #215：本机 Android 为 dummy supply；旧 `refgen-regulator@88e7000` 读 BG_CTRL 会 hang（#213） |
| DSI ctrl `refgen-supply` | 保持 `<0x53e>` | 保持 mainline regulator lookup 与真实 `regulator_bulk_enable()` |
| DPU↔DSI↔panel `of_graph` | 四个 endpoint `0xf10`/`0xf11`/`0xf12`/`0xf13` | R357：component 链不再为空，移除 direct_bind |
| dispcc `clocks` | `<0x53c 0x4bb 0x00 0x4bb 0x01 0x30 0x1e>` | R357：字节/像素时钟用真实 DSI PHY，删除固定 provider |
| dispcc `assigned-clock-parents` | `<0x4bb 0x00 0x4bb 0x01>` | 同上 |
| panel | `vddio-supply = <0xf02>`、`vddpos-supply = <0x2a6>`（LCDB LDO）、`vddneg-supply = <0x2a7>`（LCDB NCP）、`reset-gpios = <0xfc 0x5b 0x01>`、`backlight = <0x2b3>` | R357 shenchao NT36672A 1080×2340，183257 kHz |
| PM6150 L13 | `regulator-max-microvolt = <0x1b7740>` | panel I/O 1.8V |
| PM6150L WLED | `qcom,enabled-strings = <0x00 0x01>`、`default-brightness = <0>` | 双串背光，默认不亮 |
| LCDB | `qcom,lcdb-ldo` / `qcom,lcdb-ncp` | 面板正负压 |

**r355 起的既有改动**（R357 继承）：

| 节点 | 改动 | 原因 |
|---|---|---|
| `/soc/ae00000`（MDSS） | `compatible = "qcom,sm6150-mdss"`，`reg = <0xae00000 0x1000>`（1/1 cells） | R355：写成 4 cells 会 `-16` |
| `/soc/ae00000/display-controller@ae01000` | `compatible = "qcom,sm6150-dpu"`，保留 64-bit `reg` | R355：MDSS 子节点是 2/2 cells |
| `/soc/af00000`（dispcc） | 删除第二个 `"syscon"` compatible，保留 dispcc 绑定 | R354：否则 syscon 抢绑且无日志 |

**r296 起的既有改动**：

| 节点 | 改动 | 原因 |
|---|---|---|
| `/soc/i2c@884000`（及 wrapper） | i2c 节点就位 + `/__symbols__` 指向正确路径 | R296：符号表悬空会硬挂；节点名不能改 |
| `qusb@88e2000` | `compatible = "qcom,sm6150-qusb2-phy"`，clocks=cfg_ahb(gcc 0x10)+ref，三 supply，TUNE1=0xc8 | R178-R180：CML 时钟 + 高速 chirp 幅度 |
| `ssusb@a600000` | `qcom,dwc3`、`reg=<0xa6f8800 0x400>`、`qcom,select-utmi-as-pipe-clk` | USB gadget 枚举（R169-R191） |
| 触摸节点 | `novatek,reset-gpio` / `novatek,irq-gpio`，`interrupts = <0x59 0x2008>`（level-low） | 驱动只解析这两个 GPIO 属性 |

**r143 起的既有改动**：

| 节点 | 改动 | 原因 |
|---|---|---|
| `/soc/sdhci@7c4000` | 补 `bus-width = <8>`、`mmc-hs400-1_8v`、`mmc-hs400-enhanced-strobe` | HS400 ES（R141）；`bus-width` 是 `mmc_validate_host_caps()` 判 8-bit 的唯一依据 |
| `/soc/sdhci@8804000` | `compatible` → `"qcom,sdhci-msm-disabled"`（`status="disabled"` 保留） | 该实例无卡且 DT 无 clocks；**status 会被 bootloader overlay 覆盖，只有 compatible 有效**（R143） |

**r130 起的既有改动**：

| 节点 | 改动 | 原因 |
|---|---|---|
| 根 `interrupt-parent` | → `0x19`（GIC） | 原指向 `qcom,pdc-sm6150`，6.6 无匹配 → 全设备永久 defer（R83） |
| `/soc/timer` | `interrupt-parent = <0x19>` | 原继承 PDC，导致 `arch_timer` -EINVAL、无 tick（R8/R9） |
| `/soc/qcom,cmd-db@c3f000c` | `compatible = "qcom,cmd-db"`（不带 reg），**移到 apps_rsc 之前** | 保证 `cmd_db_ready()` 成立；带 reg 会导致重复注册（R130） |
| `/soc/mailbox@18220000` | compatible `qcom,tcs-drv` → `qcom,rpmh-rsc`，补 3 段 reg + reg-names + 3 个 interrupts（SPI 3/4/5，type 4）+ `qcom,tcs-offset = <0xd00>` | mainline 6.6 正确绑定；R130 首次让 rpmh probe 成功 |
| reserved-memory cmd-db | `0x85f20000 + no-map` | cmd-db 映射在 reserved-memory 而非 DT 节点内（R124 修复） |

### 历史 DTB 改动（`violet_emmc_r99.fdt`，仍可用于回退）

| 节点 | 改动 | 原因 |
|---|---|---|
| `/soc/sdhci@7c4000` | 删 `vdd-supply/vdd-io-supply/pinctrl-0/pinctrl-1/sdhc-msm-crypto` | 逐项排除 supplier 依赖 |
| `/soc/ufshc@1d84000` | `compatible` 改为 `qcom,ufshc-disabled` | bootloader overlay 覆盖 status，只能在 compatible 上阻断（R99） |
| `/soc/ufsphy@1d87000` | `status=disabled` | 配合 ufshc 禁用 |

---

## 5. 遗留问题（P0 已兜底；P1/P1.5/P2 已闭环；P5/P6 按需）

### P4：USB 子系统 —— **R180 bring-up 完成**（高速枚举 + ACM 绑定成功）

- **现象（已解决）**：r145/r146a/r146b/r147/r149a 把 `qusb@88e2000` 换成 mainline
  `qcom,usb-hs-28nm-femtophy` 后内核硬挂死（无用户态，主机侧回落 `18d1:d00d` fastboot）
- **真根因（R151c/R151d 已证实）**：这些轮次**都把节点名改成了 `phy@88e2000`**，
  而 DTB 的 `/__symbols__` 里仍是 `qusb_phy0 = "/soc/qusb@88e2000"`，形成悬空路径。
  **保留节点名**、只改 compatible 后，r151d 内核常驻（70s 无 USB 消失 = 未回落 fastboot）
- **已作废的旧结论**：R149a 的「TCSR clamp」推断错误，**不需要**修改内核去写 `0x1fcb250`。
  时钟 id、resets、regulator 也均与挂死无关（r149a 全删照样挂，但那是悬空路径导致的）
- **当前状态（R152/R153）**：r151d 的 dmesg 出现
  `platform 88e2000.qusb: deferred probe pending`——驱动已匹配但 probe 返回 `-EPROBE_DEFER`，永久 defer。
  原因有两个：
  1. `clocks[0]` 指向 `phandle 0x37` = `qcom,rpmhclk`，其 compatible 是
     `"qcom,rpmh-clk-sm6150"`，mainline `clk-rpmh.c` 不接受 → **rpmhcc 从未注册** → `bi_tcxo` 不存在
     （旁证：`clk: gcc_sm6150_probe: L1T bi_tcxo fallback 19.2MHz registered`）
  2. femtophy 驱动要求 `vdd`/`vdda1p8`/`vdda3p3` 三个 supply，r151d 一个都没写
- **R153 修复**：`clocks[0]` 改指 `xo-board`（`0x53c`，fixed-clock 19.2MHz）、补齐三个 supply
  （`0xd5`/`0x11b`/`0x61`，均为 RPMH PMIC regulator）、`por` reset 改 `0x01`（`GCC_QUSB2PHY_SEC_BCR`）、
  `reg` 改 `0x200`。刷入后**内核常驻**（40s 无 18d1/2717）
- **R154 实测：defer 仍在，根因是 regulator 子系统整体未启用**：mainline `qcom-rpmh-regulator.c`
  只接受 `qcom,pm6150-rpmh-regulators` 这类顶层 PMIC 容器且强制要求 `qcom,pmic-id`；
  原厂 DTB 是下游写法 `qcom,rpmh-vrm-regulator`，全树 `qcom,pmic-id` 计数 **0** →
  驱动从未绑定 → 所有 `regulator-pm6150-lXX` provider 不存在 → `regulator_get()` 永久 `-EPROBE_DEFER`
- **R154 修复**：给 PHY 新增 3 个根级 `regulator-fixed`（always-on 占位），supply 改 label 引用。
  **实测 dump 27,919 B：`88e2000.qusb: deferred probe pending` 消失 → PHY 侧闭环**
  （femtophy 走完 clk/reset/regulator/phy_create；此时尚未访问任何 PHY 寄存器）
- **R155（当前）**：`ssusb@a600000` 父节点改 mainline 形式——`compatible = "qcom,dwc3"`、
  `reg = <0xa6f8800 0x400>`（**mainline 把父 `reg[0]` 当 QSCRATCH**，原厂填的是 core 区）、
  删除 `iommus`/`interrupts`/`extcon`/`dpdm-supply` 等下游属性。
  **子节点 `usb-phy = <0x117 0x11e>` 刻意保留**：femtophy 是 generic phy，legacy usb_phy 查找
  会返回 `-EPROBE_DEFER`，使 dwc3 core 不碰 `0xa600000` 寄存器区，构成本轮安全边界。
  刷入后**内核常驻**
- **下一步判据**：抓 dump 看 dwc3-qcom 是否 probe、失败在哪
  - 若出现 `a600000.dwc3: deferred probe pending` → 符合预期，下一轮把子节点改成
    `phys = <&qusb_phy0>` + `phy-names = "usb2-phy"`，让 dwc3 core 真正初始化（首次访问 PHY/DWC3 寄存器，风险最高）
  - 若出现 `failed to get resets/clocks` → 按错误码修父节点属性
- **取证通道**（保留复用）：`klogctl(SYSLOG_ACTION_READ_ALL)` → f2fs `/dev/mmcblk0p87`
  → `/data/r145_dmesg.txt`（注意 early dump 必然 `errno=2` 失败，只有 30s late dump 有效）
- **附带教训**：
  - 常驻不崩溃的内核**不会**写 pstore（`/sys/fs/pstore/` 只有上次 Android 残留）
  - **DTB 实验只改属性、绝不改节点名**——改名会让 `__symbols__` 全部悬空
  - PowerShell 脚本必须纯 ASCII（中文注释会让 PS5 按 ANSI 解析并吞行）
  - `usb_nop_phy` 仍报 `dummy supplies not allowed for exclusive requests`，与本链路无关

- **R168-R180 bring-up 完成**：
  - R169：ssusb 加 `qcom,select-utmi-as-pipe-clk`，修复 `SETTRANSFERRESOURCE` 超时，EP0 使能成功
  - R176：PHY 从 femtophy 改用 `qcom,msm8996-qusb2-phy`（寄存器布局匹配 SM6150），但 PLL 锁失败（msm8996 用 single-ended 时钟，SM6150 用 CML）
  - R177：改 `qcom,sdm660-qusb2-phy`（CML/differential 时钟），PLL 锁定，CONNECT_DONE 出现
  - R178：添加 SM6150 专用 `qcom,sm6150-qusb2-phy` 配置，TUNE1=0xc8（匹配原始固件 HSTX_TRIM，修正高速 chirp 信号幅度）
  - R179-R180：清理全部 R*DBG 插桩（保留 R163LEGACY 和 SWALLOW_DEFER 两处功能性修改）
  - **最终状态（内核侧已证实）**：gadget `current_speed=high-speed`，`state=addressed`，`functions/acm.usb0` 已 symlink 到 `configs/c.1`，`UDC=a600000.dwc3`
  - **⚠️ R181 认知修正**：主机侧看到的 `2717:ff08` **不是**我们的 gadget——`lsusb -v` 实测为
    单接口 `0xff/0x42/0x01`（Android ADB 接口）。我们的 gadget 默认 ID 是 `1d6b:0104`。
    旧脚本只 grep `18d1|2717` 且从不检查 `/dev/ttyACM*`，把 30s 后重启回 Android 误判为"枚举成功"
  - **R182–R190 真根因**：`configfs` 固定分配 4 个字符串槽位并**无条件**把
    `iSerialNumber` 设为槽位 3，而 ramdisk 的 `init` 只写了 manufacturer/product、没写
    `serialnumber` → 设备描述符声明「有序列号」却返回 `02 03`（空串）→ 主机读完即放弃
    → 4 轮枚举（每轮 DEVICE→SET_ADDRESS→DEVICE→CONFIG→BOS→STRING(3)）后报
    「未识别的 USB 设备」，DWC3 停在 `addressed`
  - **R189 修复**（`drivers/usb/gadget/configfs.c`）：空串时保持 `iSerialNumber = 0`。
    修复后枚举序列完整走到 `SET_CONFIGURATION`，并继续读 manufacturer / MS OS 描述符
  - **R191 最终验证（干净内核）**：Windows 枚举 `USB\VID_1D6B&PID_0104` +
    `USB 串行设备 (COM3)`，`CM_PROB_NONE`；无任何 R18xDBG 插桩
  - **最终镜像**：`boot-r191.img`（7,970,816 B）+ `violet_r178.dtb` + `initramfs_r167.cpio.gz`

### P0：TLMM ctl 区写路径（**R142 已兜底**）

- **现状**：读（R135）+ 写（R142）全部入口已 no-op，ctl 区在内核路径上不再被访问
- **验证**：R142 双刷无新增 WARN；r142b 连续运行 9452s（2.6h）无异常
- **代价**：若将来有驱动真正改 pin（网络/串口/USB），配置会静默失效——届时需要回到"解锁 ctl 窗口"这个高风险课题
- **残留风险**：仅剩"新代码直接调 `msm_readl_ctl/msm_writel_ctl`"这一种情况，靠 code review 拦住

### P1：mmc0 SDHCI 时钟问题（**R139 已闭环**）

```
mmc0: Card appears overclocked; req 52000000 Hz, actual 100000000 Hz   (R139 起 0 次)
mmc0: unexpected status 0x800900 after switch                          (R139 起 0 次)
```

- **根因**：`drivers/clk/qcom/gcc-sm6150.c` 的 `gcc_sdcc1_apps_clk_src` 用了 `clk_rcg2_ops`
  （determine_rate = CEIL，向上取整），而 gcc-sdm660 的同名时钟用 `clk_rcg2_floor_ops`
  → 52M 被抬到 100M、200M 被抬到 384M
- **修复**：该结构体 `.ops` 一行改为 `&clk_rcg2_floor_ops`（备份 `gcc-sm6150.c.bak_l1u_r139`）
- **实测**：双刷 overclock 40→0、switch 异常 10→0；挂载/写入里程碑无回退
- 附带（不计入 P1）：
  - `F2FS ... Failed to enable quota tracking err=-3` 为 R137 起既有的 userdata 无 quota inode，不影响读写
  - `8804000.sdhci` 的 `iface clk err=-2` → **R143 已消除**（compatible 阻断，该节点日志行 0）
  - 仍以 HS200 识别（freq_tbl 最高 384MHz，HS400 需内部 400MHz），属表档位限制
    → **R141 已解决**：DT 补 `mmc-hs400-1_8v` + `mmc-hs400-enhanced-strobe` + `bus-width=8` 后
      双刷均为 `new HS400 Enhanced strobe MMC card`（HS400 内部时钟 384MHz 即可，不需要 400MHz）

### P1.5：整份 DTB 中断类型为 `IRQ_TYPE_NONE` → WARN 风暴（**R138 已闭环**）

- 处理：`tools/r137_fix_irq.py` 批量把 GIC 三格 `interrupts` 第三格改 `4`（64 节点），跳过 SPMI 4-cell 子树
- 结果：双刷 `gic_irq_domain_translate` WARN 由 ~10 → **0**；日志 68KB → 28KB
- 残留：`/soc/qcom,spmi@c440000/**` 的 PMIC 子节点缺 `interrupt-parent`，其 4-cell 中断仍会被解析到 GIC（本内核不 probe 这些节点，无实际影响，未修）

### P2：initramfs 自测 panic（每次 boot 30s 触发）

- 位置：`/root/m0_irfs/initramfs.cpio.gz` 内嵌的 C 代码
- 逻辑：`L2X-R112-SELFTEST-PANIC after 30s` → sysrq c
- 性质：早期调试"内核是否能活到 30s"时用的，现在已不需要
- 处理方向：从 initramfs C 代码里移除该逻辑，重打包
- **注意**：R112-R136 镜像都带这个逻辑，刷入后 30s 会自动 crash（非故障，是故意触发取证）
- **R138 已闭环**：源码在 `/root/r112/init.c`（非 `/root/m0_irfs`），新 ramdisk 打印
  `L2X-R137-RESIDENT-30S no-panic` 后常驻；双刷实测 it=70/213s 仍在跑
- **副作用（必须知道）**：失去"30s 崩溃→watchdog→回 Android"的自动取日志回路
- **已被取代**：R163 起 ramdisk 30s dump 后 `reboot()`；R348 起再加 sysrq-b 兜底；
  **R350 起正常 `reboot()` 已可靠工作**，不再需要人工长按电源键

### P3：initcall 级别回退

- `pinctrl-sm6150.c:1617` 仍是 `late_initcall(sm6150_pinctrl_init)`（为早期诊断特意改晚）
- 可评估改回 `subsys_initcall`，让 pinctrl 更早注册
- 当前无阻塞（0.28s probe 对后续设备已足够早）

### P5：触摸驱动裁剪项（**当前有意为之**）

`NVT_TOUCH_MP / NVT_TOUCH_EXT_PROC / NVT_TOUCH_PROC / WAKEUP_GESTURE / NVT_TOUCH_ESD_PROTECT /
BOOT_UPDATE_FIRMWARE` = 0；`lct_nvt_tp_info_node_init()` / `init_lct_tp_gesture()` /
`init_lct_tp_grip_area()` 注释掉。
- 原因：`lct_tp_info` 内部 33 字节 flash 读 > 16B FIFO，会打死 GENI SE；其余为降风险裁剪
- 恢复需先把所有 >16B 的 I2C 读改成分块（参考 `nvt_read_point_packet()`）
- 恢复顺序建议：EXT_PROC/MP → TP info → GESTURE/ESD

### P6：扫描/调试残留（不影响功能）

- `nvt_r346_func()` 探针（每 500ms 打印 40 次）、`nvt_r342_poll_func`、`R350 remove *` 分段 printk
- `i2coscope.c` adapter 引用计数泄漏（探测模块，`rmmod` 时可能警告）
- 这些只在调试镜像上跑，正式基线可删除

---

## 6. 地雷清单（踩过，勿重踩）

### TLMM / 硬件交互

1. **禁止在 probe 中新增任何外部 `ioremap/readl`**（R89/R90 硬挂死且 watchdog 不复位）
2. **`copy_from_kernel_nofault` 无法挽救总线级 hang**（R131 证实：异常处理根本触发不了，CPU 卡死在总线访问上）
3. Android 的 `cat /sys/kernel/debug/gpio` 同样导致设备掉线/重启（R134 旁证，别在 Android 侧试 TLMM）
4. 探测 TLMM 必须用**容错扫描**（`copy_from_kernel_nofault` 逐地址单字节读），不能直接 `readl`

### boot.img 打包（R115/R118 踩过）

5. **boot.img kernel 段必须 `gzip(Image) || raw DTB`**——先拼接再整体 gzip 会让 ABL 搜不到 `d00dfeed` magic，内核根本不执行
6. 验证方法：`tail -c <fdt_size> kernel_seg | xxd -l 8` 必须看到 `d00d feed`

### ramoops / pstore

7. **ramoops 设备在 `arch_initcall_sync`（约 0.086s）创建**；更早挂死则无日志可写（R127/R128）
8. 早期诊断改用**纯 `pr_emerg` + sysrq panic**（R129 方案），别在 ramoops 创建前挂硬件
9. pstore 只能 `su -c "cat ... > /data/local/tmp/x.bin"` 再 `adb pull`
10. 长按电源键强制断电会丢失 DDR 内容 → `/sys/fs/pstore/` 为空；任何会 hang 的实验必须设计成"必定自动 reboot"
10.1 **常驻不崩溃的内核根本不会写 pstore**（R145 证实）：`kmsg_dump` 只在 panic/oops/正常 reboot 时触发，
     `console-ramoops` 里留下的是上一次 Android 的日志。要取常驻内核日志，用
     `klogctl(SYSLOG_ACTION_READ_ALL)` 读环形缓冲 → 写 f2fs userdata（`/dev/mmcblk0p87`）→ `adb pull`

### USB（R145/R146 踩过）

10.2 **USB2 PHY 的 `cfg_ahb` 必须用 gcc id 16（`GCC_AHB2PHY_WEST_CLK`）**：这是原厂
     `qusb@88e2000` 的值（`clocks = <&rpmhcc 0>, <&gcc 0x10>`）。r145/r146a 误填 id 25，
     导致 AHB 位未置起，访问 `0x88e2000` 总线级挂死（R147 修正）
10.3 二分此类挂死必须做**单节点替换**（先只换 PHY，再换时钟），否则无法定位到具体驱动

### PowerShell / WSL

11. 所有 WSL 命令先写成 `.sh` 脚本再执行，禁止 PowerShell 内联 `&& ; $() |`
12. PowerShell 脚本必须纯 ASCII（中文会乱码）
13. WSL 必须显式 `wsl -d Ubuntu-22.04`（默认发行版可能是 docker-desktop）
14. 内核构建必须 `ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu-`

### DT / cmdline

15. cmdline 必须保留 `loglevel=8 ignore_loglevel printk.devkmsg=on`，**绝不用 `loglevel=0`**
16. 内核解压后必须 < `0x81000000`（`Image_r136.gz` 实测合规）
17. cmd-db reg 必须保持 `0xc3f000c`（改 `0x85f20000` 会与 `xbl_aop_mem` 重叠，R92 教训）
18. **DT 节点顺序重要**：`cmd-db` 必须在 `apps_rsc` 之前（R130 教训）

### 显示 / 时钟（R351-R354 踩过）

30. **原厂 DTB 节点的第二 compatible `"syscon"` 会被 syscon 驱动抢绑**：`CONFIG_MFD_SYSCON=y`
    时 syscon 在 `postcore_initcall` 注册，`of_match_node()` 遍历节点全部 compatible，
    先于 `device_initcall` 的 clock 驱动认领 device → 目标驱动**永不 probe 且无任何日志**
    （无 defer、无 error）。要 mainline 驱动接管的节点必须写成单一 compatible（R354）
31. SM6150 dispcc 的 RCG 偏移比 SM6115 **每个多 4 字节**（mdp 0x2078 vs 0x2074、
    byte0 0x20c0 vs 0x20bc、pclk0 0x2060 vs 0x205c、esc0 0x20dc vs 0x20d8、
    vsync 0x20a8 vs 0x20a4），**不能套用 sm6115 的偏移表**
32. `mdss_core_gdsc` 属于 **dispcc**（`0xaf03000 = dispcc 0xaf00000 + 0x3000`），不是 GCC
33. SM6150 = **SDE 5.3.0**（`SDE_HW_VER_530`）；mainline 只有 5.4（sm6125）可作模板
34. **节点的 `reg` 由父节点的 `#address-cells/#size-cells` 解析**：`/soc` 是 1/1，
    MDSS 自身必须写 `<0xae00000 0x1000>`；写成 4 cells 会被解析成
    `{0,0xae00000}`+`{0,0x1000}`，`ioremap` 返回 `-EBUSY(-16)`（R355）
35. **SM6150 的 Adreno 612 是 Gen1 且无 GMU**：`a6xx_gpu_init()` 在缺少 `qcom,gmu`
    时 `BUG_ON`（`a6xx_gpu.c:2335`）；mainline 6.6 的 adreno 表也没有 A612
    （chip id `0x06010200`）
36. **无 DSI 端口且无 GPU 时 `component_match` 为空**：
    `component_master_add_with_match()` 会解引用 `match->num`；但只直接调用
    `msm_drm_bind()` 并不完整——没有 aggregate 时后续 `component_bind_all()` 会 WARN 并返回
    `-EINVAL`。必须记录 `priv->direct_bind`，同时跳过空 component bind/unbind（R355g/h）
37. **触摸的 `novatek,irq-gpio` 若解析失败（-2），驱动不会调 `gpio_to_irq()`**，
    `client->irq` 退回 `of_irq_get()` 的错误映射（virq 16 = smp2p），
    `request_irq` 必然 `-EBUSY`；修复后应为 `irq-gpio=601`、`hwirq=89`、`domain=TLMM`
38. **`make M=` 在 `CONFIG_TOUCHSCREEN_NT36xxx` 未设置时只跑 MODPOST、不生成 `.ko`**：
    必须显式传 `CONFIG_TOUCHSCREEN_NT36xxx=m` 并删除旧 `.o`，否则镜像里一直是旧模块
39. 内核 Oops 地址需按 KASLR 偏移校准（本轮实测偏移 `0x80000`），
    直接用 `System.map` 会得到错误的函数名
40. **无 OPP floor 时不能无条件 `dev_pm_opp_set_rate()`**：`max_freq` 会保持 `ULONG_MAX`，
    并在 `clk_hw_round_rate()` 解引用 NULL。仅对有效 OPP 设置 rate；缺表时保留当前 core clock
    （R355h/i，实测缺表返回 `-34` 后仍读到 DPU revision）
41. **不要把 atoll 的 REFGEN MMIO 节点套到 violet/SM6150**：`refgen-regulator@88e7000`
    （`qcom,sdm845-refgen-regulator` / `qcom,refgen-regulator`）来自 atoll 平台，
    sm6150 与 sm6150-regulator.dtsi 都没有该节点；本机 Android 明确
    `supply refgen not found, using dummy regulator`。加上真实 MMIO 后
    `_regulator_is_enabled()` 的首次 `regmap_read(BG_CTRL)` 不返回 → hung task（#213）
42. **dummy supply 要用 `regulator-fixed` + `regulator-always-on`**：`fixed_voltage_ops` 为空，
    无 `is_enabled` 回调时 regulator core 直接跳过 `_regulator_do_enable()`，
    既保留 lookup/bulk enable 语义，又不触碰任何 MMIO（#215）
43. **REFGEN provider 必须写在生成脚本里**：`r356_make_dtb.sh` 会重新生成 R356/R357 DTS，
    只手改 DTS 会在下次 `r357_make_dtb.sh` 时被覆盖；质量门同时检查生成器、DTS 与 DTB roundtrip
44. **R356 DTS 的 dispcc 仍是旧固定时钟源**：`clocks = <0x53c 0x49a 0x49b 0x30 0x1e>` +
    `dsi0-phy-pll-out-byteclk`/`dsiclk`；与 #215 内核（R357 DISPCC 驱动）组合时
    DSI 读版本得到全 0、ctrl probe `-22`。R357 DTS 已改用真实 PHY `<0x4bb ...>`（§0.3）
45. **`r356_capture.sh` 会截断重写输出文件**：历史串口原文会被覆盖；回归必须用独立输出目录或文件名

### 触摸 / GENI I2C（R325-R350 踩过）

20. **GENI i2c 的 RX FIFO 只有 16 字节**：任何 >16B 的读（66B 点包、33B flash）会让 SE 卡死，
    之后所有传输 `-110`，直到重启。**必须分块**（`nvt_read_point_packet()`）
21. 读命令的**首字节是页内偏移**（`buf[0]=off & 0xFF`），不是数据；靠这个机制可以逐片重组
22. `rx_watermark` / `tx_watermark` **不要改小**（R343 的 1/1 让短读也超时，probe 卡 60s）
23. 驱动 `init` 函数**必须 `return 0`**：`nvt_driver_init()` 曾漏掉，掉进 `err_lcd: ret=-ENODEV`
    → 内核回滚模块 → `nvt_ts_remove` 释放 ts/irq/input → UAF → timer wheel 被写坏（R345）
24. **`remove` 必须先 `disable_irq` + `cancel_work_sync` 再 `free_irq`**；
    否则 level-low 常低中断持续 `queue_work`，`device_shutdown` 时与 work 竞争 → `reboot()` 卡死（R350）
25. `ts->input_dev->event = ...` 在 6.6 已不存在，会编译失败
26. IRQ 解析：只在 `gpio_is_valid(ts->irq_gpio)` 时覆盖 `client->irq`，否则会冲掉 DT 的 irq 号
27. **不要用 `qcom_scm` 缺 clocks 解释 reboot 卡死**：三个时钟都是 `devm_clk_get_optional`，
    缺省为 NULL 时 `clk_prepare_enable(NULL)` 是安全 no-op（R348 的错误假设，R349 已推翻）

### 构建 / 验证流程（R344 教训）

28. **`make ... | tail` 会吞掉退出码**：`build_ver.sh` 已改为失败即 `exit 1`；
    每次构建后用 `strings Image | grep -c "<marker>"` 与 `.o` 时间戳校验产物真的是新的
29. 内核树内的驱动副本与 `driver_src/` 是**两份**：改完工作区必须 `cp` 回内核树再 `make M=...`

### 实验流程

19. 探测分区前必须等 `/dev/mmcblk0p87` 出现（R102：devtmpfs 节点晚于 `mmcblk0` 注册 ~25ms）
2. 探测代码严禁静默吞错（`if (fd<0) continue;` 曾伪造 R101「无 ext4」假象）
3. 早期基线实验曾因 R101 偶发挂死要求双刷复现；当前显示诊断按单变量、单轮完整闭环执行，需要声称可复现时再做独立复刷。R356/R357“双门”指两套构建验证，不是双刷。
4. console 高速丢行是常态；关键结论行前后要有冗余标记行（如 `probe done`）
5. **ramoops 环形缓冲 512KB 有限**，长时间运行会覆盖早期日志；30s 左右自检 panic 取证较合适

---

## 7. 复现命令序列

### 当前标准流程（R416 之后）

```powershell
# 1) 完整构建；脚本内必须同时出现 R356/R357 GREEN
wsl -d Ubuntu-22.04 bash /mnt/d/trae/ophm/tools/r357_build.sh

# 2) 独立复跑镜像门
wsl -d Ubuntu-22.04 bash /mnt/d/trae/ophm/tools/r357_verify.sh image

# 3) 当前 R416 源码/对象/Image 新鲜度与标记门；下一轮新增等价检查后再替换
wsl -d Ubuntu-22.04 bash /mnt/d/trae/ophm/tools/r416_patch.sh image

# 4) 动态发现 USB；仅 Shared 时 attach，禁止硬编码沿用旧 busid
usbipd list
wsl -d Ubuntu-22.04 -- adb devices -l

# 5) 单轮启动、串口采集、判读后自动回 Android
powershell -NoProfile -ExecutionPolicy Bypass -File d:\trae\ophm\tools\r357_flash_cycle.ps1 -Cycles 1 -StartCycle 1
```

**当前验收判据**：
1. 任一 R356/R357 门失败，或新补丁对象/Image 标记缺失，禁止启动测试镜像。
2. `R357_DRM SET_CRTC ret=0` 先于背光，`CRTC_OK_BACKLIGHT_OK` 只记录为软件门通过。
3. DCS read 必须同时检查返回缓冲；`ret=0` 配全零缓冲和 `Invalid response cmd` 仍判失败。
4. data lane HS、DMA_DONE、供电正常均只记录各自层级，不提升为 panel 已初始化或已出图。
5. 每轮结束确认自动回 Android，并追加 `EXPERIMENT_LOG.md`；当前串口文件名会覆盖，判读后立即记录轮次。
6. 显示最终完成只能由用户实际可见画面确认，不能由上述任何自动 marker 替代。

**交互边界**：普通构建失败、ADB/USB 枚举波动先自行排查；只有设备卡死或必须物理操作时才通知用户。

### 历史流程（R136 时代，仅供查证）

```powershell
# === 0) 内核变更后重编 ===
#   在 WSL 里编译（当前 baseline：Image_r136.gz）
wsl -d Ubuntu-22.04 bash /mnt/d/trae/ophm/tools/r130_make.sh
#   或手动：
#   cd /root/ohos50/OpenHarmony-v5.0.3-Release/OpenHarmony/kernel/linux/linux-6.6
#   make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j$(nproc)

# === 1) DTB 构建 ===
#   FDT_OVERRIDE 指定外部 DTB，build_ver.sh 会自动用它替换内核内嵌 DTB
wsl -d Ubuntu-22.04 bash -lc "cd /root/ohos50/.../linux-6.6 && FDT_OVERRIDE=/tmp/violet_r130.dtb bash /mnt/d/trae/ophm/tools/build_ver.sh r136"

# === 2) 刷入 + 抓 pstore（全自动） ===
#   设备当前在 Android（adb devices 可见时）
powershell -ExecutionPolicy Bypass -File d:\trae\ophm\tools\boot_and_grab.ps1 -Ver r136

# === 3) 如果设备不在 Android（手动进 bootloader） ===
#   adb reboot bootloader（或长按音量下 + 电源）
powershell -ExecutionPolicy Bypass -File d:\trae\ophm\tools\r116_to_bootloader.ps1
#   然后 usbipd attach → fastboot boot：
powershell -ExecutionPolicy Bypass -File d:\trae\ophm\tools\boot_ver.ps1 -Ver r136

# === 4) 去 NUL 后读 pstore 日志 ===
#   ramoops 原始日志含大量 \000 字节，tr -d '\000' 清理
wsl -d Ubuntu-22.04 bash /mnt/d/trae/ophm/tools/r137_handoff_verify.sh

# === 5) 验收判据（R137 修正版，不要再用旧的三行 grep） ===
#   Image_r136 已删插桩，日志里不存在 'probe done' 等字符串；旧判据作废。
#   现在看：
#   a) 无 sm6150_pinctrl_probe 失败 / -EPROBE_DEFER 行
#   b) 出现 L2X-R112| uname-m aarch64 且 L2X-R112-MOUNT-RW OK
#   c) 需要"正向 probe 证据"时，临时恢复插桩构建验收镜像并双刷
#   注：R136 日志 0.237-0.295s 有 ~10 次 gic_irq_domain_translate WARN（见 §5 P1.5），
#       会冲乱该区间日志，属已知缺陷，不是 probe 失败。


# === 6) 设备状态检查 ===
adb devices                              # 看是否在 Android
usbipd list                              # 看 busid 状态
```

### 当前可用关键脚本

| 脚本 | 作用 |
|---|---|
| `r357_apply_source.sh` | 幂等同步 R357 源码补丁（panel/LCDB/WLED/DISPCC/DPU + #212/#213 诊断） |
| `r357_build.sh` | **当前一体化构建**：apply source + 内核 + 触摸模块 + initramfs + boot.img + image 门 |
| `r357_verify.sh` | source/image 静态门；含 fixed refgen 生成器/DTS/DTB roundtrip、隐藏 MMIO、StartCycle 契约 |
| `r357_make_dtb.sh` | 生成 violet_r357.dts/dtb（调用 `r356_make_dtb.sh`） |
| `r356_make_dtb.sh` | 生成 R356 DTS/DTB，**REFGEN fixed 常开 provider 的唯一生产入口** |
| `r357_flash_cycle.ps1` | 单轮启动 + 串口采集 + 自动回 Android；检查 SETCRTC/背光软件门，不把 `CRTC_OK_BACKLIGHT_OK` 当实际图像证据 |
| `r357_capture.sh` | gadget 串口采集，`cat` 使用剩余总 deadline；`out_r357_serial_c1.txt` 会覆盖 |
| `r407_inspect.sh` / `r407_patch.sh` | SM6150 lane-config 地址阻断检查、R407 补丁与 Image 标记验证 |
| `r408_patch.sh` | 实际 TX embedded-BTA header 探针与 Image 验证 |
| `r409_patch.sh` | max-return-size flags RED/source/image 契约及 R409_XFER 探针；运行时假设已收缩 |
| `r410_patch.sh` | RESX 四点安全只读探针、live/workspace 同步及 source/object/Image 契约；继续调用 R409 门 |
| `r411_patch.sh` | 首次命令完整 DMA 地址单次只读探针及 source/object/Image 契约；继续调用 R410 门 |
| `r412_patch.sh` | 既有 6G v2.3 RDBK 清除路径只读探针及 source/object/Image 契约；不改变写序列，继续调用 R411 门 |
| `r413_static.sh` / `r413_rx_path.sh` | RDBK 地址、shenchao 命令长度及 command-DMA/RX 路径只读静态比较 |
| `r413_patch.sh` | embedded command FIFO bit20/bit16 单变量补丁、运行探针及 source/object/Image 契约；继续调用 R412 门，运行已否证其为单独根因 |
| `r357_init.c` | 静态 init：真实 SETCRTC 返回后才允许背光，独立 watchdog |
| `r357_pstore_pull.sh` | pstore 导出，支持独立输出目录 |
| `r356_build.sh` / `r356_verify.sh` | R356m 构建与基线门（REGNEN 期望已同步为 fixed） |
| `r356_flash_cycle.ps1` | R356m 回归启动（无成功 marker 硬门，输出会截断 `out_r356_serial.txt`） |
| `r355_apply_source.sh` / `r355_build.sh` / `r355_verify.sh` | 上一阶段 DPU 基线 |
| `build_ver.sh <tag>` | 打包 boot.img，支持 `FDT_OVERRIDE` / `RAMDISK_OVERRIDE` / `CMDLINE_OVERRIDE`；**失败即退出** |
| `r350_build.sh` | 触摸回退基线构建 |
| `r346_live.sh` | 抓串口 85s 并 grep `R346`/`NVTS`/pinmux |
| `r320_reboot.sh` | `adb wait-for-device` + `adb reboot bootloader` |
| `boot_and_grab.ps1 -Ver <tag>` / `boot_ver.ps1 -Ver <tag>` | 旧全自动/手动刷入流程（R3xx 已不用） |
| `r116_to_bootloader.ps1` | 自动 reboot bootloader → usbipd attach 到 WSL |
| `r130_make.sh` / `r130_build_dtb.sh` / `r135_patch.sh` / `r136_cleanup*.sh` | 历史 TLMM/pinctrl 阶段脚本 |

### 标准 cmdline（R3xx 起）

```
androidboot.hardware=qcom ignore_loglevel loglevel=8 panic=10 kpti=off printk.devkmsg=on printk.threaded=0 keep_bootcon fw_devlink=off deferred_probe_timeout=2 clk_ignore_unused pd_ignore_unused hung_task_panic=1 hung_task_timeout_secs=20 softlockup_panic=1
```

> 相比 R144 版本新增：`clk_ignore_unused pd_ignore_unused`（避免 unused clock/pd 被关掉）+
> `hung_task_panic=1 hung_task_timeout_secs=20 softlockup_panic=1`（卡死能自动 panic 而不是人工断电）。
> `build_ver.sh` 支持 `CMDLINE_OVERRIDE` 覆盖。

### 设备状态前提

刷机要求设备在 Android（`adb devices` 可见 `1fc7de7c`）。若设备卡在自定义内核中（`1d6b:0104` 常驻），
**R350 起正常情况下会在 60-90s 内自动重启回 Android**；只有异常卡死才需长按电源键 10s。

---

## 8. 文档生命周期

### 清单

| Doc | Diátaxis quadrant | Responsibility path | Source of truth | Last verified | Verification cadence | Staleness signal |
|---|---|---|---|---|---|---|
| `HANDOFF.md` | explanation + reference（操作交接） | 接手者每次实验前读；实验结束后同步 | 当前状态与决策唯一权威 | 2026-11-16 R468 交接 | 每轮实验、补丁或设备状态变化后 | EXPERIMENT_LOG 出现本文未覆盖的新轮次，或镜像/设备状态超前 |
| `EXPERIMENT_LOG.md` | reference（实验台账） | 每轮实验追加 Rxx | 唯一实验证据源 | 2026-11-16 核对至 R468 | 每轮实验判读后立即追加 | 缺少当轮实测、判读、证据边界或设备状态；有构建/镜像时还必须记录双门、hash 与 Image 身份 |
| `NEXT_PROMPT.md` | how-to（会话入口） | 新会话接手时复制；交接更新时同步 | HANDOFF.md §0/§6/§7 的精简派生副本 | 2026-11-16 R468 交接 | 每次 HANDOFF 当前状态变化后 | 与 HANDOFF §0 轮次、镜像、下一步或证据边界不一致 |
| `tmp_android_iomem.txt` | reference | Android `/proc/iomem` 快照 | 设备实时读取 | R120 前 | TLMM 地址或 Android 基线变化时 | 地址布局变化 |
| `tools/*.ps1 / tools/*.sh` | how-to | 脚本源码自身 | 脚本内逻辑 | 2026-11-15 R415 相关脚本 | 每次脚本修改后运行对应契约 | 脚本行为与日志不符 |

### 无重复规则

- **每类事实只有一个权威位置；派生副本必须标为非权威，冲突时以权威源为准。**
- **当前状态与决策的权威源是 `HANDOFF.md` 当前 §0；实验证据的权威源是 `EXPERIMENT_LOG.md`。**
- **`NEXT_PROMPT.md` 只从 HANDOFF 当前 §0/§6/§7 派生，是精简会话入口，不是独立事实源，也不再从旧 §9 派生。**
- `H0/H9` 等历史区只供查证，不得作为当前状态或下一步依据；失去查证价值的陈旧提示词应归档或删除，不得继续标为当前。
- 新实验先追加 `EXPERIMENT_LOG.md`（Rxx 轮次），再同步 HANDOFF 当前状态与 NEXT_PROMPT；文档更新与对应补丁、实验记录同轮完成。
- 每次同步后用内容搜索核对轮次、镜像完整 hash/大小、设备状态、下一步和证据边界；命令或脚本责任变化时同时运行对应静态契约，禁止只改其中一份。

### 陈旧信号（Staleness Signal）

> **HANDOFF.md 过期条件**（满足任一即需更新）：
> 1. 最后核实轮次 < EXPERIMENT_LOG.md 最高轮次
> 2. 工具目录/产物目录路径变更
> 3. 内核/DTB 有新 patch 但未同步根因链
> 4. 硬件行为假设被推翻（如某地址区间从"不可访问"变成"可访问"）

---

## H9. 历史提示词（R362-R371，仅供查证；禁止作为当前续接提示词）

> 当前续接入口：`d:\trae\ophm\NEXT_PROMPT.md`（2026-11-16 R468 交接，可直接复制给新会话）。
> 本区是历史留档，不是权威源；其中“出图硬门已通过”“R356m 未闭环”“下一阶段 R366”等表述均已被后续实验更新。
> 当前状态、决策和下一步只以本文 §0 及 `EXPERIMENT_LOG.md` 为准；禁止复制本区旧提示词开展新实验。

```
你在接手一个正在进行的嵌入式移植项目。

【必读文件（先读完再动手）】
1. d:\trae\ophm\HANDOFF.md（本文档，核心状态 §0 / §0.1 / §0.2 / §0.3 / §4 DTB / §6 地雷）
2. d:\trae\ophm\EXPERIMENT_LOG.md（全部实验台账，重点 R319-R350 触摸、R351-R357 显示）
3. d:\trae\ophm\driver_src\nvt_touch_f7b\（原厂 Novatek 触摸驱动工作区副本）
4. d:\trae\ophm\driver_src\violet_q_oss\drivers\gpu\drm\msm\dsi-staging\（原厂 DSI 参考栈）

【项目】
红米 Note 7 Pro（violet / SM6150 / 6GB，量产机）移植 OpenHarmony 5.0.3，
内核 Linux 6.6.22 + 自建 initramfs。设备是 eMMC，没有任何 UFS 介质。

【当前状态一句话（R362 / #217）】
触摸全链路已闭环、reboot() 已根治；R357 #215 双刷均出现 CRTC_OK_BACKLIGHT_OK。
R356m 仍失败（ctrl probe -22）。R362 实测证伪了 R361 的 MDSS runtime PM 假设：
2.473660s `mdss_sync=1 mdss_status=0`（MDSS 已 RPM_ACTIVE）时 DSI 寄存器仍整段读 0。
对照 R357 成功轮，ctrl 在 2.467013s 第 8 次 probe 成功、2.470258s 才被 DPU bound；
R356 的第 8 次 probe 被推迟到 2.4726（DPU init 之后）。新方向：deferred probe 顺序 / IRQ 依赖。
时钟零分频 WARNING 与 shenchao init -22 仍在——不宣称全部闭环。

【已完成的全部里程碑】
✅ M0 init 进用户态 / M1 用户态能力 / L1 eMMC 87 分区 / ext4+vfat+f2fs
✅ M2 原生 arm64 / TLMM 根因闭环（R120-R136）/ rpmh+pinctrl probe
✅ eMMC HS400 ES / SMP 8 核 / USB gadget + ACM 数据通路 / 远程 LOG+REBOOT
✅ GENI I2C 可收发（R296-R325）/ 触摸驱动模块化（R345）
✅ 触摸出点（R347）：分块读 40/40 rd=0、p1=0x0a、evdev 60 事件
✅ reboot 根治（R350）
✅ dispcc + MDSS + DPU（R354-R355i）：DPU 5.3.0 revision、DRM minor 0
✅ DSI ctrl + PHY probe（R356m 双刷，dsi_isr virq 29）
✅ REFGEN fixed 常开替换（R357 #215，双刷 use=1 直接 enable，无 MMIO）
✅ 出图硬门（R357 #215 双刷）：SETCRTC ret=0 → 背光 ret=0 → CRTC_OK_BACKLIGHT_OK

【R365 结论（已完成）】
R362 证伪 R361（MDSS ACTIVE 仍读 0）；R363 插桩单刷（`83728af6…`，内核 #218）已排除：
- **GDSC 掉电复位**：DPU init 窗口（2.466856–2.470323）无任何 `R363_GDSC disable/enable`；
- **MDSS bulk clocks/ICC**：2.466681 `R363_MDSS enable clocks=3` 后到 2.472790 读版本之间
  没有 `R363_MDSS disable`。
读 0 时 MDSS ACTIVE、GDSC 使能、MDSS clocks 已开，故根因收缩到
**DSI ctrl 自身的 DISPCC 时钟（byte/core/bus）或控制器复位状态**。
**已否定的方案**：ctrl 直连 GIC 不可行（`irq_domain_add_linear(..., 32, ...)` + chained handler，
hwirq 4 经 mdss 顶层中断分发；irq 30 是 mdss domain virq，不是 GIC SPI 30）。
R364 已单刷并判读：`bus`/`core` enable 均成功（rate 0 / 19.2MHz），DPU init 后仍读 0，
**DISPCC 门控假设被排除**。排除清单：MDSS runtime PM、GDSC 掉电、MDSS bulk clocks/ICC、
ctrl bus/core 时钟。唯一稳定相关变量是 **DPU init**。
R365 已完成静态核对、构建与**单次第一刷**：契约 16 项 RED→GREEN，DTB `e7c71185…`，
boot-r356.img `0dafffb8…`，双门全 GREEN。实测证据 `out_r356_serial_20261114_204156.txt`
（82,938 B，`3f187663…`）：第 8 次 2.465830 读 `raw0=20030000` 后仍 `failed to get irq`；
mdss irq domain 建立后第 9 次 2.470315 再读 `raw0=20030000`；2.473506
`bound ae94000.qcom,mdss_dsi_ctrl0`；2.474376 `dpu hardware revision:0x50030000`。
`Invalid version`=0、`-22`=0。**R356m 兼容性回归关闭。**
本轮 init 为 r258_init（无 SETCRTC/背光），故未跑出图硬门；判据（时序/版本/绑定）全部满足。

【下一阶段（R366）】
1. zero-divisor WARNING **已修并单次第一刷通过**：`dsi_phy_14nm.c` 的 postdiv 注册改为
   `CLK_DIVIDER_ONE_BASED | CLK_DIVIDER_ALLOW_ZERO`；契约 3 项 RED→GREEN；
   Image #221 `0e8df309…`、boot-r356.img `f287c4be…`。
   实测：`Zero divisor`=0、全日志 `WARNING:`=0、`raw0=20030000`、无 `Invalid version`/`-22`、
   2.473417 DSI 被 DPU 绑定、2.476192 DRM minor 0。
2. `failed to send shenchao init cmds: -22` 仍未修：首次 panel prepare 早于
   `dsi_mgr_phy_enable`（PHY vdda/refgen 在 -22 之后 1.5ms 才使能）。属 bridge/panel
   pre_enable 顺序问题，需单独评估，不得与 R366 混在同一个镜像里归因。
3. 可用 r357_init 的 initramfs 做一次完整出图硬门确认（新镜像须另行申请单次第一刷）。
未完成项：P0 TLMM 写路径挂死、P5 触摸裁剪、P6 调试残留、P3 pinctrl late_initcall 评估。

【显示/REFGEN 核心知识（R351-R357）】
- 原厂 DTB 节点的第二 compatible "syscon" 会让 syscon 驱动抢绑，目标驱动永不 probe
  且无任何日志——必须删除该 compatible（R354）
- MDSS 父节点 /soc 是 1/1 cells：reg = <0xae00000 0x1000>；写成 64-bit 会 -16（R355f）
- MDSS 子节点（DPU）所属父节点是 2/2 cells，DPU reg 必须保留 64-bit（R355）
- DSI 端口加入后 component match 不再为空，必须移除 R355 的 direct_bind 路径
- 无 OPP 表时不能无条件 dev_pm_opp_set_rate()：max_freq 保持 ULONG_MAX，
  会在 clk_hw_round_rate() 解引用 NULL。仅对有效 OPP 设置 rate（R355h/i）
- A612 是 Gen1 且无 GMU，a6xx_gpu_init() 会 BUG_ON；GPU 不在 component 链（R355e）
- 不要把 atoll 的 refgen-regulator@88e7000 套到 violet/SM6150：本机没有该节点，
  Android 为 "supply refgen not found, using dummy regulator"；加真实 MMIO 后
  _regulator_is_enabled() 首次 regmap_read(BG_CTRL) 不返回 → hung task（#213）
- dummy supply 用 regulator-fixed + regulator-always-on；空 fixed_voltage_ops
  使 core 跳过 _regulator_do_enable，既保留 lookup/bulk enable 又不碰 MMIO（#215）
- REFGEN provider 必须写在 r356_make_dtb.sh；只手改生成的 DTS 会被覆盖
- Oops 地址必须按 KASLR 偏移校准（本轮 0x80000），直接查 System.map 会得到错误函数

【出图硬门（绝不允许绕过）】
真实 DRM_IOCTL_MODE_SETCRTC 返回 0 之后才允许开背光；必须出现
R357_DRM RESULT=CRTC_OK_BACKLIGHT_OK 才算成功；同一镜像双刷均成功才可进入 R356m 回归；
任一失败立即停止，不第二刷、不重刷故障镜像；R356m 不得回退并保留回退镜像。

【触摸核心知识（必读，R319-R350）】
- GENI I2C 的 RX FIFO 只有 16 字节：>16B 的读（66B 点包、33B flash）会打死 SE，
  之后全部 -110 直到重启。必须用 nvt_read_point_packet() 分 5 片（0x00/0x10/0x20/0x30/0x40）重组
- 读命令首字节 = 页内偏移（不是数据），所以可以逐片读
- 水位不要改（R343 的 1/1 让短读也超时）
- 点包 66B，MT_PROTOCOL_B；p1>>3=id、p1&0x07=action；
  x=(p2<<4)|(p4>>4)、y=(p3<<4)|(p4&0x0F)
- 驱动 init 必须 return 0（R345：漏掉 → 模块回滚 → UAF）
- remove 必须先 disable_irq + cancel_work_sync（R350：否则 reboot 卡死）
- qcom_scm 缺 clocks 不是 reboot 卡死原因（三个时钟都是 devm_clk_get_optional，NULL 安全）

【TLMM 根因（核心知识，必读）】
- TLMM 物理地址 0x3000000（pinctrl）
- 可访问窗口：0x0-0x7FF（io/intr 区，可读）
- 不可访问：0x800+（整个 ctl 区，读即总线级硬挂死）
- copy_from_kernel_nofault 无法挽救（总线级 hang 不触发异常）
- 对照 pinctrl-sm6150.c 宏：ctl_reg=0x1000*(id+1), io_reg=0x4+0x1000*id
- Android 同样不可访问，pin 全部由 bootloader 配好
- 已排除：rpmh/CX vote/时钟/initcall 顺序（全部在 TLMM 访问已被证实不影响）

【当前绕过方案（R135）】
drivers/pinctrl/qcom/pinctrl-msm.c 的 msm_gpio_get_direction() 直接返回 GPIO_LINE_DIRECTION_IN
写路径 R142 已全部 no-op；当前无害原因：bootloader 已配好所有 pin，内核不主动写

【当前在用的内核和 DTB】
- R371 内核：Image 16,375,816 B；SHA-256
  `14f2180c08d074a23318bd5eb98eac7f56cccc8e0ac4aeaa73a8bda879754703`（待单次第一刷）
- R370 内核（已被 R371 覆盖，已单次第一刷未通过）：`324241ee…`
- R369 内核（已被覆盖，已单次第一刷未通过）：`65e570cb…`
- R368 内核（已被覆盖，已单次第一刷）：`c186c643…`
- R367 内核（已被覆盖，仅存档 SHA）：`4d39add8…`
- R364 内核（已被覆盖，仅存档 SHA）：`47f9ede1…`
- R363 内核（已被 R364 覆盖，仅存档 SHA）：`1dd31bdd…`
- R361 内核（已被覆盖，仅存档 SHA）：`460bd689…`
- R357 镜像内核（历史 #215）：`5be64f65…`
- R371 DTB：violet_r357.dtb（689,471 B；SHA-256
  a4569b640016efc6a779977c8ef6b559f70f0a5cbe9110cf9624925a8b2acec8，PHY ref=xo-board；
  violet_r356.dts 同步生成同源内容）
- R370 DTB（已被覆盖）：689,475 B；`e7c71185…`
- ramdisk：initramfs_r357.cpio.gz（320,579 B；SHA-256
  `3e84f7f884dcf5b795dc345a64302e6fa6d1c87c976f0475ed292a8c3cb876e2`，r357_init）
- R371 镜像：boot-r357.img（7,217,152 B；SHA-256
  `df82d30eb4f0c2223a9dcda17d21b316a2899036a94af6654b00ad272d742242`），待单次第一刷
- R370 镜像（已被覆盖，已单次第一刷未通过）：boot-r357.img
  `c5a45a27b7df436c1f851ce186b12ff99e1547e2cbec197def75698a0d0ebe6f`
- R369 镜像（已被覆盖，已单次第一刷未通过）：boot-r357.img
  `3326ad6d31bdc1dc4b81947ef79394d9a16a566592fc8dd3dd8030500878f58c`；
- R368 镜像（已被覆盖，已单次第一刷未通过）：boot-r357.img
  `3f7b2fe11c122cfa2b2c7393b987583901bc86ad2e2f1044db2711060f8eb7df`；
  R367 的 `99ac3cfd…` 已归档；双刷通过的是旧 SHA
  `7035089032a7939c77ca489d71db64cb4d4ad8804c6428fc999b94b47ceadf63`
- R356 镜像：boot-r356.img（7,213,056 B；SHA-256
  `f2e853324184cae15781f134878836d0399050b24f592c37f2fae684663535e4`），
  R364 构建（MDSS/GDSC 插桩 + ctrl bus/core 时钟）；已于 R364 单刷，失败（门控假设排除），
  镜像保留为证据、不再重刷；R363 镜像已归档 boot-r356-r363.img（`83728af6…`）；
  上一版 `963de9be…`（R362 单刷失败）已被覆盖，仅存 SHA 与串口证据；
  R359 失败镜像另存 boot-r356-r359fail.img（`141cf3e4…`），
  更早失败镜像 boot-r356-r357regress-fail.img（`df66ffdf…`）
- 触摸回退基线：boot-r350.img；DPU 基线：boot-r355.img

【必须遵守的硬规则】
1. 所有 WSL 命令先写成 .sh 脚本再执行，禁止 PowerShell 内联 && ; $() |
2. PowerShell 脚本必须纯 ASCII
3. 所有思考和回复用中文
4. 每次判断必须追加写入 d:\trae\ophm\EXPERIMENT_LOG.md（R358 起连续编号）
5. cmdline 必须保留 loglevel=8 ignore_loglevel printk.devkmsg=on，绝不用 loglevel=0
6. 内核解压后必须 < 0x81000000
7. boot.img kernel 段必须 gzip(Image) || raw DTB，验证：tail -c <fdt_size> | xxd 看到 d00dfeed
8. WSL 必须 -d Ubuntu-22.04
9. make 必须带 ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu-
10. 刷机前确认 fastboot(18d1:d00d) 或 adb(1fc7de7c) 可见，usbipd busid 动态发现（当前 4-2）；
    仅 Shared 时需 usbipd attach --wsl --busid 4-2
11. 需要用户物理长按电源键时，必须明确告知用户（R350 后正常情况下不需要）
12. 驱动改完必须 cp 回内核树再 make M=...，两份副本不能只改一份
13. 同一镜像至少双刷确认可复现，再写入结论
14. 新镜像必须重新申请单次第一刷许可，不得沿用上一轮的授权

【交互约束】
- 设备卡在自定义内核时，先等 90s（R350 起会自动重启回 Android），再考虑长按电源键
- 同一失败尝试不要连续超过 3 次，回到证据再换假设
- 用户不希望被例行进度打扰；只在卡死、需要物理操作、或拿到结论时汇报
- 从未获得成功 marker 的镜像不得重刷

【绝对禁止】
- 在 probe 中新增任何 ioremap/readl（R89/R90 证明会硬挂死且 watchdog 不复位）
- 用 copy_from_kernel_nofault 试图救 TLMM（总线级 hang，根本触发不了异常处理）
- 用 loglevel=0
- 把 cmd-db reg 改到 0x85f20000（与 xbl_aop_mem 重叠）
- 用 cmd-db 不带 reg 的 compatible 但不把节点移到 apps_rsc 之前（R130 教训）
- 探测代码用 if (fd<0) continue; 静默吞错（R101 伪报「无 ext4」的根因）
- 把 Image + DTB 拼接后整体 gzip 再做 boot.img（R115/R118 教训，ABL 搜不到 DTB magic）
- 用 2717:ff08 / 18d1 判断我们的 gadget（我们的是 1d6b:0104 + /dev/ttyACM*）
- 修改 GENI i2c 的 RX/TX watermark（R343 教训）
- 恢复对 TLMM per-pin 的访问 / 重新引入 i2c-gpio 方案
- 保留原厂 DTB 的第二个 "syscon" compatible（R354：抢绑且无日志）
- 在 DSI 接入后继续走 direct_bind 空 component 路径
- 把 atoll 的 refgen-regulator@88e7000 加回 violet（#213 hung task）
- 只手改 violet_r35x.dts 而不改 r356_make_dtb.sh（会被重建覆盖）
- 在 SETCRTC 未返回 0 时开背光，或用任何方式伪造/放宽成功 marker
- 重刷 #213 等未获成功 marker 的镜像

【遗留（按需，非阻塞）】
P0 TLMM 写路径仍会挂死 —— bootloader 已配好 pin，无害
P5 触摸裁剪项：MP/EXT_PROC/GESTURE/ESD 与 lct proc 节点未恢复（HANDOFF §5）
P6 调试残留：nvt_r346_func 探针、i2coscope 引用计数泄漏
P3 pinctrl-sm6150.c:1617 late_initcall → subsys_initcall 评估
显示：R356m 兼容性回归待修（§0.3）；zero-divisor WARNING、shenchao init -22 待查

【标准刷机流程（R357 #215）】
1. wsl -d Ubuntu-22.04 bash /mnt/d/trae/ophm/tools/r357_build.sh          # 构建 + 自动 image 门
2. wsl -d Ubuntu-22.04 bash /mnt/d/trae/ophm/tools/r357_verify.sh image   # 独立复跑镜像门
3. usbipd list; usbipd attach --wsl --busid 4-2                           # 仅 Shared 时 attach
4. wsl -d Ubuntu-22.04 -- adb devices -l                                  # 期望 1fc7de7c
5. powershell -NoProfile -ExecutionPolicy Bypass -File d:\trae\ophm\tools\r357_flash_cycle.ps1 -Cycles 1
   （已授权第二刷时：-Cycles 2 -StartCycle 2，绝不重跑第一刷）

【验收判据】
- 出图：R357_DRM SET_CRTC ret=0 errno=0 先出现 → R357_BL ret=0 → CRTC_OK_BACKLIGHT_OK
- regulator：refgen worker use=1 → enable_done ret=0；不得出现 refgen_is_enabled_enter
- 反例（必须为零）：Unable to handle / BUG: / hung task / refgen BG_CTRL 读取
- 已知残余：dsi0n1_postdiv_clk/dsi0pll zero divisor WARNING、shenchao init cmds -22
- 设备：usbipd 回到 2717:ff08 + adb devices 有 1fc7de7c（90s 内）
```
