# WiFi 不可用 离线根因排查报告（violet / SM6150 / OHOS 5.0.3）

- 日期：2026-12-11（离线只读排查，未接触设备）
- 范围：Redmi Note 7 Pro（violet，SM6150/骁龙675，WCN3990），OHOS 5.0.3 + 自研 6.6.22 内核；定版镜像 `boot_release.img` / `system_lib2.img` / `vendor_fix7.img`
- 方法：只读挂载镜像（`mount -o loop,ro`）、DTB 反编译（`dtc`）、`strings`/`nm`/`file`、读内核源码与 `.config`；**未上机**
- 关联任务：task-2；交付物即本文件
- 本文结论分两级：**离线证据（可复核）** 与 **上机待验（§5 命令清单/附录 B）**

---

## 1. 结论摘要

1. **根因在“内核 + 固件通道”，不在设置/应用层**：定版内核 `.config` 里 `CONFIG_CFG80211` 未开（1180 行）、`CONFIG_MAC80211` 未开、`drivers/net/wireless/` 实际只编了目录骨架（无任何 `.o`），全内核 **没有一个可用的 802.11 驱动**，也没有 icnss/qcacld 这类厂商 WLAN 胶水。所以系统某处即便启动了 wifi 服务，也永远拿不到 `wlan0`。
2. **用户态反而是齐的**：system 镜像有 `/system/bin/wifi_hal_service`、`/system/lib64/libwpa_sys.z.so`（字符串含 `nl80211`，即通用 nl80211 后端）、`/system/lib64/libwpa_client.z.so`、`/system/etc/init/wifi_hal_service.cfg`、`/system/etc/wifi/wpa_supplicant.conf`；wpa 以 `dlopen(libwpa_sys.z.so)+wpa_main` 形式进程内运行，**不需要**单独的 wpa_supplicant 可执行文件。
3. **DTB 侧比预想好**：定版 boot 的追加 DTB 是**原厂完整 SM6150 DT**（不是项目简化版），`qcom,icnss@18800000`、`bt_wcn3990`、`smp2p_wlan_1_in`、2 MB `wlan_msa_region` 预留、`vdd-*` 供电引用全在且 `status` 为默认（启用）。它可直接作为移植底座，但**不能**直接给主线驱动用（见 §3.2/§4）。
4. **芯片为 WCN3990（39xx），固件在 modem 分区**：2021 原厂 `NON-HLOS.bin`（FAT16）里 `image/wlanmdsp.mbn`（3,694,580 B，ELF/QDSP6）是 WLAN DSP 固件，`image/bdwlan.bin` + ~30 个 `bdwlan.*`（各 26,328 B）是 BDF/板级数据。**当前 vendor 镜像里没有 `/vendor/firmware`，fstab 也没挂 modem 分区，`/lib/firmware` 不存在** → 固件请求通道为 0（`CONFIG_EXTRA_FIRMWARE` 已有 GPU 固件先例，可复用该机制）。
5. **路线判断**：主线 `ath10k` + `ath10k_snoc` 是唯一现实的“干净”路线，但**主线不下 WCN3990 固件**（`ATH10K_FW_FEATURE_NON_BMI` 使 `ath10k_download_fw()` 直接跳过），固件必须由 TZ/PIL/厂商 icnss 先启动——这是最大未知；因此建议**先上 USB WiFi dongle 过渡**（内核缺 xHCI/HOST 等 3 处配置 + DT `dr_mode`，1–3 天可出 `wlan0`），同时用 1–2 天对 ath10k 路线做“固件能否启动/QMI 是否出现”的探针决策。

---

## 2. 硬件/固件识别

| 项目 | 结论 | 证据（离线可复核） |
|---|---|---|
| SoC | SM6150（msm-id `0x163`，board-id `0x22`，PM6150 PMIC，DT model “IDP”） | 定版 boot 追加 DTB `/tmp/wifitriage/appended.dts` 头部 `qcom,msm-id`/`qcom,board-id`/`model` |
| WLAN 芯片 | **WCN3990（39xx 系列）** | ① MIUI 原厂 `vendor.img` 的 `/vendor/build.prop`：`ro.wlan.chip=39xx`、`ro.board.platform=sm6150`、`ro.wlan.mimo=1`；② 原厂 DT 有 `qcom,icnss@18800000`（compatible `qcom,icnss`）+ `bt_wcn3990`（compatible `qca,wcn3990`）；③ 原厂 vendor 只有 `qca_cld3_wlan.ko`（qcacld-3.0，WCN3990 方案）；④ DT 无 PCIe 控制器节点，可排除 PCIe 的 QCA6174 |
| WLAN 固件 | `wlanmdsp.mbn`（ELF/QDSP6，PIL 签名镜像，非 ath10k TLV 格式） | `/tmp/wifitriage/modem/image/wlanmdsp.mbn`，3,694,580 B，`file` = ELF 64-bit，`e_machine=0xA4(164, QDSP6/Hexagon)`；来源 `/mnt/d/trae/hm/fw2021/x/NON-HLOS.bin`（V12.5.4.0.QFHCNXM，FAT16，114,640,384 B） |
| BDF/板级数据 | `bdwlan.bin` + ~30 个 `bdwlan.*`（b04/b07/b09/b0a/b0b/b0d/b0e/b0f/b14/b15/…/bdwlan.102–10f/202…），各 26,328 B，头 `01 00 04 04` | 同上 modem 镜像 `image/` |
| 配置/校准 | `WCNSS_qcom_cfg.ini`（13,824 B）、`aoa_cldb_falcon.bin`（839,856 B）、`wlan_mac.bin`（符号链接 → `/mnt/vendor/persist/wlan_mac.bin`） | 原厂 `vendor.img`：`/vendor/etc/wifi/*`、`/vendor/firmware/wlan/qca_cld/*` |
| 固件落盘位置（原厂） | `/vendor/firmware/wlan/qca_cld/`（config 与 MAC）+ **modem 分区**（wlanmdsp.mbn、bdwlan.*） | 原厂 `init.target.rc`/`init.qcom.rc` 与 vendor 文件树；OHOS 侧两者都缺 |

