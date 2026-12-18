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

---

## 2026-12-16 19:40–20:20 追加：HTC -110 现场全文 + 三项失败实验（已回滚 wifi19）

**完整现场（pstore console-ramoops-0，ath5.log 97 行）**：
QMI 链路全通：WLFW service found → host_cap → msa mem region0 `0x93300000/0x4000 flag=1(secure)`、region1 `0x93304000/0x1fc000 flag=0`（共 2MB，与 DT `wlan_msa_region@93300000` 2MB 一致）→ msa ready → chip_id `0x140` / family `0x4002` / board_id `0xff` / soc_id `0x40670000` → fw_version `0x301582eb` `WLAN.HL.3.0.1-00747` → boardname `bus=snoc,qmi-board-id=ff,qmi-chip-id=140` → board api 2 → bdf download、cal report completed → **fw ready event → wlan mode 0 → qmi config → wlan mode req 0** → CE rings（CE0 src16、CE1 dest512、CE2 dest64、CE3 src32、CE4 src2048、CE5 dest512、CE7 src2/dest2、CE8 dest128、CE9/10/11 dest512）→ `firmware-6.bin -2` → `firmware-5.bin`（features 6/18/19，WMI op 4、HTT op 3）→ `boot htc service 'Control' ul pipe 0 dl pipe 2 eid 0 ready` → `htt rx ring size 2048 fill_level 2047` → **`boot hif start`** → 之后 FW 从不写任何 CE dest ring（无 `snoc rx ce pipe`）→ 超时 → poll 12× `snoc hif send complete check` → `ctl_resp never came in (-110)` → `failed to connect to HTC: -110` → WARNING `__flush_work`（ath10k_htc_stop_hl←ath10k_htt_tx_free←ath10k_core_start）→ `could not init core (-110)`。

**实验记录（均无效，已回滚）**：
1. `#620`：`htc.h` `ATH10K_HTC_WAIT_TIMEOUT_HZ` 1s→5s → `boot hif start` 129.53 → 134.62 超时 → 139.74 才 `ctl_resp never came in` → 仍 -110 ⇒ **不是等得不够久**。
2. `wifi8.dtb`：加 `iommus = <0x38 0x1640 0x01>`（stock icnss 的 SID）→ apps-smmu 是 `qcom,qsmmu-v500` 不被 mainline arm-smmu 认 → `iommu_probe_device FAIL -19`、deferred probe timeout → 设备无 IOMMU，行为同 wifi6。**注意：这不说明 SMMU 不重要**，只说明该 iommus 没生效。
3. `wifi9.dtb`：加 `qcom,msa-fixed-perm`（跳过 SCM assign MSA 权限）→ cal report 后 11ms **FW 崩**（`received modem crashed event`→`firmware crashed!`），随后 modem 反复 crashed→running 循环 ⇒ 本机 MSA 权限**不是** bootloader 固定的，必须由 HLOS 做 SCM assign；去掉它更糟。

**对照**：mainline sm6115/qcm2290 的 wcn3990 节点 = `iommus = <&apps_smmu 0x1a0 0x1>` + `qcom,msa-fixed-perm`（不同平台、权限由 TZ 固定）；本机 vendor icnss = `iommus = <0x30 0x240 0x1>` + `qcom,smmu-s1-bypass` + `qcom,wlan-msa-memory = <0x100000>` + `qcom,wlan-msa-fixed-region = <0xb6>`（无 msa-fixed-perm）。

**已核实**：`ath10k_ce_base_address(ar, ce_id) = CE0 + (CE1-CE0)*id`；WCN3990 走 `ce_64_ops`（src/dest ring base hi 寄存器有写）；ring 初始化正常。

**当前状态（20:17）**：设备 = `boot_wifi19.img`（**#620 kernel + wifi6.dtb**，`vmid=<0x0f>`、无 iommus/msa-fixed-perm）；启动正常（RS 1579、launcher 1811、systemui 2116、modem running、无 wifi0）。备份：`/root/htc.h.bak`、`/root/boot_wifi*.img`、`/root/bootwork/dtb_wifi{6..9}.dts`。**KERNEL 现已非 #619，为 #620（仅 htc.h 超时差异）**。

**未验证假设 / 下一步**：a) 找同 FW 版本（HL.3.0.x）的可用 mainline WCN3990 日志对照；b) 把 apps-smmu 做通（qsmmu-v500 支持或改写 arm-smmu 节点，工作量大）；c) HL.2.0 wlanmdsp 之前试过 → WLAN PD grace timer 更早崩（不推荐）；d) 试 qcm2290/qrb4210 的 `wlanmdsp.mbn`（HL.3.3.7）；e) 检查 WCN 侧 DDR/CE 访问（SMMU 缺失下 FW 无法访问 CE ring 的可能）。

## 2026-12-16 20:17–20:30 追加：qcm2290 固件（HL.3.3.7）试验 —— 负，已回滚原厂 HL.3.0.1

