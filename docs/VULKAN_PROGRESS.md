# Vulkan/GPU 渲染进展（2026-12-12 20:55）

## 结论摘要
Turnip(Mesa) + 自研 kgsl_port 内核驱动能在设备上跑通 Vulkan 与 Skia GPU 渲染，
**但重负载绘制会把 GPU 挂死（RGMU fault → 系统 freeze 后自动重启）**，尚未达到可集成 RS 的稳定性。

## 已验证可用（Adreno 612 / kgsl / 1080x2340）
- Vulkan 1.2.224 Turnip，kgsl render node，DMA/BO 正常；triangle/fill 基准此前已 PASS（210fps@fill）。
- Skia `GrDirectContext::MakeVulkan` 成功（关键修复：`vkGetProcAddress` 的实例/设备句柄用法，见 b141）。
- `SkSurface::MakeRenderTarget` GPU 表面可用；`MakeFromBackendTexture` 包装仍失败（caps 格式校验，暂不阻塞）。
- 实测（本机、稳定不挂）：
  - clear+flush：**2.4 ms/帧**（60 次连续提交无异常）
  - 30×30 圆角矩形/帧：**6.41 ms/帧**
  - 1 矩形/帧：~5 ms/帧（含 flush 固定开销）
  - 首次文字绘制：844 ms（字形图集一次性构建）；snapshot 0.03 ms
- 与 CPU 光栅对比：现网 RS CPU 光栅 ~45 ms/帧（22fps），纯 GPU 绘制吞吐显著更高。

## 阻塞问题（当前最大风险）
| 负载 | 结果 |
|---|---|
| 60 次 clear 提交 | 稳定 |
| 30 帧×30 矩形 | 稳定 6.4ms/帧 |
| 30 帧×100 矩形 | **挂死** |
| 30 帧×（50 矩形+10 行文字） | **挂死** |
| 20 帧 drawUI（600 矩形+120 文字） | **挂死** |

现象：内核日志出现 `RGMU Fault ... FENCE_CTRL:0x0`、`kgsl-3d0: hwfault=00000000` 循环，随后系统冻结/重启；
挂死后 Turnip 枚举返回 0 设备，需重启恢复。无 cache 标志（默认 kgsl flags）与 WRITEBACK|IOCOHERENT 标志下均会触发，
说明不是 BO cache 配置问题。文字/纹理路径是重点嫌疑（大负载含图集纹理），也可能是 kgsl 命令提交批次上限/围栏。

## 设备当前状态
- /system 已部署：`libvulkan.so`（自建 patched loader）、`libvulkan_freedreno.so`（Turnip，最新 md5 `9207af816dddc0ab17c0c222cad736bb`，默认 cache flags）、`libdrm.so`、`libskia_canvaskit.z.so`（VMA 版）、`librender_service_base.z.so`（含 VkGpuFrameBackend 实验代码）。
- `persist.rs.gpu.frame=0` → RS 走 CPU 光栅回退，**系统界面正常 22fps，不影响使用**。
- swapchain 隐式层已重命名为 disabled（否则 vkCreateDevice 被层拦截失败）。
- 探针集合在 /data/vk（skp/skq*/libvulkan* 等）。

## 2026-12-12 21:05 追加：已定位到「纹理路径」挂死
- `skq7`（先 30 帧纹理贴图，再 30 帧纯文字）：`V0 RT ok` → `V1 img=<ptr> 创建成功` → **第一帧纹理绘制即挂死**（无后续输出，系统冻结重启）。
- 说明：几何/纯色/圆角矩形稳定（6.4ms/帧），**采样纹理（SkImage→GPU texture→sampler）是第一触发点**；文字之所以"首次能画一次"，大概率是字形图集为单次上传，重复绘制时才触发同样问题。
- 另：swapchain 层已禁用（loader 日志 "Found no files"），系统当前 param=0 走 CPU 光栅，界面正常。

## 2026-12-13 08:55 事故与恢复（重要教训）
- 现象：8:40 起用户看到屏幕大部分黑屏、仅底部白条+导航栏；进程 render_service/launcher/systemui 都在，但 UI 不绘制。
- 原因：昨晚 18:31 部署的「实验版」图形库用 `graphic_2d_feature_enable_vulkan=true` 编译，会额外定义 `RS_ENABLE_VK/ACE_ENABLE_VK`，
  使 `Drawing::TextureInfo` 等**公共结构体布局改变**（`#ifdef RS_ENABLE_VK` 成员），与未重编的系统库 ABI 不兼容 → 事务 marshalling 崩溃、UI 无法绘制。
- 恢复：用备份/系统镜像还原 4 个库到已知可用版本（md5 校验）：
  `/system/lib64/librender_service.z.so` = `cd38ca9f9d097d990224e4068228d822`
  `/system/lib64/platformsdk/librender_service_base.z.so` = `c4afc816e394cbdb01787ab173cc07e4`
  `/system/lib64/platformsdk/libskia_canvaskit.z.so` = `1e2e14d71079246fded474b3df7a1be2`
  `/system/lib64/lib2d_graphics.z.so` = `8588e8274483cab4a8c9c85b8a4b0e22`（自 `system_lib3.img` 用 debugfs 提取）
  重启后屏幕恢复正常（fbdump 全屏内容正常）。
- 规则（以后必须遵守）：
  1. **禁止**用 `graphic_2d_feature_enable_vulkan=true` 编系统库；GPU 帧后端要放在独立 .so / 独立进程，不改公共头。
  2. 每次部署系统库前先建 md5 备份；部署后先 fbdump 确认渲染，再交用户。
  3. GPU 挂死测试只在独立探针进程里做，避免影响 UI。

## 下一步（按优先级）
1. 缩小挂死范围：单纹理（1x1 纯色 sampler）连续 30 帧、单文字单帧×30、矩形+纹理混合，定位是否纹理/图集触发。
2. 若确认纹理路径：检查 Turnip kgsl 的 image/BO 绑定、sampler 描述符、以及 `tu_kgsl` 提交 fence 处理。
3. 若确认提交批次：在 command buffer 满时强制 flush（检查 ringbuffer 写入边界/IB 大小）。
4. 稳定后：RS raster surface 改 GPU 渲染 + 回读（linear WB image → NativeBuffer virAddr），目标帧时间 ~12ms。
5. 风险兜底：属性 `persist.rs.gpu.frame` 一键回退 CPU。

## 2026-12-13 19:20 纹理挂死隔离实验（关键结论）
- **核心规律：任何"包含纹理采样"的提交之后的【下一次提交】必挂 GPU**；空提交、纯色提交、纹理提交都一样挂。**单次提交内**含多帧纹理则正常（20 帧已通过）。
- 证据（探针 `vktex9`，512×512 RT，OPTIMAL，`loadOp=DONT_CARE` + 显式 `vkCmdClearColorImage`，`CLEARCMD=1`）：
  | 场景 | 结果 |
  |---|---|
  | 单进程：upload + 帧0 纹理 + 帧1 纹理 | 第 3 次提交挂（`wait-f1 -> 2`） |
  | 单次提交 5 帧 / 20 帧纹理（`ONECB=1`） | PASS |
  | 纹理提交后插入空提交（`SLOT=1`） | **空提交也挂** ⇒ 与下一次提交内容无关 |
  | 绑描述符但不采样（`NOSAMPLE=1`）10 次提交 | PASS ⇒ 采样本身触发 |
  | 同 CB 内两次带采样 renderpass（`TWO=1`） | 第 2 次提交挂 |
  | 跳过纹理上传（`NOUPLOAD=1`） | 仍挂 |
  | 纹理 1×1 / 64×64 / 512×512（`TEXSZ`） | 均挂 |
  | LINEAR / OPTIMAL / `TU_DEBUG=sysmem` | 均挂 |
  | 纯色多提交 120 帧 | PASS |
- 已排除变量：纹理上传、描述符绑定、清除方式（loadOp/ClearColorImage）、命令缓冲复用/释放、抢占（`adreno.nopreempt=1`）、保活（`vkp_keep_active=1`）、CCU invalidate（新增内核参数 `no_ccu_inv=1` 后实测仍挂）、RT 尺寸/平铺、纹理尺寸、tiled 纹理（`O10` 同样挂）。
- 挂死现场（`vkp_verbose=Y`）：
  `VKT cp_fault[hang]: hwfault=00000000 cpint=00000000 protect=00000000 status1=81034106 sqectl=00000001 rbbm_int=00000000 rptr=174 wptr=195`
  `gpu fault ctx 1 ts 2 status 00E514E5 rb 00ae/00c3 ib1=0x500257000/rem=0 ib2=0x500231000/rem=0`
  随后 RGMU Fault PCC_DEBUG 循环 + `gx is stuck on`；早前页故障落在 RT BO+0x100（CCU 写）。
  ⇒ CP 停在提交尾部（CCU 失效 / 上下文切换区段），GPU 侧表现为"采样后的渲染未完成或缓存刷新等待超时"。
- 下一步（按优先级）：
  1. 完善内核转储：补 IB 内容（IB1 基址 + 剩余 PM4）与 RB 字（当前 `VKT rb[]` 未打印，需查 hostptr/current-rb 指针）→ 确认 CP 停在哪条包；
  2. 对照 vendor 4.14 kgsl 的 TP/UCHE 初始化与 a6xx `cache flush` 序列；检查 turnip 每次提交尾部是否有自定义 flush 依赖；
  3. 对照上游 turnip `tu_knl_kgsl.cc`（23.x/26.x）的 submit/fence 实现差异（上游修过 single-queue timestamp waits 等）；
  4. 结论：GPU 帧后端"按批提交（K 帧/提交）"无法绕过该问题（第二次提交即挂），根因解决前 GPU 路线不可集成。
- 设备当前状态：`/system` 为库存图形库 + 库存 `kgsl_port.ko`（探针与实验 turnip/loader 全在 `/data/vk` 侧）；`persist.rs.gpu.frame=0` 走 CPU 光栅，界面 22fps 正常可用。

## 关键文件/脚本
- Skia 探针源码：`/root/skprobe/{skia_vk_probe.cpp,skq*.cpp}`，编译配方见 b139（真实 ninja flags + lld + musl 解释器）。
- Vulkan 纹理探针：`/root/vktex/vktex.c`（及 `vktex9.c`，带 `ONECB/SPLIT/SLOT/NOSAMPLE/NOUPLOAD/TWO/CLEARCMD/TEXSZ` 环境变量），设备侧 `/data/vk/vktex9`。
- 内核调试模块：`drivers/gpu/kgsl_port`（`Kconfig` 外编），新增参数 `no_ccu_inv`（跳过提交尾部 CCU 失效）、`vkp_verbose`（转储开关）。
- Turnip 树：`/root/ohos50/.../third_party/mesa3d`，构建 `ninja -C /root/mesa-a64/build-tu`。
- 部署脚本：`D:\trae\hm\scripts\*`（deploy_gpu_frame*.sh、param0_recover.py 等）。

