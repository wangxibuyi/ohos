# WiFi 路线 B（WCN3990 / MPSS）进展 — 2026-12-16 12:55

## 当前状态
- 设备运行正常：kernel **6.6.22-gpucctest-ga500e63cb5db-dirty #615**（12-16 12:44 构建，含 qrtr 日志），DT `wifi6`（wcn3990-wifi + rmtfs-mem + mss PAS + glink-edge），图形 60fps / 845MHz / storage 正常。
- **已打通**：glink-smem → rpmsg → `IPCRTR` 通道 → qrtr-smd → QRTR；`qcom_rmtfs_mem` 驱动（`/dev/qcom_rmtfs_mem1`，0x89b00000 2MB，vmid=15 → SCM assign 成功）；MPSS 经 `qcom_q6v5_pas` 启动成功（固件 modem.mdt + modem.b00..b29 已放 `/system/lib/firmware`，手动 `echo start > /sys/class/remoteproc/remoteproc0/state`，auto_boot 关闭）；QRTR NS 已向 modem 回 HELLO + 4 个 NEW_SERVER（0xe rmtfs / 0x1c rfsa / 0x40 pd-mapper / 0x1000 tftp，本地 node=1 端口 16386–16389）。
- **卡点**：modem 每 ~40.6s `qcom_q6v5_pas 4080000.qcom,mss: fatal error without message` → 崩溃 → auto 恢复 → 再起循环（已 7 次+）。modem 除 HELLO + 2 个 NEW_SERVER(0x2b/0x42) 外**不发送任何 NEW_LOOKUP / DATA** → rmtfs/tftp/pd-mapper 从未被询问；WLFW(0x45) 未出现；`ath10k_snoc` 已绑定 `18800000.wifi` 但等 FW_READY；无 wlan0。

## 关键改动（可复现）
- 内核配置基线 = 设备 `/proc/config.gz`（#605 → `/root/cfg605.txt`；**树内 `.config` 原本缺 ARCH_QCOM → 编出的内核 boot 循环**，务必以 cfg605 为基线）。新增/打开：CFG80211、MAC80211、RFKILL、ATH10K、ATH10K_SNOC、ATH10K_DEBUG、ATH10K_DEBUGFS、DYNAMIC_DEBUG、QCOM_SMEM、QCOM_SMP2P、HWSPINLOCK_QCOM、REMOTEPROC、QCOM_Q6V5_PAS、QCOM_SYSMON、QCOM_RPROC_COMMON、QCOM_QMI_HELPERS、QCOM_RMTFS_MEM、QCOM_MDT_LOADER、RPMSG_QCOM_GLINK_SMEM、QRTR/QRTR_SMD/QRTR_TUN、VFAT_FS/MSDOS_FS/NLS_*=y。
- Kconfig 修改（去掉 ARCH_QCOM 硬依赖以可选 wifi）：`drivers/net/wireless/ath/ath10k/Kconfig`、`drivers/soc/qcom/Kconfig`、`drivers/hwspinlock/Kconfig`、`drivers/remoteproc/Kconfig`；`scripts/config --enable RPMSG_QCOM_GLINK_SMEM`（否则 qcom_common 链接缺 qcom_glink_smem_*）。
- 内核补丁：`qcom_q6v5_pas.c` + `sm6150_mpss_resource` / compatible `qcom,sm6150-mpss-pas`（TZ PAS，无 MBA；crash_reason_smem=421）；`net/qrtr/{af_qrtr,ns,smd}.c` 加日志（`qrtr_rx` / `qrtr_ns_rx` / `qrtr_tx`）；备份 `/root/{af_qrtr,ns,smd}.c.bak_1216`。
- DT（各版 `/root/bootwork/*.dts|dtb`，从 `rev400.dts` 起）：`wifi@18800000`（compatible qcom,wcn3990-wifi；membase；memory-region wlan_msa_region；12×SPI msi0..11；supplies 改指向 mainline rpmh-regulator 子节点 phandle 0xffe1..0xffe4；删 iommus）；`remoteproc@4080000`（PAS；interrupts-extended GIC SPI 266 + smp2p 0,1,2,3,7；xo fixed-clock 0xffe5；smem-state "stop"；glink-edge { interrupts SPI 449；remote-pid=1；mboxes <0x70 0x0c>；qcom,modem_qrtr { glink-channels="IPCRTR"; intents } }）；`mailbox@17c00000` compat 改 `qcom,sm8150-apss-shared`/`qcom,sdm845-apss-shared`；`memory@89b00000` rmtfs-mem 2MB client-id=1 vmid=15。
- 镜像：`/root/boot_wifi6..9.img`；当前 `boot_wifi9.img`（k 8,598,201 + wifi6.dtb + ramdisk_rev400 2,318,336 + cmdline_rev400；md5 `c3e24dccca57ee87770e55f01ca18023`）→ 写 `/dev/block/mmcblk0p76`。
- 固件：`/system/lib/firmware/{modem.mdt,modem.b00..b29}`（从 `/dev/block/mmcblk0p82` vfat `/image` 小写复制）。
- 用户态：`/data/rmtfs_probe`（源码 `D:\trae\hm\tools\rmtfs_probe.c`、`/root/qtest/rmtfs_probe.c`；一个 socket 只能注册一个服务，4 服务各用独立 socket：0xe@16386、0x1c@16387、0x40@16388、0x1000@16389；日志 `/data/rmtfs.log`）。另 `/data/qlookup`（QRTR 查询工具，源码 `/root/qtest/qlookup.c`）。

