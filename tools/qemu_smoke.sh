#!/usr/bin/env bash
# QEMU OHOS 镜像冒烟测试（qemu-arm64-linux-min 产品）
# 用法: ./qemu_smoke.sh [-e 镜像目录] [-t 超时秒] [-l 日志] [-m 内存MB]
#   默认镜像目录 /root/qrun（先按 OHOS_QEMU_VALIDATION.md 构建并 cp 过来）
# 退出码: 0=冒烟通过, 1=失败, 2=参数/环境错误
set -u
IMG_DIR=/root/qrun
TIMEOUT=240
LOG=/root/qemu_smoke.log
MEM=1024
while getopts "e:t:l:m:h" opt; do
  case "$opt" in
    e) IMG_DIR=$OPTARG;; t) TIMEOUT=$OPTARG;; l) LOG=$OPTARG;; m) MEM=$OPTARG;;
    h) sed -n '2,8p' "$0"; exit 0;;
    *) exit 2;;
  esac
done
die() { echo "FAIL: $*" >&2; exit 1; }
command -v qemu-system-aarch64 >/dev/null || die "缺 qemu-system-aarch64"
for f in Image ramdisk.img system.img vendor.img userdata.img updater.img; do
  [ -f "$IMG_DIR/$f" ] || die "镜像缺 $IMG_DIR/$f"
done
rm -f "$LOG"
cd "$IMG_DIR" || die "cd $IMG_DIR"
setsid qemu-system-aarch64 -M virt -smp 4 -m "$MEM" -nographic -cpu cortex-a57 \
 -drive if=none,file=userdata.img,format=raw,id=userdata,index=3 -device virtio-blk-device,drive=userdata \
 -drive if=none,file=vendor.img,format=raw,id=vendor,index=2 -device virtio-blk-device,drive=vendor \
 -drive if=none,file=system.img,format=raw,id=system,index=1 -device virtio-blk-device,drive=system \
 -drive if=none,file=updater.img,format=raw,id=updater,index=0 -device virtio-blk-device,drive=updater \
 -kernel Image -initrd ramdisk.img \
 -append "console=ttyAMA0 init=/bin/init hardware=qemu.arm.linux root=/dev/ram0 rw \
ohos.required_mount.system=/dev/block/vdb@/usr@ext4@ro,barrier=1@wait,required \
ohos.required_mount.vendor=/dev/block/vdc@/vendor@ext4@ro,barrier=1@wait,required" \
 > "$LOG" 2>&1 &
QPID=$!
echo "qemu pid=$QPID  log=$LOG"
ok=0; fatal=0
for i in $(seq 1 $((TIMEOUT/5))); do
  sleep 5
  [ -f "$LOG" ] || continue
  if grep -q "Kernel panic\|StopAllServices" "$LOG" 2>/dev/null; then fatal=1; break; fi
  sa=$(grep -c "SA:4700" "$LOG" 2>/dev/null || true)
  if [ "${sa:-0}" -ge 3 ] && grep -q "ServiceStart started info samgr" "$LOG" 2>/dev/null; then ok=1; break; fi
done
kill -9 "$QPID" 2>/dev/null
wait "$QPID" 2>/dev/null || true
sleep 1
LINES=$(wc -l < "$LOG" 2>/dev/null || echo 0)
SERVICES=$(grep -o "ServiceStart started info [a-zA-Z_]*" "$LOG" 2>/dev/null | sort -u | wc -l || true)
SA=$(grep -c "SA:4700" "$LOG" 2>/dev/null || true)
CRASH=$(grep "Child process .* exit with signal" "$LOG" 2>/dev/null | sed -E 's/.*Child process ([a-zA-Z_0-9]+).*/\1/' | sort | uniq -c | sort -rn | head -3 | tr '\n' '; ')
echo "lines=$LINES services=$SERVICES samgr_sa=$SA fatal=$fatal crash_loop=[$CRASH]"
if [ "$fatal" = 1 ]; then echo "RESULT: FAIL (panic/StopAllServices)"; exit 1; fi
if [ "$ok" = 1 ]; then echo "RESULT: PASS (init userland up, samgr alive)"; exit 0; fi
echo "RESULT: FAIL (timeout, samgr 未稳定)"; exit 1