## 2026-12-13 晚：Turnip 23.3.6 突破 → 系统集成尝试 → ABI 冲突 → 全量重建决策

### 1. Meso 23.3.6 = GPU hang 终结
- 22.2.4 上「纹理第 2 次提交即 GPU 挂死」无法根治（loadOp=CLEAR 触发 CCU_INVALIDATE 后 CP 卡死；CP_RB_RPTR 停在 174，RBBM_STATUS=0x00E514E5 管线全 busy）。
- 改用 **Mesa 23.3.6 + freedreno-kmds=kgsl**（`/root/mesa2336`，cross 编译，产物 `libvulkan_freedreno.so` 7,823,128 B md5 67a96f65）后：全部纹理/多帧/压力测试通过（m2/m10/m30/m60、O10 tiled、q10 churn、r10/r30 全 RC=0），triangle bench 1080x2340 = **1.41ms/帧（706.8fps）**。
- 设备侧：`/data/vk/libvk236.so` + `icd236.json`，`LD_LIBRARY_PATH=/data/vk VK_ICD_FILENAMES=/data/vk/icd236.json DISABLE_OHOS_SWAPCHAIN_LAYER=1`。

### 2. 性能实测（1080x2340，Skia-on-turnip）
- Skia `readPixels` 回读慢（~26ms）→ 改为自建线性 image + `WRAPCPU=1` 直接 CPU memcpy：`draw+flush+memcpy ≈ 9.8ms/帧`（30 AA 圆角矩形）；其中发现固定 `flush≈5ms` 是 GPU 真在渲染（`TUWAIT` 显示每帧等 GPU 时间戳 ~5ms @300MHz）。
- **DVFS**：默认 governor `simple_ondemand`/`vkp-simple` 均不升频（停在 300MHz）；持续负载下 `vkp-simple` 会升到 700–745MHz。定频测试：600MHz→8.09ms、700→6.51ms、845→6.59ms ⇒ 700MHz 饱和。持续 300 帧 @自动升频：**4.42ms/帧（≈226fps）**。
- 结论：GPU 渲染能力足够（比 CPU 软光栅 45ms/帧 快 ~10 倍），瓶颈转到「如何接入系统合成」。

### 3. 系统集成尝试（2d_graphics + RS raster 帧 GPU 后端）
- 新增 `rosen/modules/2d_graphics/include/image/vk_gpu_frame_backend.h` + `src/drawing/engine_adapter/skia_adapter/skia_vk_gpu_frame_backend.cpp`（自建 Vk instance/device、线性 RGBA8 image、GrVkBackendContext→GPUContext::BuildFromVK→Surface::MakeFromBackendTexture，Readback=逐行 memcpy；`[VKBE]` 日志；直连 ICD dlopen，绕开系统 loader/swapchain 层；内存类型优先 CACHED）。
- RS 侧：`rs_surface_frame_ohos_raster.{h,cpp}` 增加 GPU 帧后端缓存 + `FlushGpuToBuffer()`，属性 `persist.rs.gpu.frame` 开关（失败回退 CPU）；`rs_surface_ohos_raster.cpp` FlushFrame 调用回读。
- 打开 `graphic_2d_feature_enable_vulkan=true` 后重编 8 个库 + vulkan 版 skia（`skia_use_vma=true`），部署到 /system 后**黑屏**（仅导航栏白条）：根因=**Skia 开启 SK_VULKAN 后 GrBackendTexture 等公共类型尺寸变化，与设备上大量未重编库（ArkUI/libnative_drawing 等）ABI 不兼容**；部分部署=黑屏/崩溃。
- 回滚脚本验证通过（/data/gpubak2 库存库还原 + `persist.rs.gpu.frame=0` + 重启 → 桌面恢复）。

### 4. 决策：全量重建 system_image（进行中）
- 为保证 ABI 一致，必须在 `graphic_2d_feature_enable_vulkan=true / skia_use_vma=true / graphic_2d_feature_ace_enable_gpu=true` 下**重编整个系统**并整刷 system 分区。
- 当前命令：`ninja -C out/arm64 -w dupbuild=warn -j16 system_image`（hb/build.sh 的 gn gen 在 openssl 预生成步骤失败，改为直接 ninja；日志 /tmp/sysimg.log，总步数 45,809，20:14 启动）。
- 产物：`out/arm64/packages/phone/images/system.img`（旧版 1.5GB，Nov 23），完成后用 fastboot 刷 p85（保留 /data），启动后 `insmod /system/usr/gpu/kgsl_port.ko`，`param set persist.rs.gpu.frame 1` 验证 GPU 组合路径；保留回滚：旧 system.img 或 /root/release/system_lib3.img。
- 注意：整刷会覆盖设备侧临时修改（如 /system/etc/ark/jit 名单、/vendor 里的开发板开关脚本），刷后需重新下发。

### 5. 设备当前状态（2026-12-13 20:1x）
- 已回到**库存库 + CPU 光栅**、桌面正常、导航栏三键在、`persist.rs.gpu.frame=0`；kgsl 模块按需 insmod；/data/vk 保留全部探针（vktex9/skgpu2/memprobe/libvk236.so 等）。

### 3.1 A/B 隔离实验（2026-12-13 21:00）：黑屏由 Skia ABI 变化单独导致
- 实验：设备上**只**把 `/system/lib64/platformsdk/libskia_canvaskit.z.so` 换成 Vulkan 版（md5 `e822420077198bdc94862047fe0fc7a2`，27,062,760 B），其余全部库存库；重启 + param `persist.rs.gpu.frame=0`。
- 结果：**仍然黑屏**（fbdump nz=12/29346，仅导航栏白条），与「8 库全换」现象一致；RS 进程存活（pid 1840）。
- 结论：`SK_VULKAN` 引起的 Skia 公共类型/符号变化足以破坏库存消费者 ABI ⇒ 无法通过局部替换绕过，必须全量重建/整刷。
- 已回退 skia 至库存 `1e2e14d71079246fded474b3df7a1be2` 并重启恢复。

### 3.2 ABI 分析（2026-12-13 21:15）
- 新旧 skia 的 `DT_NEEDED` 完全一致（libsec_shared/libhilog/libhitrace_meter/libbegetutil/libEGL/libGLESv3/libc/libc++，无 libvulkan 依赖）。
- 导出符号集合：旧 19542 / 新 19981，**新库是严格超集**（仅新增 439 个，无删除）⇒ 黑屏不是符号解析问题，而是 **`SK_VULKAN` 改变了 `GrBackendTexture` / `GrBackendFormat` / `GrVkImageInfo` 等按值传递类型的布局**，库存 `lib2d_graphics`/`libnative_drawing` 等按旧布局构造/接收 → 内存错位。
- 结论再次确认：必须让所有包含 Skia 头文件的库一起重编（=整包重建），局部替换不可行。

## 2026-12-13/14 重大进展：Mesa 23.3.6 解决挂死 + GPU 渲染全链路打通

### 根因突破
- 升级 Turnip 到 **Mesa 23.3.6**（gitlab.freedesktop.org 源码，交叉编译 musl）后，之前所有"挂死"场景全部消失：
  - `m2/m10/m30`（512²、1080×2340 纹理）、`O10` tiled、`q10` churn、`r10/r30` 纯色 —— 全部 RC=0，无 GPU fault。
  - 三角形+回读基准 `bench4`：**1.41 ms/帧（706.8 fps）**；22.2.4 时同基准 4.76ms 且会挂。
- 结论：22.2.4 的 kgsl 后端存在多提交/描述符生命周期 bug；23.3.6 的 `tu_knl_kgsl.cc` 重写已修复。

### 性能（23.3.6，kgsl，1080×2340）
- Skia-on-GPU 全链路（draw+flush+回读）在 845MHz 实测：**6.25 ms/帧**；持续负载自动升频后 30 帧平均 **4.42 ms/帧**。
- DVFS：`vkp-simple` 在持续负载下可升到 700/745MHz；`simple_ondemand` 不升频（停留在 300MHz）。固定频率实测：600MHz≈8.1ms、700MHz≈6.5ms、845MHz≈6.6ms。
- 回读路径：GPU 拷贝 1080×2340 约 1.1ms + CPU memcpy 2.1ms；Skia readPixels 反而 26ms（已绕过）。

### 集成尝试与 ABI 问题
- 已实现 `VkGpuFrameBackend`（2d_graphics 内，dlopen Turnip ICD 直连，绕开 OHOS loader/swapchain 层）+ RS `RSSurfaceFrameOhosRaster` GPU 分支（属性 `persist.rs.gpu.frame` 控制）。
- 局部部署 15 个库（含 VK 宏重编）后启动：**launcher 在 `RSImage::Marshalling` SIGSEGV → 桌面黑屏**。
  原因：`RS_ENABLE_VK` 改变了 Drawing 公共头（如 `TextureInfo` 布局），未重编的其余模块 ABI 不一致。
- 决策：改为**整包一致重编**（`graphic_2d_feature_enable_vulkan=true` 全量 system_image）并整刷 system 分区。
  该全量编译期间还修复了 WSL 内误用 Windows npm 导致的 typescript 打包失败（改用 prebuilts node-v16）。

### 下一步
1. 全量 system.img 编译完成 → `ponboot.ko` 进 fastboot → `fastboot flash system`。
2. 启动后校验桌面正常（param=0），再 `insmod kgsl_port.ko` + `param set persist.rs.gpu.frame 1` + 重启 RS，观察 `[VKBE]` 日志与帧率。
3. 若黑屏/挂死 → `fastboot flash system /root/release/system_lib3.img` 回滚。

## 2026-12-14 GPU 帧后端（Plan B，私有 SK_VULKAN）集成进展

