# M2 · violet 上启动 OHOS 标准系统（system_arm64_default）集成设计

| 项 | 值 |
| --- | --- |
| 任务 | T5（设计角色，HB） |
| 文档 | `doc/M2_VIOLET_INTEGRATION.md` v1.0 |
| 日期 | 2026-11-21 |
| 状态 | **设计完成**；主机侧脚本草稿已写盘并 dry-run 通过；**设备侧零操作**（未 hdc / 未 fastboot / 未持锁 / 未刷分区） |
| 前置依赖 | T1 的 `system_arm64_default` 产物（`out/arm64/packages/phone/images/{system,vendor}.img`、`out/arm64/ramdisk.img`）—— 截至 2026-11-21 20:56 第 4 轮构建在跑（`[22339/50736]`），`packages/phone/images/` **尚未生成** |
| 关联 | `doc/MULTI_AGENT_TASK_PROMPT.md`（T5 验收=设计文档+可执行脚本草稿）、`shared/STATE.md`、`release/HANDOFF_OHOS_VIOLET.md` §2/§3/§5、`doc/NEXT_PROMPT_OHOS_RUNTIME.md` §19–§22 |
| 交付物 | 本文档、`tools/m001_repack_ramdisk.sh`、`tools/m002_flash_system.sh`、`shared/claims/T5-HB.md` |

> 阅读顺序建议：§1 速览 → §3 分区 → §4 启动链 → §5 fstab/init → §6 风险 → §7 脚本 → §8 执行清单。

---

## 1. 结论速览（TL;DR）

1. **M2-A（headless 跑起来）不需要新内核**：直接复用 D039 的 boot.img（kernel 段 = gzip(Image 17,156,104B) + `violet_r357.dtb` 689,471B，sha256 `0732844674…54f22`），只替换 **ramdisk** 和 **cmdline** 即可。cmdline 只需三处相对 D039 的变化：
   - 最前面加 `hardware=violet`（决定 second-stage fstab 文件名，见 §4.2）；
   - 加 `ohos.required_mount.system=/dev/block/mmcblk0p85@/usr@ext4@ro,barrier=1@wait,required`；
   - 加 `ohos.required_mount.vendor=/dev/block/mmcblk0p86@/vendor@ext4@ro,barrier=1@wait,required`。
2. **first stage 自己会 `switch_root`**：`system` 挂到 `/usr` 成功后 init 立即切根（`fstab_mount.c:553-556` + `switch_root.c:142`），ramdisk 被清空，随后 `/bin/init --second-stage` 解析到 **system 镜像里的 init**。这就是「标准 ramdisk 只有 `/init`→`bin/init_early` 也能起完整系统」的原因。
3. **分区**：`system`→**p85(3.5GB)**、`vendor`→**p86(2GB)**、`/data` M2-A 用 **tmpfs 768MB**（由 `/vendor/etc/fstab.violet` 在 second stage 挂）；**p83/p76 不动**（保持 D039 桌面可回退），**p87(userdata) M2-A/M2-B 前半段不碰**（见 §6.3 不可逆点）。
4. **显示分阶段**：Stage 0 headless（pstore/console 验收）→ Stage 1 splash fb 桥（0x9c000000，D039 已证可写，作「真实像素」证据通道，不依赖 DSI）→ Stage 2 DSI（主线仍卡面板/PHY，归 D 线 E1，本任务不承诺）。
5. **三处必须纠正的既有说法**（都会直接导致启动失败）：
   - `doc/NEXT_PROMPT_OHOS_BUILD.md:105` 提的 `fstab=/etc/fstab.violet` 式 cmdline **在本树不存在**：`LoadFstabFromCommandLine()` 只认 `ohos.required_mount.` 前缀（`fs_manager/fstab.c:506/541`）。
   - first stage 的 `/dev` 是 **tmpfs**（`device.c:31`），且 ueventd 只给白名单分区建节点 ⇒ 必须写 `/dev/block/mmcblk0p85`；写 `/dev/mmcblk0p85` 一定失败。
   - second-stage fstab 路径由 cmdline 里**第一个** `hardware=` 子串决定（`init_utils.c:261/738`）；若靠 `androidboot.hardware=qcom` 命中，会去找 `fstab.qcom`，而不是 `fstab.violet`。
6. **最大风险不是刷坏 boot**（p76/p77 + D039 镜像可回刷），而是 **p87 上的 Android 用户数据**：一旦 `/data` 走 fstab 的 f2fs 项，`MountOneItem()` 会先 `resize.f2fs` + `fsck.f2fs`（`fstab_mount.c:527-545`），对 stock Android 的 FBE userdata 是**不可逆**改动。M2 全程不用 p87 作为 `/data`。

---

## 2. 目标与里程碑

### 2.1 总目标

在 violet（Qualcomm SM8150 类平台，A/B 无、单槽，boot=p76）上启动 **OHOS 标准系统** `system_arm64_default`（`type=standard`，`inherit rich.json` ⇒ 含 `graphic_2d`/`graphic_surface`/`window_manager`/`ace_engine`/`settings`/`samgr`+`safwk`/`multimodalinput`/`hdf_core`），达到：

- init（first + second stage）跑通，无 panic；
- `samgr`、`safwk`、`appspawn`、`ability_runtime` 等基础 SA 起来；
- `render_service`（wms/graphic_2d 链路）能启动并进入渲染循环；
- 显示输出**分阶段**验证（先 headless，再 splash/DSI）。

### 2.2 非目标（本期不做，避免范围蔓延）

- 面板点亮（DSI 物理层/PHY 已被 D 线否证到 R482，属 E1 独立课题，本设计只给接口）；
- Android 兼容/双系统引导菜单、OTA/updater、recovery；
- SELinux enforcing（D039 内核无 `CONFIG_SECURITY_SELINUX`，M2-A 走 permissive 缺省路径，见 §5.4）；
- 触摸/传感器完整 bring-up（`CONFIG_TOUCHSCREEN_NT36xxx=y` 在 D039 内核里，`libinput` 走 evdev，能读到 `/dev/input/event*` 即可）；
- 性能/功耗调优、`/data` 持久化（M2-B 才讨论）。

### 2.3 里程碑与验收证据

