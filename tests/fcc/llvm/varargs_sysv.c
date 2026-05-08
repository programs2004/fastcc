// RUN: %cc -target x86_64-unknown-linux-gnu -S -emit-llvm -o - %s | FileCheck %s
// RUN: %cc -target x86_64-apple-darwin -S -emit-llvm -o - %s | FileCheck %s

#include <stdarg.h>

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

struct mixdi {
    double d;
    long i;
};

int sysv_int(int tag, ...)
{
    // CHECK-LABEL: define i32 @sysv_int(i32 noundef %0, ...)
    va_list ap;
    va_start(ap, tag);
    int v = va_arg(ap, int);
    va_end(ap);
    return v;

    // CHECK: [[I_AP:%[a-z_0-9]+]] = alloca [1 x %struct.__va_list_tag], align 8
    // CHECK: call void @llvm.va_start.p0(ptr [[I_AP]])
    // CHECK: [[I_GP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[I_AP]], i64 0
    // CHECK: [[I_GP_OFFS:%[a-z_0-9]+]] = load i32, ptr [[I_GP_PTR]], align 4
    // CHECK: [[I_REG_OK:%[a-z_0-9]+]] = icmp ule i32 [[I_GP_OFFS]], 40
    // CHECK: br i1 [[I_REG_OK]], label %[[I_INREG:[a-z_.0-9]+]], label %[[I_ONSTACK:[a-z_.0-9]+]]
    // CHECK: [[I_INREG]]
    // CHECK: [[I_REG_TOP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[I_AP]], i64 16
    // CHECK: [[I_REG_TOP:%[a-z_0-9]+]] = load ptr, ptr [[I_REG_TOP_PTR]], align 8
    // CHECK: [[I_REG_ADDR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[I_REG_TOP]], i32 [[I_GP_OFFS]]
    // CHECK: [[I_NEW_GP:%[a-z_0-9]+]] = add i32 [[I_GP_OFFS]], 8
    // CHECK: store i32 [[I_NEW_GP]], ptr [[I_GP_PTR]], align 4
    // CHECK: br label %[[I_END:[a-z_.0-9]+]]
    // CHECK: [[I_ONSTACK]]
    // CHECK: [[I_OV_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[I_AP]], i64 8
    // CHECK: [[I_STACK_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[I_OV_PTR]], align 8
    // CHECK: [[I_NEW_STACK:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[I_STACK_ADDR]], i64 4
    // CHECK: store ptr [[I_NEW_STACK]], ptr [[I_OV_PTR]], align 8
    // CHECK: br label %[[I_END]]
    // CHECK: [[I_END]]
    // CHECK: [[I_ADDR:%[a-z_0-9]+]] = phi ptr [ [[I_REG_ADDR]], %[[I_INREG]] ], [ [[I_STACK_ADDR]], %[[I_ONSTACK]] ]
    // CHECK: [[I_VAL:%[a-z_0-9]+]] = load i32, ptr [[I_ADDR]], align 4
}