### 架构决定（重要）
- 实验证明「全系统图形库统一启用 RS_ENABLE_VK/ACE_ENABLE_VK」会导致 ABI 不一致（`RSImage::Marshalling` SIGSEGV，launcher 崩溃循环/黑屏）——因为 RS 侧头文件布局（如 `Drawing::TextureInfo` 增加 `vkTextureInfo_`）只在部分库重编。
- 改为 **Plan B**：不动 RS_ENABLE_VK；`graphic_2d` 私有定义 `SK_VULKAN`，新增 `Drawing::VkGpuFrameBackend`（`VkGpuFrameBackend` 自建 Vulkan 实例/设备，dlopen `libvk236.so`=Mesa 23.3.6 turnip，绕开 OHOS Vulkan loader/swapchain 层），由 `RSSurfaceFrameOhosRaster::CreateSurface()` 钩子在属性 `persist.rs.gpu.frame=1` 时启用，`FlushGpuToBuffer()` 在 FlushFrame 前把 GPU 渲染结果读回 SurfaceBuffer 的 `virAddr`。
- 依赖的 stock 镜像基线（`/root/release/system_lib3.img`）：`lib2d_graphics=8588e827`、`librender_service=62bba080`、`librender_service_base=b88a0bc9`、`libskia_canvaskit=1e2e14d7`。
- Plan B 部署库（`/data/pb` + `/root/install_planb.sh`）：`lib2d_graphics`(Plan B 构建)、`librender_service`(9791e227)、`librender_service_client`(159ae990)、`libcreate_pixelmap_surface`(651380fd)、`librender_service_base`(按需更新)、`libskia_canvaskit`(SK_VULKAN+VMA ae5e8326)。

### 已打通链路（有截图证据）
- `GrDirectContext::MakeVulkan` OK（修复 `VkGetProcOHOS` 句柄透传 bug：设备函数需用全局 instance/device）。
- Skia GPU 渲染写 `VK_IMAGE_TILING_OPTIMAL` 图像正常；`vkCmdCopyImageToBuffer` 到 host-visible staging → 逐行 memcpy 到 `buffer->virAddr` → composer 正常显示（截图 `fb_settings_gpu.png`、`fb_gpufill3.png` 为 GPU 路径渲染的桌面/设置界面，像素 `first=ff859d01`）。
- 附加验证：直接在 Readback 里把 dst 填洋红可满屏显示（`fb_filltest.png`），证明 dst→composer→面板链路无问题。

### 已知问题（当前卡点）
- 帧率仅 ~5fps（CPU 光栅 22fps）。测点：`drawMs≈30`（RS 绘帧）、`flushUs≈6~14ms`（Skia flushAndSubmit）、`copyUs≈9~11ms`（vkCmdCopyImageToBuffer+fence）、`totalUs≈29ms`（Readback 总），但**帧间隔 intervalMs≈209ms**，≈150ms 消耗在 Readback 之后到下一帧绘制之前（RS FlushFrame/composer Commit/下一帧准备），尚未定位。
- staging 缓冲务必用 `HOST_CACHED` 内存类型（type1，flags 0x0f）：uncached 类型 memcpy 10MB 需 ~90ms（113MB/s）。
- kgsl 端口风险：RS 在 GPU 工作期间被 kill 后重新 open `/dev/kgsl-3d0` 曾触发内核 panic（`a6xx_rb_start` NULL deref @0x9c，`_enable_gpuhtw_llc` WARN 后）；重启后需 `insmod /system/usr/gpu/kgsl_port.ko`。
- GPU 频率需手动设 845MHz（`userspace` governor + `set_freq`），且 300MHz 时 GPU 绘制明显变慢。

### 设备当前状态
- 已切回 CPU 光栅（`persist.rs.gpu.frame=0`，22fps 稳定，桌面正常），Plan B 库仍安装于 /system（ABI 与 stock 一致，可随时 param=1 重试 GPU 路径）。
- 回滚资产：`/data/pb_bak`、`/root/release/system_lib3.img`、`/root/flash_system_vk.sh`。

### 下一步
1. 定位 150ms 帧间隔：在 RS 侧（FlushFrame/CommitNextFrame）与 composer `Present` 前后加时间戳；重点怀疑 RS 等待 buffer release fence / composer Commit 的 32ms fence 上限 / 双缓冲等待。
2. 降低 Readback 成本：可试 `R8G8B8A8` 直接线性 dst、跳过 staging 行拷贝（若 image 可 LINEAR 且 Skia 可写，但此前 LINEAR 不落盘）；或 GPU 侧 copy 直接写入 buffer 的 iova（`GetVirAddr` 的 paddr）。
3. 若性能无法明显超过 22fps，评估折中：仅对重负载层（壁纸/应用界面）启用 GPU，或保持 CPU 并做局部优化。

## 2026-12-14 15:30 事故与恢复：混合库导致启动循环 → 刷回库存镜像

### 现象
- 恢复 6 个库存库后设备出现**启动循环**（Logo 闪烁、USB 反复枚举、无串口 shell）。
- 前期已确认 ABI 风险：`RSImage::Marshalling` SIGSEGV（base build-id 5599683e）——即「部分库重编 + 部分库库存」的混搭本身就不可靠，即使 RS_ENABLE_VK 关闭，只要 base/RS/client/skia 组合不一致也会崩。

### 恢复步骤（已验证）
1. 用户手动进 fastboot：长按电源 10s → 按住「音量下+电源」（屏幕 FASTBOOT）。
2. Windows：`usbipd list`（1-1 18d1:d00d Shared）→ `usbipd attach --wsl --busid 1-1`（**WSL 必须保持运行**，否则 attach 报 "no WSL 2 distribution running"）。
3. WSL：`fastboot devices`（1fc7de7c）→ `fastboot flash system /root/release/system_lib3.img`（58s，2 个 sparse 块）→ `fastboot reboot`。
4. 启动后确认：g2d=8588e827（库存）、base=b88a0bc9（库存）、RS/launcher/systemui 正常、桌面完整、`persist.rs.gpu.frame=0`。

### 结论/纪律
- **禁止混搭库**：要么整套库存，要么整套重编（全量 system.img）。
- GPU 帧路径（Plan B）功能已验证（能正确渲染并显示 UI），但两套方案都未达成性能目标，且混搭部署风险高；后续若继续，应走「全量重编 system.img + 整刷」路线，不再零散替换。
- 现有资产保留：`/data/pb_bak`（库存库备份）、`/data/pb`（实验库）、`/root/release/system_lib3.img`（可刷回）、`/root/flash_system_vk.sh`。

## GPU 帧路径性能定位（未完成）
- 测得（Plan B + turnip 23.3.6 + kgsl）：`Readback 总 σ≈29ms`（flush ~14ms + copy ~11ms），`绘制 CPU ≈ 4ms`（GPU 帧），但**帧间隔 ≈190–210ms**。
- 加探针（`VKBE t preRbGapMs/rbMs/flushMs`）：`preRbGapMs≈188`、`flushMs≈19` ⇒ **~180ms 在「上一帧 FlushFrame 完成 → 下一帧 CreateSurface」之间**（RS 帧调度/缓冲等待），不在 Readback/composer 内。
- 已排除：GPU 频率（300MHz vs 845MHz 对 interval 影响待复核）、nowork（跳过 Readback 仍约 188ms 的 preRbGap 样本）、composer fence（19ms）。
- 下一步（若继续）：在 RS render thread 侧加时间戳（`RSRenderThread::RenderFrame` 起止、`RequestFrame` 等待），定位 180ms 属于「等 buffer release」还是「等 vsync/调度」；或推倒重来走全量重编 RS Vulkan 路径。

---
## 最终结论（2026-12-14 16:00，GPU 路线本轮收口）

1. **Turnip + kgsl 渲染链路本身可用**：Mesa 23.3.6 turnip（kgsl 后端）在 Adreno 612 上
   真实渲染出系统 UI 并通过回读显示（有截图），多帧/纹理/绘制历史性挂死被 23.3.6 解决。
2. **但它比现有 CPU 光栅更慢**：同一场景 GPU 路径 ≈5fps vs CPU ≈22fps。
   根因已定位在 RS 帧调度：VKBE t preRbGapMs≈188（上一帧 FlushFrame 完成 → 下一帧
   CreateSurface 之间），Readback 仅 ≈19ms、draw ≈4ms；跳过回读后 preRbGap 不变。
3. **feature=true 的全量镜像路线不可行**：即使全量重编 system.img，ACE 未随 RS_ENABLE_VK
   重编导致 RSImage::Marshalling ABI 崩溃 → 黑屏；Plan B（私有 SK_VULKAN + 私有钩子）
   可显示但性能如上。
4. **设备已恢复**：刷回 system_lib3.img，库存库 g2d 8588e827 / base b88a0bc9 / RS 9791e227 /
   skia 1e2e14d7，22fps、桌面正常；persist.rs.gpu.frame=0。
5. **下一步建议**：要么继续攻 RS 帧调度（已知 188ms 空档在 FlushFrame→下一帧 CreateSurface，
   可用 RequestFrame 探针确定是「等 buffer release」还是「RS 渲染线程节拍」），
   要么先转低风险体验优化（动画降级、列表复用、布局简化等，耗时 4–6 天，风险低）。
6. 硬件路线提示：GPU 渲染帧 4.76ms（bench）→ 理论上限 ~200fps，说明 GPU 能力足够，
   问题纯粹在调度链路上，后续若继续值得投入。
---
## 16:25–17:00 追加：混搭 ABI 复盘与「5fps」结论修正

### 本轮做的
1. 编出带 
eqFrame waitMs 探针的 base（md5 226c1836e44567ecb67159808c417def），与 /data/pb 同批库配套。
2. 尝试三次部署：6 库整套（g2d 48a3a149 / base 226c1836 / RS 9791e227 / client 159ae990 /
   pixelmap 651380fd / skia ae5e8326）→ 黑屏（launcher 缺失、systemui 在）；3 库最小集
   （g2d 48a3a149 + base 226c1836 + skia ae5e8326，RS/client 保持库存）→ 黑屏（systemui 缺失、
   launcher 在）；随后都回退库存。
3. 黑屏时抓到的日志：VKBE t preRbGapMs=193 rbMs=390829 flushMs=0（约 4s 才 1 帧）、
   VKBE t newFrameGapMs=32762、copyToStaging 每次 GPU backend created —— 帧极稀疏，
   且 
eqFrame waitMs=0（不是等 buffer release）。
4. 恢复：库存 6 库（g2d 8588e827、base b88a0bc9、skia 1e2e14d7、RS 9791e227、client 159ae990、
   pixelmap 651380fd），persist.rs.gpu.frame=0，桌面/图标/导航栏正常（fbdump nz=24659/29346）。

