#!/usr/bin/env python3
"""devq.py - run a command on the violet console and wait for a unique marker.

Usage: python3 devq.py 'cmd' ['cmd2' ...]
Env: PORT (default /dev/ttyACM0), TOUT (seconds per command, default 25)
Each command is sent on its own line; the tool appends '; echo __MK<n>__' and
waits until that marker appears in the device output (solves the delayed/buffered
console). Prints the captured output with the marker removed.
"""
import os, select, sys, time, tty

PORT = os.environ.get("PORT", "/dev/ttyACM0")
TOUT = float(os.environ.get("TOUT", "25"))
fd = os.open(PORT, os.O_RDWR | os.O_NONBLOCK)
try:
    tty.setraw(fd)
except Exception:
    pass


def drain(sec=0.4):
    buf = bytearray()
    end = time.time() + sec
    while time.time() < end:
        r, _, _ = select.select([fd], [], [], 0.05)
        if not r:
            continue
        try:
            d = os.read(fd, 65536)
        except OSError:
            break
        if d:
            buf.extend(d)
    return bytes(buf)


def send(line):
    b = (line + "\r").encode()
    i = 0
    t0 = time.time()
    while i < len(b) and time.time() - t0 < 8:
        _, w, _ = select.select([], [fd], [], 0.2)
        if not w:
            continue
        try:
            i += os.write(fd, b[i:])
        except OSError:
            time.sleep(0.05)


drain(0.5)
rc = 1
for n, cmd in enumerate(sys.argv[1:], 1):
    mk = "__MK%d__" % n
    send(cmd + "; echo " + mk)
    buf = bytearray()
    end = time.time() + TOUT
    while time.time() < end and mk.encode() not in buf:
        r, _, _ = select.select([fd], [], [], 0.1)
        if not r:
            continue
        try:
            d = os.read(fd, 65536)
        except OSError:
            break
        if d:
            buf.extend(d)
    txt = bytes(buf).decode("utf-8", "replace")
    txt = txt.replace("\r", "")
    if mk in txt:
        ok = True
        before = txt.split(mk)[0]
    else:
        ok = False
        before = txt
    lines = []
    for ln in before.split("\n"):
        s = ln.strip()
        if not s:
            continue
        if cmd.strip() in s:  # drop the echoed command line
            continue
        lines.append(ln.rstrip())
    print("### %s" % cmd)
    print("\n".join(lines[-60:]))
    print("### rc=%s" % ("0" if ok else "TIMEOUT"))
    rc = 0 if ok else 1
os.close(fd)
sys.exit(rc)
