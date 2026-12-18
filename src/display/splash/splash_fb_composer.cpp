/*
 * splash_fb_composer.cpp: presents OHOS client-composed frames into /dev/fb0,
 * which on violet is the framebuffer that the ABL bootloader keeps scanning
 * (physical 0x9c000000). This lets the standard OpenHarmony UI become visible
 * on the panel even though the kernel has no working DSI/DRM output.
 */
#include "splash_fb_composer.h"

#include <fcntl.h>
#include <linux/fb.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <thread>

#include "buffer_handle.h"
#include "hdi_log.h"

namespace OHOS {
namespace Rosen {

namespace {
constexpr uint32_t SCREEN_W = 1080;
constexpr uint32_t SCREEN_H = 2340;
constexpr uint32_t DEFAULT_STRIDE_PX = 1088; // 1080 aligned to 32px, bytes = 4352

static std::atomic<uint32_t> g_blitFrames(0);

void FillDisplayRect(uint32_t *base, uint32_t stridePx, uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t color)
{
    if (base == nullptr) {
        return;
    }
    for (uint32_t row = y; row < y + h && row < SCREEN_H; ++row) {
        uint32_t *line = base + row * stridePx + x;
        for (uint32_t col = 0; col < w && x + col < SCREEN_W; ++col) {
            line[col] = color;
        }
    }
}
} // namespace

int32_t SplashFbComposer::RegHotPlugCallback(HotPlugCallback cb, void *data)
{
    HLOGI("splashfb: RegHotPlugCallback cb=%p", cb);
    {
        std::lock_guard<std::mutex> guard(lock_);
        hotPlugCb_ = cb;
        hotPlugData_ = data;
    }
    StartHotPlug();
    return DISPLAY_SUCCESS;
}

void SplashFbComposer::StartHotPlug()
{
    if (hotplugStarted_) {
        return;
    }
    hotplugStarted_ = true;
    std::thread([this]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(800));
        HotPlugCallback cb = nullptr;
        void *data = nullptr;
        {
            std::lock_guard<std::mutex> guard(lock_);
            cb = hotPlugCb_;
            data = hotPlugData_;
        }
        if (cb != nullptr) {
            HLOGI("splashfb: delivering hotplug dev=0 connected=1");
            cb(0, true, data);
        }
    }).detach();
}

int32_t SplashFbComposer::RegDisplayVBlankCallback(uint32_t devId, VBlankCallback cb, void *data)
{
    HLOGI("splashfb: RegDisplayVBlankCallback dev=%u cb=%p", devId, cb);
    {
        std::lock_guard<std::mutex> guard(lock_);
        vblankCb_ = cb;
        vblankData_ = data;
    }
    StartVBlank();
    return DISPLAY_SUCCESS;
}

void SplashFbComposer::StartVBlank()
{
    if (vblankStarted_) {
        return;
    }
    vblankStarted_ = true;
    std::thread([this]() {
        unsigned int seq = 0;
        while (true) {
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
            VBlankCallback cb = nullptr;
            void *data = nullptr;
            bool enabled = false;
            {
                std::lock_guard<std::mutex> guard(lock_);
                cb = vblankCb_;
                data = vblankData_;
                enabled = vblankEnabled_;
            }
            if (cb != nullptr && enabled) {
                uint64_t ns = static_cast<uint64_t>(
                    std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::steady_clock::now().time_since_epoch()).count());
                cb(seq++, ns, data);
            }
        }
    }).detach();
}

int32_t SplashFbComposer::SetDisplayVsyncEnabled(uint32_t devId, bool enabled)
{
    std::lock_guard<std::mutex> guard(lock_);
    vblankEnabled_ = enabled;
    return DISPLAY_SUCCESS;
}

int32_t SplashFbComposer::GetDisplayCapability(uint32_t devId, DisplayCapability &info)
{
    info = DisplayCapability();
    info.name = "splashfb";
    info.type = DISP_INTF_MIPI;
    info.phyWidth = SCREEN_W;
    info.phyHeight = SCREEN_H;
    info.supportLayers = 8;
    info.virtualDispCount = 0;
    info.supportWriteBack = false;
    info.propertyCount = 0;
    HLOGI("splashfb: GetDisplayCapability dev=%u", devId);
    return DISPLAY_SUCCESS;
}

