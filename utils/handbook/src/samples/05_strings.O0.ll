; ModuleID = '05_strings.code'
source_filename = "05_strings.code"
target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-linux-gnu"

@g.d = internal global double 0.000000e+00
@g.s = internal global ptr @.str.empty
@.str.empty = private unnamed_addr constant [1 x i8] zeroinitializer
@.str = private unnamed_addr constant [13 x i8] c"half of 3 = \00", align 1
@.str.1 = private unnamed_addr constant [3 x i8] c"n=\00", align 1

define i32 @sa_main() {
entry:
  store double 3.000000e+00, ptr @g.d, align 8
  %d = load double, ptr @g.d, align 8
  %fdiv = fdiv double %d, 2.000000e+00
  store double %fdiv, ptr @g.d, align 8
  %d1 = load double, ptr @g.d, align 8
  %0 = call ptr @sa_double_to_str(double %d1)
  %1 = call ptr @sa_str_concat(ptr @.str, ptr %0)
  store ptr %1, ptr @g.s, align 8
  %s = load ptr, ptr @g.s, align 8
  call void @sa_print_string(ptr %s)
  call void @sa_write_string(ptr @.str.1)
  call void @sa_print_int(i64 42)
  ret i32 0
}

; Function Attrs: nounwind
declare ptr @sa_double_to_str(double) #0

; Function Attrs: nounwind
declare ptr @sa_str_concat(ptr, ptr) #0

; Function Attrs: nounwind
declare void @sa_print_string(ptr) #0

; Function Attrs: nounwind
declare void @sa_write_string(ptr) #0

; Function Attrs: nounwind
declare void @sa_print_int(i64) #0

attributes #0 = { nounwind }