### 关键修正
- **此前「GPU 路径 5fps、瓶颈在 RS 调度 188ms」的测量很可能不可信**：多轮 GPU 截图里
  桌面图标缺失、设置页能显示但偶发异常，说明当时 launcher/systemui/ACE 等库存进程
  已因混搭库（SK_VULKAN skia / 改过头文件布局的 base）在崩溃或降级运行；
  UI 进程崩溃/缺帧时 RS 本来就会每 ~200ms 才渲染一帧 —— 188ms 很可能只是「空闲等事件」，
  不是调度慢。本轮黑屏时 preRbGap 更大（4s/32s 级）也印证了这一点。
- **阻塞点不是帧调度，而是 ABI 一致性**：SK_VULKAN 改变了 Skia 公共头（GrBackendTexture 等）
  与 RS 头（base 的 RSImage 等）布局；只重编 graphic_2d 的库、让 ACE/ArkUI/launcher/systemui
  继续用库存二进制，就会在黑屏/图标缺失/崩溃间循环。
- 全量 feature=true 镜像上次黑屏（RSImage::Marshalling SIGSEGV，base build-id 5599683e）
  也是同一根因：gpu_defines（RS_ENABLE_VK/SK_VULKAN）只作用于 graphic_2d 及其直接目标，
  ArkUI/ACE 等消费者没有吃到同一套宏。

### 下一步（需要重编，预计 2.5–3h + 刷机）
1. 让 graphic_config.gni 的 gpu defines（RS_ENABLE_VK / SK_VULKAN 及伴生宏）对**所有**
   图形头消费者生效（ACE/ArkUI/launcher/systemui 等），或直接把宏放进全局 ohos defines；
   用 
inja -t commands/编译参数抽查 AC E 目标确实带 -DSK_VULKAN -DRS_ENABLE_VK。
2. 全量 
inja system_image（graphic_2d_feature_enable_vulkan=true）→ fastboot 刷 system.img
   （/root/release/system_lib3.img 留作回滚）→ 先验证桌面/图标/设置页全正常且无崩溃，再开
   persist.rs.gpu.frame=1 测真实帧率与 VKBE t 时序（此时才有资格判断 188ms 是否真存在）。
3. 若一致镜像下 GPU 路径仍 ≤22fps，再继续攻帧调度/回读开销；否则收口。
---
## 2026-12-14 17:10–17:40 全局宏修复 + 全量重编（进行中）

### 已做
1. 根因确认（见上节）：gpu_defines 只作用于 graphic_2d 目标，ACE/launcher/window 等
   消费者没吃到 RS_ENABLE_VK/SK_VULKAN/ACE_ENABLE_VK，导致 Drawing::Image、RSImageBase
   等公共头布局不一致 → launcher RSImage::Marshalling 崩溃 / 黑屏。
2. 修复：在 uild/config/ohos/BUILD.gn 的全局 config("compiler") 中增加
   if (graphic_2d_feature_enable_vulkan) { defines += [ "ACE_ENABLE_VK", "RS_ENABLE_VK", "SK_VULKAN" ] }
   （备份 /root/build_ohos_BUILD.gn.bak）。
3. out/arm64/args.gn: graphic_2d_feature_enable_vulkan = true、skia_use_vulkan = true、
   skia_use_vma = true（既有）。
4. gn gen 成功（84420 targets）；抽查确认 ACE/window_manager/render_service_base 目标
   均带 -DACE_ENABLE_VK -DRS_ENABLE_VK -DSK_VULKAN。
5. 全量构建已启动：cd out/arm64 && ninja -w dupbuild=warn -j16 system_image，
   日志 /tmp/full_vk_global.log，总步数 37924，17:35 时 3952 步、0 FAILED，
   速率 ~145 步/分（16 核满载），预计 **~21:00 完成**。

### 完成后步骤（下一轮）
1. 确认构建结束：	ail -2 /tmp/full_vk_global.log（应到 [37924/37924]）、grep -c '^FAILED' = 0；
2. 核验镜像：out/arm64/packages/phone/images/system.img 新时间戳；必要时 debugfs/挂载查
   /lib64/lib2d_graphics.z.so 等 md5 与 libvulkan.so 是否随镜像带入；
3. 通知用户进 fastboot：长按电源+音量下 → Windows usbipd list 看 1-1 18d1:d00d
   → usbipd attach --wsl --busid 1-1（WSL 需在运行）→ astboot devices → astboot flash system <新img> → astboot reboot；
   回滚镜像 /root/release/system_lib3.img。
4. 启动后验证：桌面/图标/设置页无崩溃（fbdump nz≈24600+）→ param set persist.rs.gpu.frame 1 +
   insmod /system/usr/gpu/kgsl_port.ko → kill -9 $(pidof render_service) → 测帧率（
sbench）
   与 VKBE t 时序（此时数据才有意义）→ 对比 22fps。
5. 注意：镜像启用 feature=true 后 RS 需要 /system/lib64/libvulkan.so（平台 SDK 里可能有，需确认路径在
   ld 搜索路径内；如有缺失，把 /data/vk/libvulkan.so 拷入或用镜像内 platformsdk 路径）。---
## 2026-12-15 09:45–12:25 全量 VK 镜像上线 / uni render 生效 / GPU 帧路径验证成功 / 帧间隔 ~190ms 待解

### 今日已做
1. 全量 `system_image` 构建完成（12-14 21:46），09:45 由用户协助进 fastboot 后刷入（`/root/system_vkglobal.img`，约 50s）。镜像 md5 `8d84d5b3...`。
2. 新镜像首启黑屏根因：`/etc/unirender.config` 缺失 → `RSUniRenderJudgement::IsUniRender()` 为 0（uni=0）。写入 `ENABLED_FOR_ALL` 并重启后 uni=1，桌面恢复（fbdump nz=24662/29346）。**整镜像重刷后需重写该文件**（新镜像 /etc 里没有）。
3. 新镜像 `/system/usr/gpu/` 无 kgsl 模块：从 `/data/kgsl_rb.ko` 复制为 `/system/usr/gpu/kgsl_port.ko` 并 `insmod`；重启后需重新 insmod。
4. 关键结论（撤销 12-15 上午的错误诊断）：
   - **dbg=0（不加洋红 fill）的 GPU 帧路径正常工作**：`copy done waitRet=0 stgFirst=ff859d01`、`readback idx=780 first=ff859d01 midrow0=ff8aa001 flushUs=13724 copyUs=9408 totalUs=27141 deltaMs=10410`、`raster frame: gpu readback ok=1 cnt=781 first=ff859d01 drawMs=30 intervalMs=207`，fbdump nz=25819（桌面正常显示）。`imgFirst=13131313`（mapped 首字）非洋红属读取/失效问题，以 staging 为准。
   - 之前“dbg=0 崩/黑”是假象：SIGSEGV 来自 **Skia 字体扫描**（`SkFontMgr::RefDefault` → `SkFontMgr_OHOS` → `FontConfig_OHOS::scanFonts` → `HmSymbolConfig_OHOS::ParseConfigOfHmSymbol` → `Json::Value::find` → `Json::Value::CZString::operator<` → `memcmp`，fault 0x0020206000202060），RS 启动 ~2s 随机崩（pid 4806/3706/6125/12709），与 GPU 无关；回读全 0 是 UI（launcher/systemui）已死、RS 画的是空内容。
   - 启动约束：**boot 时 `persist.rs.gpu.frame` 必须为 0**；若 boot 时 frame=1 而 kgsl 未加载，GPU Create 每帧失败（`[VKBE] Create enter` → `no physical device` → `fallback to CPU raster`），启动慢、launcher 不起、黑屏（nz=12）。当前流程：frame=0 启动 → insmod kgsl → `param set persist.rs.gpu.frame 1` → `kill -9 $(pidof render_service)` → 手动拉起 UI。
   - `kill -9` RS 会连带销毁 launcher（onDestroyCallback）且 systemui 可能不自动起；手动拉起：launcher=`aa start -b com.ohos.launcher -a com.ohos.launcher.MainAbility`；systemui=`aa start -b com.ohos.systemui -a com.ohos.systemui.ServiceExtAbility`（+ `com.ohos.systemui.navigationbar.ServiceExtAbility`）。`pidof com.ohos.launcher` 在 launcher 未起时可能返回 systemui 的 pid。
5. 新瓶颈：uni=1 下帧间隔 ~190–207ms（~5fps），GPU 与 CPU 回退路径相同。`a209 Render enter uni=1 needDraw=1 direct=1 dirty=1 hwForce=0 frame=N`（每次 +2）、`a209 OnUniRenderDraw needDraw=1 direct=0 postWait=1`、`a209 RSUniRenderThread::Render n=...`；`VKBE t newFrameGapMs=173`、`preRbGapMs=173 rbMs=-19 flushMs=19`、`reqFrame waitMs=0`。11:47 曾见 `direct=0 dirty=0 hwForce=1`、间隔 35ms 的瞬态；旧 22fps 基线是 uni=0 旧镜像，不可直接对比。
6. 操作备忘：`push_b64.py` 推 raw 2.6MB 约 1–2 分钟；设备 toybox gzip 不可用（`Unknown command gzip`），`base64 -d` 可用；`fbdump` 需全路径 `/vendor/bin/fbdump`；`pullfile.py <remote> <local> <lines>` 可用（80 行≈40KB）；`pull_b64.py`/`pull_whole.py` 有 bug；设备 `grep` 部分文件报 `Invalid argument` → 用 `sed -n "/x/p"`；`sed` 为 BRE；重启后用 PowerShell `usbipd attach --wsl --busid 1-1` 恢复 `/dev/ttyACM0/1`。

### 当前状态（12:25）
- 设备：全量 VK 镜像 + `/etc/unirender.config`=ENABLED_FOR_ALL + kgsl 已 insmod；`persist.rs.gpu.frame=1`、`dbg=0`；g2d=`/system/lib64/lib2d_graphics.z.so` md5 `2cba50028eff582e9e85c3017fe972ed`（diag 版，含 fill/copy 日志，功能等同）；`/data/g2d_good_8d84.so` 等备份仍在。
- 进程：RS 3039（GPU 帧路径）、launcher 4369、systemui 3744；桌面 nz=25819，帧率 ~5fps。
- 日志：`/root/hlR.txt`（670KB，当前运行）、`/root/hlG.txt`（11:47 dbg=2 工作对照）、`/root/crash4806.txt`（字体扫描崩溃栈；设备 temp 已轮转删）。

### 未决 / 下一步
1. ~190ms 帧间隔根因：查 `rs_main_thread.cpp` 的 `Render` 触发链（vsync 处理、`isHardwareForcedDisabled_`/`hwForce`、`doDirectComposition_`）、对比 uni=1 vs 旧 22fps 基线（`RS_ENABLE_UNI_RENDER` 宏、`/etc/unirender.config` 是否必须）。
2. 字体扫描启动崩溃：核对 `/system/etc/fontconfig/hm_symbol_config_next.json`、JSON 解析/内存，必要时回退旧 skia 验证。
3. 桌面已恢复但 GPU 路径暂无帧率收益（5fps）；需先解帧间隔，再评估 GPU 路线是否收口。


