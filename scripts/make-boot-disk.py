"""Build a bootable Linux 0.01 hard disk image.

Layout:
  sector 0          : MBR boot sector (boot/boot_hd.asm)
  sectors 1..N      : kernel (taken from the floppy Image, minus its boot sector)
  sector PART_START : original Minix partition (moved from its old offset)

The kernel addresses the root partition through the MBR partition table
(ROOT_DEV=0x301), so moving the partition is transparent to it.
"""
import argparse
import os
import shutil
import struct
import subprocess
import tempfile

SECTOR = 512
PART_START = 1024


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--base', required=True, help='root-only disk image')
    ap.add_argument('--kernel', required=True, help='raw kernel (system.bin)')
    ap.add_argument('--boot-asm', default='boot/boot_hd.asm')
    ap.add_argument('--nasm', default='nasm')
    ap.add_argument('--out', required=True)
    args = ap.parse_args()

    base = open(args.base, 'rb').read()
    if base[510:512] != b'\x55\xaa':
        raise SystemExit('base image has no MBR signature')
    old_start = struct.unpack_from('<I', base, 446 + 8)[0]
    part_size = struct.unpack_from('<I', base, 446 + 12)[0]

    kernel = open(args.kernel, 'rb').read()
    nsec = (len(kernel) + SECTOR - 1) // SECTOR

    nasm = shutil.which(args.nasm) or args.nasm
    tmp = tempfile.NamedTemporaryFile(delete=False, suffix='.bin')
    tmp.close()
    try:
        subprocess.check_call([
            nasm, '-f', 'bin', f'-DNSECT={nsec}', '-o', tmp.name,
            args.boot_asm])
        boot = bytearray(open(tmp.name, 'rb').read())
    finally:
        os.unlink(tmp.name)
    if len(boot) != SECTOR or boot[510:512] != b'\x55\xaa':
        raise SystemExit('unexpected boot sector')

    entry = bytearray(16)
    entry[0] = 0x80                  # bootable
    entry[1:4] = bytes([0, 0, 1])    # start CHS (informational)
    entry[4] = 0x81                 # Minix
    entry[5:8] = bytes([0xFE, 0xFF, 0xFF])
    struct.pack_into('<I', entry, 8, PART_START)
    struct.pack_into('<I', entry, 12, part_size)
    boot[446:462] = entry
    boot[510:512] = b'\x55\xaa'

    total = PART_START + part_size
    img = bytearray(total * SECTOR)
    img[0:SECTOR] = boot
    img[SECTOR:SECTOR + len(kernel)] = kernel
    src = old_start * SECTOR
    dst = PART_START * SECTOR
    img[dst:dst + part_size * SECTOR] = base[src:src + part_size * SECTOR]

    with open(args.out, 'wb') as f:
        f.write(img)
    print(f'wrote {args.out}: {total} sectors '
          f'({total * SECTOR / 1048576:.1f} MB), kernel {nsec} sectors, '
          f'partition at {PART_START}')


if __name__ == '__main__':
    main()
