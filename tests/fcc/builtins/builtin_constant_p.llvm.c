// RUN: %cc -fllvm -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.fcc.ll %s
// RUN: clang -std=c23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.clang.ll %s
// RUN: llvm-diff %t.aarch64-linux.fcc.ll %t.aarch64-linux.clang.ll
// RUN: %cc -fllvm -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.fcc.ll %s
// RUN: clang -std=c23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.clang.ll %s
// RUN: llvm-diff %t.aarch64-darwin.fcc.ll %t.aarch64-darwin.clang.ll
// RUN: %cc -fllvm -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.fcc.ll %s
// RUN: clang -std=c23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.clang.ll %s
// RUN: llvm-diff %t.x86_64-linux.fcc.ll %t.x86_64-linux.clang.ll
// RUN: %cc -fllvm -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.fcc.ll %s
// RUN: clang -std=c23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.clang.ll %s
// RUN: llvm-diff %t.x86_64-darwin.fcc.ll %t.x86_64-darwin.clang.ll

static int global;

static_assert(__builtin_constant_p(1));
static_assert(__builtin_constant_p(1 + 2));
static_assert(__builtin_constant_p("text"));
static_assert(!__builtin_constant_p(&"text"[1]));
static_assert(!__builtin_constant_p(&global));

typedef int constant_p_int4 __attribute__((vector_size(16)));

struct constant_p_pair {
    int first;
    int second;
};

constexpr constant_p_int4 constant_p_vector_value = {1, 2, 3, 4};
constexpr struct constant_p_pair constant_p_pair_value = {1, 2};

static_assert(!__builtin_constant_p(constant_p_vector_value));
static_assert(__builtin_constant_p(constant_p_vector_value[0]));
static_assert(!__builtin_constant_p(constant_p_pair_value));
static_assert(__builtin_constant_p(__builtin_complex(1.0, 2.0)));

int constant_p_int(int value)
{
    return __builtin_constant_p(value);
}

int constant_p_float(float value)
{
    return __builtin_constant_p(value);
}

int constant_p_global(void)
{
    return __builtin_constant_p(global);
}

int constant_p_literal(void)
{
    return __builtin_constant_p(42);
}

int constant_p_complex_int(_Complex int value)
{
    return __builtin_constant_p(value);
}

int constant_p_pointer(void *value)
{
    return __builtin_constant_p(value);
}

int constant_p_increment(int *value)
{
    return __builtin_constant_p((*value)++);
}

int constant_p_assignment(int value)
{
    return __builtin_constant_p(value = 1);
}

typedef volatile int volatile_int;

int constant_p_volatile(volatile_int *value)
{
    return __builtin_constant_p(*value);
}

struct constant_p_record {
    volatile int value;
    int array[4];
};

int constant_p_volatile_member(struct constant_p_record *record)
{
    return __builtin_constant_p(record->value);
}

int constant_p_offset(int index)
{
    return __builtin_constant_p(__builtin_offsetof(struct constant_p_record, array[index]));
}

int constant_p_compound_assignment(int value)
{
    return __builtin_constant_p(value += 1);
}

int constant_p_conditional(int condition, int value)
{
    return __builtin_constant_p(condition ? value++ : value);
}

int constant_p_sizeof(int *value)
{
    return __builtin_constant_p(sizeof((*value)++));
}

int constant_p_generic(int value)
{
    return __builtin_constant_p(_Generic(value++, int: value, default: value++));
}

int constant_p_vector(constant_p_int4 value)
{
    return __builtin_constant_p(value);
}

int constant_p_constant_vector(void)
{
    return __builtin_constant_p(constant_p_vector_value);
}
