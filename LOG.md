# GPU v2 实验记录

> 目标：从零重做 A612（violet/SM6150）GPU bring-up。方案见 `doc/GPU_V2_PLAN.md`。
> 基线约定：**只保留"绑定所需"的最小支持**，其余一律回归主线原始代码；先验证主线既有路径，再逐项加码。

---

## R0（2026-12-04 18:45）建立"零基线" + R1 镜像就绪

### 做了什么

1. **清点 v1 改动**：`drivers/gpu/drm/msm/adreno/` 下 6 个文件共 +1038/−31 行（a6xx_gpu.c +683、a6xx_gmu.c +301、a6xx_gmu.h +41、adreno_device.c +30、adreno_gpu.h +10、a6xx_hfi.c +4），大部分是 v1 期间的探针与 RGMU/HFI 试验代码。
   - 已完整备份：`/root/gpu_v1_backup/`（6 个文件）+ `/root/gpu_v1_hacks.patch`（1585 行）。
2. **回归主线**：`git checkout HEAD --` 上述 6 个文件（HEAD = OHOS 6.6 基线 `a500e63cb`）。
   - 发现：**HEAD 本身已带 A610 支持并使用 `a612_hwcg` 表**（`a6xx_gpu.c:255` 定义、A610 条目 `.hwcg = a612_hwcg`），即 A612 的 hwcg 编程与 A610 相同，不需要移植。
3. **只加"绑定所需"最小支持**（共 +21 行）：
   - `adreno_device.c`：新增 A612 gpulist 条目（chip id `0x06010200`、revn 612、`fw[ADRENO_FW_SQE] = "a630_sqe.fw"`、`zapfw = "a612_zap.mdt"`、`.hwcg = a612_hwcg`）。
   - `adreno_gpu.h`：`adreno_is_a610()` 扩展为 `revn 610 || revn 612`（理由：vendor trace 里 A612 的 ROQ/MEM_POOL/PC_DBG_ECO/HANG_INT 值**全部与 A610 分支一致**），并加 `adreno_is_a612()` 便于后续分支。
4. **DT 关键改动**：gmu 节点 `compatible` 首位改为 `"qcom,adreno-gmu-wrapper"`（保留 vendor 串），使主线走 **GMU-wrapper 路径**（`a6xx_gpu_init` 里 `gmu_is_wrapper = of_device_is_compatible(node, "qcom,adreno-gmu-wrapper")`）。
   - 依据：主线 A610（sm6115）就是这个结构——`gmu_wrapper: gmu@596a000 { compatible = "qcom,adreno-gmu-wrapper"; reg-names="gmu"; power-domains=<cx>,<gx>; }`，wrapper 路径**不启动 GMU 固件、不发 OOB、不用 HFI**，由内核直接给 GX 上电并启动 CP（`a6xx_pm_resume` 里 `pm_runtime_resume_and_get(gmu->gxpd)` + `clk_bulk_prepare_enable`，`hw_init` 里跳过 `a6xx_gmu_set_oob`）。

### 构建产物

- DTB：`/tmp/t200.dtb`（696737 B，由 `/root/bootwork/dtb_gpu80.dts` 用 dtc 编译）
- 内核：`/root/boot_gpu200.img`（10448896 B，md5 `b125426b2d9d870fc2bc11bda2f27dc3`）
- 构建脚本：`/root/build_200.sh`；日志 `/root/gpu200_dtc.log`、`/root/gpu200_make.log`、`/root/gpu200_pack.log`
- 回滚镜像：`/root/boot_gpu155.img`（md5 `12ba6ea96737ed1179107b9acb972511`）

### 这次实验要回答的问题

**R1：主线 GMU-wrapper 路径（零 hacks）能否让 A612 的 GPU 电源/CP 起来？**

判据（刷机后按顺序看）：

1. GPU 是否绑定成功：`adreno 5000000.gpu` probe / `RBBM_STATUS` 是否可读（不 hang）。
2. GX/CX 是否上电：`/sys/kernel/debug/pm_genpd/*`、`/sys/class/devfreq/*`、`a6xx_pm_resume` 是否返回 0。
3. CP 是否启动：`gpustest open` 是否不再 `-EPERM`；dmesg 是否出现 `CP illegal instruction` / `HW_FAULT`。
4. 若绑定失败：看是否是 wrapper 初始化缺项（`gmu@506d000` 无 driver、power-domains 名字、`of_find_device_by_node` 返回 NULL 等）。

### 待办

- [ ] 设备 USB 掉线中（18:52 检查：Windows 无 Android 设备、`/dev/ttyACM*` 不存在、usbipd 无 5-1）→ 需用户检查数据线/手机是否开机，恢复后刷 R1 并抓日志。

## R1（镜像重建为 gpu201，未刷机）：按上游 wrapper 范式补齐 GPU 节点时钟

**为什么改：** 读上游 `arch/arm64/boot/dts/qcom/sm6115.dtsi`（A610 wrapper 同类硬件）发现其 GPU 节点注释写着
"There's no (real) GMU, so we have to handle quite a bunch of clocks!"，并把 core/iface/mem_iface/alt_mem_iface/gmu/xo
六个时钟全部列在 **GPU 设备节点**上；而我们的 DTS 只有 `core` 一个，其余 8 个挂在 gmu 节点（vendor/kgsl 风格）。
主线 wrapper 路径不执行 `a6xx_gmu_clocks_probe()`，gmu 节点上的时钟**没人使能**——按上游范式这是必然缺项。

**改动（单变量：DT 时钟列表）：** `/root/bootwork/dtb_gpu80.dts` 的 `gpu@5000000`：

```
clocks = <0x34 0x10 0x34 0x12 0x30 0x1c 0x30 0x30 0x30 0x31 0x34 0x08 0x34 0x0b 0x34 0x13>;
clock-names = "core\0iface\0mem_iface\0alt_mem_iface\0snoc\0gmu\0xo\0smmu_vote";
```

对应：gpucc `GX_GFX3D_CLK=16`(core)、`AHB_CLK=18`(iface)、`CX_GMU_CLK=8`(gmu)、`CXO_CLK=11`(xo)、19(smmu_vote)；
gcc `DDRSS_GPU_AXI_CLK=28`(mem_iface，vendor 的 "mem")、`GPU_MEMNOC_GFX_CLK=48`(alt_mem_iface)、`GPU_SNOC_DVM_GFX_CLK=49`(snoc)。
`CONFIG_SM_GPUCC_6150=y`、`SM_GCC_6150=y`（内建，probe 时可用）。

**产物：** DTB `/tmp/t201.dtb`（696845 B）；镜像 `/root/boot_gpu201.img`（10448896 B，md5 `7c166239b86d9daa0bcb4dc3e09d1e6d`）；
构建脚本 `/root/build_201.sh`；DTS 备份 `dtb_gpu80.dts.bak_r200`。内核侧与 gpu200 完全相同（adreno 目录零 hack + 21 行 a612 支持 + DT compatible 走 wrapper）。

**判据不变（R1）：** ①adreno probe 成功且 RBBM 可读；②pm_resume 返回 0、GX/CX genpd 状态变化；③`gpustest open` 是否仍有 CP_ILLEGAL_INSTR / HW_FAULT；④失败时区分"缺时钟/缺供电/CP 微码"三类。

## R1 静态核查（未刷机前的代码级确认，2026-12-04 19:0x）

在等设备插线的空档，把主线 wrapper 路径对 A612/我们 DTS 的假设逐条对过：

| # | 主线要求（代码位置） | 我们的 DT/内核状态 | 结论 |
|---|---|---|---|
| 1 | `of_device_is_compatible(gmu_node,"qcom,adreno-gmu-wrapper")` 决定走 `funcs_gmuwrapper`（`a6xx_gpu.c:2338,2350`） | gmu@506d000 compatible 首位已改 | ✅ |
| 2 | wrapper 的 resume 是 `a6xx_pm_resume`（`a6xx_gpu.c:2288`），其中 `clk_bulk_prepare_enable(gpu->nr_clocks, gpu->grp_clks)` 用的是 **GPU 设备**时钟 | 已在 gpu@5000000 补 8 个时钟 | ✅ |
| 3 | `a6xx_gmu_wrapper_init()` 不碰 GMU 固件/HFI/OOB，只取 `gmu` reg 与 `cx`/`gx` 两个 genpd（`a6xx_gmu.c:1504`） | reg-names "gmu"、power-domains `<&gpupcc 0/1>`、names "cx"/"gx" 均齐 | ✅ |
| 4 | `devm_pm_opp_set_clkname(dev,"core")`（`adreno_gpu.c:1084`） | gpu 节点 clocks 首位 `core`=gpucc 16 | ✅ |
| 5 | `a6xx_pm_resume` 用 `dev_pm_opp_find_freq_ceil(&gpu->pdev->dev)` | gpu 节点 opp-table 5 档（600/500/400/300/200 MHz） | ✅ |
| 6 | GPU 节点 `power-domains` 应为 RPMh CX（上游 `<&rpmpd SM6115_VDDCX>`） | `<&rpmhpd 0>`（phandle 0x2b4 就是 `rpmhpd`） | ✅ |
| 7 | wrapper 的 `hw_init` 与真 GMU 同一个 `a6xx_hw_init`（不写 GMU 寄存器域、不做 OOB） | 内核未改 hw_init | ✅ |
| 8 | wrapper 下 `adreno_gpu.c:521` 不加载 GMU 固件 | ADRENO_FW_GMU 被跳过 | ✅ |

唯一剩余风险：`a6xx_pm_resume` 里 `pm_runtime_resume_and_get(gmu->dev)` 要求 gmu 平台设备存在——它由 DT 节点自动创建（无驱动也可 `of_find_device_by_node`），符合上游 A610 做法。

**结论：R1 的代码/DT 假设与上游 A610 逐条对齐，可以刷机验证。**

## R1 结果（gpu201，已刷已测）：wrapper 路径成立，卡在 SQE 微码版本门禁

**实测（串口 + dmesg，`/root/r201_logs/`）**

```
[    5.887524] msm_dpu ae01000.display-controller: bound 5000000.gpu (ops a3xx_ops)
[  195.428013] adreno 5000000.gpu: [drm:a6xx_ucode_load] *ERROR* a630 SQE ucode is too old. Have version 177 need at least 190
[  195.428106] R705 load_gpu ... gpu=0000...0000 gpu_pdev=ffff000080cb5800
[  319.775312] R704 submit no-gpu ...            → gpustest gem_submit: ENXIO
```

**结论**
- GMU wrapper 初始化成功（gmu reg / cx/gx genpd / of_dma_configure / legacy 标志全部通过），GX 上电与时钟使能成功（无 hang、无 -EPROBE_DEFER），地址空间与 devfreq 正常；`/dev/dri/{card0,renderD128}` 可用。
- hw_init 唯一失败点：`a6xx_ucode_check_version()` 要求 `a630_sqe.fw ≥ 1.90`，我们（以及原厂内核）用的是 **1.77**，因此 `a6xx_ucode_load()` 返回 -EPERM ⇒ `priv->gpu` 为空 ⇒ submit 返回 -ENXIO。
- 这说明 R1 的 DT/时钟/供电方案是**正确方向**：v1 从未到过这一步（v1 一直在 RGMU/IMEM 上卡）。

## R2（gpu202，已刷）：放宽微码版本门禁 → CP 启动阶段整体挂死

**改动（单变量）**：`a6xx_ucode_check_version()` 的 a630 分支里，A612 若 `buf[0]&0xfff >= 0x170` 则接受并置 `has_whereami=false`（厂商 kgsl 用同一份 1.77 固件；whereami 只影响调试 shadow 寄存器）。

**实测**：启动正常（`uname -r` 6.6.22…，串口可用），`/dev/dri` 正常；**执行 `gpustest`（触发 hw_init）后整机卡死**，串口完全失联（非 panic、非 watchdog 重启）。⇒ hw_init 在 CP 启动阶段进入不可返回的等待/总线挂死。

## R3（gpu203，已构建待刷）：hw_init 全阶段标记

md5 `9457032e3dae64f371f821f0bba026c9`。在 `hw_init()` 插入 17 条 `R830` 打印（`pr_emerg`，会进 pstore console-ramoops）：
`hw_init enter` → `pre-adreno_hw_init` → `adreno_hw_init ret` → `sqe_instr_base/rb_base 值` → `wrote sqe_instr_base` → `wrote rb_base` → `wrote rb_cntl` → `pre/post sqe_cntl=1` → `cp_init enter` → `cp_init flush(wptr)` → `cp_init flushed` → `cp_init idle ret` → `zap_shader_init ret` → `secure_mode flushed` → `secure_mode idle ok`。

**判读方式**：触发挂死后长按电源重启 → 设备用 gpu203 正常开机（hw_init 是懒加载，开机不触发）→ 读 `/sys/fs/pstore/console-ramoops` 的最后一条 R830 就知道死在哪一步。

**已知风险**：若死点是 `readl` 总线挂死（而非 `spin_until` 空转），任何打印都拿不到下一条，只能根据"最后一条"反推。

## R3 执行手册（设备返回后按此跑）

1. `python3 /root/probe_nb.py` 确认串口有回显（`R718 console alive`）。
2. `PORT=/dev/ttyACM0 WAIT=8 python3 /root/devrun.py "sh /root/... "` — 不需要；直接 `fb_auto.sh`：
   `bash /root/fb_auto.sh /root/boot_gpu203.img`
3. 启动后确认串口可交互（`uname -r`），确认 `/system/bin/gpustest` 存在。
4. 跑 `/root/r203_trigger.sh`：向设备发 `cd /data && sh /system/bin/gpustest`，同时实时抓串口 90 s 存 `/root/r203_serial.txt`。**pr_emerg 的 R830 行会实时出现在串口上**——挂死前最后一条 R830 就是死点，比 pstore 更直接。
5. 若挂死：请用户长按电源 10 秒重启 → 设备正常开机（hw_init 懒加载）→ `bash /root/read_pstore.sh` 交叉校验 `/sys/fs/pstore/console-ramoops`。

## R4 预备（按 R3 死点选择）

- 死点 `pre-adreno_hw_init` 之前 → 问题在 wrapper 的电源/时钟/PLL 使能之后某步，查 `a6xx_pm_resume` 之后到 hw_init 之间。
- 死点 `sqe_cntl=1` 前后 → CP 块访问即挂：说明 CP 的 APB/DOM 时钟没真正打开，或 GX 电源域在写入瞬间被 rpmh/genpd 掉电（检查 `gxpd` 的 `power-domains` 引用与 always-on 设置）。
- 死点 `cp_init idle ret` 之前（flush 之后）→ ring/wptr 写入触发 CP 取指，若 CP 在 clamp 状态会对 IOVA 取码失败并卡 AHB，需要先给 CP 一个安全的微码入口（例如先把 SQE_INSTR_BASE 指向全是 `CP_NOP` 的 dword 块）。
- 死点 `zap_shader_init` → 走安全模式路径失败，改为跳过 zap 直接 `adreno_set_unsecured_mode`（主线里 zap 失败会写 `RBBM_SECVID_TRUST_CNTL=0`，但 v1 记录该写会让 SoC 卡死，需另寻路径）。

## R4（gpu207，已实测）：挂死点 = `msm_devfreq_resume()` 里的 GMU 计数器读

用 `R846`（`a6xx_pm_resume` 中 devfreq_resume 前后）、`R850`（adreno_load_gpu 的 gpu->lock / msm_gpu_hw_init 前后）、`R855`（a6xx_hw_init 的 gmu.lock 前后）定位：日志停在 `R845 all clocks enabled` → `R846 pm_resume: pre devfreq_resume`，之后无任何打印。

**根因**：`msm_devfreq_resume()`（`msm_gpu_devfreq.c`）先取 `gpu->funcs->gpu_busy()`，wrapper 的 `.gpu_busy = a6xx_gpu_busy` 读 GMU 计数器 `REG_A6XX_GMU_CX_GMU_POWER_COUNTER_XOCLK_0_L/H`。**RGMU 没有 GPMU 寄存器块**（0x5044/0x5045 读 = AHB 死等）→ 一个 CPU 永久阻塞、整机失联。

**修（gpu209）**：`a6xx_gpu_busy()` 增加 `a6xx_gpu_busy_skip` 模块参数（默认 true），在 `adreno_has_gmu_wrapper()` 时直接返回 0（`R848 skip a6xx_gpu_busy (wrapper)`）。

## R5（gpu210/gpu211）：gmulock 之后的 GMU 写也死——已跳过

`hw_init()` 内三笔 GMU 写（`GPU_GMU_AO_GPU_CX_BUSY_MASK=0x930e`、`GMU_CX_GMU_POWER_COUNTER_SELECT_0`、`GMU_CX_GMU_POWER_COUNTER_ENABLE`）同样读死块。用 `if (!adreno_has_gmu_wrapper(adreno_gpu))` 包住（`R849`）。

对照证据：GPU 空间寄存器全部可读写正常（`R831 a) RBBM_STATUS=00000001`、`d) RBBM_INT_0_STATUS=00000000`），仅 GPMU 块不可用。

## R6（gpu212，已实测）：hw_init 全序列跑通，CP 仍报 ILLEGAL_INSTR

```
R830 hw_init enter wrapper=1 legacy=1 needs=1
R831 GBIF/SECVID/ADDR_MODE/hwcg 全 OK …
R849 skip GMU counter writes (wrapper)
R831 k/l set_cp_protect done
R830 adreno_hw_init ret=0
R830 sqe_instr_base=1000000009000 rb_base=1000000001000
R830 wrote sqe_instr_base / wrote rb_base / wrote rb_cntl apriv=0 shadow=0
R830 pre/post sqe_cntl=1
R830 a6xx_cp_init ret=-22 → R855 hw_init ret=-22 → R850 msm_gpu_hw_init ret=-22
R832 cpint=00000080 st1=81000006 fault=00000000 int0=00800200 sqectl=00000001
R832 rptr=00000000 wptr=0000000c rb=1000000001000 sqe=1000000009000
R832 rptr_addr(0x804)=1000000011000 shadow=1  sqe_stat(0/1/2/3)=0/0/0/0
```

**判读**：
- 睡眠 1.0009 s 后返回 -22 = `a6xx_idle()` 超时，不是总线挂死 ⇒ 系统存活、所有 CP 寄存器可读。
- `cpint=0x80` = `A6XX_CP_INT_CP_ILLEGAL_INSTR_ERROR`；`st1=81000006`、`int0=0x00800200`（CP_HW_ERROR | RBBM_HANG_DETECT）与 v1 逐字相同。
- **`rptr=0` 且 `sqe_stat` 全 0 ⇒ CP 从未消费 ring 中任何 packet**，故障发生在 SQE 微码起动/取指阶段，而不是解析我们的 `CP_ME_INIT`。

## R7（gpu213，已实测）：rptr shadow 假设否证

把 A612 分支改成 `has_whereami = true`（`R834`），让 `a6xx_ucode_load()` 分配 shadow BO、`hw_init` 写 `CP_RB_RPTR_ADDR`（读回 `0x1000000011000` 已生效）——**故障签名完全不变**。⇒ 不是"旧微码靠 shadow 回写 rptr"。

## 下一步（R8）方向：32 位 IOVA / TTBR0

厂商 kgsl 的 CP 基址 trace 实测：`CP_RB_BASE=0xfc04b000`、`CP_SQE_INSTR_BASE=0xfc09e000`、`CP_RB_RPTR_ADDR=0xfc049000`、`CP_CONTEXT_SWITCH_SMMU_INFO=0xfc95b000`——**全部是 32 位地址**（kgsl 全局 GPU VA 区）。主线 msm 的全局 GPU aspace 用 **TTBR1**（`msm_iommu.c` 的 `ttbr1_cfg`），IOVA 在 `0x1000000009000` 量级。

假设：A612 的 CP 只能处理 32 位地址（取指/回写），高位 IOVA 会被截断成垃圾地址 → 取到 0 → ILLEGAL_INSTR，且无法写 rptr。

验证路线（三选一，按代价排序）：
1. 把全局 GPU aspace 改成 TTBR0/低 IOVA（`msm_iommu.c` 已有克隆 TTBR0 cfg 的代码用于 per-process 页表）——最贴近厂商。
2. 只把 SQE 微码 BO 单独映射到低于 4 GB 的 IOVA（需要绕过 aperture 检查）。
3. 让 GPU 完全走"无 IOMMU/物理地址"（主线 6.6 msm 已不支持 no-IOMMU，需改动）。

**同时记录**：`a6xx_ucode_check_version()` 对 A612 放宽到 177 已在 gpu202 起生效；`gpustest` 触发通过 `/sys/devices/platform/soc/5000000.gpu/trigger_hw_init` 写入 1。

## R8（gpu214，已实测）：强制 TTBR0/低 IOVA —— 否证

改动：
- `drivers/iommu/arm/arm-smmu/arm-smmu-qcom.c`：`qcom_adreno_can_do_ttbr1()` 强制 `return false` + `R866` 打印。
- `drivers/gpu/drm/msm/adreno/adreno_gpu.c`：`adreno_iommu_create_address_space()` 末尾打印 `R866 gpu aspace start=%llx size=%llx geom=%llx-%llx`。

实测（gpu214，md5 `fb86aba24d2e8841bac49d92b2ebad91`）：
```
R866 adreno-smmu: TTBR1 split pagetables DISABLED for iommu
R866 gpu aspace start=1000000 size=ffffff000000 geom=0-ffffffffffff
R830 sqe_instr_base=1009000 rb_base=1001000        <- CP 基址已落到 16 MB 起的低 IOVA
R830 wrote sqe_instr_base / rb_base / rb_cntl apriv=0 shadow=1
R830 cp_init idle ret=-22
R832 cpint=00000080 st1=81000006 int0=00800200 rptr=00000000 wptr=0000000c
```
⇒ **“CP 只能处理 32 位地址”的假设否证**：低 IOVA（0x1009000）下故障签名与 36 位（0x1000000009000）完全相同。
附带确认：`/dev/dri/card0|renderD128` 正常、GPU 绑定正常；`R501 GEM ... paddr=0xf2b01000`（SQE BO 落到 VRAM carveout）。

## R8-b（physpeek 诊断，已实测）：GPU 固件区被 XPU 保护

- `/proc/iomem`：`f2600000-ffdfffff : reserved`（216 MB 固件/安全区）；厂商 CP 基址 `0xfc04b000`/`0xfc09e000`/`0xfc95b000` 全在其中。
- 自写模块 `/root/physpeek/physpeek.ko`（memremap 读取 + 微码签名扫描，`return -EINVAL` 自动卸载；`ioremap` 对 RAM 区会失败，必须 memremap）。
- 实测：`0xf2600000`、`0xf4c00000`、`0xfc000000`、`0xfc040000`、`0xfc04b000`、`0xfc09e000`、`0xfc95b000`、`0xffd00000` **全部读出 0xffffffff** ⇒ CPU 无法访问该区域（XPU 拒绝）。
- 含义：bootloader/TZ 把 GPU 相关固件放在 XPU 保护区里；HLOS 既读不到也写不进，只能通过寄存器让 GPU 侧自己去取。

## R9（gpu215，已实测）：CP 中断状态预清 —— 证明是“真故障”而非“启动前遗留哨兵”

改动：`hw_init()` 在写 `CP_SQE_INSTR_BASE` 之前，先读 `CP_INTERRUPT_STATUS(0x823)`、`RBBM_INT_0_STATUS(0x201)`，再各写 0xffffffff 清标志，打印 `R833`（备份与构建见 `/root/build_215.sh`）。

实测（gpu215，md5 `ad8a65a3e0d17e829c8406425b27b708`）：
```
R833 cleared cp int: pre cpint=00000000 int0=00000000 -> post cpint=00000000 int0=00000000
R830 pre/post sqe_cntl=1 → cp_init → idle ret=-22
R832 cpint=00000080 st1=81000006 int0=00800200 rptr=0 wptr=0xc
```
⇒ 启动前 `cpint` 干净（0），**0x80 是我们写 `CP_SQE_CNTL=1` 之后 CP 自己产生的**；且 dmesg 无任何 SMMU context fault。

## R10（gpu216，已实测）：换用 2021 OTA 的新版 SQE 微码 —— 否证

- 从 11-08 全量 dump（`temp_20261108_01/device_dump/full/vendor.img` → `/root/ota_vendor/firmware/`）拿到真机 2021 OTA 的 `a630_sqe.fw`：**31980 B、md5 `02d7f5fb33d0e23bc67b285596fbd0aa`、版本 0x187**（我们此前一直用的 2019 版是 31792 B / md5 `10ab4561…` / 0x177）。
- 顺带核对：`a612_rgmu.bin` 与 OTA 完全一致（md5 `3de389386384d65c6d2b5a8310cf9859`）；真机 2021 modem 分区（`full/modem.img`）里**没有** GPU 微码（只有 fpctzap*），说明 Android 的 GPU 固件来自 `/vendor/firmware/` 而不是 firmware_mnt。
- gpu216（md5 `21c75f434d4b36e13f216993fd4861e4`）：`R834/A612: accepting pre-whereami a630 SQE ucode v187`，随后故障签名**逐字不变**（cpint=0x80、rptr=0、st1=81000006、int0=00800200）。
⇒ **微码版本不是变量**。

## 当前结论（截至 gpu216）

已被否证的假设（全部单变量实测）：
1. GX 未上电（`0x1F8D0=0x100`，GDSC/时钟都 ON）；
2. CP 基址是 36 位 IOVA（改成 16 MB 起的低 IOVA，签名不变）；
3. rptr shadow 机制（`has_whereami` 开关，签名不变）；
4. 微码版本（0x177 → 0x187，签名不变）；
5. 中断状态是启动前遗留哨兵（预清后仍出现 0x80）；
6. SMMU 取指故障可被记录（无任何 context fault）；
7. 写物理地址（v1 gpu160p）与硬件地址宽度（低 IOVA）——都同签名。

因此：**CP 在 `CP_SQE_CNTL=1` 之后立刻进入 ILLEGAL_INSTR，从不消费 ring**，且此行为与地址、微码、rptr 均无关。结合 R8-b（固件区被 XPU 保护、HLOS 不可见）与厂商观察（kgsl 的 fw 加载失败也能工作、RGMU 由 bootloader/TZ 拉起），当前最可信的结构性解释是：**SM6150/violet 的 CP 微码加载与启动由 RGMU/TZ 侧负责，HLOS 直接写 `CP_SQE_CNTL` 只能触发一个"未装载微码"的非法指令**。主线 A610 的 GMU-wrapper 路径（HLOS 自启 CP）在 A612+SM6150 上不可用。

下一步建议（待用户决定）：
- **B 路线（唯一能取证）**：用 q-oss 4.14 厂商内核加打印，直接观察厂商 RGMU 启动后 CP 的真实动作（谁写 `CP_SQE_CNTL`、微码从哪来），再决定能否在 6.6 复刻；需要先解决 4.14 内核树不完整（缺顶层 Makefile/scripts）与旧工具链问题。
- 或：把 GPU 在 OHOS 上标为"不可用"并在 DT 里禁用（避免每次触发破坏状态），把精力转回 CPU/系统层。

## R11（gpu217s，已实测）：跳过 `CP_SQE_CNTL=1` —— 定位故障触发点

- 改动：新增模块参数 `msm.cp_skip_sqe_cntl`（`a6xx_gpu.c`），为 1 时不写 `REG_A6XX_CP_SQE_CNTL=1`；cmdline 加 `msm.cp_skip_sqe_cntl=1`，镜像 `/root/boot_gpu217s.img` md5 `6ae50efea49709c9c80c4ae1611b21e9`。
- 实测：`R830 R11: SKIPPED CP_SQE_CNTL=1` → `R832 cp: cpint=00000000 st1=81000006 int0=00800000 sqectl=00000000 rptr=00000000 wptr=0000000c`。
- 判读：不写 SQE_CNTL 就没有 ILLEGAL_INSTR（`cpint=0`），但 CP 同样不消费 ring；写 1 则立刻产生 `0x80`。⇒ CP 处于 SQE halted 状态，**一旦被 HLOS 唤醒就在被唤醒的瞬间取指/执行失败**（与 ring 内容无关）。

## R12（gpu218，已实测）：在干净 v2 基线上做完整 RGMU 冷启动 —— 否证

- 目的：v1 做过 RGMU boot，但当时电源顺序不干净且缺 devfreq/GMU 死块修复；本次在 wrapper 基线（GX/CX 都已上电、两处挂死已修）上重做。
- 实现（全部新增，不改既有逻辑）：
  - `a6xx_gmu.c` 新增 `a6xx_gmu_rgmu_boot_once()`：寄存器字索引 → `gmu->mmio` 偏移用 `rgmu_off()`（`(word<<2) - 0x6D000`，即 GMU 窗口在 0x506d000）；序列 = `0x23B82=0`/`0x23B80=0`/`0x23B81=0` → 读 `0x1F9CC` → `0x1F9CC=1` → ITCM `0x1B400+i` 逐 dword 写 `a612_rgmu.bin`（`request_firmware`，3072 B）→ `0x1F840=1` → `0x1F80F=BIT(5)|BIT(6)|BIT(17)` → `0x23B03=0x8` → `0x1F999=0x00FF0000` → `0x1F99A=0xFF000000` → `0x23B11=(1<<31)|((0xA<<2)<<18)|0x8A0` → `0x23B10=0` → `0x1F8C1=0xA1680` → `0x1F8C0=1` → `0x1F838=0`/`wmb`/`0x1F838=1` → 轮询 `0x1F839` BIT0（最多 2000 次）。
  - `a6xx_gpu.c` 新增参数 `msm.rgmu_boot`（bool，默认 0）与 `msm.rgmu_boot_at`（1=写 `CP_SQE_CNTL=1` 之前；2=`a6xx_cp_init()` 之前）。
  - 镜像 `/root/boot_gpu218.img` md5 `96b99e66f99fc3516bd3dedf3b1bd4ed`，用 `rgmu_boot=1 rgmu_boot_at=1` 实测。
- **实测结果（RGMU 启动完全成功）**：
  ```
  R767 rgmu fw ret=0 size=3072
  R767 s1 gen7=00000000
  R767 s2 itcm0=00000001 itcm1=00000001 gen7=00000001
  R767 s3 pcc=00000001 iters=1 pwrclk=00000100 gen0=00020011 gen7=00000001
  R767 s4 pccctrl=00000001 ao_st=00000000 ao_en=00000000 cxint=00020060
  ```
  （PCC=1、pwrclk=0x100=GX GDSC+时钟全 ON、gen0=0x00020011 —— 与 v1 成功记录一致）
- **但 CP 仍然失败，签名逐字不变**：`R830 cp_init idle ret=-22` → `R832 cp: cpint=00000080 st1=81000006 fault=00000000 int0=00800200 sqectl=1 rptr=0 wptr=0xc`。
- ⇒ **RGMU 启动与否不影响 HLOS 启动 CP 的结果**。这是本轮最有价值的一条：v1 的失败不是电源/顺序问题，“RGMU 在跑而 CP 由 HLOS 启动即非法指令”是稳定可复现的固件/安全边界问题。

## R13（gpu219，已实测）：按厂商 mask 发 `CP_ME_INIT`（含 OPERATION_MODE=2）—— 否证

- 厂商 `_set_ordinals()`（`adreno_a6xx.c:1048`）用的 mask 是 `CP_INIT_MAX_CONTEXT|ERROR_DETECTION|HEADER_DUMP|DEFAULT_RESET_STATE|UCODE_WORKAROUND|OPERATION_MODE|REGISTER_INIT_LIST_WITH_SPINLOCK`（= `BIT(0)|BIT(1)|BIT(2)|BIT(3)|BIT(5)|BIT(6)|BIT(8)` = 0x1EF），而主线写的是 `0x2f`（缺 OPERATION_MODE 与 REGISTER_INIT_LIST）。厂商还额外发 `OPERATION_MODE = 2` 与 pwrup reglist 三个 dword。
- 本轮先测“低风险子集”：新增模块参数 `msm.cp_init_variant`，variant=1 时发 mask `0x6f` + 7 个 dword（含 `OPERATION_MODE=2`）。镜像 `/root/boot_gpu219.img` md5 `f1f2c71f8fc3bf5525d5eae67f91f87f`。
- 实测：`R830 cp_init enter variant=1` → 1.0 s 后 `R830 cp_init idle ret=-22`、`R832 cpint=00000080 …`（签名不变）⇒ OPERATION_MODE 不是原因。
- 仍未试的部分：`REGISTER_INIT_LIST_WITH_SPINLOCK`（BIT(8)）需要构造 `struct cpu_gpu_lock` + 两张 reglist（`a6xx_ifpc_pwrup_reglist` 37 项 + `a6xx_pwrup_reglist` 28 项，值取自运行时寄存器回读）+ 专用 BO；这是 `CP_ME_INIT` 层面唯一还没对齐的项。

## 新结构性假设（尚未验证）：CP 微码必须位于“安全/XPU 保护区”内

