#!/usr/bin/env python3
"""Patch the three kgsl docs to record the userspace selftest deliverable."""
import io
import sys

DOC = "/mnt/d/trae/hm/doc"
PROMPT = DOC + "/NEXT_SESSION_PROMPT.md"
PLAN = DOC + "/GPU_V2/KGSL_PORT_PLAN.md"
LOG = DOC + "/GPU_V2/LOG.md"


def load(p):
    with io.open(p, encoding="utf-8") as f:
        return f.read()


def save(p, s):
    with io.open(p, "w", encoding="utf-8", newline="\n") as f:
        f.write(s)


def sub_once(text, old, new, what):
    if text.count(old) != 1:
        print("FAIL %s: count=%d" % (what, text.count(old)))
        sys.exit(1)
    print("ok %s" % what)
    return text.replace(old, new)


# ---------------- NEXT_SESSION_PROMPT.md ----------------
p = load(PROMPT)

p = sub_once(p, "## 2. 当前状态（2026-12-06 17:50）",
             "## 2. 当前状态（2026-12-06 17:55）", "prompt title")

BULLET = (
    "- **OHOS 用户态 kgsl 自测工具交付（2026-12-06 17:55）**：新增 `doc/GPU_V2/tools/kgsl_selftest.c`（单文件、无依赖）、\n"
    "  `doc/GPU_V2/tools/run_kgsl_selftest.sh` 与说明 `doc/GPU_V2/OHOS_USERSPACE_SELFTEST.md`。功能：用户态直接走\n"
    "  `/dev/kgsl-3d0`（GPUMEM_ALLOC / SYNC_CACHE / DRAWCTXT / GPU_COMMAND / READTIMESTAMP）提交小 CP IB 并校验 CP 写入值，\n"
    "  支持 `-q` / `-n N` / `-c N` / `-j` 模式。构建 `aarch64-linux-gnu-gcc -static -O2`（650776 B）。实机（boot_gpu329 #589，\n"
    "  默认参数模块）：quick PASS、`-n 50` PASS、`-c 10` PASS、`gpu_model=Adreno612v1`。定位=内核移植验收/回归，\n"
    "  **不提供 GLES/Vulkan 图形能力**；设备节点当前 0600 root:root，非 root 需 `chmod 0666`（SELinux Permissive）或写 ueventd 规则。\n\n"
)
anchor = "\n## 3. "
idx = p.find(anchor)
if idx < 0:
    print("FAIL prompt §3 anchor")
    sys.exit(1)
p = p[:idx + 1] + BULLET + p[idx + 1:]
print("ok prompt §2 bullet")

p = sub_once(
    p,
    '   相关事实见 §2「OHOS 用户态现状核实」。',
    '   相关事实见 §2「OHOS 用户态现状核实」。\n'
    '   **进展（17:55）**：已交付独立于图形栈的用户态验收工具 `kgsl_selftest`（见 `doc/GPU_V2/OHOS_USERSPACE_SELFTEST.md`，\n'
    '   实机 PASS），`/dev/kgsl-3d0` 提交链路可由用户态独立验证；图形栈真正用上 GPU 仍需闭源驱动 + 节点权限/SELinux 配置。',
    "prompt §7 item6")

save(PROMPT, p)

# ---------------- LOG.md ----------------
lg = load(LOG)
entry = (
    "\n## 第 70 轮（17:55）：OHOS 用户态 kgsl 自测工具交付\n\n"
    "**目标**：给移植后的 kgsl 一个不依赖 Adreno 闭源用户态驱动的用户态验收工具。\n\n"
    "**产物**\n"
    "- `doc/GPU_V2/tools/kgsl_selftest.c`：单文件 C 程序，模式 `-q`（1 次提交）/`-n N`（单会话 N 次）/\n"
    "  `-c N`（N 次 open/close）/`-j`（JSON 末行）；CP IB 变体轮转 A(4d)/C(6d)/E(7d)，提交前 `GPUMEM_SYNC_CACHE` CLEAN、\n"
    "  事后 INV 读回校验。\n"
    "- `doc/GPU_V2/tools/run_kgsl_selftest.sh`：设备侧一键 runner（quick + stress 50 + cycles N + model）。\n"
    "- `doc/GPU_V2/OHOS_USERSPACE_SELFTEST.md`：使用说明（前置条件/构建部署/输出/权限/限制）。\n"
    "- 构建：`aarch64-linux-gnu-gcc -static -O2` → 650776 B；设备侧 `/data/kgsl_selftest` + `/data/run_kgsl_selftest.sh`。\n\n"
    "**实测**（boot_gpu329 #589，默认参数模块 `760b5813…`）\n"
    "- quick：`iter 0 variant A ok val=0x5a5a0001` PASS；\n"
    "- stress 50：`{\"result\":\"pass\",\"ok\":50,\"bad\":0}`；\n"
    "- cycles 10：`{\"result\":\"pass\",\"ok\":10,\"bad\":0}`；`gpu_model=Adreno612v1`；`SELFTEST: PASS`。\n\n"
    "**结论**：内核提交链路可由用户态独立验证；OHOS 图形栈接入仍缺 Adreno 闭源 GLES/Vulkan（独立工程）。\n"
    "**设备状态**：boot_gpu329 headless + 默认模块，运行正常。\n"
)
lg = lg.rstrip("\n") + "\n" + entry
save(LOG, lg)
print("ok log 第70轮")

# ---------------- KGSL_PORT_PLAN.md ----------------
pl = load(PLAN)
sec20 = (
    "\n## 20. OHOS 用户态验收工具（kgsl_selftest，2026-12-06 17:55）\n\n"
    "- 位置：`doc/GPU_V2/tools/kgsl_selftest.c`、`doc/GPU_V2/tools/run_kgsl_selftest.sh`、\n"
    "  `doc/GPU_V2/OHOS_USERSPACE_SELFTEST.md`；设备侧 `/data/kgsl_selftest`。\n"
    "- 范围：走 `/dev/kgsl-3d0` ioctl 验证 分配→IB 提交→CP 执行→内存可见；不做 GLES/Vulkan。\n"
    "- 关键编码：`CP_MEM_WRITE`=`0x703d8003`（4 dwords）；`NOP`=`0x70100001`；`CP_WAIT_MEM_WRITES(cnt=0)`=`0x70928000`；\n"
    "  IB size 必须等于实际 dword 数（否则 CP 执行垃圾）；提交前 CLEAN、读回前 INV。\n"
    "- 结果：quick / `-n 50` / `-c 10` 均 PASS（boot_gpu329 #589，默认参数模块）。\n"
    "- 权限：节点 0600 root:root；非 root 测试需 `chmod 0666`（本机 SELinux Permissive）或写 ueventd 规则 + SELinux label。\n"
    "- 已知限制：`vkp_full_stop=1` 模式冷启动 OOB 失败率 ~45%（§19），不可作为稳定性判据。\n"
)
pl = pl.rstrip("\n") + "\n" + sec20
save(PLAN, pl)
print("ok plan §20")

for name, path in (("prompt", PROMPT), ("plan", PLAN), ("log", LOG)):
    print("%s size=%d" % (name, len(load(path).encode("utf-8"))))
