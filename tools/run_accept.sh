#!/bin/sh
# KGSL 移植统一验收流水线（设备侧）
RES=/data/accept_result.txt
: > $RES
P=0; F=0
pass() { echo "PASS  $1" >> $RES; P=$((P+1)); }
fail() { echo "FAIL  $1  ($2)" >> $RES; F=$((F+1)); }
cnt() { sed -n "/$1/p" "$2" 2>/dev/null | wc -l | sed 's/ //g'; }
has() { sed -n "/$1/p" "$2" 2>/dev/null | head -1; }
mkdir -p /sys/kernel/debug; mount -t debugfs none /sys/kernel/debug 2>/dev/null

# 0. 环境
echo "== accept start $(date)" >> $RES
echo "kernel: $(uname -v)" >> $RES
dmesg -c > /dev/null
K=$(uname -v); case "$K" in *"#596"*) pass "kernel #596" ;; *) fail "kernel #596" "$K" ;; esac
M=$(cat /sys/class/kgsl/kgsl-3d0/gpu_model 2>/dev/null)
[ "$M" = "Adreno612v1" ] && pass "gpu_model" || fail "gpu_model" "$M"

# 1. 用户态验收工具
/data/kgsl_selftest -q > /data/a_self.log 2>&1
[ -n "$(has 'RESULT: PASS' /data/a_self.log)" ] && pass "selftest quick" || fail "selftest quick" "$(tail -1 /data/a_self.log)"
/data/kgsl_selftest -n 50 -j > /data/a_selfn.log 2>&1
[ -n "$(has '\"ok\":50,\"bad\":0' /data/a_selfn.log)" ] && pass "selftest n50" || fail "selftest n50" "$(tail -1 /data/a_selfn.log)"
/data/kgsl_selftest -c 10 -j > /data/a_selfc.log 2>&1
[ -n "$(has '\"ok\":10,\"bad\":0' /data/a_selfc.log)" ] && pass "selftest c10" || fail "selftest c10" "$(tail -1 /data/a_selfc.log)"

# 2. 基本提交
/data/gputest5 20 > /data/a_g20.log 2>&1
[ -n "$(has 'bad=0' /data/a_g20.log)" ] && pass "gputest5 20" || fail "gputest5 20" "$(tail -1 /data/a_g20.log)"

# 3. 4 进程并发（动态 CB 多域）
for k in 1 2 3 4; do ( /data/gputest5 25 > /data/a_c$k.log 2>&1 ) & done
wait
CB=0
for k in 1 2 3 4; do [ -n "$(has 'bad=0' /data/a_c$k.log)" ] || CB=$((CB+1)); done
[ $CB -eq 0 ] && pass "conc 4x25" || fail "conc 4x25" "bad=$CB"

# 4. DVFS 动态升频（burn 拉负载，采样 clock_mhz）
if [ -x /data/kgsl_burn ]; then
  ( /data/kgsl_burn -t 8 > /data/a_burn1.log 2>&1 ) &
  ( /data/kgsl_burn -t 8 > /data/a_burn2.log 2>&1 ) &
  ( /data/kgsl_burn -t 8 > /data/a_burn3.log 2>&1 ) &
  MAXF=300
  i=0
  while [ $i -lt 20 ]; do
    f=$(cat /sys/class/kgsl/kgsl-3d0/clock_mhz 2>/dev/null)
    [ -n "$f" ] && [ "$f" -gt "$MAXF" ] 2>/dev/null && MAXF=$f
    i=$((i+1)); sleep 1
  done
  wait
  [ "$MAXF" -ge 600 ] 2>/dev/null && pass "dvfs ramp (max=$MAXF)" || fail "dvfs ramp" "max=$MAXF"
else
  fail "dvfs ramp" "burn missing"
fi

# 5. 空闲电源门控（双 GDSC off）
sleep 3
G=$(sed -n '/gpu_gx_gdsc/p' /sys/kernel/debug/pm_genpd/pm_genpd_summary 2>/dev/null | head -1)
C=$(sed -n '/gpu_cx_gdsc/p' /sys/kernel/debug/pm_genpd/pm_genpd_summary 2>/dev/null | head -1)
case "$G" in *"off-0"*) pass "gx gdsc off" ;; *) fail "gx gdsc off" "$G" ;; esac
case "$C" in *"off-0"*) pass "cx gdsc off" ;; *) fail "cx gdsc off" "$C" ;; esac

# 6. 卸载/重载 3 轮
RB=0
for r in 1 2 3; do
  rmmod kgsl_port 2>/dev/null; R1=$?
  insmod /data/kgsl_port.ko; R2=$?
  /data/gputest5 5 > /data/a_rg.log 2>&1
  [ $R1 -eq 0 ] && [ $R2 -eq 0 ] && [ -n "$(has 'bad=0' /data/a_rg.log)" ] || RB=$((RB+1))
done
[ $RB -eq 0 ] && pass "reload x3" || fail "reload x3" "bad=$RB"
[ "$(cat /sys/class/kgsl/kgsl-3d0/gpu_model 2>/dev/null)" = "Adreno612v1" ] && pass "post-reload model" || fail "post-reload model" ""

# 7. dmesg 干净
dmesg > /data/a_dmesg.txt
sed -i '/m2c2:/d;/run_accept:/d;/accept:/d' /data/a_dmesg.txt
W=$(cnt 'WARNING: CPU' /data/a_dmesg.txt)
O=$(cnt 'Unable to handle\|Oops\|kernel panic\|SError' /data/a_dmesg.txt)
A=$(sed -n '/WARNING: CPU\|Unable to handle\|Oops\|kernel panic\|SError/p' /data/a_dmesg.txt | wc -l | sed 's/ //g')
[ "$A" -eq 0 ] && pass "dmesg clean" || fail "dmesg clean" "warn=$W oops=$O"
echo "== accept end $(date)" >> $RES
echo "RESULT: PASS=$P FAIL=$F" >> $RES
echo "ACCEPT_DONE"