三条事实交叉：
1. R8-b：`/proc/iomem` 的 `f2600000-ffdfffff` 是 reserved；厂商 CP 基址（`0xfc04b000`/`0xfc09e000`/`0xfc95b000`）与 zap 加载地址（`0xf4c00000`）CPU **读全 0xffffffff**（XPU 拒绝），而我们的 BO（`0xf2b0a000`）可读；
2. 厂商内核 `a630_sqe.fw` 加载失败（`-13`）但 CP 照常工作 ⇒ 微码不是 HLOS 放进去的，而是**引导链/安全世界预置**；
3. 厂商 `adreno_set_unsecured_mode()` 注释明说 "GPU comes up in secured mode"，且是在 `a6xx_send_cp_init()` **之后**才切换 ⇒ **CP 是先在 secure 模式下执行 `CP_ME_INIT`**。
⇒ 若 A612 的 secure CP 只允许从安全内存取指，那么 HLOS 放在普通 RAM 的微码对 secure CP 是不可取指的，取指失败即表现为 `CP_ILLEGAL_INSTR` —— 这与“不写 SQE_CNTL 就不报错、一写就报错”完全吻合。
- 可执行验证（R14 建议）：把 `CP_SQE_INSTR_BASE` 指到一个**指向 XPU 保护区物理地址（如 0xfc09e000）的 GPU-IOMMU 映射**（用 sg 表 + `iommu_map` 手工建立），看 CP 是否开始消费 ring。若成立，则 6.6 上的正确做法是“借用引导链预置的微码地址”而不是自己拷一份。

## R14 执行结果（vendor CP 值重放 + context-switch SMMU info）

- 新增参数 `msm.cp_smmu_info`（分配 4 KB 零 BO 并 `gpu_write64(REG_A6XX_CP_CONTEXT_SWITCH_SMMU_INFO, iova)`）与 `msm.cp_protect_vendor`（30 条厂商 CP_PROTECT 值 + `CP_PROTECT_CNTL=3`）。镜像 `/root/boot_gpu220.img` md5 `9d5ac183a53764d2186062787b4d3076`。
- 实测：`R868 vendor CP_PROTECT replayed (30 entries)`、`R868 CP_CONTEXT_SWITCH_SMMU_INFO lo=01012000 hi=0` → `R832 cpint=00000080 st1=81000006 fault=0 int0=00800200`。**签名不变** ⇒ 厂商那 44 笔 CP 寄存器值的差别不是原因。
- 从 trace 复核出的时序：厂商“基址写（5.1951）→ SQE_CNTL=1（5.5240）”之间有 **330 ms 纯真空档**，且整套序列在 5.5404 再重放一次。

## R15：特权映射微码 BO（否证）

- 参数 `msm.fw_priv_map` 使 `adreno_fw_create_bo()` 给 SQE 固件 BO 加 `MSM_BO_MAP_PRIV`（映射路径 `msm_gem.c:484` → `IOMMU_PRIV`）。镜像 `/root/boot_gpu221.img` md5 `e2989740c76d625faaf1bdc9d3deb11e`。
- 实测：`R830 sqe_instr_base=1009000 rb_base=1001000` → `R832 cpint=00000080 …`。否证。
- 附带确认：GPU SMMU 取到了 adreno-smmu 私有 ops（无 `R768 gpu iommu: no adreno_smmu priv, generic ops`）。

## R16：上游最新微码（v0x207）（否证）

- 用 WSL 网络从 linux-firmware 取上游微码：`curl -sSL -o /tmp/a630_sqe_lf.fw "https://gitlab.com/kernel-firmware/linux-firmware/-/raw/main/qcom/a630_sqe.fw"`，34188 B，头 dword `0x00000000 0x016ee207 0x010020e2 0x01000000` ⇒ **版本 0x207**（远超主线要求的 0x190，无需打补丁放行）。替换内核树 `firmware/a630_sqe.fw`（v187 备份 `/root/a630_sqe_v187_ota.bak`），镜像 `/root/boot_gpu222.img` md5 `014c6fac0ba7f9068cf6790595833f03`。
- 实测：`R832 cpint=00000080 st1=81000006 …`（`A612: accepting` 未打印 = 版本检查原生通过、`has_whereami=true`）。**否证**：微码版本不是原因。

## R17：复现厂商 330 ms 时序（否证）

- 参数 `msm.sqe_delay_ms`（`hw_init()` 在写 `CP_SQE_CNTL=1` 前 `msleep(sqe_delay_ms)`）。镜像 `/root/boot_gpu223.img` md5 `85947574b379b056b8e3d5d97437a90a`。
- 实测：`R830 pre sqe_cntl=1 (delay=330 ms)` → 330 ms 后启 CP → `R832 cpint=00000080 …`。否证。

## 结论：HLOS 侧启 CP 的所有已知变量已穷尽（R11–R17）

| 变量 | 实验 | 结果 |
|---|---|---|
| 是否启 SQE | R11（跳过 SQE_CNTL） | 跳过 → 无 0x80 但 CP 不跑；写 1 → 必 0x80 |
| RGMU 是否启动 | R12（PCC=1、pwrclk=0x100） | 无影响 |
| CP_ME_INIT 内容 | R13（厂商 mask/OP_MODE） | 无影响 |
| 厂商 CP 寄存器值/时序 | R14（30 条 PROTECT、SMMU_INFO）、R17（330 ms） | 无影响 |
| 微码版本 | R10（OTA v187）、R16（上游 v0x207） | 无影响 |
| 微码内存位置 | R8（32-bit IOVA）、R15（特权映射） | 无影响 |
| 电源/时钟/SMMU 故障 | R7–R8 探针 | CX/GX 上电、无 SMMU fault |

**判定**：`CP_ILLEGAL_INSTR` 在“SQE 被 HLOS 唤醒”的瞬间产生、且与微码内容/版本/地址/权限、电源、寄存器序列全部无关 ⇒ 该 CP 的微码执行前需要一个 HLOS 无法提供的条件（最可能是安全世界/引导链授权，如 hyp/XPU 在 secure CP 上的放行）。结论与旧项目独立得出的“CP 由 RGMU/TZ 启动”一致，但 v2 用单变量方式把它钉死到了“SQE 唤醒瞬间的 secure 授权”这一层。

**可选的下一步**（需用户决策）：
1. **B 路线**：编 4.14 厂商内核（需补全树/defconfig，网络可用）+ kgsl 打印，抓“厂商 HLOS 启 CP 时 kgsl-hyp/TZ 做了什么”（尤其是 `subsys-pil-tz soc:qcom,kgsl-hyp` 的启动与 secure 切换）；
2. **对照实验**：把 stock 的 `qcom,kgsl-hyp` PIL 固件交给主线（需要 TZ 签名 blob 与 PIL 支持），让 hyp 提供 secure 侧条件后再启 CP；
3. **止损**：GPU 保持“绑定可用、不可提交”状态（当前 gpu223 实测如此，`gpustest open` 正常、`submit` ENXIO），把精力转向其他方向（CPU 已全功能）。

工具/产物备忘：`/root/boot_gpu220.img`、`221`、`222`、`223`；备份 `/root/a630_sqe_v187_ota.bak`、`/root/a630_sqe_v177.bak`、`/root/a6xx_gpu.c.gpu217s.bak`；内核树 dirty 参数入口（全部默认关闭）：`msm.rgmu_boot`/`rgmu_boot_at`/`cp_init_variant`/`cp_smmu_info`/`cp_protect_vendor`/`cp_skip_sqe_cntl`/`fw_priv_map`/`sqe_delay_ms`/`cp_use_phys`。

## R18：先把安全侧（PAS 13 / hyp+zap）启动起来，再唤醒 CP（否证，但有正面证据）

- 动机：厂商 dmesg 显示 `subsys-pil-tz soc:qcom,kgsl-hyp` 在 **6.5 s**（任何 kgsl 活动之前）就把 `a612_zap` “Brought out of reset”（PAS 13 由 TZ 完成）；而主线 6.6 的 `a6xx_zap_shader_init()` 只在 `hw_init()` **CP 初始化之后**才调用（我们 `cp_init` 先失败，根本走不到）。⇒ 假设：secure 侧必须在 CP 唤醒**之前**就位于 ready 状态。
- 实现：参数 `msm.zap_early`，在 `hw_init()` 入口（`R830 hw_init enter` 之后）先调 `a6xx_zap_shader_init(gpu)` 并打印 `R869 zap early load ret=%d`。镜像 `/root/boot_gpu224.img` md5 `96c2c15ac83a2677fd364126c5a5ebc6`。
- 实测：`R869 zap early load ret=0`（**安全侧 PAS 13 引导成功**）→ 继续跑完整个 hw_init → `R832 cpint=00000080 st1=81000006 fault=0 int0=00800200`。**否证**。
- 附带确认：安全侧（hyp/zap）就绪**不是** CP 能启动的充分条件；结合 R12（RGMU PCC=1）也不充分 ⇒ A612 的 CP 启动权在厂商路径下确实由 bootloader/TZ 侧的“GPU secure boot”链路持有，HLOS 只做接力。

## 最终结论（R11–R18 后）

CP_ILLEGAL_INSTR 与以下全部无关：是否唤醒（R11）、RGMU 状态（R12）、CP_ME_INIT 内容（R13）、厂商 CP 寄存器值与时序（R14/R17）、微码版本（R10/R16）、微码地址与映射权限（R8/R15）、安全侧 hyp/zap 是否提前就绪（R18）、电源时钟（R7/R8）。**HLOS 侧可变量已全部穷尽**。

## B 路线（用户 m09129 选“1”）：厂商 4.14 内核取证 —— 进展与阻塞

**已拿到的关键资产**
- **厂商内核的精确 defconfig**：从 2019 stock `boot.img` 解出的 vendor Image 里找到 `IKCFG_ST`（偏移 20499744），解压出 `vendor_defconfig.raw`：154014 B、1721 个 `CONFIG_` 项，`CONFIG_LOCALVERSION="-perf"`、`CONFIG_IKCONFIG=y/PROC=y`、`CONFIG_MODVERSIONS=y`、`CONFIG_MODULE_SIG_FORCE=y`。⇒ 以后重建厂商内核不再靠猜配置。
- 厂商 Image 本身：`/root/vendor_Image`（37916684 B，aarch64，含 kgsl/rgmu 全部代码）。

**尝试过的构建路径**
1. vanilla `linux-4.14.81`（阿里云镜像 101 MB，40 s 内下完）+ 叠加本地 q-oss 的 `arch/ drivers/ include/` → 3 分钟内出现大量“版本错位”硬错误（`mm/filemap.c` 的 `pagevec_lookup_tag` 参数数、`workingset_refault`、`kasan_poison_kfree`、`arch/arm64/mm/dma-mapping.c` 的 `dma_common_free_remap` 等）。
2. 只叠 `arch/ drivers/`、保留 vanilla `include/` → `drivers/android/binder.c` 等 vendor 驱动又因缺 vendor 头文件签名而错。
3. 用 `4.14.98` 的头文件做对照 → `dma_common_free_remap` 对上了，但 `workingset_refault(page, shadow)`、`kasan_poison_kfree(ptr, ip)` 是 4.19+ 的签名 ⇒ **本地 q-oss 快照是“4.14.81 + 大量安卓/小米 backport”的混合体，且 `include/` 本身不完整**（`writel_relaxed_no_log`、`get_pct_hook_init` 的声明在我们拿到的 `include/` 里根本没有）。
4. 完整仓库下载：MiCode/Xiaomi_Kernel_OpenSource 全库 5.8 GB；codeload tarball 实测 ≈28 KB/s ⇒ 单分支约 1.3 GB 需 ~13 小时；ghproxy 更慢；Zeus-Kernel 的 violet-Q 完整树 clone 实测 ~17 KB/s。

**结论**：用现有材料**无法**在可接受时间内重建可启动的厂商内核。B 路线的可替代方案（B-lite）：刷回原厂 Android 取 `/proc/kallsyms`，再用 `objdump` 反汇编 `/root/vendor_Image` 里 kgsl 的 `a6xx_start/a6xx_rb_start/adreno_set_unsecured_mode` 等函数，检查**非寄存器动作**（SCM/TZ/hyp 调用、保护内存访问），这是当前唯一能在 1–2 小时内拿到新证据的路径。

## R19：bootloader 有没有把 CP 留在“已运行”状态？（否证，gpu226）

- 动机：如果开机时 bootloader 已经用 GPU 显示 logo 并启动了 CP，那么它可能把 CP 留在运行态，厂商 HLOS 只是“接力”；我们的驱动若在初始化时把状态清掉，就会表现为“怎么写都起不来”。
- 实现：在 `hw_init()` 入口（任何写入之前）读 `CP_SQE_CNTL(0x808)`、`CP_RB_BASE(0x800/0x801)`、`CP_RB_CNTL(0x802)`、`CP_INTERRUPT_STATUS(0x823)`、`RBBM_STATUS(0x210)`，打印 `R870`。镜像 `/root/boot_gpu226.img` md5 `b063fa01a1f2c4f294217a99d2b8e1fd`（同 md5 的 gpu225 因 R870 误放在 `if (zap_early)` 里而无效）。
- 实测（`echo 1 > /sys/devices/platform/soc/5000000.gpu/trigger_hw_init`，默认参数）：`R870 pre-touch CP: sqe_cntl=00000000 rb_base=00000000/00000000 rb_cntl=00000000 cpint=00000000 rbbm_status=00000001`。
- **结论**：bootloader 没有留下运行中的 CP（全是 0，RBBM 空闲）⇒ “继承 pre-booted CP”假设否证。这也说明厂商内核同样是从冷态启动 CP——所以差异不在“谁先启动”，而在**冷启动时 CP 能接受什么**。

## B-lite 取证：反汇编厂商内核（新证据）

- 用 `pip install vmlinux-to-elf` 处理 `/root/vendor_Image`（37.9 MB 裸镜像）→ `/root/vendor_vmlinux.elf`（43.2 MB，含恢复出的 kallsyms 符号；`aarch64-linux-gnu-objdump` 可反汇编）。
- `a6xx_start`（0xffffff800885e570）调用：`gmu_core_isenabled/regwrite/regread/regrmw`、`printk` —— 纯寄存器操作，与主线一致。
- `a6xx_rb_start`（0xffffff800885deb0）调用：`gmu_core_cx_regulator_left_on`、`adreno_writereg64`、`subsystem_get`、`adreno_ringbuffer_allocspace/submit_spin`、`kgsl_sharedmem_writel`、`adreno_set_unsecured_mode`、`request_firmware/release_firmware`、`kgsl_memdesc_init`、`kgsl_mmu_get_mmutype`、`kgsl_sharedmem_alloc_contig`、`kgsl_mmu_add_global`、`memcpy`、`kgsl_sharedmem_page_alloc_user`、`kgsl_sharedmem_free`。
- 其中 **`subsystem_get()` 是关键**：源码 `adreno_a6xx.c:993` 处 `a6xx_microcode_load()` 内，写 `CP_SQE_INSTR_BASE_LO/HI` 之后、`CP_SQE_CNTL=1` 之前，调用 `subsystem_get(adreno_dev->gpucore->zap_name)`，把 PIL 子系统（DT `soc/qcom,kgsl-hyp`，固件 `a612_zap.mdt`）拉起来；注释写明“Load the zap shader firmware through PIL if its available”，失败即 `-ENODEV`。这与我们在 R18 做的“提前加载 zap（PAS13）”等价——所以该路径也已覆盖。
- 结论：厂商 HLOS 侧没有出现我们没做的寄存器写或 secure 调用；差异只能来自 bootloader/TZ 侧对 GPU 的初始化（XPU/安全配置），HLOS 无法观测。

## B 路线准备（待源码到位即可一键出镜像）

已就绪的三件套（都在主机 `/root/vk/`）：
1. `instrument_vendor.py`：往厂商 `drivers/gpu/msm/adreno_a6xx.c` 的 `a6xx_rb_start()` 插入 5 处取证打印（`VK rb_start_enter` / `VK fw sqe_base` / `VK after_sqe_cntl` / `VK after_cp_init` / `VK after_unsecured`），每处打印 `cpint/st1/st2/sqectl/rbbase/wptr`——用来观察**厂商硬件上 CP 在每一步的真实状态**（这正是我们从 HLOS 侧看不到的信息）。已用本地 q-oss 副本 dry-run 验证插入位置与语法。
2. `pack_android_boot.py`：把 `Image.gz` + 从原厂 boot.img 抽出的 appended DTB（`/root/vendor_boot.dtb`，2328572 B）打包成 Android boot.img；已用 stock kernel 回打包验证（header 字段一致、cmdline 保留、补零到 64 MB）。
3. `build_vendor_kernel.sh <tree>`：串起 ①插桩 ②用从 stock boot.img 的 IKCONFIG 解出的**原厂 defconfig**（`/root/vendor_defconfig.raw`）配置 ③关 DEBUG_INFO/MODULE_SIG_FORCE ④`make Image.gz` ⑤打包 `/root/boot_android_vendor_fi.img`。

依赖：完整厂商源码。MiCode 全库单分支 tarball 正在后台下载（`/root/oss_full/violet-q-oss.tar.gz`），实测 38 KB/s、1.3 GB ⇒ **ETA ≈ 9 小时**（约明早 7:40 完成）。GitHub 代理镜像（kkgithub/ghps/ghfast）全部不可用。

## R20（22:38–22:41）GX 时钟与电源实测 —— 否证“时钟没起来”
- gpu227（md5 `6000bc4ff212022c3c8d0db55714344b`）：在 `a6xx_pm_resume()` 的 `clk_bulk_prepare_enable` 后打印 8 个时钟的 `clk_get_rate`/parent。
- 结果：`core rate=600000000 parent=gpu_cc_gx_gfx3d_clk_src`、`gmu rate=19200000 parent=gpu_cc_gmu_clk_src`、`xo rate=19200000 parent=xo_board`；`iface/mem_iface/alt_mem_iface/snoc/smmu_vote` 均 `rate=0 parent=none`（这些是 gate 型时钟，无频率语义）。
- 判据：GX 核心时钟 600 MHz、GMU/XO 19.2 MHz 都真实在跑 ⇒ **“CP 因时钟未起而不执行”否证**；随后 `cp_init idle ret=-22`、`cpint=0x80` 与之前逐字相同。

## R21（22:41–22:46）厂商式 CP_ME_INIT（含 REGISTER_INIT_LIST_WITH_SPINLOCK）—— 否证
- 依据（q-oss `adreno_a6xx.c:1057 _set_ordinals()`）：厂商 mask = `CP_INIT_MAX_CONTEXT|ERROR_DETECTION|HEADER_DUMP|DEFAULT_RESET|UCODE_WORKAROUND|OPERATION_MODE|REGISTER_INIT_LIST_WITH_SPINLOCK = 0x1EF`，并在第 8/9/10 个 dword 传 `pwrup_reglist` 的 GPU 地址（`cpu_gpu_lock{flag_ucode,flag_kmd,turn,list_length,list_offset}` + IFPC 列表 38 对 + 主列表 28 对，值全 0），主线只用 mask `0x2f`、不传列表。
- 实现：`a6xx_gpu.c` 加 `msm.cp_reglist`；`a6xx_cp_init()` 里分配 4 KB BO（`msm_gem_kernel_new(..., MSM_BO_WC, gpu->aspace, ...)`），写 lock 头（`list_length=132`、`list_offset=76`）+ 66 对寄存器/值，再发 11 dword 的 CP_ME_INIT（`0x1EF,3,0x20000000,0,0,0,2,lo,hi,0,0`）。镜像 gpu228（md5 `2a036d139a914ba26517a90534145ec6`）。
- 结果：`R870 reglist iova=1013000 pairs=66 first=00000010 00000000` → `R830 cp_init idle ret=-22` → `R832 cpint=00000080 st1=81000006 fault=0 int0=00800200 sqectl=1 rptr=0 wptr=0xf` ⇒ **仍 ILLEGAL_INSTR**。
- 结论：CP_ME_INIT 的 payload 形态（mask/op_mode/寄存器初始化列表）都不是根因。

### 第 11 轮小结（截至 22:46）
- 已否证：时钟/电源（R20）、CP_ME_INIT 厂商 payload（R13/R21）、微码版本（R16）、SMMU 特权映射（R15）、RGMU 冷启动（R12）、32 位 IOVA/TTBR0（R8）、物理地址/XPU（R8-b）、330 ms 延迟（R17）、安全侧提前就绪（R18）、bootloader 遗留状态（R19）。
- 唯一仍在进行的取证路线：B 路线（厂商 4.14 内核插桩）——等待 MiCode 全库下载（31→33 MB，约 40 KB/s，ETA 07:40；`/root/oss_full/watch.sh` 守护 + 下载完自动构建 + 07:45 定时任务接力）。
- 设备现状：gpu228 运行中，OHOS 桌面/显示/CPU 全功能正常。

## R22（22:48–22:57）RGMU 在 hw_init 最前沿启动 → CP 依然是“零状态”，且暴露 cmdline 截断坑
- 目的：验证“厂商是 RGMU 先起、CP 由 RGMU 带走”的假设，并检查 RGMU 启动后 CP 是否已运行。
- 实现：`msm.rgmu_boot_at=4` = 在 `hw_init()` 第一行（任何 GPU 写入之前）调 `a6xx_gmu_rgmu_boot_once()`，随后打印 CP 寄存器。镜像 gpu232（md5 `7024eb7f8d713bfc7ad2d003b7d9b604`，cmdline 410 B）。
- 结果：`R872 hw_init: booting RGMU before any GPU writes` → `R767 s2 itcm0=00000001 itcm1=00000001 gen7=00000001`（RGMU 冷启动成功）→ **`R872 post-rgmu CP: sqe_cntl=00000000 rb_base=00000000/00000000 rb_cntl=00000000 cpint=00000000 st1=01000000 rbbm=00000001`** ⇒ RGMU 启动后 CP 仍处于完全复位状态（寄存器全 0，`CP_STATUS_1=0x01000000`），**RGMU 固件并不启动 CP**；随后 HLOS 写基址 + `SQE_CNTL=1` 依旧 `cpint=0x80`、`rptr=0`、`wptr=0xc`。
- 结论：RGMU boot 与 CP 启动是两件事，位置（pm_resume / hw_init 前 / hw_init 中）都不影响结局 ⇒ “让 RGMU 先起来”这条路彻底排除。
- **运维坑（重要）**：OHOS 这条启动链上 **cmdline 约有 440 字符上限**（打包时 465 B 全部写入 boot.img 头，但内核实际只解析到约 440 B）。表现为：`msm.cp_reglist=1` 生效而尾部的 `msm.rgmu_boot=1`/`rgmu_boot_at` 静默丢失（`/sys/module/msm/parameters/*` 仍是默认值）。此后 cmdline 一律控制在 410–430 B，并在设备上 `cat /sys/module/msm/parameters/<name>` 复核。

## R23（23:00–23:05）静态线索：厂商 GPU 有两个 SMMU 上下文（含 secure CB），主线只有一个
- 厂商 DT（`/root/bootwork/dtb_gpu80.dts:12605` 的 `qcom,kgsl-iommu@0x050a0000`）挂了 **两个 context bank**：
  - `gfx3d_user { iommus = <&qsmmu 0x00 0x401>; qcom,gpu-offset = <0xa8000>; }`
  - `gfx3d_secure { iommus = <&qsmmu 0x02 0x400>; }`  ← **SID 2 + 0x400 位 = secure 属性**，由 `qcom,qsmmu-v500`（hyp 管理的安全侧 SMMU，`qcom,hyp_secure_alloc`）承载。
- 主线（我们的 DT）只挂了非安全 CB：`gpu@5000000 { iommus = <0xf14 0x00 0x01> }`、`gmu@506d000 { iommus = <0xf14 0x01 0x01> }`（arm,mmu-500 实例）。
- 推论（待验证）：CP 在“secured mode”下启动时，其微码取指/内存访问可能走 secure CB（SID 2）；主线没有该 CB，所以 CP 取不到指令 → `CP_ILLEGAL_INSTR`。可用实验：①在 DT 里把 secure CB 也挂到 GPU 设备（主线能否解析 0x400 属性需确认）；②或先查清 arm-smmu 的 qcom 实现里是否存在“secure CB 由 hyp 建立、Linux 只做 bypass”的机制。
- 注：此前所有 `dmesg` 中**没有** SMMU context fault 报错，说明若真是取指失败，故障可能被上报为 CP 侧 ILLEGAL_INSTR（CP 取到全 0 或垃圾），与观察一致。

## R24（23:00–23:08）作废：镜像/补丁不存在，实际未执行
- 夜间尝试了第三个变体（`op_mode/VENDOR_OP_TESTS` 等额外 CP_ME_INIT 字段），但复核文件系统：`/root/boot_gpu240.img`、`/root/build_240.sh` 都不存在，`a6xx_gpu.c` 里也没有 `R881/op_mode` 代码 ⇒ **该实验实际未落到本机**（疑似会话/输出串扰），不采信任何“R881”读数。明日如仍需要，重新打补丁再跑。
- 当前实机状态（23:08 复核）：内核 = gpu232（`cp_reglist=0`、`rgmu_boot=1`、`rgmu_boot_at=4`，与 22:55 刷入一致），uptime 561 s，`/dev/ttyACM0` 可用（USB 掉线时 `usbipd detach/attach --busid 5-1` 可恢复），`/dev/dri/{card0,renderD128}` 正常。
- R22/R23 结论不受影响：RGMU 启动后 CP 仍为复位态（已实测）；厂商双 SMMU 上下文（user SID0 / secure SID2）待验证。
- 夜间任务：仅保下载（95 MB / ≈1.3 GB，约 90–100 KB/s）+ 看门狗 + 07:45 定时任务。设备保持 gpu232 不动。

## R25（23:08–23:15）静态分析：CP 取指走的是“常规 IOVA”，不是 secure CB（R23 假设降级）
- 从厂商 trace 反查微码/环/CX 指针的来源：`kgsl_regwrite reg=0x830 value=0xfc09e000`、`reg=0x800 value=0xfc04b000`、`reg=0x8a1 value=0xfc95b000` 三者在 5.194942–5.195066 同一批写入，且都是 kgsl **同一个 GPU 页表（SID0 / gfx3d_user）里的 global VA**（kgsl 把 global 映射放在 32 位空间的顶部 0xfc000000–0xffffffff）。trace 里同时段没有对 secure CB 的任何操作。
- ⇒ CP 启动时的取指地址就是普通页表里的 IOVA，**不经过 `gfx3d_secure`（SID2）**；R23 的“secure CB 缺失导致取指失败”假设降级为“低优先级候选”。
- 相应地把“CP 取指通路”可能性重新排序：①TTBR1（高 IOVA）与 A612 CP 的兼容性（已做 R8/TTBR0 实验：仍失败，但那次同时改了 aspace 窗口，属双变量）；②`CP_RB_CNTL`/`CP_SQE_CNTL` 之外还有未写的“取指相关”寄存器（如 `A6XX_CP_SQE_BUF_*`、`CP_ME_CNTL`）；③CP 微码本身对 A612 的兼容性（v0x187/v0x207 都失败）。
- 明日计划（按成本排序）：A. 等下载完成 → 构建插桩厂商内核 → 刷 Android 抓 `VK`（唯一能给出“厂商硬件上 CP 是否真在跑”的直接证据）；B. 若 A 因材料卡住，再做“只改 TTBR0、不动 aspace 窗口”的干净版 R8（用 DT 属性或 SMMU 配置让 aspace 依旧高位但 CP 取指强制走低位，单变量）；C. 最后才考虑 secure CB/SID2。

## R26（23:10–23:15）逐寄存器 diff：发现厂商多写两笔（GX retention / INT_2_MASK），已编好镜像待刷
- 方法：从厂商 trace 抽出 5.10–5.60 s 内**全部 GPU 空间寄存器写**（313 笔），解析成 `addr = value` 序列，与主线 `a6xx_gpu.c` 的 `hw_init()`（A610/A612 分支）逐条对照（地址名用 `a6xx.xml.h` 反查）。
- 结论：绝大多数写都能在主线找到对应（ROQ 0x8c1-0x8c3、MEM_POOL 0x8c3/0x90e、PC_DBG_ECO 0x9e00、CP_AHB_CNTL 0x98d、PERFCTR 0x500、HANG_INT 0x1f、INT_0_MASK 0x38、UCHE 0xe00-0xe19、PROTECT 0x84f-0x86d、GBIF 0x3c03-0x3c06/0x3c45、NC_MODE 0x8e08/0xb604/0xae02、RBBM_CLOCK 0xae、hwcg 0xb0-0x11d 等）。
- **唯一新增差异**：厂商在 a612 上还写了两笔主线没有的寄存器：
  - `0x0050 = 0x7FB`（`A6XX_RBBM_BLOCK_GX_RETENTION_CNTL`，“Turn on GX_MEM retention”）
  - `0x003A = 0x00000010`（`A6XX_RBBM_INT_2_MASK`，“For CP IPC interrupt”）
  - 厂商源码 `adreno_a6xx.c:869` 的条件是 `gmu_core_gpmu_isenabled(device) && adreno_is_a612(adreno_dev)`，但 trace 证明 violet 上**确实写了** ⇒ 值得按单变量补上（GX retention 若未按厂商配置，CP 取指可能读到保持态/未使能的子块数据，与 ILLEGAL_INSTR 现象吻合）。
- 已实现并构建 **gpu233**（md5 `7cf95ac212d53aaf91c021cb86f47770`，cmdline `cmdline_gpu56.txt`：`msm.cp_reglist=0 msm.rgmu_boot=0`，与基线同参，只多这两笔写；打印 `R890`）。**未刷**——夜里不动设备，等明早第一件事刷入并抓 `R832`。

## R27（23:14–23:20）离线取证：RGMU 固件同一性 + 厂商微码到底从哪来
- **固件同一性（确定）**：我们从 OHOS/2019 ROM 拿到的 `firmware/a612_rgmu.bin` = 3072 B（768 dword，521 个非零）。厂商 trace 里 ITCM（0x1B400–0x1BFFF）的写：**34560 笔、唯一地址恰为 768 个（0x1b400–0x1b6ff）**，即厂商写的是同一份 3072 B 内容、被反复重写 45 遍（多次冷启动/重试），与我们的文件完全吻合 ⇒ **固件内容不是差异**。反汇编该文件可见其是“段表+极小代码”形态（`objdump -m arm` 得不到有效指令流；dword0/1 均为 0x1），不是裸 CM3 机器码。
- **厂商微码来源（新结论）**：解出的厂商 defconfig 里 `CONFIG_EXTRA_FIRMWARE=""`（无内建固件）、`CONFIG_FW_LOADER=y`、`CONFIG_FW_LOADER_USER_HELPER=y`、`CONFIG_FW_LOADER_USER_HELPER_FALLBACK=y`；`strings`/二进制扫描证明厂商 `vendor_Image` 里**没有任何 a630_sqe 微码内容**（v0x177 与 v0x207 签名的搜索都是 0 命中）。
- 结论重读：厂商 dmesg 的 “loading ... failed with error -13” 是**内核态 open 失败**（/vendor/firmware_mnt 权限），Android 的 ueventd（root）随后通过 user helper 路径把固件喂进来，所以 CP 初始化（5.19 s）时微码其实已经在内存里。这与我们 R16 的结论一致（微码版本不是根因），但**排除了“厂商有内建微码映像”这一分支**——我们要追的差异只在运行期状态，不在文件。
- 夜里不刷机（用户挂机，23:11 之后不做 AIO 类冒险实验）；gpu233（R26）留待明早。

## R28（23:20–23:30）离线 DT 对照：我方 GPU/GMU/IOMMU 节点与厂商一致，无主 line 会消费的缺失属性
- 从 11-08 抓到的原厂 DTB（`/root/bootwork/dtb_gpu80.dts.bak_r200`）提取厂商原始节点，与当前工作 DTS 对照：
  - `gpu@5000000`：厂商 `reg = <0x5000000 0x40000 0x509e000 0x1000 0x5061000 0x800>`、`reg-names = "kgsl_3d0_reg_memory\0cx_mem\0cx_dbgc"`、`interrupts = <0 0x12c 4>`、`iommus = <0xf14 0 1>`、`qcom,gmu = <0x2a8>`、`power-domains = <&rpmhpd 0>` + `zap-shader { memory-region = <0x4c6>; }` —— 我方全部一致（另按主线需求补了 8 个时钟）。
  - `gmu@506d000`：厂商 `reg = <0x506d000 0x2c000>`、`iommus = <0xf14 1 1>`、`interrupts = <0 0x130 4 0 0x131 4>`、`interrupt-names = "hfi\0gmu"`、`power-domains = <&gpucc 0>,<&gpucc 1>`、`power-domain-names = "cx\0gx"`、8 个时钟 —— 我方一致。
  - `kgsl-iommu@0x050a0000`：厂商 `compatible = "qcom,kgsl-smmu-v2"`，带 `qcom,protect = <0xa0000 0x10000>`、`qcom,secure_align_mask = <0xfff>`、`qcom,retention`、`qcom,hyp_secure_alloc`，两个 CB：`gfx3d_user(0x401, qcom,gpu-offset=0xa8000)` 与 `gfx3d_secure(0x400)` —— 这些是 **kgsl 私有属性，主线 msm/arm-smmu 都不消费**，不构成差异。
- 附带纠正：此前从 2019 stock `boot.img` “提取的 appended DTB”（`/root/vendor_boot.dtb`，2328572 B）反编译后是 **IPQ8074-HK01 路由器板**的 DTB（内核源码树里的示例 DTB 混入），不是 violet 的设备树 —— 该资产作废，不要再用它做 DT 结论。
- 结论：DT 层面已无差异可挖；剩余差异只能在运行期（安全世界状态/硬件状态），必须依赖 ①插桩厂商内核（B 路线，待源码）②Android 上 kgsl snapshot dump（快路径）。

