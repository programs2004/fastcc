// RUN: not %cc -std=c23 -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: too few arguments to function call, expected 2, have 1
void assume_separate_storage_too_few(void *ptr)
{
    __builtin_assume_separate_storage(ptr);
}

// CHECK: error: too many arguments to function call, expected 2, have 3
void assume_separate_storage_too_many(void *lhs, void *rhs)
{
    __builtin_assume_separate_storage(lhs, rhs, rhs);
}

// CHECK: error: incompatible integer to pointer conversion passing 'int' to parameter of type 'const volatile void *'
void assume_separate_storage_non_pointer(int lhs, void *rhs)
{
    __builtin_assume_separate_storage(lhs, rhs);
}

// CHECK: error: passing 'void' to parameter of incompatible type 'const volatile void *'
void assume_separate_storage_void(void *ptr)
{
    __builtin_assume_separate_storage((void)1, ptr);
}
