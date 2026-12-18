# 新会话提示词：完整 OpenHarmony 5.0.3 phone 构建（arm64 / violet SM6150）

> 直接复制本文件全部内容到新会话作为第一条消息。
> 本任务与"显示移植""内核移植"是三条独立线，本文件只覆盖"完整 OHOS phone 构建"。
> 最后核实：**2026-11-18 full27 `build success`，完整镜像已产出**。

## 【任务】
完成 Redmi Note 7 Pro（violet / SM6150）上的 OpenHarmony 5.0.3 完整手机镜像构建（arm64）。
目标：用 OHOS 原生 build 链产出 arm64 的 system.img / vendor.img / ramdisk 等完整镜像。

## 【当前状态：构建已通过（full27）】

- 命令：`cd /root/ohos50/OpenHarmony-v5.0.3-Release/OpenHarmony && python3 build/hb/hb build --product-name qemu-arm64-linux-min --skip-partlist-check`
- 结果：`[OHOS INFO] qemu-arm64-linux-min build success`，`HB_EXIT=0`，Cost Time `0:05:51`
- 日志：`dump_ohos/ohos_build_full27_audio_policy_guard.log`
- 节点数从 full26 的 4682 降到 3010（回退蓝牙依赖后裁掉整个蓝牙栈编译）

**产物**（`out/qemu-arm-linux/packages/phone/images/`）：

| 镜像 | 大小 |
|---|---|
| `system.img` | 3.0 GB |
| `vendor.img` | 100 MB |
| `userdata.img` | 100 MB |
| `ramdisk.img` | 2.3 MB |
| `updater.img` | 8.4 MB |
| `eng_system.img` | 12 MB |

另：`packages/phone/system/` 212 MB、`system.zip` 211 MB、`vendor/`、`root/`、`sa_profile/` 均已生成。

## 【本轮关键修复（full27，勿回退）】

**症状**：full26 失败于 `audio_policy_service.h:1270`
`error: use of undeclared identifier 'Bluetooth'`（4 errors）。

**真正的因果链**：
1. 上游 `services/audio_policy/BUILD.gn` 用部件开关同时门控宏和依赖：
   ```
   if (bluetooth_part_enable == true) {
     cflags += [ "-DBLUETOOTH_ENABLE" ]
   }
   ...
   if (bluetooth_part_enable == true) {
     deps += [ "../../frameworks/native/bluetoothclient:audio_bluetooth_client" ]
     external_deps += [ "bluetooth:btframework" ]
   }
   ```
2. `bluetooth_part.gni` 由 `global_parts_info.communication_bluetooth` 决定；`qemu-arm64-linux-min` 不含蓝牙部件 ⇒ `bluetooth_part_enable = false` ⇒ 宏不定义、蓝牙库不链接。
3. **上游缺陷**：`audio_policy_service.h` 的 `class AudioA2dpOffloadManager : public Bluetooth::AudioA2dpPlayingStateChangedListener` 没有 `#ifdef BLUETOOTH_ENABLE` 保护（前向声明和成员变量都有保护，唯独类定义漏了）。

**错误的旧修法（已被否证，勿重复）**：把 BUILD.gn 两处 `if (bluetooth_part_enable == true)` 删掉改成无条件 —— 宏生效的同时强行编译整个蓝牙栈，节点数 4682。

**正确修法（当前已落地）**：
1. `BUILD.gn` 回退到 git HEAD（`git -C <audio_framework> checkout -- services/audio_policy/BUILD.gn`），sha256 `948e9567…`
2. `audio_policy_service.h` 给类定义加 `#ifdef BLUETOOTH_ENABLE` / `#endif`，ifdef/endif 平衡 11/11，sha256 `c78b4f4f…`
3. 备份：`audio_policy_service.h.before-arm64-audio-policy-offload-guard`

**验证路径（快速复现，不必全量）**：改完先 `gn gen` 确认 35434 targets / exit 0，再跑 hb 增量构建。

**注意**：直接用 `prebuilts/build-tools/linux-x86/bin/gn gen` 会引入 `multiple rules generate obj/developtools/ace_ets2bundle/install_arkguard_tsc.stamp`，必须走 hb。

## 【已跨过的历史障碍（不要重做）】
1. arm64 musl crts 已存在（`prebuilts/ohos-sdk/linux/15/native/sysroot/usr/lib/aarch64-linux-ohos/`）。
2. ohpm 外网可用（`repo.harmonyos.com`）。
3. arm64 工具链验证通过（OHOS clang 15.0.4）。
4. `--skip-partlist-check` 绕过 component 未注册。
5. linux-5.10 vDSO：`kernel/linux/build/kernel.mk` 的 `LLVM_IAS=1` 已改 `0`（GNU as）。
6. full3~full26 逐组件 arm64 修复：dms、jpeg HDI、toybox、ipc、memmgr、ressched、qos、virtual_screen、window_powermgr、key_event、audio_effect/audio_timeout、mmi_ipc、hidumper、audio_policy_bt。每轮日志与修复记录在 `dump_ohos/`。

## 【冒烟测试（2026-11-18，方案 A 已完成，结论决定性）】