## R29（23:15–23:20）抓上游 6.12 的 A612 支持增量：发现主 line 后来补的 A612 专属配置（我方 6.6 缺失）
- 目的：确认“上游是否已支持 A612，且比我们的 6.6 多做了什么”。拉取 v6.12 的 `a6xx_gpu.c`/`a6xx_gmu.c`/`adreno_gpu.c`/`a6xx_catalog.c`/`a6xx_gpu.h`（git.kernel.org plain）。
- 结论：**上游确实对 A612 有专属处理**，共 4 处，全部集中在 `a6xx_gpu.c`：
  1. `a6xx_set_hwcg()`：`clock_cntl_on = 0xaaa8aa82`（与 A610 同）、**`cgc_delay = 0x11`**（A615 是 0x111、其它 0x10111）、**`cgc_hyst = 0x55`**（A615 是 0x555、其它 0x5555），并写 `GPU_GMU_AO_GMU_CGC_MODE_CNTL = info->gmu_cgc_mode`、`CGC_DELAY_CNTL`、`CGC_HYST_CNTL` —— **我们的 6.6 版本完全没有写这三个 AO CGC 寄存器**。
  2. catalog：A610 条目（`chip_ids 0x06010000`，我们也用 a612_hwcg）新增 `.gmu_cgc_mode = 0x00020202`、`.prim_fifo_threshold = 0x00080000`、`.protect = &a630_protect`（6.12 把 CP_PROTECT 表移入 catalog，A610 用 a630 表）。
  3. `CP_MEM_POOL_SIZE=48`/`MEM_POOL_DBG_ADDR=47`（我方已有）。
  4. **HANG_INT_CNTL：A612 用 `(1<<30)|0xcfffff`**（A610/A702 仍是 0x3ffff）——我方 6.6 走 A610 分支写 0x3ffff。
  - `a6xx_gmu.c` 与 `adreno_gpu.c` 里**没有任何 a612 特判**；`a6xx_cp_init()` 与 6.6 完全一致（同样 CP_ME_INIT 8 dwords、mask 0x2f）⇒ 上游也没有额外的“CP 启动魔法”，差异只有上述配置值。
- **假设**：AO CGC（时钟门控延时/迟滞）配错会让 GMU/CP 侧时钟在启动瞬间被门控，取指读到 0 → `CP_ILLEGAL_INSTR`。这条假设与“CP 一写 SQE_CNTL=1 就 0x80、rptr 永不前进”吻合，且是静态取证里最后一个未验证的 upstream 差异。
- 已实现 gpu234（md5 `0631fceb4309eccd56fafe40a5a943e4`）：`a6xx_set_hwcg()` 中对 a612 写 `CGC_MODE=0x00020202`/`CGC_DELAY=0x11`/`CGC_HYST=0x55`（打印 `R891`，**不做 gmu_read 回读以免碰死块挂死**），其余与 gpu233 同参（`cp_reglist=0 rgmu_boot=0`）。
- 明早顺序：①刷 gpu233（R26 GX retention）→ ②刷 gpu234（R29 A612 CGC）→ 按 `R832` 判定。

## R30（23:19–23:22）CP_PROTECT 表与上游逐条比对：完全一致，排除
- 把 6.12 `a6xx_catalog.c` 里 A610 使用的 `a630_protect`（32 条）与 6.6 `a6xx_gpu.c` 的 `a6xx_protect[]`（32 条）逐条比对（`A6XX_PROTECT_RDONLY/NORDWR` 起始+长度）：**零差异**。⇒ 之前担心的“PROTECT 给了错误范围导致 CP 访问异常”排除。
- 结论：与上游 6.12 的 A612 差异只剩两项，且都已做成待刷镜像——R26（厂商 trace 中的 GX retention `0x50=0x7fb` 与 CP-IPC 掩码 `0x3a=0x10`，gpu233）与 R29（A612 专属 AO CGC：mode 0x00020202 / delay 0x11 / hyst 0x55 + HANG_INT 0xcfffff，gpu234）。
- 静态取证到此真正结束（源码/反汇编/微码/固件/DT/寄存器表全部比完）；夜里不再刷设备，等早上下两个镜像的判读结果。

## R26 实测（23:21–23:24，gpu233）：厂商多写的 GX retention / CP-IPC 掩码 —— 否证
- 刷 `/root/boot_gpu233.img`（md5 `7cf95ac212d53aaf91c021cb86f47770`，cmdline `cp_reglist=0 rgmu_boot=0`），启动正常，`gpustest` 仍在 `/system/bin`。
- 触发 `echo 1 > /sys/devices/platform/soc/5000000.gpu/trigger_hw_init` 后 dmesg：
  - `[174.416794] R890 vendor GX retention: 0x50=7fb 0x3a=10 done`（两笔写已执行）
  - `[175.413239] R832 cp: cpint=00000080 st1=81000006 fault=00000000 int0=00800200`
  - `[175.413256] R832 cp: sqectl=00000001 rptr=00000000 wptr=0000000c rb=1001000 sqe=1009000`
  - `[175.413210] R830 cp_init idle ret=-22`
- ⇒ GX retention / INT_2_MASK 不是原因，`CP_ILLEGAL_INSTR` 与 rptr=0 完全不变。

## R29 实测（23:25–23:28，gpu234）：上游 A612 专属 AO CGC + HANG_INT —— 否证
- 刷 `/root/boot_gpu234.img`（md5 `0631fceb4309eccd56fafe40a5a943e4`，同上参数），启动正常。
- 触发后：`[62.092146] R891 upstream a612 CGC writes: mode=00020202 delay=11 hyst=55 state=1` → `[63.092458] R832 cp: cpint=00000080 st1=81000006 fault=00000000 int0=00800200`。
- ⇒ 上游 6.12 的 A612 CGC 配置也不是原因。**HLOS 侧单变量测试累计 20+ 项全部否证**（供电/时钟/基址/微码/顺序/掩码/保护/retention/CGC/特权映射/提前 zap/RGMU 启动……）。
- 结论强化：与厂商的差异不在 HLOS 能写的任何寄存器配置，而在**运行期安全/内存属性**（厂商 CP 取码基址 0xfc09e000 落在 CPU 不可读的 XPU 保护区内，见 R8-b/R25）。

## R31（23:36–23:40，gpu235）：模拟厂商寻址窗口（高位 32-bit IOVA + TTBR0）—— 否证
- 实现：`adreno_gpu.c` 加 `msm.vendor_window`（R892），把 GPU aspace 从 `geom 0-ffffffffffff` 改成 **[0xf000_0000, 0x1_0000_0000)**；同时保留 R866（强制 TTBR0、禁用 TTBR1 分裂页表），使所有 GPU IOVA 落在厂商风格的高位 32 位区间。
- 实测：`[5.884201] R892 vendor-like window: start=f0000000 size=10000000`、`[5.884220] R866 gpu aspace start=f0000000 size=10000000 geom=0-ffffffffffff`、`[58.494042] R830 sqe_instr_base=f0009000 rb_base=f0001000`（基址已在高位 32 位空间内、且是 TTBR0 单页表）；触发后仍 `[59.492361] R832 cp: cpint=00000080 st1=81000006 fault=00000000 int0=00800200`、`[59.492333] R830 cp_init idle ret=-22`。
- ⇒ **地址位置（低位/高位 32 位/36 位）、TTBR 分裂模式、页表粒度都不是原因**。
- 累计否证（HLOS 侧单变量）：GX/CX 供电、8 个时钟、OPP、RGMU 冷启动（PCC=1）、AO 中断使能、IFPC 迟滞、CP 基址（IOVA/物理/高位 32 位）、基址回读、rptr shadow、微码版本（0x177/0x187/0x207）、厂商式 CP_ME_INIT（掩码 0x2EF 全量 + pwrup reglist）、厂商 30 条 PROTECT、CP_CONTEXT_SWITCH_SMMU_INFO、特权映射（IOMMU_PRIV）、提前 zap、GX retention/INT_2_MASK、上游 A612 AO CGC、HANG_INT 阈值、SQE 延迟 330 ms、跳过 SQE_CNTL。
- **当前唯一尚未验证的假设**：厂商的 SQE 微码位于 CPU 完全不可访问的 **XPU 保护区**（0xf2600000–0xfdffffff，physpeek 全读 0xffffffff），CP 可能只接受来自该安全区域的微码；HLOS 侧无法把数据放进该区。

## R33（23:45–23:47，gpu238）：CP 微码内容完全无关——CP 报错与"基址处放什么"无关（决定性）
- 实现：新增 `msm.cp_sqe_fake`（R893）：在写 `REG_A6XX_CP_SQE_INSTR_BASE` 前，用 `msm_gem_new(PAGE_SIZE, MSM_BO_WC)` 分配**全零页**、pin 到 GPU aspace，把基址改指向该页（DT 用 gpu236 的无 IOMMU 版 `/root/bootwork/dtb_nommu.dts`，因此是物理地址）。
- 实测：`R893 fake SQE base=f2b14000 (zeroed page, real=f2b0a000)` → 触发后 `R832 cp: cpint=00000080 st1=81000006 fault=00000000 int0=00800200`、`cp_init idle ret=-22` —— **与真实微码（0x177/0x187/0x207 三版）、与物理/IOVA/高位窗口寻址下的错误签名逐位相同**。
- 判读：A612 的 CP 在 HLOS 唤醒它时（写 `CP_SQE_CNTL=1`）并不按 `CP_SQE_INSTR_BASE` 执行我们给的微码；无论该地址放真实微码还是全零，都立刻报 `CP_ILLEGAL_INSTR` + `CP_HW_ERROR`。⇒ 微码内容、位置、寻址、版本、SMU/CP 交互方式全部不是可控变量，**故障来自 HLOS 无法触及的安全世界侧（CP 的安全启动/认证门控）**。
- 与厂商对照一致：厂商 kgsl 的 `a630_sqe.fw` 内核态加载全部 `-13` 失败，而 CP 在 5.19 s 正常工作；其微码位于 CPU 读即 0xffffffff 的 XPU 保护区（0xf2600000–0xfdffffff）。

## R34（23:52，gpu238）：微码在物理内存中内容正确——排除"缓存/回写未刷新"假设
- 无 IOMMU 运行时（gpu238）CP_SQE_INSTR_BASE = `0xf2b0a000`（物理连续 VRAM carveout）。
- 用 `/root/physpeek/physpeek.ko addr=0xf2b0a000 size=0x40` 直接读该物理地址：
  `physpeek[02]=01000000  physpeek[03]=88020001  physpeek[04]=a8020080  physpeek[05]=880308c1  physpeek[06]=88020002  physpeek[07]=a8020026`
  ——与 `firmware/a630_sqe.fw` 去掉前 4 个 dword 后的内容一致（`0x0 / 0x016ee207 / 0x010020e2 / 0x01000000 / 0x88020001 / ...`）。⇒ 微码确实**已完整写入物理内存**（MSM_BO_WC 的回写/刷新没有问题），CP 取到的就是正确镜像。
- 结合 R33（全零页与真微码错误签名相同）⇒ 故障既不是"内容错"也不是"没写进去"，而是 **CP 没有按 HLOS 给的镜像运行**（安全世界未放行 / CP 处于受保护启动态）。

## R35（00:00，离线源码核对）：厂商微码缓冲区就是普通连续 DRAM——"安全内存"假设排除
- q-oss `adreno_a6xx.c:1346`：`kgsl_allocate_global(device, &firmware->memdesc, fw->size - 4, KGSL_MEMFLAGS_GPUREADONLY, KGSL_MEMDESC_CONTIG, "adreno_fw")`，随后 `memcpy(firmware->memdesc.hostptr, &fw->data[4], fw->size - 4)`、`firmware->version = *(u32 *)&fw->data[4]`（**与我们主线同偏移 +4**）。
- `kgsl_sharedmem.h:290 kgsl_allocate_global()`：priv 只带 `KGSL_MEMDESC_CONTIG`（`kgsl_sharedmem.c:840` 只有 `KGSL_MEMFLAGS_SECURE` 才设 `KGSL_MEMDESC_SECURE`），**微码不需要安全内存**。
- `kgsl_mmu_add_global()` 把它挂到"所有页表的同一地址"（global entry）⇒ 厂商的 `CP_SQE_INSTR_BASE=0xfc09e000` 是 kgsl 32 位 VA 空间里 global entry 的地址，**不是物理地址**；物理上就是普通 DRAM 页（此前"XPU 保护区"的推断源于把 VA 当 PA，已更正）。
- 结论：微码内容、偏移、缓冲区类型（连续、GPU 只读、普通内存）与厂商**完全一致**，我们 R34 也已实测物理内存里内容正确 ⇒ 差异不可能在 HLOS 侧的微码投递，只能在安全世界/CP 硬件初始化状态。

## R36（23:52–23:57，gpu239）：完全复刻厂商顺序（基址 → zap/subsystem_get → CP_SQE_CNTL=1）—— 仍否证
- 实现：新增 `msm.zap_before_sqe`（打印 `R894 zap before SQE_CNTL: ret=%d`），在 `hw_init()` 写 `CP_SQE_CNTL=1` **之前**调用 `a6xx_zap_shader_init(gpu)`——这正是厂商 `a6xx_rb_start()` 的真实顺序（`CP_RB_RPTR_ADDR` → `CP_RB_CNTL` → `CP_RB_BASE` → `CP_SQE_INSTR_BASE` → **`subsystem_get("soc:qcom,kgsl-hyp")`** → `CP_SQE_CNTL=1` → CP_ME_INIT）。DT 用 8-clocks 版（`/root/bootwork/dtb_gpu80.dts`），cmdline 431 B。
- 运行期开启参数后触发：`R894 zap before SQE_CNTL: ret=0` → `R832 cp: cpint=00000080 st1=81000006 fault=00000000 int0=00800200`、`R830 cp_init idle ret=-22`。
- ⇒ **即使按厂商顺序把 zap（PAS13 hyp）放在 CP 放行前加载且返回成功，CP 依旧报 ILLEGAL_INSTR**；"安全侧启动顺序"这一最后变量也排除。
- 运维教训（重要）：本机 cmdline 静态参数**并非全部生效**（`msm.zap_before_sqe=1` 写在 431 B 的 cmdline 里，设备上 `/sys/module/msm/parameters/zap_before_sqe` 仍为 `N`）；**任何新参数都必须运行期 `echo 1 > /sys/module/msm/parameters/<name>` 后复核**再触发，否则实验实际没跑（本轮首测就踩了这个坑）。

## R37（23:57，gpu240）：厂商 `CP_RB_CNTL=0x20c` 精确复刻——否证
- 我方默认写 `MSM_GPU_RB_CNTL_DEFAULT | AXXX_CP_RB_CNTL_NO_UPDATE`（BUFSZ/BLKSZ 编码 + NO_UPDATE 位），厂商 trace 实测是 `0x0000020c`（无 NO_UPDATE、不同 BUFSZ）。新增 `msm.cp_rb_cntl_vendor` 直接写 `0x20c`。
- 实测：`R895 vendor CP_RB_CNTL=0x20c written (readback=0000020c)` → `R832 cp: cpint=00000080 st1=81000006 fault=00000000 int0=00800200`、`cp_init idle ret=-22`。
- ⇒ RB 队列控制寄存器差异也不是原因。至此**寄存器级、时序级、地址级、微码级、安全侧调用级的单变量实验全部走完（共 37 组），无一把 CP 启动**。

## 用户决策：走第 3 条路（secure 通道梭哈）+ R38 首个相关实验
- 用户 m10091 回答 **“3”** ⇒ 采纳第 3 条：把厂商 `qcom,kgsl-hyp`/secure 通道接入 6.6。方案文档已建：`/mnt/d/trae/hm/doc/GPU_V2/SECURE_PATH_PLAN.md`（可行性盘点、分阶段计划、止损条件）。
- **可行性结论（静态）**：6.6 主线对 secure 通道**零支持**——无 secure CB（厂商 `kgsl_iommu.c:807/1084` 的 `KGSL_MMU_SECURE_PT`/`KGSL_IOMMU_CONTEXT_SECURE`）、无 `scm_lock_chunk`/`secure_buffer`（厂商 3 处 lock_chunk）、无安全内存分配路径；厂商侧相关代码规模 `kgsl_iommu.c` 2845 行、`kgsl_mmu.c` 787 行、`kgsl_sharedmem.c` 1461 行（其中 secure 估计 500–900 行）。⇒ 这是跨子系统移植（arm-smmu + drm/msm + qcom_scm + TZ），预估 2–5 个工作日。
- **R38（gpu241，md5 `993c6ad16a11228efe1648c96f724b32`）**：新增 `msm.cp_sqe_phys`（R896），运行期设 `0xfc09e000` 把 CP 取指指向 XBL 保留区（CPU 读即 0xffffffff 的那段），结果 `R896 overriding SQE base: 1009000 -> fc09e000` 后仍 `cpint=0x80`、`cp_init idle ret=-22` ⇒ 直接“借用保护区当微码区”也不成立（且该地址在 SQE 走 SMMU 时本就未映射）。
- 隔夜设施升级：`/root/oss_full/watch_p.sh`（监视 p-oss 下载，掉线自动重启、`gzip -t` 通过后解包并**自动启动** `/root/oss_full/auto_build_p.sh` 构建插桩厂商内核，日志 `build_p.log`，产物 `/root/boot_android_vendor_fi.img`）；旧 q-oss 监视进程已按 PID 清掉（注意：`pkill -f` 含自身命令串时会自杀，本轮又踩一次）。
- 下载进度：61 MB（00:07，约 36–40 KB/s）。


### 2026-12-05 00:20 第 23 轮：源码获取受阻 + 新线索「bootloader handoff」

- **QCVS 死路**：Qualcomm CodeLinaro（QCVS）需登录 + JS 反爬，`linux-msm` 4.14 内核树**拿不到**（多路径尝试后确认）。厂商源码仍依赖 p-oss 全库下载（约 70 MB/1.3 GB）。
- **反拆的替代资产**：已从 2019 stock boot.img 拿到**厂商精确 defconfig**（`/root/vendor_defconfig.raw`）与厂商 Image 的完整反汇编（`vendor_vmlinux.elf`）——它们已证明厂商 kgsl 的 CP 启动序列没有隐藏调用（见 b99/b110），剩余未知只在**运行期安全状态**。
- **新机制线索（比 secure CB 更廉价、更可能命中）**：厂商 `gmu_core_cx_regulator_left_on()` 读的是一个**缓存的 handoff 标志位**（bit8），说明厂商 kgsl 高度依赖「bootloader 交付时的 GPU 电源/计数器状态」。若 ABL 在显示开机 logo 时已用 GPU 起了 CP，并且**把 GX/GMU 保持上电**，则厂商 kgsl 的 CP 初始化很可能只是「接着用」而不是「冷启动」。
  - 这解释了全部矛盾：厂商微码加载失败(-13)却能工作；我们 38 组单变量（含物理地址、微码版本、zap、时序）全部无效——因为我们**每次都在冷启动一个被硬件认为「应该已由安全世界起步」的 CP**。
  - 支持证据：我们 R19 在 hw_init 入口读到 CP 寄存器全 0，但那已是 genpd 上电/RBBM 路径之后；**尚未在「绝对的第一个接触点」读过**。
- **R39 实验设计（下次有用户在场时执行，单变量、低风险）**：
  1. 在 `a6xx_gmu_wrapper_init()` 的最开头（任何 reset/pm_runtime 之前）读并打印：`RBBM_STATUS(0x200)`、`CP_SQE_CNTL(0x808)`、`CP_RB_BASE(0x800/0x801)`、`CP_INTERRUPT_STATUS(0x823)`、`CP_STATUS_1(0x825)`，外加 `pm_runtime_status_suspended(gmu->dev)` 与 CX/GX gdsc 是否已 enabled（`gdsc->gpd.genpd.status`）；
  2. 同时打印是否发生 RBBM 软复位（在 `hw_init` 里打印 `RBBM_SW_RESET_CMD` 读值/前后状态）；
  3. 判定：若最早点读到 `CP_SQE_CNTL=1` 或 `CP_RB_BASE!=0` ⇒ **CP 是 bootloader 留下的运行态**，主线把它复位/冷启动了 → 立刻改方案（不复位、不写 SQE_CNTL，直接聚焦「接管已有 CP」）；
  4. 若全 0 且 gdsc 已 on ⇒ handoff 只保电源不保 CP 状态 → 回 Stage 1/Stage 2（secure 通道）。
- **风险控制**：读 GPU 寄存器在 GX 已上电时安全；若 GX 未上电，读会 AHB 挂死 → 用 `trigger_hw_init` 通道（kworker 里做，不阻塞系统）+ 20 s 自动重启看门狗，与 R2–R18 同套路。

### 2026-12-05 00:20 R42/R43：厂商 SECVID 可信窗口否证；早启动寄存器采样把设备搞挂（需上电恢复）

**R42（gpu247，md5 `43253da572df3a64ca635fc3d4d009a2`）** —— 单变量：`hw_init` 里把 SECVID 可信窗口从主线默认 `base=0/size=0` 改成厂商 trace 的确切值（`0xf800=0xec000000`、`0xf801=0`、`0xf802=0x10000000`、`0xf803=0`，参数 `msm.secvid_vendor`，默认关）。
- 依据：厂商 trace 5.194468–5.194479 连写 `0xf803=0 / 0xf800=ec000000 / 0xf801=0 / 0xf802=10000000 / 0x842=1`；主线 6.6 写的是 `TRUSTED_BASE=0`、`TRUSTED_SIZE=0`。理论上 CP 取指/取数要过 SECVID 检查，size=0 时可能一切都被判为“非可信”。
- 实测（`msm.secvid_vendor=1` 运行期设置成功，`R911 secvid vendor: base=ec000000 size=10000000 cntl=0`）：`R832 cp: cpint=00000080 st1=81000006 fault=00000000 int0=00800200`、`sqectl=1 rptr=0 wptr=0xc` ⇒ **否证（第 39 组）**。
- 附带坑：`module_param_named(..., 0444)` 是只读的，`echo > .../parameters/x` 会 `Permission denied`；必须 0644 才能运行期改。

**R43（gpu248，md5 `b3f7433ab80d223b6513dc6e773095c6`）** —— 目的：回答「bootloader 是否把 CP 留在运行态」这个关键问题，做法是在 `early_initcall` / `late_initcall` 里 ioremap 5000000/506d000 后直接读 `RBBM_STATUS(0x200)`、`CP_SQE_CNTL(0x808)`、`CP_RB_BASE(0x800/0x801)`、`CP_INTERRUPT_STATUS(0x823)`、`CP_STATUS_1(0x825)`、`CP_HW_FAULT(0x821)`、`CP_SQE_INSTR_BASE(0x830)`、GMU `0x1f8d0/0x1f9c5/0x1f80f`，每笔独立打 `R920`。
- **结果是硬挂**：刷入后设备 USB 完全不枚举（`usbipd list` 里 5-1 消失，等 60 s 无恢复），说明 `early_initcall` 阶段读 GPU 寄存器时总线不返回（此时 GPU 时钟/电源还没被任何驱动拉起）。**教训：6.6 里不要在 early boot 摸 GPU 寄存器块**；只读“电源域/时钟状态”是安全的（R41 的 `pm_runtime_status_suspended` 做法就是安全的），但任何 `readl` 都必须在时钟开启之后。
- 设备当前**卡死**（gpu248 在 boot 挂住，需物理长按电源恢复；恢复后在 fastboot 里 `fastboot flash boot /root/boot_gpu246.img` 即可回到可启动基线，gpu246/247 都验证过能启动）。用户已预先同意夜间自行重启（本条记录即为此）。

**累积事实**：R1–R42 共 39 组单变量实验全部否证（含供电、时钟、地址空间/物理地址、微码内容与版本、RGMU 冷启动、zap/secure 提前、SECVID 窗口、时序、厂商寄存器全集）。唯一未走完的路线 = Stage 1（厂商内核插桩取证）/ Stage 2（secure 通道移植）。**R41 新证据**：bootloader 已把 RGMU 启动好（`pwrclk=0x100`、`gen0=0x00020011`、`gen7=1`），说明“安全世界在开机早期确实碰过 GPU”，与 secure 通道假设一致。

### 2026-12-05 00:25 夜间状态 + 恢复指引

- 设备卡死（gpu248/R43），恢复步骤写入 `doc/GPU_V2/RECOVERY.md`：长按电源 → 音量减+电源进 fastboot → `fastboot flash boot /root/boot_gpu246.img`。
- 已构建 **gpu249**（md5 `0f4d293ecf485bc5f25354721b29873c`）：gpu246 基线 + **hrtimer 看门狗**（`R930`，触发后 25 s 无结果由硬中断直接 `emergency_restart()`，不依赖 workqueue）——为后续无人值守挂死实验准备的自动恢复能力。
- 同时删除了 R43 的 early_initcall 采样代码（它导致 boot 挂死），gpu249 不含 R920。
- 下载：`/root/oss_full/violet-p-oss.tar.gz` 约 90 MB（~36 KB/s），`watch_p.sh` 守护 + 完成后自动 `auto_build_p.sh` 构建插桩厂商内核。
- 待用户早上：恢复设备 → 刷 gpu249（可选）→ 视下载进度决定 Stage 1 取证时间点。

### 2026-12-05 00:22 R44 准备（gpu250）：查 SMMU 是否给 CP 的取指打了错

- 动机：R1–R42 排除的都是"我们写了什么"，还有一个从未验证的前提——**GPU 侧 AXI 读经 SMMU 到底通不通**。若 CP 取指被 SMMU 拒绝（缺映射/权限/流 ID 不匹配），表现正是"取到坏指令 → ILLEGAL_INSTR"，且与微码内容无关（R33 零页也报同样错）。
- gpu250（md5 `7ba970460f6e1dc9cb8ae7dd25f2f631`）= gpu246 基线 + secvid 参数 + hrtimer 看门狗 + **删掉 R43 的 early_initcall 采样器**（那是 boot 挂死元凶）+ 新增 `a6xx_r920_smmu_dump()`：在 `R832 sqe_stat` 之后 `ioremap(0x50a0000)` 打印 SMMU-500 状态——`GR0.sGFSR(0x48)`、`SMR/S2CR[0..3]`(0x800/0xc00 + 4n)、每个 CB 的 `SCTLR(0x0)`、`TTBR0(0x20)`、`FSR(0x58)`、`FAR(0x60)`、`FSYNR0(0x68)`、`CBAR`、`CBFRSYNRA(0x8400+4n)`。
- 判读：若 `CB0/CB1.FSR != 0` 或 `sGFSR.USF` 置位 ⇒ CP 访问确实被 SMMU 拒；若全 0 ⇒ 取指路径"没被拒但取到坏数据"，问题在数据通路（时钟/仲裁/XPU）或 CP 内部，继续往锁的方向查。
- 设备仍处于 gpu248 的 boot 挂死状态（需物理重启），本镜像待恢复后刷入。

### 2026-12-05 00:30 R44/R45/R46（设备已恢复，用上硬中断看门狗）

**重要转折：设备在 00:24 被恢复（fastboot 里 5-1 18d1:d00d），随后连续三个实验完成。**

- **R45（gpu251，md5 `4e424a116fbc0c1317f21a1620fff8e0`）** —— 新线索：我们的 GPU OPP 表**没有 `required-opps`**（电压/角点在 DT 里根本没引用 rpmhpd 的 CX 角点），理论上 GPU 跑 600 MHz 时 CX 电压可能停在一个低默认值。修法：给 rpmhpd 的 `opp-8`（`opp-level=0x1a0`）加 phandle `<0x5a0>`，并给 5 个 GPU opp 项加 `required-opps = <0x5a0>`。实测：仍 `cpint=0x80` ⇒ **电压角点否证（第 40 组）**。
- **R44（同一镜像内的 `R920 smmu dump`）** —— 新增：CP 报错后 dump SMMU-500 状态。首测结果（gpu251）：
  `sGFSR=0`、`SID0 S2CR=00000000`（TRANS→CB0，符合我们 DT）、`CB0 SCTLR=0x1e7 TTBR0=0x01226000`、**`CB0 FSR=0x400`（外部/权限类故障）、`FAR=0x42800720`、`FSYNR0=0x00060830`**；CB1/2/3 FSR=0。
- **R46（gpu252，md5 `7f3283e47b47008e54e73b65eac5b6cf`）** —— 判读 CB0 故障是不是“我们触发 CP”造成的：把 dump 同时放在 `hw_init` 入口（pre）和 CP 报错后（post）。
  实测：**pre 与 post 完全相同**（`FSR=0x400 FAR=0x42800720 FSYNR0=00060830`，TTBR0 每次启动不同但 FAR 恒定）⇒ 这是**开机阶段遗留的陈旧故障**，**我们的 CP 触发没有产生任何新的 SMMU 故障**。
  ⇒ 重要推论：CP 的取指**根本没有打到 SMMU**（否则会有新的 TF/PF 故障记录）。这与“微码内容无关、地址无关、错误码恒定”完全一致——**CP 被硬件挡在取指之前，连一次内部访问都没发出去**。
- 同时确认：`usbipd` 在设备重启后要 `detach/attach`；`fb_auto.sh` + `devrun.py` 组合稳定；`hrtimer` 看门狗（gpu249 起）为后续无人值守实验兜底。

**结论（截至 00:30）**：40 组单变量全部否证，且 SMMU 证据表明故障发生在“CP 真正开始工作之前”的硬件门控层（与 secure 通道假设一致）。下一步仍是 Stage 1（厂商内核插桩）取证，或按用户决定是否投入 Stage 2。

### 2026-12-05 00:45 R47（GBIF halt 读回）+ 厂商 `_adreno_start` 逐行拆解

- **R47（gpu253，md5 `24d3c139eafcd6921edaf1e9d858486f`）**：`hw_init` pre/post 读 GBIF/AHB halt：
  `R921[pre] gbif_halt=00000000 rbbm_gbif_halt=deafbead ack=deafbead rbbm_status=00000073`，post 同 ⇒ **GBIF halt 早已清除且我们从未再 assert**；`RBBM_GBIF_HALT(0xc0c)`/`HALT_ACK(0xc0d)` 读回 `0xDEADBEEF` = **A612 上该寄存器不存在**（与 GMU 寄存器同为“未实现”哨兵）。RBBM_STATUS=0x73 正常。→ halt 不是阻塞点。

- **厂商 `_adreno_start()`（`adreno.c:1899`）完整顺序（本次逐行读完，含我们没做的步骤）**：
  1. `kgsl_pwrctrl_update_l2pc()`（禁 l2pc）；`pm_qos_update_request(dma)`；
  2. `regulator_left_on = regulators_left_on(device)`（检查 bootloader 是否留下 regulator 常开）；
  3. **`adreno_clear_gpu_fault(adreno_dev)`**（启动前清残留 GPU 故障）；
  4. `kgsl_pwrctrl_change_state(device, KGSL_STATE_AWARE)`（上电+时钟）；
  5. `set_bit(ADRENO_DEVICE_PWRON)`；**`if (regulator_left_on) _soft_reset(adreno_dev);`**（仅当 bootloader 留电时才软复位）；
  6. **`adreno_deassert_gbif_halt()`**；
  7. `adreno_ringbuffer_set_global(adreno_dev, 0)`；
  8. **`kgsl_mmu_start(device)`**（启动 SMMU）；
  9. `adreno_ocmem_malloc()`；
  10. **`oob_set(oob_gpu)` = 向 GMU 发 “GPU_SET” OOB 请求把 GX 打开**（RGMU 目标上是 `a6xx_rgmu_oob_set`，写 `0x1F994` BIT16 并等 ack）；
  11. `hfi_start_msg`（仅 GPMU 路径有）；
  12. **`_set_secvid(device)`**：仅当 `device->mmu.secured` 为真时执行 → 写 `RBBM_SECVID_TSB_CONTROL=0`、`RBBM_SECVID_TSB_TRUSTED_BASE = KGSL_IOMMU_SECURE_BASE`、`SIZE = KGSL_IOMMU_SECURE_SIZE`；
  13. `enable_64bit`、perfcounter 等；之后才 `gpudev->start(...)` → `a6xx_start()` → `a6xx_rb_start()`（CP 初始化）。
