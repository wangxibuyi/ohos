# 外设支持矩阵与驱动缺口清单（DRIVER_GAPS）

- **设备**：Redmi Note 7 Pro `violet`（SM6150 + PM6150/PM6150L，bootloader 已解锁）
- **当前系统**：OpenHarmony 5.0.3（API 12）+ 定制 Linux **6.6.22**（`6.6.22-gpucctest`，#602，`.config` 位于 `kernel/linux/linux-6.6`）；GPU 仅 kgsl/compute，显示 fbdev 软件合成
- **盘点方式**：**纯离线取证，未接触设备**（镜像 `mount -o loop,ro` / DTB 反编译 / 内核树 `.config`+System.map+驱动 of_match / 原厂 2019 vendor 镜像 / 2021 官方固件包 / 原厂 Android 4.14 dmesg / 原厂 DTBO 转储）
- **交付**：periph-audit（task-3），2026-12-11。相机、WiFi 的深度结论见 **task-1 / task-2** 交付文件，本文件只给判定与引用。

图例：✅ 可用 ｜ 🟡 部分可用/需人工 ｜ ❌ 不可用 ｜ ❓ 待上机确认 ｜ 🚫 无硬件证据

---

## 1. 结论摘要（5 行）

1. **外设的内核侧整体"未启用"**：当前内核是"能启动 + 显示 + GPU compute"的最小集——`CONFIG_SOUND` 未设、`LEDS_CLASS` 未设、无 smb5/qgauge 充电电量驱动、无 remoteproc(PAS)、`NFC_NXP_NCI` 未开、IIO 传感器未开、`CONFIG_KEYBOARD_GPIO` 未开；`=m` 的 **370 个 .ko 已编出但一个都没部署**（刷入镜像只有 `/system/usr/gpu/kgsl_port.ko`）。
2. **OHOS 侧 HDF 底座完全缺失**：实际刷入的 vendor 只有 4 个文件（`fbdump`/`m2console`/`ohos_hdcsetup.sh`/`ohos_splashprep.sh`）；`hdf_devmgr`/`hdf_devhost`/HDI 实现一个都没部署；OpenHarmony 出包用的是 **纯 stub HDI**（`out/arm64/packages/phone/vendor/lib64/*_stub`）。这是**所有 HDF 外设（音频/传感器/振动/灯/指纹/USB/蓝牙）的前置拦路石**。
3. **硬件几乎都在**（原厂 2019 vendor + 2021 固件 + 原厂 4.14 dmesg + 原厂 DTBO 已确认）：WCD9375+TAS2563、WCN3990(cherokee)、Goodix 指纹(SPI+TEE)、pm6150 SMB5 充电 + QG 电量、SD 卡控制器(`mmc1` 在原厂工作)、闪光灯、LDO 振动马达、TSENS/PMIC 温度。传感器（加速度/陀螺/光感/距离/地磁）**无 AP 侧节点**，全部挂在 ADSP SSC；NFC 有原厂 `nq@28` 节点但原厂系统无任何 NFC HAL/库（存疑，见矩阵）。
4. **最快见效（≤1 周，风险低）**：振动马达、闪光灯/手电、SD 卡、温度/电池粗读；**中等（1–2 周）**：HDF 底座打通 + 一个最简单 HDF 驱动、按键事件修复；**大工程（月级）**：外放音频/蓝牙内核侧、传感器（ADSP SSC）、指纹（TEE）、Modem/GPS、NFC。
5. **建议执行顺序**：P0 HDF 底座 → 振动 → 闪光灯 → SD 卡 → 电量/温度 → 外放音频 → 蓝牙 → （战略级）传感器/指纹/Modem/GPS/NFC。

---

## 1.1 外设支持矩阵

> 硬件列引用原厂证据；内核列为**当前刷入内核**（#602）实际情况；vendor 列为镜像内实际内容；OHOS 列为镜像内实际部署内容（不是源码里有什么）。

