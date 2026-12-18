# GPU 路线实施计划（Turnip/kgsl + RS Vulkan）— 2026-12-12 16:50

## 0. 已证实的结论（本日突破）
- Adreno 612 可用 Vulkan：自建 Turnip(Mesa 22.2.4, -Dfreedreno-kgsl) + kgsl_port.ko 已跑通。
  - `vk4`：VK_KHR_portability/subgroup/robustness2 全 TRUE；设备 `Turnip Adreno (TM) 612`，api=1.2.224；physical_device_init OK；gmem 135168 pages；gmem_iova 0x100000。
  - `vk5`（buffer fill）：PASS（3/3），`vkCreateDevice/vkQueueSubmit/vkWaitForFences` 全 0，1024 字全 0xdeadbeef。
  - `tri_render`：**三角形渲染 PASS**（IR3 编译 + 光栅化 + 颜色插值 + CPU 回读）。
  - `tri_render bench`（1080x2340, 60 帧）：**0.2855s → 210.1fps → 4.76ms/帧**（对比 CPU 软光栅当前 45ms/帧，约 10×）。
- OHOS Vulkan loader 有两个坑（已解决/已定位）：
  1. OHOS 版 loader 的 `loader_getenv` 走系统参数服务（不是 getenv），`VK_ICD_FILENAMES` 等环境变量不生效 → 用自建 loader（patched getenv + stderr 日志）绕过。
  2. 系统隐式层 `VK_LAYER_OHOS_surface`（/system/etc/vulkan/swapchain/vulkan/implicit_layer.d/VkLayer_swapchain.json）要求 ICD 支持 `VK_OHOS_native_buffer`，否则 vkCreateDevice 返回 -3；
     `DISABLE_OHOS_SWAPCHAIN_LAYER=1` 后系统栈即可创建设备（用自建 loader 时）。
- 系统侧代码就绪度（关键）：
  - `graphic_2d` 树内有完整 RS Vulkan 后端源码（rs_vulkan_context.cpp 657 行、rs_surface_ohos_vulkan.cpp 379、rs_surface_frame_ohos_vulkan.cpp 86、native_buffer_utils.cpp），路径 = NativeWindowBuffer → OH_NativeBuffer → `vkGetNativeBufferPropertiesOHOS` → `vkCreateImage`(external memory, `VK_EXTERNAL_MEMORY_HANDLE_TYPE_OHOS_NATIVE_BUFFER_BIT_OHOS`) → `vkAllocateMemory`(`VkImportNativeBufferInfoOHOS`) → Skia `Drawing::Surface::MakeFromBackendTexture`（Vulkan VKTextureInfo）→ 渲染 → NativeWindow QueueBuffer。
  - 每帧需要 `vkImportSemaphoreFdKHR`（VK_KHR_external_semaphore_fd, SYNC_FD）导入 NativeWindow acquire fence。
  - 构建开关：`graphic_config.gni` 里 `graphic_2d_feature_enable_vulkan=true`（product=phone 时自动 true；当前 args.gn 只开了 `graphic_2d_feature_ace_enable_gpu=true`）→ `gpu_defines += [ACE_ENABLE_VK, RS_ENABLE_VK]` 且链 `//third_party/vulkan-loader:vulkan_loader`；Skia 需 `skia_use_vulkan=true`（当前构建产物 libskia_canvaskit.z.so 无 MakeVulkan 符号 → 未编 Vulkan）。
