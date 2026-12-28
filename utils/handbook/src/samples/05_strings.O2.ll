; ModuleID = '05_strings.code'
source_filename = "05_strings.code"
target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-linux-gnu"

@g.s = internal unnamed_addr global ptr @.str.empty
@.str.empty = private unnamed_addr constant [1 x i8] zeroinitializer
@.str = private unnamed_addr constant [13 x i8] c"half of 3 = \00", align 1
@.str.1 = private unnamed_addr constant [3 x i8] c"n=\00", align 1

; Function Attrs: nounwind
define noundef i32 @sa_main() local_unnamed_addr #0 {
entry:
  %0 = tail call ptr @sa_double_to_str(double 1.500000e+00)
  %1 = tail call ptr @sa_str_concat(ptr nonnull @.str, ptr %0)
  store ptr %1, ptr @g.s, align 8
  tail call void @sa_print_string(ptr %1)
  tail call void @sa_write_string(ptr nonnull @.str.1)
  tail call void @sa_print_int(i64 42)
  ret i32 0
}

; Function Attrs: nounwind
declare ptr @sa_double_to_str(double) local_unnamed_addr #0

; Function Attrs: nounwind
declare ptr @sa_str_concat(ptr, ptr) local_unnamed_addr #0

; Function Attrs: nounwind
declare void @sa_print_string(ptr) local_unnamed_addr #0

; Function Attrs: nounwind
declare void @sa_write_string(ptr) local_unnamed_addr #0

; Function Attrs: nounwind
declare void @sa_print_int(i64) local_unnamed_addr #0

attributes #0 = { nounwind }
