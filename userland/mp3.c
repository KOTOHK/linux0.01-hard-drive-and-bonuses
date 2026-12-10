/*
 * mp3 - decode an MP3 file to /tmp/out.wav using minimp3.
 *
 * This is a demonstration port for Linux 0.01: it needs the x87 FPU
 * (QEMU provides one; a real 386DX without 387 will not work).
 */
#include "lib01.h"

#define MINIMP3_NO_SIMD
#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"

/* small libc pieces needed by minimp3 */
void *memcpy(void *dst, const void *src, unsigned int n)
{
	unsigned char *d = dst;
	const unsigned char *s = src;
	while (n--)
		*d++ = *s++;
	return dst;
}

void *memset(void *dst, int c, unsigned int n)
{
	unsigned char *d = dst;
	while (n--)
		*d++ = c;
	return dst;
}

void *memmove(void *dst, const void *src, unsigned int n)
{
	unsigned char *d = dst;
	const unsigned char *s = src;
	if (d < s) {
		while (n--)
			*d++ = *s++;
	} else {
		d += n;
		s += n;
		while (n--)
			*--d = *--s;
	}
	return dst;
}

int memcmp(const void *a, const void *b, unsigned int n)
{
	const unsigned char *x = a, *y = b;
	while (n--) {
		if (*x != *y)
			return *x - *y;
		x++;
		y++;
	}
	return 0;
}

#define MAX_MP3 (256 * 1024)
static unsigned char mp3buf[MAX_MP3];
static mp3d_sample_t pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
static mp3dec_t dec;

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

static void put16(unsigned char *p, unsigned int v)
{
	p[0] = v & 0xFF;
	p[1] = (v >> 8) & 0xFF;
}

static void put32(unsigned char *p, unsigned long v)
{
	p[0] = v & 0xFF;
	p[1] = (v >> 8) & 0xFF;
	p[2] = (v >> 16) & 0xFF;
	p[3] = (v >> 24) & 0xFF;
}

static void wav_header(unsigned char *h, unsigned long data,
		       unsigned int rate, unsigned int channels)
{
	unsigned int align = channels * 2;

	h[0] = 'R'; h[1] = 'I'; h[2] = 'F'; h[3] = 'F';
	put32(h + 4, 36 + data);
	h[8] = 'W'; h[9] = 'A'; h[10] = 'V'; h[11] = 'E';
	h[12] = 'f'; h[13] = 'm'; h[14] = 't'; h[15] = ' ';
	put32(h + 16, 16);
	put16(h + 20, 1);
	put16(h + 22, channels);
	put32(h + 24, rate);
	put32(h + 28, rate * align);
	put16(h + 32, align);
	put16(h + 34, 16);
	h[36] = 'd'; h[37] = 'a'; h[38] = 't'; h[39] = 'a';
	put32(h + 40, data);
}

static unsigned char pcm8[MINIMP3_MAX_SAMPLES_PER_FRAME];

int main(int argc, char **argv)
{
	int fd, out = -1, n, off = 0, frames = 0, total = 0;
	int hz = 0, ch = 0, samples;
	int play = 0, dsp = -1;
	const char *path;
	long t0, t1, sum = 0;
	unsigned char hdr[44];
	mp3dec_frame_info_t info;

	if (argc < 2) {
		const char *u = "usage: mp3 [play] file.mp3\r\n";
		write(1, u, strlen(u));
		return 2;
	}
	path = argv[1];
	if (argc >= 3 && !strcmp(argv[1], "play")) {
		play = 1;
		path = argv[2];
	}
	fd = open(path, O_RDONLY, 0);
	if (fd < 0) {
		write(1, "mp3: cannot open file\r\n", 23);
		return 1;
	}
	n = read(fd, mp3buf, sizeof(mp3buf));
	close(fd);
	if (n <= 0) {
		write(1, "mp3: empty file\r\n", 17);
		return 1;
	}
	if (!play) {
		out = open("/tmp/out.wav", O_WRONLY | O_CREAT | O_TRUNC, 0644);
		if (out < 0) {
			write(1, "mp3: cannot create /tmp/out.wav\r\n", 33);
			return 1;
		}
		memset(hdr, 0, sizeof(hdr));
		write(out, hdr, 44);
	}
	{
		const char *m = play ? "mp3: playing...\r\n" : "mp3: decoding...\r\n";
		write(1, m, strlen(m));
	}

	mp3dec_init(&dec);
	t0 = syscall1(13, 0);
	while (off + 4 <= n) {
		samples = mp3dec_decode_frame(&dec, mp3buf + off, n - off,
					      pcm, &info);
		if (info.frame_bytes <= 0)
			break;
		off += info.frame_bytes;
		if (!samples)
			continue;
		hz = info.hz;
		ch = info.channels;
		if (play) {
			int k, cnt = 0;
			if (dsp < 0) {
				dsp = open("/dev/dsp", O_WRONLY, 0);
				if (dsp >= 0)
					syscall3(54, dsp, 0x5701, hz);
			}
			for (k = 0; k < samples; k++) {
				int v = (ch == 2) ?
					(pcm[k * 2] + pcm[k * 2 + 1]) / 2 : pcm[k];
				pcm8[cnt++] = (v >> 8) + 128;
			}
			if (dsp >= 0)
				write(dsp, pcm8, cnt);
		} else {
			write(out, pcm, samples * ch * 2);
		}
		{
			int i;
			for (i = 0; i < samples * ch; i++)
				sum += pcm[i];
		}
		total += samples * ch;
		frames++;
		if (!play)
			write(1, ".", 1);
	}
	t1 = syscall1(13, 0);

	if (dsp >= 0)
		close(dsp);
	if (!play) {
		wav_header(hdr, total * 2, hz ? hz : 44100, ch ? ch : 2);
		syscall3(19, out, 0, 0);	/* lseek back to the header */
		write(out, hdr, 44);
		close(out);
	}

	write(1, "\r\n", 2);
	write(1, "mp3: frames=", 12);	print_num(frames);
	write(1, " samples=", 9);
	print_num(total);
	write(1, " rate=", 6);
	print_num(hz);
	write(1, " ch=", 4);
	print_num(ch);
	write(1, " sec=", 5);
	print_num(t1 - t0);
	write(1, " sum=", 5);
	print_num(sum < 0 ? -sum : sum);
	write(1, "\r\n", 2);
	return frames ? 0 : 1;
}
