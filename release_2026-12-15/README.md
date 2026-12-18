# release_2026-12-15 — OHOS 6.6.22-gpucctest + Vulkan GPU 帧路径（定版包）

本目录是 2026-12-15 定版状态的可复现打包：**文件（13 个）+ 验收/安装脚本 + md5 清单**。
状态：**验收 PASS**（`release_accept_v4.sh`，`accept_v4c.out`：滑屏 77/82 帧 ≤18ms = 93.9%，
中位 16.0ms，p90 17.0ms；fbdump nz=25816；panic=0 / signal_exits=0；photos 冷启动正常）。

设备基线（packaged state 的目标环境）：
- 内核：`6.6.22-gpucctest-ga500e63cb5db-dirty #605`（/root/boot_gpu346.img 引导）
- 系统镜像：全量 VK 镜像 `/root/system_vkglobal.img`（12-15 09:45 刷入；全局宏 ACE_ENABLE_VK/RS_ENABLE_VK/SK_VULKAN）
- Vulkan：Turnip 23.3.6 on kgsl（`/data/vk/libvk236.so` + `icd236.json`，由 `lib2d_graphics` 内置加载；**缺 /data/vk 时 GPU 帧路径会回落到 `libvulkan.so` 而无 ICD → CPU raster**，故本次已将两者收进 bundle）
- 显示：`/etc/unirender.config` = `ENABLED_FOR_ALL`（uni render 必须；缺失会黑屏）

## 内容

| 文件（`files/` 下） | 设备路径 | md5 | 说明 |
|---|---|---|---|
| `system/lib64/lib2d_graphics.z.so` | /system/lib64/ | `66b30f936adb7833e3901ea20afa6df7` | Vulkan GPU 帧后端（a280 回读 stride 修复 + 日志门控） |
| `system/lib64/librender_service.z.so` | /system/lib64/ | `52bac4305a68a14d1034d7c30366a60c` | RS（a264 门控等） |
| `system/lib64/libcomposer.z.so` | /system/lib64/ | `19c2acbd36ea874d36b62ba1d48c32e9` | 合成器（a277/a230 + 日志门控） |
| `system/lib64/platformsdk/librender_service_base.z.so` | /system/lib64/platformsdk/ | `ca78d74c7b973f2876c7b40c54e68814` | RS base（GPU 帧钩子 + 日志门控） |
| `system/lib64/platformsdk/libskia_canvaskit.z.so` | /system/lib64/platformsdk/ | `5c53b6ef7dece9c5d8eed46f0a1017de` | 镜像自带 skia（私有 SK_VULKAN），仅作恢复用 |
| `system/usr/gpu/kgsl_port.ko` | /system/usr/gpu/kgsl_port.ko | `3f4f0a2e6c737d8a44a04aa78c264730` | kgsl 驱动（init 阶段 insmod） |
| `system/etc/init/graphic.cfg` | /system/etc/init/graphic.cfg | `96f0a1d4c2807c7138e35895ff219f9d` | init 配置：insmod kgsl + 启动 vkp_gpu_init.sh |
| `system/bin/vkp_gpu_init.sh` | /system/bin/vkp_gpu_init.sh | `6018f77834ee96f756b94a586897b70b` | 845MHz 常驻（keep_active + userspace set_freq 轮询） |
| `system/etc/param/distributed_file.para` | /system/etc/param/distributed_file.para | `c45c3fad78812e4c668005f88948950a` | `const.distributed_file_property.enabled=false`（LocalMount；内核无 HMDFS） |
| `vendor/bin/ohos_splashprep.sh` | /vendor/bin/ohos_splashprep.sh | `e3d50d1a71287d8f0cbe1cfc757fb743` | 开机脚本 v30（storage_fix 自愈、navpix、perf_pin、ui.first=0、hmsymbolcfg=0 等） |
| `etc_unirender.config` | /etc/unirender.config | `b9caded6cfa7a6a7fb3ab9498cb16c99` | 内容 `ENABLED_FOR_ALL\n` |
| `data/vk/libvk236.so` | /data/vk/ | `67a96f659de2cb1a02bf2de0f74c924b` | Turnip 23.3.6 on kgsl（GPU 帧路径必需的 Vulkan 驱动，`lib2d_graphics` 内置加载） |
| `data/vk/icd236.json` | /data/vk/ | `728ced1c3eb6a236caba392446890a53` | Turnip ICD 描述（101B，指向 /data/vk/libvk236.so） |

