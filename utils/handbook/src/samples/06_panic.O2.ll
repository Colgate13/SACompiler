; ModuleID = '06_panic.code'
source_filename = "06_panic.code"
target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-linux-gnu"

@.str.divzero = private unnamed_addr constant [17 x i8] c"division by zero\00", align 1
@.str.file = private unnamed_addr constant [14 x i8] c"06_panic.code\00", align 1

; Function Attrs: noreturn nounwind
define noundef i32 @sa_main() local_unnamed_addr #0 {
entry:
  tail call void @sa_panic(ptr nonnull @.str.divzero, ptr nonnull @.str.file, i64 3)
  unreachable
}

; Function Attrs: cold noreturn nounwind
declare void @sa_panic(ptr, ptr, i64) local_unnamed_addr #1

attributes #0 = { noreturn nounwind }
attributes #1 = { cold noreturn nounwind }