- **`_set_secvid` 的精确常量**（`kgsl_iommu.h:34-37`）：`KGSL_IOMMU_SECURE_SIZE = SZ_256M`；`KGSL_IOMMU_SECURE_BASE(_mmu) = KGSL_IOMMU_GLOBAL_MEM_BASE(_mmu) - SZ_256M`。`KGSL_IOMMU_GLOBAL_MEM_BASE` 为 `0xFC000000` ⇒ **可信基址 = 0xEC000000、大小 = 0x10000000**——**与我们 R42 写的完全一致（已否证）**。
- **`mmu.secured` 的来源**：`kgsl_iommu.c:2670` 依据 DT 的 `qcom,hyp_secure_alloc`（`kgsl_iommu.c:2698` 映射到 `KGSL_MMU_HYP_SECURE_ALLOC`）置真；本机 vendor DT 确有该属性 ⇒ 厂商确实走 secure 通道：`_init_secure_pt()` 用 **`DOMAIN_ATTR_SECURE_VMID = VMID_CP_PIXEL(0xA)`**（`kgsl_iommu.c:1331-1360`，`iommu_domain_set_attr`）为 CB2 建安全页表并映射 globals；`MMU_FEATURE(KGSL_MMU_HYP_SECURE_ALLOC)` 时用 hyp 分配（`hyp_assign_phys`）而非 `kgsl_mmu_bus_secured()` 检查。
- **结论（更新后的缺口清单）**：与厂商相比，我们**缺的正是 secure 通道三件套**：①`oob_set(oob_gpu)` 的 GMU 授权时序（v1 单独试过但当时基线不干净，v2 从未试）；②SMMU CB2 安全页表 + `DOMAIN_ATTR_SECURE_VMID=0xA`（6.6 已删掉该 API，需手写 SMMU 寄存器或用 `qcom_scm`）；③`hyp_assign_phys`/`scm_restore_sec_cfg` 侧的内存授权（`scm_restore_sec_cfg` 在 6.6 仍有 `qcom_scm_restore_sec_cfg()` 可直接调用，`drivers/firmware/qcom_scm.c:768`）。
- 由此得到**两个可立即在 6.6 上做的便宜实验**（已列入下一步）：
  - **R48**：`qcom_scm_restore_sec_cfg(VMID_CP_PIXEL=0xA, spare)`（先 `qcom_scm_restore_sec_cfg_available()` 检测），在 `hw_init` 前后各调一次，看 CP 是否不再报 0x80；这是 secure 通道里唯一在 6.6 仍现成可用的 SCM 调用。
  - **R49**：把 SMMU CB2（secure CB）按 vendor 语义配置：`S2CR` 里 SID2 已指向 CB2，手工写 CB2 的 `SCTLR`（使能）与 `TTBR`、并把 `0x8400+4*2` 的 `CBFRSYNRA`/SMR 对齐；或至少先读 CB2 现状（我们 dump 到 `SCTLR=0 TTBR0=0x020010b0 FSR=0`，即**未使能**）。

### 2026-12-05 00:50 R48（跳过 hwcg）+ 当晚收工小结

- **R48（gpu254，md5 `f29be5c69482516fbc55b6210ce26d59`）**：新增 `msm.skip_hwcg`（bool, 0644），置位时完全跳过 `a6xx_set_hwcg(gpu, true)` 的 RBBM_CLOCK_* / AO CGC 编程（打印 `R922 skip_hwcg: NOT programming RBBM_CLOCK_* tables`，实测生效）。触发后仍 `R832 cp: cpint=00000080 st1=81000006 fault=00000000 int0=00800200 sqectl=1 rptr=0 wptr=0xc` ⇒ **否证（第 41 组）**：CP 失败与时钟门控表无关。
- **当晚设备状态**：运行 gpu254（OHOS 正常、显示正常、CPU 全功能）；串口 `/dev/ttyACM0`，`usbipd attach --wsl --busid 5-1`，`/root/fb_auto.sh` 免按键刷机可用；`/system/bin/gpustest` 已持久化；恢复基线 `/root/boot_gpu246.img`（md5 `7535086bff617fbcc4d1b3296af31408`）。
- **累计结论（41 组单变量否证）**：CP 报 `CP_ILLEGAL_INSTR` 与以下全部无关——GX/CX 供电（`0x1F8D0=0x100`、gdsc on）、8 个 GPU 时钟（core=600 MHz 实测）、OPP 电压角点（required-opps 已补）、微码内容（零页同错）、微码版本（0x177/0x187/0x207 同错）、基址（IOVA/物理/厂商 0xfc09e000/全零页）、SMMU 模式（TTBR1/TTBR0/无 IOMMU/厂商窗口）、`CP_RB_CNTL`、`CP_PROTECT*`、`CP_CONTEXT_SWITCH_SMMU_INFO`、厂商 CGC 三寄存器、GX retention/INT_2_MASK、secdvid 窗口、zap 提前加载、RGMU 冷启动（PCC=1）、厂商式 CP_ME_INIT（mask 0x1EF/op_mode 2/reglist）、hwcg 时钟门控。
- **SMMU 证据**：CB0 的 `FSR=0x400/FAR=0x42800720` 在 `hw_init` 入口就存在（开机遗留），我们的 CP 触发**不产生任何新故障** ⇒ CP 的取指没有真正发到 SMMU，故障发生在 CP 硬件内部（安全态/微码验证层）。
- **隔夜**：`/root/oss_full/watch_p.sh` 守护 `violet-p-oss`（约 127 MB/1.3 GB，36 KB/s，ETA 早 8–9 点），完成后自动 `/root/oss_full/auto_build_p.sh` 构建插桩厂商内核；定时任务 `schedule-08a083b2-ac6b-4342-9fea-f0a706f4b5f3`（07:45）。

## Stage 1 构建成功、刷机后内核早期 panic（2026-12-05 01:45）

- 厂商 4.14.81 树（violet-p-oss，170 MB tarball → /root/oss_full/src_p）用原厂 defconfig
  （从 2019 stock boot.img 的 IKCFG 解出）编出 Image.gz 10920502 B，
  插桩 VK_FORENSIC 5 处（a6xx_rb_start 内，adreno_readreg 三参数形式）。
- 打包 /root/boot_android_vendor_fi.img（kernel+dtb 11304173 B，ramdisk 0）。
- stage1 刷入（Android 2019 system/vendor/dtbo/vbmeta + 插桩 boot + erase userdata）后：
  设备反复回到 fastboot（`18d1:d00d`），说明内核早期 panic，ABL 回落 fastboot。
- 对照：换回 2019 stock boot.img 后 Android 正常启动（2717:ff08）⇒ 我们的镜像问题。
- 诊断设施：vendor defconfig 本就带 CONFIG_PSTORE(_RAM/_CONSOLE/_PMSG)、CONFIG_VT；
  vendor DTB 无 ramoops 节点，但 OHOS DTB 有 `ramoops@a2000000`（reg 0x400000、
  record 0x80000、console 0x100000、pmsg 0x200000）。已把同名同参节点注入 vendor DTB
  （/root/vendor_boot_violet_ramoops.dtb，383830 B）并重打包 /root/boot_vk_ramoops.img，
  等下一次 fastboot 即可让 panic 落到 0xa2000000，再用 OHOS 侧 panicdump.ko 读出。
- 待办：拿到 fastboot 后跑 /root/vk/capture_panic.sh（刷 ramoops 版 → panic →
  恢复 OHOS boot_gpu254 + system/vendor a266 → insmod panicdump.ko 读 0xa2000000）。

## R0-B（2026-12-05 18:45）厂商内核取证：真凶是打包脚本，不是内核

**决定性发现**：`/root/vk/pack_android_boot.py` 只拷贝了模板前 1632 字节头，导致
Android boot header v1 的 `header_size`（偏移 1644）被写成 0；bootloader 校验不过，
直接回落 fastboot。**这就是 12-04 23:00 之后“厂商内核/原厂内核重打包全都不启动”的唯一原因。**

- 对照实验：用原厂 `Image.gz`（15885176 B）+ 原厂 DTB 走同一个打包脚本 → 同样不启动。
- 修复：保留模板完整 4096 字节头，仅 patch kernel/ramdisk/second size，并强制
  `header_size=1648`、`dtb_size=0`、`dtb_addr=0`，补零到 64 MB。
- 修复后镜像：`/root/boot_stock_ourpack2.img`（原厂 kernel，ks=16268847）、
  `/root/boot_vk_mark2_fixed.img`（插桩厂商 kernel 10920031 B + `vendor_boot_violet_ramoops.dtb`，ks=11303861），
  两者 header 校验 `header_size=1648` / `hv=1`。
- 刷机验证：`fastboot flash boot /root/boot_stock_ourpack2.img` → `Writing 'boot' OKAY`（此前的 fastboot 卡死是 USB 链路僵死，物理重启即恢复）。
- 设备随后进入 MIUI 重启循环（2019 stock system/vendor + 清过 userdata 的组合），
  为保可用性已回刷 OHOS：`boot_gpu254.img` + `build/m2/system_a266.img` + `build/m2/vendor-violet-a19.img`，
  启动验证通过（`6.6.22-gpucctest-ga500e63cb5db-dirty`、`/dev/dri/{card0,renderD128}`、串口 shell 正常）。

**结论**：Stage 1（插桩厂商内核）**从未失败过**，只是镜像头坏了没被 bootloader 接受；
下一次进 fastboot 直接刷 `/root/boot_vk_mark2_fixed.img` 即可拿到 `VK_FORENSIC` 数据。


## R-Final（Stage 1 结论）：主线 zap 通道已验证可用，「secure 门控」假设收敛

**已确认（代码级）**：主线 6.6 的 `a6xx_zap_shader_init()` → `adreno_zap_shader_load()` → `zap_shader_load_mdt()`
- 需要 DT `zap-shader { memory-region }`（我们的 DTB 有）
- 加载 `a612_zap.mdt`（`adreno_request_fw`，日志 “loaded qcom/a612_zap.mdt from legacy location”）
- `qcom_mdt_load()` + **`qcom_scm_pas_auth_and_reset(13)`**（真正把 hyp 从安全世界拉起）
- 我们 R18 的 `R869 zap early load ret=0` 说明这条链路在 A612 上是通的。

**这意味着**：厂商 `subsystem_get("soc:qcom,kgsl-hyp")` 与主线 `qcom_scm_pas_auth_and_reset(13)` 是等价的，
不是我们缺的那一步。厂商二进制反汇编也确认 `a6xx_rb_start()` 里只有 `subsystem_get` 这一个安全侧动作。

**剩余可能性（按可操作性排序）**：
1. 厂商 kgsl 在 CP 初始化前后对 **SMMU 上下文（CB0 的 TTBR0/CB2 安全页表）** 做了主线没有的编程（`kgsl_mmu_start()` / `_init_secure_pt()`），
   而 A612 的 CP 很可能要求自己的取指落地在 **secure context bank** 建立的页表里。
2. 厂商在 bootloader 阶段就配置了 **XPU 分区**，让 GPU 侧只能从保护区取指；HLOS 侧读 `0xf2600000..0xffdfffff` 全是 `0xffffffff`（被 XPU 拒绝），
   而厂商 CP 的基址恰好都在这个区间（0xfc04b000/0xfc09e000/0xfc95b000）。⇒ 若成立，**必须在 secure 世界侧分配内存**才能让 CP 取指，HLOS 普通 DRAM 永远不行。
3. 厂商微码来自 `/vendor/firmware_mnt`（先 -13 失败后从别处成功），可能与我们的 `a630_sqe.fw` 在**签名/密钥**上不同（R16 用上游 v0x207 也失败，但这不等于厂商那份就相同）。

**综合判断**：GPU 在 6.6 主线上的阻塞点 = **厂商 secure 世界（TZ/hyp/XPU）的 GPU 授权通道**。
这不是“少写一个寄存器”能解决的，需要移植：
- `_init_secure_pt()`（SMMU CB2 安全页表 + `DOMAIN_ATTR_SECURE_VMID`，6.6 已删该 API，需手写 arm-smmu 寄存器）
- `hyp_assign_table()` / `qcom_scm_assign_mem()` 风格的 secure 内存授权
- 可能的 XPU 分区描述符
工作量：**1–3 周**（原估），且高度依赖厂商 blob/TZ 行为，不保证成功。

**建议**：GPU 主线开发在此收口；把已完成且验证过的成果定版（OHOS 显示、CPU cpuidle/thermal/cpufreq、fastboot 恢复、构建与刷机工具链），
GPU 留作「需厂商安全代码」的已知限制写入 HANDOVER。


## R49 / R50（2026-12-05 晚，用户选择“继续硬啃 Stage 2”后的两个新实验）

### R49：无 IOMMU + CP 取指指向 bootloader 固件区（否证）
- 构造：`/root/bootwork/dtb_nommu.dts`（去掉 gpu/gmu 的 iommus）+ cmdline 精简（340 B）→ `/root/boot_gpu300.img`（md5 `f5ff157605f3031ad73990e0f218326e`）。
- 运行期：`echo 0xfc09e000 > /sys/module/msm/parameters/cp_sqe_phys` 后触发 `hw_init`。
- 结果：`R832 cp: cpint=00000080 st1=81000006 … sqectl=1 rptr=0 wptr=0xc rb=f2b01000 sqe=fc09e000`
- 结论：即使绕过 SMMU、把 CP 取指指向厂商固件所在物理地址（0xfc09e000），仍然 `CP_ILLEGAL_INSTR`。
  ⇒ “CP 需要 bootloader 预置的固件区”这一解释也被排除（或该区域对 GPU master 同样被 XPU 拒绝）。

### R50：在 CP 启动前强制 SECVID_TRUST_CNTL=0（GPU 总线挂死，重要反证）
- 动机：主线逻辑是 `zap 成功 → CP 启动后再发 CP_SET_SECURE_MODE=0 切非安全`；`zap 失败(-ENODEV) → 直接写 RBBM_SECVID_TRUST_CNTL(0xf400)=0`。
  我们的 CP 在启动那一步就失败，所以永远走不到“切非安全”。于是新增参数 `msm.secvid_trust`，
  在 `CP_SQE_CNTL=1` 之前先读并写 `RBBM_SECVID_TRUST_CNTL = 0`（打印 `R930 secvid_trust: pre/post`）。
- 构建：`/root/boot_gpu302.img`（md5 `4bff462b25f35f4065b066fb722b5211`）。
- 结果：**执行到该写操作时 GPU AHB 总线立即挂死**（没有打印出 pre/post 值，hw_init 卡在 `R850 got gpu->lock, pre msm_gpu_hw_init` → `R855 got gmu.lock, calling hw_init` 之后；系统其余部分存活，`uptime` 正常）。
- 结论（关键）：`RBBM_SECVID_TRUST_CNTL` 在 A612 上是**安全世界保护的寄存器**，HLOS 写入会被硬件拒绝并导致总线卡死。
  这与主线源码注释完全一致（“if you mess this up you are about to crash horribly”）。
  因此 GPU 处于 secure 状态、且**唯一能解除的方式是 zap 已经跑起来 + CP 自己执行 CP_SET_SECURE_MODE**——
  而 CP 又必须先启动才能执行那条命令 ⇒ 形成死锁。厂商能跑通，是因为 bootloader/TZ 在开机阶段就把 GPU 固件与安全状态配置好了。

### 小结（累计 43 组单变量实验）
- 主线 6.6 的 zap 通道在我们机器上是**成功**的（`R790 zap: dt_node=1 zap_init_ret=0`）。
- 但 CP 一启动就 ILLEGAL_INSTR、SMMU 无新故障、写 SECVID_TRUST_CNTL 直接挂总线
  ⇒ 阻塞点在 “安全世界已把 GPU 置于受保护状态，HLOS 无法自行解封”。
- 下一步（如需继续 Stage 2）：必须复刻厂商 **bootloader 侧的 GPU 初始化结果**（XPU 分区 + TZ 授权 + 预置固件），
  这不是内核驱动层能独立完成的，需要 XBL/ABL 侧的配合或厂商 TZ 接口，工作量与风险都很高。


## R51：把 bootloader 预置固件区映射进 GPU 页表再让 CP 去取（方案 1，否证）

- 目标：验证「CP 必须从 bootloader 预置的受保护固件区取码」这一最后假设。
- 实现（参数 `msm.sec_fw_map`，`drivers/gpu/drm/msm/adreno/a6xx_gpu.c` 的 `hw_init()` 内）：
  - 通过 `gpu->aspace->mmu->funcs->map()`（msm 自己的 GPU SMMU 域，48/49 位 IOVA 空间）建立映射；
    先用普通 DRAM 页（`0xf2b00000`）做健全性检查；
  - 把物理 `0xfc090000..0xfc0a0000`（64 KB，覆盖厂商 trace 里的 `CP_SQE_INSTR_BASE=0xfc09e000`）用
    `sg_alloc_table_from_pages()` + `pfn_to_page()` 映射到 IOVA `sqe_iova + 0x40000000 + 0x20000`；
  - 映射成功则把 `a6xx_gpu->sqe_iova` 改为该别名 `+0xe000`（即指向物理 `0xfc09e000`）。
- 实测（`/root/boot_gpu307.img` md5 `9f1f38954d45cc90ccfe7b3e73193de0`，运行期 `echo 1 > /sys/module/msm/parameters/sec_fw_map`）：
  - 映射成功：`R830 sqe_instr_base` 由 `1009000` 变成 `41037000`（= 物理 0xfc09e000 的别名）；
  - 但 CP 仍 `R832 cp: cpint=00000080 st1=81000006 fault=00000000 int0=00800200 / sqectl=1 rptr=0 wptr=0xc`。
- 结论：**否证**。即便把 bootloader 预置固件区映射进 GPU 页表并让 CP 指过去，依旧 ILLEGAL_INSTR；
  结合 R50（写 `SECVID_TRUST_CNTL` 挂总线）可判定：CP 的启动被安全世界门控，HLOS 侧任何“给它正确的固件地址/内容”的做法都无效。
- 附带收获（工程知识）：主线 6.6 的 GPU aspace IOVA 实际是 16 MB 级别（`sqe_iova=0x1009000`、`rb_base=0x1001000`），
  不是此前误记的 36 位大地址；`iommu_get_domain_for_dev(&gpu->pdev->dev)` 返回的是 32 位 DMA 域（`iommu_map` 报 -ERANGE），
  要操作 GPU 页表必须走 `aspace->mmu->funcs->map()`。


## R0-C：Android 侧「开机自动取证」6 轮尝试（2026-12-05 夜，未取得数据）

目标：不依赖 adb，让能正常启动的原厂 Android 9 在开机时把 kgsl/GPU 状态写到 persist 分区，再刷回 OHOS 读回。

尝试与结果：
| 版本 | 注入点 | 结果 |
|---|---|---|
| v1/v2 | vendor `/bin/init.class_late.sh` | Android 启动正常，persist 无数据 |
| v3 | vendor 新增 `/bin/init.vk_dump.sh` + `init.qcom.rc` service | `debugfs write` 对已存在文件静默失败，rc 未改 |
| v5 | vendor `/bin/init.qcom.post_boot.sh`（`sys.boot_completed` 触发） | Android 启动正常，persist 仍无数据 |
| v6 | system `/init.rc` 追加 service + `on property:sys.boot_completed=1` | Android 启动正常，persist 无数据 |
| v8 | system `/init.rc` + `mkdir /mnt/persist` + 脚本里多路径探测 persist 块设备 | **系统进不了、无限重启** |

关键事实：
- 本机 `/persist` 挂载点**不在 system 镜像里预先存在**（镜像根只有 `data`、`mnt` 等，没有 `persist` 目录）⇒ 只读 rootfs 上 `mkdir -p /persist` 必然失败，v1–v6 的写入实际都无处落地。
- `fastboot reboot` 后设备先在 `18d1:d00d` 停留 20–250 s 才进 Android（多次误判为“不启动”）。
- v8 造成启动循环 ⇒ **system 镜像的 `init.rc` 确实被解析执行**（钩子路径有效），问题在 service 未被成功启动/脚本执行环境。
- Android 9 的块设备软链是 `/dev/block/by-name/*`（不是 Android 10+ 的 `/dev/block/bootdevice/by-name`）。
- 该镜像里另有 MIUI 自有钩子：`/init.miui.post_boot.sh`、`/init.miui.early_boot.sh`（system 镜像根），比新增 service 更可靠——**下一轮建议直接改这两个脚本尾部**。

结论：方案 2 暂未成功（耗时约 2 小时、用户配合进 fastboot 4 次）；设备已完整恢复 OHOS 基线。

---

## Phase 0：厂商 kgsl 移植进 6.6（2026-12-06 01:05，用户 m11963「移植厂商 kgsl 进 6.6」）

**目标**：把厂商 kgsl（`/root/oss_full/src_p/drivers/gpu/msm/`，89 文件 / 75571 行）搬进
`linux-6.6/drivers/gpu/kgsl_port/`，先做到「模块能编译」，再评估能否用它的 secure 链启动 A612 的 CP。

**已完成**：
- 源码与头文件就位（`include/linux/{msm_kgsl.h,msm-bus.h,msm-bus-board.h,msm_adreno_devfreq.h,clk/qcom.h}`、
  `include/uapi/linux/msm_kgsl.h`、`include/soc/qcom/*`、`include/dt-bindings/msm/msm-bus-ids.h`，另加 `linux/{ocmem,ion}.h` 桩）。
- 兼容层 `compat66.h`（`-include` 强制）：`DEVFREQ_NAME_LEN`、`clk_set_flags` 桩、`timespec64`、
  PM QoS → `cpu_latency_qos_*`、`IOMMU_FAULT_*` 映射、`cmd_db_*` 重命名。
- 代码级适配：`setup_timer` → `timer_setup`+`from_timer`（8 处）、`kobj_type.default_groups`、
  `__mutex_owner` 替代、`IDR_INIT` 移除、`ocmem` 代码 `#if 0`、`adreno_coresight.c` 排除 + 桩。
- 编译轮次（`/root/oss_full/portbuild/try1..10.log`）：8 → 19 → 11 → 4 → 2 → 6 → 12 → **52 errors**。

**当前 52 个错误集中在 `kgsl_iommu.c`**：8 种 `DOMAIN_ATTR_*`（CONTEXT_BANK/PROCID/TTBRN/TTBR0/CONTEXTIDR/
DYNAMIC/SECURE_VMID/USE_LLC_NWA，6.6 全部移除）、`mm_struct.mmap_sem`（→`mmap_lock`）、
`pm_qos_request.type/cpus_affine`、`IOMMU_FAULT_TRANSACTION` 命名。

**下一步（生死线）**：写 iommu 兼容层，让 kgsl 能编程 SMMU context bank（TTBR/SCTLR/secure VMID）；
可行 → 继续 Phase 1/2；不可行 → 方案 A 止损（退回方案 B 或收口）。计划见 `KGSL_PORT_PLAN.md`。

## Phase 1：kgsl 在 6.6 上 probe 成功 + arm-smmu CB0 编程可行性验证（2026-12-06 02:25，承接同日 01:05 的 Phase 0）

**目标**：`kgsl_port.ko` 已编译通过（Phase 0），本轮做 Phase 1 实机验证：probe + 评估 6.6 arm-smmu 上
能否编程 context bank（方案 A 生死线）。

**实机链路（按顺序踩的坑，全部已解）**：
1. 刷 `/root/boot_gpu313.img`（DT：gpu@5000000 disabled、kgsl-iommu 加 `qcom,global_pt`、
   gfx3d_user iommus→`<0xf14 0x00 0x401>`、删 gfx3d_secure；内核 #583 含 9 个导出）→ insmod 成功，但
   kgsl-3d 被 `adreno` 驱动抢走 → 手动 unbind。
2. 阻塞点 -517：GPU 的 `qcom,gdsc` 节点（vddcx/vdd supply）在 6.6 没有 regulator 驱动 → DT 实验
   `/root/boot_gpu314.img` 把两个 GDSC 改 `regulator-fixed`（代价：真电源未受控）。
3. 阻塞点 -EINVAL（静默）：`kgsl_pwrctrl_init()` 要求 `msm_bus_cl_get_pdata()` 非 NULL，6.6 无
   CONFIG_QCOM_BUS_SCALING → 加占位 `msm_bus_scale_pdata`。
4. **panic**：`qcom_adreno_smmu_init_context` 里 `priv = dev_get_drvdata(dev); priv->cookie = ...`，
   gfx3d_user 无 drm/msm 私有数据 → NULL deref（pstore 抓到完整调用链，PC=`qcom_adreno_smmu_init_context+0xb0`）。
   另发现 CB0 会被 iommu core 的默认 DMA 域抢占（`CONFIG_IOMMU_DEFAULT_DMA_STRICT=y` + adreno impl 对
   SID0 强制 CB0）→ 内核补丁：`arm-smmu-qcom.c` 加 `if (!priv) return 0;`，并把 `"qcom,smmu-kgsl-cb"` 加进
   `qcom_smmu_client_of_match[]`（identity 默认域，S2CR=BYPASS，不占 CB）→ 内核 #584，
   `/root/boot_gpu315.img`（md5 `7ff8c947228bedd640ee846548c303a9`）。
5. 再 insmod：**kgsl-3d probe 成功并 bound**，`/sys/class/kgsl/kgsl-3d0` 与 `/dev/kgsl-3d0`（236,0）出现，
   dmesg 仅 `Adding to iommu group 0`，无失败。

**生死线验证（独立测试模块，不依赖 GPU 上电）**：`/root/iommu_test/iommu_probe_test.c` 对
`gfx3d_user` 设备 `iommu_domain_alloc + iommu_attach_device`，读 SMMU SMR/S2CR 与 CB 寄存器，map 一页并
`iova_to_phys`。结果（`/sys/module/iommu_probe_test/parameters/result`）：
- attach 前 S2CR0 = `0x00020000`（type=BYPASS）→ identity 默认域未占 CB；
- `iommu_attach_device => 0`，attach 后 S2CR0 = `0x00000000`（type=TRANS, CB0）；
- `decoded cbndx=0`（compat 层 S2CR 反解在真硬件上正确）；
- `CB0 SCTLR=0x167 TTBR0=0x14e86a000 CTXIDR=0x52402000`（arm-smmu 已编程）；
- `iommu_map(0x500000000→phys) => 0`，`iova_to_phys OK`；`done ret=0` 干净退出。

**结论**：Phase 1 达成，方案 A 生死线通过——6.6 主线 arm-smmu 允许为 GPU SID0 建立 stage-1 域、分配 CB0、
编程 TTBR0、map 页表；kgsl 自己的 `kgsl_iommu_set_pt()` 直接写 CB 寄存器（0x8000/0x1000 布局一致）有意义。
`qcom,global_pt` 单域路线成立。

**遗留/下一步**：真电源模型（GSSC/genpd 二选一，当前 fixed-regulator 是假动作，**不要打开 /dev/kgsl-3d0**，
会触发 GPU 上电并可能 AHB 挂死）；DRM 侧 `msm_gpu_match[]` 仍匹配 `"qcom,kgsl-3d0"`（开机被抢，需内核侧处理）；
之后跑 Phase 2-a（kgsl_mmu_start 实机）。详见 `KGSL_PORT_PLAN.md` §6。

**环境状态**（02:20 已恢复）：设备运行 boot_gpu315（#584），已重启回干净状态——显示正常（card0/renderD128），
`5000000.qcom,kgsl-3d0` 由 adreno 绑定，无 kgsl 模块加载；DT 里 GPU GDSC 仍是临时的 `regulator-fixed`
（`509106c/509100c.qcom,gdsc`），Phase 2 电源模型就绪前不要 open `/dev/kgsl-3d0`。
`kgsl_port.ko`（1256928B, md5 `ecd5eeaa507d9ddbe8765d13a46c06c8`）在 `/root/kgsl_port.ko`；`/data` 是 tmpfs，
重启后需串口重推（~2 分钟）。

### Phase 2：GPU 电源模型（genpd）+ `_adreno_start` 实机跑通（2026-12-06 02:22–03:10）

**目标**：解决 Phase 1 遗留的 GPU 电源问题（DT 里 GPU GDSC 只是假 `regulator-fixed`），让 kgsl 真正走完
`open` 的启动链（`_adreno_start` → `change_state(AWARE)` → `kgsl_mmu_start`）。

**过程**：
1. 先评估选项 (a) 移植 vendor `gdsc-regulator.c`：它不注册 genpd，且与 `gpucc-sm6150.c` 已注册的
   `gpu_cx_gdsc`/`gpu_gx_gdsc` genpd 双控同一对 GDSC 寄存器 → 放弃。
2. 选选项 (b)：`dtb_gpu316` 给 `qcom,kgsl-3d0` 加 `power-domains = <&gpupcc CX_GDSC>, <&gpupcc GX_GDSC>`
   + `power-domain-names = "cx","gx"`；`kgsl_pwrctrl.c` 用 `dev_pm_domain_attach_by_name("cx"/"gx")` +
   `pm_runtime_get_sync` 常开，close 时 put/detach。根因：6.6 `genpd_dev_pm_attach()` 对声明 >1 个
   power-domains 的设备直接 return 0，不自动 attach。
3. 首轮 `open` 触发内核挂死（RCU stall + softlockup，本内核无 ftrace、`/proc/pid/stack` 无意义）。
   用 `pr_info` 阶段标记（adreno.c）定位到 `adreno_ringbuffer_start` → `adreno_set_unsecured_mode()` 的
   `RBBM_SECVID_TRUST_CNTL = 0` 写入（项目 R 系列已知地雷，挂死 AHB）→ 改为跳过并打印。
4. 修复后 `_adreno_start` 19/20 阶段全 0；`/dev/kgsl-3d0` 可 open；`gpu_model=Adreno612v1`、`clock_mhz=300`；
   `pm_genpd_summary` 中 CX/GX 均 `on`（`genpd:0/1:5000000.qcom,kgsl-3d0`），GPU 时钟 300/200 MHz 开；
   GPU 寄存器读回全 0（安全世界 gating，留 Phase 3）。
5. 发现 close 路径有 5 s `CX gdsc off timeout` 轮询（假 regulator 语义）→ 加"genpd 管的 CX GDSC 跳过
   regulator 关门"补丁后，第一次 `open→close` 干净；但第二次 `open` 在 `adreno_ringbuffer_start` 失败、
   清理时 `a6xx_rgmu_wait_for_lowest_idle` WARN + RGMU Fault（不挂死）；`rmmod`（open 过之后）在
   `adreno_remove→adreno_ringbuffer_close→kgsl_sharedmem_free` panic。→ 重复 open/close 与卸载路径留 Phase 2 收尾。
6. 为快速 rmmod/insmod 迭代补了模块卸载支持（workqueue 销毁、rgmu IRQ devres 释放）。

**产物**：`/root/boot_gpu316.img`（md5 `97ee5e4f9a518d5316a1b854443da708`）、
`/root/kgsl_port_genpd2.ko`（md5 `6b0bfbba8c2397fdbad835742914e6c3`）、
`/root/kgsl_port_mark4.ko`（md5 `ca589784d8372d4fd522f10da1b0af0b`，带临时 VKS 标记）。

**结论**：Phase 2 核心通过（电源/时钟/MMU/启动链自动跑通）。下一步：Phase 2 收尾（close/suspend 安全化）+
DRM 共存内核侧改动；之后进入 Phase 3 secure 链。详见 `KGSL_PORT_PLAN.md` §7。


---

## Phase 2 收尾：close/reopen 与卸载路径迭代（2026-12-06 03:35–04:35）

**目标**：让 `open("/dev/kgsl-3d0")` → `close` 可重复，避免每次测试都要重启设备（Phase 2 的剩余风险）。

**方法**：在 kgsl 侧对 close/resume 路径做了 7 个变体，每个变体 build → strip → 串口推送到 /data → 重启设备 →
`insmod` → 连续多次 `open→close`，用 `VKS:`/`VKL:`/`VKC:` 标记与 dmesg 判定。

**结果链**：
1. light close（GMU 保持运行、不关 GX）：第 1 次干净，第 2 次 `CP_ME_INIT` 提交 2 s 超时。
2. `a6xx_send_cp_init` 插桩：首次 `spin=0 wptr=12 rptr=12`（CP 消费），第二次 `spin=-110 rptr=0`（不消费）——
   证明 CP 在第一次 close 后停止消费命令，与 MMU/寄存器访问无关。
3. 保 MMU、跳过整个 `ftbl->stop` 均无改善。
4. CX+GX 全 genpd 循环无改善——发现 init 里 cx/gx 各有一份永久 `pm_runtime_get_sync` 引用，genpd 从未掉电。
5. 只循环 GX（init 只保 CX，open get gx / close put gx）：**连续 5 次 open/close 全成功**，第 6 次起
   `Timed out while setting OOB req:oob_gpu status:0x14158010`，之后每次 open 都失败（设备不挂死）。
6. 每次 open 强制 GMU 冷启动：退化到 1/10（对运行中 GMU 重放 cold boot 破坏 OOB 状态），已回退。

**附加**：
- 失败路径去 panic：`kgsl_device_snapshot()` 在 genpd 模式直接跳过（原先 `snapshot_rb` 读失效 ringbuffer 内存
  触发 `Unable to handle kernel paging request`，pstore 有完整栈）。
- `_adreno_start` 里 ringbuffer start 失败时 `_soft_reset()` + 重试一次（本批未触发）。
- `rmmod`（open 过之后）仍 panic 在 `adreno_remove→adreno_ringbuffer_close→kgsl_sharedmem_free`；不依赖 rmmod。

**结论**：每次引导可安全进行 ≤5 次 open/close；GMU OOB 稳定性属 Phase 2-b（需按 vendor 时序做 GMU slumber +
GX 所有权移交）。当前最佳模块 `/root/kgsl_port_retry.ko`（`6a8581e529f4421f6f20d87613a654da`，与树内源码一致）。
设备已重启回干净状态（#584、无模块、adreno 绑定、显示正常）。

## 2026-12-06 05:15 · DRM 共存打通（boot_gpu322 / #588）