`scripts/`：`release_accept_v4.sh`（验收，PASS/FAIL）、`install_release.sh`（安装，幂等）、
`rollback_release.sh`（回滚）、`devq.py` / `push_b64.py` / `pullfile.py` / `pull_lines.py` / `fbdec.py`（串口工具；`pull_lines.py` = 带行号校验/重试的可靠拉取，用于大文件 base64）。
`md5sums.txt`：`files/` 下全部文件的 md5，与设备当前值一致。

## 安装（WSL，串口 /dev/ttyACM0）

```bash
# 前提：设备已 boot 到桌面；WSL 里能看到 /dev/ttyACM0
#   （设备重新枚举后先执行： usbipd.exe attach --wsl --busid 1-1 ）
bash scripts/install_release.sh --reboot
```

- 逐文件比对 md5：一致则跳过（当前设备应全为 `ok ...`）；不一致才 `push_b64.py` 推送到
  `/data/pkg_*.b64` → `base64 -d` → `chmod` → `cp` → `sync`（先 `mount -o remount,rw /`；/vendor 单独 remount）。
- 全新镜像重刷后安装会传输全部 11 个文件（约 39 MB，console ~66 KB/s，约 10–15 分钟）。
- 安装完设 `persist.rs.gpu.frame=1`、`persist.rs.gpu.log=0` 并重启（boot 脚本约 84s 完成自检：
  `safesplash27: frame → navpix ok → storage_fix restart/ok → perf_pin → done`）。
- 重启后验证：`bash scripts/release_accept_v4.sh`（约 3–4 分钟）。

## 回滚

```bash
bash scripts/rollback_release.sh            # 关 GPU 帧路径 → CPU raster（~22fps），立即生效
bash scripts/rollback_release.sh --libs     # 另用 /data/lib_bak 备份还原旧库（需重启）
```

完整 factory 回滚：重刷系统镜像 `fastboot flash system /root/system_vkglobal.img`（/data 保留），
再按上表重写 /system、/vendor 文件（或者刷 `/root/release/system_lib3.img` 得到 12-14 之前的库集）。

## 已知限制（非阻塞，定版时确认）

- 相机不可用（`LIFECYCLE_HALF_TIMEOUT`，无相机硬件/驱动）。
- 系统无 EGL/GLES（镜像本身没有 libEGL/GLES；UIFirst 因此禁用：开机脚本设 `rosen.ui.first.enabled=0`）。
- 内核无 HMDFS（`CONFIG_HMDFS_FS` 未开）→ 用 `distributed_file.para` 关闭 hmdfs，走 LocalMount（/storage/media/100/local ← ext4 p87）。
- 首次 boot 时 accountmgr 偶发收不到 storage_manager 的 5003 SA → 存储未挂载 → 由开机脚本 `storage_fix()` kill 并重启 accountmgr/storage_manager/storage_daemon 自愈（`storage_fix restart → ok`）。
- RS 启动偶发在 Skia 字体扫描崩溃 → 通过 `persist.sys.graphic.hmsymbolcfg.enable=0` 规避（开机脚本设置）。
- `distributedcalc` 首次打开会弹系统的运行时权限对话框（`ohos.permission.DISTRIBUTED_DATASYNC`，由 `com.ohos.permissionmanager.GrantAbility` 显示，窗口名 `permissionDialog1`）。点右侧按钮（1080×2340 坐标约 `(810,1335)`）关闭后计算器 UI 正常显示；之后再次打开不再弹框（`dialogShownResults:false`）。桌面和其它应用不受影响。
- 诊断日志默认关闭：`persist.rs.gpu.log=0`；排查时 `param set persist.rs.gpu.log 1` 并重启 RS 可开启
  `[VKBE]`/`raster frame`/`a272`/`a209` 等日志；`dmesg` 中 `splashfb:` 现仅剩 `SPL`（a279 一次性）与少量启动行。
- 桌面图标顺序会随启动历史变化；脚本按坐标点击前请以当前 fbdump 截图为准。

## 相关文档

- `..\RELEASE_2026-12-15.md`（定版说明与验收记录）
- `..\VULKAN_PROGRESS.md`（详细开发日志 12-12 ~ 12-15）
- `..\DRIVER_TRIAGE_SUMMARY.md`（相机/WiFi/外设结论）
- 验收输出：`..\accept_v4c.out` 等