> 注：`39xx` 不排除同代 WCN3998，但对本报告驱动路线影响很小（同走 QMI/icnss 体系、固件布局一致）。

---

## 3. 现状证据清单

### 3.1 内核侧（6.6.22-gpucctest，build #602）

内核源码树：`/root/ohos50/OpenHarmony-v5.0.3-Release/OpenHarmony/kernel/linux/linux-6.6/`（Makefile `VERSION=6 PATCHLEVEL=6 SUBLEVEL=22`），`.config` mtime 2026-12-07 15:34、133,718 B。

| 配置键 | 值/行号 | 含义 |
|---|---|---|
| `CONFIG_CFG80211` | **not set**（:1180） | 无 802.11 核心栈（MAC80211/wpa 必依赖） |
| `CONFIG_MAC80211_STA_HASH_MAX_SIZE` | `0`（:1185） | mac80211 未编译（该值=默认占位） |
| `CONFIG_WLAN` | `=y`（:1666） | 只是“wireless 菜单可见”开关，不产生驱动 |
| `CONFIG_WLAN_VENDOR_*` | 各 `=y`（:1667–1687） | 同上，均为菜单占位 |
| `CONFIG_QCOM_QMI_HELPERS` | `=m`（:3447） | QMI 辅助库有；主线 ath10k 的 wlfw QMI 依赖它 |
| `CONFIG_QCOM_WCNSS_CTRL` | `=m`（:3462） | 旧式 wcnss_ctrl（Pronto），与本机 WCN3990 无关 |
| `CONFIG_QCOM_SCM/SMEM/SMP2P/SMD_RPM/RPMH/SPMI/PINCTRL_MSM/ARM_SMMU/ARM_SMMU_QCOM/REGULATOR_QCOM_RPMH/QCOM_CLK_RPMH` | 均 `=y`（:1327/:3454/:3457/:3455/:3451/:2025/:2072/:3360/:3363/:2502/:3218） | 平台底座在，移植厂商/主线驱动有基础 |
| `CONFIG_RPMSG/RPMSG_QCOM_GLINK/GLINK_SMEM/QCOM_SMD/QRTR/QRTR_SMD` | `y/y/m(SMEM)/y/m/m`（:3378/:3382/:3384/:3385/:1100/:1101） | 有 rpmsg/glink/qrtr 框架，但**没有** GLINK-over-SPI 传输（本机 wdsp 用 SPI，见 §3.2） |
| `CONFIG_MODULES/MODULE_UNLOAD` | `y/y`（:733/:736） | 可外部加载 `.ko`；无 MODULE_SIG 限制 |
| `CONFIG_EXTRA_FIRMWARE` | `"a612_zap.mdt … a630_sqe.fw"`（:1252，目录 `firmware`） | **已用“固件内嵌内核”机制**，WLAN 固件可复用此通道 |
| `CONFIG_ATH10K/ATH11K/ICNSS` | 无任何匹配行 | 主线 ath10k 未编；无 icnss |
| `CONFIG_USB_XHCI_HCD` | **not set**（:2766） | USB 主机控制器未编 |
| `CONFIG_USB_DWC3_HOST` | not set（:2805，仅 `DUAL_ROLE=y`:2807） | 无 host-only 角色 |
| `CONFIG_USB_USBNET` | **not set**（:1663） | usbnet 类 dongle 不可用 |
| `CONFIG_TYPEC` | not set（:2925） | 无 Type-C 角色切换 |

构建产物证据（`out/KERNEL_OBJ`，构建树=6.6，注意同级 `out/…/KERNEL_OBJ` 里还有 5.10 旧产物，勿混淆）：

