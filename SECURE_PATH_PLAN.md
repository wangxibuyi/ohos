# GPU v2 · “梭哈 secure 通道”方案（2026-12-05 00:10）

用户决定（2026-12-05 00:00，回答“3”）：走第 3 条路——把厂商 `qcom,kgsl-hyp` PIL / secure 通道硬接进 Linux 6.6，博一次把 Adreno 612 的 CP 启动。

## 0. 前提（已被 37 组实验锁定的结论）

- HLOS 侧寄存器/时序/地址/微码/顺序全部无效；CP 在 `CP_SQE_CNTL=1` 时立刻 `ILLEGAL_INSTR`，与基址处镜像无关（R33–R37）。
- 厂商内核用同一份微码、同样寄存器序列却能跑 ⇒ 差异必然在**安全世界可见、HLOS 不可见**的状态里。

## 1. 可行性盘点（已完成的静态分析）

Linux 6.6 主线 **完全没有** secure 通道相关能力：

| 能力 | 主线 6.6 | 厂商 4.14 kgsl |
|---|---|---|
| secure context bank（SID2，`gfx3d_secure`） | ❌ `arm-smmu-qcom.c` 无 secure CB 代码 | ✅ `kgsl_iommu.c:807/1084`：`KGSL_MMU_SECURE_PT`、`iommu->ctx[KGSL_IOMMU_CONTEXT_SECURE]` |
| secure 页表内存（TZ 锁定） | ❌ `msm_iommu.c`/`msm_gem.h` 无 `MSM_BO_SECURE` 概念 | ✅ `kgsl_iommu.c` 的 `kgsl_iommu_map_global_secure_pt_entry()`、`secure_global_size` |
| 内存 XPU 锁定 | ❌ 无 `scm_lock_chunk` | ✅ `scm_lock_chunk`（3 处）+ `secure_buffer.h`（`mem_protect`/hyp_assign） |
| 内存安全分配 | ⚠️ `qcom_scm_assign_mem()` 存在，但 kgsl 风格 secure 页分配没有 | ✅ `kgsl_sharedmem.c` secure 路径 |
| CP 安全模式切换 | ✅ 主线有 `CP_SET_SECURE_MODE` IB（但依赖 CP 已能跑） | ✅ `adreno_set_unsecured_mode()` |
| zap/hyp PIL（PAS13） | ✅ 我方已跑通（`R894 ret=0`） | ✅ `subsystem_get("soc:qcom,kgsl-hyp")` |

规模参考：厂商 `kgsl_iommu.c` 2845 行、`kgsl_mmu.c` 787 行、`kgsl_sharedmem.c` 1461 行；其中 secure 相关估计 500–900 行，另需补 SCM 命令（`scm_lock_chunk` 等）与 arm-smmu secure CB 支持（约 200–400 行）。

**结论：这不是“接线”级改动，而是一个跨子系统移植**（arm-smmu + drm/msm + qcom_scm + TZ 交互），预估 2–5 个工作日、风险中高（TZ 误用可致 SoC 挂死，设备可重启恢复；只动 boot 分区，随时可回刷）。

## 2. 分阶段执行计划

### Stage 1（先取证，1 天，依赖源码下载）
用**厂商内核**（已在下载，`/root/oss_full/violet-p-oss.tar.gz`）构建插桩版本，回答三个问题：
1. 厂商 MMU 在 `hyp_secure_alloc` 下是否真的创建了 secure PT？`kgsl_iommu` 的 `KGSL_MMU_SECURE_PT` 是否 attach？
2. 微码/ring 是否被 `scm_lock_chunk` 之后才给 CP 用（打印 SCM 调用与返回值）？
3. 厂商 CP 在 `CP_SQE_CNTL=1` 后、`CP_ME_INIT` 前后的 `CP_STATUS_1/CP_INTERRUPT_STATUS/RBBM_INT_0_STATUS` 真实值（我们只有“我们的值”）。
→ 若答案显示 safe 通道确实参与 CP 启动，进 Stage 2；否则回 Stage 0 重新定位。

### Stage 2（最小可行移植，2–4 天）
按依赖顺序：
1. `arm-smmu-qcom`：注册 secure CB（SID2、`SHCFG`），页表内存从 TZ 锁定内存分配；
2. `drm/msm`：给 `a6xx` 的 ring/微码增加 secure 映射（GPU 只读），在 `hw_init` 里先走 secure CB 再切普通 CB；
3. `qcom_scm`：补 `scm_lock_chunk` 等价能力（若 TZ 命令 ID 可从厂商 `qcom_scm-64.c` 反查）；
4. 开关：全部用 `msm.*` 参数门控，失败回退到现状。

