#!/bin/sh
# Device side runner for the kgsl userspace selftest.
#   push: /data/kgsl_selftest /data/run_kgsl_selftest.sh
#   run : sh /data/run_kgsl_selftest.sh [cycles]
# Requires the kgsl_port module loaded (insmod /data/kgsl_port.ko).
D=/data
DEV=/dev/kgsl-3d0
CYCLES=${1:-10}
RC=0

echo "== kgsl selftest =="
echo "kernel: $(uname -v)"

if [ ! -c "$DEV" ]; then
	echo "SKIP: $DEV not present (kgsl_port loaded?)"
	exit 2
fi
if [ ! -x "$D/kgsl_selftest" ]; then
	echo "SKIP: $D/kgsl_selftest missing"
	exit 2
fi

echo "-- quick --"
$D/kgsl_selftest -q || RC=1

echo "-- stress 50 --"
$D/kgsl_selftest -n 50 -j || RC=1

echo "-- cycles $CYCLES --"
$D/kgsl_selftest -c "$CYCLES" -j || RC=1

echo "-- model --"
cat /sys/class/kgsl/kgsl-3d0/gpu_model 2>/dev/null || true

if [ $RC -eq 0 ]; then
	echo "SELFTEST: PASS"
else
	echo "SELFTEST: FAIL"
fi
exit $RC