| 里程碑 | 内容 | 通过判据（证据，不接受「软件 marker」） |
| --- | --- | --- |
| **M2-A0** | 主机准备：T1 产物齐全 + 重打 ramdisk/boot.img | `m001` 产出 ramdisk/boot.img 与 sha256；`boot_unpack.py` 回读 kernel_size/ramdisk_size/cmdline 与预期一致；system.img 内 `/bin/init`、`/system/bin/render_service` 存在（`m000_verify_m1.sh`） |
| **M2-A1** | RAM 启动（`fastboot boot`，不写分区）到 first stage 完成 | pstore `console-ramoops-0` 出现：`Mount device /dev/block/mmcblk0p85 to /usr successful`、`SwitchRoot`、`Start init second stage`；**无** `Kernel panic - not syncing: Attempted to kill init` |
| **M2-A2** | second stage 跑到 boot job 完成 | pstore 出现 second stage 日志与 `post-init` 触发；`/data`（tmpfs）挂载成功；`start watchdog_service` 后不反复重启 |
| **M2-A3** | 关键 SA 起来 | pstore/日志出现 `samgr`、`safwk`、`appspawn` 启动记录；`hisysevent`/`hilog` 有输出（若 hdc 不通，用 pstore 里的 init 服务日志验收，见 §8 备注） |
| **M2-B1** | DRM 起来（C004 路线） | 新编 `CONFIG_DRM_MSM=y` 内核（从 boot DTB 删除 mdss/dpu 的 `iommus` 两行，§22 结论）+ `/dev/dri/card0` 出现；`render_service` 不因 `drmOpen` 失败退出 |
| **M2-B2** | 显示输出通道（splash fb 桥，见 §2.4） | 屏上出现由 `render_service` 合成、经桥接写入 `0x9c000000` 的**真实画面**（同一帧的 host 侧截图对照：splash 区域像素哈希一致） |
| **M2-B3** | DSI 直出（依赖 D 线） | 面板点亮且显示 render_service 帧；**本任务不承诺**，只保留接口 |

### 2.4 显示输出分阶段策略

| 阶段 | 通道 | 依赖 | 用途 | 风险 |
| --- | --- | --- | --- | --- |
| Stage 0 | 无（headless） | 只需串口/pstore | A1–A3 全部验收 | 无 |
| Stage 1 | **splash fb 桥**：内核已把 ABL splash 的 1080×2340、stride 4320 帧缓冲映射在 `0x9c000000`（`__va` 方式，D039 §21 已证）。把该物理区间做成 `/dev/fb0`（`simple-framebuffer` 节点或轻量 fbdev 驱动），OHOS display HDI 的 **fbdev backend** 直接打开 `/dev/fb0` | `CONFIG_FB=y`（M1 config 已有）+ DTB 增 `simple-framebuffer` 或自写 fb 驱动；HDI 侧 `/vendor/etc/init.violet.cfg` 起 `composer_host` | 不依赖 DSI 就能拿到「render_service 真出帧」的屏上证据 | 需改内核/DTB（单独里程碑 B2，不影响 A 系列）；`0x9c000000` 会被后续 display 初始化覆盖（只在 Stage 1 抢先用） |
| Stage 2 | DSI（`drmOpen` → `/dev/dri/card0`） | 新编 `DRM_MSM` 内核 + C004 的 DTB iommus 修补 + 面板 PHY（D 线 E1） | 最终形态 | C004 已证「DRM 全链路通、面板仍黑」，PHY 未解 |

> 设计取舍：Stage 1 用 **fbdev backend**（`drivers/peripheral/display/hal/default_standard/src/display_device/fbdev`）而不是自写 HDI 插件，因为该 backend 是主线代码、依赖最少（只需 `/dev/fb0`）。若 B2 时 DTB 加 `simple-framebuffer` 与 ABL 的 splash 内存冲突（同一块 0x9c000000），改用「保留 splash 内存 + 独立 fb 驱动」并加 `no-map` 之外的 reserved-memory，届时再出 B2 子设计。

---

## 3. 分区映射

### 3.1 现状（STATE.md 19:15 + HANDOFF §2 + 实测）

| 分区 | 名义大小 | 当前内容 | 归属 |
| --- | --- | --- | --- |
| p50 | 8KB 级 | misc（Android misc 命令） | stock |
| p76 | 64MB | **D039** boot.img，11,526,144B，sha256 `0732844674f180b6c9ec852c70ebc51273a506bd32ce3ca05f36523c69b54f22` | D 线 |
| p77 | 64MB | stock boot 备份位（历史约定） | 备份 |
| p83 | 256MB（268,435,456B） | OHOS **mini root** ext4 ro，已用 **93%** | D 线桌面 |
| p84 | ~832MB | cust（rw；D039 wrapper 写 `/cust/cust_variant`，超 8MB 自清空） | 共享，脏 |
| p85 | 3.5GB | stock Android **system** | **M2 将覆盖** |
| p86 | 2GB | stock Android **vendor** | **M2 将覆盖** |
| p87 | 111GB（f2fs，df 114,010,056 1K 块） | stock Android **userdata**（FBE） | **M2 不碰** |

stock 回滚镜像（`dump_img/stock/violet_images_9.5.23_20190523.0000.00_9.0_cn/images/`）：`boot.img` 67,108,864B、`dtbo.img` 8,388,608B、`misc.img` 8,192B、`system.img` **3,009,704,312B** sha256 `e613b2f4a70c3cdc833ef6f074e9dbf85b1ce826a3b8ee4abb056b15c6b2f0a7`、`vendor.img` **1,117,155,632B** sha256 `1e118bec558f60f508b1958465647fba4b0a01d5c3836bbef0d5a9281fdfe84d`、`vbmeta.img` 4,096B。**没有 cust/userdata 备份**（这两块一旦改动只能靠「重装 stock 后系统自建」恢复）。

### 3.2 M2 目标布局

| 分区 | M2 内容 | 说明 |
| --- | --- | --- |
| p76 | **保持 D039**（M2-A 全程不写） | 只有 A1 通过且 lead 明确决策后才刷 M2 boot.img（§4.5 方案 A） |
| p83 | **保持 mini root** | 作为「回 D039 桌面」的现成环境，不动 |
| p84 | 可选：挂 `/cust` 存日志 | M2-A 默认**不挂**（避免污染 cust_variant），需要落盘日志时再启用并先记录原值 |
| **p85** | OHOS `system.img`（ext4，`/`→`/usr`） | required_mount.system |
| **p86** | OHOS `vendor.img`（ext4，`/vendor`） | required_mount.vendor |
| p87 | M2-A：不挂；M2-B 可选：**loop ext4 文件**（§3.4 方案 C） | 绝不走 f2fs 直接挂载 |