- 来源：linux-firmware 2026-09（/root/lf2）`ath10k/WCN3990/hw1.0/qcm2290/`：`wlanmdsp.mbn`（3,828,228 B，md5 `c04d36b9391d2b20bd8d5c0998a78d25`）+ `firmware-5.bin`（60 B，md5 `da9fbaf8ebccaeac3bbcc9ba828d756f`，features `40 00 1c`/`fce4b865`/wmi 4/htt 3）；qrb4210 为符号链接。
- 安装到 3 处 wlanmdsp + `/system/lib/firmware/ath10k/WCN3990/hw1.0/firmware-5.bin`，reboot，`debug_mask=0x00300024` + `sh /data/wifi_up.sh` → **与 HL.2.0 同症状**：`fatal error received: dog_virtual_root.c:92:User-PD grace timer expired for wlan_process (ASID: 1)`（123.787）→ modem crash/offline/starting 循环；ath10k 无 fw ready。⇒ modem 的 WLAN PD 只接受原厂 HL.3.0.1 wlanmdsp，换 wlanmdsp 路线不可行。
- 回滚：从 p82 image 恢复原厂 `wlanmdsp.mbn`（md5 `9fa27c8d6513862bc8470a7da0672de1`）到 `/system/lib/firmware/`、`/readonly/vendor/firmware_mnt/image/`、`/readonly/firmware/image/`；firmware-5.bin 恢复通用（`d16e3444f68ee48c548a891b9f9279e1`，/data/fw5_gen.b64）；reboot。
- 现状（20:27）：`boot_wifi19`（#620 kernel + wifi6.dtb，无 iommus/msa-fixed-perm）、`vmid=<0x0f>`；uptime 1 min、RS 1584、launcher 1830、systemui 2125、modem running、net 仅 lo；wlanmdsp=HL.3.0.1、firmware-5=generic（60 B）。
- 排除清单（HTC -110）：非超时（1s/5s 同）；非 iommus 单点（apps-smmu qsmmu-v500 不被 mainline arm-smmu 识别，iommu 未生效）；非 msa-fixed-perm（跳过 assign 使 FW 崩）；非 wlanmdsp 版本（HL.2.0/HL.3.3.7 使 WLAN PD 早死）。


## 2026-12-17 09:45–10:05 追加：vdd-cx-mx（pm6150_l9）调到原厂 640mV —— 无效

- 背景：DT `regulators-0/ldo9`（= pm6150_l9，wifi 的 `vdd-0.8-cx-mx-supply`）mainline 落在 min 400mV；原厂 icnss 有 `qcom,vdd-cx-mx-config = <0x9c400 0x9c400>`（= 640mV）。mainline sc7180-idp 对应 `vreg_l9a_0p6` 范围 488000–800000，wcn3990 节点 `vdd-0.8-cx-mx-supply` 接它。
- 实验：由 `wifi6.dts` 复制 `wifi10.dts`，改 `ldo9` `regulator-min/max-microvolt = 0x9c400`（640000）→ `dtc` → `wifi10.dtb` → `pack_boot.py Image.gz wifi10.dtb ramdisk_rev400.img cmdline_rev400.txt wifi21 /root/boot_wifi21.img`（md5 `753878db1c8654be18505a79137d8a53`；内核 = #620，`6.6.22-gpucctest-ga500e63cb5db-dirty` 19:57:53）→ `cat > /dev/block/mmcblk0p76; sync` → `sh /data/rb.sh` → `usbipd attach --wsl --busid 1-1`。
- 结果：`regulator_summary`：`pm6150_l9 640mV (min 640 max 640)` ✓；`debug_mask=0x00300024` + `sh /data/wifi_up.sh`：QMI 流程照旧成功（chip_id 0x140、fw_version 0x301582eb / HL.3.0.1-00747、board-2.bin ok、fw ready received），**仍然 `ctl_resp never came in (-110)`**（hif start 后 5.1s 无 `snoc rx ce pipe` / `Target ready`）→ 随后 `mmc0 sdhci: Timeout waiting for hardware interrupt` + 系统重启（与之前相同）。
- 结论：**cx-mx 供电 400mV→640mV 不是 HTC -110 的原因**。当前设备 DT = `wifi10.dtb`（ldo9=640mV、vmid `<0x0f>`、无 iommus/msa-fixed-perm），内核 #620。
- 已排除清单（HTC -110）：超时太短（#620 已 5s）、iommus 单加（arm-smmu 不认 qsmmu-v500）、msa-fixed-perm、wlanmdsp 版本（HL.2.0 / HL.3.3.7 均让 wlan_process 早死）、qcm2290 固件、MSA 大小（2MB 为原厂 rev400 布局）、cx-mx 电压。


## 2026-12-17 10:00–10:35 CE2 写指针探针 + mem=2G：FW 从未写 CE2 dest ring；排除 >4GB DMA 假设

- **探针**（内核 #621/#622）：
  - `ath10k/ce.c` `_ath10k_ce_completed_recv_next_nolock_64`（WCN3990 用 `ce_64_ops`；第一次误打在 32 位版 `_ath10k_ce_completed_recv_next_nolock`，白打一次）加 `ce[12] recv probe64: sw,hw_wr,nbytes,addr`；
  - `ath10k/snoc.c` `ath10k_snoc_hif_start` 在 `rx_post` 后加 `hif_start after rx_post: ce2 sw wr nentries ring`。
- **实验镜像**：boot_wifi23（#621，仅 snoc 探针）、boot_wifi24（#622，含 recv 探针）= 内核 Image.gz + wifi10.dtb（ldo9 640mV）+ cmdline_rev400.txt；mem=2G 版 = boot_wifi25（#622 + wifi10.dtb + cmdline 加 `mem=2G`，MemTotal 1.66GB）。
- **结果**（pstore console-ramoops-0，debug_mask=0x00300024）：
  - `hif_start after rx_post: ce2 sw=0 wr=63 nentries=64 ring=ffff800081425000` → host 已 post 63/64 个 rx buffer；
  - poll 时：`ce1 recv probe64: sw=0 hw_wr=511 nbytes=0 addr=12f9e76c0`（CE1=HTT+HTC ctrl，512 项，post 511）、`ce2 recv probe64: sw=0 hw_wr=63 nbytes=0 addr=15c2650c0` → **`hw_wr` 寄存器只是 host 的 write_index（post 数），不是 FW 进度；descriptor nbytes=0 ⇒ FW 从未写任何 entry**；
  - QMI 全通（…→ fw ready → `qmi wlan mode req completed: 0`），5s 后 `ctl_resp never came in (-110)` → 8–20s 后 mmc0 sdhci 超时 → 重启。
  - mem=2G 下 CE2 buffer 地址变成 `e1d750c0`（<4GB），仍 `nbytes=0`、无 Target ready → **排除 >4GB DMA / 32 位地址限制假设**。
