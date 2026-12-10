/*
 * sound - play 8-bit PCM through /dev/dsp (Sound Blaster 16).
 *
 *   sound tone [freq] [ms]
 *   sound play file.wav
 */
#include "lib01.h"

#define DSP_IOCTL_RATE 0x5701

static int dsp_fd;

static void put_int(unsigned long v)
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

static unsigned int get_le32(const unsigned char *p)
{
	return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned int) p[3] << 24);
}

static unsigned int get_le16(const unsigned char *p)
{
	return p[0] | (p[1] << 8);
}

static int atoi_simple(const char *s)
{
	int v = 0;
	while (*s >= '0' && *s <= '9')
		v = v * 10 + (*s++ - '0');
	return v;
}

static int play_tone(int freq, int ms)
{
	static unsigned char buf[2048];
	int samples = ms * 22050 / 1000;
	int period = 22050 / (freq > 0 ? freq : 440);
	int i, phase = 0;

	syscall3(54, dsp_fd, DSP_IOCTL_RATE, 22050);
	while (samples > 0) {
		int n = samples > (int) sizeof(buf) ? (int) sizeof(buf) : samples;
		for (i = 0; i < n; i++) {
			buf[i] = phase < period / 2 ? 0xC0 : 0x40;
			if (++phase >= period)
				phase = 0;
		}
		if (write(dsp_fd, buf, n) != n)
			return 1;
		samples -= n;
	}
	return 0;
}

static int play_wav(const char *path)
{
	unsigned char hdr[16], chunk[8], buf[4096];
	int fd = open(path, O_RDONLY, 0);
	int channels = 1, bits = 8, rate = 22050, data = 0;

	if (fd < 0) {
		write(1, "sound: cannot open file\r\n", 25);
		return 1;
	}
	if (read(fd, hdr, 12) != 12 || hdr[0] != 'R' || hdr[8] != 'W') {
		close(fd);
		write(1, "sound: not a WAV file\r\n", 23);
		return 1;
	}
	while (read(fd, chunk, 8) == 8) {
		unsigned int size = get_le32(chunk + 4);
		if (chunk[0] == 'f' && chunk[1] == 'm' && chunk[2] == 't') {
			unsigned char fmt[16];
			if (read(fd, fmt, 16) != 16)
				break;
			channels = get_le16(fmt + 2);
			rate = get_le32(fmt + 4);
			bits = get_le16(fmt + 14);
			if (size > 16) {
				unsigned int skip = size - 16;
				while (skip > 0) {
					int n = skip > sizeof(buf) ? sizeof(buf) : skip;
					if (read(fd, buf, n) != n) break;
					skip -= n;
				}
			}
		} else if (chunk[0] == 'd' && chunk[1] == 'a') {
			data = size;
			break;
		} else {
			unsigned int skip = size;
			while (skip > 0) {
				int n = skip > sizeof(buf) ? sizeof(buf) : skip;
				if (read(fd, buf, n) != n) break;
				skip -= n;
			}
		}
	}
	if (!data) {
		close(fd);
		write(1, "sound: no data chunk\r\n", 22);
		return 1;
	}
	if (rate >= 4000 && rate <= 44100)
		syscall3(54, dsp_fd, DSP_IOCTL_RATE, rate);
	write(1, "sound: playing ", 15);
	put_int(data);
	write(1, " bytes, ", 8);
	put_int(rate);
	write(1, " Hz, ", 5);
	put_int(channels);
	write(1, " ch, ", 5);
	put_int(bits);
	write(1, " bit\r\n", 6);

	while (data > 0) {
		int n = data > (int) sizeof(buf) ? (int) sizeof(buf) : data;
		int got = read(fd, buf, n);
		int i, out = 0;
		if (got <= 0)
			break;
		if (bits == 16 && channels == 2) {
			for (i = 0; i + 3 < got; i += 4) {
				int l = (short) (buf[i] | (buf[i + 1] << 8));
				int r = (short) (buf[i + 2] | (buf[i + 3] << 8));
				buf[out++] = ((l + r) / 2 >> 8) + 128;
			}
		} else if (bits == 16) {
			for (i = 0; i + 1 < got; i += 2) {
				int v = (short) (buf[i] | (buf[i + 1] << 8));
				buf[out++] = (v >> 8) + 128;
			}
		} else if (channels == 2) {
			for (i = 0; i + 1 < got; i += 2)
				buf[out++] = (buf[i] + buf[i + 1]) / 2;
		} else {
			out = got;
		}
		if (out && write(dsp_fd, buf, out) != out) {
			close(fd);
			write(1, "sound: dsp write failed\r\n", 25);
			return 1;
		}
		data -= got;
	}
	close(fd);
	return 0;
}

int main(int argc, char **argv)
{
	int rc;

	if (argc < 2) {
		write(1, "usage: sound tone [freq] [ms] | sound play file.wav\r\n", 53);
		return 2;
	}
	dsp_fd = open("/dev/dsp", O_WRONLY, 0);
	if (dsp_fd < 0) {
		write(1, "sound: cannot open /dev/dsp\r\n", 28);
		return 1;
	}
	if (!strcmp(argv[1], "tone")) {
		int freq = argc > 2 ? atoi_simple(argv[2]) : 440;
		int ms = argc > 3 ? atoi_simple(argv[3]) : 1000;
		rc = play_tone(freq, ms);
	} else if (!strcmp(argv[1], "play")) {
		if (argc < 3) {
			write(1, "sound: missing file\r\n", 21);
			rc = 2;
		} else {
			rc = play_wav(argv[2]);
		}
	} else {
		write(1, "sound: unknown command\r\n", 24);
		rc = 2;
	}
	close(dsp_fd);
	return rc;
}