### 3.3 镜像尺寸核算（为什么 p85 够、p83 不够）

- 构建侧配置（`build/ohos/images/mkimage/system_image_conf.txt`）：`/` **1,610,612,224B（1.5GiB）** ext4；`vendor_image_conf.txt`：`/vendor` 268,434,944B；`ramdisk_image_conf.txt`：4,718,592B cpio。
- 任务书估计 `system.img` 2.5–3.2GB，是按「rich 全量内容」估的；**构建真实上限由 `imagesconf` 决定**，内容超限时 `build_image.py` 会报 image size too small，此时把 `out/arm64/imagesconf/system_image_conf.txt` 调到 2.5–3.0GiB（`device_image_config_file` 优先于默认 conf）。
- 参照：stock Android `system.img` = 3,009,704,312B 能装进 p85 ⇒ p85 实际容量 ≥ 2.8GiB。M2 脚本用保守上限 **3GiB（3,221,225,472B）** 做 preflight（`--system-cap` 可覆盖）。
- **p83 不可能装 system**：256MB vs 1.5GiB+，且已用 93%。p83 只适合 mini root（当前形态）。

### 3.4 p83 不足时的替代方案评估

| 方案 | 做法 | 成本 | 结论 |
| --- | --- | --- | --- |
| **A（首选）** | system→p85、vendor→p86，`/data`→tmpfs（M2-A）或 p87 loop（M2-B） | 最低 | **采用**。p85/p86 本来就要被 M2 覆盖，写坏可 fastboot 回 stock |
| B | 「ramdisk 扩大」把 system 塞进 ramdisk | boot 分区 64MB，ramdisk 现在 4.1MB、标准 ramdisk 2.3MB；system 1.5GiB 塞不进 p76 | **不可行**（只能用于把 init 相关小文件放进 ramdisk，不能放 system） |
| C | system 放到 p87 上的 **loop ext4 文件**，ramdisk 里 `losetup` 出 `/dev/loop0` 再 `exec init_early` | 中：ramdisk 需 wrapper（恢复 v50 的 devtmpfs+mknod+losetup 思路），p87 仍需先以只读/只挂载方式访问（f2fs 若被 fsck 会动数据） | **备选**：仅在 p85 容量不足或 p85 需保留 stock system 时启用；p87 风险见 §6.3 |
| D | 改分区表把 p83 扩大 | 高：GPT/分区表在 ABL 侧，误改变砖 | **否决** |
| E | 裁产品：rich→small，去掉 `xts/ostest/testfwk/ai/web` 等 | 中：影响「标准系统」定义 | **降级备选**：仅在 system.img 超 3GiB 且不想动 p87 时使用 |

> 结论：**方案 A 为 M2 默认**；文档同时保留 C/E 作为「system.img > 3GiB」时的两条退路，写进 §6.1 风险表。

---

## 4. 启动链与打包

### 4.1 启动链三段

| 段 | 内容 | 实测/来源 |
| --- | --- | --- |
| kernel | `gzip -9 arch/arm64/boot/Image`（Image **17,156,104B**）+ `violet_r357.dtb`（**689,471B**）；kernel 段总 7,392,973B，ramdisk_addr=0x1000000，header_version=1，name=`violet-m0` | `boot_unpack.py dump_img/boot-ohos-violet-v88-d039.img` 实测；DTB magic `d00dfeed` 在 kernel 段 offset 6,703,502 |
| ramdisk | 标准 OHOS ramdisk（`/init`→`bin/init_early`），烟测版 2,323,073B / 242 entry / 解压 5,777,920B，sha256 `9a7d042300c97f73e3208773154ea45cc261a2b774ade9c9c1c3b1424f1cd5a4` | `dump_img/ramdisk-ohos-original.img` 解包实测；T1 产物应为 `out/arm64/ramdisk.img` |
| cmdline | 见 §4.2 | D039 cmdline（`tools/d406_pack39.sh`）+ 三项增补 |

> ⚠️ 打包供体必须用 **`dump_img/boot-ohos-violet-v88-d039.img`** 拆出的 kernel 段。编译树当前 `kernel/linux/linux-6.6/arch/arm64/boot/Image` 是 M1 用 OHOS defconfig 重编的 18,352,136B（**无 `CONFIG_DRM_MSM`、也无 D039 的私有改动**），直接拿来打包会得到一个「陌生内核」，会浪费一整轮设备时间。`m001 --boot-img` 已内置 donor sha256 断言。

### 4.2 cmdline（M2-A 全文）

```
hardware=violet ignore_loglevel loglevel=8 panic=10 kpti=off printk.devkmsg=on printk.threaded=0 \
keep_bootcon fw_devlink=off deferred_probe_timeout=2 clk_ignore_unused pd_ignore_unused log_buf_len=4M \
androidboot.hardware=qcom androidboot.usbcontroller=a600000.dwc3 \
ohos.boot.hardware=violet ohos.boot.sn=OHOSVIOLET01 \
ohos.required_mount.system=/dev/block/mmcblk0p85@/usr@ext4@ro,barrier=1@wait,required \
ohos.required_mount.vendor=/dev/block/mmcblk0p86@/vendor@ext4@ro,barrier=1@wait,required
```

与 D039 / `d336_pack35.sh` 的差异：

| 项 | D039 | M2-A | 原因（源码锚点） |
| --- | --- | --- | --- |
| `hardware=violet` | 无 | **新增（放最前）** | `init_utils.c:261 GetProcCmdlineValue` 用 `strstr` 找第一个 `hardware=` 子串；不新增就会命中 `androidboot.hardware=qcom`，fstab 变成 `/vendor/etc/fstab.qcom`（`fs_manager/fstab.c:290-306`） |
| `ohos.required_mount.*` | 无 | **新增 system/vendor** | `fstab.c:506/516-539/541-597`：命令行 fstab 只认这个前缀，格式 `<dev>@<mnt>@<fstype>@<opts>@<flags>`；`init_mount.c:36-43` 先读 cmdline，失败才回落 `/system/etc/fstab.required`（first stage 时 `/system` 还没挂，回落必然失败） |
| 其余 | 不变 | 不变 | 含 `ohos.boot.hardware=violet`：`init.cfg` 的 `${ohos.boot.hardware}` 展开要用它（`init_config.c:68-97` + `param_server.c:38` 的 `ohos.boot.` 前缀约定） |
| `fstab=` | 无 | **禁止** | 本树没有这个 key；`LoadFstabFromCommandLine()` 只扫 `ohos.required_mount.` |

