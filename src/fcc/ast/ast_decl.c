#include "ast_expr.h"
#include "ast_stmt.h"
#include "ast_type.h"

#include "align.h"
#include "minmax.h"
#include "overflow.h"

#include <assert.h>
#include <string.h>

static struct FieldDecl *record_flexible(struct ASTContext *ctx, struct RecordDecl *record);

static inline bool is_char_pointer_pointer(struct ASTContext *ctx, struct Type *type)
{
    struct Type *canon = type_desugar(type);
    if (!IsPointerType(canon))
        return false;

    auto ptr_ty = container_of(canon, struct PointerType, type);
    struct Type *pointee = type_desugar(ptr_ty->pointee->base);
    if (!IsPointerType(pointee))
        return false;

    ptr_ty = container_of(pointee, struct PointerType, type);
    struct Type *elem = type_desugar(ptr_ty->pointee->base);

    return IsBuiltinClass(elem, Char);
}

struct Attr *CloneAttr(struct ASTContext *ctx, struct Attr *attr)
{
    if (attr->kind == AlignedAttr) {
        struct AlignedAttr *new = arena_bump(&ctx->arena, sizeof *new);
        memcpy(new, attr, sizeof *new);
        return &new->attr;
    }

    if (attr->kind == AsmLabelAttr) {
        struct AsmLabelAttr *new = arena_bump(&ctx->arena, sizeof *new);
        memcpy(new, attr, sizeof *new);
        return &new->attr;
    }

    if (attr->kind == BuiltinAttr) {
        struct BuiltinAttr *new = arena_bump(&ctx->arena, sizeof *new);
        memcpy(new, attr, sizeof *new);
        return &new->attr;
    }

    if (attr->kind == MaxFieldAlignmentAttr) {
        struct MaxFieldAlignmentAttr *new = arena_bump(&ctx->arena, sizeof *new);
        memcpy(new, attr, sizeof *new);
        return &new->attr;
    }

    return CreateAttr(ctx, attr->kind, attr->Loc);
}

struct Attr *CreateAttr(struct ASTContext *ctx, enum AttrClass kind, struct SrcLoc Loc)
{
    struct Attr *attr = arena_bump(&ctx->arena, sizeof *attr);
    attr->kind = kind;
    attr->Loc = Loc;
    INIT_LIST_HEAD(&attr->node);
    return attr;
}

struct Attr *CreateBuiltinAttr(struct ASTContext *ctx, enum BuiltinFunctionClass builtin)
{
    struct BuiltinAttr *new = arena_bump(&ctx->arena, sizeof *new);
    new->kind = BuiltinAttr;
    new->Loc = BuiltinLoc;
    new->builtin = builtin;
    INIT_LIST_HEAD(&new->node);
    return &new->attr;
}

struct Attr *attrs_lookup(struct list_head *attrs, enum AttrClass kind)
{
    struct Attr *it;
    list_for_each_entry (it, attrs, node) {
        if (it->kind == kind)
            return it;
    }

    return nullptr;
}

struct AlignedAttr *attrs_max_aligned(struct list_head *attrs)
{
    struct AlignedAttr *found = nullptr;

    struct Attr *it;
    list_for_each_entry (it, attrs, node) {
        if (it->kind != AlignedAttr)
            continue;

        auto attr = container_of(it, struct AlignedAttr, attr);
        if (attr->is_invalid)
            continue;

        if (!found || attr->align > found->align)
            found = attr;
    }

    return found;
}

static inline void InitAlignedAttr(struct AlignedAttr *new, struct SrcLoc Loc, bool gnu)
{
    new->kind = AlignedAttr;
    new->Loc = Loc;
    new->gnu = gnu;
    new->expr = nullptr;
    new->type = nullptr;
    new->align = 0;
    new->is_invalid = false;
    INIT_LIST_HEAD(&new->node);
}

static inline bool ispow2(size_t n)
{
    return n != 0 && (n & (n - 1)) == 0;
}

struct Attr *CreateAlignedExprAttr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *expr, bool gnu)
{
    struct AlignedAttr *new = arena_bump(&ctx->arena, sizeof *new);
    InitAlignedAttr(new, Loc, false);
    new->gnu = gnu;
    new->expr = expr;

    struct APValue *val = eval_expr(ctx, expr);
    if (!IsAPInt(val)) {
        new->is_invalid = true;
        report_error(ctx->report, expr->Loc, "'aligned' attribute requires integer constant");
        return &new->attr;
    }

    auto ival = container_of(val, struct APInt, base);
    if (mps_sign(ival->value) < 0) {
        new->is_invalid = true;
        report_error(ctx->report, Loc, "requested alignment is not a power of 2");
        return &new->attr;
    }

    if (zu(mps_log2(ival->value)) >= sizeof(size_t) * 8) {
        new->is_invalid = true;
        report_error(ctx->report, Loc, "requested alignment must be 4294967296 bytes or smaller");
        return &new->attr;
    }

    size_t align = mps_to_u64(ival->value);
    if (align > 0 && !ispow2(align)) {
        new->is_invalid = true;
        report_error(ctx->report, Loc, "requested alignment is not a power of 2");
        return &new->attr;
    }

    new->align = align;
    return &new->attr;
}

struct Attr *CreateAlignedTypeAttr(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *type)
{
    struct AlignedAttr *new = arena_bump(&ctx->arena, sizeof *new);
    InitAlignedAttr(new, Loc, false);
    new->type = type;
    new->align = type_alignof(ctx, type->base);
    return &new->attr;
}

struct Attr *CreateAsmLabelAttr(struct ASTContext *ctx, struct SrcLoc Loc, struct sv label)
{
    struct AsmLabelAttr *new = arena_bump(&ctx->arena, sizeof *new);
    new->kind = AsmLabelAttr;
    new->Loc = Loc;
    new->label = label;
    INIT_LIST_HEAD(&new->node);
    return &new->attr;
}

struct Attr *CreateMaxFieldAlignmentAttr(struct ASTContext *ctx, struct SrcLoc Loc, size_t alignment)
{
    struct MaxFieldAlignmentAttr *new = arena_bump(&ctx->arena, sizeof *new);
    new->kind = MaxFieldAlignmentAttr;
    new->Loc = Loc;
    new->alignment = alignment;
    INIT_LIST_HEAD(&new->node);
    return &new->attr;
}

size_t decl_alignof(struct ASTContext *ctx, struct ValueDecl *decl)
{
    size_t align = type_alignof(ctx, decl->type->base);

    struct AlignedAttr *attr = attrs_max_aligned(&decl->attrs);
    if (!attr || attr->is_invalid)
        return align;

    return max(align, attr->align);
}

bool decl_equal(struct ASTContext *ctx, struct Decl *da, struct Decl *db)
{
    if (da->kind != db->kind)
        return false;

    switch (da->kind) {
    case FunctionDecl: {
        auto a = container_of(da, struct FunctionDecl, decl);
        auto b = container_of(db, struct FunctionDecl, decl);
        return type_compatible(ctx, a->type, b->type);
    }

    case VarDecl: {
        auto a = container_of(da, struct VarDecl, decl);
        auto b = container_of(db, struct VarDecl, decl);
        return type_equals(ctx, a->type, b->type);
    }

    case TypedefDecl: {
        auto a = container_of(da, struct TypedefDecl, decl);
        auto b = container_of(db, struct TypedefDecl, decl);
        return type_equals(ctx, a->type, b->type);
    }

    case EnumDecl:
        // note: only forward declaration can be allowed
        return true;

    case RecordDecl:
        // note: only forward declaration can be allowed
        return true;

    case EnumConstantDecl: {
        auto a = container_of(da, struct EnumConstantDecl, decl);
        auto b = container_of(db, struct EnumConstantDecl, decl);

        if (!a->value || !b->value)
            return false;

        if (sv_strcmp(a->symbol, b->symbol))
            return false;

        return IntegerValueEquals(a->value, b->value);
    }

    default:
        return false;
    }
}

struct DeclGroup *CreateDeclGroup(struct ASTContext *ctx, struct list_head *decls)
{
    struct DeclGroup *new = arena_bump(&ctx->arena, sizeof *new);
    INIT_LIST_HEAD(&new->node);
    list_cut_before(&new->decls, decls, decls);
    return new;
}

static inline void InitDecl(struct Decl *decl, struct SrcLoc Loc, enum DeclClass kind)
{
    decl->Loc = Loc;
    decl->kind = kind;
    decl->symbol = sv("");
    INIT_LIST_HEAD(&decl->attrs);
}

static inline void InitValueDecl(struct ValueDecl *vdecl, struct SrcLoc Loc, enum DeclClass kind)
{
    InitDecl(&vdecl->decl, Loc, kind);
    vdecl->type = nullptr;
    vdecl->is_static = false;
    vdecl->is_extern = false;
    vdecl->is_register = false;
    vdecl->is_referenced = false;
    vdecl->is_file_scope = false;
}

static inline void InitRedecl(struct Redecl *redecl, struct SrcLoc Loc, enum DeclClass kind, bool is_definition)
{
    InitValueDecl(&redecl->vdecl, Loc, kind);
    redecl->prev = redecl;
    redecl->is_definition = is_definition;
}

void redecl_merge(struct Redecl *redecl, struct Redecl *prev)
{
    redecl->prev = prev->prev;
    prev->prev = redecl;
}

struct Redecl *redecl_definition(struct Redecl *redecl)
{
    if (redecl->is_definition)
        return redecl;

    struct Redecl *it = redecl->prev;
    while (it != redecl) {
        if (it->is_definition)
            return it;

        it = it->prev;
    }

    return redecl;
}

static inline bool apvalue_is_zero(struct APValue *value)
{
    if (IsAPInt(value)) {
        auto ival = container_of(value, struct APInt, base);
        return !mps_sign(ival->value);
    }

    if (IsAPFloat(value)) {
        auto fval = container_of(value, struct APFloat, base);
        return !mpf_sign(fval->value);
    }

    return false;
}

struct Decl *CreateStaticAssertDecl(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *cond, struct Expr *message)
{
    struct StaticAssertDecl *new = arena_bump(&ctx->arena, sizeof *new);
    InitDecl(&new->decl, Loc, StaticAssertDecl);

    new->message = message;
    new->cond = TryImplicitConversion(ctx, cond, GetBoolType(ctx));

    struct APValue *val = eval_expr(ctx, cond);
    if (IsAPLValue(val) || IsAPInvalid(val)) {
        report_error(ctx->report, cond->Loc, "static assertion expression is not an integral constant expression");
        return &new->decl;
    }

    if (!IsAPInt(val)) {
        report_warning(ctx->report, cond->Loc, "expression is not an integer constant expression");
    }

