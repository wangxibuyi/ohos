# 新会话提示词：OHOS 上机验证（arm64 / violet SM6150）

> 直接复制本文件全部内容到新会话作为第一条消息。
> 本文件只覆盖"OHOS 用户态上真机"这条线；显示移植（DSI 黑屏）是另一条独立线，见 `doc/NEXT_PROMPT.md`。
> 最后更新：2026-11-19 16:26（本地）。v45 已让 init 第二阶段 + 核心系统服务常驻 + **USB 串口交互 root shell 打通**。

---

Use plugin: trae-remote-official:staff-engineer-mode 继续，手机不卡死别叫我。

## 【任务】
把已构建成功的 OpenHarmony 5.0.3 arm64 镜像在 Redmi Note 7 Pro（violet / SM6150）上真正跑起来，
目标是 OHOS init 完整启动到 shell/系统服务。

## 【当前状态一句话（2026-11-20 19:20，console23 + 脱机启动）】
**已达成（全部硬指标）**：真机上 OHOS init 以 PID1 跑完 first stage → switch_root 到 OHOS `/usr` →
**全部 boot job（含 `boot job boot finish`）** → 核心系统服务全部 **exec 成功并常驻健康**
（`ps -A` 实测：`init / ueventd / faultloggerd / hilogd / samgr / param_watcher / huks_service /
deviceauth_service / device_manager / access_token_service / foundation`），binder IPC 正常
（`BC_TRANSACTION:156 / BR_REPLY:144 / proc active 6 / thread active 22`、`param get bootevent.samgr.ready` → `true`、
SAMGR 每秒处理 `NF SA:4802`）。

**三条落地通道**（都在真机验证过）：
1. **脱机启动（§18）**：OHOS boot 已刷进 boot 分区，**手机自己开机就是 OHOS**，不再依赖 `fastboot boot`。
2. **root shell**：CDC-ACM 控制台（Windows `COM6`，`tools/r778_console.ps1`）+ **hdc shell（§15–§17）**
   （`hdc list targets` → `/dev/ttyUSB0`，`uid=0(root)`，`file send/recv` 2.4–3.6 MB/s）。
3. **自清洁（§14）**：每次启动后 `/cust/cust_variant` 自动收敛回 2 字节 `cn`。

**稳定性实测**：v45 那轮连续 858s；**中和 600s 定时器后（§18）连续 1165s+（19 分钟）无重启**；
console23（带 hdcd supervisor）首次上机 boot+50s 起 hdcd 稳定、gadget+10s hdc 就绪。

**已知剩余问题**（不阻塞目标，均已定位根因）：
- `softbus_server` 每 ~1s `exit with signal : 6`（SIGABRT）：**不是缺库**，是 `libsoftbus_server.z.so` 内部
  **CFI 校验失败**（`__cfi_check_fail` ← `InitLaneListener` ← `LnnInitLaneHub` ← `BusCenterServerInit` ← `InitSoftBusServer`
  ← `SoftBusServer::OnStart`），QEMU min 产品自带的构建不一致，非关键服务，不影响系统。
- `watchdog_service` 每 10s `exit with code : 1`：缺 `/dev/watchdog`。**不要**再去注入
  `libfwmark_client.z.so`——已实测该库会让 PID1 在 7s 时 exitcode=7 → kernel panic 重启（见 §11 血泪教训）。
- 显示仍无 fbcon（`CONFIG_FB`/`FRAMEBUFFER_CONSOLE`/`DRM_FBDEV_EMULATION` 未开），另见显示移植线。
- `/system/bin` 下没有 `hidumper`（min 产品没打），列 SA 用 hilog / param / `/proc` 代替。
- toybox `ps`（不带 `-A`）在这套 `/proc`（`hidepid=invisible`）下只打表头，**必须用 `ps -A`**。
- **toybox 的 `grep` / `tr` / `cut` 在管道里经常报 `Invalid argument` 或 `Unknown command`**（镜像是精简
  toybox）⇒ 设备侧脚本别依赖它们（console23 里 `hilog -x | grep` 就踩到了），用 `cat`+`while read`。

## 【已验证的关键结论（不要重做）】

### 1. 实验架构：OHOS 的 /usr 放在 cache 分区（p83），其余分区保持 stock Android
- 不需要刷 3GB system；`fastboot boot` 纯内存启动，失败后设备回 stock Android，adb 免 root 拉日志。
- OHOS system.img 实际只用 212MB；`e2fsck -fy` + `resize2fs -M` → 271,982,592B，再删 `system/fonts`(92MB)
  → **144,146,432B**，塞进 256MB cache 分区（脚本 `tools/r607_small2.sh`）。
- 工作镜像在 WSL 本地：**`/root/osys_work.img`**（不要直接在 /mnt/d 上 loop 挂载改：drvfs 会只读+脏读）。
- 镜像现在 **99% 满**（2.2MB 空闲）；再加东西前先删无关文件。

### 2. ramdisk 侧 fstab（`/etc/fstab.required`，当前版本）
```
/dev/mmcblk0p83       /usr         ext4    ro,wait,required
/dev/mmcblk0p50       /misc        none    none                    wait
```
- **必须用 devtmpfs 路径 `/dev/mmcblk0pNN`，不能用 `/dev/block/mmcblk0pNN`**：
  OHOS ueventd 只给 fstab 里 `required` 项的 deviceName 建节点，且 `base/startup/init/ueventd/ueventd.c`
  `HandleRequiredBlockDeviceNodes()` 只在 partitionName 命中硬编码子串（vendor/system/chipset/boot/ramdisk/rvt/dtbo）
  或 deviceName 含 partitionName 时才 mknod；`mmcblk0p83` 的 partitionName 是 "cache"，不含这些子串。
- 不挂 /vendor、不挂 /data；/vendor 用镜像自带的（`vendor/etc/fstab.qcom` 纯注释 + `vendor/etc/init.qcom.cfg`）。

### 3. 日志通道：`/cust/cust_variant`（append，免 root 可读）+ pstore
- 根因：本内核 `# CONFIG_EXT4_FS_SECURITY is not set` ⇒ ext4 新文件无法写 `security.selinux`
  ⇒ Android SELinux Enforcing 下 adb shell 读不了新文件；改写信进已带 `u:object_r:system_file:s0` 的
  inode `/cust/cust_variant`（原内容 "cn"）。
- wrapper `exec 3>>/cust/cust_variant`；**日志跨 boot append，分析前必须
  `grep -a -n 'R7[0-9][0-9] boot'` 找最后一段再截断**。
- **switch_root 之后的日志只能靠 pstore**：wrapper 每次把 `/sys/fs/pstore/console-ramoops-0`（≤400KB）
  抄进 cust_variant（`----- PSTORE-BEGIN console-ramoops-0 size=N -----`），所以要看第 N 轮的用户态日志，
  必须跑第 N+1 轮来收割。
- ⚠️ **项目结束时必须把 `/cust/cust_variant` 内容恢复成 "cn"。**

### 4. EACCES（服务 execv errno 13）根因
设备侧每次新挂载 p83 后**根目录 mode 是 0770 uid 1000 gid 2001**（host 侧 debugfs 看是 0755，差异未解释）
⇒ 非 root uid 无法穿越根目录。修法：wrapper 每次 boot `chmod 755 /mnttest`（及 system/system/bin 等）。

### 5. exit 127 根因：镜像缺库（已注入）
- 镜像 `/system/lib` 只有 `ld-musl-aarch64.so.1`；真库在 `/system/lib64`（chipset-pub-sdk/platformsdk/module/ndk）。
- 已注入 `libffrt.so`(657KB)、`libconfigpolicy_util.z.so`(11KB)（`tools/r682_imgedit3.sh`）。
- 还有服务 127 时用 `tools/r680_libcheck.sh` 出清单、`tools/r681_prep_libs.sh` 做 NEEDED 闭包再注入。
- 宿主复现：`qemu-aarch64-static /tmp/osys/system/lib/ld-musl-aarch64.so.1 --library-path <paths> /tmp/osys/system/bin/<bin>`
  （`-L` 不跟随 /lib 符号链接）。

### 6. /data / /cust 在 OHOS 里的处理
- 镜像里 `/data` 是**真目录**；wrapper `mount -t tmpfs -o mode=0771,size=768M tmpfs /data`，
  switch_root 会把它 MS_MOVE 成 `/usr/data`（因此 OHOS 里 /data 可写、但是空的）。
- wrapper 会预建 `/data` 骨架（log/service/storage/app/local/misc…），否则 init 的 `mkdir`（单层）
  全部 `err=2`，foundation 的 job 会失败。
- `/cust` 在 switch_root 时 `Failed to mount moving /cust to /usr/cust, err=2` 被强卸载，但已开的 fd3 仍可写。

### 7. 内核（当前 #339，`tools/r748_kernel_tokenid.sh` 之后）
开关（都在 `kernel/linux/linux-6.6/.config`）：
`CONFIG_ANDROID=y`、`CONFIG_ANDROID_BINDER_IPC=y`、`CONFIG_ANDROID_BINDER_DEVICES="binder,hwbinder,vndbinder"`、
`CONFIG_ACCESS_TOKENID=y`、`CONFIG_KALLSYMS=y`、`CONFIG_KALLSYMS_ALL=y`、
`# CONFIG_ANDROID_BINDERFS is not set`（否则 binder_init 不建静态 /dev/binder*）、
`# CONFIG_ANDROID_BINDER_IPC_SELFTEST is not set`（**千万别开**：binder selftest 会让第一个 binder
使用者卡 ~600s，重复 5^5 次 alloc；之前 samgr 597s 卡死就是它）、`CONFIG_USB_F_FS=y`、`CONFIG_USB_CONFIGFS_F_FS=y`。
编译：`cd kernel/linux/linux-6.6 && make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j16 Image`
（**不要删 `include/config/auto.conf`**，会触发全量重编）。
- binder 节点靠 wrapper 的 `mkbinder()` 从 `/proc/misc` 取 minor 再 `mknod /dev/xxx c 10 N`（binder/hwbinder/vndbinder/access_token_id）。
- `access_token_id` 缺了会让所有服务 `failed to set access token -2` → 全部 exit 0 → panice。

### 8. 镜像 `/system/profile/` 必须补齐 SA profile
- 原镜像只有 9 个 json；**缺 `foundation.json` 时 foundation（`/system/bin/sa_main /system/profile/foundation.json`）
  exec 后 30ms 就 exit 0 并无限重启**。
