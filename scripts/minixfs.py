"""Minix v1 filesystem reader for the Linux 0.01 disk image.

The image is a raw disk with an MBR; the Minix partition offset is detected
from the partition table unless given explicitly. Supports 14/30-char names,
direct/indirect/double-indirect zones and log_zone_size == 0.
"""
import struct
import sys
import time
import stat

SECTOR = 512
INODE_SIZE = 32
SUPER_MAGIC_V1 = (0x137F, 0x138F)


class MinixFS:
    def __init__(self, path, part_offset=None):
        self.f = open(path, "r+b")
        self.f.seek(0)
        mbr = self.f.read(SECTOR)
        if mbr[510:512] != b"\x55\xaa":
            raise ValueError("no MBR signature")
        if part_offset is None:
            start = struct.unpack_from("<I", mbr, 446 + 8)[0]
            part_offset = start * SECTOR
        self.part = part_offset
        self.f.seek(part_offset + 1024)
        sb = self.f.read(24)
        (self.ninodes, self.nzones, self.imap_blocks, self.zmap_blocks,
         self.firstdatazone, self.log_zone_size, self.max_size, self.magic,
         self.state, self.zones) = struct.unpack("<HHHHHHIHHI", sb)
        if self.magic not in SUPER_MAGIC_V1:
            raise ValueError(f"unsupported Minix magic {self.magic:#x}")
        self.name_len = 14 if self.magic == 0x137F else 30
        self.dir_entry_size = 2 + self.name_len
        self.block_size = 1024 << self.log_zone_size
        self.inode_table_block = 2 + self.imap_blocks + self.zmap_blocks
        self.inode_table_off = self.part + self.inode_table_block * 1024

    def inode(self, n):
        if n < 1:
            return None
        self.f.seek(self.inode_table_off + (n - 1) * INODE_SIZE)
        raw = self.f.read(INODE_SIZE)
        mode, uid, size, mtime, gid, nlinks = struct.unpack("<HHIIBB", raw[:14])
        zones = struct.unpack("<9H", raw[14:32])
        return {"num": n, "mode": mode, "uid": uid, "size": size,
                "time": mtime, "gid": gid, "nlinks": nlinks,
                "zones": zones, "is_dir": (mode & 0xF000) == 0x4000,
                "is_reg": (mode & 0xF000) == 0x8000,
                "is_chr": (mode & 0xF000) == 0x2000,
                "is_blk": (mode & 0xF000) == 0x6000,
                "is_lnk": (mode & 0xF000) == 0xA000}

    def _zone(self, z):
        self.f.seek(self.part + z * self.block_size)
        return self.f.read(self.block_size)

    def _indirect(self, z):
        data = self._zone(z)
        return struct.unpack("<%dH" % (self.block_size // 2), data)

    def read_file(self, ino):
        if not ino:
            return b""
        size = ino["size"]
        if size == 0:
            return b""
        out = bytearray()
        zones = ino["zones"]
        for z in zones[:7]:
            if z:
                out += self._zone(z)
            if len(out) >= size:
                return bytes(out[:size])
        if zones[7]:
            for z in self._indirect(zones[7]):
                if not z:
                    continue
                out += self._zone(z)
                if len(out) >= size:
                    return bytes(out[:size])
        if zones[8]:
            for z1 in self._indirect(zones[8]):
                if not z1:
                    continue
                for z in self._indirect(z1):
                    if not z:
                        continue
                    out += self._zone(z)
                    if len(out) >= size:
                        return bytes(out[:size])
        return bytes(out[:size])

    def list_dir(self, ino):
        data = self.read_file(ino)
        entries = []
        for i in range(0, len(data), self.dir_entry_size):
            num, name = struct.unpack_from("<H%ds" % self.name_len, data, i)
            name = name.split(b"\0")[0]
            if num == 0:
                continue
            entries.append((num, name.decode("latin-1")))
        return entries

    def path(self, p):
        cur = self.inode(1)
        for part in [x for x in p.replace("\\", "/").split("/") if x]:
            if not cur or not cur["is_dir"]:
                return None
            found = None
            for num, name in self.list_dir(cur):
                if name == part:
                    found = num
                    break
            if found is None:
                return None
            cur = self.inode(found)
        return cur

    # ---- write support -------------------------------------------------
    def _bitmap(self, which, idx, set_to=None):
        if which == "i":
            block, bit = divmod(idx, 8192)
            block += 2
        else:
            block, bit = divmod(idx, 8192)
            block += 2 + self.imap_blocks
        off = self.part + block * 1024 + bit // 8
        mask = 1 << (bit % 8)
        self.f.seek(off)
        value = self.f.read(1)[0]
        if set_to is None:
            return bool(value & mask)
        value = (value | mask) if set_to else (value & ~mask)
        self.f.seek(off)
        self.f.write(bytes([value]))
        return bool(set_to)

    def alloc_inode(self):
        for idx in range(self.imap_blocks * 8192):
            if not self._bitmap("i", idx):
                self._bitmap("i", idx, True)
                return idx + 1
        raise RuntimeError("no free inodes")

    def alloc_zone(self):
        for idx in range(self.zmap_blocks * 8192):
            if not self._bitmap("z", idx):
                self._bitmap("z", idx, True)
                return self.firstdatazone - 1 + idx
        raise RuntimeError("no free zones")

    def _read_block(self, z):
        self.f.seek(self.part + z * self.block_size)
        return self.f.read(self.block_size)

    def _write_block(self, z, data):
        if len(data) < self.block_size:
            data = data + bytes(self.block_size - len(data))
        self.f.seek(self.part + z * self.block_size)
        self.f.write(data[:self.block_size])

    def _raw_inode(self, n):
        self.f.seek(self.inode_table_off + (n - 1) * INODE_SIZE)
        return bytearray(self.f.read(INODE_SIZE))

    def _put_inode(self, n, mode, zones, size, uid=0, gid=0, nlinks=1,
                   mtime=None):
        raw = bytearray(INODE_SIZE)
        struct.pack_into("<HHIIBB", raw, 0, mode, uid, size,
                         int(mtime if mtime is not None else time.time()),
                         gid, nlinks)
        struct.pack_into("<9H", raw, 14, *zones)
        self.f.seek(self.inode_table_off + (n - 1) * INODE_SIZE)
        self.f.write(raw)

    def _write_data(self, data):
        """Allocate zones for data, return the 9 inode zone entries."""
        zones = [0] * 9
        blocks = [data[i:i + self.block_size]
                  for i in range(0, len(data), self.block_size)] or []
        if len(blocks) > 7 + self.block_size // 2:
            raise RuntimeError("file too large for this tool")
        for i, chunk in enumerate(blocks[:7]):
            z = self.alloc_zone()
            self._write_block(z, chunk)
            zones[i] = z
        if len(blocks) > 7:
            ind = self.alloc_zone()
            table = [0] * (self.block_size // 2)
            for i, chunk in enumerate(blocks[7:], start=0):
                z = self.alloc_zone()
                self._write_block(z, chunk)
                table[i] = z
            self._write_block(ind, struct.pack("<%dH" % len(table), *table))
            zones[7] = ind
        return zones

    def _zone_for_block(self, ino, block):
        if block < 7:
            return ino["zones"][block]
        if block < 7 + self.block_size // 2:
            if not ino["zones"][7]:
                return 0
            return self._indirect(ino["zones"][7])[block - 7]
        raise RuntimeError("block out of range")

    def _set_zone_for_block(self, ino, block, zone):
        zones = list(ino["zones"])
        if block < 7:
            zones[block] = zone
        elif block < 7 + self.block_size // 2:
            if not zones[7]:
                ind = self.alloc_zone()
                self._write_block(ind, bytes(self.block_size))
                zones[7] = ind
            table = list(self._indirect(zones[7]))
            table[block - 7] = zone
            self._write_block(zones[7],
                              struct.pack("<%dH" % len(table), *table))
        else:
            raise RuntimeError("block out of range")
        self._put_inode(ino["num"], ino["mode"], zones, ino["size"],
                        ino["uid"], ino["gid"], ino["nlinks"], ino["time"])
        ino["zones"] = tuple(zones)

    def add_dir_entry(self, dir_ino, name, child):
        d = self.inode(dir_ino)
        if not d or not d["is_dir"]:
            raise ValueError("not a directory")
        data = self.read_file(d)
        esize = self.dir_entry_size
        name_b = name.encode("latin-1")[:self.name_len]
        entry = struct.pack("<H%ds" % self.name_len,
                            child, name_b.ljust(self.name_len, b"\0"))
        slot = None
        for i in range(0, len(data), esize):
            num = struct.unpack_from("<H", data, i)[0]
            if num == 0:
                slot = i
                break
        if slot is None:
            slot = len(data)
            if slot % esize:
                slot += esize - slot % esize
        block, off = divmod(slot, self.block_size)
        zone = self._zone_for_block(d, block)
        if not zone:
            zone = self.alloc_zone()
            self._write_block(zone, bytes(self.block_size))
            self._set_zone_for_block(d, block, zone)
            d = self.inode(dir_ino)
        self.f.seek(self.part + zone * self.block_size + off)
        self.f.write(entry)
        if slot + esize > d["size"]:
            self._put_inode(d["num"], d["mode"], d["zones"],
                            slot + esize, d["uid"], d["gid"],
                            d["nlinks"], d["time"])

    def _parent(self, path):
        p = path.replace("\\", "/").strip("/")
        if "/" in p:
            parent, name = p.rsplit("/", 1)
        else:
            parent, name = "", p
        d = self.path("/" + parent) if parent else self.inode(1)
        if not d or not d["is_dir"]:
            raise ValueError(f"no parent directory for {path}")
        return d, name

    def create_file(self, path, data, mode=0o100644, uid=0, gid=0):
        parent, name = self._parent(path)
        n = self.alloc_inode()
        zones = self._write_data(data)
        self._put_inode(n, mode, zones, len(data), uid, gid, 1)
        self.add_dir_entry(parent["num"], name, n)
        return n

    def mkdir(self, path, mode=0o755, uid=0, gid=0):
        if self.path(path):
            return self.path(path)["num"]
        parent, name = self._parent(path)
        n = self.alloc_inode()
        zone = self.alloc_zone()
        esize = self.dir_entry_size
        data = (struct.pack("<H%ds" % self.name_len,
                           n, b".".ljust(self.name_len, b"\0")) +
                struct.pack("<H%ds" % self.name_len,
                            parent["num"], b"..".ljust(self.name_len, b"\0")))
        self._write_block(zone, data)
        zones = [0] * 9
        zones[0] = zone
        self._put_inode(n, stat.S_IFDIR | mode, zones, 2 * esize,
                        uid, gid, 2)
        self.add_dir_entry(parent["num"], name, n)
        p = self.inode(parent["num"])
        self._put_inode(p["num"], p["mode"], p["zones"], p["size"],
                        p["uid"], p["gid"], p["nlinks"] + 1, p["time"])
        return n

    def create_device(self, path, major, minor, perm=0o666, block=False):
        parent, name = self._parent(path)
        n = self.alloc_inode()
        zones = [0] * 9
        zones[0] = (major << 8) | minor
        kind = stat.S_IFBLK if block else stat.S_IFCHR
        self._put_inode(n, kind | perm, zones, 0)
        self.add_dir_entry(parent["num"], name, n)
        return n

    def set_device(self, path, major, minor, perm=0o666):
        ino = self.path(path)
        if not ino:
            return self.create_device(path, major, minor, perm)
        if any(ino["zones"]):
            raise RuntimeError("refusing to convert an inode with data zones")
        zones = list(ino["zones"])
        zones[0] = (major << 8) | minor
        self._put_inode(ino["num"], stat.S_IFCHR | perm, zones, 0, ino["uid"],
                        ino["gid"], ino["nlinks"], ino["time"])

    def _free_zone(self, z):
        if self.firstdatazone <= z < self.nzones:
            self._bitmap("z", z - self.firstdatazone + 1, False)

    def _free_inode(self, n):
        self._bitmap("i", n - 1, False)

    def _free_zones(self, ino):
        zones = ino["zones"]
        for z in zones[:7]:
            if z:
                self._free_zone(z)
        if zones[7]:
            for z in self._indirect(zones[7]):
                if z:
                    self._free_zone(z)
            self._free_zone(zones[7])
        if zones[8]:
            for z1 in self._indirect(zones[8]):
                if not z1:
                    continue
                for z in self._indirect(z1):
                    if z:
                        self._free_zone(z)
                self._free_zone(z1)
            self._free_zone(zones[8])

    def _write_inode_at(self, ino, offset, data):
        block, off = divmod(offset, self.block_size)
        zone = self._zone_for_block(ino, block)
        if not zone:
            return -1
        self.f.seek(self.part + zone * self.block_size + off)
        self.f.write(data)
        return 0

    def _find_entry(self, path):
        parent, name = self._parent(path)
        d = self.inode(parent["num"])
        data = self.read_file(d)
        for i in range(0, len(data), self.dir_entry_size):
            num = struct.unpack_from("<H", data, i)[0]
            nm = data[i + 2:i + 2 + self.name_len].split(b"\0")[0]
            if num and nm.decode("latin-1") == name:
                return parent["num"], i, num
        return parent["num"], -1, 0

    def remove(self, path, rmdir=False):
        parent, slot, num = self._find_entry(path)
        if slot < 0:
            raise FileNotFoundError(path)
        ino = self.inode(num)
        if ino["is_dir"]:
            if not rmdir:
                raise ValueError(f"{path} is a directory (use rmdir)")
            kids = [name for _, name in self.list_dir(ino)
                    if name not in (".", "..")]
            if kids:
                raise ValueError(f"{path} is not empty")
            self._free_zones(ino)
            p = self.inode(parent)
            self._put_inode(parent, p["mode"], p["zones"], p["size"],
                            p["uid"], p["gid"], p["nlinks"] - 1, p["time"])
        elif ino["nlinks"] > 1:
            self._put_inode(num, ino["mode"], ino["zones"], ino["size"],
                            ino["uid"], ino["gid"], ino["nlinks"] - 1,
                            ino["time"])
        else:
            self._free_zones(ino)
        self._write_inode_at(self.inode(parent), slot, b"\0\0")
        if not ino["is_dir"] and ino["nlinks"] > 1:
            return
        self._free_inode(num)
        self.f.seek(self.inode_table_off + (num - 1) * INODE_SIZE)
        self.f.write(bytes(INODE_SIZE))

    def get_file(self, remote, local):
        ino = self.path(remote)
        if not ino:
            raise FileNotFoundError(remote)
        if ino["is_dir"]:
            raise ValueError(f"{remote} is a directory")
        with open(local, "wb") as f:
            f.write(self.read_file(ino))

    def put_file(self, local, remote, mode=0o644):
        with open(local, "rb") as f:
            data = f.read()
        if self.path(remote):
            self.remove(remote)
        self.create_file(remote, data, mode=stat.S_IFREG | (mode & 0o7777))

    def verify(self):
        """Structural check plus usage statistics."""
        errors = []
        used_inodes = 0
        total_bytes = 0
        for n in range(1, self.ninodes + 1):
            ino = self.inode(n)
            if ino["mode"] == 0:
                continue
            used_inodes += 1
            if not (ino["is_dir"] or ino["is_reg"] or ino["is_chr"] or
                    ino["is_blk"] or ino["is_lnk"]):
                errors.append(f"inode {n}: bad mode {ino['mode']:#o}")
            if ino["is_chr"] or ino["is_blk"]:
                continue
            for z in ino["zones"]:
                if z and not (self.firstdatazone <= z < self.nzones):
                    errors.append(f"inode {n}: zone {z} out of range")
            data = self.read_file(ino)
            if len(data) != ino["size"]:
                errors.append(f"inode {n}: size {ino['size']} but read {len(data)}")
            total_bytes += ino["size"]
            if ino["is_dir"]:
                for num, name in self.list_dir(ino):
                    if num < 1 or num > self.ninodes:
                        errors.append(f"dir {n}: bad entry {name!r} -> {num}")
                    elif self.inode(num)["mode"] == 0:
                        errors.append(f"dir {n}: dangling entry {name!r} -> {num}")
        used_inode_bits = sum(1 for i in range(self.ninodes)
                              if self._bitmap("i", i))
        used_zone_bits = sum(1 for i in range(self.nzones - self.firstdatazone + 1)
                             if self._bitmap("z", i))
        free_zones = (self.nzones - self.firstdatazone + 1) - used_zone_bits
        return {
            "errors": errors,
            "used_inodes": used_inodes,
            "inode_bits": used_inode_bits,
            "total_inodes": self.ninodes,
            "total_bytes": total_bytes,
            "used_zones": used_zone_bits,
            "free_zones": free_zones,
            "free_kb": free_zones,
        }

    def walk(self, ino=None, prefix="", max_entries=10000):
        if ino is None:
            ino = self.inode(1)
        if not ino:
            return
        if ino["is_dir"]:
            for num, name in self.list_dir(ino):
                if name in (".", ".."):
                    continue
                child = self.inode(num)
                safe = name.encode("unicode_escape").decode()
                if child and child["is_dir"]:
                    print(f"{prefix}{safe}/  ({num})")
                    self.walk(child, prefix + "  ", max_entries)
                elif child and child["is_reg"]:
                    print(f"{prefix}{safe}  ({num}, {child['size']} bytes)")
                elif child and child["is_chr"]:
                    print(f"{prefix}{safe}  (char dev {child['zones'][0]:#x})")
                elif child and child["is_blk"]:
                    print(f"{prefix}{safe}  (block dev {child['zones'][0]:#x})")
                elif child and child["is_lnk"]:
                    print(f"{prefix}{safe} -> {self.read_file(child)!r}")
                else:
                    print(f"{prefix}{safe}  (inode {num}, mode {child['mode']:#o})")
        else:
            print(f"{prefix}?  ({ino['num']})")


def type_char(ino):
    if ino["is_dir"]:
        return "d"
    if ino["is_chr"]:
        return "c"
    if ino["is_blk"]:
        return "b"
    if ino["is_lnk"]:
        return "l"
    return "-"


def cmd_info(fs):
    print(f"magic={fs.magic:#x} ninodes={fs.ninodes} zones={fs.nzones} "
          f"firstdata={fs.firstdatazone} names={fs.name_len}")
    v = fs.verify()
    print(f"inodes used={v['used_inodes']}/{v['total_inodes']} "
          f"(bitmap {v['inode_bits']})  data={v['total_bytes']} bytes  "
          f"free={v['free_kb']} KiB")
    for e in v["errors"][:20]:
        print("ERROR:", e)
    if not v["errors"]:
        print("filesystem check: OK")
    for num, name in fs.list_dir(fs.inode(1)):
        if name not in (".", ".."):
            print(f"  /{name}  ({num})")


def cmd_check(fs):
    v = fs.verify()
    for e in v["errors"][:20]:
        print("ERROR:", e)
    if v["errors"]:
        raise SystemExit(1)
    print("filesystem check: OK")


def cmd_ls(fs, path):
    ino = fs.path(path)
    if not ino:
        raise SystemExit(f"not found: {path}")
    if not ino["is_dir"]:
        print(f"{path}: {type_char(ino)} mode={ino['mode']:#o} "
              f"size={ino['size']}")
        return
    for num, name in fs.list_dir(ino):
        if name in (".", ".."):
            continue
        child = fs.inode(num)
        extra = ""
        if child and child["is_chr"]:
            extra = f"dev={child['zones'][0] >> 8},{child['zones'][0] & 0xff}"
        elif child:
            extra = f"size={child['size']}"
        print(f"{type_char(child) if child else '?'} {num:5d}  {name:14s} "
              f"{extra}")


def usage():
    print("""usage: minixfs.py IMAGE COMMAND [args]

commands:
  info                     filesystem statistics (default)
  verify                   structural check
  ls PATH                  list a directory or file
  tree [PATH]              recursive listing
  get REMOTE LOCAL         extract a file
  put LOCAL REMOTE [MODE]   insert or replace a file (MODE octal, default 644)
  rm REMOTE                delete a file
  rmdir REMOTE             delete an empty directory
  mkdir REMOTE             create a directory
  dev REMOTE MAJOR MINOR   create a character device

Stop QEMU/VMware/VirtualBox before modifying an image.""")


def main():
    if len(sys.argv) < 2:
        usage()
        return
    fs = MinixFS(sys.argv[1])
    args = sys.argv[2:]
    if not args:
        cmd_info(fs)
        return
    cmd = args[0]
    if cmd in ("--tree", "tree"):
        path = args[1] if len(args) > 1 else "/"
        fs.walk(fs.path(path))
    elif cmd == "info":
        cmd_info(fs)
    elif cmd == "verify":
        cmd_check(fs)
    elif cmd == "ls":
        cmd_ls(fs, args[1] if len(args) > 1 else "/")
    elif cmd == "get":
        fs.get_file(args[1], args[2])
        print(f"extracted {args[1]} -> {args[2]}")
    elif cmd == "put":
        mode = int(args[3], 8) if len(args) > 3 else 0o644
        fs.put_file(args[1], args[2], mode)
        print(f"inserted {args[1]} -> {args[2]} ({mode:#o})")
        cmd_check(fs)
    elif cmd == "rm":
        fs.remove(args[1])
        print(f"removed {args[1]}")
        cmd_check(fs)
    elif cmd == "rmdir":
        fs.remove(args[1], rmdir=True)
        print(f"removed directory {args[1]}")
        cmd_check(fs)
    elif cmd == "mkdir":
        fs.mkdir(args[1])
        print(f"created directory {args[1]}")
        cmd_check(fs)
    elif cmd == "dev":
        fs.create_device(args[1], int(args[2], 0), int(args[3], 0))
        print(f"created device {args[1]}")
        cmd_check(fs)
    else:
        usage()
        raise SystemExit(2)


if __name__ == "__main__":
    main()
