/*
 * net - minimal SLIP + IPv4 + ICMP + UDP + TCP for Linux 0.01.
 *
 * The SLIP link lives on /dev/tty2 (COM2). A host-side peer
 * (scripts/slip_peer.py) provides the other end of the point-to-point link.
 */
#include "lib01.h"

#define TCGETS 0x5401
#define TCSETS 0x5402
#define ICANON 0000002
#define ECHO   0000010
#define ISIG   0000001
#define VMIN   6
#define VTIME  5

#define SLIP_END 0xC0
#define SLIP_ESC 0xDB
#define SLIP_ESC_END 0xDC
#define SLIP_ESC_ESC 0xDD

#define PROTO_ICMP 1
#define PROTO_TCP  6
#define PROTO_UDP  17

#define TCP_FIN 0x01
#define TCP_SYN 0x02
#define TCP_RST 0x04
#define TCP_PSH 0x08
#define TCP_ACK 0x10

struct termios01 {
	unsigned long c_iflag;
	unsigned long c_oflag;
	unsigned long c_cflag;
	unsigned long c_lflag;
	unsigned char c_line;
	unsigned char c_cc[17];
};

static const unsigned char my_ip[4] = {10, 0, 0, 1};
static const unsigned char peer_ip[4] = {10, 0, 0, 2};

static int slip_fd = -1;
static struct termios01 orig_t;
static int raw_active;
static unsigned char tx[1600];
static unsigned char rx[1600];
static int rx_len;
static int rx_esc;
static unsigned short ip_id = 1;

static void print(const char *s);
static void print_num(unsigned long v);

/* ------------------------------------------------------------------ */
static int ioctl3(int fd, int cmd, void *arg)
{
	return syscall3(54, fd, cmd, (int) arg);
}

static void raw_on(void)
{
	struct termios01 t;

	if (ioctl3(slip_fd, TCGETS, &orig_t) < 0)
		return;
	t = orig_t;
	t.c_iflag = 0;
	t.c_oflag = 0;
	t.c_lflag &= ~(ICANON | ECHO);
	t.c_cc[VMIN] = 0;
	t.c_cc[VTIME] = 1;
	if (ioctl3(slip_fd, TCSETS, &t) == 0)
		raw_active = 1;
}

static void raw_off(void)
{
	if (raw_active)
		ioctl3(slip_fd, TCSETS, &orig_t);
	raw_active = 0;
}

static void put16(unsigned char *p, int v)
{
	p[0] = (v >> 8) & 0xff;
	p[1] = v & 0xff;
}

static int get16(const unsigned char *p)
{
	return (p[0] << 8) | p[1];
}

static void put32(unsigned char *p, unsigned int v)
{
	p[0] = (v >> 24) & 0xff;
	p[1] = (v >> 16) & 0xff;
	p[2] = (v >> 8) & 0xff;
	p[3] = v & 0xff;
}

static unsigned int get32(const unsigned char *p)
{
	return ((unsigned int) p[0] << 24) | ((unsigned int) p[1] << 16) |
	       ((unsigned int) p[2] << 8) | p[3];
}

static unsigned short checksum(const unsigned char *p, int len,
			       unsigned long sum)
{
	while (len > 1) {
		sum += get16(p);
		p += 2;
		len -= 2;
	}
	if (len)
		sum += (unsigned long) p[0] << 8;
	while (sum >> 16)
		sum = (sum & 0xffff) + (sum >> 16);
	return ~sum & 0xffff;
}

static void print(const char *s)
{
	write(1, s, strlen(s));
}

static void print_num(unsigned long v)
{
	char b[12];
	int n = 0, i;
	if (!v) {
		write(1, "0", 1);
		return;
	}
	while (v) {
		b[n++] = '0' + v % 10;
		v /= 10;
	}
	for (i = n - 1; i >= 0; i--)
		write(1, &b[i], 1);
}

static void print_ip(const unsigned char *ip)
{
	int i;
	for (i = 0; i < 4; i++) {
		print_num(ip[i]);
		if (i != 3)
			write(1, ".", 1);
	}
}

