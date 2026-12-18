# M2 violet 集成 — 冒烟测试运行手册（M2-A1）

> 状态：待 M1 产出 `out/arm64/packages/phone/images/system.img` 后执行。
> 设备锁：**任何设备/主机 fastboot 操作前必须持 `shared\device.lock\`**。

## 0. 已就绪产物（主机侧）

| 产物 | 路径 | 大小 / sha256 |
|---|---|---|
| M2-A1 boot（D039 kernel + 标准 ramdisk + M2 cmdline） | `build/m2/boot-ohos-violet-m2a1.img` | 9,723,904B / `6bf0e1a68d4a26efdb5d963d8f021c0ca10149c24235f14c176a1cd09551166c` |
| 最小 /vendor（fstab.violet + init.violet.cfg） | `build/m2/vendor-violet-min.img` | 67,108,864B / `b04f88793f1b8133676c52bdef4a0b1cfdcfe911a233c153a62fbaec4c92241b` |
| M1 system.img（待产出） | `out/arm64/packages/phone/images/system.img` | 待定（须 ≤ p85 3.5GiB=3,758,096,384B） |
| stock 回滚 | `dump_img/stock/violet_images_9.5.23_.../images/{system,vendor,boot}.img` | system `e613b2f4…`、vendor `1e118bec…` |

cmdline 要点：`hardware=violet` + `ohos.boot.hardware=violet` + 两条 `ohos.required_mount`（system→p85@/usr、vendor→p86@/vendor）；`/data` 不挂（p87 实测为 **f2fs + FBE**，不碰）。

## 1. 进 fastboot

用户长按 **音量下 + 电源** ≈10s。主机确认：

```powershell
usbipd list | Select-String '2-1'     # 期望 18d1:d00d ... Shared
usbipd attach --wsl --busid 2-1
wsl -d Ubuntu-22.04 bash -c "fastboot devices"
```

## 2. 写 p85 / p86（破坏性；stock 可回滚）

先持锁（`shared\device.lock\owner.txt`），然后：

```bash
wsl -d Ubuntu-22.04 bash /mnt/d/trae/hm/tools/m002_flash_system.sh --mode flash --yes \
  --system /root/ohos50/OpenHarmony-v5.0.3-Release/OpenHarmony/out/arm64/packages/phone/images/system.img \
  --vendor /mnt/d/trae/hm/build/m2/vendor-violet-min.img
```

脚本会：校验 ext4 magic、比对分区上限（默认 SYSTEM_CAP=3GiB，如果 M1 镜像更大需 `SYSTEM_CAP=3758096384` 覆盖）、写 system/vendor、回读分区大小、`fastboot reboot`。

## 3. RAM 启动 M2-A1（p76 不动）

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File D:\trae\hm\tools\d017_boot_v52.ps1 -Image D:\trae\hm\build\m2\boot-ohos-violet-m2a1.img
```

观察点：

- 屏幕（我们的 d017fb splash console）应出现 OHOS init first stage 日志：mount p85→/usr、`switch_root`、init second stage 读 `/system/etc/init.cfg`、`start ueventd`/`watchdog_service`/`samgr` 等。
- 若 USB gadget 出现（`usbipd list` 看到 `1d6b:0104`），尝试 attach + relink 后 `hdc shell` 进标准系统（标准系统是否带 hdcd 取决于镜像，可能没有）。
- 预期失败点（可接受）：`mount_fstab /vendor/etc/fstab.violet`、SELinux 未启用、HDF display/input 服务缺驱动、`/data` 相关。

## 4. 取证

- 屏幕日志（用户目视）。
- 回 p76 后拉 pstore：`hdc shell "cat /sys/fs/pstore/console-ramoops-0" > disp2/m2a1_pstore.txt`。
- 若标准系统起来且有 gadget，可尝试 hdc；否则以 pstore/屏幕为准。

## 5. 回滚

```bash
# 回 stock Android
tools/m002_flash_system.sh --mode restore-stock --yes
# 只回 D039 桌面（p76 未动则无需）
fastboot flash boot dump_img/boot-ohos-violet-v88-d039.img
```

## 6. 已知风险

- p85 容量：rich system.img 可能接近/超过 3.5GiB → 需先看实际大小，必要时裁剪（去掉 test/docs/大字体等）或改 `SYSTEM_CAP` 并确认 fit。
- p86 被替换为 64MB 最小 vendor：**stock Android 无法再启动**，直到 `restore-stock`。
- 标准系统没有 hdc 服务时，只能靠屏幕 + pstore，不要假定能远程登录。
- `fastboot flash system` 3GB 级写入耗时数分钟，中途断电会损坏 p85（可重刷）。