| # | 外设 | 硬件存在性 | 内核现状（6.6.22 / DT） | vendor/固件现状 | OHOS 服务 / HDF 现状 | 结论 |
|---|---|---|---|---|---|---|
| 1 | **扬声器/外放** | ✅ TAS2563 智能功放（I2C `0x4c`，原厂 dmesg `tas2563 3-004c` 校验通过）；DT `i2c@a80000/tas2563@4c` status=ok | ❌ `CONFIG_SOUND` 未设（无任何 `SND_*`）；`sound/soc/codecs/tas2562.c:771` 已支持 `ti,tas2563`；缺 LPASS/ASoC 平台（树内无 sm6150，DT 的 lpass 只有 `qcom,pil-tz-generic` remoteproc，`sound` 节点是 CAF `qcom,sm6150-asoc-snd` 无法被 mainline 绑定） | 🟡 原厂 2019 vendor：`mixer_paths_wcd9375.xml`、`audio.primary.sm6150.so`、`/vendor/firmware/tas2563_uCDSP.bin`；2021 包无 vendor.img | ❌ `system` 有 `libaudio_proxy_4.0`/`libaudio_service`，`/vendor` 无 HDI 实现；出包为 `libaudio_*_stub`；`audio_policy.cfg` 为空 `{}` | ❌ 无声 |
| 2 | **耳机/听筒/麦克风** | ✅ WCD9375（DT `wcd937x-codec` + `wcd937x-slave` SoundWire；原厂 dmesg 加载 `wcd937x_dlkm`/`wcd9xxx_dlkm`/`mbhc_dlkm`/`bolero_cdc_dlkm`/`swr_dlkm`） | ❌ 同上（`CONFIG_SOUND` 未设；树内只有 `wcd938x` 驱动，**无 wcd937x**；`drivers/soundwire/qcom.c` 无 sm6150 compatible） | 🟡 原厂 vendor 有 acdb/mixer/`fsa4480`（USB-C 模拟开关）；2021 无 | ❌ stub | ❌ |
| 3 | **蓝牙** | ✅ WCN3990（`ro.vendor...soc=cherokee`；2021 `BTFM.bin` FAT16 内含 `crbtfw21.tlv` 225,404B + `crnv21.bin` 4,619B；`NON-HLOS.bin` 含 `WCN39X0_CHIP_CHEROKEE_30/31_WLP` 标定串） | 🟡 `CONFIG_BT=m`、`BT_QCA=m`、`BT_HCIUART=m`+`QCA=y`，`btqca.ko`/`hci_uart.ko` 已编（Dec 3）；`hci_qca` 支持 `qcom,wcn3990-bt`；**但模块未部署**；DT BT 串口仍是 CAF `qcom,msm-geni-serial-hs`（mainline `qcom_geni_serial.c:1794` 只认 `qcom,geni-uart`），**无 serdev 子节点、无供电 regulator** | 🟡 固件在 2021 包 `BTFM.bin`（需提取）；2019 vendor 无 BT 固件 | ❌ `system` 有 `libbluetooth_server`/`libbluetooth_hci_proxy_1.0`/`libbluetooth_hdi_adapter`，`vendor` 无 HDI 实现 | ❌ |
| 4 | **加速度计 + 陀螺仪** | ✅（原厂 DTBO **无**任何传感器 I2C 节点；`/vendor/etc/sensors/hals.conf` = `sensors.ssc.so`；候选 `lsm6dso/lsm6dsm/lsm6ds3c/bmi160`；原厂 dmesg 无 AP 侧传感器） | ❌ 芯片总线在 ADSP SSC，AP 侧无 I2C/SPI 通路；`CONFIG_IIO=y` 但无驱动/无 DT/无 remoteproc | 🟡 原厂 `sensors.ssc.so` + 60+ `sensors/config/*.json`；SSC 固件在 `dspso.bin`（尚未拆） | ❌ `libsensor_service`/`libsensor_proxy_2.0` 在 system，`/vendor` 无 HDF sensor 实现（`libsensor_stub_2.0`） | ❌（需 ADSP） |
| 5 | **光线/距离传感器** | ✅ 同上（候选 `stk3x3x/tmd2725/ltr308`，SSC 侧） | ❌ 同 #4 | 🟡 同上 | ❌ 同上 | ❌ |
| 6 | **地磁/指南针** | ❓（候选 `ak991x/bmm150`，SSC 侧；手机无指南针需求） | ❌ 同 #4 | 🟡 同上 | ❌ 同上 | ❌/低价值 |
| 7 | **霍尔** | 🚫 未发现硬件证据（原厂 DTBO 无 `bu52053` 等节点；`sensors/config` 里的 `bu52053nvx` 只是驱动支持列表） | ❌ | — | — | 🚫 无硬件 |
| 8 | **振动马达** | ✅ DT `vibrator@5300` = `qcom,qpnp-vibrator-ldo`，2.8V、`disable-overdrive`（`boot_release.dts:2271`） | ❌ `CONFIG_INPUT_PM8XXX_VIBRATOR=m`，但 `pm8xxx-vibrator.c` 只匹配 `pm8058/pm8921/pm8916-vib`，**不匹配 LDO 型**；模块未部署 | 🟡 原厂 `vibrator@1.0-impl`+`vibrator.default` | 🟡 `libvibrator_proxy_1.x` 在 system，`/vendor` 无 HDF vibrator；`out` 只有 `libvibrator_stub` | ❌（**最容易补**，见 §2.1） |
| 9 | **指纹（Goodix）** | ✅ Goodix SPI（原厂 dmesg `QSEECOM ... App with id 8 (goodixfp) now loaded`、`gf_spi`；`fpc1020` 探测失败 `fpsensor=2`）；DT `goodix_fp`（L21299）/`fpc1020`（L21311）都在 | ❌ 无 goodix/fpc 驱动、无 QSEEcom/TEE 通道（`CONFIG_OPTEE=y` 但无 qseecom；驱动在 vendor 内核，未移植） | 🟡 原厂 `fingerprint.goodix.default.so`、`libgoodixhwfingerprint.so`、vendor goodix HAL；2021 无 | 🟡 `libfingerprintauthservice` + `libuser_auth_stub_3.0`；无 HDF | ❌（TEE 依赖，月级） |
| 10 | **闪光灯/手电** | ✅ DT `leds@d300` = `qcom,qpnp-flash-led-v2`（flash_0/1、torch_0/1、`flashlight_0` 组合节点，L2526） | ❌ `drivers/leds/flash/leds-qcom-flash.c` 存在但只匹配 `qcom,spmi-flash-led`（`:770`），DT 是 `v2` 名；`CONFIG_LEDS_CLASS` 未开 | 🟡 原厂 `lights.sm6150.so`（HAL 层，非必需） | 🟡 `liblight_stub_1.0`/light HDI 代理，`/vendor` 无 HDF light | ❌（**次易补**，见 §2.2） |
| 11 | **相机** | ✅ 原厂 dmesg：`imx586`(主)/`ov13855`/`s5k5e8`(前)；DT `cci` 上 3 个 cam-sensor 节点 | ❌ 无 CAM 驱动（见 **task-1**） | 🟡 原厂 camera HAL/vendor 库；2021 无 | ❌ `camera_service` 在但纯 stub（`libcamera_stub_1.x`） | ❌ **见 task-1** |
| 12 | **WiFi** | ✅ WCN3990（原厂 dmesg `wlan0`、`icnss_qmi: QMI Server Connected`、`NON-HLOS` cherokee 标定） | ❌ mainline 6.6 无 cherokee/cnss2 驱动（见 **task-2**） | 🟡 原厂 WCN 固件与 HAL；2021 `BTFM.bin` 相邻 WLAN 固件未取到 | 🟡 `libwlan_stub`/wpa supplicant 在，`vendor` 无实现 | ❌ **见 task-2** |
| 13 | **GPS/GNSS** | 🟡 集成在 Modem 子系统（原厂 dmesg `memshare_GPS`、`icnss`；2019 vendor `libgnss.so`/`gps.conf`） | ❌ `CONFIG_GNSS=m` 未部署、无 remoteproc(mss)、无 QMI LOC 通道 | 🟡 原厂 `/vendor/etc/gps.conf`、`izat/lowi/flp.conf` | 🟡 `liblbsservice_gnss` + `liblocation_*_proxy`/stub | ❌（依赖 Modem，月级） |
| 14 | **Modem/通话/SIM** | ✅ 双卡（`persist.radio.multisim.config=dsds`；2021 `NON-HLOS.bin` 114MB；DT glink/qrtr/ipa 全套）；原厂 QCRIL | ❌ `CONFIG_QCOM_Q6V5_MSS/PAS` 未开、`CONFIG_QCOM_IPA` 未开、无 RMNET；`QRTR=m`/`QMI_HELPERS=m` 已编但未部署 | 🟡 2019 vendor `libril*.so`/`qcrild`/`libqmi`；2021 无 vendor | 🟡 `libril_proxy_1.x` + stub；无 RIL HDF | ❌（最大工程） |
| 15 | **NFC** | ❓ 原厂 2019 **DTBO 有** `nq@28`（pinctrl nfc_int/nfc_enable/nfc_clk_req，`interrupt-names="nfc_irq"`，entry00 L2411/L2677）+ `ro.hardware.nfc_nci=nqx.default`；**但**原厂 vendor 无任何 NFC HAL/库、vintf 无 nfc → 可能为机型变体叠加 | ❌ `CONFIG_NFC=m`/`NFC_NCI=m` 已编（`net/nfc/nci.ko`）但**未部署**、`NFC_NXP_NCI*` 未开、我们的 DT 只有 pinctrl 无设备节点 | ❌ 2019 vendor 无 `libnfc-nxp`/NFC HAL；2021 包无 vendor | ❌ system 无 `libnfc*`/`nfc_service`（源码有 `drivers/peripheral/nfc`，未编未装） | ❌（硬件存疑，需上机 I2C 探测，见 §4.3） |
| 16 | **SD 卡** | ✅ 原厂 dmesg：`mmc1: SDHCI controller on 8804000.sdhci ... using 64-bit ADMA in legacy mode`；DT `sdc2_*` pinctrl 完整（`boot_release.dts:8198+`） | 🟡 `CONFIG_MMC_SDHCI_MSM=y`，但 DT 把 `sdhci@8804000` 改成了 `qcom,sdhci-msm-disabled`（故意关），无 vdd/vcc regulator 引用、无 cd-gpios | 🟡 无 vendor 依赖（纯内核块设备） | 无 HDF 依赖，`/dev/mmcblk1` 即可 | ❌（**3–5 天可开**，见 §2.3） |
| 17 | **USB device（HDC/串口）** | ✅ | ✅ `USB_GADGET/DWC3/CONFIGFS` 已开，`dr_mode="peripheral"` | 🟡 `vendor/etc/init/init.qcom.usb.cfg` | ✅ HDC 枚举 `1d6b:0104`（本项目交互通道，见 HANDOVER） | ✅ 可用 |
| 18 | **USB host/OTG** | ✅ dwc3 dual-role（`maximum-speed="high-speed"`）；Type-C `fsa4480` 模拟开关 | 🟡 DT 固定 `peripheral`，无 role-switch/extcon 端口节点；`EXTCON=y`/`USB_ROLE_SWITCH=y` 但无实例 | — | 🟡 `usb_service.cfg` 在，`libusb_stub`；无 HDF usb host | ❌（1–2 周 + 硬件实测风险） |
| 19 | **电源键** | ✅ PM6150 PON（DT `qcom,qpnp-power-on` pon_1 `linux,code=<0x74>` = KEY_POWER） | 🟡 `CONFIG_INPUT_PM8941_PWRKEY=y`，但 mainline 只匹配 `qcom,pm8941-pwrkey` 而 DT 是 CAF 风格 → **可能未绑定**（用户报告"电源键可用"需确认是内核事件还是 PMIC 硬复位/长按关机） | — | 多模输入（MMI）已能收 evdev | ❓ |
| 20 | **音量键** | ✅ `gpio_keys/vol_up`（`linux,code=<0x73>`，gpio `0x2a0`/pin 2，`boot_release.dts:21278`） | ❌ `CONFIG_KEYBOARD_GPIO` **未设置**（父 `CONFIG_INPUT_KEYBOARD` 也未确认）→ gpio-keys 无法绑定 | — | 同上 | ❌（0.5–2 天，改 config 即通） |
| 21 | **充电** | ✅ PM6150 SMB5（DT `qcom,qpnp-smb5`；原厂 dmesg `FCC/CHG_DISABLE ... THERMAL_DAEMON_VOTER`、`LCDB` 注册） | ❌ 无 smb5/qg 驱动（树内只有 `qcom_battmgr.c` 新平台 GLINK 版、`qcom_smbb.c`） | 🟡 原厂 `charger`/thermal 配置；2021 无 vendor | 🟡 `libbattery_proxy_2.0`+stub、`charger` 二进制在 system | ❌（月级做全，粗读见 #22） |
| 22 | **电池/电量** | ✅ QG-K（原厂 dmesg `profile=...4000mAH_PM6150_FG`、`batt_id_ohm=102354`、`/dev/qg_battery`）；DT `qpnp,qg/qgauge@4800`+`vadc@3100` | ❌ 无 qgauge 驱动；`CONFIG_QCOM_SPMI_ADC5` 未开（只开了 `BATTERY_BQ27XXX=y`，无关） | — | 🟡 `libbatteryservice`/`libbattery_proxy_2.0`（stub） | ❌（先做 ADC 粗读，1 周） |
| 23 | **温度** | ✅ `tsens@c222000 "qcom,tsens-v2"`（L6564）+ pm6150/pm6150l `spmi-temp-alarm@2400` + `thermal-zones`（L3400） | 🟡 `CONFIG_QCOM_TSENS=y`、`CONFIG_QCOM_SPMI_TEMP_ALARM=y` → **很可能已可用**（需上机确认 `thermal_zone*`） | — | 🟡 `libthermal_proxy_1.1`+stub；`thermal_service` 配置在 system | 🟡 大概率可用 |
| 24 | 触摸/显示/GPU/eMMC | ✅ | ✅（本轮之前工作：novatek/focaltech 触摸、fbdev 显示、kgsl compute、eMMC） | — | ✅ | ✅ 参照 |

