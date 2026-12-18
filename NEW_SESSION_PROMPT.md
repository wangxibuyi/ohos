# 新会话任务提示词：Redmi Note 7 Pro 上的完整 OpenHarmony 系统（violet / SM6150）

> 把本文件整段作为新会话的第一条消息，或先说"按 D:\trae\hm\doc\NEW_SESSION_PROMPT.md 执行"。

## 0. 一句话目标

在这台 Redmi Note 7 Pro（代号 violet，SM6150）上，把 **OpenHarmony 5.0.3 标准系统**真正跑起来，
并且让 **OHOS 自己的图形界面（launcher / 窗口）显示在屏幕上**——不是自绘 desk，不是日志面板。
**完成定义**：屏幕上出现 OpenHarmony 的桌面（图标/壁纸/状态栏），用户目视确认；系统能稳定重启后自动进入该界面。

## 1. 用户与协作约定

- 用户中文交流；**需要用户物理操作（按音量下+电源进 fastboot、长按电源重启、看屏幕）时，先用方糖推送微信**：
  `wsl -d Ubuntu-22.04 bash -c "bash /mnt/d/trae/hm/tools/o069_notify.sh '中文消息'"`（SendKey 在 `D:\trae\hm\shared\notify_webhook.txt`）。
- **"屏幕显示什么"必须问用户**，不要猜；用户拍照/描述后记入实验日志。
- 每完成一轮（成功或失败）都要写 `D:\trae\hm\disp2\DISPLAY_EXPERIMENT_LOG.md`（UTF-8，追加）。
- 设备是唯一真机，任何刷机/重启前先 `job_list` 清理旧后台作业，避免并发操作设备。

## 2. 硬件与分区事实（已验证）

| 项 | 值 |
|---|---|
| 设备 | Redmi Note 7 Pro，violet，SM6150，1080x2340，面板 shenchao NT36672A |
| bootloader | 已解锁，单槽；进 fastboot：长按 音量下+电源 ~10s |
| p76 | boot（当前我们的内核） |
| p77 | stock boot（可恢复） |
| p83 | 256MB cache：早期 mini OHOS 的根（ext4，只读） |
| p84 | 832MB cust（rw） |
| p85 | 3.5GB stock Android system → 已被我们写入 OHOS 标准 system.img |
| p86 | 2GB vendor → 已被我们写入最小 vendor.img |
| p87 | ~114GB userdata，f2fs；**绝对不要动** |
| splash | ABL 常驻扫描物理 `0x9c000000` 的 1080x2340、stride 4320 帧缓冲；我们的 d017fb 驱动就画在这里 |

关键结论：**DSI 正路至今点不亮**（软件侧单变量已穷尽：XBL 唤醒顺序、PLL_ICP_SET、lane swap、TPG、时钟、复位全部否证，连 DSI 控制器内部 TPG 都不显示）。因此屏幕可见输出只能靠 ABL 的 splash 帧缓冲（`/dev/fb0` ← `0x9c000000`）。

## 3. 当前设备状态（截至 2026-11-22 20:30）

- **p76 = A8b 内核**：`6.6.22-ga500e63cb5db-dirty #400`，关闭 DRM_MSM / DRM_FBDEV / WLED；保留 fbcon + `d014_paint.c`（d017fb，`/dev/fb0`，已补 `fb_mmap`）；NT36xxx 触摸内置；SELinux+LSM 打开。
  - 镜像：`build/m2/boot-ohos-violet-m2a8b.img` 9,863,168B sha256 `743bd0a15a50084e7483c605c01a21948a4154aa6b86bb1b5ea0c3ed635d96a1`
- **p85 = A12 标准系统镜像**：`D:\trae\hm\out_system_a12.img` 1,610,608,640B sha256 `324962fa18bfa85a0fe59bd67f08ff8124fb98e7438ea6a46cb446a962e81faf`（= 构建 `e7f256c0…` + 注入 `/system/etc/app/install_list.json` 4,992B/44 条）。
  - 内含：UDMF `PresetTypeDescriptors::InitDescriptors()` 直接 `return;` 的修复（A12，修掉 foundation SIGSEGV）；`install_list.json` 让 BMS 预装 44 个系统应用。
