/*
 * gfx - 640x480x16 VGA graphics demo for Linux 0.01.
 *
 * Draws a small desktop with windows and a moveable window. Requires the
 * /dev/vga driver from this distribution.
 */
#include "lib01.h"
#include "vga.h"
#include "font8x8.h"

#define W 640
#define H 480
#define ROW_BYTES (W / 8)
#define PLANE_SIZE (W * H / 8)

#define TCGETS 0x5401
#define TCSETS 0x5402
#define ICANON 0000002
#define ECHO   0000010
#define VMIN   6
#define VTIME  5

#define KEY_UP   0x101
#define KEY_DOWN 0x102
#define KEY_LEFT 0x103
#define KEY_RIGHT 0x104

struct termios01 {
	unsigned long c_iflag;
	unsigned long c_oflag;
	unsigned long c_cflag;
	unsigned long c_lflag;
	unsigned char c_line;
	unsigned char c_cc[17];
};

static unsigned char planes[4][PLANE_SIZE];
static unsigned char bg[4][PLANE_SIZE];
static unsigned char (*cur)[PLANE_SIZE];
static int vga_fd;
static struct termios01 orig_t;
static int raw_active;

/* ------------------------------------------------------------------ */
static int ioctl3(int fd, int cmd, int arg)
{
	return syscall3(54, fd, cmd, arg);
}

static void raw_on(void)
{
	struct termios01 t;

	if (ioctl3(0, TCGETS, (int) &orig_t) < 0)
		return;
	t = orig_t;
	t.c_lflag &= ~(ICANON | ECHO);
	t.c_cc[VMIN] = 1;
	t.c_cc[VTIME] = 0;
	if (ioctl3(0, TCSETS, (int) &t) == 0)
		raw_active = 1;
}

static void raw_off(void)
{
	if (raw_active)
		ioctl3(0, TCSETS, (int) &orig_t);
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
		if (b == 'C') return KEY_RIGHT;
		if (b == 'D') return KEY_LEFT;
	}
	return 0;
}

/* ------------------------------------------------------------------ */
static void px(int x, int y, int color)
{
	int idx, pl;
	unsigned char bit;

	if (x < 0 || x >= W || y < 0 || y >= H)
		return;
	idx = y * ROW_BYTES + (x >> 3);
	bit = 0x80 >> (x & 7);
	for (pl = 0; pl < 4; pl++) {
		if (color & (1 << pl))
			cur[pl][idx] |= bit;
		else
			cur[pl][idx] &= ~bit;
	}
}

static void fill(int x, int y, int w, int h, int color)
{
	int i, j;
	for (j = 0; j < h; j++)
		for (i = 0; i < w; i++)
			px(x + i, y + j, color);
}

static void frame(int x, int y, int w, int h, int color)
{
	fill(x, y, w, 1, color);
	fill(x, y + h - 1, w, 1, color);
	fill(x, y, 1, h, color);
	fill(x + w - 1, y, 1, h, color);
}

static void text(int x, int y, const char *s, int color)
{
	int r, b;
	unsigned char ch, row;

	while (*s) {
		ch = (unsigned char) *s++;
		if (ch < 128) {
			for (r = 0; r < 8; r++) {
				row = font8x8_basic[ch][r];
				for (b = 0; b < 8; b++)
					if (row & (1 << b))
						px(x + b, y + r, color);
			}
		}
		x += 8;
	}
}

static void window(int x, int y, int w, int h, const char *title, int body)
{
	fill(x + 6, y + 6, w, h, 8);	/* shadow */
	fill(x, y, w, h, body);
	fill(x, y, w, 15, 1);		/* title bar */
	frame(x, y, w, h, 15);
	text(x + 4, y + 4, title, 15);
}

static void copy_bg(void)
{
	int pl, i;
	for (pl = 0; pl < 4; pl++)
		for (i = 0; i < PLANE_SIZE; i++)
			planes[pl][i] = bg[pl][i];
}

static void flush(void)
{
	int pl;
	for (pl = 0; pl < 4; pl++) {
		ioctl3(vga_fd, VGA_IOCTL_PLANE, pl);
		write(vga_fd, planes[pl], PLANE_SIZE);
	}
}

static void build_desktop(void)
{
	int i;

	cur = bg;
	fill(0, 0, W, H, 1);
	for (i = 0; i < H; i += 8)
		fill(0, i, W, 1, 9);
	for (i = 0; i < W; i += 8)
		fill(i, 0, 1, H, 9);

	/* top banner */
	fill(0, 0, W, 22, 4);
	text(8, 7, "Linux 0.01 Retro Desktop", 15);
	text(240, 7, "640x480x16  VGA mode 12h", 14);

	/* window 1 */
	window(36, 40, 300, 140, "Linux 0.01", 7);
	text(48, 64, "Kernel : Linux 0.01 (1991)", 0);
	text(48, 76, "CPU    : i386, 8 MB RAM", 0);
	text(48, 88, "Video  : VGA 640x480x16", 0);
	text(48, 100, "Console: VT102 text mode", 0);
	text(48, 112, "Driver : /dev/vga", 0);
	text(48, 124, "Shell  : GNU bash 3.2", 0);

	/* window 2 */
	window(190, 150, 330, 160, "VGA mode 12h", 7);
	text(202, 174, "Memory model : 4 planes", 0);
	text(202, 186, "Framebuffer  : 0xA0000", 0);
	text(202, 198, "Plane size   : 38400 bytes", 0);
	text(202, 210, "Resolution   : 640 x 480", 0);
	text(202, 222, "Colours      : 16", 0);
	text(202, 234, "The console driver stays in", 0);
	text(202, 246, "text mode; /dev/vga owns the", 0);
	text(202, 258, "graphics framebuffer.", 0);

	/* palette bar */
	for (i = 0; i < 16; i++) {
		fill(i * 40, 430, 40, 24, i);
		frame(i * 40, 430, 40, 24, 15);
	}
	text(8, 460, "16 colour EGA palette", 15);
	text(400, 460, "arrows: move window   q: quit", 14);
}

int main(int argc, char **argv)
{
	int k, mx = 460, my = 330;
	(void) argc;
	(void) argv;

	vga_fd = open("/dev/vga", O_RDWR, 0);
	if (vga_fd < 0) {
		write(1, "gfx: cannot open /dev/vga\r\n", 26);
		return 1;
	}
	raw_on();
	if (ioctl3(vga_fd, VGA_IOCTL_MODE, VGA_MODE_12H) < 0) {
		write(1, "gfx: cannot set mode 12h\r\n", 25);
		raw_off();
		close(vga_fd);
		return 1;
	}

	build_desktop();
	for (;;) {
		copy_bg();
		cur = planes;
		window(mx, my, 150, 70, "Move me", 7);
		text(mx + 8, my + 24, "arrow keys", 0);
		text(mx + 8, my + 40, "q to quit", 0);
		flush();

		k = getkey();
		if (k == 'q' || k < 0)
			break;
		if (k == KEY_UP)
			my -= 8;
		else if (k == KEY_DOWN)
			my += 8;
		else if (k == KEY_LEFT)
			mx -= 8;
		else if (k == KEY_RIGHT)
			mx += 8;
		if (mx < 0) mx = 0;
		if (my < 24) my = 24;
		if (mx > W - 150) mx = W - 150;
		if (my > H - 70) my = H - 70;
	}

	ioctl3(vga_fd, VGA_IOCTL_MODE, VGA_MODE_TEXT);
	close(vga_fd);
	raw_off();
	write(1, "\r\ngraphics demo finished\r\n", 28);
	return 0;
}
