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

static_assert(sizeof(_BitInt(7)) == 1 && _Alignof(_BitInt(7)) == 1);
static_assert(sizeof(_BitInt(12)) == 2 && _Alignof(_BitInt(12)) == 2);
static_assert(sizeof(_BitInt(24)) == 4 && _Alignof(_BitInt(24)) == 4);
static_assert(sizeof(_BitInt(33)) == 8 && _Alignof(_BitInt(33)) == 8);
static_assert(sizeof(_BitInt(65)) == 16);
static_assert(sizeof(unsigned _BitInt(100)) == 16);
static_assert(sizeof(_BitInt(128)) == 16);

struct Mixed {
    _BitInt(7) small;
    unsigned _BitInt(65) wide;
    _BitInt(12) array[2];
    _BitInt(24) middle;
    char tail;
};

struct Padded {
    char head;
    _BitInt(65) value;
};

union Overlay {
    _BitInt(24) value;
    char bytes[5];
};

_BitInt(65) global_wide;
unsigned _BitInt(7) global_small = 3;
_BitInt(24) global_negative = -5;
_BitInt(12) global_array[3] = {1, -2, 3};
struct Mixed global_mixed = {-1, 5, {2, -3}, 7, 'x'};
unsigned _BitInt(100) global_hundred = 5;
bool global_bool = true;

_BitInt(65) callee_wide(_BitInt(65) value);
unsigned _BitInt(33) callee_odd(unsigned _BitInt(33) value);
_BitInt(7) callee_small(_BitInt(7) value);

_BitInt(65) local_wide(_BitInt(65) value)
{
    _BitInt(65) result = value + 1;
    return result;
}

_BitInt(7) param_signed(_BitInt(7) value)
{
    return value;
}

unsigned _BitInt(7) param_unsigned(unsigned _BitInt(7) value)
{
    return value * 2;
}

unsigned _BitInt(1) single_bit(unsigned _BitInt(1) value)
{
    unsigned _BitInt(1) copy = value;
    return copy;
}

_BitInt(32) canonical(_BitInt(32) value)
{
    _BitInt(32) copy = value;
    return copy;
}

_BitInt(128) full_width(_BitInt(128) value)
{
    _BitInt(128) copy = value;
    return copy;
}

_BitInt(65) two_returns(int cond, _BitInt(65) value)
{
    if (cond)
        return value;

    return 3;
}

void members(struct Mixed *mixed, _BitInt(7) small, _BitInt(65) *wide)
{
    mixed->small = small;
    mixed->wide += *wide;
    mixed->array[1]++;
    global_wide = *wide;
    global_small = small;
    mixed->middle = -mixed->middle;
}

struct Mixed copy_record(struct Mixed *mixed)
{
    struct Mixed copy = *mixed;
    copy.middle = 3;
    return copy;
}

_BitInt(24) *stride(_BitInt(24) *pointer, int index)
{
    return pointer + index;
}

_BitInt(33) local_array(int index)
{
    _BitInt(33) array[4] = {1, 2, index, 4};
    return array[index] + global_array[index];
}

unsigned _BitInt(100) shift_wide(unsigned _BitInt(100) value, unsigned _BitInt(100) *out)
{
    *out = value << 3;
    return *out >> 1;
}

_BitInt(24) select_value(int cond, _BitInt(24) lhs, _BitInt(24) rhs)
{
    return cond ? lhs : rhs;
}

_BitInt(17) compound_literal(void)
{
    return (_BitInt(17)){-9};
}

_BitInt(65) call_wide(_BitInt(65) *value)
{
    return callee_wide(*value) + callee_wide(3);
}

unsigned _BitInt(33) call_odd(unsigned _BitInt(33) value)
{
    return callee_odd(value) * callee_odd(1);
}

_BitInt(7) call_small(_BitInt(7) value)
{
    _BitInt(7) result = callee_small(value);
    return result;
}

_BitInt(24) variadic(int count, ...)
{
    __builtin_va_list args;
    __builtin_va_start(args, count);
    _BitInt(24) value = __builtin_va_arg(args, _BitInt(24));
    __builtin_va_end(args);
    return value;
}

int union_member(union Overlay *overlay, int value)
{
    overlay->value = value;
    return overlay->value;
}

_BitInt(65) by_value(struct Padded padded)
{
    return padded.value;
}

_BitInt(65) local_record(int value)
{
    struct Padded padded = {1, value};
    return padded.value;
}

int increment(_BitInt(12) *value)
{
    return (*value)++ + --(*value);
}

_BitInt(12) compound_assign(_BitInt(12) *value, int rhs)
{
    *value += rhs;
    *value <<= 1;
    return *value;
}

bool to_bool(_BitInt(24) *value)
{
    return *value;
}
