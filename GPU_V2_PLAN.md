# GPU 重新开始方案（v2，2026-12-04）

> 目标：violet（SM6150 / Adreno 612）+ OHOS 5.0.3 + Linux 6.6.22 上让 GPU **真正可用**：
> **T1** `gpustest open` 成功（无 ILLEGAL_INSTR / HW_ERROR）；
> **T2** `gem_submit` 成功且 fence 完成（CP 真正消费 ring）；
> **T3** 显示合成走 GPU（DPU 合成不报错）。
>
> 原则：**不预设任何旧结论**；每个实验只改一个变量、有硬判据、写日志；先诊断再改代码。

---

## 0. 重置声明

- 之前所有 GPU 结论（含"CP 由 RGMU/TZ 启动、HLOS 无法启动"）一律降级为**未验证假设**，不作为本方案输入。
- 以下只算"基础设施"，不算成果，可直接复用：
  - 串口 root shell：`/dev/ttyACM0`，`/root/devrun.py`（`PORT=... WAIT=...`）
  - 免按键进 fastboot：`/root/fb_auto.sh <img>`（ponboot.ko + PON 0x88F）
  - 构建模板：`/root/build_164.sh`（DTB `/tmp/t155.dtb`，cmdline `/root/bootwork/cmdline_gpu51.txt`）
  - 设备侧工具：`/system/bin/gpustest`（md5 `2fc4817926faeaf708fb9cc4e06e6c77`）
  - 当前良好镜像：`/root/boot_gpu155.img`（md5 `12ba6ea96737ed1179107b9acb972511`，OHOS 全功能）

---

## 1. 硬判据

| 级别 | 判据 | 采集方式 |
|---|---|---|
| T1 | `gpustest open` 返回 0，dmesg 无 `CP illegal instruction` / `CP_HW_FAULT` | 串口 |
| T2 | `gpustest`（gem_submit）返回 0，ring `rptr` 追上 `wptr`，fence 完成 | 串口 + 内核打印 |
| T3 | `/dev/dri/card0` + DPU 合成正常，画面来自 GPU 而非 splashfb | 串口 + 目视 |

---

## 2. 阶段 A：先建"CP 启动检查表"（约 1 小时，一轮刷机内完成）

在 6.6 内核里加**只读断言探针**（只读、不改行为），逐项打印「预期 / 实测」，统一前缀 `G2xx`：

| # | 检查项 | 期望 | 探针位置 |
|---|---|---|---|
| A1 | CX 电源域（cxpd）状态 | on / 参考值 | `a6xx_pm_resume` 后 |
| A2 | GX 电源域 + GX 时钟 | on；0x1F8D0=0x100 或等效 | RGMU CSR 0x1F8D0 |
| A3 | GPU core 时钟频率 | 非 0（OPP 表内值） | `clk_get_rate()` |
| A4 | RBBM 复位完成 | 0x200/0x201 符合 | `gpu_read(0x200/0x201)` |
| A5 | CP 域时钟 | CP 寄存器读回稳定（两次一致） | 0x825 读两次 |
| A6 | SQE 微码可读 | CPU 侧从 BO 映射读前 16B 非 0 且首 dword 有效 | `a6xx_ucode_load` 后 |
| A7 | GPU aspace 映射 | SQE/ring BO 的 IOVA 已映射、sgt 有效 | `sgt`/`iova` 打印 |
| A8 | CP 基址回读 | 0x800/0x830/0x802 等于写入值 | 写完立即回读 |
| A9 | CP_SQE_CNTL 回读 | 1（写 1 后读回） | 0x808 |
| A10 | CP_INTERRUPT_STATUS | 0 | 0x823（vendor 定义，需核对地址） |
| A11 | CP_STATUS_1 | 0 | 0x825 |
| A12 | CP_HW_FAULT | 0 | 0x821 |

**产出**：一张"哪一步坏"的表。之后所有改动都必须让表里某项从 ✗ 变 ✓。

---

## 3. 阶段 B：关键验证实验（按信息量排序，每个单变量）

### B1 CP 取码通路（最高优先）
- 问题：CP 报 ILLEGAL_INSTR，究竟是"取不到微码（总线/MMU）"还是"取到了但内容非法（版本/安全模式）"？
- 实验：
  1. **B1.1 微码内容自证**：CPU 侧读 SQE BO 映射（A6 同源），确认镜像内前几个 dword 与 `a630_sqe.fw` 一致。
  2. **B1.2 低 32 位 IOVA**：给 SQE/RB BO 单独映射到低 32 位 IOVA（不改全局 aperture，用独立 map），直接检验"CP 只支持 32 位取码"假设；对比 36-bit 默认。
  3. **B1.3 错误位解码**：把 `CP_STATUS_1`/`CP_INTERRUPT_STATUS`/`CP_HW_FAULT` 的位定义从 vendor `a6xx_reg.h` 逐位解出，打印含义而不是裸值。
- 判据：能明确区分"取码失败"vs"微码非法"。

### B2 安全模式 / zap
- 问题：A612 是否要求 zap shader 把 CP 切到 unsecured（我们目前只保证 zap **加载**成功，未验证**生效**）。
- 实验：读回 `RBBM_SECVID_TRUST_CNTL`、`RBBM_SECVID_TSB_CNTL`、`RBBM_GPR0_CNTL` 等，判断 secure 状态；对照厂商 trace 的安全相关写值。
- 判据：secure 状态明确（是/否），若为 secure 则验证 zap 的真实执行路径。

### B3 电源/时钟/复位时序
- 只在 A 检查表显示 A1–A5 异常时做：用 RPMH/genpd/clk 的实际状态对照厂商内核在"GPU 上电→CP 启动"这一段的行为（不重做整条黄金轨迹）。
- 判据：状态值与厂商一致。

### B4 RGMU 复检（兜底）
- 只在 B1–B3 全否时做：复核 RGMU 在厂商路径中到底承担什么（仅 GX 上电 / 也参与 CP），用最小探针验证，而非假设。

---

## 4. 阶段 C：修复与验收

- 每个修复单独刷机，A 表复测 → T1/T2/T3 逐级验收。
- 失败即回滚 `/root/boot_gpu155.img`，保证设备始终可用。

---

## 5. 文档与流程

- 新建 `D:\trae\hm\doc\GPU_V2\LOG.md`：每次实验四行表（改动 / 预期 / 实测 / 结论）。
- 旧文档只增不改：结论成熟后合并进 HANDOVER 新章节 §20。
- 每轮刷机前确认：镜像 md5、DTB、cmdline 三件套一致；刷后串口验证 GPU 探针行。

---

## 6. 起跑建议

- **第一轮**：阶段 A（A1–A12 检查表）+ B1.1/B1.3 解码 —— 预计 1 轮构建、1–2 次刷机。
- **第二轮**：B1.2（32 位 IOVA 单变量实验）。
- **第三轮起**：按 A/B 结论定修复方向。
