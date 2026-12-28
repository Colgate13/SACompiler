; ModuleID = '02_if.code'
source_filename = "02_if.code"
target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-linux-gnu"

@g.x = internal global i32 0
@.str = private unnamed_addr constant [4 x i8] c"big\00", align 1
@.str.1 = private unnamed_addr constant [6 x i8] c"small\00", align 1

define i32 @sa_main() {
entry:
  store i32 5, ptr @g.x, align 4
  %x = load i32, ptr @g.x, align 4
  %cmp = icmp sgt i32 %x, 3
  br i1 %cmp, label %if.then, label %if.else

if.then:                                          ; preds = %entry
  call void @sa_print_string(ptr @.str)
  br label %if.end

if.else:                                          ; preds = %entry
  call void @sa_print_string(ptr @.str.1)
  br label %if.end

if.end:                                           ; preds = %if.else, %if.then
  ret i32 0
}

; Function Attrs: nounwind
declare void @sa_print_string(ptr) #0

attributes #0 = { nounwind }
