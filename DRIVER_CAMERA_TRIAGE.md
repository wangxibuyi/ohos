# 相机不可用 —— 离线排查报告（violet / Redmi Note 7 Pro）

- 日期：2026-12-11
- 角色：相机排查子代理（camera-triage），只做离线取证，不接触设备
- 范围：boot 内核 + DTB、当前 system/vendor 镜像、原厂 stock vendor（对照）、OHOS 5.0.3 源码与构建产物、上游主线状态
- 结论等级：**功能性缺失（从未移植），不是配置 bug、不是单点故障**

---

## 1. 现状一句话 + 结论摘要

**现状一句话**：这台设备目前同时缺「内核相机子系统（V4L2/CAMSS/CCI/CSI-PHY/ISP）」和「OHOS 相机 HAL 用户态运行环境（UHDF devhost + camera_host 服务库 + VDI 实现）」，所以相机 App 能起框架但下面没有任何可用的硬件通道；原厂 Android 相机 HAL 因 ABI/框架完全不同也无法直接复用。

**结论摘要**
1. **内核侧为零**：实际参与编译的 `.config` 里 `# CONFIG_MEDIA_SUPPORT is not set`，CAMSS/CCI/camcc/ISP 全部未开启，内核镜像中 `v4l2/camss/csid/csiphy` 符号串 0 命中；6.6 主线 CAMSS 的 `camss_dt_match` 只支持 msm8916/msm8996/sdm660/sdm845/sm8250，**没有 sm6150**，树内也没有 `camcc-sm6150` 和 `imx586` 驱动。因此 `/dev/video*`、`/dev/media*` 不可能存在，任何用户态都拿不到摄像头。
2. **用户态为空**：system 镜像只有相机框架客户端（Camera.hap + SA 3008 `camera_service`），**没有 UHDF 服务端**（无 `hdf_devmgr/hdf_devhost`、无 `/vendor/etc/hdfconfig/hdf_default.hcb`、无 `libcamera_host_service_1.0.z.so`、无任何 VDI 实现库）；当前 vendor 镜像总共只有 15 个文件（GL 垫片 + 启动脚本），没有任何相机/HDF 组件。→ `camera_service` 调 `iservmgr_hdi` 找不到 `camera_service` 服务端，必然失败。
3. **厂商 HAL 不可复用**：原厂 vendor（Android 9，HIDL `camera.provider@2.4` + hwbinder + bionic + `camera.qcom.so`）是 Android 用户态栈，OHOS 5.0（musl + newipc）不能直接加载；而且当前刷入的 vendor 根本不是原厂 vendor，是从零自建的最小镜像。`fw2021/` 里只有固件 elf，也没有可用的完整 Android vendor.img。
4. **主线状态对我们有利**：SM6150 CAMSS 支持已于 2026-04 进入主线（QCS615/SM6150 系列，VFE170/CSID170/CSIPHY v2.0.1），Talos EVK + IMX577 实测通过；但我们的 6.6 内核需要回移，且 IMX586 主线无驱动（只有 Rockchip BSP 可移植）。
5. **路线结论**：要「内置相机预览可用」= 内核 CAMSS 移植（约 **20–32 人日**）+ OHOS 相机 HAL/VDI 落地（约 **16–26 人日**），合计 **35–55 人日**，单人全职约 7–11 周；若只要「相机 App 不再空白/崩溃并给出无相机提示」，可 **1–2 人日** 做 stub；若只要「能拍照演示」，**3–5 人日** 用 USB UVC 摄像头（非内置）最快。

---

## 2. 证据清单

### 2.1 镜像身份（本次取证对象）

| 对象 | 大小 | md5 | 备注 |
|---|---|---|---|
| `/root/release/boot_release.img` | 10,018,816 B | ed9e4730…（lead 记录） | Android boot header v1；kernel 7,692,973 B（Image.gz）+ 尾部 DTB；cmdline 见下 |
| `/root/release/system_lib2.img`（已刷） | — | c5f0be5dc44623481bf2775ec62d5f2e | 2026-12-11 19:15 补丁版 |
| `/root/release/vendor_fix7.img`（已刷） | 67,108,864 B | e908fa2fadd46153f07e846c1761c9ba | 2026-12-11 20:09；全镜像 15 个文件（2.1 MB） |
| 从 boot.img 解出的 `kernel` 尾部 DTB | 697,171 B | c8dc139c7dcdd770459fc9a267b542a5 | 反编译 `/tmp/camtriage/boot/boot.dts`（24,006 行） |
| `out/arm64/packages/phone/images/system.img`（源码树构建产物） | 1,610,608,640 B | 962b0309659654ce0ffc54ea2c0ee630 | 2026-11-23 01:27，产品 `system_arm64_default` |
| `/mnt/d/trae/hm/dump_img/stock_vendor.sparse.img` | 1,117,159,656 B | —（double-sparse） | 解出 2.0 GB ext4，卷标 `vendor`，UUID `be9c1e1c-7a3b-53a6-9ef3-e9388e64e34a`；即原机 Android 9 原厂 vendor |

当前 boot 的 cmdline（boot header 偏移 0x40 读出）：

```
hardware=violet enforcing=0 selinux=1 ignore_loglevel loglevel=8 panic=10 kpti=off
printk.devkmsg=on keep_bootcon fw_devlink=off deferred_probe_timeout=5
clk_ignore_unused pd_ignore_unused log_buf_len=4M androidboot.hardware=qcom
androidboot.usbcontroller=a600000.dwc3 ohos.boot.hardware=violet
ohos.boot.sn=OHOSVIOLET01 msm.gmu_full_boot=0
```

内核版本串：`Linux version 6.6.22-gpucctest-ga500e63cb5db-dirty ... #602 SMP PREEMPT Tue Dec 8 15:14:48 CST 2026`（来自解出的 `Image`）。

### 2.2 内核侧证据

**（a）实际构建配置完全没有相机**

`/root/ohos50/OpenHarmony-v5.0.3-Release/OpenHarmony/kernel/linux/linux-6.6/.config`：

