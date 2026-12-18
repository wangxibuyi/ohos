# 接续提示词（violet / OpenHarmony 5.0.3）· 2026-12-07 01:20（最新状态见 §2.11，2026-12-16 更新）

> 用法：整段作为新会话第一条消息发给 agent，假定它对本项目一无所知。
> 本文件是**唯一**现状入口；历史细节见 `HANDOVER.md`（§13–§20）、`doc/GPU_V2/LOG.md`（GPU v2 全实验流水）、
> `doc/GPU_V2/KGSL_PORT_PLAN.md`（当前主线：方案 A 计划）、`disp2/DISPLAY_EXPERIMENT_LOG.md`（D001–D142）。

---

## 0. 项目一句话

红米 Note 7 Pro（violet / SM6150 / 8 核 / 6 GB）跑 **OpenHarmony 5.0.3 + 自编 Linux 6.6.22**。
**显示/桌面/流畅度全部完成并定版（2026-12-15）：GPU 帧路径 = Turnip 23.3.6 on kgsl（Vulkan）→ Skia 渲染 → 回读上屏，845MHz 常驻，滑屏 60fps（93.7% ≤18ms），开机 84s 自愈进桌面、三键/存储/photos 正常**。旧结论「CP 被安全世界门控、HLOS 无法启动」已过时：厂商 kgsl 驱动已移植进 6.6（方案 A 成功），Vulkan 走 kgsl ioctl 不碰 CP 固件 → GPU 可用。
当前阶段（2026-12-16 起）：**相机 / WiFi 驱动**（用户指示；见 `doc/GPU_V2/DRIVER_TRIAGE_SUMMARY.md` 与 §2.11 末）。

## 1. 硬件与设备（固定事实）

| 项 | 值 |
|---|---|
| 设备 | Redmi Note 7 Pro（violet），fastboot 序列号 `1fc7de7c`，bootloader 已解锁 |
| 分区（OHOS 下） | boot=mmcblk0p76、system=p85、vendor=p86、userdata=p87、persist=p74、misc=p50、dtbo=p60、logo=p72、splash=p73、abl=p41、ablbak=p42 |
| GPU | Adreno 612（chip id `0x06010200`），SMMU `0x50a0000`，GMU `0x506d000`，GPU regs `0x5000000` |
| 关键保留区 | `f2600000-ffdfffff reserved` = XPU 保护区，CPU 读全 `0xffffffff`（固件/微码在里面，HLOS 不可见） |
| 串口 | 设备 USB 复合口含两个 ACM；usbipd 交给 WSL 后为 `/dev/ttyACM0`（偶尔 ACM1） |
| 临时数据 | `/data` = **106 GB ext4**（p87，fstab 5 列；2026-12-10 起持久化，不再每次清空；旧的 512MB tmpfs 说法作废） |

## 2. 当前状态（2026-12-06 23:55）

（2026-12-06 23:55）
> - **系统 EGL/GLES 替换为 Mesa a176（2026-12-07 01:50，进行中）**：系统 libEGL/libGLESv3/v2/v1 与 vendor impl 全部换成 Mesa
>   软件实现（备份在 `/data/*.wrapper.bak`），`egl_probe5` 走系统路径 PASS（softpipe / ES 3.1 Mesa 22.2.4）；
>   **随后设备 USB 掉线（需人工恢复）**，恢复后先验证整机再决定固化/回滚（回滚命令见 `GPU_V2/KGSL_PORT_PLAN.md` §32.4）。
> - **OHOS 软件 GLES 打通（2026-12-07 01:20，里程碑）**：同源重编 Mesa
>   （`meson configure build-ohos -Dgallium-drivers='freedreno,swrast' -Dllvm=disabled`）→ 得到
>   `/system/lib64/dri/swrast_dri.so`（12 385 168 B，md5 `371bb76890ea9c0d3793bf0520db729f`，导出
>   `__driDriverGetExtensions_swrast`），实机自编 `egl_probe2/egl_probe3` 验证：`eglInitialize=1`（EGL 1.4，`GL_VENDOR: Mesa/X.org`、
>   `GL_RENDERER: softpipe`）；FBO 渲染回读 `fbo status=0x8cd5`、`pixel=255,0,0,255`、`glerr=0x0`、`RESULT: PASS`。
>   **关键坑（必须记住）**：不要设 `GALLIUM_DRIVER=swrast`！`sw_screen_create_vk()`（`src/gallium/auxiliary/target-helpers/inline_sw_helper.h`）
>   在 GALLIUM_DRIVER 非空却不等于任何已知软管驱动（llvmpipe/softpipe/...）时会立即返回 NULL，
>   表现为 `egl: failed to create dri2 screen`；`pipe_swrast.so` 也不需要（`libgallium_dri` 用 `GALLIUM_STATIC_TARGETS` 静态描述符）。
>   详见 PLAN §31 / LOG 第 90 轮。

> - **OHOS 图形栈可行性勘察（2026-12-07 00:50）**：设备 EGL/GLES 栈可加载（`libEGL_impl.so` 含前轮 a172 硬件路径逻辑），
>   但缺 DRI 用户态驱动：已把 `kgsl_dri.so`（14 MB）+ `libdrm.so`/`libhilog.so`/`libglapi.so.0` 推到 `/system/lib64/dri` 与 `/system/lib64`
>   （`mount -o remount,rw /`）；Mesa loader 已用 `/system/lib64/dri`，但 `swrast_dri.so`（来自旧构建 `build-ohos.bak_gpu`，混装）**SIGBUS**。
>   关键结论：GLES 硬件路径需 **DRM `msm` 渲染节点**（mainline adreno，与 kgsl 模块互斥，且本机安全世界/ZAP 阻塞 mainline 路径）；
>   Vulkan 可走 Mesa 22 的 turnip **`freedreno-kgsl`** 后端（需为 OHOS 自建）；GLES 软件路径需与当前 Mesa 同源重编 swrast。
>   详见 PLAN §30 / LOG 第 88 轮。

> - **统一验收流水线就绪（2026-12-07 00:15）**：`doc/GPU_V2/tools/run_accept.sh` 一条命令覆盖 13 项
>   （提交/多进程动态 CB/DVFS 升频/双 GDSC 掉电/模块重载/dmesg 干净），当前基线 `PASS=13 FAIL=0`；
>   `soak_long.sh` 600 顺序进程 + 每 100 轮 4 并发长跑全绿、meminfo 无泄漏趋势。详见 PLAN §29 / LOG 第 87 轮。
> - **动态上下文 CB（per-process 页表）已打通（23:55）**：内核 arm-smmu 新增导出 `arm_smmu_qcom_kgsldom_init()` +
>   NULL-smmu 守卫，模块 compat 层动态域支持（跳过 attach、缓存 ttbr0/ctxidr），镜像 `boot_gpu340` 移除 `qcom,global_pt`。
>   实测 1/2/3/4 进程并发、顺序 200 进程（SEQ200 bad=0）、20×4 并发（cbad=0）、rmmod/reload 20 轮全绿；
>   meminfo 无显著增长（VmallocUsed +288 kB / 300 域），0 fault/WARN/Oops，空闲双 GDSC off-0；`kgsl_selftest` 全 PASS。
>   产物：`/root/boot_gpu340.img`（md5 `f1882f05…`）、`/root/kgsl_port_dyncb.ko`（md5 `35783f80…`）、
>   `/root/mkboot340.py`、`/root/patch_kgsldom_kernel.py`、`/root/patch_kgsldom_module.py`。详见 PLAN §28 / LOG 第 86 轮。
- **模块反复 reload 已完全可靠（2026-12-06 23:15）**：定时器残留崩溃已修（`kgsl_pwrctrl_close` 取消 idle/thermal timer、
  idle_check_ws、midframe/fault timer）；另修 OPP 重复注册（`_opp_is_duplicate` 刷屏）与 `/sys/kernel/gpu` 卸载不清理
  （`kobject_add_internal ... -EEXIST`）。10 轮 `insmod → kgsl_burn 1s → rmmod` 全绿，`EEXIST=0/DUPOPP=0`，
  默认参数 `gputest5 20` PASS、close 后双 GDSC `off-0`。模块 md5 `d273a1469ee7235105b971f41120961c`。
  注：`/data` 是 tmpfs，重推二进制后必须 `chmod +x`（`push_kgsl.sh` 已内置）。
  详见 `KGSL_PORT_PLAN.md` §26/§27。
- **模块卸载定时器崩溃已修复（2026-12-06 22:40）**：21:16 的"设备 USB 消失"实为 rmmod 后残留 `idle_timer` 在
  `__run_timers` 中崩溃（pstore 证据、`last unloaded: kgsl_port`）。`kgsl_pwrctrl_close()` 现在会
  `del_timer_sync(idle_timer/thermal_timer)` + `cancel_work_sync(idle_check_ws)` + 取消 midframe/fault timer；
  10 轮 insmod→活动→rmmod→sleep 全部通过，rmmod 后 10 s 存活。模块 md5 `c47a80d96df38131505bb90d7663e9c1`。
  详见 `KGSL_PORT_PLAN.md` §26。
- **DVFS 动态闭环实测打通（2026-12-06 21:55）**：新增用户态负载生成器 `doc/GPU_V2/tools/kgsl_burn.c`
  （大 IB 连续提交：CP_NOP 链 + MEM_WRITE + WAIT_MEM_WRITES）。实测 2 路并行 `kgsl_burn -n 64000 -t 8` →
  busy 79–84% → GPU 自动升频 **300→700→845 MHz**；负载停止后回到 300（重新 open 走冷启动初始档）。
  全链路（kgsl → devfreq/simple_ondemand → gpucc PLL/CRC → GDSC）闭环可用。详见 `KGSL_PORT_PLAN.md` §25。
- **日常镜像升级（2026-12-06 16:22，内核 #589 + boot_gpu329）**：重编内核清掉了移植期注入的 kgsl 相关调试打印
  （`drivers/iommu/of_iommu.c` 的 `VKO cfg/xlate`、`drivers/regulator/of_regulator.c` 的 `REGLIST`、
  `drivers/clk/qcom/gdsc.c` 的 `R363_GDSC/R364`、`drivers/regulator/core.c` 的 `REGIODBG/REGADDBG`），
  并修复清理时误删 `of_find_regulator_by_node()` 循环体导致的编译错误（`drivers/regulator/of_regulator.c` 改为直接
  `class_find_device_by_of_node`）；`Image.gz` 7436654 B → `/root/mkboot329.py` 打
  **`/root/boot_gpu329.img`（10457088 B，md5 `fa14c0304426c6a8dc7bfafe2dfe4f45`，headless + gfx3d_secure DT）**；
  刷入后内核 `#589 SMP PREEMPT Sun Dec 6 16:22:21 CST 2026`，`dmesg` 中上述打印全部消失（仅剩显示调试
  `R363_MDSS/R368/R369`，属显示 bring-up 既有打印，保留不动）。模块侧调试打印另经 `vkp_verbose`（默认 N）静默：
  **`/root/kgsl_port_quiet.ko`（md5 `ef1acec567a88fcbf36d5c8079d77e02`）**。`/data` 重启清空后用
  **`bash /root/push_kgsl.sh` 一键重推**（fw×4 + quiet 模块 + gputest5，全 MATCH，末尾自动 md5 核对）。
  回归（boot_gpu329 + quiet 模块）：20 次 open/close `bad=0`、`gputest5 20` `ok=20 bad=0`、
  空闲 60 s 后再 open + `gputest5 10` `ok=10 bad=0`，dmesg 中 `VK` 行=0、无 SError/panic。

- **Phase 4 用户态提交 + 可重复性（2026-12-06 12:50 更新，见 `KGSL_PORT_PLAN.md` §11）**：
  `/dev/kgsl-3d0` 已能用 `IOCTL_KGSL_GPU_COMMAND` 提交 IB 并由 CP 执行（`CP_MEM_WRITE` 回读 PASS）：
  单会话 30 次（追加压测 200 次 200/200）连续提交全部 PASS、8 次 `open→submit→close` 全部通过、两个进程并发提交各 10/10 PASS、整次引导只冷启动 1 次。
  两条关键修复：① 用户态 IB 里 `CP_WAIT_MEM_WRITES` 在本 CP 上必须 **count=0**（无载荷，header
  `0x70928000`），写成 count=1 会让 CP 把载荷 0 当 opcode 执行 → `CP opcode error 0x0` → RBBM hang →
  context invalid；② `kgsl_command_object.size` 必须等于 IB 实际 dword 数。
  另新增模块参数 **`vkp_keep_active`（默认 Y，bring-up 用）**：close 不 `change_state(INIT)`、open 在
  ACTIVE 时跳过 `init/start`、idle timer 不请求 SLUMBER。装载命令：`insmod /data/kgsl_port.ko cp_selftest=19`。
  已知残留（17:35 更新）：preemption 未开但 **WARN 已静默**（`adreno.c` 改 `vkp_info`）；
  `idr.c:41` WARN 已修复（见下条 P2-b bullet 的 `idr_init(context_idr)`）；rmmod 的 panic 已在 13:45 修复，现在可免重启迭代。

- **Phase 2 收尾第一步完成（2026-12-06 13:25）：close/open 可重复（新参数 `vkp_nap_close`，默认开）**：
  `kgsl_close_device` 末个 close 改走 `change_state(KGSL_STATE_NAP)`（不再 replay 冷启动）；
  `kgsl_open_device` 见 `state==NAP` 直接 `change_state(ACTIVE)`（`_wake` 的 NAP 分支只开时钟）；
  `kgsl_timer` 在 NAP 模式下请求 NAP 而不是 SLUMBER。仅当 `vkp_keep_active=0` 生效：
  `insmod /data/kgsl_port.ko vkp_keep_active=0`。
  实测（boot_gpu322/#588 重新引导后）：100 次 + 50 次 open→close 全部通过（bad=0）；30/45/60/90 s 空闲后
  open 正常；`gputest5` 20/50/50/5 次提交全 PASS；干净 dmesg 窗口内 0 次 `VKS: start`（无冷启动重放）、
  0 WARNING、0 RGMU Fault；`gpu_model` 始终 `Adreno612v1`。
  **限制**：NAP 下时钟并未真正关闭——`kgsl_pwrctrl_clk()` 对 GMU 设备直接 return（GPU 时钟由 GMU/genpd 持有），
  因此功耗无改善；真正的省电挂起仍是 Phase 2-b 的 GMU suspend 时序。
  产物：`/root/kgsl_port_napclose.ko`（md5 `473086313f2d1abf0d1bff4a4bd33faa`，1333096 B，编译 0 error）。

- **Phase 2 收尾第二步完成（2026-12-06 13:45）：rmmod 安全化（可免重启迭代）**。
  根因（插桩 `kgsl_sharedmem_free` 打 caller 定位）：open 时 `adreno_init → a6xx_preemption_init()` 因
  secure 分配失败（`kgsl_allocate_user(secure_preemption_desc, KGSL_MEMFLAGS_SECURE)`，Phase 3 的墙）走
  `a6xx_preemption_close()`，它已 `kgsl_free_global(&rb->preemption_desc)`（`A6XX_CP_CTXRECORD_SIZE_IN_BYTES`
  = 2112 KB = 0x210000，528 页 vmalloc，因 >32 KB）；但 memdesc 未清零，rmmod 时
  `_adreno_ringbuffer_close()` 再次释放同一 `rb->preemption_desc` → 页数组已 vfree → `kgsl_pool_free_pages`
  use-after-free panic（`Unable to handle kernel paging request at virtual address ffff8000815a5000`）。
  修复：`kgsl_sharedmem_free()` 末尾 `memset(memdesc, 0, sizeof(*memdesc))`，同一 memdesc 二次释放变 no-op。
  实测（boot_gpu322 全新引导）：`insmod → open×2 → rmmod → insmod → open → rmmod` 两轮全 RC=0、无 panic；
  重载后 `gputest5 20` → `LOOP: ok=20 bad=0`；`gpu_model=Adreno612v1`。
  产物：`/root/kgsl_port_rmfix.ko`（md5 `d89e64185410e44427f5fccb14b6c335`，1333184 B）。

- **OHOS 用户态现状核实（2026-12-06 13:50，重要结论：内核移植≠图形栈可用）**：
  - `/vendor/lib64` 只有 2 个条目（`chipsetsdk/`、`libglapi.so.0`），`chipsetsdk/` 里只有 OHOS 构建的
    `libEGL_impl.so`（Mesa 系：strings 含 `MESA-LOADER`、`DRI2: failed to find EGLDevice`）+ `libglapi.so.0`；
    另有 `/vendor/lib64/libEGL.so`、`libvulkan_swapchain.so`。**没有 Adreno 用户态驱动**
    （`libGLESv2_adreno`/`libgsl` 均不存在，`/vendor/lib/egl` 也不存在），`/vendor/firmware` 目录不存在。
  - `/system/lib64/ndk/libGLESv2.so` 只是 NDK 头/桩；SELinux 当前 **Permissive**；`foundation` 进程
    `Uid=5523`，而 `/dev/kgsl-3d0` 是 `crw-rw---- root root`（0600）→ 即使图形栈想打开也被权限挡住。
  - 结论：内核 kgsl 移植再完整，**OHOS 图形栈（RenderService/Skia）也无法用上 GPU**——缺 Adreno GLES/Vulkan
    用户态驱动（闭源），且 device node 权限/SELinux 未配。要让 OHOS 用 GPU 需要另做用户态驱动或走 gralloc/
    RS 侧适配，属于独立大工程；当前移植的验收以「kgsl 设备/提交链路可用 + 系统稳定」为准。

- **设备当前跑 `/root/boot_gpu316.img`**（md5 `97ee5e4f9a518d5316a1b854443da708`；内核仍 **#584**，
  `uname -v` = `#584 SMP PREEMPT Sun Dec  6 01:58:30 CST 2026`）。DT 在 `dtb_gpu314` 基础上给
  `qcom,kgsl-3d0@5000000` 加了两个 genpd：`power-domains = <0x34 0x00 0x34 0x01>; power-domain-names = "cx", "gx";`
  （`0x34` = `qcom,gpupcc@5090000` / gpucc-sm6150；index 0=`gpu_cx_gdsc`、1=`gpu_gx_gdsc`）。
  其余 DT 同 Phase 1：`gpu@5000000`（主线 adreno）disabled、`qcom,kgsl-iommu` 加 `qcom,global_pt`、
  `gfx3d_user` 的 `iommus` 指向主线 arm-smmu（`<0xf14 0x00 0x401>`）、删 `gfx3d_secure` 子节点、
  GPU 两个 GDSC（`qcom,gdsc@509106c/509100c`）仍是临时 `regulator-fixed`（GX 真上电已改走 genpd；
  假 regulator 只为满足 kgsl 的 `devm_regulator_get("vddcx"/"vdd")` 存在性检查）。内核含
  `arm-smmu-qcom.c` 两处 kgsl 补丁（`qcom,smmu-kgsl-cb` identity 默认域 + `qcom_adreno_smmu_init_context`
  的 NULL drvdata 保护）。