### Stage 3（验证）
- T1：`gpustest open` + `gem_submit` 不再 ENXIO、`cpint` 无 0x80；
- T2：fence 完成；
- T3：显示合成走 GPU（`msm_dpu` 用 GPU 而非 CPU blit）。

## 3. 止损条件（提前写死，避免无限投入）
- Stage 1 无法证明 safe 通道参与 ⇒ 停，转 CPU/应用层；
- Stage 2 两个工作日仍无“CP 至少消费一个 packet”的进展 ⇒ 停，保存文档；
- 任何一步导致设备无法回刷（bootloader 正常即可恢复）⇒ 停并恢复 gpu226。

## 4. 当前状态
- 设备：gpu226 干净基线（OHOS、显示正常、CPU 全功能），可随时刷机；
- 代码：6.6 树处于 dirty（v2 全部实验参数化改动，`msm.*` 门控，默认全部关闭）；
- 下载：`violet-p-oss` 约 51 MB / >1 GB（~36 KB/s，ETA 早 8 点）；
- 已建定时任务 `schedule-08a083b2-...`（07:45）检查下载/构建。

## 1b. Stage 2 精确代码清单（00:15 补，逐条核实过）

厂商 secure 通道**实际调用**（`drivers/iommu/arm-smmu.c` + `drivers/gpu/msm/kgsl_iommu.c`）：

| 需要的 API / 机制 | 厂商实现位置 | 6.6 主线现状 |
|---|---|---|
| `DOMAIN_ATTR_SECURE_VMID`（iommu 域属性） | `arm-smmu.c:3432/3618`、`include/linux/iommu.h:160` | **整个 `DOMAIN_ATTR_*` API 在 6.6 已被移除** |
| `scm_restore_sec_cfg(smmu->sec_id, cb, &ret)`（把 CB 编程交给 TZ） | `arm-smmu.c:523` | 无（需要 SCM 命令 ID 与 secure SMMU 服务） |
| `scm_io_read/scm_io_write`（安全 IO 寄存器访问，SMMU_SYNC/S2CR） | `arm-smmu.c:1178-1182, 3979` | 无 |
| `hyp_assign_phys()`（把 secure 页表页移交安全 VMID） | `arm-smmu.c:2678/2705` | 无（CAF 私有 EL2 hvc ABI） |
| `_init_secure_pt()`：建 secure 域 → `DOMAIN_ATTR_SECURE_VMID=VMID_CP_PIXEL` | `kgsl_iommu.c:1331-1360` | 无 |
| secure PT 全局映射（微码/ring 同时映射进 secure CB） | `kgsl_iommu_map_global_secure_pt_entry()` | 无（`msm_iommu` 只有单域） |
| secure 页表页分配（`kgsl_alloc_secure_page`） | `kgsl_iommu.c:545,1820` | 无 |

**结论（更新）**：Stage 2 不是“补 500–900 行 kgsl 逻辑”，而是要先在 6.6 里重建一整套 4.14-era 的 QCOM IOMMU 安全接口（域属性 API + SCM secure-SMMU 服务 + hyp_assign ABI），再让 `drm/msm` 建第二个安全域。**实际工作量从“2–5 天”上调到“1–3 周量级”，且成功与否取决于 TZ 是否接受来自 6.6 的这套调用（可用性未知）**。

**可用性捷径**：厂商 DT 的 `kgsl-iommu@50a0000` 带 `qcom,hyp_secure_alloc`（我们已确认），说明这台机器上 secure 通道**是启用的**；但 6.6 侧只能通过厂商 `arm-smmu.c` 的同一套 SCM/hyp 调用复现，命令 ID 需从厂商 `scm.h`/`qcom_scm-64.c` 反查（q-oss 树里可查）。