- `drivers/net/wireless/` 只有 `Kconfig/Makefile/ap.c/ap.mod.c` **没有任何 `.ko`/`.o`**（cfg80211/mac80211/ath* 全未编）。
- 全树 370 个 `.ko` 中与 WLAN 相关的只有：`drivers/soc/qcom/wcnss_ctrl.ko`、`drivers/bluetooth/btqca.ko`。
- `arch/arm64/boot/Image.gz` = 6,995,802 B，md5 `b7f866b8ecb937b445395aacc827a30e`，mtime 12-08 15:14 → 与 `boot_release.img` 内核（7,692,973 B gzip）**逐字节一致**，证明上面这份 `.config` 就是定版内核的配置。
- 源码树里 `drivers/net/wireless/ath/ath10k/{snoc.c,snoc.h,qmi.c,…}` 与 `drivers/soc/qcom/{wcnss_ctrl.c,qmi_interface.c}` 都在（可以编，只是没开）；`drivers/net/wireless/` 下**没有** qcacld/icnss 代码。

### 3.2 DTB 侧（定版 boot 的追加 DTB）

`boot_release.img`（10,018,816 B，Android bootimg v1，page=4096，kernel_off=4096，ramdisk_off=7,700,480，ramdisk=2,314,551 B，md5 见 §3.6）末尾追加 **697,171 B DTB**（md5 `c8dc139c7dcdd770459fc9a267b542a5`），`dtc` 反编译为 `/tmp/wifitriage/appended.dts`（约 24,000 行）。它**不是**项目仓库里的简化 `sm6150-violet.dts`（后者 258 行，只有 cpus/gic/uart/ramoops/memory），而是**原厂完整 SM6150 DT**。

| 节点 | 位置（appended.dts 行） | 关键属性 | 状态 |
|---|---|---|---|
| `qcom,icnss@18800000` | :6762 | compatible `qcom,icnss`；reg `0x18800000 0x800000` + iova `0xa0000000/0x10000000` + ipa `0xb0000000/0x10000`；`iommus=<0x38 0x1640 0x1>`（0x38=apps_smmu，**2-cell**）；12 个中断 GIC_SPI **414–425**；`qcom,smmu-s1-bypass`；`qcom,wlan-msa-memory=0x100000`；`qcom,wlan-msa-fixed-region=<0xc5>`；供电 `vdd-cx-mx/vdd-1.8-xo/vdd-1.3-rfa/vdd-3.3-ch0` + `qcom,vdd-cx-mx-config`；子节点 `qcom,smp2p_map_wlan_1_in`（`qcom,smp2p-force-fatal-error`/`early-crash-ind`） | default=okay |
| `bt_wcn3990` | :2783 | compatible `qca,wcn3990` | default=okay |
| `smp2p-wlan-1-in` | :3309 | entry-name `wlan` | default=okay |
| `wlan_msa_region@93300000` | :22553 | 2 MB，`no-map`，phandle `0xc5` | 预留 |
| `ipa_smmu_wlan` | :6738 | compatible `qcom,ipa-smmu-wlan-cb` | — |
| `apps-smmu@0x15000000` | :13889 | compatible **`qcom,qsmmu-v500`**，`#iommu-cells=2`，tbu 子节点 `qcom,qsmmuv500-tbu` | default=okay |
| `qcom,glink` | :3047 | 边：modem(:3052)/adsp(:3087)/cdsp(:3121) 各带 `IPCRTR` channel；**wdsp(:3175) `transport="spi"`**（tx-descriptors `<0x12000 0x12004>`、rx `<0x1200c 0x12010>`，无 IPCRTR）；另有 `qcom,glinkpkt`、qmp-aop、smp2p_sleepstate | default=okay |
| `ssusb@a600000` / `dwc3@a600000` | :12661 / :12675 | 仅 USB2 PHY，`maximum-speed="high-speed"`，**`dr_mode="peripheral"`**(:12689)；另一 `dwc3@a800000` 为 `dr_mode="otg"`(:12808) | default=okay |
| 62 个 disabled 节点 | — | 与 WLAN 无关的其它外设 | disabled |

关键差异（vs 主线 binding）：

- **没有** `qcom,wcn3990-wifi` 兼容串；主线 ath10k 只认这个（`snoc.c:1703`），`qcom,icnss` 是厂商驱动（不在主线）。
- **没有** `wifi-firmware` 子节点 → 主线会走 `use_tz=true` 路径（即“固件由 TZ/bootloader 已启动”，不下固件）。
- 主线 ath10k 要求 5 个 regulator 名：`vdd-0.8-cx-mx/vdd-1.8-xo/vdd-1.3-rfa/vdd-3.3-ch0/vdd-3.3-ch1`（`snoc.c:46`）；本 DT 只有 4 个（无 `vdd-3.3-ch1`）→ 节点改造时必须按 `snoc.c` 名字对齐或让 regulator 可选路径生效。
- `apps_smmu` 是 `qcom,qsmmu-v500`（**2-cell**），而主线 `arm-smmu-qcom` 兼容表没有 qsmmu-v500（`drivers/iommu/arm/arm-smmu/arm-smmu-qcom.c` 只有 qcom,smmu-v2 / qcom,adreno* / qcom,sc7180 等）→ 该 SMMU 在 6.6 上**不会 probe**，`iommus=<&apps_smmu …>` 无法工作；主线路线上要么绕开 iommu（`qcom,smmu-s1-bypass`/TZ 路径），要么补 qsmmu-v500 支持（工作量大）。
- `qcom,glink` 是**下游绑定**（子节点靠 `transport`/`mbox` 属性、无 compatible），主线 `qcom_glink_smem` 只认自己的子节点格式 → 直接套 stock DT 不通。
- 本机 `wdsp` 的 glink 走 **SPI**，而主线 6.6 的 rpmsg 仅有 `qcom_glink_{native,rpm,smem,ssr}`、`qcom_smd`（无 glink-spi）→ 即便固件起来了，走 QMI 的 **IPCRTR 通道也未必存在**（见 §4.H5）。

