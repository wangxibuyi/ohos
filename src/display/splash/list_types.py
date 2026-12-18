#!/usr/bin/env python3
import os
import re
import sys

sys.path.insert(0, "/mnt/d/trae/hm/disp2/a")
import gen_splash2 as G

ID = re.compile(r"\b([A-Z][A-Za-z0-9_]*)\b")
SKIP = {"OHOS", "HDI", "Display", "Composer", "V1_0", "V1_1", "V1_2", "IRemoteObject"}

names = []
seen = set()
for h in G.HEADERS:
    for d in G.parse_methods(h):
        for m in ID.finditer(d):
            n = m.group(1)
            if n in SKIP or n in seen:
                continue
            seen.add(n)
            names.append(n)

R = "/root/ohos50/OpenHarmony-v5.0.3-Release/OpenHarmony"
GEN = os.path.join(R, "out/arm64/gen/drivers/interface/display/composer")
COMMON = os.path.join(R, "drivers/interface/display/composer/common/include/display_common.h")
SRC = [
    (os.path.join(GEN, "v1_0/display_composer_type.h"), "V1_0"),
    (os.path.join(GEN, "v1_1/display_composer_type.h"), "V1_1"),
    (os.path.join(GEN, "v1_2/display_composer_type.h"), "V1_2"),
    (COMMON, "HDI::Display"),
]
texts = []
for p, ns in SRC:
    try:
        texts.append((p, ns, open(p, encoding="utf-8", errors="ignore").read()))
    except OSError:
        texts.append((p, ns, ""))

for n in names:
    where = [ns for p, ns, t in texts if re.search(r"\b(struct|enum|typedef)[^;\n]*\b" + n + r"\b", t)]
    print(f"{n:28s} {','.join(where) if where else 'UNKNOWN'}")
