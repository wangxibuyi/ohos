#!/usr/bin/env python3
"""Generate SplashFbComposer stubs from the display composer HDI interface headers."""
import re
import sys

ROOT = "/root/ohos50/OpenHarmony-v5.0.3-Release/OpenHarmony/drivers/interface/display/composer"
HEADERS = [
    f"{ROOT}/v1_0/include/idisplay_composer_interface.h",
    f"{ROOT}/v1_1/include/idisplay_composer_interface.h",
    f"{ROOT}/v1_2/include/idisplay_composer_interface.h",
]

# methods implemented by hand in splash_fb_composer.cpp
MANUAL = {
    "RegHotPlugCallback", "RegDisplayVBlankCallback", "SetDisplayVsyncEnabled",
    "GetDisplayCapability", "GetDisplaySupportedModes", "GetDisplayMode", "SetDisplayMode",
    "GetDisplayPowerStatus", "SetDisplayPowerStatus", "GetDisplayBacklight", "SetDisplayBacklight",
    "SetClientBufferCacheCount", "CreateLayer", "DestroyLayer",
    "PrepareDisplayLayers", "GetDisplayCompChange", "SetDisplayClientBuffer",
    "Commit", "CommitAndGetReleaseFence", "ClearClientBuffer", "ClearLayerBuffer",
    "SetLayerCompositionType", "SetLayerRegion", "SetLayerZorder", "SetLayerAlpha",
    "SetLayerCrop", "SetLayerPreMulti", "SetLayerVisible", "SetLayerBlendType",
    "SetLayerTransformMode", "GetDisplayReleaseFence",
}

def extract(path):
    text = open(path, encoding="utf-8").read()
    # remove comments
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    text = re.sub(r"//[^\n]*", "", text)
    out = []
    for m in re.finditer(r"virtual\s+int32_t\s+(\w+)\s*\(", text):
        name = m.group(1)
        i = m.end() - 1  # at '('
        depth = 0
        j = i
        while j < len(text):
            if text[j] == "(":
                depth += 1
            elif text[j] == ")":
                depth -= 1
                if depth == 0:
                    break
            j += 1
        params = text[i + 1:j]
        # strip default arguments like ", bool x = true"
        params = re.sub(r"\s*=\s*[^,()]+(?=(,|$))", "", params)
        params = re.sub(r"\s+", " ", params).strip()
        out.append((name, params))
    return out

decls = []
for h in HEADERS:
    decls += extract(h)

seen = set()
lines = []
for name, params in decls:
    if name in seen:
        continue
    seen.add(name)
    sig = f"    int32_t {name}({params}) override"
    if name in MANUAL:
        lines.append(sig + ";")
    else:
        lines.append(sig + " { return DISPLAY_SUCCESS; }")

header = """/*
 * splash_fb_composer: minimal IDisplayComposerInterface implementation that presents
 * the client-composed framebuffer into /dev/fb0 (the ABL splash framebuffer on violet).
 */
#ifndef SPLASH_FB_COMPOSER_H
#define SPLASH_FB_COMPOSER_H

#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <vector>

#include "v1_2/include/idisplay_composer_interface.h"

namespace OHOS {
namespace Rosen {

class SplashFbComposer : public OHOS::HDI::Display::Composer::V1_2::IDisplayComposerInterface {
public:
    SplashFbComposer() = default;
    ~SplashFbComposer() override = default;

""" + "\n".join(lines) + """

private:
    void Present(const OHOS::HDI::Display::Composer::V1_0::BufferHandle *buffer);
    void StartVBlank();
    void StartHotPlug();

    std::mutex lock_;
    void *fbBase_ = nullptr;
    size_t fbSize_ = 0;
    OHOS::HDI::Display::Composer::V1_0::HotPlugCallback hotPlugCb_ = nullptr;
    void *hotPlugData_ = nullptr;
    OHOS::HDI::Display::Composer::V1_0::VBlankCallback vblankCb_ = nullptr;
    void *vblankData_ = nullptr;
    bool vblankEnabled_ = false;
    bool vblankStarted_ = false;
    bool hotplugStarted_ = false;
    std::vector<uint32_t> layerIds_;
    std::vector<OHOS::HDI::Display::Composer::V1_0::CompositionType> layerTypes_;
    OHOS::HDI::Display::Composer::V1_0::BufferHandle *clientBuffer_ = nullptr;
    uint32_t frames_ = 0;
};

} // namespace Rosen
} // namespace OHOS
#endif // SPLASH_FB_COMPOSER_H
"""

out = "/root/ohos50/OpenHarmony-v5.0.3-Release/OpenHarmony/foundation/graphic/graphic_2d/rosen/modules/composer/hdi_backend/include/splash_fb_composer.h"
open(out, "w", encoding="utf-8").write(header)
print(f"wrote {out}: {len(seen)} methods ({len(MANUAL)} manual)")