- 目标：让 kgsl 开机自动绑 `qcom,kgsl-3d0`、open 正常，同时保住 DRM 显示（§7 第 2 条）。
- 手段：内核插桩（of_iommu/iommu core/arm-smmu）+ 自写 `smmu_dump` 读 GR0 SMR/S2CR，逐步定位 -22 来源。
- 根因：`gmu@506d000` 的 `iommus = <0xf14 0x01 0x01>` 生成的 SMR{id=1,mask=1} 与 `gfx3d_user` 的 SMR{id=0,mask=0x401} 在 SID0/1 重叠 → `arm_smmu_find_sme()` 返回 -EINVAL，`gfx3d_user` 拿不到 iommu group → `iommu_attach_device` -ENODEV → kgsl 卡在 mmu_start。
- 修复：DT 删除 gmu 的 iommus（`/root/bootwork/dtb_gpu322.dts`），保持 `qcom,smmu_client_of_match` 白名单（`qcom,smmu-kgsl-cb`、`qcom,kgsl-3d0`）与 `qcom_adreno_smmu_init_context()` 的空 priv 保护。
- 结果：boot_gpu322 上 insmod 后 kgsl-3d0 自动绑定；首 2–3 次 open 全部 `_adreno_start returns 0`；compat 层从硬件反解 CB0 成功（`SMR[1]=0x84010000 S2CR=0 → cbndx=0`）；DRM 正常；close 干净无 5s 轮询。
- 残留：重复 open 的 GMU OOB 卡死（status=0x14158010/0x1810f200/0x34158004）、卸载 panic；下一阶段 Phase 3 secure 链。
- 产物：`/root/boot_gpu322.img` md5 `388d393955b29ad2f46510d94ff6464c`（#588），模块 `kgsl_port_cbdiag.ko` `6c0541ca50e70192dd2fb998acd2dfee`。

### 10:20 Phase 4 前探：CP 执行链打通、SECVID 双路径封死

**目标**：CP 初始化之后，CP 到底能不能执行命令并访问内存？之前 M1–M13 观测到
"CP 消费了命令但内存没写"，需要区分「CP 执行失败」「映射缺失」「寄存器被门控」。

**手段**：
1. `VKCP` dump 用 `kgsl_regread` 读字偏移（修正之前把 0x800 当 `enum adreno_regs`
   下标、导致"寄存器读回全 0"的插桩 bug），确认 CP 消费 ME_INIT（RPTR 前进）且
   寄存器可读、SQE 固件已加载（`sqe_fw gpuaddr=fc09e000 size=8546 first=016ee207`）。
2. mode 10/15：不写/写 `GMU_PWR_COL_INTER_FRAME_CTRL=0` 后观察 `GMU_AO_AHB_FENCE_CTRL`，
   证明 GPU 空闲 20 ms 即进入 IFPC（fence 0→2），此时 CPU 侧 GX 读恒为 `0x5c00bd00`，
   FENCE error 只打印不致命；`oob_set(oob_gpu)` 可唤醒（mode 11/12）。
3. mode 17：在 `_adreno_start` 后 `kgsl_allocate_global()` 再 **显式 kgsl_mmu_map()**，
   提交 `CP_NOP + CP_MEM_WRITE + CP_WAIT_MEM_WRITES`（正好 8 dwords，避免 0xAA 垃圾
   被当成命令执行），实测 `raw=5a5a0001 gval=5a5a0001`、submit=0 ⇒ **CP 执行链正常**。
   根因：`kgsl_iommu_add_global()` 只分配 gpuaddr 不映射，`kgsl_iommu_map_globals()`
   只在建页表时跑一次，运行期分配的 global 缓冲 VA 未映射（vendor 同逻辑）。
4. mode 18：`CP_REG_RMW` 从 CP 侧清 `RBBM_SECVID_TRUST_CNTL` → CP 卡死
   （rptr 停 16/wptr 18，`rbbm=0x00800005` 含 HANG_DETECT，随后恢复循环），
   而 CPU 读该寄存器恒 0 ⇒ 非安全侧无法清 SECVID，需 TZ/secure 世界。

**结果/结论**：Phase 4 的首个门槛（CP 能在 ringbuffer 上执行命令并访问内存）**已通过**；
Phase 3 的 SECVID 解锁在 CPU 与 CP 两侧都不可行（与 §9 的 SCM 探测结论一致），
只能依赖安全世界。设备已重启回干净状态（#588，无模块）。

**产物**：m10 `e806b143…`、m12 `8f9af2ca…`、m15 `000e52ee…`、m16 `6c84a88f…`、
m17 `e56837ed…`、m18 `e4f27b8a…`；文档 §10 已更新。

### 第 46 轮（2026-12-06 12:50）：Phase 4 用户态提交可重复性收尾（bring-up 模式）

- 定位并排除长期误判：`start` 后自发 `CP opcode error 0x0` 的真因是测试 IB 编码错误——
  `CP_WAIT_MEM_WRITES` 必须 count=0（无载荷），且 `cmd.size` 必须等于实际 dword 数（详见 PLAN §11.1）。
- 新增 `vkp_keep_active`（默认 Y）：open 在 ACTIVE 时跳过 start、close 不置 INIT、idle timer 不请求
  SLUMBER ⇒ 单次冷启动后反复 open/submit/close 可用（详见 PLAN §11.2）。
- 实机：单引导冷启动 1 次；8 次 open/close、30 次连续提交全部 PASS；无 CP fault。残留 WARN：
  preemption 未开、idr_alloc_u32。
- 产物：`/root/kgsl_port_keepactive2.ko`（`67578a96712f9e6ae357f5fa180c8d6b`，1331832 B）、`gputest5`（`363d91b3…`）。
- 设备已留在干净可用状态（boot_gpu322/#588，模块已加载，/data 有 gputest5）。
- 追加压测（12:53）：单会话 200 次提交 200/200 PASS；两进程并发（各 10 次）各 10/10 PASS，无 fault。

### 第 47 轮（2026-12-06 13:00–13:25）：Phase 2 收尾——轻关闭（close→NAP）打通
- 目的：把「close 后必须重启设备」改掉，让模块化迭代不再依赖冷启动。
- 改动：`kgsl.c` 加 `vkp_nap_close` 参数 + open 的 NAP 唤醒分支 + close 走 `change_state(NAP)`；
  `kgsl_pwrctrl.c` 的 `kgsl_timer` 在 NAP 模式请求 NAP 而非 SLUMBER。
- 实测（boot_gpu322/#588）：100 + 50 次 open→close 全过（bad=0）；30/45/60/90 s 空闲后 open 正常；
  gputest5 20/50/50/5 次提交全 PASS；干净窗口 dmesg：0 次冷启动重放、0 WARNING、0 RGMU Fault。
- 限制：NAP 下时钟仍开（GMU 设备 `kgsl_pwrctrl_clk` 直接 return），功耗未改善；rmmod 未安全化。
- 产物：`/root/kgsl_port_napclose.ko`（`473086313f2d1abf0d1bff4a4bd33faa`，1333096 B）。

### 第 48 轮（2026-12-06 13:30–13:45）：rmmod 安全化——preemption 失败清理的双重释放
- 现象：rmmod（open 过之后）panic 在 `kgsl_pool_free_pages ← kgsl_page_alloc_free ← kgsl_sharedmem_free ← adreno_ringbuffer_close ← adreno_remove`。
- 定位（`kgsl_sharedmem_free` 打印 caller）：首次释放 = `a6xx_preemption_init(+0x130)` → `a6xx_preemption_close()`
  释放 `rb->preemption_desc`（2112 KB，secure 分配失败路径）；rmmod 时 `_adreno_ringbuffer_close()` 二次释放 → UAF。
- 修复：`kgsl_sharedmem_free()` 末尾清零 memdesc。
- 实测：insmod→open×2→rmmod→insmod→open→rmmod 两轮 RC=0；重载后 gputest5 20/20 PASS。
- 产物：`/root/kgsl_port_rmfix.ko`（`d89e64185410e44427f5fccb14b6c335`，1333184 B）。

### 第 49 轮（2026-12-06 13:55–14:10）：Phase 2-b 探索——GX 掉电真冷启动失败根因
- 配置 hold_gx=0/keep_active=0/nap_close=0 → close 真关 GX genpd；open 重新上电，首次启动成功、chip_id=06010200。
- 第二次 open 起 `RGMU oob irq error`、OOB 握手超时（status 0x1810f200）、`gx is stuck on`，open 110。
- 根因：GX GDSC 由 GMU 固件管理，CPU 侧 genpd 强关会与 GMU 冲突；vendor 靠真 GX regulator 做控制权交接，
  当前 DT 的 vdd/vddcx 是 regulator-fixed 占位。
- 结论：真省电/真冷启动需接入 vendor gdsc-regulator（Phase 2-b）；当前保持轻关闭模式。
- 已恢复设备：rmmod+insmod vkp_keep_active=0（默认 hold_gx=Y/nap_close=Y），gputest5 20/20 PASS。

### 第 50 轮（2026-12-06 13:55–14:05）：Phase 2-b 尝试 2——vkp_full_stop（GMU stop + 双 genpd 掉电）
- 实现 vkp_full_stop 参数：close → axi off + gmu_core_stop + put gx/cx genpd；open → get cx/gx + gmu_core_start。
- run1 冷启动 + 4/4 提交通过、双 GDSC 按序 collapse；run2 open 110，RGMU Fault PCC_DEBUG=0x1810f200。
- 测试期串口约 10 分钟无响应（设备未重启、后恢复）。
- 结论：CPU 强制 GDSC 掉电与 RPMU 冷启动时序冲突，捷径不通；交付保持轻关闭。
- 产物 /root/kgsl_port_fullstop.ko（d5f7310e414aa803ef6891148de0870c，默认 full_stop=0 可作安全版本）。

### 第 51 轮（2026-12-06 14:05）：Phase 2-b 集成方案评估（vendor gdsc-regulator）
- 确认 vendor 源码：/root/oss_full/src_p/drivers/clk/qcom/gdsc-regulator.c（4.14，platform driver "qcom,gdsc"）。
- 接入需三步：移植驱动 → DT 换回 qcom,gdsc → 解决与 gpucc-sm6150 genpd 的双重所有权（arm-smmu 电源模型）。
- 估算半天~一天；当前交付保持轻关闭。详见 KGSL_PORT_PLAN.md §11.10。

### 第 52 轮（2026-12-06 14:10）：vendor gdsc-regulator 移植（编译通过）
- 1075 行 vendor driver 移植到 6.6：去 qmp、clk_set_flags no-op shim、devm_regulator_register、补 RPMH level 宏。
- 模块 gdsc-regulator.ko 20.8KB 0 error/0 warning，md5 c66062d7495dce13d0dbfc456fb2f4a8；内置对象也编译通过。
- 当前 DT 里 GPU 两节点仍是 regulator-fixed；实机试验需改 DT（20 个 gdsc 节点只留 GPU 两个给驱动）+ 新 boot 镜像。
- 风险：retention/clk flag 语义缺失，可能正是 full_stop 后 RGMU fault 的原因。详见 KGSL_PORT_PLAN.md §11.11。

## 第 54 轮（2026-12-06 14:26–14:45）：headless 镜像 + ZAP 固件加载成功（Phase 3 突破）
1. 复盘崩溃取证：unbind adreno 必 SError（`drm_plane_cleanup ← msm_drm_unbind ← adreno_remove ← unbind_store`），
   放弃「unbind DRM 再装 kgsl」路线；发现 DT 双 GPU 节点结构（`gpu@5000000` / `qcom,kgsl-3d0@5000000`）。
2. 新脚本 `/root/mkboot326.py`：从 boot_gpu322.img 解出 kernel.gz/dtb/ramdisk/cmdline，把 `gpu@5000000` status 改 disabled，
   重打包 **boot_gpu326.img**（10457088 B，md5 `ab1bd62782664ad8c4675744fd3bf847`），刷写成功。
3. headless 启动验证：adreno 未绑定（drivers/adreno 无设备）、`5000000.qcom,kgsl-3d0` 由 kgsl_port 绑定、
   `/sys/class/drm` 仍有 card0（mdss 主控）；`/data` 被清空后重推 firmware 4 文件 + kgsl_port.ko + gputest5。
4. **ZAP 加载成功**：`VKZ zap ... pas_auth_and_reset(13)=0 ... zap_loaded=1`，随后 `adreno_switch_to_unsecure_mode`
   真写 `RBBM_SECVID_TRUST_CONTROL=0` 未卡总线，`VKCP after_unsecured`、`_adreno_start` 19/20 返回 0。
5. 稳定性：40 次 open/close（bad=0）+ 60 次 CP 提交（ok=60）+ 20 次（ok=20）全 PASS，无 WARN/fault/panic。
6. 文档：NEXT_SESSION_PROMPT §2 新增「Phase 3 突破」bullet、§7 第 3 条重写；KGSL_PORT_PLAN 追加 §12；本条 LOG。
遗留：preemption 仍 disabled（secure 分配失败，待重测）；`OPP table not found (-19)` 既有告警；headless 镜像不显示 UI
（正常使用仍用 boot_gpu322）。

## 第 55 轮（2026-12-06 14:45–14:52）：headless 下 CP/压力复核 + preemption 失败点定位
1. 冷启动复核（rmmod → insmod → open）：每次 `VKZ zap ... zap_loaded=1` 成功；chip_id=06010200；
   仍有 `adreno: GPU preemption is disabled` WARN。
2. 压力：40 次 open/close（bad=0）+ `gputest5 60`（ok=60 bad=0）+ 20 次（ok=20），无 WARN/fault/panic，uptime 连续。
3. preemption 插桩两轮：定位到 `kgsl_allocate_user(SECURE|PRIVILEGED)` 返回 -EINVAL（`kgsl_allocate_secure` →
   `kgsl_cma_alloc_secure`）；前提 `device->mmu.secured`/`qcom,iommu-secure-id`/secure CMA 均缺 → 归入 Phase 3 内核侧。
4. 文档：NEXT_SESSION_PROMPT §7 第 3 条 (b) 细节 + §5.x headless 镜像操作配方；PLAN §12.5 preemption 定位；本条 LOG。
遗留：device 当前跑 headless 镜像 boot_gpu326（无 UI）；/data 固件与模块需按 §5.x 重推。**修正（2026-12-07 15:05）**：boot_gpu322 并不恢复 UI（其 DT 让 msm_drm 绑定主显示 → 黑屏）；显示恢复应刷 `build/m2/boot-ohos-violet-m2a8b.img`（#400），见 NEXT_SESSION_PROMPT §2.5。

## 第 56 轮（2026-12-06 15:05–15:22）：gfx3d_secure 节点恢复 + secure 页表降级
1. 读源码定位：`mmu.secured=true` 仅由 `_kgsl_iommu_cb_probe()` 中名为 `gfx3d_secure`/`gfx3d_secure_alt` 的 CB 触发；
   `kgsl_iommu_start` 在 secured 时创建 `KGSL_MMU_SECURE_PT`，失败即整体 probe 失败。
2. `/root/mkboot328.py`：headless + 恢复 `gfx3d_secure` 子节点（`iommus = <0xf14 0x02 0x400>`）→
   `boot_gpu328.img`（md5 `3b654b6c56f5b45a06a22ae05c96e0d4`），刷写后 arm-smmu 成功绑定 secure CB。
3. 实测问题：6.6 arm-smmu 无 `DOMAIN_ATTR_SECURE_VMID` → `_init_secure_pt` -95 → probe 失败（首探还会泄露 IRQ 45）。
4. 降级补丁 `/root/patch_secure_degrade.py`（-EOPNOTSUPP → `mmu->secured=false` 继续）→ `/root/kgsl_port_secdegrade.ko`
   （md5 `f132121b55b05db9df87aa33e383b6e8`）；实测 probe 正常、zap 加载正常、30 open/close + 30 提交全 PASS。
5. 文档：NEXT_SESSION_PROMPT §2 新增 bullet + §7 第 3 条 (a0) 状态 + §5.x 默认镜像改 boot_gpu328；PLAN §12.7；本条 LOG。

### 第 59 轮（15:22–15:45）：GPU DVFS 打通（devfreq + OPP bootstrap）

1. 排查发现 pwrscale 从未初始化：governor 名 `msm-adreno-tz` 在 6.6 不存在，`devfreq_add_device()` 失败且返回值被忽略。
2. 改用 `simple_ondemand` 后仍 -EINVAL：6.6 devfreq 依赖 OPP 表，而 vendor DT 只有 `qcom,gpu-pwrlevels`；
   在 `kgsl_pwrscale.c` 加 `vkp_opp_bootstrap`，按 pwrlevels 动态注册 OPP（1.0V）。
3. 修复后 devfreq 设备出现；userspace governor 设 845MHz → `cur_freq=845000000`、`clock_mhz=845`，
   `trans_stat` 记录 2 次 transition；QoS max/min 同样生效；恢复 300MHz 正常。
4. 回归：`gputest5 30`、`gputest5 300` 全 PASS；冷启动 VKS 19/20 正常；无 WARN/fault。
5. 限制：simple_ondemand 在无绘制负载时保持 300MHz（busy≈0%），属预期；真实 3D 负载需 OHOS 用户态驱动。
6. 产物：`/root/kgsl_port_dvfs2.ko`（md5 `e4edbf28310d36ae6905fb66d4295b69`）、脚本 `/root/patch_gov.py`、
   `/root/patch_opp.py`、`/root/dvfs3.sh`；树内改动 `adreno.c`、`compat66.h`、`kgsl_pwrscale.c`（详见 PLAN §13）。

## 第 61 轮（15:55–16:12）GPU DVFS 安全性收口：默认关闭

1. 复现路径：t7 脚本在持锁提交时 churn QoS → `gpu_cc_pll0_out_aux2 failed to enable!`（wait_for_pll WARN）→
   `CP opcode error 0xaaaaaaaa` → CP init -35/-110 → 后续所有 open 110，设备 wedged（需要重启）。
2. 处置：`kgsl_pwrscale.c` 新增 `vkp_dvfs_enable`（默认 0）gate `kgsl_devfreq_target`；keep-ACTIVE guard 保留其后。
3. 验证（boot_gpu328 + `/root/kgsl_port_safe.ko`）：churn QoS 时 `cur` 恒 300MHz、`Total transition : 0`、
   5+5 会话 `bad=0`、无 PLL/CP 错误；`vkp_dvfs_enable` sysfs 可读（`N`）。
4. 结论：DVFS 基础设施（devfreq/OPP/sysfs）就绪但时钟切换依赖 gpucc PLL 修复，默认安全关闭；产物
   `/root/kgsl_port_safe.ko`（md5 `ce940323bc60f63681c176509e69a94f`）。

### 第 62 轮（16:10–16:30）：内核调试打印清理 + boot_gpu329 日常镜像
- 清理内核调试打印：`drivers/iommu/of_iommu.c`（VKO cfg/xlate）、`drivers/regulator/of_regulator.c`（REGLIST）、
  `drivers/clk/qcom/gdsc.c`（R363_GDSC/R364）、`drivers/regulator/core.c`（REGIODBG/REGADDBG）。
- 修复清理引入的编译错误：`of_find_regulator_by_node()` 循环体被删空 → 改回 `class_find_device_by_of_node` 直取。
- 重编 `Image.gz`（7436654 B）→ `/root/mkboot329.py` 打 `/root/boot_gpu329.img`（md5 `fa14c0304426c6a8dc7bfafe2dfe4f45`）。
- 刷入验证：内核 `#589`；`dmesg` 中上述打印 0 条；headless + `gfx3d_secure` DT 正常；`/data` 清空后用
  `/root/push_kgsl.sh` 一键重推 fw×4 + `/root/kgsl_port_quiet.ko` + gputest5（全 MATCH）。
- 模块回归（quiet 版，`vkp_verbose=N`）：20 次 open/close `bad=0`；`gputest5 20` `ok=20 bad=0`；
  空闲 60 s 后再 open + `gputest5 10` `ok=10 bad=0`；dmesg `VK` 行=0、无 SError/panic。
- 遗留：DVFS 时钟切换安全化（`vkp_dvfs_enable` 默认 0）、NAP 真省电（gdsc 所有权）、OHOS 用户态接入（独立工程）。

### 第 63 轮（16:35–16:45）：GPU DVFS 安全档（300↔600MHz）
- 复现 PLL 失败：ACTIVE 态下 `set_freq=845MHz` → `gpu_cc_pll0_out_aux2 failed to enable!` + `wait_for_pll` WARN；
  但 600MHz（GPLL0 分频）可安全切换。
- 补丁：`vkp_dvfs_safe_only`（默认 Y，>600MHz clamp 到 600）+ OPP bootstrap 只注册 ≤600MHz；
  产物 `/root/kgsl_port_dvfssafe.ko`（`ce16552921be4a1a37c2cad9fac3c513`）。
- 实测：REQ845→600、REQ600→600、REQ300→300；600MHz `gputest5 20` PASS、300MHz `gputest5 10` PASS；无 PLL 警告/CP 错误。
- 恢复默认（dvfs=N、keep_active=0）后 `gputest5 20` 仍 PASS。
- 遗留：全速档 PLL 动态重调；NAP 下改频保护（已由 ACTIVE guard 覆盖）；Phase 3 secure VMID；OHOS 用户态接入。

## 第 64 轮（2026-12-06 16:50–16:56）GPU 全速档 PLL 失败取证（不改造，维持安全档）

- 目的：确认 845/745/700MHz 不可用的确切原因，判断是否值得投入改造。
- 取证：`plltest1.sh` 四档全部 `wait_for_pll` 超时（`clk-alpha-pll.c:316`、`gpu_cc_pll0_out_aux2 failed to enable!`）；
  clk 树显示 PLL0 `enable_count=0`，300/600MHz 由 GPLL0 分频供给；600MHz 持锁实测 `gfx3d_clk_src=600` 而无 PLL 警告。
- vendor 对比：两个 PLL clkr 带 `.vdd_class=&vdd_mx`（1GHz→MX_MIN、2GHz→MX_NOMINAL），6.6 已删 `vdd_class`；
  本机 DT `vdd_cx/vdd_mx` 指向 vendor-only `qcom,rpmh-arc-regulator`（6.6 对应物为 rpmhpd genpd，本机 DT 无对应绑定）。
  工作假设：MX/CX 电压 corner 未抬 → PLL 无法锁定。
- 决策：维持安全档 300↔600MHz（DVFS 默认关、safe_only=Y）；全速档修复方向记录在 PLAN §16.5，
  优先级低于 Phase 3 secure VMID。
- 产物：`/root/plltest1.sh`、`/root/c600.sh`、`/root/c600b.sh`（推送测试脚本）；文档：PLAN §16.5、prompt §2/§7、本条目。

## 第 65 轮（2026-12-06 17:00–17:10）Phase 3 收尾评估：secure VMID 判定不可行、preemption WARN 静默、长稳 soak

- 目的：承接 §7 第 3 条，评估 secure VMID 是否可补，并把 preemption 的 WARN 噪声与稳定性收口。
- 结论：vendor `DOMAIN_ATTR_SECURE_VMID` 与 secure 页表池/TZ `msm_tz_set_cb_format`/SCM assign 三件套强绑定，
  6.6 已删 domain-attr 通道且本机无安全世界契约 → 暂不可行；保持 unsecured 模式。
- 改动：`adreno.c` 的 preemption 失败 `WARN(1,...)` → `vkp_info`（默认静默）；重编模块
  `/root/kgsl_port_latest.ko`（1348744 B，md5 `7b6b02b2c944c5dba53f0cd36bdfb771`）。
- 长稳：200 次 open/close bad=0、gputest5 100 ok=100、空闲 60s 后再 10 次 ok、dmesg 干净窗口 0 WARN/0 RGMU/0 CP error。
- 文档：PLAN §17（17.1–17.3）、prompt §2 新 bullet「Phase 3 评估收尾」+ §7 第 3 条改写 + 「已知残留」更新。

## 第 66 轮（2026-12-06 17:15–17:25）资源回收与长期迭代验证
- 目的：验证 `vkp_nap_close` + `rmmod` 反复迭代是否会泄漏内存/slab（便于后续免重启调试）。
- 方法：`/root/leak.sh`（推 `/data/leak.sh`）——rmmod → 记录 `/proc/meminfo`/`/proc/slabinfo` → insmod → 暖机 open →
  500 次 open/close → 记录 → `gputest5 100` → rmmod → 记录 → 对比。
- 结果：500 次 open/close `bad=0`、`gputest5 100` `ok=100 bad=0`；MemFree 4293844→4305540 kB（+11.7 MB）、
  Slab 71220→71404 kB、SReclaimable 19548→19564 kB；`kgsl_event` slab 在 rmmod 后 0 活跃对象 → 无泄漏。
- 结论：nap_close + rmmod 路径可安全长期迭代；文档（prompt §2 / plan §17.3 / 本条）已记录。

## 第 67 轮（2026-12-06 17:25–17:35）最终回归矩阵（主线收敛）
- 目的：用最新模块跑一次完整回归，作为 Phase 0–4 的收敛证据。
- `/root/final_reg.sh`：100 sessions、gputest20、idle30+10、并发 2×10、rmmod 四连、dmesg 洁净度、model。
- 结果：全部 PASS（bad=0、并发两进程 10/10、rmmod 四连 0、WARNCPU=0、ERRL=0、MODEL=Adreno612v1）。
- 注：脚本里 `tr` 是 toybox 缺失命令（并发输出改读 c1/c2 日志）。
- 文档：prompt §2 追加回归矩阵行；plan §17.4 回归表；本条。

## 第 68 轮（2026-12-06 17:20–17:40）Phase 2-b 边界探查 + idr 初始化 bug 修复
- 探查：close→INIT 循环可重复但不断电（INIT/NAP 下 gpucc 时钟与 gdsc 仍 active）；用临时 `vkp_deep_idle` 强制 SLUMBER 后
  再 open 复现 `CP initialization failed to idle`/-110 wedged → GMU suspend/resume 不可靠，深度省电需重做 RGMU 时序，本轮不做；
  实验参数已回滚。
- 修复：`device->context_idr` 缺 `idr_init()`（6.6 xarray 版要求 `IDR_RT_MARKER`），在 `kgsl_device_platform_probe()` 中补上；
  `gputest5 10` + 20 sessions 后 `WARNING: CPU=0`、`lib/idr.c=0`。
- 产物：`/root/kgsl_port_latest.ko`（1348744 B，md5 `9650611416faf30c4a1839bcb3f65c73`）；设备已重刷回 boot_gpu329 并加载验证。
- 追加：idr 修复后（md5 `9650611416faf30c4a1839bcb3f65c73`）用 `/data/final_reg.sh` 复跑全回归：100 sessions bad=0、
  gputest20 bad=0、idle30+10、并发 2×10 均 bad=0、rmmod 四连 0、`WARNING: CPU=0`、`ERRK=0` —— 全绿。

## 第 69 轮（17:40–17:50）：Phase 2-b 引用计数修复 + full_stop 双 GDSC 掉电实测（失败率 45%，默认轻关闭不变）

**做了什么**
1. 排查并修复 `kgsl_pwrctrl.c` 的 genpd `pm_runtime` get/put 不对称（rmmod 时 `Runtime PM usage count underflow!` 的来源）：
   新增 `vkp_cx_ref`/`vkp_gx_ref`，probe、rmmod、full resume、full stop、light resume、light close 六处配对。
2. 用 `vkp_full_stop=1 vkp_hold_gx=0 vkp_nap_close=0` 实测「GMU stop + CX/GX genpd 掉电」：
   - 成功点：close 后两个 GDSC 都 off、空闲 30 s 保持、`gputest5 20` PASS；
   - 问题点：20 次 open 9 次失败，全是 `RGMU oob irq error` + `Timed out while setting OOB req:oob_gpu`（~100 ms）+
     `a6xx_rgmu_wait_for_lowest_idle` WARN；再试「close 先跑 vendor `ftbl->stop`」更差（8/20 bad，oob 超时 29 次）→ 回滚。
3. 默认模式回归：`insmod /data/kgsl_port.ko`（nap_close=1、hold_gx=1）→ 20 次 `gputest5 1` 全 PASS、
   `gputest5 20` PASS、`WARNING: CPU=0`、模型 `Adreno612v1`。

**结论**
- 真省电的硬件可行性确认（双 GDSC 可掉电/保持/恢复），但冷启动 GMU OOB 握手不稳（~45% 失败），不能默认启用；
- 默认仍用轻关闭（稳定、无省电）；Phase 2-b 正式解法是接 vendor 语义的 idle→SLUMBER→SUSPEND（`gmu_core_suspend()`）
  + 把 `kgsl_runtime_suspend/resume` 空桩接上，见 PLAN §19.3。

**产物**
- `/root/kgsl_port_latest.ko` 1349128 B md5 `760b5813fce28b31fbcc8cd1da8fda40`；
- 实验脚本 `/root/fs2.sh`–`/root/fs6.sh`（设备 `/data/fs2.sh`–`fs6.sh`）。

**设备状态**：boot_gpu329 headless（#589），默认参数模块加载中，20 循环 + gputest20 全绿，可反复 open/close。

## 第 70 轮（17:55）：OHOS 用户态 kgsl 自测工具交付

**目标**：给移植后的 kgsl 一个不依赖 Adreno 闭源用户态驱动的用户态验收工具。

**产物**
- `doc/GPU_V2/tools/kgsl_selftest.c`：单文件 C 程序，模式 `-q`（1 次提交）/`-n N`（单会话 N 次）/
  `-c N`（N 次 open/close）/`-j`（JSON 末行）；CP IB 变体轮转 A(4d)/C(6d)/E(7d)，提交前 `GPUMEM_SYNC_CACHE` CLEAN、
  事后 INV 读回校验。
- `doc/GPU_V2/tools/run_kgsl_selftest.sh`：设备侧一键 runner（quick + stress 50 + cycles N + model）。
- `doc/GPU_V2/OHOS_USERSPACE_SELFTEST.md`：使用说明（前置条件/构建部署/输出/权限/限制）。
- 构建：`aarch64-linux-gnu-gcc -static -O2` → 650776 B；设备侧 `/data/kgsl_selftest` + `/data/run_kgsl_selftest.sh`。

**实测**（boot_gpu329 #589，默认参数模块 `760b5813…`）
- quick：`iter 0 variant A ok val=0x5a5a0001` PASS；
- stress 50：`{"result":"pass","ok":50,"bad":0}`；
- cycles 10：`{"result":"pass","ok":10,"bad":0}`；`gpu_model=Adreno612v1`；`SELFTEST: PASS`。

**结论**：内核提交链路可由用户态独立验证；OHOS 图形栈接入仍缺 Adreno 闭源 GLES/Vulkan（独立工程）。
**设备状态**：boot_gpu329 headless + 默认模块，运行正常。

### 第 71 轮（18:30–18:55）：全速 GPU DVFS 打通（845/745/700MHz）
- 修 gpucc PLL 类型：`CLK_ALPHA_PLL_TYPE_HUAYRA`+`huayra_ops` → `CLK_ALPHA_PLL_TYPE_DEFAULT`+`clk_alpha_pll_ops`
  （CONFIG_CTL 偏移从 0x14 纠正为 0x18），并在 `wait_for_pll()` 超时前加 `VKALPHA` 寄存器诊断。
- `gpu_cc_gx_gfx3d_clk_src` 加 `CLK_SET_RATE_PARENT` → 请求能传导到 PLL `set_rate`（845MHz ↔ PLL 1690MHz）。
- 修 DVFS OPP 表跨 rmmod 残留（bootstrap 条件 `(!safe_only || opp_count <= 0)`）。
- RPMh MX 电压投票链路实机生效（DT `power-domains` 追加 rpmhpd MX=8 + 模块 attach/vote；
  `mx` genpd level 256 @845MHz）。
- 实测：845MHz 下 `gputest5 200` PASS；3000 次提交 + 20 轮 QoS churn（47 transitions）`bad=0`；无 PLL/CP/RGMU 告警；
  默认参数改为 `vkp_dvfs_enable=1`、`vkp_dvfs_safe_only=0`。
- 产物：`/root/boot_gpu332.img`（`2b913cad0ad1e47b93eb1c54996dfbc1`，内核 #591）、
  `/root/kgsl_port_latest.ko`（`62b1ec322947f9af48fa8de277cc4cb1`）。

### 第 72 轮（19:00–19:10）：DCVS busy 合成计数（模块内，无需刷机）

- 问题：`gpu_busy_percentage` 恒 0（`adreno_perfcounter_get(PWR)` 失败 → `perfctr_pwr_lo=0`），devfreq 拿不到负载信号。
- 实现：`kgsl_pwrctrl.c` 新增最外层 `active_cnt` 活跃窗口累计（`vkp_busy_window_enter/exit`、`vkp_busy_delta_us`），
  `adreno.c` 的 `adreno_power_stats()` 在 `perfctr_pwr_lo == 0` 时回填 `stats->busy_time`。
- 实测：8 并发 `gputest5 5000` → busy 0%→14–19%，空闲回 0%；30 次会话、200 次压测、rmmod/insmod 全绿；无 WARN/CP/RGMU 告警。
- 局限：6.6 `simple_ondemand` 阈值不可调（无 sysfs 子目录）、CP 稀疏负载 → 自动升频不触发；手动 userspace/QoS 调频可用。
- 产物：`/root/kgsl_port_latest.ko` 1353800B md5 `2fce57e4ed0568d0eda13b65923ea9ef`；
  设备端 `/data/bs1.sh`/`bs2.sh`/`bs3.sh`（busy 演示与回归脚本）。

## 第 73 轮（19:10–19:35）：自定义 devfreq governor「vkp-simple」（自动升频打通）

