	.text
	.file	"02_if.code"
	.globl	sa_main
	.p2align	4, 0x90
	.type	sa_main,@function
sa_main:
	pushq	%rax
	leaq	.L.str(%rip), %rdi
	callq	sa_print_string@PLT
	xorl	%eax, %eax
	popq	%rcx
	retq
.Lfunc_end0:
	.size	sa_main, .Lfunc_end0-sa_main

	.type	.L.str,@object
	.section	.rodata.str1.1,"aMS",@progbits,1
.L.str:
	.asciz	"big"
	.size	.L.str, 4

	.section	".note.GNU-stack","",@progbits
