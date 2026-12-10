"""Host-side SLIP peer for the Linux 0.01 guest.

Connects to the QEMU COM2 TCP chardev and answers ICMP echo, UDP echo and a
tiny TCP echo service. Addresses: peer 10.0.0.2, guest 10.0.0.1.

Usage: python scripts/slip_peer.py [host] [port]
"""
import socket
import struct
import sys
import time
import urllib.request

END = 0xC0
ESC = 0xDB
ESC_END = 0xDC
ESC_ESC = 0xDD

PEER_IP = socket.inet_aton("10.0.0.2")
GUEST_IP = socket.inet_aton("10.0.0.1")

TCP_FIN, TCP_SYN, TCP_RST, TCP_PSH, TCP_ACK = 1, 2, 4, 8, 16


def checksum(data):
    if len(data) & 1:
        data += b"\0"
    s = sum(struct.unpack("!%dH" % (len(data) // 2), data))
    while s >> 16:
        s = (s & 0xFFFF) + (s >> 16)
    return (~s) & 0xFFFF


def slip_encode(payload):
    out = bytearray([END])
    for b in payload:
        if b == END:
            out += bytes([ESC, ESC_END])
        elif b == ESC:
            out += bytes([ESC, ESC_ESC])
        else:
            out.append(b)
    out.append(END)
    return bytes(out)


class SlipDecoder:
    def __init__(self):
        self.buf = bytearray()
        self.esc = False

    def feed(self, data):
        frames = []
        for b in data:
            if b == END:
                if self.buf:
                    frames.append(bytes(self.buf))
                    self.buf.clear()
            elif b == ESC:
                self.esc = True
            else:
                if self.esc:
                    if b == ESC_END:
                        b = END
                    elif b == ESC_ESC:
                        b = ESC
                    self.esc = False
                self.buf.append(b)
        return frames


def ip_packet(src, dst, proto, payload, ident=0):
    hdr = struct.pack("!BBHHHBBH4s4s", 0x45, 0, 20 + len(payload), ident, 0,
                      64, proto, 0, src, dst)
    hdr = hdr[:10] + struct.pack("!H", checksum(hdr)) + hdr[12:]
    return hdr + payload


def parse_ip(pkt):
    if len(pkt) < 20 or (pkt[0] >> 4) != 4:
        return None
    ihl = (pkt[0] & 0x0F) * 4
    total = struct.unpack("!H", pkt[2:4])[0]
    if ihl < 20 or total > len(pkt) or checksum(pkt[:ihl]) != 0:
        return None
    return {"src": pkt[12:16], "dst": pkt[16:20], "proto": pkt[9],
            "payload": pkt[ihl:total]}


def log(msg):
    print(f"{time.strftime('%H:%M:%S')} {msg}", flush=True)


class Peer:
    def __init__(self, sock):
        self.sock = sock
        self.ident = 0
        self.tcp_conn = None

    def send(self, pkt):
        enc = slip_encode(pkt)
        # The emulated 16550 FIFO is small; pace the bytes so the guest's
        # interrupt handler can drain it without overruns.
        for i in range(0, len(enc), 4):
            self.sock.sendall(enc[i:i + 4])
            time.sleep(0.002)
        log(f"sent ip proto={pkt[9]} len={len(pkt)}")

    def reply(self, req, proto, payload):
        self.ident = (self.ident + 1) & 0xFFFF
        self.send(ip_packet(PEER_IP, req["src"], proto, payload, self.ident))

    def handle_icmp(self, req):
        p = req["payload"]
        if len(p) < 8 or p[0] != 8:
            return
        body = bytes([0, 0, 0, 0]) + p[4:]
        cs = checksum(body)
        body = body[:2] + struct.pack("!H", cs) + body[4:]
        self.reply(req, 1, body)
        log(f"icmp echo reply seq={struct.unpack('!H', p[6:8])[0]}")

    def handle_udp(self, req):
        p = req["payload"]
        if len(p) < 8:
            return
        sport, dport, length, _ = struct.unpack("!HHHH", p[:8])
        data = p[8:length]
        hdr = struct.pack("!HHHH", dport, sport, 8 + len(data), 0)
        self.reply(req, 17, hdr + data)
        log(f"udp echo {sport}->{dport} {len(data)} bytes")

    def send_tcp(self, dport, sport, seq, ack, flags, data=b""):
        hdr = struct.pack("!HHIIBBHHH", sport, dport, seq, ack, 5 << 4,
                          flags, 2048, 0, 0)
        pseudo = PEER_IP + GUEST_IP + bytes([0, 6]) + struct.pack(
            "!H", len(hdr) + len(data))
        cs = checksum(pseudo + hdr + data)
        hdr = hdr[:16] + struct.pack("!H", cs) + hdr[18:]
        self.send(ip_packet(PEER_IP, GUEST_IP, 6, hdr + data, self.ident))
        self.ident = (self.ident + 1) & 0xFFFF
        log(f"send tcp seq={seq} ack={ack} flags={flags:#x} data={len(data)}")

    def handle_tcp(self, req):
        p = req["payload"]
        if len(p) < 20:
            return
        sport, dport, seq, ack, off, flags, win, _, _ = struct.unpack(
            "!HHIIBBHHH", p[:20])
        data = p[(off >> 4) * 4:]
        log(f"tcp {sport}->{dport} flags={flags:#x} seq={seq} ack={ack} "
            f"len={len(data)}")
        if flags & TCP_SYN:
            self.tcp_conn = {"seq": 1001, "client": seq + 1,
                             "http": dport == 80, "req": b""}
            self.send_tcp(sport, dport, 1000, seq + 1, TCP_SYN | TCP_ACK)
        elif data and self.tcp_conn:
            conn = self.tcp_conn
            conn["client"] = seq + len(data)
            if conn["http"]:
                conn["req"] += data
                if b"\r\n" in conn["req"]:
                    self.serve_http(sport, dport, conn)
            else:
                self.send_tcp(sport, dport, conn["seq"], seq + len(data),
                              TCP_ACK)
                self.send_tcp(sport, dport, conn["seq"], seq + len(data),
                              TCP_PSH | TCP_ACK, data)
                conn["seq"] += len(data)
                log(f"tcp echo {len(data)} bytes")
        elif flags & TCP_FIN and self.tcp_conn:
            self.send_tcp(sport, dport, self.tcp_conn["seq"], seq + 1,
                          TCP_FIN | TCP_ACK)
            self.tcp_conn = None

    def serve_http(self, sport, dport, conn):
        line = conn["req"].split(b"\r\n", 1)[0].decode("latin-1", "replace")
        parts = line.split()
        url = parts[1] if len(parts) > 1 else ""
        log(f"http proxy: {url}")
        try:
            req = urllib.request.Request(
                url, headers={"User-Agent": "Linux-0.01-Retro/1.0"})
            with urllib.request.urlopen(req, timeout=20) as r:
                body = r.read(12000)
                status = f"HTTP/1.0 {r.status} {r.reason}\r\n"
                ctype = r.headers.get("Content-Type", "text/html")
        except Exception as exc:  # noqa: BLE001 - report any fetch error
            body = (f"<h1>Proxy error</h1><p>{exc}</p>").encode()
            status = "HTTP/1.0 502 Bad Gateway\r\n"
            ctype = "text/html"
        head = (status + f"Content-Type: {ctype}\r\n\r\n").encode(
            "latin-1", "replace")
        data = head + body
        log(f"http proxy: sending {len(data)} bytes")
        for i in range(0, len(data), 512):
            chunk = data[i:i + 512]
            self.send_tcp(sport, dport, conn["seq"], conn["client"],
                          TCP_PSH | TCP_ACK, chunk)
            conn["seq"] += len(chunk)
            time.sleep(0.02)
        self.send_tcp(sport, dport, conn["seq"], conn["client"],
                      TCP_FIN | TCP_ACK)
        conn["seq"] += 1


def main():
    host = sys.argv[1] if len(sys.argv) > 1 else "127.0.0.1"
    port = int(sys.argv[2]) if len(sys.argv) > 2 else 4445
    sock = socket.create_connection((host, port), timeout=30)
    sock.settimeout(None)
    log(f"SLIP peer connected to {host}:{port}")
    dec = SlipDecoder()
    peer = Peer(sock)
    try:
        while True:
            data = sock.recv(4096)
            if not data:
                break
            for frame in dec.feed(data):
                req = parse_ip(frame)
                if not req:
                    continue
                if req["proto"] == 1:
                    peer.handle_icmp(req)
                elif req["proto"] == 17:
                    peer.handle_udp(req)
                elif req["proto"] == 6:
                    peer.handle_tcp(req)
    finally:
        sock.close()
        log("SLIP peer stopped")


if __name__ == "__main__":
    main()