## 下一步建议
1. 确认 modem 是否真的收到 NS 的 hello/announce：在 `qcom_smd_qrtr_send` 记录 `rpmsg_send()` 返回码；或在 NS→modem 包中加 magic 观察。
2. 查 40s fatal：对照 ginkgo（sm6125/WCN3990 文档）与 mainline sc7180（`qcom,qmp = <&aoss_qmp>` 等，我们无 QMP）；核查 `sm6150_mpss_resource` 各字段（crash_reason_smem / sysmon / ssctl）；研究 modem 的 rmtfs/tftp 客户端为何不发 lookup（是否需 pd-mapper(0x40)/servreg 应答，或 RMTFS QMI 实例要求）。
3. 预置 ath10k 固件目录：`/system/lib/firmware/ath10k/WCN3990/hw1.0/{wlanmdsp.mbn, firmware-5.bin, board.bin}`（`wlanmdsp.mbn` ← modem 分区 `image/WLANMDSP.MBN` 3,694,580B；`board.bin` ← `BDWLAN.*` 26,328B；`firmware-5.bin` 60B 本机无（linux-firmware））。
4. 备选：若 modem 路线无法出 WLFW，评估 PIL `wlan`（TZ 直接 load wlanmdsp）或回退路线 A（USB WiFi）。


## 2026-12-16 14:00 更新（本轮）
- 内核 #616（12:55:02 构建，`net/qrtr/smd.c` 增 `qrtr_tx: rc=%d len=%u`）：启动 modem 后 NS→modem 的 HELLO 回包与 4×NEW_SERVER 公告 **rpmsg_send 均 rc=0**（`qrtr_tx: rc=0 len=52`），说明发包成功；但 modem 仍每 40.6s `fatal error without message` 循环。
- modem 每次 up 后只公告 2 个服务：**0x2b = QMI_SERVICE_SSCTL**（inst 0x1202）、**0x42 = SERVREG_NOTIFIER**（inst 0xb401），之后 40.6s 静默（无 NEW_LOOKUP/DATA）；**WLFW(0x45) 始终未公告** → ath10k 停在等 FW_READY（无 `ath10k` 日志、无 wlan0）。
- 内核 qrtr 代码复核：6.6 树无 "EAGAIN-until-HELLO" 逻辑，NS 公告直接发出（`announce_servers` 出错才打印），tx rc=0 → 排除 Kaanapali 补丁所述丢公告情形。
- 设备检查：`/system/lib/firmware` 29 个 modem 文件（modem.mdt md5 64a23e60c59f4bcc5caee531dcdb4af5；b13/b19 缺属正常）；EFS 分区 p62/p64/p65 = IMGEFSG/IMGEFS1/IMGEFS2、p68 devinfo ANDROID-BOOT!（NV 完好）。
- **vmid 试验失败**：dtb_wifi7 = wifi6 + rmtfs-mem `qcom,vmid=<0x0f 0x2b>`（仿 sm6115 的 MSS_MSA + NAV）→ boot_wifi11（md5 a3a8c7745e9996ae27f3bad3b52a55db）→ `qcom_rmtfs_mem: assign memory failed / probe failed -22`（`/dev/qcom_rmtfs_mem1` 消失）→ **回滚**：用 wifi6.dtb 重打包 boot_wifi12（md5 9f499bca7e1d8a80d7cfff71ee658fc0）刷 p76 → `/dev/qcom_rmtfs_mem1` 恢复；当前运行 = kernel #616 + wifi6.dtb + rmtfs_probe(pid 2680) + modem 手动 running。
- ginkgo 文档原文确认："…QRTR had no WLFW node at all. Root cause: WCN3990 WLAN firmware is brought up by MPSS. PAS defaults to auto_boot=false. Without rmtfs, Hexagon fatals about 40 s after boot, and WLFW never appears."；`rmtfs_mem` RFC："crucial for the operation of the Qualcomm modem subsystem"。
- 结论/下一步：40.6s fatal 与"无 WLFW/无 wlan0"仍无直接解释；rmtfs/pd-mapper/tqftp 目前只是占位注册（不应答 QMI 请求）。下一步：①在 rmtfs_probe 打印收到的 QRTR DATA 包（若 modem 有发请求）；②按 QMI 协议实现 rmtfs（OPEN/ALLOC_BUFF/RW_IOVEC）、pd-mapper(0x40)、tqftpserv(0x1000) 最小应答；③预置 `/system/lib/firmware/ath10k/WCN3990/hw1.0/`（wlanmdsp.mbn ← WLANMDSP.MBN 3,694,580B、board.bin ← BDWLAN.* 26,328B、firmware-5.bin 60B 缺）；④仍不行则转路线 A（USB WiFi dongle）。