    if (apvalue_is_zero(val)) {
        struct QualType *type = type_canonical(ctx, cond->type);
        if (IsNullptrType(type->base)) {
            report_error(ctx->report, cond->Loc, "static assertion failed due to requirement 'nullptr'");
            return &new->decl;
        }

        if (!message) {
            report_error(ctx->report, cond->Loc, "static assertion failed");
            return &new->decl;
        }

        assert(message->kind == StringLiteral);
        auto str = container_of(message, struct StringLiteral, expr);
        report_error(ctx->report, message->Loc, "static assertion failed: %S", str->value);
    }

    return &new->decl;
}

static void diagnose_main_signature(struct ASTContext *ctx, struct FunctionDecl *fn_decl)
{
    auto proto_ty = type_container_of(fn_decl->type, struct FunctionProtoType);

    if (fn_decl->is_inline) {
        fn_decl->is_invalid = true;
        report_error(ctx->report, fn_decl->Loc, "'main' is not allowed to be declared inline");
    }

    if (fn_decl->is_noreturn) {
        report_warning(ctx->report, fn_decl->Loc, "'main' is not allowed to be declared _Noreturn");
    }

    if (proto_ty->is_vararg) {
        report_warning(ctx->report, fn_decl->Loc, "'main' is not allowed to be declared variadic");
    }

    struct QualType *return_ty = type_canonical(ctx, proto_ty->return_ty);
    if (!IsBuiltinClass(return_ty->base, Int)) {
        fn_decl->is_invalid = true;
        report_error(ctx->report, fn_decl->Loc, "'main' must return 'int'");
    }

    struct QualType *it = nullptr;
    it = proto_next(ctx, it, proto_ty);

    if (it != nullptr) {
        struct QualType *canon = type_canonical(ctx, it);
        if (!IsBuiltinClass(canon->base, Int)) {
            fn_decl->is_invalid = true;
            report_error(ctx->report, fn_decl->Loc, "first parameter of 'main' (argument count) must be of type 'int'");
        }
    }

    it = it ? proto_next(ctx, it, proto_ty) : nullptr;
    if (it != nullptr) {
        if (!is_char_pointer_pointer(ctx, it->base)) {
            fn_decl->is_invalid = true;
            report_error(ctx->report, fn_decl->Loc,
                         "second parameter of 'main' (argument array) must be of type 'char **'");
        }
    }

    it = it ? proto_next(ctx, it, proto_ty) : nullptr;
    if (it != nullptr) {
        if (!is_char_pointer_pointer(ctx, it->base)) {
            fn_decl->is_invalid = true;
            report_error(ctx->report, fn_decl->Loc,
                         "third parameter of 'main' (environment) must be of type 'char **'");
        }
    }

    it = it ? proto_next(ctx, it, proto_ty) : nullptr;
    if (it != nullptr) {
        fn_decl->is_invalid = true;
        report_error(ctx->report, fn_decl->Loc, "too many parameters (%zu) for 'main': must be 0, 2, or 3",
                     proto_ty->num_params);
    }
}

static enum BuiltinFunctionClass function_builtin(struct ASTContext *ctx, struct sv symbol, struct QualType *type)
{
    if (!sv_strcmp(symbol, sv("__arithmetic_fence")))
        return BuiltinArithmeticFence;

    if (!sv_strcmp(symbol, sv("__atomic_load_n")))
        return BuiltinAtomicLoad;

    if (!sv_strcmp(symbol, sv("__atomic_store_n")))
        return BuiltinAtomicStore;

    if (!sv_strcmp(symbol, sv("__atomic_always_lock_free")))
        return BuiltinAtomicAlwaysLockFree;

    if (!sv_strcmp(symbol, sv("__atomic_is_lock_free")))
        return BuiltinAtomicIsLockFree;

    if (!sv_strcmp(symbol, sv("__builtin___memcpy_chk")))
        return BuiltinMemcpyChk;

    if (!sv_strcmp(symbol, sv("__builtin___memmove_chk")))
        return BuiltinMemmoveChk;

    if (!sv_strcmp(symbol, sv("__builtin___memset_chk")))
        return BuiltinMemsetChk;

    if (!sv_strcmp(symbol, sv("__builtin_abs")) || !sv_strcmp(symbol, sv("__builtin_labs")) ||
        !sv_strcmp(symbol, sv("__builtin_llabs")))
        return BuiltinAbs;

    if (!sv_strcmp(symbol, sv("__builtin_acosf")) || !sv_strcmp(symbol, sv("__builtin_acos")) ||
        !sv_strcmp(symbol, sv("__builtin_acosl")) || !sv_strcmp(symbol, sv("__builtin_acosf16")) ||
        !sv_strcmp(symbol, sv("__builtin_acosf128")))
        return BuiltinAcos;

    if (!sv_strcmp(symbol, sv("__builtin_acoshf")) || !sv_strcmp(symbol, sv("__builtin_acosh")) ||
        !sv_strcmp(symbol, sv("__builtin_acoshl")) || !sv_strcmp(symbol, sv("__builtin_acoshf128")))
        return BuiltinAcosh;

    if (!sv_strcmp(symbol, sv("__builtin_addcb")) || !sv_strcmp(symbol, sv("__builtin_addcs")) ||
        !sv_strcmp(symbol, sv("__builtin_addc")) || !sv_strcmp(symbol, sv("__builtin_addcl")) ||
        !sv_strcmp(symbol, sv("__builtin_addcll")))
        return BuiltinAddc;

    if (!sv_strcmp(symbol, sv("__builtin_add_overflow")))
        return BuiltinAddOverflow;

    if (!sv_strcmp(symbol, sv("__builtin_addressof")))
        return BuiltinAddressof;

    if (!sv_strcmp(symbol, sv("__builtin_align_down")))
        return BuiltinAlignDown;

    if (!sv_strcmp(symbol, sv("__builtin_align_up")))
        return BuiltinAlignUp;

    if (!sv_strcmp(symbol, sv("__builtin_asinf")) || !sv_strcmp(symbol, sv("__builtin_asin")) ||
        !sv_strcmp(symbol, sv("__builtin_asinl")) || !sv_strcmp(symbol, sv("__builtin_asinf16")) ||
        !sv_strcmp(symbol, sv("__builtin_asinf128")))
        return BuiltinAsin;

    if (!sv_strcmp(symbol, sv("__builtin_asinhf")) || !sv_strcmp(symbol, sv("__builtin_asinh")) ||
        !sv_strcmp(symbol, sv("__builtin_asinhl")) || !sv_strcmp(symbol, sv("__builtin_asinhf128")))
        return BuiltinAsinh;

    if (!sv_strcmp(symbol, sv("__builtin_atanf")) || !sv_strcmp(symbol, sv("__builtin_atan")) ||
        !sv_strcmp(symbol, sv("__builtin_atanl")) || !sv_strcmp(symbol, sv("__builtin_atanf16")) ||
        !sv_strcmp(symbol, sv("__builtin_atanf128")))
        return BuiltinAtan;

    if (!sv_strcmp(symbol, sv("__builtin_atan2f")) || !sv_strcmp(symbol, sv("__builtin_atan2")) ||
        !sv_strcmp(symbol, sv("__builtin_atan2l")) || !sv_strcmp(symbol, sv("__builtin_atan2f16")) ||
        !sv_strcmp(symbol, sv("__builtin_atan2f128")))
        return BuiltinAtan2;

    if (!sv_strcmp(symbol, sv("__builtin_atanhf")) || !sv_strcmp(symbol, sv("__builtin_atanh")) ||
        !sv_strcmp(symbol, sv("__builtin_atanhl")) || !sv_strcmp(symbol, sv("__builtin_atanhf128")))
        return BuiltinAtanh;

    if (!sv_strcmp(symbol, sv("__builtin_assume")))
        return BuiltinAssume;

    if (!sv_strcmp(symbol, sv("__builtin_assume_aligned")))
        return BuiltinAssumeAligned;

    if (!sv_strcmp(symbol, sv("__builtin_assume_separate_storage")))
        return BuiltinAssumeSeparateStorage;

    if (!sv_strcmp(symbol, sv("__builtin_bcmp")))
        return BuiltinBcmp;

    if (!sv_strcmp(symbol, sv("__builtin_bitreverse8")) || !sv_strcmp(symbol, sv("__builtin_bitreverse16")) ||
        !sv_strcmp(symbol, sv("__builtin_bitreverse32")) || !sv_strcmp(symbol, sv("__builtin_bitreverse64")) ||
        !sv_strcmp(symbol, sv("__builtin_bitreverseg")))
        return BuiltinBitreverse;

    if (!sv_strcmp(symbol, sv("__builtin_bswap16")) || !sv_strcmp(symbol, sv("__builtin_bswap32")) ||
        !sv_strcmp(symbol, sv("__builtin_bswap64")) || !sv_strcmp(symbol, sv("__builtin_bswapg")))
        return BuiltinBswap;

    if (!sv_strcmp(symbol, sv("__builtin_c23_va_start")))
        return BuiltinC23VaStart;

    if (!sv_strcmp(symbol, sv("__builtin_char_memchr")))
        return BuiltinCharMemchr;

    if (!sv_strcmp(symbol, sv("__builtin_cosf")) || !sv_strcmp(symbol, sv("__builtin_cos")) ||
        !sv_strcmp(symbol, sv("__builtin_cosl")) || !sv_strcmp(symbol, sv("__builtin_cosf16")) ||
        !sv_strcmp(symbol, sv("__builtin_cosf128")))
        return BuiltinCos;

    if (!sv_strcmp(symbol, sv("__builtin_coshf")) || !sv_strcmp(symbol, sv("__builtin_cosh")) ||
        !sv_strcmp(symbol, sv("__builtin_coshl")) || !sv_strcmp(symbol, sv("__builtin_coshf16")) ||
        !sv_strcmp(symbol, sv("__builtin_coshf128")))
        return BuiltinCosh;

    if (!sv_strcmp(symbol, sv("__builtin_copysignf")) || !sv_strcmp(symbol, sv("__builtin_copysign")) ||
        !sv_strcmp(symbol, sv("__builtin_copysignl")) || !sv_strcmp(symbol, sv("__builtin_copysignf16")) ||
        !sv_strcmp(symbol, sv("__builtin_copysignf128")))
        return BuiltinCopysign;

    if (!sv_strcmp(symbol, sv("__builtin_ceil")) || !sv_strcmp(symbol, sv("__builtin_ceilf16")) ||
        !sv_strcmp(symbol, sv("__builtin_ceilf128")))
        return BuiltinCeil;

    if (!sv_strcmp(symbol, sv("__builtin_classify_type")))
        return BuiltinClassifyType;

