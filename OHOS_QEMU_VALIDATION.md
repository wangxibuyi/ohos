# OpenHarmony 5.0.3 · QEMU 镜像冒烟测试流程（可复现）

> 目的：在真机之外，用 QEMU 自举一套 **本仓库构建出的 OHOS 镜像**，作为内核/系统镜像的日常回归闸门。
> 适用：本工作区 `qemu-arm64-linux-min` 产品（最小系统：init + samgr + foundation 等核心服务）。
> 更新：2026-12-09 11:05（首次跑通；2026-12-09 11:15 二次复跑同样通过，见 `GPU_V2/qemu_validation_20261209.log`（首跑）与 `_run2.log`（复跑））。

## 1. 前置

| 项 | 值 |
|---|---|
| 仓库 | `/root/ohos50/OpenHarmony-v5.0.3-Release/OpenHarmony` |
| 主机 | WSL2 Ubuntu 22.04 x86_64；无 KVM（纯 TCG，启动慢属正常） |
| QEMU | `qemu-system-aarch64` ≥ 6.2（`sudo apt install qemu-system-arm`） |
| 输出目录 | `out/qemu-arm-linux/packages/phone/images/`（产品 gn_root_out_dir 固定） |
| 磁盘 | 构建约 25 GB；镜像 + 工作副本约 7 GB |

## 2. 一次性构建配置修正（关键）

qemu 产品原配置缺 `resourceschedule:ffrt` 组件 → 镜像里只有 `/system/lib64/ndk/libffrt.so` 而没有运行时所需库，
导致 samgr/foundation 等"relocating … symbol not found"。修正：

```bash
cd /root/ohos50/OpenHarmony-v5.0.3-Release/OpenHarmony
cp vendor/ohemu/qemu_arm64_linux_min/config.json vendor/ohemu/qemu_arm64_linux_min/config.json.bak-ffrt
python3 - <<'PY'
import json
p="vendor/ohemu/qemu_arm64_linux_min/config.json"
d=json.load(open(p))
if not any(x.get("subsystem")=="resourceschedule" for x in d["subsystems"]):
    d["subsystems"].append({"subsystem":"resourceschedule",
        "components":[{"component":"ffrt","features":[]}]})
json.dump(d, open(p,"w"), indent=2, ensure_ascii=False)
PY
```

> 注：`ffrt` 的构建目标名是 `resourceschedule:ffrt`（源码 `foundation/resourceschedule/ffrt`），
> 安装后落在 `/system/lib64/ndk/libffrt.so` + `/system/lib64/ffrt/` 配置；OHOS loader 可解析该路径（真机镜像同布局）。

## 3. 构建

```bash
cd /root/ohos50/OpenHarmony-v5.0.3-Release/OpenHarmony
./build.sh --product-name qemu-arm64-linux-min --ccache --skip-partlist-check
```

- `--skip-partlist-check`：绕过 `out/preloader/<product>/part_subsystem.json` 缺失导致的
  `find component product_… failed` 检查（`build/hb/util/loader/load_ohos_build.py:665`）。
- 首次全量约 **48 分钟**（16 核）；二次增量（ccache）数分钟。
- 成功标志：日志末尾 `qemu-arm64-linux-min build success` / `=====build  successful=====`。

产物（`out/qemu-arm-linux/packages/phone/images/`）：

| 文件 | 用途 | 引导参数 |
|---|---|---|
| `Image` | 内核 | `-kernel Image` |
| `ramdisk.img` | init ramdisk | `-initrd ramdisk.img` |
| `system.img` (3.2 GB) | /usr | vdb |
| `vendor.img` (100 MB) | /vendor | vdc |
| `userdata.img` (100 MB) | /data | vdd |
| `updater.img` | vda（qemu 产品约定，fstab 未使用 vda） | vda |

## 4. QEMU 启动

```bash
cd out/qemu-arm-linux/packages/phone/images
qemu-system-aarch64 -M virt -smp 4 -m 1024 -nographic -cpu cortex-a57 \
  -drive if=none,file=userdata.img,format=raw,id=userdata,index=3 -device virtio-blk-device,drive=userdata \
  -drive if=none,file=vendor.img,format=raw,id=vendor,index=2 -device virtio-blk-device,drive=vendor \
  -drive if=none,file=system.img,format=raw,id=system,index=1 -device virtio-blk-device,drive=system \
  -drive if=none,file=updater.img,format=raw,id=updater,index=0 -device virtio-blk-device,drive=updater \
  -kernel Image -initrd ramdisk.img \
  -append "console=ttyAMA0 init=/bin/init hardware=qemu.arm.linux root=/dev/ram0 rw \
ohos.required_mount.system=/dev/block/vdb@/usr@ext4@ro,barrier=1@wait,required \
ohos.required_mount.vendor=/dev/block/vdc@/vendor@ext4@ro,barrier=1@wait,required" \
  > /root/qemu_fresh.log 2>&1 &
```

- 分区顺序**必须**按 fstab（`/vendor/etc/fstab.qemu.arm.linux`）：vdb→/usr、vdc→/vendor、vdd→/data。
- 启动后可 `tail -f /root/qemu_fresh.log`；结束 `pkill -f "qemu-system-aarch64 -M virt"`（注意会误杀同串 shell，用 `kill <pid>`）。

## 5. 验收标准（冒烟通过）

```bash
L=/root/qemu_fresh.log
grep -c "Kernel panic\|StopAllServices" $L          # 期望 0
grep -o "ServiceStart started info [a-zA-Z_]*" $L | sort | uniq -c   # 服务启动列表
grep "SA:4700" $L | tail -1                          # samgr 持续工作（时间戳递增）
```

