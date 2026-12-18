# violet / OpenHarmony 5.0.3 项目全面复查（2026-12-02）

> 复查人：lead（AI）；范围：显示/桌面、GPU、CPU 电源与热管理、构建与文档治理。
> 方法：文档核对（`HANDOVER.md`、`disp2/DISPLAY_EXPERIMENT_LOG.md`、`doc/EXPERIMENT_LOG.md`）+ 设备实测（串口，内核 `#500`，2026-12-02 18:0x）。

## 一、现状盘点

| 模块 | 状态 | 证据 |
|---|---|---|
| OHOS 桌面/应用上屏 | ✅ 完成（定版） | `system_a266.img`（`c48dc831…`）+ `vendor-violet-a19.img`（`0ed7d397…`），开机 4 min 出桌面，init critical 已修 |
| 应用窗口内容上屏 | ⚠️ 部分 | §13.7：uniRender 下应用只提交一次事务，窗口不进合成；WMS 为预编译产物不可改 |
| 8 核 SMP | ✅ | R144：`smp: Brought up 1 node, 8 CPUs`，二次刷机复现 |
| 显示链路（DPU/DSI） | ✅ | 显示正常；msm-mdss 有 deferred-probe-timeout 告警但不影响出图 |
| GPU 内核 probe | ✅ | `/dev/dri/{card0,renderD128}`、devfreq、gpu-irq 均在；`Adding to iommu group 0` |
| GPU RGMU 固件启动 | ✅（里程碑） | gpu87：`R766 rgmu PCC result=00000001`、`gen0=00020011` |
| GPU CP 初始化 | ❌ | 恒为 `CP_INTERRUPT_STATUS=0x80`（CP_ILLEGAL_INSTR）、`CP_SQE_STAT_DATA=0`、ring 不消费 |
| CPU 频率调节（cpufreq） | ❌ | 设备上 `cpu0-no-opp`、`no-opp-table`、`scaling_cur_freq → no-cpufreq` |
| CPU 热管理（thermal） | ❌ | `/sys/class/thermal` 为空（0 zone）、DT 无 `thermal-zones` |
| CPU 空闲状态（cpuidle） | ❌ | DT 无 `idle-states`；`psci: [Firmware Bug]: failed to set PC mode: -3` |
| 内存 | ✅ | 5.86 GB 总量，空闲 4.4 GB |

## 二、本次复查发现的问题（按严重度）

### P0-1 实验日志曾整篇乱码（已修复）

`doc/EXPERIMENT_LOG.md` 曾为 UTF-8 双重编码（13119 行全部不可读，`mojibake` 信号 2.9 万处）。
本次用「逐行 cp1252/latin-1 反向重建 + CJK 评分择优」修复：6504 行被纠正，**剩余乱码 0 行、替换字符 0 个**，行数 13119 不变。
- 修复后文件：`doc/EXPERIMENT_LOG.md`（834 KB）
- 原始备份：`doc/EXPERIMENT_LOG.mojibake.bak.md`
- 中间产物（可删）：`doc/EXPERIMENT_LOG.{fixed,fixed2,recovered,recovered2,repaired}.md`

### P0-2 接续文档过期，会误导后续会话

- `doc/NEXT_SESSION_PROMPT.md`（11-30）：仍把「`pm_runtime_get_sync` 走上电即硬挂」当唯一卡点，并要求去 genpd/rpmhpd/gdsc 加打印——**该卡点在 gpu87 已解决**，现在卡点是 CP。
- `HANDOVER.md` §16.15（12-01 15:35）写「RGMU PCC 不执行」，与 §16.10 里程碑（PCC=1）自相矛盾。
- 缺一份「当前唯一结论页」：原厂 DTB 的 `qcom,gpu-quirk-skip-cp-init` + 反汇编「原厂 CP 启动序列与主线一致」这两条尚未进 HANDOVER 结论区。

### P1-1 CPU 没有 cpufreq（无 DVFS）

- 设备实测：`test -e /proc/device-tree/cpus/cpu@0/operating-points-v2` → 不存在；根节点无 `opp-table`；`/sys/devices/system/cpu/cpu0/cpufreq` 不存在。
- 后果：CPU 固定在 ABL/固件给的频率上跑；没有省电/降温手段，空闲也满频。
- 参考：出厂 DTB（`/mnt/d/trae/ophm/extract/boot/dts/tail_fdt_01.dts`）里 CPU 节点有 `#cooling-cells = <2>`、`capacity-dmips-mhz`、`qcom,lmh-dcvs`，另有 llcc/ddr OPP 表；出厂内核用高通私有 cpufreq/CPR 驱动（主线 6.6 无 `qcom,sm6150` cpufreq 兼容项）。

### P1-2 CPU 没有热管理（无温度保护）

