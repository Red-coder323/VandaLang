; ModuleID = 'compilation'
source_filename = "compilation"
target triple = "x86_64-pc-linux-gnu"

@0 = private unnamed_addr constant [2 x i8] c"\0A\00", align 1
@1 = private unnamed_addr constant [5 x i8] c"%d%s\00", align 1

define i32 @main() {
entry:
  %a = alloca i32, align 4
  store i32 100, ptr %a, align 4
  %0 = load i32, ptr %a, align 4
  %1 = call i32 (ptr, ...) @printf(ptr @1, i32 %0, ptr @0)
  ret i32 0
}

declare i32 @printf(ptr, ...)