flags 细则（写错会静默失败，值得记住）：

- fs_mgr flags 只认 `check/wait/required/nofail/hvb/fsprojquota/fscasefold/fscompression/fsdedup/formattable`（`fstab.c:47-79`），且一行**最多解析 3 个**（`SplitStringExt(..., maxCount=3)`，`fstab.c:68`）。
- `wait` 最多等 5s（`init_utils.h:44 WAIT_MAX_SECOND 5`）。
- **反直觉**：`MountOneItem()` 在挂载失败时，**没有** `nofail` 就「忽略失败 rc=0」；只有带 `nofail` 才把失败向上抛、让 first stage break。所以 system/vendor 不写 `nofail` 时，挂载失败表现为「继续跑 → `execv /bin/init` 失败 → panic」，日志里能看到 `Mount device ... failed`（这正是烟测里 `Attempted to kill init! exitcode=0x0000ff00` 的形态）。诊断时若想看「干净 abort」，可临时加 `nofail`。

### 4.3 first stage 时序（为什么这套 cmdline 够）

```
kernel initramfs → /init (→ bin/init_early)
  main.c: main() → SystemPrepare()                      # init_firststage.c:160
    CreateFsAndDeviceNode()                             # device.c: MountBasicFs 挂 tmpfs /dev 等
    HookMgrExecute(INIT_FIRST_STAGE)
    MountRequiredPartitions()                           # init_mount.c:20
      LoadRequiredFstab()                               # init_mount.c:36 → LoadFstabFromCommandLine() 命中 cmdline
      GetRequiredDevices() → StartUeventd(devices)      # 只建 required 列表匹配的 block 节点
      MountAllWithFstab(fstab, true)                    # fstab_mount.c:649
        system → /usr 成功 ⇒ MountOneItem 内 SwitchRoot("/usr")   # fstab_mount.c:553-556
        vendor → /vendor（switch 后挂到新根）             # 同 rk3568 顺序
    StartSecondStageInit(): execv("/bin/init","--second-stage",uptime)   # 此时 /bin/init 来自 system
second stage: SystemInit → SystemExecuteRcs → SystemConfig → SystemRun
  pre-init: start ueventd；start watchdog_service；mkdir /data；
            mount_fstab /vendor/etc/fstab.violet        # ← M2 的 /data(tmpfs)、可选 /cust 在这里
            restorecon /data；chown/chmod /data；mkdir /data/...；mount configfs
  post-init: trigger early-fs/fs/post-fs/late-fs/post-fs-data/.../boot
```

### 4.4 fstab 里为什么必须写 `/dev/block/mmcblk0pNN`

- 内核在 initramfs 路径下**不会**自动把 devtmpfs 挂到 `/dev`；`device.c:31 MountBasicFs()` 发现 `/dev/null` 不存在，会自己 `mount tmpfs /dev`（烟测 console-ramoops 里有 `mount dev tmpfs` 行）。因此 `/dev/mmcblk0p85` 这种老式节点**不存在**。
- first stage 的 ueventd 只对 required 列表命中的 block uevent 建节点（`ueventd.c:169-198 HandleRequiredBlockDeviceNodes`）：匹配规则是 `strstr(uevent->deviceName, 项里的 deviceName)`，或 `partitionName` 含硬编码子串 `system/vendor/chipset/boot/ramdisk/rvt/dtbo` 之一。⇒ **system/vendor 必建**；`cache(p83)/userdata(p87)/misc(p50)` **不建**（这正是现有 v50 fstab 里 `/dev/mmcblk0p50 /misc` 只有在 wrapper 手工 mknod 后才成立的原因）。
- 节点落点是 `/dev/block/<DEVNAME>`（`ueventd_device_handler.c:453 HandleBlockDeviceEvent` + `GetDeviceBasePath`）；`/dev/block/by-name/<PART>` 只在 `parent == cmdline default_boot_device` 时才建（`ueventd.c:379`），本机 cmdline 没有这项 ⇒ **by-name 不存在**（与 RUNTIME.md:555 实测一致）。
- ⇒ **M2-A 的 required 项只能是 system/vendor**；`/data` 不能进 required（tmpfs 的 required 项会走 `WaitForFile("tmpfs")` 白等 5s，且失败语义敏感），改由 second-stage 的 `fstab.violet` 挂。

### 4.5 两种打包方案

#### 方案 B（先做，推荐）：RAM 启动，不写分区

```bash
# 主机（WSL）内：
bash tools/m001_repack_ramdisk.sh --boot-img --apply        # 产出 build/m001/boot-ohos-violet-m2-a1.img
# 设备侧（须持 shared/device.lock）：
fastboot boot build/m001/boot-ohos-violet-m2-a1.img        # 只进内存，p76 不变
# 取证：重启回可读环境后
adb pull /sys/fs/pstore/console-ramoops-0 dump_ohos/pstore_m2_a1/
```

- 优点：p76 全程不动，失败成本=一次重启；烟测（`dump_img/boot-ohos-smoke.img`，9,232,384B）已证明 `fastboot boot` 能把 OHOS init 拉起来并留 pstore 证据。
- 前提：设备处于 bootloader/fastboot 且 `usbipd` attach 到 WSL（HANDOFF §3.1）；`fastboot boot` 不校验 vbmeta 签名（已解锁状态）。
- 注意：RAM 启动时 `/proc/sysrq-trigger` / pstore 落点仍写 pstore 分区，重启后可读。

#### 方案 A（A1 通过后）：boot.img 内嵌标准 ramdisk，刷 p76

```bash
bash tools/m001_repack_ramdisk.sh --boot-img --apply
bash tools/m002_flash_system.sh --dry-run                  # 先看清要写什么
bash tools/m002_flash_system.sh --mode flash --boot-file build/m001/boot-ohos-violet-m2-a1.img --apply
```

- 只有确认 `m001` 产物的 `boot_unpack.py` 回读（kernel_size/ramdisk_size/cmdline）与预期一致、且 RAM 启动已通过，才允许写 p76。
- 写前记录 p76 现状 sha256（应仍为 `0732844674…54f22`），写后可一键回刷 D039。

