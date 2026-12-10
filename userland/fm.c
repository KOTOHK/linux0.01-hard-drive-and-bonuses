/*
 * fm - a small full-screen file manager / windowed UI for Linux 0.01.
 *
 * Uses the VT102 subset implemented by the 0.01 console driver and raw mode
 * via TCGETS/TCSETS. Works on both the VGA console and the serial console.
 */
#include "lib01.h"

#define TCGETS 0x5401
#define TCSETS 0x5402

#define ICANON 0000002
#define ECHO   0000010
#define ECHOE  0000020
#define ECHOK  0000040
#define ECHOCTL 0001000
#define ECHOKE 0004000
#define VMIN   6
#define VTIME  5

#define S_IFMT  0170000
#define S_IFDIR 0040000

#define KEY_UP   0x101
#define KEY_DOWN 0x102
#define KEY_PGUP 0x103
#define KEY_PGDN 0x104

#define MAX_ENTRIES 256
#define MAX_LINES   512
#define FBUF_SIZE   8192

struct termios01 {
	unsigned long c_iflag;
	unsigned long c_oflag;
	unsigned long c_cflag;
	unsigned long c_lflag;
	unsigned char c_line;
	unsigned char c_cc[17];
};

struct stat64_01 {
	unsigned short st_dev;
	unsigned char __pad0[10];
	unsigned long __st_ino;
	unsigned int st_mode;
	unsigned int st_nlink;
	unsigned long st_uid;
	unsigned long st_gid;
	unsigned short st_rdev;
	unsigned char __pad3[10];
	unsigned long long st_size __attribute__((packed));
	unsigned long st_blksize;
	unsigned long st_blocks;
	unsigned long __pad4;
	long st_atime;
	unsigned long __pad5;
	long st_mtime;
	unsigned long __pad6;
	long st_ctime;
	unsigned long __pad7;
	unsigned long long st_ino;
};

struct entry {
	char name[15];
	unsigned char type;
	unsigned long size;
};

static struct termios01 orig_t;
static int raw_active;
static char cwd[128] = "/bin";
static char message[80] = "";

static struct entry ents[MAX_ENTRIES];
static int nent, sel, top;

static char fbuf[FBUF_SIZE];
static unsigned short line_off[MAX_LINES];
static unsigned short line_len[MAX_LINES];

/* ------------------------------------------------------------------ */
/* small string helpers                                                */
/* ------------------------------------------------------------------ */
static void scopy(char *dst, const char *src, int max)
{
	int i = 0;
	while (src[i] && i < max - 1) {
		dst[i] = src[i];
		i++;
	}
	dst[i] = 0;
}

static void sappend(char *dst, const char *src, int max)
{
	int n = strlen(dst);
	scopy(dst + n, src, max - n);
}

static int lower(int c)
{
	return (c >= 'A' && c <= 'Z') ? c + 32 : c;
}

static int namecmp(const char *a, const char *b)
{
	int ca, cb;
	for (;;) {
		ca = lower((unsigned char) *a++);
		cb = lower((unsigned char) *b++);
		if (ca != cb)
			return ca - cb;
		if (!ca)
			return 0;
	}
}

/* ------------------------------------------------------------------ */
/* terminal                                                            */
/* ------------------------------------------------------------------ */
static int ioctl3(int fd, int cmd, void *arg)
{
	return syscall3(54, fd, cmd, (int) arg);
}

static void raw_on(void)
{
	struct termios01 t;

	if (ioctl3(0, TCGETS, &orig_t) < 0)
		return;
	t = orig_t;
	t.c_lflag &= ~(ICANON | ECHO | ECHOE | ECHOK | ECHOCTL | ECHOKE | 1);
	t.c_cc[VMIN] = 1;
	t.c_cc[VTIME] = 0;
	if (ioctl3(0, TCSETS, &t) == 0)
		raw_active = 1;
}

