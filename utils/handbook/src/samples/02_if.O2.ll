; ModuleID = '02_if.code'
source_filename = "02_if.code"
target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-linux-gnu"

@.str = private unnamed_addr constant [4 x i8] c"big\00", align 1

; Function Attrs: nounwind
define noundef i32 @sa_main() local_unnamed_addr #0 {
entry:
  tail call void @sa_print_string(ptr nonnull @.str)
  ret i32 0
}

; Function Attrs: nounwind
declare void @sa_print_string(ptr) local_unnamed_addr #0

attributes #0 = { nounwind }
