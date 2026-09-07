// RUN: not %cc -std=c23 -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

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
