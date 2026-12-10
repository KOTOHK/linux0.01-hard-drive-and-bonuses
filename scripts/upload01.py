"""Upload a file to the running Linux 0.01 guest over its serial console.

Uses base64 (present in the guest) and sends it in short lines that fit the
0.01 tty canonical buffer.
"""
import base64
import hashlib
import socket
import sys
import time

HOST, PORT = "127.0.0.1", 4444
CHUNK = 512


class Serial:
    def __init__(self):
        self.s = socket.create_connection((HOST, PORT), timeout=10)
        self.s.settimeout(0.3)

    def drain(self, idle=0.3):
        out = b""
        while True:
            try:
                d = self.s.recv(65536)
                if not d:
                    break
                out += d
            except socket.timeout:
                if idle:
                    break
                continue
        return out

    def read_until(self, marker, timeout=60.0):
        out = b""
        end = time.time() + timeout
        while time.time() < end:
            try:
                out += self.s.recv(65536)
            except socket.timeout:
                continue
            if marker in out:
                return out
        raise TimeoutError(f"marker {marker!r} not seen; tail={out[-200:]!r}")

    def line(self, cmd, timeout=60.0):
        self.s.sendall((cmd + "\n").encode("latin-1"))
        return self.read_until(b"# ", timeout)


def main():
    local, remote = sys.argv[1], sys.argv[2]
    data = open(local, "rb").read()
    b64 = base64.b64encode(data).decode()
    ser = Serial()
    ser.drain()
    ser.line("stty onlcr")
    ser.line("rm -f /tmp/upload.b64")
    for i in range(0, len(b64), CHUNK):
        chunk = b64[i:i + CHUNK]
        ser.line(f"echo -n '{chunk}' >> /tmp/upload.b64")
        print(f"\rchunk {i // CHUNK + 1}/{(len(b64) + CHUNK - 1) // CHUNK}",
              end="", flush=True)
    md5 = hashlib.md5(data).hexdigest()
    out = ser.line(f"base64 -d /tmp/upload.b64 > {remote}; chmod 755 {remote}; "
                   f"rm -f /tmp/upload.b64; md5sum {remote}", timeout=30)
    print("\n" + out.decode("latin-1", errors="replace"))
    if md5 not in out.decode("latin-1", errors="replace"):
        raise SystemExit(f"checksum mismatch: expected {md5}")
    print("upload OK")


if __name__ == "__main__":
    main()