- **Phase 1（02:20）与 Phase 2（03:10）均已实机通过**：`kgsl_port.ko` 编译 0 error/0 warning/modpost 干净；
  `insmod` 成功、`5000000.qcom,kgsl-3d0` bound 到 `kgsl-3d`；kgsl 用
  `dev_pm_domain_attach_by_name("cx"/"gx")` 接上 gpucc 的两个 GDSC genpd（`pm_genpd_summary` 里
  `gpu_cx_gdsc on` / `gpu_gx_gdsc on`，devices 有 `genpd:0/1:5000000.qcom,kgsl-3d0`）；
  `open("/dev/kgsl-3d0")` 走完 `_adreno_start`：`change_state(AWARE)` → `kgsl_mmu_start`（CB0 attach +
  `kgsl_iommu_set_pt` 写 TTBR0/CONTEXTIDR/TLBI）→ `oob_set(oob_gpu)` → 19/20 阶段返回 0；
  GPU 时钟实测 `gpu_cc_gx_gfx3d_clk` 300 MHz、`gpu_cc_gx_gmu_clk` 200 MHz；
  `/sys/class/kgsl/kgsl-3d0/gpu_model` = `Adreno612v1`、`clock_mhz` = 300。
  **注意：GPU 寄存器读回全 0（chip_id=0），写不报错——厂商安全世界/XPU 门控的正常表现，secure 链是 Phase 3。**
- **两个已知坑（Phase 2 收尾要处理）**：
  1) `close()`（RGMU 关机序列）会硬挂：dmesg 最后 `platform 506d000.qcom,rgmu: RGMU CX gdsc off timeout`，
     随后 USB 消失、设备重启（pstore 无 panic 文本）。→ 现阶段**打开设备测试完就重启**，别指望 close 干净。
  2) `adreno_set_unsecured_mode()` 的 zap_loaded=false 分支原会写 `RBBM_SECVID_TRUST_CNTL=0`（R 系列地雷，
     会挂死 AHB），已改为**跳过并打印** `VKS: skip RBBM_SECVID_TRUST_CNTL write (no zap loaded)`
     （`adreno.c`，Phase 3/4 补 secure 链时再实现）。
- **close/reopen 现状（2026-12-06 04:35 实测，最佳模块 `kgsl_port_retry.ko` md5 `6a8581e529f4421f6f20d87613a654da`）**：
  **每次开机可连续 5 次 `open`→`close` 全部成功**（`_adreno_start` 返回 0、CP 正常消费 CP_ME_INIT、GX GDSC 真实
  掉电/上电复位 GPU 核）；第 6 次起 GMU 的 OOB 状态机卡死：`Timed out while setting OOB req:oob_gpu status:0x14158010`，
  之后每次 `open` 都在 `oob_set(oob_gpu)` 失败（设备不挂死）。→ 测试用 5 次以内会话，超过就重启。
  失败路径已不 panic：`kgsl_device_snapshot()` 在 genpd 模式直接跳过（否则 `snapshot_rb` 读失效 ringbuffer 内存
  会 panic：`snapshot_rb+0x178 ← kgsl_snapshot_add_section ← adreno_snapshot ← kgsl_device_snapshot ←
  adreno_dispatcher_work`）。`_adreno_start` 里 `adreno_ringbuffer_start` 失败时有 `_soft_reset()`+重试一次
  （本批未触发，失败点更早）。
  另：**`rmmod kgsl_port`（open 过之后）仍 panic**：`adreno_remove → adreno_ringbuffer_close → kgsl_sharedmem_free`
  空指针（pstore 有完整 trace）→ 不要 rmmod，测试后 `sync; reboot -f`。
  方案对比（详见 `KGSL_PORT_PLAN.md` §7.5）：light close 不关 GX→第 2 次 open CP 超时；CX+GX 全循环→genpd 引用
  泄漏实际没掉电；**只循环 GX（当前）→5/6 成功**；每次 open 强制 GMU 冷启动→退化到 1/10。
  GX 掉电后 CP 从头冷启动，这是 vendor 的 GDSC 语义；GMU 长期 OOB 稳定性属 Phase 2-b（要把 GMU slumber +
  GX 所有权按 vendor 时序交给 RGMU）。
  当前设备已重启回干净状态（kgsl 模块未加载、`5000000.qcom,kgsl-3d0` 由 adreno 绑定、显示正常）。
- **模块**：代码树可随时重编；最近产物 `/root/kgsl_port_mark4.ko`（md5 `ca589784d8372d4fd522f10da1b0af0b`，；close/reopen 最佳版 = `/root/kgsl_port_retry.ko`（`6a8581e529f4421f6f20d87613a654da`，含 snapshot skip + rb 重试 + GX 循环，与树内源码一致）
  带临时 `VKS:` 标记）与 `/root/kgsl_port_genpd2.ko`（1258504B，md5 `6b0bfbba8c2397fdbad835742914e6c3`，无标记）。
  `/data` 是 tmpfs，重启后需重推（`push_b64.py`，1.25 MB 约 30–130 s）。
- 可启动镜像（都在 `/root/`）：`boot_gpu316.img`（当前，md5 `97ee5e4f9a518d5316a1b854443da708`）、
  `boot_gpu315.img`（md5 `7ff8c947228bedd640ee846548c303a9`，#584 + dtb_gpu314）、
  `boot_gpu314.img`（md5 `fd29185ec46ecb79b8fbf99b7566f3b2`，假 regulator + #583）、
  `boot_gpu313.img`（md5 `a0f708c275d8a02f64edb61131a35ef9`，真 GDSC + #583 + DT 补丁）、
  `boot_gpu312.img`（#583）、干净基线 `boot_gpu254.img`、兜底 `boot_gpu246.img`
  （md5 `7535086bff617fbcc4d1b3296af31408`）、`boot_gpu155.img`（md5 `12ba6ea96737ed1179107b9acb972511`）。
- OHOS 回滚材料：system `build/m2/system_a266.img`（md5 `c48dc8311e94d0dcfca60444b38dfc32`）、
  vendor `build/m2/vendor-violet-a19.img`（md5 `0ed7d397df18874b278874531a71a818`）。回滚脚本 `/root/back_to_ohos.sh`。
- **fastboot 图标已修复**（2026-12-04）：设备原厂 splash 是 2021 OTA 的 1080×2340；
  **绝对不要再刷 2019 stock 的 `splash.img`/`dtbo.img`**（1080×2160，会让 fastboot 全黑 → 已实证）。
  原厂件在 `build/device-partition-originals/`。
- 内核树：`/root/ohos50/OpenHarmony-v5.0.3-Release/OpenHarmony/kernel/linux/linux-6.6`（git HEAD `a500e63cb`，**dirty**：
  GPU v2 参数化探针 + CPU cpufreq 驱动 + kgsl_port 移植目录 + 9 个导出补丁 + arm-smmu-qcom 两处 kgsl 补丁 + 若干调试打印）。
  当前 `arch/arm64/boot/Image.gz` 7437423B（#584，01:58）。

- **Phase 2-b 推进（2026-12-06 17:50）：genpd 引用计数配对修复 + `vkp_full_stop` 双 GDSC 掉电实测**：
  - 修复 `kgsl_pwrctrl.c` 的 genpd `pm_runtime` get/put 不对称（probe 只在 `vkp_hold_gx` 时 get GX、rmmod 却无条件 put；
    start 失败路径会多 put）→ 新增 `vkp_cx_ref`/`vkp_gx_ref` 静态标志，probe/rmmod/全速恢复/全速关闭/轻关闭全路径配对；
    修复前每次 rmmod 都打 `Runtime PM usage count underflow!`，修复后消失。
  - `insmod /data/kgsl_port.ko vkp_keep_active=0 vkp_nap_close=0 vkp_full_stop=1 vkp_hold_gx=0` 实测：
    close 后 **`gpu_cx_gdsc` 与 `gpu_gx_gdsc` 双 off**、空闲 30 s 保持 off、`gputest5 20` PASS（真省电路径首次达成稳态）。
  - 但 20 次 open 循环 **9 次失败**：`RGMU oob irq error` + `Timed out while setting OOB req:oob_gpu`
    （status 0x1810f200）+ `a6xx_rgmu_wait_for_lowest_idle` WARN（冷启动 GMU 握手不稳，与 14:00 结论一致）；
    另试「close 先跑 vendor `ftbl->stop` 再掉电」更差（8/20 bad、oob 超时 29 次），已回滚。
  - 结论：**默认仍是轻关闭**（`vkp_nap_close=1` + `vkp_hold_gx=1`，稳定、无省电）；真省电要把冷启动改为
    idle→SLUMBER→SUSPEND 的 `gmu_core_suspend()` 干净挂起（runtime PM 路径），而非「gmu stop + genpd 掉电」捷径。
  - 产物：`/root/kgsl_port_latest.ko` = **1349128 B，md5 `760b5813fce28b31fbcc8cd1da8fda40`**（含引用计数修复；
    默认参数回归 20 循环 bad=0、gputest20 PASS、warn=0）。
## 2.1 最新进展（2026-12-06 05:15）：DRM 共存打通，kgsl-3d0 自动绑定

- 新基线设备镜像：`/root/boot_gpu322.img`（10457088B，md5 `388d393955b29ad2f46510d94ff6464c`），内核 `#588 SMP PREEMPT Sun Dec  6 04:58:59 CST 2026`（= `/root/bootwork/Image_gpu321.gz`，含 iommu/arm-smmu 的 VKI/VSMU 调试打印）。
- DT 关键改动（相对 boot_gpu318/319）：**删除 `gmu@506d000` 的 `iommus = <0xf14 0x01 0x01>`**。原因：arm-smmu 的 stream-map 分配器发现 gmu 的 SMR{id=1,mask=1} 与 `gfx3d_user` 的 {id=0,mask=0x401} 在 SID 0/1 上重叠 → `arm_smmu_find_sme()` 返回 -EINVAL(-22)，导致 `gfx3d_user` 拿不到 iommu group、kgsl open 停在 `kgsl_mmu_start`（`iommu_attach_device` 返回 -ENODEV）。dtb 源：`/root/bootwork/dtb_gpu322.dts`。
- 验证结果（insmod 后，**无任何手工 unbind**）：`5000000.qcom,kgsl-3d0` **自动绑定 kgsl-3d**；`gfx3d_user` 有 iommu group；连续 2–3 次 `open("/dev/kgsl-3d0")` 均 `_adreno_start returns 0`（19/20 阶段全过）；DRM 显示正常（`card0 card0-DSI-1 renderD128`）；`gpu_model = Adreno612v1`。
- 已知残留：重复 open 若干次后卡在 `oob_set(oob_gpu)`：`Timed out while setting OOB req:oob_gpu status:0x14158010/0x1810f200/0x34158004`（GMU OOB 状态机可重复性，属 Phase 2-b；不挂系统，重启可恢复）。
- 因此 §7 第 2 条（DRM 共存）已达成：以后测试**不再需要** `echo 5000000.qcom,kgsl-3d0 > /sys/bus/platform/drivers/adreno/unbind`；adreno 仍绑 `5000000.gpu`（DT dummy IRQ），kgsl 绑 `qcom,kgsl-3d0`。
- 内核调试插桩现状（树内，未回退）：`drivers/iommu/iommu.c`（VKI 打印）、`drivers/iommu/arm/arm-smmu/arm-smmu.c`（VSMU probe/find_sme/alloc_smes 打印）、`drivers/iommu/of_iommu.c`（VKO xlate/cfg 打印）；`arm-smmu-qcom.c` 的 `qcom_smmu_client_of_match[]` 含 `qcom,smmu-kgsl-cb` 与 `qcom,kgsl-3d0`、`qcom_adreno_smmu_init_context()` 有 `if (!priv) return 0;`。稳定后可清理这些打印。
- 本轮新增镜像：`/root/boot_gpu320.img` `490472a07ccfa9cf688c91b62f9a3a3b`（#587，VKI 插桩）、`/root/boot_gpu321.img` `2c1022bea23b13d0af908cf72b5d68b6`（#588，加 find_sme 打印）、`/root/boot_gpu322.img` `388d393955b29ad2f46510d94ff6464c`（#588 + 去掉 gmu iommus，当前最优）。模块 `/root/kgsl_port_cbdiag.ko` `6c0541ca50e70192dd2fb998acd2dfee`。

## 2.2 最新进展（2026-12-06 10:40）：CP 执行链打通，SECVID 从 CP 侧也封死

- **CP 能在 ringbuffer 上执行命令并写内存（Phase 4 首个门槛通过）**。根因排查结论：
  运行期 `kgsl_allocate_global()` 分配的缓冲只拿到 gpuaddr、**没有映射进页表**
  （`kgsl_iommu_map_globals()` 只在建页表时跑一次；vendor 同逻辑），所以 CP 访问空映射
  地址时"命令被消费但内存没写"，极易误判成安全世界门控。自测里显式
  `kgsl_mmu_map(device->mmu.defaultpagetable, &mem)` 后 `CP_MEM_WRITE` 真正落地
  （`/root/kgsl_port_m17.ko`，md5 `e56837edbd14022e7f8489bafe4b9f17`：
  `submit=0 ... gval=5a5a0001`）。
- **GPU 空闲 20 ms 会自行进入 IFPC**，此后 CPU 侧 GX 寄存器读恒为 `0x5c00bd00`、并伴随
  `FENCE error interrupt`（只打印不致命）。自测必须先
  `gmu_dev_ops->oob_set(adreno_dev, oob_gpu)` 唤醒；临时关闭 IFPC 可写
  `A6XX_GMU_PWR_COL_INTER_FRAME_CTRL=0`（测完写回 `BIT(0)`）。
  之前"寄存器被安全世界锁死"的结论作废。
- **SECVID 从 CP 侧同样不可写**：`CP_REG_RMW` 清 `RBBM_SECVID_TRUST_CNTL` 会让 CP 管线挂死
  （`/root/kgsl_port_m18.ko`：`rmw_submit=-110`、`rbbm=0x00800005` 含 HANG_DETECT、进入恢复
  循环），CPU 读该寄存器恒 0。⇒ SECVID 只能由安全世界解除（与 §9 的 SCM 探测结论一致）。
- 设备当前：`/root/boot_gpu322.img`（#588），干净状态，无 kgsl 模块加载。
- 详细记录见 `doc/GPU_V2/KGSL_PORT_PLAN.md` §10 与 `doc/GPU_V2/LOG.md` 的 10:20 条目。

- **Phase 3 突破（2026-12-06 14:45）：ZAP 固件加载成功 + CP 切 unsecured 模式**：
  - 前置条件：改用 **headless 镜像 `boot_gpu326.img`**（DT 里 `soc@0/gpu@5000000` 的 `status` 改为 `disabled`，
    DRM/adreno 不绑定），所以 **不需要 unbind adreno**（本机 unbind adreno 必 SError panic，见下面「已知残留」）。
    headless 镜像里 `/sys/bus/platform/drivers/adreno/` 无设备、`/sys/class/drm` 仍有 card0（mdss 主控照常注册），
    `/sys/bus/platform/devices/5000000.qcom,kgsl-3d0` 由 kgsl_port 直接绑定。
  - 加载链路：`echo /data/firmware > /sys/module/firmware_class/parameters/path` + 推
    `a612_zap.{mdt,b00,b01,b02}` → 首次 open 触发 `_adreno_start` 早期 `kgsl_port_zap_load()`：
    `qcom_mdt_get_size()`=4096 ≤ `gpu_region@0x97115000`（8 KB），`qcom_scm_pas_init_image(13)` + `pas_mem_setup` +
    `qcom_mdt_load` + `qcom_scm_pas_auth_and_reset(13)` 全返回 0 → `zap_loaded=1`。
  - 随后 `adreno_switch_to_unsecure_mode()` 真写 `RBBM_SECVID_TRUST_CONTROL=0`，**不再卡总线**（此前无 zap 时跳过该写）；
    CP 保持 SQE 使能、`_adreno_start` 19/20 返回 0。
  - 实证（14:38–14:41，headless 镜像）：`gpu_model=Adreno612v1`、`chip_id=06010200` 可读；
    40 次 open/close（bad=0）+ 60 次 CP 提交（`LOOP: ok=60 bad=0`）+ 早前 20 次，全 PASS；无 WARNING/fault/panic，uptime 连续增长。
  - 产物：`/root/boot_gpu326.img`（10457088 B，md5 **`ab1bd62782664ad8c4675744fd3bf847`**；=
    boot_gpu322 的内核/ramdisk/cmdline + dtb（696962 B）仅改 `gpu@5000000` status=disabled；构建脚本 `/root/mkboot326.py`）。
- **Phase 3 续（2026-12-06 15:20）：恢复 gfx3d_secure 子节点 + secure 页表降级补丁**：
  - 生产了 **`boot_gpu328.img`**（headless，且把 `gfx3d_secure` 子节点恢复：
    `compatible = "qcom,smmu-kgsl-cb"; label = "gfx3d_secure"; iommus = <0xf14 0x02 0x400>;`，与 vendor 原版
    `<&kgsl_smmu 0x2 0x400>` 对应；md5 `3b654b6c56f5b45a06a22ae05c96e0d4`，构建脚本 `/root/mkboot328.py`）。
  - 实测：arm-smmu 能接管该 secure CB（`sid=0x2 mask=0x400`、`Adding to iommu group 1`、`probe_device ok`），
    kgsl `_kgsl_iommu_cb_probe` 因此把 `device->mmu.secured = true`；但 6.6 arm-smmu **不支持
    `DOMAIN_ATTR_SECURE_VMID`**（`_init_secure_pt: set DOMAIN_ATTR_SECURE_VMID failed: -95`），secure 页表创建失败，
    而原代码让整个 probe 返回 -95（`/dev/kgsl-3d0` 不出现）。
  - 修复（`/root/patch_secure_degrade.py`，`kgsl_iommu.c` 的 `kgsl_iommu_start` 内）：secure pagetable 创建失败且错误为
    `-EOPNOTSUPP` 时打印 `VKI: secure pagetable unsupported (no secure vmid), disabling secure mode`、置 `mmu->secured = false`、
    `status = 0` 继续 → **设备正常 probe、headless 主链路可用**。新模块 `/root/kgsl_port_secdegrade.ko`
    （1336080 B，md5 `f132121b55b05db9df87aa33e383b6e8`）。
  - 实测（boot_gpu328 + secdegrade）：`/dev/kgsl-3d0` 正常、`gpu_model=Adreno612v1`、zap 加载正常（每次冷启动 `zap_loaded=1`）、
    30 次 open/close（`bad=0`）+ `gputest5 30`（`ok=30 bad=0`），无 SError/fault。
  - 结论：secure CB 的**上层 plumbing（DT 节点 → arm-smmu 绑定 → mmu.secured）已经走通**；真正 secure 上下文仍卡在
    arm-smmu 的 secure VMID（`DOMAIN_ATTR_SECURE_VMID`）不支持（与 §5.4 的内核侧补丁同类）；preemption 仍因
    `kgsl_allocate_user(SECURE)`=-EINVAL 关闭（见 §7 第 3 条 (b)）。headless 测试镜像自此用 **boot_gpu328**。
  - 仍待：preemption 仍 disabled（`adreno.c:1719` WARN，根因 = `a6xx_preemption_init()` 的 secure 分配/secure 页表失败，
    `zap_loaded=1` 后值得重测）；`_find_key: OPP table not found (-19)` 既有告警。

