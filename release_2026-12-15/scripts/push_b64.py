#!/usr/bin/env python3
"""push_b64.py <local_file> <remote_b64> [chunk] [batch]
Push a local file to the device console as base64 text by appending lines.
Usage: python3 push_b64.py /root/x.so /data/x.b64 1400 12
"""
import base64, os, select, sys, time, tty

PORT = os.environ.get("PORT", "/dev/ttyACM0")
src, dst = sys.argv[1], sys.argv[2]
CH = int(sys.argv[3]) if len(sys.argv) > 3 else 1400
BATCH = int(sys.argv[4]) if len(sys.argv) > 4 else 12

fd = os.open(PORT, os.O_RDWR | os.O_NONBLOCK)
try: tty.setraw(fd)
except Exception: pass

def drain(sec=0.3):
    buf = bytearray(); end = time.time() + sec
    while time.time() < end:
        r,_,_ = select.select([fd],[],[],0.05)
        if not r: continue
        try: d = os.read(fd, 65536)
        except OSError: break
        if d: buf.extend(d)
    return bytes(buf)

def send(line):
    b = (line + "\r").encode(); i=0; t0=time.time()
    while i < len(b) and time.time()-t0 < 10:
        _,w,_ = select.select([],[fd],[],0.2)
        if not w: continue
        try: i += os.write(fd, b[i:])
        except OSError: time.sleep(0.05)

def wait_marker(mk, tout=30):
    buf = bytearray(); end = time.time()+tout
    while time.time() < end and mk.encode() not in buf:
        r,_,_ = select.select([fd],[],[],0.1)
        if not r: continue
        try: d = os.read(fd, 65536)
        except OSError: break
        if d: buf.extend(d)
    return mk.encode() in buf

data = base64.b64encode(open(src,'rb').read()).decode()
chunks = [data[i:i+CH] for i in range(0, len(data), CH)]
print("file=%s b64=%d chunks=%d" % (src, len(data), len(chunks)), flush=True)
drain(0.4)
send("rm -f " + dst); send("echo PUSH_START")
time.sleep(0.3); drain(0.3)
ok = True
for bi in range(0, len(chunks), BATCH):
    batch = chunks[bi:bi+BATCH]
    for c in batch:
        send("echo -n '%s' >> %s" % (c, dst))
        time.sleep(0.01)
    mk = "__PB%d__" % bi
    send("echo " + mk)
    if not wait_marker(mk, 40):
        print("BATCH %d TIMEOUT" % bi, flush=True); ok = False; break
    print("batch %d/%d ok" % (bi//BATCH+1, (len(chunks)+BATCH-1)//BATCH), flush=True)
send("wc -c " + dst); time.sleep(0.5); print(drain(0.5).decode(errors='replace')[-200:], flush=True)
print("PUSH_DONE ok=%s" % ok, flush=True)