unsigned int sysv_uint(int tag, ...)
{
    // CHECK-LABEL: define i32 @sysv_uint(i32 noundef %0, ...)
    va_list ap;
    va_start(ap, tag);
    unsigned int v = va_arg(ap, unsigned int);
    va_end(ap);
    return v;

    // CHECK: [[UI_AP:%[a-z_0-9]+]] = alloca [1 x %struct.__va_list_tag], align 8
    // CHECK: call void @llvm.va_start.p0(ptr [[UI_AP]])
    // CHECK: [[UI_GP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[UI_AP]], i64 0
    // CHECK: [[UI_GP_OFFS:%[a-z_0-9]+]] = load i32, ptr [[UI_GP_PTR]], align 4
    // CHECK: [[UI_REG_OK:%[a-z_0-9]+]] = icmp ule i32 [[UI_GP_OFFS]], 40
    // CHECK: br i1 [[UI_REG_OK]], label %[[UI_INREG:[a-z_.0-9]+]], label %[[UI_ONSTACK:[a-z_.0-9]+]]
    // CHECK: [[UI_INREG]]
    // CHECK: [[UI_REG_TOP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[UI_AP]], i64 16
    // CHECK: [[UI_REG_TOP:%[a-z_0-9]+]] = load ptr, ptr [[UI_REG_TOP_PTR]], align 8
    // CHECK: [[UI_REG_ADDR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[UI_REG_TOP]], i32 [[UI_GP_OFFS]]
    // CHECK: [[UI_NEW_GP:%[a-z_0-9]+]] = add i32 [[UI_GP_OFFS]], 8
    // CHECK: store i32 [[UI_NEW_GP]], ptr [[UI_GP_PTR]], align 4
    // CHECK: br label %[[UI_END:[a-z_.0-9]+]]
    // CHECK: [[UI_ONSTACK]]
    // CHECK: [[UI_OV_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[UI_AP]], i64 8
    // CHECK: [[UI_STACK_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[UI_OV_PTR]], align 8
    // CHECK: [[UI_NEW_STACK:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[UI_STACK_ADDR]], i64 4
    // CHECK: store ptr [[UI_NEW_STACK]], ptr [[UI_OV_PTR]], align 8
    // CHECK: br label %[[UI_END]]
    // CHECK: [[UI_END]]
    // CHECK: [[UI_ADDR:%[a-z_0-9]+]] = phi ptr [ [[UI_REG_ADDR]], %[[UI_INREG]] ], [ [[UI_STACK_ADDR]], %[[UI_ONSTACK]] ]
    // CHECK: [[UI_VAL:%[a-z_0-9]+]] = load i32, ptr [[UI_ADDR]], align 4
}

long sysv_long(int tag, ...)
{
    // CHECK-LABEL: define i64 @sysv_long(i32 noundef %0, ...)
    va_list ap;
    va_start(ap, tag);
    long v = va_arg(ap, long);
    va_end(ap);
    return v;

    // CHECK: [[L_AP:%[a-z_0-9]+]] = alloca [1 x %struct.__va_list_tag], align 8
    // CHECK: call void @llvm.va_start.p0(ptr [[L_AP]])
    // CHECK: [[L_GP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[L_AP]], i64 0
    // CHECK: [[L_GP_OFFS:%[a-z_0-9]+]] = load i32, ptr [[L_GP_PTR]], align 4
    // CHECK: [[L_REG_OK:%[a-z_0-9]+]] = icmp ule i32 [[L_GP_OFFS]], 40
    // CHECK: br i1 [[L_REG_OK]], label %[[L_INREG:[a-z_.0-9]+]], label %[[L_ONSTACK:[a-z_.0-9]+]]
    // CHECK: [[L_INREG]]
    // CHECK: [[L_REG_TOP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[L_AP]], i64 16
    // CHECK: [[L_REG_TOP:%[a-z_0-9]+]] = load ptr, ptr [[L_REG_TOP_PTR]], align 8
    // CHECK: [[L_REG_ADDR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[L_REG_TOP]], i32 [[L_GP_OFFS]]
    // CHECK: [[L_NEW_GP:%[a-z_0-9]+]] = add i32 [[L_GP_OFFS]], 8
    // CHECK: store i32 [[L_NEW_GP]], ptr [[L_GP_PTR]], align 4
    // CHECK: br label %[[L_END:[a-z_.0-9]+]]
    // CHECK: [[L_ONSTACK]]
    // CHECK: [[L_OV_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[L_AP]], i64 8
    // CHECK: [[L_STACK_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[L_OV_PTR]], align 8
    // CHECK: [[L_NEW_STACK:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[L_STACK_ADDR]], i64 8
    // CHECK: store ptr [[L_NEW_STACK]], ptr [[L_OV_PTR]], align 8
    // CHECK: br label %[[L_END]]
    // CHECK: [[L_END]]
    // CHECK: [[L_ADDR:%[a-z_0-9]+]] = phi ptr [ [[L_REG_ADDR]], %[[L_INREG]] ], [ [[L_STACK_ADDR]], %[[L_ONSTACK]] ]
    // CHECK: [[L_VAL:%[a-z_0-9]+]] = load i64, ptr [[L_ADDR]], align 8
}