- **p86 = vendor-a9 镜像**：`build/m2/vendor-violet-a9.img` 64MB，含 `/etc/fstab.violet`、`/etc/fstab.qcom`（p85→/usr、p86→/vendor、`tmpfs /data tmpfs nosuid,nodev,noatime,size=512M wait`）、`/etc/init.*.cfg`、`/bin/ohos_hdcsetup.sh`（gadget 1d6b:0104 + GS0 root shell + GS1 hdcd）、`/bin/ohos_splashprep.sh`（mknod /dev/fb0、解绑 vtcon1、pause 内核 console）。
- **系统现状（A12 首启实测）**：
  - 启动成功，`samgr(114)`、`render_service(1828)`、`foundation(1841)`、`accountmgr(1862)`、`com.ohos.launcher(2141)` 都在跑；
  - `param get bootevent.bms.main.bundles.ready` = **true**；
  - `bootevent.launcher.ready`、`bootevent.boot.completed` **缺失**（errNum 106）；
  - **屏幕停在开机早期的内核日志**（console 在 ~12s 被 splashprep 冻结），没有 OHOS 画面；
  - 触摸有 `tp` 坐标行（d017fb uline feeder），说明内核/console 活着。

## 4. 当前唯一卡点（本轮未解）

launcher 拿不到 display：

```
hilog: DisplayManagerProxy: GetDefaultDisplayInfo: ... SendRequest nullptr.
hilog: DisplayManager: AddDisplayIdFromAms: abilityToken is nullptr or display id invalid.
hilog: DisplayManagerService: GetDefaultDisplayInfo: fail to get displayInfo by id: invalid display
hilog: A0001b/Launcher_Default: LauncherMainAbility --> onCreate start
hilog: WindowManager --> findWindow errCode: 1300002, errMsg: This window state is abnormal.
hilog: createWindow, createWindow error: {"code":1300002}
```

链条推断：**RS 没有屏幕（RSScreenManager::screens_ 为空）→ DMS 没有 display → WMS 没有 screen group → launcher 建窗失败 → 没有任何客户端层 → RS 一次合成都不做 → splash composer 永远收不到 commit。**

而 **`splashfb:` 打点这次一条都没有**（A11 有 `HdiDeviceImpl::Init splashfb composer engaged` / `RegVBlank` / `vblank tick`），说明 A12/A8b 上 **我们的 SplashFbComposer 根本没被选上**：
`HdiDeviceImpl::Init()` 的分支条件是
`access("/dev/dri/card0") != 0 && access("/sys/class/graphics/fb0") == 0` → `g_composer = new SplashFbComposer()`。
若 RS 启动时 `/sys/class/graphics/fb0` 还不存在（或 `/dev/dri/card0` 存在），就会退回 DRM composer，DSI 黑屏 + 无屏幕。

**首要验证动作**（按顺序）：
1. `dmesg | sed -n '/splashfb/p'`、`dmesg | sed -n '/HdiDeviceImpl/p'` 有没有打点（注意：`splashfb:` KLog 走 /dev/kmsg → dmesg，HLOGI 走 hilog）；
2. `ls -l /sys/class/graphics/fb0 /dev/fb0 /dev/dri 2>&1` 与 `cat /proc/driver/*`；
3. `hilog -x > /data/h.txt; sed -n '/HdiDeviceImpl/p' /data/h.txt | tail`；
4. 若确认未选上：把判断条件改成更宽松（例如只要 `/sys/class/graphics/fb0` 存在且 `/dev/dri` 不存在就用 splash composer），或在 `splashprep` 里更早 mknod/建节点（`/dev/fb0` 在服务里已 mknod，但 RS 可能比服务先启动）。

## 5. 开发/构建环境

- WSL：`wsl -d Ubuntu-22.04`（默认发行版是 docker-desktop，**必须显式指定**）。WSL 空闲会被回收：`wsl -d Ubuntu-22.04 bash -c "nohup sleep 7200 >/dev/null 2>&1 &"`。
- 源码树：`/root/ohos50/OpenHarmony-v5.0.3-Release/OpenHarmony`（118G）。
- 构建标准系统 system.img：
  ```
  cd /root/ohos50/OpenHarmony-v5.0.3-Release/OpenHarmony
  ./build.sh --product-name system_arm64_default --build-target system_image --ccache
  ```
  产物 `out/arm64/packages/phone/images/system.img`；日志写到 `D:\trae\hm\tools\aNN_build.log`（`setsid nohup ... &`）。
- 内核树：`.../OpenHarmony/kernel/linux/linux-6.6`，`make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j16 Image`。
- 打包 boot：`gzip -9 Image` → `cat Image.gz violet_r357.dtb > kseg` → `python3 out/.../mkbootimg.py --kernel kseg --ramdisk <ramdisk> --output <out> --header-version 1 --cmdline "..."`。
  - 现用 cmdline 核心：`hardware=violet enforcing=0 selinux=1 ... deferred_probe_timeout=5 ... androidboot.hardware=qcom ... ohos.boot.hardware=violet`
  - **注意**：ABL 会把它自己的 stock cmdline 加在前面，`hardware=` 取第一个 = qcom ⇒ init 找 `/vendor/etc/fstab.qcom`（所以 vendor 里 fstab.qcom 必须有）。