int32_t SplashFbComposer::GetDisplaySupportedModes(uint32_t devId, std::vector<DisplayModeInfo> &modes)
{
    (void)devId;
    modes.clear();
    DisplayModeInfo mode = {};
    mode.width = static_cast<int32_t>(SCREEN_W);
    mode.height = static_cast<int32_t>(SCREEN_H);
    mode.freshRate = 60;
    mode.id = 0;
    modes.push_back(mode);
    return DISPLAY_SUCCESS;
}

int32_t SplashFbComposer::GetDisplayMode(uint32_t devId, uint32_t &modeId)
{
    (void)devId;
    modeId = 0;
    return DISPLAY_SUCCESS;
}

int32_t SplashFbComposer::SetDisplayMode(uint32_t devId, uint32_t modeId)
{
    (void)devId;
    (void)modeId;
    return DISPLAY_SUCCESS;
}

int32_t SplashFbComposer::GetDisplayPowerStatus(uint32_t devId, DispPowerStatus &status)
{
    (void)devId;
    status = POWER_STATUS_ON;
    return DISPLAY_SUCCESS;
}

int32_t SplashFbComposer::SetDisplayPowerStatus(uint32_t devId, DispPowerStatus status)
{
    (void)devId;
    (void)status;
    return DISPLAY_SUCCESS;
}

int32_t SplashFbComposer::GetDisplayBacklight(uint32_t devId, uint32_t &level)
{
    (void)devId;
    level = 255;
    return DISPLAY_SUCCESS;
}

int32_t SplashFbComposer::SetDisplayBacklight(uint32_t devId, uint32_t level)
{
    (void)devId;
    (void)level;
    return DISPLAY_SUCCESS;
}

int32_t SplashFbComposer::SetClientBufferCacheCount(uint32_t devId, uint32_t count)
{
    (void)devId;
    (void)count;
    return DISPLAY_SUCCESS;
}

int32_t SplashFbComposer::CreateLayer(uint32_t devId, const LayerInfo &layerInfo, uint32_t cacheCount, uint32_t &layerId)
{
    std::lock_guard<std::mutex> guard(lock_);
    layerId = static_cast<uint32_t>(layerIds_.size());
    layerIds_.push_back(layerId);
    layerTypes_.push_back(COMPOSITION_CLIENT);
    (void)devId;
    (void)layerInfo;
    (void)cacheCount;
    HLOGI("splashfb: CreateLayer id=%u", layerId);
    return DISPLAY_SUCCESS;
}

int32_t SplashFbComposer::DestroyLayer(uint32_t devId, uint32_t layerId)
{
    (void)devId;
    (void)layerId;
    return DISPLAY_SUCCESS;
}

int32_t SplashFbComposer::PrepareDisplayLayers(uint32_t devId, bool &needFlushFb)
{
    (void)devId;
    needFlushFb = false;
    std::lock_guard<std::mutex> guard(lock_);
    for (auto &type : layerTypes_) {
        type = COMPOSITION_CLIENT;
    }
    return DISPLAY_SUCCESS;
}

int32_t SplashFbComposer::GetDisplayCompChange(uint32_t devId, std::vector<uint32_t> &layers, std::vector<int32_t> &types)
{
    (void)devId;
    std::lock_guard<std::mutex> guard(lock_);
    layers = layerIds_;
    types.clear();
    for (size_t i = 0; i < layerIds_.size(); ++i) {
        types.push_back(COMPOSITION_CLIENT);
    }
    return DISPLAY_SUCCESS;
}

int32_t SplashFbComposer::SetLayerCompositionType(uint32_t devId, uint32_t layerId, CompositionType type)
{
    (void)devId;
    std::lock_guard<std::mutex> guard(lock_);
    if (layerId < layerTypes_.size()) {
        layerTypes_[layerId] = type;
    }
    return DISPLAY_SUCCESS;
}

int32_t SplashFbComposer::SetDisplayClientBuffer(uint32_t devId, const BufferHandle *buffer, uint32_t seqNo, int32_t fence)
{
    (void)devId;
    (void)seqNo;
    (void)fence;
    std::lock_guard<std::mutex> guard(lock_);
    if (buffer != nullptr) {
        clientBuffer_ = const_cast<BufferHandle *>(buffer);
    }
    return DISPLAY_SUCCESS;
}

int32_t SplashFbComposer::Commit(uint32_t devId, int32_t &fence)
{
    (void)devId;
    fence = -1;
    Present(clientBuffer_);
    return DISPLAY_SUCCESS;
}