unsigned long sysv_ulong(int tag, ...)
{
    // CHECK-LABEL: define i64 @sysv_ulong(i32 noundef %0, ...)
    va_list ap;
    va_start(ap, tag);
    unsigned long v = va_arg(ap, unsigned long);
    va_end(ap);
    return v;

    // CHECK: [[UL_AP:%[a-z_0-9]+]] = alloca [1 x %struct.__va_list_tag], align 8
    // CHECK: call void @llvm.va_start.p0(ptr [[UL_AP]])
    // CHECK: [[UL_GP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[UL_AP]], i64 0
    // CHECK: [[UL_GP_OFFS:%[a-z_0-9]+]] = load i32, ptr [[UL_GP_PTR]], align 4
    // CHECK: [[UL_REG_OK:%[a-z_0-9]+]] = icmp ule i32 [[UL_GP_OFFS]], 40
    // CHECK: br i1 [[UL_REG_OK]], label %[[UL_INREG:[a-z_.0-9]+]], label %[[UL_ONSTACK:[a-z_.0-9]+]]
    // CHECK: [[UL_INREG]]
    // CHECK: [[UL_REG_TOP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[UL_AP]], i64 16
    // CHECK: [[UL_REG_TOP:%[a-z_0-9]+]] = load ptr, ptr [[UL_REG_TOP_PTR]], align 8
    // CHECK: [[UL_REG_ADDR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[UL_REG_TOP]], i32 [[UL_GP_OFFS]]
    // CHECK: [[UL_NEW_GP:%[a-z_0-9]+]] = add i32 [[UL_GP_OFFS]], 8
    // CHECK: store i32 [[UL_NEW_GP]], ptr [[UL_GP_PTR]], align 4
    // CHECK: br label %[[UL_END:[a-z_.0-9]+]]
    // CHECK: [[UL_ONSTACK]]
    // CHECK: [[UL_OV_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[UL_AP]], i64 8
    // CHECK: [[UL_STACK_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[UL_OV_PTR]], align 8
    // CHECK: [[UL_NEW_STACK:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[UL_STACK_ADDR]], i64 8
    // CHECK: store ptr [[UL_NEW_STACK]], ptr [[UL_OV_PTR]], align 8
    // CHECK: br label %[[UL_END]]
    // CHECK: [[UL_END]]
    // CHECK: [[UL_ADDR:%[a-z_0-9]+]] = phi ptr [ [[UL_REG_ADDR]], %[[UL_INREG]] ], [ [[UL_STACK_ADDR]], %[[UL_ONSTACK]] ]
    // CHECK: [[UL_VAL:%[a-z_0-9]+]] = load i64, ptr [[UL_ADDR]], align 8
}

long long sysv_ll(int tag, ...)
{
    // CHECK-LABEL: define i64 @sysv_ll(i32 noundef %0, ...)
    va_list ap;
    va_start(ap, tag);
    long long v = va_arg(ap, long long);
    va_end(ap);
    return v;

    // CHECK: [[LL_AP:%[a-z_0-9]+]] = alloca [1 x %struct.__va_list_tag], align 8
    // CHECK: call void @llvm.va_start.p0(ptr [[LL_AP]])
    // CHECK: [[LL_GP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[LL_AP]], i64 0
    // CHECK: [[LL_GP_OFFS:%[a-z_0-9]+]] = load i32, ptr [[LL_GP_PTR]], align 4
    // CHECK: [[LL_REG_OK:%[a-z_0-9]+]] = icmp ule i32 [[LL_GP_OFFS]], 40
    // CHECK: br i1 [[LL_REG_OK]], label %[[LL_INREG:[a-z_.0-9]+]], label %[[LL_ONSTACK:[a-z_.0-9]+]]
    // CHECK: [[LL_INREG]]
    // CHECK: [[LL_REG_TOP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[LL_AP]], i64 16
    // CHECK: [[LL_REG_TOP:%[a-z_0-9]+]] = load ptr, ptr [[LL_REG_TOP_PTR]], align 8
    // CHECK: [[LL_REG_ADDR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[LL_REG_TOP]], i32 [[LL_GP_OFFS]]
    // CHECK: [[LL_NEW_GP:%[a-z_0-9]+]] = add i32 [[LL_GP_OFFS]], 8
    // CHECK: store i32 [[LL_NEW_GP]], ptr [[LL_GP_PTR]], align 4
    // CHECK: br label %[[LL_END:[a-z_.0-9]+]]
    // CHECK: [[LL_ONSTACK]]
    // CHECK: [[LL_OV_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[LL_AP]], i64 8
    // CHECK: [[LL_STACK_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[LL_OV_PTR]], align 8
    // CHECK: [[LL_NEW_STACK:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[LL_STACK_ADDR]], i64 8
    // CHECK: store ptr [[LL_NEW_STACK]], ptr [[LL_OV_PTR]], align 8
    // CHECK: br label %[[LL_END]]
    // CHECK: [[LL_END]]
    // CHECK: [[LL_ADDR:%[a-z_0-9]+]] = phi ptr [ [[LL_REG_ADDR]], %[[LL_INREG]] ], [ [[LL_STACK_ADDR]], %[[LL_ONSTACK]] ]
    // CHECK: [[LL_VAL:%[a-z_0-9]+]] = load i64, ptr [[LL_ADDR]], align 8
}