### 3.3 固件/校准数据通道

| 事实 | 证据 |
|---|---|
| 定版 vendor 镜像只有 `bin/ etc/ lib64/ lost+found`，**无 `/vendor/firmware`、无 `lib/modules`、无 wpa/hostapd 二进制** | 挂载 `/root/release/vendor_fix7.img`（ext4，64 MB，volume label `vendor`）到 `/tmp/wifitriage/vendor` |
| vendor fstab 只挂 p85 `/usr`、p86 `/vendor`、p87 `/data`，**modem 分区从不挂载** | `vendor/etc/fstab.qcom`、`vendor/etc/fstab.violet`（`/data` 行 5 列） |
| 全系统无 `/lib/firmware` → `request_firmware` 无源 | 挂载 `/root/release/system_lib2.img`（ext2，1.6 GB）到 `/tmp/wifitriage/system` 后 `find` 无 firmware 目录 |
| OHOS init 支持 `mount_fstab`/`mount_one_fstab`/`insmod`，可在 init cfg 加挂载与模块加载 | `base/startup/init/services/init/standard/init_cmds.c:588/:591/:581` |
| 已有“固件内嵌内核”先例（GPU zap/sqe），WLAN 固件可走同机制 | `.config:1252-1253` `CONFIG_EXTRA_FIRMWARE`+`_DIR` |
| 2021 原厂固件包含 WLAN 固件，且 `f_w2021.sh` 会刷 modem 分区 | `/root/f_w2021.sh:43` `fl modem $F/NON-HLOS.bin`；zip md5 `ba0556ce2093f68decef444066efa716`，69,686,024 B |
| 原厂 MAC 存在 persist 分区（`wlan_mac.bin` 符号链接 → `/mnt/vendor/persist/wlan_mac.bin`），OHOS 侧未挂 persist | 原厂 `vendor.img`（Android sparse 1,117,155,632 B → raw 2 GB ext2）`/vendor/firmware/wlan/qca_cld/wlan_mac.bin` |

### 3.4 用户态（OHOS system 镜像，与“定版”一致）

| 项目 | 证据 |
|---|---|
| `/system/bin/wifi_hal_service` | 245,448 B（Nov 21 22:15），ELF musl aarch64，NEEDED=`libwpa_client.z.so/libhilog.so/libsec_shared.z.so/libc.so/libclang_rt.ubsan_minimal.so`（**不依赖 HDF**） |
| `/system/lib64/libwpa_sys.z.so` | 2,245,816 B；字符串含 `nl80211`、`hostapd_drv_nl80211`、`-D = driver name (can be multiple drivers: nl80211,wext)` → **通用 nl80211 后端**，适配任何主线 wlan 驱动 |
| `/system/lib64/libwpa_client.z.so` | 61,496 B（wifi_hal_service 的 client 库） |
| `/system/etc/init/wifi_hal_service.cfg` | early-boot：`mkdir /data/service/el1/public/wifi 0770 wifi wifi_group`、`/wpa_supplicant`、`/sockets`、`/data/service/el1/public/dhcp 0770 dhcp dhcp`；post-fs：`start wifi_hal_service`；service：path `/system/bin/wifi_hal_service`，caps `CAP_NET_ADMIN/CAP_NET_BIND_SERVICE/CAP_NET_RAW`，uid `wifi`，secon `u:r:wifi_hal_service:s0`，`start-mode "condition"` |
| `/system/etc/wifi/` | `wpa_supplicant.conf`（country=GB，ctrl_interface=`/data/service/el1/public/wifi/sockets/wpa`）、`hostapd.conf`、`hostapd_coex.conf`、`p2p_supplicant.conf` |
| `/system/app/com.ohos.settings/Settings.hap` | 存在（设置/WLAN 页入口） |
| 启动方式 | `wifi_hal_service` strings：`wpa_supplicant -c…/wpa_supplicant.conf -g@abstract:/data/service/el1/public/wifi/sockets/wpa/wlan0`（coex 用 `chba0`）；源码 `foundation/communication/wifi/…/wifi_hal_module_manage.c` 用 `dlopen("libwpa_sys.z.so")+dlsym("wpa_main")` **进程内**运行 wpa |
| 缺失 | `/system/bin` 无 `wpa_supplicant`/`hostapd`/dhcp 客户端二进制（**不需要**，见上）；system 镜像内无任何 `hdfconfig/*.hcs`（HDF 整套未装，`CONFIG_HDF` 在内核也不存在） |
| 构建产物对照 | `out/arm64/packages/phone/` 里其实**有** `vendor/bin/{wpa_supplicant,hostapd,hdf_devhost,hdf_devmgr}`、`vendor/lib64/libwpa.z.so`、`vendor/etc/hdfconfig/hdf_pnp.cfg`；只是定版 vendor_fix7 没装它们（若将来走 HDF/qcacld 路线可回取） |

