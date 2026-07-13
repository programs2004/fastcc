// RUN: %cc -target aarch64-unknown-linux-gnu -S -emit-llvm -o - %s | FileCheck %s

#include <stdarg.h>

struct twoi {
    long a;
    long b;
};

struct s2f {
    float a;
    float b;
};

struct s3f {
    float a;
    float b;
    float c;
};

struct s4f {
    float a;
    float b;
    float c;
    float d;
};

struct hfa2d {
    double a;
    double b;
};

struct hfa5d {
    double a;
    double b;
    double c;
    double d;
    double e;
};

struct big {
    long a;
    long b;
    long c;
};

int aapcs64_int(int tag, ...)
{
    // CHECK-LABEL: define i32 @aapcs64_int(i32 noundef %0, ...)
    va_list ap;
    va_start(ap, tag);
    int v = va_arg(ap, int);
    va_end(ap);
    return v;

    // CHECK: [[I_AP:%[a-z_0-9]+]] = alloca [1 x {{%struct\.[0-9]+}}], align 8
    // CHECK: call void @llvm.va_start.p0(ptr [[I_AP]])
    // CHECK: [[I_GR_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[I_AP]], i64 24
    // CHECK: [[I_GR_OFFS:%[a-z_0-9]+]] = load i32, ptr [[I_GR_PTR]], align 4
    // CHECK: [[I_EARLY_ONSTACK:%[a-z_0-9]+]] = icmp sge i32 [[I_GR_OFFS]], 0
    // CHECK: br i1 [[I_EARLY_ONSTACK]], label %[[I_ONSTACK:[a-z_.0-9]+]], label %[[I_MAYBE_REG:[a-z_.0-9]+]]
    // CHECK: [[I_MAYBE_REG]]
    // CHECK: [[I_NEW_GR:%[a-z_0-9]+]] = add i32 [[I_GR_OFFS]], 8
    // CHECK: store i32 [[I_NEW_GR]], ptr [[I_GR_PTR]], align 4
    // CHECK: [[I_INREG:%[a-z_0-9]+]] = icmp sle i32 [[I_NEW_GR]], 0
    // CHECK: br i1 [[I_INREG]], label %[[I_REG:[a-z_.0-9]+]], label %[[I_ONSTACK]]
    // CHECK: [[I_REG]]
    // CHECK: [[I_GR_TOP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[I_AP]], i64 8
    // CHECK: [[I_GR_TOP:%[a-z_0-9]+]] = load ptr, ptr [[I_GR_TOP_PTR]], align 8
    // CHECK: [[I_REG_ADDR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[I_GR_TOP]], i32 [[I_GR_OFFS]]
    // CHECK: br label %[[I_END:[a-z_.0-9]+]]
    // CHECK: [[I_ONSTACK]]
    // CHECK: [[I_OV_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[I_AP]], i64 0
    // CHECK: [[I_STACK_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[I_OV_PTR]], align 8
    // CHECK: [[I_NEW_STACK:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[I_STACK_ADDR]], i64 8
    // CHECK: store ptr [[I_NEW_STACK]], ptr [[I_OV_PTR]], align 8
    // CHECK: br label %[[I_END]]
    // CHECK: [[I_END]]
    // CHECK: [[I_ADDR:%[a-z_0-9]+]] = phi ptr [ [[I_REG_ADDR]], %[[I_REG]] ], [ [[I_STACK_ADDR]], %[[I_ONSTACK]] ]
    // CHECK: [[I_VAL:%[a-z_0-9]+]] = load i32, ptr [[I_ADDR]], align 4
}

unsigned int aapcs64_uint(int tag, ...)
{
    // CHECK-LABEL: define i32 @aapcs64_uint(i32 noundef %0, ...)
    va_list ap;
    va_start(ap, tag);
    unsigned int v = va_arg(ap, unsigned int);
    va_end(ap);
    return v;

    // CHECK: [[UI_AP:%[a-z_0-9]+]] = alloca [1 x {{%struct\.[0-9]+}}], align 8
    // CHECK: call void @llvm.va_start.p0(ptr [[UI_AP]])
    // CHECK: [[UI_GR_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[UI_AP]], i64 24
    // CHECK: [[UI_GR_OFFS:%[a-z_0-9]+]] = load i32, ptr [[UI_GR_PTR]], align 4
    // CHECK: [[UI_EARLY_ONSTACK:%[a-z_0-9]+]] = icmp sge i32 [[UI_GR_OFFS]], 0
    // CHECK: br i1 [[UI_EARLY_ONSTACK]], label %[[UI_ONSTACK:[a-z_.0-9]+]], label %[[UI_MAYBE_REG:[a-z_.0-9]+]]
    // CHECK: [[UI_MAYBE_REG]]
    // CHECK: [[UI_NEW_GR:%[a-z_0-9]+]] = add i32 [[UI_GR_OFFS]], 8
    // CHECK: store i32 [[UI_NEW_GR]], ptr [[UI_GR_PTR]], align 4
    // CHECK: [[UI_INREG:%[a-z_0-9]+]] = icmp sle i32 [[UI_NEW_GR]], 0
    // CHECK: br i1 [[UI_INREG]], label %[[UI_REG:[a-z_.0-9]+]], label %[[UI_ONSTACK]]
    // CHECK: [[UI_REG]]
    // CHECK: [[UI_GR_TOP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[UI_AP]], i64 8
    // CHECK: [[UI_GR_TOP:%[a-z_0-9]+]] = load ptr, ptr [[UI_GR_TOP_PTR]], align 8
    // CHECK: [[UI_REG_ADDR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[UI_GR_TOP]], i32 [[UI_GR_OFFS]]
    // CHECK: br label %[[UI_END:[a-z_.0-9]+]]
    // CHECK: [[UI_ONSTACK]]
    // CHECK: [[UI_OV_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[UI_AP]], i64 0
    // CHECK: [[UI_STACK_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[UI_OV_PTR]], align 8
    // CHECK: [[UI_NEW_STACK:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[UI_STACK_ADDR]], i64 8
    // CHECK: store ptr [[UI_NEW_STACK]], ptr [[UI_OV_PTR]], align 8
    // CHECK: br label %[[UI_END]]
    // CHECK: [[UI_END]]
    // CHECK: [[UI_ADDR:%[a-z_0-9]+]] = phi ptr [ [[UI_REG_ADDR]], %[[UI_REG]] ], [ [[UI_STACK_ADDR]], %[[UI_ONSTACK]] ]
    // CHECK: [[UI_VAL:%[a-z_0-9]+]] = load i32, ptr [[UI_ADDR]], align 4
}

