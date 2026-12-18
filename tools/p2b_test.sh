#!/bin/sh
# Phase 2-b experiment: close() -> SLUMBER with RGMH GMU_SUSPEND (genpds kept).
# Usage: sh /data/p2b.sh [cycles]
N=${1:-5}
D=/data

echo "== p2b test cycles=$N =="
rmmod kgsl_port 2>/dev/null
insmod $D/kgsl_port_p2b.ko vkp_keep_active=0 vkp_nap_close=0 \
	vkp_slumber_close=1 vkp_gmu_stop=1
echo "INS=$?"

mount -t debugfs none /sys/kernel/debug 2>/dev/null

echo "params: slumber_close=$(cat /sys/module/kgsl_port/parameters/vkp_slumber_close) gmu_stop=$(cat /sys/module/kgsl_port/parameters/vkp_gmu_stop)"

dmesg -c >/dev/null 2>&1
ok=0
bad=0
i=1
while [ $i -le $N ]; do
	if $D/gputest5 1 >/dev/null 2>&1; then
		ok=$((ok + 1))
	else
		bad=$((bad + 1))
		echo "cycle $i FAIL"
	fi
	i=$((i + 1))
done
echo "CYCLES ok=$ok bad=$bad"

dmesg > $D/p2b_dmesg.txt 2>/dev/null
sed -i '/m2c2:/d' $D/p2b_dmesg.txt 2>/dev/null
echo "--- counts ---"
for pat in "VKS close_device: change_state(SLUMBER)" "VKG pwrctrl_disable" "rgmu_suspend" "VKS: start 1/8" "send_cp_init: spin=0" "send_cp_init: spin=-" "CP initialization failed" "RGMU Fault" "WARNING: CPU"; do
	echo "$pat = $(sed -n "/$pat/p" $D/p2b_dmesg.txt | wc -l)"
done

echo "--- clocks (closed state should be off) ---"
for c in gpu_cc_gmu_clk gpu_cc_gx_gfx3d_clk gpu_cc_cx_gfx3d_clk; do
	v=$(cat /sys/kernel/debug/clk/$c/clk_enable_count 2>/dev/null)
	echo "$c enable=$v"
done
echo "--- genpds ---"
grep -E "gpu_(cx|gx)_gdsc" /sys/kernel/debug/pm_genpd/pm_genpd_summary 2>/dev/null | head -4

echo "--- last 6 rgmu/slumber lines ---"
sed -n '/rgmu_suspend\|change_state(SLUMBER)\|gmu_core_stop/p' $D/p2b_dmesg.txt | tail -6
echo "P2B_DONE"