static void raw_off(void)
{
	if (raw_active)
		ioctl3(0, TCSETS, &orig_t);
	raw_active = 0;
}

static int getch(void)
{
	unsigned char c;
	if (read(0, &c, 1) != 1)
		return -1;
	return c;
}

static int getkey(void)
{
	int c = getch();
	int a, b;

	if (c != 27)
		return c;
	a = getch();
	b = getch();
	if (a == '[') {
		if (b == 'A') return KEY_UP;
		if (b == 'B') return KEY_DOWN;
		if (b == '5') { getch(); return KEY_PGUP; }
		if (b == '6') { getch(); return KEY_PGDN; }
	}
	return 0;
}

/* ------------------------------------------------------------------ */
/* screen output                                                       */
/* ------------------------------------------------------------------ */
static char rb[512];
static int rl, col;

static int utoa(int v, char *p)
{
	char tmp[12];
	int n = 0, i;

	if (v <= 0) {
		p[0] = '0';
		return 1;
	}
	while (v > 0) {
		tmp[n++] = '0' + v % 10;
		v /= 10;
	}
	for (i = 0; i < n; i++)
		p[i] = tmp[n - 1 - i];
	return n;
}

static void row(int y)
{
	rl = 0;
	col = 0;
	rb[rl++] = 27;
	rb[rl++] = '[';
	rl += utoa(y + 1, rb + rl);
	rb[rl++] = ';';
	rb[rl++] = '1';
	rb[rl++] = 'H';
}

static void rc(char c)
{
	if (rl < 500) {
		rb[rl++] = c;
		col++;
	}
}

static void rs(const char *s)
{
	while (*s) {
		rc(*s);
		s++;
	}
}

static void esc(const char *s)
{
	while (*s && rl < 500)
		rb[rl++] = *s++;
}

static void attr(int n)
{
	char b[12];
	int p = 0;
	b[p++] = 27;
	b[p++] = '[';
	p += utoa(n, b + p);
	b[p++] = 'm';
	b[p] = 0;
	esc(b);
}

static void rn(unsigned long v)
{
	char b[12];
	int n = utoa((int) v, b);
	int i;
	for (i = 0; i < n; i++)
		rc(b[i]);
}

static void pad_to(int target)
{
	while (col < target)
		rc(' ');
}

static void rflush(void)
{
	write(1, rb, rl);
}

static void clr(void)
{
	const char *s = "\033[2J\033[H";
	write(1, s, strlen(s));
}

/* ------------------------------------------------------------------ */
/* filesystem                                                          */
/* ------------------------------------------------------------------ */
static int stat64_01(const char *path, struct stat64_01 *st)
{
	return syscall3(195, (int) path, (int) st, 0);
}

static void join(char *out, const char *dir, const char *name, int max)
{
	scopy(out, dir, max);
	if (strcmp(dir, "/") != 0)
		sappend(out, "/", max);
	sappend(out, name, max);
}

static void sort_entries(void)
{
	int i, j;
	struct entry tmp;

	for (i = 0; i < nent; i++)
		for (j = i + 1; j < nent; j++) {
			int swap = 0;
			if (ents[i].type != ents[j].type)
				swap = ents[i].type > ents[j].type;
			else if (namecmp(ents[i].name, ents[j].name) > 0)
				swap = 1;
			if (swap) {
				tmp = ents[i];
				ents[i] = ents[j];
				ents[j] = tmp;
			}
		}
}