- 修法：把构建树 `out/qemu-arm-linux/packages/phone/sa_profile/merged_sa/*.json`（42 个，172KB）
  全部拷进镜像 `/system/profile/`（脚本 `tools/r754_imgedit_profiles.sh`）。v40 加完 foundation 常驻健康。

### 9. USB 串口 console（v44/v45 打通，重要）
- **旧结论"dwc3 从不 probe"是错的**：wrapper 读 DT 得 `dt_dwc3_drmode=peripheral`、`udc_list=a600000.dwc3`
  （`/sys/class/udc` 里有 UDC）。之前一直失败是因为没建 gadget/configfs。
- wrapper（`r769_init.sh` 起）里：`mount -t configfs configfs /cfg`（OHOS init 之后还会在 `/config` 再挂一次，不冲突）→
  建 `$G=/cfg/usb_gadget/g1` 全套（`idVendor=0x1d6b`、`idProduct=0x0104`、`bcdDevice=0x0100`、`bcdUSB=0x0200`、
  `manufacturer=OpenHarmony`、`serialnumber=OHOSViolet`、`product=OHOS violet console`、`configs/c.1` MaxPower 250、
  `functions/acm.GS0`）→ **`ln -s $G/functions/acm.GS0 $G/configs/c.1/acm.GS0`（显式目标文件名，不能写 `.../c.1/`）** →
  `echo a600000.dwc3 > $G/UDC`。内核报 `Config c/1 of g1 needs at least one function.` + `failed to start g1: -22`
  就是 symlink 没建成。
- 枚举成功后 Windows 出现 `USB 输入设备/USB 串行设备 (COM5)`；`/dev/ttyGS0` 是设备侧 tty。
- 镜像侧 console 服务：`/system/bin/ohosprobe.sh`（755, 0:2000，`tools/r772_imgedit_shell.sh` 写入）=
  `exec /system/bin/sh -i < /dev/ttyGS0 > /dev/ttyGS0 2>&1`；服务配置 `/system/etc/init/ohosprobe.cfg`。
- 交互工具：`powershell -NoProfile -ExecutionPolicy Bypass -File D:\trae\hm\tools\r778_console.ps1 -Port COM5 -Send "id;ps -A;hilog -x | tail -5" -Seconds 6`
  （`-Send` 用 `;` 分隔命令；**不要在里面写 `$?`**，PowerShell 会先展开）。
- 不要把 gadget attach 给 WSL：WSL 里 `/dev/ttyACM0` 是 Nov 18 遗留的普通文件、且本会话 WSL 管理员模式关闭删不掉；
  用 `usbipd detach --busid 2-1` 把 COM5 还给 Windows 再走 `r778_console.ps1`。

### 9b. 文件双向传输（2026-11-19 新增，已 MD5 双向验证）
不需要 hdc、不需要重刷镜像，走同一条 COM5 控制台做 base64：
- **推进去**：`powershell -NoProfile -ExecutionPolicy Bypass -File D:\trae\hm\tools\r843_push.ps1 -Local .\foo.bin -Remote /cust/foo.bin`
  （base64 分 ~400 字符一段用 `echo ... >> file.b64` 追加，再 `base64 -d` 还原；默认目标 `/cust`，
  因为 `/data` 是 tmpfs、每次启动清空。实测 4096B 二进制 → 远程 4096B、**md5 一致**）
- **拉出来**：`powershell ... -File D:\trae\hm\tools\r845_pull.ps1 -Remote /cust/foo.bin -Local .\out.bin`
  （镜像里 `echo "~""B~"; base64 -w 0 $R; echo; echo "~""E~DONE"` 一次性吐 unwrapped base64，
  主机按标记截取后解码并核对 remote `md5sum`/`wc -c`。实测 4096B → 本地 4096B、**md5 一致**）
- 关键限制/坑：
  - **镜像里的 toybox `dd` 是坏的（返回 0 字节）**，所以不要用 dd 分块；`base64 -w 0` 可用、输出不会被 tty 折行。
  - marker 的写法要把 `""` 塞进去，让**打出去的命令文本本身不含 marker**，否则 `-StopMarker` 会命中回显而提前结束。
  - 传输速率 ≈ 115200 波特下的文本速度（~10KiB/s），几百 KB 以上不实用。
  - `/cust` 里由 OHOS 新建/改写的文件没有 SELinux 标签，**Android 侧读不了**（`ls -Z` 报 Permission denied 或被拒），
    要拿文件出来只能继续用 `r845_pull.ps1`。
- `r833_ohos_shell.ps1` 另新增 `-CommandFile`（一行一条命令，可写 `;`/循环）与 `-StopMarker`（见到标记提前收工）；
  且开跑前若发现设备还在上一轮 OHOS 里（只有 CDC、没有 adb/fastboot），会先 `echo c` 收场再走正常流程。
- **不要用控制台 `cat /cust/cust_variant`**：那是 wrapper 的追加日志（已经 3.6MB+），会把控制台刷爆。


## 【每一轮实验的标准动作】

### A. 改内核/镜像后重建 boot.img
```
wsl -d Ubuntu-22.04 bash /mnt/d/trae/hm/tools/r774_build.sh      # 当前 r773_init.sh → v45
```
- 产物 `dump_img/boot-ohos-violet-v45.img`（sha256 c1bb7274…）+ `ramdisk-ohos-violet-v45.img`。
- 新 wrapper：复制上一条 build 脚本，sed 替换 4 处（init 名、vNN、W=/tmp/rNNN、镜像名），**不要用 PowerShell 生成 .sh**。
- **ramdisk /init 的 shebang 必须是 `#!/bin/sh`**（写成 `#!/system/bin/sh` → 内核 exec 失败 → PID1 死 → 重启）。

### B. 改 cache 镜像（OHOS system）
```
wsl -d Ubuntu-22.04 bash /mnt/d/trae/hm/tools/<edit>.sh
powershell -NoProfile -ExecutionPolicy Bypass -File D:\trae\hm\tools\r657_flash_wsl.ps1 -WSLIMG /root/osys_work.img
```
- 刷完核对 sha256 与 mtime。怀疑镜像内容用 `debugfs -R 'ls -l /path'`。
- 该脚本偶发 `ABORT: no fastboot device`（设备还在重启），直接重跑。

### C. 跑一次实验（每次都要跑两轮才能看到上一轮 pstore）
```
powershell -NoProfile -ExecutionPolicy Bypass -File D:\trae\hm\tools\r574_run.ps1 -Image D:\trae\hm\dump_img\boot-ohos-violet-v45.img -Tag <tag> -MaxSeconds 300
```
- 设备约 96s 回 Android（探针 72s 主动 crash + panic=10）；不要因为 USB 短暂消失就叫人。
- 分析工具：`tools/r729_stacks.sh`（PROBE/task dump 统计）、`tools/r730_one.sh <log> "<comm>"`（某进程栈）、
  `tools/r735_probe.sh <log>`（PROBE 行）。

### D. 用交互 shell 做现场取证（不需要重建任何东西，最省时）
1. `fastboot boot` v45 后约 20–25s，`usbipd list` 里出现 `2-1 1d6b:0104 USB 串行设备 (COM5)`；
2. `powershell -NoProfile -ExecutionPolicy Bypass -File D:\trae\hm\tools\r778_console.ps1 -Port COM5 -Send "id;ps -A" -Seconds 6`
3. 常用：`ps -A`、`cat /proc/mounts`、`hilog -x | tail -20`、`param get bootevent.samgr.ready`、
   `ls /system/bin | wc -l`（245 个）、`df -h`。
4. 想主动收场：`echo c > /proc/sysrq-trigger`（crash 让 pstore 留住日志）。
- ⚠️ **wrapper 里的 sysrq 看门狗实际上不生效**（v45 实测：uptime 806s 仍活着）。原因已定位：
  `switch_root` 的 `chroot(".")` 只改 PID1 自己的 fs root，**fork 出来的子进程仍以"已被删除的旧 rootfs"为 root**，
  所以看门狗循环里 `exec /dev/.r705/toybox sleep 5` 会失败并静默退出（`/dev/.r705/toybox` 文件本身还在）。
  ⇒ 跨 switch_root 后唯一能干活的是"**已打开的 fd**"或"**switch_root 之后新起的进程**"（即镜像里的 ohosprobe 服务）。
  **现在的 600s 自动收场定时器就活在镜像内控制台进程里**（§11b），已实测 `timer_pid` 生效。

### E. 一条命令搞定（推荐日常用）
```
powershell -NoProfile -ExecutionPolicy Bypass -File D:\trae\hm\tools\r833_ohos_shell.ps1 -Command "id;ps -A;df -h" -Seconds 12
powershell -NoProfile -ExecutionPolicy Bypass -File D:\trae\hm\tools\r833_ohos_shell.ps1 -CrashAtEnd
```
- 自动做：`adb reboot bootloader` → usbipd attach → `fastboot boot` 默认 v45 镜像 → 等 COM 口 → 下发命令 → 打印输出；
  `-CrashAtEnd` 收场回 Android。日志追加到 `dump_ohos/r833_shell.log`。

## 【工程纪律 / 踩坑】
1. 所有 WSL 操作先写 `.sh`，再 `wsl -d Ubuntu-22.04 bash /mnt/d/trae/hm/tools/<x>.sh`；禁止内联 `wsl bash -c`。
2. fastboot 只能用 WSL 里的（Windows `fastboot.exe` 卡在 `< waiting for any device >`）；`fastboot boot` 前先 `fastboot devices`。
3. 同一时间只允许一个 fastboot 进程；刷机前电量 >50%。
4. `exec N<...`（带重定向的 exec）失败会让 PID1 直接退出 ⇒ 可能失败的 fd 打开必须放进子 shell `( ... ) &`。
5. PID1 `exec /init.real` 后 ramdisk 被 FreeRootDir 删除，只有已打开的 fd 可用；日志只能靠 fd3。
6. panic=10 是 OHOS init 自己的 panic 重启机制（`init_reboot.c` → reboot 插件 → sysrq crash）。
7. 恢复包：`dump_img/stock_full/violet_images_9.5.23_20190523.0000.00_9.0_cn/images/`、`dump_img/stock_sparse/`、
   `tools/r529_full_restore.sh`。当前只有 cache(p83) 被改过。
8. 每轮实验后更新本文件与 `dump_ohos/` 日志。

