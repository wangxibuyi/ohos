# 设备恢复 / 夜间挂死处理（2026-12-05 00:25 写）

当前状态：设备因 gpu248（R43 early_initcall 读 GPU 寄存器）卡在开机，USB 不枚举。
需要**物理长按电源键 10 秒**断电重启。

## 快速恢复（推荐：2 分钟回到可用基线）
1. 长按电源 10 秒 → 松手。
2. 立刻按住 **音量减 + 电源** 进入 fastboot（屏幕出现 FASTBOOT 字样、图标会显示）。
3. 在 WSL 执行：
```bash
cd /root
usbipd.exe bind --force --busid 5-1 2>/dev/null   # 若未 bind 过
usbipd.exe attach --wsl --busid 5-1
fastboot devices                 # 应看到 1fc7de7c
fastboot flash boot /root/boot_gpu246.img
fastboot reboot
```
`boot_gpu246.img`（md5 `7535086bff617fbcc4d1b3296af31408`）是已验证可启动的基线（wrapper init 正常、显示正常、CPU cpufreq/thermal 全可用、GPU 卡在 CP ILLEGAL_INSTR——即我们研究的现状）。

## 备用
- 若想完全回到 OHOS 干净态：`/root/back_to_ohos.sh`
- 若 fastboot 也进不去：长按 10 秒后正常开机即可，gpu248 只会卡在开机（不会变砖，bootloader 完好）。

## 之后可用的一键实验环境（gpu249）
`/root/boot_gpu249.img`（md5 `0f4d293ecf485bc5f25354721b29873c`）：在 gpu246 基础上加了 **hrtimer 硬中断看门狗**（触发 hw_init 后 25 s 若无结果直接 `emergency_restart()`，从硬中断调用，即使 workqueue 卡死也能重启）——以后所有“可能挂死”的触发实验都可无人值守自恢复。
