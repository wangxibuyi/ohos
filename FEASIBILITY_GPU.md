# GPU / 轻量合成路线可行性评估（2026-12-12 修订版 v2）

设备：Xiaomi Redmi Note 7 Pro（violet，SM6150，GPU Adreno 612）。OHOS 5.0.3 musl 用户态。
**本版基于历史 LOG.md/KGSL_PORT_PLAN.md 全部实验结果修订**（v1 低估了已完成的工作，结论有实质变化）。

## 0. 结论摘要

1. **GPU 硬件其实早就"可用"了——通过本项目移植的 KGSL 模块**（非主线 DRM）：
   - `kgsl_port.ko` 在 6.6 内核上已经验证：CP 能正常起、提交能执行（gputest 5/5 MATCH）、
     full_stop 真掉电冷启动 **650/650 通过**、1000 次冷启动、per-process 页表/动态 CB、
     GDSC→regulator 交接完成（LOG 第 93–103/112–115 轮、KGSL_PORT_PLAN §11–§29）。
   - 当前运行内核 `6.6.22-gpucctest-…` 的 DT **已包含** `gpu@5000000`、`qcom,kgsl-3d0@5000000`、
     `kgsl-smmu@0x50a0000`、`qcom,gpubw`、`qcom,gpupcc@5090000` 节点；模块在
     `/system/usr/gpu/kgsl_port.ko`（当前稳定启动未加载，`insmod` 即可用）。
2. **主线 DRM(mesa/freedreno) 渲染路径不可行，已有硬结论**：R1–R18 证明确实能建卡
   （`/dev/dri/card0|renderD128`、`msm_dpu … bound 5000000.gpu`），但 A612 的 CP 在
   "SQE 首次被 HLOS 唤醒"瞬间必报 `CP_ILLEGAL_INSTR`；微码版本/地址/映射权限/RGMU 状态/
   CP_ME_INIT 内容/厂商寄存器时序/提前拉 zap(PAS13)/安全模式，全部单变量否证；
   R19 证明 bootloader 也没把 CP 预热。⇒ CP 启动权在 bootloader/TZ 的 secure 链路，HLOS 侧无法复制。
3. **真正缺的是"用户态图形入口"**：GPU 提交能力在 kgsl 里（vendor ioctl ABI），但
   - Mesa **GLES** 没有 kgsl 后端（freedreno GL 只会走 drm msm）；
   - Mesa 22.2 **Turnip(Vulkan) 有 kgsl 后端**：树内 `third_party/mesa3d/src/freedreno/vulkan/tu_kgsl.c`，
     meson 开关 `-Dfreedreno-kgsl=true`（`#define TU_USE_KGSL`，且 `-UHAVE_LIBDRM`）。
4. **推荐路线 V：Turnip(Vulkan/ kgsl) + RS Vulkan 后端**，**不需要改内核/写 DT**：
   - Turnip 由 kgsl 直接驱动 Adreno 612（我们 kgsl 已过 650 次冷启动认证）；
   - OHOS 树内已有 Vulkan loader（`third_party/vulkan-loader`，out 里已有
     `packages/phone/system/lib64/platformsdk/libvulkan.so`）；
   - RS 侧代码有 `RS_ENABLE_VK` 分支，构建开关 `graphic_2d_feature_enable_vulkan`（graphic_config.gni:30，当前 false）；
     Skia 树内支持 `skia_use_vulkan`。
   - 渲染结果仍可走现有 composer（CPU 拷贝 fb0，4.9 ms）——GPU 负责把 45 ms 的 CPU 光栅搬走。
5. **工作量（修订）**：路线 V ≈ **5–10 天**（Turnip 构建+部署 1–1.5 d、Vulkan loader 与探针 0.5–1 d、
   RS VK 编译/适配 2–4 d、Skia Vulkan 适配 1–2 d、性能与稳定性验证 2 d）。
   风险：OHOS 5.0.3 的 RS VK 分支成熟度、Skia Vulkan 是否随本版本编译、Turnip 与 kgsl 端口 ABI 细节。
6. **用户态 blob 路线已否证**（bionic vs musl，见 §2）；**轻量合成单独做无收益**（composer 已 4.9 ms，§3）。

## 1. 历史结论（摘要，详见 LOG.md / KGSL_PORT_PLAN.md）

| 轮次 | 内容 | 结果 |
|---|---|---|
| R1 | 主线 msm/adreno + DT（gpu201） | 建卡成功、GPU bound，卡 SQE 微码版本（1.77 < 1.90） |
| R2–R6 | 放宽版本门禁、GMU wrapper 适配 | hw_init 全序列跑通，CP 报 `CP_ILLEGAL_INSTR` |
| R7–R14 | 微码版本/32 位 IOVA/特权映射/RGMU 时序/厂商 CP 寄存器重放 | 全部否证 |
| R11–R18 | 单变量穷尽（含提前加载 zap/PAS13） | 全部否证；判定需 secure 授权 |
| R19 | bootloader 是否预热 CP | 否（CP 寄存器全 0） |
| R20–R30 | 时钟实测、厂商式 CP_ME_INIT、GX retention、SMMU 上下文对照 | 全部否证 |
| 第 93–103 | **kgsl 移植方案**（kgsl_port.ko） | CP 启动成功；650/650 full_stop 冷启动；gputest 全过 |
| 第 107–115 | 软件 GLES（Mesa softpipe）系统级打通、共存栈 | 当前稳定系统即此方案（22 fps CPU 光栅） |