**产物**：`dump_img/boot-ohos-smoke.img`，9,232,384 B，sha256 `531d772cb2655525dc56f3cf7f4d01a333bcabd749e5b5a66112aee0902db26c`
组成：`gzip(6.6 Image #334)` + `violet_r357.dtb`(689,471 B) + `OHOS ramdisk.img`(2,323,073 B, gzip)
cmdline：项目标准 + 自愈（`hung_task_panic=1 hung_task_timeout_secs=20 softlockup_panic=1 panic=10 panic_on_rcu_stall=1`）
执行方式：`fastboot boot`（不写任何分区），设备已自动回 Android。

**结果：6.6 内核成功拉起 OHOS init**（pstore 证据 `dump_ohos/pstore_ohos_smoke/console-ramoops-0`）：
```
[0.220447] Unpacking initramfs...
[0.281881] Freeing initrd memory: 2268K
[0.442264] Run /init as init process
[0.463336] [pid=1][Init][INFO][init_firststage.c:166]Start init first stage.
[0.463540] [pid=1][Init][INFO][device.c:33]mount dev tmpfs
[0.465664] [pid=1][Init][ERROR][device.c:74]Mount selinuxfs failed. No such file or directory
[0.467854] [pid=1][Init][INFO][init_mount.c:39]Cannot load fstab from command line, try read from fstab.required
[0.468170] [pid=1][Init][ERROR][init_mount.c:42]Failed get fstab.required
[0.469260] Kernel panic - not syncing: Attempted to kill init! exitcode=0x0000ff00
```

**唯一失败根因（代码级）**：`base/startup/init/services/init/standard/init_mount.c:36-43`
`LoadFstabFromCommandLine()` 返回 NULL（cmdline 无 `fstab=`），回落 `/system/etc/fstab.required`，而 first stage 时 /system 尚未挂载 ⇒ 必然失败。
ramdisk 内不存在任何 fstab；qemu 的 fstab 在 `vendor/etc/fstab.qemu.arm.linux`（virtio `vdX` 设备，不可直接用于 eMMC）。

**修复方案（设计已确认，未执行）**
1. 为 violet 定制 fstab（依据 `packages/phone/system/` 含 `usr`、`vendor/` 仅 `etc`，映射与 qemu 语义一致）：

   | src | mnt | 说明 |
   |---|---|---|
   | `/dev/block/mmcblk0p85` | `/usr` | system 分区（OHOS 的 usr 在 system.img 内） |
   | `/dev/block/mmcblk0p86` | `/vendor` | vendor 分区 |
   | `/dev/block/mmcblk0p87` | `/data` | userdata |
   | `/dev/block/mmcblk0p50` | `/misc` | misc |

2. 放进 ramdisk 的 `/etc/fstab.violet`，并重打 ramdisk.img
3. boot.img cmdline 增加 `fstab=/etc/fstab.violet`
4. **必须先刷 system.img 与 vendor.img**（方案 B），否则 /usr 挂载的是 Android 内容

**方案 B 前置风险**
- 会覆盖 Android system/vendor，需先备份：`system` 3.5 GiB、`vendor` 2.0 GiB
- 已确认 `unlocked:yes`、`partition-type:system: ext4`（与镜像格式一致）
- 分区容量充足：system 3.50 GiB vs 镜像 3.00 GiB

## 【构建通过后仍未解决的问题（下一步）】

**A. 4 条 startup_guard 告警（不阻塞构建，但影响可启动性）**
1. `Error, invalid selinux config path` — `out/.../system/etc/selinux/config` 缺失
2. `Error, invalid parameter file` — `system/etc/selinux/targeted/contexts/parameter_contexts` 缺失
3. `[NOT ALLOWED] quickfix has different passwd and group values`
4. `[NOT ALLOWED] librebootmodule.z.so 依赖 libhisysevent.z.so 不在白名单`

前两条属 selinux 策略未生成（qemu-min 产品定义不含完整 selinux），上机前必须解决，否则 init 行为不可预期。

**B. 产物与设备适配（全部未做）**
1. 分区布局：system.img 3.0 GB 远超 violet 的 system 分区容量，需裁剪或改用只读 squashfs/稀疏镜像策略。
2. HDF 驱动配置：violet 的触摸（NT36xxx）、显示（DSI）、存储（eMMC）需 vendor 侧 HDF 描述。
3. init / fstab：需匹配 violet 实际的 `mmcblk0p*` 分区号。
4. 内核配套：OHOS 构建用的是 linux-5.10，项目自建内核是 linux-6.6，两条线独立，需决定最终用哪一套。

**C. 与显示线的关系**
本线产出的是用户态镜像，不含 DSI 面板点亮问题；显示线的 shenchao NT36672A 黑屏仍未闭环，两者互不阻塞。

## 【工程纪律】
1. 所有 WSL 操作先写 `.sh` 再 `wsl -d Ubuntu-22.04 bash /mnt/d/trae/hm/tools/<x>.sh` 执行；禁止内联 `wsl bash -c`。
2. 构建是长任务，用后台 job 观察，禁止 busy-poll。
3. 每次改动单变量、可回滚；改前备份原文件（`.before-<tag>`）。
4. 产物在 `out/qemu-arm-linux/`（board 名 `qemu-arm-linux`，arm64/arm32 共用目录，注意别误判架构）。
5. 失败日志看 `out/qemu-arm-linux/error.log` 与 `build.log`，`[OHOS ERROR]` 行末尾有 `Code/Reason/Solution`。
6. 每轮结束后把结论写入本文件与 `dump_ohos/`，不要把结论只留在对话里。