long aapcs64_long(int tag, ...)
{
    // CHECK-LABEL: define i64 @aapcs64_long(i32 noundef %0, ...)
    va_list ap;
    va_start(ap, tag);
    long v = va_arg(ap, long);
    va_end(ap);
    return v;

    // CHECK: [[L_AP:%[a-z_0-9]+]] = alloca [1 x {{%struct\.[0-9]+}}], align 8
    // CHECK: call void @llvm.va_start.p0(ptr [[L_AP]])
    // CHECK: [[L_GR_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[L_AP]], i64 24
    // CHECK: [[L_GR_OFFS:%[a-z_0-9]+]] = load i32, ptr [[L_GR_PTR]], align 4
    // CHECK: [[L_EARLY_ONSTACK:%[a-z_0-9]+]] = icmp sge i32 [[L_GR_OFFS]], 0
    // CHECK: br i1 [[L_EARLY_ONSTACK]], label %[[L_ONSTACK:[a-z_.0-9]+]], label %[[L_MAYBE_REG:[a-z_.0-9]+]]
    // CHECK: [[L_MAYBE_REG]]
    // CHECK: [[L_NEW_GR:%[a-z_0-9]+]] = add i32 [[L_GR_OFFS]], 8
    // CHECK: store i32 [[L_NEW_GR]], ptr [[L_GR_PTR]], align 4
    // CHECK: [[L_INREG:%[a-z_0-9]+]] = icmp sle i32 [[L_NEW_GR]], 0
    // CHECK: br i1 [[L_INREG]], label %[[L_REG:[a-z_.0-9]+]], label %[[L_ONSTACK]]
    // CHECK: [[L_REG]]
    // CHECK: [[L_GR_TOP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[L_AP]], i64 8
    // CHECK: [[L_GR_TOP:%[a-z_0-9]+]] = load ptr, ptr [[L_GR_TOP_PTR]], align 8
    // CHECK: [[L_REG_ADDR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[L_GR_TOP]], i32 [[L_GR_OFFS]]
    // CHECK: br label %[[L_END:[a-z_.0-9]+]]
    // CHECK: [[L_ONSTACK]]
    // CHECK: [[L_OV_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[L_AP]], i64 0
    // CHECK: [[L_STACK_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[L_OV_PTR]], align 8
    // CHECK: [[L_NEW_STACK:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[L_STACK_ADDR]], i64 8
    // CHECK: store ptr [[L_NEW_STACK]], ptr [[L_OV_PTR]], align 8
    // CHECK: br label %[[L_END]]
    // CHECK: [[L_END]]
    // CHECK: [[L_ADDR:%[a-z_0-9]+]] = phi ptr [ [[L_REG_ADDR]], %[[L_REG]] ], [ [[L_STACK_ADDR]], %[[L_ONSTACK]] ]
    // CHECK: [[L_VAL:%[a-z_0-9]+]] = load i64, ptr [[L_ADDR]], align 8
}

unsigned long aapcs64_ulong(int tag, ...)
{
    // CHECK-LABEL: define i64 @aapcs64_ulong(i32 noundef %0, ...)
    va_list ap;
    va_start(ap, tag);
    unsigned long v = va_arg(ap, unsigned long);
    va_end(ap);
    return v;

    // CHECK: [[UL_AP:%[a-z_0-9]+]] = alloca [1 x {{%struct\.[0-9]+}}], align 8
    // CHECK: call void @llvm.va_start.p0(ptr [[UL_AP]])
    // CHECK: [[UL_GR_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[UL_AP]], i64 24
    // CHECK: [[UL_GR_OFFS:%[a-z_0-9]+]] = load i32, ptr [[UL_GR_PTR]], align 4
    // CHECK: [[UL_EARLY_ONSTACK:%[a-z_0-9]+]] = icmp sge i32 [[UL_GR_OFFS]], 0
    // CHECK: br i1 [[UL_EARLY_ONSTACK]], label %[[UL_ONSTACK:[a-z_.0-9]+]], label %[[UL_MAYBE_REG:[a-z_.0-9]+]]
    // CHECK: [[UL_MAYBE_REG]]
    // CHECK: [[UL_NEW_GR:%[a-z_0-9]+]] = add i32 [[UL_GR_OFFS]], 8
    // CHECK: store i32 [[UL_NEW_GR]], ptr [[UL_GR_PTR]], align 4
    // CHECK: [[UL_INREG:%[a-z_0-9]+]] = icmp sle i32 [[UL_NEW_GR]], 0
    // CHECK: br i1 [[UL_INREG]], label %[[UL_REG:[a-z_.0-9]+]], label %[[UL_ONSTACK]]
    // CHECK: [[UL_REG]]
    // CHECK: [[UL_GR_TOP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[UL_AP]], i64 8
    // CHECK: [[UL_GR_TOP:%[a-z_0-9]+]] = load ptr, ptr [[UL_GR_TOP_PTR]], align 8
    // CHECK: [[UL_REG_ADDR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[UL_GR_TOP]], i32 [[UL_GR_OFFS]]
    // CHECK: br label %[[UL_END:[a-z_.0-9]+]]
    // CHECK: [[UL_ONSTACK]]
    // CHECK: [[UL_OV_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[UL_AP]], i64 0
    // CHECK: [[UL_STACK_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[UL_OV_PTR]], align 8
    // CHECK: [[UL_NEW_STACK:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[UL_STACK_ADDR]], i64 8
    // CHECK: store ptr [[UL_NEW_STACK]], ptr [[UL_OV_PTR]], align 8
    // CHECK: br label %[[UL_END]]
    // CHECK: [[UL_END]]
    // CHECK: [[UL_ADDR:%[a-z_0-9]+]] = phi ptr [ [[UL_REG_ADDR]], %[[UL_REG]] ], [ [[UL_STACK_ADDR]], %[[UL_ONSTACK]] ]
    // CHECK: [[UL_VAL:%[a-z_0-9]+]] = load i64, ptr [[UL_ADDR]], align 8
}