## 2026-12-16 14:04–14:38 追加：confirm modem 侧行为 + crash_reason 试验（回滚）
- **结论（已证实）**：modem（MPSS）自 boot 起**只发 3 个 QRTR 包**：`HELLO`(type=2) + 2×`NEW_SERVER`（0x2b SSCTL inst 0x1202；0x42 SERVREG_NOTIFIER inst 0xb401）—— 用 `qrtr_endpoint_post` **校验前**的 `qrtr_raw` 日志确认（新内核 #617），无任何被校验丢弃的包；之后 40.6s 无 NEW_LOOKUP / 无 DATA → 崩溃 → recover → 重启循环。
- **NS→modem 通路正常**：NS 回 modem `HELLO` + 4×`NEW_SERVER`（0x0e/0x1c/0x40/0x1000），`rpmsg_send` 返回 `rc=0`（`qrtr_tx` 日志带 rc，内核 #616+）。
- **sysmon 无 DATA 属正常**：`ssctl_new_server()` 对 version=2 要求 `instance == ssctl_id`；modem SSCTL `0x1202` → version=2、instance=0x12 == `sm6150_mpss_resource.ssctl_id=0x12` ✓ 被接受（仅 complete 完成量，不发 GET_NAME 请求）。
- **crash_reason 试验**：把 `sm6150_mpss_resource.crash_reason_smem` 从 421 改 423（内核 #618）→ 仍 `fatal error without message` → 421/423 均无消息（modem 未写 crash reason）→ 已回滚 421（内核 #619 / `boot_wifi15.img`，md5 `9c7f73e383c25143fdf365a9b3a2955f`；Image.gz `3805572da24f5a9804f30a3e41295965`；当前设备运行 #619，源码与设备一致）。
- 其他核查：`net/qrtr/af_qrtr.c` 6.6 代码无 EAGAIN-until-HELLO 逻辑（仅 DATA 的 `qrtr_tx_wait` 流控）→ 新补丁「retry announcements on -EAGAIN」不适用；rpmsg 设备中 `SSM_RTR_MODEM_APPS` 在 6.6 无驱动（未绑定，非主线依赖）；SELinux 有 `qipcrtr_socket` avc denied 但 permissive=1。
- 现设备（14:38）：kernel #619 + wifi6.dtb；remoteproc0 `offline`（需手动 `echo start`；auto_boot 因 /system 未挂载时找不到 modem.mdt 而失败）；`/dev/qcom_rmtfs_mem1` 在；图形 60fps/845MHz/桌面正常（fbdump nz=25816）。
- 下一步候选：①验证 AP→modem 数据通路（从 AP 向 modem SSCTL node0:port1 发一个 QMI 请求，看是否回包 —— 若回包则说明 modem RX 正常、其"沉默"是内部原因）；②实现 rmtfs/pd-mapper/tqftp 的真实 QMI 应答（当前占位）；③用 init 脚本在 /system 挂载后自动 start modem + 启动 rmtfs_probe（真正可用 WiFi 需要）；④备选路线 A：USB WiFi dongle。


## 2026-12-16 14:40–14:52 追加：AP→modem DATA 通路验证（成功）
- 方法：`echo stop > /sys/class/remoteproc/remoteproc0/state` → `qcom_q6v5_pas` 优雅关机 → `sysmon_stop()` → `ssctl_request_shutdown()` 发 `SSCTL_SHUTDOWN_REQ`（QMI msg 0x21）。
- dmesg 实测：`333.273307 qrtr_tx: len=40 h=00000001 00000001`（type=1 DATA）→ `rc=0`；`333.273433 qrtr_raw: len=48 b=01 00 00 00 01 00 00 00`（收到 modem DATA）；`333.273470 qrtr_rx: type=1 src=0:1 dst=1:16385 size=14`（modem SSCTL 0:1 → sysmon 客户端 1:16385 的 QMI 响应，14B）；随后 `333.297416 stopped remote processor`（动作 24ms 内完成，modem 及时应答）。
- 结论：**AP↔modem 的 QRTR DATA 通路双向正常，modem 的 QMI 服务端（SSCTL）能响应 AP 请求**；之前只看到 modem 发 HELLO+2×NEW_SERVER，是它自身不发请求（非链路/校验/丢包问题）。40.6s `fatal error without message` 属 modem 固件内部故障（其 WLAN 子系统未起），不是 QRTR/rmtfs 占位应答缺失导致。
- 另据 ginkgo 文档失败时间线：无 rmtfs 时约 40s fatal；"Crash ~50ms after QMI reaches CAP → 看 MSA 是否仍 2MB"；"Stuck waiting for FW_READY → cal_done / CAL_REPORT"。→ 我们连 WLFW 服务都没出现，属更早期。
- 设备现态（14:52）：kernel #619（crash_reason 421）+ wifi6.dtb；modem **offline**（`echo stop` 后优雅关机）；rmtfs_probe 仍在跑；桌面正常、845MHz、frame=1。
- 下一步建议：①现在可再向 modem 的 SSCTL/其它已知服务发 QMI 探针（验证 RX 已证）；②若要继续追 40s fatal，需 modem 侧证据（当下不可见）→ 建议改为先补"真应答"（rmtfs/tftp/pd-mapper 实现）+ init 自启（system 挂载后 start modem & 起 probe），并把 WiFi B 标记为"阻塞，待期"；③或转路线 A（USB dongle）或先做相机 P0。

## 2026-12-16 15:00–15:25 追加：NS 重公告实验 + QRTR/q6v5 代码复核（modem 仍 40.6s 循环）
- **重公告实验**：`kill rmtfs_probe` 后每 ~9s 重启 3 次（每次 4 服务重新注册 → NS 向所有节点 bcast 4× NEW_SERVER）；`qrtr_tx` 增多且 rc=0。modem 行为不变：每周期仍只发 HELLO + 2×NEW_SERVER（SSCTL 0x2b inst 0x1202；SERVREG_NOTIFIER 0x42 inst 0xb401），40.6s 后 `fatal error without message`（1186.159 / 1226.759s，Δ40.599s）。→ 重公告无效果。
- **代码复核**（6.6 树）：
  - `net/qrtr/af_qrtr.c`：`qrtr_bcast_enqueue` 遍历 `qrtr_all_nodes` 克隆发送；`qrtr_node_enqueue` 在 `to->sq_port==QRTR_PORT_CTRL` 时 `dst_node_id=node->nid`；`qrtr_node_assign(node, cb->src_node)` 把 modem 的 src_node=0 也登记（node->nid=0）；`qrtr_tx_wait` 流控仅对 `QRTR_TYPE_DATA`；**无 EAGAIN-until-HELLO 逻辑**（Kaanapali 补丁不适用于本 6.6 代码）。
  - `net/qrtr/ns.c`：`ctrl_cmd_hello`→`say_hello(sq)`+`announce_servers(sq)`（unicast 回 modem）；本地新服务注册→`service_announce_new(&qrtr_ns.bcast_sq, srv)`（bcast）；`ctrl_cmd_new_lookup` 仅本地；`ctrl_cmd_bye` 给本地 server 发 BYE。
  - `drivers/remoteproc/qcom_q6v5.c`：`q6v5_load_state_toggle` 仅在 `qcom,qmp` 存在时发 QMP（无 qmp → 直接 return 0）；`qcom_q6v5_init` 中 `qmp_get` 返回 -ENODEV 视为无 qmp（不报错）。