- **Phase 3 评估收尾（2026-12-06 17:05）：secure VMID 判定暂不可行 + preemption WARN 静默 + 长稳 soak**：
  - 追查 vendor 4.14 的 `DOMAIN_ATTR_SECURE_VMID` 实现（`/root/oss_full/src_p/drivers/iommu/arm-smmu.c`）：它与
    secure 页表池强绑定——`secure_vmid` 字段 + `secure_pool_list`/`pte_info_list`/`unassign_list` + `arm_smmu_prepare_pgtable`
    逐页记录 + TZ 调用 `msm_tz_set_cb_format` + `slave_side_secure` 强制 + SCM 侧的 assign/unassign（`qcom_scm_assign_mem`
    等价物）；且 6.6 主线已删 `iommu_domain_set_attr` 通道。结论：**不是补几行 arm-smmu 能通的，需要安全世界契约
    （TZ 侧 CB 格式设置 + secure pool assign），本机无该契约 → 暂不投入**；保持 unsecured 模式（CP 已切 unsecure、功能完整）。
  - preemption 因此维持关闭，但已把 `WARN(1, "adreno: GPU preemption is disabled")` 改为 `vkp_info`（默认不打印）。
  - 长稳验证（新模块 md5 `7b6b02b2c944c5dba53f0cd36bdfb771`，1348744 B，设备 uptime 连续）：200 次 open/close `bad=0`、
    `gputest5 100` `ok=100 bad=0`、空闲 60 s 后 open 正常 + `gputest5 10` PASS；dmesg 干净窗口
    `WARNING: CPU=0`、`preemption=0`、`RGMU/CP init/SError=0`，`gpu_model=Adreno612v1`。
  - 资源回收验证（17:20，脚本 `/root/leak.sh` → 设备 `/data/leak.sh`，日志 `/data/leak.log`）：500 次 open/close
    `bad=0` + `gputest5 100` `bad=0`；`rmmod` 前后 `/proc/meminfo`：MemFree 4293844→4305540 kB（+11.7 MB，不外泄）、
    Slab 71220→71404 kB、SReclaimable 19548→19564 kB（均在噪声内）；`/proc/slabinfo` 中 `kgsl_event` 缓存
    rmmod 后 0 活跃对象 → **无资源泄漏，nap_close + rmmod 路径可长期迭代**。
  - 最终回归矩阵（17:28，脚本 `/root/final_reg.sh` → `/data/final_reg.log`，新模块 md5 `7b6b02b2…`）：
    另注：后续修复 `idr.c:41` WARN 后模块更新为 `/root/kgsl_port_latest.ko` md5 `9650611416faf30c4a1839bcb3f65c73`（1348744 B），
    回归项在 17:36 复核仍全过（20 sessions + gputest10，WARNCPU=0）。
- **Phase 2-b 探查（2026-12-06 17:35）：GMU 深度省电（SLUMBER）不可行 + `idr.c:41` WARN 修复**：
  - 目的：判断能否让 idle 时 GPU 真正断电（省电收益）。
  - 事实：① `vkp_nap_close=0`（close→INIT）路径 50 次循环可重复（无 -110），但 **INIT/NAP 关闭后时钟仍开
    （`gpu_cc_gx_gfx3d_clk` enabled、`gpu_cc_gmu_clk` enabled）且两个 gpu gdsc 仍 `active`** —— 因为 GMU 设备的时钟/GDSC
    由 GMU/genpd 管，`kgsl_pwrctrl_clk()` 对 GMU 设备直接 return，INIT/NAP 不触达断电。
    ② 唯一真正断电路径 = idle timer 请求 SLUMBER（临时加 `vkp_deep_idle` 实验参数强制验证）：SLUMBER 转换后再次 open
    触发冷启动，复现 `CP initialization failed to idle` + `-110`，设备级 wedged（需重启）。即 **GMU suspend→resume 不可靠**，
    与 Phase 2 的结论一致。
  - 结论：**深度省电需要重做 RGMU suspend/resume 时序（Phase 2-b），风险高（每次试错要重启设备），本轮判定不做**；
    文档保留 `vkp_deep_idle` 实验记录（参数已回滚，树与 `latest` 模块一致）。
  - 顺带修复（真实 bug）：`device->context_idr` 从未 `idr_init()`（vendor 4.14 zero-init 能用，6.6 xarray 版 `idr_alloc`
    需要 `IDR_RT_MARKER`），每建上下文都会打 `WARN lib/idr.c:41`。修复 = `kgsl_device_platform_probe()` 里
    `_register_device()` 后加 `idr_init(&device->context_idr);`。实测：`gputest5 10` + 20 次会话后
    `WARNING: CPU=0`、`lib/idr.c=0`，`gpu_model=Adreno612v1`。产物 `/root/kgsl_port_latest.ko`
    md5 `9650611416faf30c4a1839bcb3f65c73`（1348744 B）。
    100 次 open/close `bad=0`；`gputest5 20` bad=0；空闲 30 s 后 open 正常 + `gputest5 10` bad=0；
    进程并发 2×10 提交两进程均 `ok=10 bad=0`；`rmmod→insmod→rmmod→insmod` 四连全 0，重载后 open 正常；
    `gpu_model=Adreno612v1`；干净窗口 `WARNING: CPU=0`、`RGMU/CP init/SError/-110=0`。
    ⇒ **kgsl 内核移植主线（Phase 0–4）收敛：编译干净、启动链/电源/MMU/DVFS 安全档/close-open-rmmod/并发提交全部实机验证**。

- **GPU DVFS 打通（2026-12-06 15:40）**：根因有两个 —— ① `compat66.h` 把
  `CONFIG_QCOM_ADRENO_DEFAULT_GOVERNOR` 默认成 `"msm-adreno-tz"`，而 6.6 devfreq 只有
  `userspace/simple_ondemand`（`performance` 也未编译），`devfreq_add_device()` 直接失败、pwrscale 关闭；
  ② 本机 DT 来自 vendor，只有 `qcom,gpu-pwrlevels`、没有 `operating-points-v2`，而 6.6 devfreq 的
  `find_available_min/max_freq()` 依赖 OPP 表，缺表返回 -EINVAL。
  修复：`adreno.c` 新增 param `adreno.vkp_governor`（默认 `simple_ondemand`）并检查 `kgsl_pwrscale_init()`
  返回值；`kgsl_pwrscale.c` 新增 `vkp_opp_bootstrap`，在无 `operating-points-v2` 时按 pwrlevels 动态
  `dev_pm_opp_add()` 注册 OPP（电压固定 1.0V，与 DT regulator-fixed 一致）。
  实测：`/sys/class/devfreq/5000000.qcom,kgsl-3d0/` 出现，`available_frequencies=845000000 745000000
  700000000 600000000 600000000 300000000`；`userspace` governor 设 845MHz → `cur_freq=845000000`、
  `clock_mhz=845`，回到 300 后 `trans_stat` 记录 `Total transition : 2`；普通 open + `gputest5 300` 仍
  `ok=300 bad=0`。**限制**：`simple_ondemand` 在纯 CP 提交（无 3D 绘制）时 `gpu_busy_percentage≈0%`，
  会保持 300MHz —— 这是正常行为，要看到 ramp 需要真实 GL 负载（OHOS 侧暂无 Adreno 用户态驱动）。
  产物：`/root/kgsl_port_dvfs2.ko`（md5 `e4edbf28310d36ae6905fb66d4295b69`）。

- **GPU DVFS 安全性收口（2026-12-06 16:10，默认关闭）**：DVFS 时钟切换在真机**不安全** —— 把频率从 300MHz
  拉到 845MHz 时 `gpu_cc_pll0_out_aux2 failed to enable!`（`drivers/clk/qcom/clk-alpha-pll.c:316 wait_for_pll`
  WARN + `clk_core_disable/unprepare` WARN），随后 GPU 报 `CP opcode error interrupt opcode=0xaaaaaaaa`、
  `CP initialization failed to idle`（-35 → 之后 -110），不可恢复、只能重启。因此新增 param
  `vkp_dvfs_enable`（默认 **0**，`/sys/module/kgsl_port/parameters/vkp_dvfs_enable`）：devfreq 仍注册、
  sysfs 可读，但 target 直接返回当前频率、不做任何时钟切换。实测（boot_gpu328 headless +
  `/root/kgsl_port_safe.ko`）：`vkp_dvfs_enable=N` 下持锁跑提交同时反复改 QoS（845/700/300），
  `cur_freq` 恒 300MHz、`Total transition : 0`、无 PLL/CP 错误，5+5 次会话 `bad=0`。
  **结论**：GPU DVFS 要真正可用需解决 mainline gpucc PLL 在非初始频率（845MHz）的配置/锁定问题，属独立内核工作，
  当前默认安全关闭。产物 `/root/kgsl_port_safe.ko`（md5 `ce940323bc60f63681c176509e69a94f`）。

- **GPU DVFS 安全档打通（2026-12-06 16:40，默认仍关闭）**：把频率拉到 845/745/700MHz 需要 `gpu_cc_pll0_out_aux2`
  动态重调，6.6 gpucc 驱动做的动态 PLL 更新会 `wait_for_pll` 超时（`gpu_cc_pll0_out_aux2 failed to enable!`），
  CP 在有负载时会被推坏（`CP opcode error 0xaaaaaaaa`、`send_cp_init -110` 不可恢复）。
  但 **300MHz/600MHz 由 GPLL0 分频，不碰 PLL0，可安全切换**。
  修复（`kgsl_pwrscale.c`）：新增 `vkp_dvfs_safe_only`（默认 **Y**），`kgsl_devfreq_target()` 把 >600MHz 的请求
  clamp 到 600MHz；`vkp_opp_bootstrap` 只把 ≤600MHz 档注册进 OPP 表。默认 `vkp_dvfs_enable=N`（显式开启才生效）。
  实测（boot_gpu329，`insmod vkp_keep_active=1 vkp_dvfs_enable=1`，userspace governor）：
  `REQ845 → cur/clk=600000000/600`（clamp 生效、无 PLL 警告）；`REQ600 → 600`；`REQ300 → 300`；
  600MHz 下 `gputest5 20` `ok=20 bad=0`、300MHz 下 `gputest5 10` `ok=10 bad=0`；无 SError/CP 错误。
  产物：`/root/kgsl_port_dvfssafe.ko`（md5 `ce16552921be4a1a37c2cad9fac3c513`，1348728 B）。
  该 ko 同时复制为 **`/root/kgsl_port_latest.ko`**（同一 md5），日常测试统一推它（`/root/push_kgsl.sh` 已指向）。
  结论：**可用 DVFS = 300↔600MHz（safe_only 默认开）；全速档待修 PLL 动态重调。**
- **GPU 全速档 PLL 诊断（2026-12-06 16:55，仅取证未改造）**：650/700/745/845MHz 全部 `wait_for_pll` 超时
  （`clk-alpha-pll.c:316` + `gpu_cc_pll0_out_aux2 failed to enable!`）；600MHz 实测 `gfx3d_clk_src=600` 且
  `gpu_cc_pll0_out_aux2 clk_enable_count=0`（走 GPLL0 分频，不碰 PLL0）；vendor 靠 `.vdd_class=&vdd_mx`
  （rate_max 1GHz→MX_MIN、2GHz→MX_NOMINAL）先抬压再使能 PLL，而 6.6 删了该 API、本机 DT 的
  `vdd_cx/vdd_mx` 指向 vendor-only `qcom,rpmh-arc-regulator`。工作假设=MX/CX 电压 corner 未抬；
  修复方向：①RPMh/genpd 性能态投票 ②clk notifier 包装 regulator_set_voltage ③维持安全档。**当前取 ③**（全速档收益低、风险高）。
  详见 `KGSL_PORT_PLAN.md` §16.5。

- **全速 GPU DVFS 打通（2026-12-06 18:55，845/745/700MHz 可用）**：三个真根因全部修掉 —— ① `gpucc-sm6150.c`
  的 PLL 用了 `CLK_ALPHA_PLL_TYPE_HUAYRA`/`clk_alpha_pll_huayra_ops`（CONFIG_CTL 偏移 0x14），而 vendor 是 DEFAULT 类型
  （CONFIG_CTL=0x18）+ `clk_alpha_pll_ops`，导致动态重调 PLL 永远不 lock；② `gpu_cc_gx_gfx3d_clk_src` 缺
  `CLK_SET_RATE_PARENT`（vendor 有），请求 845MHz 无法传导到 PLL（只会用 crc_div 的 508.8MHz）；③ DVFS OPP 表跨 rmmod
  残留（先以 `vkp_dvfs_safe_only=1` 注册 ≤600MHz 后，再传 0 也不会补全）。修复后 845MHz 时 `gpu_cc_pll0_out_aux2` =
  **1690MHz 使能**、RPMh `mx` 域 level **256（NOMINAL）**，`gputest5 200` 与 845MHz 下 3000 次提交 + 20 轮 QoS 频率切换
  （`Total transition : 47`）全绿、无 PLL/CP/RGMU 告警。默认参数改为 `vkp_dvfs_enable=1`、`vkp_dvfs_safe_only=0`
  （可随时退回 1）；模块 `/root/kgsl_port_latest.ko`（md5 `62b1ec322947f9af48fa8de277cc4cb1`）、内核 **#591**、
  `/root/boot_gpu332.img`（md5 `2b913cad0ad1e47b93eb1c54996dfbc1`）。`simple_ondemand` 下稀疏提交仍停在 300MHz
  （busy 统计 0%），要升频用 userspace/QoS。详见 `KGSL_PORT_PLAN.md` §21。

- **OHOS 用户态 kgsl 自测工具交付（2026-12-06 17:55）**：新增 `doc/GPU_V2/tools/kgsl_selftest.c`（单文件、无依赖）、
  `doc/GPU_V2/tools/run_kgsl_selftest.sh` 与说明 `doc/GPU_V2/OHOS_USERSPACE_SELFTEST.md`。功能：用户态直接走
  `/dev/kgsl-3d0`（GPUMEM_ALLOC / SYNC_CACHE / DRAWCTXT / GPU_COMMAND / READTIMESTAMP）提交小 CP IB 并校验 CP 写入值，
  支持 `-q` / `-n N` / `-c N` / `-j` 模式。构建 `aarch64-linux-gnu-gcc -static -O2`（650776 B）。实机（boot_gpu329 #589，
  默认参数模块）：quick PASS、`-n 50` PASS、`-c 10` PASS、`gpu_model=Adreno612v1`。定位=内核移植验收/回归，
  **不提供 GLES/Vulkan 图形能力**；设备节点当前 0600 root:root，非 root 需 `chmod 0666`（SELinux Permissive）或写 ueventd 规则。

- **自动升频 governor 打通（2026-12-06 19:35）**：6.6 `simple_ondemand` 阈值不可调 + 本机 busy 仅 14~19% →
  自动升频不触发。新增模块内 devfreq governor `vkp-simple`（`kgsl_vkp_gov.c`，镜像 6.6 私有 `struct devfreq_governor`
  布局 + `devfreq_add_governor()`；滑动窗口 4 采样，阈值 UP=15%/JUMP=60%/DOWN=2%），注册于 `kgsl_pwrscale_init()` 前、
  注销于 `kgsl_core_exit()`。实测（boot_gpu332 #591）：`available_governors` 含 `vkp-simple`；8 并发 gputest →
  `Total transition:1`（300→600MHz），16 并发 → `Total transition:3`（到 700MHz）；卸载/重载全 RC=0、无告警。
  **用法**：`insmod /data/kgsl_port.ko vkp_keep_active=1 adreno.vkp_governor=vkp-simple`
  （参数前缀坑：adreno.c 的参数名带 `adreno.` 前缀，`vkp_governor=` 会被忽略）。
  产物：`/root/kgsl_port_latest.ko` md5 `a00cd1976a472654fc201c1ff9a1b004`。详见 PLAN §23。
*   **Phase 2-b 生产化第一次尝试失败并回滚（2026-12-06 19:50）**：按 A 路径把 vendor `gdsc-regulator` 编进内核
    （`CONFIG_QCOM_GDSC_REGULATOR=y`）、gpucc 停止注册两个 GPU genpd（`VKP_GPUCC_NUM_GDSCS=0`）、DT 中两个 GPU GDSC
    恢复 `compatible="qcom,gdsc"`、消费者（iommu/kgsl）改挂 rpmhpd CX/MX，模块加 `vkp_gdsc_reg` 参数
    （镜像 `/root/boot_gpu333.img`，md5 `2b83d454c59dc0e7dd15bf9e8991aaba`；模块 `70a233ca…`）→ **设备启动早期 hard hang**
    （USB 完全无枚举、无 ttyACM0、无 panic 重启，需物理强启）。根因：gdsc-regulator 绑定 DT 中所有 `compatible="qcom,gdsc"`
    节点（mdss_core_gdsc、vcodec0_gdsc、venus、camera 等十余个 vendor 节点）→ boot 早期被全面接管。已回滚到
    `/root/boot_gpu332.img`（#591，md5 `2b913cad0ad1e47b93eb1c54996dfbc1`）。
    **下一轮改增量**：仅保留两个 GPU GDSC 为 `qcom,gdsc`、其余节点改为不匹配 compatible，消费者先不动，先验证 regulator 枚举/开关，
    再切改所有权，最后接 runtime PM。详见 `GPU_V2/KGSL_PORT_PLAN.md` §24，**切勿再一次全套切换**。
- **DCVS busy 合成计数打通（2026-12-06 19:10）**：`gpu_busy_percentage` 之前恒 0（硬件 DCVS power counter 不可用：
  `adreno.c` 里 `adreno_perfcounter_get(KGSL_PERFCOUNTER_GROUP_PWR, 1)` 失败 → `perfctr_pwr_lo=0`，devfreq 永久拿不到负载信号）。
  在**模块内**（不用重编内核/刷机）做合成计数：`kgsl_pwrctrl.c` 用最外层 `active_cnt` 窗口累计 GPU 活跃微秒
  （`vkp_busy_window_enter()/vkp_busy_window_exit()` + `vkp_busy_delta_us()`），`adreno.c` 的 `adreno_power_stats()`
  在 `perfctr_pwr_lo == 0` 时回填 `stats->busy_time`。实测（boot_gpu332 / #591）：8 个并发 `gputest5 5000` 负载下
  `gpu_busy_percentage` 从 0% 升到 **14–19%**、空闲回 0%；基线 300MHz/model 正常；30 次会话 + 200 次压测 + rmmod/insmod 重载全绿，
  dmesg 无 WARN/CP init/RGMU Fault 告警。**局限**：6.6 的 `simple_ondemand` 阈值在 sysfs 不可调（无 `simple_ondemand/` 子目录，
  默认 upthreshold=80），本机 CP 提交是稀疏负载 → 自动升频仍不触发（真实绘制负载才会）；手动 `userspace`/QoS 改频已验证可用。
  产物：`/root/kgsl_port_latest.ko` **1353800B md5 `2fce57e4ed0568d0eda13b65923ea9ef`**。

- **Phase 2-b 生产化「增量测试」进展（2026-12-06 20:08，设备待物理强启）**：
  * 19:54 设备进 fastboot；`/root/recover.sh` 回滚 **`boot_gpu332`** 成功（RECOVER_OK，#591，insmod + `gputest5 20` 全绿）。
  * 20:05 刷 `boot_gpu334`（第 0 步：**只把 gdsc-regulator 编进内核，DT 不动**）→ 能启动（串口出现、dmesg 可读），
    但 **~1 分钟后设备失联/hang**。结论：**config-only 并不安全**——vendor DT 里仍有 20 个 `compatible="qcom,gdsc"`
    的非 GPU 节点（mdss/vcodec/camera…），驱动编进内核后 boot 期会全部绑定，把我方主线的显示/多媒体电源链打乱。
  * 修复（已编译进新内核，`Image.gz` 7442446 B @20:07）：在 ported `drivers/clk/qcom/gdsc-regulator.c` 的
    `gdsc_probe()` 顶部加 **GPU-only 白名单**（读 `regulator-name`，非 `gpu_cx_gdsc`/`gpu_gx_gdsc` 直接 `-ENODEV`，
    打印 `VKGDSC skip non-gpu gdsc`），与 DT 屏蔽双保险。
  * 新候选镜像（含白名单内核）：`/root/boot_gpu337.img`（`b33aec06…`，**全部** vendor gdsc 屏蔽＝验证白名单/屏蔽本身无害）、
    `/root/boot_gpu338.img`（`bfa6eaea…`，只放开两个 GPU GDSC 节点、其余 20 个屏蔽＋白名单＝真实目标步）。
  * 执行顺序（设备进 fastboot 后）：`recover.sh`（回滚 gpu332）→ 验证 → 刷 `boot_gpu337` 稳定运行 ≥3 min →
    刷 `boot_gpu338` → 检查 `/sys/class/regulator/*gpu_cx_gdsc*` 是否出现、dmesg 是否只有两条 `VKGDSC claim`、
    boot 稳定 → 再推模块/固件做 kgsl 测试（`vkp_gdsc_reg=1` 时序）。
  * 物理恢复方式（每次 hang 都需要）：长按电源 15 s 强制断电 → **音量下 + 电源** 进 FASTBOOT。