/* ------------------------------------------------------------------ */
/* SLIP                                                                */
/* ------------------------------------------------------------------ */
static int slip_send(const unsigned char *data, int len)
{
	unsigned char c;
	int i;

	c = SLIP_END;
	if (write(slip_fd, &c, 1) != 1)
		return -1;
	for (i = 0; i < len; i++) {
		c = data[i];
		if (c == SLIP_END) {
			unsigned char e[2] = {SLIP_ESC, SLIP_ESC_END};
			if (write(slip_fd, e, 2) != 2)
				return -1;
		} else if (c == SLIP_ESC) {
			unsigned char e[2] = {SLIP_ESC, SLIP_ESC_ESC};
			if (write(slip_fd, e, 2) != 2)
				return -1;
		} else if (write(slip_fd, &c, 1) != 1)
			return -1;
	}
	c = SLIP_END;
	return write(slip_fd, &c, 1) == 1 ? len : -1;
}

/*
 * Read one SLIP frame. Returns the frame length, or -1 after timeout
 * seconds (using the time() syscall).
 */
static int slip_recv(int timeout)
{
	unsigned char c;
	long start = syscall1(13, 0);

	for (;;) {
		int n = read(slip_fd, &c, 1);
		if (n == 1) {
			if (c == SLIP_END) {
				if (rx_len) {
					int len = rx_len;
					rx_len = 0;
					return len;
				}
			} else if (c == SLIP_ESC) {
				rx_esc = 1;
			} else {
				if (rx_esc) {
					if (c == SLIP_ESC_END)
						c = SLIP_END;
					else if (c == SLIP_ESC_ESC)
						c = SLIP_ESC;
					rx_esc = 0;
				}
				if (rx_len < (int) sizeof(rx))
					rx[rx_len++] = c;
			}
		}
		if (timeout >= 0 && syscall1(13, 0) - start >= timeout)
			return -1;
	}
}

/* ------------------------------------------------------------------ */
/* IPv4                                                                */
/* ------------------------------------------------------------------ */
static int ip_send(int proto, const unsigned char *payload, int len,
		   const unsigned char *dst)
{
	int total = 20 + len;

	tx[0] = 0x45;
	tx[1] = 0;
	put16(tx + 2, total);
	put16(tx + 4, ip_id++);
	put16(tx + 6, 0);
	tx[8] = 64;
	tx[9] = proto;
	put16(tx + 10, 0);
	tx[12] = my_ip[0]; tx[13] = my_ip[1];
	tx[14] = my_ip[2]; tx[15] = my_ip[3];
	tx[16] = dst[0]; tx[17] = dst[1];
	tx[18] = dst[2]; tx[19] = dst[3];
	{
		int i;
		for (i = 0; i < len; i++)
			tx[20 + i] = payload[i];
	}
	put16(tx + 10, checksum(tx, 20, 0));
	return slip_send(tx, total);
}

/*
 * Receive an IPv4 packet of the wanted protocol from peer_ip.
 * Returns the payload length, payload in rx+20 (after parsing).
 */
static int ip_recv(int proto, int timeout)
{
	int n, ihl, total, i;

	do {
		n = slip_recv(timeout);
		if (n < 20)
			continue;
		if ((rx[0] >> 4) != 4)
			continue;
		ihl = (rx[0] & 0x0f) * 4;
		total = get16(rx + 2);
		if (ihl < 20 || total > n || checksum(rx, ihl, 0) != 0)
			continue;
		if (rx[9] != proto)
			continue;
		if (rx[12] != peer_ip[0] || rx[13] != peer_ip[1] ||
		    rx[14] != peer_ip[2] || rx[15] != peer_ip[3])
			continue;
		for (i = 0; i < total - ihl; i++)
			rx[20 + i] = rx[ihl + i];
		return total - ihl;
	} while (timeout < 0 || n >= 0);
	return -1;
}

