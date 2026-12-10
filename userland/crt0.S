/*
 * crt0.S - process entry for freestanding Linux 0.01 programs.
 *
 * The 0.01 exec loader leaves argc at (%esp) followed by argv[] and envp[].
 */
.globl _start
_start:
	movl (%esp), %eax		/* argc */
	leal 4(%esp), %ecx		/* argv */
	andl $-16, %esp			/* align stack for modern GCC code */
	subl $8, %esp
	pushl %ecx
	pushl %eax
	call main
	movl %eax, %ebx
	movl $1, %eax			/* SYS_exit */
	int $0x80
1:	jmp 1b