通过判据（2026-12-09 实测）：
- init 进入用户态，`ueventd/samgr/foundation/hilogd/faultloggerd/accesstoken_service/huks_service/device_manager/watchdog_service` 均启动；
- samgr 持续输出 `SAMGR: SA:4700 …`（>180 s）；
- **无** `Kernel panic`、**无** `StopAllServices`（旧缺件镜像会在此处崩溃）。


## 5.1 快速冒烟脚本（推荐日常回归用）

```bash
# 先把 build 出来的镜像拷到 /root/qrun（或直接用 -e 指定 images 目录）
doc/GPU_V2/tools/qemu_smoke.sh -e /root/qrun -t 120 -l /root/qemu_smoke.log
# 输出示例: lines=1476 services=12 samgr_sa=4 fatal=0 crash_loop=[1 softbus_server;]
#           RESULT: PASS (init userland up, samgr alive)
```

脚本行为：后台拉起 QEMU → 逐 5 s 轮询日志，遇到 `Kernel panic`/`StopAllServices` 立即 FAIL；
`samgr` 启动且 `SA:4700` 累计 ≥3 行则 PASS 并杀进程；退出码 0/1，并汇总 services/崩溃循环/心跳。

## 6. 已知问题（非阻塞）

- `softbus_server` SIGABRT 循环（`exit with signal : 6`，约 1 s 一次，init 持续拉起）：dsoftbus 在 QEMU 环境 abort，
  与 min 产品缺 dsoftbus 配置/权限有关；不影响冒烟结论，后续排查（可从 `/system/etc/init/softbus_server.cfg` 与 hilog 入手）。
- `foundation` 首次启动 exit 0 属服务模型（一次性 boot 服务），非崩溃。
- 首次启动系统侧约 30 s 就绪；QEMU TCG 下比真机慢属正常。

## 7. 证据与日志

- 完整串口日志：`doc/GPU_V2/qemu_validation_20261209.log`（3737 行；softbus 崩溃计数、服务列表、samgr 心跳可 grep）。
- 构建日志：`/root/qbuild2.log`（主机本地，48:27 全量）。

## 5.2 一条命令：构建 + 冒烟（build_and_smoke.sh）

```bash
# 构建 qemu-arm64-linux-min（ccache + skip-partlist-check）后自动跑冒烟
doc/GPU_V2/tools/build_and_smoke.sh /root/build_and_smoke.log

# 仅冒烟（复用已有镜像）
doc/GPU_V2/tools/qemu_smoke.sh -e <images 目录>
```

- `build_and_smoke.sh`：`--skip-partlist-check` + `--ccache` 构建，成功后调用 `qemu_smoke.sh`；日志分成 `.build.log` 与 `.qemu.log`，退出码 0/1 可直接接 CI。
- 已用 `bash -n` 校验语法；冒烟脚本本体此前已双跑 PASS。

## 6.1 已修复：softbus_server CFI abort（2026-12-09）

**现象**：QEMU 里 `softbus_server` 每 ~1s 被 init 拉起一次后 SIGABRT（`crash_loop=[N softbus_server]`），其余 12 服务正常。

**根因（cppcrash 栈 + 源码对照）**：
- cppcrash：`__cfi_fail_report ← __cfi_check_fail ← __cfi_check ← InitLaneListener.cfi+272 ← InitLane.cfi ← LnnInitLaneHub.cfi ← BusCenterServerInit.cfi ← InitSoftBusServer.cfi ← SoftBusServer::OnStart`；
- `wifi_direct_cpp/BUILD.gn`：C++ 实现在 `dsoftbus_feature_conn_p2p && softbus_communication_wifi_feature` 为真时编译，且目标带 `sanitize={cfi, cfi_cross_dso}`；否则只编 `wifi_direct_manager_virtual.c`，**无 CFI 插桩**；
- qemu 产品无 `communication_wifi` 部件 → 走 virtual 分支；而消费者 `libsoftbus_server.z.so`（`core/frame/BUILD.gn`）带 CFI → 间接调用 `mgr->registerStatusListener` 时类型校验失败 → abort。

**修复**：`foundation/communication/dsoftbus/core/connection/wifi_direct_cpp/BUILD.gn` 的 else 分支补上同样的 `sanitize={cfi=true, cfi_cross_dso=true, debug=false}` + `branch_protector_ret="pac_ret"`。

**验证**：
- 增量构建 6:10（ccache + `--skip-partlist-check`），system.img 11:35 重打包；
- `qemu_smoke.sh` 连跑 3 次：2× PASS（`crash_loop=[]`，`SA:4700 OpenSo 355ms`），1 次因 guest 在 42s 处停摆超时（未出现 softbus abort，按环境抖动记录）。

### 5.3 端到端实测（2026-12-09 11:46–11:53）

`build_and_smoke.sh /root/bas_e2e.log` 一次跑通：

- 构建：增量（无源码改动）约 4 分钟，11:50:22 `qemu-arm64-linux-min build success`；
- 冒烟：`lines=1462 services=12 samgr_sa=6 fatal=0 crash_loop=[]` → **PASS**；
- 日志：`/root/bas_e2e.build.log`、`/root/bas_e2e.qemu.log`。

### 5.4 稳定性抽样（2026-12-09 11:53）

连跑 5 次 `qemu_smoke.sh -t 150`：**5/5 PASS**，单次约 11s（指标达成即退出），
`services=12 samgr_sa=6 fatal=0 crash_loop=[]`。此前 4 连跑中出现的 1 次 guest 停摆未复现，判为环境偶发。
