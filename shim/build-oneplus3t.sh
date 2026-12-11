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
for f in start.S pixel.c pstore.c console.c fdt.c loader.c ufs.c; do
	${X}gcc $CFLAGS -c $f -o out/oneplus3t/${f%.*}.o
done
# No relocation pass at runtime: only start.o's image_size may be absolute.
abs=$(${X}readelf -r out/oneplus3t/pixel.o out/oneplus3t/pstore.o out/oneplus3t/console.o \
	out/oneplus3t/fdt.o out/oneplus3t/loader.o | grep -c ABS64 || true)
[ "$abs" = 0 ] || { echo "error: $abs absolute relocations in C objects" >&2; exit 1; }
${X}gcc $CFLAGS -static -T shim.ld -Wl,--build-id=none -Wl,-N \
	out/oneplus3t/start.o out/oneplus3t/pixel.o out/oneplus3t/pstore.o out/oneplus3t/console.o \
	out/oneplus3t/fdt.o out/oneplus3t/loader.o out/oneplus3t/ufs.o -o out/oneplus3t/shim.elf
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