### 4.6 产物校验清单（M2-A0 门槛）

```bash
# 1) T1 产物
ls -l  out/arm64/packages/phone/images/{system,vendor}.img out/arm64/ramdisk.img
# 2) 关键二进制在 system 镜像里（m000_verify_m1.sh 已实现 loop 挂载检查）
bin/render_service  bin/window_manager  bin/wms  bin/launcher  bin/settings(可执行或 /system/app)
lib64/libgraphic*.so  lib64/libwms*.so  system/etc/init/  system/etc/init.cfg
# 3) 重新打包后的回读断言（m001 自动做）
python3 tools/boot_unpack.py build/m001/boot-ohos-violet-m2-a1.img /tmp/m2boot
#   期望: ramdisk_size ≈ 2.3–3.2MB；cmdline 含 hardware=violet 与两条 ohos.required_mount
```

---

## 5. fstab / init 配置

### 5.1 violet 的最小 fstab（逻辑视图）

| 挂载点 | 设备 | 类型 | 选项/flags | 落地位置 | 阶段 |
| --- | --- | --- | --- | --- | --- |
| `/usr` | `/dev/block/mmcblk0p85` | ext4 | `ro,barrier=1` / `wait,required` | **cmdline**（first stage） | first |
| `/vendor` | `/dev/block/mmcblk0p86` | ext4 | `ro,barrier=1` / `wait,required` | **cmdline**（first stage） | first |
| `/data` | `tmpfs` | tmpfs | `size=768M` / `wait` | `/vendor/etc/fstab.violet` | second（pre-init） |
| `/cust` | `/dev/block/mmcblk0p84` | ext4 | `rw,noatime` / `wait`（默认注释掉） | 同上 | second（可选） |

为什么必须拆成「cmdline + fstab 文件」两部分：first stage 只读 cmdline（或 ramdisk 里的 `/system/etc/fstab.required`，而 first stage 时它还不存在），second stage 的 `mount_fstab` 只挂**没有** `required` 标志的项（`fstab_mount.c:605-618`）。这和 rk3568 的 `fstab.rk3568`（system/vendor 带 required，其余不带）是同一套逻辑。

### 5.2 `/vendor/etc/fstab.violet`（M2-A 内容，逐字）

```
# /vendor/etc/fstab.violet — M2-A（headless）
# 只有非 required 项会在这里被 second-stage 的 mount_fstab 处理。
# 字段：device mountpoint type mount_options fs_mgr_flags
tmpfs    /data    tmpfs    size=768M    wait
# 需要把 init 日志落到 cust 时再打开（先记录 /cust/cust_variant 原值）：
# /dev/block/mmcblk0p84  /cust  ext4  rw,noatime,nosuid,nodev  wait
```

- `mount_fstab /vendor/etc/fstab.violet` 由 base `init.cfg` 的 pre-init 执行；文件缺失只报错不阻塞，但随后 `restorecon /data`、`chown system system /data`、`mkdir /data/service/...` 会失败，服务会陆续异常 ⇒ **M2-A 必须带这个文件**。
- 文件名必须是 `fstab.violet`（因为 cmdline 里 `hardware=violet` 在最前）。若决定不加 `hardware=violet`，则文件名改为 `fstab.qcom`，二选一，**不要两边都放**。
- M2-B 想把 `/data` 换成 p87 时：**不要**写 `f2fs` 行——`MountOneItem` 会对 `/data` 跑 `resize.f2fs`+`fsck.f2fs`（`fstab_mount.c:527-545`），直接毁掉 stock Android 用户数据。改用 `init.violet.cfg` 的 boot job 执行脚本：`losetup /dev/loop0 <p87 上的 ext4 文件>`（文件先由 host 侧 dd/mke2fs 生成并 push）→ `mount /dev/loop0 /data`。

### 5.3 `/vendor/etc/init.violet.cfg`（最小骨架）

```json
{
    "import": [],
    "jobs": {
        "pre-init": [],
        "init": [],
        "post-fs-data": [],
        "boot": []
    },
    "services": []
}
```

- base `init.cfg` 的 import 是 `/vendor/etc/init.${ohos.boot.hardware}.cfg` ⇒ 文件名为 `init.violet.cfg`（param 来自 `ohos.boot.hardware=violet`）。
- M2-A 这个文件可以「空壳」，但不能没有：`import` 不存在的文件只会报错（不致命），但 M2-B 的 display 服务必须挂在这里。
- **禁止**改 `/system/etc/init` 下既有文件（任务书硬约束）：所有新增都放 `/vendor/etc/init.violet.cfg` 或 `/vendor/etc/init/`。注入方式：host 侧用 `debugfs -w` 往 `vendor.img` 里写（`mkboot` 之外唯一的落点），或走产品 `device/board/.../cfg` 的 `ohos_prebuilt_etc(install_images=[chipset_base_dir])`（长期方案，需 T1 重建）。

### 5.4 HDF display / input 必需项

| 需要项 | 必需性 | 依据 | 不满足的后果 |
| --- | --- | --- | --- |
| `/vendor/bin/hdf_devhost` + 服务 `composer_host`（id 0）、`allocator_host`（id 1） | **display 必需** | 参考 `device/qemu/arm_virt/linux/hdf_config/uhdf/BUILD.gn:22`（`hdf_cfg("hdf_devhost.cfg")`，服务声明源在同目录 `device_info.hcs`），产物 `out/qemu-arm-linux/packages/phone/vendor/etc/init/hdf_devhost.cfg`（已读：`jobs` 仅空 `post-fs-data`；`gid` 是数组 `["composer_host"]`），两服务 path 形态 `["/vendor/bin/hdf_devhost","0","composer_host","0","0"]`，`secon u:r:composer_host:s0` | 无 display composer/allocator SA ⇒ `render_service` 起不来或拿不到 buffer |
| `/dev/dri/card0`（DRM） | **M2-B 必需** | `drivers/peripheral/display/hal/default_standard/src/display_device/drm/drm_device.cpp` 用 `drmOpen(name)`；依赖 `third_party/libdrm` | 必须新编 `CONFIG_DRM_MSM=y` 内核（D039 `.config.d039.bak` 里 `# CONFIG_DRM_MSM is not set`） |
| `/dev/fb0`（fbdev backend） | **Stage 1 替代路径** | 同目录 `src/display_device/fbdev` backend | 只在做 splash 桥时需要 |
| `hdf.hcs`（`device_info.hcs` + `lcd/lcd_config.hcs`） | display 面板参数必需 | `vendor/hihope/rk3568/hdf_config/khdf/hdf.hcs` include 链 | composer 起不来/参数错 ⇒ 黑屏 |
| `/dev/input/event*` + `libinput` | **input 必需（非 HDF 内核驱动）** | `foundation/multimodalinput/input/service/BUILD.gn:323/386/421/468` 链 `libinput:libinput-third-mmi` | 触摸不可用（不影响 A 系列验收） |
| `CONFIG_TOUCHSCREEN_NT36xxx=y` | input 硬件 | HANDOFF §3.3（D039 内核已有） | 触摸无事件 |
| SELinux policy | **非必需（M2-A 降级）** | `init.c:309 loadSelinuxPolicy` 失败只打日志返回 0（`selinux_adp.c`）；D039 内核无 `CONFIG_SECURITY_SELINUX` | 服务 `setexeccon` 失败可能 `_exit(INIT_EEXEC_CONTENT)` ⇒ M2-A 若出现「服务刚起就退」，先把该服务的 `secon` 去掉再定位 |

