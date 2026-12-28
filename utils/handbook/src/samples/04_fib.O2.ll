; ModuleID = '04_fib.code'
source_filename = "04_fib.code"
target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-linux-gnu"

; Function Attrs: nounwind
define noundef i32 @sa_main() local_unnamed_addr #0 {
entry:
  %call = tail call fastcc i32 @fn.fib(i32 10)
  %0 = sext i32 %call to i64
  tail call void @sa_print_int(i64 %0)
  ret i32 0
}

; Function Attrs: nofree nosync nounwind memory(none)
define internal fastcc i32 @fn.fib(i32 %n) unnamed_addr #1 {
entry:
  %cmp10 = icmp slt i32 %n, 2
  br i1 %cmp10, label %common.ret, label %if.end

common.ret:                                       ; preds = %if.end, %entry
  %accumulator.tr.lcssa = phi i32 [ 0, %entry ], [ %add, %if.end ]
  %n.tr.lcssa = phi i32 [ %n, %entry ], [ %sub5, %if.end ]
  %accumulator.ret.tr = add i32 %n.tr.lcssa, %accumulator.tr.lcssa
  ret i32 %accumulator.ret.tr

if.end:                                           ; preds = %entry, %if.end
  %n.tr12 = phi i32 [ %sub5, %if.end ], [ %n, %entry ]
  %accumulator.tr11 = phi i32 [ %add, %if.end ], [ 0, %entry ]
  %sub = add nsw i32 %n.tr12, -1
  %call = tail call fastcc i32 @fn.fib(i32 %sub)
  %sub5 = add nsw i32 %n.tr12, -2
  %add = add i32 %call, %accumulator.tr11
  %cmp = icmp ult i32 %n.tr12, 4
  br i1 %cmp, label %common.ret, label %if.end
}

; Function Attrs: nounwind
declare void @sa_print_int(i64) local_unnamed_addr #0

attributes #0 = { nounwind }
attributes #1 = { nofree nosync nounwind memory(none) }
