# 新任务提示词：把 OHOS + 自绘显示内核推进到"可用信息终端"

> 把下面整段内容作为新任务的说明发给我（或直接说"按 NEXT_TASK_PROMPT.md 执行"）。
> 这是一个本地实验项目，不是产品代码，允许大胆实验，但**每一步都必须有证据**。

---

## 0. 一句话现状

小米 Redmi Note 7 Pro（violet / SM6150）上，**OpenHarmony 5.0.3 用户态已经跑起来并可用 root 交互**，
并且我们自写的极简 framebuffer 驱动**已经把手机屏幕变成了内核控制台**（61 行彩色内核日志 + 绿色状态栏 + 11 行 hilog 实时滚屏）。
尚未解决的是「正统图形栈」（DPU/DSI 重新初始化后黑屏）与「触摸交互」。

## 1. 硬件与分区事实（已验证，不要重新猜）

| 项 | 值 |
|---|---|
| 设备 | Xiaomi Redmi Note 7 Pro，代号 **violet**，SoC SM6150（atoll 平台），屏 1080x2340 NT36672A |
| bootloader | 已解锁（`ro.boot.flash.locked=0`、`verifiedbootstate=orange`），单槽（无 `current-slot`） |
| boot 分区 | **p76** = 我们的 OHOS boot（cmdline `ignore_loglevel loglevel=8 panic=10 kpti=off …`）；**p77** = stock boot（cmdline 含 `video=vfb:640x400,bpp=32`） |
| cache 分区 | **p83**（262144KB），装的是 **OHOS mini system**（ext4），即 OHOS 的 `/` |
| 其它分区 | system / vendor / userdata / dtbo 全部保持 stock Android，不要动 |
| 进 fastboot | **只能长按 音量下+电源 ~10s**（OHOS 里无法软件进 fastboot；toybox `reboot` 不带 reason） |
| 回 Android | `fastboot flash boot <stock boot.img>` → reboot；stock boot 在 `dump_img\stock\violet_images_9.5.23_20190523.0000.00_9.0_cn\images\boot.img`（sha256 `C0F2BF1BFB79EDDE9C7F9DD03AA3A686CDE6853ED036C3CC84847C6DD70E49E4`） |

## 2. 环境（本机）

- WSL 发行版 `Ubuntu-22.04`；**所有多命令/含管道的 shell 一律写成 `D:\trae\hm\tools\*.sh` 再 `wsl -d Ubuntu-22.04 bash /mnt/d/trae/hm/tools/x.sh` 执行**（PowerShell 会展开 `$()`、`|`、`$_`，直接拼 `bash -c` 必炸）。
- 本机**没有 `pwsh` 命令**，后台跑 PowerShell 脚本用 `powershell -NoProfile -ExecutionPolicy Bypass -File …`。
- Windows 侧：`fastboot`、`adb`、`usbipd`；WSL 侧：`fastboot`（通过 usbipd 转发的设备）、`/root/hdc_host/hdc`（x86-64，`Ver: 3.1.0e`，需 `LD_LIBRARY_PATH=/root/hdc_host`）。
- 内核树：`/root/ohos50/OpenHarmony-v5.0.3-Release/OpenHarmony/kernel/linux/linux-6.6`（= `$K`）。
  构建：`cd $K && make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j16 Image`
- 打包 boot（必须用下面这套，**FDT 是厂商 DTB，不是内核树里编译的**）：
  - FDT：`/mnt/c/Users/wangxi/Documents/Trae-CN/temp_20261108_01/port/out/violet_r357.dtb`（689,471B）
  - ramdisk：`dump_img/ramdisk-ohos-violet-v50.img`（4,126,894B）
  - `gzip -9 arch/arm64/boot/Image` → `cat Image.gz <FDT> > kseg` → `python3 /mnt/c/Users/wangxi/Documents/Trae-CN/temp_20261108_01/tools/mkbootimg.py --kernel kseg --ramdisk <ramdisk> --output out.img --header-version 1 --cmdline "<见下>"`
  - cmdline：`ignore_loglevel loglevel=8 panic=10 kpti=off printk.devkmsg=on printk.threaded=0 keep_bootcon fw_devlink=off deferred_probe_timeout=2 clk_ignore_unused pd_ignore_unused androidboot.hardware=qcom androidboot.usbcontroller=a600000.dwc3 ohos.boot.hardware=violet ohos.boot.sn=OHOSVIOLET01 log_buf_len=4M`
  - 现成脚本：`D:\trae\hm\tools\d331_pack34.sh`（改镜像名/输出名即可复用）

## 3. 当前可达产物（不要重新造）