- **结论**：CE ring post 正常（wr=63/511）、CE 寄存器可读写；FW 收到 wlan_enable(mission) 后无任何 CE 写动作、无 HTC ready；HS 侧（QMI）正常。剩余候选：① WLAN/CE 物理 DMA 被 SMMU/TZ 拦住（mainline 无 qsmmu-v500 支持，TZ 对 WLAN SID 的 SMMU 状态未知）；② FW 内部 init 在 HTC 之前挂住（BDF/CAL 内容？）；③ 其他平台差异（clocks/interconnect）。
- **回滚**：已刷回 boot_wifi17（#619 + wifi6.dtb + 原 cmdline，md5 `3395cf196c55d222325e375f0e92229f`）；8GB、845MHz、RS/launcher/systemui 正常。
- 文件：`/root/boot_wifi23..25.img`、`/root/bootwork/cmdline_mem2g.txt`；探针源码带 `XPROBE`/`XPROBE64` 注释（ce.c/snoc.c）。


## 2026-12-17 10:36–10:55 DT 平台属性对照（clocks/interconnect）+ SMMU 可行性评估

- **mainline WCN3990 节点都没有 clocks/interconnects/resets**（sc7180.dtsi `wifi@18800000`、sm6115.dtsi `wifi@c800000`：只有 reg(membase)、interrupts、memory-region、iommus、qcom,msa-fixed-perm）；`ath10k_snoc` 驱动读的 DT 属性只有：`membase`、`qcom,xo-cal-data`、`qcom,snoc-host-cap-8bit-quirk`、`memory-region`、`wifi-firmware` 子节点，以及 QMI 用的 `qcom,msa-fixed-perm`。绑定里的 clocks/resets 是 SDIO/IPQ4019 变体用的，WCN3990 不用。
- **我们的 wifi@18800000 节点**：12×GIC_SPI 0x19e–0x1a9 LEVEL_HIGH（与 mainline sc7180 及 stock icnss 完全一致）；4 路电源 + ch1（同轨）；memory-region 0xc5（2MB MSA）；相对 mainline 节点只缺 `iommus` 与 `qcom,msa-fixed-perm` —— 两者都已单独实验（iommu -19；msa-fixed-perm 无变化）。
- **qsmmu-v500**：内核 6.6 `drivers/iommu/arm/arm-smmu/arm-smmu-qcom.c` 匹配表只有 `qcom,sm6115-smmu-500`/`qcom,sm6125-smmu-500` 等标准 SMMU-500，**没有 `qcom,qsmmu-v500`**（`qcom_scm_qsmmu500_wait_safe_toggle` 存在但无驱动使用）。SM6125（ginkgo，mainline 可跑）的 apps-smmu 是标准 sm6125-smmu-500；本机 SM6150 的 apps-smmu 是私有 `qcom,qsmmu-v500`（下游 msm 内核大补丁才有）→ 动 SMMU 等于移植厂商 SMMU 驱动，成本极高、收益不确定（vendor 用 `qcom,smmu-s1-bypass`，数据通路可能本来就是 bypass）。
- 另：`arch/arm64/boot/dts/qcom/sm6150-violet.dts` 是项目自带的最小 violet DTS（非 upstream），无 wifi 节点。
- 结论：**低风险平台属性这条路没有可调项**；剩余问题聚到「SMMU/私有子系统初始化」或「FW 内部行为」，继续的价值/成本比很差。

## 2026-12-17 10:36–12:05 — 用户选 A（继续 WiFi-B）：qsmmu-v500 方向 deep-dive（SMMU 探针 / S2CR 语义 / qsm_peek 结果）

- 用户 m27667「A」→ 先查平台属性：mainline wcn3990 节点（sc7180/sm6115 等）**没有 clocks/interconnects/resets**；ath10k snoc 只读 `membase`/`qcom,xo-cal-data`/`qcom,snoc-host-cap-8bit-quirk`/`memory-region`/`wifi-firmware` 子节点 + `qcom,msa-fixed-perm`；我们的 DT 只缺 `iommus` 与 `msa-fixed-perm`（两者此前都试过：iommu -19、msa-fixed-perm 无变化）。⇒ 平台属性方面没有可补的。
- SMMU 架构评估：6.6 `arm-smmu-qcom` 匹配表无 `qcom,qsmmu-v500`（只有标准 sm6115-smmu-500/sm6125-smmu-500）；本机 `apps-smmu@0x15000000` 是私有 qsmmu-v500（下游 msm 大补丁），完整移植不现实；改走**探针**。
- **SMMU 探针 / 寄存器读数**（`devmem`，宽度按 toybox devmem = 字节，`devmem ADDR 4 VALUE` 可写；读 `0x15008000`（标准 GR1/CBAR 偏移）会挂死 CPU → CB 区域非标准布局，勿再读）：
  - `sCR0(0x0)=0x002f0406`、`sACR(0x10)=0x1c`、`sGFSR(0x48)=0`、`GFSYNR0(0x50)=0`、`GFSYNR1(0x54)=0`。
  - 写 SMR/S2CR（`qcom,vmid` 无关，这是 SMMU 的 SID 匹配表）：**SMR[4]=0x80011640** 生效（VALID | mask 0x1<<16 | id 0x1640）；但 **S2CR[4] 读回 0x020000 = TYPE=FAULT(2)/CBNDX=0，而不是写入的 0x00010000(BYPASS)** → qsmmu-v500 不认“TYPE=1 BYPASS”编码（cbndx 位变了、TYPE 位没变）→ 我们的“bypass”实际变成了 **SMR 匹配→FAULT** 状态。
  - 注意 S2CR[4] 原本为 0x000200ff（FAULT/CBNDX=0xff，未用槽位）。