    if (!sv_strcmp(symbol, sv("__builtin_clrsb")) || !sv_strcmp(symbol, sv("__builtin_clrsbl")) ||
        !sv_strcmp(symbol, sv("__builtin_clrsbll")))
        return BuiltinClrsb;

    if (!sv_strcmp(symbol, sv("__builtin_clzs")) || !sv_strcmp(symbol, sv("__builtin_clz")) ||
        !sv_strcmp(symbol, sv("__builtin_clzl")) || !sv_strcmp(symbol, sv("__builtin_clzll")) ||
        !sv_strcmp(symbol, sv("__builtin_clzg")))
        return BuiltinClz;

    if (!sv_strcmp(symbol, sv("__builtin_constant_p")))
        return BuiltinConstantP;

    if (!sv_strcmp(symbol, sv("__builtin_ctzs")) || !sv_strcmp(symbol, sv("__builtin_ctz")) ||
        !sv_strcmp(symbol, sv("__builtin_ctzl")) || !sv_strcmp(symbol, sv("__builtin_ctzll")) ||
        !sv_strcmp(symbol, sv("__builtin_ctzg")))
        return BuiltinCtz;

    if (!sv_strcmp(symbol, sv("__builtin_dynamic_object_size")))
        return BuiltinDynamicObjectSize;

    if (!sv_strcmp(symbol, sv("__builtin_eh_return_data_regno")))
        return BuiltinEhReturnDataRegno;

    if (!sv_strcmp(symbol, sv("__builtin_elementwise_abs")))
        return BuiltinElementwiseAbs;

    if (!sv_strcmp(symbol, sv("__builtin_elementwise_add_sat")))
        return BuiltinElementwiseAddSat;

    if (!sv_strcmp(symbol, sv("__builtin_elementwise_bitreverse")))
        return BuiltinElementwiseBitreverse;

    if (!sv_strcmp(symbol, sv("__builtin_elementwise_clmul")))
        return BuiltinElementwiseClmul;

    if (!sv_strcmp(symbol, sv("__builtin_elementwise_clzg")))
        return BuiltinElementwiseClz;

    if (!sv_strcmp(symbol, sv("__builtin_elementwise_ctzg")))
        return BuiltinElementwiseCtz;

    if (!sv_strcmp(symbol, sv("__builtin_elementwise_fma")))
        return BuiltinElementwiseFma;

    if (!sv_strcmp(symbol, sv("__builtin_elementwise_fshl")))
        return BuiltinElementwiseFshl;

    if (!sv_strcmp(symbol, sv("__builtin_elementwise_fshr")))
        return BuiltinElementwiseFshr;

    if (!sv_strcmp(symbol, sv("__builtin_elementwise_max")))
        return BuiltinElementwiseMax;

    if (!sv_strcmp(symbol, sv("__builtin_elementwise_min")))
        return BuiltinElementwiseMin;

    if (!sv_strcmp(symbol, sv("__builtin_elementwise_pdep")))
        return BuiltinElementwisePdep;

    if (!sv_strcmp(symbol, sv("__builtin_elementwise_pext")))
        return BuiltinElementwisePext;

    if (!sv_strcmp(symbol, sv("__builtin_elementwise_popcount")))
        return BuiltinElementwisePopcount;

    if (!sv_strcmp(symbol, sv("__builtin_elementwise_sub_sat")))
        return BuiltinElementwiseSubSat;

    if (!sv_strcmp(symbol, sv("__builtin_expect")))
        return BuiltinExpect;

    if (!sv_strcmp(symbol, sv("__builtin_expect_with_probability")))
        return BuiltinExpectWithProbability;

    if (!sv_strcmp(symbol, sv("__builtin_fabsf")) || !sv_strcmp(symbol, sv("__builtin_fabs")) ||
        !sv_strcmp(symbol, sv("__builtin_fabsl")) || !sv_strcmp(symbol, sv("__builtin_fabsf16")) ||
        !sv_strcmp(symbol, sv("__builtin_fabsf128")))
        return BuiltinFabs;

    if (!sv_strcmp(symbol, sv("__builtin_ffs")) || !sv_strcmp(symbol, sv("__builtin_ffsl")) ||
        !sv_strcmp(symbol, sv("__builtin_ffsll")))
        return BuiltinFfs;

    if (!sv_strcmp(symbol, sv("__builtin_floorf")) || !sv_strcmp(symbol, sv("__builtin_floor")) ||
        !sv_strcmp(symbol, sv("__builtin_floorl")) || !sv_strcmp(symbol, sv("__builtin_floorf16")) ||
        !sv_strcmp(symbol, sv("__builtin_floorf128")))
        return BuiltinFloor;

    if (!sv_strcmp(symbol, sv("__builtin_fmaxf")) || !sv_strcmp(symbol, sv("__builtin_fmax")) ||
        !sv_strcmp(symbol, sv("__builtin_fmaxl")) || !sv_strcmp(symbol, sv("__builtin_fmaxf16")) ||
        !sv_strcmp(symbol, sv("__builtin_fmaxf128")))
        return BuiltinFmax;

    if (!sv_strcmp(symbol, sv("__builtin_fmaximum_numf")) || !sv_strcmp(symbol, sv("__builtin_fmaximum_num")) ||
        !sv_strcmp(symbol, sv("__builtin_fmaximum_numl")) || !sv_strcmp(symbol, sv("__builtin_fmaximum_numf16")) ||
        !sv_strcmp(symbol, sv("__builtin_fmaximum_numf128")))
        return BuiltinFmaximumNum;

    if (!sv_strcmp(symbol, sv("__builtin_fminf")) || !sv_strcmp(symbol, sv("__builtin_fmin")) ||
        !sv_strcmp(symbol, sv("__builtin_fminl")) || !sv_strcmp(symbol, sv("__builtin_fminf16")) ||
        !sv_strcmp(symbol, sv("__builtin_fminf128")))
        return BuiltinFmin;

    if (!sv_strcmp(symbol, sv("__builtin_fminimum_numf")) || !sv_strcmp(symbol, sv("__builtin_fminimum_num")) ||
        !sv_strcmp(symbol, sv("__builtin_fminimum_numl")) || !sv_strcmp(symbol, sv("__builtin_fminimum_numf16")) ||
        !sv_strcmp(symbol, sv("__builtin_fminimum_numf128")))
        return BuiltinFminimumNum;

    if (!sv_strcmp(symbol, sv("__builtin_huge_valf")) || !sv_strcmp(symbol, sv("__builtin_huge_val")) ||
        !sv_strcmp(symbol, sv("__builtin_huge_vall")) || !sv_strcmp(symbol, sv("__builtin_huge_valf16")) ||
        !sv_strcmp(symbol, sv("__builtin_huge_valf128")))
        return BuiltinInf;

    if (!sv_strcmp(symbol, sv("__builtin_inff")) || !sv_strcmp(symbol, sv("__builtin_inf")) ||
        !sv_strcmp(symbol, sv("__builtin_infl")) || !sv_strcmp(symbol, sv("__builtin_inff16")) ||
        !sv_strcmp(symbol, sv("__builtin_inff128")))
        return BuiltinInf;

    if (!sv_strcmp(symbol, sv("__builtin_invoke")))
        return BuiltinInvoke;

    if (!sv_strcmp(symbol, sv("__builtin_is_aligned")))
        return BuiltinIsAligned;

    if (!sv_strcmp(symbol, sv("__builtin_fpclassify")))
        return BuiltinFpclassify;

    if (!sv_strcmp(symbol, sv("__builtin_isfinite")))
        return BuiltinIsfinite;

    if (!sv_strcmp(symbol, sv("__builtin_isgreater")))
        return BuiltinIsgreater;

    if (!sv_strcmp(symbol, sv("__builtin_isgreaterequal")))
        return BuiltinIsgreaterequal;

    if (!sv_strcmp(symbol, sv("__builtin_isinf")))
        return BuiltinIsinf;

    if (!sv_strcmp(symbol, sv("__builtin_isinf_sign")))
        return BuiltinIsinfSign;

    if (!sv_strcmp(symbol, sv("__builtin_isless")))
        return BuiltinIsless;

    if (!sv_strcmp(symbol, sv("__builtin_islessequal")))
        return BuiltinIslessequal;

    if (!sv_strcmp(symbol, sv("__builtin_islessgreater")))
        return BuiltinIslessgreater;

    if (!sv_strcmp(symbol, sv("__builtin_isnan")))
        return BuiltinIsnan;

    if (!sv_strcmp(symbol, sv("__builtin_isnormal")))
        return BuiltinIsnormal;

    if (!sv_strcmp(symbol, sv("__builtin_isfpclass")))
        return BuiltinIsfpclass;

    if (!sv_strcmp(symbol, sv("__builtin_issignaling")))
        return BuiltinIssignaling;

    if (!sv_strcmp(symbol, sv("__builtin_issubnormal")))
        return BuiltinIssubnormal;

    if (!sv_strcmp(symbol, sv("__builtin_isunordered")))
        return BuiltinIsunordered;

    if (!sv_strcmp(symbol, sv("__builtin_iszero")))
        return BuiltinIszero;

    if (!sv_strcmp(symbol, sv("__builtin_launder")))
        return BuiltinLaunder;

    if (!sv_strcmp(symbol, sv("__builtin_signbitf")) || !sv_strcmp(symbol, sv("__builtin_signbit")) ||
        !sv_strcmp(symbol, sv("__builtin_signbitl")))
        return BuiltinSignbit;

    if (!sv_strcmp(symbol, sv("__builtin_memchr")))
        return BuiltinMemchr;

    if (!sv_strcmp(symbol, sv("__builtin_memcmp")))
        return BuiltinMemcmp;

    if (!sv_strcmp(symbol, sv("__builtin_memcpy")))
        return BuiltinMemcpy;

    if (!sv_strcmp(symbol, sv("__builtin_memmove")))
        return BuiltinMemmove;

    if (!sv_strcmp(symbol, sv("__builtin_memset")))
        return BuiltinMemset;

    if (!sv_strcmp(symbol, sv("__builtin_mul_overflow")))
        return BuiltinMulOverflow;

    if (!sv_strcmp(symbol, sv("__builtin_nanf")) || !sv_strcmp(symbol, sv("__builtin_nan")) ||
        !sv_strcmp(symbol, sv("__builtin_nanl")) || !sv_strcmp(symbol, sv("__builtin_nanf16")) ||
        !sv_strcmp(symbol, sv("__builtin_nanf128")))
        return BuiltinNan;

    if (!sv_strcmp(symbol, sv("__builtin_nansf")) || !sv_strcmp(symbol, sv("__builtin_nans")) ||
        !sv_strcmp(symbol, sv("__builtin_nansl")) || !sv_strcmp(symbol, sv("__builtin_nansf16")) ||
        !sv_strcmp(symbol, sv("__builtin_nansf128")))
        return BuiltinNans;