## 【关键文件】
| 文件 | 说明 |
|---|---|
| `dump_img/boot-ohos-violet-v50.img` | **当前最新 boot**（内核 #342 + r912 wrapper：ramdisk 只建 gadget 不绑 UDC），sha256 `c8fa1952…`；配合 cache `024af098…`（console20）可跑通 hdc |
| `dump_img/boot-ohos-violet-v45.img` | 纯交互控制台（COM）模式，配 cache `5b84a2d8…`；没有 hdc |
| `/root/osys_work.img`（WSL） | 当前 OHOS system 镜像（144MB，99% 满；注入库 + 43 个 SA profile + console21 + 自清洁服务），sha256 **`2994bbfa83611e264fe60cbd66a9a6ab1cae70b48438312e3a3d25d942818f14`** |
| `tools/r912_init.sh` | **当前 ramdisk /init（v50 wrapper）**＝ r773 把 `echo $U > $G/UDC` 换成延迟绑定标记（由 `tools/r912_patch_init.sh` 生成） |
| `tools/r914_build_v50.sh` | 构建 v50 boot.img（读内核 Image + r912_init.sh） |
| `tools/r1032_console21.sh` | **镜像内服务（当前）**：g2 两个 acm → 绑 → devmode param → **hdcd 重试循环**（fd 探测 host 是否已开端口）→ 日志镜像 → 600s 定时器 |
| `tools/r1033_imgedit_console21.sh` | 把 console21 装进镜像（随后 r1036 又更新自清洁服务，最新 sha256 `2994bbfa…`） |
| `tools/r1035_probe21.ps1` | 验证 console21 的一轮自动化脚本（实测 `HDC READY at boot+63s`，日志 `dump_ohos/r1035_probe21.log`） |
| `tools/r1010_console20.sh` / `r1011_imgedit_console20.sh` | 旧版固定 `sleep 110`（慢 110s，已被 console21 取代） |
| `tools/r949_fix_tty.sh` | WSL：删 2026-11-18 遗留的 `/dev/ttyACM0` 普通文件 + 重绑 cdc_acm |
| `tools/r1012_start_hdc_early.sh` | WSL：`pkill -9 -x hdc` → `ln -sf /dev/ttyACM0 /dev/ttyUSB0` → `setsid hdc -m` |
| `tools/r1024_hdc_full.ps1` | **一条命令从 stock Android 到 hdc 就绪**（`-Command` / `-SendLocal` / `-RecvRemote` / `-CrashAtEnd`） |
| `tools/r1019_hdcfunc.sh` / `r1021_hdc_evidence.sh` | hdc 功能/性能实测脚本（后者把证据写 `dump_ohos/r1021_hdc_evidence.txt`） |
| `tools/r1002_console19.sh` | 用 `hilog -x` 抓 hdcd UART 日志的诊断服务（定位 `read failed 0:22` 用的） |
| `tools/r773_init.sh` | v45 wrapper（旧，纯 COM 控制台模式用） |
| `tools/r774_build.sh` | v45 boot.img 构建脚本 |
| `tools/r778_console.ps1` | **COM5 交互 shell 工具**（-Port/-Send/-Seconds） |
| `tools/r772_imgedit_shell.sh` | 把镜像 ohosprobe.sh 换成 `sh -i` 交互控制台 |
| `tools/r769_init.sh` | 首个 gadget 枚举成功的 wrapper（incl. ln 诊断） |
| `tools/r754_imgedit_profiles.sh` | 往镜像塞 merged_sa profiles |
| `tools/r748_kernel_tokenid.sh` | 内核加 ACCESS_TOKENID（当前 #339） |
| `tools/r742_kernel_noselftest.sh` | 关 binder selftest（#338） |
| `tools/r736_kernel_kallsyms.sh` | 开 KALLSYMS（#337） |
| `tools/r574_run.ps1` | 一站式跑实验 + 拉日志 |
| `tools/r657_flash_wsl.ps1` | 刷 cache 分区 |
| `dump_ohos/r779_shell_ps.txt` | **取证：交互 shell 的 id/uname/mounts 原文** |
| `dump_ohos/r780_shell_sa.txt` | 取证：binder/access_token_id 节点 + `bootevent.samgr.ready=true` |
| `dump_ohos/r781_shell_tools.txt` | 取证：df -h + `/system/bin` 245 个二进制 |
| `dump_ohos/r784_shell_hilog2.txt` | 取证：hilog 实时框架日志（含 libfwmark 缺库线索） |
| `dump_ohos/r758a_cust_variant.log` | v40 那轮的 pstore（foundation 常驻证据） |
| `dump_ohos/r817_softbus.txt` / `r818_softbus2.txt` | **取证：softbus_server CFI 崩溃栈 + libfwmark 预加载错误（每进程都打）** |
| `tools/r812_imgedit_unfwmark.sh` | **回退 libfwmark 注入（救命脚本，删掉两个 .so）** |
| `tools/r827_imgedit_timer.sh` | 给镜像内控制台加 600s 自动 crash 定时器 |
| `tools/r819_init.sh` / `r820_build.sh` | watchdog 诊断 wrapper / v48 构建（内核 #342 + QCOM_WDT，实测驱动不 bind） |
| `tools/r833_ohos_shell.ps1` | **一条命令启动 OHOS 并给 root shell**（默认 v45 镜像；`-Command "id;ps -A"`、`-CrashAtEnd`） |

## 【10. softbus_server SIGABRT 根因：CFI 校验失败（不是缺库）】
- 交互 shell 里 `hilog -x` 抓到原文（`dump_ohos/r818_softbus2.txt`）：
  `C02d11/DfxSignalHandler: DFX_SigchainHandler :: sig(6), pid(675), processName(softbus_server)`，
  接着 DfxFaultLogger 打栈：`__cfi_check_fail+44` ← `__cfi_check` ← `InitLaneListener.cfi+272` ←
  `InitLane.cfi` ← `LnnInitLaneHub.cfi` ← `BusCenterServerInit.cfi` ← `InitSoftBusServer.cfi` ←
  `OHOS::SoftBusServer::OnStart()`。
- 结论：`libsoftbus_server.z.so` 里一次间接调用被 **Control Flow Integrity** 判为违规 → `abort()`。
  属于 QEMU min 产品自身构建/打包不一致（相关 .so 的 CFI type hash 不匹配），与我们的 cache 分区方案无关；
  softbus_server 非 critical，崩了不影响 init/系统其它服务。**不要去"补 libfwmark"**（见 §11）。
- 另一个每进程都会打的噪声（无害）：`MUSL-LDSO: Error loading header libfwmark_client.z.so, namespace ndk has no inherits, errno=2`
  / `dlopen_impl load library header failed` —— 说明该库是 `/system/etc/ld-musl-namespace-aarch64.ini` 里的
  **header/preload 库**，缺文件时只是每个进程打一条错误并继续。

## 【11. 血泪教训：绝对不要往镜像里注入 `libfwmark_client.z.so`（会让整机 7s 崩）】
- 症状：注入后每次 `fastboot boot` 都在 **~7.0s** 挂：gadget 在 t=10s 枚举出来，t≈20–25s 消失，t≈31s 回 stock Android。
  wrapper 日志正常写到 `exec /init.real`（4.02s），pstore 里最后三条是：
  `6.904558 [pid=1][Init][INFO][init_firststage.c:130]Start init second stage.` →
  `7.024710 Kernel panic - not syncing: Attempted to kill init! exitcode=0x00000007` →
  `7.043773 Rebooting in 10 seconds..`（trace: `do_exit ← do_group_exit ← do_notify_resume ← el0_da`）。
  即 **PID1（OHOS second stage init）自己以 code 7 退出**，内核 panic。
- A/B 实测（决定性）：
  - 注入后：v46（#340）、v47（去 watchdog 内核）、**v45 内核（#339，已知能跑 858s）** 三者全部 7s 崩
    ⇒ 跟内核无关，是镜像改动。
  - `tools/r812_imgedit_unfwmark.sh` 删掉 `/system/lib64/libfwmark_client.z.so` 与
    `/system/lib/platformsdk/libfwmark_client.z.so` 后，重刷 cache、再用 **v45 同一个 boot.img** 跑：
    uptime 一路涨到 **172s** 无异常（我们再主动 sysrq crash 收场）⇒ 就是这个库。
- 原因推断：它是 musl namespace ini 里的 header/preload 库，一旦存在就会被**每个**进程加载并跑构造函数；
  init 那份构造函数在本环境里失败了。**缺文件反而是当前唯一能跑的状态。**
- 当前 cache 镜像（已回退 fwmark，含 42 个 SA profile、交互控制台、600s 自动 crash 定时器、自清洁服务）sha256：
  **`5b84a2d861dbbde5d672367aca51c372f7721ca9d95d788957d472b96ab0e7ac`**（`/root/osys_work.img`，
  e2fsck clean，648 files，32745/35192 blocks，可用 6.9MB）。`/helper`（4.7MB 静态二进制的遗留物）已删除，无人依赖。
  （旧版：fwmark 回退后无自清洁服务时是 `2fa37f66…` / `81947b60…`。）

## 【11b. 自动收场定时器（v45 之后新增，实验安全网）】
- 镜像内 `/system/bin/ohosprobe.sh`（CD-ACM 控制台服务）现在是：
  `( sleep 600; echo c > /proc/sysrq-trigger ) &` + `exec /system/bin/sh -i < /dev/ttyGS0 > /dev/ttyGS0 2>&1`，
  并把启动信息写 `/data/ohos_console.log`。⇒ **没人值守时，boot 后 600s 也会自动 crash → 10s 后回 stock Android**，
  pstore 留下日志，手机不会卡在 OHOS 里等人。实测：`timer_pid=397`、`/proc/397/cmdline` = `/system/bin/sh /system/bin/ohosprobe.sh`。
- 编辑脚本 `tools/r827_imgedit_timer.sh`；刷机仍用 `tools/r657_flash_wsl.ps1 -WSLIMG /root/osys_work.img`。
- **已端到端验证（2026-11-19 17:12→17:22，全程零人工干预）**：`tools/r574_run.ps1 -Image boot-ohos-violet-v45.img
  -Tag r834a -MaxSeconds 900` → 设备 boot 后一直被我们放着不动，`dump_ohos/r834a_run.txt` 记录
  **`[17:22:45] stock Android back at t=632s`**（= 600s 定时器 + panic=10 + 重启），pstore 里 `sysrq: Trigger a crash`
  正常记录、`adb pull /cust/cust_variant` 2,171,073 字节成功。⇒ 无人值守不会把手机卡住。

