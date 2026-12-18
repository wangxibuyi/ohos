# 构建说明（BUILD.md）

本仓库包含「**开源鸿蒙 5.0.3 移植到红米 Note 7 Pro（violet / SM6150）**」的**最终源码 + 实验日志 + 构建材料**。
目标是：有 OpenHarmony 5.0.3 Release 源码树的人，可以按本文复现内核、boot 镜像与 OHOS 侧改动，自己编出可刷镜像。

> 实验细节（每处修改的原因、验证过程、未完成项目）见 `docs/` 下日志：
> `VULKAN_PROGRESS.md`（图形/GPU/显示）、`WIFI_B_PROGRESS.md`（WiFi）、`LOG.md`（全程）、`EXPERIMENT_LOG.md`（早期）。

## 目录

```
src/                     最终驱动/脚本源码（触控、显示/面板/DSI/splash、boot 脚本、验收脚本）
docs/                    实验日志
build/
  pack_boot.py           boot 镜像打包器：Image.gz + dtb + ramdisk + cmdline → boot.img
  cmdline.txt            内核命令行
  args.gn                gn 构建参数（out/arm64/args.gn 的副本，OHOS 全量构建用）
dt/
  violet-wcn3990.dts     当前在用的设备树源（wcn3990 WiFi 节点版，对应 wifi6.dtb）
kernel/
  config/violet-6.6.config    内核 .config（Linux 6.6 / arm64 / SM6150 / violet）
  patches/violet-kernel-6.6.patch  内核全部改动（基于 OpenHarmony linux-6.6 `a500e63cb`）
ohos-patches/            OHOS 用户态补丁（各 git 仓库的 diff）
ohos-modified-src-2026-12-18.zip  修改后的完整源文件（用户态 60 仓 + 内核；518 文件；与补丁等价，可直接查看/替换）
```

## 1. 内核

**基线**：OpenHarmony 5.0.3 Release 的内核源码 `kernel/linux/linux-6.6`，git tag/commit `a500e63cb`（`!127 hmdfs remount` 那一版）。

```bash
# 假设 OHOS 源码树位于 $OHOS，例如 /root/ohos50/OpenHarmony-v5.0.3-Release/OpenHarmony
K=$OHOS/kernel/linux/linux-6.6
cd $K
git apply /path/to/kernel/patches/violet-kernel-6.6.patch   # 含全部修改 + 新增源码
cp /path/to/kernel/config/violet-6.6.config .config
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j16 Image.gz
# 产物：arch/arm64/boot/Image.gz
```

补丁包含的主要内容（都在 `docs/` 日志里有来龙去脉）：

- 新增驱动：`drivers/gpu/kgsl_port/`（Adreno KGSL 移植，生成 `kgsl_port.ko`）、`drivers/input/touchscreen/nvt_touch_f7b/`、`lct_tp_*.c/h`、`drivers/char/d014_paint.c`、`drivers/clk/qcom/{dispcc,gpucc,gcc}-sm6150.c`、`gdsc-regulator.c`、`qcom-osm-sm6150.c`、`drivers/regulator/qcom-qpnp-lcdb-regulator.c`、`drivers/ufs/*`、pinctrl-sm6150 等
- 修改：`arch/arm64/boot/dts/qcom/`（Makefile、`sm6150-violet.dts`）、`net/qrtr`、`ath10k`（snoc/ce 探针与日志、HTC 超时可调）、`drivers/iommu`、`drivers/regulator`、`drivers/clk`、`drivers/net`、`arch/arm64/mm/cache.S` 等
- 若个别 `.bak` 文件冲突可忽略；补丁适用于上面的基线 commit，别用太新的 6.6 树。

> 说明：内核 `.config` 是在设备 `/proc/config.gz` 基础上加 WiFi/触摸/显示选项生成的（树内原 `.config` 缺 `ARCH_QCOM`，直接编会启动 panic，见 `docs/WIFI_B_PROGRESS.md`）。

## 2. 编译设备树并打包 boot.img

```bash
dtc -I dts -O dtb -o violet-wcn3990.dtb dt/violet-wcn3990.dts
python3 build/pack_boot.py arch/arm64/boot/Image.gz violet-wcn3990.dtb \
        <ramdisk 镜像> build/cmdline.txt violet boot.img
```

- `pack_boot.py` 用法：`pack_boot.py <Image.gz> <dtb> <ramdisk.img> <cmdline.txt> <name> <out.img>`（见其头部注释）。
- ramdisk：用 OHOS 5.0.3 ramdisk 或原厂 `boot.img` 里解出来的 ramdisk（`ramdisk_rev400.img` 即来自原厂镜像，约 2.3MB）。
- 刷写：`fastboot flash boot boot.img`；目标分区在机上是 `/dev/block/mmcblk0p76`（boot），p82 = modem，p85 = system，p86 = vendor，p87 = userdata。

## 3. OHOS 用户态（2d_graphics / skia / window_manager 等）

`ohos-patches/` 共 60 个补丁 + `map.txt`（含全部新增未跟踪源文件，如 graphic_2d 的 `vk_gpu_frame_backend.h/.cpp`、`splash_fb_composer.h/.cpp`，skia 的 `GrVulkanTracker.h`，device/qemu 的 `hdf_config/*`，samgr 的 `dbgdump.cfg`）（`仓库路径 补丁文件` 两列）：**所有检测到实质改动的 OHOS 仓库都在里面**（扫描 `find $OHOS -maxdepth 5 -name .git` 得到的 77 个有改动仓库，去掉空 diff/测试数据/第三方整包噪声后剩 60 个；kernel/linux/linux-6.6 在内核补丁里，不重复）。文件名 = 仓库路径把 `/` 换成 `_`。批量应用：

