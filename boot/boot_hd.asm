; boot_hd.asm - MBR boot sector for the Linux 0.01 Retro distribution.
;
; Loads the kernel from LBA 1 using BIOS CHS geometry, moves it to address 0,
; enables protected mode and jumps to the kernel. The MBR partition table is
; inserted by scripts/make-boot-disk.py at offset 446.
;
; Assemble: nasm -f bin -DNSECT=<kernel sectors> -o boot_hd.bin boot_hd.asm

BITS 16
ORG 0

BOOTSEG equ 0x07C0
INITSEG equ 0x9000
SYSSEG  equ 0x1000

%ifndef NSECT
%define NSECT 220
%endif

start:
    mov     ax, BOOTSEG
    mov     ds, ax
    mov     ax, INITSEG
    mov     es, ax
    mov     cx, 256
    xor     si, si
    xor     di, di
    rep     movsw
    jmp     INITSEG:go

go:
    mov     ax, cs
    mov     ds, ax
    mov     es, ax
    mov     ss, ax
    mov     sp, 0x400

    mov     ax, 0x1301
    mov     bx, 0x0007
    mov     cx, 24
    mov     bp, msg1
    int     0x10

; ---- load the kernel from LBA 1 ----
    mov     ax, SYSSEG
    mov     es, ax
    xor     bx, bx
    mov     byte [sec], 2
    mov     byte [hd], 0
    mov     byte [cyl_lo], 0
    mov     byte [cyl_hi], 0
    mov     word [left], NSECT

    mov     dl, 0x80
    mov     ah, 8
    int     0x13
    jc      die
    mov     al, cl
    and     al, 0x3f
    mov     [spt], al
    inc     dh
    mov     [heads], dh

load:
    mov     dl, 0x80
    mov     dh, [hd]
    mov     ch, [cyl_lo]
    mov     cl, [sec]
    mov     al, [cyl_hi]
    shl     al, 6
    or      cl, al
    mov     ax, 0x0201
    int     0x13
    jc      die

    add     bx, 512
    jnc     .nowrap
    mov     ax, es
    add     ax, 0x1000
    mov     es, ax
    xor     bx, bx
.nowrap:
    inc     byte [sec]
    mov     al, [sec]
    cmp     al, [spt]
    jbe     .next
    mov     byte [sec], 1
    inc     byte [hd]
    mov     al, [hd]
    cmp     al, [heads]
    jb      .next
    mov     byte [hd], 0
    inc     byte [cyl_lo]
    jnz     .next
    inc     byte [cyl_hi]
.next:
    dec     word [left]
    jnz     load

; save cursor position for con_init (0x90000+510)
    mov     ah, 3
    xor     bh, bh
    int     0x10
    mov     [510], dx

; ---- move kernel to address 0 and enter protected mode ----
    cli
    mov     ax, 0
    cld
do_move:
    mov     es, ax
    add     ax, 0x1000
    cmp     ax, 0x9000
    jz      end_move
    mov     ds, ax
    xor     di, di
    xor     si, si
    mov     cx, 0x8000
    rep     movsw
    jmp     do_move

end_move:
    mov     ax, cs
    mov     ds, ax
    lidt    [idt_48]
    lgdt    [gdt_48]

    call    empty_8042
    mov     al, 0xD1
    out     0x64, al
    call    empty_8042
    mov     al, 0xDF
    out     0x60, al
    call    empty_8042

    mov     al, 0x11
    out     0x20, al
    dw      0x00EB, 0x00EB
    out     0xA0, al
    dw      0x00EB, 0x00EB
    mov     al, 0x20
    out     0x21, al
    dw      0x00EB, 0x00EB
    mov     al, 0x28
    out     0xA1, al
    dw      0x00EB, 0x00EB
    mov     al, 0x04
    out     0x21, al
    dw      0x00EB, 0x00EB
    mov     al, 0x02
    out     0xA1, al
    dw      0x00EB, 0x00EB
    mov     al, 0x01
    out     0x21, al
    dw      0x00EB, 0x00EB
    out     0xA1, al
    dw      0x00EB, 0x00EB
    mov     al, 0xFF
    out     0x21, al
    dw      0x00EB, 0x00EB
    out     0xA1, al

    mov     ax, 0x0001
    lmsw    ax
    jmp     8:0

die:
    jmp     die

empty_8042:
    dw      0x00EB, 0x00EB
    in      al, 0x64
    test    al, 2
    jnz     empty_8042
    ret

gdt:
    dw      0, 0, 0, 0
    dw      0x07FF, 0x0000, 0x9A00, 0x00C0
    dw      0x07FF, 0x0000, 0x9200, 0x00C0

idt_48:
    dw      0
    dw      0, 0

gdt_48:
    dw      0x800
    dw      gdt, 0x9

msg1:
    db      13, 10
    db      'Loading system ...'
    db      13, 10, 13, 10

spt:    db 18
heads:  db 2
sec:    db 1
hd:     db 0
cyl_lo: db 0
cyl_hi: db 0
left:   dw 0

times 510-($-$$) db 0
dw 0xAA55
