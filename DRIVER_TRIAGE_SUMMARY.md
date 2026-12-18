# 相机 / WiFi / 外设 排查结论汇总（2026-12-14）

> 来源：三个离线排查子代理产出的
> `DRIVER_CAMERA_TRIAGE.md`、`DRIVER_WIFI_TRIAGE.md`、`DRIVER_GAPS.md`（同目录）。
> 本文只做结论与排期汇总，细节和证据链见原文。

## 1. 相机（Redmi Note 7 Pro / SM6150 / 索尼 IMX586）

**结论：当前内核与用户态都不具备，需自研两层，量级 35–45 人日。**

- 内核侧：定版内核 `# CONFIG_MEDIA_SUPPORT is not set`，无 CAMSS/CCI/camcc/ISP；
  SM6150 CAMSS 主线支持 2026-04 才进入，需要回移到 6.6；
  IMX586 无主线驱动，需自写。
- 用户态：无 UHDF devhost / camera_host / VDI；Android 9 厂商 HAL（bionic + HIDL 2.4）
  无法在 OHOS musl 上复用。
- 工作量：内核 CAMSS 20–32 人日；OHOS 相机 HAL/VDI 16–26 人日；合计 **35–45 人日**
  （单人 7–9 周，双人约 4–5 周）。

## 2. WiFi（WCN3990）

**结论：缺内核栈；建议先 USB WiFi 网卡过渡（1–3 天出 wlan0），主线路线需先做 1–2 天探针。**

- 定版内核无 `CONFIG_CFG80211/MAC80211`，无任何 802.11 驱动。
- 用户态是齐的（wifi_hal_service、libwpa_sys、wpa_supplicant.conf）。
- 芯片 WCN3990 固件在 modem 分区 `NON-HLOS.bin` 内（`wlanmdsp.mbn`），
  当前 vendor 无 `/vendor/firmware`、fstab 未挂 modem。
- 路线 A（过渡，推荐先做）：USB WiFi dongle（RTL8188/8192/8812 系）——
  内核补 xHCI/HOST 3 处配置 + DT `dr_mode`，1–3 天出现 wlan0，可验证 OHOS WiFi 框架全链路。
- 路线 B（原生）：主线 ath10k + ath10k_snoc，最大未知是 TZ/PIL 启动 WCN3990 固件；
  先做 1–2 天探针（提取 wlanmdsp.mbn、判断能否走 mdt loader 路径）再决定。

## 3. 外设（振动 / 闪光灯 / 按键 / SD / NFC / 蓝牙 / 音频）

**结论：先打通 HDF 用户态底座（P0，1–2 周），再分三批推进。**

- **P0 前置**：HDF 用户态底座（`hdf_devhost`/`hdf_devmgr` + 一个最小 HDF light 驱动）。
  当前 vendor 无 `hdf_devmgr`、无 `hdf_devmgr.cfg`；不打通它，后续所有 HDF 外设
  （含蓝牙、传感器、音频）都无从谈起。
- 第一批（低风险，改 .config + DT 即可）：振动 / 闪光灯 / 按键 / SD 卡 / NFC 模块。
- 蓝牙（WCN3990 同封装）：内核 1–3 天 + OHOS BT 栈对接 1–3 天；需 DT 从 CAF
  `qcom,msm-geni-serial-hs` 改 mainline `qcom,geni-uart`，加 `qcom,wcn3990-bt` serdev 子节点，
  固件从 2021 `BTFM.bin` 提取 `crbtfw21.tlv`/`crnv21.bin`。
- 音频：先做 LPASS + `SND_SIMPLE_CARD` + TAS2563 的最小 DT 探针（2–3 天）判断路线。

## 4. 建议排期（在「流畅度优先」前提下）

| 顺序 | 事项 | 量级 | 风险 |
|---|---|---|---|
| 0 | GPU 帧调度问题收口（见 VULKAN_PROGRESS.md；若不可行则回 CPU 优化） | 2–5 天 | 中 |
| 1 | USB WiFi 过渡（出 wlan0） | 1–3 天 | 低 |
| 2 | HDF 用户态底座 | 1–2 周 | 中 |
| 3 | 第一批外设（振动/闪光灯/按键/SD/NFC） | 1 周 | 低 |
| 4 | 蓝牙 | 3–6 天 | 中 |
| 5 | 相机（若确定要做，双人 4–5 周） | 35–45 人日 | 高 |
