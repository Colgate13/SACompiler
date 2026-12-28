	.text
	.file	"05_strings.code"
	.section	.rodata.cst8,"aM",@progbits,8
	.p2align	3, 0x0
.LCPI0_0:
	.quad	0x3ff8000000000000
	.text
	.globl	sa_main
	.p2align	4, 0x90
	.type	sa_main,@function
sa_main:
	pushq	%rax
	movsd	.LCPI0_0(%rip), %xmm0
	callq	sa_double_to_str@PLT
	leaq	.L.str(%rip), %rdi
	movq	%rax, %rsi
	callq	sa_str_concat@PLT
	movq	%rax, g.s(%rip)
	movq	%rax, %rdi
	callq	sa_print_string@PLT
	leaq	.L.str.1(%rip), %rdi
	callq	sa_write_string@PLT
	movl	$42, %edi
	callq	sa_print_int@PLT
	xorl	%eax, %eax
	popq	%rcx
	retq
.Lfunc_end0:
	.size	sa_main, .Lfunc_end0-sa_main

	.type	g.s,@object
	.data
	.p2align	3, 0x0
g.s:
	.quad	.L.str.empty
	.size	g.s, 8

	.type	.L.str.empty,@object
	.section	.rodata.str1.1,"aMS",@progbits,1
.L.str.empty:
	.zero	1
	.size	.L.str.empty, 1

	.type	.L.str,@object
.L.str:
	.asciz	"half of 3 = "
	.size	.L.str, 13

	.type	.L.str.1,@object
.L.str.1:
	.asciz	"n="
	.size	.L.str.1, 3

	.section	".note.GNU-stack","",@progbits