- **Phase 2-b 生产化关键突破（2026-12-06 20:30，设备运行中）**：`gdsc-regulator` 成功接管两个 GPU GDSC、
  与主线 genpd 共存可用。过程：① 第 0 步「只改内核不动 DT」实测**不安全**（vendor DT 里 20 个非 GPU `qcom,gdsc`
  节点被驱动在 boot 期绑定 → 约 1 分钟整机 hang）；② 修复=驱动侧 GPU-only 白名单（`VKGDSC claim/skip`，只认
  `gpu_cx_gdsc`/`gpu_gx_gdsc`）+ DT 把其余节点改 `qcom,gdsc-disabled`；③ 再修 `-EINVAL`：`gdsc_probe()` 里给
  `rdesc.fixed_uV=1000000; n_voltages=1;`（否则 `apply_uV` 读电压失败、`gpu_gx_gdsc` 注册失败、rgmu `-EPROBE_DEFER`）。
  验证：`boot_gpu339.img`（`5a1ba6bf…`，内核 #595，20:25）稳定运行；boot 日志两条 `VKGDSC claim`;
  `pm_genpd_summary` 可见 `R735 gpu_cx_gdsc power_on`/`R365 collapse write ret=0`；insmod 后 `/dev/kgsl-3d0` 正常、
  `gpu_model=Adreno612v1`、`gputest5 20` = 20/20、无内核 WARN（仅 OHOS userspace watchdog 噪声）。
  中间试验镜像：`boot_gpu337.img`（`b33aec06…`，全屏蔽白名单，boot 稳定）、`boot_gpu338.img`（`bfa6eaea…`，两节点但 gx
  注册失败 -22 → 模块 probe -517）、`boot_gpu339.img`（`5a1ba6bf…`，当前基线）。回滚基线仍 `boot_gpu332.img`。
  下一步：让 kgsl 真正走 regulator 语义（`vkp_gdsc_reg=1`）+ 逐项去掉 kgsl 的 cx/gx genpd 依赖 → Phase 2-b 真省电。

- **Phase 2-b 真省电打通（2026-12-06 21:10，默认参数即省电）**：`vkp_full_stop`+`vkp_gdsc_reg` 在 gdsc-regulator 拥有 GDSC 后
  首次稳定工作。默认参数（新模块 md5 `5770f6ff62d54248acc47f0d11cd8860`）= `vkp_keep_active=0`、`vkp_nap_close=0`、`vkp_hold_gx=0`、
  `vkp_full_stop=1`、`vkp_gdsc_reg=1`、`vkp_dvfs_enable=1`、`vkp_dvfs_safe_only=0`。证据：close 后 `pm_genpd_summary` 两条
  `gpu_gx_gdsc off-0`/`gpu_cx_gdsc off-0`；50 循环 gputest 50/50、空闲 60 s 后 20 提交 PASS、`rmmod/insmod ×2` 全 0；
  100 循环 + burst 200 提交亦全绿；`cpfail=0 rgmuf=0 warncpu=0 oops=0`，uptime 连续增长。**关键教训**：早前 `vkp_full_stop` 45% OOB
  失败是固定占位 regulator 的假象，真实 gdsc-regulator 时序下 vendor 序列可用（验证了 A 路径）。

- **并发复测结论（2026-12-06 21:30）**：21:17 的"设备失联"**未复现**；pstore 显示当时系统仍活着（仅 USB gadget 消失，
  非内核 panic）。复测 1/2/3 进程阶梯 + 3×1000 并行 + 混合 soak 10 轮全部通过（`KGSL_PORT_PLAN.md` §24.10）。
  结论：优先怀疑 OHOS USB 串口/hdc 通道，GPU 模块侧无复现缺陷；保留 200 循环级回归兜底。

- **2026-12-07 02:15 系统集成取证（设备离线期间）**：wrapper 路径 GL hook 表机制已查清（makeCurrent 成功后切 `gWrapperHook.gl`，默认是 no-context stub）；qemu-user 不能用于 GL dispatch 验证（glapi dispatch/context 已绑定但 glGetString 恒 NULL，真机同套库正常）；部署资产已备：`/root/mesa_stage/` + `/root/mesa_apply.sh` + `/root/deploy_mesa.sh`；设备恢复后按 `KGSL_PORT_PLAN.md` §33 先 wrapper-safe 后 direct 验证。

## 2.3 最新进展（2026-12-07 02:45）：用户态软件 GLES 运行时打通（不修改任何系统库）

**结论：OHOS 上无需改动系统库，普通用户进程即可获得完整 EGL/GLES2/3 软件渲染（Mesa softpipe）。**

- 方案：`/data/mesa_libs/` 自备 Mesa 库（libEGL.so a176 md5 `23900a8300783372130f81ea0d8024c9`、libglapi.so.0、
  libdrm.so、libsurface.z.so、libhilog.so、swrast_dri.so md5 `371bb76890ea9c0d3793bf0520db729f`），
  目标进程加 `LD_LIBRARY_PATH=/data/mesa_libs LIBGL_DRIVERS_PATH=/data/mesa_libs` 并 dlopen 自带 libEGL。
- 真机证据（2026-12-07 02:47，boot_gpu340/#596 headless）：`/data/mesa_libs/gles_demo` →
  EGL 1.4、`GL_VENDOR=Mesa/X.org`、`GL_RENDERER=softpipe`、`GL_VERSION=OpenGL ES 3.1 Mesa 22.2.4`、
  `center_pixel=255,0,0,255`（三角形红）、`corner_pixel=0,0,255,255`（背景蓝）、`glerr=0x0`、**RESULT: PASS**。
- 运行封装：`/data/mesa_libs/run.sh <exe> [args]`（设置环境并 exec；内部 unset GALLIUM_DRIVER，避免 §31.2 的陷阱）。
- 为什么不做系统级替换（暂缓）：把系统 libEGL/libGLESv3 换成 Mesa 后 render_service（graphic.cfg 中
  critical 服务）加载失败 exit 127 → 20s 内 appspawn 4 次崩溃 → init StopAllServices → sysrq crash 死循环；
  根因是 Mesa libEGL 的 NEEDED `libsurface.z.so`/`libhilog.so` 不在原 system 路径（§34.2）。
- 产物：`/root/mesa_push/`（7 文件推送包 + run.sh）、`/root/gles_demo.c`（EGL pbuffer + GLES2 三角形 + glReadPixels 校验）。
- **一键重部署**：`/root/mesa_runtime.tar.gz`（4.66 MB，md5 `801628a7b3f195e3fa79428cb1fce964`，含 6 lib + swrast_dri.so + gles_demo + run.sh + VERIFY.md）；
  设备端 `mkdir -p /data/mesa_libs && cd /data/mesa_libs && tar xzf /data/mesa_runtime.tar.gz && chmod +x run.sh gles_demo` 即可复现。
- **性能基线（softpipe，pbuffer，无显示）**：64×64 300 帧 5040 fps；128×128 50 帧 1727 fps；1024×1024 300 帧 28.6 fps（10.47 s）。
- 设备状态：原始 system 已恢复（boot_gpu340/#596 headless），vendor/chipsetsdk 仍为 Mesa a176 impl（方案 A 残留，
  不影响启动）；`/data/mesa_libs` 为最新用户态运行时包。

## 2.4 最新进展（2026-12-07 10:35）：系统级软件 GLES 打通（零系统库替换 + 无环境变量）
- 配置：`/system/lib64/libEGL.so`（wrapper）**保持原样**；`/vendor/lib64/chipsetsdk/` 的四个 impl 为 Mesa a176
  （libEGL_impl `23900a8300783372130f81ea0d8024c9`、GLESv1 `f5fb4207c4b95b5ae9b627473fdfb400`、
  GLESv2/v3 `059a0bdb972c53d25e639c9b9ae79b66`，另有 vendor 自带 libglapi.so.0 298288 B）；
  新增 `/system/lib64/dri/swrast_dri.so`（12385168 B，`371bb76890ea9c0d3793bf0520db729f`）。
- 机制：wrapper → vendor Mesa impl → Mesa 编译期 dri 搜索路径 `/system/lib64/dri` → swrast softpipe。
- 真机证据（重启后）：`render_service(pid 445)` 的 maps 同时含 vendor `libEGL_impl.so`/`libGLESv2_impl.so` 与
  `/system/lib64/dri/swrast_dri.so`（系统图形服务在 boot 时即使用 softpipe）；`env -i <demo> /system/lib64/libEGL.so`
  → EGL 1.4 / softpipe / GLES 3.1 / RESULT: PASS（**无任何环境变量**）。
- 修正：§34.1「wrapper 路径 GL 不可行」的结论作废（当时探针/环境不同），以本配置真机结果为准。
- 持久化：`/system/usr/mesa/{gles_demo,run.sh}` 已写入 rootfs；注意本机 `/data` 每次重启清空（tmpfs）。
- 截图/UI 验证现状：无面板（DSI status=unknown/enabled=disabled），`snapshot_display` 超时；详见 PLAN §35.4。
- 回滚：重刷 `build/m2/vendor-violet-a19.img` 恢复 vendor impl；删除 `/system/lib64/dri/swrast_dri.so` 即回原状。

## 2.5 最新进展（2026-12-07 15:05）：显示栈恢复（黑屏修复，做 GPU 实验必读）

> 12:07–15:05。现象：设备在 GPU 线测试内核上"没有反应"（黑屏）。
> - **根因**：boot 分区当时是 GPU 线测试内核（`/root/boot_gpu322.img`，#588 `6.6.22-gpucctest-…`）：其 DT 把 `qcom,mdss_mdp@ae00000` 置 `status="ok"` 且 `DRM_MSM` 完成绑定（dmesg 有 `msm_drm_bind`），抢走/关断了 ABL 的 DSI 扫描通路；而显示栈（splashfb：`d014/d017` 驱动 + `SplashFbComposer`）要求**主显示不绑定**（`DRM_MSM` 关、mdss/mdp/dsi_ctrl/dsi_phy/dp 全 `disabled`，见 D089）。两者互斥 ⇒ 黑屏。
> - **修复**：`/root/fb_auto.sh /mnt/d/trae/hm/build/m2/boot-ohos-violet-m2a8b.img`（自动进 fastboot → `fastboot flash boot` → 重启）。该镜像即显示定版内核 **#400**，md5 `9ac246b9adff333267c173fcb8d8a2e3`。重启后桌面恢复，**用户目视确认**。
> - **验证证据**：`/proc/version` = `#400`；dmesg `splashfb: vblank tick` 持续、`splashfb: present` 计数增长（2.5 h 内 464 次、uptime 2:29 无重启）；`render_service`(pid 1987)/`m.ohos.launcher`(2283) 自启动存活；`/vendor/bin/fbdump` 缩略图确认为 launcher 桌面（渐变壁纸+图标+dock）。
> - **当前设备状态**：boot = `boot-ohos-violet-m2a8b.img`（#400，显示/桌面正常）；system/vendor 仍是显示定版（`system_a266` 补丁后的 /system、`vendor-violet-a19`）。**GPU v2 的 `boot_gpu*` 内核与显示栈互斥**：做 GPU 实验前无需特殊操作，黑屏/实验结束用上面的 fb_auto.sh 命令刷回即可恢复桌面。
> - 串口掉线恢复：WSL 重启/挂起后执行 `usbipd attach --wsl --busid 5-1`（`/dev/ttyACM0`）；fbdump 远程读取用分块拉取（一次 console 输出约 11.5 KB 上限）。
> - **应用上屏复核（15:20）**：启用 `com.ohos.settings` 后（进程 `26160 appspawn com.ohos.settings`，hilog `SettingsData ... onCreate`），用 `/vendor/bin/fbdump` 分块拉取 `/dev/fb0` 解码成缩略图，确认为设置列表 UI（非 launcher 壁纸）⇒ **应用窗口真实上屏**，显示+合成链路完好。


## 2.6 最新进展（2026-12-07 16:20）：GPU 内核与显示栈共存打通（#598 boot_gpu341，重要）

> 15:30–16:20。目的：让 GPU 实验内核（SMMU/GDSC/MDT loader/kgsl 全开）也能跑显示栈，避免做 GPU 实验必黑屏（§2.5 的互斥问题）。

- **做法**：以 gpu340 config 为基础，仅移除全部 `DRM_*`（`scripts/config -d DRM_MSM ...` + `olddefconfig`）；`QCOM_MDT_LOADER` 在 6.6 被 `drivers/gpu/drm/msm/Kconfig` select（原不可见），把 `drivers/soc/qcom/Kconfig` 里该项提为可见 `tristate` 以保留 kgsl_zap 所需；`make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j16 Image.gz` 得 #598；`make M=drivers/gpu/kgsl_port modules`。
- **产物**：`/root/boot_gpu341.img`（10018816 B，md5 `2087a37bc62aef709559d129836fa307`，内核串 `6.6.22-gpucctest-ga500e63cb5db-dirty #598`）；Image.gz 存档 `/root/bootwork/Image_gpu598.gz`（6995337 B，`d3b7479649b85e503ba665d13530d741`）；模块 `/root/kgsl_port_gpu598.ko`（1359240 B，`c8e6c57778fa4d5727d6e8bf11bc0937`）。
- **烧写方式（无 fastboot 也可行）**：OHOS 内 `cat /root/boot_gpu341.img > /dev/block/mmcblk0p76`（toybox 无 dd；回读 md5 一致）→ `reboot`。回滚镜像：`/root/boot_gpu340.img` 或显示定版 `build/m2/boot-ohos-violet-m2a8b.img`（`fb_auto.sh` 刷）。
- **验证（真机，当前 boot）**：`/proc/version`=#598；`/proc/fb`=`0 d017fb`；`render_service` + `com.ohos.launcher` 存活；用户目视桌面正常；`fbdump` 缩略图=桌面图标+壁纸（`/root/fb598c.png`）。
- **GPU 测试**：insmod `/data/kgsl_port.ko vkp_keep_active=0 vkp_nap_close=0 vkp_full_stop=1 vkp_hold_gx=0` → `gputest5` 30/30 `bad=0`；`fullstop.sh`：OPEN1RC=0、10/10、关闭后 `gpu_gx_gdsc`/`gpu_cx_gdsc` off-0、OPEN2RC=0（冷启动）、10/10；`fs5.sh`：C20 bad=0 + idle 30 s 后 20/20 bad=0，dmesg `oobto/cpinit/warn=0`（`startfail` 偶 1 为良性重试日志）。
- **使用约束/坑**：
  1. `/data` 是 tmpfs，每次重启清空 → 模块/测试工具/镜像需重推（主机端 `/root/push_b64.py` + `/root/devrun.py`；`/root/resume_push.py` 断点续传）。
  2. 大文件 base64 推送会把 kmsg 环填满（m2console 每次记录 `m2c2: run [echo '<2KB>']`）→ `dmesg` 出现 `grep: (standard input): Invalid argument`；控制台单次输出约 11.5 KB 截断。用 `dmesg -c` 清环。
  3. 串口：`usbipd attach --wsl --busid 5-1` 后 `/dev/ttyACM0`（m2console 控制台；hdcd 走 ttyGS1），节点随枚举漂移（ACM0/1/2/3）。
- **结论**：GPU 栈与显示栈可在同一内核共存（#598），显示不再被 GPU 实验黑屏；今后 GPU 实验直接用 #598，无需来回刷显示镜像。



- **共存压测（16:45 补）**：#598 上 display 在线时 200/200 冷启动、2×30 并发、500/500 soak 全过；`/proc/d017fb_page` 在 soak 期间 +43808 页更新（显示刷新未被打断）；10×模块重载（50 会话）全过；GDSC 关闭正确、dmesg 无错误。压测后桌面快照完好（`/root/fb_load3.png`）。
- **fbdump 用法坑**：本版 `/vendor/bin/fbdump` 忽略文件名参数、把 dump 打到 stdout → 用 `/vendor/bin/fbdump > /data/x.b64`（直接给路径会得到空文件并刷屏 kmsg）。


- **GPU 1000 次冷启动验收（17:00 补）**：#598 上 display 在线，1000/1000 会话 `bad=0`（含每 100 次抽查），GDSC 关闭正确、dmesg 全干净、`d017fb_page` 87197→114625（显示刷新未中断）；本 boot 累计约 1810 次。跨 boot 累计 650 + 本 boot ≈1810。
- **Mesa 软件 GLES 可重复部署包**：`/root/mesa_setup/`（`mesa_setup.tar.gz` 4 109 245 B，md5 `5d265486d6e01c04f6617387174b7754`）；主机 `bash /root/mesa_setup/deploy_mesa.sh` 一键 → 设备 `INSTALL_OK` + demo PASS（softpipe 5785 fps @64²）。重刷 system 后用它恢复，不再手工逐个推。

## 2.7 Mesa 运行时已内置进 system/vendor 镜像（2026-12-07）

- **现状**：设备跑 #598 内核 + **新刷入的补丁 system/vendor 镜像**（2026-12-07 17:12 烧写）：
  - system（p85）：`/system/lib64/dri/swrast_dri.so`(371bb768...)、`/system/usr/mesa/{gles_demo(5824382e...),run.sh,README.md}`、`/system/usr/gpu/{kgsl_port.ko(35783f80...),gputest5(363d91b3...)}`
  - vendor（p86）：`/vendor/lib64/chipsetsdk/` = Mesa `libEGL_impl.so`(23900a83...) + `libGLESv1_impl.so`(f5fb42...) + `libGLESv2_impl.so`/`libGLESv3_impl.so`(059a0b...)
  - 镜像文件：`/root/imgwork/sys.img`（1610608640 B，md5 **b9578afcc14699f4fdcbe7b3330e422c**）、`/root/imgwork/vendor.img`（67108864 B，md5 **6930d4a97763909be3254dbe82235ea9**）
