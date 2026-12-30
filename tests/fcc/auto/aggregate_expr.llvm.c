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

struct Large {
    long values[3];
};

struct Large make_large(long value)
{
    return (struct Large){{value, value + 1, value + 2}};
}

struct Large return_empty(void)
{
    return (struct Large){};
}

void assign_empty(struct Large *dst)
{
    *dst = (struct Large){};
}

void assign_conditional_empty(int cond, struct Large *dst, struct Large *src)
{
    *dst = cond ? (struct Large){} : *src;
}

void discard_conditional(int cond, struct Large *lhs, struct Large *rhs)
{
    cond ? *lhs : *rhs;
}

void assign_conditional(int cond, struct Large *dst, struct Large *lhs, struct Large *rhs)
{
    *dst = cond ? *lhs : *rhs;
}

struct Large return_conditional(int cond, struct Large *lhs, struct Large *rhs)
{
    return cond ? *lhs : *rhs;
}

long init_conditional(int cond, struct Large *lhs, struct Large *rhs)
{
    struct Large value = cond ? *lhs : *rhs;
    return value.values[0];
}

void assign_conditional_call(int cond, struct Large *dst)
{
    *dst = cond ? make_large(1) : make_large(2);
}

struct Large return_conditional_call(int cond)
{
    return cond ? make_large(1) : make_large(2);
}

struct Large return_assignment(struct Large *dst, struct Large *src)
{
    return *dst = *src;
}

struct Large return_comma(struct Large *src)
{
    return (0, *src);
}

struct Large return_stmt_expr(struct Large *src)
{
    return ({
        0;
        *src;
    });
}

int scalar_select(int cond)
{
    return cond ? 1 : 2;
}

int scalar_branch(int cond, int *lhs, int *rhs)
{
    return cond ? *lhs : *rhs;
}

void void_conditional(int cond)
{
    cond ? (void)0 : (void)0;
}

struct Pair {
    int first;
    int second;
};

int initialize_nested_designator(int value)
{
    struct Pair pairs[2] = {[1].first = scalar_select(value)};
    return pairs[1].first;
}

struct Sparse {
    long values[8];
};

struct Sparse initialize_conditional_list(int cond)
{
    struct Sparse value = cond ? (struct Sparse){{1}} : (struct Sparse){{2}};
    return value;
}

struct Empty {};

void assign_empty_struct(struct Empty *dst, struct Empty *src)
{
    *dst = *src;
}

void initialize_empty_va_arg(__builtin_va_list ap)
{
    struct Empty value = __builtin_va_arg(ap, struct Empty);
}

int branch_comma(int lhs, int rhs)
{
    if ((lhs, !rhs)) {
        return 1;
    }

    while ((lhs, lhs && rhs)) {
        lhs--;
    }

    return lhs;
}

long initialize_array_tail(int value)
{
    long array[3][3] = {{value, 1, 1}};
    return array[2][2];
}
