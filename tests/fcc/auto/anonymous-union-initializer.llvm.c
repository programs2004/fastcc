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

struct Value {
    union {
        struct {
            int kind;
        };
        struct {
            int type;
        } named;
    };
    int bits;
};

static struct Value integer_type = {.kind = 4, .bits = 1};

int read_type(void)
{
    return integer_type.kind + integer_type.bits;
}

struct Cluster {
    int kind;
    union {
        int block;
        struct {
            int first;
            int count;
        };
    };
};

constexpr struct Cluster constant_cluster = {.kind = 2, .first = 5, .count = 3};
static_assert(constant_cluster.first == 5 && constant_cluster.count == 3);

struct Cluster make_cluster(int first, int count)
{
    return (struct Cluster){.kind = 2, .first = first, .count = count};
}

int read_cluster(int first)
{
    struct Cluster cluster = {.kind = 1, .first = first};
    return cluster.first + cluster.count;
}
