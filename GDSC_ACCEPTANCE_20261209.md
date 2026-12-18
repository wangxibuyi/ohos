# GPU GDSC 正式化验收报告（Phase 2-b）

- 日期：2026-12-09
- 设备：violet（SM8150，Adreno 640），OHOS 5.0.3
- 内核：`6.6.22-gpucctest #602`（SMP PREEMPT Mon Dec 8 15:14:48 CST 2026，quiet-console 补丁）
- 启动镜像：`boot_gpu346`（GMU wrapper DT 清理版，`/root/boot_gpu346.img`）
- 系统镜像：`sys_psdk`（软合成 + 桌面）；`/vendor` 含 guard libEGL（EGLImage 保护补丁，与本验收无关）
- 数据分区：/data 为 tmpfs，重启后测试资产需重新推送

## 1. 验收范围

GDSC → regulator 正式交接（Option C，PLAN §11.21）：原 `gpucc-sm8150` 注册的 `gpu_cx_gdsc/gpu_gx_gdsc` 移交 `qcom,gdsc` 驱动（`drivers/clk/qcom/gdsc-regulator.c`）单 owner；
kgsl 通过 `power-domains = cx/gx`（genpd 消费者）上下电，同时 gdsc-regulator 暴露 regulator 供 legacy `vddcx/vdd` 供应别名；
交接后验证：GPU 正常上电/掉电、长期冷启动稳定、模块可重载、genpd 动态状态正确、无新增告警。

## 2. 测试资产（md5）

| 资产 | 路径 | md5 |
|---|---|---|
| zap 固件 mdt/b00/b01/b02 | /data/firmware/ | 142508a6f39a50154f36105c4c17376a / 3fa3e37c17b2811a25ae9d12411a9acf / 47d453ad852fe2a57d1ec92d48e0bde4 / 65aec4b7549b21c1d45ecd32414d9892 |
| kgsl 模块 | /data/kgsl_port_latest.ko | 35783f80ef1bcd88494879371fcfd512 |
| 冷启动测试 | /data/gputest5 | 363d91b3a878c642c610358ce5ebaef1 |

## 3. 步骤

1. `echo /data/firmware > /sys/module/firmware_class/parameters/path`
2. `insmod /data/kgsl_port_latest.ko vkp_full_stop=1`
3. 验证 `/dev/kgsl-3d0` 存在
4. `/data/gputest5 100`：100 次冷启动提交循环（每轮 check 值断言 E/A 变体）
5. 重载：`rmmod kgsl_port` → `insmod …` ×3，每次 `/data/gputest5 20`
6. 长跑 soak：10 × `/data/gputest5 100`（共 1000 次冷启动）
7. 掉电状态：`mount -t debugfs none /sys/kernel/debug` → `pm_genpd_summary`
8. 健康审计：`dmesg` 过滤（排除 `m2c2` 回显）统计 WARNING/panic/SError/CP 错误

## 4. 结果

- `gputest5 100` → `LOOP: ok=100 bad=0`
- 重载 ×3（每次 20）→ `ok=20 bad=0` ×3，模块可反复重载
- 1000 次 soak 完成；收尾 `gputest5 100` → `ok=100 bad=0`
- `pm_genpd_summary`：
  - `gpu_gx_gdsc off-0`（子设备 `genpd:1:5000000.qcom,kgsl-3d0 suspended`）
  - `gpu_cx_gdsc off-0`（子设备 `50a0000.iommu suspended`、`genpd:0:5000000.qcom,kgsl-3d0 suspended`）
  - `mx on`（48 个消费者，系统常开域）
- dmesg：WARNING 共 10 条（5×`clk-branch.c`@0.188–0.194s，4×`freq_qos`@0.750–0.760s，1 为命令回显）；无 panic；无 SError（匹配项仅为回显）；`ServiceReap start failed` 为 init 开机噪声；无 CP init/start failed；`VKGDSC claim gpu_cx_gdsc/gpu_gx_gdsc`（0.204/0.205s）。
- 显示：`/proc/d017fb_page` 33449→33510 递增，桌面未受影响。

## 5. 结论

GDSC 正式交接验收通过：GPU 冷启动、长跑、重载均稳定，genpd 动态掉电正确，告警与基线一致。
剩余非阻塞项：/data tmpfs（资产不持久，已列入部署脚本）；gmu wrapper 节点已在 DT 清理（boot_gpu346）。

## 6. 回滚

- 换回 `boot_gpu345`（quiet-console）或 `boot_gpu344`（gmu 清理前）即可回滚 DT/kernel 变更；
- 模块层：`rmmod kgsl_port`；无系统镜像修改。

## 7. 复现命令

见本文 §3；配套脚本：`/root/devrun.py`、`/root/push_b64.py`（串口推送），`/root/bootwork/` 内含历史镜像。