long long aapcs64_ll(int tag, ...)
{
    // CHECK-LABEL: define i64 @aapcs64_ll(i32 noundef %0, ...)
    va_list ap;
    va_start(ap, tag);
    long long v = va_arg(ap, long long);
    va_end(ap);
    return v;

    // CHECK: [[LL_AP:%[a-z_0-9]+]] = alloca [1 x {{%struct\.[0-9]+}}], align 8
    // CHECK: call void @llvm.va_start.p0(ptr [[LL_AP]])
    // CHECK: [[LL_GR_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[LL_AP]], i64 24
    // CHECK: [[LL_GR_OFFS:%[a-z_0-9]+]] = load i32, ptr [[LL_GR_PTR]], align 4
    // CHECK: [[LL_EARLY_ONSTACK:%[a-z_0-9]+]] = icmp sge i32 [[LL_GR_OFFS]], 0
    // CHECK: br i1 [[LL_EARLY_ONSTACK]], label %[[LL_ONSTACK:[a-z_.0-9]+]], label %[[LL_MAYBE_REG:[a-z_.0-9]+]]
    // CHECK: [[LL_MAYBE_REG]]
    // CHECK: [[LL_NEW_GR:%[a-z_0-9]+]] = add i32 [[LL_GR_OFFS]], 8
    // CHECK: store i32 [[LL_NEW_GR]], ptr [[LL_GR_PTR]], align 4
    // CHECK: [[LL_INREG:%[a-z_0-9]+]] = icmp sle i32 [[LL_NEW_GR]], 0
    // CHECK: br i1 [[LL_INREG]], label %[[LL_REG:[a-z_.0-9]+]], label %[[LL_ONSTACK]]
    // CHECK: [[LL_REG]]
    // CHECK: [[LL_GR_TOP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[LL_AP]], i64 8
    // CHECK: [[LL_GR_TOP:%[a-z_0-9]+]] = load ptr, ptr [[LL_GR_TOP_PTR]], align 8
    // CHECK: [[LL_REG_ADDR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[LL_GR_TOP]], i32 [[LL_GR_OFFS]]
    // CHECK: br label %[[LL_END:[a-z_.0-9]+]]
    // CHECK: [[LL_ONSTACK]]
    // CHECK: [[LL_OV_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[LL_AP]], i64 0
    // CHECK: [[LL_STACK_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[LL_OV_PTR]], align 8
    // CHECK: [[LL_NEW_STACK:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[LL_STACK_ADDR]], i64 8
    // CHECK: store ptr [[LL_NEW_STACK]], ptr [[LL_OV_PTR]], align 8
    // CHECK: br label %[[LL_END]]
    // CHECK: [[LL_END]]
    // CHECK: [[LL_ADDR:%[a-z_0-9]+]] = phi ptr [ [[LL_REG_ADDR]], %[[LL_REG]] ], [ [[LL_STACK_ADDR]], %[[LL_ONSTACK]] ]
    // CHECK: [[LL_VAL:%[a-z_0-9]+]] = load i64, ptr [[LL_ADDR]], align 8
}

unsigned long long aapcs64_ull(int tag, ...)
{
    // CHECK-LABEL: define i64 @aapcs64_ull(i32 noundef %0, ...)
    va_list ap;
    va_start(ap, tag);
    unsigned long long v = va_arg(ap, unsigned long long);
    va_end(ap);
    return v;

    // CHECK: [[ULL_AP:%[a-z_0-9]+]] = alloca [1 x {{%struct\.[0-9]+}}], align 8
    // CHECK: call void @llvm.va_start.p0(ptr [[ULL_AP]])
    // CHECK: [[ULL_GR_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[ULL_AP]], i64 24
    // CHECK: [[ULL_GR_OFFS:%[a-z_0-9]+]] = load i32, ptr [[ULL_GR_PTR]], align 4
    // CHECK: [[ULL_EARLY_ONSTACK:%[a-z_0-9]+]] = icmp sge i32 [[ULL_GR_OFFS]], 0
    // CHECK: br i1 [[ULL_EARLY_ONSTACK]], label %[[ULL_ONSTACK:[a-z_.0-9]+]], label %[[ULL_MAYBE_REG:[a-z_.0-9]+]]
    // CHECK: [[ULL_MAYBE_REG]]
    // CHECK: [[ULL_NEW_GR:%[a-z_0-9]+]] = add i32 [[ULL_GR_OFFS]], 8
    // CHECK: store i32 [[ULL_NEW_GR]], ptr [[ULL_GR_PTR]], align 4
    // CHECK: [[ULL_INREG:%[a-z_0-9]+]] = icmp sle i32 [[ULL_NEW_GR]], 0
    // CHECK: br i1 [[ULL_INREG]], label %[[ULL_REG:[a-z_.0-9]+]], label %[[ULL_ONSTACK]]
    // CHECK: [[ULL_REG]]
    // CHECK: [[ULL_GR_TOP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[ULL_AP]], i64 8
    // CHECK: [[ULL_GR_TOP:%[a-z_0-9]+]] = load ptr, ptr [[ULL_GR_TOP_PTR]], align 8
    // CHECK: [[ULL_REG_ADDR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[ULL_GR_TOP]], i32 [[ULL_GR_OFFS]]
    // CHECK: br label %[[ULL_END:[a-z_.0-9]+]]
    // CHECK: [[ULL_ONSTACK]]
    // CHECK: [[ULL_OV_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[ULL_AP]], i64 0
    // CHECK: [[ULL_STACK_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[ULL_OV_PTR]], align 8
    // CHECK: [[ULL_NEW_STACK:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[ULL_STACK_ADDR]], i64 8
    // CHECK: store ptr [[ULL_NEW_STACK]], ptr [[ULL_OV_PTR]], align 8
    // CHECK: br label %[[ULL_END]]
    // CHECK: [[ULL_END]]
    // CHECK: [[ULL_ADDR:%[a-z_0-9]+]] = phi ptr [ [[ULL_REG_ADDR]], %[[ULL_REG]] ], [ [[ULL_STACK_ADDR]], %[[ULL_ONSTACK]] ]
    // CHECK: [[ULL_VAL:%[a-z_0-9]+]] = load i64, ptr [[ULL_ADDR]], align 8
}

