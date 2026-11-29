; Two function definitions in one module: the greeting must still appear once.
source_filename = "hello-module-test"

define i32 @add_one(i32 %value) {
entry:
  %result = add i32 %value, 1
  ret i32 %result
}

define i32 @main() {
entry:
  %result = call i32 @add_one(i32 41)
  ret i32 %result
}