- Turnip/OHOS 缺口（要写的代码，全部一处一处明确）：
  - `tu_kgsl.c` 已实现 `tu_bo_init_dmabuf`（IOCTL_KGSL_GPUOBJ_IMPORT, KGSL_USER_MEM_TYPE_DMABUF + GPUOBJ_INFO）⇒ **dmabuf 导入内核+用户态已通，不需要新写**。
  - 缺：① `vkGetNativeBufferPropertiesOHOS`（用 `/system/lib64/chipset-pub-sdk/libsurface.z.so` 的 `OH_NativeBuffer_GetBufferHandle` 取 BufferHandle{fd,format,stride,size}）；② `VkImportNativeBufferInfoOHOS` → 在 `tu_AllocateMemory` 中转 dmabuf → `tu_bo_init_dmabuf`；③ 图像外部内存路径：接受 `VkExternalMemoryImageCreateInfo`(OHOS handle type) + `VkExternalFormatOHOS`，导入图像强制 LINEAR/禁用 UBWC；④ 扩展名上报 `VK_OHOS_native_buffer` / `VK_OHOS_external_memory`；⑤ `tu_ImportSemaphoreFdKHR` 目前是 `tu_finishme`（kgsl 无 dma-fence 端口）→ 方案：RS 侧改 CPU `sync_wait(fenceFd)` 后提交（先跑通），或 kgsl 用 `IOCTL_KGSL_SYNCSOURCE_CREATE_FENCE/SIGNAL_FENCE` 造 dma-fence（内核端口需确认，风险高）。

## 1. 里程碑与工作量（估计，含调试缓冲）
- **R1 Turnip OHOS 扩展（2–4 天）**：实现上述 ①②③④ + 探针（导入一个 NativeWindowBuffer 的 gralloc dmabuf → VkImage 渲染 → QueueBuffer，或用 tri_render 改成渲染到 imported image 后 CPU 校验）。
  - 验收：`vk_nbext_test` 打印 props/创建设备/导入 buffer 渲染回读 PASS。
- **R2 Skia Vulkan 重建（1–2 天）**：`skia_use_vulkan=true` 构建 Skia（vulkan headers 用 //third_party/vulkan-headers），产出带 GrDirectContext::MakeVulkan 的 libskia_canvaskit；graphic_2d Drawing 适配层（skia_adapter/skia_gpu_context、vk_texture_info）随 RS_ENABLE_VK 编译。
- **R3 graphic_2d RS Vulkan 构建+bring-up（1–3 天）**：args 打开 vulkan → 重建 librender_service(_base)、用我们的 libvulkan.so(自建 loader)+turnip ICD（先改 loader 忽略 swapchain 层 or 换自建 loader）→ 首次上屏/首帧/截图验证。
- **R4 性能与稳定（1–2 天）**：测量 paint/present/帧率；处理 semaphore 释放、buffer 生命周期、回落逻辑（vulkan 失败回 softpipe）。
- 合计 **约 6–10 个工作日**。

## 2. 风险与对策
- Skia Vulkan 在 OHOS 编译可能报大量错 → 对策：只编译 skia vulkan 后端 + drawing 适配层，先不启 ACE VK（只让 RS 用 VK）。
- 外部 semaphore：若 syncsource dma-fence 端口不完整 → RS 侧 CPU wait（会牺牲 1–3ms/帧，可接受）。
- 导入图像线性/UBWC 对齐问题（gralloc stride≠width*4）→ 在 `vkCreateImage` 时按 BufferHandle.stride 设 row pitch，禁用 UBWC。
- 崩溃回滚：新库放 /data/spike，验证后用 devkit 开关切换；随时可回 stock（composer 已 a270、swrast softpipe）。

## 3. 当前设备/资产状态（截至 16:50）
- 设备：OHOS 正常、三键在、22fps、USB 串口可连；partial render=0。
- 探针资产：`/data/vk/`（libvulkan_freedreno.so md5 b9e27adea968187e4fb5597a6d6b6b91 或 f0facb82…、自建 loader libvulkan.so、libdrm.so、vk4/vk5/vk6/tri_render、tri_*.spv）。
- 主机资产：`/root/vkprobe/*.c`、`/root/mesa-a64/build-tu`（源码带 A612 GPUId + glslang）、`/root/vkloader_src`（patched loader source + /root/build_loader.sh）、`/root/ohos50/.../third_party/mesa3d`（源码树，注意 build-tu 与源码分离）。
- 回滚资产：`/root/release/{boot_release.img,system_lib3.img,vendor_fix8.img}`、`/data/dri_softpipe_bak.so`、`/data/librender_service_good.so`。
