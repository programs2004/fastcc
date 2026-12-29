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

struct OneLong {
    long value;
};

long coerce_into_first_field(struct OneLong value)
{
    return value.value;
}

struct Pair32 {
    int first;
    int second;
};

int coerce_direct_store(struct Pair32 value)
{
    return value.first + value.second;
}

struct Small {
    unsigned char first;
    unsigned char second;
};

int coerce_integer_trunc(struct Small value)
{
    return value.first + value.second;
}

struct NineBytes {
    unsigned char bytes[9];
};

int coerce_memcpy(struct NineBytes value)
{
    return value.bytes[0] + value.bytes[8];
}

struct OneLong return_first_field(void);

long call_first_field(void)
{
    struct OneLong value = return_first_field();
    return value.value;
}

struct Nested {
    struct OneLong inner;
};

struct Nested return_nested(void);

long call_nested(struct Nested *ptr)
{
    *ptr = return_nested();
    return return_nested().inner.value;
}

struct Pointer {
    int *ptr;
};

struct Pointer return_pointer(void);

int coerce_pointer(struct Pointer value)
{
    return *value.ptr;
}

int call_pointer(void)
{
    struct Pointer value = return_pointer();
    return *value.ptr + coerce_pointer(return_pointer());
}

struct BitFields {
    unsigned kind : 16;
    unsigned size : 8;
    unsigned alignment : 8;
};

struct BitFields return_bitfields(void);

unsigned coerce_bitfields(struct BitFields value)
{
    return value.size;
}

unsigned call_bitfields(void)
{
    struct BitFields value = return_bitfields();
    return value.kind + coerce_bitfields(return_bitfields());
}

struct PartialBitField {
    unsigned value : 8;
};

struct PartialBitField return_partial_bitfield(void);

unsigned coerce_partial_bitfield(struct PartialBitField value)
{
    return value.value;
}

unsigned call_partial_bitfield(void)
{
    struct PartialBitField value = return_partial_bitfield();
    return value.value;
}

struct Pair32 return_pair(void);

int call_pair(void)
{
    struct Pair32 value = return_pair();
    return value.first;
}

struct NineBytes return_nine_bytes(void);

int call_nine_bytes(void)
{
    struct NineBytes value = return_nine_bytes();
    return value.bytes[8];
}

struct Floats {
    float values[3];
};

struct Floats return_floats(void);

float call_floats(void)
{
    struct Floats value = return_floats();
    return value.values[2];
}

union Number {
    long integer;
    double real;
};

union Number return_number(void);

long call_number(void)
{
    union Number value = return_number();
    return value.integer;
}