```
2574:# CONFIG_MEDIA_SUPPORT is not set
1993:# CONFIG_I2C_QCOM_CCI is not set
3242:# CONFIG_CAMCC_SC_7180 is not set
3243:# CONFIG_CAMCC_SC_7280 is not set
3263:# CONFIG_CAMCC_SDM_845 is not set
3276:# CONFIG_CAMCC_SM_6350 is not set
3277:# CONFIG_CAMCC_SM_8250 is not set
3278:# CONFIG_CAMCC_SM_8450 is not set
```

相机链路需要但当前**已具备**的依赖（同一文件）：`CONFIG_IOMMU_SUPPORT=y`(:3341)、`CONFIG_IOMMU_DMA=y`(:3358)、`CONFIG_ARM_SMMU=y`(:3360)、`CONFIG_ARM_SMMU_QCOM=y`(:3363)、`CONFIG_INTERCONNECT=y`(:4063)、`CONFIG_QCOM_GDSC=y`(:3211)、`CONFIG_QCOM_CLK_RPMH=y`(:3218)、`CONFIG_QCOM_SMD_RPM=y`(:3455)、`CONFIG_QCOM_CPR=y`(:3440)、`CONFIG_REGULATOR=y`(:2444)、`CONFIG_IKCONFIG_PROC=y`(:141)、`CONFIG_ANDROID_BINDER_IPC=y`(:4000) + `CONFIG_ANDROID_BINDER_DEVICES="binder,hwbinder,vndbinder"`(:4002)。

> 注：`arch/arm64/configs/defconfig` 里其实有 `CONFIG_MEDIA_SUPPORT=m`(:765)、`CONFIG_VIDEO_QCOM_CAMSS=m`(:783)、`CONFIG_I2C_QCOM_CCI=m`(:512)，但**没有生效**——实际构建用的是上面这份 `.config`（2026-12-07 15:34），说明构建流程不是 `make defconfig`，需要 lead 后续核对构建脚本用的是哪个 config 输入。

**（b）内核镜像里没有任何相机符号**

```
$ strings boot/Image | grep -ic "v4l2|camss|csid|csiphy"   → 0
```

（另外：`strings Image | grep cci_probed` 会命中，但那来自 `drivers/bus/arm-cci.c`（ARM 总线 CCI，跟高通相机 CCI 无关），不是证据。）

**（c）CAMSS 源码在树里，但没编、也不认 sm6150**

- `out/.../kernel/OBJ` 之外，`drivers/media/platform/qcom/camss/built-in.a` 只有 **8 字节**、`modules.order` 为 **0 字节**（2026-11-08）→ 未参与构建。
- `drivers/media/platform/qcom/camss/camss.c:1745-1752`（`camss_dt_match`）只匹配：`qcom,msm8916-camss`、`qcom,msm8996-camss`、`qcom,sdm660-camss`、`qcom,sdm845-camss`、`qcom,sm8250-camss`。**没有 sm6150。**
- `drivers/media/platform/qcom/camss/camss.h:75-81`：`enum camss_version { CAMSS_8x16, CAMSS_8x96, CAMSS_660, CAMSS_845, CAMSS_8250 }`；:83-86 `icc_count { ICC_DEFAULT_COUNT = 0, ICC_SM8250_COUNT = 4 }`。
- `drivers/media/platform/qcom/camss/Kconfig`：`VIDEO_QCOM_CAMSS` 依赖 `V4L_PLATFORM_DRIVERS`、`VIDEO_DEV`、`(ARCH_QCOM && IOMMU_DMA) || COMPILE_TEST`，并 select MEDIA_CONTROLLER/VIDEO_V4L2_SUBDEV_API/VIDEOBUF2_DMA_SG/V4L2_FWNODE——依赖本身都能满足，缺的是「打开 + 平台支持 + 驱动数据」。
- 磁盘上存在 `camss-vfe-170.c`、`camss-vfe-480.c`、`camss-csiphy-3ph-1-0.c`、`camss-csid*.c` 等，即 VFE170/CSID170/CSIPHY 3-phase 的算子代码已有（sm6150 可复用），但平台资源表/时钟/DT 还没接。

**（d）配套驱动缺失**

| 需要 | 现状 | 证据 |
|---|---|---|
| `camcc-sm6150`（相机时钟/复位/GDSC） | **无** | `drivers/clk/qcom/` 只有 camcc-sc7180/sc7280/sdm845/sm6350/sm8250/sm8450 |
| `imx586` V4L2 传感器驱动 | **无** | `drivers/media/i2c/` 只有 imx208/214/219/258/274/290/296/319/334/335/355/412/415 |
| `i2c-qcom-cci`（CCI 控制器驱动） | 源码在（`drivers/i2c/busses/i2c-qcom-cci.c`，20,452 B）但 **Kconfig 关闭** | `.config:1993` |
| 主线风格 DT 节点（camss/csiphy/csid/vfe/cci） | **无**（DTB 里只有 vendor 私有绑定） | 见（f） |
| `sm6150.dtsi`（上游 SoC DT 基座） | 6.6 树内没有，主线 6.6 也没有 | `arch/arm64/boot/dts/qcom/` 无 sm6150.dtsi |

**（e）树内自建 DT 只是最小启动 DTS，没有相机**

- `arch/arm64/boot/dts/qcom/sm6150-violet.dts`（6,381 B，2026-11-08，git 状态 `??`；`Makefile:222` 有 `dtb-$(CONFIG_ARCH_QCOM) += sm6150-violet.dtb`，Makefile 为已修改 `M`）：只有 model/compatible/`qcom,msm-id=<0x163 0x0>`/`qcom,board-id=<0x22 0x0>` + cpus/psci/gic/timer/memory/chosen(earlycon)，**无任何外设节点**。编译产物 `sm6150-violet.dtb` 仅 3,547 B。
- 也就是说：源码树里能编的 DTB 是「最小可启动」，而真正刷进 boot 的 DTB 是另一份（vendor/IDP DTB，见下）。

**（f）实际上机 DTB 里相机硬件节点齐全 —— 但全是 vendor 私有绑定，主线驱动不认**

boot.img 内 DTB（`dtb.bin`，md5 c8dc139c7dcdd770459fc9a267b542a5，697,171 B；`dtc -I dtb -O dts` 得到 `boot.dts`）：

```
model = "IDP"; compatible = "qcom,sm6150-idp", "qcom,sm6150", "qcom,idp";
```

节点（行号来自 `/tmp/camtriage/boot/boot.dts`）：