矩阵中"服务在 system"不等于可用：`out/arm64/packages/phone/vendor/lib64/` 里所有外设 HDI 实现都是 `lib*_stub`，编译产物中根本没有任何真实 HDF 驱动（只有 `hdf_devhost`/`hdf_devmgr` 两个可执行文件从未安装）。

### 1.2 关键证据明细（可复现）

| 证据 | 位置 | 要点 |
|---|---|---|
| E1 原厂 Android dmesg | `/root/vendor_dmesg.log`（800,570 B，Dec 3） | `Linux version 4.14.81-perf+ ... Thu May 23 01:05:07 CST 2019`，`Machine: ... SM6150 PM6150 IDP`。含 goodix/QSEECOM、tas2563 3-004c、wcd937x_*_dlkm、apr_adsp_up、icnss_qmi、`mmc1 ... 8804000.sdhci`、QG-K 电池 profile、s5k5e8/imx586/ov13855 |
| E2 原厂 DTBO 转储 | `/mnt/d/trae/hm/dump_dts/entry00..11_*.dts`（2019 dtbo 分区，dtb+dts 各 12 份） | `entry00` L2411/L2677：`nq@28` NFC + 3 组 nfc pinctrl；传感器只有 `fpc,fpc1020`/`goodix,fingerprint`/`qcom,slpi-pinctrl`，**无**传感器 I2C 节点；`qpnp-vibrator-ldo`/`qpnp-flash-led-v2`/`gpio-keys`/`wcd937x`/`tas2563` 齐全 |
| E3 2021 官方固件包 | `/mnt/d/trae/hm/fw2021/fw_violet_V12.5.4.0.QFHCNXM.zip` → `x/` | `BTFM.bin` 897,024 B（FAT16，含 `image/crbtfw21.tlv` 225,404 B、`image/crnv21.bin` 4,619 B）、`NON-HLOS.bin` 114,640,384、`dspso.bin` 33,554,432、`xbl.elf`、`tz.mbn`、`qupv3fw.elf`；**无 vendor.img** |
| E4 当前内核配置 | `kernel/linux/linux-6.6/.config`（Dec 7 15:34） | `CONFIG_SOUND` 未设、无 `SND_*`；无 `LEDS_*`；`BT=m`/`BT_QCA=m`/`BT_HCIUART=m`+`QCA=y`；`NFC=m`/`NFC_NCI=m`、`NFC_NXP_NCI` 未开；`GNSS=m`；`IIO=y`（`IIO_BUFFER` 未开）；`INPUT_PM8XXX_VIBRATOR=m`；`QCOM_TSENS=y`/`QCOM_SPMI_TEMP_ALARM=y`；`QCOM_SPMI_ADC5` 未开；`CHARGER_QCOM_SMB2`/`CHARGER_QCOM_SMBB` 未开；`MMC_SDHCI_MSM=y`；`USB_GADGET=y`/`USB_DWC3=y`+`DUAL_ROLE`；`QCOM_Q6V5_ADSP/PAS/MSS` 未开；`QCOM_IPA` 未开；`RPMSG/GLINK/QRTR/QMI_HELPERS` 已开；`CONFIG_MODULES=y`、无 `MODULE_SIG`；`EXTRA_FIRMWARE="a612_zap.mdt ... a630_sqe.fw"` |
| E5 已编模块 | `kernel/linux/linux-6.6` 下 `find -name '*.ko'` | **370 个 .ko**（349 个晚于 2026-12-01；`drivers/bluetooth/{btqca,hci_uart,btnxpuart}.ko` Dec 3 20:13、`net/nfc/nci.ko`、`net/qrtr/*.ko`）；`modules.order` 347 行、`modules.builtin` 362 行 |
| E6 当前镜像模块部署 | `/root/release/system_lib2.img` 挂载 `/tmp/periphaudit/system` | 只有 `/system/usr/gpu/kgsl_port.ko`（1,356,688 B）；**无 `/lib/modules`、无其它 .ko** |
| E7 刷入 vendor | `/root/release/vendor_fix7.img`（64MB ext4，md5 `e908fa2fadd46153f07e846c1761c9ba`） | 仅 `bin/{fbdump,m2console,ohos_hdcsetup.sh,ohos_splashprep.sh}`、`lib64/{chipsetsdk,libglapi.so.0}`、`etc/{fstab.qcom,fstab.violet,init.qcom.cfg,init.qcom.usb.cfg,init.violet.cfg}` |
| E8 system 镜像 | `/root/release/system_lib2.img`（md5 `c5f0be5dc44623481bf2775ec62d5f2e`） | HDI 客户端代理齐全（audio/sensor/vibrator/light/battery/location/rill/usb/thermal/bluetooth），但**无 `libhdf*`、无 `libnfc*`、无 `/system/bin/hdf_devmgr`**；`etc/init/audio_policy.cfg` 为 `{}` |
| E9 OHOS out 产物 | `OpenHarmony/out/arm64/packages/phone/vendor/` | `bin/hdf_devhost`(15,832B)、`bin/hdf_devmgr`(75,184B)、`etc/hdfconfig/hdf_pnp.cfg`、`etc/init/hdf_peripheral.cfg`；`lib64/` 全为 `*_stub` |
| E10 原厂 2019 vendor | `/mnt/d/trae/hm/stock_android/vendor.img`（1.1GB sparse）→ `/tmp/periphaudit/stockvendor` | `lib64/hw/` 各 HAL（audio.primary.sm6150、sensors@1.0-impl、vibrator@1.0-impl、lights.sm6150、fingerprint.goodix、bluetooth@1.0-impl-qti、gnss@1.1-impl-qti）；`etc/sensors/hals.conf=sensors.ssc.so`；`firmware/` 44 项无 BT/WLAN/NFC 固件 |
| E11 当前 DTB | `/root/release/boot_release.img` 偏移 6,999,898 提取 697,171 B，md5 `c8dc139c7dcdd770459fc9a267b542a5` → `/tmp/periphaudit/boot_release.dts`（24,006 行） | 见矩阵中各 L 行号；`sdhci@8804000`=`qcom,sdhci-msm-disabled`；`i2c@884000`=`qcom,geni-i2c`；BT 串口 `qup_uart@0xa8c000`=`qcom,msm-geni-serial-hs`（无子节点） |
| E12 当前内核版本 | `boot_release.img`（md5 `ed9e4730a26cbf4a95600f7881bb829c`，内核 #602） | `.config` 同源；`/root/bootwork/*.dts` 里没有任何一份与 E11 完全一致（最接近 `dtb_gpu325`，差在 GPU power-domain/gdsc 属性和若干 node）→ **现场 DT 是手改产物，需回填到源码才能复现** |
| E13 历史日志 | `/root/dmesg156.txt`（#513 Dec 4，133 行）、`/mnt/d/trae/hm/disp2/*pstore*.txt`（Nov 21–22） | 我方内核早期启动日志，含 `pil_adsp_region@95300000`(30MB)、`ipa_gsi_region`、`adsp_region`(14MB) 保留内存；无外设 probe 证据 |
| E14 OHOS 源码能力 | `OpenHarmony/drivers/peripheral/` | 有 `audio`/`sensor`/`vibrator`/`light`/`camera`/`nfc`/`usb`/`input` 等 HDF 驱动源码与 HDI 定义；`drivers/hdf_core` 在；但 `kernel/linux/patches/` 无 linux-6.6 目录（6.6 树内**没有 khdf 内核态 HDF**） |