| 产物 | 路径 | 校验 |
|---|---|---|
| **当前最佳 boot** | `dump_img/boot-ohos-violet-v83-d034.img` | 11,513,856B，sha256 `7579b5e7582fc9ccb3bf1d00d9b9f90ec771e1bc196bac9547848713819b1dc4`，md5 `9e8c032e…` |
| 对应内核 Image | `$K/arch/arm64/boot/Image` | sha256 `123c2fff184f27416aa0f4fe3892a4da1504a1e95e0c345438b6f9d420fa5c56` |
| 屏驱动源码 | `$K/drivers/char/d014_paint.c`（+`drivers/char/Makefile:47 obj-y += d014_paint.o`） | 自写 fbdev + printk console + 三分区 |
| 补丁生成器 | `D:\trae\hm\disp2\d0NN_patch.py`（D001–D034 全套，每个都能从 v50 基线重放） | 每轮一个 |
| 实验记录 | `D:\trae\hm\disp2\DISPLAY_EXPERIMENT_LOG.md`（472 行，D001–D034） |
| 主交接文档 | `D:\trae\hm\doc\NEXT_PROMPT_OHOS_RUNTIME.md`（733 行，§1–§21） |
| 结项报告 | `D:\trae\hm\dump_ohos\REPORT_FINAL_OHOS_ON_VIOLET.md` |

## 4. 已打通的四条"生命线"（务必先用它们，再谈新功能）

### 4.1 只内存启动（最安全，验证内核首选）
```
powershell -NoProfile -ExecutionPolicy Bypass -File D:\trae\hm\tools\d017_boot_v52.ps1 -Image <boot.img>
```
等 fastboot（脚本会轮询 `18d1:d00d`）→ `usbipd attach --wsl` → `fastboot boot <img>` → gadget 出现即 attach → 等 `/dev/ttyACM*`。

### 4.2 OHOS 内自刷 boot 分区（免按键，日常主力）
```
hdc file send <boot.img> /data/boot.img        # 3.0–3.6 MB/s
hdc shell 'md5sum /data/boot.img'              # 与本地比对
hdc shell 'cat /data/boot.img > /dev/mmcblk0p76'
hdc shell 'head -c <size> /dev/mmcblk0p76 | md5sum'   # 回读校验
hdc shell 'echo b > /proc/sysrq-trigger'        # 干净重启
```
**安全脚本**：`D:\trae\hm\tools\d318_selflash_safe.sh`（远端 md5 ≠ 本地就拒写；写完回读再 reboot；最多 3 次传输）。
⚠️ 血泪教训：曾因 hdc 中途断链导致 `cat` 写入**截断镜像**，设备变砖到只能按键进 fastboot —— **永远用安全脚本，永远回读校验**。

### 4.3 hdc 通道（CDC-ACM 上的 UART 模式，2–3 MB/s）
设备侧准备（console 上执行）：杀 fd0/1/2 指向 `/dev/ttyGS2` 的进程 → `pkill -9 hdcd` → `ln -sf /dev/ttyGS2 /dev/ttyS4` →
`param set const.security.developermode.state true` → `touch /data/hdc_on`（脚本 `tools\d169_prep.sh`）。
主机侧：`setsid cat /dev/ttyACM1 > /tmp/rx &`（**保持端口打开是成功率关键**）→ `pkill -9 -x hdc` →
`ln -sf /dev/ttyACM1 /dev/ttyUSB0` → `setsid ./hdc -m` → 每 4s `tconn /dev/ttyUSB0`（脚本 `tools\d170_hdc.sh`，通常 try1/2 成功）。
- hdc 连不上的真相：**设备侧 hdcd 因"host 未打开端口时 read 返回 0"会停掉整个 UART**，必须"hdcd 反复重启 × host 保持端口打开"才有交集。
- `hdcd` 无参启动 = USB+UART 都开；带 `-u` 只开 USB（`-i` 是上游 getopt bug，不认）。

### 4.4 串口控制台 + 交互 shell
```
python3 /mnt/d/trae/hm/tools/d275_linecon2.py /dev/ttyACM0 "" "cat /proc/uptime" "ls /sys/class/graphics"
```
（raw termios + 置 DTR/RTS + 逐行发送 + 读回；`sh -i` 首字符偶尔被吞，第一行留空。）

## 5. 点屏的最终答案（别再从 DPU/DSI 入手重复踩坑）

**结论**：不要重新初始化 DPU/DSI。ABL 在 `fastboot boot` 时已经把 DSI/MDP 配好、并**一直扫描物理内存 0x9c000000 上的 splash 缓冲**。
我们只要往那块内存写像素，屏幕就会变。之前"黑屏"全部是"我们重新初始化显示链路把它弄坏了"造成的。

