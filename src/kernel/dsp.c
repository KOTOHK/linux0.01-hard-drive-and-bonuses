/*
 * kernel/dsp.c - Sound Blaster 16 audio output for Linux 0.01.
 *
 * 8-bit unsigned mono PCM through DMA channel 1. Completion is detected by
 * polling the 8237 DMA count register, so no IRQ handler is required.
 */
#include <linux/sched.h>
#include <linux/fs.h>
#include <linux/kernel.h>
#include <asm/io.h>
#include <asm/segment.h>
#include <errno.h>

#define SB_BASE    0x220
#define DSP_RESET  (SB_BASE + 6)
#define DSP_READ   (SB_BASE + 10)
#define DSP_WRITE  (SB_BASE + 12)
#define DSP_STATUS (SB_BASE + 14)

#define DSP_IOCTL_RATE 0x5701

#define DSP_BUF_SIZE 32768
static unsigned char dma_buf[DSP_BUF_SIZE] __attribute__((aligned(65536)));
static int sample_rate = 22050;
static int dsp_ready;

static int __attribute__((noinline)) sb_out(unsigned char v)
{
	int i;

	for (i = 0; i < 10000; i++)
		if (!(inb(DSP_WRITE) & 0x80)) {
			outb(v, DSP_WRITE);
			return 0;
		}
	return -1;
}

static int __attribute__((noinline)) sb_in(void)
{
	int i;

	for (i = 0; i < 10000; i++)
		if (inb(DSP_STATUS) & 0x80)
			return inb(DSP_READ);
	return -1;
}

static int __attribute__((noinline)) sb_reset(void)
{
	int v;
	int i;

	outb(1, DSP_RESET);
	for (i = 0; i < 100; i++)
		(void) inb(DSP_STATUS);
	outb(0, DSP_RESET);
	for (i = 0; i < 10000; i++)
		if (inb(DSP_STATUS) & 0x80)
			break;
	v = sb_in();
	if (v < 0 || v != 0xAA) {
		printk("dsp: reset failed, ack=%x\n\r", v);
		return -1;
	}
	sb_out(0xD1);		/* speaker on */
	return 0;
}

static void sb_set_rate(int rate)
{
	sb_out(0x41);
	sb_out((rate >> 8) & 0xFF);
	sb_out(rate & 0xFF);
}

static void __attribute__((noinline)) dma_start(unsigned long addr, int len)
{
	outb(0x05, 0x0A);		/* mask channel 1 */
	outb(0x00, 0x0C);		/* clear flip-flop */
	outb(0x49, 0x0B);		/* single, memory->device, ch 1 */
	outb(addr & 0xFF, 0x02);
	outb((addr >> 8) & 0xFF, 0x02);
	outb((addr >> 16) & 0xFF, 0x83);
	outb((len - 1) & 0xFF, 0x03);
	outb(((len - 1) >> 8) & 0xFF, 0x03);
	outb(0x01, 0x0A);		/* unmask channel 1 */
}

static int __attribute__((noinline)) sb_play(const char *buf, int len)
{
	long start, ticks;
	int i;

	if (len <= 0)
		return 0;
	if (len > DSP_BUF_SIZE)
		len = DSP_BUF_SIZE;
	for (i = 0; i < len; i++)
		dma_buf[i] = get_fs_byte(buf + i);
	dma_start((unsigned long) dma_buf, len);
	if (sb_out(0x14) < 0 || sb_out((len - 1) & 0xFF) < 0 ||
	    sb_out(((len - 1) >> 8) & 0xFF) < 0)
		return -EIO;
	ticks = ((long) len * HZ + sample_rate - 1) / sample_rate;
	start = jiffies;
	while (jiffies - start <= ticks)
		;
	(void) inb(DSP_STATUS);		/* acknowledge the SB interrupt */
	return len;
}

int rw_dsp(int rw, unsigned int minor, char *buf, int count)
{
	if (minor != 0)
		return -ENODEV;
	if (rw != WRITE)
		return -EINVAL;
	if (!dsp_ready) {
		if (sb_reset() < 0)
			return -EIO;
		sb_set_rate(sample_rate);
		dsp_ready = 1;
	}
	return sb_play(buf, count);
}

int dsp_ioctl(int dev, int cmd, int arg)
{
	(void) dev;
	if (cmd != DSP_IOCTL_RATE)
		return -EINVAL;
	if (arg < 4000 || arg > 44100)
		return -EINVAL;
	sample_rate = arg;
	if (dsp_ready)
		sb_set_rate(arg);
	return 0;
}
