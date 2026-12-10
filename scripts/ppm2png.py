"""Convert a binary PPM (P6) screendump to PNG. Usage: ppm2png.py in.ppm out.png"""
import struct
import sys
import zlib


def chunk(kind, data):
    return (struct.pack(">I", len(data)) + kind + data +
            struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF))


def main(src, dst):
    data = open(src, "rb").read()
    if data[:2] != b"P6":
        raise SystemExit("not a P6 PPM")
    idx, vals = 2, []
    while len(vals) < 3:
        while data[idx:idx + 1].isspace():
            idx += 1
        if data[idx:idx + 1] == b"#":
            while data[idx:idx + 1] not in (b"\n", b""):
                idx += 1
            continue
        num = b""
        while data[idx:idx + 1].isdigit():
            num += data[idx:idx + 1]
            idx += 1
        vals.append(int(num))
    w, h, _ = vals
    idx += 1
    pix = data[idx:idx + w * h * 3]
    raw = b"".join(b"\x00" + pix[y * w * 3:(y + 1) * w * 3] for y in range(h))
    png = (b"\x89PNG\r\n\x1a\n" +
           chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
           chunk(b"IDAT", zlib.compress(raw, 9)) +
           chunk(b"IEND", b""))
    open(dst, "wb").write(png)
    print(f"{dst}: {w}x{h}")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