- **设备快照**（15:23，uptime 23min）：`remoteproc0 state=running`；dmesg `fatal error`=75 条（约 43 次 up）；modem DATA 包仅 1 条（655.465s `qrtr_rx: type=1 src=0:1 dst=1:16385 size=14`，即 14:5x 的 `echo stop` 测试响应）；其余只有 HELLO + 2×NEW_SERVER（每周期 3 包）；无 wlan0、`/sys/class/ieee80211` 空。
- **结论（当前）**：AP↔modem QRTR 双向通路正常；modem 的 WLAN 子系统（MODEMUW.JSN 中 `wlan_pd`：services kernel/elf_loader、tms/servreg、wlan/fw）未启动；modem 不主动向 rmtfs/pd-mapper/tqftpserv 发任何 QMI 请求；40.6s `fatal error without message` 是 modem 固件自身崩溃（无 crash reason 可读，crash_reason_smem 421/423 均试过）。
- **继续方向（未验证假设）**：
  1. modem 可能在等某个 PDR/servreg 响应才启动 wlan_pd（当前 rmtfs_probe 为占位、不回包；modem 也未发请求）；
  2. 补齐 `/system/lib/firmware` 的 JSN/MCFG 文件（MODEMR.JSN、MODEMUW.JSN、MODEM_PR/MCFG 当前未拷，只拷了 modem.mdt+modem.b*）；或 `auto_boot=false`/更晚启动/对照 ginkgo PAS DT 属性（power-domains、qcom,qmp、interconnects）；
  3. 实现真实 rmtfs/tqftpserv/pd-mapper 应答（QMI 协议手写）再观察 modem 是否开始查询；
  4. 备选：路线 A USB WiFi dongle；或暂停 WiFi 转相机 P0。
- 设备当前运行：kernel #619 + wifi6.dtb（14:31）+ `/vendor/bin/ohos_splashprep.sh` 含 wifi_boot 自启（modem start + rmtfs_probe，~20s）；rbd 图形 60fps/845MHz 正常。

## 2026-12-16 15:20–16:30 追加：pd-mapper/vmid 新线索（未验证）
- 复跑：重启 rmtfs_probe（之前重公告实验的 loop 结束时被 kill）→ 4 服务重新注册（0xe/0x1c/0x40/0x1000 @16386–16389）；modem 仍只发 HELLO + 2×NEW_SERVER，45s 内无 DATA/lookup；40.6s fatal 循环（1795.087 / 1835.694 … Δ40.60s）。
- 排查可见性：`/sys/kernel/debug/remoteproc/remoteproc0/`：coredump=disabled、crash 读失败（Invalid argument）、resource_table 无；`/sys/fs/pstore` 仅 console-ramoops-0（AP 的）；GPT 的 minidump/logdump/rawdump（p79/p80/p81）头部全 0 → modem 侧无 crash dump 可读。
- **新线索（web）**：
  1. ginkgo 文档 §5.1–5.2 原文：`PAS defaults to auto_boot=false. Without rmtfs, Hexagon fatals about 40 s after boot, and WLFW never appears.` / `§5.2 Start MPSS without rmtfs: crash after ~40 s: &remoteproc_mpss + ginkgo-start-mpss.sh is not enough. ginkgo DTS must keep: rmtfs_mem@89b01000 2 MB qcom,client-id = <1> qcom,vmid = MSS_MSA + NAV` → **我们当前 DT 的 rmtfs_mem 只有 qcom,vmid=<0x0f>（MSS_MSA）；试过 `<0x0f 0x2b>` 时 qcom_scm_assign_mem 返回 -EINVAL（assign memory failed）后回滚**。NAV(0x2b) 可能才是 modem 访问 NV 所需。
  2. 2026-09 LKML: `[PATCH] remoteproc: qcom_common: load pd_mapper before booting the DSP` —— mainline 已有**内核内 qcom_pd_mapper**（drivers/soc/qcom/qcom_pd_mapper.c，SERVREG_LOCATOR 0x40，SERVREG_QMI_VERSION 0x101）；"firmware may attempt to access the PD Mapper service before it is ready → firmware crashes or watchdog timeouts"。我们 6.6 树无 qcom_pd_mapper.c，只有 pdr_interface.c（CONFIG_QCOM_PDR_HELPERS=m 未装模块）→ **AP 侧实际没有可应答的 pd-mapper 服务**（rmtfs_probe 的 0x40 只注册不应答）。
  3. XDA nabu 经验：WiFi 需 4 个服务 qrtr-ns/rmtfs/pd-mapper/tqftpserv 全enable；lore 帖子：`wlanmdsp.mbn` 要放在 modem.mbn 同目录（我们已放 /system/lib/firmware/wlanmdsp.mbn）。