## 2026-12-15 12:25–13:25 帧间隔根因定位（a246 tick）/ 应用冷启动 5s 与 LIFECYCLE 超时

### 今日已做
1. **帧间隔 ~190ms 的根因**：是我们 12-14 自己加的 a246「心跳」hack，不是新镜像回归。`rosen/modules/render_service/core/pipeline/rs_main_thread.cpp`：
   - `Init()` 内 `a246`：detached 线程每 200ms 执行 `mt->SetDirtyFlag(true); mt->RequestNextVSync("a249")`；
   - `OnVsync` 末尾 `if (isUniRender_) { if ((++a246Tick % 4u) == 0u) RequestNextVSync(); }`。
   - 所以空闲时每 ~200ms 才 1 帧；真 UI 动画（应用启动/窗口切换）时实测帧间隔 16–40ms（如 08:14:00.007/.039/.070/.101... 连续 ~32ms）。**不要用 idle 帧率 5fps 评判流畅度**。
2. **新问题：应用冷启动 ~5s → 触发 LIFECYCLE 超时被 AMS 杀**：
   - `com.ohos.settings.MainAbility` 连续 3 次：`Settings Application onCreate` → `onWindowStageCreate` = 4.97s / 5.03s / 4.99s；随后 `LIFECYCLE_HALF_TIMEOUT`(2.5s) / `LIFECYCLE_TIMEOUT`(5s) → `RecordAppExitReason reason:5` 杀进程；启动期间 a209 帧空窗 5.02s。
   - `ohos.samples.etsclock` 首次启动也 ~5s（第二次 0.18s 正常）；`com.ohos.photos` 也 LIFECYCLE_HALF_TIMEOUT。
   - 卡点：binder debugfs `/sys/kernel/debug/binder/proc/<apppid>` 显示应用主线程阻塞在**同步调用 RS 的 `CREATE_NODE_AND_SURFACE`（IPC code 3）**（`outgoing transaction ... to 1470:1578 ... elapsed 1911ms`）；RS 该路径 `RSRenderServiceConnection::CreateNodeAndSurface` 内 `mainThread_->PostSyncTask(registerNode)`（isSync=true）等 RS 主线程；此时 RS 主线程在 `OnUniRenderDraw`（postWait=1）等 uni 线程，uni 线程卡在 children draw（`a255 children draw n=210780 count=2` 后沉默 ~5s）。
   - 可疑点：`RSSurfaceOhosRaster::RequestFrame` 中 `SyncFence::Wait(3000)` 超时（hlY 里 `this buffer is not available` 出现 21 次，含 50.036 与 55.068；55.068−52.068 恰 3.0s）；以及 startingWindow9 与 app 首帧的交接时序。
3. 调试手段备忘：`/sys/kernel/debug/binder/{state,proc/<pid>,transaction_log}` 可读；`/proc/<pid>/task/<tid>/stack` 可读内核栈；`aa start -b <bundle> -a <ability>`（settings→`com.ohos.settings.MainAbility`；etsclock→`MainAbility`；photos→`com.ohos.photos.MainAbility`）；`aa force-stop <bundle>`；设备无 awk/tr；devq 多行 heredoc 会坏（用单行分号）。

### 当前状态（13:25）
- 设备在 **CPU 回退路径**：`persist.rs.gpu.frame=0`、kgsl 未加载、g2d=diag 2cba5002、uni=1；launcher 1733 / systemui 2003 / RS 1470 / etsclock 5167；uptime 17min；fbdump nz=24662 桌面正常。
- 待解：应用冷启动 5s 卡点（uni 帧阻塞 / 释放 fence 超时）→ 影响 settings 等 App 可用性，优先级高于 GPU 帧调度。
- 待办：①抓 uni 线程用户态栈/等待对象（`this buffer is not available` 与 fence 释放）；②确认 CPU 回退与 GPU 路径下 app 启动是否同样 5s；③修复后回归 settings/etsclock 启动，再回 GPU 路径测交互帧率。


## 2026-12-15 15:30–16:15 UIFirst=0 修复冷启动 5s / RS 启动崩溃开关 hmsymbolcfg=0 / GPU 帧路径复测成功 / 启动 76s 自启正常

### 今日已做
1. **应用冷启动 5s 根因确认 = UIFirst 子线程 EGL 共享上下文失败**（接 12:25–13:25 节）：
   - `rs_sub_thread.cpp:245 DrawableCache` 里 `grContext_==nullptr` → `CreateShareGrContext()` → `CreateShareEglContext()`：`2d_graphics/src/render_context/render_context.cpp:238 CreateShareContext` 调 `eglCreateContext(eglDisplay_, config_, eglContext_, ...)` 返回 `EGL_NO_CONTEXT`（日志 `eglShareContext_ is EGL_NO_CONTEXT`、`nullptr gpuContext is null`、`RSSubThread::RenderCache DrawableCache grContext is null`）→ 跳过 `NodeTaskNotify` → uni 线程 `WaitNodeTask` 等 `WAIT_NODE_TASK_TIMEOUT=5000`（`rs_sub_thread_manager.cpp:28`、`:213`）→ RS 主线程 `OnUniRenderDraw(postWait=1)` 阻塞 → 应用主线程的同步 `CreateNodeAndSurface`（binder code 3 → `rs_render_service_connection.cpp:384` → `mainThread_->PostSyncTask(registerNode)`）阻塞 ~5s → `onWindowStageCreate` 5s → `LIFECYCLE_TIMEOUT` 被杀。
   - **镜像里没有 EGL/GLES**：`/system/lib64/libEGL*`、`libGLES*`、`libEGL_impl.so` 均不存在（`/vendor/lib64/chipsetsdk/libEGL_impl.so` 被 avc 拒读）→ UIFirst 子线程在该镜像必然失败。
   - 临时修复：关 UIFirst —— `param set rosen.ui.first.enabled 0`（`rs_system_properties.cpp:710 GetUIFirstEnabled()`：`CachedParameterCreate("rosen.ui.first.enabled","1")`，非 persist）。**已写入 `/vendor/bin/ohos_splashprep.sh` 第 12 行**（safesplash v27，原 md5 `296368d4...` → 改后 md5 `4d30bd96efd03b74052e29996f37399d`，227 行），开机即生效。
   - 效果：settings 冷启动 `onCreate→onWindowStageCreate` = **0.17s（CPU）/ 0.09s（GPU）**，无 LIFECYCLE 超时；etsclock 冷启动正常。
2. **RS 启动偶发崩溃（SIGSEGV/SIGABRT）根因与开关**：
   - 栈：`memcmp` ← `Json::Value::CZString::operator<` ← `Json::Value::find` ← `HmSymbolConfig_OHOS::ParseConfigOfHmSymbol` ← `FontConfig_OHOS::scanFonts` ← `SkFontMgr_OHOS` ← `SkFontMgr::RefDefault` ← `Drawing::SkiaFontMgr::CreateDefaultFontMgr` ← `RSRenderService::Init()::$_0` 线程（fault 0x0020206000202060）；RS 启动 ~2s 偶发 11/6 崩。
   - 开关：`third_party/skia/src/ports/skia_ohos/FontConfig_ohos.cpp:28-31` 读 `persist.sys.graphic.hmsymbolcfg.enable`（默认 "1"），`:1098` 为真时解析 `hm_symbol_config_next.json`；置 0 跳过该 JSON 解析（崩溃点）。
   - `param set persist.sys.graphic.hmsymbolcfg.enable 0`（**persist → 跨重启生效**）。验证：随后重启的 16:05 boot 中 dmesg 仅 1 条 `[pid=1][Init] Child process render_service(pid 381) exit with signal : 9`（启动脚本自身 `kill -9`，19.4s），无 signal 11/6；**launcher 自启成功（1734）、systemui 1981**；safesplash `done uptime=76.30`（boot 76s，对比此前 304s 且 launcher 未起）、`navpix ok try=1 pid=1981`、`sysui_final navok=0`（rc=0 表示成功）。
   - 此前"RS 崩溃→init 连带重置 foundation 等服务（signal 9）→ `aa start` 报 `Fail to connect ability manager service`→ framework 起不来"：**只需重启设备**即可恢复。
3. **GPU 帧路径在 UIFirst=0 下复测（frame=1、dbg=0）**：`insmod /system/usr/gpu/kgsl_port.ko` → `param set persist.rs.gpu.frame 1` → `kill -9 $(pidof render_service)` → 手动 `aa start` launcher/systemui。结果：`[VKBE] copy done waitRet=0 stgFirst=ff859d01`、`readback idx=300 first=fff5f3f1 midrow0=ffffffff flushUs=25905 copyUs=9603 totalUs=38090 deltaMs=8210`、`a265 paint avg=27674us max=32544us n=270`；settings 冷启动 0.09s；fbdump nz=25819（桌面正常）。**GPU 与 CPU 路径冷启动都正常**。
4. **photos 冷启动超时（遗留）**：不是 UIFirst 问题，是 media DataShare 扩展 `com.ohos.medialibrary.medialibrarydata` 启动超时（`LIFECYCLE_TIMEOUT uid:10021 pid:4363` → `LIFECYCLE_HALF_TIMEOUT uid:10007 pid:4342` → 杀），待单独排查。
5. 操作备忘：RS 重启会销毁 launcher/systemui（`onDestroyCallback`），需 `aa start` 重新拉起（launcher=`aa start -b com.ohos.launcher -a com.ohos.launcher.MainAbility`；systemui=`aa start -b com.ohos.systemui -a com.ohos.systemui.ServiceExtAbility` + `com.ohos.systemui.navigationbar.ServiceExtAbility`）；USB 偶发掉线（`/dev/ttyACM0` 消失但设备 uptime 连续）→ Windows PowerShell `usbipd attach --wsl --busid 1-1` 重接；每个新 boot 需手动 `insmod` kgsl（若要用 GPU 路径）。

### 当前状态（16:15）
- 设备：干净启动（CPU 回退路径），**boot 76s 到桌面**；launcher 1734 / systemui 1981 / RS 1492；`persist.sys.graphic.hmsymbolcfg.enable=0`、（脚本）`rosen.ui.first.enabled=0`、`persist.rs.gpu.frame=0`、`/etc/unirender.config`=ENABLED_FOR_ALL；kgsl 未加载；g2d=`/system/lib64/lib2d_graphics.z.so` md5 `2cba5002`（diag 版，功能等同正式版，仅多日志）。
- 体验：冷启动 5s 卡死已修（app 启动 0.1–0.2s）；桌面/导航栏正常（navpix ok）。