unsigned long long sysv_ull(int tag, ...)
{
    // CHECK-LABEL: define i64 @sysv_ull(i32 noundef %0, ...)
    va_list ap;
    va_start(ap, tag);
    unsigned long long v = va_arg(ap, unsigned long long);
    va_end(ap);
    return v;

    // CHECK: [[ULL_AP:%[a-z_0-9]+]] = alloca [1 x %struct.__va_list_tag], align 8
    // CHECK: call void @llvm.va_start.p0(ptr [[ULL_AP]])
    // CHECK: [[ULL_GP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[ULL_AP]], i64 0
    // CHECK: [[ULL_GP_OFFS:%[a-z_0-9]+]] = load i32, ptr [[ULL_GP_PTR]], align 4
    // CHECK: [[ULL_REG_OK:%[a-z_0-9]+]] = icmp ule i32 [[ULL_GP_OFFS]], 40
    // CHECK: br i1 [[ULL_REG_OK]], label %[[ULL_INREG:[a-z_.0-9]+]], label %[[ULL_ONSTACK:[a-z_.0-9]+]]
    // CHECK: [[ULL_INREG]]
    // CHECK: [[ULL_REG_TOP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[ULL_AP]], i64 16
    // CHECK: [[ULL_REG_TOP:%[a-z_0-9]+]] = load ptr, ptr [[ULL_REG_TOP_PTR]], align 8
    // CHECK: [[ULL_REG_ADDR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[ULL_REG_TOP]], i32 [[ULL_GP_OFFS]]
    // CHECK: [[ULL_NEW_GP:%[a-z_0-9]+]] = add i32 [[ULL_GP_OFFS]], 8
    // CHECK: store i32 [[ULL_NEW_GP]], ptr [[ULL_GP_PTR]], align 4
    // CHECK: br label %[[ULL_END:[a-z_.0-9]+]]
    // CHECK: [[ULL_ONSTACK]]
    // CHECK: [[ULL_OV_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[ULL_AP]], i64 8
    // CHECK: [[ULL_STACK_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[ULL_OV_PTR]], align 8
    // CHECK: [[ULL_NEW_STACK:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[ULL_STACK_ADDR]], i64 8
    // CHECK: store ptr [[ULL_NEW_STACK]], ptr [[ULL_OV_PTR]], align 8
    // CHECK: br label %[[ULL_END]]
    // CHECK: [[ULL_END]]
    // CHECK: [[ULL_ADDR:%[a-z_0-9]+]] = phi ptr [ [[ULL_REG_ADDR]], %[[ULL_INREG]] ], [ [[ULL_STACK_ADDR]], %[[ULL_ONSTACK]] ]
    // CHECK: [[ULL_VAL:%[a-z_0-9]+]] = load i64, ptr [[ULL_ADDR]], align 8
}

