# OHOS on Qualcomm SM6150 — bring-up notes (GPU / WiFi / kernel)

Personal research notes and work-in-progress for running **OpenHarmony 5.0.3 (arm64)** on a
Qualcomm **SM6150** phone (MSM6150 class, Adreno 612, WCN3990 WiFi, mainline-style 6.6 kernel).

The repository is primarily a **documentation + patches + tooling** record. It does **not**
contain vendor firmware, device images or extracted binaries (build instructions instead).

## What is here

| Area | Status | Where |
| --- | --- | --- |
| GPU / display acceleration (KGSL port, Adreno 612, 845 MHz, 60 fps compositing) | **working**, released 2026-12-15 | `RELEASE_2026-12-15.md`, `VULKAN_PROGRESS.md`, `KGSL_PORT_PLAN.md`, `release_2026-12-15/` |
| WiFi (WCN3990 / ath10k_snoc / MPSS) | **in progress** — modem bring-up + QRTR/rmtfs/pd-mapper works; HTC `ctl_resp (-110)` unresolved | `WIFI_B_PROGRESS.md`, `DRIVER_WIFI_TRIAGE.md` |
| Camera | triage only (needs HDF + camera_host_service) | `DRIVER_CAMERA_TRIAGE.md`, `DRIVER_GAPS.md` |
| Kernel config / DT work | notes and patches in docs | `NEXT_SESSION_PROMPT.md`, `GPU_V2/patches/`, `GPU_V2/tools/` |

## Highlights (graphics)

- Ported KGSL (`kgsl_port.ko`) for Adreno 612; userspace `userspace` governor + keep-alive to
  hold 845 MHz; desktop and app UI run at ~60 fps (90% of frames ≤ 18 ms on swipe).
- OHOS Render Service composition path debugged: `Skia` GPU frame backend via Vulkan
  (`copyToStaging` / `readback`), fixed readback row-stride bug (4352 vs 4320) that caused an
  8 px black diagonal line per 1088 px row.
- Workarounds shipped in `/vendor/bin/ohos_splashprep.sh` (boot-time): force CPU render flag,
  UIFirst disabled (no EGL in this build), storage self-heal, GPU frequency init.
- One-command install / rollback / acceptance scripts in `release_2026-12-15/` and
  `release_accept_v4.sh`.

## Highlights (WiFi research)

- Mainline-ish 6.6 kernel config derived from the device's `/proc/config.gz` plus
  CFG80211/MAC80211/ATH10K/ATH10K_SNOC/QRTR/REMOTEPROC/QCOM_Q6V5_PAS etc.
- MPSS modem booted via PAS from `/system/lib/firmware`; glink/IPCRTR/QRTR working.
- User-space ARM64 `rmtfs`, `tqftpserv` and `pd-mapper` (Alpine/Debian builds) are required so
  the modem's WLAN PD comes up (`firmware-5.bin`, `board-2.bin`, BDF download, CAL report and
  `wifi fw ready event received` all complete).
- Current blocker: after `ath10k_snoc_hif_start` the firmware never writes the CE1/CE2
  destination rings (`current_drri = 0`), so `ath10k_htc_wait_target` times out with
  `ctl_resp never came in (-110)`. QMI/HTC/CE host-side configuration completes. `mem=2G`
  rules out >4 GB DMA. SMMU is vendor `qcom,qsmmu-v500` (not supported by mainline arm-smmu);
  S2CR writes do not stick from Linux, and no global SMMU fault is recorded. Details and failed
  experiments are in `WIFI_B_PROGRESS.md`.

## Repository layout

```
GPU_V2/                  main working docs, patches, tools, release bundle
  VULKAN_PROGRESS.md     long log of the graphics bring-up (root causes, fixes, measurements)
  WIFI_B_PROGRESS.md     WiFi bring-up log (modem/WCN3990/QRTR/HTC investigation)
  KGSL_PORT_PLAN.md      KGSL kernel-port design/notes
  LOG.md                 chronological experiment log
  patches/               composer / graphics patches
  tools/                 kgsl selftest, qemu smoke, soak/acceptance helpers (sources + scripts)
  release_2026-12-15/    release README, md5 list, install/rollback scripts
NEXT_SESSION_PROMPT.md   state snapshot + next-step instructions
HANDOVER.md              handover notes
EXPERIMENT_LOG.md        raw experiment log
...                      other notes (camera triage, driver gaps, plans)
```

## Notes

- Some documents are Chinese; they are the raw working log, kept verbatim.
- Local paths like `D:\trae\...` and the test-device serial are left as-is (no secrets).
- Patches are provided as diffs against the corresponding upstream projects
  (OpenHarmony `graphics_*`, Mesa, Skia, Linux 6.6); those remain under their own licenses
  (Apache-2.0 / MIT / BSD-3-Clause / GPL-2.0).

## License

Documentation and scripts in this repository are released under the **MIT License**
(see `LICENSE`). Third-party code and patches keep their original licenses.
