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
    // CHECK-LABEL: define { i64, i64 } @proto_sysv_pair({ i64, i64 } %0, { i64, i64 } %1)
    a.a += b.a;
    a.b += b.b;
    return a;
}

struct big proto_sysv_big(struct big a, struct big b)
{
    // CHECK-LABEL: define void @proto_sysv_big(ptr dead_on_unwind noalias writable sret(%struct.big) align 8 %0, ptr noundef byval(%struct.big) align 8 %1, ptr noundef byval(%struct.big) align 8 %2)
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
    // CHECK-SAME: { i64, i64 } %0, { i64, i64 } %1, ptr noundef byval(%struct.big) align 8 %2, ptr noundef byval(%struct.big) align 8 %3
    struct pair p = callee_pair(a, b);
    struct big q = callee_big(x, y);
    return p.a + q.a;

    // CHECK: [[PAIR_CALL:%[a-z_0-9]+]] = call { i64, i64 } @callee_pair({ i64, i64 } {{%[a-z_0-9]+}}, { i64, i64 } {{%[a-z_0-9]+}})
    // CHECK: call void @callee_big(ptr dead_on_unwind writable sret(%struct.big) align 8 {{%[a-z_0-9]+}}, ptr noundef byval(%struct.big) align 8 {{%[a-z_0-9]+}}, ptr noundef byval(%struct.big) align 8 {{%[a-z_0-9]+}})
}
