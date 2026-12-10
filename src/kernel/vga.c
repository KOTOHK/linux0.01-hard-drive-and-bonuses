/*
 * kernel/vga.c - simple VGA graphics device for Linux 0.01.
 *
 * Supports 640x480x16 (VGA mode 12h, planar). Userland writes one plane at a
 * time: ioctl(PLANE, n) then write(fd, data, 640*480/8).
 *
 * ioctl numbers are mirrored in userland/vga.h.
 */
#include <linux/sched.h>
#include <linux/fs.h>
#include <linux/kernel.h>
#include <asm/io.h>
#include <asm/segment.h>
#include <errno.h>

#include "vga_font.h"

#define VGA_MEM 0xA0000
#define PLANE_SIZE 38400	/* 640*480/8 */
#define VGA_IOCTL_MODE  0x5601
#define VGA_IOCTL_PLANE 0x5602
#define VGA_MODE_TEXT 0
#define VGA_MODE_12H  0x12

static unsigned char saved_sequ[5];
static unsigned char saved_crtc[25];
static unsigned char saved_grdc[9];
static unsigned char saved_actl[20];
static unsigned char saved_misc;
static unsigned char saved_dac[192];
static int saved_valid;
static int gfx_mode;
static unsigned long vga_offset;
static unsigned char plane_mask = 1;

static unsigned char mode12_crtc[25] = {
	0x5f, 0x4f, 0x50, 0x82, 0x54, 0x80, 0x0b, 0x3e,
	0x00, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0xea, 0x8c, 0xdf, 0x28, 0x00, 0xe7, 0x04, 0xe3,
	0xff
};

static unsigned char mode12_actl[20] = {
	0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
	0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f,
	0x01, 0x00, 0x0f, 0x00
};

static unsigned char mode12_grdc[9] = {
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x0f, 0xff
};

static unsigned char mode12_sequ[4] = { 0x01, 0x0f, 0x00, 0x06 };

/* 16-colour palette, 6 bits per component (VGA DAC). */
static unsigned char mode12_dac[48] = {
	0, 0, 0,		0, 0, 42,
	0, 42, 0,		0, 42, 42,
	42, 0, 0,		42, 0, 42,
	42, 21, 0,		42, 42, 42,
	21, 21, 21,		21, 21, 63,
	21, 63, 21,		21, 63, 63,
	63, 21, 21,		63, 21, 63,
	63, 63, 21,		63, 63, 63
};

static void vga_save(void)
{
	int i;

	if (saved_valid)
		return;
	saved_misc = inb(0x3cc);
	for (i = 0; i < 5; i++) {
		outb(i, 0x3c4);
		saved_sequ[i] = inb(0x3c5);
	}
	for (i = 0; i < 25; i++) {
		outb(i, 0x3d4);
		saved_crtc[i] = inb(0x3d5);
	}
	for (i = 0; i < 9; i++) {
		outb(i, 0x3ce);
		saved_grdc[i] = inb(0x3cf);
	}
	(void) inb(0x3da);
	for (i = 0; i < 20; i++) {
		outb(i, 0x3c0);
		saved_actl[i] = inb(0x3c1);
	}
	outb(0x20, 0x3c0);
	outb(0, 0x3c8);
	for (i = 0; i < 192; i++)
		saved_dac[i] = inb(0x3c9);
	saved_valid = 1;
}

#define TEXT_BUF_SIZE 0x8000
#define TEXT_BUF_ADDR 0xB8000

static unsigned char saved_text[TEXT_BUF_SIZE];

static void save_text_mem(void)
{
	int i;

	for (i = 0; i < TEXT_BUF_SIZE; i++)
		saved_text[i] =
			*(volatile unsigned char *) (TEXT_BUF_ADDR + i);
}

static void restore_text_mem(void)
{
	int i;

	for (i = 0; i < TEXT_BUF_SIZE; i++)
		*(volatile unsigned char *) (TEXT_BUF_ADDR + i) =
			saved_text[i];
}

static void reload_font(void)
{
	int c, r;

	outb(0x02, 0x3c4);
	outb(0x04, 0x3c5);	/* map mask: plane 2 */
	for (c = 0; c < 256; c++) {
		for (r = 0; r < 16; r++)
			*(volatile unsigned char *) (VGA_MEM + c * 32 + r) =
				vga_font16[c * 16 + r];
		for (r = 16; r < 32; r++)
			*(volatile unsigned char *) (VGA_MEM + c * 32 + r) = 0;
	}
}

