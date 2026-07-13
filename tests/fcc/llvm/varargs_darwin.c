// RUN: %cc -target aarch64-apple-darwin -S -emit-llvm -o - %s | FileCheck %s

#include <stdarg.h>

struct pair {
    long a;
    long b;
};

struct big {
    long a;
    long b;
    long c;
};

struct pair darwin_pair(int tag, ...)
{
    // CHECK-LABEL: define [2 x i64] @darwin_pair(i32 noundef %0, ...)
    va_list ap;
    va_start(ap, tag);
    struct pair v = va_arg(ap, struct pair);
    va_end(ap);
    return v;

    // CHECK: [[PAIR_AP:%[a-z_0-9]+]] = alloca ptr, align 8
    // CHECK: call void @llvm.va_start.p0(ptr [[PAIR_AP]])
    // CHECK: [[PAIR_STACK:%[a-z_0-9]+]] = load ptr, ptr [[PAIR_AP]], align 8
    // CHECK: [[PAIR_NEXT:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[PAIR_STACK]], i64 16
    // CHECK: store ptr [[PAIR_NEXT]], ptr [[PAIR_AP]], align 8
    // CHECK: call void @llvm.memcpy.p0.p0.i64(ptr align {{[0-9]+}} [[PAIR_TMP:%[a-z_0-9]+]], ptr align {{[0-9]+}} [[PAIR_STACK]], i64 16, i1 false)
}

struct big darwin_big(int tag, ...)
{
    // CHECK-LABEL: define void @darwin_big(ptr dead_on_unwind noalias writable sret({{%struct\.[0-9]+}}) align 8 %0, i32 noundef %1, ...)
    va_list ap;
    va_start(ap, tag);
    struct big v = va_arg(ap, struct big);
    va_end(ap);
    return v;

    // CHECK: [[BIG_AP:%[a-z_0-9]+]] = alloca ptr, align 8
    // CHECK: call void @llvm.va_start.p0(ptr [[BIG_AP]])
    // CHECK: [[BIG_SLOT:%[a-z_0-9]+]] = load ptr, ptr [[BIG_AP]], align 8
    // CHECK: [[BIG_NEXT:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[BIG_SLOT]], i64 8
    // CHECK: store ptr [[BIG_NEXT]], ptr [[BIG_AP]], align 8
    // CHECK: [[BIG_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[BIG_SLOT]], align 8
    // CHECK: call void @llvm.memcpy.p0.p0.i64(ptr align {{[0-9]+}} [[BIG_TMP:%[a-z_0-9]+]], ptr align {{[0-9]+}} [[BIG_ADDR]], i64 24, i1 false)
}