    if (!sv_strcmp(symbol, sv("__builtin_object_size")))
        return BuiltinObjectSize;

    if (!sv_strcmp(symbol, sv("__builtin_operator_delete")))
        return BuiltinOperatorDelete;

    if (!sv_strcmp(symbol, sv("__builtin_operator_new")))
        return BuiltinOperatorNew;

    if (!sv_strcmp(symbol, sv("__builtin_parity")) || !sv_strcmp(symbol, sv("__builtin_parityl")) ||
        !sv_strcmp(symbol, sv("__builtin_parityll")))
        return BuiltinParity;

    if (!sv_strcmp(symbol, sv("__builtin_popcount")) || !sv_strcmp(symbol, sv("__builtin_popcountl")) ||
        !sv_strcmp(symbol, sv("__builtin_popcountll")) || !sv_strcmp(symbol, sv("__builtin_popcountg")))
        return BuiltinPopcount;

    if (!sv_strcmp(symbol, sv("__builtin_rotateleft8")) || !sv_strcmp(symbol, sv("__builtin_rotateleft16")) ||
        !sv_strcmp(symbol, sv("__builtin_rotateleft32")) || !sv_strcmp(symbol, sv("__builtin_rotateleft64")))
        return BuiltinRotateLeft;

    if (!sv_strcmp(symbol, sv("__builtin_rotateright8")) || !sv_strcmp(symbol, sv("__builtin_rotateright16")) ||
        !sv_strcmp(symbol, sv("__builtin_rotateright32")) || !sv_strcmp(symbol, sv("__builtin_rotateright64")))
        return BuiltinRotateRight;

    if (!sv_strcmp(symbol, sv("__builtin_sadd_overflow")) || !sv_strcmp(symbol, sv("__builtin_saddl_overflow")) ||
        !sv_strcmp(symbol, sv("__builtin_saddll_overflow")))
        return BuiltinAddOverflow;

    if (!sv_strcmp(symbol, sv("__builtin_sinf")) || !sv_strcmp(symbol, sv("__builtin_sin")) ||
        !sv_strcmp(symbol, sv("__builtin_sinl")) || !sv_strcmp(symbol, sv("__builtin_sinf16")) ||
        !sv_strcmp(symbol, sv("__builtin_sinf128")))
        return BuiltinSin;

    if (!sv_strcmp(symbol, sv("__builtin_sincosf")) || !sv_strcmp(symbol, sv("__builtin_sincos")) ||
        !sv_strcmp(symbol, sv("__builtin_sincosl")) || !sv_strcmp(symbol, sv("__builtin_sincosf16")) ||
        !sv_strcmp(symbol, sv("__builtin_sincosf128")))
        return BuiltinSincos;

    if (!sv_strcmp(symbol, sv("__builtin_sincospif")) || !sv_strcmp(symbol, sv("__builtin_sincospi")) ||
        !sv_strcmp(symbol, sv("__builtin_sincospil")))
        return BuiltinSincospi;

    if (!sv_strcmp(symbol, sv("__builtin_sinhf")) || !sv_strcmp(symbol, sv("__builtin_sinh")) ||
        !sv_strcmp(symbol, sv("__builtin_sinhl")) || !sv_strcmp(symbol, sv("__builtin_sinhf16")) ||
        !sv_strcmp(symbol, sv("__builtin_sinhf128")))
        return BuiltinSinh;

    if (!sv_strcmp(symbol, sv("__builtin_smul_overflow")) || !sv_strcmp(symbol, sv("__builtin_smull_overflow")) ||
        !sv_strcmp(symbol, sv("__builtin_smulll_overflow")))
        return BuiltinMulOverflow;

    if (!sv_strcmp(symbol, sv("__builtin_ssub_overflow")) || !sv_strcmp(symbol, sv("__builtin_ssubl_overflow")) ||
        !sv_strcmp(symbol, sv("__builtin_ssubll_overflow")))
        return BuiltinSubOverflow;

    if (!sv_strcmp(symbol, sv("__builtin_stdc_bit_ceil")))
        return BuiltinStdcBitCeil;

    if (!sv_strcmp(symbol, sv("__builtin_stdc_bit_floor")))
        return BuiltinStdcBitFloor;

    if (!sv_strcmp(symbol, sv("__builtin_stdc_bit_width")))
        return BuiltinStdcBitWidth;

    if (!sv_strcmp(symbol, sv("__builtin_stdc_count_ones")))
        return BuiltinStdcCountOnes;

    if (!sv_strcmp(symbol, sv("__builtin_stdc_count_zeros")))
        return BuiltinStdcCountZeros;

    if (!sv_strcmp(symbol, sv("__builtin_stdc_first_leading_one")))
        return BuiltinStdcFirstLeadingOne;

    if (!sv_strcmp(symbol, sv("__builtin_stdc_first_leading_zero")))
        return BuiltinStdcFirstLeadingZero;

    if (!sv_strcmp(symbol, sv("__builtin_stdc_first_trailing_one")))
        return BuiltinStdcFirstTrailingOne;

    if (!sv_strcmp(symbol, sv("__builtin_stdc_first_trailing_zero")))
        return BuiltinStdcFirstTrailingZero;

    if (!sv_strcmp(symbol, sv("__builtin_stdc_has_single_bit")))
        return BuiltinStdcHasSingleBit;

    if (!sv_strcmp(symbol, sv("__builtin_stdc_leading_ones")))
        return BuiltinStdcLeadingOnes;

    if (!sv_strcmp(symbol, sv("__builtin_stdc_leading_zeros")))
        return BuiltinStdcLeadingZeros;

    if (!sv_strcmp(symbol, sv("__builtin_stdc_rotate_left")))
        return BuiltinRotateLeft;

    if (!sv_strcmp(symbol, sv("__builtin_stdc_rotate_right")))
        return BuiltinRotateRight;

    if (!sv_strcmp(symbol, sv("__builtin_stdc_trailing_ones")))
        return BuiltinStdcTrailingOnes;

    if (!sv_strcmp(symbol, sv("__builtin_stdc_trailing_zeros")))
        return BuiltinStdcTrailingZeros;

    if (!sv_strcmp(symbol, sv("__builtin_strchr")))
        return BuiltinStrchr;

    if (!sv_strcmp(symbol, sv("__builtin_strcmp")))
        return BuiltinStrcmp;

    if (!sv_strcmp(symbol, sv("__builtin_strlen")))
        return BuiltinStrlen;

    if (!sv_strcmp(symbol, sv("__builtin_strncmp")))
        return BuiltinStrncmp;

    if (!sv_strcmp(symbol, sv("__builtin_sub_overflow")))
        return BuiltinSubOverflow;

    if (!sv_strcmp(symbol, sv("__builtin_subcb")) || !sv_strcmp(symbol, sv("__builtin_subcs")) ||
        !sv_strcmp(symbol, sv("__builtin_subc")) || !sv_strcmp(symbol, sv("__builtin_subcl")) ||
        !sv_strcmp(symbol, sv("__builtin_subcll")))
        return BuiltinSubc;

    if (!sv_strcmp(symbol, sv("__builtin_tanf")) || !sv_strcmp(symbol, sv("__builtin_tan")) ||
        !sv_strcmp(symbol, sv("__builtin_tanl")) || !sv_strcmp(symbol, sv("__builtin_tanf16")) ||
        !sv_strcmp(symbol, sv("__builtin_tanf128")))
        return BuiltinTan;

    if (!sv_strcmp(symbol, sv("__builtin_tanhf")) || !sv_strcmp(symbol, sv("__builtin_tanh")) ||
        !sv_strcmp(symbol, sv("__builtin_tanhl")) || !sv_strcmp(symbol, sv("__builtin_tanhf16")) ||
        !sv_strcmp(symbol, sv("__builtin_tanhf128")))
        return BuiltinTanh;

    if (!sv_strcmp(symbol, sv("__builtin_uadd_overflow")) || !sv_strcmp(symbol, sv("__builtin_uaddl_overflow")) ||
        !sv_strcmp(symbol, sv("__builtin_uaddll_overflow")))
        return BuiltinAddOverflow;

    if (!sv_strcmp(symbol, sv("__builtin_umul_overflow")) || !sv_strcmp(symbol, sv("__builtin_umull_overflow")) ||
        !sv_strcmp(symbol, sv("__builtin_umulll_overflow")))
        return BuiltinMulOverflow;

    if (!sv_strcmp(symbol, sv("__builtin_unreachable")))
        return BuiltinUnreachable;

    if (!sv_strcmp(symbol, sv("__builtin_usub_overflow")) || !sv_strcmp(symbol, sv("__builtin_usubl_overflow")) ||
        !sv_strcmp(symbol, sv("__builtin_usubll_overflow")))
        return BuiltinSubOverflow;

    if (!sv_strcmp(symbol, sv("__builtin_va_copy")))
        return BuiltinVaCopy;

    if (!sv_strcmp(symbol, sv("__builtin_va_end")))
        return BuiltinVaEnd;

    if (!sv_strcmp(symbol, sv("__builtin_wcschr")))
        return BuiltinWcschr;

    if (!sv_strcmp(symbol, sv("__builtin_wcscmp")))
        return BuiltinWcscmp;

    if (!sv_strcmp(symbol, sv("__builtin_wcslen")))
        return BuiltinWcslen;

    if (!sv_strcmp(symbol, sv("__builtin_wcsncmp")))
        return BuiltinWcsncmp;

    if (!sv_strcmp(symbol, sv("__builtin_wmemchr")))
        return BuiltinWmemchr;

    if (!sv_strcmp(symbol, sv("__builtin_wmemcmp")))
        return BuiltinWmemcmp;

    if (!sv_strcmp(symbol, sv("__builtin_wmemcpy")))
        return BuiltinWmemcpy;

    if (!sv_strcmp(symbol, sv("__builtin_wmemmove")))
        return BuiltinWmemmove;

    if (!sv_strcmp(symbol, sv("__c11_atomic_is_lock_free")))
        return BuiltinC11AtomicIsLockFree;

    if (!sv_strcmp(symbol, sv("__sync_synchronize")))
        return BuiltinSyncSynchronize;