- 下一步候选：①修 vmid（0x0f + 0x2b）为何 -EINVAL（查 QCOM_SCM_VMID_NAV/assign_mem 约束或 sm6150 对应 vmid）；②实现最小可用的 pd-mapper（SERVREG_LOCATOR 0x40）QMI 应答（照 qcom_pd_mapper.c + 本机 MODEMR/MODEMUW.JSN 的 domain/service 映射）+ tqftpserv/rmtfs 真应答；③观察 modem 是否在服务可应答后停止 40s fatal。
- 设备现态（16:30）：kernel #619 + wifi6.dtb；rmtfs_probe 5971 在跑；modem running（40.6s 循环，fatal≈92）；图形 60fps 正常。

## 2026-12-16 15:30–16:05 追加：vmid NAV 试验（-EINVAL）+ 回滚（结论：rmtfs_mem 非 40s fatal 直接原因）
- **试验**：`boot_wifi16.img`（md5 `7727b3ebb24baaf2a93526043437d9c4`）= kernel #619 + wifi7.dtb（rmtfs_mem `qcom,vmid = <0x0f 0x2b>` = MSS_MSA+NAV，ginkgo 要求）→ 开机 dmesg：
  `[0.341114] qcom_scm firmware:scm: Assign memory protection call failed -22`
  `[0.341152] qcom_rmtfs_mem 89b00000.memory: assign memory failed`
  `[0.341419] qcom_rmtfs_mem: probe of 89b00000.memory failed with error -22`
  → **本机 TZ 拒绝 NAV(0x2b) 的 assign**（SCM 返回 -22=EINVAL）→ 无 `/dev/qcom_rmtfs_mem1`。
- **对照**：rmtfs_mem probe 失败（无 rmtfs_mem 设备）时 modem 行为与有设备时一致：每 40.6s `fatal error without message` + 自动 recover（59.98/100.58/141.16/181.76/222.36/262.93/384.76/425.37/465.96/506.57/547.18 …）→ **rmtfs_mem 设备/vmid 不是 40s fatal 的直接原因**。
- **回滚**：`boot_wifi17.img`（md5 `3395cf196c55d222325e375f0e92229f`）= kernel #619 + wifi6.dtb（vmid `<0x0f>`）→ 刷 p76 重启 → `/dev/qcom_rmtfs_mem1` 回来；uptime 2min 时 RS 1523、launcher 1771、systemui 2109、rmtfs_probe 1491；modem running（40.6s 循环持续）。
- **复核**：当前 boot 每周期 `qrtr_raw` 3 包（HELLO type=2 + 2× NEW_SERVER type=4），4 周期共 12 行；`qrtr_tx` 每周期 5 包（HELLO 回复 + 4× NEW_SERVER 公告，rc=0，日志双行共 40 行）→ NS→modem 公告确实发出；modem 仍无 lookup(10)/DATA(1)。
- 结论/下一步：40s fatal 在 modem 固件内部（WLAN 子系统未起）。可选：①暂停 WiFi-B（已投入约 3h，收益不确定），转相机 P0 / 外设；②诊断 TZ 对 VMID 的约束（试 `<0x0f 0x18>` 等组合，看 SCM 是否接受 2 个 dest）；③继续则需要真实 pd-mapper(0x40)/tqftp(0x1000)/rmtfs(0x0e) 应答实现后再试。
- 设备状态（16:05）：kernel #619 + wifi6.dtb；modem running（40.6s 循环）；rmtfs_probe 1491；图形 60fps/845MHz；`/etc/unirender.config`=ENABLED_FOR_ALL，frame=1。

## 2026-12-16 16:00–16:40 追加：原厂刷机包 WiFi 驱动栈勘察（用户：“这个手机不是wifi7吧，看看原厂刷机包的驱动”）

**确认：Redmi Note 7 Pro（violet/SM6150）不是 Wi‑Fi 7，是 WCN3990 Wi‑Fi 5（2x2 802.11ac）。** 之前 DT 文件 `wifi7.dtb` 只是“第 7 版 DT”的编号。

原厂（Android 9 4.14.81）WiFi 栈：
- 内核内置：`icnss`（`qcom,icnss@18800000`，QMI WLFW 客户端：MSA mem info / MSA ready / ini sync / FW ready / MSA Ready / Athdiag / FW SSR）+ `qcom_smem`/`smp2p`；**无 ath10k**（字符串计数 0）。`wlan_msa_region@93300000` 1MB（`removed-dma-pool`, no-map）。
- Host 驱动：树外 `qcacld-3.0` = `/vendor/lib/modules/qca_cld3_wlan.ko`（13,188,198 B，签名，vermagic `4.14.81-perf+ aarch64`；`nm -u` 含 `__icnss_register_driver`+`cfg80211_*`）；`init.target.rc:143 insmod`；`setprop wifi.interface wlan0`。另有 WiGig 的 wil6210/mpq-*（与本机无关）。
- 固件在 modem 分区（`/vendor/firmware_mnt` = p82 vfat）：`wlanmdsp.mbn`（2019 原厂 **3,780,256 B**；2021 版 3,694,580 B）、`bdwlan.bin`+`bdwlan.*` ~30 个各 26,328 B。`modem.mdt`（9,100 B）字符串**不含** wlan/wlanmdsp 引用。
- 配置：`vendor/etc/wifi/WCNSS_qcom_cfg.ini` 13,824 B、`aoa_cldb_*.bin`、`fstman.ini`、`icm.conf`；`firmware/wlan/qca_cld/` 仅符号链接。
- 用户态守护进程（`vendor/bin`，Android aarch64，依赖 QMI 库）：**`rmt_storage`**（69,704 B，= rmtfs）、**`tftp_server`**（136,672 B）、**`pd-mapper`**（69,072 B）、`cnss-daemon`、`wcnss_filter`、`athdiag`；`lib64/libqmi*.so` 等。`init.qcom.rc` 起 rmt_storage/tftp_server（class core），`init.target.rc` 起 pd-mapper。
- 原厂 rmtfs 共享内存节点：`qcom,rmtfs_sharedmem@0`（`compatible="qcom,sharedmem-uio"`，`reg=<0x0 0x200000>`，`qcom,client-id=<1>`，`qcom,guard-memory`）。
- `build.prop`：`ro.wlan.chip=39xx`、`ro.wlan.mimo=1`；无 wifi6/7 属性。