/* ------------------------------------------------------------------ */
/* ICMP ping                                                           */
/* ------------------------------------------------------------------ */
static int do_ping(void)
{
	int seq, ok;

	for (seq = 1; seq <= 4; seq++) {
		unsigned char *p = tx + 20;
		int len = 8 + 8;

		p[0] = 8; p[1] = 0; put16(p + 2, 0);
		put16(p + 4, 0x1234); put16(p + 6, seq);
		{
			int i;
			for (i = 0; i < 8; i++)
				p[8 + i] = 'a' + i;
		}
		put16(p + 2, checksum(p, len, 0));
		ok = 0;
		for (int tries = 0; tries < 3 && !ok; tries++) {
			ip_send(PROTO_ICMP, p, len, peer_ip);
			if (ip_recv(PROTO_ICMP, 1) >= 8) {
				if (rx[20] == 0 && get16(rx + 26) == seq) {
					print("ping: reply seq=");
					print_num(seq);
					print(" from ");
					print_ip(peer_ip);
					print("\r\n");
					ok = 1;
				}
			}
		}
		if (!ok) {
			print("ping: timeout seq=");
			print_num(seq);
			print("\r\n");
		}
	}
	return 0;
}

/* ------------------------------------------------------------------ */
/* UDP                                                                 */
/* ------------------------------------------------------------------ */
static int do_udp(const char *msg)
{
	unsigned char *p = tx + 20;
	int len = strlen(msg);
	int i, total = 8 + len;

	put16(p, 40001);
	put16(p + 2, 7);
	put16(p + 4, total);
	put16(p + 6, 0);
	for (i = 0; i < len; i++)
		p[8 + i] = msg[i];
	ip_send(PROTO_UDP, p, total, peer_ip);
	if (ip_recv(PROTO_UDP, 5) >= 8) {
		int n = get16(rx + 24) - 8;
		print("udp: reply from port ");
		print_num(get16(rx + 22));
		print(": ");
		write(1, rx + 28, n);
		print("\r\n");
		return 0;
	}
	print("udp: timeout\r\n");
	return 1;
}

/* ------------------------------------------------------------------ */
/* TCP                                                                 */
/* ------------------------------------------------------------------ */
static unsigned int my_seq = 0x40001000;
static unsigned int srv_seq;
static unsigned short tcp_lport = 40000;
static unsigned short tcp_rport = 7;

struct tcpseg {
	int flags;
	unsigned int seq, ack;
	int len;
	unsigned char data[512];
};

static int tcp_send(int flags, unsigned int seq, unsigned int ack,
		    const unsigned char *data, int len)
{
	unsigned char *p = tx + 20;
	int total = 20 + len;
	unsigned long sum = 0;
	int i;

	put16(p, tcp_lport);
	put16(p + 2, tcp_rport);
	put32(p + 4, seq);
	put32(p + 8, ack);
	p[12] = 5 << 4;
	p[13] = flags;
	put16(p + 14, 2048);
	put16(p + 16, 0);
	put16(p + 18, 0);
	for (i = 0; i < len; i++)
		p[20 + i] = data[i];
	sum += get16(my_ip) + get16(my_ip + 2);
	sum += get16(peer_ip) + get16(peer_ip + 2);
	sum += PROTO_TCP;
	sum += total;
	put16(p + 16, checksum(p, total, sum));
	return ip_send(PROTO_TCP, p, total, peer_ip);
}

static int tcp_wait(struct tcpseg *seg, int timeout)
{
	int n = ip_recv(PROTO_TCP, timeout);
	int off;

	if (n < 20)
		return -1;
	if (get16(rx + 20) != tcp_rport || get16(rx + 22) != tcp_lport)
		return -1;
	seg->seq = get32(rx + 24);
	seg->ack = get32(rx + 28);
	off = (rx[32] >> 4) * 4;
	seg->flags = rx[33];
	seg->len = n - off;
	{
		int i;
		for (i = 0; i < seg->len && i < (int) sizeof(seg->data); i++)
			seg->data[i] = rx[20 + off + i];
	}
	return 0;
}

