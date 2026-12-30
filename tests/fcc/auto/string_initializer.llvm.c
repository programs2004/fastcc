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

#include <stddef.h>

struct S {
    char zName[7];
};

struct S a = {"second"};
struct S designated = {.zName = "second"};
struct S nested = {{"second"}};
char b[] = {"second"};
char matrix[2][4] = {"x", "y"};

void f(void)
{
    struct S local = {"second"};
    struct S local_designated = {.zName = "second"};
    struct S local_nested = {{"second"}};
    char c[10] = {"second"};
    char local_matrix[2][4] = {{"x"}, {"y"}};
}

static_assert(sizeof(b) == 7);
static_assert(sizeof(matrix) == 8);
static_assert("" && 1);
static_assert("" ? 1 : 0);
static_assert((bool)"");

const char *string_pointer = "second";
const char *string_pointers[] = {"second", "second", "x"};
const wchar_t *wide_string_pointer = L"second";

const char *string_select(int value)
{
    return value ? "second" : "x";
}

long wide_character(int index)
{
    return L"second"[index];
}