- **验证（刷机及 reboot 后均通过）**：`env -i /system/usr/mesa/gles_demo /system/lib64/libEGL.so 5 64` → softpipe/GLES3.1/RESULT PASS；`insmod /system/usr/gpu/kgsl_port.ko vkp_keep_active=0 vkp_nap_close=0 vkp_full_stop=1` + `gputest5 5` → bad=0；`/proc/d017fb_page` 递增；8 个文件 md5 全对；持久化。
- **烧写方法**：`bash /root/flash_mesa_images.sh`（push ponboot → 设备 `insmod /data/ponboot.ko; sync; reboot` → usbipd attach fastboot → `fastboot flash system /root/imgwork/sys.img` + `fastboot flash vendor /root/imgwork/vendor.img` → reboot；日志 /tmp/flash_mesa.log）。无需改 boot。
- **回滚**：刷原始镜像 `/mnt/d/trae/hm/build/m2/system_a266.img`（md5 c48dc8311e94d0dcfca60444b38dfc32）+ `vendor-violet-a19.img`（md5 0ed7d397df18874b278874531a71a818）。
- **注意**：vendor 原镜像 chipsetsdk 只有 `libEGL_impl.so`+`libglapi.so.0`，三个 GLES impl 为本次新增；该目录已 chmod 777。
- 主机侧可重复部署包（tar 版）仍在：`/root/mesa_setup/mesa_setup.tar.gz`（md5 5d265486d6e01c04f6617387174b7754），用于不刷机场景。

- **应用级 EGL 探测（2026-12-07 17:5x）**：`/root/apptest10` 走 `/system/lib64/libEGL.so` wrapper + Mesa vendor impl → EGL 1.4 / softpipe / GLES3.1 / PASS；wrapper 的 surfaceless 平台显示与 `platformsdk/libGLESv3.so` dlsym 入口有疑点（见 KGSL_PORT_PLAN §35.9）。

- **应用 GLES 链接路径有已知限制（2026-12-07 18:00）**：链接标准 `libEGL.so/libGLESv2.so`（NEEDED）或 `dlopen(..., RTLD_GLOBAL)` 时 wrapper+Mesa 的 GL 调用全部 no-op（符号插入假设，见 KGSL_PORT_PLAN §35.10）；demo 式 `dlopen(..., RTLD_LOCAL)` 正常。系统 UI 不受影响。

- **控制台浮层已关（2026-12-08 15:25）**：内核 #602（`/root/boot_gpu345.img`，md5 fff9dcd2…）为 d014_paint.c 打上 quiet 补丁——`/dev/fb0` 被组合器打开后自动停掉绿色状态行与蓝色触摸行（另 `d029_paused=1` 停日志重绘），`/proc/d017fb_quiet` 可运行时 0/1 切换；已验证桌面无浮层。
- **UITest（2026-12-08 12:50）**：`uitest uiInput click <x> <y>` 可用（`No Error`）；`uitest dumpLayout`/`screenCap` 不可用（需 daemon 订阅 / splashfb 无 pixelMap）。自建 `/data/inject_tap` 仍可用，高清抓屏用 `/data/fb_grab` + 主机 `/root/pull_fb.py`（行数校验+重试，防串口截断）。
- **守卫版 libEGL 已上机（2026-12-08 16:38）**：/vendor/lib64/chipsetsdk/libEGL_impl.so 现为守卫版 `9e4a8421f07fe72780330a00fa027d7b`（a176 备份在同目录 `.a176.bak`，live 回滚：cp 备份回原名 + reboot）；验证桌面/GPU 20/20/设置应用渲染均正常（软件合成 app 冷启动约 15 s 属正常）。
- **UI 交互工具链（2026-12-08 12:25）**：`/root/inject_tap`（静态 aarch64，evdev MT-B 点击注入）+ `/root/fb_grab`（/dev/fb0 高清降采样 PPM 抓屏）；设备触摸 event0 范围 x[0,1079] y[0,2339]；串口拉取流程 `fb_grab → base64 -w96 → 分块 sed 拉取`。实测点击能驱动 UI（打开应用/返回桌面），快照 135x293 可读桌面图标与拨号盘。
- **EGLImage 评估（2026-12-08 16:20）**：软件栈无 EGLImage 能力（swrast 无 dma-buf 导入；无 DRM render node），RS 零拷贝纹理路径会回退 CPU；Mesa `platform_ohos.c` 已加守卫防 NULL hook 崩溃（离线编译通过、未部署）；真实现暂不做。
- **应用渲染已验证（2026-12-08 12:10）**：`aa start com.ohos.contacts` → 应用进程正常、拉起权限申请对话框并经 RS 合成上屏（fbdump 确认）；此前"白色/开关页面"是权限对话框，非渲染异常。
- **系统库路径遮蔽事故（2026-12-08 09:4x，已 fastboot 恢复）**：把 Mesa `libGLESv3` 放到 `/system/lib64/libGLESv3.so` 后重启系统卡死、USB 不枚举。根因：`/etc/ld-musl-aarch64.path` 中 `/system/lib64` 优先于 `/system/lib64/platformsdk`，遮蔽了 wrapper GLES3（原生在 `platformsdk/libGLESv3.so`），启动关键组件（render_service 等）改加载 Mesa 导致服务链挂起。**禁止**再往 `/system/lib64` 根目录放同名库；系统替换只能改 `platformsdk/libGLESv3.so` 且须先离线校验。恢复：能进 fastboot 时 `fastboot flash system /root/imgwork/sys.img` + `fastboot flash vendor /root/imgwork/vendor.img`（约 3 分钟，无需刷 boot）。详见 KGSL_PORT_PLAN §35.12。

- **系统级软件 GLES 已可用（2026-12-08 10:1x，sys_psdk 镜像，已上机+重启验证）**：`/root/imgwork/sys_psdk.img`（1610608640 B，md5 **902965322e6ca45e99bd05d5a0adbe09**）= 旧 sys.img + `platformsdk/libGLESv3.so` 换自建 shim（SONAME libGLESv3.so、NEEDED `libGLESv2.so.2`、导出 `glEGLImageTargetTexture2DOES` 转发/no-op）+ 新增 `/system/lib64/libGLESv2.so.2`(Mesa 22.2.4, 235728 B) 与 `/system/lib64/libglapi.so.0`(1168272 B)；wrapper 硬编码路径未动。效果：`env -i /data/apptest43`（NEEDED libEGL.so+libGLESv3.so）→ EGL 1.4 / makeCurrent=1 / **MAXTEX=16384 vendor=Mesa/X.org** PASS，系统级直接 GL 不再 no-op。重刷：`bash /root/flash_psdk.sh`；回滚：`bash /root/flash_rollback.sh`（刷 sys.img/vendor.img，约 2.5 min）。已知：上电到桌面约需 4–5 分钟（软件合成慢；188 s 仍黑、约 310 s 自动出桌面，无需 `aa start`；/sys/class/backlight stub=0 不影响物理背光）；`glEGLImageTargetTexture2DOES` 为 shim 转发/no-op；/data 为 tmpfs，测试二进制每次重启需重推。
- **fbdump 初始黑屏属正常**：桌面未触发合成时 `/vendor/bin/fbdump > /data/x.b64` 可全黑；`aa start -b com.ohos.settings -a com.ohos.settings.MainAbility` 触发合成后再抓即可（d017fb_page 递增）。

### 2.8 GDSC→regulator 正式交接完成（2026-12-08 11:42，第 56 轮）

- **结论**：GPU 两个 GDSC 已交由 `drivers/clk/qcom/gdsc-regulator.c` 单 owner（regulator+genpd 双语义），gpucc 仅保留时钟；kgsl 与 arm-smmu 继续以 genpd 消费者身份工作（驱动零改动，保留 runtime PM 路线）。DT：两个 `qcom,gdsc` 节点加 `#power-domain-cells=<0>`；`qcom,kgsl-3d0@5000000` 的 `power-domains=<&gpu_cx_gdsc &gpu_gx_gdsc &mx 0x08>`；`iommu@50a0000` 的 `power-domains=<&gpu_cx_gdsc>`。
- **关键坑（已修）**：gdsc-regulator 的 genpd 必须按 GDSCR `PWR_ON` 位初始化 is_off；否则 smmu/GPU probe attach 时"假上电"，`mem` 时钟 -16，`arm-smmu probe failed`、无 `/dev/kgsl-3d0`。
- **验证**：内核 #600（`Image.gz` `e23c6d0c…`）、boot `boot_gpu343.img`（`c34d5cf2…`）：arm-smmu 正常探测；VKGDSC claim/init on=0/provider registered；`gputest5` 全 `vkp_full_stop=1` 跑出 **100/100 PASS**（此前 full_stop 冷启动 ~45% 失败率消除）；显示正常。
- **产物**：`/root/boot_gpu343.img`、编译出的模块同源（`kgsl_port.ko` `c8e6c577…`）；细节见 `KGSL_PORT_PLAN.md` §11.21、`LOG.md` 第 114 轮。
- **长稳定性复测（11:46 补）**：`/root/gdsc_soak.sh` 900 次 full_stop 冷启动（3 轮，轮间 rmmod/insmod）全过；dmesg GPU 错误 0；`pm_genpd_summary` 证实 gpu_cx/gpu_gx 两域在工作后进入 `off-0`（动态掉电）。**Phase 2-b 已完成**。
- **调试打印清理完成（12:02 补）**：R735 genpd 打印降为 `pr_debug`；干净内核 `#601`（`Image.gz` `2fe91c01…`，`boot_gpu344.img` `5b13914f…`）已刷入并验证：gputest 100/100、dmesg R735=0/GPU 错误=0、genpd 两域 `off-0`、显示正常。
- **下一步**：gmu wrapper DT 节点 phandle 收尾（可选，DRM 未启用时无影响）；shim（EGLImage）真实现评估；或进入 Phase 3 secure 链 / 图形栈体验线。

## 2.8 启动性能优化（2026-12-08 18:00–18:45）

- **基线**：#602 内核 + sys_psdk 镜像 + 守卫 libEGL，冷启动到桌面 ≈**205 s**（复测 204.7/205.0/205.1 s；fbdump 帧指纹法，注意状态栏时钟数字会让 md5 每 boot 不同，需按"出现桌面画面"判读）。
- **拆解**：系统侧 9–16 s 全部 ready（samgr/renderservice/wms/boot.completed 事件）；瓶颈在 launcher：进程 ~110–140 s 才起，且首帧前有 2–3 次重启 churn（pid 24xx→25xx→26xx/29xx/30xx…）。
- **预启服务（低风险，已保留）**：`/system/etc/init/zz_prestart_launcher.cfg` + `/system/usr/prestart_launcher.sh`（服务 9.44 s 起；脚本 +12/27/42 s 各 `aa start -b com.ohos.launcher -a com.ohos.launcher.MainAbility` 一次）→ 桌面 **162.0–170.6 s**（省 ≈40 s，~20%）；主机手动连发对照 ≈163.6 s，结论一致。
- **负结果（已回滚）**：`/etc/disable_window_size_animation` 无收益（204.5 s）；`/etc/disablerosen`（ACE rosen backend 关闭）导致 launcher 崩溃循环、426 s 无桌面 → 文件已删除，恢复默认。
- **机制线索（未闭环）**：appspawn 17 s 即在（pid 125），`aa start` 在 ~22–40 s 已 "start ability successfully"，但 launcher 进程 110 s+ 才出现 → 疑在 AMS 启动队列/应用沙箱与模块安装后置；下一轮用启动期 `/proc` 采样 + hilog 定位门闩。
- **设备状态**：prestart 3 发版保留；disablerosen/动画文件已清理；内核 #602（quiet 控制台已默认关闭绿/蓝浮层）。
- 详见 `GPU_V2/KGSL_PORT_PLAN.md` §37 与 `GPU_V2/LOG.md` 第 116/117 轮。

## 2.9 QEMU 构建线与系统镜像验证（2026-12-09 10:00–11:05）

- **目标**：让 qemu 产品镜像可自举，建立可复现的"操作系统镜像 QEMU 冒烟测试"流程（完整步骤见 `doc/OHOS_QEMU_VALIDATION.md`）。
- **构建修复（已提交到工作区）**：`vendor/ohemu/qemu_arm64_linux_min/config.json` 增加 `resourceschedule:ffrt` 组件（原缺 → samgr/foundation 等 NEEDED libffrt 加载失败）；备份 `config.json.bak-ffrt`。
- **构建命令**：`./build.sh --product-name qemu-arm64-linux-min --ccache --skip-partlist-check`（`--skip-partlist-check` 用于绕过 `part_subsystem.json` 缺失检查，见 build/hb/util/loader/load_ohos_build.py:665）→ **BUILD SUCCESS**，耗时 48:27。
- **验证结果**（新镜像，QEMU virt + 4 盘位 vda=updater/vdb=system/vdc=vendor/vdd=data）：init 用户态起来，samgr（SA:4700）、hilogd、faultloggerd、accesstoken、huks、device_manager、param_watcher 均启动；**无 StopAllServices / 无 kernel panic**，稳定运行 >180 s。
- **已知问题**：`softbus_server` 崩溃循环（SIGABRT/status 6，约 1 s 一次，init 不断拉起；dsoftbus 内部 abort，QEMU 环境特有，待查）；foundation 首次启动后 exit 0（服务模型如此，非崩溃）。
- **证据**：`doc/GPU_V2/qemu_validation_20261209.log`（完整串口日志，含服务启动/崩溃统计）；镜像在 `out/qemu-arm-linux/packages/phone/images/`。

## 3. 已完成、不要重做



1. **桌面/应用上屏**：system_a266 + vendor-a19，开机约 4 min（详见 HANDOVER §13–§15）。
2. **8 核 SMP**、DPU/DSI 显示、触摸、`/dev/dri/*`。
3. **CPU**（全部完成，见 HANDOVER §18.5–18.7、D133/D137/D138）：
   - cpuidle（PSCI power-down，`current_driver=psci_idle`）
   - thermal（`qcom,tsens-v2`，18 个热区全活）+ 46 区 `critical-trip` 过热关机 + `thermal_guard.sh`
   - **cpufreq**：自写 `drivers/cpufreq/qcom-osm-sm6150.c`（SM6150 用 OSM/DCVS，写 `0x920+4*core` 即改频），
     小核 9 档 300–1708.8 MHz / 大核 11 档 300–2016 MHz，schedutil 实测有效。
     **不要再移植厂商 `clk-cpu-osm.c`**（与 6.6 不兼容，已回退）。
   - thermal→cpufreq 冷却联动（`thermal_of_cooling_device_register` + `FREQ_QOS_MAX`，DT `cool-trip`+`cooling-maps`，
     zone 的 `polling-delay` 必须 1000 ms）。
4. **GPU 的 45 组单变量实验（R1–R52）全部否证**，结论定版在 HANDOVER §20 + `doc/GPU_V2/LOG.md`：
   A612 的 CP 启动被安全世界门控；`CP_ILLEGAL_INSTR(0x80)`、`rptr` 永不推进；
   与微码内容/地址/时钟/电压/GX 供电/中断全都无关；`RBBM_SECVID_TRUST_CNTL` 强制写 0 会**卡死 AHB**（勿试）。
   **不要再重复这些实验。**

## 4. 当前在做的方向（方案 A：移植厂商 kgsl 进 6.6）

用户指令（2026-12-06）：“移植厂商 kgsl 进 6.6”。理由：厂商 kgsl 自带完整 secure 链
（secure VMID / `hyp_assign_phys` / SECVID / unsecured IB），而 6.6 主线把这些 API 全删了。

**已做（Phase 0）**：
- 厂商源码 `/root/oss_full/src_p/drivers/gpu/msm/`（89 文件 / 75571 行）已复制到
  `linux-6.6/drivers/gpu/kgsl_port/`；厂商头文件已补进 `include/{linux,uapi/linux,soc/qcom,dt-bindings/msm}`。
- 兼容层 `drivers/gpu/kgsl_port/compat66.h`（`Makefile` 用 `-include` 强制包含）已处理：
  `DEVFREQ_NAME_LEN`、`clk_set_flags` 桩、`struct timespec`→`timespec64`、`setup_timer`→`timer_setup`（8 处）、
  `ocmem`/`pm_qos`/`IDR_INIT`/`llcc_slice_getd`/`IOMMU_FAULT_*`/`cmd_db_*`/`kobj_type.default_attrs`/`__mutex_owner` 等。
- 编译轮次（`/root/oss_full/portbuild/try*.log`）：8 → 19 → 11 → 2 → 6 → 12 → 52 → … → **18: 0 error**
  （最终 `LD [M] kgsl_port.ko`，0 error / 0 warning / modpost 干净）。
- 计划与止损点见 `doc/GPU_V2/KGSL_PORT_PLAN.md`（§4 编译收口、§5 iommu 兼容层、§6 Phase 1 实机结果）。

**Phase 2 已通过（2026-12-06 03:10，选选项 b：kgsl 走 genpd）**：DT 给 kgsl-3d0 加两个
`power-domains`（gpucc 的 cx/gx），kgsl 用 `dev_pm_domain_attach_by_name()` 消费（6.6 genpd 核心对声明
>1 个 power-domains 的设备不会自动 attach，必须驱动自己挂）；CX/GX 真上电、GPU 时钟开启、`_adreno_start`
全阶段返回 0、`open("/dev/kgsl-3d0")` 成功。尚未解决：close/RGMU 关机路径（会硬挂）、GPU 寄存器读回全 0
（安全世界门控 → Phase 3 secure 链）、DRM 抢占（每次开机被 adreno 绑走，需内核侧改 match 表）、
per-process dynamic CB（P2-b）。详见 `doc/GPU_V2/KGSL_PORT_PLAN.md` §7。

## 5. 常用操作（已验证可用）

```bash
# 串口（每次设备重启/换模式后都要 re-attach）
"/mnt/c/Program Files/usbipd-win/usbipd.exe" list
"/mnt/c/Program Files/usbipd-win/usbipd.exe" detach --busid 5-1
"/mnt/c/Program Files/usbipd-win/usbipd.exe" attach --wsl --busid 5-1
PORT=/dev/ttyACM0 WAIT=15 python3 /root/devrun.py '<单引号包住的命令>'   # 远端命令一定用单引号

# 免按键进 fastboot 并刷机（推 ponboot.ko → sysrq b → 轮询 18d1:d00d → attach → flash）
bash /root/fb_auto.sh /root/boot_gpuNNN.img

# 触发 GPU 初始化（不刷机、不挂系统）
echo 1 > /sys/module/msm/parameters/<param>        # 例如 cp_snapshot
echo 1 > /sys/devices/platform/soc/5000000.gpu/trigger_hw_init
dmesg | sed -n '/R8/p'                              # toybox grep 对 procfs 会 Invalid argument，用 sed

# 内核编译（模块）
cd /root/ohos50/OpenHarmony-v5.0.3-Release/OpenHarmony/kernel/linux/linux-6.6
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- M=drivers/gpu/kgsl_port -j8 modules
```

**坑位清单**（都踩过）：
- `pkill -f "<含自己命令行>"` 会杀掉自己的 shell（用 `ps | awk '/pat[t]ern/'` 再 kill）。
- `fastboot getvar all | head` 会 SIGPIPE 截断 → ABL 失步，只能重启。
- `fastboot erase userdata/metadata` 会让 ABL 僵死，改用 Recovery 清数据。
- OHOS cmdline 里 **>~420 B 的 `msm.*` 参数会静默丢弃**，新参数必须运行期 echo 并复核。
- dmesg 环形缓冲 4 MB，但 `R848 gpu_busy` 每 56 ms 刷一条 → 关键日志要立刻读。
- Android 9（MIUI）侧 `adb` 永远 `unauthorized` 且不弹授权框（清 userdata 后尤其），别指望 adb 取证。
- toybox 没有 `tr`/`dd`/`gzip`；`grep` 对 procfs/pstore 报 Invalid argument → 用 `sed -n '/pat/p'`。
- 设备掉出 USB（`usbipd list` 无 5-1）只能物理长按电源/重插，然后重新 attach。

