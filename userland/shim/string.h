/* Minimal string.h shim for freestanding Linux 0.01 builds. */
#ifndef SHIM_STRING_H
#define SHIM_STRING_H

void *memcpy(void *dst, const void *src, unsigned int n);
void *memset(void *dst, int c, unsigned int n);
void *memmove(void *dst, const void *src, unsigned int n);
int memcmp(const void *a, const void *b, unsigned int n);

#endif
