	.text
	.file	"03_loops.code"
	.globl	sa_main
	.p2align	4, 0x90
	.type	sa_main,@function
sa_main:
	pushq	%rax
	movl	$15, %edi
	callq	sa_print_int@PLT
	xorl	%eax, %eax
	popq	%rcx
	retq
.Lfunc_end0:
	.size	sa_main, .Lfunc_end0-sa_main

	.section	".note.GNU-stack","",@progbits
