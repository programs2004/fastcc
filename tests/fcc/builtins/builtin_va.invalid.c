// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: expected '('
int va_arg_expected_after(void)
{
    return __builtin_va_arg;
}

// CHECK: error: expected ','
int va_arg_expected(void)
{
    __builtin_va_list ap;
    return __builtin_va_arg(ap int);
}

// CHECK: error: expected a type
// CHECK: error: expected expression
int va_arg_expected_type(void)
{
    __builtin_va_list ap;
    return __builtin_va_arg(ap, );
}

// CHECK: error: too few arguments to function call, expected 2, have 1
void va_start_too_few(int count, ...)
{
    __builtin_va_list ap;
    __builtin_va_start(ap);
}

// CHECK: error: too many arguments to function call, expected 2, have 3
void va_start_too_many(int count, ...)
{
    __builtin_va_list ap;
    __builtin_va_start(ap, count, 1);
}

// CHECK: error: too few arguments to function call, expected 2, have 1
void stdarg_start_too_few(int count, ...)
{
    __builtin_va_list ap;
    __builtin_stdarg_start(ap);
}

// CHECK: error: too few arguments to function call, expected 1, have 0
void c23_va_start_too_few(int count, ...)
{
    __builtin_c23_va_start();
}

// CHECK: error: too many arguments to function call, expected at most 2, have 3
void c23_va_start_too_many(int count, ...)
{
    __builtin_va_list ap;
    __builtin_c23_va_start(ap, count, 1);
}