double aapcs64_double(int tag, ...)
{
    // CHECK-LABEL: define double @aapcs64_double(i32 noundef %0, ...)
    va_list ap;
    va_start(ap, tag);
    double v = va_arg(ap, double);
    va_end(ap);
    return v;

    // CHECK: [[D_AP:%[a-z_0-9]+]] = alloca [1 x {{%struct\.[0-9]+}}], align 8
    // CHECK: call void @llvm.va_start.p0(ptr [[D_AP]])
    // CHECK: [[D_VR_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[D_AP]], i64 28
    // CHECK: [[D_VR_OFFS:%[a-z_0-9]+]] = load i32, ptr [[D_VR_PTR]], align 4
    // CHECK: [[D_EARLY_ONSTACK:%[a-z_0-9]+]] = icmp sge i32 [[D_VR_OFFS]], 0
    // CHECK: br i1 [[D_EARLY_ONSTACK]], label %[[D_ONSTACK:[a-z_.0-9]+]], label %[[D_MAYBE_REG:[a-z_.0-9]+]]
    // CHECK: [[D_MAYBE_REG]]
    // CHECK: [[D_NEW_VR:%[a-z_0-9]+]] = add i32 [[D_VR_OFFS]], 16
    // CHECK: store i32 [[D_NEW_VR]], ptr [[D_VR_PTR]], align 4
    // CHECK: [[D_INREG:%[a-z_0-9]+]] = icmp sle i32 [[D_NEW_VR]], 0
    // CHECK: br i1 [[D_INREG]], label %[[D_REG:[a-z_.0-9]+]], label %[[D_ONSTACK]]
    // CHECK: [[D_REG]]
    // CHECK: [[D_VR_TOP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[D_AP]], i64 16
    // CHECK: [[D_VR_TOP:%[a-z_0-9]+]] = load ptr, ptr [[D_VR_TOP_PTR]], align 8
    // CHECK: [[D_REG_ADDR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[D_VR_TOP]], i32 [[D_VR_OFFS]]
    // CHECK: br label %[[D_END:[a-z_.0-9]+]]
    // CHECK: [[D_ONSTACK]]
    // CHECK: [[D_OV_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[D_AP]], i64 0
    // CHECK: [[D_STACK_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[D_OV_PTR]], align 8
    // CHECK: [[D_NEW_STACK:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[D_STACK_ADDR]], i64 8
    // CHECK: store ptr [[D_NEW_STACK]], ptr [[D_OV_PTR]], align 8
    // CHECK: br label %[[D_END]]
    // CHECK: [[D_END]]
    // CHECK: [[D_ADDR:%[a-z_0-9]+]] = phi ptr [ [[D_REG_ADDR]], %[[D_REG]] ], [ [[D_STACK_ADDR]], %[[D_ONSTACK]] ]
    // CHECK: [[D_VAL:%[a-z_0-9]+]] = load double, ptr [[D_ADDR]], align 8
}

long double aapcs64_ldouble(int tag, ...)
{
    // CHECK-LABEL: define fp128 @aapcs64_ldouble(i32 noundef %0, ...)
    va_list ap;
    va_start(ap, tag);
    long double v = va_arg(ap, long double);
    va_end(ap);
    return v;

    // CHECK: [[LD_AP:%[a-z_0-9]+]] = alloca [1 x {{%struct\.[0-9]+}}], align 8
    // CHECK: call void @llvm.va_start.p0(ptr [[LD_AP]])
    // CHECK: [[LD_VR_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[LD_AP]], i64 28
    // CHECK: [[LD_VR_OFFS:%[a-z_0-9]+]] = load i32, ptr [[LD_VR_PTR]], align 4
    // CHECK: [[LD_EARLY_ONSTACK:%[a-z_0-9]+]] = icmp sge i32 [[LD_VR_OFFS]], 0
    // CHECK: br i1 [[LD_EARLY_ONSTACK]], label %[[LD_ONSTACK:[a-z_.0-9]+]], label %[[LD_MAYBE_REG:[a-z_.0-9]+]]
    // CHECK: [[LD_MAYBE_REG]]
    // CHECK: [[LD_NEW_VR:%[a-z_0-9]+]] = add i32 [[LD_VR_OFFS]], 16
    // CHECK: store i32 [[LD_NEW_VR]], ptr [[LD_VR_PTR]], align 4
    // CHECK: [[LD_INREG:%[a-z_0-9]+]] = icmp sle i32 [[LD_NEW_VR]], 0
    // CHECK: br i1 [[LD_INREG]], label %[[LD_REG:[a-z_.0-9]+]], label %[[LD_ONSTACK]]
    // CHECK: [[LD_REG]]
    // CHECK: [[LD_VR_TOP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[LD_AP]], i64 16
    // CHECK: [[LD_VR_TOP:%[a-z_0-9]+]] = load ptr, ptr [[LD_VR_TOP_PTR]], align 8
    // CHECK: [[LD_REG_ADDR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[LD_VR_TOP]], i32 [[LD_VR_OFFS]]
    // CHECK: br label %[[LD_END:[a-z_.0-9]+]]
    // CHECK: [[LD_ONSTACK]]
    // CHECK: [[LD_OV_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[LD_AP]], i64 0
    // CHECK: [[LD_STACK_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[LD_OV_PTR]], align 8
    // CHECK: [[LD_NEW_STACK:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[LD_STACK_ADDR]], i64 16
    // CHECK: store ptr [[LD_NEW_STACK]], ptr [[LD_OV_PTR]], align 8
    // CHECK: br label %[[LD_END]]
    // CHECK: [[LD_END]]
    // CHECK: [[LD_ADDR:%[a-z_0-9]+]] = phi ptr [ [[LD_REG_ADDR]], %[[LD_REG]] ], [ [[LD_STACK_ADDR]], %[[LD_ONSTACK]] ]
    // CHECK: [[LD_VAL:%[a-z_0-9]+]] = load fp128, ptr [[LD_ADDR]], align 16
}

struct s2f aapcs64_hfa2(int tag, ...)
{
    // CHECK-LABEL: define {{.*}}{{%struct\.[0-9]+}} @aapcs64_hfa2(i32 noundef %0, ...)
    va_list ap;
    va_start(ap, tag);
    struct s2f v = va_arg(ap, struct s2f);
    va_end(ap);
    return v;

