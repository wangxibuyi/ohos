#!/usr/bin/env python3
# Extract the VGA 8x16 font from the kernel source into a C header for user space.
import re
import sys

SRC = "/root/ohos50/OpenHarmony-v5.0.3-Release/OpenHarmony/kernel/linux/linux-6.6/lib/fonts/font_8x16.c"
OUT = "/mnt/d/trae/hm/disp2/desk/font8x16.h"

s = open(SRC, "r", encoding="utf-8", errors="replace").read()
start = s.index("{", s.index("fontdata_8x16"))
end = s.index("};", start)
body = s[start + 1:end]
body = re.sub(r"/\*.*?\*/", "", body, flags=re.S)
body = re.sub(r"//[^\n]*", "", body)
vals = [int(v, 16) for v in re.findall(r"0x([0-9a-fA-F]{2})", body)]
if len(vals) < 4096:
    print("only", len(vals), "bytes found")
    sys.exit(1)
vals = vals[:4096]

lines = ["/* VGA 8x16 font, extracted from kernel lib/fonts/font_8x16.c */",
         "#ifndef FONT8X16_H", "#define FONT8X16_H",
         "static const unsigned char font8x16[4096] = {"]
for i in range(0, 4096, 16):
    lines.append("    " + ", ".join("0x%02x" % v for v in vals[i:i + 16]) + ",")
lines += ["};", "#endif"]
open(OUT, "w").write("\n".join(lines) + "\n")
print("wrote", OUT, len(vals), "bytes")