### Stage 1 判据（直接影响是否值得做 Stage 2）
1. 厂商 kgsl 的 `kgsl_mmu_is_secured()` 是否为真（DT 已带 hyp_secure_alloc ⇒ 预期为真）；
2. 微码/ring 是否同时进 secure PT（打印 `kgsl_iommu_map_global_secure_pt_entry` 调用与 `secure_global_size`）；
3. `scm_restore_sec_cfg`/`hyp_assign_phys` 的返回值是否全部成功；
4. CP 硬件寄存器在 secure 域建立前后的状态差异。
→ 只有 1/2/3 全部为真且 4 显示“secure 域建立后 CP 才可能起步”，Stage 2 才有意义；否则按止损条款停止。

## 1c. 并行廉价分支：bootloader handoff（00:20 新增，优先级高于 Stage 2）

在动 Stage 2（1–3 周工程量）之前，先花 1 小时验证「CP 是否本来就被 bootloader 起步、我们把它复位了」：

- 证据基础：厂商 `gmu_core_cx_regulator_left_on()` 读缓存 handoff 标志；XBL/ABL 用 GPU 画开机 logo ⇒ CP 在开机早期必然是活的。
- 判据：在内核**第一个接触 GPU 的点**读 `CP_SQE_CNTL/CP_RB_BASE/CP_INTERRUPT_STATUS/RBBM_STATUS` 并比对 gdsc 电源状态。
- 若成立：方案立刻转向「接管已有 CP」（不写基址/不复位/只发环包），工程量从周级降到小时级。
- 若不成立：才进入 Stage 1（插桩厂商内核）→ Stage 2。


## 更新（2026-12-05 22:00，R49/R50 实测后）

### 新增决定性证据
1. **R49**：无 IOMMU 模式 + `msm.cp_sqe_phys=0xfc09e000`（指向厂商固件所在物理区）→ 仍 `cpint=0x80`、`rptr=0`。
   ⇒ “CP 必须从 bootloader 预置区取码”被排除（或该区对 GPU master 同样被 XPU 拒绝）。
2. **R50**：在 CP 启动前写 `RBBM_SECVID_TRUST_CNTL(0xf400)=0`（主线在 zap 不可用时的兜底路径）→ **GPU AHB 总线立即挂死**，
   系统其余存活、无 pre/post 打印。⇒ 该寄存器在 A612 上受安全世界保护，HLOS 无法自行把 GPU 切出 secure 态。
3. 主线 zap 通道本身是成功的（`R790 zap: dt_node=1 zap_init_ret=0`），但主线的顺序是
   **CP 初始化 → zap → CP 执行 `CP_SET_SECURE_MODE`**，而我们的 CP 在第一步就失败 ⇒ 死锁。

### 结论：纯内核侧（HLOS）无法完成
- secure 态解除需要 “zap 已运行 + CP 自己执行 `CP_SET_SECURE_MODE`”，而 CP 又必须先启动；
  CP 启动被安全世界门控（无新 SMMU 故障、错误码与微码内容无关、SECVID_TRUST_CNTL 写入即挂总线）。
- 厂商能跑通，说明其 **bootloader（XBL/ABL）在开机阶段已完成 GPU 固件装载与安全状态配置**，
  这部分 HLOS 无法复刻（需要 TZ/XPU 侧配合，属于设备签名固件范畴）。

### 关于 Stage 2 的最终判断
- 原先设想的“移植 kgsl secure 通道（DOMAIN_ATTR_SECURE_VMID / scm_restore_sec_cfg / hyp_assign_phys / CB2 secure PT）”
  在**解锁 secure 态**这个关键步骤上无效：我们新增的只是“建立安全映射”，而阻塞发生在更底层（安全世界不允许 HLOS 启动 CP）。
- 若要继续，唯一有价值的方向是**取证**而非移植：让厂商内核跑起来，从其 kgsl 侧确认
  “厂商 CP 是否其实由 bootloader 启动、HLOS 只是接管 ring” —— 但这只能解释现象，不能产生可用的 6.6 驱动。

### 建议
- 方案 A（推荐）：GPU 以“受安全世界门控、HLOS 无法独立 bring-up”结案，把 43 组单变量实验与证据链整理成报告；
  把已完成的 CPU（cpuidle/thermal/cpufreq/L3）与显示成果定版。
- 方案 B（重）：继续 Stage 1 取证（stock 厂商内核 + init 脚本把 kgsl snapshot/dmesg 落到 persist 分区，再从 OHOS 读回），
  预计 3–5 小时且只能得到解释性证据。
- 方案 C（不建议）：尝试从 bootloader 侧改动——涉 XBL/ABL 签名固件，风险极高（变砖），不可行。
