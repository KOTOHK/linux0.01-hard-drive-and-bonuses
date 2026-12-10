#!/bin/bash
# Build the freestanding Linux 0.01 userland. Run inside the Linux builder.
set -e

ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT="$ROOT/distro/bin"

command -v gcc >/dev/null || { echo "error: gcc not found" >&2; exit 1; }

mkdir -p "$OUT"
cd "$ROOT/userland"
make clean
make
cp hello grep clear "$OUT"/

echo "==> wrote userland binaries to $OUT"
ls -l "$OUT"