### 未决 / 下一步
1. **GPU 路径 vs CPU 路径交互帧率实测**（滑动/动画 FPS、掉帧）：用 `uitest uiInput swipe` 或手工滑动；注意空闲 5fps 是 a246 tick 假象，不能作判据。
2. GPU 路径启用自动化/稳定性：目前需手动 insmod kgsl + `param set frame 1` + 重启 RS + 拉起 UI；若定为默认路径需写进启动脚本（先 insmod，再 set 1，再拉起 UI）。
3. UIFirst 根因是镜像无 EGL/GLES（全量 VK 构建把 EGL 去掉了？）→ 若要恢复 UIFirst 多线程渲染需补 EGL；目前以 `rosen.ui.first.enabled=0` 绕过。
4. photos/media 启动超时（DataShare 扩展）单独查。
5. 可选：把 diag 版 g2d 换回不带调试日志的正式构建（当前不影响功能）。


## 2026-12-15 16:00–16:45 滑动性能定位：845MHz 常驻 + GPU 帧路径 = 60fps（并做进开机自动化）

### 结论（实测，1080x2340，`uitest uiInput fling 540 1800 540 500 3000` ×5）
| 路径 | a209 帧间隔中位数 | 帧率 | a265 paint 均值 |
|---|---|---|---|
| CPU 软渲染（frame=0） | ~43ms | ~23fps | 42–44ms |
| GPU 帧路径 @300MHz（默认 governor） | ~27ms | ~38fps | 24ms |
| **GPU 帧路径 @845MHz（userspace 常驻）** | **16ms** | **~60fps** | 15ms |

- GPU 帧路径（VkGpuFrameBackend + readback）功能正确（`copy done stgFirst=ff859d01`、`readback first=fff5f3f1`）；瓶颈是 **GPU 频率默认 300MHz**（simple_ondemand 看到 0% busy）。
- 调频方式对比：simple_ondemand 升频太慢（~26ms）；min_freq=845（QoS）~23ms；**userspace + set_freq=845 才有 16ms**。
- kgsl 忽略“设备未 ACTIVE 时”的 devfreq 写入：开机 init 阶段（RS 还没打开 /dev/kgsl-3d0）写 set_freq=845 无效（cur 仍 300M）→ 必须等 RS 打开 GPU 后再写。

### 本轮全部修复/改动（均已落盘并重启验证）
1. **RS 启动 2s 后偶发 SIGSEGV（→ init 重置 foundation → 启动脚本 `aa start` 全失败 → launcher/systemui 不起）**
   根因：Skia `FontConfig_OHOS::scanFonts` → `HmSymbolConfig_OHOS::ParseConfigOfHmSymbol` → JSON 解析 (`Json::Value::find`→`memcmp`) 崩（fault 0x20206000202060）。
   修复：`param set persist.sys.graphic.hmsymbolcfg.enable 0`（`FontConfig_ohos.cpp:28-31` G_IS_HMSYMBOL_ENABLE；:1098 跳过 hm_symbol_config_next.json 解析）。重启后 6 次 RS 启动 0 崩溃，launcher/systemui 自启。
2. **应用冷启动 5s / LIFECYCLE_TIMEOUT（settings、etsclock、photos 等）**
   根因：UIFirst 子线程 `CreateShareEglContext` 失败（`eglShareContext_ is EGL_NO_CONTEXT` / `nullptr gpuContext is null` / `grContext is null`）→ 不通知 NodeTask → `WaitNodeTask` 等 `WAIT_NODE_TASK_TIMEOUT=5000ms`；期间 RS 主线程卡在 `OnUniRenderDraw`，应用的同步 `CreateNodeAndSurface`(code 3) 被阻塞 → onCreate→onWindowStageCreate 卡 5s → AMS 判 LIFECYCLE_TIMEOUT 杀进程。本镜像无 EGL/GLES 库（libEGL.so/libGLESv2.so 不存在），UIFirst 不可能工作。
   修复：`/vendor/bin/ohos_splashprep.sh` 第 12 行加 `param set rosen.ui.first.enabled 0`（`RSSystemProperties::GetUIFirstEnabled` 读此参数）→ 冷启动 5s→0.2–0.5s。
3. **开机自动化（GPU 帧路径 + 845MHz）**
   - `/system/etc/init/graphic.cfg`：`"init"` job 的 cmds 追加 `"insmod /system/usr/gpu/kgsl_port.ko"`、`"exec /system/bin/sh /system/bin/vkp_gpu_init.sh"`（备份 `/data/graphic.cfg.bak`）。
   - `/system/bin/vkp_gpu_init.sh`（后台守护）：`vkp_keep_active=Y`、`governor=userspace`、循环每 2s 写 `userspace/set_freq=845000000`（RS 一打开 GPU 即生效，之后保持），`chmod 666 /dev/kgsl-3d0`。
   - `param set persist.rs.gpu.frame 1`（持久化）；`/etc/unirender.config = ENABLED_FOR_ALL`（uni render，否则新镜像黑屏）。
   - 当前库：g2d `/system/lib64/lib2d_graphics.z.so` = `2cba5002`（诊断版，带 fill/copy 日志）；g2d 旧备份 `/data/g2d_good_8d84.so`（47253b07）。

### 开机实测（16:33 重启后）
- `dmesg`: 4.14s `vkp_gpu_init: start`；`/dev/kgsl-3d0` 存在（666）；`cur_freq=845000000`、`governor=userspace`、`set_freq=845000000`。
- RS 8s 起 GPU 路径（`[VKBE] copyToStaging layout=2`/`GPU backend created`）；launcher(1734)/systemui(2264) 自启（`safesplash27: launcher_ready=true`）。
- fbdump nz=25819（桌面正常）；滑屏 90 帧中 86 帧在 16–17ms（中位 16ms）。

### 遗留问题
- **导航栏不显示**（12-15 起就有，与 GPU/845MHz 无关，早于本轮改动）：`SystemUi_NavigationBar` 窗口已创建/上树/visible（RS `VisibleData` 含之），但 systemui 里 `NavigationBarViewModel --> initHelper error, code: 15700010, message: The DataShareHelper is not initialized successfully`（重试 5 次后 "retry too many times"）→ 导航栏内容不渲染。boot 脚本 navpix 自检因此 FAIL（期望行 md5 551bc108/67f65f25，实际 6d78397e）。后续需查 DataShareHelper 初始化失败原因（15700010），或 systemui 启动时机。
- g2d 诊断版每帧多 1 条 `[VKBE] copy done ...` 日志（未做无诊断版重编，影响可忽略）。
- `/root/release/system_lib3.img` 回滚镜像与 `/data/pb` 旧库仍在；`/data/g2d_good_8d84.so`、`/data/hl*.txt` 保留。

## 2026-12-15 17:00–18:20 “倾斜约10°等距细线”根因与修复（a280）+ fastboot 重刷恢复 + 再次 60fps 验证

### 用户报的“倾斜约 10° 等距细线”根因（已修复）
- 现象：仅 GPU 帧路径（`persist.rs.gpu.frame=1`）下，fb0 每行出现 8px 全零（BGRX=0）段，位置 `x = 216 + 8*(y-300)`（8px/行 ≈7°，黑段周期 1088px = 4352B；每行一处 → 多条等距斜线）。CPU 路径无。
- 根因：`skia_vk_gpu_frame_backend.cpp` `ReadbackInner` 的 memcpy 用 `src + y*impl_->rowPitch`（rowPitch=4352，来自 `vkGetImageSubresourceLayout`）当**源行距**，而 `CopyToStaging` 实际把 staging 写成 **4320-packed**（bufferRowLength=0，1080*4）；composer 又按 packed 4320 读 → 内容对齐 + 每行 8px 零段按 32B/行漂移（周期性巧合）。
- 修复（a280）：`ReadbackInner` memcpy 源行距改为 `rowBytes`（=width*4=4320）；配合 a278：`FlushGpuToBuffer` 里 `Readback(addr, buffer_->GetWidth()*4)`（dstStride=4320）。
- 验证数据：rowsR2（y=300..311）零段扫描全部为空（nz=1080×12）；vs CPU 参考 rowsF 逐行 MAE 0.14–0.18（逐像素一致）；fbdump nz=25819（`fb_fixed_final.png`）。

### 17:38–18:06 事故与恢复
- 做 22ms 回归 A/B 时把 rsb 换回旧 `/data/rsb.b64`（md5 71c5ad98…）→ 设备崩溃/重启循环；用户进 fastboot（m19840）。
- `fastboot flash system /root/system_vkglobal.img`（51.3s）重刷恢复；重配 `/etc/unirender.config=ENABLED_FOR_ALL`、`/system/usr/gpu/kgsl_port.ko`（/data/kgsl_rb.ko）、`rosen.ui.first.enabled=0`、`persist.rs.gpu.frame=1`、`persist.sys.graphic.hmsymbolcfg.enable=0`；部署 a280 g2d（`549b6a9d`）+ a278 rsb（`d2f5e17e`）+ `graphic.cfg`（`96f0a1d4`，insmod+exec vkp_gpu_init） + `vkp_gpu_init.sh`（`6018f778`）；重启。

### 18:09 重启后验证（当前状态）
- 自动链路：init `insmod` → `/dev/kgsl-3d0`（666）；`cur_freq=845000000`、`governor=userspace`；`uni=1`；`frame=1`；RS(1550)/launcher(1789)/systemui(2263) 自启。
- GPU 帧路径：`copyToStaging layout=2` 持续；`readback idx=660 first=ff859d01 midrow0=ff8aa001 flushUs=4096 copyUs=7274 totalUs=13557`；`a265 paint avg=15.3ms`。
- 滑屏（settings，5×fling）：a209 90 帧中 81 帧 16.1ms 均值/16.0 中位 = **~62fps**；a265 avg 14.6–14.8ms；readback totalUs=10303（flush 4757 + copy 3090）。
- 22ms 回归：**重刷后未复现**（16ms 恢复）——推测与旧机上的 a279 插桩 composer 或长期运行状态有关，未定论。
- 仍余：导航栏缺失（DataShareHelper 15700010，旧问题）；诊断版 g2d 日志（a280 后每帧仍打 copy done/readback，影响小）。

## 2026-12-15 18:14–18:28 导航栏恢复：`tune_perf` 误停 distributeddata（SA 1301）

