/* lib01.h - tiny freestanding runtime for Linux 0.01. */
#ifndef LIB01_H
#define LIB01_H

#define SYS_exit    1
#define SYS_fork    2
#define SYS_read    3
#define SYS_write   4
#define SYS_open    5
#define SYS_close   6
#define SYS_waitpid 7
#define SYS_execve 11
#define SYS_chdir  12
#define SYS_time   13
#define SYS_dup2   63

#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR   2
#define O_CREAT  0x40
#define O_TRUNC  0x200

static inline int syscall1(int nr, int a)
{
	int ret;
	__asm__ volatile ("int $0x80" : "=a" (ret) : "a" (nr), "b" (a)
			  : "memory");
	return ret;
}

static inline int syscall2(int nr, int a, int b)
{
	int ret;
	__asm__ volatile ("int $0x80"
		: "=a" (ret) : "a" (nr), "b" (a), "c" (b) : "memory");
	return ret;
}

static inline int syscall3(int nr, int a, int b, int c)
{
	int ret;
	__asm__ volatile ("int $0x80"
		: "=a" (ret) : "a" (nr), "b" (a), "c" (b), "d" (c)
		: "memory");
	return ret;
}

static inline int write(int fd, const void *buf, int count)
{
	return syscall3(SYS_write, fd, (int) buf, count);
}

static inline int read(int fd, void *buf, int count)
{
	return syscall3(SYS_read, fd, (int) buf, count);
}

static inline int open(const char *path, int flags, int mode)
{
	return syscall3(SYS_open, (int) path, flags, mode);
}

static inline int close(int fd)
{
	return syscall1(SYS_close, fd);
}

static inline void exit(int code)
{
	syscall1(SYS_exit, code);
	for (;;)
		;
}

static int strlen(const char *s)
{
	int n = 0;
	while (s[n])
		n++;
	return n;
}

static int strcmp(const char *a, const char *b)
{
	while (*a && *a == *b) {
		a++;
		b++;
	}
	return (unsigned char) *a - (unsigned char) *b;
}

static int starts_with(const char *s, const char *prefix)
{
	while (*prefix)
		if (*s++ != *prefix++)
			return 0;
	return 1;
}

#endif
