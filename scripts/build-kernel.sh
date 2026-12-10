#!/bin/bash
# Build the Linux 0.01 Retro kernel (serial-console and VGA-console variants).
# Run inside a Linux builder (Debian/Ubuntu).
# Requires: gcc-multilib, bin86, make, patch.
set -e

ROOT=$(cd "$(dirname "$0")/.." && pwd)
BASE="$ROOT/src/linux-0.01-qemu"
PORT_PATCH="$BASE/compat/linux-0.01-gcc-port.patch"
RETRO_PATCH="$ROOT/src/patches/linux-0.01-retro.patch"
VGA_PATCH="$ROOT/src/patches/vga-console.patch"
OUT="$ROOT/distro"
WORK="${WORK:-$HOME/linux01-kernel-build}"
VGA_WORK="${WORK}-vga"

for tool in gcc make patch as86 ld86; do
    command -v "$tool" >/dev/null || {
        echo "error: $tool not found (apt install build-essential gcc-multilib bin86 patch)" >&2
        exit 1
    }
done

check_image() {
    test "$(stat -c%s "$1")" = 1474560 || {
        echo "error: unexpected image size: $1" >&2
        exit 1
    }
    test "$(dd if="$1" bs=1 skip=510 count=2 2>/dev/null | od -An -tx1 | tr -d ' \n')" = 55aa || {
        echo "error: missing boot signature: $1" >&2
        exit 1
    }
}

echo "==> work dir: $WORK"
rm -rf "$WORK" "$VGA_WORK"
mkdir -p "$WORK" "$OUT"
cp -a "$BASE/." "$WORK/"
rm -rf "$WORK/.git"

# The repository may have been checked out on Windows with CRLF endings.
find "$WORK" -type f \( -name '*.c' -o -name '*.h' -o -name '*.s' -o \
     -name '*.S' -o -name 'Makefile' -o -name '*.mk' \) \
     -exec sed -i 's/\r$//' {} +

cd "$WORK"
echo "==> applying compatibility port"
sed 's/\r$//' "$PORT_PATCH" | patch -p1 --batch --forward
echo "==> applying retro distribution patch"
sed 's/\r$//' "$RETRO_PATCH" | patch -p1 --batch --forward
cp "$ROOT/src/kernel/vga.c" "$WORK/kernel/vga.c"
cp "$ROOT/src/kernel/vga_font.h" "$WORK/kernel/vga_font.h"
cp "$ROOT/src/kernel/dsp.c" "$WORK/kernel/dsp.c"

echo "==> building serial-console kernel"
make -j"$(nproc 2>/dev/null || echo 2)"
check_image Image
cp Image "$OUT/Image"
cp tools/system.bin "$OUT/system.bin"

echo "==> building VGA-console kernel"
cp -a "$WORK" "$VGA_WORK"
cd "$VGA_WORK"
sed 's/\r$//' "$VGA_PATCH" | patch -p1 --batch --forward
make clean >/dev/null
make -j"$(nproc 2>/dev/null || echo 2)"
check_image Image
cp Image "$OUT/Image.vga"
cp tools/system.bin "$OUT/system.vga.bin"

echo "==> wrote $OUT/Image and $OUT/Image.vga"