### 3.5 参考：原厂 Android WLAN 栈（不可直接复用）

原厂 `vendor.img`（`/mnt/d/trae/hm/stock_android/vendor.img`）内：

- `/vendor/lib/modules/qca_cld3_wlan.ko`（13,188,198 B）：vermagic `4.14.81-perf+`、GPL/BSD 双许可、源码路径 `vendor/qcom/opensource/wlan/qcacld-3.0`；依赖 cfg80211 与 **icnss 导出符号**（`icnss_*`、`__icnss_register_driver`、`pld_is_qmi_disable`）；**`icnss.ko` 不在 modules 里**（编进 MIUI 4.14 内核）。
- 配置：`/vendor/etc/wifi/WCNSS_qcom_cfg.ini`(13,824 B)、`aoa_cldb_falcon.bin`(839,856 B)、`fstman.ini`、`icm.conf`；`/vendor/firmware/wlan/qca_cld/{WCNSS_qcom_cfg.ini→/vendor/etc/wifi/…, wlan_mac.bin→/mnt/vendor/persist/wlan_mac.bin}`。
- 启动：`init.target.rc:143` `insmod /vendor/lib/modules/qca_cld3_wlan.ko`；`init.qcom.rc:147` `setprop wifi.interface wlan0`、`:727` `wpa_supplicant -g@android:vendor_wpa_wlan0`、`:772` `fstman`、`:799` `dhcpcd_wlan0`；另有 `android.hardware.wifi@1.0-service.rc`、`hostapd.android.rc`。
- 结论：**4.14 的 KO 不能装进 6.6**；其配置/BDF/ini 可作为移植素材。Android 侧无线数据通路依赖 `icnss(2)`（build-in）→ 只 port qcacld 不够。

### 3.6 镜像/版本身份（防止“查错镜像”）

| 文件 | 大小 | md5 |
|---|---|---|
| `/root/release/boot_release.img` | 10,018,816 | `ed9e4730a26cbf4a95600f7881bb829c`（kernel #602 / 6.6.22-gpucctest + DT clean） |
| `/root/release/system_lib2.img` | 1,610,608,640 | `c5f0be5dc44623481bf2775ec62d5f2e` |
| `/root/release/vendor_fix7.img` | 67,108,864 | `e908fa2fadd46153f07e846c1761c9ba`（safesplash v22） |

（来源 `doc/GPU_V2/RELEASE_20261211.md §1`；`/root/flash_final.sh` 正在刷这三个。）

### 3.7 历史文档里的 WiFi 相关结论

- `doc/GPU_V2/LOG.md:1610`：`wifi_direct` 监听器在“无 wifi 部件（qemu 产品）”时签名/CFI 不一致的问题（当时按无 WiFi 处理）。
- `doc/GPU_V2/LOG.md:1739`：**`softbus_server` 初始化卡在 wifi SA 1120**（`server not init` 每 ~100 ms 刷屏）；连带 distributeddata SA 1301 卡在 `DeviceManagerAdapter::Init` → 从不 publish。**即：WiFi 缺失不只影响设置页，还阻塞软总线/分布式数据**（这是本轮之外的重要连带项）。
- `doc/GPU_V2/EXPERIMENT_LOG.md:7034`：Android 抓取显示 `pm6150l_l1` 1800 mV 供 `bt_wcn3990/icnss` 使用（供电参考）。

---

## 4. 根因假设排序（含置信度）

| # | 假设 | 证据 | 置信度 |
|---|---|---|---|
| **H1** | **内核无 802.11 驱动栈**：`CFG80211` 未开、`MAC80211` 未开、无 ath10k/icnss/qcacld；DT 兼容串也不是任何在编驱动能匹配的 | §3.1、§3.2；`drivers/net/wireless` 无产物；`qcom,icnss` 在 6.6 无驱动匹配 | **99%** |
| **H2** | **固件不可达**：无 `/lib/firmware`、无 `/vendor/firmware`、modem 分区未挂载；WCN3990 固件在 modem 分区且是 PIL 格式 | §3.3（fstab/镜像清单）、§2 | **95%** |
| **H3** | **厂商桥接层缺失**：icnss/QMI-WLFW/PIL 在 6.6 内核不存在；Android 的 WLAN 依赖内建 icnss 完成固件启动 + MSA + BDF 下发 | §3.5；原厂 KO 的符号需求 | **90%** |
| **H4** | **DT 与主线不匹配**（作为“即使有驱动也起不来”的原因）：无 `qcom,wcn3990-wifi`、无 `wifi-firmware`、regulator 名少 1、apps_smmu 是 qsmmu-v500(2-cell) 主线不支持、glink 下游绑定 | §3.2 | **85%** |
| **H5** | **WLAN DSP 启动/QMI 通道不通**：stock DT 的 IPCRTR 只到 modem/adsp/cdsp，wdsp 走 SPI；主线无 glink-spi；TZ 是否启动 `wlanmdsp` 未验证 | §3.2 glink 表；§3.1 `.config` | **70%** |
| **H6** | 供电/SMMU/时钟细节不满足（少 `vdd-3.3-ch1`、smmu-s1-bypass、cxo 时钟引用方式） | §3.2 | **40%** |
| **H7** | 射频/天线/WCN 芯片硬件损坏 | 无证据；原厂固件完整、2021 固件含 WLAN 固件 | **<5%** |
| H0 | 用户态缺件导致（wifi_hal_service 未启动/wpa 缺失） | 用户态基本齐全（§3.4），但**未上机确认它是否真的在跑、失败在哪一步** | **10%** |