- **qsm_peek（内核 printk，进 pstore）**：`snoc.c` 加 `ath10k_qsm_peek()`（ioremap 0x15000000 0x1000，pr_info gfsr/gfsynr0/gfsynr1/smr4/s2cr4），在 `ath10k_snoc_hif_start` 的 rx_post 后 & `ath10k_snoc_hif_send_complete_check` 首次调用时各打一次；#625 Image.gz（7,903,875B，11:47）；`boot_wifi28.img`（md5 `dc0ad30e3f6976d8f71c9d30136ad1af`）。
  - 结果（`/sys/fs/pstore/console-ramoops-0`）：`[142.53] qsm_peek: gfsr=00000000 gfsynr0=0 gfsynr1=0 smr4=80011640 s2cr4=00020000`（hif_start）与 `[147.68] 同上`（首次 send_complete_check，即 5s 等待超时后）→ **HTC 等待窗口内 sGFSR=0，没有“不可用 SID”故障记录**（此时 SID 0x1640/41 被 SMR4 匹配为 FAULT，故 USF 位不会置；是否发生 context fault 无法从 GR0 看到，CB 区读会挂）。
- 捕获法教训：`/sys/fs/pstore/console-ramoops-0` 是环状缓冲，多轮 crash/reboot 后被新 boot 的 console 输出滚掉（首次 11:53 读到过 [142]/[147] 两行；后续几轮读到的都是更新 boot 的 `m2c2: run [...]` 回显）。device 侧 `devmem` 轮询在 wifi_up 后 ~5s 因系统 wedged 停止（`gfmon4` 无 devmem 也只 4 行 → 是系统死不是脚本；`setsid` 可让后台进程在 devq 退出后存活；toybox 无 `tr`/`seq` 等）。
- 结论/待办：① HTC -110 目前**没有 SMMU fault 的直接证据**；SID 0x1640/41 的 bypass 编码在 qsmmu-v500 上需另找（需 vendor 驱动源码/寄存器手册）。② 下一步可做：(a) 内核里试着读 CB0 的错误寄存器（有挂死风险，谨慎/可先用 guard）；(b) 放弃 SMMU 方向，回头继续查 QMI/HTT/HTC 层配置或换 FW/DT 组合；(c) 暂停 WiFi-B 转相机 P0。设备当前：kernel #625 + wifi6.dtb + qsm_bypass（SMR4 已设），桌面 60fps/845MHz 正常。

## 2026-12-17 12:04–12:40 长 HTC 超时实验（#626）：崩溃与 HTC 错误路径无关 + 探针语义修正 + TFTP 观察

- **探针语义修正**（重要）：`ath10k_ce_dest_ring_write_index_get` 读回的是 host 自己写入的 posted tail（`__ath10k_ce_rx_post_buf_64` 里 `ath10k_ce_dest_ring_write_index_set`），**不能代表 FW 进度**；有效信号只有描述符 `nbytes=0`（FW 从未写任何 entry）。此前 "hw_wr=63/511" 结论作废。
- **TFTP 观察**（上一轮 `tqftp4.log`）：modem 对 `wlanmdsp.mbn` 发 3 次读请求（0:79/0:80 rsize 0；0:81 rsize 3694580 = 原厂大小）；`Sent block 482 of 7684`（512B/块，共 7684 块）→ 崩溃时只传 6%；随后 del_client。
- **实验 #626**：`htc.h:356` 超时 5s→300s；`snoc.c` probe 里 `ath10k_snoc_qsm_bypass(dev)` 注释（不写 SMR4）。`boot_wifi29`（md5 `bf58871581d83583481ef0cb36ddd671`）= #626 Image.gz + wifi10.dtb + cmdline_rev400.txt → 刷 p76 → 重启 → `debug_mask=0x300024` + `sh /data/wifi_up.sh` → ~55s 后设备重启。
- **pstore**（`/sys/fs/pstore/console-ramoops-0`，8887 行；`/data/ps.txt`、`/data/ath7.txt` 65 行）：
  - `[88.024] wifi fw ready event received` → `[88.275] qmi wlan mode req completed: 0` → CE rings → `[88.276] fw api 5` → `[88.281377] ath10k_snoc 18800000.wifi: boot hif start`
  - **本次无 `-110`**（300s 未到）→ `[98.527950] mmc0: Timeout waiting for hardware interrupt` + SDHCI REGISTER DUMP（Trn mode 0x3b = 多块读；Argument 0x083c8350 = userdata 内扇区，p87 start=16252968；ADMA Err 0）→ sdhci_msm dump → 重启。
  - ⇒ **崩溃发生在 hif_start 后 ~10.25s，与 HTC 的 -110/错误路径无关**（5s 超时下 -110 恰在 +10.15s 是巧合；5s 时 mmc 超时在 -110 后 ~0.25s，300s 时在 +10.25s）。指向「hif_start / WLAN enable 后 ~10s，一次 eMMC 请求挂死」。
  - 88.4–98.5 之间：`SAMGR rm SA:8250_77`；`[pid=1] ... pid 465 key: ohos.ctl.stop` → `stop service el5_filekey_manager, pid 2510`（SIGKILL）；audit 里 pid 2559/2566/2567 (`sh`/`readlink`) 在 91–96s 活动；`97.08 OS_DfxWatchdog`(render_service) audit；98.53 mmc 超时。safesplash27：`storage_fix ok 83.13`、`perf_pin rs=1570 83.17`、`perf_nosvc 83.30`、`done 83.31`；`tune_perf` 用 `begetctl stop_service` 停 `softbus_server netmanager bluetooth_server wifinative`；之后进入 `while true; sleep 20` 看护循环。
  - `qcom_q6v5_pas: fatal error without message` @60.65（crash #1）→ recover → up @61.30；此后无 modem 事件。
  - 本轮 TFTP 日志 `/data/tqftp4.log` 崩溃后为 0 字节（未落盘/被截断）→ 无法确认本轮 TFTP 进度。