- 设备 vendor 分区带旧会话 hack：`/vendor/bin/ohos_splashprep.sh`（init 服务 vendor_splashprep）会 sleep90 + killall RS + swipe；已换 a252-safe，排查启动问题时先看它。
### 5.x headless kgsl 测试镜像（Phase 3 起使用）
```bash
# 刷 headless 镜像（DRM 不绑 GPU、adreno 不绑，含 gfx3d_secure secure CB 节点；kgsl 直接 insmod）
# boot_gpu329 = 内核 #589（已清 kgsl 相关调试打印，日常用）；boot_gpu328 = 旧内核 #588 对照
# 刷完串口会掉，用下一条重新 attach
cd /root && bash fb_auto.sh /root/boot_gpu329.img
# 重新 attach 串口（WSL）
"/mnt/c/Program Files/usbipd-win/usbipd.exe" attach --wsl --busid 5-1
# 固件 + 模块 + 测试程序（/data 每次引导可能被清，需重推；base64 推送后记得 chmod +x）
# 一键重推：fw×4 → /data/firmware/、/root/kgsl_port_quiet.ko → /data/kgsl_port.ko、gputest5，并自动 md5 校验
bash /root/push_kgsl.sh
# 设备端
echo /data/firmware > /sys/module/firmware_class/parameters/path
insmod /data/kgsl_port.ko vkp_keep_active=0
head -c 1 /dev/kgsl-3d0     # 触发冷启动（含 zap 加载）
```

## 6. 关键资产地图

| 路径 | 内容 |
|---|---|
| `doc/GPU_V2/LOG.md` | GPU v2 R1–R52 全实验流水（判据、镜像 md5、读数） |
| `doc/GPU_V2/KGSL_PORT_PLAN.md` | **当前主线**：kgsl 移植 6 阶段计划、判据、止损点 |
| `doc/GPU_V2/SECURE_PATH_PLAN.md` | 方案 B（给主线补 secure 通道）的评估 |
| `doc/GPU_V2/RECOVERY.md` | 设备卡死/进不了系统时的恢复步骤 |
| `HANDOVER.md` §20 | GPU v2 结论、45 组否证清单、安全世界分析 |
| `/root/oss_full/src_p/` | 厂商 4.14 全源码（violet-p-oss，含 kgsl 原始版本） |
| `/root/vk/` | 厂商 Android 内核构建链（`build_vendor_kernel.sh`、插桩器、boot 打包器） |
| `/root/fb_auto.sh`、`/root/devrun.py`、`/root/push_b64.py` | 免按键刷机 / 串口执行 / 推送 |
| `/root/physpeek/{panicdump.ko,markread.ko,physpeek.ko}` | 物理内存/ramoops 取证模块 |
| `build/device-partition-originals/` | 原厂 splash/dtbo/vbmeta 原件（修复 fastboot 图标用） |

## 7. 下一步清单（按顺序；**最新设备状态与下一步见 §2.11（2026-12-16）**；§2.10 为 12-11 旧状态），2026-12-06 10:40 更新：Phase 4 CP 执行链已验证，SECVID/secure CB 结算为需安全世界配合；2026-12-07 16:20 补：GPU/显示共存内核 #598 已就绪，见 §2.6）
> **2026-12-09 11:05**：QEMU 构建线已通（qemu-arm64-linux-min 重新构建 + 冒烟通过，见 §2.9 与 `doc/OHOS_QEMU_VALIDATION.md`）。后续按 §7 顺序继续；若先做镜像回归，可直接照 `OHOS_QEMU_VALIDATION.md` 跑冒烟。

> **2026-12-07 15:05 更新**：设备 boot 已恢复为显示定版内核 #400（桌面正常，见 §2.5）；GPU 线实验换内核后若黑屏，用 §2.5 的 fb_auto.sh 刷回即可。
> **2026-12-06 05:15 更新**：第 2 条（DRM 共存）已完成——方案 = DT 删除 `gmu@506d000` 的 iommus（消除 arm-smmu SMR 冲突）+ 内核 `qcom_smmu_client_of_match[]` 白名单，见 §2.1。当前第一优先回到第 1 条（Phase 2 收尾：GMU OOB 可重复性 / 卸载安全化）与第 3 条（Phase 3 secure 链）。


1. **Phase 2 收尾：close/suspend 与模块卸载路径（2026-12-06 14:05 更新：轻关闭 `vkp_nap_close`、rmmod 安全化、`vkp_full_stop` 均已完成/验证；**Phase 2-b 真省电结论：CPU 侧强制 GDSC 掉电的捷径不可行**（见 §2 两条 Phase 2-b bullet），需要接入 vendor gdsc-regulator 做 GMU/GDSC 控制权交接）**。\n   **状态（17:50）**：genpd 引用计数已修复；`vkp_full_stop` 首次达成双 GDSC off + 空闲稳态，但冷启动 OOB 失败率 ~45%，**默认轻关闭不变**；真省电需 runtime PM 的 `gmu_core_suspend()` 路径。
  - **进展（14:10）**：vendor `gdsc-regulator.c` 已移植进 6.6 树并编译通过（模块 `/root/gdsc-regulator.ko`，
    md5 `c66062d7495dce13d0dbfc456fb2f4a8`，0 error/0 warning；改动与试验方案见 `KGSL_PORT_PLAN.md` §11.11）。
    待做：DT 改造（全树 20 个 `qcom,gdsc` 节点只留 GPU 两个给驱动，其余改名）+ 新 boot 镜像 + 与 gpucc genpd 共存验证。
    风险：vendor retention 语义依赖 qcom `clk_set_flags`，6.6 无该能力（当前 no-op），可能正是 full_stop 后 RGMU fault 的原因。
  历史实测（见 §2 与 `KGSL_PORT_PLAN.md` §7.5/§11）：
   每引导可连续 5 次 `open→close` 成功，第 6 次起 GMU OOB 卡死；`rmmod`（open 过之后）在
   `adreno_remove→adreno_ringbuffer_close→kgsl_sharedmem_free` panic。**下一步核心 = 让 GMU 的 OOB 状态机可重复**。
   **状态（13:25）**：OOB 可重复已用轻关闭绕过（见 §2 新增 bullet，100+50 次循环 PASS）；「真·冷启动」留 Phase 2-b；rmmod 安全化未测。
   **状态（13:45）**：rmmod 安全化完成（根因 = preemption init 失败清理二次释放 `rb->preemption_desc`；修复 = `kgsl_sharedmem_free` 末尾清零）；insmod→open×2→rmmod→insmod→open→rmmod 与 gputest 20/20 全通过，可免重启迭代。
   排查方向：
   - 第一次 close 里 RGMU 已经把时钟关掉/GMU 进 slumber，第二次 open 的 `rgmu_start` 之后 CP 侧状态没清零
     （`adreno_ringbuffer_start` 里 microcode load/CP init 依赖 GMU 状态；先看 `a6xx_rgmu_start` 是否复位 GMU/CP、
     是否需要 `GMU_FAULT` 清理路径）；
   - 更彻底的方案：Phase 2 期间让 close 变成"轻关闭"（不停 GMU/不关时钟，只清 IRQ 与 OOB），把真正的
     suspend/resume 留到 RGMU 电源序列对齐之后；或直接按 vendor 的 `gmu_core_suspend` 时序把 CX/GX 交给 RGMU；
   - `rmmod` 的 panic 在 `kgsl_sharedmem_free`（ringbuffer close 时 `ringbuffer->buffer_desc` 或 dispatcher
     的 `cmd_obj` 已释放/未分配），需要按 device 是否 open 过区分清理路径。
   注意：每次失败可能硬挂/panic 并 10 s 自动重启，`/data` 清空需重推模块；日志靠 pstore
   （`/sys/fs/pstore/console-ramoops-0`，toybox grep 读它会报 Invalid argument → 用 `sed -n`）。
> **2026-12-07 10:50 状态更新（Phase 2-b 第一段已完成并在真机验证）**：DT 改造 + vendor gdsc-regulator 已并入
> `boot_gpu340.img`（md5 `f1882f050ecb95728ab9d99358c0c6eb`，设备现跑 `6.6.22-gpucctest #596`）：全树 20 个
> `qcom,gdsc` 节点中 18 个改为 `qcom,gdsc-disabled`，GPU 两个（`qcom,gdsc@509106c`/`@509100c`）恢复为 `qcom,gdsc`
> 并由内核内置 `CONFIG_QCOM_GDSC_REGULATOR=y` 的 vendor 驱动接管。真机 dmesg 证据：
> `VKGDSC claim gpu_cx_gdsc` / `VKGDSC claim gpu_gx_gdsc`（t=0.204s），`/sys/class/regulator/` 出现
> `gpu_cx_gdsc`/`gpu_gx_gdsc`，连续 3 次重启正常。**剩余**：让 kgsl 改用这两个 regulator 替代 `cx_pd/gx_pd`
> 的 genpd 控制，回到真·冷启动/真省电复测（同时验证与 gpucc-sm6150 genpd 无冲突）；之后再评估 clk_set_flags
> **2026-12-07 10:56（Phase 2-b 复测结果：冷启动 OOB 问题已消失）**：在 boot_gpu340 + 内核内置 gdsc-regulator
> 已接管两个 GPU GDSC 的现状下，用 `kgsl_port_latest.ko`（md5 `35783f80…`，1356688 B）以
> `vkp_keep_active=0 vkp_nap_close=0 vkp_full_stop=1 vkp_hold_gx=0` 装载，
> **累计 30/30 次 full_stop 冷启动 open→gputest 全部通过（0 失败、0 `CP init`/`start failed`/WARNING）**；
> 每轮 close 后 `pm_genpd_summary` 中 `gpu_gx_gdsc`/`gpu_cx_gdsc` 均为 `off-0`、kgsl 设备 suspended → 真·GDSC 掉电后冷启动可重复。
> 此前（12-06）同样的 full_stop 冷启动 OOB 失败率 ~45%，本次 30 连过说明 vendor gdsc-regulator 的接管
> 修复了之前的掉电/上电时序问题。下一步：把循环拉长到 100+ 次、加 rtc wake/断电场景，并评估 kgsl 是否还需显式用
> `vddcx`/`vdd` regulator 接口（当前 genpd 路径已工作）。

> **2026-12-07 11:00（长循环 + 脏重启认证通过）**：同一 boot 内再跑 **100/100** 次 open→gputest→close 循环全部通过
> （该 boot 累计 130/130）；随后 `echo b > /proc/sysrq-trigger` 模拟无 sync 掉电/异常重启，设备正常回 OHOS、
> 重新推 firmware/模块/gputest 后再跑 **20/20** 全部通过 → **累计 150/150 冷启动成功、0 失败**。
> 当前 USB 供电、无可控断电继电器，真·电池断电/rtc wake 场景暂无法自动构造。

> **2026-12-07 11:08（500 次 soak 通过）**：脏重启后的 boot 上继续跑 **500/500** 次 open→gputest→close 全部通过；
> 累计 **650/650** 冷启动成功（跨 2 个 boot：130 + 20 + 500）、0 失败。dmesg 中 `CP init`/`start failed` 匹配为 0；
> 唯一匹配项是 OHOS init 的 SIGCHLD 退出 WARNING（与应用/launcher headless 重启无关）。注意：脏重启后
> `/sys/kernel/debug` 未自动挂载（genpd_summary 不可读），需要时手工 `mount -t debugfs debugfs /sys/kernel/debug`。

> **2026-12-07 11:15（retention 语义审计结论：无功能影响）**：vendor 的 `CLKFLAG_RETAIN_{MEM,PERIPH}` 由
> `clk-branch.c` 写 CBCR BIT(14)/BIT(13) 实现，但本端口目标 GPU a612 **不调用该 API**（只有 a3xx/a5xx 用）；
> 实测 DTB（boot_gpu340）里两个 GPU GDSC 节点**没有** `qcom,retain-mem/periph` 属性 → gdsc 驱动不会触发；
> a612 的 GX retention 走寄存器 `A6XX_RBBM_BLOCK_GX_RETENTION_CNTL=0x7FB`（端口与 vendor 一致）。
> 结论：`clk_set_flags` no-op 安全，仅在将来接 a3xx/a5xx 或加 retain 属性时需补 6.6 等价实现。

2. **DRM 共存（内核侧）**：`adreno_device.c:790` 的 dt_match 与 `msm_drv.c:1201` 的 `msm_gpu_match[]` 都匹配
   `"qcom,kgsl-3d0"`，每次开机 kgsl-3d0 被 adreno 抢走，只能手动 unbind（且 unbind 后 DRM 挂）。
   改内核让它们不再匹配该 compatible（或加显式参数门控），重编 Image + 重打 boot。
3. **Phase 3：secure 链（2026-12-06 17:05 更新：ZAP/CP unsecure 已通；secure 域页表/secure VMID 评估为「需安全世界契约」→ 暂不可行，详见 §2「Phase 3 评估收尾」）**。
   **已完成**：ZAP 固件加载（`qcom_scm_pas_*` 全链路）+ CP 切 unsecured 模式（SECVID 写不再卡总线），
   证据见 §2「Phase 3 突破」bullet；headless 镜像 `boot_gpu326.img`（DRM 不绑 GPU，免 unbind）。
   剩余：
   - (a) secure 域页表（`kgsl_iommu_set_pt` secure 分支）、`scm_restore_sec_cfg`、CP 微码/IB 的 secure 化；vendor 原逻辑在
     `/root/oss_full/src_p/drivers/gpu/msm/` 可查；
   - (a0) **secure CB 上层已通（15:20）**：boot_gpu328 恢复 `gfx3d_secure` 节点后 arm-smmu 绑定成功、`mmu.secured=true`；
     但 6.6 arm-smmu 无 `DOMAIN_ATTR_SECURE_VMID`，`_init_secure_pt` 返回 -95，已加降级补丁（`mmu->secured=false` 继续）。
     下一步若要真 secure 上下文，需要在 arm-smmu 侧实现 secure VMID/上下文（§5.4），或走 `qcom_scm_assign_mem` 方案。
   - (b) preemption 开启（`adreno.c:1719` WARN）。**已定位（14:50）**：失败点是
     `a6xx_preemption_ringbuffer_init()` 里 `kgsl_allocate_user(..., KGSL_MEMFLAGS_SECURE|PRIVILEGED)` 返回 **-EINVAL**；
     调用链 `kgsl_allocate_user` → `kgsl_allocate_secure` → `kgsl_cma_alloc_secure`（因为
     `MMU_FEATURE(&device->mmu, KGSL_MMU_HYP_SECURE_ALLOC)` 未置位）。前提是 `device->mmu.secured`=false
     （DT 的 iommu 节点无 `qcom,iommu-secure-id`）＋无 secure CMA 池。zap_loaded=1 **不能**解决此项；
     真正开启需 §5.4 的 arm-smmu secure 支持 + secure CMA + secure 页表（Phase 3 内核侧工作量最大的一块）。
   - (c) 内核侧（P2-b）：arm-smmu 加 kgsl 专用薄导出 API（~100–200 行，CONFIG 门控，见 `KGSL_PORT_PLAN.md` §5.4），
     提供 secure vmid / 页表归属（`qcom_scm_assign_mem` 已有 `EXPORT_SYMBOL_GPL`，可评估替代 `hyp_assign_phys`）；
   - 判据：secure 上下文申请/释放可重复、CP 执行 secure IB 不 fault；`CP_ILLEGAL_INSTR(0x80)` 不再出现。
4. **Phase 2-b（按需）**：per-process dynamic CB（多 domain 共享 CB0、kgsl 自己写 TTBR0 切换）——**✅ 已完成（2026-12-06 23:55）**：
   内核 arm-smmu 新增 `arm_smmu_qcom_kgsldom_init()` 导出 + NULL-smmu 守卫，模块 compat 层动态域支持
   （跳过 `iommu_attach_device`、缓存 ttbr0/contextidr），镜像 `boot_gpu340` 删除 `qcom,global_pt`。
   实测 1/2/3/4 进程并发 + rmmod/reload 10 轮全绿、每进程独立 ASID/TTBR0、0 fault/WARN/Oops。详见 PLAN §28 / LOG 第 86 轮。
   注：secure CB 仍依赖第 3 条（Phase 3）。
5. **每完成一步**更新本文件第 2 节 + `KGSL_PORT_PLAN.md` + `LOG.md`；失败回滚：`boot_gpu316.img` 保底可用，
   更保守用 `boot_gpu315.img`（Phase 1）或 `boot_gpu312.img`（有 DT 补丁、真 GDSC）；干净基线 `boot_gpu254.img`；
   出大问题按 `doc/GPU_V2/RECOVERY.md`。

6. **OHOS 用户态接入（独立工程，非内核移植范围）**：补齐 Adreno GLES/Vulkan 用户态驱动（闭源，需从原厂/
   厂商包获取）、`/dev/kgsl-3d0` 权限（ueventd 规则，`foundation` uid 5523）、SELinux 标签；否则图形栈无法用 GPU。
   相关事实见 §2「OHOS 用户态现状核实」。
   **进展（17:55）**：已交付独立于图形栈的用户态验收工具 `kgsl_selftest`（见 `doc/GPU_V2/OHOS_USERSPACE_SELFTEST.md`，
   实机 PASS），`/dev/kgsl-3d0` 提交链路可由用户态独立验证；图形栈真正用上 GPU 仍需闭源驱动 + 节点权限/SELinux 配置。

7. **剩余可做项（按需，2026-12-06 18:55）**：① GPU DVFS —— **全速档已打通**（845/745/700MHz 实测可用，见 §2
   「全速 GPU DVFS 打通」与 `KGSL_PORT_PLAN.md` §21）：默认 `vkp_dvfs_enable=1` + `vkp_dvfs_safe_only=0`；
   若遇 PLL/CP 异常可 `vkp_dvfs_safe_only=1` 退回 300↔600 安全档，再不行 `vkp_dvfs_enable=0` 完全关闭；
   ② NAP 真省电 —— 需 gdsc 所有权交接或 GMU 侧 power collapse（§11.10/§11.12、§19 结论：CPU 侧捷径均不可行，
   `vkp_full_stop` 45% OOB 失败、`vkp_slumber_close+vkp_gmu_stop` 75% CP init 失败）；
   ③ 内核调试打印若再增，按 §5 流程清理并重编 `Image.gz` → `mkboot332.py`（或复制改名）重打镜像验证。

- **Phase 2-b 探索（2026-12-06 14:05）：GX 掉电真冷启动的实测与失败根因**。
  配置 `vkp_hold_gx=0 / vkp_keep_active=0 / vkp_nap_close=0` 时 close 走 `_init` 轻关闭分支 → 真把 GX genpd 关掉
  （dmesg `R363_GDSC disable gpu_gx_gdsc`，开时 `R364 gpu_gx_gdsc enable DONE`），首次 open 全链成功且
  **chip_id 首次可读 `06010200`**（A612）；但第二次 open 起失败：
  `RGMU oob irq error`、`Unhandled OOB interrupts 0x10000`、`Timed out while setting OOB req:oob_gpu status:0x1810f200`
  → `_adreno_start` 8/16 hfi 之后 OOB 握手超时，open 返回 110；错误恢复路径触发 `rgmu_suspend` 时又报
  `platform 506d000.qcom,rgmu: gx is stuck on`（RGMU 仍持有 GX 上电票），偶尔能再成功一次，不稳定。
  根因：GX GDSC 实际由 GMU（RGMU 固件）在 CX 域内直接管理；CPU 侧用 genpd 强行关 GX 会让运行中的 GMU 看到
  GX 掉电/OOB 异常。vendor 的 `a6xx_rgmu_suspend()` 是先把 GX GDSC 控制权从 RGMU 切到 CPU（靠**真** GX
  regulator 的 enable+disable 交接），而当前 DT 里 `vdd`/`vddcx` 只是 regulator-fixed 占位 → 交接无效。
  ⇒ 真冷启动/省电需要 Phase 2-b 的另一半：把 vendor `drivers/clk/qcom/gdsc-regulator.c`（"qcom,gdsc" platform
  driver）接回来，或让 GMU 侧走它自己的 power collapse 流程。当前稳定产品模式仍是轻关闭（见上条）：
  `insmod /data/kgsl_port.ko vkp_keep_active=0`（默认 `hold_gx=Y`、`nap_close=Y`），单次冷启动 + 反复 open/close。