关键事实链：
1. splash 缓冲 = **物理 `0x9c000000`**，1080x2340，**行宽 `4320`**（= 1080×4，**不是** 4352；写 4352 会出现斜条纹乱码）。
2. **`ioremap()` 和 `memremap()` 都被 arm64 拒绝**（`arch/arm64/mm/ioremap.c:16` / `kernel/iomem.c:104`，因为那是线性映射的 RAM）⇒ 必须用 **`__va(0x9c000000)`** 直接写线性映射。
3. 写完必须 **`dcache_clean_inval_poc(start, end)`** 刷 cache，否则显示引擎看不到。
4. `fbcon` 挂不上（D019–D021 三次否证）⇒ **不要指望 fbcon**，自己用 `font_vga_8x16` 画字（`CONFIG_FONT_8x16=y`）。
5. **appended DTB 被忽略**：`fastboot boot` 时 ABL 自己传 DT，我们拼进 kernel 段的 DTB 不生效（`/proc/device-tree` 里看不到自定义节点）。想改 DT 只能改 boot 分区的 dtb 或走 stock dtbo，成本高。
6. 显示栈（msm DRM/DSI/DPU）**本身是好的**，但重新初始化后 `DSI FIFO` 同时溢出+下溢、4 条数据 lane 恒在 LP-11、PP 块寄存器全 0（D003–D011）⇒ 走 DPU/DSI 出图是另一个未解课题（见第 8 节 C 路线）。

屏驱动现状（`d014_paint.c`）：
- fbdev：`fb0`，`screen_base = __va(0x9c000000)`，XRGB8888，`line_length 4320`（注意 D022 时代曾用 4352，D024 起改正）
- printk 控制台：`register_console()`，按 `\001<level>` 前缀着色（0–3 红 `0xFFFF5050`、4 琥珀 `0xFFFFE040`、5/6 灰 `0xFFE0E0E0`）
- 三分区：61 行内核日志 + 1 行绿色状态栏（`up/mem/rows`，每 5s）+ 11 行浅蓝用户区
- 运行时接口：`/proc/d017fb_draw`（手动画一行）、`/proc/d017fb_level`（0–8 阈值，`echo 4 >` 只看 WARN 及以上）、`/proc/d017fb_pause`（1=冻结）、`/proc/d017fb_uline`（用户区写一行）

## 6. 绝对纪律（每条都是踩过的坑）

1. **`proc_write` / printk 路径里只画变化的那一行**。曾经每次写入重绘 11 行（737 次字形绘制+cache flush）→ dwc3 中断超时 → **USB 从 Windows 彻底消失、gadget 建不起来**（拔插/软重启都没用，只能按键进 fastboot）。
2. **不要盲扫 MDP 寄存器空间**。D010 扫 `0x9c…` 起始 MDP 区直接 `synchronous external abort` 内核 panic。只读已知有效偏移。
3. **不要 `rm -rf` 一个还 bound 的 configfs gadget**（会崩）。gadget 想改配置：先 `echo "" > $G/UDC` 解绑 → 改 → 再绑。
4. **gadget 创建必须逐字照抄已验证可用的脚本**（console27/console32）：漏一个 `configs/c.1/strings/0x409/configuration` 就会 bind 失败、整机 USB 消失。
5. **不要碰 `/sys/kernel/debug/gpio`**（读它就 `synchronous external abort` panic）。
6. **不要注入 `libfwmark_client.z.so`**（历史上注入后 7s 必 panic `Attempted to kill init`）。
7. **不要 `cat /cust/cust_variant`**（里面是 1MB+ 的 boot 日志，会把串口/hdc 刷死；只看 `wc -c`）。
8. 操作设备前先 `job_list()` 清理 **stale 后台作业** —— 它们会偷 `usbipd attach` / `fastboot reboot`，导致"attach 成功但看不到设备"。
9. `usbipd list` 解析 busid 用 `^\s*(\d+-\d+(?:\.\d+)*)\s+18d1:d00d`，别用 `-split` 取第 2 段。
10. `/cust/cust_variant` 每次 OHOS 启动会被 ramdisk wrapper 追加日志，镜像里的 `ohos_clean` 服务（`sleep 48`）会收敛成 2 字节 `cn`；**收尾时要把 `/cust` 恢复干净**。
11. 任何"看屏幕"的结论**必须问用户**（我无法截图）；问之前先确认设备确实在跑我们的内核（`cat /proc/version`、`/sys/class/graphics`）。

