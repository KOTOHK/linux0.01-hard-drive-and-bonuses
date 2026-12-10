"""Build a 1.44MB FAT12 seed image labelled CIDATA for cloud-init NoCloud.

Implemented directly (no external tools) because the Windows host has no
mkfs.fat/mtools. The image contains user-data and meta-data from tools/seed.
"""
import os
import struct
import sys
import time

SECTOR = 512
SPT = 18
HEADS = 2
TOTAL = 2880  # 1.44MB

RESERVED = 1
FATS = 2
FAT_SIZE = 9
ROOT_ENTRIES = 224
ROOT_SECTORS = (ROOT_ENTRIES * 32 + SECTOR - 1) // SECTOR
DATA_START = RESERVED + FATS * FAT_SIZE + ROOT_SECTORS
LABEL = b"CIDATA     "


def fat12_set(fat: bytearray, cluster: int, value: int) -> None:
    off = cluster + cluster // 2
    value &= 0xFFF
    if cluster & 1:
        fat[off] = (fat[off] & 0x0F) | ((value << 4) & 0xF0)
        fat[off + 1] = (value >> 4) & 0xFF
    else:
        fat[off] = value & 0xFF
        fat[off + 1] = (fat[off + 1] & 0xF0) | ((value >> 8) & 0x0F)


def dir_entry(name: bytes, ext: bytes, attr: int, cluster: int, size: int) -> bytes:
    e = bytearray(32)
    e[0:8] = name[:8].ljust(8, b" ")
    e[8:11] = ext[:3].ljust(3, b" ")
    e[11] = attr
    now = time.localtime()
    t = (now.tm_hour << 11) | (now.tm_min << 5) | (now.tm_sec // 2)
    d = ((now.tm_year - 1980) << 9) | (now.tm_mon << 5) | now.tm_mday
    struct.pack_into("<HHH", e, 14, t, d, d)  # create time/date, access date
    struct.pack_into("<H", e, 22, t)
    struct.pack_into("<H", e, 24, d)
    struct.pack_into("<H", e, 20, (cluster >> 16) & 0xFFFF)
    struct.pack_into("<H", e, 26, cluster & 0xFFFF)
    struct.pack_into("<I", e, 28, size)
    return bytes(e)


def lfn_checksum(short: bytes) -> int:
    s = 0
    for b in short:
        s = (((s & 1) << 7) + (s >> 1) + b) & 0xFF
    return s


def lfn_entries(longname: str, short: bytes):
    """VFAT long-filename entries, in on-disk order (last chunk first)."""
    raw = longname.encode("utf-16-le")
    units = [raw[i:i + 2] for i in range(0, len(raw), 2)]
    if len(units) % 13:
        units.append(b"\x00\x00")
        while len(units) % 13:
            units.append(b"\xff\xff")
    count = len(units) // 13
    csum = lfn_checksum(short)
    out = []
    for seq in range(count, 0, -1):
        chunk = units[(seq - 1) * 13:seq * 13]
        e = bytearray(32)
        e[0] = seq | (0x40 if seq == count else 0)
        e[1:11] = b"".join(chunk[0:5])
        e[11] = 0x0F
        e[13] = csum
        e[14:26] = b"".join(chunk[5:11])
        e[28:32] = b"".join(chunk[11:13])
        out.append(bytes(e))
    return out


def main(out: str, seed_dir: str) -> None:
    files = []
    for name in ("meta-data", "user-data"):
        with open(os.path.join(seed_dir, name), "rb") as f:
            data = f.read()
        short = name.upper().replace("-", "_").encode()
        files.append((name, short, data))

    img = bytearray(TOTAL * SECTOR)
    boot = bytearray(SECTOR)
    boot[0:3] = b"\xEB\x3C\x90"
    boot[3:11] = b"mkfs.fat"
    struct.pack_into("<HBHBHHBHHHII", boot, 11,
                     SECTOR, 1, RESERVED, FATS, ROOT_ENTRIES,
                     TOTAL, 0xF0, FAT_SIZE, SPT, HEADS, 0, 0)
    boot[36] = 0x00        # drive number
    boot[37] = 0x00
    boot[38] = 0x29        # extended boot signature
    struct.pack_into("<I", boot, 39, 0x19700101)
    boot[43:54] = LABEL
    boot[54:62] = b"FAT12   "
    boot[510:512] = b"\x55\xAA"
    img[0:SECTOR] = boot

    fat = bytearray(FAT_SIZE * SECTOR)
    fat12_set(fat, 0, 0xFF0)
    fat12_set(fat, 1, 0xFFF)

    root = bytearray(ROOT_SECTORS * SECTOR)
    root[0:32] = dir_entry(LABEL, b"   ", 0x08, 0, 0)

    next_cluster = 2
    pos = 1
    for longname, short, data in files:
        clusters = max(1, (len(data) + SECTOR - 1) // SECTOR)
        start = next_cluster
        for i in range(clusters):
            c = start + i
            fat12_set(fat, c, 0xFFF if i == clusters - 1 else c + 1)
            off = (DATA_START + (c - 2)) * SECTOR
            chunk = data[i * SECTOR:(i + 1) * SECTOR]
            img[off:off + len(chunk)] = chunk
        next_cluster += clusters
        short11 = short.ljust(11, b" ")
        for lfn in lfn_entries(longname, short11):
            root[pos * 32:(pos + 1) * 32] = lfn
            pos += 1
        root[pos * 32:(pos + 1) * 32] = dir_entry(
            short11[:8], short11[8:11], 0x20, start, len(data))
        pos += 1

    for i in range(FATS):
        off = (RESERVED + i * FAT_SIZE) * SECTOR
        img[off:off + len(fat)] = fat
    roff = (RESERVED + FATS * FAT_SIZE) * SECTOR
    img[roff:roff + len(root)] = root

    with open(out, "wb") as f:
        f.write(img)
    print(f"wrote {out}: {len(img)} bytes, {len(files)} files, label CIDATA")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
