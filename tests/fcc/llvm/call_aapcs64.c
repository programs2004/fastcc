// RUN: %cc -target aarch64-unknown-linux-gnu -S -emit-llvm -o - %s | FileCheck %s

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

struct hfa2d {
    double a;
    double b;
};

struct pair proto_aapcs64_pair(struct pair a, struct pair b)
{
    // CHECK-LABEL: define {{.*}}[2 x i64] @proto_aapcs64_pair([2 x i64] %0, [2 x i64] %1)
    a.a += b.a;
    a.b += b.b;
    return a;
}

struct big proto_aapcs64_big(struct big a, struct big b)
{
    // CHECK-LABEL: define {{.*}}void @proto_aapcs64_big(ptr {{.*}}sret({{%struct\.[0-9]+}}) align 8 %0, ptr {{.*}}noundef %1, ptr {{.*}}noundef %2)
    a.a += b.a;
    a.b += b.b;
    a.c += b.c;
    a.d += b.d;
    return a;
}

struct hfa2d proto_aapcs64_hfa(struct hfa2d a, struct hfa2d b)
{
    // CHECK-LABEL: define {{.*}}{{%struct\.[0-9]+}} @proto_aapcs64_hfa([2 x double] {{.*}}%0, [2 x double] {{.*}}%1)
    a.a += b.a;
    a.b += b.b;
    return a;
}

extern struct pair callee_pair(struct pair a, struct pair b);
extern struct big callee_big(struct big a, struct big b);
extern struct hfa2d callee_hfa(struct hfa2d a, struct hfa2d b);

long call_aapcs64(struct pair a, struct pair b, struct big x, struct big y, struct hfa2d h1, struct hfa2d h2)
{
    // CHECK-LABEL: define {{.*}}i64 @call_aapcs64(
    // CHECK-SAME: [2 x i64] %0, [2 x i64] %1, ptr {{.*}}noundef %2, ptr {{.*}}noundef %3, [2 x double] {{.*}}%4, [2 x double] {{.*}}%5
    struct pair p = callee_pair(a, b);
    struct big q = callee_big(x, y);
    struct hfa2d h = callee_hfa(h1, h2);
    return p.a + q.a + (long)h.a;

    // CHECK: [[PAIR_CALL:%[a-z_0-9]+]] = call [2 x i64] @callee_pair([2 x i64] {{%[a-z_0-9]+}}, [2 x i64] {{%[a-z_0-9]+}})
    // CHECK: call void @callee_big(ptr {{.*}}sret({{%struct\.[0-9]+}}) align 8 {{%[a-z_0-9]+}}, ptr {{.*}}noundef {{%[a-z_0-9]+}}, ptr {{.*}}noundef {{%[a-z_0-9]+}})
    // CHECK: [[HFA_CALL:%[a-z_0-9]+]] = call {{%struct\.[0-9]+}} @callee_hfa([2 x double] {{.*}}{{%[a-z_0-9]+}}, [2 x double] {{.*}}{{%[a-z_0-9]+}})
}