一句话：**H1+H2+H3 三个“缺件”同时成立，才解释“设置打不开/搜不到/连不上”**；H4/H5 决定修复路线能否走主线。用户态不是瓶颈。

---

## 5. 设备验证命令清单（lead 可粘贴；全部只读，不要改分区）

> 设备由 lead 独占。以下命令请用 lead 现有通道（`/root/devq.py` 等）执行；**不要** `fastboot`/`mkfs`/写 block。modem 用只读挂载，看完 `umount`。把每段输出回传（见 §5.E）。

### A. 系统/网络现状（确认“确实没有 wlan0/无 WLAN 日志”）

```sh
uname -a
cat /proc/net/dev
ls -l /sys/class/net
dmesg | grep -iE 'wlan|wifi|icnss|wcn|cfg80211|ath10k|smp2p' | head -50     # 预期：无相关行或仅 DT 占位
ls /sys/bus/platform/drivers | grep -iE 'icnss|ath'                          # 预期：空
ls -d /proc/device-tree/soc/*icnss* /proc/device-tree/soc/qcom,icnss* 2>/dev/null
cat /proc/device-tree/soc/qcom,icnss*/status 2>/dev/null; echo                # 预期：okay (0x6f6b6179 'okay')
ps -ef | grep -iE 'wifi|wpa|hostapd' | grep -v grep
```

### B. WiFi 用户态是否真的起来了（决定 H0 置信度）

```sh
ls -l /system/bin/wifi_hal_service /system/lib64/libwpa_sys.z.so /system/lib64/libwpa_client.z.so
cat /system/etc/init/wifi_hal_service.cfg 2>/dev/null
ls -la /data/service/el1/public/wifi 2>&1
ls -la /data/service/el1/public/wifi/sockets 2>&1
hilog | grep -iE 'wifi_hal|WifiHal|wpa_supplicant|wifi_hal_module' | head -60
# 或者（如果 hilog 不可用）：dmesg | tail -100 ；以及 /data/log/ 下有无 hilog 落盘
```

预期：服务二进制/库都在；若 `hilog` 出现 `wpa_supplicant` 启动失败/`netlink` 失败/`Cannot open netlink socket`，即 H0 的失败点（但即使 wpa 起来了，没 wlan0 也一样失败——印证 H1）。

### C. 固件可达性（决定 H2）

```sh
cat /proc/partitions | tail -20          # 记录 modem 分区号（形如 mmcblk0pXX）
ls -l /dev/block/by-name 2>&1 | head -20 # OHOS 可能没有 by-name（vendor fstab 用 mmcblk0pXX 直写）
ls /dev/block/mmcblk0p* 2>/dev/null | head -5
mkdir -p /tmp/modem
mount -t vfat -o ro /dev/block/mmcblk0p<XX> /tmp/modem && {
  ls /tmp/modem | head;
  ls /tmp/modem/image 2>/dev/null | head -40;
  ls -l /tmp/modem/image/wlanmdsp.mbn /tmp/modem/image/bdwlan.bin 2>&1;
  head -c 4 /tmp/modem/image/wlanmdsp.mbn | od -An -tx1;   # 预期 7f 45 4c 46 (ELF)
  umount /tmp/modem;
}
ls -l /vendor/firmware /lib/firmware 2>&1       # 预期：No such file or directory
ls -l /mnt/vendor/persist 2>&1                  # 看 persist 是否已挂（MAC 地址来源）
```

注意：若 mount 报 `Invalid argument`，说明该分区不是 vfat（可试 `-t auto` 或 `blkid`）；**不要**试图写/fsck。

### D. （将来加驱动后的）预期探针（现在跑不到，供路线验收用）

```sh
# 以 ath10k 为例：驱动绑定后
dmesg | grep -iE 'ath10k|qmi|wlfw|smmu|iommu|firmware' | head -80
ls -l /sys/class/net                                   # 是否出现 wlan0
cat /sys/class/ieee80211/phy*/indexes 2>/dev/null
wpa_cli -i wlan0 status 2>/dev/null; ip link show wlan0
# dongle 路线：插上后
dmesg | grep -iE 'usb|xhci|dwc3|ath9k|mt76|wlan0' | head -60
```

