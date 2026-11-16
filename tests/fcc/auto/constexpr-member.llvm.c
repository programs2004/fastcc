// RUN: %cc -fllvm -std=gnu23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.fcc.ll %s
// RUN: clang -std=gnu23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.clang.ll %s
// RUN: llvm-diff %t.aarch64-linux.fcc.ll %t.aarch64-linux.clang.ll
// RUN: %cc -fllvm -std=gnu23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.fcc.ll %s
// RUN: clang -std=gnu23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.clang.ll %s
// RUN: llvm-diff %t.aarch64-darwin.fcc.ll %t.aarch64-darwin.clang.ll
// RUN: %cc -fllvm -std=gnu23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.fcc.ll %s
// RUN: clang -std=gnu23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.clang.ll %s
// RUN: llvm-diff %t.x86_64-linux.fcc.ll %t.x86_64-linux.clang.ll
// RUN: %cc -fllvm -std=gnu23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.fcc.ll %s
// RUN: clang -std=gnu23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.clang.ll %s
// RUN: llvm-diff %t.x86_64-darwin.fcc.ll %t.x86_64-darwin.clang.ll

struct S {
    unsigned char first;
    unsigned char second;
};

constexpr struct S s = {11, 53};

int read_first(void)
{
    return s.first;
}

int read_second(void)
{
    return s.second;
}

static_assert((&s)->first == 11);
static_assert((&s)->second == 53);

int read_first_arrow(void)
{
    return (&s)->first;
}

int read_second_arrow(void)
{
    return (&s)->second;
}

constexpr const char text[] = "ABC";
constexpr char text_char = (text + 1)[1];
constexpr struct S pairs[2] = {{1, 2}, {3, 4}};
constexpr int matrix[2][3] = {{1, 2, 3}, {4}};

static_assert(text_char == 'C');
static_assert(*(text + 2) == 'C');
static_assert(text[3] == '\0');
static_assert("xyz"[1] == 'y');
static_assert(*&"xyz"[2] == 'z');
static_assert(matrix[1][0] == 4);
static_assert(matrix[1][2] == 0);
static_assert(*matrix[1] == 4);
static_assert((*(matrix + 1))[0] == 4);
static_assert(pairs[1].second == 4);
static_assert((pairs + 1)->first == 3);

char read_text_subscript(void)
{
    return (text + 1)[1];
}

char read_text_deref(void)
{
    return *(text + 2);
}

int read_matrix(void)
{
    return matrix[1][0];
}

int read_pairs_member(void)
{
    return pairs[1].second;
}

int read_pairs_arrow(void)
{
    return (pairs + 1)->first;
}

static_assert((int){5} == 5);
static_assert((double){1.5} == 1.5);

const volatile int volatile_value = 5;
const int const_value = 7;

int read_volatile_value(void)
{
    return volatile_value;
}

int read_const_value(void)
{
    return const_value;
}

static_assert(!__builtin_constant_p(((const volatile struct S *)&s)->first));

int read_volatile_member(void)
{
    return ((const volatile struct S *)&s)->first;
}