## 7. 可选主线（四条都给了入口，按需选一条或按顺序做）

### A. 屏上日志面板完善（成本最低，收益直接）
- 目标：让屏幕成为能用的调试面板 —— 只看 WARN/ERROR、能暂停、能翻页、能手动刷屏、状态栏信息更全。
- 入口：`$K/drivers/char/d014_paint.c`、`/proc/d017fb_*` 四个接口、`D:\trae\hm\disp2\d034_patch.py`（最近一版）。
- 具体可做：①加"翻页"（浏览历史环形缓冲，需要扩缓冲到 200+ 行）；②状态栏加网络/USB/服务数（`nr_threads` 在该树头文件不可见，需 `for_each_process` 计数）；③panic/oops 时整屏红底强提示；④把 `hilog` 馈流的级别也做成 proc 接口（现在是脚本写死 `-L W,E,F`）。
- 验收：用户目视确认功能，且 **USB 在长时间运行后仍然在线**（守纪律 1）。

### B. 触摸交互
- 目标：接 NT36672A 的触摸（novatek），屏幕可点选/滑动翻页/切过滤级别。
- 已知：内核树里已有 `drivers/input/touchscreen/novatek-nvt-ts.c`（实验树改过）；DTB 里触摸节点在 `violet_r357.dtb`（`/mnt/.../violet_r357.dts` 里搜 `novatek`/`nvt`）。
- 风险：触摸走 I2C，而我们**没有改 DT 的能力**（appended DTB 被忽略）⇒ 先确认 live DT 里触摸节点存在（`/proc/device-tree`），再决定是写驱动还是写用户态 /dev/i2c 客户端。
- 验收：`/dev/input/event*` 有事件，屏幕上的光标/翻页跟着手指动。

### C. 正统 DPU/DSI 图形栈（最难，前面已排除很多）
- 现状证据：INTF 60fps 扫帧、LM 活着、`CTL_INTF_ACTIVE` 正确、`INTF_MUX` 连 PP0，但 **PP 块寄存器全 0**、DSI FIFO 同时溢出+下溢、数据 lane 恒 LP-11（D003–D011）。
- 下一步可查：PP 基址是否真的在 `0x70000`（厂商 DT `atoll-sde.dtsi` 说 `pp-off = <0x71000 0x71800>`，但那是**别的机型**的 atoll DT，不代表 violet）；`DPU_CTL_ACTIVE_CFG` 路径下 `CTL_LAYER`/`CTL_FLUSH` 是否执行；SSPP 的 `SRC_ADDR` 是否被写。
- 禁止：盲扫、大范围 dump。用"已知有效偏移 + 精确埋点"的方式一处处验。
- 验收：`/sys/kernel/debug/dri/0/state` 显示 plane 有 fb 且面板出图（不是写 splash）。

### D. 归档与设备回归
- 目标：把成果整理成可移交材料，并把设备恢复到严格 stock Android。
- 步骤：`fastboot flash boot dump_img\stock\...\boot.img`（回 stock boot）；cache 刷回 stock 或 `fastboot erase cache`（会清掉 OHOS mini system）；把 `/cust` 里我们的文件删掉、`cust_variant` 写回 `cn`；检查 `/data`、userdata 未被污染。
- 归档清单：`disp2/DISPLAY_EXPERIMENT_LOG.md`、`doc/NEXT_PROMPT_OHOS_RUNTIME.md`、`dump_ohos/REPORT_FINAL_OHOS_ON_VIOLET.md`、全部 `d0NN_patch.py`、全部 `tools/d*.sh|ps1`。

## 8. 建议的第一步（给新任务一个稳妥开局）

1. 读 `D:\trae\hm\doc\NEXT_PROMPT_OHOS_RUNTIME.md` 的 §21（点屏）与 `D:\trae\hm\disp2\DISPLAY_EXPERIMENT_LOG.md` 的 D022–D034。
2. 确认设备状态：`usbipd list` → attach → `hdc list targets` / 串口 `cat /proc/version` + `ls /sys/class/graphics`；`job_list` 清 stale job。
3. 让用户看一眼屏幕，确认当前是"日志滚动 + 状态栏 + 底部蓝字"三区都在。
4. 从第 7 节四条里选定主线（默认建议 **A**，因为它零风险且能把这块屏变成真正好用的工具），写进 `disp2/` 的新一轮记录，再开工。

---

**工作语言**：中文。**汇报习惯**：每轮结束更新实验记录（一行结论 + 证据 sha256 / dmesg 关键行），重要里程碑才打扰用户；需要按键进 fastboot、或需要"看屏幕"时才提问。