**对我们 mainline 路线的含义**：架构完全一致 —— mainline `ath10k_snoc`+`ath10k_qmi` 扮演 icnss 角色；WLAN DSP 仍在 modem(MPSS) 里；AP 侧同样需要 rmtfs/pd-mapper/tqftp 三件套（= 原厂 rmt_storage/tftp_server/pd-mapper）。当前 `rmtfs_probe` 只是注册+简单应答，而 modem 尚未发任何 QMI 请求（只在每周期发 HELLO + 2×NEW_SERVER：0x2b SSCTL / 0x42 SERVREG_NOTIFIER 0xb401），40.6s 后 fatal → **下一步候选**：① 从上游/PMOS 源码编译真正的 `rmtfs` + `pd-mapper` + `tqftpserv`（aarch64 静态）替换 rmtfs_probe；② 试内核内建 `qcom_pd_mapper`；③ 继续对比原厂 2019 `wlanmdsp.mbn` 与 2021 版差异。

## 2026-12-16 17:16–18:05 重大进展：pd-mapper 补齐 → WLFW/WLAN 固件起来；board-2.bin/firmware-5.bin 通过；HTC 连接超时

### 结论（本阶段）
1. **40s fatal 真因确认并解决**：modem 需要 rmtfs(服务 14 **实例 1**；rmtfs_probe 用实例 0 时 modem 从不发请求) + tqftpserv(/readwrite 可写、/readonly/firmware/image 映射) + `/dev/disk/by-partlabel` 链接（modemst1→mmcblk0p64, modemst2→65, fsc→14, fsg→62）。修好后 modem 稳定运行、无 fatal 循环。
2. **pd-mapper 是 WLAN 起来的关键**（Alpine 无此包 → 用 Debian arm64 包 + glibc 运行时）：
   - Debian `protection-domain-mapper_1.1-1_arm64.deb`；运行集 `/data/pdm/bin/pd-mapper` + `/data/pdm/lib/{ld-linux-aarch64.so.1,libc.so.6,liblzma.so.5.8.1,libqrtr.so.1.2}`。
   - 把 `/mnt/mm/image/*.jsn`（adspr/adsps/adspua/cdspr/modemr/modemuw）拷到 `/system/lib/firmware/`。
   - 启动 pd-mapper 后 2 秒：`ath10k_snoc 18800000.wifi: qmi chip_id 0x140 chip_family 0x4002 board_id 0xff soc_id 0x40670000` + `fw_version 0x301582eb ... WLAN.HL.3.0.1-00747-QCAHLSWMTPLZ-1.340456.1.355031.1` → **WLFW(0x45) 出现、WLAN 固件（modem 经 TFTP 加载 wlanmdsp.mbn）运行**。
3. **board-2.bin**：WCN3990 走 API-2（无 board.bin 路径）。自构造：magic `QCA-ATH10K-BOARD\0`（对齐 20B）+ 顶层 IE id=0（len=26384 含子 IE）+ 子 IE0 name `bus=snoc,qmi-board-id=ff,qmi-chip-id=140`(40B) + 子 IE1 data=`/mnt/mm/image/bdwlan.bin`(26328B, md5 edaf99ab81d6533382cb89ac9b236699)。**外层 IE len 必须包含子 IE 头+数据**（写 56 时内核报 `invalid length for board ie_id ...`）。前缀文件 `/root/b2prefix.bin`(84B)/`b2prefix.b64`，设备端 `cat /data/b2p.bin /data/bdw.bin > .../board-2.bin`（26412B, md5 343eaab186b3fd70d2eea509349c59dd）。
4. **firmware-5.bin**（60B，linux-firmware 官方，取自 Debian `firmware-atheros_20261019-1_all.deb`，md5 d16e3444f68ee48c548a891b9f9279e1）→ `firmware ver api 5 features wowlan,mgmt-tx-by-reference,non-bmi crc32 b3d4b790` 解析通过。
5. **当前卡点**：`failed to receive control response completion, polling..` → `ctl_resp never came in (-110)` → `failed to connect to HTC: -110` → `could not init core (-110)`；随后 OHOS watchdog_service 重启/exit、~10s 后 `mmc0: sdhci: Timeout` → 设备重启（console-ramoops 有 HTC 失败后的 Workqueue dump `ath10k_htc_stop_hl/ath10k_htt_tx_free/ath10k_core_start/ath10k_core_register_work`）。无 wlan0（仅 lo）。

