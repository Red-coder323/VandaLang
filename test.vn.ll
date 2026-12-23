; ModuleID = 'compilation'
source_filename = "compilation"
target triple = "x86_64-pc-linux-gnu"

@0 = private unnamed_addr constant [14 x i8] c"Hello world!\0A\00", align 1
@1 = private unnamed_addr constant [3 x i8] c"%s\00", align 1

define i32 @main() {
entry:
  %0 = call i32 (ptr, ...) @printf(ptr @1, ptr @0)
  ret i32 0
}

declare i32 @printf(ptr, ...)
