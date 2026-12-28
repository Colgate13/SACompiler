; ModuleID = '06_panic.code'
source_filename = "06_panic.code"
target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-linux-gnu"

@g.zero = internal global i32 0
@.str.divzero = private unnamed_addr constant [17 x i8] c"division by zero\00", align 1
@.str.file = private unnamed_addr constant [14 x i8] c"06_panic.code\00", align 1

define i32 @sa_main() {
entry:
  store i32 0, ptr @g.zero, align 4
  %zero = load i32, ptr @g.zero, align 4
  %div.iszero = icmp eq i32 %zero, 0
  br i1 %div.iszero, label %div.zero, label %div.ok

div.zero:                                         ; preds = %entry
  call void @sa_panic(ptr @.str.divzero, ptr @.str.file, i64 3)
  unreachable

div.ok:                                           ; preds = %entry
  %div.m1 = icmp eq i32 %zero, -1
  %div.safe = select i1 %div.m1, i32 1, i32 %zero
  %div = sdiv i32 10, %div.safe
  %div.res = select i1 %div.m1, i32 -10, i32 %div
  %0 = sext i32 %div.res to i64
  call void @sa_print_int(i64 %0)
  ret i32 0
}

; Function Attrs: cold noreturn nounwind
declare void @sa_panic(ptr, ptr, i64) #0

; Function Attrs: nounwind
declare void @sa_print_int(i64) #1

attributes #0 = { cold noreturn nounwind }
attributes #1 = { nounwind }
