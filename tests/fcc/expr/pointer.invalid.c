// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="warning:" --implicit-check-not="error:"

void test_void_ptr(void *p)
{
    // CHECK: warning: arithmetic on a pointer to void is a GNU extension
    p++;

    // CHECK: warning: arithmetic on pointers to void is a GNU extension
    p - p;
}

void test_fn_ptr(int (*fp)(void))
{
    // CHECK: warning: arithmetic on a pointer to the function type 'int (void)' is a GNU extension
    fp++;

    // CHECK: warning: arithmetic on pointers to the function type 'int (void)' is a GNU extension
    fp - fp;
}

struct S;

void test_incomplete(struct S *p)
{
    // CHECK: error: arithmetic on a pointer to an incomplete type 'struct S'
    p++;
}
