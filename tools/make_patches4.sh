#!/bin/bash
set -e
cd ~/work
{
for f in Makefile fs/char_dev.c fs/ioctl.c init/main.c kernel/Makefile kernel/tty_io.c kernel/keyboard.s kernel/hd.c; do
  diff -u --label "a/$f" --label "b/$f" "ref/$f" "kernel/$f" || true
done
} > ~/retro4.patch
{
for f in fs/char_dev.c kernel/tty_io.c; do
  diff -u --label "a/$f" --label "b/$f" "kernel/$f" "kernel-vga/$f" || true
done
} > ~/vga-console3.patch
wc -l ~/retro4.patch ~/vga-console3.patch
grep '^---\|^+++' ~/retro4.patch | tail -8
