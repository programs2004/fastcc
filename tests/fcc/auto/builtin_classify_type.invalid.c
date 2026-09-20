// RUN: not %cc -std=c23 -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: too few arguments to function call, expected 1, have 0
void classify_type_too_few(void)
{
    __builtin_classify_type();
}

// CHECK: error: too many arguments to function call, expected 1, have 2
void classify_type_too_many(void)
{
    __builtin_classify_type(1, 2);
}
