"""Build the Linux 0.01 Retro root disk from the pristine hd_oldlinux image.

Injects /etc, /dev nodes, documentation and the freestanding userland
binaries compiled from ../userland.
"""
import os
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from minixfs import MinixFS

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BASE = os.path.join(ROOT, "src", "oldlinux", "hd_oldlinux.img")
OUT = os.path.join(ROOT, "distro", "hd_oldlinux.img")
BINDIR = os.path.join(ROOT, "distro", "bin")
SHAREDIR = os.path.join(ROOT, "distro", "share")

MOTD = """Welcome to Linux 0.01 Retro!

  kernel  : Linux 0.01 (1991), built for this distribution
  userland: historic Minix-root tools plus custom ELF programs
  root fs : Minix v1 on /dev/hd1

Try: ls /bin, grep -n root /etc/passwd, hello
"""

PROFILE = """printf '\\033[2J\\033[H'
PATH=/bin:/usr/bin
PS1='retro# '
export PATH PS1
if [ -f /etc/motd ]; then
	cat /etc/motd
fi
"""

PASSWD = "root::0:0:root:/root:/bin/sh\n"
GROUP = "root::0:\n"
HOSTNAME = "retro\n"

FILES = {
    "/etc/motd": MOTD,
    "/etc/profile": PROFILE,
    "/etc/passwd": PASSWD,
    "/etc/group": GROUP,
    "/etc/hostname": HOSTNAME,
    "/etc/rc": "# local startup commands can be added here\n",
    "/root/.bashrc": "if [ -f /etc/profile ]; then . /etc/profile; fi\n",
    "/doc/README": MOTD,
}

DIRS = ["/etc", "/tmp", "/var", "/usr", "/usr/bin", "/usr/local", "/share"]

DEVICES = [
    ("/dev/tty1", 4, 1, False),
    ("/dev/tty2", 4, 2, False),
    ("/dev/console", 5, 0, False),
    ("/dev/null", 1, 3, False),
    ("/dev/zero", 1, 5, False),
    ("/dev/full", 1, 7, False),
    ("/dev/hd0", 3, 0, True),
    ("/dev/hd1", 3, 1, True),
    ("/dev/hd2", 3, 2, True),
    ("/dev/hd3", 3, 3, True),
    ("/dev/fd0", 2, 0, True),
    ("/dev/fd1", 2, 1, True),
    ("/dev/vga", 10, 0, False),
    ("/dev/dsp", 11, 0, False),
]


def main():
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    shutil.copyfile(BASE, OUT)
    fs = MinixFS(OUT)

    for d in DIRS:
        if not fs.path(d):
            fs.mkdir(d)
            print(f"mkdir {d}")

    for path, text in FILES.items():
        if fs.path(path):
            print(f"skip  {path} (exists)")
            continue
        parent = os.path.dirname(path).replace("\\", "/")
        if parent and not fs.path(parent):
            fs.mkdir(parent)
        fs.create_file(path, text.encode(), mode=0o100644)
        print(f"file  {path}")

    for path, major, minor, block in DEVICES:
        if fs.path(path):
            print(f"skip  {path} (exists)")
            continue
        fs.create_device(path, major, minor, block=block)
        print(f"dev   {path} ({major},{minor})")

    if os.path.isdir(BINDIR):
        for name in sorted(os.listdir(BINDIR)):
            src = os.path.join(BINDIR, name)
            if not os.path.isfile(src):
                continue
            dst = "/bin/" + name
            if fs.path(dst):
                print(f"skip  {dst} (exists)")
                continue
            with open(src, "rb") as f:
                data = f.read()
            fs.create_file(dst, data, mode=0o100755)
            print(f"bin   {dst} ({len(data)} bytes)")

    if os.path.isdir(SHAREDIR):
        for name in sorted(os.listdir(SHAREDIR)):
            src = os.path.join(SHAREDIR, name)
            if not os.path.isfile(src):
                continue
            dst = "/share/" + name
            if fs.path(dst):
                print(f"skip  {dst} (exists)")
                continue
            with open(src, "rb") as f:
                data = f.read()
            fs.create_file(dst, data, mode=0o100644)
            print(f"share {dst} ({len(data)} bytes)")

    fs.f.seek(0)
    fs.f.flush()
    print(f"\nwrote {OUT}")


if __name__ == "__main__":
    main()
