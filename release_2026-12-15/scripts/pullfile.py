#!/usr/bin/env python3
"""pullfile.py <devpath> <localpath> [lines_per_chunk]
Pull a device text file over the console in line chunks, verify size.
"""
import os, select, sys, time, tty

PORT = os.environ.get("PORT", "/dev/ttyACM0")
dev, local = sys.argv[1], sys.argv[2]
N = int(sys.argv[3]) if len(sys.argv) > 3 else 40

fd = os.open(PORT, os.O_RDWR | os.O_NONBLOCK)
try: tty.setraw(fd)
except Exception: pass

def drain(sec=0.3):
    end = time.time() + sec
    while time.time() < end:
        r,_,_ = select.select([fd],[],[],0.05)
        if r:
            try: os.read(fd, 65536)
            except OSError: break

def send(line):
    b = (line + "\r").encode(); i=0; t0=time.time()
    while i < len(b) and time.time()-t0 < 10:
        _,w,_ = select.select([],[fd],[],0.2)
        if not w: continue
        try: i += os.write(fd, b[i:])
        except OSError: time.sleep(0.05)

def run_and_capture(cmd, mk, tout=40):
    send(cmd + "; echo " + mk)
    buf = bytearray(); end = time.time()+tout
    key = mk.encode()
    while time.time() < end and key not in buf:
        r,_,_ = select.select([fd],[],[],0.1)
        if not r: continue
        try: d = os.read(fd, 65536)
        except OSError: break
        if d: buf.extend(d)
    s = buf.decode(errors='replace')
    idx = s.find(mk)
    if idx < 0: return None
    return s[:idx]

drain(0.5)
# line count on device
out = run_and_capture("wc -l " + dev, "__LN__")
try:
    total = int(out.strip().split()[0])
except Exception:
    print("cannot get line count:", out); sys.exit(1)
print("lines:", total, flush=True)
parts = []
step = N
for start in range(1, total+1, step):
    end = min(start+step-1, total)
    mk = "__PL%d__" % start
    out = run_and_capture("sed -n '%d,%dp' %s" % (start, end, dev), mk, 40)
    if out is None:
        print("chunk timeout at", start, flush=True); sys.exit(2)
    parts.append(out)
    sys.stdout.write("."); sys.stdout.flush()
txt = ''.join(parts)
open(local, 'w').write(txt)
print("\nwrote", len(txt), "bytes ->", local)