> M2-B 的 `init.violet.cfg` 骨架（届时追加，不属于 M2-A 交付）：
> ```json
> { "services": [
>   { "name":"composer_host","path":["/vendor/bin/hdf_devhost","0","composer_host","0","0"],
>     "uid":"composer_host","gid":"composer_host","secon":"u:r:composer_host:s0" },
>   { "name":"allocator_host","path":["/vendor/bin/hdf_devhost","1","allocator_host","0","0"],
>     "uid":"allocator_host","gid":"allocator_host","secon":"u:r:allocator_host:s0" } ],
>   "jobs": { "boot": [ "chmod 0666 /dev/dri/card0", "chown system graphics /dev/dri/card0",
>                        "chmod 0666 /dev/graphics/fb0", "chmod 0666 /dev/input/event*" ] } }
> ```

---

## 6. 风险与回滚

### 6.1 风险表

| # | 风险 | 触发条件 | 影响 | 缓解 | 止损线 |
| --- | --- | --- | --- | --- | --- |
| R1 | **p85/p86 被覆盖** | `m002 --apply` 写 system/vendor | stock Android 无法启动 | stock 镜像齐全（§3.1），回滚命令 §6.2 | 写入失败/半写 ⇒ 立即回滚，不重试 |
| R2 | **p87 用户数据不可逆** | 把 `/data` 写成 p87 f2fs，或对 p87 跑 fsck/resize | 用户数据丢失 | M2 全程不挂 p87（M2-B 用 loop 文件） | 任何脚本/命令出现 `resize.f2fs`/`fsck.f2fs` 针对 mmcblk0p87 ⇒ 停 |
| R3 | **cmdline 写错导致 first stage 卡死** | required_mount 路径/格式错、缺 `hardware=violet` | panic / 反复重启 | `m001 --print-cmdline` 先人工比对；A1 用 RAM 启动 | RAM 启动两次（不同 cmdline）仍 panic ⇒ 停，回滚到 D039 |
| R4 | **system.img 超 p85 容量** | 内容超 3GiB | 写不进去/半写 | `m002` 的 `--system-cap` preflight（默认 3GiB，硬失败） | 超限 ⇒ 改 imagesconf 或走 §3.4 方案 C/E |
| R5 | **T1 产物未就绪/不完整** | 构建仍失败（当前第 4 轮在跑） | 无 system/vendor/ramdisk 可用 | 脚本 fail-fast；文档 §4.6 校验清单 | 产物 sha256 缺失或 `render_service` 不在镜像 ⇒ 不进入 A1 |
| R6 | **SELinux 缺失导致服务异常** | D039 内核无 `CONFIG_SECURITY_SELINUX` | 部分 SA 起不来 | M2-A 接受 permissive 降级；A3 只看 samgr/safwk/appspawn | A3 连续两轮服务崩溃循环 ⇒ 单列「补 SELINUX 内核」子任务 |
| R7 | **watchdog 10s exit** | DTB `qcom,msm-watchdog` 不匹配（RUNTIME §19） | 日志噪声、偶发重启 | 已知问题，不作为 M2 门槛；A2 验收看 post-init 完成 | 若每 10s 硬复位导致 A3 无法推进 ⇒ 临时 `start watchdog_service` 注释（vendor 侧覆盖，不改 system） |
| R8 | **hdc 不可用** | 标准 ramdisk 无 USB gadget wrapper；`usb_manager` 依赖 drd/udc 配置 | 拿不到 `hdc shell` | 验收走 pstore `console-ramoops-0`（与烟测同口径）；若需 hdc，M2 后期在 `init.violet.cfg` 起 `usb_manager` 并配 `init.usb.cfg` | 不把「hdc 不通」当失败 |
| R9 | **cust 被污染** | 挂 `/cust` 并写文件 | stock Android 恢复后 ODM 行为异常 | M2-A 默认不挂 /cust；要挂先记录 `cust_variant` 原值 | 一旦写坏 ⇒ 重新安装 stock 固件由系统重建 |

### 6.2 回滚剧本（照抄即可）

**① 只回 system/vendor（最常见）**
```bash
# 设备进 bootloader；持锁后
STOCK=dump_img/stock/violet_images_9.5.23_20190523.0000.00_9.0_cn/images
fastboot flash system $STOCK/system.img     # 3,009,704,312B，sha256 e613b2f4…
fastboot flash vendor $STOCK/vendor.img     # 1,117,155,632B，sha256 1e118bec…
fastboot reboot
```

**② 回 D039（保持桌面体验）**
```bash
fastboot flash boot dump_img/boot-ohos-violet-v88-d039.img   # sha256 0732844674…54f22
fastboot reboot
```
（设备内自刷可用 `tools/d318_selflash_safe.sh`，走 hdc + md5 + `head -c` 回读，语义等价。）

**③ 全量回 stock（含 boot/dtbo/vbmeta/misc，慎用）**
```bash
fastboot flash boot   $STOCK/boot.img
fastboot flash dtbo   $STOCK/dtbo.img
fastboot flash vbmeta $STOCK/vbmeta.img
fastboot flash misc   $STOCK/misc.img
fastboot flash system $STOCK/system.img
fastboot flash vendor $STOCK/vendor.img
# 不 erase cache 也能起；若要彻底清 OHOS mini root 才用 fastboot erase cache（会中断 D039 桌面，可重刷恢复）
fastboot reboot
```

