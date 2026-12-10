/* Minimal stdlib.h shim for freestanding Linux 0.01 builds. */
#ifndef SHIM_STDLIB_H
#define SHIM_STDLIB_H

void *malloc(unsigned int n);
void free(void *p);

#endif