- **设备现状**：`boot_wifi29`（#626；300s 超时、qsm_bypass 关）；uptime ~3min；RS 1576、launcher 1804、systemui 2108/2299；845MHz、frame=1、`/sys/class/net` 仅 lo；健康。
- **下一步**：查「hif_start 后 ~10s eMMC 挂起」：① 从 pstore 原文件按行号读完整 SDHCI dump（console 乱码）；② 在 hif_start 前后打印 `/proc/interrupts` 快照（mmc0/CE/WLAN IRQ 计数）；③ 隔离变量：跳过 `ath10k_snoc_hif_start` 或 QMI `wlan_enable` 看 mmc 超时是否仍发生；④ 若确认是 WLAN FW/硬件引发 eMMC 挂死，则 HTC -110 为次生现象，需先解决挂死。


## 2026-12-17 15:35–16:30（续）：CE 写索引触发 eMMC 挂死的隔离实验

**背景**：b547 发现用 300s HTC 超时后，HTC -110 不再是首个错误；~10.25s after hif_start 出现 `mmc0: sdhci: Timeout waiting for hardware interrupt` 并整机卡死重启。本段做 hif_start 逐项隔离（每个变体：改 snoc.c/ce.c → `make ... Image.gz` → `pack_boot.py Image.gz wifi10.dtb ramdisk_rev400.img cmdline_rev400.txt` → push_b64 → `base64 -d`+md5 → `cat > /dev/block/mmcblk0p76` → `sh /data/rb.sh` → 重启 → `echo 0x00300024 > debug_mask; sh /data/wifi_up.sh` → 观察/读 pstore）。

**隔离结果**（kernel #627–#631，boot_wifi30–34）：
| 变体 | hif_start 行为 | 结果 |
|---|---|---|
| #627 (boot_wifi30 `76d69884…`) | 跳过 napi+irq_enable+rx_post 全部 | 存活 >50s，不崩 |
| #628 (boot_wifi31 `30d2df56…`) | 仅跳过 irq_enable（保留 napi+rx_post） | 崩（console 25s 内掉，pstore 空） |
| #629 (boot_wifi32 `65afe868…`) | 仅跳过 rx_post（保留 napi） | 存活 60s+，不崩 |
| #630 (boot_wifi33 `a9676ba6…`) | napi+rx_post，但跳过 CE dst write-index 写入 | 不崩；300s×2 后 `ctl_resp never came in (-110)` → `boot hif stop` → WARN `__flush_work` ← `ath10k_core_register_work` → `could not init core (-110)` → `boot hif power down` → 随后 reboot |
| #631 (boot_wifi34 `65cf0a4d…`) | napi+rx_post，仅对 CE1 (HTC) / CE2 (WMI) 写 dst write-index | **hif_start @272.005 → `mmc0: sdhci: Timeout waiting for hardware interrupt` @284.109（12.1s）→ 死机重启** |

- 代码细节：`ath10k_ce_dest_ring_write_index_set` 写 `ce_ctrl_addr + 0x40`（wcn3990_ce_regs.dst_wr_index_addr）；`__ath10k_ce_rx_post_buf_64` 在 dma_map 后写 desc 并推进 idx。`ath10k_snoc_request_irq` 用 `IRQF_NO_AUTOEN`，hif_start 里首次 enable。
- ps5（#630 boot）：`ctl_resp never came in (-110)` @709.60（hif_start 约在 ~109s → 300+300=600s 超时）；ps6（#631 boot）：hif_start @272.00 → mmc0 timeout @284.13（无 -110，超时未到）。
- **结论**：触发 eMMC 挂死的正是「把 RX buffer 可用写进 CE dest-ring write-index」（而非 irq_enable / napi / dma_map / desc 写）。一旦 WLAN CE/FW 开始真正动起来，~12s 后 SDHCI 控制器失去完成中断 → 系统死。与 b547 的推断一致：本机 WLAN DMA/SMMU/TZ 环境与 mainline WCN3990 假设不匹配（apps-smmu 是 qsmmu-v500，mainline arm-smmu 不认；WLAN SID 0x1640/0x1641 在 SMMU 表里无匹配）。
- 下一步候选：① CE1 vs CE2 各自写 index 的二分（判断哪个 CE 触发）；② 检查是否内存被 WLAN DMA 踩坏（对比崩溃前后 SDHCI ADMA 区/`devmem`）；③ 回头处理 SMMU（需要能工作的 apps-smmu 才能让 WLAN DMA 安全）；④ 暂停 WiFi-B 转相机 P0。


## 2026-12-17 16:30–16:50：CE1 vs CE2 写索引二分

| 内核 | 变体 | 结果 |
|---|---|---|
| #632 (boot_wifi35 `04ac322df7b8dbfbf99f033d86e2d129`) | 只对 **CE1 (HTC)** 写 dst write-index | **不崩**：hif_start @133.514，70s+ 仍存活（uptime 3min+）；tqftpserv 收到 wlanmdsp 读请求（block 6/7404 后 del_client） |
| #633 (boot_wifi36 `b8d3a6a8bc378233209918310895e184`) | 只对 **CE2 (WMI)** 写 dst write-index | **崩**：wifi_up 后 25s 内 console 丢失/重启（两次复现：uptime 1:53 与 1:xx 的测试均 TIMEOUT）；pstore 为空（无 ramoops 记录，疑为 watchdog 硬复位而非 panic） |

- 结合 #631（CE1+CE2 → hif_start 后 12.1s `mmc0: sdhci: Timeout waiting for hardware interrupt`）与 #630（都不写 → 不崩、仅 600s 后 -110）：
  **触发系统挂死的触发点 = CE2 (WMI) dest ring 的 write-index 写入**（CE1 写 index 无害）。