static int do_tcp(const char *msg)
{
	struct tcpseg seg;
	int len = strlen(msg);

	print("tcp: connecting...\r\n");
	tcp_send(TCP_SYN, my_seq, 0, 0, 0);
	if (tcp_wait(&seg, 5) < 0 || !(seg.flags & TCP_SYN) ||
	    !(seg.flags & TCP_ACK) || seg.ack != my_seq + 1) {
		print("tcp: no SYN-ACK\r\n");
		return 1;
	}
	srv_seq = seg.seq;
	my_seq++;
	tcp_send(TCP_ACK, my_seq, srv_seq + 1, 0, 0);

	tcp_send(TCP_PSH | TCP_ACK, my_seq, srv_seq + 1,
		 (const unsigned char *) msg, len);
	my_seq += len;

	for (int tries = 0; tries < 4; tries++) {
		if (tcp_wait(&seg, 5) < 0)
			break;
		if (!(seg.flags & TCP_PSH))
			continue;
		print("tcp: echo: ");
		write(1, seg.data, seg.len < 512 ? seg.len : 512);
		print("\r\n");
		srv_seq = seg.seq + seg.len;
		tcp_send(TCP_ACK, my_seq, srv_seq, 0, 0);
		tcp_send(TCP_FIN | TCP_ACK, my_seq, srv_seq, 0, 0);
		return 0;
	}
	print("tcp: no echo data\r\n");
	return 1;
}

/* ------------------------------------------------------------------ */
/* HTTP client + tiny HTML renderer                                    */
/* ------------------------------------------------------------------ */
static unsigned char page[16384];

static int lower(int c)
{
	return (c >= 'A' && c <= 'Z') ? c + 32 : c;
}

static void append_str(char *dst, int *pos, const char *s)
{
	while (*s)
		dst[(*pos)++] = *s++;
	dst[*pos] = 0;
}

static void emit_char(int *col, int *lastspace, char c)
{
	write(1, &c, 1);
	(*col)++;
	*lastspace = 0;
	if (*col >= 78) {
		write(1, "\r\n", 2);
		*col = 0;
	}
}

static void line_break(int *col, int *lastspace)
{
	if (*col) {
		write(1, "\r\n", 2);
		*col = 0;
	}
	*lastspace = 1;
}

static int decode_entity(const unsigned char *s, int n, int *skip)
{
	if (n >= 5 && s[1] == 'a' && s[2] == 'm' && s[3] == 'p' && s[4] == ';') {
		*skip = 5; return '&';
	}
	if (n >= 4 && s[1] == 'l' && s[2] == 't' && s[3] == ';') {
		*skip = 4; return '<';
	}
	if (n >= 4 && s[1] == 'g' && s[2] == 't' && s[3] == ';') {
		*skip = 4; return '>';
	}
	if (n >= 6 && s[1] == 'q' && s[2] == 'u' && s[3] == 'o' &&
	    s[4] == 't' && s[5] == ';') {
		*skip = 6; return '"';
	}
	if (n >= 6 && s[1] == 'n' && s[2] == 'b' && s[3] == 's' &&
	    s[4] == 'p' && s[5] == ';') {
		*skip = 6; return ' ';
	}
	if (n >= 5 && s[1] == '#' && s[2] == '3' && s[3] == '9' && s[4] == ';') {
		*skip = 5; return '\'';
	}
	return 0;
}

static void render_html(const unsigned char *s, int n)
{
	int i = 0, col = 0, lastspace = 1;
	char skip_tag[9];

	skip_tag[0] = 0;
	while (i < n) {
		unsigned char c = s[i];
		if (skip_tag[0] && c != '<') {
			i++;
			continue;
		}
		if (c == '<') {
			char tag[9];
			int closing = 0;
			int j = i + 1, k = 0;
			if (j < n && s[j] == '/') {
				closing = 1;
				j++;
			}
			while (j < n && s[j] != '>') {
				if (k < 8)
					tag[k++] = lower(s[j]);
				j++;
			}
			tag[k] = 0;
			i = (j < n) ? j + 1 : n;
			if (skip_tag[0]) {
				if (closing && !strcmp(tag, skip_tag))
					skip_tag[0] = 0;
				continue;
			}
			if (!closing && (!strcmp(tag, "head") ||
					 !strcmp(tag, "style") ||
					 !strcmp(tag, "script"))) {
				int m = 0;
				while (tag[m] && m < 8) {
					skip_tag[m] = tag[m];
					m++;
				}
				skip_tag[m] = 0;
				continue;
			}
			if (starts_with(tag, "p") || starts_with(tag, "br") ||
			    starts_with(tag, "h") || starts_with(tag, "li") ||
			    starts_with(tag, "tr") || starts_with(tag, "div") ||
			    starts_with(tag, "title"))
				line_break(&col, &lastspace);
			continue;
		}
		if (c == '&') {
			int skip = 0;
			int e = decode_entity(s + i, n - i, &skip);
			if (e) {
				emit_char(&col, &lastspace, e);
				i += skip;
				continue;
			}
		}
		if (c == '\n' || c == '\r' || c == ' ' || c == '\t') {
			if (col && !lastspace)
				emit_char(&col, &lastspace, ' ');
			lastspace = 1;
			i++;
			continue;
		}
		emit_char(&col, &lastspace, c);
		i++;
	}
	if (col)
		write(1, "\r\n", 2);
}