void *sysv_ptr(int tag, ...)
{
    // CHECK-LABEL: define ptr @sysv_ptr(i32 noundef %0, ...)
    va_list ap;
    va_start(ap, tag);
    void *v = va_arg(ap, void *);
    va_end(ap);
    return v;

    // CHECK: [[PTR_AP:%[a-z_0-9]+]] = alloca [1 x %struct.__va_list_tag], align 8
    // CHECK: call void @llvm.va_start.p0(ptr [[PTR_AP]])
    // CHECK: [[PTR_GP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[PTR_AP]], i64 0
    // CHECK: [[PTR_GP_OFFS:%[a-z_0-9]+]] = load i32, ptr [[PTR_GP_PTR]], align 4
    // CHECK: [[PTR_REG_OK:%[a-z_0-9]+]] = icmp ule i32 [[PTR_GP_OFFS]], 40
    // CHECK: br i1 [[PTR_REG_OK]], label %[[PTR_INREG:[a-z_.0-9]+]], label %[[PTR_ONSTACK:[a-z_.0-9]+]]
    // CHECK: [[PTR_INREG]]
    // CHECK: [[PTR_REG_TOP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[PTR_AP]], i64 16
    // CHECK: [[PTR_REG_TOP:%[a-z_0-9]+]] = load ptr, ptr [[PTR_REG_TOP_PTR]], align 8
    // CHECK: [[PTR_REG_ADDR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[PTR_REG_TOP]], i32 [[PTR_GP_OFFS]]
    // CHECK: [[PTR_NEW_GP:%[a-z_0-9]+]] = add i32 [[PTR_GP_OFFS]], 8
    // CHECK: store i32 [[PTR_NEW_GP]], ptr [[PTR_GP_PTR]], align 4
    // CHECK: br label %[[PTR_END:[a-z_.0-9]+]]
    // CHECK: [[PTR_ONSTACK]]
    // CHECK: [[PTR_OV_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[PTR_AP]], i64 8
    // CHECK: [[PTR_STACK_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[PTR_OV_PTR]], align 8
    // CHECK: [[PTR_NEW_STACK:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[PTR_STACK_ADDR]], i64 8
    // CHECK: store ptr [[PTR_NEW_STACK]], ptr [[PTR_OV_PTR]], align 8
    // CHECK: br label %[[PTR_END]]
    // CHECK: [[PTR_END]]
    // CHECK: [[PTR_ADDR:%[a-z_0-9]+]] = phi ptr [ [[PTR_REG_ADDR]], %[[PTR_INREG]] ], [ [[PTR_STACK_ADDR]], %[[PTR_ONSTACK]] ]
    // CHECK: [[PTR_VAL:%[a-z_0-9]+]] = load ptr, ptr [[PTR_ADDR]], align 8
}

double sysv_double(int tag, ...)
{
    // CHECK-LABEL: define double @sysv_double(i32 noundef %0, ...)
    va_list ap;
    va_start(ap, tag);
    double v = va_arg(ap, double);
    va_end(ap);
    return v;

    // CHECK: [[D_AP:%[a-z_0-9]+]] = alloca [1 x %struct.__va_list_tag], align 8
    // CHECK: call void @llvm.va_start.p0(ptr [[D_AP]])
    // CHECK: [[D_FP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[D_AP]], i64 4
    // CHECK: [[D_FP_OFFS:%[a-z_0-9]+]] = load i32, ptr [[D_FP_PTR]], align 4
    // CHECK: [[D_REG_OK:%[a-z_0-9]+]] = icmp ule i32 [[D_FP_OFFS]], 160
    // CHECK: br i1 [[D_REG_OK]], label %[[D_INREG:[a-z_.0-9]+]], label %[[D_ONSTACK:[a-z_.0-9]+]]
    // CHECK: [[D_INREG]]
    // CHECK: [[D_REG_TOP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[D_AP]], i64 16
    // CHECK: [[D_REG_TOP:%[a-z_0-9]+]] = load ptr, ptr [[D_REG_TOP_PTR]], align 8
    // CHECK: [[D_REG_ADDR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[D_REG_TOP]], i32 [[D_FP_OFFS]]
    // CHECK: [[D_NEW_FP:%[a-z_0-9]+]] = add i32 [[D_FP_OFFS]], 16
    // CHECK: store i32 [[D_NEW_FP]], ptr [[D_FP_PTR]], align 4
    // CHECK: br label %[[D_END:[a-z_.0-9]+]]
    // CHECK: [[D_ONSTACK]]
    // CHECK: [[D_OV_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[D_AP]], i64 8
    // CHECK: [[D_STACK_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[D_OV_PTR]], align 8
    // CHECK: [[D_NEW_STACK:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[D_STACK_ADDR]], i64 8
    // CHECK: store ptr [[D_NEW_STACK]], ptr [[D_OV_PTR]], align 8
    // CHECK: br label %[[D_END]]
    // CHECK: [[D_END]]
    // CHECK: [[D_ADDR:%[a-z_0-9]+]] = phi ptr [ [[D_REG_ADDR]], %[[D_INREG]] ], [ [[D_STACK_ADDR]], %[[D_ONSTACK]] ]
    // CHECK: [[D_VAL:%[a-z_0-9]+]] = load double, ptr [[D_ADDR]], align 8
}