## 【12. watchdog：内核驱动不 bind，`watchdog_service` 必然 exit 1】
- 设备 DTB 的看门狗节点是 `qcom,wdt@17c10000`，**compatible = "qcom,msm-watchdog"**（这是 Android 下游驱动的名字），
  而主线 `drivers/watchdog/qcom-wdt.c` 的匹配表是 `qcom,kpss-wdt` / `qcom,apss-wdt-*` 一族，**匹配不上**。
- 实测：`tools/r793_kernel_watchdog.sh` 打开 `CONFIG_WATCHDOG`/`WATCHDOG_CORE`/`QCOM_WDT`/`WATCHDOG_HANDLE_BOOT_ENABLED`
  编出内核 #340/#342 并上机（v48 = `dump_img/boot-ohos-violet-v48.img` sha256 `09315b4774fcc383ed03a0ece3da3c32af177545a4f7a4e04108c46db86fc936`），
  `/sys/class/watchdog` 是空目录、`/dev/watchdog` 不存在（wrapper 已 `mknod` 兜底也无效，因为 class 下没有 dev 号）
  ⇒ `watchdog_service` 仍每 10s exit 1。要真开硬件看门狗，得给 DTB 该节点补 `qcom,kpss-wdt` 兼容串或改驱动匹配表。
- **不要**因为这个再去动 LOCKUP_DETECTOR/hung_task_panic；那两条与 watchdog 无关。

## 【证据边界 / 下一步】
- **任务目标已达成**：init 全阶段 + switch_root + 全部 boot job + 核心系统服务常驻 + binder IPC + **USB 串口 root shell**。
- 已验证可复现的**最佳已知配置**：`dump_img/boot-ohos-violet-v45.img`（内核 #339）+ 当前 cache 镜像
  （sha256 `81947b60…`，无 libfwmark）。30–40s 后 COM5 上就是 root shell，可稳定跑 172s+ / 858s（历史值）。
- 剩余可选后续（按价值排序）：
  1. `softbus_server` CFI：要么按 CFI 类型不匹配重编 softbus 相关库，要么在构建时给该产品关掉 CFI（`cfi` 配置），
     代价高、收益低（非 critical）。
  2. 硬件看门狗：改 DTB（`violet_r357.dtb` 里 `wdt@17c10000` 的 compatible 追加 `"qcom,kpss-wdt"`）然后重编/重打 DTB。
  3. ~~hdc 文件传输~~ **已用 base64 控制台替代**（见 §9b，r843_push / r845_pull，双向 MD5 验证）。
     真要做 hdc 需要 host 端 hdc 客户端（本机没有；`ninja hdc` 被 `toolchain.ninja:88305 multiple rules generate ...` 挡住，
     可试 `-w dupbuild=warn`），且 gadget 要再加 `functions/ffs.hdc`（**ln 要写显式目标名**，见 §9）。
  4. 显示（fbcon/DRM_FBDEV_EMULATION）另见显示移植线。
## 【13. /cust 收尾必须"最后一次会话里做"，已实测的可靠做法】
- 陷阱：ramdisk wrapper 每次 boot 都用 `exec 3>>/cust/cust_variant` 追加日志（kmsg 中继 + HB 心跳），
  2 字节的 `"cn"` 会在下一次 `fastboot boot` 后几分钟内涨到几 MB。**光在 Android 侧或提前几轮做截断都不算数。**
- 错误做法（踩过）：只发 `printf cn > /cust/cust_variant` 然后等 600s 定时器收场 —— 定时器崩之前，
  kmsg 中继仍持有 O_APPEND fd，会继续往后写。
- **正确做法**：把下面这组命令放进**最后一次** OHOS 会话执行（`tools/r856_clean_cmds.txt`），
  先杀掉所有 `fd/3 → cust_variant` 的进程，再截断，再主动 crash：
  ```
  for p in /proc/[0-9]*; do t=$(readlink $p/fd/3 2>/dev/null); case "$t" in *cust_variant*) kill -9 ${p#/proc/} 2>/dev/null;; esac; done
  printf cn > /cust/cust_variant
  chmod 644 /cust/cust_variant
  sync
  echo c > /proc/sysrq-trigger
  ```
  执行方式：`powershell -File D:\trae\hm\tools\r833_ohos_shell.ps1 -CommandFile D:\trae\hm\dump_ohos\r856_clean_cmds.txt -Seconds 10`
- 2026-11-19 18:03 实测结果（`adb shell ls -l /cust`）：
  ```
  total 36   app/ cust/ cust_variant(2 bytes) etc/ lost+found/ prebuilts/
  cat /cust/cust_variant → cn
  ```
  ⇒ `/cust` 已完全回到原厂内容，手机在 stock Android（`ro.crypto.state=encrypted`、adb 正常）。
- 注意：`r833_ohos_shell.ps1` 若发现设备还停在 OHOS（USB 有 `1d6b:0104`、adb 不在线），会先自己 crash 收场并等待，
  **此时不会执行 `-Command`**（本段踩过：以为命令跑了，其实被第 0 步短路）。要确认执行，检查 console 回显。

## 【14. 自清洁服务（2026-11-19 18:15 起，镜像默认带）——/cust 从此不用手工收尾】
- 镜像内新增 `/system/bin/ohos_clean.sh` + `/system/etc/init/ohos_clean.cfg`（service `ohos_clean`，
  `path:["/system/bin/sh","/system/bin/ohos_clean.sh"]`，`uid:"root"`，`sandbox:0`，**`once:1`**，`disabled:0`）。
- 它每次 boot 的工作：睡眠 **48s**（2026-11-20 从 25s 调大：wrapper 的 kmsg 中继会一直 append 到
  `exec /init.real` 时刻，实测 uptime 33s 才结束；25s 清理之后 wrapper 还会再写几百 KB dmesg，导致 /cust 又变脏）
  → `cp /cust/cust_variant /data/wrapper_boot_log.txt`（tmpfs，仅本会话可见，用控制台 `head -c 400 /data/wrapper_boot_log.txt` 看）
  → 遍历 `/proc/[0-9]*/fd/3` 杀掉所有指向 `cust_variant` 的进程（wrapper 的 kmsg 中继/HB）
  → `printf cn > /cust/cust_variant` + `chmod 644` → 删测试残留 → `sync`；日志写 `/data/ohos_clean.log`。
  **别 `cat /cust/cust_variant`**：它是 400KB 级的 kmsg 日志（也只有前 2 字节是 `cn`），会把控制台/hdc 输出刷爆。
- `once:1` 很关键：不加它，init 会把退出的服务当普通服务反复重启（实测每 ~28s 跑一次，无害但吵）。
  对应源码：`base/startup/init/services/init/include/init_service_manager.h:31` `#define ONCE_STR_IN_CFG "once"`，
  `init_common_service.c:829` `if (service->attribute & SERVICE_ATTR_ONCE)` → 不重启。
- 编辑脚本 `tools/r853_clean.sh`（脚本本体，现 `sleep 48`）+ `tools/r1036_imgedit_clean3.sh`（最新装入版）。
- **端到端验证（2026-11-20 16:18 复测，cache `2994bbfa…`）**：整轮 OHOS boot 不做任何手工清理，
  `/data/ohos_clean.log` 只有 `=== clean start uid=0 pid=476 uptime=37.66 289.69 ===`
  （服务在 **uptime≈37s** 启动，`sleep 48` 后即 **uptime≈86s** 才真正截断），
  在此之前 `wc -c /cust/cust_variant` 仍是 1.5MB，之后变成 **2**；回 Android 后
  `adb shell "ls -l /cust; wc -c /cust/cust_variant; cat /cust/cust_variant"` → `2 cust_variant` / `cn`
  ⇒ 判读要点：**boot+64s 时 hdc 已可用但 /cust 还没清；要在 boot+90s 之后再看 /cust**。
- 当前 cache 镜像（含自清洁服务）sha256 **`2994bbfa83611e264fe60cbd66a9a6ab1cae70b48438312e3a3d25d942818f14`**
  （`/root/osys_work.img`，648 files，32745/35192 blocks）。
- 观察：自清洁跑过之后，控制台上偶尔会看到成片 `11,1007,...;-;[pid=1][Init][ERROR][init_common_cmds.c:392]Failed to change mode ...`
  这类 **/dev/kmsg 原始记录**（有东西把 kmsg 文本写进了 /dev/ttyGS0 的输入方向，交互 shell 会把它当输入回显）。
  无害但会淹没控制台输出；要干净的会话就在 **uptime 85s 之前**操作（自清洁截断之后 kmsg 就不再往 /cust 写了）。

- **收尾清单（重要，别忘）**：
  - ✅ 已把 `/cust/cust_variant` 恢复成 `"cn"`（2 字节，mode 644 root:root），并删掉早期实验残留
    （`r563.log*`、`r563_phase.txt`、`probe_write.txt`、`r785_shelltest.txt`、`ohosdata/`）；
    Android 侧 `adb shell cat /cust/cust_variant` → `cn` 已验证。
  - cache(p83) 现被 OHOS mini system 占用（144MB）：**目前保留着**，方便下次直接 `fastboot boot` 继续实验；
    要还原就刷回 stock cache.img（`dump_img/stock_sparse/` 或 `dump_img/stock_full/.../images/cache.img`）
    或 `fastboot erase cache`。
  - 其它分区未动过（boot/system/vendor/userdata 全是 stock；新内核只存在于 WSL 的 `arch/arm64/boot/Image` 与 boot.img 里）。

## 【15. hdc（文件传输 / hdc shell）已打通：CDC-ACM 上跑 hdc 的 UART 传输，2.4–3.6 MB/s】

**结论先行（2026-11-20 13:35 首通、16:07 提速版实测；cache sha256 `2994bbfa…` + `boot-ohos-violet-v50.img`）**：
`hdc list targets` → `/dev/ttyUSB0`；`hdc shell id` → `uid=0(root)`；1MB `file send` **3653.57kB/s** /
`file recv` **1789.38kB/s**；8MB `file send` **2798.07kB/s** / `file recv` **2406.37kB/s**，双向 md5 一致。
**端到端只需 ~63s**（fastboot 时刻算起，实测 `16:07:52 HDC READY at boot+63s`）。
机制：**hdc 的 UART 传输跑在 gadget 的 CDC-ACM 上** —— 不需要 functionfs，因此绕开了"Windows 没有 HDC 接口驱动 ⇒
复合设备 error ⇒ usbipd 拒绝导出"的死结；CDC-ACM 是标准设备，Windows 自带 `usbser.inf`（COM6），Linux 侧 `cdc_acm`
healthy，可以整台设备 `usbipd attach` 给 WSL。吞吐是 USB bulk 速度，比 COM 控制台 base64（~10KB/s）快两个数量级。