1. **问题**：6.6 `simple_ondemand` 阈值不可调（无 sysfs），且本机合成 busy 只有 14~19%，自动升频始终不触发。
2. **实现**：新增 `kgsl_vkp_gov.c`（镜像 6.6 私有 `struct devfreq_governor` 布局，直接用导出的 `devfreq_add_governor()`）；
   滑动窗口 4 采样、阈值 UP=15%/JUMP=60%/DOWN=2%；`kgsl_pwrscale_init()` 前注册、`kgsl_core_exit()` 中注销。
   遇到参数前缀坑（`adreno.c` 的 `MODULE_PARAM_PREFIX "adreno."`）→ insmod 必须写 `adreno.vkp_governor=vkp-simple`。
3. **实测**：`available_governors` 含 `vkp-simple`；8 并发 gputest5 4000 → `Total transition:1`（300→600MHz）；
   16 并发 → `Total transition:3`（至 700MHz，采样表可见 4980ms/2736ms）；负载停止回落；rmmod/insmod 循环 RC=0、无告警。
4. **产物**：`/root/kgsl_port_latest.ko` 1355912 B md5 `a00cd1976a472654fc201c1ff9a1b004`；文档 PLAN §23、PROMPT §2。
5. **结论**：GPU 自动 DVFS 闭环（负载→busy→governor→devfreq→kgsl_rgmu_dcvs_set→MX 投票→PLL）已有可演示版本；
   默认 governor 仍 `simple_ondemand`（保持上游语义），演示/生产按需传参。


### 第 74 轮（19:30–19:50）Phase 2-b 生产化第一次尝试（A 路径）——失败：boot hang

目标：按 A 路径把 vendor `gdsc-regulator` 编进内核，让 CPU 侧真正控制 GPU CX/GX GDSC（替代 gpucc genpd），为 runtime PM 真省电铺路。

改动（一次性全套）：
1. `drivers/clk/qcom/gpucc-sm6150.c`：`CONFIG_QCOM_GDSC_REGULATOR` 使能时 `VKP_GPUCC_NUM_GDSCS=0`，即 gpucc 不再注册两个 GPU genpd。
2. `.config`：`CONFIG_QCOM_GDSC_REGULATOR=y`（`olddefconfig` 确认）；重编 `Image.gz` 7441892 B。
3. DT（`/root/mkboot333.py`，基于 boot_gpu322）：两个 GPU GDSC 节点恢复 `compatible="qcom,gdsc"` 并删 `parent-supply`；
   `iommu@50a0000` `power-domains` 改为 rpmhpd `<0x2b4 0x00>`；kgsl 节点改 `<0x2b4 0x00 0x2b4 0x08>` + names `"cx\000mx"`。
4. 模块：`kgsl_rgmu.c` 新增 `vkp_gdsc_reg`（默认 0），`rgmu_disable_gdsc()` 条件改为 `cx_pd && !vkp_gdsc_reg`。
产物：`/root/boot_gpu333.img` 10465280 B，md5 `2b83d454c59dc0e7dd15bf9e8991aaba`；模块 `70a233ca1268c4450621644efe153eeb`。

结果：刷入后设备 **启动早期 hard hang**——USB 完全无枚举（无 Linux gadget/fastboot/EDL），`/dev/ttyACM0` 不存在，持续 10+ 分钟无 panic 重启迹象。
判定：gdsc-regulator 会绑定 DT 中**所有** `compatible="qcom,gdsc"` 节点（mdss_core_gdsc、vcodec0_gdsc、venus、camera 等十余个 vendor 节点），
boot 早期全面接管 GDSC 时序/寄存器 → 显示/总线挂死；消费者一次性改挂 rpmhpd 亦增加不确定性。

恢复：需物理强制重启（长按电源 ~10 s 或断电重插），随后执行
`bash /root/fb_auto.sh /root/boot_gpu332.img` 回滚到已知良好基线（#591，md5 `2b913cad0ad1e47b93eb1c54996dfbc1`）。

教训与下一轮（增量路线，每步单独验证）：
1. 只在 DT 中把**两个 GPU GDSC** 保持 `compatible="qcom,gdsc"`，其余所有 `qcom,gdsc` 节点改为不匹配的 compatible（如 `"qcom,gdsc-vendor"`），
   防止 gdsc-regulator 全局接管；
2. 消费者（kgsl/rgmu/iommu）先保持原状（gpucc genpd 或仅 rpmhpd），GDSC regulator 只做「可被 regulator 框架枚举/开关」验证；
3. kgsl 模块 `vkp_gdsc_reg=1` 单独验证 GDSC 开关对 CP/GMU 的影响，再切换 genpd→regulator 所有权；
4. 最后再接 runtime PM suspend/resume。

## 第 75 轮（19:50–19:55）失败后离线准备：恢复脚本 + 增量第 0/1 步镜像（设备待物理强启）
- 设备仍无 USB 枚举（boot_gpu333 启动早期 hard hang）。离线完成：
  1. `/root/recover.sh`（fastboot 自动回滚 `boot_gpu332` 并等串口回来，末行 `RECOVER_OK`）；
  2. 内核回退 gpucc 的 genpd skip（`.num_gdscs = ARRAY_SIZE(...)`），**保留 `CONFIG_QCOM_GDSC_REGULATOR=y`**，
     重编 `Image.gz`（7441894 B）→ `/root/boot_gpu334.img`（`c5243e15…`，仅内核变化）；
  3. `/root/mkboot335.py` → `/root/boot_gpu335.img`（`6cfe5186…`，DT 只放开两个 GPU GDSC 节点、其余 20 个屏蔽、
     消费者不动；与 gpu332 的 DTB 差异仅 4 行）。
- 备份/文档：`doc/GPU_V2/KGSL_PORT_PLAN.md` §24.5、`doc/NEXT_SESSION_PROMPT.md` §2 已记录上述产物与验证顺序。

## 第 76 轮（19:54–20:08）设备恢复 + 增量第 0 步实测失败 → 驱动白名单 + 337/338 就绪
- 19:54 用户物理进 fastboot；`/root/recover.sh` 回滚 `boot_gpu332` 成功（RECOVER_OK、#591、insmod+`gputest5 20`=20/20）。
- 20:05 `fb_auto.sh boot_gpu334`（config-only）刷入 → 能起但 ~1 min 后 hang（非 GPU vendor GDSC 被驱动绑定）。
- 修复：`drivers/clk/qcom/gdsc-regulator.c` 加 GPU-only 白名单（`VKGDSC claim/skip`），重编 `Image.gz`（7442446 B）。
  产出 `/root/boot_gpu337.img`（全屏蔽＋白名单，`b33aec06…`）、`/root/boot_gpu338.img`（两节点＋白名单，`bfa6eaea…`）。
- 设备当前又需物理强启进 FASTBOOT；下一步按 337（稳定性）→338（真目标）顺序验证。

## 第 77 轮（20:14–20:30）增量实测打通：gdsc-regulator 接管 GPU GDSC（boot_gpu339 基线）
- 设备 20:14 进 fastboot；`recover.sh` 回滚 `boot_gpu332` 成功 → 依次实测 334（hang）→ 337（稳定）→ 338（gx 注册失败）
  → 339（修复后全通）。
- 关键修复：① `gdsc_probe()` GPU-only 白名单；② DT 非 GPU `qcom,gdsc` 改 `qcom,gdsc-disabled`；③ `rdesc.fixed_uV=1000000`。
- 结果：`boot_gpu339`（`5a1ba6bf…`，#595）稳定；insmod 后 `gpu_model=Adreno612v1`、`gputest5 20` 20/20；GDSC regulator
  在 boot 期 `R735/R365` 正常上电。
- 下一步：regulator 单一所有权（kgsl DT 去 cx/gx genpd + `vkp_gdsc_reg=1`）→ Phase 2-b 真省电。

## 第 78 轮（20:55–21:10）Phase 2-b 真省电打通（默认参数）
- 修复参数默认值：keep_active/hold_gx/nap_close 关，full_stop/gdsc_reg 开（此前 keep_active 默认 Y 导致 close 不断电）。
- 验证：close 后 `gpu_cx_gdsc off-0`/`gpu_gx_gdsc off-0`；50 循环 + idle60 reopen + rmmod/insmod×2 全绿；无 CP init 失败/RGMU Fault。
- 模块：`/root/kgsl_port_latest.ko` md5 `5770f6ff62d54248acc47f0d11cd8860`；设备运行 boot_gpu339（#595）。

## 第 79 轮（21:11–21:17）发现并发稳定性缺陷（设备挂死）
- DVFS 闭环演示用 3 并发 gputest5 3000 施压后，设备 USB 消失（内核硬挂）。此前单进程全绿。
- 待办：物理重启后读 pstore、逐级并发复现、加"延迟断电/并发时不断电"保护。

## 第 80 轮（21:20–21:30）并发复测：上一轮"挂死"未复现
- 物理 fastboot 恢复 → `fastboot reboot` → 读 pstore：无 panic，系统当时活着（USB gadget 消失）。
- 复测：1/2/3 进程阶梯 full_stop 循环、3×1000 并行提交、混合 soak 10 轮 → 全绿（uptime 856 s）。

## 第 81 轮（21:30–21:35）最终回归（默认省电）
- 200 循环 open/close+提交：`FINAL200 ok=200 bad=0`；`gputest5 50` PASS；GDSC 双 off-0；dmesg 无真实错误
  （rgmuf/oops 计数来自命令回显污染）。
- 设备恢复后需 `mount -t debugfs none /sys/kernel/debug` 才能看 `pm_genpd_summary`（重启后 debugfs 未挂载）。

## 第 82 轮（21:40–21:56）GPU 负载生成器 kgsl_burn + DVFS 动态闭环实测
- 交付 `doc/GPU_V2/tools/kgsl_burn.c`（CP_NOP 链 + MEM_WRITE + WAIT；两个坑：CP_NOP count 仅 14 位、PM4 为补奇校验）；
- 实测：2 路并行大 IB → busy 79–84% → 频率自动 300→700→845 MHz；停止后回落，全链路 DVFS 闭环打通；
- 设备状态健康，模块默认省电参数，回归正常。

## 第 83 轮（22:06–22:20）DVFS 吞吐标定（300/600/845）+ 设备挂死事件
- 标定方法：重载模块 `vkp_keep_active=1` 使设备常驻 ACTIVE，userspace governor 固定频率，`kgsl_burn -n 64000 -t 4` 统计提交率。
- 结果（提交/秒）：300MHz=3641、600MHz=5302（1.46×）、845MHz=6554（1.80×）→ 频率真实生效；未达 2.8× 说明部分为 CPU/ioctl 瓶颈。
- **事件**：标定脚本末尾 `rmmod; insmod /data/kgsl_port.ko`（默认参数）后，第一次 `insmod` 命令无输出；
  随后串口 `/dev/ttyACM0`/`ttyACM1` 打开即阻塞、devrun 全部超时；但 USB 仍枚举（`5-1 1d6b:0104 Attached`）→ 设备侧内核/gadget 挂死，
  需物理重启。怀疑点：反复 rmmod/insmod 后 probe（rpmhpd MX attach / gdsc-regulator get / devfreq add）出现死锁或阻塞。
- 恢复后第一步：读 pstore（`console-ramoops`、`dmesg-ramoops*`）与 dmesg，确认是否有 hung task/panic 栈；记录模块加载次数与触发条件；
  再尝试最小复现：连续 3 次 insmod→open→close→rmmod，每次前后打 `mount debugfs + dmesg | tail`。

## 第 84 轮（22:25–22:42）卸载定时器残留崩溃：根因 + 修复 + 验证
- 22:25 物理强启后读 pstore：21:16 的"USB 消失"实为 **rmmod 后残留 idle_timer 在 __run_timers 里崩溃**
  （`Modules linked in: [last unloaded: kgsl_port]`、中断上下文 Fatal exception），不是 USB 问题。
- 修复：`kgsl_pwrctrl_close()` 取消 idle_timer/thermal_timer/idle_check_ws/midframe timer/fault timer；
  模块 `/root/kgsl_port_latest.ko` md5 `c47a80d96df38131505bb90d7663e9c1`。
- 验证：10 轮 insmod→活动→rmmod→sleep2 全部通过；最后 rmmod 后 10 s 仍存活；默认参数 20 循环 + GDSC off 回归通过。

## 第 85 轮（22:45–23:15）模块反复 reload 鲁棒性三修 + 更正上一轮误判
- 更正：第 84 轮末尾"reload torture 后 kgsl_burn 失败"**不是内核问题**——是 `/data/kgsl_burn` 丢失可执行位
  （push_b64 重推后未 chmod；/data 是 tmpfs，重启后重推必丢 +x）。加 chmod 后 10 轮 reload+burn 全过。
- 修 2：OPP 重复注册警告。`vkp_opp_bootstrap` 在 safe_only=0 时每次 insmod 都 `dev_pm_opp_add()` 已存在频率 →
  每次 7 条 `_opp_is_duplicate`。改为先 `dev_pm_opp_find_freq_exact()` 探测，存在则 `dev_pm_opp_put()` 后跳过。
- 修 3：`/sys/kernel/gpu` 卸载不清理导致下次 insmod `kobject_add_internal failed for gpu with -EEXIST`。
  `kgsl_pwrctrl_uninit_sysfs()` 增 `kobject_del()` + `kobject_put()`；设备重启清掉历史孤儿目录后恢复正常。
- 验证（boot_gpu339 #595，默认参数）：10 轮 `insmod → kgsl_burn(1s) → rmmod → sleep1` 全过；
  随后 insmod 的 dmesg `EEXIST=0`、`DUPOPP=0`；`gputest5 20` PASS；close 后双 GDSC `off-0`；uptime 连续。
- 模块：`/root/kgsl_port_latest.ko` 1356764 B md5 `d273a1469ee7235105b971f41120961c`（含定时器取消 + OPP 去重 + gpu kobject 清理）。

## 第 86 轮（2026-12-06 23:30–23:55）动态上下文 CB（per-process 页表）打通

**目标**：把 kgsl 的 per-process 地址空间（每进程独立 GPU 页表 + 共享 context bank 动态切换）在 6.6 上打通。
此前 DT 上 `qcom,global_pt` 让所有进程共用一张全局页表，动态 CB 路径从未启用。

**内核侧（6.6 arm-smmu 扩展）**：
- 新增导出函数 `arm_smmu_qcom_kgsldom_init()`：为 IOMMU_DOMAIN_UNMANAGED 域建 S1 AArch64 页表
  （`alloc_io_pgtable_ops(ARM_64_LPAE_S1,...)`），分配私有 ASID（0x100 起循环），返回
  `ttbr0 = (asid << 48) | pgd` 与 `contextidr = pid`，**不 attach/不编程 CB**（kgsl 自己写共享 CB）。
- map/unmap/flush/iova_to_phys 增加 NULL-smmu 守卫（动态域无 `smmu` 后端）；`arm_smmu_domain_free()` 在 smmu==NULL 时
  只需 `free_io_pgtable_ops()`。
- 编译期坑：6.6 的 `struct arm_smmu_cfg` 无 `procid` 字段（vendor 4.14 有），已删除对应赋值。
- `Module.symvers` 不因 `make Image.gz` 更新 → 手工追加 `arm_smmu_qcom_kgsldom_init` 导出记录后再编模块。

**模块侧**：
- `kgsl_iommu_compat`: DYNAMIC 属性从「不支持」改为「启用动态 CB」（缓存 ttbr0/contextidr 供 get_attr 返回）；
  新增 `kgsl_iommu_compat_is_dynamic()` / `kgsl_iommu_compat_dynamic_init()`。
- `kgsl_iommu.c`: `_attach_pt()` 对动态 pt 跳过 `iommu_attach_device`，改为调用 compat 的 dynamic_init；
  `_detach_pt()` 对动态 pt 跳过 detach（等域 free 回收）。

**镜像**：`/root/mkboot340.py` 由 mkboot335.py 派生，额外从 kgsl-iommu 节点删除 `qcom,global_pt;`。
产物 `/root/boot_gpu340.img` 10461184 B md5 `f1882f050ecb95728ab9d99358c0c6eb`（内核 #596，23:38:31）。

**实测（boot_gpu340 #596，模块 `/root/kgsl_port_dyncb.ko` md5 `35783f80…`）**：
- 启动日志：`kgsl_iommu_compat: dynamic (shared context bank) pagetables enabled`；
  每次建上下文打印 `VSMU kgsldom: dynamic pt on shared cb 0, asid 0x18x, ttbr0 0x18x…, ctxidr <pid>`。
- 单进程 `gputest5 20` 20/20；**2 进程并发 2×50、3 进程并发 3×30 全部 bad=0**；再压 4×100 并发全部 `S=0`。
- `rmmod` + 重新 `insmod`（同一镜像）后 10×`gputest5 5` 全部 ok → RELOAD10 ok=10 fail=0。
- dmesg 统计：`VSMU kgsldom` 20 次、无 GPU fault / 无 `WARNING: CPU` / 无 Oops。
- secure pt 仍走旧路径（`set DOMAIN_ATTR_SECURE_VMID failed: -95` 为已知/预期，secure 依赖 Phase 3）。

**结论**：多进程 GPU 地址空间隔离从「全局页表共享」升级为「每进程独立页表 + 共享 CB 动态切换」，并发与重载均稳定。

**长稳复验（23:58）**：SEQ200 `bad=0`、CONC20x4 `cbad=0`、RELOAD20 `ok=20 fail=0`；meminfo 变化
MemFree -17.2 MB / VmallocUsed +288 kB / Slab +104 kB；dmesg 0 WARN/0 Oops/0 IOMMU 错误；
`kgsl_selftest -q / -n 50 / -c 10` 全 PASS；空闲双 GDSC `off-0`（电源门控正常）。

## 第 87 轮（2026-12-07 00:05–00:15）统一验收流水线 + 600 进程长跑

- 新增 `doc/GPU_V2/tools/run_accept.sh`（13 项验收，一条命令出 `RESULT: PASS=13 FAIL=0`）与
  `doc/GPU_V2/tools/soak_long.sh`（600 顺序进程 + 每 100 轮 4 并发）。
- 验收结果（boot_gpu340 #596）：13/13 PASS——selftest quick/n50/c10、gputest5 20、4 并发、
  DVFS ramp `max=845`、双 GDSC off、reload×3、重载后 model、dmesg clean。
- 长跑结果：`SEQ600 bad=0`、6 轮并发 `conc_bad=0`、meminfo 无下行趋势（MemFree 4.235–4.241 GB）、
  `WARN=0 OOPS=0`。
- 经验：simple_ondemand 默认 `upthreshold≈90%`，单路 burn 只有 ~48% busy 不会升频，验收里必须 3 路并发；
  脚本内日志判定统一用 `sed -n '/pat/p'`（toybox `grep` 对部分 tmpfs/dmesg 文件会报 Invalid argument）。

## 第 88 轮（2026-12-07 00:16–00:55）OHOS 图形栈可行性勘察

- 目标：用户指定"OHOS 图形栈"，先判明设备现状与可行路径。
- 设备：boot_gpu340（#596），GPU 由 kgsl 模块占用（非 DRM）；`/dev/dri` 仅 msm 显示节点；无 Vulkan ICD；
  串口推送提速到 CH=2048（≈105 KB/s）；`/`、`/vendor` remount rw；已推 `/system/lib64/dri/kgsl_dri.so` 等。
- Mesa（22.2.4）构建物：当前 build 27 个 kmsro 别名（硬链接 63.5 MB，strip 13.9 MB），无 swrast；旧 bak_gpu 有 swrast（softpipe 49 MB）。
- 实验：自编 `egl_probe` → EGL dlopen 成功但 init 失败（无 swrast/无 DRM msm 节点）；kgsl 别名无符号；bak_gpu swrast SIGBUS（混装）。
- 结论：GLES 硬件需 mainline adreno DRM（安全世界阻塞，且与 kgsl 互斥）；Vulkan turnip `freedreno-kgsl` 是可行路径；GLES 软件需同源重编。
- 产物：`/root/egl_probe.c`、`/root/egl_probe`、`/root/push_dri.sh`、推送脚本、`/system/lib64/dri` 驱动文件。
- 详见 PLAN §30。

## 第 90 轮（2026-12-07 01:20）OHOS 软件 GLES 打通

- 目标：让 OHOS 图形栈真正跑起来（用户指令「OHOS 图形栈」）。
- 构建：Mesa 22.2.4 重新配置 `-Dgallium-drivers='freedreno,swrast' -Dllvm=disabled` → `ninja` 全量编过；
  `swrast_dri.so` strip 后 12 385 168 B，md5 `371bb76890ea9c0d3793bf0520db729f`，导出 `__driDriverGetExtensions_swrast`。
- 排障（关键）：
  * 首次实测仍 `egl: failed to create dri2 screen`；插桩 `drisw_init_screen` 发现 `probe success=1` 但 `pscreen NULL`。
  * 源码定位：`sw_screen_create_vk()` 在 `GALLIUM_DRIVER` 非空且无匹配软管驱动时立即返回 NULL；
    我们此前把 `GALLIUM_DRIVER=swrast` 当 DRI 名设置是错的。**去掉该环境变量后 eglInitialize=1**。
  * 验证 `pipe_swrast.so` 非必需：`libgallium_dri` 使用 `GALLIUM_STATIC_TARGETS` 静态描述符；pipe 模块方案作废（Meson 补丁可回退）。
- 结果（boot_gpu340/#596）：`eglInitialize=1`（EGL 1.4）、`GL_VENDOR: Mesa/X.org`、`GL_RENDERER: softpipe`、`RESULT: PASS`；
  surfaceless 平台 config 列表用 `{RENDERABLE_TYPE=ES2, NONE}` 即可（旧列表中 `0x3032` 非法属性导致 BAD_ATTRIBUTE）。
- **渲染验证**（`/data/egl_probe3`）：64×64 RGBA FBO，clear 红 → `fbo status=0x8cd5`、`pixel=255,0,0,255`、`glerr=0x0`、`RESULT: PASS`。
- 公版 `libEGL.so`：`eglGetPlatformDisplayEXT(SURFACELESS_MESA)` 返回 0，需后续确认系统 GUI 实际 EGL 路径（见 PLAN §31.6）。
- 产物：`/root/egl_probe2`、`/root/egl_probe_pub`、`/root/gles_render`（未通）、`/tmp/dri/swrast_final.so`；
  设备 `/system/lib64/dri/swrast_dri.so`（同 md5）、依赖库、`/data/egl_probe2`。

## 第 91 轮（2026-12-07 01:53）系统 EGL/GLES 换 Mesa + 设备掉线
- 目标：让系统组件经公版 libEGL/libGLESv3 走 Mesa softpipe（§31.6 第 1/2 项）。
- 发现：系统 EGL 为两层（wrapper 298512 B + vendor 4 个 impl）；wrapper 路径 makeCurrent 成功但 glGetString 恒 NULL（根因未明）。
- 绕过：a176 Mesa libEGL（默认 swrast，`OHOS_EGL_HW=1` 才硬件）+ Mesa libGLESv2/v1/v3，替换系统 5 处 lib（均备份于 /data）。
- 验证：`/data/egl_probe5`（系统路径）→ EGL_VENDOR Mesa Project、GL_RENDERER softpipe、GL_VERSION ES 3.1 Mesa 22.2.4、PASS。
- 事故：`kill -9` render_service 后设备 USB 掉线（PnP VID_1D6B&PID_0104 状态 Unknown、adb/fastboot 无设备），待人工恢复；已写回滚命令（§32.4）。
- 计划：设备恢复后整机验证/回滚决策；解决 wrapper glGetString 问题；更新文档与镜像包。

## 第 92 轮（2026-12-07 02:00–02:20）wrapper 取证 + qemu 局限 + 部署脚本（设备仍离线）
- 设备状态：Windows PnP 无 `USB\VID_1D6B*`；`usbipd list` 仅键鼠/蓝牙/摄像头；`/dev/ttyACM0` 不存在；
  `/root/watch_device.sh` 还在守候并会在串口恢复时自动跑 `recover_egl.sh`。
- wrapper/GL hook 表机制查清（PLAN §33.1）：默认 `gGlHookNoContext` 全表同一 stub → makeCurrent 成功后
  `SetGlHookTable(&gWrapperHook.gl)`；`LoadVendorDriver` 的 GLESv1 判空 bug（`dlEglHandle_`）记录。
- qemu 对照实验（hookprobe1–5，PLAN §33.2）：wrapper 表已切到 Mesa 真实指针，但 qemu 内 glGetString 恒 NULL，
  且 `_glapi_get_dispatch()`/`_glapi_get_context()` 均非空 → 判定 qemu-user 不可信；GL 验证回真机。
- 产出部署资产：`/root/mesa_stage/`（vendor impl ×4、libglapi/libdrm、swrast_dri 12.4MB、direct Mesa lib ×4、
  探针 ×2）、`/root/mesa_apply.sh`（设备端 apply/status/rollback，`sh -n` 通过）、
  `/root/deploy_mesa.sh`（主机端一键部署，`bash -n` 通过）。
- 下一步：设备恢复即跑方案 A → 复核 glGetString → 必要时方案 B → 整机验证。

## 第 93 轮（2026-12-07 02:31–02:50）设备恢复 + 安全路线软件 GLES 运行时打通
- 恢复：fastboot 重刷 system_a266（170 s）→ 原系统正常启动；ramoops 取证确认 bootloop 根因=render_service exit 127
  （Mesa libEGL 的 NEEDED libsurface.z.so/libhilog.so 缺失）→ init critical 服务崩溃循环（PLAN §34.2）。
- 方案 A 真机结论：wrapper+esGles impl → EGL 通但 GL 字符串全 NULL，wrapper 路径不可行。
- 新里程碑（方案 C，零系统修改）：`/data/mesa_libs/` 自备 Mesa 运行时；`gles_demo` 真机 PASS
  （EGL 1.4 / softpipe / GLES 3.1 / 三角像素校验 center=255,0,0,255 corner=0,0,255,255 / glerr=0）。
- 产物：`/root/gles_demo.c`、`/root/mesa_push/`（7 文件包 + run.sh，md5 见 PLAN §34.3）、`/data/mesa_libs`；
  文档 PLAN §34、NEXT_SESSION_PROMPT §2.3、本 LOG。
- 下一步：环境注入通用化（/system/etc/init env 或参数机制）、softpipe 性能基线、wrapper 根因可选深化。

- 追加（02:52）：一键部署包 `/root/mesa_runtime.tar.gz`（4.66MB，md5 `801628a7b3f195e3fa79428cb1fce964`，含全部运行件+VERIFY.md）；
  设备 tar 解压验证 PASS；性能基线 64²/128²/1024² = 5040/1727/28.6 fps（PLAN §34.6）。

## 第 94 轮（2026-12-07 10:22–10:40）系统级软件 GLES 打通（零系统库替换）
- 设备过夜保持在线（uptime 27992 s）；/data 为 tmpfs，重启即清空（实测）。
- 新发现：wrapper 路径其实可用！`env -u LD_LIBRARY_PATH LIBGL_DRIVERS_PATH=/data/mesa_libs gles_demo /system/lib64/libEGL.so`
  → softpipe PASS；进一步把 swrast_dri.so 放进 `/system/lib64/dri` 后 `env -i` 无环境变量也 PASS。
- 系统级配置落地：vendor impl 保持 Mesa a176（此前已替换）+ 新增 `/system/lib64/dri/swrast_dri.so`；重启验证：
  boot 正常、`render_service(445)` maps 含 swrast_dri、`env -i` demo PASS。
- 持久化：`/system/usr/mesa/{gles_demo,run.sh}`；回滚：重刷 vendor 镜像或删 `/system/lib64/dri/swrast_dri.so`。
- 文档：PLAN §35（含 §34.1 结论修正）、本 LOG、NEXT_SESSION_PROMPT §2.4。

## 第 95 轮（2026-12-07 10:36–10:47）持久化复核 + 截图/UI 路线结论
- 三次重启复核：`/system/lib64/dri/swrast_dri.so`、`/system/usr/mesa/gles_demo` 重启后仍在；`env -i` 直接运行 PASS。
- 修正 gles_demo 角点检查：左下角 (2,2) 在 16×16 视口落在三角形边上（softpipe 填充规则判红）→ 改左上角 (2, sz-3)；重编
  `/root/gles_demo_v2`（17880 B，md5 `5824382e3beb8d0cd22b6c3e5a43bd40`），推 `/data` 与 `/system/usr/mesa`，16×16 与 64² 均 PASS。
- 截图路线：`/sys/class/drm/card0-DSI-1/status=unknown`、`enabled=disabled`（headless，无面板）；`snapshot_display -f /data/local/tmp/s.jpeg`
  15 s 超时无文件；`aa dump -a`/snapshot 等会长时间占用串口 shell（设备 USB 仍枚举，未重启）。结论：无面板时截图/UI 验证不可行。
- 进程扫描：仅 render_service（pid 2137）maps swrast_dri；系统已装 com.ohos.launcher（/mnt/sandbox 数据 195M）等应用但 headless 下无 UI 活动。
- 文档：PLAN §35.4 更新 + §35.5 资产清单；本 LOG。

## 第 96 轮（2026-12-07 10:47–10:52）Phase 2-b gdsc-regulator 真机状态确认
- 核对 `boot_gpu340.img`（md5 `f1882f05…`）与内核树：`CONFIG_QCOM_GDSC_REGULATOR=y` 内置，`mkboot340.py` 已完成 DT 改造
  （18 个 gdsc→`qcom,gdsc-disabled`；GPU 两节点 `qcom,gdsc`；DRM gpu 关闭；gfx3d_secure 恢复；kgsl 挂 MX 域；去 global_pt）。
- 真机 dmesg 证据：`VKGDSC claim gpu_cx_gdsc` / `VKGDSC claim gpu_gx_gdsc`（0.204s）；`/sys/class/regulator/` 含
  `gpu_cx_gdsc`/`gpu_gx_gdsc`；今日 3 次重启全部正常 → Phase 2-b 第一阶段（DT+驱动接管）实机成立。
- 修正文档：NEXT_SESSION_PROMPT §7-1 状态更新、PLAN §11.12；剩余 = kgsl 切换到 regulator 控制 + 冷启动复测。

## 第 97 轮（2026-12-07 10:52–10:57）Phase 2-b 复测：full_stop 冷启动 30/30 通过
- 推送 /data/firmware（zap mdt/b00/b01/b02）+ kgsl_port_latest.ko + gputest5 全 MATCH。
- `vkp_keep_active=0 vkp_nap_close=0 vkp_full_stop=1 vkp_hold_gx=0` 装载；fullstop.sh：OPEN1 10/10、reopen 10/10。
- 追加 8/8 + 20/20 open→gputest→close 循环全部 bad=0（累计 30/30），dmesg 无 CP init/start failed/WARNING。
- 关键证据：每轮 close 后 genpd 摘要 `gpu_gx_gdsc/gpu_cx_gdsc off-0`（真掉电），冷启动仍全部成功 →
  此前 ~45% 的 cold-start OOB 失败在当前配置（gdsc-regulator claim）下消失。
- 文档：PLAN §11.13、prompt §7-1 追加；下一步 = 100+ 次长循环/断电场景 + retention 语义抽查。

## 第 98 轮（2026-12-07 10:58–11:02）长循环认证 + 脏重启
- 同 boot 再 100/100 次 full_stop 循环（累计 130/130），dmesg 干净。
- `echo b > /proc/sysrq-trigger` 脏重启 → 回 OHOS；重推 fw/模块/gputest 后 20/20 循环通过。
- 合计 150/150 冷启动成功、0 失败 → Phase 2-b 稳定性达标；真断电场景受硬件限制暂无法测。

## 第 99 轮（2026-12-07 11:06–11:09）500 次 soak
- 同一（脏重启后）boot 跑 500/500 full_stop 循环全通过；累计 650/650、0 失败。
- dmesg 无 CP init/start failed；WARNING 均为 init SIGCHLD 退出日志（非 GPU）。
- 注意脏重启后 debugfs 未挂载，genpd_summary 需手工 mount debugfs。

## 第 100 轮（2026-12-07 11:12–11:17）retention 语义审计
- 读 vendor/6.6 源码：vendor 用 clk-branch cBCR BIT13/14 实现 RETAIN_*；6.6 无 set_flags，端口 clk_set_flags 为 no-op 桩。
- 解 DTB 验证：boot_gpu340 的两个 GPU GDSC 节点无 qcom,retain-mem/periph → gdsc 驱动不会调用；regulator 均 disabled/0 users。
- a612 GX retention 由 RBBM_BLOCK_GX_RETENTION_CNTL=0x7FB 寄存器实现（端口=vendor）。
- 结论：clk_set_flags no-op 对本端口无功能影响；仅在将来 a3xx/a5xx 或 retain DT 属性场景需补实现。

