#!/usr/bin/env bash
# install_release.sh - deploy the 2026-12-15 release bundle (GPU frame path + boot setup)
# to the device over the serial console (run inside WSL).
#
# Usage:  bash scripts/install_release.sh [--reboot] [--dev /dev/ttyACM0]
#   --reboot   reboot the device after a successful install
#   --dev      serial device (default $PORT or /dev/ttyACM0)
#
# Idempotent: every file is compared by md5 first and skipped when it already matches.
# A fresh install (after reflashing the system image) transfers all files (~39 MB) over
# the console; that takes ~10-15 minutes with push_b64.py.
set -u
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PORT="${PORT:-/dev/ttyACM0}"; export PORT
TOUT="${TOUT:-40}"; export TOUT
REBOOT=0
while [ $# -gt 0 ]; do
  case "$1" in
    --reboot) REBOOT=1 ;;
    --dev) PORT="$2"; export PORT; shift ;;
    *) echo "unknown arg: $1"; exit 2 ;;
  esac
  shift
done

devq() { python3 "$HERE/scripts/devq.py" "$1" 2>&1; }
md5_of() { devq "md5sum $1 2>/dev/null" | tr -d '\r' | grep -oE '^[0-9a-f]{32}' | head -1; }

echo "== install release_2026-12-15 (port $PORT)"
if ! devq 'echo READY' | grep -q READY; then
  echo "FAIL: no console response on $PORT"
  echo "      (if the device was just re-plugged: usbipd.exe attach --wsl --busid 1-1)"
  exit 1
fi

# local_rel | device_path | mode | rw_mountpoint
MANIFEST="
files/system/lib64/lib2d_graphics.z.so|/system/lib64/lib2d_graphics.z.so|644|/
files/system/lib64/librender_service.z.so|/system/lib64/librender_service.z.so|644|/
files/system/lib64/libcomposer.z.so|/system/lib64/libcomposer.z.so|644|/
files/system/lib64/platformsdk/librender_service_base.z.so|/system/lib64/platformsdk/librender_service_base.z.so|644|/
files/system/lib64/platformsdk/libskia_canvaskit.z.so|/system/lib64/platformsdk/libskia_canvaskit.z.so|644|/
files/system/usr/gpu/kgsl_port.ko|/system/usr/gpu/kgsl_port.ko|644|/
files/system/etc/init/graphic.cfg|/system/etc/init/graphic.cfg|644|/
files/system/bin/vkp_gpu_init.sh|/system/bin/vkp_gpu_init.sh|755|/
files/system/etc/param/distributed_file.para|/system/etc/param/distributed_file.para|500|/
files/vendor/bin/ohos_splashprep.sh|/vendor/bin/ohos_splashprep.sh|755|/vendor
files/etc_unirender.config|/etc/unirender.config|644|/
files/data/vk/libvk236.so|/data/vk/libvk236.so|644|/data
files/data/vk/icd236.json|/data/vk/icd236.json|644|/data
"

FAIL=0
while IFS='|' read -r rel dev mode mnt; do
  [ -z "$rel" ] && continue
  want=$(md5sum "$HERE/$rel" | cut -d' ' -f1)
  got=$(md5_of "$dev")
  if [ "$got" = "$want" ]; then
    echo "ok      $dev"
    continue
  fi
  echo "push    $dev (want $want, have '${got:-none}')"
  devq "mount -o remount,rw $mnt 2>/dev/null; mkdir -p $(dirname "$dev")" >/dev/null
  tmp="/data/pkg_$(basename "$dev").b64"
  if ! python3 "$HERE/scripts/push_b64.py" "$HERE/$rel" "$tmp" 1400 12 >/dev/null 2>&1; then
    echo "FAIL    push $dev"; FAIL=1; continue
  fi
  devq "base64 -d $tmp > ${dev}.new && chmod $mode ${dev}.new && cp -f ${dev}.new $dev && sync && rm -f ${dev}.new $tmp"
  got=$(md5_of "$dev")
  if [ "$got" = "$want" ]; then
    echo "ok      $dev (deployed)"
  else
    echo "FAIL    $dev md5='$got' want=$want"; FAIL=1
  fi
done <<EOF
$MANIFEST
EOF

devq 'param set persist.rs.gpu.frame 1; param set persist.rs.gpu.log 0; sync; echo PARAM_SET_OK'

if [ "$FAIL" != "0" ]; then echo "== INSTALL FAILED"; exit 1; fi
if [ "$REBOOT" = "1" ]; then
  echo "== rebooting (wait ~90 s; re-attach usbipd if the console disappears)"
  devq "printf '\163\171\156\143\073\040\162\145\142\157\157\164' > /data/rb.sh; sh /data/rb.sh" >/dev/null 2>&1 || true
fi
echo "== INSTALL OK"