    // CHECK: [[H2_RETURN:%[a-z_0-9]+]] = alloca {{%struct\.[0-9]+}}, align 4
    // CHECK: [[H2_TAG:%[a-z_0-9]+]] = alloca i32, align 4
    // CHECK: [[H2_AP:%[a-z_0-9]+]] = alloca [1 x {{%struct\.[0-9]+}}], align 8
    // CHECK: [[H2_REG_IN:%[a-z_0-9]+]] = alloca [2 x float], align 4
    // CHECK: call void @llvm.va_start.p0(ptr [[H2_AP]])
    // CHECK: [[H2_GR_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[H2_AP]], i64 28
    // CHECK: [[H2_GR_OFFS:%[a-z_0-9]+]] = load i32, ptr [[H2_GR_PTR]], align 4
    // CHECK: [[H2_EARLY_ONSTACK:%[a-z_0-9]+]] = icmp sge i32 [[H2_GR_OFFS]], 0
    // CHECK: br i1 [[H2_EARLY_ONSTACK]], label %[[H2_ONSTACK:[a-z_.0-9]+]], label %[[H2_MAYBE_REG:[a-z_.0-9]+]]
    // CHECK: [[H2_MAYBE_REG]]
    // CHECK: [[H2_NEW_GR:%[a-z_0-9]+]] = add i32 [[H2_GR_OFFS]], 32
    // CHECK: store i32 [[H2_NEW_GR]], ptr [[H2_GR_PTR]], align 4
    // CHECK: [[H2_INREG:%[a-z_0-9]+]] = icmp sle i32 [[H2_NEW_GR]], 0
    // CHECK: br i1 [[H2_INREG]], label %[[H2_REG:[a-z_.0-9]+]], label %[[H2_ONSTACK]]
    // CHECK: [[H2_REG]]
    // CHECK: [[H2_GR_TOP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[H2_AP]], i64 16
    // CHECK: [[H2_GR_TOP:%[a-z_0-9]+]] = load ptr, ptr [[H2_GR_TOP_PTR]], align 8
    // CHECK: [[H2_REG_ADDR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[H2_GR_TOP]], i32 [[H2_GR_OFFS]]
    // CHECK: br label %[[H2_END:[a-z_.0-9]+]]
    // CHECK: [[H2_ONSTACK]]
    // CHECK: [[H2_OV_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[H2_AP]], i64 0
    // CHECK: [[H2_STACK_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[H2_OV_PTR]], align 8
    // CHECK: [[H2_NEW_STACK:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[H2_STACK_ADDR]], i64 8
    // CHECK: store ptr [[H2_NEW_STACK]], ptr [[H2_OV_PTR]], align 8
    // CHECK: br label %[[H2_END]]
    // CHECK: [[H2_END]]
    // CHECK: [[H2_ADDR:%[a-z_0-9]+]] = phi ptr [ [[H2_REG_IN]], %[[H2_REG]] ], [ [[H2_STACK_ADDR]], %[[H2_ONSTACK]] ]
    // CHECK: call void @llvm.memcpy.p0.p0.i64(ptr align {{[0-9]+}} [[H2_RETURN]], ptr align {{[0-9]+}} [[H2_ADDR]], i64 8, i1 false)
}

struct s3f aapcs64_hfa3(int tag, ...)
{
    // CHECK-LABEL: define {{.*}}{{%struct\.[0-9]+}} @aapcs64_hfa3(i32 noundef %0, ...)
    va_list ap;
    va_start(ap, tag);
    struct s3f v = va_arg(ap, struct s3f);
    va_end(ap);
    return v;

    // CHECK: [[H3_RETURN:%[a-z_0-9]+]] = alloca {{%struct\.[0-9]+}}, align 4
    // CHECK: [[H3_TAG:%[a-z_0-9]+]] = alloca i32, align 4
    // CHECK: [[H3_AP:%[a-z_0-9]+]] = alloca [1 x {{%struct\.[0-9]+}}], align 8
    // CHECK: [[H3_REG_IN:%[a-z_0-9]+]] = alloca [3 x float], align 4
    // CHECK: call void @llvm.va_start.p0(ptr [[H3_AP]])
    // CHECK: [[H3_GR_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[H3_AP]], i64 28
    // CHECK: [[H3_GR_OFFS:%[a-z_0-9]+]] = load i32, ptr [[H3_GR_PTR]], align 4
    // CHECK: [[H3_EARLY_ONSTACK:%[a-z_0-9]+]] = icmp sge i32 [[H3_GR_OFFS]], 0
    // CHECK: br i1 [[H3_EARLY_ONSTACK]], label %[[H3_ONSTACK:[a-z_.0-9]+]], label %[[H3_MAYBE_REG:[a-z_.0-9]+]]
    // CHECK: [[H3_MAYBE_REG]]
    // CHECK: [[H3_NEW_GR:%[a-z_0-9]+]] = add i32 [[H3_GR_OFFS]], 48
    // CHECK: store i32 [[H3_NEW_GR]], ptr [[H3_GR_PTR]], align 4
    // CHECK: [[H3_INREG:%[a-z_0-9]+]] = icmp sle i32 [[H3_NEW_GR]], 0
    // CHECK: br i1 [[H3_INREG]], label %[[H3_REG:[a-z_.0-9]+]], label %[[H3_ONSTACK]]
    // CHECK: [[H3_REG]]
    // CHECK: [[H3_GR_TOP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[H3_AP]], i64 16
    // CHECK: [[H3_GR_TOP:%[a-z_0-9]+]] = load ptr, ptr [[H3_GR_TOP_PTR]], align 8
    // CHECK: [[H3_REG_ADDR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[H3_GR_TOP]], i32 [[H3_GR_OFFS]]
    // CHECK: br label %[[H3_END:[a-z_.0-9]+]]
    // CHECK: [[H3_ONSTACK]]
    // CHECK: [[H3_OV_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[H3_AP]], i64 0
    // CHECK: [[H3_STACK_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[H3_OV_PTR]], align 8
    // CHECK: [[H3_NEW_STACK:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[H3_STACK_ADDR]], i64 16
    // CHECK: store ptr [[H3_NEW_STACK]], ptr [[H3_OV_PTR]], align 8
    // CHECK: br label %[[H3_END]]
    // CHECK: [[H3_END]]
    // CHECK: [[H3_ADDR:%[a-z_0-9]+]] = phi ptr [ [[H3_REG_IN]], %[[H3_REG]] ], [ [[H3_STACK_ADDR]], %[[H3_ONSTACK]] ]
    // CHECK: call void @llvm.memcpy.p0.p0.i64(ptr align {{[0-9]+}} [[H3_RETURN]], ptr align {{[0-9]+}} [[H3_ADDR]], i64 12, i1 false)
}

struct s4f aapcs64_hfa4(int tag, ...)
{
    // CHECK-LABEL: define {{.*}}{{%struct\.[0-9]+}} @aapcs64_hfa4(i32 noundef %0, ...)
    va_list ap;
    va_start(ap, tag);
    struct s4f v = va_arg(ap, struct s4f);
    va_end(ap);
    return v;

