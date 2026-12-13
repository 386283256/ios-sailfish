#!/bin/bash
# Pack a built xnu into a OnePlus 3T test boot image.
#
#   oneplus3t/pack.sh KERNELDIR [OUT.img]
#
# KERNELDIR holds the CI artifact contents (kernel.development.sweet*).
# Env: FW=<firmware dir> STOCK=<stock boot.img> X=<aarch64-*-gcc prefix>
#      PYTHON=python (Windows) WDT_SECS=<watchdog seconds, default 0>
set -euo pipefail
repo=$(cd "$(dirname "$0")/.." && pwd)
kdir=$1
out=${2:-$repo/out/oneplus3t-boot.img}
fw=${FW:-$repo/../oneplus3t/fw}
stock=${STOCK:-$repo/../re/device/stock-boot.img}
PY=${PYTHON:-python3}
kern=$(ls "$kdir"/kernel.development.sweet* 2>/dev/null | grep -v dSYM | head -1 || true)
[ -n "$kern" ] || { echo "no kernel.development.sweet* in $kdir" >&2; exit 1; }
[ -f "$fw/pm4.bin" ] || { echo "missing $fw/pm4.bin (strip the 4-byte header: tail -c +5 a530_pm4.fw)" >&2; exit 1; }

mkdir -p "$repo/out"
cmd=$(tr '\n' ' ' < "${BOOTARGS_FILE:-$repo/oneplus3t/bootargs.txt}" | sed 's/  */ /g')
$PY "$repo/tools/mkadt.py" "$repo/out/oneplus3t.adt" --oneplus3t
ramdisk_args=()
if [[ -n "${RAMDISK_FILE:-}" ]]; then ramdisk_args=(--ramdisk "$RAMDISK_FILE"); fi
$PY "$repo/tools/mkpayload.py" "$kern" "$repo/out/oneplus3t.adt" "$repo/out/oneplus3t-payload.bin" \
	--cmdline "$cmd" "${ramdisk_args[@]}" \
	--blob GPU-PM4="$fw/pm4.bin" \
	--blob GPU-PFP="$fw/pfp.bin" \
	--blob GPU-ZAP-MDT="$fw/a530_zap-pro.mdt" \
	--blob GPU-ZAP-SEG="$fw/a530_zap-pro.b02" \
	--blob WLAN-OTP="$fw/otp30.bin" \
	--blob WLAN-FW="$fw/qwlan30.bin" \
	--blob WLAN-BDF="$fw/bdwlan30.bin" \
	--blob WLAN-BDF-0e="$fw/bdwlan30.b0e" \
	--blob WLAN-BDF-11="$fw/bdwlan30.b11"
PYTHON=$PY WDT_SECS=${WDT_SECS:-0} bash "$repo/shim/build-oneplus3t.sh" "$stock" "$repo/out/oneplus3t-payload.bin"
cp "$repo/shim/out/oneplus3t-boot.img" "$out"
echo "boot image: $out"