long double sysv_ldouble(int tag, ...)
{
    // CHECK-LABEL: define x86_fp80 @sysv_ldouble(i32 noundef %0, ...)
    va_list ap;
    va_start(ap, tag);
    long double v = va_arg(ap, long double);
    va_end(ap);
    return v;

    // CHECK: [[LD_AP:%[a-z_0-9]+]] = alloca [1 x %struct.__va_list_tag], align 8
    // CHECK: call void @llvm.va_start.p0(ptr [[LD_AP]])
    // CHECK: [[LD_OV_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[LD_AP]], i64 8
    // CHECK: [[LD_STACK_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[LD_OV_PTR]], align 8
    // CHECK: [[LD_STACK_INC:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[LD_STACK_ADDR]], i64 15
    // CHECK: [[LD_ALIGNED:%[a-z_0-9]+]] = call ptr @llvm.ptrmask.p0.i64(ptr [[LD_STACK_INC]], i64 -16)
    // CHECK: [[LD_NEW_STACK:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[LD_ALIGNED]], i64 16
    // CHECK: store ptr [[LD_NEW_STACK]], ptr [[LD_OV_PTR]], align 8
    // CHECK: [[LD_VAL:%[a-z_0-9]+]] = load x86_fp80, ptr [[LD_ALIGNED]], align 16
}

struct pair sysv_gp2(int tag, ...)
{
    // CHECK-LABEL: define { i64, i64 } @sysv_gp2(i32 noundef %0, ...)
    va_list ap;
    va_start(ap, tag);
    struct pair v = va_arg(ap, struct pair);
    va_end(ap);
    return v;

