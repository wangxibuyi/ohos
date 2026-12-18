# OHOS 用户态 kgsl 自测工具（kgsl_selftest）

> 目的：在 **没有 Adreno 闭源 GLES/Vulkan 驱动** 的 OHOS 上，提供一个可交付、可回归的用户态工具，
> 直接通过 `/dev/kgsl-3d0` 验证移植后的 kgsl 内核提交链路（分配显存 → 构建 CP IB → 提交 → 等时间戳 → 校验 CP 写入结果）。
>
> 状态（2026-12-06 17:55）：已构建并在 `boot_gpu329`（内核 `#589`）+ `kgsl_port` 模块上实机 PASS。

## 1. 范围与不做什么

- 做：验证「用户态进程 → kgsl ioctl → GMU/CP 执行 → 内存可见」全链路可用性（内核移植的验收测试）。
- 做：验证 close/open 路径不存在回归（`-c N` 模式反复会话）。
- 不做：不提供 GLES/Vulkan 图形能力；OHOS 图形栈需要厂商闭源用户态驱动（`libGLESv2.so`/`libvulkan.so`），
  当前 `/vendor` 里没有 Adreno 版本，此工具不能改变这一点。
- 不做：不测试 secure 内容（Phase 3 未实现）。

## 2. 产物

| 文件 | 说明 |
| --- | --- |
| `doc/GPU_V2/tools/kgsl_selftest.c` | 自测程序源码（单文件，无依赖） |
| `doc/GPU_V2/tools/kgsl_selftest` | aarch64 静态二进制（`aarch64-linux-gnu-gcc -static -O2`） |
| `doc/GPU_V2/tools/run_kgsl_selftest.sh` | 设备侧一键运行脚本 |

设备侧部署路径：`/data/kgsl_selftest`、`/data/run_kgsl_selftest.sh`（每次重启 `ls /data` 会清空，需重推）。

## 3. 前置条件

1. 内核为 `#589`（`boot_gpu329.img`）或更新，启动参数/DT 收敛（headless + `gfx3d_secure` 节点）。
2. 已加载模块：`insmod /data/kgsl_port.ko`（默认参数即轻关闭模式，`vkp_nap_close=1`、`vkp_dvfs_enable=0`）。
   检查：`ls /sys/class/kgsl/kgsl-3d0/gpu_model` 应为 `Adreno612v1`。
3. 设备节点可读写：当前 `crw-rw---- root root`（0600）。自测以 **root** 运行即可；
   若要给非 root 进程测试，临时 `chmod 0666 /dev/kgsl-3d0`（本机 SELinux = Permissive，因此可先这样验证；
   生产化应在 OHOS ueventd 规则里给该节点设置权限/SELinux label）。

## 4. 构建与部署

```bash
# 构建（WSL 里）
cd doc/GPU_V2/tools
aarch64-linux-gnu-gcc -static -O2 -o kgsl_selftest kgsl_selftest.c

# 推送（串口 base64 通道；重启后 /data 已清空）
PORT=/dev/ttyACM0 python3 push_b64.py doc/GPU_V2/tools/kgsl_selftest /data/kgsl_selftest
PORT=/dev/ttyACM0 python3 push_b64.py doc/GPU_V2/tools/run_kgsl_selftest.sh /data/run_kgsl_selftest.sh
chmod +x /data/kgsl_selftest /data/run_kgsl_selftest.sh
```

## 5. 运行

```bash
sh /data/run_kgsl_selftest.sh 10
# 或单独跑
/data/kgsl_selftest -q            # 1 次提交（默认）
/data/kgsl_selftest -n 500 -j     # 单会话 500 次提交，JSON 输出
/data/kgsl_selftest -c 50 -j      # 50 次 open/close，每次 1 次提交
```

参考输出（`boot_gpu329` 实测，17:55）：

```
== kgsl selftest ==
kernel: #589 SMP PREEMPT Sun Dec  6 16:22:21 CST 2026
-- quick --
iter 0 variant A ok val=0x5a5a0001
RESULT: PASS ok=1 bad=0
-- stress 50 --
gpu_model: Adreno612v1
{"result":"pass","ok":50,"bad":0}
-- cycles 10 --
gpu_model: Adreno612v1
{"result":"pass","ok":10,"bad":0}
-- model --
Adreno612v1
SELFTEST: PASS
```

## 6. 模式与退出码

| 参数 | 含义 |
| --- | --- |
| `-q` | quick：单会话 1 次提交（默认） |
| `-n N` | 单会话 N 次提交（压力/稳定性） |
| `-c N` | N 次 open/close 会话，每次 1 次提交（回归 close/open 路径） |
| `-j` | 最后一行输出 JSON：`{"result":"pass/fail","ok":N,"bad":N}` |
| `-d DEV` | 指定设备节点（默认 `/dev/kgsl-3d0`） |

退出码：`0` 通过；`1` 用法错误；`3` 测试失败。

## 7. 实现要点（给后续维护者）

- CP IB 三种已知正确变体（历史排障结论）：
  - A `CP_MEM_WRITE`（`0x703d8003`）：4 dwords；
  - C `NOP` + `CP_MEM_WRITE`：6 dwords（**IB size 必须与实际 dword 数一致**，否则 CP 执行垃圾）；
  - E `NOP` + `CP_MEM_WRITE` + `CP_WAIT_MEM_WRITES`（`0x70928000`，cnt=0）：7 dwords。
- 每次提交前必须 `IOCTL_KGSL_GPUMEM_SYNC_CACHE`(CLEAN)，之后 (INV) 再读回，否则看到的是旧缓存值。
- draw context flags `0x10 | 0x02 | 0x40`（legacy context），提交后轮询 `READTIMESTAMP_RETIRED`。
- 失败即停（快速反馈）；`-c` 模式逐会话独立校验，可发现 close/open 回归。

## 8. 已发现问题与注意

- 模块默认参数（轻关闭）下，`-c 200` 级别回归历史实测通过（见 `LOG.md` 第 68/69 轮）；
  `vkp_full_stop=1` 实验模式下 close/open 有约 45% 冷启动 OOB 失败率，**不要**在这种模式下把它当稳定性判据。
- 设备 `/data` 重启会清空；需要时用 `bash /root/push_kgsl.sh` 重新推送内核模组与工具。
- 串口长命令会回显到 dmesg（`m2c2:` 行），做 dmesg 统计时注意过滤。
