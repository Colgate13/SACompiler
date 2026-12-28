	.text
	.file	"06_panic.code"
	.globl	sa_main
	.p2align	4, 0x90
	.type	sa_main,@function
sa_main:
	pushq	%rax
	leaq	.L.str.divzero(%rip), %rdi
	leaq	.L.str.file(%rip), %rsi
	movl	$3, %edx
	callq	sa_panic@PLT
.Lfunc_end0:
	.size	sa_main, .Lfunc_end0-sa_main

	.type	.L.str.divzero,@object
	.section	.rodata.str1.1,"aMS",@progbits,1
.L.str.divzero:
	.asciz	"division by zero"
	.size	.L.str.divzero, 17

	.type	.L.str.file,@object
.L.str.file:
	.asciz	"06_panic.code"
	.size	.L.str.file, 14

	.section	".note.GNU-stack","",@progbits