### E. 需要回传的关键结果（按重要性）

1. `uname -a`、`/proc/net/dev`、`/sys/class/net`、`dmesg | grep -iE 'wlan|wifi|icnss|smp2p'` 输出。
2. `/proc/partitions` 中 **modem 分区号**（C 的关键输入）。
3. `hilog` 中与 wifi/wpa 相关的 50–60 行（H0 判定）。
4. `/vendor/firmware` `/lib/firmware` `/mnt/vendor/persist` 存在性。
5. `cat /proc/device-tree/soc/qcom,icnss*/status`（确认 DT 节点在设备上确实 okay）。

---

## 6. 实现路线与工作量

| 路线 | 核心工作 | 关键风险/未知 | 预估 | 结论 |
|---|---|---|---|---|
| **A. USB WiFi dongle 过渡**（推荐先做） | ①`.config`：`CFG80211=y/m` + `MAC80211=m` + 驱动（`ATH9K_HTC` / `MT7601U` / `RTL8XXXU` 三选一，选 AR9271 最稳）+ `USB_USBNET=y` + `USB_XHCI_HCD=y` + `USB_DWC3_HOST=y`（或 `DUAL_ROLE` + 角色切换）；②DT：`a600000.dwc3` 改 `dr_mode="host"`（保留 high-speed），必要时删除 `maximum-speed`；③固件：`ath9k_htc` 的 `htc_9271.fw` / `mt7601u.bin` 走 `CONFIG_EXTRA_FIRMWARE` 或新建 `/lib/firmware`；④供电：本机无 TYPEC/无 VBUS 升压驱动，**必须用带外接供电的 USB hub/OTG 线**（USB2 HS） | ①USB 主机侧 OHOS 用户态没有 usb host service，但内核枚举+驱动即可让 `wlan0` 出现（wifi_hal 走 nl80211 不依赖 usb framework）；②USB2 480 Mbps 够用但弱；③需反复重建 boot（每轮 ~10 分钟） | **1–3 天**（含 2–3 轮刷机调试）；可行性**高** | ✅ 能最快恢复“设置里能开 WiFi、能连 AP”；同时验证 wifi_hal/nl80211 全链路，对 B/C 无浪费（cfg80211/mac80211 是共同前置） |
| **B. 主线 ath10k + ath10k_snoc（WCN3990）** | ①开 `ATH10K`+`ATH10K_SNOC`+`CFG80211`+`MAC80211`+`QCOM_QMI_HELPERS`；②DT 新节点：把 stock `icnss` 信息改写成 ath10k binding（reg membase 0x18800000/0x800000、IRQ 414–425、`memory-region=<wlan_msa_region>`、5 个 regulator 名对齐、`qcom,ath10k-calibration-variant` 等），处理 SMMU（qsmmu-v500 不支持 → 走 `use_tz`/bypass 或补 IOMMU 支持）；③固件：`wlanmdsp.mbn` 非 ath10k 格式且**主线不下固件**（NON_BMI 跳过）→ 需 TZ/PIL 先启动 WLAN DSP（或自写 FW loader）；④QMI：需要 rpmsg `IPCRTR` 到 WLAN DSP（stock DT 无此通道，wdsp 走 SPI），可能需移植 icnss2 的 QMI 传输；⑤BDF：把 `bdwlan.*` 转成 `board-2.bin`/calibration 数据（或用 qcom,ath10k-calibration-data） | **最大未知**：固件由谁启动 + WLFW QMI 协议是否能通；若不通则 B 退化为 C 的“只移植 FW loader+QMI” | **2–6 周**（若探针成功可缩到 1–2 周；探针失败则转 C） | ⚠️ 技术正确性最高（主线代码），但“固件启动”是关键闸门。**建议先花 1–2 天做探针**（编入驱动+改 DT+打 QMI 补丁，看 `dmesg` 是否出现 wlfw service / 是否收到 smp2p fatal），据此决定继续 B 还是转 C |
| **C. 移植厂商 icnss/icnss2 + qcacld-3.0** | 取小米开源内核（V12.5.4.0.QFHCNXM 对应 `qcacld-3.0`/`icnss2`/`qca-wifi-host-cmn`/`qmi`/`cnss2`/`fw-api`）移植到 6.6：cfg80211 API、SMMU/qsmmu、PIL/QMI、mem share、thermal、wiphy 结构差异；固件/ini/BDF 直接用原厂文件组织到 `/vendor/firmware/wlan/qca_cld/`；还需把原厂 wpa_supplicant/Android HAL 排除（OHOS 用自己的 wpa_sys + wifi_hal） | 移植面巨大（qcacld 在 4.14→6.6 跨度极大，cfg80211/nl80211 变化多）；icnss2 依赖下游 smmu/PIL 框架；总工作量大，且调试只能上机 | **3–8 周**（单人，风险高） | ❌ 现阶段（GPU/显示定版期）不建议启动；若 B 的 QMI/固件探针失败，可作为长期项 |
| **D. 不动/宣告不支持** | — | — | — | ❌ 不可行：WiFi 缺失还阻塞 softbus/分布式（LOG.md:1739），且用户明确要“WiFi 可用” |