- 注：刷 #633 时发生一次乱序事故：boot_wifi36 刷写命令在 #632 的 -110 超时 (600s) 崩溃窗口内执行，导致 MD5/HiLog 异常；后重刷并确认 #633 生效（md5 `b8d3a6a8…`）。教训：**刷机前确认设备已过 10 分钟（600s）超时窗口，或先 kill 掉 wifi_up 相关服务/改回 2s 超时**，避免在 -110 崩溃窗口重刷。
- 当前设备：boot_wifi36 (#633, 16:34:48) 运行中，重启后桌面正常；pstore 已空。
- 下一步候选：① 查明 CE2 写 index 后到底什么动作触发挂死（FW 收到 WMI 缓冲后会做什么；能否在 WMI 路径上加 probe / 或用仅 1 个 buffer 的 CE2 环）；② 检查 CE2 环参数（nentries=64、buf size、base addr）是否与 WCN3990 期望一致；③ 回到 SMMU/TZ 方向（WLAN DMA 访问是否被 apps-smmu 拦住 → 导致总线挂死）。


---

## 17:00–17:10 SMMU SMR/S2CR 表 dump、写权限测试 & CE1/CE2 二分结论（2026-12-17）

### 1) 二分结果（CE1 vs CE2 dest write-index）
| 内核 | 行为 | 结果 |
|---|---|---|
| #627 (boot_wifi30) | hif_start 跳过 irq+napi+rx_post | 不崩（50s+） |
| #628 (boot_wifi31) | 跳过 irq_enable（保留 napi+rx_post） | 崩（<25s） |
| #629 (boot_wifi32) | 跳过 rx_post（保留 napi） | 不崩（60s+） |
| #630 (boot_wifi33) | napi+rx_post，不写任何 CE dest write-index | 不崩（60s+） |
| #631 (boot_wifi34) | 写 CE1+CE2 write-index | 崩（12.1s） |
| #632 (boot_wifi35) | 只写 CE1 write-index | 不崩（70s+） |
| #633 (boot_wifi36) | 只写 CE2(WMI) write-index | 崩（~25s，无 pstore → 疑 watchdog/硬复位） |

结论：**写 CE2（WMI，dest ring 64 项）的 dest write-index 是系统挂死（≈5–25s 后 mmc0 sdhci 超时/复位）的触发点**；CE1（HTC，512 项）写无害；CE2 写后无 Target ready、无 `snoc rx ce pipe`。

### 2) apps-smmu 寄存器 dump（0x15000000；qsmmu-v500）
- 全局：sCR0=0x00270406（ACR 0x1c）、sGFSR=0、sGFSYNR0/1/2=0。
- SMR/S2CR（`0x15000800+4i` / `0x15000c00+4i`；SMR = VALID bit31 | MASK[30:16] | ID[15:0]；S2CR = TYPE[17:16](0 TRANS/1 BYPASS/2 FAULT) | CBNDX）：
  - 有效 SMR：0=`0x800f02c0`(S2CR 0), 1=`0x800f02a0`(0), 2=`0x80000140`(1), 3=`0x80000800`(2)。
  - **BYPASS 条目 88–94**（S2CR=`0x010300`）：88 `0x80000181`、89 `0x82010000`、90 `0x81621404`、91 `0x80001525`、92 `0x80000364`、93 `0x800000c4`、94 `0x80000040`。
  - **TRANS 条目 95–119**：`0x80001642`→cb0x30、`0x80000e42`→0x32、`0x8000108a`→0x34、`0x80001643`→0x35、`0x81c00821`→0x39、`0x81a00c01`→0x39、`0x80000d41`→0x39、`0x80000cc1`→0x39、`0x80000841`→0x39、`0x80001080`→0x3b、`0x954102b6`/`0x94d1010a`/`0x834b14a0`/`0x830114fa`/`0x801117e4`/`0x800017f8`/`0x800017f2`/`0x800017ec`/`0x800017e7`/`0x800017d9`/`0x80000365`/`0x800000c5`→0x3c；`0x80001785`/`0x80001720`→0x3d；`0x80000060`→0x3e。
  - 4–87 的 S2CR = `0x0200ff`（FAULT cbndx 0xff）。
- 按 mask=don't-care 语义：**无 SMR 匹配 SID 0x1640/0x1641**（邻近 0x1642/0x1643 → cb48/53）。stock icnss 用 `iommus = <&apps_smmu 0x1640 0x1>`（匹配 0x1640/0x1641）。
- **写权限**：S2CR 写不生效（写 S2CR[4]=0x00010000(BYPASS) → 读回 0x020000 FAULT）；SMR 空槽可写（SMR[4] `0x80011640` 写入成功、清 0 成功）；**有效 SMR 条目不可改**（清/写 SMR[94] 均被忽略，读回仍 `0x80000040`）。⇒ devmem 无法新建 BYPASS 或改写 BYPASS 条目；SMMU 重定向路线在此中止（若要动 SMMU 需修 qsmmu-v500 驱动/SCM safe-toggle）。

### 3) 当前状态
- 设备运行 #633（boot_wifi36，16:34:48）+ wifi6.dtb + 600s HTC 超时；SMR[4] 已清 0（重启后复位）。桌面正常、845MHz、`/sys/class/net` 仅 lo、无 ath10k 在跑。
- `/data/wifi_up.sh` 会重新起 rmtfs/tqftpserv/pd-mapper 并触发上述挂死窗口（~25s），测试后需重启恢复。


---

## 17:05–17:20 CE2 深挖第一轮：崩溃窗口内无 SMMU fault；CE 寄存器只能内核侧读（2026-12-17）

- 用户（m28774）「继续」→ 按选项 1 做 CE2 深挖。
- 手段：`/root/ce2mon2.sh`（每 ~1s 用 devmem 读 `sGFSR 0x15000048`、`sGFSYNR0 0x15000050`、CE2 寄存器，并 `sync` 落盘），nohup 后台 + 同时 `wifi_up.sh` 触发。设备 ~25s 后挂死重启。
- 结果（`/data/ce2mon.txt`，带 sync 后保留 8 行 t=0..7）：
  - **gfsr=00000000、gy0=00000000 全程** ⇒ 崩溃窗口内 **没有任何 SMMU 全局 fault** → "CE2 写 index → SMMU fault" 假设不成立。
  - CE2 寄存器 `dr/cr` 读到 00000000（见下）。
- 教训：
  1. `/data` 写入不做 `sync` 在硬复位时会丢（第一轮 0 行，第二轮加 sync 才保留）。
  2. **不能在 WLAN 断电状态下用 devmem 读 WLAN membase**：`devmem 0x18800000` 直接把控制台挂死（devq TIMEOUT），随后设备复位。WLAN 块寄存器只能从内核 ioremap 的 `ar->mem_addr` 读。
  3. devmem 在 0x18a42040 等（membase+0x242000+0x40）读回全 0，而内核 XPROBE 读同一寄存器得 hw_wr=63 —— 说明 AP 侧 devmem 映射对这个块不可用。
- 下一步候选：
  - 内核侧 printk：在 `ath10k_snoc_hif_start` 的 rx_post 之后，用 `ath10k_ce_read32(ar, ctrl + 0x40/0x48/0x34/0x2c)` 打 CE2 写 index 后 0s/1s/3s 的寄存器值，看 CE2 引擎是否有反应、以及挂死前的变化。
  - 或改 CE 写 index 的值（例如只写 1 个 buffer 的 index / 写 index 后立即回写 0）测试最小触发条件。
- 设备状态：重启后 #633 正常（RS 1570 / launcher 1811 / uptime 1min），SMR 全复位。


## 17:08–17:22 CE2 深挖第二轮：内核侧 CE2 寄存器 dump（#634）— pstore 不可用，未能取回（2026-12-17）

- 构建 #634：在 `ath10k_snoc_hif_start` 的 rx_post 之后，用 `ioread32(sn->mem + 0x242000 + off)` 打 CE2 的 `wr(0x40)/drri(0x48)/srri(0x44)/misc_ie(0x34)/host_ie(0x2c)/dbo(0x0c)/dbs(0x10)/dsize(0x14)`，在 0/1/3/6s 各一次（`msleep` 间隔）；`Image.gz` 7,903,812 B（17:08:30）→ `boot_wifi37.img` md5 `64ad9279e781e7b617e6cc2ef4192b51`；刷 p76 后 #634 启动正常。
- 测试：`debug_mask=0x00300024` + `wifi_up.sh` → 约 30s 内挂死（与 #633 一致，CE2 写 index 触发）。
- **取回失败**：① 崩溃后 `/sys/fs/pstore/` 为空（`console-ramoops-0` 不存在）——此崩溃是硬复位型（mmc0 sdhci timeout/看门狗），ramoops 没写入；② 试 `echo 1 > /proc/sys/kernel/sysrq; echo c > /proc/sysrq-trigger` 强制 panic 后也**仍无 pstore 文件**（sysrq 默认 0，开启后 panic 也没落 ramoops）；③ 实时 `timeout 40 cat /proc/kmsg` 抓 console 也被过滤/无输出。
- 结论：**pstore 不可依赖**（至少对本类崩溃）；要拿 CE2 dump，只能改走别的通道（例如内核 `kernel_write` 写 /data 文件，或把结果写入保留内存后再 devmem 读，或把 printk 转到可保留的地方）。
- 设备现状：#634 运行中（RS/launcher 正常），`/sys/fs/pstore/` 空。


## 17:23–17:35 CE2 深挖第三轮：内核 kernel_write 到 /data/ce2dump.txt（#635）— 拿到 t=0 样本，但文件未在重启后存活

- 改法：`ath10k_snoc_hif_start` 的 rx_post 之后（XPROBE635）用 `ioread32(sn->mem + 0x242000 + off)` 采样 CE2 寄存器，并 `filp_open("/data/ce2dump.txt", O_WRONLY|O_CREAT|O_APPEND)` + `kernel_write` + `vfs_fsync` + `filp_close`，在 t=0,1,2,3,5,7,9,11,13,15s 共 10 次；`Image.gz` 7,903,811 B（17:24）→ `boot_wifi38.img` md5 `50ee0c38eaa1f1774b1aa7480937f81c`；刷 p76 启动正常。
- **成功拿到 t=0 样本**（`cat /data/ce2dump.txt` 运行中可见，118 B）：
  `ce2[0] t=0 wr=0000003f drri=00000001 srri=00000001 misc=000007e0 host=00000001 dbo=0277c000 dbs=00000001 dsz=00000040`
  解读：CE2 dst_wr_index=63（即我们写的）、CE2 的 current_dest_ring_read_index=1、current_src_ring_read_index=1、misc_ie=0x7e0、host_ie=0x00000001、dest ring base = 0x1_0277c000（含 high 位 1，即物理地址 >4GB 区域）、dsize=0x40（64 项）。
- 但：设备 ~25s 挂死重启后 `/data/ce2dump.txt` **不存在**（其他旧文件仍在 → 非 /data 丢失；是 kernel fsync 后仍没在硬复位中保住，或崩溃在首写后极近发生）。→ 需要写完后 `ksys_sync()`/目录 fsync 或把数据写到别处（保留内存/pstore）。
- 设备状态：重启后 #635 运行正常；`/data/ce2dump.txt` 已不在。


## 17:35–17:41 CE2 深挖第四轮：加 ksys_sync（#636）仍不存活

- 在 XPROBE635 的写文件后加 `ksys_sync()`（`include/linux/syscalls.h`），`Image.gz` 7,903,805 B（17:35）→ `boot_wifi39.img` md5 `889722b0fa04b7d490cb05a3ef8016a0`；刷 p76 启动正常。
- 运行中看到 t=0 样本（`dbo=02043000` 本次 ring base 不同）：`ce2[0] t=0 wr=0000003f drri=00000001 srri=00000001 misc=000007e0 host=00000001 dbo=02043000 dbs=00000001 dsz=00000040`；但 `ksys_sync()` 很慢把循环卡住（10s 内只写了 1 行），且挂死重启后 `/data/ce2dump.txt` **仍然不存在**。
- 结论：经 `vfs_fsync` / `ksys_sync` 落盘的 /data 文件在本次硬复位型挂死后仍丢失 → /data 文件通道不可靠；下一步应把采样写入 ramoops 保留区（pstore reserve memory）或其它保留内存，重启后 devmem 读。


## 17:42–17:50 CE2 深挖第五轮：写 ramoops 保留区（#637）— 读回不是我们的数据

- 改动：XPROBE637 把 CE2 采样改写到 `ioremap(0xa2300000, 0x2000)`（ramoops 保留区 0xa2000000+0x400000 内），写入 magic `0x43453237` + count + 每 0x100 一行；`Image.gz` 7,903,628 B（17:43）→ `boot_wifi40.img` md5 `13a14613c72a5dee1eee0f3810860675`；刷 p76 启动正常；`wifi_up.sh` 测试后设备挂死重启。
- 重启后 `devmem 0xa2300000` 读回 0x010404 ≠ magic；0xa2300100 内容是 `00 00 00 00 08 00 35 00 ...` 的其它数据（像固件/引导数据）→ 我们写的值没有落在这个地址，或该区域被重启流程覆盖/是别的存储（RAM 保留区不等于持久）。devmem 可读该区（返回数据，非 fault）。
- 结论：ramoops 保留区也不是可用的持久写通道（至少 ioremap 写入后重启读不到）。CE2 采样取值通道目前均失败（/data 文件丢失、ramoops 区不保留）。
- 设备状态：重启后 #637 正常。


## 18:00–18:06 最小触发实验二（#639）：写 CE2 index=1 后立刻回写 0 → 仍挂死

- #639（`boot_wifi42.img` md5 `7e11c0ca00cd0e87989414fd05bfafb4`，内核 `#639 SMP PREEMPT Thu Dec 17 18:00:09`）：`ce.c` 中 CE2 仅在 `write_index==1` 时写 `1` 并**立刻回写 `0`**（一次写变为两次，值归零）。
- 结果：刷机/启动正常 → `wifi_up.sh` → **40s 内设备仍挂死**（ttyACM 消失，重启后确认内核 #639）。
- 结论：**挂死由「写 CE2 dst write-index 寄存器（0x242040）这个动作」触发**，与写入值/次数无关（值=1 且立即归零也崩）。
- 假说（待验证）：写该寄存器 → CE2 产生中断/唤醒 FW 等导致系统级挂死（崩溃表现为 `mmc0: sdhci: Timeout waiting for hardware interrupt`，像中断风暴或总线被占）；下一步可试：写后不 enable CE IRQ / 观察中断计数（/proc/interrupts 中 WLAN_CE_2 IRQ 计数）、或写 CE1 index=1 作对照。
- 设备运行 #639；跑 `wifi_up.sh` 会复现挂死。


## 18:07–18:12 中断风暴假设证伪（#639 上做 /proc/interrupts 监控）

- 方法：`wifi_up.sh` 后台 + 每轮 `sed -n /WLAN_CE/p /proc/interrupts` 并 `sync`，观察 TRY=0..8（约 25s，覆盖挂死窗口）。
- 结果：所有 `WLAN_CE_0..11` 的计数**全程为 0**（GICv3 446–457 对应 WLAN_CE_0..11；WLAN_CE_2 = IRQ 33 / GICv3 448），无中断产生 → **不存在 CE2 中断风暴**。
- 挂死后设备已重启（uptime 0 min），正常。
- 结论：CE2 写指针触发挂死的机制不是中断风暴；后续可测：写 CE1 index=1 做对照、写前 disable CE IRQ、或 CE2 引擎配置顺序（host_ie/misc_ie/dsz）差异。


## 18:09–18:14 对照组（#640）：CE1 index=1 单次写入 → 存活 40s+

- #640（`boot_wifi43.img` md5 `7f60223b27004c363960d1a3e88a8607`，内核 `#640 SMP PREEMPT 18:09:03`）：CE2 写入取消，改为 CE1 仅 `write_index==1` 时写 `1`；其余不变（napi/irq/rx_post）。
- 结果：刷机/启动正常 → `wifi_up.sh` → **40s 后仍 ALIVE**（未挂死）→ 与 #638/#639 对比：**CE2 的 write-index 写入才触发挂死，CE1 写不触发**。
- 当前对照组证据链：写 CE1 index（1 次或 63 次）都不崩；写 CE2 index（1 次/63 次/写 1 后归零）都崩；不写 index 不崩 → 问题精确落在 **CE2（WMI target→host pipe）的 dst write-index 寄存器写入（0x242040）** 上。
- 设备运行 #640（`boot_wifi43`，健康、可跑 wifi_up 不崩）。


## 18:15–18:22 最小触发实验三（#641）：CE2 write-index 写 0 不崩，写非零才崩

- #641（`boot_wifi44.img` md5 `c07a66ce91a17ade3a1d00a445e8bc52`，内核 `#641 SMP PREEMPT 18:15:51`）：CE2 仅在 `write_index==1` 时写 **0**（单个零值写入）；结果：`wifi_up.sh` 后 38s 仍 ALIVE。
- 对比：#638 写 1 → 崩；#639 写 1 再写 0 → 崩（1 已触发）；#641 只写 0 → 不崩；#640 写 CE1=1 → 不崩。
- ⇒ 触发条件 = **向 CE2 dst write-index 写入非零值**（即告知 CE/FW 缓冲区可用），不是寄存器写动作本身。
- 设备当前：干净启动 #641，运行正常（uptime 2min，wifi_up.sh 可跑不崩）。