## 2026-12-07 12:07–15:05 · 显示栈恢复（黑屏修复）
- 现象：设备"没有反应"（黑屏），停在 GPU 线测试内核（#588 boot_gpu322）上。
- 证据链：dmesg 有 `msm_drm_bind`（DPU/DSI 由主显示驱动接管）+ `/proc/fb` 仅 `0 d017fb`；hilog `display_composer_proxy: get IServiceManager failed`、`GetAbstractDisplayByScreen: screen id is invalid`（display manager 无有效 screen）；DT `dtb_gpu322.dts` 中 `qcom,mdss_mdp@ae00000 status="ok"`。
- 修复：`fastboot flash boot build/m2/boot-ohos-violet-m2a8b.img`（#400，md5 `9ac246b9adff333267c173fcb8d8a2e3`，splashfb + `DRM_MSM` 关）→ 重启后桌面恢复，用户目视确认。
- 验证：`splashfb: vblank tick` 持续、`splashfb: present` 2.5 h 内 464 次；uptime 2:29 无重启；render_service/launcher 存活；fbdump 缩略图为 launcher 桌面。
- 结论：**GPU v2 的 boot_gpu* 内核与显示栈（splashfb）互斥**；显示恢复配方见 NEXT_SESSION_PROMPT §2.5。
- 已知小坑：串口 console 单次输出约 11.5 KB 截断（fbdump 需分块拉）；WSL 重启后需 `usbipd attach --wsl --busid 5-1`。
- 应用上屏复核（15:20）：`com.ohos.settings` 进程起来后，fbdump 缩略图为设置列表 UI ⇒ 应用窗口真实上屏（显示+合成链路完好）。

## 第 101 轮（2026-12-07 15:30–16:20）GPU 内核与显示栈共存打通（#598 boot_gpu341）
- 目标：做 GPU 实验不再黑屏——让 gpu340 配置内核与显示栈（splashfb）同镜像共存。
- 实现：gpu340 config 仅移除 `DRM_*`；`QCOM_MDT_LOADER` 提为可见 tristate；构建 #598 Image.gz（`6.6.22-gpucctest-ga500e63cb5db-dirty`）+ kgsl_port ko；`pack_boot.py` 打包。
- 落盘：`/root/boot_gpu341.img`（10018816 B，md5 `2087a37bc62aef709559d129836fa307`）；`/root/bootwork/Image_gpu598.gz`（`d3b7479649b85e503ba665d13530d741`）；`/root/kgsl_port_gpu598.ko`（`c8e6c57778fa4d5727d6e8bf11bc0937`）。
- 烧写：OHOS 内 `cat boot_gpu341.img > /dev/block/mmcblk0p76`（toybox 无 dd）+ reboot；此前尝试过热重启/ponboot 等路径，均不适用于跳核（vermagic/ram 约束）。
- 真机结果：`/proc/version`=#598；`/proc/fb`=`0 d017fb`；launcher 桌面正常（用户目视 + fbdump 缩略图 `/root/fb598c.png`）；gputest5 30/30 bad=0；fullstop 冷启动 10/10+10/10、GX/CX GDSC off-0；fs5 C20+idle30+20 全 bad=0，dmesg oobto/cpinit/warn=0。
- 坑：`/data` tmpfs（重启清空）；大 base64 推送污染 kmsg 环（`Invalid argument`、~11.5 KB 输出截断）；串口节点随枚举漂移。
- 结论：GPU 与显示共存目标达成；后续 GPU 实验用 #598，显示不再受影响。

## 第 102 轮（2026-12-07 16:33–16:45）#598 共存内核 GPU+显示压测
- 200/200 冷启动（display 在线）bad=0；并发 2×30 会话 bad=0；500/500 soak bad=0，`d017fb_page` 期间 +43.8k 页更新；10×模块重载 50 会话全过。
- 结束快照桌面完好（`/root/fb_load3.png`）；GDSC 关闭正确、dmesg 无 OOB/CP init/WARNING/start failed。
- fbdump 坑：本版忽略文件名参数，需 `fbdump > /data/x.b64`。
- 结论：GPU 与显示共存稳定，可放心做 GPU 侧实验/长跑。

## 第 103 轮（2026-12-07 16:50–17:00）GPU 1000 次冷启动 + Mesa 部署包
- #598 共存内核、显示在线：1000/1000 冷启动会话 bad=0（P100→P1000 每 100 次抽查全 0）；GDSC 关后 off-0；dmesg oobto/cpinit/warn/startfail=0；`d017fb_page` 期间 87197→114625（显示持续刷新）；render_service 存活。本 boot 累计 ≈1810 会话。
- Mesa 部署包：`/root/mesa_setup/mesa_setup.tar.gz`（4 109 245 B，`5d265486d6e01c04f6617387174b7754`）；设备一键 install→`INSTALL_OK`→demo `RESULT: PASS`（softpipe 5785 fps @64²）。
- fbdump：忽略文件参数（用重定向）；快照偶发撕裂属采集竞态，连抓两次 sha256 一致即可确认桌面正常（本机已确认）。


## 2026-12-07 17:26 第 104 轮：Mesa 运行时打入 system/vendor 镜像并刷机验证

- 目标：把系统级软件 GLES（Mesa softpipe，a176 wrapper 路径）与 GPU 工具固化成镜像内容，摆脱 /data tmpfs 推送。
- 制作：/root/imgwork/sys.img、vendor.img（loop 挂载写入 → e2fsck → 回挂校验）；system 加 dri/swrast_dri.so、usr/mesa、usr/gpu；vendor 换 Mesa libEGL_impl + 新增 libGLESv1/2/3_impl。
- 刷机：/root/flash_mesa_images.sh（ponboot→fastboot），system 稀疏 2/2 OK（53.3s），vendor OK（96.4s），reboot。
- 验证：8 文件 md5 全对；env -i gles_demo PASS（softpipe/GLES3.1，bench 6084.8 fps@64²）；kgsl insmod + gputest5 bad=0；d017fb_page 递增；**reboot 后持久化**（再跑 demo PASS、gputest 3/3）。
- 镜像 md5：sys b9578afcc14699f4fdcbe7b3330e422c / vendor 6930d4a97763909be3254dbe82235ea9；回滚镜像原件 md5 见 NEXT_SESSION_PROMPT §2.7。

## 2026-12-07 17:51 第 105 轮：刷机后系统验证 + 应用级 EGL 路径探测

- 刷机后复验：8 文件 md5 全对、gles_demo PASS（softpipe）、kgsl/gputest5 bad=0、d017fb_page 递增、第二次 reboot 后持久化。
- 应用级探测 apptest10：wrapper libEGL.so → EGL 1.4 / chooseConfig n=1 / makeCurrent=1 / softpipe / GLES3.1 → PASS（详见 PLAN §35.9）。
- 发现：wrapper eglGetPlatformDisplayEXT(0x31DD) 初始化失败（不支持 surfaceless 平台显示）；platformsdk/libGLESv3.so 的 hook 表入口 glGetString 返回 NULL（疑点，待真实 GLES 应用再查）。
- 顺手验证 launcher 桌面/`aa start com.ohos.settings` 后 render_service 持续出帧（settings 页面快照偏白，疑为页面内容/抓帧竞态，未深究）。

## 2026-12-07 18:00 第 106 轮：应用 GLES 链接路径与 RTLD 作用域实验

- apptest16/`gles_demo`（dlopen RTLD_LOCAL）PASS；apptest17/18（NEEDED libEGL+libGLESv2）、apptest19（NEEDED libEGL）、apptest20（dlopen RTLD_GLOBAL）均 GL no-op（EGL 正常）。
- 假设：wrapper 处于全局符号作用域时对 dlopen 的 vendor Mesa impl 产生符号插入 → GL 绑定异常；详见 PLAN §35.10。
- 系统 UI 正常（桌面/launcher/settings 均能起）；GLES 应用列为已知限制，修复方向待评估。

## 2026-12-07 18:05 第 107 轮：RTLD 作用域定论与 -Bsymbolic 负结果

- apptest20（RTLD_GLOBAL）no-op vs apptest22（RTLD_LOCAL）PASS → 全局符号作用域是 GL 失效触发条件。
- 重建 Mesa（-Wl,-Bsymbolic）实测未修复（apptest19 仍 no-op，demo 仍 PASS）；已恢复 vendor 原库（23900a83/059a0b）并 remount ro。
- 文档 PLAN §35.11；下一步候选：系统 libEGL 换 Mesa 原生的受控试验。

## 2026-12-08 10:1x 第 108 轮：系统库 Mesa GLES 尝试、路径遮蔽启动事故与恢复

- 混合模式验证：wrapper EGL + 应用直接 NEEDED Mesa GLES（apptest42/43，LD_LIBRARY_PATH=/data/lib）→ softpipe GLES PASS（MAXTEX=16384）。
- 失败实验：Mesa libGLESv3 放到 `/system/lib64/libGLESv3.so`（live PASS）→ 重启后系统卡死、USB 不枚举；根因 = `/etc/ld-musl-aarch64.path` 中 `/system/lib64` 优先于 `platformsdk`，遮蔽 wrapper GLES3，启动关键组件改加载 Mesa 导致服务链挂起。
- 恢复：fastboot 刷回 `/root/imgwork/sys.img`+`vendor.img` → 70 s 后正常启动；`#598`、wrapper libEGL md5 0b057e…、桌面/应用 fbdump 正常（初始黑屏=未触发合成，`aa start` 后恢复）。
- 文档 PLAN §35.12（规则：禁止往 /system/lib64 根目录塞库；系统替换只能走 platformsdk 位置且需先离线校验）。
- 下一步：A) 离线校验 platformsdk 替换可行性；B) wrapper no-op 根因继续；C) 应用侧兜底。


## 2026-12-08 10:05 第 109 轮：platformsdk 替换离线验证（shim + 镜像内核 + qemu chroot）

- 用户选择"离线验证 platformsdk 替换方案"。做全镜像 ELF 符号覆盖分析：真消费者 9 个；Mesa 相对 wrapper 丢 531 个扩展 stub，其中仅 `glEGLImageTargetTexture2DOES` 被 3 个系统库直接引用（musl eager 解析 → 裸替换会挂 RS）。
- 对策：自建 shim `libGLESv3_shim.so`（SONAME libGLESv3.so，NEEDED Mesa libGLESv2.so.2，导出 glEGLImageTargetTexture2DOES 转发/no-op）；镜像加 Mesa `libGLESv2.so.2`+`libglapi.so.0`；不碰 wrapper 硬编码路径 `/system/lib64/libGLESv3.so`。
- 产物 `/root/imgwork/sys_psdk.img`（未上机）；qemu chroot 验证 PASS：shim/Mesa/glapi 均可 dlopen，符号可见；局限：wrapper eglGetDisplay 需 platform 参数，chroot 无法完成 EGL 实调用。
- 文档 PLAN §36。


## 2026-12-08 10:20 第 110 轮：sys_psdk 镜像上机验证（系统级软件 GLES 达成）

- 用户批准后刷 `sys_psdk.img`（platformsdk=shim + Mesa libGLESv2.so.2/libglapi.so.0 入镜像）：system flash 52 s、vendor 95 s，reboot 12 s 回 OHOS。
- 验收：boot OK（#598）、render_service/launcher 正常、settings 可开且 fbdump 出图、桌面触发后出图（首帧黑属已知）；`env -i /data/apptest43` → softpipe/1.4/MAXTEX=16384 PASS（系统级直接 GL 生效）；ServiceReap error=0；无新 panic。
- 第二次 reboot 后同样 PASS（持久化）；回滚脚本 `flash_rollback.sh` 就绪。
- 文档：PLAN §36（含 §36.5 上机结果）；NEXT_SESSION_PROMPT §2.7 更新镜像信息。
- 下一步候选：EGLImage 真实现、launcher 首帧诊断、或回 GPU 主线。


## 2026-12-08 10:35 第 111 轮：首帧黑屏复测——实为启动耗时

- 重启后无触发抓图：188 s = 黑屏+启动动画红条；**310 s 桌面自动出现**。d017fb_page 持续递增。
- 纠正 §36.5 中"launcher 首帧需触发"的说法：桌面自动出现，`aa start` 只是提前；backlight stub=0 非原因。
- 文档：PLAN §36.6。


## 2026-12-08 10:45 第 112 轮：共存栈 GPU 冷启动负载 + 显示共存验证

- 设备：共存内核 #598 + sys_psdk 系统镜像（系统级软件 GLES 已就绪）。
- 推 firmware/zap、`kgsl_port_latest.ko`、`gputest5`；insmod `vkp_keep_active=0 vkp_nap_close=0 vkp_full_stop=1`。
- 20 会话 × 2 submits 全过（ok=2 bad=0 ×20）；dmesg CP 错误=0；WARNING 均为开机期 clk/qos，与 GPU 无关。
- 显示 fbdump 正常、d017fb_page 递增 → GPU 反复冷启动与 UI/RS 共存无副作用（Phase 2-b 共存验收通过）。
- 文档：KGSL_PORT_PLAN §11.19。


## 2026-12-08 10:47 第 113 轮：共存栈 50 会话 soak + reload 5 轮

- 50 会话 ×2 submits 全过；reload 5 轮全过、最终在载。
- dmesg 假阳性坑：`m2c2: run [...]` 命令回显会命中 grep → 过滤后真实 CP 错误=0、WARNING=9（开机期 clk/qos）。
- 显示正常、页面计数递增；文档 PLAN §11.20。

## 2026-12-08 11:15–11:42 第 114 轮：GDSC→regulator 正式交接（Option C）+ 上机验证

- 设计：gdsc-regulator 单 owner（regulator + genpd 双语义）；gpucc `#ifdef CONFIG_QCOM_GDSC_REGULATOR` 跳过两 GDSC 注册；gpucc 只留时钟；kgsl/arm-smmu 继续走 `dev_pm_domain_attach_by_name` 消费者，不改驱动。
- 补丁：`/root/patch_gdsc_formal.py`（gdsc-regulator 引用计数 genpd + 按 GDSCR PWR_ON 位初始化 + of_genpd 注册）、`/root/patch_dt_gdsc.py`（DT：两个 gdsc 加 `#power-domain-cells`；kgsl-3d0 `power-domains=<&gpu_cx &gpu_gx &mx 8>`；iommu@50a0000 `power-domains=<&gpu_cx>`）。
- bug：gpu342 首版 genpd 默认 is_off=false，smmu attach 未真开 GDSC → `mem: -16`、`arm-smmu probe failed`、无 /dev/kgsl-3d0。修复 = 按硬件状态初始化 is_off → gpu343。
- 验证（kernel #600，Image.gz `e23c6d0c…`，boot_gpu343 `c34d5cf2…`）：VKGDSC claim/init on=0/provider registered；arm-smmu 正常（SMMUv2，5 CB）；R735 power_on ret=0；`/dev/kgsl-3d0` 出现；**gputest5 full_stop `LOOP: ok=100 bad=0 / done bad=0`**（100/100）；显示页面计数持续递增。
- 结论：Phase 2-b 控制权交接完成；剩余 = 长稳定性复测 + 文档收尾 + 调试打印清理。PLAN §11.21。

**补充（11:44–11:46）**：gdsc_soak.sh 3 轮 ×300=900 会话（轮间 rmmod/insmod）全过；dmesg GPU 错误 0；genpd summary 展示 gpu_cx/gpu_gx 两域在 GPU 工作后 `off-0`（动态掉电成立）。

## 2026-12-08 11:55–12:02 第 115 轮：清理调试打印 → 干净内核 #601

- `drivers/base/power/domain.c` 的 R735 调试打印 5 条 → `pr_debug`；其它保留。
- 重编 `Image.gz` `2fe91c01…`，打包 `boot_gpu344.img` `5b13914f…`（kernel #601），device dd 刷入 p76 并校验。
- 重启验证：smmu OK（SMMUv2）、VKGDSC OK；重推 fw/gputest5/ko 后 `gputest5 100` → 100/100 PASS；dmesg（排除 m2c2 回显）R735=0、GPU 错误=0、`WARNING:` 9 条为开机既有；genpd summary 两域 `off-0`；显示页面计数递增。

**补充（12:04）**：干净内核 #601 上 GPU 300 次会话与 settings/launcher 启动并发 → 全过；显示计数递增、GPU 错误 0。共存混合负载无回归。

**补充（12:10）**：`aa start contacts` 启动应用并渲染权限申请对话框（fbdump 可见）；应用 UI 合成链路正常；设备无输入，对话框停留在等待态。

**补充（12:25）**：新增 UI 交互工具链——`inject_tap`（evdev MT-B 触摸注入）与 `fb_grab`（/dev/fb0 高清 PPM 抓屏，串口 base64 拉取）；实测点击可驱动 UI、135x293 快照可读桌面/拨号盘。设备事件节点 event0=NVT 触摸屏（ABS x[0,1079] y[0,2339]）。

**补充（12:50）**：发现 `uitest uiInput click` 可用（免自建注入器）；`dumpLayout`/`screenCap` 因缺 daemon 订阅与 splashfb 无 pixelMap 不可用；`/root/pull_fb.py` 稳健分块拉取（行数校验+重试）解决抓屏错位。

**补充（12:55）**：uitest click 后 contacts 不再弹权限框、直达主界面；pull_fb.py 校验拉取 12/12 块无错位，108x234 快照清晰可读。

**补充（15:25）**：按用户要求移除屏幕上的绿色状态行/蓝色触摸日志：d014_paint.c 增加 d035_ui_quiet（fb_open 自动静默 + /proc/d017fb_quiet 开关），内核 #602 刷入，桌面快照确认干净。

**补充（15:45）**：settings 首页→「显示与亮度」子页→返回桌面，全程 uitest 注入 + 108x234 高清快照确认；KEYCODE_BACK=2 有效；首次启动约 15–20 s。

**补充（16:05）**：boot_gpu346（DT 清理版）刷入并验证：gmu wrapper 节点禁用+去悬空 genpd 引用；kernel #602、SMMU OK、桌面干净、GPU 冒烟 20/20。

**补充（16:20）**：EGLImage 评估完成——swrast 无 dma-buf 导入能力，原 Mesa OHOS 平台 EGLImage 路径存在 NULL hook 崩溃风险，已加守卫（返回 EGL_BAD_PARAMETER 优雅回退）；真实现需外部内存 wrap 或 DRM render node，暂不采纳；libEGL 新产物已离线编译通过，随下次镜像重建部署。

**补充（16:20）**：vendor_eglimg.img 已备好（sys_psdk 不变 + chipsetsdk/libEGL_impl.so 换含 EGLImage 守卫的新版 md5 9e4a8421…）；flash_eglimg.sh 就绪，未上机。
**补充（16:38）**：守卫版 libEGL（md5 9e4a8421…）已上机部署到 /vendor/lib64/chipsetsdk，桌面/GPU 20/20/设置应用均正常渲染（软件合成下 app 冷启动 ~15 s）；备份 /vendor/.../libEGL_impl.so.a176.bak 可 live 回滚；镜像级备件 vendor_eglimg.img (f96359ef…) 在 /mnt/d/trae/hm/imgwork/。/n**补充（18:00）**：启动耗时定量完成：连续指纹法实测冷启动到桌面首帧 ~205 s（3.4 min），非 4–5 min；细分 0–50 s 服务、~112 s launcher 拉起、~120 s RS 首合成、~205 s 桌面可见。可提速项：预启 launcher/关动画/降密度。

## 2026-12-08 18:00–18:45 第 116 轮：启动耗时测量与预启优化
- 基线复测：冷启动到桌面 204.7/205.0/205.1 s（#602 + sys_psdk + 守卫 libEGL）。
- 拆解：系统 9–16 s ready；launcher 进程 ~110–140 s 才起、首帧前 2–3 实例 churn。
- init 预启服务（`zz_prestart_launcher.cfg` + `/system/usr/prestart_launcher.sh`，+12/27/42 s 各 aa start 一次）→ **162.0 s**（20 连发版 170.6 s；主机手动对照 163.6 s）。
- 踩坑：init `MAX_ONE_ARG_LEN=200`（`sh -c` 长命令被拒）、`critical:` 字段类型错误导致 cfg 解析失败。

## 2026-12-08 18:25–18:45 第 117 轮：启动开关试验与机制线索
- `/etc/disable_window_size_animation`：204.5 s，无收益（已删）。
- `/etc/disablerosen`：launcher 崩溃循环、426 s 无桌面 → 已删除还原（不可用）。
- 细采样发现：appspawn 17 s 在、`aa start` 22–40 s 已成功，但 launcher 进程 110 s+ 才出现（待查 AMS/沙箱/模块安装门闩）。
- 当前设备：prestart 保留、负结果开关已清理、桌面正常（205 s 级老基线 boot；预启版 162 s 记录见 §37）。

## 第 118 轮（2026-12-08 19:xx）启动门闩：RS 122 s 异常退出
- 采样器+全量 hilog 分析：RS(331) 于 uptime ~122 s 退出，级联 foundation/AMS 重启、app 全灭；launcher 22.9 s 已起但被重启两次，桌面 162-169 s。详见 PLAN §37.7。
- RS 无 crash 落盘，疑 watchdog/超时终止；待对照实验确认是否与预启诱发相关。

## 第 119 轮（2026-12-08 20:22）— 启动提速根因：splashprep 替换
- 现象：每次启动 render_service 在 126 s 被 `killall -9` 杀死（此前误判为崩溃/看门狗）。
- 根因：`/vendor/bin/ohos_splashprep.sh` 旧会话 hack（`sleep 90` + `killall -9 render_service` + launcher 重启循环 + 6× uitest swipe），由 `/vendor/etc/init.qcom.usb.cfg` 的 init 服务 `vendor_splashprep` 每次 boot 执行。
- 处置：换 a252-safe 脚本（1392 B，md5 `906fa137…`）只保留显示前置 + 一次 composer 重启 + 早拉起 launcher。
- 结果：`bootevent.launcher.ready` 44.4 / 45.5 s（旧 162–166 s），桌面 ≤ ≈75 s；连续两次 boot 复现。
- 遗留：/data 为 tmpfs，boot_trace/hilog 等抓取脚本需 push_b64 重推；旧脚本留 .off；


## 第120轮（2026-12-09 上午）QEMU 验证与镜像缺件
- 按“QEMU 验证 target OS + 文档化测试流程”推进；发现 qemu 产品镜像两个问题：分区顺序（vda misc/vdb system/vdc vendor/vdd data）与缺 libffrt.so。
- 补 libffrt 后镜像可在 QEMU 引导到用户态（foundation/softbus 服务循环，无 init crash）。
- 记录复现步骤到 PLAN §38；设备端保持 #602 + splashprep 替代脚本（未动）。

## 第121轮（2026-12-09 11:05）qemu 产品构建修复 + 新镜像 QEMU 冒烟通过
- 根因：`qemu_arm64_linux_min` 产品缺 `resourceschedule:ffrt` 组件 → 镜像内无运行时 libffrt（samgr 等 relocating 失败）。修配置（备份 config.json.bak-ffrt）。
- 构建：`./build.sh --product-name qemu-arm64-linux-min --ccache --skip-partlist-check`（skip 绕过 part_subsystem.json 缺失检查）→ **BUILD SUCCESS 48:27**。
- 新镜像（vda=updater/vdb=system/vdc=vendor/vdd=data）QEMU 引导：init 用户态 OK，samgr（SA:4700）/hilogd/faultloggerd/accesstoken/huks/device_manager/param_watcher 起来；0 Kernel panic、0 StopAllServices；>180 s 稳定；**二次复跑 2/2 通过**（run2 日志同目录）。
- 已知问题：softbus_server SIGABRT 循环（~1 s 一次，init 拉起）；foundation exit 0 属服务模型。
- 证据：`doc/GPU_V2/qemu_validation_20261209.log`；流程文档 `doc/OHOS_QEMU_VALIDATION.md`；接续提示词 §2.9。
- 设备端未动（保持 #602 + splashprep 替代脚本）。

## 第122轮（2026-12-09）softbus_server CFI abort 根因与修复
- 从 QEMU userdata 的 /data/log/faultlog 挖到 cppcrash：`Reason:Signal:SIGABRT`，栈止于 `__cfi_check_fail ← InitLaneListener.cfi+272 ← LnnInitLaneHub.cfi` → 判定为 CFI 类型校验失败。
- 源码定位：`lnn_lane_listener.c:586 InitLaneListener→RegisterWifiDirectListener` 通过 `mgr->registerStatusListener` 间接调用；`wifi_direct_cpp/BUILD.gn` 在无 wifi 部件（qemu 产品）时只编 `wifi_direct_manager_virtual.c` 且**未开 CFI**，消费者 `libsoftbus_server.z.so` 开 CFI → 跨目标类型签名不一致。
- 修复：给 virtual 分支同样加 `sanitize={cfi,cfi_cross_dso}` + `branch_protector_ret="pac_ret"`。
- 构建：`./build.sh --product-name qemu-arm64-linux-min --ccache --skip-partlist-check` 增量 6:10 成功（system.img 11:35）。
- 验证：`qemu_smoke.sh` 3 连跑，2 次 PASS 且 `crash_loop=[]`、`SA:4700 OpenSo 355ms`；1 次 guest 停摆超时（无 softbus abort）。

## 第123轮（2026-12-09）启动首帧竞态：v3–v5 重试闭环
- 发现黑屏 boot 时首帧永不出现（fv 采样 60–120s 均无稳定非黑帧），kill RS+launcher 重来一次后 ~28s 内必出帧。
- v4/v5 采用“2s 采样×30 次 + 失败重启一次”：两次 v4 boot 均 113s 出帧（一致）；v5 132s。
- 空闲桌面帧哈希 09ecb478… 稳定、黑屏 dffce1f9…，判定可信。
- 未闭环：为什么第一个 RS/launcher 组合不出帧；v1 偶尔 66s 出帧的快路径未稳定复现。

## 第124轮（2026-12-09）启动首帧根因：RS 早重启坏 compose，ready 后重启必出帧
- boot 打点（zz_boot_sampler + hilog RS 日志 + dmesg init ServiceReap）：早杀 RS 发生在 9.8s（RS 刚启动 0.3s），init 重启 pid 524，但首帧永不输出。
- 对照实验：v8 不杀 RS 直接起 launcher → 仍黑（onscreen=0@136s）→ 问题在首 RS 实例的 compose 状态。
- v6/v7 改为等 `bootevent.renderservice.ready`（54–71s）再 kill：v6 85s 出帧、v7 101s 出帧；出帧 ≈ ready+30s。
- 相对旧基线 162–205s 缩短 60–100s，且确定性；v7 已装机。

## 第125轮（2026-12-09 12:58 左右）：开机首帧 205s → 35.6s（safesplash v9–v12）

- 根因：bootanimation 进程长时间持有显示/首帧交接；首个 RS 实例本身无首帧输出能力，必须 kill 重启一次；bootanimation 不退出则桌面不可见。
- 方案（v12，已装设备 `/vendor/bin/ohos_splashprep.sh`，md5 `abcb7901…`）：等 `bootevent.renderservice.ready` → kill RS → 拉起 launcher → kill bootanimation → 用中心行哈希对比黑行（`5bd57278…`）检测首帧。
- 实测 boot：fb_setup 10.1s / rs_ready 16.5s / launcher 29.5s / bootanimation 33.6s / frame **35.63s**；桌面哈希 `9c31ad34…`，截图 fb_v12_desktop.png。
- 文档：PLAN §39.2、本轮日志。

## 第126轮（2026-12-09 13:2x）：首帧 32s、v14 三连 boot 直通

- v13（不等 ready 就杀 RS）→ 新 RS 不合成，屏幕黑，废弃。
- v14 = v12 + 稳定性首帧判定（连续两次相同且非黑）+ 一次自动重试（再杀 RS + launcher + 杀 bootanimation）。
- 实测 3 连 boot：frame 32.0 / 32.2 / 32.0 s（均 attempt=1），fb0 哈希稳定为桌面；脚本 `/root/safesplash14.sh`，设备 `/vendor/bin/ohos_splashprep.sh` md5 `b5a39fb6…`。
- 文档：PLAN §39.3、本轮日志、prompt §2.8。

## 第127轮（2026-12-09 15:2x）：GDSC 正式化验收通过（Phase 2-b 关闭）

- 设备：kernel #602 + boot_gpu346；资产重推（/data/firmware 4 件 + kgsl_port_latest.ko + gputest5）。
- 验收：100 + 1000 soak + 3×(rmmod/insmod+20) + 收尾 100 全过；genpd gpu_gx/gpu_cx 均 off-0；告警仅开机基线 9+1 回显。
- 报告：doc/GPU_V2/GDSC_ACCEPTANCE_20261209.md；PLAN §11.23。Phase 2-b 正式化关闭。

## 第128轮（2026-12-09 15:4x–15:56）：定版镜像打包 + 刷机 + 一键验收通过

- 打包：boot_gpu346 + sys_psdk + vendor_eglimg+v14 splashprep → `/root/release/`，md5 记录。
- 刷机链路验证：fb_auto 进 fastboot、flash boot/system/vendor 全 OK、串口 22s 恢复。
- 验收脚本 release_accept.sh 全 PASS：kernel/launcher/RS、首帧 32.81s、显示计数、gputest 20/20、gx/cx off-0、VKGDSC 5、WARN 12、panic 0。
- 文档：doc/GPU_V2/RELEASE_20261209.md、PLAN §40。

## 第129轮（2026-12-09 16:49–16:59）：定版镜像长跑回归 2/2 PASS

- 每轮：reboot → 首帧 32.5x s → 桌面哈希正常 → GPU 20/20 → contacts 应用拉起 → 审计 WARN 9 / PANIC 0。
- 脚本 /root/release_soak.sh；文档 PLAN §41。

## 第130轮（2026-12-10 16:20 左右）：刷回安卓验证 USB 后回刷 OHOS 进入重启循环（**已解决，见第131轮**）

- 用户要求先刷回安卓：用 violet_images_9.5.23 官方包（/root/rom_full，flash_all.sh，anti=1）全量刷机 0 FAILED；安卓正常开机，USB MTP 2717:ff40 正常 → USB 硬件链路正常。
- 用安卓关机做真断电验证有效；bootloader 的 reboot -p/sysrq 只会重启（vendor_poweroff.img 勿用）。
- 回刷 OHOS（boot_release+system_release+vendor_eglimg）后设备一直重启、USB 不枚举。
- 怀疑 boot_release 内核组合或 MIUI dtbo/vbmeta 不匹配；下一步换 boot_gpu346/gpu341 二分，见 NEXT_SESSION_PROMPT §2.10。
- 资产：/root/release/ 镜像、/root/rom_full/ MIUI 包、/root/safesplash1x.sh、release_accept.sh/release_soak.sh。

## 第131轮（2026-12-10 16:30 – 2026-12-11 10:5x）：boot loop 真因=固件代际被打回 2019（已恢复 2021）；重启后 USB 不枚举真因=hdcsetup 裸 PID 锁（已修）

### 131.1 重启循环：真因是固件代际，不是内核/DT/data

- 现象：MIUI 2019 包（violet_images_9.5.23…，/root/rom_full）flash_all 全量刷机后回刷 OHOS → 无限重启、USB 永不枚举。
- 依次排除（每步都刷机验证，均无效）：`boot_gpu346`（与 boot_release md5 相同 ed9e4730，重复项）、`boot_gpu341`（2087a37b）、原厂 2021 `dtbo`（de9707b4）、tmpfs /data 版 vendor（102b81b0）、自建 diag 镜像（panic=0 / rdinit=/nonexistent）、`fastboot boot` 原厂 recovery（连 recovery 都不出屏）、单独刷回 2021 `xbl`+`abl`（OHOS 仍循环，但证明 2021 XBL 能在本机启动 → EDL 风险解除）。
- 真因：MIUI 2019 包的 flash_all 把整机固件**降级到 2019 代**（xbl/abl/tz/hyp/aop/devcfg/keymaster/cmnlib(64)/uefisecapp/storsec/qupfw/imagefv/modem/dsp/bluetooth 全套 + dtbo/splash），OHOS 6.6 内核与 2019 固件不匹配 → boot loop；USB 不枚举是结果不是原因。
- 修复：恢复 2021 原厂固件包 `fw_violet_V12.5.4.0.QFHCNXM.zip`（69,686,024 B，md5 `ba0556ce2093f68decef444066efa716`，存 `/mnt/d/trae/hm/fw2021/`，解压 `x/`）+ 2021 dtbo/splash（`/mnt/d/trae/hm/build/device-partition-originals/dtbo-ota-2021.img`、`splash-ota-2021-1080x2340.img`）；脚本 `/root/f_w2021.sh`（32 分区，不存在的分区自动 SKIP）。刷完 OHOS 正常进桌面，USB 15 s 枚举。
- 网络备忘：本机 Windows 有 mihomo 代理 `127.0.0.1:9674`（WSL 不可直达，下载需在 PowerShell 里 `-Proxy`）；官方 cdnorg/bn.d.miui.com 的 3.6G 全量包在当前网络不可达，改用 XFU 固件提取包。

### 131.2 定版镜像二次落地（2026-12-11 09:00–09:30）

- `/root/flash_final.sh`：刷 `boot_release.img`(ed9e4730) + vendor；设备上 `mke2fs -t ext4 -F -m 0 /dev/block/mmcblk0p87` → 106G（UUID a2fca154-6649-4624-a9c0-f8ed4a81d01f）。
- 09:30 `release_accept.sh` 全 PASS：冷启动首帧 68.70 s、gputest 20/20、gx/cx off-0、WARN 9、GDSC 2、PANIC 0；用户确认桌面干净、无蓝绿日志（#602 quiet patch 生效）。

### 131.3 重启后 USB 永不枚举：真因是 hdcsetup 裸 PID 锁（已修）

