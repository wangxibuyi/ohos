# 把开源鸿蒙移植到红米 Note 7 Pro（Redmi Note 7 Pro / violet）

本仓库记录把 **开源鸿蒙 OpenHarmony 5.0.3（arm64）** 移植到 **红米 Note 7 Pro**（代号 violet，
高通骁龙 675 / **SM6150**，Adreno 612 GPU，WCN3990 WiFi，6.3" 1080×2340 屏幕，Novatek 触控）的
**最终源码与成果**。

> **本项目完全由 AI 完成**：需求分析、内核/驱动代码、OpenHarmony 图形栈调试、脚本与文档、编译与
> 上机验证，全部由 AI 代理（DeepSeek 模型 + DeepSeek Harness 工具链）完成，没有人工编写代码。

本仓库只保留**最终源码**（驱动、显示/触控源码、启动脚本、验收脚本）+ **实验日志** + **构建材料**，
不包含中间产物（截图、测试输出、备份镜像等）。厂商固件/专有二进制不随仓库分发；
**可刷机镜像包（system.img / boot.img / overlay）放在 GitHub Releases**（见下）。

## 项目进度

### ✅ 已完成

| 项目 | 说明 |
| --- | --- |
| 内核启动与基础系统 | 自编 Linux 6.6 内核（基于设备 `/proc/config.gz` 重建配置），OpenHarmony 5.0.3 完整启动进入桌面；启动脚本 `src/boot/ohos_splashprep.sh` 负责配置与自愈 |
| 显示（DPU / DSI / 面板） | SM6150 DPU（`dpu_sm6150`）、DISPCC（`dispcc_sm6150`）、DSI 控制器/PHY 与 NT36672A 面板驱动（`r356_dsi`、`r357_display`、`disp2_src`）适配并点亮屏幕；fb0 / 开机 splash 合成器 `splash_fb_composer` |
| 触控 | Novatek NT36xxx 触控驱动（`nvt_touch_f7b`）移植；手势、握持区域、自检等扩展（`lct_tp_*`） |
| GPU / 图形加速 | 移植 KGSL 驱动（`kgsl_port.ko`）驱动 Adreno 612；GPU 频率保持 845 MHz（userspace governor + keep-alive 循环）；OpenHarmony Render Service 的 Vulkan/Skia GPU 帧路径（`VkbeGpuFrameBackend`）打通并修复回读行距 bug（4352→4320，消除 8px 黑斜线） |
| 桌面 60 fps | 桌面、设置、计算器、时钟、相册、备忘录等应用可用；滑动帧率 ~60 fps（90% 帧 ≤18 ms）；三连重启回归、20 次滑动压测通过（release 2026-12-15） |
| 存储自愈 | 开机脚本内的 `storage_fix()`（accountmgr / storage_manager / storage_daemon 重启）修复 `/storage/cloud|media/100` 未挂载问题，相册等功能恢复 |
| 验收 / 回滚 | `src/boot/release_accept_v4.sh` 自动化验收；安装/回滚脚本与 60fps 版本已交付 |

### ❌ 未完成 / 进行中

| 项目 | 状态 |
| --- | --- |
| **WiFi（WCN3990 / ath10k_snoc）** | **进行中，未打通**。已完成：6.6 内核 WiFi/QRTR/REMOTEPROC 配置、DT 适配、MPSS modem（PAS）启动、glink/IPCRTR/QRTR 通信、rmtfs/tqftpserv/pd-mapper 用户态服务、QMI 全链路（board-2.bin、BDF、CAL、FW ready、wlan mode 0）。**卡在 HTC**：`ctl_resp never came in (-110)`，固件不写 CE1/CE2 目标 ring（`current_drri=0`）。已排除：>4GB DMA（`mem=2G` 实验）、SMMU fault（gfsr=0）、iommu probe（mainline arm-smmu 不支持 `qcom,qsmmu-v500`）、msa-fixed-perm、qcm2290/通用固件替换等。 |
| 相机 | 未开始。camera_service 需要 HDF + camera_host_service（/vendor 无 HDF，SA 5100 缺失），需先搭 HDF 运行环境 |
| 音频 / 传感器 / 蓝牙 / 蜂窝 | 未做（modem 可启动但 AP 侧无 RIL/蜂窝；蓝牙等未适配） |
| 其他外设 / 功耗 | 未系统开展 |

## 可刷机镜像包（Release）

最新可用的完整镜像包见 **GitHub Releases**：

**https://github.com/wangxibuyi/ohos/releases/tag/release-2026-12-18**

| 资产 | 说明 | md5 |
| --- | --- | --- |
| `system.img` | OHOS 系统镜像（全量 VK 编译，ext4 raw，1.61 GB） | `8d84d5b389c95b81b5798f70ae945ef5` |
| `boot.img` | boot 镜像（内核 6.6.22-gpucctest #648 + wcn3990 设备树，10.9 MB） | `c70f660957efc0c8f0b59543781065bc` |
| `release_overlay.zip` | 定版 overlay（13 个文件）+ 安装/回滚/验收脚本 + 刷机说明 | — |

刷机：`fastboot flash boot boot.img` → `fastboot flash system system.img` → 开机到桌面后
解压 overlay 运行 `bash scripts/install_release.sh --reboot`；详见 `release_overlay.zip` 内 README。

## 仓库结构

```
README.md              本文件（项目介绍 + 已完成/未完成项目）
BUILD.md               构建说明（内核 / boot 镜像 / OHOS 补丁的复现步骤）
LICENSE                MIT
docs/                  实验日志
  VULKAN_PROGRESS.md   图形 / 显示 / GPU 的完整实验日志
  WIFI_B_PROGRESS.md   WiFi（WCN3990 / MPSS / HTC）的实验日志
  LOG.md               全程实验记录
  EXPERIMENT_LOG.md    早期实验日志
src/
  touch/               Novatek NT36xxx 触控驱动（最终版）：nvt_touch_f7b/ + lct_tp_*.c/h（手势、握持、自检等）
  display/             SM6150 显示驱动（最终版）：dispcc_sm6150/、dpu_sm6150/（含 reference/）、
                       r356_dsi/、r357_display/、disp2_src/（面板 NT36672A、DSI 控制器等源码）、
                       splash/（开机动画与 fb 合成器 desk/splash 源码）
  boot/                ohos_splashprep.sh（开机配置/自愈/调频脚本，最终版）、release_accept_v4.sh（验收脚本）
build/                 构建材料：pack_boot.py（boot 镜像打包）、cmdline.txt
dt/                    设备树源：violet-wcn3990.dts（wcn3990 WiFi 节点）
kernel/                内核构建材料：config/violet-6.6.config、patches/violet-kernel-6.6.patch
ohos-patches/          OHOS 用户态补丁：60 个仓库补丁 + map.txt（全部检测到实质改动的仓库；核心 graphic_2d / graphic_surface / window_manager / skia / mesa3d）
```

> 说明：按“只保留最终源码 + 实验日志”的要求整理——中间过程的部署/调试工具、测试输出、截图、旧版本
> 备份、迭代用的提示文档等均不包含在当前版本中；更早的文档仍可在本仓库历史提交
> （commit `612b0247`）中查阅。

## 许可

本仓库源码与脚本采用 **MIT License**（见 `LICENSE`）。其中涉及第三方组件（OpenHarmony、Linux
kernel、Mesa、Skia 等）的适配代码与补丁版权归各自上游所有，遵循各自许可证。