    if (!ctx->driver->no_builtin) {
        if (!sv_strcmp(symbol, sv("fabsf")) || !sv_strcmp(symbol, sv("fabs")) || !sv_strcmp(symbol, sv("fabsl")))
            return BuiltinFabs;

        if (!sv_strcmp(symbol, sv("memchr")))
            return BuiltinMemchr;

        if (!sv_strcmp(symbol, sv("memcmp")))
            return BuiltinMemcmp;

        if (!sv_strcmp(symbol, sv("memcpy")))
            return BuiltinMemcpy;

        if (!sv_strcmp(symbol, sv("memmove")))
            return BuiltinMemmove;

        if (!sv_strcmp(symbol, sv("memset")))
            return BuiltinMemset;

        if (!sv_strcmp(symbol, sv("stdc_bit_ceil_uc")) || !sv_strcmp(symbol, sv("stdc_bit_ceil_us")) ||
            !sv_strcmp(symbol, sv("stdc_bit_ceil_ui")) || !sv_strcmp(symbol, sv("stdc_bit_ceil_ul")) ||
            !sv_strcmp(symbol, sv("stdc_bit_ceil_ull")))
            return BuiltinStdcBitCeil;

        if (!sv_strcmp(symbol, sv("stdc_bit_floor_uc")) || !sv_strcmp(symbol, sv("stdc_bit_floor_us")) ||
            !sv_strcmp(symbol, sv("stdc_bit_floor_ui")) || !sv_strcmp(symbol, sv("stdc_bit_floor_ul")) ||
            !sv_strcmp(symbol, sv("stdc_bit_floor_ull")))
            return BuiltinStdcBitFloor;

        if (!sv_strcmp(symbol, sv("stdc_bit_width_uc")) || !sv_strcmp(symbol, sv("stdc_bit_width_us")) ||
            !sv_strcmp(symbol, sv("stdc_bit_width_ui")) || !sv_strcmp(symbol, sv("stdc_bit_width_ul")) ||
            !sv_strcmp(symbol, sv("stdc_bit_width_ull")))
            return BuiltinStdcBitWidth;

        if (!sv_strcmp(symbol, sv("stdc_count_ones_uc")) || !sv_strcmp(symbol, sv("stdc_count_ones_us")) ||
            !sv_strcmp(symbol, sv("stdc_count_ones_ui")) || !sv_strcmp(symbol, sv("stdc_count_ones_ul")) ||
            !sv_strcmp(symbol, sv("stdc_count_ones_ull")))
            return BuiltinStdcCountOnes;

        if (!sv_strcmp(symbol, sv("stdc_count_zeros_uc")) || !sv_strcmp(symbol, sv("stdc_count_zeros_us")) ||
            !sv_strcmp(symbol, sv("stdc_count_zeros_ui")) || !sv_strcmp(symbol, sv("stdc_count_zeros_ul")) ||
            !sv_strcmp(symbol, sv("stdc_count_zeros_ull")))
            return BuiltinStdcCountZeros;

        if (!sv_strcmp(symbol, sv("stdc_first_leading_one_uc")) ||
            !sv_strcmp(symbol, sv("stdc_first_leading_one_us")) ||
            !sv_strcmp(symbol, sv("stdc_first_leading_one_ui")) ||
            !sv_strcmp(symbol, sv("stdc_first_leading_one_ul")) || !sv_strcmp(symbol, sv("stdc_first_leading_one_ull")))
            return BuiltinStdcFirstLeadingOne;

        if (!sv_strcmp(symbol, sv("stdc_first_leading_zero_uc")) ||
            !sv_strcmp(symbol, sv("stdc_first_leading_zero_us")) ||
            !sv_strcmp(symbol, sv("stdc_first_leading_zero_ui")) ||
            !sv_strcmp(symbol, sv("stdc_first_leading_zero_ul")) ||
            !sv_strcmp(symbol, sv("stdc_first_leading_zero_ull")))
            return BuiltinStdcFirstLeadingZero;

        if (!sv_strcmp(symbol, sv("stdc_first_trailing_one_uc")) ||
            !sv_strcmp(symbol, sv("stdc_first_trailing_one_us")) ||
            !sv_strcmp(symbol, sv("stdc_first_trailing_one_ui")) ||
            !sv_strcmp(symbol, sv("stdc_first_trailing_one_ul")) ||
            !sv_strcmp(symbol, sv("stdc_first_trailing_one_ull")))
            return BuiltinStdcFirstTrailingOne;

        if (!sv_strcmp(symbol, sv("stdc_first_trailing_zero_uc")) ||
            !sv_strcmp(symbol, sv("stdc_first_trailing_zero_us")) ||
            !sv_strcmp(symbol, sv("stdc_first_trailing_zero_ui")) ||
            !sv_strcmp(symbol, sv("stdc_first_trailing_zero_ul")) ||
            !sv_strcmp(symbol, sv("stdc_first_trailing_zero_ull")))
            return BuiltinStdcFirstTrailingZero;

        if (!sv_strcmp(symbol, sv("stdc_has_single_bit_uc")) || !sv_strcmp(symbol, sv("stdc_has_single_bit_us")) ||
            !sv_strcmp(symbol, sv("stdc_has_single_bit_ui")) || !sv_strcmp(symbol, sv("stdc_has_single_bit_ul")) ||
            !sv_strcmp(symbol, sv("stdc_has_single_bit_ull")))
            return BuiltinStdcHasSingleBit;

        if (!sv_strcmp(symbol, sv("stdc_leading_ones_uc")) || !sv_strcmp(symbol, sv("stdc_leading_ones_us")) ||
            !sv_strcmp(symbol, sv("stdc_leading_ones_ui")) || !sv_strcmp(symbol, sv("stdc_leading_ones_ul")) ||
            !sv_strcmp(symbol, sv("stdc_leading_ones_ull")))
            return BuiltinStdcLeadingOnes;

        if (!sv_strcmp(symbol, sv("stdc_leading_zeros_uc")) || !sv_strcmp(symbol, sv("stdc_leading_zeros_us")) ||
            !sv_strcmp(symbol, sv("stdc_leading_zeros_ui")) || !sv_strcmp(symbol, sv("stdc_leading_zeros_ul")) ||
            !sv_strcmp(symbol, sv("stdc_leading_zeros_ull")))
            return BuiltinStdcLeadingZeros;

        if (!sv_strcmp(symbol, sv("stdc_trailing_ones_uc")) || !sv_strcmp(symbol, sv("stdc_trailing_ones_us")) ||
            !sv_strcmp(symbol, sv("stdc_trailing_ones_ui")) || !sv_strcmp(symbol, sv("stdc_trailing_ones_ul")) ||
            !sv_strcmp(symbol, sv("stdc_trailing_ones_ull")))
            return BuiltinStdcTrailingOnes;

        if (!sv_strcmp(symbol, sv("stdc_trailing_zeros_uc")) || !sv_strcmp(symbol, sv("stdc_trailing_zeros_us")) ||
            !sv_strcmp(symbol, sv("stdc_trailing_zeros_ui")) || !sv_strcmp(symbol, sv("stdc_trailing_zeros_ul")) ||
            !sv_strcmp(symbol, sv("stdc_trailing_zeros_ull")))
            return BuiltinStdcTrailingZeros;

        if (!sv_strcmp(symbol, sv("strchr")))
            return BuiltinStrchr;

        if (!sv_strcmp(symbol, sv("strcmp")))
            return BuiltinStrcmp;

        if (!sv_strcmp(symbol, sv("strlen")))
            return BuiltinStrlen;

        if (!sv_strcmp(symbol, sv("strncmp")))
            return BuiltinStrncmp;

        if (!sv_strcmp(symbol, sv("wcschr")))
            return BuiltinWcschr;

        if (!sv_strcmp(symbol, sv("wcscmp")))
            return BuiltinWcscmp;

        if (!sv_strcmp(symbol, sv("wcslen")))
            return BuiltinWcslen;

        if (!sv_strcmp(symbol, sv("wcsncmp")))
            return BuiltinWcsncmp;

        if (!sv_strcmp(symbol, sv("wmemchr")))
            return BuiltinWmemchr;

        if (!sv_strcmp(symbol, sv("wmemcmp")))
            return BuiltinWmemcmp;

        if (!sv_strcmp(symbol, sv("wmemcpy")))
            return BuiltinWmemcpy;

        if (!sv_strcmp(symbol, sv("wmemmove")))
            return BuiltinWmemmove;
    }

    return BuiltinNone;
}

struct Decl *CreateFunctionDecl(struct ASTContext *ctx, struct SrcLoc Loc, struct sv symbol, struct QualType *type,
                                struct list_head *params, struct list_head *attrs, bool is_static, bool is_extern,
                                bool is_inline, bool is_noreturn)
{
    struct FunctionDecl *new = arena_bump(&ctx->arena, sizeof *new);
    InitRedecl(&new->redecl, Loc, FunctionDecl, false);

    list_cut_before(&new->attrs, attrs, attrs);
    list_cut_before(&new->params, params, params);

    new->type = type;
    new->body = nullptr;
    new->symbol = symbol;

    new->is_invalid = false;
    new->is_static = is_static;
    new->is_extern = is_extern;
    new->is_inline = is_inline;
    new->is_noreturn = is_noreturn;

    enum BuiltinFunctionClass builtin = function_builtin(ctx, symbol, type);
    if (builtin != BuiltinNone) {
        struct Attr *attr = CreateBuiltinAttr(ctx, builtin);
        list_add_tail(&attr->node, &new->attrs);
    }

    auto proto_ty = type_container_of(type, struct FunctionProtoType);
    if (IsAutoType(proto_ty->return_ty->base)) {
        report_error(ctx->report, Loc, "'auto' not allowed in function return type");
    }

    struct QualType *return_ty = type_canonical(ctx, proto_ty->return_ty);
    if (IsArrayType(return_ty->base)) {
        new->is_invalid = true;
        report_error(ctx->report, Loc, "function cannot return array type '%T'", proto_ty->return_ty);
    }

    if (IsFunctionProtoType(return_ty->base)) {
        new->is_invalid = true;
        report_error(ctx->report, Loc, "function cannot return function type '%T'", proto_ty->return_ty);
    }

    struct ParmVarDecl *it;
    list_for_each_entry (it, &new->params, node) {
        struct QualType *canon = type_canonical(ctx, it->type);
        if (!IsVoidType(canon->base))
            continue;

        if (proto_ty->num_params > 0 || proto_ty->is_vararg) {
            report_error(ctx->report, it->Loc, "'void' must be the first and only parameter if specified");
        }
    }

    if (!sv_strcmp(symbol, sv("main"))) {
        diagnose_main_signature(ctx, new);
    }

    return &new->decl;
}

void UpdateFunctionDecl(struct FunctionDecl *decl, struct Stmt *body)
{
    decl->body = body;
    decl->is_definition = true;
}

static void diagnose_array_type(struct ASTContext *ctx, struct SrcLoc Loc, struct sv symbol,
                                struct IncompleteArrayType *arr)
{
    struct QualType *elem = type_canonical(ctx, arr->elem);
    if (!IsCompleteType(ctx, elem->base)) {
        report_error(ctx->report, Loc, "array has incomplete element type '%T'", arr->elem);
    }

