#!/usr/bin/env python3
"""Generate splash_fb_composer.h/.cpp from the OHOS composer HDI interface headers.

The class implements every pure virtual of V1_0/V1_1/V1_2 IDisplayComposerInterface.
Only the methods needed by Rosen's client-composition path are real; everything else
returns a benign value so that RS keeps running.
"""
import os
import re
import sys

ROOT = "/root/ohos50/OpenHarmony-v5.0.3-Release/OpenHarmony"
IFACE = os.path.join(ROOT, "drivers/interface/display/composer")
OUT_DIR = "/root/ohos50/OpenHarmony-v5.0.3-Release/OpenHarmony/foundation/graphic/graphic_2d/rosen/modules/composer/hdi_backend"

HEADERS = [
    os.path.join(IFACE, "v1_0/include/idisplay_composer_interface.h"),
    os.path.join(IFACE, "v1_1/include/idisplay_composer_interface.h"),
    os.path.join(IFACE, "v1_2/include/idisplay_composer_interface.h"),
]


def split_top(params: str):
    parts, depth, cur = [], 0, ""
    for ch in params:
        if ch in "<([":
            depth += 1
        elif ch in ">)]":
            depth -= 1
        if ch == "," and depth == 0:
            parts.append(cur.strip())
            cur = ""
        else:
            cur += ch
    if cur.strip():
        parts.append(cur.strip())
    return parts


def strip_default(decl: str) -> str:
    decl = decl.strip()
    while decl.endswith(";"):
        decl = decl[:-1].strip()
    return re.sub(r"\s*=\s*0\s*$", "", decl).strip()


def parse_methods(path: str):
    txt = open(path, encoding="utf-8").read()
    lines = txt.splitlines()
    methods = []
    i = 0
    while i < len(lines):
        # join continuation lines until we hit a ';'
        line = lines[i]
        stripped = line.strip()
        if stripped.startswith("virtual ") and not stripped.startswith("virtual ~"):
            buf = line
            while ";" not in buf and i + 1 < len(lines):
                i += 1
                buf += " " + lines[i].strip()
            m = re.search(r"virtual\s+(.*?;)", buf)
            if m:
                decl = strip_default(m.group(1))
                if "=" in decl.split("(")[0]:
                    pass
                else:
                    methods.append(decl)
        i += 1
    return methods


def param_names(params: str):
    names = []
    for part in split_top(params):
        part = part.strip()
        if not part:
            continue
        part = re.sub(r"=.*$", "", part).strip()
        # arrays like args[] -> use base name
        m = re.search(r"([A-Za-z_]\w*)\s*(\[\s*\])?\s*$", part)
        names.append(m.group(1) if m else "")
    return names


def parse_decl(decl: str):
    # returns (ret, name, params)
    m = re.match(r"(.+?)\s+(\w+)\s*\((.*)\)\s*$", decl.strip(), re.S)
    if not m:
        raise RuntimeError("cannot parse decl: " + decl)
    return m.group(1).strip(), m.group(2), m.group(3).strip()


