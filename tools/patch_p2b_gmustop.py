#!/usr/bin/env python3
"""Phase 2-b experiment: GMU/RGMH suspend in the close path without genpd puts.

Adds two module params:
  vkp_slumber_close - close() goes to KGSL_STATE_SLUMBER (vendor path) instead of INIT/NAP
  vkp_gmu_stop      - pwrctrl_disable() calls gmu_core_stop() (RGMH GMU_SUSPEND +
                      clocks off) even when the genpd domains are attached; the
                      genpds themselves are left held (no CPU-side GDSC power down)
"""
import io
import sys

K = "/root/ohos50/OpenHarmony-v5.0.3-Release/OpenHarmony/kernel/linux/linux-6.6/drivers/gpu/kgsl_port/"
KGSL_C = K + "kgsl.c"
PWRCTRL_C = K + "kgsl_pwrctrl.c"


def load(p):
    with io.open(p, encoding="utf-8") as f:
        return f.read()


def save(p, s):
    with io.open(p, "w", encoding="utf-8", newline="\n") as f:
        f.write(s)


def sub(text, old, new, what, n=1):
    c = text.count(old)
    if c != n:
        print("FAIL %s: count=%d want=%d" % (what, c, n))
        sys.exit(1)
    print("ok %s" % what)
    return text.replace(old, new)


# ---------------------------------------------------------------- kgsl.c
s = load(KGSL_C)

s = sub(
    s,
    'bool vkp_nap_close = true;\n'
    'module_param_named(vkp_nap_close, vkp_nap_close, bool, 0644);\n'
    'MODULE_PARM_DESC(vkp_nap_close, "close(): go to NAP (clocks off) instead of INIT, keep GPU inited (default 1)");\n',
    'bool vkp_nap_close = true;\n'
    'module_param_named(vkp_nap_close, vkp_nap_close, bool, 0644);\n'
    'MODULE_PARM_DESC(vkp_nap_close, "close(): go to NAP (clocks off) instead of INIT, keep GPU inited (default 1)");\n'
    '\n'
    '/*\n'
    ' * VK_PORT Phase 2-b experiment: run the vendor slumber path on close\n'
    ' * (suspend_context + ftbl->stop + GMU suspend) so the GMU/RGMH can really\n'
    ' * power collapse.  Requires vkp_gmu_stop=1 and vkp_nap_close=0; the genpds\n'
    ' * are intentionally left powered (their CPU-side control conflicts with the\n'
    ' * RGMH power sequencing, see the vkp_full_stop experiment).\n'
    ' */\n'
    'bool vkp_slumber_close;\n'
    'module_param_named(vkp_slumber_close, vkp_slumber_close, bool, 0644);\n'
    'MODULE_PARM_DESC(vkp_slumber_close, "close(): change_state(SLUMBER), vendor rest path (default 0)");\n',
    "kgsl.c param",
)

s = sub(
    s,
    '\t\t} else {\n'
    '\t\t\tresult = kgsl_pwrctrl_change_state(device,\n'
    '\t\t\t\t\t\tKGSL_STATE_INIT);\n'
    '\t\t\tvkp_info("VKC close_device: change_state(INIT)=%d\\n",\n'
    '\t\t\t\t\t\tresult);\n'
    '\t\t}\n',
    '\t\t} else if (vkp_slumber_close) {\n'
    '\t\t\tresult = kgsl_pwrctrl_change_state(device,\n'
    '\t\t\t\t\t\tKGSL_STATE_SLUMBER);\n'
    '\t\t\tvkp_info("VKS close_device: change_state(SLUMBER)=%d state_after=%d\\n",\n'
    '\t\t\t\t\t\tresult, device->state);\n'
    '\t\t} else {\n'
    '\t\t\tresult = kgsl_pwrctrl_change_state(device,\n'
    '\t\t\t\t\t\tKGSL_STATE_INIT);\n'
    '\t\t\tvkp_info("VKC close_device: change_state(INIT)=%d\\n",\n'
    '\t\t\t\t\t\tresult);\n'
    '\t\t}\n',
    "kgsl.c close branch",
)

save(KGSL_C, s)

# ------------------------------------------------------- kgsl_pwrctrl.c
p = load(PWRCTRL_C)

p = sub(
    p,
    'bool vkp_full_stop;\nstatic bool vkp_cx_ref;\nstatic bool vkp_gx_ref;\n',
    'bool vkp_full_stop;\nstatic bool vkp_cx_ref;\nstatic bool vkp_gx_ref;\n'
    '\n'
    '/*\n'
    ' * VK_PORT Phase 2-b experiment: even with the genpd domains attached, let\n'
    ' * the GMU be suspended through the vendor RGMH path (gmu_core_stop ->\n'
    ' * rgmu_stop: GMU_SUSPEND via RPMH, GMU clocks off).  The genpds are NOT\n'
    ' * released: letting the CPU power down the GX/CX GDSC here desyncs the\n'
    ' * RGMH handshake (measured ~45% OOB timeouts in the vkp_full_stop run).\n'
    ' */\n'
    'bool vkp_gmu_stop;\n'
    'module_param_named(vkp_gmu_stop, vkp_gmu_stop, bool, 0644);\n'
    'MODULE_PARM_DESC(vkp_gmu_stop, "Phase 2-b: suspend GMU via RGMH on close, keep genpds (default 0)");\n',
    "pwrctrl.c param",
)

p = sub(
    p,
    '\t\tif (device->pwrctrl.cx_pd) {\n'
    '\t\t\tif (!vkp_full_stop) {\n'
    '\t\t\t\tvkp_info("VKL pwrctrl_disable: light close (GMU kept on)\\n");\n'
    '\t\t\t\treturn;\n'
    '\t\t\t}\n',
    '\t\tif (device->pwrctrl.cx_pd) {\n'
    '\t\t\tif (vkp_gmu_stop && !vkp_full_stop) {\n'
    '\t\t\t\tvkp_info("VKG pwrctrl_disable: axi off + gmu_core_stop (RGMH suspend, genpds kept)\\n");\n'
    '\t\t\t\tkgsl_pwrctrl_axi(device, KGSL_PWRFLAGS_OFF);\n'
    '\t\t\t\tgmu_core_stop(device);\n'
    '\t\t\t\tvkp_info("VKG pwrctrl_disable: done (gmu suspended)\\n");\n'
    '\t\t\t\treturn;\n'
    '\t\t\t}\n'
    '\t\t\tif (!vkp_full_stop) {\n'
    '\t\t\t\tvkp_info("VKL pwrctrl_disable: light close (GMU kept on)\\n");\n'
    '\t\t\t\treturn;\n'
    '\t\t\t}\n',
    "pwrctrl.c disable branch",
)

save(PWRCTRL_C, p)
print("patched ok")
