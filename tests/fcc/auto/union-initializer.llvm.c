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

union Value {
    char byte;
    int word;
    long wide;
};

struct Tagged {
    int kind;
    union Value value;
};

union Nested {
    union Value value;
    long long bits[2];
};

struct Large {
    long words[8];
    union Value value;
};

struct Pair {
    union Value value;
    int next;
};

struct Anonymous {
    union {
        int word;
        char byte;
    };
    int next;
};

union Wrapper {
    struct {
        int first;
        int second;
    } pair;
    long wide;
};

union Bytes {
    int word;
    char bytes[4];
    struct {
        short low;
        short high;
    } halves;
};

struct Holder {
    union Bytes bytes;
    int next;
};

constexpr struct Tagged tagged = {.kind = 1, .value.word = 2};
static_assert(tagged.kind == 1 && tagged.value.word == 2);

constexpr struct Pair pair = {.value.byte = 3, 4};
static_assert(pair.value.byte == 3 && pair.next == 4);

constexpr struct Anonymous anonymous = {.byte = 5, 6};
static_assert(anonymous.byte == 5 && anonymous.next == 6);

constexpr union Wrapper wrapper = {.pair.first = 7, 8};
static_assert(wrapper.pair.first == 7 && wrapper.pair.second == 8);

constexpr union Value override_member = {.byte = 1, .wide = 2};
static_assert(override_member.wide == 2);

constexpr union Bytes discard_subobject = {.bytes[1] = 3, .word = 4};
static_assert(discard_subobject.word == 4);

constexpr union Bytes positional_then_designated = {7, .halves.high = 9};
static_assert(positional_then_designated.halves.low == 0 && positional_then_designated.halves.high == 9);

constexpr union Bytes struct_member_twice = {.halves.low = 1, .halves.high = 2};
static_assert(struct_member_twice.halves.low == 1 && struct_member_twice.halves.high == 2);

constexpr struct Holder nested_override = {.bytes.bytes[1] = 1, .bytes.word = 5, 9};
static_assert(nested_override.bytes.word == 5 && nested_override.next == 9);

constexpr struct Holder braced_override = {{.bytes[2] = 1, .word = 3}, 4};
static_assert(braced_override.bytes.word == 3 && braced_override.next == 4);

union Value first_member(char byte)
{
    union Value value = {byte};
    return value;
}

union Value designated_member(int word)
{
    union Value value = {.word = word};
    return value;
}

union Value largest_member(long wide)
{
    union Value value = {.wide = wide};
    return value;
}

union Value empty_initializer(void)
{
    union Value value = {};
    return value;
}

struct Tagged nested_designator(int kind, int word)
{
    return (struct Tagged){.kind = kind, .value.word = word};
}

union Nested nested_union(char byte)
{
    union Nested nested = {.value.byte = byte};
    return nested;
}

void assign_compound_literal(union Value *dst, char byte)
{
    *dst = (union Value){.byte = byte};
}

long zeroed_destination(char byte)
{
    struct Large large = {.value.byte = byte};
    return large.words[0] + large.value.byte;
}

struct Pair union_then_next(char byte, int next)
{
    return (struct Pair){.value.byte = byte, next};
}

struct Anonymous anonymous_union_then_next(char byte, int next)
{
    struct Anonymous value = {.byte = byte, next};
    return value;
}

union Wrapper struct_member_then_next(int first, int second)
{
    union Wrapper value = {.pair.first = first, second};
    return value;
}

union Value override_designated(char byte, long wide)
{
    union Value value = {.byte = byte, .wide = wide};
    return value;
}

union Bytes discard_previous_member(char byte, int word)
{
    union Bytes value = {.bytes[1] = byte, .word = word};
    return value;
}

union Bytes switch_to_array_member(int word, char byte)
{
    union Bytes value = {.word = word, .bytes[2] = byte};
    return value;
}

union Bytes keep_same_member(char first, char second)
{
    union Bytes value = {.bytes[1] = first, .bytes[3] = second};
    return value;
}

union Bytes array_member_then_positional(char first, char second, char third)
{
    union Bytes value = {.bytes[1] = first, second, third};
    return value;
}

union Bytes positional_then_struct_member(int word, short high)
{
    union Bytes value = {word, .halves.high = high};
    return value;
}

struct Holder nested_union_override(char byte, int word, int next)
{
    struct Holder value = {.bytes.bytes[1] = byte, .bytes.word = word, next};
    return value;
}
