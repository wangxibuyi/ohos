#!/usr/bin/env bash
# rollback_release.sh - revert the 2026-12-15 GPU frame release (run inside WSL).
#
# Default: switch the GPU frame path OFF (persist.rs.gpu.frame=0 -> CPU raster ~22 fps),
#          clear the debug log switch, and restart render_service so the change takes
#          effect immediately. Release files stay in place.
# --libs:  also restore the pre-release libraries from the device backups in /data/lib_bak
#          (g2d_549b6a9d, rs_37e8b930, rsb_55369bba, composer_7f4d38ac). Needs a reboot.
# --reboot: reboot at the end.
# --dev:   serial device (default $PORT or /dev/ttyACM0).
#
# For a full factory rollback, reflash the system image instead
#   fastboot flash system /root/system_vkglobal.img
# and re-apply the small /system, /vendor files from this bundle (or the stock image
# /root/release/system_lib3.img for the pre-Vulkan library set).
set -u
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PORT="${PORT:-/dev/ttyACM0}"; export PORT
TOUT="${TOUT:-40}"; export TOUT
DO_LIBS=0
REBOOT=0
while [ $# -gt 0 ]; do
  case "$1" in
    --libs) DO_LIBS=1 ;;
    --reboot) REBOOT=1 ;;
    --dev) PORT="$2"; export PORT; shift ;;
    *) echo "unknown arg: $1"; exit 2 ;;
  esac
  shift
done

devq() { python3 "$HERE/scripts/devq.py" "$1" 2>&1; }

echo "== rollback release_2026-12-15 (port $PORT)"
devq 'param set persist.rs.gpu.frame 0; param set persist.rs.gpu.log 0; sync; echo ROLLBACK_PARAMS_OK'
# Killing render_service also takes down the UI processes; restart RS and bring the UI back.
devq 'kill -9 $(pidof render_service) 2>/dev/null; sleep 10; aa start -b com.ohos.systemui -a com.ohos.systemui.ServiceExtAbility; aa start -b com.ohos.systemui -a com.ohos.systemui.navigationbar.ServiceExtAbility; sleep 2; aa start -b com.ohos.launcher -a com.ohos.launcher.MainAbility; echo RS_UI_RESTARTED'
echo "GPU frame path OFF: render_service now runs the raster CPU path."

if [ "$DO_LIBS" = "1" ]; then
  echo "== restoring pre-release libraries from /data/lib_bak"
  devq 'mount -o remount,rw / 2>/dev/null; mount -o remount,rw /vendor 2>/dev/null'
  for pair in \
    "/data/lib_bak/g2d_549b6a9d.so:/system/lib64/lib2d_graphics.z.so" \
    "/data/lib_bak/rs_37e8b930.so:/system/lib64/librender_service.z.so" \
    "/data/lib_bak/rsb_55369bba.so:/system/lib64/platformsdk/librender_service_base.z.so" \
    "/data/lib_bak/composer_7f4d38ac.so:/system/lib64/libcomposer.z.so"; do
    src="${pair%%:*}"; dst="${pair##*:}"
    devq "if [ -f $src ]; then cp -f $src $dst && sync && echo RESTORED $dst; else echo MISSING $src; fi"
  done
fi

if [ "$REBOOT" = "1" ]; then
  echo "== rebooting (wait ~90 s; re-attach usbipd if the console disappears)"
  devq "printf '\163\171\156\143\073\040\162\145\142\157\157\164' > /data/rb.sh; sh /data/rb.sh" >/dev/null 2>&1 || true
fi
echo "== ROLLBACK OK"
