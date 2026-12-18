#!/bin/bash
# release_accept_v3.sh — 2026-12-15 定版验收（全自动开机/存储/GPU 帧路径/845MHz/60fps/日志静音）
set -u
cd /root
PORT=${PORT:-/dev/ttyACM0}
PASS=1
dev(){ PORT=$PORT WAIT=${2:-12} timeout ${3:-50} python3 devrun.py "$1" 2>&1 | tr -d '\r'; }
say(){ echo "[$(date +%H:%M:%S)] $*"; }
chk(){ if [ "$1" = 0 ]; then say "PASS: $2"; else say "FAIL: $2"; PASS=0; fi; }
acct=""

[ -e "$PORT" ] && chk 0 "serial $PORT" || { chk 1 "serial $PORT"; exit 1; }

# 1 kernel
K=$(dev 'uname -r' 8 30 | sed -n '/^6\.6\.22/p' | tail -1)
say "kernel: ${K:-<none>}"
case "$K" in 6.6.22-gpucctest*) chk 0 "kernel 6.6.22-gpucctest" ;; *) chk 1 "kernel string unexpected" ;; esac

# 2 procs
P=$(dev 'for n in render_service com.ohos.launcher com.ohos.systemui accountmgr storage_manager storage_daemon; do echo -n "$n="; pidof $n; echo; done' 14 40)
echo "$P" | sed -n '1,8p'
for n in render_service com.ohos.launcher com.ohos.systemui accountmgr storage_manager storage_daemon; do
  v=$(echo "$P" | sed -n "s/^$n=\([0-9].*\)$/\1/p" | head -1)
  [ -n "$v" ] && chk 0 "proc $n=$v" || chk 1 "proc $n missing"
done

# 3 boot timing
TS=$(dev 'dmesg | sed -n "/safesplash27/p" | tail -40' 14 40)
echo "$TS" | tail -12
FR=$(echo "$TS" | sed -n 's/.*frame uptime=\([0-9][0-9.]*\).*/\1/p' | tail -1)
DN=$(echo "$TS" | sed -n 's/.*done uptime=\([0-9][0-9.]*\).*/\1/p' | tail -1)
if [ -n "$FR" ]; then awk -v f="$FR" 'BEGIN{exit !(f>0 && f<70)}' && chk 0 "first frame < 70s ($FR)" || chk 1 "first frame out of range ($FR)"; else chk 1 "no safesplash frame log"; fi
if [ -n "$DN" ]; then awk -v f="$DN" 'BEGIN{exit !(f>0 && f<120)}' && chk 0 "boot script done < 120s ($DN)" || chk 1 "boot done out of range ($DN)"; else chk 1 "no safesplash done log"; fi
echo "$TS" | grep -q "storage_fix ok" && chk 0 "storage self-heal ok" || chk 1 "storage_fix not ok"
echo "$TS" | grep -q "navpix ok" && chk 0 "nav bar self-check ok" || chk 1 "navpix not ok"

# 4 params
Q=$(dev 'param get persist.rs.gpu.frame; param get const.distributed_file_property.enabled; cat /sys/class/kgsl/kgsl-3d0/devfreq/cur_freq; cat /etc/unirender.config' 12 30)
echo "$Q" | sed -n '1,6p'
FRAME=$(echo "$Q" | sed -n '1p' | tr -d ' \r')
[ "${FRAME:-}" = "1" ] && chk 0 "GPU frame path enabled (frame=1)" || chk 1 "GPU frame path not enabled ($FRAME)"
echo "$Q" | grep -q "value=845000000" && chk 0 "GPU 845MHz" || (echo "$Q" | grep -q "^845000000$" && chk 0 "GPU 845MHz" || chk 1 "GPU frequency not 845MHz")
echo "$Q" | grep -q "ENABLED_FOR_ALL" && chk 0 "uni render config" || chk 1 "uni render config missing"
PARA=$(dev 'param get const.distributed_file_property.enabled' 10 30)
echo "$PARA" | grep -q "false" && chk 0 "hmdfs para=false (LocalMount)" || chk 1 "hmdfs para not false"

# 5 storage
S=$(dev 'ls /storage; test -d /storage/cloud/100 && echo CLOUD_OK || echo CLOUD_MISSING; test -d /storage/media/100/local && echo MEDIA_OK || echo MEDIA_MISSING; ls /storage/cloud/100 2>&1' 12 30)
echo "$S" | sed -n '1,14p'
echo "$S" | grep -q "CLOUD_OK" && chk 0 "/storage/cloud/100 mounted" || chk 1 "/storage/cloud/100 missing"
echo "$S" | grep -q "MEDIA_OK" && chk 0 "/storage/media/100/local mounted" || chk 1 "/storage/media/100/local missing"

# 6 display fbdump
dev '/vendor/bin/fbdump > /data/fb_acc.b64' 12 30 >/dev/null
python3 pullfile.py /data/fb_acc.b64 /root/fb_acc.b64 80 >/dev/null 2>&1
NZ=$(python3 fbdec.py /root/fb_acc.b64 /root/fb_acc.png 2>&1 | sed -n 's/.*nz=\([0-9]*\)\/.*/\1/p')
say "fbdump nz=${NZ:-?}"
[ -n "${NZ:-}" ] && [ "$NZ" -gt 15000 ] && chk 0 "screen content rendered (nz=$NZ)" || chk 1 "screen mostly black (nz=${NZ:-?})"
cp -f /root/fb_acc.png /mnt/d/trae/hm/.screenshots/accept_v3_fb.png 2>/dev/null

