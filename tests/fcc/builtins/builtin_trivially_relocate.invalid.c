// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: too few arguments to function call, expected 3, have 2
void trivially_relocate_too_few(int *dst, int *src)
{
    __builtin_trivially_relocate(dst, src);
}

// CHECK: error: too many arguments to function call, expected 3, have 4
void trivially_relocate_too_many(int *dst, int *src)
{
    __builtin_trivially_relocate(dst, src, 1, 2);
}

// CHECK: error: first argument to '__builtin_trivially_relocate' must be a pointer
void trivially_relocate_not_pointer(int dst, int *src)
{
    __builtin_trivially_relocate(dst, src, 1);
}

// CHECK: error: first argument to '__builtin_trivially_relocate' must be a pointer
void trivially_relocate_array(int *src)
{
    int array[2];
    __builtin_trivially_relocate(array, src, 1);
}

// CHECK: error: first argument to '__builtin_trivially_relocate' must be a pointer
void trivially_relocate_qualified_pointer(int *const dst, int *src)
{
    __builtin_trivially_relocate(dst, src, 1);
}

// CHECK: error: incomplete type 'void' where a complete type is required
void trivially_relocate_void(void *dst, void *src)
{
    __builtin_trivially_relocate(dst, src, 1);
}

// CHECK: error: incomplete type 'int[]' where a complete type is required
void trivially_relocate_incomplete_array(int (*dst)[], int (*src)[])
{
    __builtin_trivially_relocate(dst, src, 1);
}

// CHECK: error: first argument to '__builtin_trivially_relocate' must be non-const
void trivially_relocate_const(const int *dst, const int *src)
{
    __builtin_trivially_relocate(dst, src, 1);
}

// CHECK: error: first argument to '__builtin_trivially_relocate' must be relocatable
void trivially_relocate_record(void)
{
    struct record {
        int value;
    } *dst = nullptr, *src = nullptr;
    __builtin_trivially_relocate(dst, src, 1);
}

// CHECK: error: first argument to '__builtin_trivially_relocate' must be relocatable
void trivially_relocate_record_array(void)
{
    struct record {
        int value;
    } (*dst)[2] = nullptr, (*src)[2] = nullptr;
    __builtin_trivially_relocate(dst, src, 1);
}

// CHECK: error: first argument to '__builtin_trivially_relocate' must be relocatable
void trivially_relocate_function(void (*dst)(void), void (*src)(void))
{
    __builtin_trivially_relocate(dst, src, 1);
}

// CHECK: error: first and second arguments to '__builtin_trivially_relocate' must be of the same type
void trivially_relocate_different(int *dst, long *src)
{
    __builtin_trivially_relocate(dst, src, 1);
}

// CHECK: error: first and second arguments to '__builtin_trivially_relocate' must be of the same type
void trivially_relocate_qualified_source(double *dst, const double *src)
{
    __builtin_trivially_relocate(dst, src, 1);
}

// CHECK: error: incompatible pointer to integer conversion casting 'int *' to type '__size_t'
void trivially_relocate_pointer_count(int *dst, int *src, int *count)
{
    __builtin_trivially_relocate(dst, src, count);
}

// CHECK: error: casting 'struct record' to incompatible type '__size_t'
void trivially_relocate_record_count(int *dst, int *src)
{
    struct record {
        int value;
    } count = {};
    __builtin_trivially_relocate(dst, src, count);
}

// CHECK: error: incompatible pointer to integer conversion casting 'int[2]' to type '__size_t'
void trivially_relocate_array_count(int *dst, int *src)
{
    int array[2];
    __builtin_trivially_relocate(dst, src, array);
}

// CHECK: error: incompatible pointer to integer conversion casting 'void (void)' to type '__size_t'
void trivially_relocate_function_count(int *dst, int *src)
{
    void function(void);
    __builtin_trivially_relocate(dst, src, function);
}

// CHECK: error: casting 'nullptr_t' to incompatible type '__size_t'
void trivially_relocate_nullptr_count(int *dst, int *src)
{
    __builtin_trivially_relocate(dst, src, nullptr);
}

// CHECK: error: casting 'int2' to incompatible type '__size_t'
void trivially_relocate_vector_count(int *dst, int *src)
{
    typedef int int2 __attribute__((vector_size(8)));
    int2 count = {};
    __builtin_trivially_relocate(dst, src, count);
}
