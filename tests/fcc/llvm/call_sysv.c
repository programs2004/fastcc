// RUN: %cc -target x86_64-unknown-linux-gnu -S -emit-llvm -o - %s | FileCheck %s
// RUN: %cc -target x86_64-apple-darwin -S -emit-llvm -o - %s | FileCheck %s

struct pair {
    long a;
    long b;
};

struct big {
    long a;
    long b;
    long c;
    long d;
};

struct pair proto_sysv_pair(struct pair a, struct pair b)
{
    // CHECK-LABEL: define {{%struct\.[0-9]+}} @proto_sysv_pair({{%struct\.[0-9]+}} %0, {{%struct\.[0-9]+}} %1)
    a.a += b.a;
    a.b += b.b;
    return a;
}

struct big proto_sysv_big(struct big a, struct big b)
{
    // CHECK-LABEL: define void @proto_sysv_big(ptr dead_on_unwind noalias writable sret({{%struct\.[0-9]+}}) align 8 %0, ptr noundef byval({{%struct\.[0-9]+}}) align 8 %1, ptr noundef byval({{%struct\.[0-9]+}}) align 8 %2)
    a.a += b.a;
    a.b += b.b;
    a.c += b.c;
    a.d += b.d;
    return a;
}

extern struct pair callee_pair(struct pair a, struct pair b);
extern struct big callee_big(struct big a, struct big b);

long call_sysv(struct pair a, struct pair b, struct big x, struct big y)
{
    // CHECK-LABEL: define i64 @call_sysv(
    // CHECK-SAME: {{%struct\.[0-9]+}} %0, {{%struct\.[0-9]+}} %1, ptr noundef byval({{%struct\.[0-9]+}}) align 8 %2, ptr noundef byval({{%struct\.[0-9]+}}) align 8 %3
    struct pair p = callee_pair(a, b);
    struct big q = callee_big(x, y);
    return p.a + q.a;

    // CHECK: [[PAIR_CALL:%[a-z_0-9]+]] = call {{%struct\.[0-9]+}} @callee_pair({{%struct\.[0-9]+}} {{%[a-z_0-9]+}}, {{%struct\.[0-9]+}} {{%[a-z_0-9]+}})
    // CHECK: call void @callee_big(ptr dead_on_unwind writable sret({{%struct\.[0-9]+}}) align 8 {{%[a-z_0-9]+}}, ptr noundef byval({{%struct\.[0-9]+}}) align 8 {{%[a-z_0-9]+}}, ptr noundef byval({{%struct\.[0-9]+}}) align 8 {{%[a-z_0-9]+}})
}