### 1.3 差距根因（按影响面排序）

1. **内核是"最小启动集"**：显示/GPU 路线把音频、电源、传感器、LED、Vibrator、NFC、remoteproc 全部关掉了；`.config` 需要一次性补全并重编（模块已能编，说明补 config 成本低）。
2. **370 个模块编译出来但从未部署**：刷入镜像仍只有 `kgsl_port.ko`，且**没有 `/lib/firmware` 搜索路径的规划**（GPU 走 `CONFIG_EXTRA_FIRMWARE` 内嵌，外设固件也要么内嵌要么放根文件系统）。
3. **HDF 用户态底座未部署**（P0 级共性缺口）：`hdf_devmgr`/`hdf_devhost` + 真实 HDI `.z.so` 一个都没装，`/dev/hdf_*` 节点根本不存在，OHOS 侧所有 `*_proxy` 拿到的是 stub 的假成功。
4. **历史版本没有做外设**：`doc/GPU_V2/LOG.md`（第 1–134 轮）与 `HANDOVER.md` 全部围绕显示/GPU/USB 掉线，`grep -i '音频|蓝牙|传感器|vibrator|nfc|charger'` 无任何实验记录 → 本文件是首次外设盘点，无历史结论可复用。

### 1.4 建议的第一批内核 .config 追加（可直接照抄评估）