### 设备上已持久化
- `/system/lib/firmware/`: modem.mdt+modem.b0x+wlanmdsp.mbn(stock) + `*.jsn`×6 + `ath10k/WCN3990/hw1.0/{board-2.bin 26412B, board.bin 26328B, firmware-5.bin 60B}`。
- `/data/`: `alpine_root/`（musl rmtfs 1.3/tqftpserv 1.3/qrtr-lookup + libqrtr/libudev/libzstd）、`pdm/`、`wifi_up.sh`（remount rw、mkdir /mnt/mm 挂载、by-partlabel、rmtfs -P -r -v、tqftpserv -d、pd-mapper）、`bdw.bin`、`b2p.bin`、`rb.sh`。
- `/vendor/bin/ohos_splashprep.sh`(v31)、`#619` kernel + wifi6.dtb。

### 下一步（HTC -110）
- 开动态调试 `echo 'module ath10k +p' > /sys/kernel/debug/dynamic_debug/control` 看 QMI 阶段（host_cap/msa_ready/bdf_dnld/cal_report）。
- 对照 mainline wcn3990 节点：缺 `clocks/clock-names`（cxo_ref_clk_pin、qdss）与 `iommus = <&apps_smmu 0x640 0x1>`（可能影响 CE/HTC DMA/时钟）。
- 试官方 linux-firmware `board-2.bin`（`bus=snoc,qmi-board-id=ff` fallback2 条目）替代自拼 bdwlan.bin。
- 排查重启：HTC 失败路径的 Workqueue dump + mmc0 超时是否相关。

## 2026-12-16 18:10–18:30 调试日志捕获：HTC target-ready 未到（-110）+ 失败后系统 wedged

**关键发现（debug_mask=0xffffffff 打开 ATH10K_DBG_BOOT/SNOC/HTC/QMI，dmesg 快照 /data/athlog.txt / /data/dm.txt，崩溃后从 pstore/console-ramoops-0 取证）：**
- WCN3990 FW 启动链路全通：`wifi fw qmi service found` → host capability → MSA mem info（0x93300000: 0x4000 flag1；0x93304000: 0x1fc000 flag0）→ msa ready → chip_id 0x140/chip_family 0x4002/board_id 0xff/soc_id 0x40670000，fw_version 0x301582eb `WLAN.HL.3.0.1-00747-QCAHLSWMTPLZ-1.340456.1.355031.1`（2020-12-11）→ board-2.bin API2 命中 `bus=snoc,qmi-board-id=ff,qmi-chip-id=140` → bdf download ok → cal report ok → `qmi fw ready event Received` → wlan enable（mode 0, config 0x94188087）→ `boot htc service 'Control' eid 0 TX flow control disabled` → `boot hif start`。
- 卡点：随后 `ath10k_htc_wait_target` 等不到 HTC target-ready：1s 超时 → 打 "failed to receive control response completion, polling.." → 对 12 个 CE 轮询 `snoc hif send complete check`（无任何 rx 完成的 debug 行）→ 再 1s 后 `ctl_resp never came in (-110)` → `failed to connect to HTC: -110` → `boot hif stop` + Workqueue 栈（ath10k_htc_stop_hl / ath10k_htt_tx_free / ath10k_core_start / ath10k_core_register_work）。
- 失败后系统自毁：~8s 后（~101.85s）`mmc0: sdhci` 命令超时（Cmd 0x193a / 0xc1b，Resp 全 0）→ 112.1s "Timeout waiting for hardware interrupt" + SDHCI 寄存器 dump → 设备复位重启（2 次调试启动均复现，位于 HTC 失败后 8–20s）。ramoops 尾部有乱码字节（疑似内存/总线异常）。
- 判断：故障已收窄到 **HTC/CE 数据路径**（WLAN FW 已运行、QMI 正常、HTC ready 消息没送到或被 CE 收不到）。候选原因：CE ring 的 DMA 地址/中断（MSI SPI 414–425，DT 有 12 个 msi0..11）、SMMU/iommu 配置（mainline SM4250 qrb4210 的 wcn3990 节点带 `iommus = <&apps_smmu 0x1a0 0x1>` 与 `qcom,msa-fixed-perm`；本机 stock icnss 曾带 `iommus=<&apps_smmu 0x1640 0x1>` + `qcom,smmu-s1-bypass`，我们的 DT 两者都没带）、或 FW/board 与 ath10k 期望不匹配。
- 工具教训：`dmesg > tmp && mv`（原子改名）才能保住崩溃前最后一次快照（直接 `>` 截断会丢）；`sed` 过滤后写小文件（/qcom/ 过滤会捞到 123KB 启动噪声，应只过滤 /ath10k/）；console-ramoops-0 在重启后约 1–3 分钟内仍在（要立刻读），但新启动的 dmesg 会逐渐覆盖它；`seq` 在设备上不存在（用 while+i 自增）；`pidof a b c` 多参数在 toybox 上输出异常（单进程用 `pidof x`）。
- 设备恢复：上述实验后设备已重启为正常状态（无 rmtfs/tqftpserv/pd-mapper 自启，modem 40s fatal 循环，图 60fps/845MHz 正常；`sh /data/wifi_up.sh` 手动拉起服务 → modem 稳定 + WLFW/WLAN FW/board/firmware 全通 → HTC -110 → ~10s 后重启）。

## 2026-12-16 18:30–18:55 iommus DT 试验：主线的 SMMU 不可用（-19），HTC 失败不变