static void vga_set_mode3(void)
{
	static unsigned char mode3_actl[20] = {
		0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
		0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f,
		0x0c, 0x00, 0x0f, 0x08
	};
	static unsigned char mode3_grdc[9] = {
		0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x0e, 0x0f, 0xff
	};
	static unsigned char mode3_sequ[4] = { 0x00, 0x03, 0x00, 0x02 };
	static unsigned char mode3_crtc[25] = {
		0x5f, 0x4f, 0x50, 0x82, 0x55, 0x81, 0xbf, 0x1f,
		0x00, 0x4f, 0x0d, 0x0e, 0x00, 0x00, 0x00, 0x00,
		0x9c, 0x8e, 0x8f, 0x28, 0x1f, 0x96, 0xb9, 0xa3,
		0xff
	};
	int i;

	outb(0xff, 0x3c6);
	outb(0, 0x3c8);
	for (i = 0; i < 48; i++)
		outb(mode12_dac[i], 0x3c9);

	(void) inb(0x3da);
	for (i = 0; i < 20; i++) {
		outb(i, 0x3c0);
		outb(mode3_actl[i], 0x3c0);
	}
	outb(0x14, 0x3c0);
	outb(0x00, 0x3c0);

	outb(0x00, 0x3c4);
	outb(0x03, 0x3c5);
	for (i = 1; i < 5; i++) {
		outb(i, 0x3c4);
		outb(mode3_sequ[i - 1], 0x3c5);
	}
	for (i = 0; i < 9; i++) {
		outb(i, 0x3ce);
		outb(mode3_grdc[i], 0x3cf);
	}
	outb(0x11, 0x3d4);
	outb(0x00, 0x3d5);
	for (i = 0; i < 25; i++) {
		outb(i, 0x3d4);
		outb(mode3_crtc[i], 0x3d5);
	}
	outb(0x67, 0x3c2);
	outb(0x20, 0x3c0);
}

static void vga_restore(void)
{
	if (!saved_valid)
		return;
	reload_font();
	vga_set_mode3();
	restore_text_mem();
	gfx_mode = 0;
	saved_valid = 0;
}

static void vga_set_mode12(void)
{
	int i;

	vga_save();
	save_text_mem();
	outb(0xff, 0x3c6);
	outb(0, 0x3c8);
	for (i = 0; i < 48; i++)
		outb(mode12_dac[i], 0x3c9);

	(void) inb(0x3da);
	for (i = 0; i < 20; i++) {
		outb(i, 0x3c0);
		outb(mode12_actl[i], 0x3c0);
	}
	outb(0x14, 0x3c0);
	outb(0x00, 0x3c0);

	outb(0x00, 0x3c4);
	outb(0x03, 0x3c5);
	for (i = 1; i < 5; i++) {
		outb(i, 0x3c4);
		outb(mode12_sequ[i - 1], 0x3c5);
	}
	for (i = 0; i < 9; i++) {
		outb(i, 0x3ce);
		outb(mode12_grdc[i], 0x3cf);
	}
	outb(0x11, 0x3d4);
	outb(0x00, 0x3d5);
	for (i = 0; i < 25; i++) {
		outb(i, 0x3d4);
		outb(mode12_crtc[i], 0x3d5);
	}
	outb(0xe3, 0x3c2);
	outb(0x20, 0x3c0);

	/* clear all four planes */
	outb(0x02, 0x3c4);
	outb(0x0f, 0x3c5);
	for (i = 0; i < 0x10000; i++)
		*(volatile unsigned char *) (VGA_MEM + i) = 0;
	outb(0x02, 0x3c4);
	outb(0x01, 0x3c5);
	plane_mask = 1;
	vga_offset = 0;
	gfx_mode = 1;
}

int vga_ioctl(int dev, int cmd, int arg)
{
	(void) dev;
	switch (cmd) {
	case VGA_IOCTL_MODE:
		if (arg == VGA_MODE_12H)
			vga_set_mode12();
		else if (arg == VGA_MODE_TEXT)
			vga_restore();
		else
			return -EINVAL;
		return 0;
	case VGA_IOCTL_PLANE:
		if (!gfx_mode || arg < 0 || arg > 3)
			return -EINVAL;
		plane_mask = 1 << arg;
		outb(0x02, 0x3c4);
		outb(plane_mask, 0x3c5);
		vga_offset = 0;
		return 0;
	default:
		return -EINVAL;
	}
}

int rw_vga(int rw, unsigned int minor, char *buf, int count)
{
	int i;

	if (minor != 0)
		return -ENODEV;
	if (rw != WRITE)
		return -EINVAL;
	if (!gfx_mode)
		return -EINVAL;
	for (i = 0; i < count && vga_offset < PLANE_SIZE; i++, vga_offset++)
		*(volatile unsigned char *) (VGA_MEM + vga_offset) =
			get_fs_byte(buf + i);
	return i;
}