    // CHECK: [[H4_RETURN:%[a-z_0-9]+]] = alloca {{%struct\.[0-9]+}}, align 4
    // CHECK: [[H4_TAG:%[a-z_0-9]+]] = alloca i32, align 4
    // CHECK: [[H4_AP:%[a-z_0-9]+]] = alloca [1 x {{%struct\.[0-9]+}}], align 8
    // CHECK: [[H4_REG_IN:%[a-z_0-9]+]] = alloca [4 x float], align 4
    // CHECK: call void @llvm.va_start.p0(ptr [[H4_AP]])
    // CHECK: [[H4_GR_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[H4_AP]], i64 28
    // CHECK: [[H4_GR_OFFS:%[a-z_0-9]+]] = load i32, ptr [[H4_GR_PTR]], align 4
    // CHECK: [[H4_EARLY_ONSTACK:%[a-z_0-9]+]] = icmp sge i32 [[H4_GR_OFFS]], 0
    // CHECK: br i1 [[H4_EARLY_ONSTACK]], label %[[H4_ONSTACK:[a-z_.0-9]+]], label %[[H4_MAYBE_REG:[a-z_.0-9]+]]
    // CHECK: [[H4_MAYBE_REG]]
    // CHECK: [[H4_NEW_GR:%[a-z_0-9]+]] = add i32 [[H4_GR_OFFS]], 64
    // CHECK: store i32 [[H4_NEW_GR]], ptr [[H4_GR_PTR]], align 4
    // CHECK: [[H4_INREG:%[a-z_0-9]+]] = icmp sle i32 [[H4_NEW_GR]], 0
    // CHECK: br i1 [[H4_INREG]], label %[[H4_REG:[a-z_.0-9]+]], label %[[H4_ONSTACK]]
    // CHECK: [[H4_REG]]
    // CHECK: [[H4_GR_TOP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[H4_AP]], i64 16
    // CHECK: [[H4_GR_TOP:%[a-z_0-9]+]] = load ptr, ptr [[H4_GR_TOP_PTR]], align 8
    // CHECK: [[H4_REG_ADDR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[H4_GR_TOP]], i32 [[H4_GR_OFFS]]
    // CHECK: br label %[[H4_END:[a-z_.0-9]+]]
    // CHECK: [[H4_ONSTACK]]
    // CHECK: [[H4_OV_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[H4_AP]], i64 0
    // CHECK: [[H4_STACK_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[H4_OV_PTR]], align 8
    // CHECK: [[H4_NEW_STACK:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[H4_STACK_ADDR]], i64 16
    // CHECK: store ptr [[H4_NEW_STACK]], ptr [[H4_OV_PTR]], align 8
    // CHECK: br label %[[H4_END]]
    // CHECK: [[H4_END]]
    // CHECK: [[H4_ADDR:%[a-z_0-9]+]] = phi ptr [ [[H4_REG_IN]], %[[H4_REG]] ], [ [[H4_STACK_ADDR]], %[[H4_ONSTACK]] ]
    // CHECK: call void @llvm.memcpy.p0.p0.i64(ptr align {{[0-9]+}} [[H4_RETURN]], ptr align {{[0-9]+}} [[H4_ADDR]], i64 16, i1 false)
}

struct twoi aapcs64_gp2(int tag, ...)
{
    // CHECK-LABEL: define [2 x i64] @aapcs64_gp2(i32 noundef %0, ...)
    va_list ap;
    va_start(ap, tag);
    struct twoi v = va_arg(ap, struct twoi);
    va_end(ap);
    return v;

    // CHECK: [[G2_AP:%[a-z_0-9]+]] = alloca [1 x {{%struct\.[0-9]+}}], align 8
    // CHECK: call void @llvm.va_start.p0(ptr [[G2_AP]])
    // CHECK: [[G2_GR_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[G2_AP]], i64 24
    // CHECK: [[G2_GR_OFFS:%[a-z_0-9]+]] = load i32, ptr [[G2_GR_PTR]], align 4
    // CHECK: [[G2_EARLY_ONSTACK:%[a-z_0-9]+]] = icmp sge i32 [[G2_GR_OFFS]], 0
    // CHECK: br i1 [[G2_EARLY_ONSTACK]], label %[[G2_ONSTACK:[a-z_.0-9]+]], label %[[G2_MAYBE_REG:[a-z_.0-9]+]]
    // CHECK: [[G2_MAYBE_REG]]
    // CHECK: [[G2_NEW_GR:%[a-z_0-9]+]] = add i32 [[G2_GR_OFFS]], 16
    // CHECK: store i32 [[G2_NEW_GR]], ptr [[G2_GR_PTR]], align 4
    // CHECK: [[G2_INREG:%[a-z_0-9]+]] = icmp sle i32 [[G2_NEW_GR]], 0
    // CHECK: br i1 [[G2_INREG]], label %[[G2_REG:[a-z_.0-9]+]], label %[[G2_ONSTACK]]
    // CHECK: [[G2_REG]]
    // CHECK: [[G2_GR_TOP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[G2_AP]], i64 8
    // CHECK: [[G2_GR_TOP:%[a-z_0-9]+]] = load ptr, ptr [[G2_GR_TOP_PTR]], align 8
    // CHECK: [[G2_REG_ADDR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[G2_GR_TOP]], i32 [[G2_GR_OFFS]]
    // CHECK: br label %[[G2_END:[a-z_.0-9]+]]
    // CHECK: [[G2_ONSTACK]]
    // CHECK: [[G2_OV_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[G2_AP]], i64 0
    // CHECK: [[G2_STACK_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[G2_OV_PTR]], align 8
    // CHECK: [[G2_NEW_STACK:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[G2_STACK_ADDR]], i64 16
    // CHECK: store ptr [[G2_NEW_STACK]], ptr [[G2_OV_PTR]], align 8
    // CHECK: br label %[[G2_END]]
    // CHECK: [[G2_END]]
    // CHECK: [[G2_ADDR:%[a-z_0-9]+]] = phi ptr [ [[G2_REG_ADDR]], %[[G2_REG]] ], [ [[G2_STACK_ADDR]], %[[G2_ONSTACK]] ]
    // CHECK: call void @llvm.memcpy.p0.p0.i64(ptr align {{[0-9]+}} [[G2_TMP:%[a-z_0-9]+]], ptr align {{[0-9]+}} [[G2_ADDR]], i64 16, i1 false)
}

struct big aapcs64_indirect(int tag, ...)
{
    // CHECK-LABEL: define void @aapcs64_indirect(ptr dead_on_unwind noalias writable sret({{%struct\.[0-9]+}}) align 8 %0, i32 noundef %1, ...)
    va_list ap;
    va_start(ap, tag);
    struct big v = va_arg(ap, struct big);
    va_end(ap);
    return v;