- RAM 启动（不写 p76）：`powershell -NoProfile -ExecutionPolicy Bypass -File D:\trae\hm\tools\d017_boot_v52.ps1 -Image <boot.img>`（用户先进 fastboot）。
- 刷 p76：`D:\trae\hm\tools\a113_flash_boot_a8b.sh` 类似的 `fastboot flash boot`；刷 p85：`a103_flash_a12.sh`（`fastboot flash system`）；刷 p86：`fastboot flash vendor`。
- 设备访问：
  - `usbipd list` → `usbipd attach --wsl --busid <bus>`（每次重启后都要重新 attach；bus 可能是 5-1 或 2-1）。
  - COM root shell（最可靠）：`/dev/ttyACM0` 上的 `/system/bin/sh -i`（vendor `ohos_hdcsetup.sh` 提供）。
    **不要用一次性脚本反复开关串口——设备侧 `sh` 会因 EIO 退出**；用常驻 `D:\trae\hm\tools\comctl.py`：
    ```
    wsl -d Ubuntu-22.04 bash -c "python3 /mnt/d/trae/hm/tools/comctl.py /dev/ttyACM0"   # 后台常驻
    cat <命令文件> > /tmp/com.cmd && sleep N && tail -c 12000 /tmp/com.log | sed 's/\r//'
    ```
  - hdc：基本不可用（`hdc tconn` 反复 Connect failed），别指望。
  - 设备 toybox：**没有 `dd`/`awk`/`tr`，`grep` 读文件/管道会报 `Invalid argument`**；取证一律"设备写 `/data/xxx` 文件 + 主机侧读"，或 `sed -n '/pat/p'`（sed 可用）。

## 6. 已交付/已验证的东西（不要重做）

1. **d017fb 显示控制台**（`$K/drivers/char/d014_paint.c`，D039 版）：1080x2340、stride 4320，直接写 `0x9c000000`；历史 244 行环 + 延迟渲染 workqueue；`/proc/d017fb_{page,level,pause,hb,draw,uline}`；panic 红屏；开机自启 desk 版前端（M2 起去掉 desk）。
2. **触摸**：NT36xxx 内置驱动，`/dev/input/event0` 工作；D039 后因 init 时序问题改成"晚初始化"（`/proc/d017tp_reinit`，5s 后重初始化，fw_ver 0x1d、1080x2340）。
3. **SplashFbComposer**（关键资产）：`foundation/graphic/graphic_2d/rosen/modules/composer/hdi_backend/src/splash_fb_composer.cpp` + `.h`，通过 `hdi_device_impl.cpp` 的 `Init()` 分支替换 DRM composer；把全 layer 设 CLIENT，在 validated commit 时把 client buffer memcpy 到 `/dev/fb0`。A11 上曾经工作到"composer engaged + vblank tick"，但**没有 commit**（因为 launcher 没建窗）。
4. **A12 的 UDMF 修复**：`preset_type_descriptors.cpp` 的 `InitDescriptors()` 立即 return，避免 `libutd_client` SIGSEGV 把 foundation 打崩（这个崩溃曾导致每 5 分钟 reboot）。

## 7. 下一步建议（按优先级）

1. **先恢复/保持设备访问**：重启后 `usbipd attach`，起 `comctl.py` 常驻，确认 `sh` 可用。
2. **确认 composer 是否被选上**（见 §4 验证动作）。若没选上，修 `hdi_device_impl.cpp` 的判据或更早建 `/dev/fb0`，重建 system.img → 刷 p85 → 重启验证 `splashfb: mapped` 出现。
3. **若 composer 已选上但 DMS 仍无 display**：查 RS `screens_`：
   - `hidumper -s RenderService -a screen`（hidumper 有时 `request error`，可用 `hilog` 里 `AddScreenChangeCallback` / `OnScreenChanged` 佐证）；
   - 若 RS 真的没有 screen：说明我们的 `RegHotPlugCallback` 800ms 回调没被处理，或 `HdiBackend` 把 hotplug 转给 RS 的路径有问题 → 在 `hdi_backend.cpp` 加打点；
   - 若有 screen：查 `AbstractScreenController::OnRsScreenConnectionChange` 是否建 screen、`AbstractDisplayController` 是否建 display。
4. **最后才碰 launcher**：DMS 有 display 之后，launcher 的 `getDefaultDisplay`/`createWindow` 应自然恢复；届时看 `splashfb: frame` 与屏幕。
5. 不可行就回退：p76 刷回 `boot-ohos-violet-v88-d039.img`（D039 桌面 + 日志面板可用），p85 刷 stock system 恢复 Android。