```diff
+# --- 音频（外放最小集；需配合 LPASS/ASoC 平台驱动） ---
+CONFIG_SOUND=y
+CONFIG_SND=y
+CONFIG_SND_SOC=y
+CONFIG_SND_SIMPLE_CARD=y
+CONFIG_SND_SOC_TAS2562=y
+CONFIG_SND_SOC_QCOM=y            # 需新写/移植 sm6150 LPASS 平台驱动
+# --- 闪光灯 ---
+CONFIG_LEDS_CLASS=y
+CONFIG_LEDS_QCOM_FLASH=y         # 驱动 of_match 需加 "qcom,qpnp-flash-led-v2" 或 DT 改兼容名
+# --- 振动（驱动需扩展匹配 qcom,qpnp-vibrator-ldo） ---
+CONFIG_INPUT_PM8XXX_VIBRATOR=y
+# --- 按键 ---
+CONFIG_INPUT_KEYBOARD=y
+CONFIG_KEYBOARD_GPIO=y
+# --- 电量/温度 ---
+CONFIG_QCOM_SPMI_ADC5=y          # ADC 粗读路径
+CONFIG_QCOM_TSENS=y              # 已有
+CONFIG_QCOM_SPMI_TEMP_ALARM=y    # 已有
+# --- SD 卡 ---
+CONFIG_MMC_SDHCI_MSM=y           # 已有，只需 DT 打开
+# --- 蓝牙（模块，另需部署 + 固件） ---
+CONFIG_BT=m; CONFIG_BT_HCIUART=m; CONFIG_BT_HCIUART_QCA=y   # 已有
+# --- NFC（后续） ---
+CONFIG_NFC=y
+CONFIG_NFC_NCI=y
+CONFIG_NFC_NXP_NCI=y
+CONFIG_NFC_NXP_NCI_I2C=y
+# --- 大工程（Modem/GPS/传感器） ---
+CONFIG_QCOM_Q6V5_PAS=y
+CONFIG_QCOM_Q6V5_ADSP=y
+CONFIG_QCOM_Q6V5_MSS=y
+CONFIG_QCOM_IPA=y
+CONFIG_RMNET?                    # 需确认 mainline 名称（rmnet 走 IPA/GLINK）
```

模块部署注意：`.ko` 是 Dec 3 编的，当前刷入内核是 Dec 8 的 #602；先比对 `uname -r` 与 `modinfo *.ko | grep vermagic`，不一致就用**同一份树/同一份 .config 重编**后再部署（不要直接用旧 .ko，避免 struct 布局漂移导致 oops）。

---

## 2. 高优先级缺口 Top5（按"用户感知价值 × 工作量"排序）

### 2.0 P0 前置：HDF 用户态底座打通（建议最先做，1–2 周）

- **现状**：`out/arm64/packages/phone/vendor/bin/{hdf_devmgr,hdf_devhost}` 从未安装进 vendor；`hdf_devhost` 依赖的 `/dev/hdf_*` 节点由 **khdf 内核态**创建，而 6.6 树里没有 khdf；`hdf_peripheral.cfg` 会 chown 的 `/dev/hdf_audio_*`、`/dev/hdf_misc_vibrator`、`/dev/hdf_light`、`/dev/hdf_sensor_manager_ap` 全部不存在。
- **两条路线**（建议先验证 A，再决定长期走 B）：
  - **A. 用户态直连**：绕过 khdf，写一个最小 HDF devhost 驱动直接读写 sysfs（LED/振动/thermal/电量都可），把 `/vendor/{bin,lib64,etc/init}` 补齐 → 1 周内可让 `libvibrator_proxy`/`liblight_proxy` 拿到真实现。
  - **B. 补 khdf**：把 OpenHarmony `kernel/linux/patches/linux-6.6`（5.1/5.2 SDK 有）移植进 6.6，启用 `CONFIG_DRIVERS_HDF=y` 系列 → 2–4 周，长期正确但重。
- **风险**：A 路线与上层 HDI 语义可能偏差（需按 `drivers/peripheral/*` 的 IDL 实现）；B 路线要处理 6.6 内核 API 差异（`hdf_core` 5.0.3 vs 6.6 的 `class_create`/`proc` 接口）。
- **验收**：`ls /dev/hdf_*` 有节点；`hilog | grep -i hdf` 出现 devhost 成功加载；`libvibrator_proxy` 调用返回真实值而非 stub 常量。

### 2.1 振动马达（2–4 天内核 + 3–5 天 OHOS，**性价比最高**）

- **现状证据**：DT `vibrator@5300` = `qcom,qpnp-vibrator-ldo`、`qcom,vib-ldo-volt-uv=<0x2ab980>`(2.8V)、`qcom,disable-overdrive`（`boot_release.dts:2271`）；`CONFIG_INPUT_PM8XXX_VIBRATOR=m` 已编但驱动 `pm8xxx-vibrator.c` 只支持 `pm8916-vib` 风格（PWM/regulator 型），不匹配 LDO 型；模块未部署。
- **实现路径**：
  1. 内核：在 `drivers/input/misc/pm8xxx-vibrator.c` 增加 `qcom,qpnp-vibrator-ldo` 的 `of_device_id` 分支（约 120–150 行）：SPMI regmap 找到 PM6150L 的 vibrator LDO 控制寄存器，`regulator`/`regmap` 打开 2.8V、按时长写 enable/disable；或复用 `qcom_spmi-regulator` 的 LDO（需先确定 PM6150L 哪一路 LDO 是振动供电，可从原厂 `sensors`/`rtc` 外部 dtsi 线索确认）。DT 加 `vibrator-gpio`/enable 属性（若硬件有 EN GPIO）。
  2. OHOS：部署真实 `vibrator` HDF 驱动（`drivers/peripheral/misc/vibrator`）+ `libvibrator_proxy` 真实现，或走 A 路线直写 sysfs。
- **工作量**：内核 2–4 天（含 SPMI LDO 寄存器调试）；OHOS 3–5 天。
- **风险**：中低。LDO 电压写错可能损伤马达（先 2.8V 保守值测 50ms 脉冲）；PM6150L 的 LDO 编号需查原厂 dtsi（`fw2021` 无 dtsi，可从 `dump_dts` 或线刷包内核 dtb 反推）。

### 2.2 闪光灯/手电（2–4 天，**极小改动**）