    // CHECK: [[P_TAG:%[a-z_0-9]+]] = alloca i32, align 4
    // CHECK: [[P_AP:%[a-z_0-9]+]] = alloca [1 x %struct.__va_list_tag], align 8
    // CHECK: [[P_TMP:%[a-z_0-9]+]] = alloca %struct.pair, align 8
    // CHECK: call void @llvm.va_start.p0(ptr [[P_AP]])
    // CHECK: [[P_GP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[P_AP]], i64 0
    // CHECK: [[P_GP_OFFS:%[a-z_0-9]+]] = load i32, ptr [[P_GP_PTR]], align 4
    // CHECK: [[P_REG_OK:%[a-z_0-9]+]] = icmp ule i32 [[P_GP_OFFS]], 32
    // CHECK: br i1 [[P_REG_OK]], label %[[P_INREG:[a-z_.0-9]+]], label %[[P_ONSTACK:[a-z_.0-9]+]]
    // CHECK: [[P_INREG]]
    // CHECK: [[P_REG_TOP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[P_AP]], i64 16
    // CHECK: [[P_REG_TOP:%[a-z_0-9]+]] = load ptr, ptr [[P_REG_TOP_PTR]], align 8
    // CHECK: [[P_REG_ADDR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[P_REG_TOP]], i32 [[P_GP_OFFS]]
    // CHECK: [[P_NEW_GP:%[a-z_0-9]+]] = add i32 [[P_GP_OFFS]], 16
    // CHECK: store i32 [[P_NEW_GP]], ptr [[P_GP_PTR]], align 4
    // CHECK: br label %[[P_END:[a-z_.0-9]+]]
    // CHECK: [[P_ONSTACK]]
    // CHECK: [[P_OV_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[P_AP]], i64 8
    // CHECK: [[P_STACK_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[P_OV_PTR]], align 8
    // CHECK: [[P_NEW_STACK:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[P_STACK_ADDR]], i64 16
    // CHECK: store ptr [[P_NEW_STACK]], ptr [[P_OV_PTR]], align 8
    // CHECK: br label %[[P_END]]
    // CHECK: [[P_END]]
    // CHECK: [[P_ADDR:%[a-z_0-9]+]] = phi ptr [ [[P_REG_ADDR]], %[[P_INREG]] ], [ [[P_STACK_ADDR]], %[[P_ONSTACK]] ]
    // CHECK: call void @llvm.memcpy.p0.p0.i64(ptr align {{[0-9]+}} [[P_TMP]], ptr align {{[0-9]+}} [[P_ADDR]], i64 16, i1 false)
}

struct big sysv_stack(int tag, ...)
{
    // CHECK-LABEL: define void @sysv_stack(ptr dead_on_unwind noalias writable sret(%struct.big) align 8 %0, i32 noundef %1, ...)
    va_list ap;
    va_start(ap, tag);
    struct big v = va_arg(ap, struct big);
    va_end(ap);
    return v;

    // CHECK: [[S_TAG:%[a-z_0-9]+]] = alloca i32, align 4
    // CHECK: [[S_AP:%[a-z_0-9]+]] = alloca [1 x %struct.__va_list_tag], align 8
    // CHECK: [[S_TMP:%[a-z_0-9]+]] = alloca %struct.big, align 8
    // CHECK: call void @llvm.va_start.p0(ptr [[S_AP]])
    // CHECK: [[S_OV_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[S_AP]], i64 8
    // CHECK: [[S_STACK_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[S_OV_PTR]], align 8
    // CHECK: [[S_NEW_STACK:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[S_STACK_ADDR]], i64 32
    // CHECK: store ptr [[S_NEW_STACK]], ptr [[S_OV_PTR]], align 8
    // CHECK: call void @llvm.memcpy.p0.p0.i64(ptr align {{[0-9]+}} [[S_TMP]], ptr align {{[0-9]+}} [[S_STACK_ADDR]], i64 32, i1 false)
}

struct mixdi sysv_mixdi(int tag, ...)
{
    // CHECK-LABEL: define { double, i64 } @sysv_mixdi(i32 noundef %0, ...)
    va_list ap;
    va_start(ap, tag);
    struct mixdi v = va_arg(ap, struct mixdi);
    va_end(ap);
    return v;

