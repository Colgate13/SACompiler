	.text
	.file	"04_fib.code"
	.globl	sa_main
	.p2align	4, 0x90
	.type	sa_main,@function
sa_main:
	pushq	%rax
	movl	$10, %edi
	callq	fn.fib
	movslq	%eax, %rdi
	callq	sa_print_int@PLT
	xorl	%eax, %eax
	popq	%rcx
	retq
.Lfunc_end0:
	.size	sa_main, .Lfunc_end0-sa_main

	.p2align	4, 0x90
	.type	fn.fib,@function
fn.fib:
	pushq	%r14
	pushq	%rbx
	pushq	%rax
	movl	%edi, %r14d
	xorl	%ebx, %ebx
	cmpl	$2, %edi
	jge	.LBB1_3
	movl	%r14d, %ecx
	jmp	.LBB1_2
.LBB1_3:
	xorl	%ebx, %ebx
	.p2align	4, 0x90
.LBB1_4:
	leal	-1(%r14), %edi
	callq	fn.fib
	leal	-2(%r14), %ecx
	addl	%eax, %ebx
	cmpl	$4, %r14d
	movl	%ecx, %r14d
	jae	.LBB1_4
.LBB1_2:
	addl	%ecx, %ebx
	movl	%ebx, %eax
	addq	$8, %rsp
	popq	%rbx
	popq	%r14
	retq
.Lfunc_end1:
	.size	fn.fib, .Lfunc_end1-fn.fib

	.section	".note.GNU-stack","",@progbits