- **根因**：`/vendor/bin/ohos_splashprep.sh` 的 `tune_perf()` 里 `for svc in softbus_server netmanager bluetooth_server wifinative distributeddata; do begetctl stop_service $svc; done` 在开机 ~75–106s 时停掉了 `distributeddata`（SA 1301，data_share 的分布式数据管理服务）。systemui 走 DataShare proxy 创建 helper 失败：
  - `DataShare: [GetDistributedDataManager()-data_share_manager_impl.cpp:68] get distributed data manager failed` → `CreateServiceHelper ... Service proxy is nullptr.` → `NavigationBarViewModel initHelper error, code: 15700010, message: The DataShareHelper is not initialized successfully.`（napi `DataShareHelperInitError`）→ 重试 5 次后放弃 → 导航栏内容不渲染。
  - 说明：`@ohos.settings` 的 `getDataShareHelper` 对 proxy URI 失败后会回退直连 settingsdata DataAbility（所以 settings API 仍可用）；普通 `createDataShareHelper(proxyUri)` 没有回退（`napi_datashare_helper.cpp`，`ctxInfo->dataShareHelper == nullptr` → 15700010）。
- **修复**：
  1. `tune_perf` 的 stop 列表去掉 `distributeddata`（保留 softbus_server/netmanager/bluetooth_server/wifinative）。备份 `/data/sp_bak_pre_navfix.sh`；脚本 md5 变为 `a6eb8f227f9f624ee18260b110a39a22`。
  2. `NAVROW`（y=2286 行 md5）更新为当前可见值 `9ca17271ac2c93de3b935a8586cf76f9`（旧 `551bc108…` 是旧壁纸/图标组合时代的值）。
- **重启验证（18:25 重启，75s 完成 boot 脚本）**：
  - `safesplash27: launcher=1789 uptime=24.76`；`nav ok pid=2003 uptime=60.21`；`navpix ok try=1 pid=2070 uptime=74.88`；`perf_nosvc uptime=75.08`。
  - `pidof distributeddata`=439、`systemui`=2070、`launcher`=1789、`render_service`=1559。
  - 导航栏图标渲染确认：fb0 y=2270..2309 行条带 `navstrip_final.png`（◁ ○ □ 三键）。
  - 滑动性能：a209 114 帧中 101 帧 16.2ms 均值/16.0 中位 ≈ 62fps；`a265 paint avg=14.4–14.7ms`；`readback idx=1260 flushUs=6629 copyUs=2832 totalUs=11809`；`cur_freq=845000000`；`copyToStaging` 107 次。
  - fbdump nz=25819（`fb_final_with_nav.png`）。
- 遗留：仅诊断版 g2d 每帧仍打 `copy done/readback` 日志（不影响功能）。

## 2026-12-15 18:42–19:50 存储/账号链路修复：photos 打不开 → LocalMount + 开机 storage_fix 自愈

- 现象：点击「图库」闪退回桌面；app 冷启动被 `LIFECYCLE_TIMEOUT` 杀；media 服务 `com.ohos.medialibrary.medialibrarydata` 自杀：`CheckUnlockScene: Killing self caused by media path unmounted`；`/storage/cloud`、`/storage/media/100` 缺失。
- 根因链：
  1. 内核缺 HMDFS：`/proc/config.gz` → `# CONFIG_HMDFS_FS is not set`（`/proc/filesystems` 无 hmdfs）。`SupportHmdfs()` 读 `const.distributed_file_property.enabled`（`/system/etc/param/distributed_file.para`，默认 true）→ 走 `HmdfsMount` → `mount("hmdfs")` 失败 errno 19(ENODEV) → `MountByUser:1014 hmdfs mount error` → `StartUser` 失败 ret 9 → user 100 未激活 → 无云目录 → media library 自退 → photos 被杀。
  2. 开机 ~4s 时 `storage_daemon`/`storage_manager` 早于 samgr/SA 就绪启动 → SA 5003/5002 发布失败 → `accountmgr` 收不到 `OnAddSystemAbility(5003)` → 不走 `ActivateDefaultOsAccount` → 无 `PrepareStartUser`/`ActiveUserKey`（手动 kill accountmgr 也无效：只收到 401/180/1301）。另 `SendMsgForAccountActivate` 出错时仍返回 OK 并置 `isDefaultOsAccountActivated_`（失败后不重试）。
- 修复（本地挂载兜底 + 开机自愈）：
  1. `/system/etc/param/distributed_file.para`：`const.distributed_file_property.enabled=true → false` → `MountByUser` 走 `LocalMount`（bind `/data/service/el2/100/hmdfs/account` → `/storage/media/100/local`、`/storage/cloud/100`），`MountByUser success`；`sharefs mount error` 可容忍。
  2. `/vendor/bin/ohos_splashprep.sh` 新增 `storage_fix()`：若 `/storage/cloud/100` 或 `/storage/media/100/local` 不存在 → `kill -9 $(pidof accountmgr) $(pidof storage_manager) $(pidof storage_daemon)` → `sleep 8` → 复核并 log `storage_fix ok/failed`；在 `tune_perf` 前调用一次，并在 20s watch 循环尾部调用（持续自愈）。脚本 249 行，md5 `4f0f2340b10f0b5c1223abfb102c4411`。
- 验证（19:44 重启，全程无人干预）：
  - `safesplash27: storage_fix restart uptime=75.48` → `storage_fix ok uptime=83.58` → `perf_pin rs=1548 uptime=83.62` → `done uptime=83.77`。
  - `ls /storage` → `cloud media`；`/storage/cloud/100`、`/storage/media/100/local` = `data epfs files services`。
  - `pidof`：RS 1548、launcher 1788、systemui 2077、accountmgr/storage_manager/storage_daemon 2158/2159/2160；`cur_freq=845000000`、`frame=1`。
  - photos：`aa start -b com.ohos.photos -a com.ohos.photos.MainAbility` → pid 3308 存活；fbdump nz=29343（图库页 `fb_boot_full_1952.png`）。
- 备注：`const.distributed_file_property.enabled=false` 必须保留（true 时 hmdfs 缺失 → StartUser 失败 → 无云目录）；改动在 /system 与 /vendor，随镜像持久。
- 遗留：g2d 诊断版每帧 `copy done/readback` 日志、composer a279 日志仍在（hilog 每帧 E 级，可后续降噪）。

## 2026-12-15 20:00–20:14 定版验收 PASS（日志门控 + 应用扫测 + release_accept_v3.sh）

- **日志门控（persist.rs.gpu.log，默认 0 静音）**：g2d `VkbeLog/VkbeFileLog` 与 RS base 侧 `gapSinceRbEndMs / gpu readback ok / newFrameGapMs / GPU backend created / reqFrame waitMs / a272 / preRbGapMs` 全部改由运行时参数控制（需要排障时 `param set persist.rs.gpu.log 1` 后重启对应进程）。设备当前部署：g2d md5 `66b30f936adb7833e3901ea20afa6df7`、base `55369bba37251121373ca468a4f94f8b`（前版备份 `/data/lib_bak/g2d_549b6a9d.so`、`base_d2f5e17e.so`）。
- **应用扫测**（`bm dump -a` 45 bundle；`aa start`）：✓ settings/photos/contacts/mms/note（`-a MainAbility`）/distributedcalc/distributedmusicplayer/etsclock/smartperf/updateapp；✗ camera（`LIFECYCLE_HALF_TIMEOUT`，硬件不支持，已知）。
- **重启回归**：`navpix ok try=1 75.63` → `storage_fix restart 75.67` → `ok 83.75` → `done 83.95`（全程无人干预）；`/storage/cloud/100` 与 `/storage/media/100/local` 挂载；845MHz；frame=1；`VKBE=0`、`raster frame=0`（日志静音），保留 `a209`（idle ~5/s）与 `a265`。
- **滑屏实测**（settings 5×fling）：a209 116 帧 → 107/116 ≤18ms（92%），median 16.0ms，p90 17.0ms ≈ 60fps；`a265 paint avg≈15.2–15.5ms`；photos 冷启动 ~1.2s。
- **验收脚本**：`/root/release_accept_v3.sh`（串口/内核/6 进程/boot 时序/参数/storage 挂载/fbdump nz>15000/滑屏 ≥70% 帧 ≤18ms/日志静音/photos/内核 panic 审计）。两次修复自身解析 bug 后 **RESULT: PASS**（输出 `/root/accept_v3_2.out`）。
- **当前定版配置清单**（重启持久）：
  - `/system/etc/param/distributed_file.para`：`const.distributed_file_property.enabled=false`
  - `/etc/unirender.config`：`ENABLED_FOR_ALL`
  - `/system/usr/gpu/kgsl_port.ko`（/data/kgsl_rb.ko 复制）
  - `/system/etc/init/graphic.cfg`（`insmod /system/usr/gpu/kgsl_port.ko` + `exec /system/bin/sh /system/bin/vkp_gpu_init.sh`）
  - `/system/bin/vkp_gpu_init.sh`（keep_active=Y → userspace 845MHz 轮询）
  - `/vendor/bin/ohos_splashprep.sh`（`storage_fix()` 自愈；`tune_perf` 不动 distributeddata；`osAccount`/`ui.first`/`hmsymbolcfg` 参数）
  - 库：`lib2d_graphics.z.so`(a280+门控)、`librender_service_base.z.so`(a278+门控)、`libcomposer.z.so`(a279 插桩版)；`persist.rs.gpu.frame=1`、`persist.sys.graphic.hmsymbolcfg.enable=0`、`rosen.ui.first.enabled=0`
- 已知限制：相机不可用；无 EGL/GLES（UIFirst 禁用）；无 HMDFS 内核模块（用 LocalMount）。

## 2026-12-15 20:15–20:33 交互验证 + 连续重启稳定性（3 次重启，2 次验收 PASS）