static void load_dir(void)
{
	char buf[1024];
	char path[160];
	struct stat64_01 st;
	int fd, n, i;

	nent = 0;
	sel = 0;
	top = 0;
	message[0] = 0;
	fd = open(cwd, O_RDONLY, 0);
	if (fd < 0) {
		scopy(message, "cannot open directory", sizeof(message));
		return;
	}
	while ((n = read(fd, buf, sizeof(buf))) > 0) {
		for (i = 0; i + 16 <= n && nent < MAX_ENTRIES; i += 16) {
			unsigned short ino = *(unsigned short *) (buf + i);
			char *name = buf + i + 2;
			int len = 0;
			if (!ino)
				continue;
			while (len < 14 && name[len])
				len++;
			if (len == 0 || (len == 1 && name[0] == '.') ||
			    (len == 2 && name[0] == '.' && name[1] == '.'))
				continue;
			scopy(ents[nent].name, name, 15);
			ents[nent].type = 0;
			ents[nent].size = 0;
			join(path, cwd, ents[nent].name, sizeof(path));
			if (stat64_01(path, &st) == 0) {
				ents[nent].type = (st.st_mode & S_IFMT) == S_IFDIR ? 1 : 2;
				ents[nent].size = (unsigned long) st.st_size;
			}
			nent++;
		}
	}
	close(fd);
	sort_entries();
}

static void enter_dir(void)
{
	char path[160];
	if (sel >= nent)
		return;
	join(path, cwd, ents[sel].name, sizeof(path));
	scopy(cwd, path, sizeof(cwd));
	load_dir();
}

static void up_dir(void)
{
	int i = strlen(cwd) - 1;
	if (i < 0 || strcmp(cwd, "/") == 0)
		return;
	while (i > 0 && cwd[i] != '/')
		i--;
	cwd[i ? i : 1] = 0;
	if (!cwd[0])
		scopy(cwd, "/", sizeof(cwd));
	load_dir();
}

/* ------------------------------------------------------------------ */
/* drawing                                                             */
/* ------------------------------------------------------------------ */
static void draw_entry_row(int y, int idx)
{
	int cstart;

	row(y);
	rc('|');
	cstart = col;
	if (idx < nent) {
		if (idx == sel)
			attr(7);
		rc(' ');
		rs(ents[idx].name);
		pad_to(cstart + 22);
		if (ents[idx].type == 1)
			rs("<DIR>");
		else if (ents[idx].type == 2)
			rn(ents[idx].size);
		else
			rs("?");
		pad_to(cstart + 78);
		if (idx == sel)
			attr(0);
	} else
		pad_to(cstart + 78);
	rc('|');
	rflush();
}

static void border_row(int y)
{
	int i;

	row(y);
	rc('+');
	for (i = 0; i < 78; i++)
		rc('-');
	rc('+');
	rflush();
}

static void draw(void)
{
	int i;

	clr();
	row(0);
	attr(7);
	rs(" Linux 0.01 File Manager ");
	pad_to(80);
	attr(0);
	rflush();

	border_row(1);

	for (i = 0; i < 20; i++)
		draw_entry_row(2 + i, top + i);

	border_row(22);

	row(23);
	rs(" h:help  v:view  Enter:open  Backspace:up  r:refresh  q:quit");
	pad_to(80);
	rflush();

	row(24);
	if (message[0])
		rs(message);
	else {
		rs(cwd);
		rs("  [");
		rn(nent);
		rs(" entries]");
	}
	pad_to(80);
	rflush();
}

static void msgbox(const char *title, const char *text)
{
	char copy[400];
	char *line, *p;
	int y = 7;
	int cstart;

	scopy(copy, text, sizeof(copy));
	clr();
	border_row(5);
	row(6);
	attr(7);
	rc('|');
	cstart = col;
	rc(' ');
	rs(title);
	pad_to(cstart + 78);
	rc('|');
	attr(0);
	rflush();
	line = copy;
	while (line && *line && y < 20) {
		p = line;
		while (*p && *p != '\n')
			p++;
		if (*p == '\n')
			*p++ = 0;
		row(y);
		rc('|');
		cstart = col;
		rc(' ');
		rs(line);
		pad_to(cstart + 78);
		rc('|');
		rflush();
		line = p;
		y++;
	}
	while (y < 20) {
		row(y);
		rc('|');
		pad_to(79);
		rc('|');
		rflush();
		y++;
	}
	border_row(20);
	getkey();
}

