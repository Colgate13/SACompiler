declare i32 @printf(ptr, ...)
@fmt = private constant [4 x i8] c"%d\0A\00"
define i32 @main() {
entry:
  %x = alloca i32
  store i32 0, ptr %x
  br label %cond
cond:
  %v = load i32, ptr %x
  %c = icmp slt i32 %v, 3
  br i1 %c, label %body, label %end
body:
  call i32 (ptr, ...) @printf(ptr @fmt, i32 %v)
  %n = add i32 %v, 1
  store i32 %n, ptr %x
  br label %cond
end:
  ret i32 0
}
