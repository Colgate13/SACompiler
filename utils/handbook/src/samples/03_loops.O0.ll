; ModuleID = '03_loops.code'
source_filename = "03_loops.code"
target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-linux-gnu"

@g.i = internal global i32 0
@g.sum = internal global i32 0

define i32 @sa_main() {
entry:
  store i32 0, ptr @g.sum, align 4
  store i32 0, ptr @g.i, align 4
  br label %for.cond

for.cond:                                         ; preds = %for.step, %entry
  %i = load i32, ptr @g.i, align 4
  %cmp = icmp slt i32 %i, 10
  br i1 %cmp, label %for.body, label %for.end

for.body:                                         ; preds = %for.cond
  %i1 = load i32, ptr @g.i, align 4
  %rem = srem i32 %i1, 2
  %cmp2 = icmp eq i32 %rem, 0
  br i1 %cmp2, label %logic.rhs, label %logic.end

logic.rhs:                                        ; preds = %for.body
  %i3 = load i32, ptr @g.i, align 4
  %cmp4 = icmp ne i32 %i3, 4
  br label %logic.end

logic.end:                                        ; preds = %logic.rhs, %for.body
  %logic = phi i1 [ false, %for.body ], [ %cmp4, %logic.rhs ]
  br i1 %logic, label %if.then, label %if.end

if.then:                                          ; preds = %logic.end
  br label %for.step

if.end:                                           ; preds = %logic.end
  %sum = load i32, ptr @g.sum, align 4
  %i5 = load i32, ptr @g.i, align 4
  %add = add i32 %sum, %i5
  store i32 %add, ptr @g.sum, align 4
  br label %for.step

for.step:                                         ; preds = %if.end, %if.then
  %i6 = load i32, ptr @g.i, align 4
  %add7 = add i32 %i6, 1
  store i32 %add7, ptr @g.i, align 4
  br label %for.cond

for.end:                                          ; preds = %for.cond
  br label %while.cond

while.cond:                                       ; preds = %while.body, %for.end
  %sum8 = load i32, ptr @g.sum, align 4
  %cmp9 = icmp sgt i32 %sum8, 20
  br i1 %cmp9, label %while.body, label %while.end

while.body:                                       ; preds = %while.cond
  %sum10 = load i32, ptr @g.sum, align 4
  %sub = sub i32 %sum10, 7
  store i32 %sub, ptr @g.sum, align 4
  br label %while.cond

while.end:                                        ; preds = %while.cond
  %sum11 = load i32, ptr @g.sum, align 4
  %0 = sext i32 %sum11 to i64
  call void @sa_print_int(i64 %0)
  ret i32 0
}

; Function Attrs: nounwind
declare void @sa_print_int(i64) #0

attributes #0 = { nounwind }
