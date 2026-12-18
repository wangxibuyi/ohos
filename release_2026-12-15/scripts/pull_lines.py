#!/usr/bin/env python3
"""pull_lines.py <dev_b64_file> <total_lines> <out_txt> [chunk]
Robust console pull: verify line count per chunk, split/retry on loss, per-line retry for tiny ranges.
Appends progress to <out_txt> as 'index<TAB>line' after each successful chunk."""
import os, select, sys, time, tty
PORT = os.environ.get("PORT", "/dev/ttyACM0")
dev, total, out = sys.argv[1], int(sys.argv[2]), sys.argv[3]
CH = int(sys.argv[4]) if len(sys.argv) > 4 else 2000
B64 = set(b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=")
fd = os.open(PORT, os.O_RDWR | os.O_NONBLOCK)
try: tty.setraw(fd)
except Exception: pass
def send(line):
    b = (line + "\r").encode(); i = 0; t0 = time.time()
    while i < len(b) and time.time() - t0 < 10:
        _, w, _ = select.select([], [fd], [], 0.2)
        if not w: continue
        try: i += os.write(fd, b[i:])
        except OSError: time.sleep(0.05)
def run(cmd, mk, tout=120):
    send(cmd + "; echo " + mk)
    buf = bytearray(); end = time.time() + tout; key = mk.encode()
    while time.time() < end and key not in buf:
        r, _, _ = select.select([fd], [], [], 0.1)
        if not r: continue
        try: d = os.read(fd, 65536)
        except OSError: break
        if d: buf.extend(d)
    s = buf.decode(errors='replace'); idx = s.find(mk)
    return None if idx < 0 else s[:idx]
def good_lines(out):
    res = []
    for l in out.splitlines():
        b = l.strip().encode()
        if b and all(c in B64 for c in b):
            res.append(b)
    return res
def fetch(a, b):
    out = run("sed -n '%d,%dp' %s" % (a, b, dev), "__L%d_%d__" % (a, b), 150)
    good = [] if out is None else good_lines(out)
    want = b - a + 1
    if out is not None and len(good) == want:
        return dict(zip(range(a, b + 1), good))
    if want <= 6:
        res = {}
        for i in range(a, b + 1):
            for attempt in range(8):
                o = run("sed -n '%d,%dp' %s" % (i, i, dev), "__B%d_%d__" % (i, attempt), 40)
                g = [] if o is None else good_lines(o)
                if len(g) == 1:
                    res[i] = g[0]; break
        return res
    m = (a + b) // 2
    res = fetch(a, m); res.update(fetch(m + 1, b)); return res
time.sleep(0.3)
done = set()
with open(out, "w") as f:
    pass
start = 1
while start <= total:
    end = min(start + CH - 1, total)
    res = fetch(start, end)
    with open(out, "a") as f:
        for i in range(start, end + 1):
            if i in res and len(res[i]) > 0:
                f.write("%d\t%s\n" % (i, res[i].decode()))
    got = sum(1 for i in range(start, end + 1) if i in res and res[i])
    if got < end - start + 1:
        # fallback: per-line retry for the missing ones (usually none here)
        missing = [i for i in range(start, end + 1) if i not in res or not res[i]]
        print("WARN missing", len(missing), "in", start, end, flush=True)
    print("chunk %d-%d ok=%d" % (start, end, got), flush=True)
    start = end + 1
print("DONE")