| 行 | 节点 | compatible |
|---|---|---|
| 609 | `qcom,camcc@ad00000` | `"qcom,camcc-sm6150", "syscon"` |
| 12837 | `qcom,csiphy@ac65000` | `"qcom,csiphy-v2.0"` |
| 12858 | `qcom,csiphy@ac66000` | `"qcom,csiphy-v2.0"` |
| 12879 | `qcom,csiphy@ac67000` | `"qcom,csiphy-v2.0"` |
| 12900 | `qcom,cci@ac4a000` | vendor CCI |
| 13039 / 13073 / 13107 | `qcom,eeprom@0/1/2` | 模组 EEPROM |
| 13140 / 13180 / 13216 | `qcom,cam-sensor@1/0/2` | 后摄（@0 主摄）、前摄、景深 |
| 13253 | `qcom,cam_smmu` | vendor SMMU |
| 13532 | `qcom,csid0@acb3000` | `"qcom,csid170"` |
| 13552 / 13596 | `qcom,vfe0@acaf000` / `qcom,vfe1@acb6000` | `"qcom,vfe170"` |
| 13639 | `qcom,vfe-lite@acc4000` | `"qcom,vfe-lite170"` |
| 11286 | gdsc `titan_top_gdsc` | regulator-name |
| 11295 | mdss gdsc | — |

主摄节点（`qcom,cam-sensor@0`，13180 起）：`cell-index=0`、`csiphy-sd-index=1`、`eeprom-src` phandle、供电 `cam_vio/cam_vana/cam_vdig/cam_clk`、GPIO `CAMIF_MCLK1`/`CAM_RESET1`、`cci-master=0`、`clocks=<cam_clk 24 MHz>`、`status="ok"`。

**结论**：DT 层告诉我们「硬件节点和供电/时钟/GPIO 信息都在」，但这些 compatible/属性和主线的 `qcom,sm6150-camss`、`qcom,csiphy-v2.0.1` 完全不同，主线 CAMSS 不会绑定它们；必须新写一套主线风格节点（可与 vendor 节点共存，vendor 节点保持未绑定即可）。

**（g）DTB 来源链（便于后续修改）**

- `/root/bootwork/` 里有：`dtb.blob`（689,471 B，改造起点）、`dtb*.dtb`/`dtb_gpu*.dts` 一系列中间产物、`Image.gz`、`ramdisk_violet.img`、`cmdline.txt`/`cmdline_gpu*.txt`。
- 构建脚本（例 `/root/build_1xx.sh`）调用：`python3 /root/pack_boot.py arch/arm64/boot/Image.gz /tmp/t90.dtb /root/bootwork/ramdisk_violet.img /root/bootwork/cmdline_gpuNNN.txt boot_gpuNNN /root/boot_gpuNNN.img`。
- `pack_boot.py` 生成 Android boot header v1：kernel 段 = `Image.gz` + 追加 DTB（本机 = IDP DTB + 我们改的 GPU/显示节点），ramdisk 补齐扇区。**即刷机内核跑的 DTB 是「MIUI IDP DTB 改造版」，树内最小 `sm6150-violet.dtb` 未用于 boot.img**。后续加相机节点可在 `t90.dtb`/`bootwork` 这条链上做，或在树内另建完整 DTS 再打包，两条路都可行（推荐后者，可维护）。

### 2.3 当前 vendor 镜像（vendor_fix7.img）—— 只有 15 个文件

`mount -o loop,ro /root/release/vendor_fix7.img /tmp/camtriage/ven` 后 `find ven -type f`：

```
ven/bin/fbdump
ven/bin/m2console
ven/bin/ohos_hdcsetup.sh
ven/bin/ohos_splashprep.sh
ven/etc/fstab.qcom
ven/etc/fstab.violet
ven/etc/init.qcom.cfg
ven/etc/init.qcom.usb.cfg
ven/etc/init.violet.cfg
ven/lib64/libglapi.so.0
ven/lib64/chipsetsdk/libEGL_impl.so
ven/lib64/chipsetsdk/libGLESv1_impl.so
ven/lib64/chipsetsdk/libGLESv2_impl.so
ven/lib64/chipsetsdk/libGLESv3_impl.so
ven/lib64/chipsetsdk/libglapi.so.0
```

**没有**：`/vendor/bin/hdf_devmgr`、`/vendor/bin/hdf_devhost`、`/vendor/etc/hdfconfig/`、`/vendor/etc/init/hdf_devmgr.cfg`、`/vendor/lib64/libcamera_host_service_1.0.z.so`、`/vendor/lib64/*vdi*`、任何相机库/固件/HAL。→ **重启、刷机都改变不了相机不可用**，这是缺件而不是坏件。

> 重要澄清：lead 背景里「vendor = MIUI 2021 原厂固件叠加」与事实不符——当前设备 vendor 是我们自建的最小镜像；2021 原厂固件包只在 `fw2021/x/` 提供 xbl/abl/tz 等固件 elf，**不含 vendor.img**（`fw_violet_V12.5.4.0.QFHCNXM.zip` 仅 69,686,024 B，是固件包不是完整 fastboot ROM）。走 Android 兼容路线还需要另找完整 MIUI V12.5.4.0 fastboot 包（约 2.5 GB）取 vendor.img。

### 2.4 原厂 Android vendor（对照物，证明「有素材但没有可复用路径」）

挂载点 `/tmp/camtriage/sv`（= 原机 dump 的 vendor 分区，Android 9，`build.prop`: `ro.build.fingerprint=xiaomi/violet/violet:9/PKQ1.181203.001/9.5.23:user/release-keys`）：