    if (IsFunctionProtoType(elem->base)) {
        if (sv_empty(symbol)) {
            report_error(ctx->report, Loc, "'type name' declared as array of functions of type '%T'", arr->elem);
        } else {
            report_error(ctx->report, Loc, "'%S' declared as array of functions of type '%T'", symbol, arr->elem);
        }
    }

    if (IsRecordType(elem->base)) {
        auto record_ty = type_container_of(elem, struct RecordType);
        if (record_flexible(ctx, record_ty->decl)) {
            report_warning(ctx->report, Loc, "'%T' may not be used as an array element due to flexible array member",
                           elem);
        }
    }
}

static inline void diagnose_decl_alignment(struct ASTContext *ctx, struct QualType *type, struct list_head *attrs)
{
    struct AlignedAttr *attr = attrs_max_aligned(attrs);
    if (!attr || attr->is_invalid)
        return;

    size_t minimum = type_alignof(ctx, type->base);
    if (attr->align != 0 && attr->align < minimum) {
        report_error(ctx->report, attr->Loc, "requested alignment is less than minimum alignment of %zu for type '%T'",
                     minimum, type);
    }
}

struct Decl *CreateVarDecl(struct ASTContext *ctx, struct FunctionDecl *fn_decl, struct SrcLoc Loc, struct sv symbol,
                           struct QualType *type, struct list_head *attrs, bool is_static, bool is_extern,
                           bool is_register, bool is_constexpr)
{
    struct VarDecl *new = arena_bump(&ctx->arena, sizeof *new);
    InitRedecl(&new->redecl, Loc, VarDecl, !is_extern);

    new->type = type;
    new->symbol = symbol;
    new->expr = nullptr;
    new->value = nullptr;
    INIT_LIST_HEAD(&new->nrvo);

    new->is_nrvo = false;
    new->is_static = is_static;
    new->is_extern = is_extern;
    new->is_register = is_register;
    new->is_constexpr = is_constexpr;
    new->is_file_scope = !fn_decl;
    list_cut_before(&new->attrs, attrs, attrs);

    bool is_vla = IsVariableArrayType(type->base);
    if (!fn_decl && is_vla) {
        report_error(ctx->report, Loc, "variable length array declaration not allowed at file scope");
    }

    if (is_static && is_vla) {
        report_error(ctx->report, Loc, "variable length array declaration cannot have 'static' storage duration");
    }

    if (is_extern && is_vla) {
        report_error(ctx->report, Loc, "variable length array declaration cannot have 'extern' linkage");
    }

    if (is_extern && !is_vla && IsVariablyModifiedType(ctx, type->base)) {
        report_error(ctx->report, Loc, "variably modified type declaration cannot have 'extern' linkage");
    }

    struct QualType *canon = type_canonical(ctx, type);
    if (IsVoidType(canon->base)) {
        report_error(ctx->report, Loc, "variable has incomplete type '%T'", type);
    }

    if (IsArrayType(canon->base)) {
        auto arr = type_container_of(canon, struct IncompleteArrayType);
        diagnose_array_type(ctx, Loc, symbol, arr);
    }

    diagnose_decl_alignment(ctx, type, &new->attrs);
    return &new->decl;
}

static void complete_auto_type(struct ASTContext *ctx, struct VarDecl *decl, struct Expr *expr)
{
    if (!expr) {
        report_error(ctx->report, decl->Loc,
                     "declaration of variable '%S' with deduced type 'auto' requires an initializer", decl->symbol);
        return;
    }

    decl->type = CreateAutoType(ctx, expr->type);
}

static void complete_incomplete_array(struct ASTContext *ctx, struct VarDecl *decl, struct Expr *expr)
{
    if (!expr) {
        if (decl->is_extern)
            return;

        if (decl->is_file_scope) {
            report_warning(ctx->report, decl->Loc, "tentative array definition assumed to have one element");
            return;
        }

        report_error(ctx->report, decl->Loc,
                     "definition of variable with array type needs an explicit size or an initializer");
        return;
    }

    struct QualType *canon = type_canonical(ctx, expr->type);
    if (!IsConstantArrayType(canon->base)) {
        report_error(ctx->report, expr->Loc, "array initializer must be an initializer list or string literal");
        return;
    }

    decl->type = expr->type;
}

void complete_initializer(struct ASTContext *ctx, struct VarDecl *decl, struct Expr *expr)
{
    if (!expr) {
        if (decl->is_constexpr) {
            report_error(ctx->report, decl->Loc, "constexpr variable '%S' must be initialized by a constant expression",
                         decl->symbol);
        }
        return;
    }

    struct QualType *canon = type_canonical(ctx, decl->type);
    if (IsArrayType(canon->base)) {
        if (expr->kind != StringLiteral && expr->kind != InitListExpr) {
            report_error(ctx->report, expr->Loc, "array initializer must be an initializer list or string literal");
            return;
        }
    } else if (!IsErrorExpr(expr)) {
        struct QualType *type = type_unqual(ctx, decl->type);
        struct Expr *conv = FunctionArrayLValueConversion(ctx, expr);

        if (!IsAssignmentCompatible(ctx, conv, type)) {
            struct QualType *dst = type_canonical(ctx, type);
            struct QualType *src = type_canonical(ctx, conv->type);
            if (IsNullptrType(dst->base)) {
                report_error(ctx->report, expr->Loc,
                             "initializing '%T' (aka 'nullptr_t') with an expression of incompatible type '%T'", type,
                             expr->type);
            } else if (IsPointerType(src->base) && IsIntegerType(dst->base)) {
                report_error(
                    ctx->report, expr->Loc,
                    "incompatible pointer to integer conversion initializing '%T' with an expression of type '%T'",
                    type, expr->type);
            } else if (IsIntegerType(src->base) && IsPointerType(dst->base)) {
                report_error(
                    ctx->report, expr->Loc,
                    "incompatible integer to pointer conversion initializing '%T' with an expression of type '%T'",
                    type, expr->type);
            } else {
                report_error(ctx->report, expr->Loc, "incompatible types in initialization ('%T' and '%T')", type,
                             expr->type);
            }
            return;
        }

        if (IsExprDiscardsQualifiers(ctx, type, expr->type)) {
            report_warning(ctx->report, expr->Loc,
                           "initializing '%T' with an expression of type '%T' discards qualifiers", decl->type,
                           expr->type);
        }

        expr = TryImplicitConversion(ctx, expr, type);
    }

    decl->expr = expr;
    decl->is_definition = true;

    if (decl->is_constexpr) {
        decl->value = eval_expr(ctx, expr);
        if (IsPointerType(canon->base)) {
            if (!IsAPInt(decl->value)) {
                report_error(ctx->report, decl->Loc, "constexpr pointer initializer is not null");
                return;
            }

            auto ival = container_of(decl->value, struct APInt, base);
            if (mps_sign(ival->value)) {
                report_error(ctx->report, decl->Loc, "constexpr pointer initializer is not null");
                return;
            }
        }

        if (IsAPLValue(decl->value) || IsAPInvalid(decl->value)) {
            report_error(ctx->report, expr->Loc, "constexpr variable '%S' must be initialized by a constant expression",
                         decl->symbol);
            return;
        }
    }
}

void UpdateVarDecl(struct ASTContext *ctx, struct VarDecl *decl, struct Expr *expr)
{
    if (IsAutoType(decl->type->base)) {
        complete_auto_type(ctx, decl, expr);
    }

    struct QualType *canon = type_canonical(ctx, decl->type);
    if (IsIncompleteArrayType(canon->base)) {
        complete_incomplete_array(ctx, decl, expr);
    }

    complete_initializer(ctx, decl, expr);
}

struct Decl *CreateParmVarDecl(struct ASTContext *ctx, struct SrcLoc Loc, struct sv symbol, struct QualType *type,
                               struct list_head *attrs, bool is_register)
{
    struct ParmVarDecl *new = arena_bump(&ctx->arena, sizeof *new);
    InitValueDecl(&new->vdecl, Loc, ParmVarDecl);

    new->symbol = symbol;
    new->type = type_decay(ctx, type);
    new->is_register = is_register;
    list_cut_before(&new->attrs, attrs, attrs);

    if (IsAutoType(type->base)) {
        report_error(ctx->report, Loc, "'auto' not allowed in function prototype");
    }

    struct QualType *canon = type_canonical(ctx, type);
    if (!sv_empty(symbol) && IsVoidType(canon->base)) {
        report_error(ctx->report, Loc, "argument may not have 'void' type");
    }

    if (IsArrayType(canon->base)) {
        auto arr = type_container_of(canon, struct IncompleteArrayType);
        diagnose_array_type(ctx, Loc, symbol, arr);
    }

    return &new->decl;
}

struct ParmVarDecl *params_next(struct ASTContext *ctx, struct ParmVarDecl *param, struct FunctionDecl *decl)
{
    struct ParmVarDecl *it = list_prepare_entry(param, &decl->params, node);

    list_for_each_entry_continue (it, &decl->params, node) {
        struct QualType *canon = type_canonical(ctx, it->type);
        if (!IsVoidType(canon->base))
            return it;
    }

    return nullptr;
}

struct Decl *CreateLabelDecl(struct ASTContext *ctx, struct SrcLoc Loc, struct sv symbol)
{
    struct LabelDecl *new = arena_bump(&ctx->arena, sizeof *new);
    InitDecl(&new->decl, Loc, LabelDecl);
    new->symbol = symbol;
    return &new->decl;
}

bool enum_compatible(struct ASTContext *ctx, struct EnumDecl *decl, struct list_head *enums)
{
    struct list_head *decl_enums = &decl->enums;
    if (list_empty(enums) || list_empty(decl_enums))
        return true;

    auto a = list_first_entry(enums, struct Decl, node);
    auto b = list_first_entry(decl_enums, struct Decl, node);

    while (!list_entry_is_head(a, enums, node) && !list_entry_is_head(b, decl_enums, node)) {
        if (a->kind != EnumConstantDecl) {
            a = list_next_entry(a, node);
            continue;
        }

        if (b->kind != EnumConstantDecl) {
            b = list_next_entry(b, node);
            continue;
        }

        if (!decl_equal(ctx, a, b))
            return false;

        a = list_next_entry(a, node);
        b = list_next_entry(b, node);
    }

    return list_entry_is_head(a, enums, node) && list_entry_is_head(b, decl_enums, node);
}

static inline void enum_required_bits(struct list_head *enums, size_t *positive_bits, size_t *negative_bits)
{
    *positive_bits = 0;
    *negative_bits = 0;

    struct Decl *it;
    list_for_each_entry (it, enums, node) {
        if (it->kind != EnumConstantDecl)
            continue;

        auto item = container_of(it, struct EnumConstantDecl, decl);
        if (!item->value)
            continue;

        struct mps value = item->value->value;
        if (mps_sign(value) > 0) {
            *positive_bits = max(*positive_bits, zu(mps_log2(value) + 1));
        } else if (mps_sign(value) < 0) {
            *negative_bits = max(*negative_bits, zu(mps_log2(mps_not(value)) + 2));
        }
    }
}