int32_t SplashFbComposer::CommitAndGetReleaseFence(uint32_t devId, int32_t &fence, int32_t &skipState, bool &needFlush,
    std::vector<uint32_t> &layers, std::vector<int32_t> &fences, bool isValidated)
{
    (void)devId;
    fence = -1;
    layers.clear();
    fences.clear();
    needFlush = false;
    if (!isValidated) {
        // Ask ROSEN to validate: we are a "device" that cannot compose anything itself,
        // so every layer has to come back as client composition.
        skipState = 1;
        return DISPLAY_SUCCESS;
    }
    skipState = 0;
    Present(clientBuffer_);
    return DISPLAY_SUCCESS;
}

int32_t SplashFbComposer::GetDisplayReleaseFence(uint32_t devId, std::vector<uint32_t> &layers, std::vector<int32_t> &fences)
{
    (void)devId;
    layers.clear();
    fences.clear();
    return DISPLAY_SUCCESS;
}

int32_t SplashFbComposer::ClearClientBuffer(uint32_t devId)
{
    (void)devId;
    std::lock_guard<std::mutex> guard(lock_);
    clientBuffer_ = nullptr;
    return DISPLAY_SUCCESS;
}

int32_t SplashFbComposer::ClearLayerBuffer(uint32_t devId, uint32_t layerId)
{
    (void)devId;
    (void)layerId;
    return DISPLAY_SUCCESS;
}

void SplashFbComposer::Present(const BufferHandle *buffer)
{
    if (buffer == nullptr) {
        return;
    }
    if (fbBase_ == nullptr) {
        int fd = open("/dev/fb0", O_RDWR);
        if (fd < 0) {
            HLOGE("splashfb: open /dev/fb0 failed");
            return;
        }
        struct fb_fix_screeninfo fix = {};
        struct fb_var_screeninfo var = {};
        if (ioctl(fd, FBIOGET_FSCREENINFO, &fix) != 0 || ioctl(fd, FBIOGET_VSCREENINFO, &var) != 0) {
            HLOGE("splashfb: fb ioctl failed");
            close(fd);
            return;
        }
        size_t size = static_cast<size_t>(fix.line_length) * var.yres_virtual;
        void *base = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        close(fd);
        if (base == MAP_FAILED) {
            HLOGE("splashfb: fb mmap failed");
            return;
        }
        fbBase_ = base;
        fbSize_ = size;
        HLOGI("splashfb: fb mapped %zu bytes, line_length=%u, %ux%u", size, fix.line_length, var.xres, var.yres);
        uint32_t *pixels = static_cast<uint32_t *>(fbBase_);
        FillDisplayRect(pixels, fix.line_length / 4, 0, 0, SCREEN_W, SCREEN_H, 0x00202060);
    }

    void *src = buffer->virAddr;
    if (src == nullptr) {
        return;
    }
    uint32_t rowBytes = 4u * SCREEN_W;
    uint32_t srcStrideBytes = static_cast<uint32_t>(buffer->stride) * 4u;
    if (srcStrideBytes < rowBytes || static_cast<int64_t>(buffer->size) < static_cast<int64_t>(srcStrideBytes) * buffer->height / 4) {
        srcStrideBytes = rowBytes;
    }
    uint32_t dstStrideBytes = static_cast<uint32_t>(fbSize_) / SCREEN_H;
    if (dstStrideBytes < rowBytes) {
        dstStrideBytes = rowBytes;
    }
    uint8_t *dst = static_cast<uint8_t *>(fbBase_);
    const uint8_t *s = static_cast<const uint8_t *>(src);
    uint32_t rows = SCREEN_H < static_cast<uint32_t>(buffer->height) ? SCREEN_H : static_cast<uint32_t>(buffer->height);
    for (uint32_t y = 0; y < rows; ++y) {
        // Source is RGBA8888; the splash framebuffer is treated as little-endian RGBX.
        // Byte order identical, alpha byte is ignored by the bootloader.
        memcpy(dst + static_cast<size_t>(y) * dstStrideBytes, s + static_cast<size_t>(y) * srcStrideBytes, rowBytes);
    }
    uint32_t n = ++g_blitFrames;
    if ((n % 120) == 1) {
        HLOGI("splashfb: presented frame %u (%dx%d fmt=%d stride=%d)", n, buffer->width, buffer->height,
              buffer->format, buffer->stride);
    }
}

} // namespace Rosen
} // namespace OHOS