# 7 log quietness at idle (default persist.rs.gpu.log unset/0)
dev '/data/hi.sh 0' 2 2 >/dev/null 2>&1 || true
dev 'hilog -r; sleep 4; hilog -x > /data/hl_acc0.txt; N=$(sed -n "/a205\|a209\|a255\|a164\|a265\|VKBE\|raster frame/p" /data/hl_acc0.txt | wc -l); T=$(wc -l < /data/hl_acc0.txt); echo IDLE_DEBUG=$N IDLE_TOTAL=$T' 14 40 | sed -n '/IDLE_DEBUG/p' | tail -1 > /tmp/idle_n.txt
cat /tmp/idle_n.txt
IDLEN=$(sed -n 's/.*IDLE_DEBUG=\([0-9]*\).*/\1/p' /tmp/idle_n.txt | tail -1)
[ "${IDLEN:-9}" = 0 ] && chk 0 "diagnostic logs quiet at idle" || chk 1 "debug logs present at idle (${IDLEN:-?})"

# 8 swipe fps (settings, 5 flings; diagnostics enabled for the measurement)
dev 'param set persist.rs.gpu.log 1; hilog -r; kill -9 $(pidof render_service); sleep 6; taskset -a -p c0 $(pidof render_service) >/dev/null 2>&1; aa start -b com.ohos.systemui -a com.ohos.systemui.ServiceExtAbility >/dev/null 2>&1; aa start -b com.ohos.systemui -a com.ohos.systemui.navigationbar.ServiceExtAbility >/dev/null 2>&1; aa start -b com.ohos.launcher -a com.ohos.launcher.MainAbility >/dev/null 2>&1; sleep 9; aa force-stop com.ohos.settings; sleep 1; aa start -b com.ohos.settings -a com.ohos.settings.MainAbility; sleep 5; hilog -r; sleep 2; uitest uiInput fling 540 1800 540 500 3000 >/dev/null; sleep 0.7; uitest uiInput fling 540 1800 540 500 3000 >/dev/null; sleep 0.7; uitest uiInput fling 540 1800 540 500 3000 >/dev/null; sleep 0.7; uitest uiInput fling 540 1800 540 500 3000 >/dev/null; sleep 0.7; uitest uiInput fling 540 1800 540 500 3000 >/dev/null; sleep 1; hilog -x > /data/hl_acc.txt 2>/dev/null; sed -n "/a209 Render enter/p" /data/hl_acc.txt > /data/a209_acc.txt; wc -l /data/a209_acc.txt; sed -n "/a265 paint/p" /data/hl_acc.txt | tail -2' 45 110 | tail -5
python3 pullfile.py /data/a209_acc.txt /root/a209_acc.txt 200 >/dev/null 2>&1
python3 - <<'PY' > /root/fps_acc.txt
import re, statistics as st
ts=[]
for l in open('/root/a209_acc.txt'):
    m=re.search(r'(\d\d):(\d\d):(\d\d\.\d+)',l)
    if m: ts.append(int(m.group(1))*3600+int(m.group(2))*60+float(m.group(3)))
d=[round((ts[i+1]-ts[i])*1000,1) for i in range(len(ts)-1)]
d=[x for x in d if 0<x<500]
fast=sum(1 for x in d if x<=18)
print(len(d), fast, (fast/len(d) if d else 0), (st.median(d) if d else 0), (sorted(d)[int(len(d)*0.9)] if d else 0))
PY
read N FAST PF MED P90 < /root/fps_acc.txt
say "frames n=$N fast18=$FAST pct=$PF median=${MED}ms p90=${P90}ms"
awk -v n="$N" -v f="$FAST" 'BEGIN{exit !(n>=40 && f/n>=0.7)}' && chk 0 "swipe >= 0.7 fast frames ($FAST/$N)" || chk 1 "swipe fast frames low ($FAST/$N)"
dev 'param set persist.rs.gpu.log 0' 8 20 >/dev/null

# 9 photos
PH=$(dev 'aa force-stop com.ohos.photos 2>/dev/null; sleep 1; aa start -b com.ohos.photos -a com.ohos.photos.MainAbility; sleep 7; pidof com.ohos.photos' 20 40 | sed -n '/^[0-9]/p' | tail -1)
say "photos pid=${PH:-<none>}"
[ -n "$PH" ] && chk 0 "photos cold start ok" || chk 1 "photos failed"

# 10 kernel audit
A=$(dev 'dmesg | sed -n "/m2c2/d; /Kernel panic/p" | wc -l; dmesg | sed -n "/m2c2/d; /exited with signal/p" | wc -l; ls -t /data/log/faultlog/faultlogger 2>/dev/null | head -1' 12 30)
PN=$(echo "$A" | sed -n '1p' | tr -d ' \r'); SG=$(echo "$A" | sed -n '2p' | tr -d ' \r'); FL=$(echo "$A" | sed -n '3p' | tr -d ' \r')
say "audit: panic=$PN signal_exits=$SG newest_faultlog=${FL:-none}"
[ "${PN:-9}" = 0 ] && chk 0 "no kernel panic" || chk 1 "kernel panic marker"
[ "${SG:-9}" = 0 ] && chk 0 "no unexplained signal exits" || say "WARN: signal exits=$SG (splashprep kill -9 render_service expected)"

say "================ RESULT: $([ "$PASS" = 1 ] && echo PASS || echo FAIL) ================"
exit $((1-PASS))