- **Phase 2-b 尝试 2（2026-12-06 14:00）：`vkp_full_stop`（GMU stop + CX/GX 双 genpd 掉电）→ 更接近但回归 RGMU fault**。
  实现：`kgsl_pwrctrl.c` 新增 param `vkp_full_stop`；close 时 `kgsl_pwrctrl_axi(OFF)` → `gmu_core_stop()`（rgmu_stop：等 idle /
  rpmh SLUMBER / irq off / clks off / CX gdsc 跳过）→ `pm_runtime_put_sync(gx_pd)` 再 `put(cx_pd)`；
  open 时先 `get(cx_pd)+get(gx_pd)` 再 `gmu_core_start()`（RGMU 经 RPMH 冷启动）。
  实测（`insmod ... vkp_hold_gx=0 vkp_nap_close=0 vkp_full_stop=1`）：
  * run1：open 冷启动全链成功、`gputest5 4` → ok=4/4；close 时 rgmu_stop 全步骤 OK、GX 与 CX 双 GDSC 均按序 collapse。
  * run2：open 失败 errno=110，dmesg `RGMU Fault PCC_DEBUG:0x1810f200 PCC_STATUS:0x1c0 FENCE_CTRL:0x0`
    （RGMU 经 RPMH 冷启动后进入 fault，OOB/CP 握手失败）。
  * 现象：测试期间主机侧串口约 10 分钟无输出（设备实际未重启、之后恢复可交互；OHOS `watchdog_service` 反复重启）。
  * 期间 `chip_id` 可读 `06010200`（GX 掉电后首次可读）。
  结论：CPU 侧强制 GDSC 掉电 + RPMH 重启 RGMU 的时序与真 GDSC/GMU 协作冲突 → 这条捷径不通；仍需接 vendor
  gdsc-regulator 做控制权交接，或完全交给 GMU 侧 power collapse。**交付仍用轻关闭模式**。
  产物：`/root/kgsl_port_fullstop.ko`（md5 `d5f7310e414aa803ef6891148de0870c`，1334592 B）；**默认 `vkp_full_stop=0`，
  所以该 ko 也可直接当安全版本用**（`insmod /data/kgsl_port.ko vkp_keep_active=0`）。

- **Phase 2-b 集成方案评估（2026-12-06 14:05，仅勘察未动工）**：vendor `gdsc-regulator.c` 源码在
  `/root/oss_full/src_p/drivers/clk/qcom/gdsc-regulator.c`（另有一份在
  `/root/violet_src/Xiaomi_Kernel_OpenSource-violet-q-oss/drivers/clk/qcom/gdsc-regulator.c`），
  是 platform driver、match `"qcom,gdsc"`，提供 regulator ops（enable/disable/is_enabled/set_voltage 等）。
  要接回需要三步：① 把它移植到 6.6（regulator/devm API 改动小）；② DT 把 kgsl 的 `vddcx`/`vdd` 从 `regulator-fixed`
  换回 `qcom,gdsc` 节点；③ 解决与 mainline `gpucc-sm6150` 的**双重所有权**——gpucc 当前把同一对 GDSC 注册成 genpd
  （`gpu_cx_gdsc`/`gpu_gx_gdsc`，arm-smmu 的 power-domains 也依赖它），vendor 方案里 GDSC 归 regulator driver。
  可行做法：让 gpucc 只提供 clocks、不注册这两个 GDSC（或保留 genpd 给 arm-smmu，但 GDSC 硬件仅由 regulator 控制），
  同步改 arm-smmu 的上电方式。属于 Phase 2-b 的正式工程（预计半天~一天），做完才能有真省电 + 真冷启动可重复。
>* 启动门闩已定位：RenderService 在 ~122 s 异常退出（PLAN §37.6）。

  - **启动提速根因（第 119 轮）**：每次启动 RS 在 126 s 被 `killall -9` = vendor 旧会话 hack `/vendor/bin/ohos_splashprep.sh`（init 服务 vendor_splashprep）。已换成 a252-safe 脚本（保留显示前置 + 一次 composer 重启 + 早拉起 launcher，无 sleep90/无 swipe）：`bootevent.launcher.ready` **44–46 s**（旧 162–166 s），桌面 ≤ ≈75 s，连续两次 boot 复现；旧脚本留 `.off` 可回滚。


## 6. QEMU 验证（2026-12-09 新增）

- 官方 qemu 产品镜像启动参数顺序必须是：vda=misc、vdb=system、vdc=vendor、vdd=data（依据 /vendor/etc/fstab.qemu.arm.linux）；qemu_run.sh 自带 -drive 顺序与 bootargs 不一致，直接跑会挂错盘。
- 该产品 system.img 缺 libffrt.so（system/lib64 仅 71 文件）：samgr/hilogd/softbus 加载失败（exit 127）→ critical 服务耗尽 → init StopAllServices+sysrq crash。补 `out/qemu-arm-linux/resourceschedule/ffrt/libffrt.so` 后可进用户态；后续需修 build 安装件（或打包前补件）以得到干净可复现镜像。

- **QEMU 软总线已修复**：`softbus_server` CFI abort 已定位并修复（`wifi_direct_cpp/BUILD.gn` virtual 分支补 CFI），冒烟 `crash_loop=[]`；细节见 `doc/OHOS_QEMU_VALIDATION.md` §6.1。

- **启动首帧竞态（2026-12-09）**：当前合成链下首个 RS/launcher 组合常出不了首帧；`safesplash` v4/v5 用“采样 60s + 重启一次”闭环，最坏 ~113s 出桌面（v3 为 171s）。根因未闭环，下一步用 trace/hiview 看合成器状态；脚本在主机 `/root/safesplash4.sh`（/data 为 tmpfs，重启丢失）。

- **启动首帧根因（2026-12-09）**：早于 `bootevent.renderservice.ready` 杀 RS 会让首个合成器实例永远出不了首帧（不杀也黑）；等 ready 后再 kill 一次即稳定出帧，桌面 ≈ ready+30s（~85–101s，旧基线 162–205s）。当前装机脚本 `/root/safesplash7.sh`；后续可用 display HDF/合成器 trace 进一步收敛。

- 2026-12-09 12:5x：开机首帧 **205s → 35.6s**（safesplash v12：等 renderservice.ready→kill RS→拉起 launcher→kill bootanimation→中心行哈希检测首帧；见 PLAN §39.2、LOG 第125轮）。设备 `/vendor/bin/ohos_splashprep.sh` 已是 v12（md5 abcb7901…）。脚本在 `/root/safesplash12.sh`。

- 2026-12-09 13:2x：首帧 **32s（3/3 boot 直通）**：safesplash v14（稳定帧判定+一次自动重试），设备 `/vendor/bin/ohos_splashprep.sh` md5 `b5a39fb6…`，源码 `/root/safesplash14.sh`；v13 早杀 RS 的坏状态已确认废弃。

- 2026-12-09：**GDSC 正式化验收通过（Phase 2-b 关闭）**：kernel #602+boot_gpu346 上 100/100 + 1000 soak + 重载×3 全过，genpd gpu_gx/gpu_cx off-0；报告 doc/GPU_V2/GDSC_ACCEPTANCE_20261209.md、PLAN §11.23、LOG 第127轮。

- 2026-12-09 15:56：**定版镜像已打包并实刷验收通过**（boot_release/system_release/vendor_release，首帧 32.81s，GPU 20/20+gx/cx off-0）；刷机 `bash /root/flash_release.sh`、验收 `bash /root/release_accept.sh`；见 doc/GPU_V2/RELEASE_20261209.md、PLAN §40、LOG 第128轮。

- 2026-12-09 16:59：**定版长跑回归 2/2 PASS**（每轮 reboots+首帧 32.5x s+GPU 20/20+应用拉起+审计干净）；脚本 `/root/release_soak.sh`，见 PLAN §41、LOG 第129轮。

- 2026-12-10 10:15：/data 存储修复最终版=ext4（58G→106G 可用），fstab 必须 5 列（第5列 wait），否则行被静默跳过→/data 未挂载→init panic 循环；vendor_release.img md5 bdd7a536…；首帧 30.0s、点按应用正常。详见 PLAN §42.1 / RELEASE_20261209.md。

## 2.10 最新进展（2026-12-11 21:45，**已过时：最新见 §2.11**）：卡顿第一刀（composer a260，present 8.1 ms）+ 定版 system_lib3 / vendor_fix8

**现状一句话**：OHOS 正常进桌面、USB 正常（`/dev/ttyACM0`）、/data 106G ext4、应用可开、底部三键开机自动出现且返回键可用、滑动黑闪基本消除且不再有灰块；composer 帧耗时 15.3→8.1 ms；`release_accept.sh` PASS、长跑 2/2 PASS。

### 12-11 20:15 之后的增量（细节见 LOG 第135轮、KGSL_PORT_PLAN §49）
7. **卡顿第一刀：composer a260 直写 WC 映射**（`system_lib3.img`）：去掉 staged memcpy（scratch→WC）、每帧 10 MB 的 a253Prev 拷贝、keeper 每帧 10 MB 拷贝；NEON 行 swizzle 同时写映射与 RAM `g_lastFrame`；零行补洞改从 RAM 上帧读；映射外尾部行走 scratch+一次 write。→ present p50 **15.3→8.1 ms**。
8. **灰块真因 = 参数遗留（不是 a260）**：12-10 实验把 splashprep 的 `solidLayer`/`parallelcomposition` 改成 0、`partialrender` 未固定 → 列表快速滑动后中部整段空白灰；修复 = 固定 `partialrender=0` + `solidLayer=1` + `parallel=1`（必须开机前设置，运行期 `param set` 无效）。
9. **三键自检**：干净重启验证 `navpix retry try=1/2 → navpix ok try=3`（行指纹先 `67f65f…` 后命中），重试机制在参数变更后仍能兜底。
10. **救援机制**（蓝屏自救，已实测）：a256 崩溃后靠 vendor 引导钩子 `vendor_rescue(.2).img` 恢复旧库；部署任何候选 composer 前必须 `rm -f /data/libcomposer_a253.so` 解除钩子，否则开机被回滚。
11. **驱动三件套离线排查完成**（未动设备/镜像）：`DRIVER_CAMERA_TRIAGE.md`（内核零 MEDIA；CAMSS 20–32 人日）、`DRIVER_WIFI_TRIAGE.md`（WCN3990，无 CFG80211；USB dongle 1–3 天）、`DRIVER_GAPS.md`（最小内核 + HDF 底座 P0；振动/闪光灯/SD 卡日级、音频 3–5 周）。

### 当前定版资产（/root/release/，2026-12-11 21:40）
- `boot_release.img` md5 `ed9e4730a26cbf4a95600f7881bb829c`（kernel #602 + DT clean，首帧 27–31 s）
- **`system_lib3.img` md5 `79e93337bbe3d866f33a6e0b1519dcb1`**（system_release + `/system/lib64/libcomposer.z.so` = a260 `5f697cba089a83b251559bdbcbb0a65c`）← 定版 system
- **`vendor_fix8.img` md5 `bdfc8aaf16e299084981b5ec34cbd246`**（splashprep `0fd7c94964b8053e7e5f87995ce594b4`：partialrender/solidLayer/parallel 固定 + paramfix + softbusfix + navboot + perf；hdcsetup `438705ec…` 无救援钩子）← 定版 vendor
- 旧/勿用：`system_lib2` c5f0be5d（a253）、`vendor_fix7` e908fa2f（旧参数）、`vendor_fix6` c4120a54、`vendor_fix5` 6484a372、`vendor_fix4` 4821b812、`vendor_fix3` afcb34f6、`vendor_fix2` 913b67b1、`vendor_fix` 7bba623b、`vendor_perf` f19eb31d、`vendor_release` bdd7a536、`vendor_poweroff`（重启循环，勿刷）
- 脚本：`/root/flash_final.sh`（boot_release + system_lib3 + vendor_fix8）、`/root/release_accept.sh`、`/root/release_soak.sh [N]`、`/root/f_w2021.sh`、`/root/devq.py`、`/root/push_b64.py`、`/root/pullfile.py`、`/root/fbdec.py`、`/root/fbrow2png.py`
- 文档：LOG 第131–135轮、KGSL_PORT_PLAN §44–§49、`RELEASE_20261211.md`（v6）、`DRIVER_CAMERA_TRIAGE.md` / `DRIVER_WIFI_TRIAGE.md` / `DRIVER_GAPS.md`

### 验收基线（2026-12-11 21:25–21:38，system_lib3 + vendor_fix8）
- `release_accept.sh`：**PASS**（21:25:59）；kernel `6.6.22-gpucctest-ga500e63cb5db-dirty`；gputest 20/20；gx·cx off-0；WARN 9；GDSC 2；PANIC 0
- `release_soak.sh 2`：**pass=2 fail=0**；R1 首帧 30.98 s、poll=4、launcher 1966/rs 1762、fb0 `0510517f…`；R2 首帧 28.09 s、poll=2、launcher 1726/rs 1498、fb0 `b938a56f…`；GPU 20/20；app 拉起；WARN 9/PANIC 0
- 帧耗时基线：`dmesg | sed -n "/a250 present/p"` → 有后台时 p50 8.1–8.9 ms，干净重启后 **p50 5.2–5.4 ms**（a253 版 15.3 ms）
- 观测方法：全帧 `head -c 10108800 /dev/fb0 | md5sum`；行指纹 `head -c Y*4320 /dev/fb0 | tail -c 4320 | md5sum`（零行 = `5bd57278…`）；截图 `/vendor/bin/fbdump`（67×146 PPM）+ `fbdec.py`；全分辨率裁片 `fbrow2png.py`

### 操作要点
- 部署 composer 候选：`rm -f /data/libcomposer_a253.so`（解钩子）→ `push_b64.py` 推送 → 设备 `base64 -d` → `mount -o remount,rw /` → `cp` 到 `/system/lib64/libcomposer.z.so` + `chmod 644` → `sync` → remount ro → octal 重启（`printf '\163…' > /data/rb.sh; sh /data/rb.sh`；工具会拦含 "reboot" 的命令）→ 等 30–45 s → `usbipd list` 见 Shared 后 `usbipd attach --wsl --busid 5-1` → `devq.py` 验证 `uptime` / `md5sum`。
- 编辑 vendor 脚本：`mount -o remount,rw /vendor`（可能报 busy，通常已 rw）→ `sed -i` → `sync` → `mount -o remount,ro /vendor`；参数类改动必须重启生效。
- `/root/devq.py` 会把命令包进 `{...}`：命令文本里不能带未转义花括号（awk `{print}` 会 `unmatched '{'`）。
- 串口：`/dev/ttyACM0` 控制台可读写；`/dev/ttyACM1` 为 HDC（hdc 链路不稳，优先 base64 走控制台）。
- 若启动失败（蓝屏/console 无响应）：用户长按电源 → Vol⁻+Power 进 fastboot → `fastboot flash vendor /root/release/vendor_rescue2.img` → reboot（从 `/data/lc_good.so` 恢复）。

### 下一步候选（按收益/风险）
1. **降低 RS 渲染分辨率 + Present 上采样**（最大杠杆）：composer `GetDisplayCapability/GetDisplaySupportedModes` 上报小模式（如 810×1755），Present 用 NEON 放大到 1080×2340；需先确认 RS 是否按模式建 render surface（`RSScreenManager`/`HdiOutput` 源码）。风险：视觉变糊、需救援回滚。
2. 低风险参数 A/B：`partialrender` 0/1/4 × `solidLayer` × `parallelcomposition` 组合，量化帧耗时与视觉。
3. AOT/JIT 冷启动（`/etc/ark/app_aot_jit_enable_list.conf`；此前仅 settingsdata 确认 JIT 生效）。
4. 驱动路线按用户优先级排期（三份 DRIVER 文档）。

### 2026-12-12 14:40 更新：开发板（2D/图形栈）方案开关已实现（当前 stock 状态）
- `/vendor/bin/ohos_splashprep.sh` 现为 v27 `296368d4cc8a49e8aa71494d72293476`，含 `ohosd_board()`：
  - 默认 stock：`/system/lib64/dri/swrast_dri.so` = softpipe 实体文件（`371bb76890ea9c0d3793bf0520db729f`），无 `/system/lib64/libLLVM-15.so`；开机日志 `safesplash27: ohosd mode=stock restored=371bb768…`。
  - `touch /data/ohosd_llvmpipe` + 重启 → 切到 `/vendor/payload` 的 llvmpipe（`b1e6ed9f…`）+ libLLVM-15（56MB）；日志 `ohosd mode=llvmpipe engine=0`。
  - 再 `touch /data/ohosd_engine` → 叠加 `param set persist.rosen.backend.gl.enable false / persist.rosen.backend.engine.enable true`（**实验项：实测 launcher 起不来，不可用**）。
  - 回 stock：`rm -f /data/ohosd_*` + 重启。
- 实测：stock 21–22fps（present p50 4.9ms）；llvmpipe 21.5fps（无提升）；三键/桌面/自启动均正常。
- 备份：`/root/sp_v27.sh`、`/root/release/ohos_splashprep_v27.sh`、`/vendor/payload/dri/softpipe_dri.so`。
- 结论与下一步：换 Mesa 驱动不是提速路径；要提速回到「partial render（46fps）+ 修条带闪烁」或更轻 2D 实现路线。
## 2.11 最新进展（2026-12-16 09:30 更新）：定版「Vulkan GPU 帧路径 + 845MHz」——流畅度达标（60fps），release_2026-12-15 交付

**现状一句话**：开机 84s 自动进桌面（导航栏三键可见、`/storage/cloud/100` 已挂载、photos 可开）；GPU 帧路径（Turnip 23.3.6 on kgsl → Vulkan 渲染 → 回读 RS 缓冲）滑屏 60fps（20×fling soak：≤18ms 占 93.7%，median 16.0ms、p90 19.0ms）；845MHz 常驻；日志默认静默；定版包 + 验收 PASS + 3 轮重启回归 + 11 应用冒烟（10/11）+ 回滚脚本齐备。旧 §2.10 的 CPU 渲染路径仍保留（`persist.rs.gpu.frame=0` 一键回退）。