    // CHECK: [[IN_AP:%[a-z_0-9]+]] = alloca [1 x {{%struct\.[0-9]+}}], align 8
    // CHECK: call void @llvm.va_start.p0(ptr [[IN_AP]])
    // CHECK: [[IN_GR_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[IN_AP]], i64 24
    // CHECK: [[IN_GR_OFFS:%[a-z_0-9]+]] = load i32, ptr [[IN_GR_PTR]], align 4
    // CHECK: [[IN_EARLY_ONSTACK:%[a-z_0-9]+]] = icmp sge i32 [[IN_GR_OFFS]], 0
    // CHECK: br i1 [[IN_EARLY_ONSTACK]], label %[[IN_ONSTACK:[a-z_.0-9]+]], label %[[IN_MAYBE_REG:[a-z_.0-9]+]]
    // CHECK: [[IN_MAYBE_REG]]
    // CHECK: [[IN_NEW_GR:%[a-z_0-9]+]] = add i32 [[IN_GR_OFFS]], 24
    // CHECK: store i32 [[IN_NEW_GR]], ptr [[IN_GR_PTR]], align 4
    // CHECK: [[IN_INREG:%[a-z_0-9]+]] = icmp sle i32 [[IN_NEW_GR]], 0
    // CHECK: br i1 [[IN_INREG]], label %[[IN_REG:[a-z_.0-9]+]], label %[[IN_ONSTACK]]
    // CHECK: [[IN_REG]]
    // CHECK: [[IN_GR_TOP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[IN_AP]], i64 8
    // CHECK: [[IN_GR_TOP:%[a-z_0-9]+]] = load ptr, ptr [[IN_GR_TOP_PTR]], align 8
    // CHECK: [[IN_REG_ADDR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[IN_GR_TOP]], i32 [[IN_GR_OFFS]]
    // CHECK: br label %[[IN_END:[a-z_.0-9]+]]
    // CHECK: [[IN_ONSTACK]]
    // CHECK: [[IN_OV_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[IN_AP]], i64 0
    // CHECK: [[IN_STACK_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[IN_OV_PTR]], align 8
    // CHECK: [[IN_NEW_STACK:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[IN_STACK_ADDR]], i64 24
    // CHECK: store ptr [[IN_NEW_STACK]], ptr [[IN_OV_PTR]], align 8
    // CHECK: br label %[[IN_END]]
    // CHECK: [[IN_END]]
    // CHECK: [[IN_PTR_ADDR:%[a-z_0-9]+]] = phi ptr [ [[IN_REG_ADDR]], %[[IN_REG]] ], [ [[IN_STACK_ADDR]], %[[IN_ONSTACK]] ]
    // CHECK: [[IN_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[IN_PTR_ADDR]], align 8
    // CHECK: call void @llvm.memcpy.p0.p0.i64(ptr align {{[0-9]+}} [[IN_TMP:%[a-z_0-9]+]], ptr align {{[0-9]+}} [[IN_ADDR]], i64 24, i1 false)
}

void *aapcs64_ptr(int tag, ...)
{
    // CHECK-LABEL: define ptr @aapcs64_ptr(i32 noundef %0, ...)
    va_list ap;
    va_start(ap, tag);
    void *v = va_arg(ap, void *);
    va_end(ap);
    return v;

    // CHECK: [[PTR_AP:%[a-z_0-9]+]] = alloca [1 x {{%struct\.[0-9]+}}], align 8
    // CHECK: call void @llvm.va_start.p0(ptr [[PTR_AP]])
    // CHECK: [[PTR_GR_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[PTR_AP]], i64 24
    // CHECK: [[PTR_GR_OFFS:%[a-z_0-9]+]] = load i32, ptr [[PTR_GR_PTR]], align 4
    // CHECK: [[PTR_EARLY_ONSTACK:%[a-z_0-9]+]] = icmp sge i32 [[PTR_GR_OFFS]], 0
    // CHECK: br i1 [[PTR_EARLY_ONSTACK]], label %[[PTR_ONSTACK:[a-z_.0-9]+]], label %[[PTR_MAYBE_REG:[a-z_.0-9]+]]
    // CHECK: [[PTR_MAYBE_REG]]
    // CHECK: [[PTR_NEW_GR:%[a-z_0-9]+]] = add i32 [[PTR_GR_OFFS]], 8
    // CHECK: store i32 [[PTR_NEW_GR]], ptr [[PTR_GR_PTR]], align 4
    // CHECK: [[PTR_INREG:%[a-z_0-9]+]] = icmp sle i32 [[PTR_NEW_GR]], 0
    // CHECK: br i1 [[PTR_INREG]], label %[[PTR_REG:[a-z_.0-9]+]], label %[[PTR_ONSTACK]]
    // CHECK: [[PTR_REG]]
    // CHECK: [[PTR_GR_TOP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[PTR_AP]], i64 8
    // CHECK: [[PTR_GR_TOP:%[a-z_0-9]+]] = load ptr, ptr [[PTR_GR_TOP_PTR]], align 8
    // CHECK: [[PTR_REG_ADDR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[PTR_GR_TOP]], i32 [[PTR_GR_OFFS]]
    // CHECK: br label %[[PTR_END:[a-z_.0-9]+]]
    // CHECK: [[PTR_ONSTACK]]
    // CHECK: [[PTR_OV_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[PTR_AP]], i64 0
    // CHECK: [[PTR_STACK_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[PTR_OV_PTR]], align 8
    // CHECK: [[PTR_NEW_STACK:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[PTR_STACK_ADDR]], i64 8
    // CHECK: store ptr [[PTR_NEW_STACK]], ptr [[PTR_OV_PTR]], align 8
    // CHECK: br label %[[PTR_END]]
    // CHECK: [[PTR_END]]
    // CHECK: [[PTR_ADDR:%[a-z_0-9]+]] = phi ptr [ [[PTR_REG_ADDR]], %[[PTR_REG]] ], [ [[PTR_STACK_ADDR]], %[[PTR_ONSTACK]] ]
    // CHECK: [[PTR_VAL:%[a-z_0-9]+]] = load ptr, ptr [[PTR_ADDR]], align 8
}

struct hfa2d aapcs64_hfa2d(int tag, ...)
{
    // CHECK-LABEL: define {{.*}}{{%struct\.[0-9]+}} @aapcs64_hfa2d(i32 noundef %0, ...)
    va_list ap;
    va_start(ap, tag);
    struct hfa2d v = va_arg(ap, struct hfa2d);
    va_end(ap);
    return v;

