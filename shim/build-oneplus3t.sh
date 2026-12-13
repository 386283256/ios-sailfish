#!/bin/bash
# Build the OnePlus 3T (MSM8996 Pro) shim: start.S + pixel.c + pstore.c +
# console.c + fdt.c + loader.c, wrapped in a stock-style v0 boot.img by
# tools/mkboot-v0.sh. A PAYLOAD (tools/mkpayload.py, or tools/mkstub-payload.py
# with out/oneplus3t/stub.bin) is appended to the Image at _end.
#
#   [WDT_SECS=60] shim/build-oneplus3t.sh STOCK_BOOT.img [PAYLOAD]
#        -> shim/out/oneplus3t-boot.img
#
# WDT_SECS: APSS watchdog bite after the jump (0 = off; see pixel.c).
set -euo pipefail
stock=$1
payload=${2:-}
X=${X:-aarch64-none-elf-}
cd "$(dirname "$0")"
CFLAGS="${EXTRA_CFLAGS:-} -O2 -ffreestanding -nostdlib -fno-pic -mgeneral-regs-only -mstrict-align -fno-stack-protector -Wall -Wextra -DONEPLUS3T -DWDT_SECS=${WDT_SECS:-60}"
mkdir -p out/oneplus3t
src=(pixel.c pstore.c console.c fdt.c loader.c)
if [[ ${OP3T_VOTES_ONLY:-0} == 1 ]]; then
    [[ -z "$payload" && ${OP3T_PANEL_TEST:-0} != 1 && ${OP3T_GL_LINK_ONLY:-0} != 1 ]] || { echo "vote test is standalone" >&2; exit 1; }
    CFLAGS+=" -DOP3T_VOTES_ONLY"
    src+=(op3t-display.c)
elif [[ ${OP3T_GL_LINK_ONLY:-0} == 1 ]]; then
    [[ -z "$payload" && ${OP3T_PANEL_TEST:-0} != 1 ]] || { echo "link test is standalone" >&2; exit 1; }
    CFLAGS+=" -DOP3T_GL_LINK_ONLY -I../../out"
    src+=(op3t-display.c)
elif [[ ${OP3T_CORE_ONLY:-0} == 1 ]]; then
    [[ -z "$payload" && ${OP3T_PANEL_TEST:-0} != 1 && ${OP3T_GL_LINK_ONLY:-0} != 1 ]] || { echo "core test is standalone" >&2; exit 1; }
    ${PYTHON:-python3} -V >/dev/null
    (cd ../.. && ${PYTHON:-python3} oneplus3t/extract-panel.py)
    CFLAGS+=" -DOP3T_CORE_ONLY -I../../out"
    src+=(op3t-display.c)
elif [[ ${OP3T_FB_TEST:-0} == 1 ]]; then
    [[ -z "$payload" && ${OP3T_PANEL_TEST:-0} != 1 && ${OP3T_GL_LINK_ONLY:-0} != 1 && ${OP3T_CORE_ONLY:-0} != 1 ]] || { echo "fb test is standalone" >&2; exit 1; }
    ${PYTHON:-python3} -V >/dev/null
    (cd ../.. && ${PYTHON:-python3} oneplus3t/extract-panel.py)
    CFLAGS+=" -DOP3T_FB_TEST -I../../out"
    src+=(op3t-display.c)
elif [[ ${OP3T_PANEL_TEST:-0} == 1 ]]; then
    [[ -z "$payload" ]] || { echo "panel test takes no payload" >&2; exit 1; }
    ${PYTHON:-python3} -V >/dev/null
    (cd ../.. && ${PYTHON:-python3} oneplus3t/extract-panel.py)
    CFLAGS+=" -DOP3T_PANEL_TEST -I../../out"
    src+=(op3t-display.c)
elif [[ ${OP3T_NO_DISPLAY:-0} != 1 ]]; then
    ${PYTHON:-python3} -V >/dev/null
    (cd ../.. && ${PYTHON:-python3} oneplus3t/extract-panel.py)
    CFLAGS+=" -DOP3T_DISPLAY_BRINGUP -I../../out"
    src+=(op3t-display.c)
fi
objs=()
for f in start.S "${src[@]}"; do
    obj=out/oneplus3t/${f%.*}.o
    ${X}gcc $CFLAGS -c "$f" -o "$obj"
    if [[ $f != start.S ]]; then objs+=("$obj"); fi
done
# No relocation pass at runtime: only start.o's image_size may be absolute.
abs=$(${X}readelf -r "${objs[@]}" | grep -c ABS64 || true)
[ "$abs" = 0 ] || { echo "error: $abs absolute relocations in C objects" >&2; exit 1; }
${X}gcc $CFLAGS -static -T shim.ld -Wl,--build-id=none -Wl,-N \
    out/oneplus3t/start.o "${objs[@]}" -o out/oneplus3t/shim.elf
${X}objcopy -O binary out/oneplus3t/shim.elf out/oneplus3t/Image
size=$(${X}nm out/oneplus3t/shim.elf | awk '$3=="_end"{print $1}')
truncate -s $((16#$size)) out/oneplus3t/Image
[ -z "$payload" ] || cat "$payload" >> out/oneplus3t/Image
../tools/mkboot-v0.sh "$stock" out/oneplus3t/Image out/oneplus3t-boot.img
# Loader test "kernel" (shim/stub.c), same link rules.
${X}gcc $CFLAGS -c stub.c -o out/oneplus3t/stub.o
${X}gcc $CFLAGS -static -T shim.ld -Wl,--build-id=none -Wl,-N \
	out/oneplus3t/stub.o out/oneplus3t/pstore.o -o out/oneplus3t/stub.elf
${X}objcopy -O binary out/oneplus3t/stub.elf out/oneplus3t/stub.bin
size=$(${X}nm out/oneplus3t/stub.elf | awk '$3=="_end"{print $1}')
truncate -s $((16#$size)) out/oneplus3t/stub.bin