- **桌面交互**（`uitest uiInput click/keyEvent`）：点图标能正常拉起应用（时钟 → ohos.samples.etsclock 5011，图库 → com.ohos.photos，备忘录 → com.ohos.note 6313，计算器 → ohos.samples.distributedcalc 弹出权限对话框）；`keyEvent Back/Home` 正常；桌面图标布局随启动使用顺序自动重排（点击坐标需按当前屏幕取）。
- **长时运行（uptime 30min）滑屏**：108/119 帧 ≤18ms（90.8%），median 16.0ms，p90 17.0ms；`a265 paint avg≈15.2ms` → 之前“22ms 回归”未复现。
- **连续重启稳定性**（20:25 与 20:28 两次重启，均无人干预）：
  - 20:25：`navpix ok 76.36`、`storage_fix restart 76.42`→`ok 84.51`、`done 84.79`；RS 1571/launcher 1794/systemui 2089；CLOUD_OK/MEDIA_OK；845MHz；frame=1。
  - 20:28：`navpix ok 75.41`、`storage_fix restart 75.44`→`ok 83.50`、`done 83.69`；RS 1541/launcher 1765/systemui 2063；CLOUD_OK/MEDIA_OK；845MHz；frame=1。
  - 随后 `release_accept_v3.sh` 再跑一次：**RESULT: PASS**（nz=25816、107/117 帧 ≤18ms、median 16.0、VKBE=0、photos ok、panic=0、signal_exits=0），输出 `/root/accept_v3_3.out`（已拷到 `doc/GPU_V2/accept_v3_3.out`）。
- 三次连续重启 + 多次验收 = PASS；`/vendor/bin/ohos_splashprep.sh` 的 storage_fix/navpix/perf_pin 全部按预期工作。

## 2026-12-15 20:25–20:43 稳定性复测（连续 4 次重启）+ 启动脚本清理 v30 + 交互验证

- 交互测试：桌面点击图标可拉起应用（时钟 5011、图库、备忘录 6313、计算器→权限弹窗）；`keyEvent Back/Home` 正常；桌面图标会按启动历史重排，坐标需现场取。
- 长时运行（uptime 30min）滑屏：108/119 帧 ≤18ms（90.8%），median 16.0ms，p90 17.0ms → 22ms 回归未复现。
- 连续重启（20:25/20:28）：`navpix ok 76.36/75.41`、`storage_fix ok 84.51/83.50`、`done 84.79/83.69`，CLOUD_OK/MEDIA_OK，845MHz/frame=1；20:30 验收 PASS（`accept_v3_3.out`）。
- **启动脚本 v30**（`/root/sp_v30_lf.sh` → `doc/GPU_V2/sp_v30_lf.sh`，md5 `e3d50d1a71287d8f0cbe1cfc757fb743`，244 行）：去掉 v28 的 `hlBoot0..3` 早期 hilog 抓取块（每 boot 4 次 hilog dump/1.8MB IO）；设备 `/vendor/bin` 安装需 `mount -o remount,rw /vendor`（/vendor 单独分区，`/` remount 不影响它）。
- 20:37 重启验证 v30：`navpix ok 75.06`、`storage_fix restart 75.09`→`ok 83.15`、`done 83.39`；首帧 22.19s；RS 1509/launcher 1787+2311/systemui 2118；`/data/hlBoot*` 不再生成；20:40 验收 **PASS**（`accept_v3_4.out`：nz=25816、113/123 帧 ≤18ms、median 16.0、VKBE=0、photos ok、panic=0、signal_exits=0）。
- 已产出交付文档 `/mnt/d/trae/hm/doc/GPU_V2/RELEASE_2026-12-15.md`（定版状态、配置清单 md5、验收方法、恢复/回滚步骤、已知限制）。

## 2026-12-15 20:45–21:30 日志门控（persist.rs.gpu.log）+ 验收 v4 PASS

- 目标：清掉 5×fling 抓包剩余调试行（a205=2131、a255=595、a209=240、a164=3、a265）；新增门控开关 `persist.rs.gpu.log`（默认 0；设 1 才输出调试日志；进程启动时静态读取一次）。g2d/base 的 VKBE/raster 行在 20:00–20:14 已用同一开关门控（`VkbeLogOn()`/`VkbeTraceOn()`）。
- 改动（均为带注释的内部插桩，非功能逻辑）：
  - `rosen/modules/render_service/core/pipeline/rs_main_thread.cpp`：`A2xxDbgOn()` 静态读 `persist.rs.gpu.log`；门控 `a205Mark`、`a164 processCommand`、`a164 vsync`、`a209 Render enter`、`a209 OnUniRenderDraw`。
  - `rosen/modules/render_service/core/pipeline/rs_render_service_connection.cpp`：`a164 commitTxn` 门控 + `#include <parameters.h>`。
  - `rosen/modules/render_service/core/pipeline/rs_uni_render_thread.cpp`：`a209 RSUniRenderThread::Render`、`a265 paint` 门控。
  - `rosen/modules/render_service_base/src/drawable/rs_misc_drawable.cpp`：`a255 children draw` 门控（`#include <parameters.h>`，`OHOS::system::GetParameter`）。
  - `rosen/modules/render_service_base/BUILD.gn`：`render_service_base_src` include_dirs 增 `"//base/startup/init/interfaces/innerkits/include/syspara"`（**改 BUILD.gn 后须 `gn gen out/arm64`，否则报 `'parameters.h' file not found`**）。
- 产物：`out/arm64/graphic/graphic_2d/librender_service.z.so` md5 `52bac4305a68a14d1034d7c30366a60c`；`librender_service_base.z.so` md5 `ca78d74c7b973f2876c7b40c54e68814`；`lib2d_graphics.z.so` md5 `66b30f936adb7833e3901ea20afa6df7`。已部署：`/system/lib64/librender_service.z.so`、`/system/lib64/platformsdk/librender_service_base.z.so`（备份在 `/data/lib_bak/`）。
- 验证（21:10–21:27）：
  - idle 4s：a205/a209/a255/a164/a265 行 = **0**（`hlH0.txt` 420 行）；5×fling：`hlH1.txt` 4123 行中 a205/a209/a255/a164/a265 = **0**、VKBE=0、raster=0。
  - `persist.rs.gpu.log=1` 后重启 RS：a205=630、a209=70、a255=27、a164=13、a265=1 → 门控可逆。
  - 注意：`kill -9 render_service` 后新 RS 会丢 `taskset -a -p c0`（perf_pin），需重打 pin，否则滑屏帧率降到 ~63%（验收脚本 v4 已内置 `taskset -a -p c0 $(pidof render_service)`）。
- **验收 v4**（`/root/release_accept_v4.sh`，结果 `/root/accept_v4b.out`，均已拷至 `doc/GPU_V2/`）：**RESULT: PASS** — kernel/6 进程/首帧 27.09s/boot done 84.35s/storage_fix ok/navpix ok/frame=1/845MHz/uni 配置/para=false/storage 挂载/fbdump nz=25816/idle 调试行 0/swipe 104/115（90.4%）≤18ms（median 16.0ms，p90 18.0ms）/photos 冷启动 ok/panic=0/signal_exits=0。
- 终态（21:29 重启后）：g2d `66b30f93`、RS `52bac430`、base `ca78d74c`、skia `5c53b6ef`、composer `7f4d38ac`；`cur_freq=845000000`；`persist.rs.gpu.frame=1`、`persist.rs.gpu.log=0`；`/storage/cloud/100` 存在。

## 2026-12-15 21:30–21:40 收尾：composer 诊断日志也门控（dmesg 干净）

- composer（`rosen/modules/composer/hdi_backend/src/splash_fb_composer.cpp`，`A2xxLogOn()` 静态读 `persist.rs.gpu.log`）：门控 per-frame 的 `a230 handle stride`、`present buf raw`、`present in buf`、`present N`、`commit validate`/`commit validated`（a044/a183）、`a188Stat`、`vblank tick`、`a250 present us`、以及 `a279` 一次性行；新增 `#include <parameters.h>`。
- 产物：`out/arm64/graphic/graphic_2d/libcomposer.z.so` md5 `19c2acbd36ea874d36b62ba1d48c32e9`（255,840B）→ 部署 `/system/lib64/libcomposer.z.so`（备份 `/data/lib_bak/composer_7f4d38ac.so`、`composer_e8de27fc` 同源）。
- 实测（21:38 重启后，uptime ~1.5min）：
  - dmesg：`splashfb:` 行 = **65**（原 ~5700/boot：commit validate 938×2、present 相关 1400×3 等）；`commit validate`/`present in buf`/`a230`/`present buf raw`/`a279`/`a188`/`a250` 实际行均为 0；dmesg 总行 7219（原 14631+）。
  - hilog idle 4s：调试行（a205/a209/a255/a164/a265/VKBE/raster frame）= **0**（总 435 行）。
  - 启动：`done 83.68s`；`845MHz`、`persist.rs.gpu.frame=1`、`/storage/cloud/100`、PS 正常；fbdump 39688B。
- 最终定版 md5（21:38）：g2d `66b30f936adb7833e3901ea20afa6df7`、RS `52bac4305a68a14d1034d7c30366a60c`、base `ca78d74c7b973f2876c7b40c54e68814`、skia `5c53b6ef7dece9c5d8eed46f0a1017de`、composer `19c2acbd36ea874d36b62ba1d48c32e9`。
- 说明：`persist.rs.gpu.log=1` 时上述所有行恢复（RS 进程启动时读取，需重启 RS 生效）。`release_accept_v4.sh` 仍 PASS（v4 已在 21:27 验证；composer 门控不改变功能）。

## 2026-12-15 21:41–21:48 最终复验（composer 门控后）

- composer 门控部署后（21:38 重启）再跑 `release_accept_v4.sh`：**RESULT: PASS**（`accept_v4c.out`）— 首帧 26.35s、boot done 83.68s、storage_fix ok、navpix ok、frame=1、845MHz、uni 配置、para=false、storage 双挂载、fbdump nz=25816、idle 调试行 0、swipe 77/82（93.9%）≤18ms（median 16.0、p90 17.0）、photos ok、panic=0、signal_exits=0。
- 可逆性验证：`persist.rs.gpu.log=1` + 重启 RS → composer 的 `a230`/`present in buf` 行恢复（dmesg 863→924 等）；设回 0 后重启。
- 收尾重启（21:48）：`done 83.92s`；dmesg `splashfb:` 行 65、总 7222；hilog idle 调试行 0（总 442）；`845000000`；`frame=1`、`log=0`、`/storage/cloud/100` ✓；fbdump 39688B；RS 1506/launcher 1745/systemui 2082。

## 2026-12-15 22:20–22:27 /data/vk（Turnip）纳入 release bundle

- `release_2026-12-15` 增补 `/data/vk/libvk236.so`（md5 `67a96f65…`，7,823,128B）+ `icd236.json`（`728ced1c…`）——GPU 帧路径必需的 Vulkan 驱动，缺失会退化 CPU raster。
- 串口拉取大文件会丢行；`scripts/pull_lines.py`（行号校验 + 二分重试）成功拉全 137248 行 base64，解码 md5 与设备一致。
- `install_release.sh` 13/13 `ok` 幂等通过；`md5sums.txt` / README 更新。
