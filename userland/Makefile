# Freestanding userland for Linux 0.01. Run this inside the Debian builder VM.
CC      = gcc
CFLAGS  = -m32 -march=i386 -mtune=i386 -Os -fno-pie -fno-stack-protector -fno-builtin \
          -fno-tree-loop-distribute-patterns -Ishim \
          -fno-asynchronous-unwind-tables -fcf-protection=none -nostdlib
LDFLAGS = -m32 -static -nostdlib -Wl,-Ttext-segment=0x10000 -Wl,-e,_start \
          -Wl,--build-id=none -lgcc

PROGS = hello grep clear fm net gfx sound mp3

all: $(PROGS)

$(PROGS): %: %.o crt0.o
	$(CC) $(LDFLAGS) -o $@ $^

%.o: %.c lib01.h
	$(CC) $(CFLAGS) -c -o $@ $<

crt0.o: crt0.S
	$(CC) -m32 -c -o $@ $<

clean:
	rm -f *.o $(PROGS)

.PHONY: all clean
