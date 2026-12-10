"""Send a command to the running Linux 0.01 shell over the QEMU serial TCP port."""
import socket
import sys
import time

HOST, PORT = "127.0.0.1", 4444


def drain(s, idle=1.5, max_wait=30.0):
    out = b""
    end = time.time() + max_wait
    s.settimeout(idle)
    while time.time() < end:
        try:
            d = s.recv(65536)
            if not d:
                break
            out += d
            end = time.time() + max_wait
        except socket.timeout:
            break
    return out


def main():
    command = " ".join(sys.argv[1:])
    s = socket.create_connection((HOST, PORT), timeout=10)
    drain(s, idle=0.3, max_wait=2.0)
    s.sendall((command + "\n").encode("latin-1"))
    time.sleep(0.2)
    out = drain(s)
    sys.stdout.write(out.decode("latin-1", errors="replace"))
    s.close()


if __name__ == "__main__":
    main()