static inline struct QualType *enum_compatible_type(struct ASTContext *ctx, struct SrcLoc Loc,
                                                    struct QualType *underlying, struct list_head *enums)
{
    if (underlying) {
        struct QualType *canon = type_canonical(ctx, underlying);
        if (!IsIntegerType(canon->base)) {
            report_error(ctx->report, Loc, "non-integral type '%T' is an invalid underlying type", underlying);
            return GetIntType(ctx);
        }

        return type_unqual(ctx, canon);
    }

    size_t positive_bits, negative_bits;
    enum_required_bits(enums, &positive_bits, &negative_bits);

    if (negative_bits) {
        size_t bits = max(positive_bits + 1, negative_bits);
        if (bits <= type_bitsof(ctx, GetIntType(ctx)->base))
            return GetIntType(ctx);

        if (bits <= type_bitsof(ctx, GetLongType(ctx)->base))
            return GetLongType(ctx);

        return GetLongLongType(ctx);
    } else {
        size_t bits = positive_bits;
        if (bits <= type_bitsof(ctx, GetUIntType(ctx)->base))
            return GetUIntType(ctx);

        if (bits <= type_bitsof(ctx, GetULongType(ctx)->base))
            return GetULongType(ctx);

        return GetULongLongType(ctx);
    }
}

static inline bool enum_int_representable(struct ASTContext *ctx, struct EnumDecl *decl)
{
    size_t positive_bits, negative_bits;
    enum_required_bits(&decl->enums, &positive_bits, &negative_bits);

    size_t bits = type_bitsof(ctx, GetIntType(ctx)->base);
    return positive_bits < bits && negative_bits <= bits;
}

static inline void enum_complete(struct ASTContext *ctx, struct SrcLoc Loc, struct EnumDecl *decl)
{
    if (!decl->is_definition) {
        report_warning(ctx->report, Loc, "ISO C forbids forward references to 'enum' types");
        return;
    }

    struct QualType *type = decl->compatible;
    if (!decl->underlying && enum_int_representable(ctx, decl)) {
        type = GetIntType(ctx);
    }

    size_t bits = type_bitsof(ctx, type->base);
    bool is_signed = IsSignedIntegerOrEnumerationType(ctx, type->base);

    struct Decl *it;
    list_for_each_entry (it, &decl->enums, node) {
        if (it->kind != EnumConstantDecl)
            continue;

        auto item = container_of(it, struct EnumConstantDecl, decl);
        item->type = type;

        if (item->expr) {
            item->expr = TryImplicitConversion(ctx, item->expr, type);
        }

        if (item->value) {
            struct mps ivalue = item->value->value;
            if (ivalue.size > bits)
                ivalue = mps_reduce(ivalue, bits);

            if (ivalue.size < bits)
                ivalue = mps_extend(ivalue, bits);

            item->value->value = mps_signed(ivalue, is_signed);
        }
    }
}

struct Decl *CreateEnumDecl(struct ASTContext *ctx, struct SrcLoc Loc, struct sv symbol, struct QualType *underlying,
                            struct list_head *enums, struct list_head *attrs, bool is_definition)
{
    struct EnumDecl *new = arena_bump(&ctx->arena, sizeof *new);
    InitRedecl(&new->redecl, Loc, EnumDecl, is_definition);

    new->parent = nullptr;
    new->symbol = symbol;
    new->compatible = enum_compatible_type(ctx, Loc, underlying, enums);
    new->underlying = underlying;

    list_cut_before(&new->attrs, attrs, attrs);
    list_cut_before(&new->enums, enums, enums);

    enum_complete(ctx, Loc, new);
    return &new->decl;
}

struct Decl *CreateEnumConstantDecl(struct ASTContext *ctx, struct SrcLoc Loc, struct sv symbol, struct QualType *type,
                                    struct Expr *expr, struct EnumConstantDecl *prev, struct list_head *attrs)
{
    struct EnumConstantDecl *new = arena_bump(&ctx->arena, sizeof *new);
    InitValueDecl(&new->vdecl, Loc, EnumConstantDecl);

    new->type = type;
    new->symbol = symbol;
    list_cut_before(&new->attrs, attrs, attrs);

    if (expr) {
        new->expr = CreateConstantExpr(ctx, expr);
        new->value = EvalIntegerExpr(ctx, new->expr);
    } else {
        struct mps value;
        if (prev) {
            value = mps_extend(prev->value->value, 128);
            value = mps_add_imm_u(value, 1);
        } else {
            value = mps_new(mpi_umin_new(128), true);
        }

        struct APValue *ival = CreateAPInt(ctx, value);
        new->expr = nullptr;
        new->value = container_of(ival, struct APInt, base);
    }

    return &new->decl;
}

static inline size_t record_named_members(struct RecordDecl *record)
{
    size_t num_members = 0;
    struct ValueDecl *it = nullptr;

    while ((it = record_next(it, record))) {
        if (!sv_empty(it->symbol))
            num_members++;
    }

    return num_members;
}

static struct FieldDecl *record_flexible(struct ASTContext *ctx, struct RecordDecl *record)
{
    struct Redecl *redecl = redecl_definition(&record->redecl);
    record = container_of(redecl, struct RecordDecl, redecl);

    struct ValueDecl *it = record_prev(nullptr, record);
    if (!it || it->kind != FieldDecl)
        return nullptr;

    auto field = container_of(it, struct FieldDecl, vdecl);
    struct QualType *canon = type_canonical(ctx, field->type);
    if (!IsIncompleteArrayType(canon->base))
        return nullptr;

    return field;
}

static void record_layout(struct ASTContext *ctx, struct RecordDecl *record)
{
    struct Attr *max_alignment = attrs_lookup(&record->attrs, MaxFieldAlignmentAttr);
    struct ASTRecordLayout *new = arena_bump(&ctx->arena, struct_size(new, field_offsets, record->num_fields));

    size_t size = 0;
    size_t alignment = 1;

    struct ValueDecl *it = nullptr;
    while ((it = record_next(it, record))) {
        if (it->kind != FieldDecl)
            continue;

        auto field = container_of(it, struct FieldDecl, vdecl);
        if (field->is_invalid)
            continue;

        bool is_bitfield = field->bits;
        size_t field_size = type_sizeof(ctx, field->type->base) * 8;
        size_t field_alignment = decl_alignof(ctx, it);

        if (max_alignment) {
            auto attr = container_of(max_alignment, struct MaxFieldAlignmentAttr, attr);
            field_alignment = min(field_alignment, attr->alignment / 8);
        }

        size_t offset;
        if (record->is_union) {
            offset = 0;
            size = max(size, field_size);
        } else if (!is_bitfield) {
            size = ALIGN(size, field_alignment * 8);
            offset = size;
            size += field_size;
        } else {
            struct APInt *ival = EvalIntegerExpr(ctx, field->bits);
            size_t width = mps_to_u64(ival->value);

            size_t start = ALIGN_DOWN(size, field_alignment * 8);
            size_t available = start + field_size - size;

            if (width == 0 || width > available) {
                size = ALIGN(size, field_alignment * 8);
            }

            offset = size;
            size += width;
        }

        new->field_offsets[field->index] = offset;

        if (!is_bitfield || !sv_empty(field->symbol)) {
            alignment = max(alignment, field_alignment);
        }
    }

    struct AlignedAttr *attr = attrs_max_aligned(&record->attrs);
    if (attr && !attr->is_invalid) {
        alignment = max(alignment, attr->align);
    }

    new->size = ALIGN((size + 7) / 8, alignment);
    new->alignment = alignment;
    record->layout = new;
}

static void record_complete(struct ASTContext *ctx, struct RecordDecl *record)
{
    struct FieldDecl *flexible = record_flexible(ctx, record);

    struct Decl *it;
    list_for_each_entry (it, &record->fields, node) {
        if (it->kind == RecordDecl) {
            auto derived = container_of(it, struct RecordDecl, decl);
            derived->parent = record;
            continue;
        }

        if (it->kind == EnumDecl) {
            auto derived = container_of(it, struct EnumDecl, decl);
            derived->parent = record;
            continue;
        }

        if (!sv_empty(it->symbol)) {
            struct ValueDecl *found = record_lookup(record, it->symbol);
            if (&found->decl != it) {
                record->is_invalid = true;
                report_error(ctx->report, it->Loc, "duplicate member '%S'", it->symbol);
            }
        }

        if (it->kind == FieldDecl) {
            auto field = container_of(it, struct FieldDecl, vdecl);
            if (field->is_invalid) {
                record->is_invalid = true;
                continue;
            }

            field->index = record->num_fields++;
            struct QualType *canon = type_canonical(ctx, field->type);

            if (!record->is_union && IsRecordType(canon->base)) {
                auto record_ty = type_container_of(canon, struct RecordType);
                if (record_flexible(ctx, record_ty->decl)) {
                    report_warning(ctx->report, field->Loc,
                                   "'%S' may not be nested in a struct due to flexible array member", field->symbol);
                }
            }

            if (IsIncompleteArrayType(canon->base) && field != flexible) {
                record->is_invalid = true;
                if (record->is_union) {
                    report_warning(ctx->report, field->Loc,
                                   "flexible array member '%S' in a union is a Microsoft extension", field->symbol);
                } else {
                    report_error(ctx->report, field->Loc,
                                 "flexible array member '%S' with type '%T' is not at the end of struct", field->symbol,
                                 field->type);
                }
            }
        }
    }

    size_t num_members = record_named_members(record);
    if (flexible) {
        if (record->is_union) {
            report_warning(ctx->report, flexible->Loc, "flexible array member '%S' in a union is a Microsoft extension",
                           flexible->symbol);
        } else if (num_members == 1) {
            report_warning(ctx->report, flexible->Loc,
                           "flexible array member '%S' in otherwise empty struct is a Microsoft extension",
                           flexible->symbol);
        }
    }

    if (record->num_fields > 0 && num_members == 0) {
        report_warning(ctx->report, record->Loc, "%s without named members is a GNU extension",
                       record->is_union ? "union" : "struct");
    }

    record_layout(ctx, record);
}

