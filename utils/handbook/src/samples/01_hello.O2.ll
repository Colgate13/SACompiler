; ModuleID = '01_hello.code'
source_filename = "01_hello.code"
target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-linux-gnu"

; Function Attrs: nounwind
define noundef i32 @sa_main() local_unnamed_addr #0 {
entry:
  tail call void @sa_print_int(i64 20)
  ret i32 0
}

; Function Attrs: nounwind
declare void @sa_print_int(i64) local_unnamed_addr #0

attributes #0 = { nounwind }