- 复核 SMMU：设备 DT 的 apps-smmu 节点 `compatible = "qcom,qsmmu-v500"`（vendor 驱动风格）；mainline `arm-smmu`/`arm-smmu-qcom` 不匹配该 compatible（只匹配 arm,smmu-v2 / qcom,sm8150-smmu-500 等）→ 该 SMMU 从不 probe。`/sys/class/iommu` 只有 `smmu.0x00000000050a0000`（其他 SMMU）；dmesg 无 apps_smmu/15000000 的 probe 行；内核 .config 里 CONFIG_ARM_SMMU=y、CONFIG_ARM_SMMU_QCOM=y 但没有 qsmmu-v500 支持。
- 试验：`dtb_wifi8.dts` = wifi6.dts + `iommus = <0x38 0x1640 0x01>`（stock icnss 的 SID；ginkgo 主线的同类节点用 SID 0x80，qcm2290 用 0x1a0）→ `wifi8.dtb`（md5 7382cba6c2ff19a647434cbd401b7f2c）→ `boot_wifi18.img`（md5 79869ed34a78b864cbf4270c9d39d4f9）→ 刷 p76 → 重启。
  - 启动日志：`iommu: VKI init: 18800000.wifi dev_iommu ok` / `arm-smmu: VSMU probe: 18800000.wifi no arm-smmu ops` / `iommu: VKI init: 18800000.wifi probe_device FAIL ret=-19`（ENODEV）；13.8s 后 `ath10k_snoc 18800000.wifi: deferred probe timeout, ignoring dependency`；之后 ath10k_snoc 仍绑定（无 IOMMU 直通 DMA）。
  - 行为与 wifi6 完全一致：wifi_up.sh → QMI → FW → HTC ready 等不到（-110）→ ~10–15s 后 mmc0 sdhci 超时崩溃重启；ramoops 中仍无 `rx ce pipe`（CE 无 RX 完成）。
- 回滚：`cat /data/boot_wifi17.img > /dev/block/mmcblk0p76` 重启 → 恢复；`/proc/device-tree/soc/wifi@18800000/iommus` 已无。
- 结论：单加 iommus 不能解决 HTC -110（既没有可用的 SMMU provider，DMA 仍直通）。若坚持 SMMU 方向需移植 vendor qsmmu-v500 驱动或重写 apps-smmu 节点为 arm-smmu 可识别格式（风险大、工作量大）。
- 待查方向（未变）：HTC target-ready 未到的真因——CE 配置/pipe 映射、MSI 轮询、FW 侧初始化要求；参考 ginkgo 文档 L1–L3。
- 设备当前：boot_wifi17（#619 + wifi6.dtb，无 iommus），uptime 1–2min，RS 1558，remoteproc running，图 60fps/845MHz 正常。

## 2026-12-16 19:00–19:40 wlanmdsp 版本试验（HL.2.0 / HL.3.3.7）+ 回滚

- **firmware-5.bin 解析确认**：`ath10k_core_fetch_firmware_api_n` 对 IE 数据做 `ALIGN(ie_len,4)`（features len=3 后有 1 字节 pad 0x77）→ 60B 文件解析正常：IE1 ts=0x5bbee4a4；IE2 features=0x000c0040（bits 6,18,19）；IE5 wmi_op_version=4；IE6 htt_op_version=3；`ATH10K_FW_FEATURE_NON_BMI` 已置位 → 不需要 FW_IMAGE IE。先前“错位”判断作废。
- **试验 A：HL.2.0-01387**（linux-firmware generic，md5 `259b4f9e4aef57a5051f27a201653262`，3,725,044B）
  - modem 经 TQFTP 读 `/readonly/vendor/firmware_mnt/image/wlanmdsp.mbn` rsize 3725044（确认加载新固件）；
  - 失败形态改变：`qcom_q6v5_pas 4080000.qcom,mss: fatal error received: dog_virtual_root.c:92:User-PD grace timer expired for wlan_process (ASID: 1)`（modem 的 WLAN PD 未在宽限期内就绪）→ `glink-edge: intent request timed out` → `can't start rproc -110`；无任何 ath10k 输出（没到 HTC）。
- **试验 B：HL.3.3.7.c2-00931**（qcm2290，md5 `c04d36b9391d2b20bd8d5c0998a78d25`，3,828,228B + qcm2290 firmware-5.bin md5 `da9fbaf8ebccaeac3bbcc9ba828d756f`）：同样 `User-PD grace timer expired for wlan_process (ASID: 1)`（181.67s）→ `start timed out`（197.3s）→ modem offline。
- **结论**：本机 modem FW 只接受 **stock HL.3.0.1**（能走到 QMI FW ready）；其他 wlanmdsp 版本会让 WLAN PD 起不来（modem grace timer 杀）。HTC -110 只能在 stock HL.3.0.1 上复现。
- **已回滚**：wlanmdsp=stock（md5 `9fa27c8d6513862bc8470a7da0672de1`，取自 `/mnt/mm/image/wlanmdsp.mbn`）、firmware-5.bin=generic（md5 `d16e3444f68ee48c548a891b9f9279e1`）；重启后：uptime 1min、remoteproc running、RS 1579、launcher 1802、systemui 2082、845MHz、frame=1、仅 lo。
- **可观测性教训**：dmesg 环因 qrtr_raw/qrtr_tx 调试 + audit 刷屏增长极快（~160s 即 8 万行/19MB）→ 抓 ath10k 现场须在 wifi_up 后立即 `dmesg | sed -n "/ath10k/p;/wcn/p;/htc/p"`；devq 单条命令里带多个长 sleep 会超时（>80s），应分步。
- **下一步建议**：a) 继续 HTC -110（更强可观测：atheros debug_mask=0xffffffff 启动即生效、核对 CE/HTC 控制 pipe 与 HL.3.0.1 的匹配、FW ready 后 FW 是否在等 host 某个动作）；b) 转相机 P0；c) 暂停。
