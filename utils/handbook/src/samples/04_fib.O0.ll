; ModuleID = '04_fib.code'
source_filename = "04_fib.code"
target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-linux-gnu"

define i32 @sa_main() {
entry:
  %call = call i32 @fn.fib(i32 10)
  %0 = sext i32 %call to i64
  call void @sa_print_int(i64 %0)
  ret i32 0
}

; Function Attrs: nounwind
define internal i32 @fn.fib(i32 %n) #0 {
entry:
  %n.addr = alloca i32, align 4
  store i32 %n, ptr %n.addr, align 4
  %n1 = load i32, ptr %n.addr, align 4
  %cmp = icmp slt i32 %n1, 2
  br i1 %cmp, label %if.then, label %if.end

if.then:                                          ; preds = %entry
  %n2 = load i32, ptr %n.addr, align 4
  ret i32 %n2

if.end:                                           ; preds = %entry
  %n3 = load i32, ptr %n.addr, align 4
  %sub = sub i32 %n3, 1
  %call = call i32 @fn.fib(i32 %sub)
  %n4 = load i32, ptr %n.addr, align 4
  %sub5 = sub i32 %n4, 2
  %call6 = call i32 @fn.fib(i32 %sub5)
  %add = add i32 %call, %call6
  ret i32 %add
}

; Function Attrs: nounwind
declare void @sa_print_int(i64) #0

attributes #0 = { nounwind }