- **现状证据**：DT `leds@d300` = `qcom,qpnp-flash-led-v2`（L2526，flash_0/1、torch_0/1 子节点 enable、`flashlight_0` 组合）；`leds-qcom-flash.c:770` 只匹配 `qcom,spmi-flash-led`；`CONFIG_LEDS_CLASS` 未开。
- **实现路径**：1) `.config` 开 `CONFIG_LEDS_CLASS`+`LEDS_QCOM_FLASH`；2) 驱动 `of_match` 增加 `qcom,qpnp-flash-led-v2`（同族寄存器布局，查原厂 `leds-qcom-flash` 驱动做 v2 差异适配，约 30–80 行）；3) DT 补 `flash-led` 的 `qcom,flash`/`torch` 属性（现有节点基本齐）；4) OHOS 侧用 `liblight_proxy`/sysfs LED 触发。
- **工作量**：内核 2–4 天；OHOS LED 服务 1–2 天。
- **风险**：低。仅限 LED 子系统；相机闪光需相机先可用（但手电筒独立）。

### 2.3 SD 卡（3–5 天，纯内核，**用户价值明确**）

- **现状证据**：原厂 dmesg `mmc1: SDHCI controller on 8804000.sdhci ... 64-bit ADMA in legacy mode`（硬件确认可用）；E11 中 `sdhci@8804000` 被改成 `qcom,sdhci-msm-disabled`；pinctrl `sdc2_clk/cmd/data` 完整（L8198+）。
- **实现路径**：1) DT 恢复 `compatible = "qcom,sdhci-msm-v5"`（mainline `sdhci-msm.c` 支持 v5）；2) 补 `vmmc-supply`/`vqmmc-supply`（PM6150L LDO，从原厂 dtsi 或 PMIC 手册确定）、`cd-gpios`（若有）、`bus-width=4`、`max-frequency`；3) `.config` 已有 `MMC_SDHCI_MSM=y`；4) 验证 `/dev/mmcblk1` + 挂载 vfat。
- **工作量**：3–5 天（主要耗在 regulator 编号/电压表）。
- **风险**：低。若 regulator 配错可能烧卡（先用默认 3.0V/1.8V 手测）。

### 2.4 电量/温度（1 周粗读 + 2–4 周精确充电）

- **现状证据**：温度：`tsens@c222000`+`spmi-temp-alarm`+`thermal-zones` 齐全，`CONFIG_QCOM_TSENS=y`/`QCOM_SPMI_TEMP_ALARM=y` → 很可能直接可用；电量：原厂 QG-K（4000mAh、`batt_id=102354Ω`），当前无 qgauge、`QCOM_SPMI_ADC5` 未开；充电：smb5 无驱动。
- **实现路径**：
  - 温度（先做）：验证 `/sys/class/thermal/thermal_zone*/temp`，OHOS thermal_service 接真实值 → 1–2 天。
  - 电量（粗读）：开 `CONFIG_QCOM_SPMI_ADC5`，用 `vadc@3100` 的 `bat_temp`/`vbat` 通道 + 线性估算 SOC（不精确但能显示）→ 3–5 天；精确需移植 `qcom-qgauge`/`smb5`（3–4 周，参考 CAF 或 mainline `qcom_battmgr` 的 PMIC-GLINK 作为长期方向）。
- **工作量**：温度 1–2 天；电量粗读 3–5 天；完整充电 2–4 周。
- **风险**：低（只读）；写充电参数有电池风险，必须先在 qemu/保守值验证。

### 2.5 外放音频（3–5 周，**用户价值最高但工程最大**）

- **现状证据**：硬件全在（TAS2563@I2C0x4c + WCD9375 SoundWire；原厂 dmesg tas2563/wcd937x_dlkm 全部加载）；软件三缺：`CONFIG_SOUND` 未设、树内无 sm6150 LPASS/ASoC 平台、无 wcd937x 驱动；DT `sound` 是 CAF `qcom,sm6150-asoc-snd`，lpass 节点只有 `qcom,pil-tz-generic`（remoteproc）。
- **实现路径（推荐 A：AP 直驱 I2S，绕开 ADSP）**：
  1. DT：给 `lpass@62400000` 加 ASoC 平台节点（参考 `drivers/soc/qcom/lpass-*.c` 与 `sound/soc/qcom/lpass-sm8250.c`/`sc7280`、`lpass-cpu`），补 `lpasscc` 时钟控制器（参考 `drivers/clk/qcom/lpasscc-sc7180.c`，sm6150 的 LPASS clock 表需从 CAF/原厂 dtsi 提取）；`sound` 节点改 mainline `simple-audio-card` 风格，mi2s 接 `tas2563@4c`（`sound-dai-cells=1` 已在 DT）。
  2. 内核驱动：`tas2562.c` 已支持 `ti,tas2563`（`sound/soc/codecs/tas2562.c:771`）→ 编 `CONFIG_SND_SOC_TAS2562=y`；功放初始化序列、供电/复位 GPIO（DT `reset-gpio`/`irq-gpio` 已有）。
  3. 用户态：OHOS audio server 需要 `audio_policy_configuration.xml` + HDI 实现（纯外放可先用 `tinyalsa`/直接 `/dev/snd/pcmC0D0p` 验证）。
  4. 耳机/麦克风阶段：再补 WCD9375 驱动（mainline `wcd938x` 相近，需移植 937x）或继续走 ADSP（B 路线：`CONFIG_QCOM_Q6V5_PAS` + `q6dsp` ASoC + wcd937x + q6afe → 2–4 个月）。
- **工作量**：外放 A 路线 3–5 周（含 I2S 调试）；耳机 B 路线 +2–4 个月。
- **风险**：中高。LPASS 时钟/PINCTRL 配置错会无声或爆音；功放电压/静音时序错可能损坏扬声器（先接假负载/低音量）。

---

## 3. 中低优先级清单

### 3.1 中优先级（1–3 周量级，收益可观）