    // CHECK: [[D2_RETURN:%[a-z_0-9]+]] = alloca {{%struct\.[0-9]+}}, align 8
    // CHECK: [[D2_TAG:%[a-z_0-9]+]] = alloca i32, align 4
    // CHECK: [[D2_AP:%[a-z_0-9]+]] = alloca [1 x {{%struct\.[0-9]+}}], align 8
    // CHECK: [[D2_REG_IN:%[a-z_0-9]+]] = alloca [2 x double], align 8
    // CHECK: call void @llvm.va_start.p0(ptr [[D2_AP]])
    // CHECK: [[D2_GR_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[D2_AP]], i64 28
    // CHECK: [[D2_GR_OFFS:%[a-z_0-9]+]] = load i32, ptr [[D2_GR_PTR]], align 4
    // CHECK: [[D2_EARLY_ONSTACK:%[a-z_0-9]+]] = icmp sge i32 [[D2_GR_OFFS]], 0
    // CHECK: br i1 [[D2_EARLY_ONSTACK]], label %[[D2_ONSTACK:[a-z_.0-9]+]], label %[[D2_MAYBE_REG:[a-z_.0-9]+]]
    // CHECK: [[D2_MAYBE_REG]]
    // CHECK: [[D2_NEW_GR:%[a-z_0-9]+]] = add i32 [[D2_GR_OFFS]], 32
    // CHECK: store i32 [[D2_NEW_GR]], ptr [[D2_GR_PTR]], align 4
    // CHECK: [[D2_INREG:%[a-z_0-9]+]] = icmp sle i32 [[D2_NEW_GR]], 0
    // CHECK: br i1 [[D2_INREG]], label %[[D2_REG:[a-z_.0-9]+]], label %[[D2_ONSTACK]]
    // CHECK: [[D2_REG]]
    // CHECK: [[D2_GR_TOP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[D2_AP]], i64 16
    // CHECK: [[D2_GR_TOP:%[a-z_0-9]+]] = load ptr, ptr [[D2_GR_TOP_PTR]], align 8
    // CHECK: [[D2_REG_ADDR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[D2_GR_TOP]], i32 [[D2_GR_OFFS]]
    // CHECK: br label %[[D2_END:[a-z_.0-9]+]]
    // CHECK: [[D2_ONSTACK]]
    // CHECK: [[D2_OV_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[D2_AP]], i64 0
    // CHECK: [[D2_STACK_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[D2_OV_PTR]], align 8
    // CHECK: [[D2_NEW_STACK:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[D2_STACK_ADDR]], i64 16
    // CHECK: store ptr [[D2_NEW_STACK]], ptr [[D2_OV_PTR]], align 8
    // CHECK: br label %[[D2_END]]
    // CHECK: [[D2_END]]
    // CHECK: [[D2_ADDR:%[a-z_0-9]+]] = phi ptr [ [[D2_REG_IN]], %[[D2_REG]] ], [ [[D2_STACK_ADDR]], %[[D2_ONSTACK]] ]
    // CHECK: call void @llvm.memcpy.p0.p0.i64(ptr align {{[0-9]+}} [[D2_RETURN]], ptr align {{[0-9]+}} [[D2_ADDR]], i64 16, i1 false)
}

struct hfa5d aapcs64_hfa5d(int tag, ...)
{
    // CHECK-LABEL: define void @aapcs64_hfa5d(ptr dead_on_unwind noalias writable sret({{%struct\.[0-9]+}}) align 8 %0, i32 noundef %1, ...)
    va_list ap;
    va_start(ap, tag);
    struct hfa5d v = va_arg(ap, struct hfa5d);
    va_end(ap);
    return v;

    // CHECK: [[D5_AP:%[a-z_0-9]+]] = alloca [1 x {{%struct\.[0-9]+}}], align 8
    // CHECK: call void @llvm.va_start.p0(ptr [[D5_AP]])
    // CHECK: [[D5_GR_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[D5_AP]], i64 24
    // CHECK: [[D5_GR_OFFS:%[a-z_0-9]+]] = load i32, ptr [[D5_GR_PTR]], align 4
    // CHECK: [[D5_EARLY_ONSTACK:%[a-z_0-9]+]] = icmp sge i32 [[D5_GR_OFFS]], 0
    // CHECK: br i1 [[D5_EARLY_ONSTACK]], label %[[D5_ONSTACK:[a-z_.0-9]+]], label %[[D5_MAYBE_REG:[a-z_.0-9]+]]
    // CHECK: [[D5_MAYBE_REG]]
    // CHECK: [[D5_NEW_GR:%[a-z_0-9]+]] = add i32 [[D5_GR_OFFS]], 40
    // CHECK: store i32 [[D5_NEW_GR]], ptr [[D5_GR_PTR]], align 4
    // CHECK: [[D5_INREG:%[a-z_0-9]+]] = icmp sle i32 [[D5_NEW_GR]], 0
    // CHECK: br i1 [[D5_INREG]], label %[[D5_REG:[a-z_.0-9]+]], label %[[D5_ONSTACK]]
    // CHECK: [[D5_REG]]
    // CHECK: [[D5_GR_TOP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[D5_AP]], i64 8
    // CHECK: [[D5_GR_TOP:%[a-z_0-9]+]] = load ptr, ptr [[D5_GR_TOP_PTR]], align 8
    // CHECK: [[D5_REG_ADDR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[D5_GR_TOP]], i32 [[D5_GR_OFFS]]
    // CHECK: br label %[[D5_END:[a-z_.0-9]+]]
    // CHECK: [[D5_ONSTACK]]
    // CHECK: [[D5_OV_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[D5_AP]], i64 0
    // CHECK: [[D5_STACK_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[D5_OV_PTR]], align 8
    // CHECK: [[D5_NEW_STACK:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[D5_STACK_ADDR]], i64 40
    // CHECK: store ptr [[D5_NEW_STACK]], ptr [[D5_OV_PTR]], align 8
    // CHECK: br label %[[D5_END]]
    // CHECK: [[D5_END]]
    // CHECK: [[D5_PTR_ADDR:%[a-z_0-9]+]] = phi ptr [ [[D5_REG_ADDR]], %[[D5_REG]] ], [ [[D5_STACK_ADDR]], %[[D5_ONSTACK]] ]
    // CHECK: [[D5_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[D5_PTR_ADDR]], align 8
    // CHECK: call void @llvm.memcpy.p0.p0.i64(ptr align {{[0-9]+}} %0, ptr align {{[0-9]+}} [[D5_ADDR]], i64 40, i1 false)
}
