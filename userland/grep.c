/*
 * grep - small line matcher for Linux 0.01.
 * Supports plain substring matching plus -i, -v, -n and -c.
 */
#include "lib01.h"

#define LINE_MAX 1024

static char line[LINE_MAX];
static char rbuf[512];
static int rpos, rlen;

static int getch(int fd)
{
	if (rpos >= rlen) {
		rlen = read(fd, rbuf, sizeof(rbuf));
		rpos = 0;
		if (rlen <= 0)
			return -1;
	}
	return (unsigned char) rbuf[rpos++];
}

static int lower(int c)
{
	return (c >= 'A' && c <= 'Z') ? c + 'a' - 'A' : c;
}

static int contains(const char *hay, const char *needle, int icase)
{
	int i;
	while (*hay) {
		for (i = 0; needle[i]; i++) {
			int a = icase ? lower(hay[i]) : hay[i];
			int b = icase ? lower(needle[i]) : needle[i];
			if (!hay[i] || a != b)
				break;
		}
		if (!needle[i])
			return 1;
		hay++;
	}
	return 0;
}

static int put_int(int fd, int value)
{
	char buf[12];
	int n = 0, i;
	if (value == 0) {
		buf[n++] = '0';
	} else {
		while (value > 0) {
			buf[n++] = '0' + value % 10;
			value /= 10;
		}
	}
	for (i = 0; i < n / 2; i++) {
		char t = buf[i];
		buf[i] = buf[n - 1 - i];
		buf[n - 1 - i] = t;
	}
	return write(fd, buf, n);
}

static int process(int fd, const char *name, const char *pat,
		   int icase, int invert, int number, int only_count,
		   int many_files)
{
	int c, len = 0, lineno = 0, hits = 0, matched;

	while ((c = getch(fd)) >= 0) {
		if (c == '\n' || len >= LINE_MAX - 1) {
			line[len] = 0;
			lineno++;
			matched = contains(line, pat, icase);
			if (invert)
				matched = !matched;
			if (matched) {
				hits++;
				if (!only_count) {
					if (many_files) {
						write(1, name, strlen(name));
						write(1, ":", 1);
					}
					if (number) {
						put_int(1, lineno);
						write(1, ":", 1);
					}
					write(1, line, len);
					write(1, "\n", 1);
				}
			}
			len = 0;
			if (c < 0)
				break;
		} else {
			line[len++] = c;
		}
	}
	if (only_count) {
		if (many_files) {
			write(1, name, strlen(name));
			write(1, ":", 1);
		}
		put_int(1, hits);
		write(1, "\n", 1);
	}
	return 0;
}

int main(int argc, char **argv)
{
	int i = 1, icase = 0, invert = 0, number = 0, only_count = 0;
	int files, rc = 0;
	const char *pat;

	while (i < argc && argv[i][0] == '-' && argv[i][1]) {
		const char *p;
		for (p = argv[i] + 1; *p; p++) {
			if (*p == 'i') icase = 1;
			else if (*p == 'v') invert = 1;
			else if (*p == 'n') number = 1;
			else if (*p == 'c') only_count = 1;
			else {
				const char *u = "usage: grep [-ivnc] pattern [file...]\n";
				write(2, u, strlen(u));
				return 2;
			}
		}
		i++;
	}
	if (i >= argc) {
		const char *u = "usage: grep [-ivnc] pattern [file...]\n";
		write(2, u, strlen(u));
		return 2;
	}
	pat = argv[i++];
	files = argc - i;
	if (!files) {
		return process(0, "stdin", pat, icase, invert, number,
			       only_count, 0);
	}
	for (; i < argc; i++) {
		int fd = open(argv[i], O_RDONLY, 0);
		if (fd < 0) {
			write(2, argv[i], strlen(argv[i]));
			write(2, ": cannot open\n", 14);
			rc = 1;
			continue;
		}
		process(fd, argv[i], pat, icase, invert, number, only_count,
			files > 1);
		close(fd);
	}
	return rc;
}