```bash
O=$OHOS
cd $OLDPWD   # 本目录（_publish3）
while read repo f; do
  echo "== $repo"
  git -C "$O/$repo" apply --check "$PWD/ohos-patches/$f" && git -C "$O/$repo" apply "$PWD/ohos-patches/$f"
done < ohos-patches/map.txt
```

核心补丁：

- `foundation_graphic_graphic_2d.patch`（~570KB，60 个 tracked 文件 + 4 个新增源文件 `vk_gpu_frame_backend.h` / `skia_vk_gpu_frame_backend.cpp` / `splash_fb_composer.h/.cpp`）：Vulkan/GPU 帧路径（`VkbeGpuFrameBackend`、readback 行距 4352→4320 修复）、`RSSurfaceFrameOhosRaster`（`FlushGpuToBuffer` / `dstStride=width*4`）、`rs_main_thread`（200ms tick `a246`、UIFirst 开关）、`RSSystemProperties`、`RSSurfaceOhosRaster` 等
- `foundation_graphic_graphic_surface.patch`（89KB）：surface/display buffer 相关
- `foundation_window_window_manager.patch`（31KB）
- `third_party_skia.patch`：SK_VULKAN 等（含新增 `GrVulkanTracker.h`）
- `third_party_mesa3d.patch`（17 文件）：`build_id.c` 早退等 Mesa 改动（另见下方 Mesa 说明）
- 其余：`drivers/{peripheral,hdf_core,interface}`（HDF 驱动/配置）、`base/*`（init/startup/access_token/hiviewdfx/…）、`build`、`productdefine/common`、`arkcompiler/{ets_runtime,ets_frontend}`、`applications/standard/*`（10 个应用）、`vendor/ohemu`、`developtools/*`、`commonlibrary/c_utils`、`third_party/{toybox,wpa_supplicant,cups-filters,libdrm,vulkan-loader}`、`kernel/linux/build`、`device/qemu` 等的小修补

说明：`third_party/{grpc,abseil-cpp,node,bzip2,iptables,freetype,re2,flatbuffers,pcre2,icu,e2fsprogs}` 等仓库的 `git status` 里的未跟踪内容属于上游整包源码/构建产物，不属本项目改动，未放进补丁；`av_codec`、`xts/acts` 仅测试数据二进制变动，也未纳入。

**Mesa**：`third_party/mesa3d` 的改动见 `third_party_mesa3d.patch`（`src/util/build_id.c` 的 `build_id_find_nhdr_callback` 早退——OHOS musl 下遍历 PT_NOTE 越界崩溃；以及 llvmpipe 重编相关）。`swrast_dri.so` 用 llvmpipe 重编的过程见 `docs/VULKAN_PROGRESS.md`；如果不需要 Vulkan/llvmpipe 可跳过 Mesa 重编。

**构建命令**（OHOS 5.0.3）：用 `./build.sh`（product 配置见 `docs/LOG.md`）或直接对 `out/arm64` 用 `gn gen out/arm64 && ninja -C out/arm64 <target>`；当时编过的关键目标：`graphic/graphic_2d/lib2d_graphics.z.so`、`graphic/graphic_2d/librender_service_base.z.so`、`librender_service.z.so`、`libcomposer.z.so`、`third_party/skia/libskia.z.so` 等。

## 4. 设备端配置文件（不随仓库分发，可手工写入）

| 文件 | 内容 / 作用 |
| --- | --- |
| `/etc/unirender.config` | `ENABLED_FOR_ALL\n`（启用 uni render，否则新镜像黑屏） |
| `/vendor/bin/ohos_splashprep.sh` | 用 `src/boot/ohos_splashprep.sh` 替换（开机自愈/调频/启动 launcher/systemui） |
| `/system/etc/init/graphic.cfg` | 调频：`insmod /system/usr/gpu/kgsl_port.ko` + `exec /system/bin/sh /system/bin/vkp_gpu_init.sh`（见 `docs/VULKAN_PROGRESS.md`） |
| `/system/usr/gpu/kgsl_port.ko` | 由内核 `drivers/gpu/kgsl_port` 编译或从 release 取；开机脚本也会 insmod |
| `/system/etc/param/distributed_file.para` | `const.distributed_file_property.enabled=false`（无 hmdfs 内核模块时用） |

## 5. 不能公开分发的内容

- `vendor.img` / `/vendor` 下高通、小米、OHOS vendor 专有库与配置
- `/system/lib/firmware` 里的 modem/ADSP/WCN 固件镜像（原厂 `NON-HLOS.bin` 内容）
- 原厂 `boot.img` / `system.img` 及提取出来的 `.so`
- `release_2026-12-15` 里的预编译二进制（可在构建完成后用 `src/boot/release_accept_v4.sh` 验收）

这些请从自己的设备或原厂刷机包提取；提取命令与流程见 `docs/LOG.md` 与 `docs/VULKAN_PROGRESS.md`。

## 6. 状态与限制（详见 README 的已完成/未完成表）

- ✅ 显示/触控/GPU/Vulkan 桌面 60fps、验收通过（`src/boot/release_accept_v4.sh`）
- ❌ WiFi：WCN3990/MPSS 可启动、QRTR/rmtfs/tqftpserv/pd-mapper 通，但 `ath10k` HTC 无响应（`ctl_resp never came in (-110)`），无 `wlan0`，根因未明
- ❌ 相机（缺 HDF 内核 + camera_host_service）、音频/传感器/蓝牙/蜂窝