CUSTOM = {
    "AddDeathRecipient": "return false;",
    "RemoveDeathRecipient": "return false;",
    "RegHotPlugCallback": "hotPlugCb_ = cb; hotPlugData_ = data; StartHotPlug(); return DISPLAY_SUCCESS;",
    "RegDisplayVBlankCallback": "vblankCb_ = cb; vblankData_ = data; StartVBlank(); return DISPLAY_SUCCESS;",
    "SetDisplayVsyncEnabled": "vblankEnabled_ = enabled; return DISPLAY_SUCCESS;",
    "SetClientBufferCacheCount": "return DISPLAY_SUCCESS;",
    "GetDisplayCapability": """
        info = DisplayCapability{};
        info.name = "splashfb";
        info.type = DISP_INTF_MIPI;
        info.phyWidth = 1080;
        info.phyHeight = 2340;
        info.supportLayers = 8;
        info.virtualDispCount = 0;
        info.supportWriteBack = false;
        info.propertyCount = 0;
        return DISPLAY_SUCCESS;""",
    "GetDisplaySupportedModes": """
        modes.clear();
        DisplayModeInfo mode{};
        mode.width = 1080;
        mode.height = 2340;
        mode.freshRate = 60;
        mode.id = 0;
        modes.push_back(mode);
        return DISPLAY_SUCCESS;""",
    "GetDisplayMode": "modeId = 0; return DISPLAY_SUCCESS;",
    "SetDisplayMode": "return DISPLAY_SUCCESS;",
    "GetDisplayPowerStatus": "status = POWER_STATUS_ON; return DISPLAY_SUCCESS;",
    "SetDisplayPowerStatus": "return DISPLAY_SUCCESS;",
    "GetDisplayBacklight": "level = 255; return DISPLAY_SUCCESS;",
    "SetDisplayBacklight": "return DISPLAY_SUCCESS;",
    "CreateLayer": """
        layerId = static_cast<uint32_t>(layerIds_.size());
        layerIds_.push_back(layerId);
        layerTypes_.push_back(COMPOSITION_CLIENT);
        return DISPLAY_SUCCESS;""",
    "DestroyLayer": "return DISPLAY_SUCCESS;",
    "PrepareDisplayLayers": """
        needFlushFb = false;
        for (auto &t : layerTypes_) { t = COMPOSITION_CLIENT; }
        return DISPLAY_SUCCESS;""",
    "GetDisplayCompChange": """
        layers = layerIds_;
        types.clear();
        for (size_t i = 0; i < layerIds_.size(); ++i) { types.push_back(COMPOSITION_CLIENT); }
        return DISPLAY_SUCCESS;""",
    "SetLayerCompositionType": """
        if (layerId < layerTypes_.size()) { layerTypes_[layerId] = type; }
        return DISPLAY_SUCCESS;""",
    "SetDisplayClientBuffer": """
        if (buffer != nullptr) { clientBuffer_ = const_cast<BufferHandle *>(buffer); }
        return DISPLAY_SUCCESS;""",
    "ClearClientBuffer": "clientBuffer_ = nullptr; return DISPLAY_SUCCESS;",
    "ClearLayerBuffer": "return DISPLAY_SUCCESS;",
    "Commit": "fence = -1; Present(clientBuffer_); return DISPLAY_SUCCESS;",
    "CommitAndGetReleaseFence": """
        fence = -1;
        layers.clear();
        fences.clear();
        needFlush = false;
        if (!isValidated) {
            // Force Rosen onto the client-composition path: a real device would have
            // validated the layer composition types here.
            skipState = 1;
            return DISPLAY_SUCCESS;
        }
        skipState = 0;
        Present(clientBuffer_);
        return DISPLAY_SUCCESS;""",
    "GetDisplayReleaseFence": "layers.clear(); fences.clear(); return DISPLAY_SUCCESS;",
    "GetDisplaySupportedColorGamuts": "gamuts.clear(); return DISPLAY_SUCCESS;",
    "GetHDRCapabilityInfos": "return DISPLAY_SUCCESS;",
    "GetDisplayVBlankPeriod": "period = 16666666; return DISPLAY_SUCCESS;",
    "RegRefreshCallback": "return DISPLAY_SUCCESS;",
    "RegDisplayVBlankIdleCallback": "return DISPLAY_SUCCESS;",
    "RegSeamlessChangeCallback": "return DISPLAY_SUCCESS;",
    "GetSupportedLayerPerFrameParameterKey": "keys.clear(); return DISPLAY_SUCCESS;",
    "GetDisplaySupportedModesExt": "modes.clear(); return DISPLAY_SUCCESS;",
    "CreateVirtualDisplay": "return DISPLAY_NOT_SUPPORT;",
    "DestroyVirtualDisplay": "return DISPLAY_NOT_SUPPORT;",
    "SetVirtualDisplayBuffer": "return DISPLAY_NOT_SUPPORT;",
    "GetHardwareCursorStats": "frameCount = 0; vsyncCount = 0; return DISPLAY_SUCCESS;",
    "EnableHardwareCursorStats": "return DISPLAY_SUCCESS;",
    "SetHardwareCursorPosition": "return DISPLAY_SUCCESS;",
    "SetDisplayActiveRegion": "return DISPLAY_SUCCESS;",
    "SetDisplayConstraint": "return DISPLAY_SUCCESS;",
    "GetDisplayProperty": "value = 0; return DISPLAY_SUCCESS;",
    "SetDisplayProperty": "return DISPLAY_SUCCESS;",
    "SetDisplayClientCrop": "return DISPLAY_SUCCESS;",
    "SetDisplayClientDamage": "return DISPLAY_SUCCESS;",
    "SetDisplayOverlayResolution": "return DISPLAY_SUCCESS;",
}