**④ p76 写坏但 fastboot 不可用**：进 EDL/9008 用原厂 firehose 包（属高风险操作，非本设计范围，需 lead 决策）。

### 6.3 数据不可逆点（宁可不做也别踩）

1. `/data` 直挂 p87（f2fs/FBE）：`resize.f2fs` + `fsck.f2fs` ⇒ stock 用户数据不可逆。
2. `/cust` 写入：bootloader/stock 对 `cust_variant` 敏感；M2-A 默认不挂。
3. `fastboot erase cache`：清 p83 的 OHOS mini root（D039 桌面环境），需要重刷恢复。
4. `misc` 写入/erase：影响 stock 的 boot reason。

### 6.4 责任与锁

- 任何 `hdc`/`usbipd`/`fastboot`/`erase`/刷 p76/改 p83 的操作，必须持有 `shared/device.lock`（`mkdir` 独占，见 `doc/MULTI_AGENT_TASK_PROMPT.md` §2）。
- 本设计（T5）产出的脚本**自己不建锁、不碰设备**；`m002 --apply` 只做「锁存在性检查」，是否持锁由调用方负责。

---

## 7. 脚本草稿

两个脚本都已写盘、`bash -n` 通过、**dry-run 实测通过**，且默认 dry-run（需 `--apply` 才真实执行）。

### 7.1 `tools/m001_repack_ramdisk.sh`（主机侧打包）

| 能力 | 说明 |
| --- | --- |
| 默认模式 | 取 `out/arm64/ramdisk.img`（缺省回落烟测 `dump_img/ramdisk-ohos-original.img`）→ 解包校验 `/init`→`bin/init_early` → 重打 cpio+gzip → 回读校验 → 输出 `.sha256` |
| `--diag` | 注入 `/init` wrapper（记录 cmdline/dev 到 kmsg 后 `exec /init.ohos`）；默认关闭（烟测已证明直连 init_early 可行） |
| `--boot-img` | 用 **D039 boot.img 为 donor**（sha256 断言）拆 kernel 段，套新 ramdisk + 新 cmdline，`mkbootimg.py --header-version 1 --name violet-m2a1` |
| `--print-cmdline` | 只打印最终 cmdline，便于人工 review |
| 安全边界 | 不调用任何设备命令；ramdisk > 8MiB 直接失败，> 4,718,592B（OHOS conf 上限）只警告 |
| 产物 | `build/m001/ramdisk-ohos-violet-m2.img`、`build/m001/boot-ohos-violet-m2-a1.img`（+ `.sha256`） |

实测 dry-run（2026-11-21）：`mode=boot` 下 cmdline 与 §4.2 完全一致；ramdisk 回落到 2,323,073B 烟测镜像（因为 T1 产物还没出）。

### 7.2 `tools/m002_flash_system.sh`（分区写入 / 回滚）

| 能力 | 说明 |
| --- | --- |
| `--mode flash` | 写 system(p85)+vendor(p86)；`--boot-file` 才会写 p76（默认不写，符合「p76 保持 D039」） |
| `--mode restore-stock` | 写 stock system/vendor；`--full-stock` 追加 boot/dtbo/vbmeta/misc；`--erase-cache` 需显式 |
| preflight | 镜像存在性、ext4 magic（@1080 `53ef`）、sha256、容量上限（system 3GiB / vendor 2GiB / boot 64MiB）、boot `ANDROID!` magic、`device.lock` 独占、`fastboot devices` 可见性 |
| 安全边界 | 只允许三个目标分区；**永不** `fastboot -w`、**永不**擦 userdata；`--apply` 才执行；每次执行后回读 `getvar partition-size:*` |
| 回滚提示 | 结束后打印 stock/D039 的 flash 命令与 sha256 |

实测 dry-run：因 T1 产物未生成，脚本按设计 **fail-fast**（`[FAIL] system 镜像不存在 …`），符合「前置检查失败退出 1」。

### 7.3 脚本已知限制

- 未在真机跑过（本任务禁止设备操作），A1 后需要一次「dry-run → 人工核对 → apply」的实跑校准；
- `m002` 假设设备已在 fastboot 且 `usbipd` 已 attach（HANDOFF §3.1 的既有前置），脚本不负责 `usbipd`；
- 不支持 sparse 镜像（stock 的 `.sparse.img` 是 dump 产物，回滚用的是 `images/*.img` 原始镜像）。

---

## 8. 执行清单（交接给 lead / 持锁 agent）

1. **等 T1**：`out/arm64/packages/phone/images/{system,vendor}.img` + `out/arm64/ramdisk.img` 出现；跑 `bash tools/m000_verify_m1.sh` 确认 `render_service`/`wms`/`settings` 在 system 镜像里、`/system/etc/init` 存在。
2. **核尺寸**：`stat -c%s system.img`；若 > 3GiB，先按 §3.4 方案 C/E 决策（不要硬刷）。
3. **主机打包**：`bash tools/m001_repack_ramdisk.sh --boot-img --dry-run` → 人工核对 cmdline（§4.2）→ `--apply`；用 `boot_unpack.py` 回读新 boot.img 的 `ramdisk_size`/`cmdline`。
4. **RAM 验证（A1）**：`fastboot boot build/m001/boot-ohos-violet-m2-a1.img`（持锁）；等待 ~60s；重启回可读环境后 `adb pull /sys/fs/pstore/console-ramoops-0`，按 §2.3 的 A1 判据检查。
5. **写分区（A2）**：A1 通过后 `m002 --dry-run` 核对 → `m002 --mode flash --apply`（只写 system/vendor，p76 不动）；再 `fastboot boot` 同一镜像做一次内存态复验。
6. **A3**：从 pstore/日志确认 `samgr`/`safwk`/`appspawn`；若 hdc 可通，`hdc shell param get`/`ps -ef` 交叉验证。
7. **B1/B2**（独立分支）：按 §2.4 / §5.4 编 DRM 内核、加 `init.violet.cfg` display 服务；B2 前先在 host 侧准备 splash 帧对照。
8. **任何一步失败**：按 §6.2 回滚相应分区；**R2 出现迹象立即停手并上报**。

---

## 9. 证据索引

### 9.1 源码锚点（v5.0.3 树 `/root/ohos50/OpenHarmony-v5.0.3-Release/OpenHarmony`）