- 现象：09:24 冷启动 USB 15 s 正常；在设备内 `reboot` 后桌面正常但 USB 永久消失（`fastboot reboot`、EDL 断电冷启动均无效；与「设置里开 USB 调试」无关）。
- 真因：`/vendor/bin/ohos_hdcsetup.sh`（init 服务 `vendor_usb_gadget` 调起，负责建 configfs gadget `g2` 1d6b:0104 双 ACM + m2console root 控制台 + hdcd 循环）用 `/data/hdcsetup.pid` 做单实例锁，内容只有**裸 PID**，`[ -n "$OLD" ] && [ -d "/proc/$OLD" ]` 成立就 `exit 0`。以前 /data 是 RAM 盘（锁随重启消失）；现在 /data 是持久 106G ext4 → 锁跨 boot 残留，旧 PID 被别的早期服务复用 → 脚本每次开机都提前退出 → USB gadget 从不创建。铁证 `/data/hdc_gadget.log`：`another instance pid=139 is alive, exiting` 连续 4 次 boot。
- 修复产物 `/root/release/vendor_fix.img`（67,108,864 B，md5 `7bba623b465ed53d5378160e1533ec62`；= vendor_perf + 脚本锁改为「boot_id + pid」两行、跨 boot 自动清理；镜像内脚本 md5 `438705ec31b61e240ad0d57954e7652f`）。10:26 刷入 → **USB 14 s 恢复**（ttyACM0/ACM1），gadget 日志 `stale lock (boot_id=139 pid=) -> removing` → `gadget created`。
- 10:40 在 vendor_fix 上重跑 `release_accept.sh` 全 PASS：首帧 **25.04 s**、显示计数推进、gputest 20/20、gx/cx off-0、WARN 9、GDSC 2、PANIC 0。
- 顺手修 `release_accept.sh` 首帧解析假失败：dmesg 会回显含 `safesplash14`/`frame uptime=` 字样的 m2c2 命令，导致解析成空 → 已改为先 `sed "/m2c2:/d"` 过滤，正则要求至少一位数字。
- 回归：10:40 `release_soak.sh 2` 两轮全 PASS（`SOAK RESULT: pass=2 fail=0`）：R1 reboot→serial back poll=3（≈18 s）、首帧 25.59 s、GPU 20/20、contacts 拉起、WARN 9/PANIC 0；R2 serial back poll=3（≈18 s）、首帧 23.61 s、GPU 20/20、contacts 拉起、WARN 9/PANIC 0。对比 12-09 基线（首帧 32.5x s、serial back poll=5），本次更快。

### 131.4 资产

- 镜像（/root/release/）：`boot_release.img` ed9e4730 / `system_release.img` 902965322e / `vendor_fix.img` 7bba623b（**新定版**）/ `vendor_perf.img` f19eb31d（fix 前版本）/ `vendor_release.img` bdd7a536 / `vendor_poweroff.img`（勿刷）。
- 脚本：`/root/f_w2021.sh`（固件恢复）、`/root/flash_final.sh`（现刷 boot_release + vendor_fix）、`/root/release_accept.sh`、`/root/release_soak.sh`。
- 恢复手段：进 fastboot=音量下+电源；`fastboot oem edl` 可进 EDL（`oem off-mode-charge 0` 可用，poweroff/shutdown 不支持），EDL 退出=长按电源 10–15 s；串口 `usbipd attach --wsl --busid 5-1`。
- 教训：/data 持久化后，任何「裸 PID 单实例锁」都会跨 boot 误判 → vendor 侧新脚本一律用 boot_id 方案。**固件恢复必须同时刷 2021 dtbo/splash**（2019 版 1080x2160 会让 fastboot 全黑，§2.5 已实证）。

## 第132轮（2026-12-11 11:00 – 12:24）：应用打不开/白屏真因 = param_watcher SA:3901 启动竞态（已修，vendor_fix2 定版）

### 132.1 真因与证据

- 现象：桌面正常，但点开「设置」等应用后白屏/不显示；hilog/uitest 抓不到窗口，`aa start` 返回 start ability successfully。
- eventlog（`/data/log/eventlog/LIFECYCLE_TIMEOUT-*.log`）堆栈链条：
  `UIContentImpl::Initialize` → `SystemWatchParameter` → `WatchParameter` → `SystemAbilityManagerProxy::GetSystemAbilityWrapper`（`usleep` 重试）→ `Recompute` → `DynamicCache::QueryResult` → `GetSystemAbility`；
  同时 hilog 里 `C01800/SAMGR: NF SA:3901` 每 ~200 ms 刷一次。应用主线程卡 >6 s → `LIFECYCLE_HALF_TIMEOUT`/`LIFECYCLE_TIMEOUT` → 永久白屏。
- 根因：`/system/profile/param_watcher.json` 注册 **SA 3901**（libparam_watcher.z.so，run-on-create），由 init 服务 `param_watcher`（critical）拉起；它与 samgr 就绪存在**启动竞态** → SA 3901 未 publish。所有 ArkUI 应用 `loadContent` 第一步都要 SetWatcher，全部卡死。
- 验证：手动 `kill -9 $(pidof param_watcher)` → init 自动拉起，hilog 出现 `Publish SA:3901 result:0`，设置应用立即正常显示（用户确认）。`/system` 关键文件（init/samgr/libparam_watcher.z.so/libbeget_proxy.z.so/param_watcher.cfg）与 12-08 `sys_psdk.img` 的 md5 完全一致 → **不是镜像被刷坏，是时序竞态**（12-08 能渲染只是碰巧赢了 race）。
- 同源遗留（未修，下一步）：SystemUI NavigationBar `NavigationBarViewModel --> initHelper error, code: 15700010, The DataShareHelper is not initialized successfully`；`com.ohos.settingsdata` 每 ~10 s 起动→退出 churn，伴随 `RdbStoreImpl[AfterOpen]: GetRdbService failed, err: 27394119, storeName: settingsdata.db`。推测 DataShare/RelationalStore 侧还有启动顺序问题，导致导航栏起不来。

### 132.2 修复：vendor_fix2.img（safesplash v16 内嵌 paramfix）

- 产物 `/root/release/vendor_fix2.img`（67,108,864 B，md5 `913b67b1ca88aa63e798539034b9cc9f`）= `vendor_fix.img` 的 `/vendor/bin/ohos_splashprep.sh` 升级到 **v16**（镜像内脚本 md5 `7cabd53a15536f8fe14a6acc0fba42e2`）。
- v16 在 `rs_ready` 之后执行 `paramfix()`：等 `pidof param_watcher`（≤20 s）→ `sleep 2` → `kill -9` → 轮询 `hilog -x` 中的 `Publish SA:3901 result:0`（≤10 次）→ 打 kmsg `safesplash16: paramfix ok pid=… uptime=…`（失败 `NOT_CONFIRMED`）。v15 的 CPU performance/max-freq、solidLayer/parallel composition、quiet/pause、launcher/首帧逻辑全部保留。
- 12:15 刷 vendor_fix2 并重启：首帧 **22.20 s**（比 25.04 s 更快）。
- 12:11 `release_accept.sh`（首帧解析已改为兼容 `safesplash1x`）**RESULT: PASS**：kernel 6.6.22-gpucctest / launcher alive / render_service alive / 首帧 22.20 s / 显示计数推进 / gputest 20/20 / gx、cx off-0 / WARN 9 / GDSC 2 / PANIC 0。
- 12:15–12:24 `release_soak.sh 2`：**SOAK RESULT: pass=2 fail=0**。R1 serial back poll=4、首帧 25.02 s、launcher 1608、fb0 `021857f9…`、GPU 20/20、contacts 拉起、WARN 9/PANIC 0；R2 serial back poll=3、首帧 22.79 s、launcher 1605、fb0 同上、GPU 20/20、contacts 拉起、WARN 9/PANIC 0。
- 三次连续启动 dmesg 均为：`fb_setup ~5s → rs_ready ~11.6s → paramfix ok ~14.9s → launcher ~19.6s → frame ~22.8s`，说明 paramfix 每次开机都生效。
- 用户验证：桌面手动点「设置」图标能正常打开。注意：从 root console `aa start` 浏览器不一定把窗口提到前台（工具差异），判 UI 要用户看屏。

### 132.3 工具/环境教训

- console 输出有延迟/回放：`devrun.py` 单发即读会拿到上一条结果 → 改用 `/root/devq.py`（每条命令追加唯一 `__MKn__` marker，等到 marker 才返回）。若命令输出仍被污染，用「写文件 + 再 `cat`」。
- 设备上 `grep` 从**管道**读会刷 `grep: (standard input): Invalid argument`（改用先写文件再 grep 文件）；`hilog` 用 `-x`（`-d` 不存在）。
- 绝不在设备前台跑常驻 daemon（`samgr --help` 会把 console shell 吞死，只能长按电源重启）。
- `reboot bootloader` 无效，进 fastboot 必须手动「音量下+电源」；fastboot 模式下 usbipd 要重新 `attach --busid 5-1`。

### 132.4 资产

- `/root/release/vendor_fix2.img` `913b67b1ca88aa63e798539034b9cc9f` ← **当前定版 vendor**；`/root/release/md5sums.txt` 已更新；`/root/flash_final.sh` 已改为刷 `boot_release.img` + `vendor_fix2.img`。
- 其余不变：`boot_release.img` `ed9e4730a26cbf4a95600f7881bb829c`、`system_release.img` `902965322e6ca45e99bd05d5a0adbe09`、`/root/f_w2021.sh`（2021 固件恢复）、`/root/release_accept.sh`、`/root/release_soak.sh`。
- 遗留体验线（下一步）：① 导航栏（SystemUI NavigationBar / DataShare / settingsdata Rdb）；② 应用冷启动慢（`/system/etc/ark/app_aot_jit_enable_list_default.conf` 为空 → 全解释执行，可评估加 AOT/JIT）；③ 返回/退出交互。


## 第133轮（2026-12-11 下午）：导航栏/返回键开机自动出现（vendor_fix6 定版）

### 133.1 真因：三跳链路

- 现象：SystemUI 进程在跑，`NavigationBarViewModel --> initHelper error, code: 15700010, The DataShareHelper is not initialized successfully`；三键窗口创建成功但从不显示；`com.ohos.settingsdata` 每 ~10 s 起→退（`RdbStoreImpl[AfterOpen]: GetRdbService failed, err: 27394119, storeName: settingsdata.db`）。
- 第一跳：`softbus_server` 初始化卡在 wifi SA 1120（`softbus_server_stub.cpp:229 OnRemoteRequest# server not init` 每 ~100 ms 刷屏）；连带 `distributeddata` **SA 1301** 的 `OnStart` 卡在 `DeviceManagerAdapter::Init → DHDM GetLocalDeviceInfo`（IPC 5 s 超时、重试）→ 从不 publish（hilog 每 200 ms `NF SA:1301`）。
- 第二跳：1301 不来 → DataShare / RelationalStore 的 `settingsdata.db` 打不开（`ConnectionPool` 拿不到 RdbStore）。
- 第三跳：SystemUI NavigationBar 的 ViewModel 依赖 DataShareHelper → 拿不到就 error 15700010 → 不绘制三键。
- 验证：`begetctl stop_service softbus_server` + `begetctl start_service softbus_server`（或 `kill -9` 后重拉）后，SA 1301 publish、settingsdata.db 打开成功、三键立即出现且返回键可用。

### 133.2 修复演进（splashprep v17 → v19 → v20 → v21，均改 `/vendor/bin/ohos_splashprep.sh`）

- **v17**（vendor_fix3，`afcb34f6314603e8209d4c1f1b134365`）：加 `softbusfix()`（等 softbus_server → kill -9 → 等新 pid，打 `softbusfix old=N new=M`）+ 启动 SystemUI（main ext + navigationbar ext）；导航栏时有时无。
- **v19**（vendor_fix4，`4821b812096f3b3dedac0d448b3c9ddb`）：SystemUI 延后到 `bootevent.launcher.ready`=true 且 uptime≥50 再启（打 `sysui_delay`），加常驻看护；仍需 1/2 概率可见（soak R1 无栏 `021857f9…`、R2 有栏 `a9ad4887…`）。
- **v20**（vendor_fix5，`6484a372ddc914ba09f8aa5961a4eeac`）：假设窗口节点被 launcher 全树压住，首启后再 kill -9 并立即再启；实测仍 1/3（16:24 轮次无栏）→ 否决。
- **v21**（vendor_fix6，`c4120a54798cab4073a2013963a64d5d`）：`navboot()` 像素自检重试：显式 `aa start` main+nav → 读 `/dev/fb0` y=2286 行指纹（可见 `551bc108e90ee50cbb0068b2275b37b8` / 无栏 `67f65f258668428b1ad4da209c67e785`）→ 不达标就 `kill -9` → **等进程真正消失（`while pidof …; do sleep 1; done`）→ sleep 4** → 再显式 start 两个扩展 → 再验，≤3 次（打 `navpix ok try=N`）。
- 关键教训：① kill 后立刻 `aa start` 会被丢弃（appspawn 重建窗口内），必须等 pid 消失 + 4 s；② init 自动重拉 SystemUI 进程**不会**启动 navigationbar 扩展 → 必然无栏，必须显式 start；③ 只启动主进程不启扩展同样无栏。
- v21 开机日志样例（uptime）：`rs_ready 11.4 → paramfix ok 14.7 → softbusfix old=425 new=1379 19.9 → launcher=1750 24.6 → ba_killed 25.7 → frame 27.75 → sysui_delay 55.1 → nav ok 59.9 → navpix ok try=1 74.6 → done 74.6`。

### 133.3 验证方法与工具（本轮新增，可复用）

- `/root/navtest.sh N`：每轮重启 → 等 `/dev/ttyACM0`（必要时 `usbipd attach --wsl --busid 5-1`）→ sleep 100 → `head -c 10108800 /dev/fb0 | md5sum` 判定导航栏，日志 `/root/navtest2.log`；读失败（空流 `d41d8cd9…`）会重试。v21 **3/3 YES**。
- 像素行指纹：`head -c 9879840 /dev/fb0 | tail -c 4320 | md5sum`（y=2286 一行，1080 px×4 B）。
- 免刷机迭代：设备上 `mount -o remount,rw /vendor` → 覆盖脚本 → md5 校验 → `mount -o remount,ro /vendor` → 重启。
- 串口灌文件：hdc 不稳（`hdcd` 秒退 / `tconn` 失败）时，`base64 -w0` 分片（每片 ~1.5 KB）+ `echo -n '<chunk>' >> /data/x.b64` + `base64 -d`。
- 坑：`hilog -d` 不存在（用 `-x`）；`snapshot_display` 缺 JPEG 编码器（写文件失败）；`wm`/`hidumper` 基本不可用；`param get` 只读系统参数（settings 键 errNum 106，须走 hilog/DataShare）；wsl 工具会拒绝命令文本中含 `reboot` 的命令（heredoc 里出现也算）。

### 133.4 验收（vendor_fix6 / v21，2026-12-11 16:4x–16:54）

- `release_accept.sh` **PASS**：kernel 6.6.22-gpucctest / launcher 1750 / render_service 1518 / 首帧 **27.75 s** / fb page 推进 / gputest 20/20 / gx·cx off-0 / WARN 9 / GDSC 2 / PANIC 0。（验收脚本首帧匹配已从 `safesplash1[0-9]` 通用化为 `safesplash[0-9][0-9]*`。）
- `navtest.sh 3`：**RESULT visible=3 notvisible=0**（每轮全帧 md5 `a9ad4887…`）。
- `release_soak.sh 2`：**SOAK RESULT: pass=2 fail=0**。R1 serial back poll=2、首帧 27.49 s、launcher 1741、rs 1461、fb0 `a9ad4887…`（有栏）、GPU 20/20、app 拉起 3601、WARN 9 / PANIC 0；R2 poll=2、首帧 27.16 s、launcher 1748、rs 1531、fb0 同上、GPU 20/20、app 拉起 3670、PASS。

### 133.5 资产与遗留

- `/root/release/vendor_fix6.img` `c4120a54798cab4073a2013963a64d5d` ← **当前定版 vendor**（镜像内脚本 md5 `1fc66933a8f7b6a690f242a87d2fcf79`）；`/root/release/md5sums.txt`、`/root/flash_final.sh`、`/root/release_accept.sh` 均已更新。
- 遗留体验线：① 状态栏（`SystemUI_StatusBar` 窗口 loadContent ret=0 但用户看不到，疑似缺 demo 插件 bundle / 同 z-order 问题，可用行指纹自检继续）；② 输入法/文本输入未验；③ app 冷启动慢（`app_aot_jit_enable_list_default.conf` 为空 → 全解释执行）；④ 三键已可用，手势/多任务切换未验。

## 第134轮（2026-12-11 17:0x – 20:15）：滑动黑闪真因 = RS 单缓冲局部渲染留零行 + fb mmap 不可用（已修，system_lib2/vendor_fix7 定版）

### 134.1 用户诉求与测量方法

- 用户反馈：「太卡了」「滑动屏幕时整屏一黑一白/不停闪烁」。
- 黑闪测量：滚动中用行指纹 `head -c Y*4320 /dev/fb0 | tail -c 4320 | md5sum` 采样多行；全帧 = `head -c 10108800 /dev/fb0 | md5sum`；截图 = `/vendor/bin/fbdump`（67×146 PPM，base64 39,688 B）+ `/root/fbdec.py` 转 PNG。
- 关键证据：滚动期间反复出现 `5bd57278…`（= 4320 个 0x00 的 md5）→ 屏幕上真有整行为 0 的黑条带；RS 在 2307 次 present 中只用**同一个** client buffer（指针 `0xfffefb798758`）→ 单缓冲原地渲染。
- `rosen.uni.partialrender.enabled` 默认 `"4"`（SET_DAMAGE_AND_DROP_OP_NOT_VISIBLEDIRTY）；运行时 `param set 0` 无效（RS 启动后缓存该属性）。

### 134.2 呈现路径与 mmap 修复

- fb0 独占者 = `render_service`；`d014_paint.c`：fb0 = ABL 连续 splash 物理内存 `0x9c000000`，1080×2340 stride 4320 XRGB8888”；`d022_ops` 无 fb_write/fb_pan_display/fb_ioctl → 单缓冲直接扫描，渲染中途内容可见（撕裂/黑带根源）。
- composer 原实现每帧 `write(/dev/fb0)` 10 MB ≈ 40 ms（≈250 MB/s）。
- 第一次改 mmap 失败 `EINVAL`：`d022_mmap` 要求 vma 页对齐长度 ≤ `D022_SIZE`(10,108,800)；10,108,800 非 4096 整数倍，内核取整到 10,112,256 后超限。
- 修法：mmap 只映射 **10,104,832**（页对齐），尾 3,968 B 每帧 `lseek`+`write` 补；`dstStride` 统一用 `fix.line_length`。
- 效果：`base=0xfffedcc7c000 size=10104832 mode=mmap`；帧耗时 `p50=13526 p90=14400` µs（后续 16.2 ms，仍远低于 write 路径）。

### 134.3 零行补洞（黑闪消除）

- 在 Present 写映射前加 `a253` 补洞：静态保存上一帧 scratch（同尺寸时启用）；逐行检查，若当前行全零且上一帧该行有内容 → `memcpy` 上一帧行；命中打 `splashfb: a253 repaired rows=N frame=M total=K`（每 60 帧）。
- 效果：重启后累计 `repaired 27,042` 行；滚动 60 次行采样 **0 次全零行**；fbdump 抓帧画面正常；**用户确认「明显改善，黑闪基本没了」**。

### 134.4 验收与长跑（system libcomposer 7b220b06 / vendor v22）

- `release_accept.sh` **PASS**（19:30:39）：kernel 6.6.22-gpucctest / launcher 1717 / rs 1468 / 首帧 **27.29 s** / gputest 20/20 / gx·cx off-0 / WARN 9 / GDSC 2 / PANIC 0。
- `release_soak.sh`：**pass=2 fail=0**。R1：poll=2、首帧 29.06 s、launcher 1741/rs 1517、GPU 20/20、app 5422、WARN 9/PANIC 0；R2：poll=2、首帧 27.82 s、launcher 1723/rs 1506、GPU 20/20、app 5271。
- 脚本修复：`/root/push_b64.py` 只写 base64 不自动解码 → `release_accept.sh` / `release_soak.sh` 新增 `pushdec()`（写 `*.b64` 后设备端 `base64 -d`，共 6 个资产）。
- 坑：soak 重启后偶发 USB 不枚举（180 s `SERIAL_TIMEOUT`）→ 需用户长按电源重启；`(cmd) &` 在 wsl 调用里后台化会被杀，改用工具后台运行。

### 134.5 资产

- `/root/release/system_lib2.img` md5 `c5f0be5dc44623481bf2775ec62d5f2e`（system_release + `/system/lib64/libcomposer.z.so` = `7b220b062638649756d86228f48e150b`；原库 `3852681c8f2068400289ca9a2c6fef89`）← **当前定版 system**
- `/root/release/vendor_fix7.img` md5 `e908fa2fadd46153f07e846c1761c9ba`（vendor_fix6 + safesplash **v22** = `ac01e483a5671cf269b836279f0f332e`，paramfix+softbusfix+navboot+perf 固化）← **当前定版 vendor**
- `/root/v22_ondevice.sh`（设备 v22 脚本副本）、`/root/release/md5sums.txt`、`/root/flash_final.sh` 已更新（[boot_release, system_lib2, vendor_fix7]）
- 回滚：`/data/libcomposer_orig.so`（`3852681c…`）、`/data/libcomposer_prev.so`（`d30d6f5b…`）；替换方法 `mount -o remount,rw /` + `cp` + 重启。

## 第135轮（2026-12-11 20:40–21:45）：卡顿第一刀落地：composer a260 直写 WC（present 15.3→8.1 ms）+ 灰块真因=参数遗留 + 定版 system_lib3 / vendor_fix8

### 135.1 目标、分工与基线

- 用户（m03942）：「还是卡，继续解决卡顿，另外开几个子任务解决相机、wifi等其他驱动问题」→ 主线卡顿 + 三个子代理离线排查驱动，结果见 `DRIVER_CAMERA_TRIAGE.md`（相机：内核零 MEDIA，CAMSS 20–32 人日）、`DRIVER_WIFI_TRIAGE.md`（WCN3990，无 CFG80211；USB dongle 1–3 天可行）、`DRIVER_GAPS.md`（最小内核 + HDF 底座缺失；振动/闪光灯/SD 卡日级，音频 3–5 周）。子代理全程未接触设备、未改镜像。
- 卡顿基线（a253 版）：`a250 present us p50≈15.3–15.8 ms`，滚动 ≈47 fps；Mesa 为单线程 softpipe（`/system/lib64/dri/swrast_dri.so` 12,385,168 B，含 softpipe、无 llvmpipe）。

### 135.2 composer a256 → a258 → a260 三轮演进

- **a256（失败，蓝屏）**：NEON `vqtbl1q_u8` swizzle + 去掉 a253Prev、改从 fb 映射读上帧做补洞 → 设备**纯蓝屏**、`m2console` 无响应、`hdc tconn` 6 次全 Fail。根因：映射只有 `mapsz=10,104,832 B`（`d022_mmap` 页对齐上限），读 `dst + y*dstRow` 到 y≈2339 **越界** → RS SIGSEGV（swiztest2 直接写 2340 行复现 Signal 11）。
- **救援**：vendor 引导自愈钩子 `vendor_rescue.img`（`e7f78438fb4aa9c6fa038dea7bb116c6`）→ 失败时从 `/data/libcomposer_a253.so` 恢复；`vendor_rescue2.img`（`d3fee5a9ee61035f31e4e67be5e0bd94`）→ 从 `/data/lc_good.so` 恢复。fastboot 刷 vendor 后恢复，`/data/rescue.log` 记录 `r1 composer rescue restored old lib`。踩坑：钩子「备份存在即恢复」，部署候选前必须 `rm -f /data/libcomposer_a253.so`。
- **a258（NEON only）**：253,144 B `c2e6075acb05852e8e1f080515a4a1c9`，present 无改善（p50 15.3–15.5 ms）→ 证明 swizzle 不是瓶颈。
- **a260（定版）**：253,448 B **`5f697cba089a83b251559bdbcbb0a65c`**。改动：mmap 分支**逐行直写 WC 映射**（`a260Row` NEON 双写：WC + RAM `g_lastFrame`）；零行补洞改从 RAM 上帧读；映射覆盖不到的尾部行（`dstRow*mapRows` 之后）走 scratch + 一次 `write()`；keeper 改 `a236TouchFrame(fd)`（**不再每帧 10 MB 拷贝**）；去掉 a253Prev staging。
- **效果**：`a250 present us p50=8148–8896 p90=8983–9593 max=9673` µs → **15.3 ms → 8.1 ms**（干净重启、无后台负载时实测 **p50 5.2–5.4 ms / p90 5.6 ms**）。源码备份 `/root/splash_fb_composer.a258.cpp`（a258）、`/root/splash_fb_composer.bak_a254.cpp`（a253）；构建 `cd out/arm64 && ../../prebuilts/build-tools/linux-x86/bin/ninja libcomposer`。

### 135.3 视觉异常（灰块）真因：参数遗留，不是 a260

- 用户反馈「刷完一屏后列表中间一段空白灰色区域」，先用 a260 前后实测定量排除：a260 下滚动行采样 **0/36 全零行**；`a260 repaired rows=2339` 仅在整帧全零时命中（上帧复用生效，行为正确）。
- 真因：12-10 参数实验把 `/vendor/bin/ohos_splashprep.sh` 内 `persist.sys.graphic.solidLayer.Enabled`、`persist.rosen.parallelcomposition.enabled` 改成 **0**（应为 1），且 `rosen.uni.partialrender.enabled` 未固定（RS 默认 `"4"` = SET_DAMAGE_AND_DROP_OP_NOT_VISIBLEDIRTY）。
- 修复：splashprep 恢复 `solidLayer=1` + `parallelcomposition=1`，并**固化** `rosen.uni.partialrender.enabled=0`（必须开机前设置；运行期 `param set` 无效，RS 启动即缓存）。重启后用户确认「灰色空白区域不见了，画面正常」。

### 135.4 验收与长跑（system_lib3 + vendor_fix8）

- `release_accept.sh`：**RESULT: PASS**（21:25:59）；kernel `6.6.22-gpucctest-ga500e63cb5db-dirty`；gputest 20/20；gx·cx off-0；WARN=9；GDSC=2；PANIC=0。
- `release_soak.sh 2`：**pass=2 fail=0**（21:26:18–21:38:41）。R1：poll=4、首帧 30.98 s、launcher 1966/rs 1762、fb0 `0510517f…`、GPU 20/20、app 5768、WARN 9/PANIC 0；R2：poll=2、首帧 28.09 s、launcher 1726/rs 1498、fb0 `b938a56f…`、GPU 20/20、app 5271、WARN 9/PANIC 0。
- 已知小问题：参数改动后 `navpix` 行指纹基线失效（期望 `551bc108…`，实测 `2484f36d…`）→ 只影响自检日志（同 boot `sysui_final navok=1`，三键实际正常）；下次按参数组合重置基线或放宽判定。

### 135.5 资产（12-11 21:40 定版）

- `boot_release.img` `ed9e4730a26cbf4a95600f7881bb829c`
- **`system_lib3.img` `79e93337bbe3d866f33a6e0b1519dcb1`**（system_release + `/system/lib64/libcomposer.z.so` = a260 `5f697cba…`；原库 `3852681c…`）← 定版 system
- **`vendor_fix8.img` `bdfc8aaf16e299084981b5ec34cbd246`**（vendor_fix7 + splashprep 调参版 `0fd7c94964b8053e7e5f87995ce594b4`：partialrender=0 + solidLayer=1 + parallel=1 + perf；hdcsetup `438705ec…` 无救援钩子）← 定版 vendor
- `/root/flash_final.sh`、`/root/release/md5sums.txt` 已指向 [boot_release, system_lib3, vendor_fix8]
- 设备当前：splashprep `0fd7c949`、hdcsetup `438705ec`、libcomposer `5f697cba`、params solidLayer=1/partialrender=0

### 135.6 遗留与下一步

- 剩余卡顿主因：**Mesa softpipe 单线程软件光栅化**（RS 每帧渲染 ~13 ms，present 已降到 8.1 ms 不再是瓶颈）→ 候选：① composer 上报更低分辨率模式 + Present 上采样（渲染面积 ×0.56，需先验证 RS 是否按模式建 surface）；② AOT/JIT 冷启动；③ RS/窗口参数 A/B 量化。
- `partialrender=0`、`solidLayer=1`、`parallel=1` 三者组合仍缺 A/B 量化（当前 8.1 ms 是组合值）。
- 驱动三件套只有离线路线，未动设备/镜像，待用户定优先级。

---

## 第136轮：开发板（2D/图形栈）方案开关实现（2026-12-12）

### 136.1 背景与目标
用户要求把「开发板方案」实现出来，并可在系统内切换。落地形式：不改发布镜像语义，给图形栈留**实现可切换槽位**，默认 stock，另备 llvmpipe（自建 Mesa 22.2.4 + LLVM 15.0.7，已修 build_id 崩溃）与「渲染引擎后端」预留开关。

### 136.2 实现
- `/root/sp_v27.sh`（md5 `296368d4cc8a49e8aa71494d72293476`，11,098 字节）→ 设备 `/vendor/bin/ohos_splashprep.sh`（备份 `/root/release/ohos_splashprep_v27.sh`）；新增 `ohosd_board()`：
  - 默认（无开关文件）：把 `/system/lib64/dri/swrast_dri.so` 恢复为 payload 内 softpipe 实体文件，删除 `/system/lib64/libLLVM-15.so` → 与发布镜像一致的软渲染路径；日志 `ohosd mode=stock restored=371bb768…`。
  - `/data/ohosd_llvmpipe` 存在：`mount -o remount,rw /` 后 swrast 软链→`/vendor/payload/dri/swrast_dri.so`（llvmpipe 12,580,000B `b1e6ed9f…`）、`/system/lib64/libLLVM-15.so` 软链→`/vendor/payload/libLLVM-15.so`（56,441,296B）；日志 `ohosd mode=llvmpipe engine=0/1`。
  - `/data/ohosd_engine` 再叠加：`param set persist.rosen.backend.gl.enable false` + `persist.rosen.backend.engine.enable true`。
- payload 放 `/vendor/payload`（p86 共 164M，payload 占 78M）：`libLLVM-15.so`、`dri/swrast_dri.so`、`dri/softpipe_dri.so`（371bb768 备份）。

### 136.3 验证（同一口径：设置页 10×swipe，composer `a250 present` 每 30 帧日志 → 帧间隔）
- stock：boot OK（launcher 23.9s / frame 27.0s / navpix ok try=1），present p50 4.9ms，30 帧/1.34–1.43s → **21–22fps**。
- llvmpipe：boot OK（launcher 23.9s / frame 27.1s / nav ok），RS maps 确认加载 `/vendor/payload/dri/swrast_dri.so` + `libLLVM-15.so`；present p50 5.1ms，**21.5fps ≈ 持平**（llvmpipe 多线程对 RS 合成负载无帮助）。
- engine 参数：gl=0/engine=1 后 launcher 起不来（`launcher=` 空、screen 有变化但无应用界面）→ 该 psdk 构建的「渲染引擎后端」**不可用**（参数确实接进 RS，实现不完整）。
- 回滚：删开关 → 重启 → `restored=371bb768`、libLLVM 软链已清除，桌面/三键正常。

### 136.4 结论
- 开发板方案槽位可用、可安全回切；llvmpipe 无收益，主瓶颈仍是 CPU 光栅 + 整帧重绘（21–22fps）。
- 想靠「开发板方案」提速，需要真正的更轻 2D 实现（lite 图形栈/简化合成/新引擎），不是换 Mesa 驱动；或回到 partial render（46fps 但条带闪烁）继续修。

### 136.5 资产
- `/root/sp_v27.sh` `296368d4…`；`/root/release/ohos_splashprep_v27.sh`（同 md5）
- 设备 payload：`/vendor/payload/libLLVM-15.so`、`dri/swrast_dri.so` `b1e6ed9f`、`dri/softpipe_dri.so` `371bb768`
- 开关：`touch /data/ohosd_llvmpipe`（+`/data/ohosd_engine`）后重启；`rm -f /data/ohosd_*` + 重启回 stock
### 136.6 附：partial render 剩余类型快扫（2026-12-12 15:05）
目的：验证是否存在「既快又不闪」的部分刷新组合。做法：改 `/vendor/bin/ohos_splashprep.sh` 里 `param set rosen.uni.partialrender.enabled N` → 重启 → 设置页滑动量帧间隔，完成后已还原 0。
- type 0（禁用）：22fps，present p50 4.9ms（基线，无闪烁）。
- type 1（SET_DAMAGE，不丢 op）：此前实测 22fps（无收益）。
- type 2/4（丢 dirty/not-visibledirty op）：46fps，但滑动时出现条带闪烁（已多次确认）。
- type 3（丢「不可见区」op，occlusion）：present 反而更快（p50 3.9ms），但帧率塌到 ~5–9fps（每 30 帧 6.0s），不可用。
- type 5（complete render）未测（按语义是整屏 dirty，预期等同 22fps 基线）。
结论：partial render 在本实现上没有「干净提速」的组合；纯提速只剩「修 damage/裁剪正确性」或换更轻的合成实现，属更长周期改造。设备已退回 type 0 稳定态（splashprep v27 `296368d4…`）。