| 缺口 | 结论 | 工作量 | 说明 / 路径 |
|---|---|---|---|
| **蓝牙内核侧** | ❌ | 1–2 周（内核）+ 1–2 周（OHOS BT 栈对接） | DT：BT UART 节点从 CAF `qcom,msm-geni-serial-hs` 改 mainline `qcom,geni-uart`（父节点已是 `qcom,geni-se-qup`）+ 加 `qcom,wcn3990-bt` serdev 子节点 + 供电 regulator；固件：从 2021 `BTFM.bin` 提取 `crbtfw21.tlv`/`crnv21.bin` 放 `/lib/firmware/qca/`（或走 `CONFIG_EXTRA_FIRMWARE` 内嵌）；部署 `btqca/hci_uart/hci_qca.ko`；OHOS 侧 `bluetooth_server` 需要 HCI HDI（依赖 P0）。固件名/固件在 BTFM.bin 内已确认（E3）。 |
| **音量/电源键事件** | ❌/❓ | 0.5–2 天 | 开 `CONFIG_INPUT_KEYBOARD`+`KEYBOARD_GPIO`（gpio-keys 节点现成）；电源键若 PON 未绑定，改 DT 为 `qcom,pm8941-pwrkey` 兼容或写小驱动；验收 `/dev/input/event*` 有 EV_KEY 事件。 |
| **USB host/OTG** | ❌ | 1–2 周 | DT `dr_mode="otg"` + extcon/ `usb-role-switch`（Type-C fsa4480 需 GPIO）；需实测 OTG 供电（VBUS 外部供电），可能受硬件限制；OHOS `libusb_*` 有真实 `.z.so`（out 里 `libusb.z.so` 非 stub）→ 先做 USB device 侧 U 盘/键鼠。 |
| **相机 / WiFi** | ❌ | — | 见 **task-1 / task-2**，本文件不重复展开。 |
| **FM 收音** | ❓低价值 | — | 原厂有 `fm@1.0-impl`（`vendor.hw.fm.init=0` 默认关）；OHOS 无 FM 栈；不建议投入。 |

### 3.2 大工程（1–3 个月，仅在"当主力机"目标下做）

| 缺口 | 结论 | 工作量 | 说明 / 路径 |
|---|---|---|---|
| **运动/环境/地磁传感器** | ❌ | 2–3 个月 | 芯片只连 ADSP SSC：需 `CONFIG_QCOM_Q6V5_PAS` + `QCOM_Q6V5_ADSP` + `qcom_sysmon` + `qmi_helpers`/`apr`（已编）；启动 ADSP（`dspso.bin` 拆 `adsp.mdt+bXX` → `/vendor/firmware/`，原厂 `adsp_region` 30MB 保留内存已在 DT）；再实现 SSC/QMI 的 sensor 后端（OHOS `sensor` HDI 需 HDF，P0 前置）；或极端路线：从原厂 `dspso.bin` 反推 SSC 协议。**不建议先做**。 |
| **指纹（Goodix）** | ❌ | 2–3 个月 | 依赖 TEE/QSEEcom（`goodixfp` app id 8，原厂 dmesg）+ Goodix SPI 驱动移植 + vendor HAL/tee 服务；OHOS `fingerprint_auth` HDI 尚需 HDF。 |
| **GPS/GNSS** | ❌ | 2–3 个月 | 依赖 Modem 子系统（QMI LOC）；`memshare_GPS` 共享内存 + `gps.conf`；先做 Modem 才可能。 |
| **Modem/通话/SIM** | ❌ | 3+ 个月 | `NON-HLOS.bin`(2021) 114MB + `QCOM_Q6V5_MSS`/IPA/RMNET/QRTR + QMI + OHOS RIL 适配；工作量与风险都最大。 |
| **NFC** | ❌（硬件存疑） | 2–3 个月 | 硬件证据矛盾（E2 有 `nq@28`，E10 无 NFC HAL、E8 无 NFC 服务）；先做 §4.3 的 I2C 探测再决定。若硬件存在，需 `NFC_NXP_NCI*` + `libnfc-nxp`（Android 库，需移植）+ OHOS `nfc_service`。 |
| **充电（完整 SMB5）** | ❌ | 2–4 周 | 见 §2.4；需 smb5 charger 驱动 + QG 电量 + thermal 联动。 |

### 3.3 无硬件/不建议投入

- **霍尔**：🚫 无证据（原厂 DTBO 无节点）。
- **红外（IR blaster）**：原厂 2019 vendor 有 `ir@1.0-impl`/`consumerir`（说明 2019 版有红外？需确认；`violet` 机型实际无），OHOS 无栈 → 不投入。
- **心率/PPG（pah_8011）**：仅出现在 `sensors/config` 支持列表，无硬件证据（violet 无 PPG）→ 🚫。

---

## 4. 设备验证命令清单（交 lead 上机执行）

> 原则：先只读；**标 `[写]` 的命令涉及改配置/加载模块，需 lead 评审后执行**。全部假设 root 权限（串口 console 已是 root）。

### 4.1 一次性取证（最省事，粘贴即跑）

```sh
# 外设全景快照（只读）
for d in /dev /sys/class/sound /sys/class/input /sys/class/leds /sys/class/thermal \
         /sys/class/power_supply /sys/class/bluetooth /sys/class/remoteproc \
         /sys/class/gnss /sys/class/udc /sys/class/extcon /sys/bus/spi/devices \
         /sys/bus/i2c/devices /sys/kernel/debug/rpmsg /sys/module; do
  echo "===== $d"; ls "$d" 2>/dev/null | head -50
done
echo '===== /proc/partitions'; cat /proc/partitions
echo '===== /proc/version'; cat /proc/version
echo '===== /proc/interrupts'; grep -iE 'spmi|i2c|geni|mmc|usb|slpi|adsp|tsens|qcom' /proc/interrupts
echo '===== dmesg'; dmesg | tail -300
```

### 4.2 分项验证（每项 1–2 条）

| 外设 | 命令 | 期望（当前） |
|---|---|---|
| 音频外放 | `ls /dev/snd /sys/class/sound 2>/dev/null; dmesg \| grep -iE 'snd\|asoc\|tas2563\|wcd937\|lpass'` | 空/无匹配（当前无声） |
| 蓝牙 | `ls /sys/class/bluetooth /dev/vhci 2>/dev/null; dmesg \| grep -iE 'hci\|qca\|bluetooth'` | 空（无 HCI 设备） |
| 振动 | `ls /dev/input /sys/class/leds 2>/dev/null; dmesg \| grep -iE 'vibra\|pm8xxx'` | 无 vibrator 节点 |
| 闪光灯 | `ls /sys/class/leds 2>/dev/null; dmesg \| grep -iE 'flash\|led'` | 无 leds 节点 |
| 指纹 | `ls /sys/bus/spi/devices /sys/bus/platform/devices \| grep -iE 'goodix\|fpc'; dmesg \| grep -iE 'goodix\|fpc\|qseecom'; ls /dev/tee* /dev/qseecom 2>/dev/null` | 无（SPI 无设备，无 TEE 节点） |
| SD 卡 | `cat /proc/partitions; ls /dev/mmcblk*; dmesg \| grep -iE 'mmc1\|sdhci'` | 只有 mmcblk0(eMMC)，无 mmcblk1 |
| 电量/温度 | `cat /sys/class/thermal/thermal_zone*/type 2>/dev/null; cat /sys/class/thermal/thermal_zone*/temp 2>/dev/null; ls /sys/class/power_supply; cat /sys/class/power_supply/*/capacity 2>/dev/null` | 温度**应已有值**（tsens）；power_supply 为空 |
| 按键 | `cat /proc/bus/input/devices; ls -l /dev/input/` | 目前只有触摸（MMI 已证）；按音量键再看 `dmesg` 是否有 gpio-keys 报错 |
| USB host | `ls /sys/class/udc; for f in /sys/class/udc/*/state; do cat $f; done; ls /sys/bus/usb/devices` | 只有 gadget 状态；无 host 控制器日志 |
| 传感器 | `ls /sys/class/sensors 2>/dev/null; ls /sys/class/remoteproc; dmesg \| grep -iE 'adsp\|slpi\|ssc\|sensor'` | 无；remoteproc 目录为空 |
| GNSS | `ls /dev/gnss* /sys/class/gnss 2>/dev/null; dmesg \| grep -iE 'gnss\|memshare'` | 空 |
| Modem | `ls /dev/qrtr* /dev/ipa* 2>/dev/null; dmesg \| grep -iE 'mss\|modem\|subsys\|remoteproc\|ipa'` | 空 |
| NFC | `ls /sys/bus/i2c/devices; dmesg \| grep -i nfc` | 空（且需要 §4.3 才能确认硬件） |
| OHOS HDF 现状 | `ls /dev/hdf_* 2>/dev/null; ls /vendor/bin /vendor/lib64 2>/dev/null; hilog \| grep -iE 'hdf\|hdi\|audio\|sensor\|vibrat' \| tail -50` | `/vendor/bin` 只有 fbdump/m2console 等；hilog 会有 stub 相关报错 |
| 显示/GPU 基线 | `fbdump /data/gap_p1.bmp && ls -l /data/gap_p1.bmp` | 用于记录外设改动前后的显示基线 |