## 2. 用户态 Adreno blob：否证（不变）

2019 vendor `libEGL_adreno.so`/`libGLESv2_adreno.so`/`libgsl.so` 等 readelf NEEDED 全是 bionic
（libcutils/liblog/libion/libsync/libc++/libc），OHOS musl 无法加载。禁止走此路。

## 3. 为什么必须动 GPU（性能数据，不变）

- RS CPU 单线程光栅 ≈45 ms/帧（settings 滑动 22 fps）；composer present 已 4.9 ms（仅 ~10%）。
- llvmpipe（多线程软渲染）实测更差（paint 45 ms vs softpipe 30 ms）→ 已回滚 softpipe。
- partial render=2/4 能到 46 fps 但滑动带条带闪（用户否决）；=3/5 只有 5–9 fps。
⇒ 唯一量级突破 = GPU。

## 4. 路线 V 技术拆解（最终推荐）

### V1. Turnip(Vulkan) + RS Vulkan（推荐，不动内核）
1. **Turnip 构建**（进行中，P1）：musl/ohos 交叉（复用 `/root/mesa-a64/cross-a64.txt`），
   `-Dvulkan-drivers=freedreno -Dfreedreno-kgsl=true -Dplatforms= -Dgallium-drivers=`；
   产物 `libvulkan_freedreno.so` + `freedreno_icd.aarch64.json`。
2. **部署与模块**：`insmod /system/usr/gpu/kgsl_port.ko`（带 vkp 参数默认值），firmware
   `/vendor/firmware`/`/data/firmware` 的 a612_zap 等（历史已推过，需确认当前镜像自带）；
   Vulkan loader 用 out 里的 `platformsdk/libvulkan.so` 或自编。
3. **探针**：自编 `vk_probe`（musl）：枚举 physical device → 创建 device → 分配 buffer →
   跑一次 clear/submit → 读回校验（先不接 UI），确认 Adreno 612 能执行 GPU 命令。
4. **RS Vulkan 后端**：`graphic_config.gni` 打开 `graphic_2d_feature_enable_vulkan=true`，
   重建 `librender_service*.so`（RS_ENABLE_VK 生效）；Skia 走 Ganesh Vulkan。
5. **输出**：RS VK 渲染到缓冲 → 现有 composer（4.9 ms 拷贝到 fb0）保持不变；
   后续可优化为 GPU→CPU 异步回读/双缓冲。
6. **验收**：滑动基准 fps、paint/present 耗时、温度/功耗、画面正确性（无条带）、
   2 轮重启 soak + `release_accept.sh`。

### V2. Turnip + ANGLE（RS 零改动，成本更高）
- 用 ANGLE 的 Vulkan 后端提供 EGL/GLES2/3（RS 现有 GL 路径无需改动），但 ANGLE 不在 OHOS 树内，
  需要引入并交叉编译（≈3–5 周，风险中高），仅在 V1 受阻时考虑。

### 备选（非 GPU）
- **B：修 partial render 的 damage 正确性**（保留 CPU，追 46 fps 无闪）：2–4 天，探索性、风险高；
- **C：现状收尾 + 体验细节**（动画/惯性/输入延迟/预加载）：0.5–1 天，无帧率变化；
- **D：轻量合成**：无收益（composer 已 4.9 ms）；
- **E：blob**：不可行。

## 5. 探针计划（1–2 天）

| 编号 | 内容 | 产出 |
|---|---|---|
| P1 | Turnip(kgsl) musl 构建（进行中，日志 `/tmp/build_tu.log`） | `libvulkan_freedreno.so`+ICD |
| P2 | 设备部署：kgsl insmod + loader + `vk_probe` 枚举/提交/回读 | GPU 是否真的能跑 Vulkan 的硬结论 |
| P3 | RS VK 编译可行性（gn 开关 + 依赖审查，先只编译不刷机） | RS VK 接入工作量确认 |
| P4 | 若 P1–P3 全绿 → 出完整 V1 时间表与里程碑；否则给 B/C 建议 | 决策 |

## 6. 风险与缓解

| 风险 | 影响 | 缓解 |
|---|---|---|
| Turnip 与 kgsl 端口 ABI 差异（ioctl 版本/时间戳/BO 语义） | P2 失败 | kgsl 端口已按 vendor 语义实现并有 gputest 验证；逐 ioctl 对齐+打印 |
| OHOS 5.0.3 RS VK 分支不完整/仅部分可用 | V1 卡壳 | P3 先编译审查；必要时退回 V2(ANGLE) 或 B 路线 |
| Skia Vulkan Ganesh 未随本版本编入 | 需改 Skia 构建 | 树内 BUILD.gn 有 skia_use_vulkan，评估开启成本 |
| GPU 频率/功耗/发热 | 体验 | kgsl 已有 devfreq/governor 与 DVFS 测试数据（§25） |
| 回读带宽限制帧率 | 收益打折 | 异步双缓冲/半分辨率回读实验（不改显示分辨率） |

## 7. 建议
1. 先完成 P1–P3（1–2 天）拿到"kgsl+Turnip 能跑 Vulkan"与"RS VK 可编译"的硬结论；
2. 全绿 → 按 V1 投入，分期交付（每期可回退、可演示）；
3. P2 失败 → 认真评估 V2(ANGLE) 成本，同时并行 B 路线修 partial render；
4. 需要用户确认：允许加载 kgsl 模块 + 刷一次测试 boot（当前为 RAM boot 测试方式，不改分区）。