static void help(void)
{
	msgbox("Help",
	       "Linux 0.01 File Manager\n"
	       "\n"
	       "Up/Down    move selection\n"
	       "Enter/v    open directory or view file\n"
	       "Backspace  go to parent directory\n"
	       "r          reload directory\n"
	       "h          this help\n"
	       "q          quit\n"
	       "\n"
	       "The viewer uses Up/Down/PageUp/PageDown\n"
	       "and q to close.");
}

static void view(const char *path)
{
	int fd, n, i, nlines = 0, scroll = 0;
	char title[160];

	fd = open(path, O_RDONLY, 0);
	if (fd < 0) {
		scopy(message, "cannot open file", sizeof(message));
		return;
	}
	n = read(fd, fbuf, sizeof(fbuf));
	close(fd);
	if (n < 0)
		n = 0;
	i = 0;
	while (i < n && nlines < MAX_LINES) {
		int start = i, len;
		while (i < n && fbuf[i] != '\n')
			i++;
		len = i - start;
		if (len && fbuf[start + len - 1] == '\r')
			len--;
		line_off[nlines] = start;
		line_len[nlines] = len;
		nlines++;
		if (i < n)
			i++;
	}
	scopy(title, "View: ", sizeof(title));
	sappend(title, path, sizeof(title));

	for (;;) {
		int k;
		clr();
		row(0);
		attr(7);
		rc(' ');
		rs(title);
		pad_to(80);
		attr(0);
		rflush();
		for (i = 0; i < 22; i++) {
			int ln = scroll + i;
			row(1 + i);
			if (ln < nlines) {
				int j;
				for (j = 0; j < line_len[ln] && j < 80; j++) {
					char c = fbuf[line_off[ln] + j];
					rc((c >= 32 && c < 127) ? c : '.');
				}
			}
			pad_to(80);
			rflush();
		}
		row(23);
		attr(7);
		rs(" Up/Down/PageUp/PageDown: scroll   q: close ");
		pad_to(80);
		attr(0);
		rflush();
		k = getkey();
		if (k == 'q' || k == 3)
			return;
		if (k == KEY_UP && scroll > 0)
			scroll--;
		if (k == KEY_DOWN && scroll + 22 < nlines)
			scroll++;
		if (k == KEY_PGUP)
			scroll = scroll > 22 ? scroll - 22 : 0;
		if (k == KEY_PGDN && scroll + 22 < nlines)
			scroll += 22;
	}
}

/* ------------------------------------------------------------------ */
int main(int argc, char **argv)
{
	int k;

	if (argc > 1)
		scopy(cwd, argv[1], sizeof(cwd));
	raw_on();
	load_dir();
	for (;;) {
		draw();
		k = getkey();
		if (k == 'q' || k == 3 || k < 0)
			break;
		if (k == KEY_UP && sel > 0)
			sel--;
		else if (k == KEY_DOWN && sel + 1 < nent)
			sel++;
		else if (k == KEY_PGUP) {
			sel -= 20;
			if (sel < 0) sel = 0;
		} else if (k == KEY_PGDN) {
			sel += 20;
			if (sel >= nent) sel = nent ? nent - 1 : 0;
		} else if (k == 'h')
			help();
		else if (k == 'r')
			load_dir();
		else if (k == 127 || k == 8)
			up_dir();
		else if (k == '\r' || k == '\n' || k == 'v') {
			if (sel < nent && ents[sel].type == 1)
				enter_dir();
			else if (sel < nent) {
				char path[160];
				join(path, cwd, ents[sel].name, sizeof(path));
				view(path);
			}
		}
		if (sel < top)
			top = sel;
		if (sel >= top + 20)
			top = sel - 19;
	}
	raw_off();
	clr();
	return 0;
}