static int do_web(const char *url)
{
	struct tcpseg seg;
	char req[320];
	int pos = 0, plen = 0, i;
	unsigned int expected;

	tcp_lport = 40001;
	tcp_rport = 80;
	my_seq = 0x50001000;
	print("web: fetching ");
	print(url);
	print("\r\n");
	tcp_send(TCP_SYN, my_seq, 0, 0, 0);
	if (tcp_wait(&seg, 5) < 0 || !(seg.flags & TCP_SYN) ||
	    !(seg.flags & TCP_ACK) || seg.ack != my_seq + 1) {
		print("web: connect failed\r\n");
		return 1;
	}
	srv_seq = seg.seq;
	my_seq++;
	tcp_send(TCP_ACK, my_seq, srv_seq + 1, 0, 0);

	append_str(req, &pos, "GET ");
	append_str(req, &pos, url);
	append_str(req, &pos, " HTTP/1.0\r\nHost: proxy\r\n\r\n");
	tcp_send(TCP_PSH | TCP_ACK, my_seq, srv_seq + 1,
		 (const unsigned char *) req, pos);
	my_seq += pos;

	expected = srv_seq + 1;
	for (;;) {
		if (tcp_wait(&seg, 10) < 0)
			break;
		if (!(seg.flags & (TCP_PSH | TCP_FIN)))
			continue;
		if (seg.seq == expected) {
			int copy = seg.len;
			if (plen + copy > (int) sizeof(page))
				copy = sizeof(page) - plen;
			for (i = 0; i < copy; i++)
				page[plen + i] = seg.data[i];
			plen += copy;
			expected += seg.len;
		}
		tcp_send(TCP_ACK, my_seq, expected, 0, 0);
		if (seg.flags & TCP_FIN) {
			expected++;
			tcp_send(TCP_ACK, my_seq, expected, 0, 0);
			break;
		}
		if (plen >= (int) sizeof(page) - 512)
			break;
	}
	print("\r\n");
	{
		int start = 0;
		for (i = 0; i + 3 < plen; i++)
			if (page[i] == '\r' && page[i + 1] == '\n' &&
			    page[i + 2] == '\r' && page[i + 3] == '\n') {
				start = i + 4;
				break;
			}
		render_html(page + start, plen - start);
	}
	return 0;
}

/* ------------------------------------------------------------------ */
int main(int argc, char **argv)
{
	const char *cmd;
	int rc;

	if (argc < 2) {
		print("usage: net ping|udp|tcp|web [message]\r\n");
		return 2;
	}
	cmd = argv[1];
	slip_fd = open("/dev/tty2", O_RDWR, 0);
	if (slip_fd < 0) {
		print("net: cannot open /dev/tty2\r\n");
		return 1;
	}
	raw_on();
	if (!strcmp(cmd, "ping"))
		rc = do_ping();
	else if (!strcmp(cmd, "udp"))
		rc = do_udp(argc > 2 ? argv[2] : "hello udp");
	else if (!strcmp(cmd, "tcp"))
		rc = do_tcp(argc > 2 ? argv[2] : "hello tcp");
	else if (!strcmp(cmd, "web"))
		rc = do_web(argc > 2 ? argv[2] : "http://example.com/");
	else {
		print("usage: net ping|udp|tcp|web [message]\r\n");
		rc = 2;
	}
	raw_off();
	close(slip_fd);
	return rc;
}