| 内容 | 路径 |
|---|---|
| 相机 HAL 进程 | `/vendor/bin/hw/android.hardware.camera.provider@2.4-service_64` |
| HAL 实现库 | `/vendor/lib64/hw/camera.qcom.so`、`/vendor/lib64/hw/android.hardware.camera.provider@2.4-impl.so`、`camera.device@3.2/3.3/3.4-impl.so`、`vendor.qti.hardware.camera.device@3.2.so` |
| 传感器模块（主摄 IMX586 共 6 个变体） | `/vendor/lib64/camera/com.qti.sensor.{imx586, imx586_factory, imx586_semco, imx586_semco_factory, imx586_sunny, imx586_sunny_factory}.so` |
| 景深/前摄等模组 | `com.qti.sensor.{imx318,imx334,imx362,imx376,imx386,imx476,imx519,imx576,imx577,ov12a10,ov13855,ov13880,ov7251,ov8856,s5k2l7,s5k2x5sp,s5k5e8,s5k5e8_semco,s5k5e8_sunny,s5k5e9yu05,max7366*}.so`；模组 bin：`ofilm_imx586/semco_imx586/sunny_imx586/ofilm_imx376/semco_imx258/semco_imx386/sunny_imx519/sunny_imx576/sunny_ov13855/altek*_imx577/liteon_imx318/362/ov7251/pmd_irs1645` 等 `.bin` |
| 调优 | `/vendor/lib64/camera/com.qti.tuned.{ofilm_imx586_cn,semco_imx386,altek1_imx577}.bin` |
| 固件 | `/vendor/firmware/CAMERA_ICP.elf`（ICP，仅 JPEG/BPS/IPE 类路径用） |
| 配置 | `/vendor/etc/camera/` 只有 AI/美颜模型（beauty_ui9_intelligent_params.config、eyelineblush.cng、lf_facerank_model.bin、megviifacepp_0_5_2_model、sdm_ys_32p_120_21_5_perturb50.bin、vidhance_calibration_F7B） |
| HAL 声明 | `/vendor/manifest.xml:227-235`：`<hal format="hidl"><name>android.hardware.camera.provider</name><transport>hwbinder</transport><version>2.4</version><interface><name>ICameraProvider</name><instance>legacy/0</instance>` |

关键判断：**这是 Android HIDL(2.4)/hwbinder/bionic 形态**，其下层还依赖 MIUI 内核里的 `drivers/media/platform/msm/camera` 下游栈（cam_smmu/cam_cpas/isp/cam_req_mgr/ICP 等），而我们的 6.6 内核完全没有这套下游驱动。⇒ 把 vendor 换回原厂也不会让 OHOS 相机可用（框架、ABI、内核驱动三条都断）。

### 2.5 OHOS 侧证据

**（a）system 镜像里有什么、缺什么**（挂载点 `/tmp/camtriage/sys`）

有：`/system/app/com.ohos.camera/Camera.hap`（1,144,371 B）；`/system/lib64/libcamera_service.z.so`、`libcamera_proxy_1.0/1.1/1.2/1.3.z.so`、`libcamera_framework.z.so`、`module/multimedia/libcamera_napi.z.so`、`ndk/libohcamera.so`；`/system/etc/init/camera_service.cfg`、`/system/etc/init/dcamera.cfg`；`/system/bin/{ps,dmesg,hilog,hidumper,sa_main}`。

`/system/etc/init/camera_service.cfg`（SA 3008）：

```
"services":[{"name":"camera_service",
  "path":["/system/bin/sa_main","/system/profile/camera_service.json"],
  "uid":"cameraserver","gid":["system","shell","access_token"],
  "secon":"u:r:camera_service:s0", ...}]
```

缺（关键）：**无** `/system/lib64/libcamera_host_service_1.0.z.so`（或任何 `libcamera_host*`）、**无**任何 `*vdi*.so`、**无** `/system/bin/hdf_devmgr`/`hdf_devhost`、**无** `/vendor/bin/hdf_*`、**无** `/vendor/etc/hdfconfig/hdf_default.hcb`、**无** `/vendor/etc/init/hdf_devmgr.cfg`、**无** `/vendor/lib64/libhdf_host.z.so` 等 UHDF 运行库。`/system/etc/init/` 里 116 个 cfg 中 hdf 相关只有 `hdf_ext_devmgr.cfg`（SA 5110 `libdriver_extension_manager.z.so`，是「驱动扩展管理器」，**与 UHDF 无关**）。

**（b）框架侧是纯 HDI 客户端，必须有 UHDF 服务端**

`foundation/multimedia/camera_framework/services/camera_service/src/hcamera_host_manager.cpp`：

- `:26` `#include "iservmgr_hdi.h"`
- `:34` `LOCAL_SERVICE_NAME = "camera_service"`
- `:84-310` 通过 `GetCameraHostVersion()` 版本协商使用 `OHOS::HDI::Camera::V1_0/1_1/1_2/1_3::ICameraHost`（iservmgr_hdi，**没有 passthrough 分支**）

`foundation/multimedia/camera_framework/services/camera_service/BUILD.gn:186-190` 依赖 `drivers_interface_camera:libcamera_proxy_1.0~1.3 + metadata`。
⇒ SA 3008 只负责框架，真正出图必须由 HDF 设备主机加载 `libcamera_host_service_1.0.z.so`（HDI 服务名 `camera_service`），再由该服务 `dlopen` VDI 实现库去驱动硬件。

**（c）OHOS 5.0.3 相机 HAL 的完整要求（源码 `drivers/peripheral/camera/`）**

```
drivers/peripheral/camera/
├── interfaces/{hdi_ipc, hdi_passthrough, include}
├── hal_c
├── hdi_service/v1_0/          # UHDF 服务端：camera_host_service_1.0
│   ├── BUILD.gn               # ohos_shared_library("camera_host_service_1.0") -> libcamera_host_service_1.0.z.so
│   └── src/{camera_host_service.cpp, camera_device_service.cpp, stream_operator_service.cpp, offline_stream_operator_service.cpp}
└── vdi_base/                  # 硬件抽象（VDI）实现
    ├── common/{buffer_manager, device_manager, metadata_manager, pipeline_core, utils}
    │   └── adapter/platform/{hdf_driver, mpp, v4l2}   # v4l2 平台：driver_adapter + buffer/device/metadata manager + pipeline_core
    ├── usb_camera/{vdi_impl, buffer/device/metadata/pipeline manager}   # 开源唯一成品 VDI
    └── v4l2/{include, src}     # 只有源文件，无 BUILD.gn；被 usb_camera 的 vdi_impl BUILD.gn 编译
```