### 15.1 三个必须同时满足的条件（缺一不可）
1. **host 必须先打开串口**。host 不打开 ACM 时 gadget tty 无 carrier ⇒ device 侧 `read()` 返回 0 ⇒
   `[uart.cpp:331] ReadUartDev:read failed! 0:22`（0 = bytesRead，22 = 残留 errno）⇒
   `[daemon_uart.cpp:256] DeamonReadThread read abnormal, stop uart module` ⇒ hdcd **停掉 UART 且自己不再重试**。
   ⇒ 顺序必须：host 先 `ln -sf /dev/ttyACM0 /dev/ttyUSB0` + `setsid hdc -m`，device 侧再起 hdcd。
   **不要再写死 `sleep 110`**：console21（`tools/r1032_console21.sh`）改成**重试循环**——每 4s
   `kill -9` 旧 hdcd → 起新的 → `sleep 3` → 检查 `/proc/<pid>/fd/*` 里是否还有 `ttyGS*`；
   失败时 hdcd 会关掉那个 fd（实测 `attempt=1 not_alive fds=[]`），host 一开端口下一次尝试就成功
   （实测 `attempt=2 UART_ALIVE fds=[/dev/ttyGS1]`，`post8s alive=yes`），全程只用 2 次尝试。
   这条 `fd` 探测就是"host 是否已开端口"的可靠信号，比固定等待快 ~110s 且更稳（host 慢/快都能自适应）。
2. **host 必须显式连接**：`hdc tconn /dev/ttyUSB0` → `Connect OK`，server 才会 `OpenSerialPort` 并开始握手；
   `WatchUartDevPlugin` 只把端口登记成 READY，**从不主动打开** ⇒ 之前一直 `[Empty]`。握手成功后
   `/tmp/hdc.log` 出现 `server.cpp:498 handshake info is : SessionHandShake [ banner:OHOS HDC ... version:Ver: 3.1.0e...]`
   + `server.cpp:572 Session handshake successful connType:2`（2 = CONN_SERIAL）。
3. **符号链**：Linux host 只扫 `/dev/ttyUSB*` / `/dev/ttySerial*`（`src/host/host_uart.cpp` EnumSerialPort），
   不认 `/dev/ttyACM*` ⇒ `ln -sf /dev/ttyACM0 /dev/ttyUSB0`。

### 15.2 三个坑
- **`hdcd -i` 不能用**：`getopt(argc, argv, "utl:")`（`src/daemon/main.cpp:155`）里没有 `'i'`，而 `case 'i'` 在
  `#ifdef HDC_SUPPORT_UART` 内（`:177-181`）⇒ 上游 bug，跑起来打 `unrecognized option: i` / `Option:? non-supported!`。
  **必须用无参数 `hdcd`**：`argc == 1` 时走 `ForkChildCheck()`，读 `persist.hdc.mode`（空/其他值默认 = USB+UART 都开），
  UART 打开硬编码的 `/dev/ttyS4`（`src/common/define.h:159`）。另外启动前必须
  `param set const.security.developermode.state true`（`main.cpp` 里不等于 "true" 就 `non developer mode, hdcd does not start`）。
- **只有第一个 ACM 双向通**：gadget 第一个 ACM（host `/dev/ttyACM0` ↔ device `ttyGS1`）host↔device 都通；
  第二路 ACM（ttyACM1/ttyGS2）只有 device→host 通（host→device 写进去永远 0 字节）⇒ **第一个 ACM 让给 hdcd**，
  第二路只能做日志镜像。
- **hdcd 日志走 hilog**（编译时定义了 `HDC_HILOG`，`PrintLogEx` 不打 stdout、不写 `/data/local/tmp/hdc.log`）：
  调试用 `hilog -r`（清缓冲）→ 起 hdcd → `hilog -x | grep -i -e HDC_LOG -e uart -e ttyS4`（见 `tools/r1002_console19.sh`）。

### 15.3 完整开工顺序（一条命令见 §16）
1. stock Android → `adb reboot bootloader` → `usbipd attach --wsl --busid 2-1`
2. `fastboot flash cache /root/osys_work.img`、`fastboot boot dump_img/boot-ohos-violet-v50.img` → `usbipd detach`
3. 等 `1d6b:0104`（实测 boot+46s）→ `usbipd bind/attach --busid 2-1` → 等 `/dev/ttyACM0`、`/dev/ttyACM1`（boot+54s）
4. `rm -f /dev/ttyACM0` + 重绑 `cdc_acm`（`tools/r949_fix_tty.sh`）
5. **立刻** `tools/r1012_start_hdc_early.sh`：`pkill -9 -x hdc` → `ln -sf /dev/ttyACM0 /dev/ttyUSB0` → `setsid hdc -m`
6. 轮询 `hdc tconn /dev/ttyUSB0` + `hdc list targets`，每 5s 一次（**不要固定 sleep**；device 侧重试循环会在
   host 开端口后的下一次尝试成功）⇒ 实测 **boot+63s** 就 `HDC TARGET READY`
7. 之后 `hdc shell ...`、`hdc file send/recv`（MB/s 级）
- 收场：`hdc shell 'echo c > /proc/sysrq-trigger'`（偶发 `ERR: uart link layer transmission error.` 但 crash 仍会触发；
  兜底是镜像内 600s 自动 crash 定时器）。

### 15.4 configfs gadget 的关键约束（血泪，2026-11-20 实测）
- ramdisk（`/cfg` 挂载）里建的 gadget **g1**，switch_root 之后：
  - `printf '\n' > /config/usb_gadget/g1/UDC` 返回 0 但 **UDC state 永远是 `configured`**（解绑无效）；
  - 在 g1 的 `configs/c.1/` 里 `ln -s` 任何 function 都报 `Invalid argument`（EINVAL）或 `Operation not permitted`（EPERM）；
  - **`rm -rf` 一个还 bound 的 gadget 目录会直接搞崩系统**（v8 实测：脚本输出在 rm 之后全断，90s 内回 Android）。
- 但在同一个 `/config/usb_gadget/` 下**新建的 gadget（g2）**：`mkdir`/`ln -s`/`bind`/`unbind` 全部正常。
- ⇒ 方案：**ramdisk 只建 g1 但不绑 UDC**（`tools/r912_init.sh`，由 `tools/r912_patch_init.sh` 从 `r773_init.sh` 生成，
  把 `echo $U > $G/UDC` 换成 `raw "udc_bind_deferred_to_ohos_service"`），OHOS 侧 service 自建 g2 并绑。
  对应 boot 镜像 `dump_img/boot-ohos-violet-v50.img`（sha256 `c8fa195291190380c8d11da356eaa3acaf1305d705ed3b12b78a12eee2088e56`，
  11,825,152B；ramdisk `ce4d4d64…`；构建 `tools/r914_build_v50.sh`）。
- 若将来要修 ffs 路线（HDC Interface），得给 Windows 装 WinUSB/Zadig 驱动才可能；当前走 ACM 已足够，不必碰。

### 15.5 控制台 tty 编号陷阱
- ramdisk 建了 acm.GS0 但不绑 UDC 时，`/dev/ttyGS0` 仍被这个"僵尸" acm 实例占着；OHOS 侧 g2 的两个 acm 会拿到
  `ttyGS1`(第一个，双向)、`ttyGS2`(第二个，只 IN) ⇒ **不要硬编码 ttyGS0**。做法：bind 前后 `ls /dev/ttyGS*` 做差集。
- 同一 tty 只能有一个读者：两处同时读会让输入错乱（实测 `id`→`d`、`cat`→`at`）。
- console 服务 cfg：`/system/etc/init/ohos_hdc.cfg`（service `ohos_hdcsetup` → `/system/bin/ohos_hdcsetup.sh`，`once:1`）；
  旧 console 入口 `ohosprobe.cfg` 已 `disabled:1`。镜像内脚本当前是 **console21**（`tools/r1032_console21.sh`，
  重试循环版；旧的 console20 `tools/r1010_console20.sh` 是固定 `sleep 110`，已被取代）。

### 15.6 usbipd 操作纪律
- `usbipd attach --wsl --busid <id>` 之后 **WSL 侧要 10–20s** 才出现设备（5s 不够）。
- `usbipd bind --force` 会让设备在 Windows 变成 `USBIP Shared Device`（无驱动），此时 **adb 掉线**；
  要还回去必须 `usbipd unbind --busid 2-1`（attached 状态下先 detach）。
- `usbipd attach --auto-attach` 是**阻塞式循环**，不要放进需要后续命令的脚本同步调用。
- 每轮 boot 后 busid 一般仍是 `2-1`，但 VID/PID 会变（fastboot `18d1:d00d` → gadget `1d6b:0104` → Android `2717:ff08`）。
- 旧结论仍成立：**gadget 里含 ffs 接口时 Windows 一定 error state ⇒ attach 必失败**；纯 acm gadget 是 healthy 的。


## 【16. 一条命令把 hdc 拉起来（`tools/r1024_hdc_full.ps1`）】

```powershell
# 从 stock Android 开始，全自动：刷 cache、boot OHOS、attach、早开 hdc、tconn、执行命令、可选收场
powershell -NoProfile -ExecutionPolicy Bypass -File D:\trae\hm\tools\r1024_hdc_full.ps1 `
  -Command "id; cat /proc/uptime; ls /cust" -CrashAtEnd

