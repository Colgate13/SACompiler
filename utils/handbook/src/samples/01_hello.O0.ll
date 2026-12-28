; ModuleID = '01_hello.code'
source_filename = "01_hello.code"
target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-linux-gnu"

@g.a = internal global i32 0

define i32 @sa_main() {
entry:
  store i32 7, ptr @g.a, align 4
  %a = load i32, ptr @g.a, align 4
  %mul = mul i32 %a, 3
  %sub = sub i32 %mul, 1
  %0 = sext i32 %sub to i64
  call void @sa_print_int(i64 %0)
  ret i32 0
}

; Function Attrs: nounwind
declare void @sa_print_int(i64) #0

attributes #0 = { nounwind }