- `hdi_service/v1_0/src/camera_host_service.cpp:39 GetVdiLibList()`；`:61-68` 从 hcs 读字符串数组 `vdiLibList`；`:96-103` 循环 `HdfLoadVdi(vdiLib)`（校验 vdi version==1、`VdiWrapperCameraHost`）。
- `drivers/hdf_core/framework/core/host/src/hdf_load_vdi.c:19`：`#define VDI_PATH HDF_LIBRARY_DIR"64/"`；`drivers/hdf_core/interfaces/inner_api/utils/hdf_base.h:137`：`#define HDF_LIBRARY_DIR "/vendor/lib"` ⇒ **VDI 库必须放在 `/vendor/lib64/`**，加载前做 realpath 前缀校验。
- HCS 配置发现：`drivers/hdf_core/adapter/uhdf2/shared/src/hcb_config_entry.c:29`，标准系统用宏 `HOST_CONFIG_DIR`，否则 `/system/etc/hdfconfig`；`GetConfigFilePath` 拼 `"%s/hdf_%s.hcb"`、产品名 `"default"` ⇒ 设备描述文件是 **`hdf_default.hcb`**。
- 打包路径：`drivers/hdf_core/adapter/uhdf2/hcs/hcs.gni:31-32` `relative_install_dir = "hdfconfig"`、`install_images = [ chipset_base_dir ]`；`:54-55` init cfg 同理；`build/ohos_var.gni:48 chipset_base_dir = "vendor"` ⇒ 落到 **/vendor/etc/hdfconfig/**、**/vendor/etc/init/**、**/vendor/lib64/**。
- 参考实现（rk3568）：`vendor/hihope/rk3568/hdf_config/uhdf/BUILD.gn`（`hdf_hcb("hdf_default.hcb")` / `hdf_cfg("hdf_devhost.cfg")`，source `./hdf.hcs`）；`.../uhdf/device_info.hcs:282-292` 定义 `hdi_server` 主机 `hostName="camera_host"`，内含 `camera_device::device0::deviceNode { policy=2; priority=100; moduleName="libcamera_host_service_1.0.z.so"; serviceName="camera_service"; }`；`.../uhdf/camera/hdi_impl/camera_host_config.hcs:4` `vdiLibList = ["libcamera_host_vdi_impl_1.0.z.so"]`。
- **关键缺口**：`libcamera_host_vdi_impl_1.0.z.so` 在整棵 OHOS 树里没有任何构建目标（grep 只命中 hcs 引用）。开源只提供 USB 相机 VDI（`vdi_base/usb_camera/vdi_impl` → `libcamera_daemon.z.so`）。**MIPI/CSI 相机的 VDI 实现必须自己写**（可基于 `vdi_base/v4l2` 的源节点做）。

**（d）构建产物里其实已有 UHDF 运行组件（只是没进当前镜像）**

`out/arm64/packages/phone/` 下已有：`vendor/bin/hdf_devhost`、`vendor/bin/hdf_devmgr`、`vendor/etc/init/hdf_devmgr.cfg`（`/vendor/bin/hdf_devmgr`，bootevent `bootevent.hdf_devmgr.ready`，critical[1,4,60]）、`vendor/etc/hdfconfig/hdf_pnp.cfg`、`vendor/lib64/libhdf_host.z.so` 及 stub。

但产品 `system_arm64_default`（`out/arm64/args.gn`: `product_name="system_arm64_default"`、`is_standard_system=true`）的 hdf 组件只列了 codec/display/input（`productdefine/common/products/system_arm64_default.json`），**没有 `drivers_peripheral_camera`**；构建时也就没编相机 HAL。`out/arm64/packages/phone/images/system.img`（962b03…）与已刷的补丁版（c5f0be…）也不同。

⇒ 也就是说：**UHDF 基础设施的二进制在源码树构建体系里是现成的，缺的是「把 camera 部件编进去 + 写 VDI + 打包进 vendor + 配 hcs/sepolicy」**。这也解释了为什么相机 App 能安装、SA 能配——但下面一层是空的。

### 2.6 上游主线状态（外部资料，2026-12）

- **SM6150 CAMSS 主线补丁**（Wenmeng Liu，v4 2026-01-12；3 个 patch）：`dt-bindings: media: qcom,sm6150-camss.yaml`（439 行新增）；camss 驱动支持（`camss.c` +198、`camss-vfe.c` +2、`camss-csiphy-3ph-1-0.c` +2、`camss.h` +1）；`arch/arm64/boot/dts/qcom/talos.dtsi` +200。硬件模型：SM6150 = 2×VFE170（各 3 RDI）、1×VFE Lite170（4 RDI）、2×CSID170、1×CSID Lite170、3×CSIPHY v2.0.1，另有 BPS/ICP/IPE/JPEG/LRME。实测：Talos EVK + IMX577，SRGGB10 4056×3040 流。依赖前置系列（csiphy regulator、CCI 属性等）。2026-04-05 Bjorn Andersson 回 `Applied, thanks!`（arch dts 补丁 commit `c0b357d5d059812e5b48fab81270d8f4c8f62162`）⇒ **主线 ≥6.17/6.18 已有 SM6150 CAMSS，6.6 需回移**。
- **QCS615（SM6150 家族）时钟控制器**：`camcc-qcs615.c`、Kconfig `QCS_CAMCC_615`、`dt-bindings` `qcom,qcs615-camcc.h`；v10 2025-06-25、v11 2025-07-02（camera/display/gpu/video 四组 CC）。另有 "clock controllers and CPU scaling for QCS615" v6（2025-08）把 video/camera/display/gpu CC 与 cpufreq-hw 加进 `sm6150.dtsi` ⇒ 上游已有 `sm6150.dtsi` 可用作参考（6.6 没有，需要补或手写节点）。
- **IMX586**：主线 `drivers/media/i2c/` 无 imx586 驱动；只有 Rockchip BSP（orangepi-xunlong/linux-orangepi 6.1 分支 `drivers/media/i2c/imx586.c`，完整 V4L2 subdev：模式表/曝光增益/测试图案等）可参考移植；模组 OTP/EEPROM（violet 有 `qcom,eeprom@0/1/2` 节点）可先不接。
- 硬件型号补充：violet 后摄主摄 = **IMX586 48MP**（模组有 ofilm/semco/sunny 三种变体），景深 = 5MP（stock 驱动里 5MP 候选为 `s5k5e8` 系），前摄 13MP。原厂 `CAMERA_ICP.elf` 只对 JPEG/双摄深度/多帧路径必要，**RAW 预览不需要它**；OTP/3A 校准对「首帧出图」不是硬前提（可固定曝光/增益），但画质调优必须补。

### 2.7 已排除项（避免重复劳动）

| 假设 | 排除依据 |
|---|---|
| GDSC/电源问题（titan_top_gdsc 没开） | 根本没有驱动去 request 这些 gdsc；节点存在只是 DT 描述。不是「开了电源就坏了」，是「没人用」 |
| DTBO 没刷/overlay 没生效 | 当前 cmdline 无 `androidboot.dtbo_idx`；boot 内 DTB 已含相机节点。主因不在 overlay |
| 相机权限/沙箱 | Camera.hap、SA 3008 cfg 都在且正常；缺的是服务端，不是权限 |
| vendor 里缺某个 firmware/文件 | 当前 vendor 连 HAL 都没有，不是「缺一个文件」级别 |
| 内核「有驱动但 probe 失败」（类似 GPU 的 EPERM） | 内核连相机子系统都没编（MEDIA_SUPPORT off、符号 0 命中），谈不上 probe |
| 相机 App 坏了 | 框架与 HAP 齐全，App 的失败是底层无服务端 |

---

## 3. 根因假设排序（置信度 / 反证）

| # | 假设 | 置信度 | 依据 | 反证/例外 |
|---|---|---|---|---|
| H1 | **内核完全没有相机子系统**（MEDIA_SUPPORT off + 无 sm6150 CAMSS 支持 + 无 camcc/imx586/主线 DT），任何用户态都无硬件通道 | **100%** | 2.2 全部；`/dev/video*` 必空；Image 符号 0 命中 | 无（唯一保留：若之前有人刷过带相机驱动的小内核，需上机 `zcat /proc/config.gz` 确认，见验证清单 V1） |
| H2 | **OHOS 相机 HAL 用户态完全没有落地**（无 UHDF runtime、无 camera_host 服务库、无 VDI 库、无 hcs），camera_service 找不到 HDI 服务端 | **95%** | 2.3、2.5：两个镜像均无 `hdf_devhost/devmgr`、`hdf_default.hcb`、`libcamera_host_service_1.0.z.so`、`*vdi*` | 无；框架库和 HAP 齐全，故现象应是「App 能开、拿不到相机/报错」而非「无相机服务」 |
| H3 | **厂商 Android HAL 不可直接复用**（HIDL 2.4/hwbinder/bionic，且依赖 MIUI 下游 msm-camera 内核驱动；我们没这套内核栈，也没有当前 vendor 里的这些库） | **90%** | 2.4；kernel binder 虽已开但用户态无 bionic/libhwbinder/libhidl/gralloc | 若未来另找完整 MIUI vendor.img 并实现 bionic 兼容层，理论上可复用其 HAL 逻辑，但工作量另外算（见路线 C） |
| H4 | **传感器/模组校准与 3A tuning 缺失**（IMX586 三种模组 + EEPROM OTP + vendor tune bin 只在 Android 用），会让画面偏色/曝光差，但不是「打不开」的根因 | **70%**（作为后续工作项） | 2.4 调优文件；violet 有 eeprom 节点 | 首帧 RAW 预览可先固定曝光/增益绕过；不是当前「不能用」的原因 |
| H5 | **CAMERA_ICP.elf 缺失**会导致 JPEG/双摄深度/多帧不可用 | **60%**（后续工作项） | 2.4；主线 CAMSS 有 BPS/ICP/IPE 节点但驱动支持有限 | 不影响 RAW/预览；OHOS 拍照可先走软件 JPEG（相机 App 侧） |
| E1 | GDSC/时钟/电源没打开 | 已排除 | 2.2/2.7 | — |
| E2 | DTBO 未刷 | 已排除 | 2.2（cmdline 无 dtbo_idx；DTB 已含节点） | — |
| E3 | 权限/sepolicy | 已排除（无服务可谈） | 2.5 | — |
| E4 | vendor 缺单个文件/firmware | 已排除（缺口在整层） | 2.3 | — |

---

## 4. 设备验证命令清单（lead 直接粘贴执行）

> 前提：在设备 root shell（串口 console，或 lead 现有 hdc 通道）执行。全部为**只读**命令，不要改分区、不要刷机。
> 目的：用 1 次上机把「H1/H2」钉死并抓当前失败签名，预计 5–10 分钟。

| # | 目的 | 命令 | 预期输出（本报告预测） |
|---|---|---|---|
| V1 | 内核配置确认 | `zcat /proc/config.gz \| grep -E "MEDIA_SUPPORT\|VIDEO_QCOM_CAMSS\|I2C_QCOM_CCI\|CAMCC"` | `# CONFIG_MEDIA_SUPPORT is not set`、`# CONFIG_I2C_QCOM_CCI is not set`、CAMCC 全 `is not set`（与 2.2a 一致） |
| V2 | 内核有没有 V4L2 设备 | `ls /dev/video* /dev/media* 2>&1; cat /proc/devices \| grep -i video` | `No such file or directory`；`/proc/devices` 无 video 行 |
| V3 | 内核有没有相机驱动加载过 | `dmesg \| grep -iE "camss\|csid\|csiphy\|vfe\|imx586\|camcc\|cam_smmu"` | 空（最多 vendor 无关日志）；不会有 probe 记录 |
| V4 | DTB 里相机节点是否在（证明硬件信息在、驱动没绑） | `find /proc/device-tree -iname "*csiphy*" -o -iname "*cam-sensor*" -o -iname "*camcc*" -o -iname "*cci*" 2>/dev/null` | 命中 `.../soc/qcom,csiphy@ac65000`、`.../qcom,cam-sensor@0`、`.../qcom,camcc@ad00000` 等（与 2.2f 一致） |
| V5 | 确认当前跑的是 vendor IDP DTB | `cat /proc/device-tree/model` | `IDP` |
| V6 | UHDF 运行环境是否存在 | `ls -l /vendor/bin/hdf_devhost /vendor/bin/hdf_devmgr /vendor/etc/hdfconfig/hdf_default.hcb /vendor/etc/init/hdf_devmgr.cfg 2>&1` | 全部 `No such file or directory` |
| V7 | OHOS 相机 HAL 服务库是否存在 | `ls -l /vendor/lib64/libcamera_host* /vendor/lib64/*vdi* /system/lib64/libcamera_host* /system/lib64/*vdi* 2>&1` | 全部 `No such file or directory` |
| V8 | camera_service（SA 3008）是否在跑 | `ps -ef \| grep -iE "camera\|sa_main"; hidumper -s 3008 2>&1 \| head -30` | 可见 `sa_main /system/profile/camera_service.json`；hidumper 可能报 SA 未找到或超时（取决于 SA 状态） |
| V9 | **抓当前失败签名**（最重要） | `hilog \| grep -iE "camera|CameraService\|HdfLoadVdi\|iservmgr" \| tail -60` | camera_service 启动日志 + `GetCameraHost failed` / 找不到 `camera_service` 服务 / HDI 连接失败类错误；**不会有** HDF 相关日志 |
| V10 | 是否有 HDF 设备节点/进程 | `ls /dev \| grep -i hdf; ps -ef \| grep -i hdf` | 空（无 hdf_devmgr/devhost） |
| V11 | 当前 vendor 是否如报告所述最小化 | `find /vendor -type f \| wc -l; ls /vendor` | 15（bin/etc/lib64）；无 hw、无 firmware、无 hdfconfig |
| V12 | 内核 binder 状态（为路线 C 判断前置条件） | `ls -l /dev/binder /dev/hwbinder /dev/vndbinder 2>&1; cat /proc/config.gz \| zcat \| grep BINDER` | `/dev/hwbinder` 等存在；`CONFIG_ANDROID_BINDER_IPC=y`（内核已有安卓 IPC 通道，但用户态库仍缺） |
| V13 | 相机 App 当前行为（可选，人工观察） | `ls -l /system/app/com.ohos.camera; hilog -x \| grep -i camera \| tail -40` | HAP 存在；打开相机 App 后仅有框架层错误日志，无 sensor 相关 |

**判定标准**：
- V1–V3 命中预测 ⇒ H1 确认（内核层为 0，无需再查内核相机驱动）。
- V6–V9 命中预测 ⇒ H2 确认（用户态 HAL 为 0），且 V9 的失败签名可直接写进 `LOG.md`。
- 任一 V1/V6 与预测不符（例如 `/dev/video0` 出现）⇒ 说明当前 boot/vendor 与我离线看到的镜像不一致，先核对 `md5sum`（boot e908…? vendor e908fa2f…）再继续。

---

## 5. 实现路线与工作量（按可行性排序）

> 人日 = 1 名熟练嵌入式/Linux 图形相机方向工程师、全职、含调试。风险=技术不确定性 × 依赖外部条件。

| 路线 | 内容 | 工作量 | 风险 | 结论 |
|---|---|---|---|---|
| **P0（推荐先做，1–2 人日）** | 打一个「相机链路骨架」：把 `drivers_peripheral_camera` 加进产品编出 `camera_host_service_1.0` + 自写一个返回 0 相机的 stub VDI（`libcamera_host_vdi_impl_1.0.z.so`），打包 UHDF runtime（hdf_devmgr/hdf_devhost/hdf_default.hcb/hcs/init cfg/param dac/sepolicy）进 vendor；验证 SA 3008 ↔ HDI 服务 `camera_service` 能连上、相机 App 打开后显示「无相机」而不是挂起。 | **1–2** | 低：纯集成，源码与产物都现成（out/arm64 已有 devhost/devmgr） | **最小成本把「H2」消灭**，并为路线 A/B 铺好 HAL 管道 |
| **A. 内核 CAMSS 移植（内置相机根本前提）** | A1 打开 MEDIA/V4L2/CAMSS/CCI/CAMCC 配置并确认依赖（0.5–1）；A2 回移 SM6150 CAMSS 支持（bindings + camss.c 平台表 + vfe/csiphy ops 差异 + sm6150.dtsi 相机片段）（5–8）；A3 回移/新建 `camcc-qcs615` 时钟驱动（3–5）；A4 移植 IMX586 V4L2 subdev 驱动（3–5）；A5 在现有 vendor DTB（或树内新 DTS）写主线风格节点 csiphy×3/csid/vfe/vfe-lite/cci/camcc/iommu/regulators/icc，与 vendor 私有节点共存（5–8）；A6 首帧调试（CCI 探测/时钟/供电/带宽/V4L2 抓 RAW）（5–8） | **20–32** | 高：camcc 时钟树与 RPMh 依赖、IOMMU/stream-id、regulator（titan_top_gdsc/cam_vio/cam_vana/cam_vdig）、CSIPHY 3-phase 差异、与其他 vendor 节点共存 | 无此步则内置相机永久不可用；有主线补丁可抄，但「能不能出图」取决于调试 |
| **B. OHOS 相机 HAL/VDI 落地（把 A 接到框架）** | B1 产品配置加入 `drivers_peripheral_camera`，编出 `camera_host_service_1.0` + `camera_daemon` 目标（2–4）；B2 写 `libcamera_host_vdi_impl_1.0.z.so`：复用 `vdi_base/v4l2` 的 `v4l2_source_node` 等，把 UVC 节点替换为 CAMSS 管线（sensor subdev → csiphy → csid → vfe capture），实现 buffer/metadata/stream 最小集（8–12）；B3 UHDF runtime 与 hcs/sepolicy/init 顺序打包进 vendor（3–5）；B4 联调 camera_service + Camera App：预览/拍照/闪光灯/前后摄切换（3–5） | **16–26** | 中高：无参考 MIPI VDI 实现；OHOS 5.0 相机框架对 metadata 有强校验；pipeline 定制重 | 必做；若先做 P0，B1/B3 已顺带完成大半 |
| **C. Android camera HAL 兼容层（HIDL/hwbinder 桥）** | 在 OHOS 上补 bionic/libhidl/libhwbinder/libgralloc/libion 子集 + 跑起 `camera.provider@2.4-service` + 复用原厂 `camera.qcom.so` + 内核侧仍要编 MIUI 下游 msm-camera 驱动栈（`drivers/media/platform/msm/camera`，cam_smmu/cam_cpas/isp/cam_req_mgr/ICP/JPEG）；内核 binder 已开（`.config:4000`）是唯一现成条件 | **40–80+** | 极高：等于在 OHOS 上重建 Android 用户态子集；依赖 ABI/IPC 全兼容；维护成本高 | **不建议**（除非目标变成「跑 Android 相机」） |
| **D. 降级/替代方案** | D1 USB UVC 摄像头：内核开 `CONFIG_USB_VIDEO_CLASS` + 用开源 `vdi_base/usb_camera`（编 `libcamera_daemon.z.so`）+ hcs 指向它 + OTG 供电 ⇒ OHOS 相机 App 显示 USB 相机预览，可演示「相机能用」但不是内置相机（3–5 人日）；D2 = P0（1–2 人日）；D3 双摄景深/闪光灯/EEPROM 校准（A+B 之后 +3–5） | **3–5（D1）/ 1–2（D2）** | 低：开源成品；D1 需 USB Host/供电线缆 | **性价比最高的「能拍照」演示** |
| **E. 整体复用原厂 Android 相机内核栈** | 把 MIUI `drivers/media/platform/msm/camera` + 相机 GDSC/CCI/ISP 全迁到 6.6 | **50–120** | 极高：下游 kernel API/私有 IOMMU/ABI 全不兼容，等价重写 | 不推荐 |

### 分阶段建议（若决定做「内置相机」）

1. **P0（本周，1–2 人日）**：stub VDI + UHDF 打包上机，验证 HDI 链路（V8/V9 从「无服务」变成「连上但 0 相机」）。
2. **A2/A3/A4 并行（约 2–3 周）**：内核先能 `v4l2-ctl --list-devices` 看到 sensor、media-ctl 建链、抓出 RAW 首帧（不依赖 OHOS HAL，用静态 v4l2 工具最快）。
3. **B2/B4（约 2–3 周）**：把 VDI 管线接 CAMSS，OHOS 相机 App 预览出图。
4. **P3（后续）**：拍照 JPEG（软件编码或保留 ICP 固件）、双摄/闪光灯、3A 调优、动态权限/隐私规范。

**总工作量（到内置相机预览可用）≈ 35–55 人日**；风险集中在路线 A 的时钟/电源/IOMMU 调试与路线 B 的元数据/管线适配。

### 关键前置检查（动手前先确认，各 0.5–1 人日）

- [ ] `CONFIG_MEDIA_SUPPORT` 打开后，与现有 GPU/显示（kgsl port、fbdev）是否冲突（大概率不冲突，媒体框架独立）。
- [ ] 6.6 回移目标版本：SM6150 CAMSS 补丁落在 6.17/6.18 主线，需确认回移兼容性（camss API 差异小，但 `sm6150.dtsi` 与 icc/clock 基座要补）。
- [ ] vio/vana/vdig 供电与 CAMIF MCLK/GPIO 是否由现有 regulator/pinctrl 框架可用（DT 里有，但需要 regulator 驱动绑定；violet 的 cam_vio 等在 PM6150 PMIC 上）。
- [ ] IOMMU：用 vendor 的 cam_smmu 表推 stream-id，还是改用主线 arm-smmu 节点（推荐后者，需确认 SID 映射）。
- [ ] 传感器模组识别（ofilm/semco/sunny imx586 三种），首帧前确认 I2C 地址与 24 MHz MCLK。
- [ ] OHOS 侧 `hdf_devmgr` 启动顺序/权限（init cfg 已现成；`hdf_pnp.cfg`、`hdf_devmgr.para.dac` 也要一起打）。
- [ ] 若走 D1 USB：确认 violet OTG 供电能力（可能需 Y 线/hub）与 `CONFIG_USB_VIDEO_CLASS`。

---

## 6. 引用到的历史文档/结论（避免重复劳动）

本次在 `D:\trae\hm\doc\` 全量 grep 过 `camera/相机/CAMSS/ISP/cci`：**无任何既往相机排查/移植记录**，相机仅作为 GDSC 节点名出现在 GPU 文档中。相关：

- `doc/GPU_V2/KGSL_PORT_PLAN.md:741`：提到 DT 中 20 个 `compatible="qcom,gdsc"` 节点（含 `titan_top_gdsc`）；`doc/GPU_V2/LOG.md:1184`：gdsc-regulator 绑定全部 gdsc 节点；`doc/NEXT_SESSION_PROMPT.md:383,401`：gdsc 相关风险。⇒ 相机 GDSC 节点目前无人使用，属正常（无相机驱动）。
- `doc/GPU_V2/RELEASE_20261211.md`：当前刷机/构建流程（本报告的镜像 md5 与之一致）。
- `doc/NEXT_SESSION_PROMPT.md`：内核 6.6 构建与 `/root/bootwork` 打包链（pack_boot.py/boot_release.img 来源）。
- 本次新产出（临时证据，可复现）：
  - `/tmp/camtriage/boot/{Image,dtb.bin,boot.dts}`（boot.img 解包 + `dtc -I dtb -O dts`）；
  - `/tmp/camtriage/{sys,ven,sv}`（system_lib2、vendor_fix7、原机 stock vendor 只读挂载）；
  - 本报告 §2.2/2.3/2.4 的清单与行号均可由上述路径复现。
- 复现要点（boot.img 解析）：boot header v1，kernel 段偏移 4096、长 7,692,973 B；DTB 在 kernel 段尾部（文件内 raw offset 6,995,802，长 697,171 B）；`dd` 取出后 `dtc -I dtb -O dts -o boot.dts dtb.bin`。
- 后续建议写入 `doc/GPU_V2/LOG.md` 的要点：相机不可用由「内核 MEDIA/CAMSS 未开启 + 用户态相机 HAL/VDI 未落地」双缺导致；路线 A+B 合计 35–55 人日；P0 stub 1–2 人日可让相机 App 优雅报无相机。

---

## 附：本次未做/未验证项（交给 lead 上机或后续）

1. **未上机**（按硬约束）：所有运行时现象均来自静态证据推断；§4 的 13 条命令需 lead 在设备执行确认。
2. 未验证 `zcat /proc/config.gz` 与源码树 `.config` 完全一致（内核版本号 #602 与 .config 日期 2026-12-07 吻合，但建议 V1 确认）。
3. 未确认传感器模组具体变体（需读 EEPROM/OTP 或后续 I2C 探测）。
4. 未评估 camcc 时钟频率/带宽需求细节（回头做 A3 时查主线上游 QCS615 讨论与 sm6150.dtsi 参考）。
5. 未找到 MIUI V12.5.4.0 完整 vendor.img（`fw2021/` 只有固件 elf）；若决定走路线 C/E 需要 lead 补充该素材。