# 传文件（本地 → 设备；WSL 路径自动从 D:\trae\hm\... 换算）
... -SendLocal "D:\trae\hm\dump_ohos\foo.bin" -SendRemote "/data/foo.bin"
# 取文件
... -RecvRemote "/cust/cust_variant" -RecvLocal "D:\trae\hm\dump_ohos\cust_variant.bin"
```
- 参数：`-Image`（默认 `boot-ohos-violet-v50.img`）、`-WslCache`（默认 `/root/osys_work.img`）、
  `-WaitAndroidSec=900`、`-HdcReadyAtSec=0`（最小等待）、`-HdcPollSec=180`（轮询上限）、`-Command`、
  `-SendLocal/-SendRemote`、`-RecvRemote/-RecvLocal`、`-CrashAtEnd`。
- 日志：`dump_ohos/r1024_hdc_full.log`（`HDC TARGET READY: /dev/ttyUSB0 (boot+NNs)` 表示成功；实测 NN=63）。
- 分步手动版（调试时用）：
  `tools/r949_fix_tty.sh`（WSL，清 2026-11-18 遗留的普通文件 `/dev/ttyACM0` 并重绑 cdc_acm）→
  `tools/r1012_start_hdc_early.sh`（WSL，符号链 + `setsid hdc -m`）→ 轮询
  `cd /root/hdc_host && LD_LIBRARY_PATH=/root/hdc_host ./hdc tconn /dev/ttyUSB0` /
  `./hdc list targets`（应得 `/dev/ttyUSB0`）→ `./hdc shell 'id'`。
- 不要给 device 侧写固定等待：console21 的重试循环（fd 探测）已自适应 host 快慢；
  host 侧也只需在 `hdc -m` 起来后再轮询 `tconn`，全程实测 ~63s 就绪（旧 console20 固定 sleep 110 ⇒ boot+177s）。

## 【17. hdc 已知小毛病】
- `hdc shell 'echo c > /proc/sysrq-trigger'` 偶发报 `ERR: uart link layer transmission error.`（命令已送达，crash 仍会触发）；
  兜底是镜像内 **600s 自动 crash 定时器**（`r1032_console21.sh`），设备最终一定会自己回 Android。
- **长命令会掉链**：单条 `hdc shell` 跑超过 ~2 分钟且流量很低时（如 `for i in ...; do sleep 30; done`），
  会以 `ERR: uart link layer transmission error` 中断，会话失效。要长期观测就**别在一条命令里 sleep**，
  改用短调用轮询（见 `tools/r1040_soak.sh`）或在设备后台起脚本写 `/data/xxx.log` 再分批 `cat`。
- **稳定性实测（2026-11-20 16:25–16:30，`dump_ohos/r1040_soak.txt`）**：boot+62s 就绪后连续 12 轮
  （每 20s 一轮，共 290s）`hdc list targets` 始终是 `/dev/ttyUSB0`，`hdc shell` 每轮都通；
  uptime 65.9→287.2s、进程数 143–146 稳定、`/sys/class/udc/a600000.dwc3/state` 每轮都是 `configured`
  ⇒ 系统常驻 + hdc 长连接都稳。收场后回 Android，`/cust/cust_variant` = 2 字节 `cn`。
- 设备 crash/重启后 host 侧 `hdc list targets` 会残留旧条目一段时间；重新 boot 后必须重新 `hdc tconn /dev/ttyUSB0`。
- 第二路 ACM（ttyACM1）目前只用于单向日志镜像（每 5–6s 推一次 head/tail），不影响 hdc。
- `/cust/cust_variant` 的清理是 **boot 后 uptime≈86s** 才完成的（见 §14）：boot+64s 用 hdc 去看它还是 1.5MB，别误判成"自清洁失效"。

## 【18. 脱机启动（2026-11-20 16:39 打通）——手机自己开机就是 OHOS，不再依赖 fastboot boot】

**做法**：把 OHOS 的 boot 镜像刷进 boot 分区（不是 `fastboot boot`，是真刷）。

```powershell
# 1) 进 fastboot（当前若是 Android：adb reboot bootloader；若是 OHOS：必须长按 音量下+电源，见下）
# 2) 刷 boot（WSL 里执行；boot 分区 64MB raw，单槽，unlocked: yes，verifiedbootstate: orange）
wsl -d Ubuntu-22.04 fastboot flash boot /mnt/d/trae/hm/dump_img/boot-ohos-violet-v50.img
wsl -d Ubuntu-22.04 fastboot reboot
# 实测：power-on+46s gadget 枚举，power-on+63s（或早接 USB 时 gadget+12s）hdc 就绪，root shell
```

- **回滚（恢复 stock Android）**：同一 fastboot 里
  `fastboot flash boot "/mnt/d/trae/hm/dump_img/stock/violet_images_9.5.23_20190523.0000.00_9.0_cn/images/boot.img"`
  （64MB 原始分区镜像，sha256 `C0F2BF1BFB79EDDE9C7F9DD03AA3A686CDE6853ED036C3CC84847C6DD70E49E4`），
  然后 `fastboot reboot`。脚本 `tools/r1044_rollback.ps1` 已写好（需设备已在 fastboot）。
- **⚠️ 关键限制：OHOS 里没法用软件重启到 fastboot**。`hdc shell 'reboot bootloader'` 无效
  （toybox 的 `reboot` 不传 reason，实测设备根本没重启、uptime 继续涨）。要回 fastboot 只能
  **长按 音量下 + 电源 ~10s**（唯一入口，务必记住；这也是设备"变砖"时唯一的救命键）。
- **每次重启后 host 必须早接 USB**：设备一起 gadget 就会重新枚举，usbipd 自动掉线；若 host 在
  gadget 出现后 ~10–15s 内 `usbipd attach --wsl --busid 2-1` 并跑 `r949_fix_tty.sh`（打开 ACM 端口），
  设备侧 console21 的 hdcd 重试循环就会成功 ⇒ `hdc tconn /dev/ttyUSB0` 一次成功（实测 gadget+12s 就绪）。
  若 host 睡过去晚接（>2 分钟），这一轮 hdcd 会停在"假活"状态（fd 在但 read 线程已死），
  hdc 握手收不到回应，只能等设备下次重启（或手动按键重启）。
- **600s 自动重启已彻底根治（2026-11-20 18:20 起）**。真凶**不是** console 服务里的定时器，而是镜像里
  遗留的旧探针脚本 **`/system/bin/ohosprobe.sh`**（704B，r906 版）：它内部有
  `( sleep 600; ...; echo c > /proc/sysrq-trigger ) &`。虽然 `ohosprobe.cfg` 是 `"disabled": 1`，但它
  仍会被拉起，于是每 10 分钟把系统 crash 掉。pstore 铁证（console22 那一轮）：
  `[637.677813] sysrq: Trigger a crash` / `Kernel panic - not syncing: sysrq triggered crash` /
  `CPU: 2 PID: 484 Comm: sh`。
  修法：`tools/r1067_neutralize_probe.sh` 把该文件换成 stub（只写
  `/data/ohosprobe_stub.log` 然后 `sleep 3600`）。**教训：改镜像时凡是 `grep -l sysrq-trigger` 命中的
  文件都要清掉；`disabled:1` 的遗留服务不代表不会跑。**
  验证：中和后连续存活 **uptime 1165s+**（19 分钟）无重启。
- **console22/console23（当前镜像里的服务脚本）**：console22（`tools/r1060_console22.sh`）删掉了自己的
  定时器并把 UART 成功判定改成"再存活 5s"；**console23（`tools/r1070_console23.sh`，当前镜像
  `/system/bin/ohos_hdcsetup.sh`）再加 supervisor**：每 15s 检查 hdcd 线程数，线程掉（说明 UART
  read/write 线程死了，典型是 usbipd 中途掉 attach）或进程没了就 `kill -9` 并重新走 bring-up，
  所以**晚接 USB 也能自愈**。gadget 只在启动时建一次（`rm -rf` 绑定中的 gadget 会崩内核）。
- **当前 cache 镜像 sha256**：`f67787e76f0529feba2ef695567129094dbb1fea009ad1e425e4eb609f9b60c4`
  （`tools/r1071_imgedit_console23.sh` 装入后；boot 分区是 `dump_img/boot-ohos-violet-v50.img`）。
- **刷镜像 + 重启 + 早接 一条龙**：`tools/r1074_flash23.ps1`（假设设备已在 fastboot：attach → 
  `fastboot flash cache` → `fastboot reboot` → gadget 一出现就 attach → `r949_fix_tty.sh` →
  `hdc tconn` → 输出就绪耗时 → 可选 soak）；`tools/r1075_wait_flash23.ps1` 是"等用户按键进 fastboot
  再自动跑 r1074"的守护脚本；`tools/r1080_reboot_ohos.ps1` 是"设备已在 fastboot、只想重启进 OHOS
  并立刻取证"的脚本。
- **实测（console23 首次上机）**：19:18:47 `flash cache OKAY` + `fastboot reboot` → 19:19:31 gadget
  → 19:19:36 两个 ttyACM → 19:19:41 **hdc 就绪（gadget+10s）**，`uid=0(root)`、145 进程；
  设备日志 `/data/console23.log`：`attempt=1 UART_STABLE uptime=50.81 pid=725 fd=[/dev/ttyGS1]`、
  `supervisor start pid=725 threads=6`。
- **★ supervisor 首次自愈实测（这是它存在的理由）**：同一次 boot 到 uptime≈141s 时 UART 读线程真的会死
  （此前 console22 那轮的"2 分钟后 hdc 掉线"就是这个，不是 usbipd 的问题）：
  `supervisor: threads 24 -> 23 (uart thread died) uptime=141.22 -> restart hdcd` →
  `attempt=1 UART_STABLE uptime=149.74 pid=1154 fd=[/dev/ttyGS1]` → 之后
  `hdc list targets` 仍是 `/dev/ttyUSB0`、`hdc shell id` 仍是 root，**用户无感**。
  自愈耗时约 8s。⇒ **supervisor 判据（线程数下降）已验证有效**，不需要更复杂的方案。
- **同轮自清洁验证**：`/data/ohos_clean.log` = `snapshot bytes=345905` /
  `killed pid 169 (fd3 -> /cust/cust_variant)` / `=== clean done size=2 ===`；
  `wc -c /cust/cust_variant` = **2**。
- **连续稳定性（console23 soak，决定性）**：`tools/r1081_watch.sh` 每 30s 一轮共 **30 轮**
  （19:23:55–19:38:59），uptime **65.87 → 940.11s**，`hdc list targets` **每轮都是 `/dev/ttyUSB0`**，
  已越过旧版 637s 自重启点；soak 后复核 `uptime 1014.14s`、`ps -A` 125 进程、`uid=0(root)`、
  `/cust/cust_variant` = 2 字节，supervisor 全程只触发过 1 次（uptime 141s）。
- **console22 的另一处改进**：判定 UART 成功要"fd 再存活 5s"，可识别"假活"（host 开端口太晚时
  fd 在但 read 线程已死）并自动重试。实测日志：`outer=1 attempt=1 not_alive ... fds=[]` →
  `outer=1 attempt=2 UART_STABLE uptime=55.31 pid=846 fd=[/dev/ttyGS1]`（host 在 uptime≈50 开端口，
  hdc 在 gadget+11s 就绪）。
- **改镜像的办法（需要一次手动 fastboot）**：`音量下+电源` 进 fastboot → host 侧
  `usbipd attach --wsl --busid 2-1` → `wsl -d Ubuntu-22.04 fastboot flash cache /root/osys_work.img`
  → `fastboot reboot`（boot 分区里已是 OHOS，会直接进 OHOS）。
- **toybox 小坑**：`grep` 读 `/data/console21.log` 会报 `grep: (standard input): Invalid argument`，
  用 `cat | tail`；`ls /dev/block/by-name` 在 OHOS 里不存在（ueventd 只建了 fstab 里列的节点）。
- **实测时间线（2026-11-20）**：16:39:02 `flash boot OKAY` → 16:39:48 gadget（power-on+46s）→
  16:40:05 hdc root shell（power-on+63s）；16:54:31 定时器 crash → 16:55:16 设备**自己**回到 OHOS（standalone 重启验证通过）；
  17:16:11 又一次定时器 crash → 17:16:52 gadget → **17:17:04 hdc 就绪（gadget+12s）**；
  17:19:20 kill 掉 `timer_pid=918`；17:19–17:26 uptime 206→568s 连续 10 轮健康（`/dev/ttyUSB0` 稳定、`/cust/cust_variant` = 2 字节、UDC 一直 `configured`）。
- **代价**：boot 分区被改 ⇒ 手机不再进 Android；要恢复必须能进 fastboot（音量下+电源）。
  其它分区（system/vendor/userdata）未动，cache(p83) 是 OHOS 的 mini system。

## 【19. 待办 / 已知缺口（2026-11-20 19:20 更新）】
- ✅ 已完成：init 第二阶段全跑通、核心 SA 常驻、root shell（hdc shell + CDC-ACM 控制台）、
  hdc 文件传输 MB/s 级、`/cust` 自清洁、**脱机启动**、**去掉 600s 自重启（真凶 `ohosprobe.sh`）**、
  **console23 hdcd supervisor（晚接 USB / UART 线程死亡都能自愈，实测自愈 8s）**、
  **940s 连续 soak 通过（hdc 全程在线）**。
- ⚠️ 未做（按价值排序）：
  1. ~~镜像级修复~~ 已做（console23 + 中和 probe + 自清洁 sleep 48，镜像 sha
     `f67787e7…`）。剩下可选的加固：把 console23 的 supervisor 判据从"线程数"换成"最近是否受过
     host 心跳"，因为线程数在 fd 假活时未必变化（本轮 usbipd 中途掉线后仍出现 `targets=[Empty]`）。
  2. softbus_server SIGABRT（CFI hash 不匹配，QEMU-min 构建自带，非 critical）——不改。
  3. watchdog_service 每 10s exit 1（DTB compatible 是 `qcom,msm-watchdog`，主线 `qcom-wdt.c` 不匹配，
     且缺 clock）——要改 DTB + 驱动，暂不做。
  4. 第二路 ACM 只有 device→host 单向（只用于日志镜像）——不影响 hdc。
  5. 没有 UI / appspawn / Ark 框架（QEMU-min 产品没有图形栈），属于另一条大工程。

## 【20. 点屏（内核 console 显示到手机屏）：软件链路全通，面板仍黑 —— 2026-11-20 20:36 实测】

### 20.1 结论一句话
**fbcon → DRM → DPU → DSI video streaming → WLED 背光 全线工作**（modeset 1080x2340@60、
crtc enable=1、DSI STREAMING、backlight 0→2048），但**面板不出任何图像**（用户目视：屏幕亮、
只有背光、无文字）。这与旧显示线（`D:\trae\ophm` R351–R483）的未解状态完全一致 ⇒ **不是本线新问题，
是继承下来的面板点亮难题**。

### 20.2 本线做的改动（可复用）
- 内核动画开关（`tools/r1101_kernel_fbcon.sh`）：
  `scripts/config --enable DRM_FBDEV_EMULATION --enable FRAMEBUFFER_CONSOLE
   --disable FRAMEBUFFER_CONSOLE_DEFERRED_TAKEOVER --enable FB_CORE` + `olddefconfig` + `make Image`。
  注意 `CONFIG_FB` 仍可不设（`FB_CORE` 就够）；`CONFIG_VT`/`VT_CONSOLE`/`DRM_KMS_HELPER` 本来就 =y。
  产物 Image 18,083,848B sha256 `924b0552…`，内核 **#343**。
- 打包：`tools/r1102_build_v51.sh`（复用 v50 ramdisk + `violet_r357.dtb`）→
  `dump_img/boot-ohos-violet-v51.img` 11,874,304B sha256 `898d78b3…`。
- 试跑：`tools/r1103_boot_v51.ps1`（`fastboot boot`，不写分区）；
  gadget boot+43s、hdc 就绪 gadget+11s。取证脚本 r1104/r1105/r1106/r1107，pstore 收割 r1108。

### 20.3 关键运行态证据（`dump_ohos/r1108_pstore.txt`，307,287B / 3047 行）
- `[3.161113] Console: switching to colour frame buffer device 135x146`
  → `[3.181130] msm_dpu … [drm] fb0: msmdrmfb frame buffer device`（fbcon 确实接管 console）。
- `/sys/kernel/debug/dri/0/state`：plane-0 `fb=64 allocated by = [fbcon]`、`XR24`、`1080x2340`、
  pitch 4352、`crtc[63] enable=1 active=1`、`mode "1080x2340": 60 183257 …`、`connector DSI-1`。
- 面板上电/复位/初始化全 ret=0：`R429_SET vddpos=5500000 / vddneg=5500000`、`R419_PWREN`、
  `R437_RESET`、`R410_RESX`、`R435_CMD_INIT`、`R453_MODE video=1` ⇒ **命令都发出去了**；
  但 **`R397_PANEL shenchao id_ret=0 id=0x00`**（读面板 ID 恒 0x00，旧线同样现象）。
- DSI 视频引擎：`R433_VID -> STREAMING`、`R440_LANE lanes=00001f00 rdy=2f`、
  `R393_CLKST byte=137442750 pixel=183257000`（与原厂 137,442,960/183,257,280 只差 ≤210Hz）。
- DPU：`R372_KICK play=1..4`、`R373_ENABLES modeset=1 active=1`。
- 树里**强制开了 DSI 测试图案**（`dsi_host.c:2882-2928` 的 `R420_TPG_EN on`，注释写明用于
  "把 panel-init 失败与 MDP 像素失败分开"）⇒ 连测试图案都不显示，说明问题在面板/PHY 收端，
  **不是 DPU 像素或 DRM 客户端问题**。
- 背光可开：`echo 2048 > /sys/class/backlight/backlight/brightness` →
  `R422_WLED status br=2048`，屏幕真的亮（但无图）。

### 20.4 已被否证、不要再重复的路线（来自旧线 `doc/HANDOFF.md`，权威）
- `PLL_ICP_SET` 0x24→0x3f（R469，用户目视否证；commit/stable 都读回 0x3f、ready=0x2f）。
- lane map / swap（R438 穷举 `DLN_SWAP_SEL` 0–7 全无应答；原厂 0xb0 从未采集过）。
- DCS read / RDBK / BTA、clock lane、LP-11/reset、LCDB/LAB/IBB、时钟分频（实测差 ≤210Hz）、
  `io_offset=4` 偏移（已复核一致）、`ERR_INT_MASK0`（只是中断屏蔽）。
- vendor 命令 DMA 调度（R477：点亮阶段不参与，两方等价）。
- bootloader/dtbo 侧（R483 前已排除 abl/xbl/dtbo）。
- ⇒ 规矩：**没有新的"可区分运行态证据"就不要造推测性补丁**。

### 20.5 若要继续，只有这些"没走过的组合"值得试
1. 用原厂 DTB 的 panel 初始化表 + 我们只做 DPU/DSI 搬运（不改 sequence 语义），看 DCS id 是否变非 0。
2. 给 DSI 读加 BTA 强制 + 重试，确认 id=0x00 到底是"面板没回应"还是"读通道本身不工作"。
3. 直接读面板 reset/供电 GPIO 的 `gpioinfo`/pinctrl 状态与 vendor 亮屏时对比（未做过该对比）。

### 20.6 实用副产品
- 开 fbcon 的**不影响**脱机启动与 hdc：v51 那次 hdc 就绪 gadget+11s、系统正常跑到用户态。
- 但要看见"字"仍需要面板工作；在那之前屏幕只有背光。
- 想自刷内核进 boot 分区：OHOS 里 `dd if=/data/newboot.img of=/dev/mmcblk0p76`（p76=OHOS boot，
  p77=stock boot），不必每次都按键进 fastboot（风险：新内核起不来仍需按键）。

---

## 21. ★点屏已成功：手机屏幕现在是可读的内核控制台（2026-11-21 07:25）

**结论一句话**：不需要修 DPU/DSI —— ABL 一直把 splash 缓冲扫描到屏上；我们在内核里用 `__va()` 直接写那块缓冲并用 `register_console()` 把 printk 画上去，**屏幕上就能看到带时间戳的内核日志**（用户目视确认）。

### 21.1 关键事实链（全部实测）
1. **ABL 的 splash 缓冲 = 物理 `0x9c000000`，1080×2340，行宽 4320 字节（=1080×4，无 padding）**。
   - 行宽写成 4352（1088 像素对齐）会让每行错 32 字节 ⇒ 字被拉成斜条纹/乱码（D023 的"乱码"就是这么来的，D024 改 4320 后立刻正常）。
2. **不能 `ioremap()` / `memremap()` 这块内存**：arm64 拒绝映射 RAM
   （`WARNING at arch/arm64/mm/ioremap.c:16`、`memremap attempted on ram 0x000000009c000000`）。
   ⇒ 必须用内核线性映射 `__va(0x9c000000)`，并在每次绘制后 `dcache_clean_inval_poc(start, end)`。
3. **fbcon 不可用**：D019（`console=tty0`）、D020、D021（补 `screen_buffer`/`check_var`/`set_par`）三次验证，
   `vtcon1 bind=1`、`fb0/state=0` 一切正常但缓冲始终全 0、dmesg 无 `fbcon:` 行。
   ⇒ 自己用内核 `font_vga_8x16`（`CONFIG_FONT_8x16=y`）+ `register_console()` 是可靠路线。
4. **appended DTB 会被忽略**：`fastboot boot` 时 ABL 用自己传给内核的 DT，往 kernel 段尾部拼 DTB 无效
   （D013 的 `simple-framebuffer` 节点因此没生效）。

### 21.2 驱动实现（`drivers/char/d014_paint.c`，`drivers/char/Makefile:47` `obj-y += d014_paint.o`）
- `info->screen_base = (void __iomem *)__va(0x9c000000)`、`fix.line_length = 4320`、`var` 1080x2340 bpp32 XRGB。
- 自绘：`font_vga_8x16` + 2 倍放大（单元格 16×32、67 列 × 30 行），整屏清黑后从 y=100 开始画。
- 控制台：`struct console d025_console = { .name="d025fb", .write=d025_console_write, .flags=CON_PRINTBUFFER|CON_ENABLED }`
  + init 里 `register_console()`（**6.6 的 `struct console` 没有 `.index`**，别写）。
- 用户态接口：`echo "text" > /proc/d017fb_draw` 即时上屏。
- 编译要点：需要 `#include <linux/font.h>`、`<linux/console.h>`、`<generated/utsrelease.h>`、`<asm/cacheflush.h>`；
  本树 `cfb_*` 是隐藏符号（`FB_CFB_*` 无 prompt），三个 blit 必须自己实现。