## 8. 规矩（血泪教训）

- **不重新初始化 DPU/DSI**；不要盲扫 MDP/寄存器；不读 TLMM（会硬挂 NoC）。
- 内核里读未上电 DPU 子块会 SError panic——d004/d011 调试采样已禁用，别开回来。
- `modprobe`/`insmod` 触摸模块会让系统卡（hung_task），触摸用内置。
- 杀掉 `render_service` 会触发 init 重启策略，可能连带系统重启；`accountmgr` 崩溃 4 次会 `ExecReboot panic`（cfg 里 `"critical"` 已从 3 个文件删除，但 A13 前没持久化验证）。
- 设备侧写脚本一律写成 `D:\trae\hm\tools\*.sh`，用 `wsl -d Ubuntu-22.04 bash /mnt/d/...` 执行；**PowerShell 会展开 `$()`、`$VAR`、反引号，还会把 `|` 后面的 `head/tail/grep` 当 cmdlet 报错**。
- WSL 里的 python 若用 `r"D:\..."` 会在 cwd 下生成字面文件名，必须用 `/mnt/d/...`。
- `hdc file recv` 对 10MB 文件会截断/卡死，别用于大文件。
- 刷机前必须持锁（`shared/device.lock/`，见 §9）；刷完 p85 后 `/system` 是只读，要改文件先 `mount -o remount,rw /`。

## 9. 关键文件地图

| 路径 | 说明 |
|---|---|
| `D:\trae\hm\doc\NEXT_TASK_PROMPT.md` | 原始任务书（含设备/生命线/纪律） |
| `D:\trae\hm\doc\M2_VIOLET_INTEGRATION.md` | M2 标准系统集成设计（fstab/cmdline/分区） |
| `D:\trae\hm\doc\M2_RUNBOOK.md` | 刷 p85/p86 + 回滚步骤 |
| `D:\trae\hm\disp2\DISPLAY_EXPERIMENT_LOG.md` | 全部实验记录（D001–D045） |
| `D:\trae\hm\disp2\D050_dsi_experiment_design.md` | DSI 实验设计（E1–E6，已大部分执行） |
| `D:\trae\hm\release\HANDOFF_OHOS_VIOLET.md` | 总体交接文档（含 M2 章节） |
| `D:\trae\hm\shared\STATE.md` | 状态快照（会过时，以设备实测为准） |
| `D:\trae\hm\shared\device.lock\` | 设备锁协议（mkdir + owner.txt + heartbeat.txt） |
| `D:\trae\hm\tools\comctl.py` | 常驻 COM shell 控制器（**新会话必备**） |
| `D:\trae\hm\tools\devcmds\*.txt` | 通过 comctl 下发的设备命令文件 |
| `D:\trae\hm\tools\a148_send.sh` / `a149_sendfile.sh` / `a150_send.sh` | 下发命令并取回输出 |
| `D:\trae\hm\tools\a007_patch_splash_tree.py` | splash composer 树内补丁（BUILD.gn + hdi_device_impl） |
| `D:\trae\hm\disp2\a\splash_fb_composer.cpp` | composer 源码副本（树内已拷贝） |
| `D:\trae\hm\tools\a099_patch_utd.py` | UDMF 崩溃修复补丁 |
| `D:\trae\hm\tools\a061_gen_installlist.py` / `a062_inject_installlist.py` | install_list.json 生成/注入 |
| `D:\trae\hm\tools\m036_build_m2a5.sh` 等 | 各轮内核构建脚本（配置参考） |
| `D:\trae\hm\tools\m041_build_vendor_a8.sh` | vendor 构建参考（fstab/init cfg/gadget） |

## 10. 给新会话的第一个动作

```bash
# 1) 看设备在不在
usbipd list
# 2) attach + 起常驻 COM
usbipd attach --wsl --busid <bus>
wsl -d Ubuntu-22.04 bash -c "python3 /mnt/d/trae/hm/tools/comctl.py /dev/ttyACM0" &
# 3) 探活
printf 'uptime; param get bootevent.bms.main.bundles.ready' > /tmp/com.cmd
sleep 5; tail -c 4000 /tmp/com.log | sed 's/\r//'
# 4) 查 composer 是否选上
dmesg | sed -n '/splashfb/p' | tail
ls -l /sys/class/graphics/fb0 /dev/fb0 /dev/dri
```

若这些对不上，先按 §8 的规矩排查，再回到 §4。

---

**最后更新**：2026-11-22 20:35（A13 诊断进行中：launcher 在跑但 DMS 无 display，splashfb 打点缺失，怀疑 composer 未选上）。