bool record_compatible(struct ASTContext *ctx, struct list_head *a, struct list_head *b)
{
    if (list_empty(a) || list_empty(b))
        return true;

    auto i = list_first_entry(a, struct Decl, node);
    auto j = list_first_entry(b, struct Decl, node);

    while (!list_entry_is_head(i, a, node) && !list_entry_is_head(j, b, node)) {
        if (i->kind != FieldDecl && i->kind != IndirectFieldDecl) {
            i = list_next_entry(i, node);
            continue;
        }

        if (j->kind != FieldDecl && j->kind != IndirectFieldDecl) {
            j = list_next_entry(j, node);
            continue;
        }

        if (!decl_equal(ctx, i, j))
            return false;

        i = list_next_entry(i, node);
        j = list_next_entry(j, node);
    }

    return list_entry_is_head(i, a, node) && list_entry_is_head(j, b, node);
}

struct FieldDecl *record_indexof(struct RecordDecl *record, size_t index)
{
    struct ValueDecl *it = nullptr;
    while ((it = record_next(it, record))) {
        if (it->kind != FieldDecl)
            continue;

        auto field = container_of(it, struct FieldDecl, vdecl);
        if (field->index == index)
            return field;
    }

    return nullptr;
}

size_t record_offset(struct ASTContext *ctx, struct RecordDecl *record, struct ValueDecl *member)
{
    if (member->kind == FieldDecl) {
        auto field = container_of(member, struct FieldDecl, vdecl);
        return record->layout->field_offsets[field->index] / 8;
    }

    assert(member->kind == IndirectFieldDecl);
    auto indirect = container_of(member, struct IndirectFieldDecl, vdecl);

    size_t offset = 0;
    for (size_t i = 0; i < indirect->num_paths; i++) {
        auto path = indirect->paths[i];
        offset += record->layout->field_offsets[path->index] / 8;

        if (i < indirect->num_paths - 1) {
            struct QualType *canon = type_canonical(ctx, path->type);
            auto record_ty = type_container_of(canon, struct RecordType);
            record = type_record_decl(record_ty);
        }
    }

    return offset;
}

struct ValueDecl *record_next(struct ValueDecl *field, struct RecordDecl *record)
{
    struct ValueDecl *it = list_prepare_entry(field, &record->fields, node);
    list_for_each_entry_continue (it, &record->fields, node) {
        if (it->kind == FieldDecl || it->kind == IndirectFieldDecl)
            return it;
    }

    return nullptr;
}

struct ValueDecl *record_prev(struct ValueDecl *field, struct RecordDecl *record)
{
    struct ValueDecl *it = list_prepare_entry(field, &record->fields, node);
    list_for_each_entry_continue_reverse (it, &record->fields, node) {
        if (it->kind == FieldDecl || it->kind == IndirectFieldDecl)
            return it;
    }

    return nullptr;
}

struct ValueDecl *record_lookup(struct RecordDecl *decl, struct sv sym_field)
{
    struct Redecl *redecl = redecl_definition(&decl->redecl);
    decl = container_of(redecl, struct RecordDecl, redecl);

    struct ValueDecl *it = nullptr;
    while ((it = record_next(it, decl))) {
        if (!sv_strcmp(it->symbol, sym_field))
            break;
    }

    return it;
}

static bool type_contains_const(struct ASTContext *ctx, struct QualType *type)
{
    struct QualType *canon = type_canonical(ctx, type);
    if (canon->quals & TQ_CONST)
        return true;

    if (IsArrayType(canon->base)) {
        struct QualType *elem_ty = GetElementType(ctx, canon);
        return type_contains_const(ctx, elem_ty);
    }

    if (IsRecordType(canon->base)) {
        auto record_ty = type_container_of(canon, struct RecordType);
        return record_lookup_const_member(ctx, record_ty->decl);
    }

    return false;
}

struct ValueDecl *record_lookup_const_member(struct ASTContext *ctx, struct RecordDecl *record)
{
    struct Redecl *redecl = redecl_definition(&record->redecl);
    auto def = container_of(redecl, struct RecordDecl, redecl);

    struct ValueDecl *it = nullptr;
    while ((it = record_next(it, def))) {
        if (type_contains_const(ctx, it->type))
            return it;
    }

    return nullptr;
}

struct Decl *CreateRecordDecl(struct ASTContext *ctx, struct SrcLoc Loc, struct sv symbol, struct list_head *fields,
                              struct list_head *attrs, bool is_union, bool is_definition)
{
    struct RecordDecl *new = arena_bump(&ctx->arena, sizeof *new);
    InitRedecl(&new->redecl, Loc, RecordDecl, is_definition);

    new->layout = nullptr;
    new->parent = nullptr;
    new->num_fields = 0;

    new->symbol = symbol;
    new->is_invalid = false;
    new->is_union = is_union;

    list_cut_before(&new->attrs, attrs, attrs);
    list_cut_before(&new->fields, fields, fields);

    if (new->is_definition) {
        record_complete(ctx, new);
    }

    return &new->decl;
}

struct FieldDecl *field_canonical(struct ValueDecl *decl)
{
    if (decl->kind == FieldDecl)
        return container_of(decl, struct FieldDecl, decl);

    if (decl->kind == IndirectFieldDecl) {
        auto indirect = container_of(decl, struct IndirectFieldDecl, decl);
        return indirect->paths[indirect->num_paths - 1];
    }

    unreachable();
}

struct Decl *CreateFieldDecl(struct ASTContext *ctx, struct SrcLoc Loc, struct sv symbol, struct QualType *type,
                             struct list_head *attrs, struct Expr *bits)
{
    struct FieldDecl *new = arena_bump(&ctx->arena, sizeof *new);
    InitValueDecl(&new->vdecl, Loc, FieldDecl);

    new->bits = bits;
    new->type = type;
    new->symbol = symbol;
    new->is_invalid = false;
    list_cut_before(&new->attrs, attrs, attrs);

    if (IsVariablyModifiedType(ctx, type->base)) {
        new->is_invalid = true;
        report_error(ctx->report, Loc, "fields must have a constant size");
    }

    struct QualType *canon = type_canonical(ctx, type);
    if (!IsCompleteType(ctx, type->base) && !IsIncompleteArrayType(canon->base)) {
        new->is_invalid = true;
        report_error(ctx->report, Loc, "field has incomplete type '%T'", type);
    }

    struct AlignedAttr *aligned = attrs_max_aligned(&new->attrs);
    diagnose_decl_alignment(ctx, type, &new->attrs);

    if (bits != nullptr) {
        if (aligned != nullptr) {
            new->is_invalid = true;
            report_error(ctx->report, aligned->Loc, "'%s' attribute cannot be applied to a bit-field",
                         aligned->gnu ? "aligned" : "alignas");
        }

        if (!IsIntegerType(canon->base)) {
            new->is_invalid = true;
            if (sv_empty(symbol)) {
                report_error(ctx->report, Loc, "anonymous bit-field has non-integral type '%T'", type);
            } else {
                report_error(ctx->report, Loc, "bit-field '%S' has non-integral type '%T'", symbol, type);
            }
            return &new->decl;
        }

        struct APInt *ival = EvalIntegerExpr(ctx, bits);
        if (!ival) {
            new->is_invalid = true;
            return &new->decl;
        }

        if (mps_sign(ival->value) < 0) {
            new->is_invalid = true;
            if (sv_empty(symbol)) {
                report_error(ctx->report, Loc, "anonymous bit-field has negative width (%I)", ival->value);
            } else {
                report_error(ctx->report, Loc, "bit-field '%S' has negative width (%I)", symbol, ival->value);
            }
            return &new->decl;
        }

        if (zu(mps_log2(ival->value)) >= sizeof(size_t) * 8) {
            new->is_invalid = true;
            if (sv_empty(symbol)) {
                report_error(ctx->report, Loc, "anonymous bit-field is too wide (%I bits)", ival->value);
            } else {
                report_error(ctx->report, Loc, "bit-field '%S' is too wide (%I bits)", symbol, ival->value);
            }
            return &new->decl;
        }

        size_t bits = mps_to_u64(ival->value);
        if (bits == 0 && !sv_empty(symbol)) {
            new->is_invalid = true;
            report_error(ctx->report, Loc, "named bit-field '%S' has zero width", symbol);
        }

        size_t max_bits = type_bitsof(ctx, canon->base);
        if (mps_gt_imm_u(ival->value, max_bits)) {
            new->is_invalid = true;
            if (sv_empty(symbol)) {
                report_error(ctx->report, Loc,
                             "width of anonymous bit-field (%zu bits) exceeds the width of its type (%zu %s)", bits,
                             max_bits, max_bits == 1 ? "bit" : "bits");
            } else {
                report_error(ctx->report, Loc,
                             "width of bit-field '%S' (%zu bits) exceeds the width of its type (%zu %s)", symbol, bits,
                             max_bits, max_bits == 1 ? "bit" : "bits");
            }
        }
    }

    return &new->decl;
}

struct Decl *CreateIndirectFieldDecl(struct ASTContext *ctx, struct SrcLoc Loc, struct ValueDecl *indirect,
                                     struct FieldDecl *anoy)
{
    struct IndirectFieldDecl *new = arena_bump(&ctx->arena, sizeof *new);
    InitValueDecl(&new->vdecl, Loc, IndirectFieldDecl);

    new->type = indirect->type;
    new->symbol = indirect->symbol;

    if (indirect->kind == FieldDecl) {
        new->num_paths = 2;
        new->paths = arena_bump(&ctx->arena, new->num_paths * sizeof(*new->paths));
        new->paths[0] = anoy;
        new->paths[1] = container_of(indirect, struct FieldDecl, decl);
    } else {
        assert(indirect->kind == IndirectFieldDecl);
        auto idecl = container_of(indirect, struct IndirectFieldDecl, decl);

        new->num_paths = idecl->num_paths + 1;
        new->paths = arena_bump(&ctx->arena, new->num_paths * sizeof(*new->paths));
        new->paths[0] = anoy;

        for (size_t i = 0; i < idecl->num_paths; i++) {
            new->paths[i + 1] = idecl->paths[i];
        }
    }

    return &new->decl;
}

struct Decl *CreateTypedefDecl(struct ASTContext *ctx, struct SrcLoc Loc, struct sv symbol, struct QualType *type,
                               struct list_head *attrs)
{
    struct TypedefDecl *new = arena_bump(&ctx->arena, sizeof *new);
    InitDecl(&new->decl, Loc, TypedefDecl);

    new->type = type;
    new->symbol = symbol;
    list_cut_before(&new->attrs, attrs, attrs);

    if (IsAutoType(type->base)) {
        report_error(ctx->report, Loc, "'auto' not allowed in typedef");
    }

    return &new->decl;
}

struct TranslationUnitDecl *CreateTranslationUnitDecl(struct ASTContext *ctx, struct SrcLoc Loc,
                                                      struct list_head *groups)
{
    struct TranslationUnitDecl *new = arena_bump(&ctx->arena, sizeof *new);
    InitDecl(&new->decl, Loc, TranslationUnitDecl);
    list_cut_before(&new->groups, groups, groups);
    return new;
}
