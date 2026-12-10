"""Drive the Linux 0.01 QEMU instance through its HMP monitor.

Usage:
  python scripts/qemu01.py screen
  python scripts/qemu01.py regs
  python scripts/qemu01.py xp 0xb8000 64
  python scripts/qemu01.py type "ls -l"
  python scripts/qemu01.py key ret
"""
import re
import socket
import sys
import time

HOST, PORT = "127.0.0.1", 5555

KEYMAP = {
    "\n": "ret", " ": "spc", "/": "slash", ".": "dot", "-": "minus",
    "_": "shift-minus", ":": "shift-semicolon", ";": "semicolon",
    ",": "comma", "=": "equal", "*": "shift-8", "?": "shift-slash",
    "|": "shift-backslash", "<": "shift-comma", ">": "shift-dot",
    "(": "shift-9", ")": "shift-0", '"': "shift-apostrophe",
    "'": "apostrophe", "\\": "backslash", "`": "grave_accent",
    "~": "shift-grave_accent", "$": "shift-4", "#": "shift-3",
    "!": "shift-1", "&": "shift-7", "%": "shift-5", "@": "shift-2",
    "^": "shift-6", "+": "shift-equal", "[": "bracket_left",
    "]": "bracket_right", "{": "shift-bracket_left",
    "}": "shift-bracket_right",
}


class Monitor:
    def __init__(self, host=HOST, port=PORT):
        self.s = socket.create_connection((host, port), timeout=10)
        self.s.settimeout(0.5)
        self._drain(1.0)

    def _drain(self, seconds):
        end = time.time() + seconds
        while time.time() < end:
            try:
                self.s.recv(65536)
            except socket.timeout:
                pass

    def cmd(self, command, wait=8.0):
        self.s.sendall((command + "\n").encode())
        end = time.time() + wait
        out = b""
        while time.time() < end:
            try:
                d = self.s.recv(65536)
                if not d:
                    break
                out += d
                if out.rstrip(b" \r\n").endswith(b"(qemu)"):
                    break
            except socket.timeout:
                continue
        return out.decode("latin-1", errors="replace")

    def close(self):
        self.s.close()


def parse_xp(text):
    data = []
    for line in text.splitlines():
        m = re.match(r"^[0-9a-fA-F]+: (.*)$", line.strip())
        if m:
            for token in m.group(1).split():
                token = token.strip()
                if token.startswith("0x"):
                    data.append(int(token, 16))
                elif re.fullmatch(r"[0-9a-fA-F]{2}", token):
                    data.append(int(token, 16))
    return data


def screen(mon):
    raw = parse_xp(mon.cmd("xp /4000xb 0xb8000"))
    chars = [raw[i] if i < len(raw) else 32 for i in range(0, len(raw), 2)]
    lines = []
    for row in range(25):
        line = "".join(chr(c) if 32 <= c < 127 else " "
                       for c in chars[row * 80:(row + 1) * 80])
        lines.append(line.rstrip())
    return "\n".join(lines)


def sendkey(mon, keys):
    mon.cmd("sendkey " + keys, wait=0.2)


def type_text(mon, text):
    for ch in text:
        if ch in KEYMAP:
            keys = KEYMAP[ch]
        elif ch.isalpha():
            keys = ch.lower() if ch.islower() else "shift-" + ch.lower()
        elif ch.isdigit():
            keys = ch
        else:
            raise ValueError(f"no key mapping for {ch!r}")
        sendkey(mon, keys)


def main():
    cmd = sys.argv[1]
    mon = Monitor()
    try:
        if cmd == "screen":
            print(screen(mon))
        elif cmd == "regs":
            print(mon.cmd("info registers", wait=1.0))
        elif cmd == "xp":
            addr = int(sys.argv[2], 0)
            count = int(sys.argv[3])
            print(mon.cmd(f"xp /{count}xb {addr:#x}", wait=1.5))
        elif cmd == "mon":
            print(mon.cmd(" ".join(sys.argv[2:]), wait=1.0))
        elif cmd == "key":
            sendkey(mon, sys.argv[2])
        elif cmd == "type":
            type_text(mon, sys.argv[2])
        else:
            raise SystemExit(__doc__)
    finally:
        mon.close()


if __name__ == "__main__":
    main()