### 21.3 现成产物（可直接刷）
| 项目 | 值 |
|---|---|
| 内核 Image | 17,154,056B sha256 `b060db17a01c01a3de1b9b239d20e47148b7a91943d08a7016a6ad408d4524fd`（`#368`） |
| boot 镜像 | `D:\trae\hm\dump_img\boot-ohos-violet-v75-d025.img` 11,513,856B sha256 `ec0cf5d6a602088a9851a18c3bbb36025ee2a51693054e1096f97aa5ba47f9f8` |
| 已刷入位置 | p76（boot 分区）——**开机即生效**，不需要每次 `fastboot boot` |
| 刷法（免按键） | 设备内 `cat /data/boot75.img > /dev/mmcblk0p76` 然后 `echo b > /proc/sysrq-trigger` |
| 刷法（fastboot） | `fastboot flash boot boot-ohos-violet-v75-d025.img` |

### 21.4 构建命令
```bash
# 驱动在树内直接编（无需 dtb 改动）
cd /root/ohos50/.../kernel/linux/linux-6.6 && make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j16 Image
# 打包（FDT 仍用 violet_r357.dtb，mkbootimg 在 Trae-CN 目录）
wsl -d Ubuntu-22.04 bash /mnt/d/trae/hm/tools/d244_build25.sh
```