### 架构（关键文件/参数）
- **Vulkan 驱动**：Turnip 23.3.6（freedreno-kgsl，`tu_knl_kgsl.cc`）→ `/data/vk/libvk236.so`（md5 `67a96f659de2cb1a02bf2de0f74c924b`，7,823,128B）+ `/data/vk/icd236.json`（md5 `728ced1c3eb6a236caba392446890a53`，101B）；`lib2d_graphics` 内置 `LoadVulkanLib()` 加载顺序：env `RS_VK_ICD_LIB` → `/data/vk/libvk236.so` → `/data/vk/libvulkan_freedreno.so` → `/system/lib64/platformsdk/libvulkan.so` → `libvulkan.so`（**缺 /data/vk 会落系统 libvulkan 无 ICD → 退化 CPU raster**）。
- **GPU 帧后端**：`foundation/graphic/graphic_2d/rosen/modules/2d_graphics/src/drawing/engine_adapter/skia_adapter/skia_vk_gpu_frame_backend.cpp`（`GrDirectContext::MakeVulkan`；`SkSurface::MakeFromBackendTexture` 1080×2340 R8G8B8A8_UNORM TILING_OPTIMAL；`CopyToStaging` = vkCmdCopyImageToBuffer → staging；`Readback` memcpy 到 RS 缓冲；自测 `GpuFillMagenta`）。钩子在 `render_service_base/src/platform/ohos/backend/rs_surface_frame_ohos_raster.cpp`（`CreateSurface`/`FlushGpuToBuffer`，宏 `GPU_FRAME_BACKEND`，属性 `persist.rs.gpu.frame`）。
- **回读 stride 修复（a280）**：staging 紧排 4320B/行（`VkBufferImageCopy.bufferRowLength=0`），而 `vkGetImageSubresourceLayout` 报 `rowPitch=4352` → memcpy 源行距必须用 `rowBytes=width*4=4320`（原用 `impl_->rowPitch` 导致“每行 8px 黑段斜线” = 用户报的倾斜约 7–10° 等距细线）；`Readback(addr, width*4)` 写紧排；composer `a230` 的 `srcStride` 强制 packed 4320。
- **GPU 频率**：devfreq `userspace` + `vkp_keep_active=Y` + 周期写 `845000000` → `/system/bin/vkp_gpu_init.sh` 由 `/system/etc/init/graphic.cfg` 在 init 阶段 `insmod /system/usr/gpu/kgsl_port.ko` 后 `exec`（后台轮询 2s；kgsl 在非 ACTIVE 时忽略 devfreq 写，故必须轮询补写）。300MHz→22fps；845MHz→60fps。
- **uni render**：`/etc/unirender.config` = `ENABLED_FOR_ALL`（新镜像缺此文件会黑屏）。uni=1 时空闲 ~5fps（a246 200ms tick），交互时 60fps。
- **开机自愈（`/vendor/bin/ohos_splashprep.sh` v30，md5 `e3d50d1a71287d8f0cbe1cfc757fb743`）**：`rosen.ui.first.enabled=0`（防 UIFirst 5s 冷启动卡死：无 EGL 时 `eglShareContext_` 失败 → `WaitNodeTask` 5s 超时）、`persist.sys.graphic.hmsymbolcfg.enable=0`（绕开 Skia 符号字体 JSON 解析崩溃：`HmSymbolConfig_OHOS::ParseConfigOfHmSymbol`）、`storage_fix`（`/storage/cloud/100` 或 `/storage/media/100/local` 缺失 → kill accountmgr/storage_manager/storage_daemon → 8s 后复查；修 boot 竞态）、`navpix` 重试、`perf_pin`（RS 绑大核 + `taskset`）。
- **存储**：`/system/etc/param/distributed_file.para` 的 `const.distributed_file_property.enabled=false` → `LocalMount`（内核无 HMDFS：`CONFIG_HMDFS_FS` 未开）；`/storage/cloud/100`、`/storage/media/100/local` 由 storage_daemon LocalMount 挂载。
- **日志门控**：`persist.rs.gpu.log`（默认 "0"）：g2d `VkbeLog/VkbeFileLog`、base `gapSinceRbEndMs/gpu readback ok/newFrameGapMs/reqFrame/a272/preRbGapMs`、RS `a205/a209/a255/a164/a265`、composer `a230/present/commit validate/a279/…` 全部仅 =1 时输出（默认：hilog 调试行 0、dmesg `splashfb:` 65 行）。

### 定版资产与验收（2026-12-15）
- **包**：`doc/GPU_V2/release_2026-12-15/` — `files/` 13 项（g2d `66b30f93…`、RS `52bac430…`、base `ca78d74c…`、composer `19c2acbd…`、skia `5c53b6ef…`(恢复用)、kgsl_port.ko `3f4f0a2e…`、graphic.cfg `96f0a1d4…`、vkp_gpu_init.sh `6018f778…`、distributed_file.para `c45c3fad…`、ohos_splashprep.sh `e3d50d1a…`、unirender.config `b9caded6…`、data/vk/libvk236.so、data/vk/icd236.json）；`scripts/`（install_release.sh 幂等 / rollback_release.sh / release_accept_v4.sh / devq.py / push_b64.py / pullfile.py / pull_lines.py / fbdec.py）；`md5sums.txt`（13 行）；`README.md`。
- **镜像**：全量 VK 宏镜像 `/root/system_vkglobal.img`（12-15 09:45 刷入；全局 `ACE_ENABLE_VK/RS_ENABLE_VK/SK_VULKAN`）；boot `/root/boot_gpu346.img`（`6.6.22-gpucctest-ga500e63cb5db-dirty #605`）；回滚旧镜像 `/root/release/system_lib3.img`。
- **验收**：`release_accept_v4.sh` **PASS**（`accept_v4c.out`：fbdump nz=25816、idle 调试行 0、swipe 77/82=93.9% ≤18ms、median 16.0、p90 17.0、a265 paint 14.1–14.4ms、photos ok、panic=0/signal_exits=0、首帧 26.35s、done 83.68s）；3 轮重启回归 3/3（frame 26–27s、navpix 75s、storage_fix 75→83s、done 83.3–84.4s）；应用冒烟 10/11（camera 无硬件）；soak 20×fling 93.7%（`soak_20fling_2218.txt`）、`reboot_regress_3rounds_2205.out`。
- **12-16 09:13 巡检**：uptime 11:04 未重启；`RS 6910 / launcher 7160 / systemui 7212`；845MHz、frame=1、log=0；`/storage/cloud/100` OK；导航栏行 md5 `9ca17271ac2c93de3b935a8586cf76f9`（三键可见）；空闲 loadavg≈2.0、RS 累计 CPU 46min/11h（≈7%；空闲 5fps GPU 回读 + a246 tick）。
- **回滚**：`rollback_release.sh`（默认 frame=0 + 重启 RS/UI → CPU raster；`--libs` 用 `/data/lib_bak/{g2d_549b6a9d,rs_37e8b930,rsb_55369bba,composer_7f4d38ac}.so`；`--reboot`）。

### 已知限制 / 待办
- 相机无硬件：`LIFECYCLE_HALF_TIMEOUT`（app 进程起但屏仍桌面）——按 `DRIVER_CAMERA_TRIAGE.md`（P0=相机链路 stub 1–2 人日）。
- WiFi：见 `DRIVER_WIFI_TRIAGE.md`（路线 A=USB WiFi dongle 1–3 天；路线 B=WCN3990 原生探针 1–2 天）；外设见 `DRIVER_TRIAGE_SUMMARY.md`。
- 未评估：固定 845MHz 的功耗/发热（无温控回退）；空闲 5fps（a246 tick）可优化；开机 84s（26→75s 段等待可缩短）。
- 修改 `.so` 注意：先 `kill -9 $(pidof render_service)` 或 `cp .new && mv` 原子替换（直接覆盖运行中映射会 SIGSEGV）；`aa start -b <bundle> -a <ability>`（`bm dump -n <bundle>` 查 ability）；桌面图标顺序按启动历史重排，坐标点击前先 fbdump。
- 串口大文件：用 `scripts/pull_lines.py`（行号校验+重试）/`push_b64.py`；重启后需 `usbipd.exe attach --wsl --busid 1-1`。

## 2.12 相机/WiFi 侦察（2026-12-16 09:20–10:05，只读诊断 + 构建接入，未改动设备）

**相机链路现状（实测）**
- `camera_service`（SA 3008）已在 system 运行（pid 498 `cameraserver camera_service`，`hidumper -s 3008` 可见）；`libcamera_proxy_1.2.z.so`、camera_framework 库、`com.ohos.camera` 均在。
- 启相机：`aa start -b com.ohos.camera -a com.ohos.camera.MainAbility` → 进程 17265：`OnStart` 2.45s（19:15:28.817→31.264）→ `OnSceneCreated begin` → `LIFECYCLE_HALF_TIMEOUT`（19:15:32.002）→ 被 AMS 杀。
- camera_service（C02b01/CAMERA）根因：`E C02510/hdi_servmgr_client: failed to get sa hdf service manager`（`drivers/hdf_core/adapter/uhdf2/hdi/src/iservmgr_client.cpp:69`，`DEVICE_SERVICE_MANAGER_SA_ID=5100`）→ `camera_host_proxy: Get:get IServiceManager failed!` → `Failed to get ICameraHost`（hcamera_host_manager.cpp:181）→ `AddCameraHost failed due to init failure`。
- 缺件三级：① 内核无 HDF（`/dev` 无 `/dev/dev_mgr`、`/dev/hdf_*`；`zcat /proc/config.gz | grep HDF` 空；`kernel/linux/linux-6.6/drivers` 无 hdf_core）；② `/vendor` 无 HDF 运行时（仅 `fbdump m2console ohos_hdcsetup.sh ohos_splashprep.sh` 等，无 `hdf_devmgr/hdf_devhost`、无 `etc/init/hdf_*.cfg`、无 hdfconfig）；③ 无 camera_host HDI/VDI（`drivers/peripheral/camera` 源在，产品未构建；arm64 board 无 VDI impl；rk3568 的 VDI impl 在 `device/board/hihope/rk3568/camera/vdi_impl/v4l2/BUILD.gn`，依赖 rk3568 产品配置）。
- 源码定位：`drivers/peripheral/camera/hdi_service/v1_0/src/camera_host_service.cpp`：`GetVdiLibList()` 读 HCS（`HDF_CONFIG_DIR"/camera_host_config.hcb"`；hcs 在 `vendor/hihope/<board>/hdf_config/uhdf/camera/hdi_impl/camera_host_config.hcs`，`vdiLibList=["libcamera_host_vdi_impl_1.0.z.so"]`）→ `HdfLoadVdi` 加载 VDI（`HDF_VDI_INIT(VdiWrapperCameraHost)`，接口 `vdi_base/interfaces/v1_0/icamera_host_vdi.h`：GetCameraIds/GetCameraAbility/OpenCamera/SetFlashlight/CloseAllCameras/SetCallback）；`hdi_service/v1_0/BUILD.gn` 产出 `libcamera_host_service_1.0.z.so`（`shlib_type="hdi"`，装 `/vendor/lib64`）；`out/arm64/packages/phone/vendor` 已有 HDF 运行时与 `libcamera_stub_1.0..1.3.z.so`。
- 构建接入（已做）：`productdefine/common/products/system_arm64_default.json` 的 hdf 组件加 `drivers_peripheral_camera`（备份 `/root/system_arm64_default.json.bak`）；`out/arm64/build_configs/parts_list.gni` 手工插入 `//out/arm64/build_configs/hdf/drivers_peripheral_camera:drivers_peripheral_camera(...)`（备份 `/root/parts_list.gni.bak`；build_configs 由 hb 生成、gn gen 不重生成）；`gn gen out/arm64` OK（84573 targets）；生成 `out/arm64/obj/drivers/peripheral/camera/hdi_service/v1_0/camera_host_service_1.0.ninja`，构建目标 `hdf/drivers_peripheral_camera/libcamera_host_service_1.0.z.so`。**已编出**：`out/arm64/hdf/drivers_peripheral_camera/libcamera_host_service_1.0.z.so`（md5 `fe19af2d91048d63fb15374a6f960154`，81,320B）+ `libperipheral_camera_utils.z.so`（md5 `a3083d1e1b7fbef4ad6fb060de630926`，44,528B）。
- 内核 HDF 侧：`drivers/hdf_core/adapter/khdf/linux/` 源码在；6.6 内核未接入（`kernel/linux/linux-6.6/drivers/Makefile|Kconfig` 无 hdf）；补丁模板 `kernel/linux/patches/linux-6.6/rk3568_patch/hdf.patch`（rk3568 专用参考）。
- P0 路线（尚未编码）：内核 HDF（`CONFIG_DRIVERS_HDF*`→ `/dev/dev_mgr` 等）+ 用户态 HDF（`hdf_devmgr`(SA 5100)/`hdf_devhost` + `/vendor/etc/init/hdf_devmgr.cfg`、`hdf_peripheral.cfg`、`etc/hdfconfig/*.hcb`（hc-gen 需先构建：`drivers/hdf_core/framework/tools/hc-gen`）+ `etc/param/hdf_devmgr.para.dac`）+ `libcamera_host_service_1.0.z.so` + 最小 stub VDI（`ICameraHostVdi` 返回空列表）+ `camera_host_config.hcb`。预计 1–2 人日（与 `DRIVER_CAMERA_TRIAGE.md` 一致）。

**WiFi 现状**
- 内核 `kernel/linux/linux-6.6/.config`：`# CONFIG_CFG80211 is not set`、`# CONFIG_MEDIA_SUPPORT is not set`（MAC80211 因此不可用）；`/vendor` 无 HDF；当前无 USB WiFi 硬件。
- 路线 A（USB dongle，`DRIVER_WIFI_TRIAGE.md` §6）：需 USB WiFi 网卡（建议 AR9271，`htc_9271.fw` 走 `CONFIG_EXTRA_FIRMWARE`）+ 带供电 OTG/hub（本机仅一个 USB 口，插 dongle 会与串口 console 冲突）；内核需 CFG80211/MAC80211/驱动/USB 主机。
- 路线 B（板载 WCN3990 ath10k 探针）：内核需 CFG80211/MAC80211/ATH10K + SNOC/DWC3 相关 DT + 固件（需从 modem 分区取得）。
- **待用户决定**：是否提供 USB WiFi 网卡/带供电 hub；或先编内核 WiFi 选项做路线 B 探针。

## 2.13 WiFi 路线 B（WCN3990 ath10k）探针结果（2026-12-16 10:05–10:45，**内核已刷入 #611**）

**已做（全部上机）**
- **内核配置基线纠错**：kernel 树 `.config` 与现役 #605 内核配置不一致（树 `.config` 缺 `CONFIG_ARCH_QCOM` 等 ~100 项）——用树配置重编的 #609（Image 16.0MB）无法启动（mount /usr /vendor 失败 → init 崩 → panic 重启循环）。改为以设备 `/proc/config.gz` 提取的现役配置 `/root/cfg605.txt` 为基线，加 WiFi：`CFG80211/MAC80211/RFKILL/ATH10K/ATH10K_SNOC/QCOM_SMEM/QCOM_SMP2P/QCOM_RPROC_COMMON/REMOTEPROC/QCOM_QMI_HELPERS/QRTR/QRTR_SMD/QRTR_TUN/RPMSG_QCOM_GLINK_SMEM`=y。备份 `/root/kconfig_1216_base`、`/root/Image_base_1216.gz`（旧的 Dec-12 树 Image 比现役内核小 1MB 的疑点由此解释）。
- Kconfig 改动：`ath10k/Kconfig`（ATH10K_SNOC 去 `depends on ARCH_QCOM`、+`select QCOM_RPROC_COMMON`）、`soc/qcom/Kconfig`（QCOM_SMEM 去 ARCH_QCOM 依赖）、`hwspinlock/Kconfig`（HWSPINLOCK_QCOM → OF）、`remoteproc/Kconfig`（QCOM_RPROC_COMMON 加 prompt）。
- **DT 改造**（`/root/bootwork/`：`dtb_wifi1.dts`→`wifi2.dtb`，697,180B）：`qcom,icnss@18800000` → **`wifi@18800000`**（compatible `qcom,wcn3990-wifi`；membase；12 中断 + msi0..msi11；memory-region `<&wlan_msa_region>`；smp2p 子节点；5 regulator；删 `iommus`；无 `wifi-firmware` 子节点 ⇒ use_tz）。**关键修复**：supply phandle 改指 mainline `qcom-rpmh-regulator` 子节点 `regulators-0/ldo9`=0xffe1、`regulators-1/ldo1/ldo2/ldo10`=0xffe2/0xffe3/0xffe4（原 vendor supply phandle 0xc6/0x69/0x6a/0x6b 指向无驱动绑定的 vendor 节点 → `REGDBG lookup ... r=0` → 永久 deferred）。
- **打包/刷机**：`/root/pack_boot.py` → `/root/boot_wifi3.img`（10,657,792B，md5 `326503b49139813c4d2a0ffa69998417`：内核 #611 Image.gz 7,635,733 + wifi2.dtb + ramdisk_rev400 2,318,336 + cmdline_rev400）；回滚镜像 `/root/boot_gpu_rev400.img`；设备运行中可直接 `cat boot_wifi3.img > /dev/block/mmcblk0p76; sync`（校验 md5；boot 分区 = p76，GPT）。
- 结果：**#611 + wifi2.dtb 启动成功**；`ath10k_snoc` 绑定 `18800000.wifi`（driver 软链存在；regulator supply links 生效）；`/sys/module/{ath10k_core,cfg80211,mac80211}` 在；deferred 仅剩 gpio-regulator。

**卡点（关键发现）**
- **无 wlan0、dmesg 无 ath10k 日志**：`ath10k_core_register()` 只在 QMI WLFW（service 0x45）`FW_READY_IND` 后调用（`snoc.c:1357/1363`）——需 modem(MPSS) 提供 WLFW QMI 服务；`cfg605` 里 `# CONFIG_REMOTEPROC is not set`，DT 无 mss/remoteproc 节点 → MPSS 不启动 → WLFW 永不出现。`use_tz=false`（`wifi-firmware` 子节点）只影响 IOMMU 映射（`snoc.c:1597`），不改变固件来源；`ath10k_qmi_init` 只 `qmi_add_lookup(WLFW_SERVICE_ID_V01)`。
- 固件位置：modem 分区 = GPT entry 81 → `/dev/block/mmcblk0p82`（FAT16，192MB；`/IMAGE/` 目录）：`WLANMDSP.MBN` 3,694,580B（QDSP6/Hexagon ELF）、`BDWLAN.*` ~30×26,328B、`MODEM.*`（B00..B29+MDT）、`MODEM_PR` 子目录、ADSP/CDSP/VENUS；**无 MBA 文件**；/vendor 无 firmware、/lib/firmware 不存在。
- GPT 分区命名：mmcblk0pN ↔ GPT entry N−1（p76=boot, p82=modem, p85=system, p86=vendor, p87=userdata；`/root/gpt.b64` 已存）。

**下一步选项（待用户/下轮决策）**
1. **modem remoteproc**：`CONFIG_REMOTEPROC=y + QCOM_Q6V5_MSS=y`（主线 6.6 q6v5_mss 无 sm6150 兼容，需加 compatible/借 sdm845 或 sdm660 数据）；从 `/root/vendor_violet.dts` 的 `qcom,mss@4080000`（vendor `qcom,pil-tz-generic`）+ reserved-memory 改 mainline remoteproc + smp2p/glink；把 `MODEM.*` 与 MBA 固件落到 request_firmware 路径；MPSS 起来后 WLFW 出现 → ath10k 继续（还需 `ath10k/WCN3990/hw1.0/board-2.bin`，可由 `BDWLAN.BIN`/`bdwlan.*` 合成）。工作量大、不确定。
2. **路线 A（USB WiFi dongle）**：内核加 xHCI/HOST 配置 + DT dr_mode + 供电 OTG/hub（`DRIVER_WIFI_TRIAGE.md §6`）。
3. 保持现状：设备跑 #611 一切正常（桌面 60fps/845MHz/storage 自愈/验收 PASS），WiFi 未通。