**推荐顺序**：先做 **A**（1–3 天拿到可用 WiFi，且顺带把 cfg80211/mac80211/wifi_hal 链路验证掉）→ 同时做 **B 的 1–2 天可行性探针**（成本低、结论决定性）→ 探针成功继续 B，失败再评估 C（或维持 A）。A 与 B/C 共享 cfg80211/mac80211 配置，不重复投入。

**额外建议（与路线解耦，可立即做）**：

- 任何路线都需要“固件可达”：建议**放宽为默认挂载 modem 分区（只读）** 或在 init cfg 里把 `/vendor/firmware` 建出来；若走 A（dongle）则完全不需要 modem 分区。
- 若将来要跑 OHOS 的 hostapd/HDF 形态，`out/arm64/packages/phone/vendor/bin/{wpa_supplicant,hostapd,hdf_devhost}` 可直接回取进 vendor 镜像（但 HDF 内核态在 6.6 不存在，需先决定是否启用 HDF）。
- **MAC 地址**：原厂从 `/mnt/vendor/persist/wlan_mac.bin` 取；A 路线 dongle 自带 MAC，B/C 路线需挂 persist 或改用固定 MAC。

---

## 7. 参考的历史文档结论（本轮核对）

| 文档/位置 | 结论（与本报告关系） |
|---|---|
| `doc/GPU_V2/LOG.md:1739` | softbus_server 卡 wifi SA 1120、distributeddata SA 1301 blocked → **WiFi 缺失是分布式/软总线的硬前置**，不修 WiFi 这两项也不会好 |
| `doc/GPU_V2/LOG.md:1610` | `wifi_direct` 注册监听器在“无 wifi 部件”时的签名/CFI 隐患（历史按 qemu/无 WiFi 处理；本机是真实 WLAN 硬件） |
| `doc/GPU_V2/RELEASE_20261211.md` | v5 定版镜像清单/md5、2021 原厂固件前置、`f_w2021.sh` 32 分区、`/data` ext4 p87；本报告 §3.6 引用其身份信息 |
| `doc/GPU_V2/EXPERIMENT_LOG.md:7034` | Android 侧 `pm6150l_l1` 1800 mV 供 `bt_wcn3990/icnss`（B/C 路线调供电时的参考值） |
| `/root/f_w2021.sh:43`、`/root/flash_final.sh`、`/root/mkvendor*.log` | modem 固件刷写方式、当前刷机脚本、vendor 镜像构建记录（vendor.img 100 MB 构建；vendor_fix7 为 64 MB 定制） |
| 项目仓库 `sm6150-violet.dts`（258 行） | 只是最小启动 DT，**不是**设备实际 DT；实际 DT 是原厂完整 DT（见 §3.2）。改 DTB 时以 boot 内追加 DTB 为准，不要用仓库里的 dts 推断设备树 |

---

## 附录 A：关键证据文件索引（便于 lead 复核；均为临时只读挂载/反编译产物，机器重启后可能丢失）

- `/tmp/wifitriage/appended.dts`（697,171 B DTB → 1,010,854 B dts；源：`boot_release.img` 末尾追加 DTB，可 `dd` 复得）
- `/tmp/wifitriage/system/`（`system_lib2.img` 只读挂载：wifi_hal_service、libwpa_sys、init cfg、`/system/etc/wifi/`）
- `/tmp/wifitriage/vendor/`（`vendor_fix7.img` 只读挂载：定版 vendor）
- `/tmp/wifitriage/modem/`（2021 `NON-HLOS.bin` 只读挂载：`image/wlanmdsp.mbn`、`image/bdwlan.*`）
- `/tmp/wifitriage/miui_vendor/`（原厂 `stock_android/vendor.img` simg2img 后挂载：qca_cld3_wlan.ko、`/vendor/etc/wifi`、build.prop）
- 内核源码/`.config`/产物：`/root/ohos50/OpenHarmony-v5.0.3-Release/OpenHarmony/kernel/linux/linux-6.6/` 与 `out/KERNEL_OBJ`（6.6 版；注意 `out/…/KERNEL_OBJ` 可能存在 5.10 旧产物，勿混）

## 附录 B：离线不可判定、需上机确认的项

1. `wifi_hal_service` 是否实际启动、失败在哪一步（wpa 启动？netlink？无 wlan0？）——§5.B。
2. modem 分区实际分区号 & 2021 原厂固件是否已按 `f_w2021.sh` 刷入（WLAN 固件在不在机上）——§5.C。
3. TZ/PIL 是否已/能否启动 `wlanmdsp`（决定 B 的固件闸门）——需上机 dmesg/pil 日志或实验。
4. `persist` 分区是否挂载、MAC/校准数据能否读到——§5.C。
5. 射频/天线硬件状态（离线无证据，H7<5%）——若 A 路线 dongle 能正常联网即可旁证“主机侧 WiFi 栈无问题”。