### 21.5 已确认的边界与后续可做项
- 屏幕内容只在**内核态**可控；OHOS 用户态的 UI（Ark/图形栈）不走这条路（那是另一条线，需要真正的 DPU/DSI modeset）。
- 屏幕日志在**冷启动时**由 `CON_PRINTBUFFER` 回放；之后运行期 printk 也会实时追加（受 `dmesg` 限流影响）。
- 可继续打磨的点：滚动方式（现在是整屏重绘 30 行）、把 `dmesg` 尾 N 行周期性重绘、字号/颜色、日志级别过滤。
- 实验全过程记录在 `D:\trae\hm\disp2\DISPLAY_EXPERIMENT_LOG.md`（D001–D025，含每版 Image/boot 的 sha256 与用户目视结果）。

### 21.6 D026：底部实时状态栏（2026-11-21 已验证）

在 §21.2 的驱动上加了两件事（源码见 `disp2/d026_patch.py`）：
1. **滚动修正**：`d025_emit_line()` 检测到环形缓冲滚动时整屏重绘，否则只画新增行（避免滚动后残影）。
2. **状态栏**：delayed work 每 5s 在最后两行画 `up <秒>  mem <空闲>/<总>MB`（`si_meminfo` + `jiffies_64/HZ`）。

产物：`dump_img/boot-ohos-violet-v76-d026.img`，11,513,856B，sha256 `52a931a4379b95fbb5bd3d984c98359428848409dfeeab37f63d311eaece6e0a`
（内核 Image sha256 `1f0ff6bf…`）——**已刷入 p76，开机即生效**，用户目视确认"日志在滚 + 底部有 up/mem 状态行"。

注意：刷这一版之后，设备侧串口 shell 只回心跳不回显（`C27_BEACON` 有、命令没反应），
这是 cache 里 console27 脚本的通道问题，不是内核问题；如要继续，先换 console28 并重刷 cache（需一次按键进 fastboot）。


### 21.7 通道：console32 + hdc（2026-11-21 稳定版）

- cache p83 里的 `/system/bin/ohos_hdcsetup.sh` = `D:\trae\hm\disp2\console32.sh`（2918B，md5 `b13be027e607126ec919ee816ec4d502`）：
  gadget **逐字照抄 console27**（少一个 `configs/c.1/strings/0x409/configuration` 就会 bind 失败、整机 USB 消失）；
  通道 A = `acm.GS0`（`port_num=1` → `/dev/ttyGS1`）跑 `sh -i`；通道 B = `acm.GS1`（`port_num=2` → `/dev/ttyGS2`）
  `ln -sf` 到 `/dev/ttyS4` 给 hdcd；hdcd **只在没有进程占用该 tty 时才重启**（每 8s 强杀会让 hdc 会话活不过 8s）。
- 热更新：`mount -o remount,rw /` 可用 ⇒ `hdc shell 'mount -o remount,rw /'` + `hdc file send 新脚本 /system/bin/ohos_hdcsetup.sh` + `echo b > /proc/sysrq-trigger` 即生效，**不需要 fastboot**。
- 主机侧最稳的串口工具：`D:\trae\hm\tools\d275_linecon2.py`（raw termios + TIOCMBIS 置 DTR/RTS + 逐行发送 + 读回）。
- hdc 恢复配方：`setsid cat /dev/ttyACM1 > /tmp/rx &`（保持端口打开）→ `pkill -9 -x hdc` → `ln -sf /dev/ttyACM1 /dev/ttyUSB0` → `hdc -m` → `tconn /dev/ttyUSB0`。
- **USB 整体消失时先拔插一次线**（2026-11-21 13:01 实测立刻恢复，比按 fastboot 键快）。

### 21.8 屏上日志系统（D025–D030）

| 版本 | 能力 | 产物 |
|---|---|---|
| D025 | 注册 `struct console`，把 printk 画到屏（8x16 字模、双倍、30 行） | `boot-ohos-violet-v75-d025.img` |
| D026 | 滚动时整屏重绘 + 底部 `up/mem` 状态栏 | `…v76-d026.img` |
| D027 | 按 printk 级别着色：错误红、警告琥珀、信息灰白 | `…v77-d027.img` |
| D028 | `/proc/d017fb_level`（0–8）日志级别阈值 | `…v78-d028.img` |
| D029 | `/proc/d017fb_pause`（1=冻结屏幕便于阅读） | `…v79-d029.img` |
| D030 | 文字区从 30 行半屏 → **73 行满屏**（`D023_Y0=0`、`D022_ROWS=73`） | `…v80-d030.img` |
| D031 | 三分区：61 行内核日志 + 1 行状态栏 + 11 行用户区（`/proc/d017fb_uline`） | `…v81-d031.img` |
| D032 | 修 `d022_draw_row_c()` 行号上界（原来 ≥61 行全被丢弃，底部永远黑） | `…v82-d032.img` |
| D033 | cache 脚本开机自动 `hilog -L W,E,F` → 底部用户区 | console33（cache p83） |
| D034 | 用户区只重绘变动行（整块重绘会把 dwc3 拖到超时、USB 整个消失） | `…v83-d034.img` |

当前 p76 里是 D030（内核 `#373`），开机即满屏彩色内核日志。运行时接口：
`echo "text" > /proc/d017fb_draw`（手动画一行）、`echo 4 > /proc/d017fb_level`（只留警告+错误）、`echo 1 > /proc/d017fb_pause`（冻结）。

**自刷纪律（血泪）**：`hdc file send` 可能中途断链而留下截断文件；
必须"远端 `md5sum` 与本地一致 → 才 `cat > /dev/mmcblk0p76` → 再 `head -c <size>` 回读比对"，
否则会把坏镜像写进 boot 分区（会直接落到 fastboot，用 `fastboot flash boot 好镜像` 即可救回）。

**性能纪律（2026-11-21 实测）**：`/proc/d017fb_uline` 早期实现每次写入都重绘整块 11 行
（737 次字形绘制 + cache flush ≈ 毫秒级关中断），hilog 每秒 3 行就足以让 dwc3 枚举超时
⇒ **gadget 建不起来、USB 从 Windows 彻底消失**（拔插/软重启都无效，只能靠按键进 fastboot 救）。
D034 改成"只画变化的那一行"后，USB 开机即可自己枚举。凡是在 `proc_write`/printk 路径里绘制的代码，都要守住这条。

## 22. D039 交付与主线 C 收线（2026-11-21 当日后半段）

- D035：延迟渲染重构（历史环 244 行 + workqueue 30ms 合并，`printk` 路径零像素写）——修掉"console 重绘把 dwc3 拖超时导致 USB 掉线"的根本原因。
- D036：翻页 `/proc/d017fb_page`、`up` 改 `ktime_get_boottime_seconds()`、page 增加 `drawn_top` 字段。
- D037：触摸驱动内置（早 probe 无事件，因芯片未进入扫描态）。
- D038：30s 晚初始化后触摸出点（`bootloader_reset → check_fw_reset_state(REK) → get_fw_info`）。
- D039：晚初始化提前到 5s（带重试）、清理诊断日志、触摸坐标镜像到底部蓝字带 ⇒ 交付版 `v88-d039`。
- 主线 C（C001–C004）：重开 DRM_MSM 复现 v51 基线；定位 DSI 起不来的真因 = `mdss_mdp` 的 `iommus` 无对应驱动（本树无 `qcom,qsmmu-v500`）→ MDSS 被 deferred_probe 超时拖住、DSI 错过 irq domain；C004 用"boot DTB 删 mdss/dpu 两行 iommus + panel backlight 可选"让 DRM/DPU/DSI 全链路跑通（`R433_VID -> STREAMING`、`R418_REON ret=0`、`msmdrmfb` 出现、plane-0 在扫描），但 `fbfill` 把 `/dev/fb1` 填全白后面板仍只有背光 ⇒ 墙在面板/DSI 物理层，按止损规则收线。证据镜像 `boot-ohos-violet-v95-c004.img`。
- 回归（D041）：冷启动 ×3 全通过（gadget ~40s、触摸 5.9s reinit ret=0、62–64s 完成）；panic 自检红屏 + 10s 自动重启通过。
- 移交索引：`release/HANDOFF_OHOS_VIOLET.md`（硬件事实、产物 sha256、重建/刷机/验证、已否证路线、操作纪律）。