| 事实 | 位置 |
| --- | --- |
| first stage 入口 | `base/startup/init/services/init/main.c`、`services/init/standard/init_firststage.c:160 SystemPrepare` |
| required fstab 加载顺序 | `services/init/standard/init_mount.c:20,29-46` |
| cmdline fstab 前缀/格式 | `interfaces/innerkits/fs_manager/fstab.c:506,516-539,541-597` |
| 5 段解析 | `interfaces/innerkits/fs_manager/fstab.c:137-185` |
| flags 表/最多 3 项 | `interfaces/innerkits/fs_manager/fstab.c:47-79`（`SplitStringExt(...,3)`） |
| switch_root 触发点 | `interfaces/innerkits/fs_manager/fstab_mount.c:549-556`, `switch_root/switch_root.c:142` |
| required 失败语义/nofail | `fstab_mount.c:558-568`, `fstab_mount.c:592-663 MountAllWithFstab` |
| second stage 只挂非 required | `fstab_mount.c:605-618` |
| /data resize+fsck 风险 | `fstab_mount.c:527-545` |
| wait 上限 5s | `interfaces/innerkits/include/init_utils.h:44` |
| hardware 参数取值方式 | `services/utils/init_utils.c:261 GetProcCmdlineValue`, `:738 GetParameterFromCmdLine` |
| fstab 文件名构造 | `interfaces/innerkits/fs_manager/fstab.c:290-306` |
| ueventd 白名单建节点 | `ueventd/ueventd.c:169-198`, `ueventd/ueventd_device_handler.c:453` |
| first stage /dev = tmpfs | `services/init/device.c:31 MountBasicFs` |
| base init.cfg | `services/etc/init.cfg`；import `${ohos.boot.hardware}` 展开 `init_config.c:24-97` |
| init cfg 搜索路径 | `services/init/init_config.c:24-36`、`init_jobs_internal.h:41` |
| SELinux 容错 | `services/init/init.c:309`、`modules/selinux/selinux_adp.c` |
| display HDI drm/fbdev | `drivers/peripheral/display/hal/default_standard/src/display_device/{drm,fbdev}` |
| input 走 libinput | `foundation/multimodalinput/input/service/BUILD.gn:323,386,421,468` |
| qemu 的 hdf_devhost 服务 | `device/qemu/arm_virt/linux/hdf_config/uhdf/BUILD.gn:22`（`hdf_cfg("hdf_devhost.cfg")`）+ 同目录 `device_info.hcs`；产物 `out/qemu-arm-linux/packages/phone/vendor/etc/init/hdf_devhost.cfg` |
| 镜像尺寸配置 | `build/ohos/images/mkimage/{system,vendor,ramdisk}_image_conf.txt` |
| ramdisk 产物路径 | `build/ohos/images/BUILD.gn`（`$root_build_dir/ramdisk.img`） |
| 产品定义 | `productdefine/common/products/system_arm64_default.json`、`inherit/rich.json` |

### 9.2 镜像/二进制 sha256

| 对象 | 大小 | sha256 |
| --- | --- | --- |
| `dump_img/boot-ohos-violet-v88-d039.img` | 11,526,144 | `0732844674f180b6c9ec852c70ebc51273a506bd32ce3ca05f36523c69b54f22` |
| D039 kernel 段（拆出） | 7,392,973 | `12af72203cba97d7403ba8f87812362a6c322ce121c533d7a63ea7accbfaf2b6` |
| D039 ramdisk 段（= v50） | 4,126,894 | `ce4d4d64039ad43d9f25777f844aa0f8f082129779c1c7764064ab4ea3efbc05` |
| `dump_img/ramdisk-ohos-original.img`（标准 ramdisk 参照） | 2,323,073 | `9a7d042300c97f73e3208773154ea45cc261a2b774ade9c9c1c3b1424f1cd5a4` |
| stock `system.img` | 3,009,704,312 | `e613b2f4a70c3cdc833ef6f074e9dbf85b1ce826a3b8ee4abb056b15c6b2f0a7` |
| stock `vendor.img` | 1,117,155,632 | `1e118bec558f60f508b1958465647fba4b0a01d5c3836bbef0d5a9281fdfe84d` |

### 9.3 既有证据

- 烟测 pstore：`dump_ohos/pstore_ohos_smoke/console-ramoops-0` —— `Unpacking initramfs` → `Run /init as init process` → `Start init first stage` → `mount dev tmpfs` → `Mount selinuxfs failed` → `Cannot load fstab from command line, try read from fstab.required` → `Failed get fstab.required` → `Kernel panic - not syncing: Attempted to kill init! exitcode=0x0000ff00`。**本设计的 cmdline required_mount 正是补掉这条断链。**
- 显示侧已否证路线（不在 M2 重复投入）：DSI 物理层/lane swap/PLL/DCS read/fbcon/appended DTB（RUNTIME §20–§22、HANDOFF §5）；C004 结论：`mdss_mdp` 的 `iommus` 缺 `qcom,qsmmu-v500` ⇒ deferred probe，删 boot DTB 的 mdss/dpu 两行 iommus 才起 DRM。

---

## 附录 A：M2-A 主机的「最小可行」打包命令（供手工照抄）

```bash
cd /mnt/d/trae/hm
# 1) 产出新 boot.img（复用 D039 kernel 段）
bash tools/m001_repack_ramdisk.sh --boot-img --apply
# 2) 回读校验
python3 tools/boot_unpack.py build/m001/boot-ohos-violet-m2-a1.img /tmp/m2boot
sed -n '1,8p' /tmp/m2boot/boot_header.txt
# 3) 写 system/vendor（须持锁、须 --apply；本设计不执行）
bash tools/m002_flash_system.sh --mode flash --dry-run
```

## 附录 B：M2-B 的接口预留

- DRM 内核：C004 的 boot.img（`boot-ohos-violet-v95-c004.img`，sha256 `e41ed580…`）与 DTB iommus 修补是起点；切内核时仍沿用 `m001 --donor` 机制（把 C004 当 donor）。
- splash 桥：Stage 1 的 `/dev/fb0` 驱动与 DTB `simple-framebuffer`（1080×2340、stride 4320、`0x9c000000`）作为独立子任务，不与 A 系列混做。
- `/data` 持久化：p87 上的 ext4 loop 文件 + `init.violet.cfg` boot job 脚本；**不允许** f2fs 直挂 p87。
