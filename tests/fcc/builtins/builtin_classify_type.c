// RUN: %cc -std=c23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.fcc.ll %s
// RUN: clang -std=c23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.clang.ll %s
// RUN: llvm-diff %t.aarch64-linux.fcc.ll %t.aarch64-linux.clang.ll
// RUN: %cc -std=c23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.fcc.ll %s
// RUN: clang -std=c23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.clang.ll %s
// RUN: llvm-diff %t.aarch64-darwin.fcc.ll %t.aarch64-darwin.clang.ll
// RUN: %cc -std=c23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.fcc.ll %s
// RUN: clang -std=c23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.clang.ll %s
// RUN: llvm-diff %t.x86_64-linux.fcc.ll %t.x86_64-linux.clang.ll
// RUN: %cc -std=c23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.fcc.ll %s
// RUN: clang -std=c23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.clang.ll %s
// RUN: llvm-diff %t.x86_64-darwin.fcc.ll %t.x86_64-darwin.clang.ll

typedef int classify_type_int4 __attribute__((vector_size(16)));
typedef float classify_type_ext_float4 __attribute__((ext_vector_type(4)));
typedef bool classify_type_ext_bool8 __attribute__((ext_vector_type(8)));

struct classify_type_record {
    int value;
};

union classify_type_union {
    int value;
};

enum classify_type_enum {
    classify_type_enum_value,
};

int classify_type_function(int value)
{
    return __builtin_classify_type(value);
}

int classify_type_bool(_Bool value)
{
    return __builtin_classify_type(value);
}

static_assert(__builtin_classify_type((void)0) == 0);
static_assert(__builtin_classify_type((_Bool)0) == 4);
static_assert(__builtin_classify_type((char)0) == 1);
static_assert(__builtin_classify_type((signed char)0) == 1);
static_assert(__builtin_classify_type((short)0) == 1);
static_assert(__builtin_classify_type(0) == 1);
static_assert(__builtin_classify_type((long)0) == 1);
static_assert(__builtin_classify_type((long long)0) == 1);
static_assert(__builtin_classify_type((unsigned char)0) == 1);
static_assert(__builtin_classify_type((unsigned short)0) == 1);
static_assert(__builtin_classify_type((unsigned int)0) == 1);
static_assert(__builtin_classify_type((unsigned long)0) == 1);
static_assert(__builtin_classify_type((unsigned long long)0) == 1);
static_assert(__builtin_classify_type((__int128)0) == 1);
static_assert(__builtin_classify_type((unsigned __int128)0) == 1);
static_assert(__builtin_classify_type((enum classify_type_enum)0) == 1);
static_assert(__builtin_classify_type(0.0f) == 8);
static_assert(__builtin_classify_type((void *)0) == 5);
static_assert(__builtin_classify_type((_BitInt(17))0) == 18);
static_assert(__builtin_classify_type((struct classify_type_record){0}) == 12);
static_assert(__builtin_classify_type((union classify_type_union){0}) == 13);
static_assert(__builtin_classify_type(nullptr) == -1);
static_assert(__builtin_classify_type((classify_type_int4){0}) == 19);
static_assert(__builtin_classify_type((classify_type_ext_float4){0}) == 19);
static_assert(__builtin_classify_type((classify_type_ext_bool8){0}) == 19);
static_assert(__builtin_classify_type((_Complex signed char){0}) == 9);
static_assert(__builtin_classify_type((_Complex short){0}) == 9);
static_assert(__builtin_classify_type((_Complex int){0}) == 9);
static_assert(__builtin_classify_type((_Complex unsigned){0}) == 9);
static_assert(__builtin_classify_type((_Complex long){0}) == 9);
static_assert(__builtin_classify_type((_Complex long long){0}) == 9);
static_assert(__builtin_classify_type((_Complex float){0}) == 9);
static_assert(__builtin_classify_type((_Complex double){0}) == 9);
static_assert(__builtin_classify_type((_Complex long double){0}) == 9);
static_assert(__builtin_classify_type((_Complex _Float16){0}) == 9);

int classify_type_array(void)
{
    int values[3];
    return __builtin_classify_type(values);
}

int classify_type_function_designator(void)
{
    return __builtin_classify_type(classify_type_function);
}

int classify_type_record(void)
{
    return __builtin_classify_type((struct classify_type_record){0});
}

int classify_type_union(void)
{
    return __builtin_classify_type((union classify_type_union){0});
}

int classify_type_vector(classify_type_int4 value)
{
    return __builtin_classify_type(value);
}