### 4.3 NFC/传感器硬件存在性探测（若 lead 认为值得确认）

- NFC：确认 `i2c` 总线上是否有 `0x28` 设备 —— 需要先让 geni i2c 控制器号可用（`/sys/bus/i2c/devices/i2c-N` 已有，触摸在 `i2c-1` 风格），然后 `[写]` 用 `i2cget -y <bus> 0x28 0x00` 或写一个最小 i2c client 模块读 chip id（NXP PN553/557 期望 0x00 返回 0x??）。**注意：不要动触摸所在总线**；仅在备用 i2c 总线上探测。若 `nq@28` 所在总线在 DT 中已禁用则需先打开对应 geni i2c 节点（§3.2 的 NFC 前置）。
- 传感器：无法用 I2C 探测（芯片在 SSC 内部总线）→ 如需确认，只能走 ADSP 固件启动路线（§3.2）。

### 4.4 建议的下一步实验（lead 决定优先级）

1. **零风险基线**：跑 §4.1 快照 + §4.2 温度项，确认 tsens 是否已工作（若工作，OHOS thermal 服务可 1 天内接真值）。
2. **第一批内核改动（低风险）**：`.config` 加 P0 配置（§1.4 中振动/闪光/按键/SD/NFC-模块部分）+ DT 打开 SD 控制器 → 重编内核，只验证 `/dev/mmcblk1`、`/sys/class/leds`、gpio-keys，不动其余。
3. **HDF 底座最小验证**：把 `out/arm64` 的 `hdf_devhost`/`hdf_devmgr` 和一个最简单 HDF light 驱动装进 vendor，看 `hilog` 是否出现 devhost 加载（验证 P0 路线 A/B 可行性）。
4. **音频可行性探针（不做完整驱动）**：先用 `[写]` 一个最小 DT 实验：只加 LPASS 平台节点 + `SND_SIMPLE_CARD` + TAS2563，看 `dmesg` 是否出现 `tas2563` probe 和 `sound card` 注册（2–3 天可判断 LPASS 路线是否通）。

---

## 5. 引用的历史文档结论

| 文档 | 引用结论 |
|---|---|
| `doc/GPU_V2/HANDOVER.md`⑨（L89 附近） | vendor 无 `hdf_devmgr`、`/vendor/bin/hdf_devmgr` 与 `hdf_devmgr.cfg` 不存在；`drivers/peripheral/display/buffer` 的 VDI 后端依赖 GBM/`/dev/dri` → 与本文件 P0 缺口一致 |
| `doc/GPU_V2/HANDOVER.md`（USB 枚举条目） | "USB 枚举为 1d6b:0104 USB 串行设备 (COM6)，HDC Interface" → **交互 shell 走 USB ACM gadget，不是 UART**；因此 `console=ttyMSM0` 的 CAF 兼容名不影响可用性，但 BT 串口仍需 mainline geni serial 驱动 |
| `doc/GPU_V2/LOG.md`（第 1–134 轮，200KB） | 全部围绕 GPU/kgsl/显示/USB 掉线；`grep -iE '音频\|蓝牙\|传感器\|vibrator\|nfc\|charger'` 无外设实验记录 → 本文件为首次外设盘点 |
| `doc/GPU_V2/RELEASE_20261211.md` §2.2 | `/data` 已从 512MB tmpfs 改为 **ext4 106G**（本文件 §4 的 `/data/local/tmp` 路径可用） |
| `doc/NEXT_SESSION_PROMPT.md` §2.5 | 显示恢复流程（本轮不重复） |
| `doc/GPU_V2/KGSL_PORT_PLAN.md` | GPU/compute-only 路线已定版；本文件不再评估 GLES |
| **task-1 / task-2 交付** | 相机、WiFi 的驱动缺口、工作量与风险 → **以 task-1、task-2 交付文件为准**，本文件矩阵 #11/#12 只引用其结论 |

### 附：本报告的临时证据文件（lead 可复查，均在 `/tmp/periphaudit/`）

- `/tmp/periphaudit/boot_release.dts`：当前刷入 DTB 反编译（24,006 行，md5 `c8dc139c7dcdd770459fc9a267b542a5`）
- `/tmp/periphaudit/system/`：`system_lib2.img` 只读挂载
- `/tmp/periphaudit/vendor/`：`vendor_fix7.img` 只读挂载
- `/tmp/periphaudit/stockvendor/`：2019 原厂 `vendor.img`（simg2img → ext2）只读挂载
- 2021 `BTFM.bin` FAT16 内容：`image/crbtfw21.tlv`(225,404B)、`image/crnv21.bin`(4,619B) 等（提取即可给 hci_qca 用）
- `/root/vendor_dmesg.log`：原厂 4.14 Android dmesg（唯一的硬件存在性直接证据，800KB）
- `/mnt/d/trae/hm/dump_dts/`：原厂 2019 DTBO 12 份（`.dtb`+`.dts`）

---

*本文件由 periph-audit 子代理离线产出，未修改任何镜像；所有"结论"字段基于离线证据，`❓/🟡` 项需 lead 上机按 §4 验证后回填。*