def main():
    seen = set()
    decls = []
    for h in HEADERS:
        for d in parse_methods(h):
            ret, name, params = parse_decl(d)
            if name in seen:
                continue
            seen.add(name)
            decls.append((ret, name, params, d))

    os.makedirs(os.path.join(OUT_DIR, "include"), exist_ok=True)
    os.makedirs(os.path.join(OUT_DIR, "src"), exist_ok=True)

    hdr = []
    hdr.append("/*")
    hdr.append(" * splash_fb_composer.h: generated by disp2/a/gen_splash2.py.")
    hdr.append(" * Presents Rosen client-composed frames into /dev/fb0 (ABL splash framebuffer).")
    hdr.append(" */")
    hdr.append("#ifndef ROSEN_MODULES_COMPOSER_HDI_BACKEND_SPLASH_FB_COMPOSER_H")
    hdr.append("#define ROSEN_MODULES_COMPOSER_HDI_BACKEND_SPLASH_FB_COMPOSER_H")
    hdr.append("")
    hdr.append("#include <cstdint>")
    hdr.append("#include <mutex>")
    hdr.append("#include <vector>")
    hdr.append("")
    hdr.append('#include "v1_2/include/idisplay_composer_interface.h"')
    hdr.append('#include "buffer_handle.h"')
    hdr.append("")
    hdr.append("namespace OHOS {")
    hdr.append("namespace Rosen {")
    hdr.append("")
    hdr.append("namespace SplashV1_0 = OHOS::HDI::Display::Composer::V1_0;")
    hdr.append("namespace SplashV1_1 = OHOS::HDI::Display::Composer::V1_1;")
    hdr.append("")
    for t in ("DisplayCapability", "DisplayModeInfo", "DispPowerStatus", "IRect", "ColorGamut", "GamutMap",
              "HDRCapability", "HDRMetadataKey", "LayerInfo", "LayerAlpha", "TransformType", "CompositionType",
              "BlendType", "ColorDataSpace", "HDRMetaData", "PresentTimestampType", "PresentTimestamp",
              "ExtDataHandle", "MaskInfo", "LayerColor"):
        hdr.append("using SplashV1_0::%s;" % t)
    hdr.append("using SplashV1_1::DisplayModeInfoExt;")
    for c in ("DISPLAY_SUCCESS", "DISPLAY_NOT_SUPPORT", "DISP_INTF_MIPI", "POWER_STATUS_ON",
              "COMPOSITION_CLIENT", "COMPOSITION_DEVICE", "COMPOSITION_CURSOR"):
        hdr.append("using SplashV1_0::%s;" % c)
    for cb in ("HotPlugCallback", "VBlankCallback", "SeamlessChangeCallback", "ModeCallback", "RefreshCallback",
               "VBlankIdleCallback"):
        hdr.append("using OHOS::HDI::Display::%s;" % cb)
    hdr.append("")
    hdr.append("class SplashFbComposer : public OHOS::HDI::Display::Composer::V1_2::IDisplayComposerInterface {")
    hdr.append("public:")
    hdr.append("    SplashFbComposer() = default;")
    hdr.append("    ~SplashFbComposer() override = default;")
    for ret, name, params, d in decls:
        if name == "AddDeathRecipient" or name == "RemoveDeathRecipient":
            hdr.append("    %s override;" % d)
        elif ret == "void":
            hdr.append("    %s override;" % d)
        else:
            hdr.append("    %s override;" % d)
    hdr.append("")
    hdr.append("private:")
    hdr.append("    void StartHotPlug();")
    hdr.append("    void StartVBlank();")
    hdr.append("    void Present(const BufferHandle *buffer);")
    hdr.append("")
    hdr.append("    std::mutex lock_;")
    hdr.append("    HotPlugCallback hotPlugCb_ = nullptr;")
    hdr.append("    void *hotPlugData_ = nullptr;")
    hdr.append("    VBlankCallback vblankCb_ = nullptr;")
    hdr.append("    void *vblankData_ = nullptr;")
    hdr.append("    bool vblankEnabled_ = false;")
    hdr.append("    bool hotplugStarted_ = false;")
    hdr.append("    bool vblankStarted_ = false;")
    hdr.append("    std::vector<uint32_t> layerIds_;")
    hdr.append("    std::vector<CompositionType> layerTypes_;")
    hdr.append("    BufferHandle *clientBuffer_ = nullptr;")
    hdr.append("    void *fbBase_ = nullptr;")
    hdr.append("    size_t fbSize_ = 0;")
    hdr.append("};")
    hdr.append("")
    hdr.append("} // namespace Rosen")
    hdr.append("} // namespace OHOS")
    hdr.append("")
    hdr.append("#endif // ROSEN_MODULES_COMPOSER_HDI_BACKEND_SPLASH_FB_COMPOSER_H")
    hdr_path = os.path.join(OUT_DIR, "include/splash_fb_composer.h")
    open(hdr_path, "w", encoding="utf-8").write("\n".join(hdr) + "\n")

    cpp = []
    cpp.append("/*")
    cpp.append(" * splash_fb_composer.cpp: generated by disp2/a/gen_splash2.py.")
    cpp.append(" * Client-composition only composer that blits every validated frame to /dev/fb0.")
    cpp.append(" */")
    cpp.append('#include "splash_fb_composer.h"')
    cpp.append("")
    cpp.append("#include <fcntl.h>")
    cpp.append("#include <linux/fb.h>")
    cpp.append("#include <sys/ioctl.h>")
    cpp.append("#include <sys/mman.h>")
    cpp.append("#include <sys/stat.h>")
    cpp.append("#include <sys/sysmacros.h>")
    cpp.append("#include <unistd.h>")
    cpp.append("")
    cpp.append("#include <atomic>")
    cpp.append("#include <chrono>")
    cpp.append("#include <cstring>")
    cpp.append("#include <thread>")
    cpp.append("")
    cpp.append('#include "buffer_handle.h"')
    cpp.append('#include "hdi_log.h"')
    cpp.append("")
    cpp.append("namespace OHOS {")
    cpp.append("namespace Rosen {")
    cpp.append("")
    cpp.append("namespace {")
    cpp.append("constexpr uint32_t SPLASH_W = 1080;")
    cpp.append("constexpr uint32_t SPLASH_H = 2340;")
    cpp.append("std::atomic<uint32_t> g_blitFrames(0);")
    cpp.append("")
    cpp.append("void FillRect(uint32_t *base, uint32_t stridePx, uint32_t color)")
    cpp.append("{")
    cpp.append("    if (base == nullptr) {")
    cpp.append("        return;")
    cpp.append("    }")
    cpp.append("    for (uint32_t y = 0; y < SPLASH_H; ++y) {")
    cpp.append("        uint32_t *line = base + static_cast<size_t>(y) * stridePx;")
    cpp.append("        for (uint32_t x = 0; x < SPLASH_W; ++x) {")
    cpp.append("            line[x] = color;")
    cpp.append("        }")
    cpp.append("    }")
    cpp.append("}")
    cpp.append("") 
    cpp.append("bool EnsureFbNode()")
    cpp.append("{")
    cpp.append('    if (access("/dev/fb0", F_OK) == 0) {')
    cpp.append("        return true;")
    cpp.append("    }")
    cpp.append('    if (access("/sys/class/graphics/fb0", F_OK) != 0) {')
    cpp.append("        return false;")
    cpp.append("    }")
    cpp.append('    if (mknod("/dev/fb0", S_IFCHR | 0660, makedev(29, 0)) != 0) {')
    cpp.append('        HLOGE("splashfb: mknod /dev/fb0 failed");')
    cpp.append("        return false;")
    cpp.append("    }")
    cpp.append('    HLOGI("splashfb: created /dev/fb0 node");')
    cpp.append("    return true;")
    cpp.append("}")
    cpp.append("} // namespace")
    cpp.append("")
    cpp.append("void SplashFbComposer::StartHotPlug()")
    cpp.append("{")
    cpp.append("    std::lock_guard<std::mutex> guard(lock_);")
    cpp.append("    if (hotplugStarted_) {")
    cpp.append("        return;")
    cpp.append("    }")
    cpp.append("    hotplugStarted_ = true;")
    cpp.append("    std::thread([this]() {")
    cpp.append("        std::this_thread::sleep_for(std::chrono::milliseconds(800));")
    cpp.append("        HotPlugCallback cb = nullptr;")
    cpp.append("        void *data = nullptr;")
    cpp.append("        {")
    cpp.append("            std::lock_guard<std::mutex> g(lock_);")
    cpp.append("            cb = hotPlugCb_;")
    cpp.append("            data = hotPlugData_;")
    cpp.append("        }")
    cpp.append("        if (cb != nullptr) {")
    cpp.append('            HLOGI("splashfb: hotplug dev=0 connected=1");')
    cpp.append("            cb(0, true, data);")
    cpp.append("        }")
    cpp.append("    }).detach();")
    cpp.append("}")
    cpp.append("")
    cpp.append("void SplashFbComposer::StartVBlank()")
    cpp.append("{")
    cpp.append("    std::lock_guard<std::mutex> guard(lock_);")
    cpp.append("    if (vblankStarted_) {")
    cpp.append("        return;")
    cpp.append("    }")
    cpp.append("    vblankStarted_ = true;")
    cpp.append("    std::thread([this]() {")
    cpp.append("        unsigned int seq = 0;")
    cpp.append("        while (true) {")
    cpp.append("            std::this_thread::sleep_for(std::chrono::milliseconds(16));")
    cpp.append("            VBlankCallback cb = nullptr;")
    cpp.append("            void *data = nullptr;")
    cpp.append("            bool enabled = false;")
    cpp.append("            {")
    cpp.append("                std::lock_guard<std::mutex> g(lock_);")
    cpp.append("                cb = vblankCb_;")
    cpp.append("                data = vblankData_;")
    cpp.append("                enabled = vblankEnabled_;")
    cpp.append("            }")
    cpp.append("            if (cb != nullptr && enabled) {")
    cpp.append("                uint64_t ns = static_cast<uint64_t>(")
    cpp.append("                    std::chrono::duration_cast<std::chrono::nanoseconds>(")
    cpp.append("                        std::chrono::steady_clock::now().time_since_epoch()).count());")
    cpp.append("                cb(seq++, ns, data);")
    cpp.append("            }")
    cpp.append("        }")
    cpp.append("    }).detach();")
    cpp.append("}")
    cpp.append("")
    cpp.append("void SplashFbComposer::Present(const BufferHandle *buffer)")
    cpp.append("{")
    cpp.append("    if (buffer == nullptr || buffer->virAddr == nullptr) {")
    cpp.append("        return;")
    cpp.append("    }")
    cpp.append("    if (fbBase_ == nullptr) {")
    cpp.append("        if (!EnsureFbNode()) {")
    cpp.append("            return;")
    cpp.append("        }")
    cpp.append('        int fd = open("/dev/fb0", O_RDWR);')
    cpp.append("        if (fd < 0) {")
    cpp.append('            HLOGE("splashfb: open /dev/fb0 failed");')
    cpp.append("            return;")
    cpp.append("        }")
    cpp.append("        struct fb_fix_screeninfo fix = {};")
    cpp.append("        struct fb_var_screeninfo var = {};")
    cpp.append("        if (ioctl(fd, FBIOGET_FSCREENINFO, &fix) != 0 || ioctl(fd, FBIOGET_VSCREENINFO, &var) != 0) {")
    cpp.append('            HLOGE("splashfb: fb ioctl failed");')
    cpp.append("            close(fd);")
    cpp.append("            return;")
    cpp.append("        }")
    cpp.append("        size_t size = static_cast<size_t>(fix.line_length) * var.yres_virtual;")
    cpp.append("        void *base = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);")
    cpp.append("        close(fd);")
    cpp.append("        if (base == MAP_FAILED) {")
    cpp.append('            HLOGE("splashfb: fb mmap failed");')
    cpp.append("            return;")
    cpp.append("        }")
    cpp.append("        fbBase_ = base;")
    cpp.append("        fbSize_ = size;")
    cpp.append('        HLOGI("splashfb: mapped %zu bytes, line_length=%u, %ux%u", size, fix.line_length, var.xres, var.yres);')
    cpp.append("        FillRect(static_cast<uint32_t *>(fbBase_), fix.line_length / 4, 0x00202060);")
    cpp.append("    }")
    cpp.append("")
    cpp.append("    uint32_t rowBytes = 4u * SPLASH_W;")
    cpp.append("    uint32_t srcStride = static_cast<uint32_t>(buffer->stride) * 4u;")
    cpp.append("    if (srcStride < rowBytes) {")
    cpp.append("        srcStride = rowBytes;")
    cpp.append("    }")
    cpp.append("    uint32_t dstStride = static_cast<uint32_t>(fbSize_ / SPLASH_H);")
    cpp.append("    const uint8_t *src = static_cast<const uint8_t *>(buffer->virAddr);")
    cpp.append("    uint8_t *dst = static_cast<uint8_t *>(fbBase_);")
    cpp.append("    uint32_t rows = (static_cast<uint32_t>(buffer->height) < SPLASH_H) ?")
    cpp.append("        static_cast<uint32_t>(buffer->height) : SPLASH_H;")
    cpp.append("    for (uint32_t y = 0; y < rows; ++y) {")
    cpp.append("        memcpy(dst + static_cast<size_t>(y) * dstStride, src + static_cast<size_t>(y) * srcStride, rowBytes);")
    cpp.append("    }")
    cpp.append("    uint32_t n = ++g_blitFrames;")
    cpp.append("    if ((n % 120) == 1) {")
    cpp.append('        HLOGI("splashfb: frame %u %dx%d fmt=%d stride=%d", n, buffer->width, buffer->height, buffer->format, buffer->stride);')
    cpp.append("    }")
    cpp.append("}")
    cpp.append("")

    for ret, name, params, d in decls:
        if name in ("AddDeathRecipient", "RemoveDeathRecipient"):
            names = param_names(params)
            body = "    (void)%s;\n    return false;" % names[0] if names else "    return false;"
            cpp.append("%s SplashFbComposer::%s(%s)" % (ret, name, params))
            cpp.append("{")
            cpp.append(body)
            cpp.append("}")
            cpp.append("")
            continue
        names = param_names(params)
        cpp.append("%s SplashFbComposer::%s(%s)" % (ret, name, params))
        cpp.append("{")
        if name in CUSTOM:
            for ln in CUSTOM[name].strip().splitlines():
                cpp.append("    " + ln.strip())
        else:
            cpp.append("    // default stub: keep Rosen alive, do nothing")
            for nm in names:
                if nm:
                    cpp.append("    (void)%s;" % nm)
            cpp.append("    return DISPLAY_SUCCESS;")
        cpp.append("}")
        cpp.append("")

    cpp.append("} // namespace Rosen")
    cpp.append("} // namespace OHOS")
    cpp_path = os.path.join(OUT_DIR, "src/splash_fb_composer.cpp")
    open(cpp_path, "w", encoding="utf-8").write("\n".join(cpp) + "\n")
    print("methods:", len(decls))
    print("header:", hdr_path)
    print("cpp:", cpp_path)


if __name__ == "__main__":
    main()
