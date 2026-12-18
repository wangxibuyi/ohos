#!/usr/bin/env bash
# build_and_smoke.sh — one-shot: build qemu product, then run QEMU smoke.
# Usage: ./build_and_smoke.sh [logfile]
# Env: OHOS_ROOT, PRODUCT
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=${OHOS_ROOT:-/root/ohos50/OpenHarmony-v5.0.3-Release/OpenHarmony}
PRODUCT=${PRODUCT:-qemu-arm64-linux-min}
IMAGES="$ROOT/out/qemu-arm-linux/packages/phone/images"
LOG=${1:-/root/build_and_smoke.log}
BLOG="${LOG%.log}.build.log"
QLOG="${LOG%.log}.qemu.log"

echo "== [1/2] build $PRODUCT =="
( cd "$ROOT" && ./build.sh --product-name "$PRODUCT" --ccache --skip-partlist-check >"$BLOG" 2>&1 ) || {
  echo "BUILD FAILED — tail of $BLOG:"; tail -30 "$BLOG"; exit 1; }
echo "BUILD OK ($BLOG)"
[ -f "$IMAGES/system.img" ] || { echo "missing $IMAGES/system.img"; exit 1; }

echo "== [2/2] QEMU smoke =="
"$HERE/qemu_smoke.sh" -e "$IMAGES" -l "$QLOG"
rc=$?
echo "SMOKE rc=$rc (log: $QLOG)"
exit $rc