- `/sys/class/thermal` 0 个 zone；DT 无 `thermal-zones`、无 tsens 节点。
- 出厂 DTB 有 `tsens@c222000`（`qcom,sm6150-tsens`，reg-names `tsens_srot_physical/tsens_tm_physical`）与 30+ 个 zone/cooling-maps，可作为移植蓝本。
- 主线 6.6 的 `drivers/thermal/qcom/tsens.c` **没有 sm6150 兼容项**（只有较新内核才加），需要补 compatible/data 或退回 `qcom,tsens-v2` 通用匹配。
- 风险：8 核满载（如编译、视频）时无降频门槛，可能过热死机或触发电量异常。

### P1-3 CPU 无 cpuidle + PSCI 固件告警

- `psci: [Firmware Bug]: failed to set PC mode: -3`：固件不支持 `PSCI_SET_SUSPEND_MODE`（OSI 模式），属常见现象；但 DT 也没给 `idle-states`，于是 CPU 在线程空闲时**永不进入 PSCI CPU_SUSPEND**，功耗/发热偏高。
- 修复成本低：给 `cpus/cpu@*/idle-states` 加 `WFI` + `power-collapse`（`arm,psci-suspend-param`），配合 `CONFIG_ARM_PSCI_CPUIDLE` 即可。

### P2-1 残留 deferred probe

- `platform {0,1,2}.gpio-regulator: deferred probe pending`（历史 2 个 → 现在 3 个）
- `msm-mdss ae00000.qcom,mdss_mdp: deferred probe timeout, ignoring dependency`
- 影响：显示可用但依赖未满足；后续接 GPU/DRM 其它组件时容易复现"依赖永远不满足"。

### P2-2 回滚与安全性依赖人工

- 每次刷机必须用户物理进 fastboot；本轮已发生 4 次挂死（写 `0xF400`、写 `RBBM_SECVID_TRUST_CNTL`、gpu125 预置 SQE、gmu 窗口写），都靠长按电源 12 s 恢复。
- 缺少「开机自检失败自动回滚」机制（`/system/bin/rb_safe.sh` 已有，但需要人工触发）。

### P2-3 资产治理

- `/root/boot_gpu*.img` 已有 100+ 个镜像，无清单/无标签；`settle` 回归点散落在聊天记录里。
- 文档体量：`HANDOVER.md` 997 行 / `DISPLAY_EXPERIMENT_LOG.md` 2076 行 / `EXPERIMENT_LOG.md` 13119 行，检索成本高。

## 三、CPU 部分的建议路线（低成本 → 高成本）

1. **加 idle-states（半天，零风险）**：DT 给 8 个 CPU 加 `idle-states`，`cpu-idle-states = <&CPU_SLEEP_0 &CLUSTER_SLEEP_0>`，验证 `/sys/devices/system/cpu/cpuidle/current_driver = psci`。
2. **接 tsens（1 天，只读）**：先补 `qcom,sm6150-tsens` 到 6.6 tsens 驱动（照 sm8250 data：`srot_shift`/`tm_shift`/`num_sensors`），DT 加 `tsens@c222000` + `thermal-zones`（先只做 `cpu-thermal` 一个 zone 的 `polling-delay` 与 trips），**不带 cooling-map**，只求能读到温度。
3. **过热保护脚本（半天）**：开机脚本读 `/sys/class/thermal/thermal_zone0/temp`，超过阈值 `echo 0 > /sys/devices/system/cpu/cpu6/online`（关大核），降温后恢复。
4. **cpufreq（2–3 天，风险最高）**：优先确认 SM6150 是否走 EPSS（`qcom,cpufreq-hw` @ `0x17d43000`）；若不是，则只能移植厂商 `qcom,cpu-clock-sm6150`+CPR（工作量大、建议最后做）。
5. **cpufreq 冷却联动**：等 4 完成后，再给 thermal zone 加 `cooling-maps` 绑 `cpufreq`。

## 四、GPU 部分的结论（供收尾）

- 累计 14 组单变量实验（RGMU 启动、OOB、IOMMU、时钟、SQE 版本、完整 GMU、HFI、zap、UCHE 序列、冷启动、地址译法、物理地址、ring 直读、微码缓存注入）全部排除。
- 原厂 DTB：`qcom,kgsl-3d0@5000000 { qcom,chipid = <0x6010200>; qcom,gpu-quirk-skip-cp-init; }`；quirk 位表已从出厂 4.14 Image 反汇编解出（`skip-cp-init = BIT(11)`）。
- 出厂 `a6xx_start()` 反汇编：写 `CP_SQE_INSTR_BASE_LO/HI` → `CP_SQE_CNTL=1` → 预留 12 dword 提交 `CP_ME_INIT`，**与主线一致，无隐藏序列**。
- 结论：A612/SM6150 的 CP 由 RGMU/TZ 侧启动，HLOS 侧"启动 CP"不可行 ⇒ 建议向上游提问（草稿 `/root/upstream_question.txt`）。