    // CHECK: [[MX_RETURN:%[a-z_0-9]+]] = alloca %struct.mixdi, align 8
    // CHECK: [[MX_TAG:%[a-z_0-9]+]] = alloca i32, align 4
    // CHECK: [[MX_AP:%[a-z_0-9]+]] = alloca [1 x %struct.__va_list_tag], align 8
    // CHECK: [[MX_TMP:%[a-z_0-9]+]] = alloca %struct.mixdi, align 8
    // CHECK: [[MX_RET:%[a-z_0-9]+]] = alloca %struct.mixdi, align 8
    // CHECK: call void @llvm.va_start.p0(ptr [[MX_AP]])
    // CHECK: [[MX_GP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[MX_AP]], i64 0
    // CHECK: [[MX_GP_OFFS:%[a-z_0-9]+]] = load i32, ptr [[MX_GP_PTR]], align 4
    // CHECK: [[MX_GP_OK:%[a-z_0-9]+]] = icmp ule i32 [[MX_GP_OFFS]], 40
    // CHECK: [[MX_FP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[MX_AP]], i64 4
    // CHECK: [[MX_FP_OFFS:%[a-z_0-9]+]] = load i32, ptr [[MX_FP_PTR]], align 4
    // CHECK: [[MX_FP_OK:%[a-z_0-9]+]] = icmp ule i32 [[MX_FP_OFFS]], 160
    // CHECK: [[MX_BOTH_OK:%[a-z_0-9]+]] = and i1 [[MX_GP_OK]], [[MX_FP_OK]]
    // CHECK: br i1 [[MX_BOTH_OK]], label %[[MX_INREG:[a-z_.0-9]+]], label %[[MX_ONSTACK:[a-z_.0-9]+]]
    // CHECK: [[MX_INREG]]
    // CHECK: [[MX_REG_TOP_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[MX_AP]], i64 16
    // CHECK: [[MX_REG_TOP:%[a-z_0-9]+]] = load ptr, ptr [[MX_REG_TOP_PTR]], align 8
    // CHECK: [[MX_GP_ADDR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[MX_REG_TOP]], i32 [[MX_GP_OFFS]]
    // CHECK: [[MX_FP_ADDR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[MX_REG_TOP]], i32 [[MX_FP_OFFS]]
    // CHECK: [[MX_DVAL:%[a-z_0-9]+]] = load double, ptr [[MX_FP_ADDR]], align 8
    // CHECK: [[MX_DPTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[MX_RET]], i64 0
    // CHECK: store double [[MX_DVAL]], ptr [[MX_DPTR]], align 8
    // CHECK: [[MX_IVAL:%[a-z_0-9]+]] = load i64, ptr [[MX_GP_ADDR]], align 8
    // CHECK: [[MX_IPTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[MX_RET]], i64 8
    // CHECK: store i64 [[MX_IVAL]], ptr [[MX_IPTR]], align 8
    // CHECK: [[MX_NEW_GP:%[a-z_0-9]+]] = add i32 [[MX_GP_OFFS]], 8
    // CHECK: store i32 [[MX_NEW_GP]], ptr [[MX_GP_PTR]], align 4
    // CHECK: [[MX_NEW_FP:%[a-z_0-9]+]] = add i32 [[MX_FP_OFFS]], 16
    // CHECK: store i32 [[MX_NEW_FP]], ptr [[MX_FP_PTR]], align 4
    // CHECK: br label %[[MX_END:[a-z_.0-9]+]]
    // CHECK: [[MX_ONSTACK]]
    // CHECK: [[MX_OV_PTR:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[MX_AP]], i64 8
    // CHECK: [[MX_STACK_ADDR:%[a-z_0-9]+]] = load ptr, ptr [[MX_OV_PTR]], align 8
    // CHECK: [[MX_NEW_STACK:%[a-z_0-9]+]] = getelementptr inbounds i8, ptr [[MX_STACK_ADDR]], i64 16
    // CHECK: store ptr [[MX_NEW_STACK]], ptr [[MX_OV_PTR]], align 8
    // CHECK: br label %[[MX_END]]
    // CHECK: [[MX_END]]
    // CHECK: [[MX_ADDR:%[a-z_0-9]+]] = phi ptr [ [[MX_RET]], %[[MX_INREG]] ], [ [[MX_STACK_ADDR]], %[[MX_ONSTACK]] ]
    // CHECK: call void @llvm.memcpy.p0.p0.i64(ptr align {{[0-9]+}} [[MX_TMP]], ptr align {{[0-9]+}} [[MX_ADDR]], i64 16, i1 false)
    // CHECK: call void @llvm.va_end.p0(ptr [[MX_AP]])
    // CHECK: call void @llvm.memcpy.p0.p0.i64(ptr align {{[0-9]+}} [[MX_RETURN]], ptr align {{[0-9]+}} [[MX_TMP]], i64 16, i1 false)
    // CHECK: [[MX_RETVAL:%[a-z_0-9]+]] = load { double, i64 }, ptr [[MX_RETURN]], align 8
    // CHECK: ret { double, i64 } [[MX_RETVAL]]
}
