#include "cranelift-c.h"

#include "driver.h"
#include "mir.h"

#include "align.h"
#include "ilog2.h"
#include "minmax.h"

#include <assert.h>
#include <string.h>

struct ptr_entry {
    const void *key;
    uintptr_t value;
    struct rb_node node;
};

static int ptr_entry_cmp(const void *key, const struct rb_node *node)
{
    uintptr_t a = (uintptr_t)key;
    uintptr_t b = (uintptr_t)rb_entry(node, struct ptr_entry, node)->key;
    return a - b;
}

static bool ptr_entry_less(struct rb_node *node, const struct rb_node *parent)
{
    auto entry = rb_entry(node, struct ptr_entry, node);
    return ptr_entry_cmp(entry->key, parent) < 0;
}

static bool ptr_entry_lookup(struct rb_root *entries, const void *key, uintptr_t *value)
{
    struct rb_node *node = rb_find(key, entries, ptr_entry_cmp);
    if (!node)
        return false;

    auto entry = rb_entry(node, struct ptr_entry, node);
    *value = entry->value;
    return true;
}

static uintptr_t ptr_entry_get(struct rb_root *entries, const void *key)
{
    struct rb_node *node = rb_find(key, entries, ptr_entry_cmp);
    return rb_entry(node, struct ptr_entry, node)->value;
}

static void ptr_entry_put(struct arena *arena, struct rb_root *entries, const void *key, uintptr_t value)
{
    struct ptr_entry *new = arena_bump(arena, sizeof *new);
    new->key = key;
    new->value = value;
    rb_add(&new->node, entries, ptr_entry_less);
}

struct CLModule {
    struct arena arena;
    struct report *report;

    struct rb_root globals;
    struct rb_root functions;

    struct MirModule *mir_module;
    struct CraneliftModule *module;

    bool has_acos;
    bool has_acosf;
    bool has_acosl;
    bool has_asin;
    bool has_asinf;
    bool has_asinl;
    bool has_atan;
    bool has_atan2;
    bool has_atan2f;
    bool has_atan2l;
    bool has_atanf;
    bool has_atanl;
    bool has_cos;
    bool has_cosf;
    bool has_cosh;
    bool has_coshf;
    bool has_coshl;
    bool has_cosl;
    bool has_sin;
    bool has_sinf;
    bool has_sincos;
    bool has_sincosf;
    bool has_sincosl;
    bool has_sincospi;
    bool has_sincospif;
    bool has_sincospil;
    bool has_sinh;
    bool has_sinhf;
    bool has_sinhl;
    bool has_sinl;
    bool has_tan;
    bool has_tanf;
    bool has_tanh;
    bool has_tanhf;
    bool has_tanhl;
    bool has_tanl;

    CraneliftFunction acos;
    CraneliftFunction acosf;
    CraneliftFunction acosl;
    CraneliftFunction asin;
    CraneliftFunction asinf;
    CraneliftFunction asinl;
    CraneliftFunction atan;
    CraneliftFunction atan2;
    CraneliftFunction atan2f;
    CraneliftFunction atan2l;
    CraneliftFunction atanf;
    CraneliftFunction atanl;
    CraneliftFunction cos;
    CraneliftFunction cosf;
    CraneliftFunction cosh;
    CraneliftFunction coshf;
    CraneliftFunction coshl;
    CraneliftFunction cosl;
    CraneliftFunction sin;
    CraneliftFunction sinf;
    CraneliftFunction sincos;
    CraneliftFunction sincosf;
    CraneliftFunction sincosl;
    CraneliftFunction sincospi;
    CraneliftFunction sincospif;
    CraneliftFunction sincospil;
    CraneliftFunction sinh;
    CraneliftFunction sinhf;
    CraneliftFunction sinhl;
    CraneliftFunction sinl;
    CraneliftFunction tan;
    CraneliftFunction tanf;
    CraneliftFunction tanh;
    CraneliftFunction tanhf;
    CraneliftFunction tanhl;
    CraneliftFunction tanl;
};

static void cl_type(struct CLModule *ctx, struct list_head *types, struct MirType *type);

static void cl_const(struct CLModule *ctx, struct CraneliftData *data, size_t offset, struct MirValue *value);

static inline CraneliftOptLevel cl_opt_level(enum opt_level level)
{
    switch (level) {
    case OPT_LEVEL_O0:
        return CRANELIFT_OPT_NONE;
    case OPT_LEVEL_OS:
        return CRANELIFT_OPT_SPEED_AND_SIZE;
    case OPT_LEVEL_O1:
    case OPT_LEVEL_O2:
    case OPT_LEVEL_O3:
    case OPT_LEVEL_O4:
        return CRANELIFT_OPT_SPEED;
    default:
        unreachable();
    }
}

static void cl_module_init(struct CLModule *ctx, struct MirModule *mir_module, struct driver *driver)
{
    ctx->has_acos = false;
    ctx->has_acosf = false;
    ctx->has_acosl = false;
    ctx->has_asin = false;
    ctx->has_asinf = false;
    ctx->has_asinl = false;
    ctx->has_atan = false;
    ctx->has_atan2 = false;
    ctx->has_atan2f = false;
    ctx->has_atan2l = false;
    ctx->has_atanf = false;
    ctx->has_atanl = false;
    ctx->has_cos = false;
    ctx->has_cosf = false;
    ctx->has_cosh = false;
    ctx->has_coshf = false;
    ctx->has_coshl = false;
    ctx->has_cosl = false;
    ctx->has_sin = false;
    ctx->has_sinf = false;
    ctx->has_sincos = false;
    ctx->has_sincosf = false;
    ctx->has_sincosl = false;
    ctx->has_sincospi = false;
    ctx->has_sincospif = false;
    ctx->has_sincospil = false;
    ctx->has_sinh = false;
    ctx->has_sinhf = false;
    ctx->has_sinhl = false;
    ctx->has_sinl = false;
    ctx->has_tan = false;
    ctx->has_tanf = false;
    ctx->has_tanh = false;
    ctx->has_tanhf = false;
    ctx->has_tanhl = false;
    ctx->has_tanl = false;

    ctx->globals = RB_ROOT;
    ctx->functions = RB_ROOT;

    arena_init(&ctx->arena);
    ctx->report = &driver->report;
    ctx->mir_module = mir_module;

#ifndef NDEBUG
    constexpr bool verify = true;
#else
    constexpr bool verify = false;
#endif

    struct target *target = ctx->mir_module->target;
    ctx->module = cranelift_module_create(target->triple, cl_opt_level(driver->level), verify);
}

static void cl_module_dispose(struct CLModule *ctx)
{
    arena_dispose(&ctx->arena);
    cranelift_dispose(ctx->module);
}

struct CLBuilder {
    struct arena arena;
    struct rb_root blocks;
    struct rb_root values;

    struct CLModule *module;
    struct MirBuilder mir_builder;
    struct MirFunction *function;

    CraneliftContext context;
    struct CraneliftBuilder *builder;
};

static void cl_block_params(struct CLBuilder *fn, struct MirBlock *block);

static CraneliftBlock cl_block(struct CLBuilder *fn, struct MirBlock *block);

static struct CraneliftSignature *function_signature_create(struct CLModule *ctx, struct MirSignature *signature);

static void cl_builder_init(struct CLBuilder *ctx, struct CLModule *module, struct MirFunction *function)
{
    ctx->blocks = RB_ROOT;
    ctx->values = RB_ROOT;
    arena_init(&ctx->arena);

    ctx->module = module;
    ctx->function = function;
    mir_builder_init(&ctx->mir_builder, module->mir_module, function);

    struct CraneliftSignature *sig = function_signature_create(module, function->signature);
    ctx->context = cranelift_context_create(module->module, &sig, function->name);
    ctx->builder = cranelift_builder_create(module->module, ctx->context);
}

static void cl_builder_append(struct CLBuilder *fn, struct MirBlock *block)
{
    mir_builder_switch(&fn->mir_builder, block);
    cranelift_switch_to_block(fn->builder, cl_block(fn, block));
    cl_block_params(fn, block);
}

static void cl_builder_dispose(struct CLBuilder *ctx)
{
    CraneliftFunction function = ptr_entry_get(&ctx->module->functions, ctx->function);
    arena_dispose(&ctx->arena);
    mir_builder_dispose(&ctx->mir_builder);
    cranelift_finalize(ctx->builder, ctx->module->module);
    cranelift_define_function(ctx->module->module, function, ctx->context);
}

struct CLType {
    size_t offset;
    CraneliftType type;
    struct list_head node;
};

static inline bool mir_type_is_pointer(struct MirType *type)
{
    return type->kind == MIR_TYPE_PTR;
}

static inline bool mir_type_is_float(struct MirType *type)
{
    return type->kind == MIR_TYPE_F16 || type->kind == MIR_TYPE_F32 || type->kind == MIR_TYPE_F64 ||
           type->kind == MIR_TYPE_F80 || type->kind == MIR_TYPE_F128;
}

static inline bool mir_type_is_integer(struct MirType *type)
{
    return type->kind == MIR_TYPE_INTEGER;
}

static inline bool mir_type_is_aggregate(struct MirType *type)
{
    return type->kind == MIR_TYPE_ARRAY || type->kind == MIR_TYPE_STRUCT;
}

static CraneliftType cl_vector_type(struct MirVectorType *type)
{
    switch (type->elem->kind) {
    case MIR_TYPE_INTEGER: {
        auto derived = container_of(type->elem, struct MirIntegerType, type);

        switch (derived->bits) {
        case 1:
        case 8:
            switch (type->num_elems) {
            case 2:
                return CRANELIFT_TYPE_I8X2;
            case 4:
                return CRANELIFT_TYPE_I8X4;
            case 8:
                return CRANELIFT_TYPE_I8X8;
            case 16:
                return CRANELIFT_TYPE_I8X16;
            case 32:
                return CRANELIFT_TYPE_I8X32;
            case 64:
                return CRANELIFT_TYPE_I8X64;
            default:
                unreachable();
            }

        case 16:
            switch (type->num_elems) {
            case 2:
                return CRANELIFT_TYPE_I16X2;
            case 4:
                return CRANELIFT_TYPE_I16X4;
            case 8:
                return CRANELIFT_TYPE_I16X8;
            case 16:
                return CRANELIFT_TYPE_I16X16;
            case 32:
                return CRANELIFT_TYPE_I16X32;
            default:
                unreachable();
            }

        case 32:
            switch (type->num_elems) {
            case 2:
                return CRANELIFT_TYPE_I32X2;
            case 4:
                return CRANELIFT_TYPE_I32X4;
            case 8:
                return CRANELIFT_TYPE_I32X8;
            case 16:
                return CRANELIFT_TYPE_I32X16;
            default:
                unreachable();
            }

        case 64:
            switch (type->num_elems) {
            case 2:
                return CRANELIFT_TYPE_I64X2;
            case 4:
                return CRANELIFT_TYPE_I64X4;
            case 8:
                return CRANELIFT_TYPE_I64X8;
            default:
                unreachable();
            }

        case 128:
            switch (type->num_elems) {
            case 2:
                return CRANELIFT_TYPE_I128X2;
            case 4:
                return CRANELIFT_TYPE_I128X4;
            default:
                unreachable();
            }

        default:
            unreachable();
        }
    }

    case MIR_TYPE_F32:
        switch (type->num_elems) {
        case 2:
            return CRANELIFT_TYPE_F32X2;
        case 4:
            return CRANELIFT_TYPE_F32X4;
        case 8:
            return CRANELIFT_TYPE_F32X8;
        case 16:
            return CRANELIFT_TYPE_F32X16;
        default:
            unreachable();
        }

    case MIR_TYPE_F64:
        switch (type->num_elems) {
        case 2:
            return CRANELIFT_TYPE_F64X2;
        case 4:
            return CRANELIFT_TYPE_F64X4;
        case 8:
            return CRANELIFT_TYPE_F64X8;
        default:
            unreachable();
        }

    case MIR_TYPE_F128:
        switch (type->num_elems) {
        case 2:
            return CRANELIFT_TYPE_F128X2;
        case 4:
            return CRANELIFT_TYPE_F128X4;
        default:
            unreachable();
        }

    default:
        unreachable();
    }
}

static CraneliftType cl_builtin_type(struct CLModule *ctx, struct MirType *type)
{
    switch (type->kind) {
    case MIR_TYPE_F16:
        report_fatal_error(ctx->report, "cranelift backend does not support '_Float16'");

    case MIR_TYPE_INTEGER: {
        auto derived = container_of(type, struct MirIntegerType, type);
        if (derived->bits <= 8)
            return CRANELIFT_TYPE_I8;

        if (derived->bits <= 16)
            return CRANELIFT_TYPE_I16;

        if (derived->bits <= 32)
            return CRANELIFT_TYPE_I32;

        if (derived->bits <= 64)
            return CRANELIFT_TYPE_I64;

        if (derived->bits <= 128)
            return CRANELIFT_TYPE_I128;

        unreachable();
    }

    case MIR_TYPE_PTR:
        return CRANELIFT_TYPE_I64;

    case MIR_TYPE_VECTOR: {
        auto derived = container_of(type, struct MirVectorType, type);
        return cl_vector_type(derived);
    }

    case MIR_TYPE_F32:
        return CRANELIFT_TYPE_F32;

    case MIR_TYPE_F64:
    case MIR_TYPE_F80:
        return CRANELIFT_TYPE_F64;

    case MIR_TYPE_F128:
        report_fatal_error(ctx->report, "cranelift backend does not support '__float128'");

    default:
        unreachable();
    }
}

static CraneliftFunction cl_declare_math_unary(struct CLModule *ctx, bool *has_function, CraneliftFunction *function,
                                               const char *name, CraneliftType type)
{
    if (*has_function)
        return *function;

    struct CraneliftSignature *signature = cranelift_signature_create(ctx->module);
    cranelift_signature_add_param(signature, type, CRANELIFT_ARGUMENT_EXTENSION_NONE);
    cranelift_signature_add_return(signature, type, CRANELIFT_ARGUMENT_EXTENSION_NONE);

    *function = cranelift_declare_function(ctx->module, signature, name, CRANELIFT_LINKAGE_IMPORT, true);
    *has_function = true;

    return *function;
}

static CraneliftFunction cl_declare_math_binary(struct CLModule *ctx, bool *has_function, CraneliftFunction *function,
                                                const char *name, CraneliftType type)
{
    if (*has_function)
        return *function;

    struct CraneliftSignature *signature = cranelift_signature_create(ctx->module);
    cranelift_signature_add_param(signature, type, CRANELIFT_ARGUMENT_EXTENSION_NONE);
    cranelift_signature_add_param(signature, type, CRANELIFT_ARGUMENT_EXTENSION_NONE);
    cranelift_signature_add_return(signature, type, CRANELIFT_ARGUMENT_EXTENSION_NONE);

    *function = cranelift_declare_function(ctx->module, signature, name, CRANELIFT_LINKAGE_IMPORT, true);
    *has_function = true;

    return *function;
}

static CraneliftFunction cl_declare_math_sincos(struct CLModule *ctx, bool *has_function, CraneliftFunction *function,
                                                const char *name, CraneliftType type)
{
    if (*has_function)
        return *function;

    struct CraneliftSignature *signature = cranelift_signature_create(ctx->module);
    cranelift_signature_add_param(signature, type, CRANELIFT_ARGUMENT_EXTENSION_NONE);
    cranelift_signature_add_param(signature, CRANELIFT_TYPE_I64, CRANELIFT_ARGUMENT_EXTENSION_NONE);
    cranelift_signature_add_param(signature, CRANELIFT_TYPE_I64, CRANELIFT_ARGUMENT_EXTENSION_NONE);

    *function = cranelift_declare_function(ctx->module, signature, name, CRANELIFT_LINKAGE_IMPORT, true);
    *has_function = true;

    return *function;
}

static CraneliftFunction cl_acos_function(struct CLModule *ctx, struct MirType *type)
{
    switch (type->kind) {
    case MIR_TYPE_F32:
        return cl_declare_math_unary(ctx, &ctx->has_acosf, &ctx->acosf, "acosf", CRANELIFT_TYPE_F32);
    case MIR_TYPE_F64:
        return cl_declare_math_unary(ctx, &ctx->has_acos, &ctx->acos, "acos", CRANELIFT_TYPE_F64);
    case MIR_TYPE_F80:
        return cl_declare_math_unary(ctx, &ctx->has_acosl, &ctx->acosl, "acosl", CRANELIFT_TYPE_F64);
    default:
        unreachable();
    }
}

static CraneliftFunction cl_asin_function(struct CLModule *ctx, struct MirType *type)
{
    switch (type->kind) {
    case MIR_TYPE_F32:
        return cl_declare_math_unary(ctx, &ctx->has_asinf, &ctx->asinf, "asinf", CRANELIFT_TYPE_F32);
    case MIR_TYPE_F64:
        return cl_declare_math_unary(ctx, &ctx->has_asin, &ctx->asin, "asin", CRANELIFT_TYPE_F64);
    case MIR_TYPE_F80:
        return cl_declare_math_unary(ctx, &ctx->has_asinl, &ctx->asinl, "asinl", CRANELIFT_TYPE_F64);
    default:
        unreachable();
    }
}

static CraneliftFunction cl_atan_function(struct CLModule *ctx, struct MirType *type)
{
    switch (type->kind) {
    case MIR_TYPE_F32:
        return cl_declare_math_unary(ctx, &ctx->has_atanf, &ctx->atanf, "atanf", CRANELIFT_TYPE_F32);
    case MIR_TYPE_F64:
        return cl_declare_math_unary(ctx, &ctx->has_atan, &ctx->atan, "atan", CRANELIFT_TYPE_F64);
    case MIR_TYPE_F80:
        return cl_declare_math_unary(ctx, &ctx->has_atanl, &ctx->atanl, "atanl", CRANELIFT_TYPE_F64);
    default:
        unreachable();
    }
}

static CraneliftFunction cl_atan2_function(struct CLModule *ctx, struct MirType *type)
{
    switch (type->kind) {
    case MIR_TYPE_F32:
        return cl_declare_math_binary(ctx, &ctx->has_atan2f, &ctx->atan2f, "atan2f", CRANELIFT_TYPE_F32);
    case MIR_TYPE_F64:
        return cl_declare_math_binary(ctx, &ctx->has_atan2, &ctx->atan2, "atan2", CRANELIFT_TYPE_F64);
    case MIR_TYPE_F80:
        return cl_declare_math_binary(ctx, &ctx->has_atan2l, &ctx->atan2l, "atan2l", CRANELIFT_TYPE_F64);
    default:
        unreachable();
    }
}

static CraneliftFunction cl_cos_function(struct CLModule *ctx, struct MirType *type)
{
    switch (type->kind) {
    case MIR_TYPE_F32:
        return cl_declare_math_unary(ctx, &ctx->has_cosf, &ctx->cosf, "cosf", CRANELIFT_TYPE_F32);
    case MIR_TYPE_F64:
        return cl_declare_math_unary(ctx, &ctx->has_cos, &ctx->cos, "cos", CRANELIFT_TYPE_F64);
    case MIR_TYPE_F80:
        return cl_declare_math_unary(ctx, &ctx->has_cosl, &ctx->cosl, "cosl", CRANELIFT_TYPE_F64);
    default:
        unreachable();
    }
}

static CraneliftFunction cl_cosh_function(struct CLModule *ctx, struct MirType *type)
{
    switch (type->kind) {
    case MIR_TYPE_F32:
        return cl_declare_math_unary(ctx, &ctx->has_coshf, &ctx->coshf, "coshf", CRANELIFT_TYPE_F32);
    case MIR_TYPE_F64:
        return cl_declare_math_unary(ctx, &ctx->has_cosh, &ctx->cosh, "cosh", CRANELIFT_TYPE_F64);
    case MIR_TYPE_F80:
        return cl_declare_math_unary(ctx, &ctx->has_coshl, &ctx->coshl, "coshl", CRANELIFT_TYPE_F64);
    default:
        unreachable();
    }
}

static CraneliftFunction cl_sin_function(struct CLModule *ctx, struct MirType *type)
{
    switch (type->kind) {
    case MIR_TYPE_F32:
        return cl_declare_math_unary(ctx, &ctx->has_sinf, &ctx->sinf, "sinf", CRANELIFT_TYPE_F32);
    case MIR_TYPE_F64:
        return cl_declare_math_unary(ctx, &ctx->has_sin, &ctx->sin, "sin", CRANELIFT_TYPE_F64);
    case MIR_TYPE_F80:
        return cl_declare_math_unary(ctx, &ctx->has_sinl, &ctx->sinl, "sinl", CRANELIFT_TYPE_F64);
    default:
        unreachable();
    }
}

static CraneliftFunction cl_sincos_function(struct CLModule *ctx, struct MirType *type)
{
    switch (type->kind) {
    case MIR_TYPE_F32:
        return cl_declare_math_sincos(ctx, &ctx->has_sincosf, &ctx->sincosf, "sincosf", CRANELIFT_TYPE_F32);
    case MIR_TYPE_F64:
        return cl_declare_math_sincos(ctx, &ctx->has_sincos, &ctx->sincos, "sincos", CRANELIFT_TYPE_F64);
    case MIR_TYPE_F80:
        return cl_declare_math_sincos(ctx, &ctx->has_sincosl, &ctx->sincosl, "sincosl", CRANELIFT_TYPE_F64);
    default:
        unreachable();
    }
}

static CraneliftFunction cl_sincospi_function(struct CLModule *ctx, struct MirType *type)
{
    switch (type->kind) {
    case MIR_TYPE_F32:
        return cl_declare_math_sincos(ctx, &ctx->has_sincospif, &ctx->sincospif, "sincospif", CRANELIFT_TYPE_F32);
    case MIR_TYPE_F64:
        return cl_declare_math_sincos(ctx, &ctx->has_sincospi, &ctx->sincospi, "sincospi", CRANELIFT_TYPE_F64);
    case MIR_TYPE_F80:
        return cl_declare_math_sincos(ctx, &ctx->has_sincospil, &ctx->sincospil, "sincospil", CRANELIFT_TYPE_F64);
    default:
        unreachable();
    }
}

static CraneliftFunction cl_sinh_function(struct CLModule *ctx, struct MirType *type)
{
    switch (type->kind) {
    case MIR_TYPE_F32:
        return cl_declare_math_unary(ctx, &ctx->has_sinhf, &ctx->sinhf, "sinhf", CRANELIFT_TYPE_F32);
    case MIR_TYPE_F64:
        return cl_declare_math_unary(ctx, &ctx->has_sinh, &ctx->sinh, "sinh", CRANELIFT_TYPE_F64);
    case MIR_TYPE_F80:
        return cl_declare_math_unary(ctx, &ctx->has_sinhl, &ctx->sinhl, "sinhl", CRANELIFT_TYPE_F64);
    default:
        unreachable();
    }
}

static CraneliftFunction cl_tan_function(struct CLModule *ctx, struct MirType *type)
{
    switch (type->kind) {
    case MIR_TYPE_F32:
        return cl_declare_math_unary(ctx, &ctx->has_tanf, &ctx->tanf, "tanf", CRANELIFT_TYPE_F32);
    case MIR_TYPE_F64:
        return cl_declare_math_unary(ctx, &ctx->has_tan, &ctx->tan, "tan", CRANELIFT_TYPE_F64);
    case MIR_TYPE_F80:
        return cl_declare_math_unary(ctx, &ctx->has_tanl, &ctx->tanl, "tanl", CRANELIFT_TYPE_F64);
    default:
        unreachable();
    }
}

static CraneliftFunction cl_tanh_function(struct CLModule *ctx, struct MirType *type)
{
    switch (type->kind) {
    case MIR_TYPE_F32:
        return cl_declare_math_unary(ctx, &ctx->has_tanhf, &ctx->tanhf, "tanhf", CRANELIFT_TYPE_F32);
    case MIR_TYPE_F64:
        return cl_declare_math_unary(ctx, &ctx->has_tanh, &ctx->tanh, "tanh", CRANELIFT_TYPE_F64);
    case MIR_TYPE_F80:
        return cl_declare_math_unary(ctx, &ctx->has_tanhl, &ctx->tanhl, "tanhl", CRANELIFT_TYPE_F64);
    default:
        unreachable();
    }
}

static struct CLType *cl_type_new(struct CLModule *ctx, CraneliftType type, size_t offset)
{
    struct CLType *new = arena_bump(&ctx->arena, sizeof *new);
    new->type = type;
    new->offset = offset;
    INIT_LIST_HEAD(&new->node);
    return new;
}

static void cl_type_add(struct CLModule *ctx, struct list_head *list, CraneliftType type, size_t offset)
{
    struct CLType *new = cl_type_new(ctx, type, offset);
    list_add_tail(&new->node, list);
}

static void cl_type(struct CLModule *ctx, struct list_head *types, struct MirType *type)
{
    if (!type)
        return;

    switch (type->kind) {
    case MIR_TYPE_F16:
    case MIR_TYPE_F32:
    case MIR_TYPE_F64:
    case MIR_TYPE_F80:
    case MIR_TYPE_F128:
    case MIR_TYPE_INTEGER:
    case MIR_TYPE_PTR:
    case MIR_TYPE_VECTOR:
        cl_type_add(ctx, types, cl_builtin_type(ctx, type), 0);
        return;

    case MIR_TYPE_ARRAY: {
        auto derived = container_of(type, struct MirArrayType, type);
        size_t elem_size = mir_type_sizeof(derived->elem);

        LIST_HEAD(elem);
        cl_type(ctx, &elem, derived->elem);

        for (size_t i = 0; i < derived->num_elems; i++) {
            struct CLType *it;
            list_for_each_entry (it, &elem, node) {
                cl_type_add(ctx, types, it->type, i * elem_size + it->offset);
            }
        }

        return;
    }

    case MIR_TYPE_STRUCT: {
        auto derived = container_of(type, struct MirStructType, type);

        size_t offset = 0;
        for (size_t i = 0; i < derived->num_fields; i++) {
            struct MirType *field = derived->fields[i];
            if (!derived->packed) {
                size_t alignment = mir_type_alignof(field);
                offset = ALIGN(offset, alignment);
            }

            LIST_HEAD(field_types);
            cl_type(ctx, &field_types, field);

            struct CLType *it;
            list_for_each_entry (it, &field_types, node) {
                cl_type_add(ctx, types, it->type, offset + it->offset);
            }

            offset += mir_type_sizeof(field);
        }

        return;
    }
    }
}

struct VariadicUsage {
    size_t gp_used;
    size_t fp_used;
    size_t stack_bytes;
};

static inline bool cranelift_type_is_float(CraneliftType type)
{
    switch (type) {
    case CRANELIFT_TYPE_F32:
    case CRANELIFT_TYPE_F64:
    case CRANELIFT_TYPE_F16X2:
    case CRANELIFT_TYPE_F16X4:
    case CRANELIFT_TYPE_F32X2:
    case CRANELIFT_TYPE_F16X8:
    case CRANELIFT_TYPE_F32X4:
    case CRANELIFT_TYPE_F64X2:
    case CRANELIFT_TYPE_F16X16:
    case CRANELIFT_TYPE_F32X8:
    case CRANELIFT_TYPE_F64X4:
    case CRANELIFT_TYPE_F128X2:
    case CRANELIFT_TYPE_F16X32:
    case CRANELIFT_TYPE_F32X16:
    case CRANELIFT_TYPE_F64X8:
    case CRANELIFT_TYPE_F128X4:
        return true;
    default:
        return false;
    }
}

static inline void variadic_usage_add_stack(struct VariadicUsage *usage, size_t size)
{
    usage->stack_bytes = ALIGN(usage->stack_bytes, 8);
    usage->stack_bytes += ALIGN(size, 8);
}

static void variadic_usage_add(struct CLModule *ctx, struct VariadicUsage *usage, CraneliftType type)
{
    struct target *target = ctx->mir_module->target;
    if (cranelift_type_is_float(type)) {
        if (usage->fp_used < target->num_fpregs) {
            usage->fp_used++;
            return;
        }
    } else if (usage->gp_used < target->num_gpregs) {
        usage->gp_used++;
        return;
    }

    variadic_usage_add_stack(usage, 8);
}

static void variadic_usage_add_param(struct CLModule *ctx, struct VariadicUsage *usage, struct MirSignatureParam *param)
{
    switch (param->param) {
    case MIR_PARAM_SRET:
        variadic_usage_add(ctx, usage, CRANELIFT_TYPE_I64);
        break;

    case MIR_PARAM_BYVAL:
        size_t size = mir_type_sizeof(param->type);
        variadic_usage_add_stack(usage, size);
        break;

    default:
        LIST_HEAD(types);
        cl_type(ctx, &types, param->type);

        struct CLType *it;
        list_for_each_entry (it, &types, node) {
            variadic_usage_add(ctx, usage, it->type);
        }
        break;
    }
}

static struct VariadicUsage variadic_usage(struct CLModule *ctx, struct MirSignature *signature)
{
    struct VariadicUsage usage = {0};

    struct MirSignatureParam *it;
    list_for_each_entry (it, &signature->params, node) {
        variadic_usage_add_param(ctx, &usage, it);
    }

    return usage;
}

static struct VariadicUsage call_variadic_usage(struct CLModule *ctx, struct MirSignature *signature)
{
    struct VariadicUsage usage = {0};

    struct MirSignatureParam *it;
    list_for_each_entry (it, &signature->params, node) {
        if (it->variadic)
            break;

        variadic_usage_add_param(ctx, &usage, it);
    }

    return usage;
}

static inline CraneliftArgumentExtension cl_argument_extension(enum MirExtendKind extend)
{
    switch (extend) {
    case MIR_EXTEND_NONE:
        return CRANELIFT_ARGUMENT_EXTENSION_NONE;
    case MIR_EXTEND_SIGN:
        return CRANELIFT_ARGUMENT_EXTENSION_SEXT;
    case MIR_EXTEND_ZERO:
        return CRANELIFT_ARGUMENT_EXTENSION_UEXT;
    default:
        unreachable();
    }
}

static inline void cl_signature_add_param(struct CLModule *ctx, struct CraneliftSignature *new,
                                          struct MirSignatureParam *param)
{
    switch (param->param) {
    case MIR_PARAM_BYVAL:
        size_t size = mir_type_sizeof(param->type);
        cranelift_signature_add_param_by_val(new, CRANELIFT_TYPE_I64, size);
        break;

    case MIR_PARAM_SRET:
        cranelift_signature_add_param_struct_return(new, CRANELIFT_TYPE_I64);
        break;

    default:
        LIST_HEAD(types);
        cl_type(ctx, &types, param->type);

        struct CLType *it;
        list_for_each_entry (it, &types, node) {
            cranelift_signature_add_param(new, it->type, cl_argument_extension(param->extend));
        }
        break;
    }
}

static struct CraneliftSignature *signature_create(struct CLModule *ctx, struct MirSignature *signature)
{
    struct CraneliftSignature *new = cranelift_signature_create(ctx->module);

    struct MirSignatureParam *it;
    list_for_each_entry (it, &signature->params, node) {
        if (it->variadic)
            break;

        cl_signature_add_param(ctx, new, it);
    }

    LIST_HEAD(return_tys);
    cl_type(ctx, &return_tys, signature->return_ty);

    struct CLType *return_ty;
    list_for_each_entry (return_ty, &return_tys, node) {
        cranelift_signature_add_return(new, return_ty->type, cl_argument_extension(signature->return_ext));
    }

    return new;
}

static void signature_add_variadic_padding(struct CLModule *ctx, struct CraneliftSignature *new,
                                           struct MirSignature *signature)
{
    struct target *target = ctx->mir_module->target;
    struct VariadicUsage usage = call_variadic_usage(ctx, signature);

    for (size_t i = usage.gp_used; i < target->num_gpregs; i++)
        cranelift_signature_add_param(new, CRANELIFT_TYPE_I64, CRANELIFT_ARGUMENT_EXTENSION_NONE);

    for (size_t i = usage.fp_used; i < target->num_fpregs; i++)
        cranelift_signature_add_param(new, CRANELIFT_TYPE_F64, CRANELIFT_ARGUMENT_EXTENSION_NONE);
}

static void signature_add_variadic_params_system_v(struct CLModule *ctx, struct CraneliftSignature *new,
                                                   struct MirSignature *signature)
{
    struct MirSignatureParam *it;
    list_for_each_entry (it, &signature->params, node) {
        if (it->variadic)
            cl_signature_add_param(ctx, new, it);
    }
}

static void signature_add_variadic_params_apple_aarch64(struct CLModule *ctx, struct CraneliftSignature *new,
                                                        struct MirSignature *signature)
{
    struct MirSignatureParam *param;
    list_for_each_entry (param, &signature->params, node) {
        if (!param->variadic)
            continue;

        if (param->param == MIR_PARAM_BYVAL) {
            cl_signature_add_param(ctx, new, param);
            continue;
        }

        LIST_HEAD(types);
        cl_type(ctx, &types, param->type);

        struct CLType *it;
        list_for_each_entry (it, &types, node) {
            CraneliftType type = it->type;
            if (type == CRANELIFT_TYPE_I32)
                type = CRANELIFT_TYPE_I64;

            cranelift_signature_add_param(new, type, CRANELIFT_ARGUMENT_EXTENSION_NONE);
        }
    }
}

static struct CraneliftSignature *call_signature_create(struct CLModule *ctx, struct MirSignature *signature)
{
    struct CraneliftSignature *new = signature_create(ctx, signature);
    if (!signature->variadic)
        return new;

    if (target_apple_aarch64(ctx->mir_module->target)) {
        signature_add_variadic_padding(ctx, new, signature);
        signature_add_variadic_params_apple_aarch64(ctx, new, signature);
    } else {
        signature_add_variadic_params_system_v(ctx, new, signature);
    }

    return new;
}

static struct CraneliftSignature *function_signature_create(struct CLModule *ctx, struct MirSignature *signature)
{
    struct CraneliftSignature *new = signature_create(ctx, signature);
    if (!signature->variadic)
        return new;

    if (!target_apple_aarch64(ctx->mir_module->target)) {
        signature_add_variadic_padding(ctx, new, signature);
    }

    return new;
}

static void cl_array_const(struct CLModule *ctx, struct CraneliftData *data, size_t offset, struct MirArrayValue *value)
{
    auto type = container_of(value->type, struct MirArrayType, type);
    size_t elem = mir_type_sizeof(type->elem);
    for (size_t i = 0; i < type->num_elems; i++) {
        cl_const(ctx, data, offset + i * elem, value->elems[i]);
    }
}

static void cl_struct_const(struct CLModule *ctx, struct CraneliftData *data, size_t offset,
                            struct MirStructValue *value)
{
    auto type = container_of(value->type, struct MirStructType, type);
    for (size_t i = 0; i < type->num_fields; i++) {
        struct MirType *field = type->fields[i];
        if (!type->packed) {
            size_t align = mir_type_alignof(field);
            offset = ALIGN(offset, align);
        }

        cl_const(ctx, data, offset, value->fields[i]);
        offset += mir_type_sizeof(field);
    }
}

static void cl_const(struct CLModule *ctx, struct CraneliftData *data, size_t offset, struct MirValue *value)
{
    switch (value->kind) {
    case MIR_VALUE_ZERO:
    case MIR_VALUE_POISON:
        break;

    case MIR_VALUE_ICONST: {
        auto derived = container_of(value, struct MirIntegerValue, value);

        u8 bytes[16];
        mpi_memcpy(bytes, derived->number);

        size_t size = mir_type_sizeof(derived->type);
        cranelift_data_write(data, offset, bytes, size);
        break;
    }

    case MIR_VALUE_FCONST: {
        auto derived = container_of(value, struct MirFloatValue, value);

        u8 bytes[16];
        mpf_memcpy(bytes, derived->number);

        size_t size = mir_type_sizeof(derived->type);
        cranelift_data_write(data, offset, bytes, size);
        break;
    }

    case MIR_VALUE_STRING: {
        auto derived = container_of(value, struct MirStringValue, value);
        struct sv string = derived->string;
        cranelift_data_write(data, offset, (const u8 *)string.data, string.size);
        break;
    }

    case MIR_VALUE_ARRAY: {
        auto derived = container_of(value, struct MirArrayValue, value);
        cl_array_const(ctx, data, offset, derived);
        break;
    }

    case MIR_VALUE_STRUCT: {
        auto derived = container_of(value, struct MirStructValue, value);
        cl_struct_const(ctx, data, offset, derived);
        break;
    }

    case MIR_VALUE_GLOBAL: {
        auto derived = container_of(value, struct MirGlobalValue, value);
        CraneliftGlobal global = ptr_entry_get(&ctx->globals, derived->global);
        cranelift_data_write_global_addr(ctx->module, data, offset, global, derived->offset);
        break;
    }

    case MIR_VALUE_FUNCTION: {
        auto derived = container_of(value, struct MirFunctionValue, value);
        CraneliftFunction function = ptr_entry_get(&ctx->functions, derived->function);
        cranelift_data_write_function_addr(ctx->module, data, offset, function);
        break;
    }

    default:
        unreachable();
    }
}

static CraneliftValue cl_emit_iconst(struct CLBuilder *fn, struct MirType *type, struct mpi value)
{
    CraneliftType cranelift_type = cl_builtin_type(fn->module, type);
    if (cranelift_type == CRANELIFT_TYPE_I128) {
        CraneliftValue lo = cranelift_iconst(fn->builder, CRANELIFT_TYPE_I64, value.lo);
        CraneliftValue hi = cranelift_iconst(fn->builder, CRANELIFT_TYPE_I64, value.hi);
        return cranelift_iconcat(fn->builder, lo, hi);
    }

    return cranelift_iconst(fn->builder, cranelift_type, value.lo);
}

static CraneliftValue cl_emit_fconst(struct CLBuilder *fn, struct MirType *type, struct mpf value)
{
    CraneliftType cranelift_type = cl_builtin_type(fn->module, type);
    return cranelift_fconst(fn->builder, cranelift_type, mpf_to_f64(value));
}

static CraneliftValue cl_value(struct CLBuilder *fn, struct MirValue *value)
{
    switch (value->kind) {
    case MIR_VALUE_ZERO: {
        if (mir_type_is_float(value->type))
            return cl_emit_fconst(fn, value->type, f64_to_mpf(0.0, mpf_f64));

        if (mir_type_is_integer(value->type) || mir_type_is_pointer(value->type))
            return cl_emit_iconst(fn, value->type, u64_to_mpi(0));

        unreachable();
    }

    case MIR_VALUE_POISON: {
        if (mir_type_is_float(value->type))
            return cl_emit_fconst(fn, value->type, f64_to_mpf(0.0, mpf_f64));

        if (mir_type_is_integer(value->type))
            return cl_emit_iconst(fn, value->type, u64_to_mpi(0));

        if (mir_type_is_pointer(value->type))
            return cl_emit_iconst(fn, value->type, u64_to_mpi(0));

        unreachable();
    }

    case MIR_VALUE_ICONST: {
        auto derived = container_of(value, struct MirIntegerValue, value);
        return cl_emit_iconst(fn, derived->type, derived->number);
    }

    case MIR_VALUE_FCONST: {
        auto derived = container_of(value, struct MirFloatValue, value);
        return cl_emit_fconst(fn, derived->type, derived->number);
    }

    case MIR_VALUE_GLOBAL: {
        auto derived = container_of(value, struct MirGlobalValue, value);
        CraneliftGlobal global = ptr_entry_get(&fn->module->globals, derived->global);
        CraneliftValue addr = cranelift_global_addr(fn->builder, fn->module->module, global);
        return derived->offset != 0 ? cranelift_iadd_imm(fn->builder, addr, derived->offset) : addr;
    }

    case MIR_VALUE_FUNCTION: {
        auto derived = container_of(value, struct MirFunctionValue, value);
        CraneliftFunction function = ptr_entry_get(&fn->module->functions, derived->function);
        return cranelift_function_addr(fn->builder, fn->module->module, function);
    }

    case MIR_VALUE_INST: {
        auto derived = container_of(value, struct MirInstValue, value);
        return ptr_entry_get(&fn->values, derived->inst);
    }

    case MIR_VALUE_PARAM: {
        auto derived = container_of(value, struct MirParamValue, value);
        return ptr_entry_get(&fn->values, derived);
    }

    default:
        unreachable();
    }
}

static size_t cl_expand_value(struct CLBuilder *fn, struct MirValue *value, CraneliftValue values[])
{
    struct MirType *type = value->type;
    if (!mir_type_is_aggregate(type)) {
        values[0] = cl_value(fn, value);
        return 1;
    }

    size_t index = 0;
    CraneliftValue addr = cl_value(fn, value);

    LIST_HEAD(types);
    cl_type(fn->module, &types, type);

    struct CLType *it;
    list_for_each_entry (it, &types, node) {
        size_t align = mir_type_alignof(type);
        values[index++] = cranelift_load(fn->builder, it->type, addr, it->offset, align);
    }

    return index;
}

static CraneliftValue *cl_expand_values(struct CLBuilder *fn, struct MirValue *args[], size_t num_args,
                                        size_t *num_values)
{
    size_t count = 0;
    for (size_t i = 0; i < num_args; i++) {
        LIST_HEAD(types);
        cl_type(fn->module, &types, args[i]->type);
        count += list_count_nodes(&types);
    }

    size_t index = 0;
    CraneliftValue *new = arena_bump(&fn->arena, count * sizeof(CraneliftValue));

    for (size_t i = 0; i < num_args; i++) {
        index += cl_expand_value(fn, args[i], &new[index]);
    }

    *num_values = index;
    return new;
}

static size_t count_block_arguments(struct CLBuilder *ctx, struct MirBlock *block)
{
    size_t count = 0;

    struct MirInst *it;
    list_for_each_entry (it, &block->insts, node) {
        if (it->kind != MIR_INST_PHI)
            break;

        auto phi = container_of(it, struct PhiInst, inst);

        LIST_HEAD(types);
        cl_type(ctx->module, &types, phi->type);

        count += list_count_nodes(&types);
    }

    return count;
}

static CraneliftValue *cl_block_arguments(struct CLBuilder *ctx, struct MirBlock *block, size_t *count)
{
    *count = count_block_arguments(ctx, block);
    CraneliftValue *args = arena_bump(&ctx->arena, *count * sizeof(*args));

    size_t index = 0;
    struct MirInst *inst;
    list_for_each_entry (inst, &block->insts, node) {
        if (inst->kind != MIR_INST_PHI)
            break;

        auto phi = container_of(inst, struct PhiInst, inst);

        struct MirPhiIncoming *it, *found = nullptr;
        list_for_each_entry (it, &phi->incomings, node) {
            if (it->block == ctx->mir_builder.current) {
                found = it;
                break;
            }
        }

        assert(found != nullptr);
        index += cl_expand_value(ctx, found->value, &args[index]);
    }

    assert(index == *count);
    return args;
}

static CraneliftValue cl_rebuild_values(struct CLBuilder *fn, struct MirType *type, CraneliftValue values[])
{
    if (!mir_type_is_aggregate(type))
        return values[0];

    size_t size = mir_type_sizeof(type);
    size_t align = mir_type_alignof(type);

    CraneliftStackSlot slot = cranelift_create_stack_slot(fn->builder, size, align);
    CraneliftValue addr = cranelift_stack_addr(fn->builder, slot, 0);

    LIST_HEAD(types);
    cl_type(fn->module, &types, type);

    struct CLType *it;
    list_for_each_entry (it, &types, node) {
        cranelift_store(fn->builder, addr, *values++, it->offset, align);
    }

    return addr;
}

static bool signature_has_variadic_params(struct MirSignature *signature)
{
    struct MirSignatureParam *it;
    list_for_each_entry (it, &signature->params, node) {
        if (it->variadic)
            return true;
    }

    return false;
}

static void cl_call_variadic_apple_aarch64(struct CLBuilder *ctx, struct MirSignature *signature,
                                           struct MirValue *callee, struct MirFunction *function,
                                           struct MirValue *args[], CraneliftValue results[])
{
    if (!signature_has_variadic_params(signature)) {
        size_t num_values;
        CraneliftValue *values = cl_expand_values(ctx, args, signature->num_params, &num_values);

        if (function) {
            CraneliftFunction func = ptr_entry_get(&ctx->module->functions, function);
            cranelift_call(ctx->builder, ctx->module->module, func, values, num_values, results);
        } else {
            CraneliftValue func = cl_value(ctx, callee);
            struct CraneliftSignature *new = signature_create(ctx->module, signature);
            cranelift_call_indirect(ctx->builder, new, func, values, num_values, results);
        }
        return;
    }

    struct CLModule *module = ctx->module;
    struct target *target = module->mir_module->target;
    struct VariadicUsage usage = call_variadic_usage(module, signature);

    size_t gp_padding = target->num_gpregs - usage.gp_used;
    size_t fp_padding = target->num_fpregs - usage.fp_used;
    size_t count = gp_padding + fp_padding;

    struct MirSignatureParam *it;
    list_for_each_entry (it, &signature->params, node) {
        if (it->param != MIR_PARAM_NONE) {
            count++;
            continue;
        }

        LIST_HEAD(types);
        cl_type(module, &types, it->type);
        count += list_count_nodes(&types);
    }

    size_t index = 0;
    CraneliftValue *argv = arena_bump(&module->arena, count * sizeof(CraneliftValue));

    list_for_each_entry (it, &signature->params, node) {
        if (it->variadic)
            break;

        index += cl_expand_value(ctx, *args++, &argv[index]);
    }

    for (size_t i = 0; i < gp_padding; i++) {
        argv[index++] = cranelift_iconst(ctx->builder, CRANELIFT_TYPE_I64, 0);
    }

    for (size_t i = 0; i < fp_padding; i++) {
        argv[index++] = cranelift_fconst(ctx->builder, CRANELIFT_TYPE_F64, 0);
    }

    list_for_each_entry_from (it, &signature->params, node) {
        size_t num_values = 1;
        if (it->param == MIR_PARAM_NONE) {
            LIST_HEAD(types);
            cl_type(module, &types, it->type);
            num_values = list_count_nodes(&types);
        }

        CraneliftValue *values = arena_bump(&module->arena, num_values * sizeof(CraneliftValue));
        cl_expand_value(ctx, *args++, values);

        for (size_t i = 0; i < num_values; i++) {
            CraneliftValue value = values[i];
            if (cranelift_typeof(ctx->builder, value) == CRANELIFT_TYPE_I32) {
                value = cranelift_uextend(ctx->builder, value, CRANELIFT_TYPE_I64);
            }

            argv[index++] = value;
        }
    }

    struct CraneliftSignature *new = call_signature_create(ctx->module, signature);
    if (function) {
        CraneliftFunction func = ptr_entry_get(&ctx->module->functions, function);
        cranelift_call_with_signature(ctx->builder, ctx->module->module, new, func, argv, count, results);
    } else {
        CraneliftValue func = cl_value(ctx, callee);
        cranelift_call_indirect(ctx->builder, new, func, argv, count, results);
    }
}

static void cl_call_variadic(struct CLBuilder *ctx, struct MirSignature *signature, struct MirValue *callee,
                             struct MirFunction *function, struct MirValue *args[], CraneliftValue results[])
{
    struct CLModule *module = ctx->module;
    struct target *target = module->mir_module->target;

    if (target_apple_aarch64(target)) {
        cl_call_variadic_apple_aarch64(ctx, signature, callee, function, args, results);
    } else {
        size_t num_values = 0;
        CraneliftValue *values = cl_expand_values(ctx, args, signature->num_params, &num_values);

        struct CraneliftSignature *new = call_signature_create(ctx->module, signature);
        if (function) {
            CraneliftFunction func = ptr_entry_get(&ctx->module->functions, function);
            cranelift_call_with_signature(ctx->builder, ctx->module->module, new, func, values, num_values, results);
        } else {
            CraneliftValue func = cl_value(ctx, callee);
            cranelift_call_indirect(ctx->builder, new, func, values, num_values, results);
        }
    }
}

static void cl_emit_br(struct CLBuilder *ctx, struct BrInst *inst)
{
    size_t num_values;
    CraneliftValue *values = cl_block_arguments(ctx, inst->block, &num_values);
    cranelift_br(ctx->builder, cl_block(ctx, inst->block), values, num_values);
}

static void cl_emit_brif(struct CLBuilder *ctx, struct BrIfInst *inst)
{
    size_t num_trues, num_falses;
    CraneliftValue *trues = cl_block_arguments(ctx, inst->true_block, &num_trues);
    CraneliftValue *falses = cl_block_arguments(ctx, inst->false_block, &num_falses);
    cranelift_brif(ctx->builder, cl_value(ctx, inst->cond), cl_block(ctx, inst->true_block),
                   cl_block(ctx, inst->false_block), trues, num_trues, falses, num_falses);
}

static void cl_emit_switch(struct CLBuilder *ctx, struct SwitchInst *inst)
{
    size_t num_cases = list_count_nodes(&inst->cases);

    size_t i = 0;
    u64 *values = arena_bump(&ctx->arena, num_cases * sizeof(u64));
    CraneliftBlock *blocks = arena_bump(&ctx->arena, num_cases * sizeof(CraneliftBlock));

    struct SwitchCase *it;
    list_for_each_entry (it, &inst->cases, node) {
        values[i] = mpi_to_u64(it->value);
        blocks[i++] = cl_block(ctx, it->block);
    }

    cranelift_br_table(ctx->builder, cl_value(ctx, inst->cond), cl_block(ctx, inst->default_block), values, blocks,
                       num_cases);
}

static inline CraneliftType cl_store_type(size_t size)
{
    switch (size) {
    case 1:
        return CRANELIFT_TYPE_I8;
    case 2:
        return CRANELIFT_TYPE_I8X2;
    case 4:
        return CRANELIFT_TYPE_I8X4;
    case 8:
        return CRANELIFT_TYPE_I8X8;
    case 16:
        return CRANELIFT_TYPE_I8X16;
    default:
        unreachable();
    }
}

static void cl_emit_small_memcpy(struct CLBuilder *ctx, CraneliftValue dst, CraneliftValue src, size_t size,
                                 u8 dst_align, u8 src_align)
{
    if (size == 0)
        return;

    if (size > 32) {
        CraneliftValue len = cranelift_iconst(ctx->builder, CRANELIFT_TYPE_I64, size);
        cranelift_call_memcpy(ctx->builder, ctx->module->module, dst, src, len);
        return;
    }

    size_t lo = min(rounddown_pow_of_two(size), zu(16));
    CraneliftValue value = cranelift_load(ctx->builder, cl_store_type(lo), src, 0, src_align);
    cranelift_store(ctx->builder, dst, value, 0, dst_align);

    if (size > 16) {
        size_t hi = roundup_pow_of_two(size - lo);
        value = cranelift_load(ctx->builder, cl_store_type(hi), src, size - hi, src_align);
        cranelift_store(ctx->builder, dst, value, size - hi, dst_align);
    }
}

static void cl_emit_store(struct CLBuilder *ctx, struct StoreInst *inst)
{
    CraneliftValue addr = cl_value(ctx, inst->ptr);
    CraneliftValue value = cl_value(ctx, inst->src);

    if (mir_type_is_aggregate(inst->src->type)) {
        size_t size = mir_type_sizeof(inst->src->type);
        cl_emit_small_memcpy(ctx, addr, value, size, inst->align, inst->align);
        return;
    }

    if (inst->atomic == MIR_ATOMIC_NONE)
        cranelift_store(ctx->builder, addr, value, 0, inst->align);
    else
        cranelift_atomic_store(ctx->builder, addr, value, inst->align);
}

static void cl_emit_memcpy(struct CLBuilder *ctx, struct MemCpyInst *inst)
{
    CraneliftValue dst = cl_value(ctx, inst->dest);
    CraneliftValue src = cl_value(ctx, inst->src);

    if (inst->len->kind == MIR_VALUE_ICONST) {
        auto value = container_of(inst->len, struct MirIntegerValue, value);
        cl_emit_small_memcpy(ctx, dst, src, mpi_to_u64(value->number), inst->dest_align, inst->src_align);
        return;
    }

    CraneliftValue len = cl_value(ctx, inst->len);
    cranelift_call_memcpy(ctx->builder, ctx->module->module, dst, src, len);
}

static void cl_emit_memmove(struct CLBuilder *ctx, struct MemCpyInst *inst)
{
    CraneliftValue dst = cl_value(ctx, inst->dest);
    CraneliftValue src = cl_value(ctx, inst->src);
    CraneliftValue len = cl_value(ctx, inst->len);
    cranelift_call_memmove(ctx->builder, ctx->module->module, dst, src, len);
}

static void cl_emit_memset(struct CLBuilder *ctx, struct MemSetInst *inst)
{
    CraneliftValue dst = cl_value(ctx, inst->dest);
    if (inst->value->kind == MIR_VALUE_ICONST && inst->len->kind == MIR_VALUE_ICONST) {
        auto value = container_of(inst->value, struct MirIntegerValue, value);
        auto len = container_of(inst->len, struct MirIntegerValue, value);
        cranelift_emit_small_memset(ctx->builder, ctx->module->module, dst, mpi_to_u64(value->number),
                                    mpi_to_u64(len->number), inst->align);
        return;
    }

    CraneliftValue len = cl_value(ctx, inst->len);
    CraneliftValue value = cl_value(ctx, inst->value);
    cranelift_call_memset(ctx->builder, ctx->module->module, dst, value, len);
}

static void cl_emit_ret(struct CLBuilder *ctx, struct RetInst *inst)
{
    struct MirSignature *sig = ctx->function->signature;
    if (!sig->return_ty) {
        cranelift_return(ctx->builder, nullptr, 0);
        return;
    }

    struct MirType *type = sig->return_ty;
    if (!mir_type_is_aggregate(type)) {
        CraneliftValue value = cl_value(ctx, inst->result);
        cranelift_return(ctx->builder, &value, 1);
        return;
    }

    LIST_HEAD(return_tys);
    cl_type(ctx->module, &return_tys, type);

    size_t num_returns = list_count_nodes(&return_tys);
    CraneliftValue *values = arena_bump(&ctx->arena, num_returns * sizeof(CraneliftValue));

    cl_expand_value(ctx, inst->result, values);
    cranelift_return(ctx->builder, values, num_returns);
}

static void cl_emit_va_start_x86_64(struct CLBuilder *ctx, struct MirValue *ptr)
{
    struct MirSignature *sig = ctx->function->signature;
    struct VariadicUsage usage = variadic_usage(ctx->module, sig);

    CraneliftValue fp = cranelift_frame_pointer(ctx->builder);
    CraneliftValue overflow = cranelift_iadd_imm(ctx->builder, fp, 16 + usage.stack_bytes);

    CraneliftStackSlot reg_slot = cranelift_create_stack_slot(ctx->builder, 176, 16);
    CraneliftValue reg_save = cranelift_stack_addr(ctx->builder, reg_slot, 0);
    CraneliftBlock entry = cl_block(ctx, list_first_entry(&ctx->function->blocks, struct MirBlock, node));

    size_t gp_idx = 0;
    size_t fp_idx = 0;
    size_t values_idx = 0;

    struct MirSignatureParam *it;
    list_for_each_entry (it, &sig->params, node) {
        if (it->param == MIR_PARAM_BYVAL) {
            values_idx++;
            continue;
        }

        if (it->param == MIR_PARAM_SRET) {
            CraneliftValue param = cranelift_block_param(ctx->builder, entry, values_idx++);
            if (gp_idx < 6)
                cranelift_store(ctx->builder, reg_save, param, gp_idx++ * 8, 8);
            continue;
        }

        LIST_HEAD(types);
        cl_type(ctx->module, &types, it->type);

        struct CLType *lowered;
        list_for_each_entry (lowered, &types, node) {
            CraneliftValue param = cranelift_block_param(ctx->builder, entry, values_idx++);
            if (cranelift_type_is_float(lowered->type)) {
                if (fp_idx < 8)
                    cranelift_store(ctx->builder, reg_save, param, 48 + fp_idx++ * 16, 8);
            } else {
                if (gp_idx < 6)
                    cranelift_store(ctx->builder, reg_save, param, gp_idx++ * 8, 8);
            }
        }
    }

    while (gp_idx < 6) {
        CraneliftValue param = cranelift_block_param(ctx->builder, entry, values_idx++);
        cranelift_store(ctx->builder, reg_save, param, gp_idx++ * 8, 8);
    }

    while (fp_idx < 8) {
        CraneliftValue param = cranelift_block_param(ctx->builder, entry, values_idx++);
        cranelift_store(ctx->builder, reg_save, param, 48 + fp_idx++ * 16, 8);
    }

    CraneliftValue addr = cl_value(ctx, ptr);
    CraneliftValue gp_offset = cranelift_iconst(ctx->builder, CRANELIFT_TYPE_I32, usage.gp_used * 8);
    CraneliftValue fp_offset = cranelift_iconst(ctx->builder, CRANELIFT_TYPE_I32, 48 + usage.fp_used * 16);
    cranelift_store(ctx->builder, addr, gp_offset, 0, 4);
    cranelift_store(ctx->builder, addr, fp_offset, 4, 4);
    cranelift_store(ctx->builder, addr, overflow, 8, 8);
    cranelift_store(ctx->builder, addr, reg_save, 16, 8);
}

static void cl_emit_va_start_aarch64_linux(struct CLBuilder *ctx, struct MirValue *ptr, struct VariadicUsage usage,
                                           CraneliftValue va_start_addr)
{
    struct CLModule *module = ctx->module;
    struct MirSignature *sig = ctx->function->signature;

    CraneliftStackSlot gr_slot = cranelift_create_stack_slot(ctx->builder, 64, 8);
    CraneliftValue gr_base = cranelift_stack_addr(ctx->builder, gr_slot, 0);
    CraneliftStackSlot vr_slot = cranelift_create_stack_slot(ctx->builder, 128, 16);
    CraneliftValue vr_base = cranelift_stack_addr(ctx->builder, vr_slot, 0);
    CraneliftBlock entry = cl_block(ctx, list_first_entry(&ctx->function->blocks, struct MirBlock, node));

    size_t gp_idx = 0;
    size_t fp_idx = 0;
    size_t values_idx = 0;

    struct MirSignatureParam *it;
    list_for_each_entry (it, &sig->params, node) {
        if (it->param == MIR_PARAM_BYVAL) {
            values_idx++;
            continue;
        }

        if (it->param == MIR_PARAM_SRET) {
            CraneliftValue param = cranelift_block_param(ctx->builder, entry, values_idx++);
            if (gp_idx < 8)
                cranelift_store(ctx->builder, gr_base, param, gp_idx++ * 8, 8);
            continue;
        }

        LIST_HEAD(types);
        cl_type(module, &types, it->type);

        struct CLType *lowered;
        list_for_each_entry (lowered, &types, node) {
            CraneliftValue param = cranelift_block_param(ctx->builder, entry, values_idx++);
            if (cranelift_type_is_float(lowered->type)) {
                if (fp_idx < 8)
                    cranelift_store(ctx->builder, vr_base, param, fp_idx++ * 16, 8);
            } else {
                if (gp_idx < 8)
                    cranelift_store(ctx->builder, gr_base, param, gp_idx++ * 8, 8);
            }
        }
    }

    while (gp_idx < 8) {
        CraneliftValue param = cranelift_block_param(ctx->builder, entry, values_idx++);
        cranelift_store(ctx->builder, gr_base, param, gp_idx++ * 8, 8);
    }

    while (fp_idx < 8) {
        CraneliftValue param = cranelift_block_param(ctx->builder, entry, values_idx++);
        cranelift_store(ctx->builder, vr_base, param, fp_idx++ * 16, 8);
    }

    size_t gr_offs = usage.gp_used * 8 - 64;
    size_t vr_offs = usage.fp_used * 16 - 128;
    CraneliftValue gr_top = cranelift_iadd_imm(ctx->builder, gr_base, 64);
    CraneliftValue vr_top = cranelift_iadd_imm(ctx->builder, vr_base, 128);

    CraneliftValue addr = cl_value(ctx, ptr);
    CraneliftValue gr_offset = cranelift_iconst(ctx->builder, CRANELIFT_TYPE_I32, gr_offs);
    CraneliftValue vr_offset = cranelift_iconst(ctx->builder, CRANELIFT_TYPE_I32, vr_offs);
    cranelift_store(ctx->builder, addr, va_start_addr, 0, 8);
    cranelift_store(ctx->builder, addr, gr_top, 8, 8);
    cranelift_store(ctx->builder, addr, vr_top, 16, 8);
    cranelift_store(ctx->builder, addr, gr_offset, 24, 4);
    cranelift_store(ctx->builder, addr, vr_offset, 28, 4);
}

static void cl_emit_va_start_aarch64(struct CLBuilder *ctx, struct MirValue *ptr)
{
    struct CLModule *module = ctx->module;
    struct VariadicUsage usage = variadic_usage(module, ctx->function->signature);

    CraneliftValue fp = cranelift_frame_pointer(ctx->builder);
    CraneliftValue va_start_addr = cranelift_iadd_imm(ctx->builder, fp, 16 + usage.stack_bytes);

    struct target *target = module->mir_module->target;
    if (target_linux(target)) {
        cl_emit_va_start_aarch64_linux(ctx, ptr, usage, va_start_addr);
        return;
    }

    cranelift_store(ctx->builder, cl_value(ctx, ptr), va_start_addr, 0, 8);
}

static void cl_emit_va_start(struct CLBuilder *ctx, struct MirValue *ptr)
{
    struct target *target = ctx->module->mir_module->target;
    if (target_x86_64(target)) {
        cl_emit_va_start_x86_64(ctx, ptr);
        return;
    }

    if (target_aarch64(target)) {
        cl_emit_va_start_aarch64(ctx, ptr);
        return;
    }

    unreachable();
}

static CraneliftValue cl_emit_alloca(struct CLBuilder *ctx, struct AllocaInst *inst)
{
    size_t size = mir_type_sizeof(inst->mem_type);
    CraneliftStackSlot slot = cranelift_create_stack_slot(ctx->builder, size, inst->align);
    return cranelift_stack_addr(ctx->builder, slot, 0);
}

static CraneliftValue cl_emit_load(struct CLBuilder *ctx, struct LoadInst *inst)
{
    CraneliftValue addr = cl_value(ctx, inst->ptr);

    if (!mir_type_is_aggregate(inst->type)) {
        if (inst->atomic == MIR_ATOMIC_NONE)
            return cranelift_load(ctx->builder, cl_builtin_type(ctx->module, inst->type), addr, 0, inst->align);
        else
            return cranelift_atomic_load(ctx->builder, cl_builtin_type(ctx->module, inst->type), addr, inst->align);
    }

    return addr;
}

static CraneliftValue cl_ptradd(struct CLBuilder *ctx, CraneliftValue ptr, CraneliftValue value)
{
    CraneliftValue index = cranelift_sextend(ctx->builder, value, CRANELIFT_TYPE_I64);
    return cranelift_iadd(ctx->builder, ptr, index);
}

static bool cl_gep_constant_offset(struct MirValue *index, size_t scale, s64 *offset)
{
    if (index->kind == MIR_VALUE_ZERO) {
        *offset = 0;
        return true;
    }

    if (index->kind == MIR_VALUE_ICONST) {
        struct mpi num = container_of(index, struct MirIntegerValue, value)->number;
        *offset = scale * mpi_to_u64(num);
        return true;
    }

    return false;
}

static CraneliftValue cl_scaled_gep(struct CLBuilder *ctx, size_t scale, CraneliftValue ptr, struct MirValue *index)
{
    if (scale == 0)
        return ptr;

    s64 offset;
    if (cl_gep_constant_offset(index, scale, &offset)) {
        return offset != 0 ? cranelift_iadd_imm(ctx->builder, ptr, offset) : ptr;
    }

    CraneliftValue value = cl_value(ctx, index);
    if (scale != 1) {
        value = cranelift_imul_imm(ctx->builder, value, scale);
    }

    return cl_ptradd(ctx, ptr, value);
}

static struct MirType *cl_aggregate_element_offset(struct MirModule *module, struct MirType *type, u64 index,
                                                   size_t *offset)
{
    if (type->kind == MIR_TYPE_ARRAY) {
        auto derived = container_of(type, struct MirArrayType, type);
        assert(index < derived->num_elems);
        *offset = index * mir_type_sizeof(derived->elem);
        return derived->elem;
    }

    if (type->kind == MIR_TYPE_STRUCT) {
        auto derived = container_of(type, struct MirStructType, type);
        assert(index < derived->num_fields);

        *offset = 0;
        for (size_t i = 0; i <= index; i++) {
            struct MirType *field = derived->fields[i];
            if (!derived->packed) {
                size_t alignment = mir_type_alignof(field);
                *offset = ALIGN(*offset, alignment);
            }

            if (i == index)
                return field;

            *offset += mir_type_sizeof(field);
        }
    }

    unreachable();
}

static CraneliftValue cl_emit_getelementptr(struct CLBuilder *ctx, struct GetElementPtrInst *inst)
{
    struct MirModule *module = ctx->module->mir_module;

    struct MirType *type = inst->type;
    CraneliftValue ptr = cl_value(ctx, inst->ptr);

    for (size_t i = 0; i < inst->num_indices; i++) {
        struct MirValue *index = inst->indices[i];
        if (i == 0) {
            ptr = cl_scaled_gep(ctx, mir_type_sizeof(type), ptr, index);
            continue;
        }

        if (type->kind == MIR_TYPE_ARRAY) {
            auto derived = container_of(type, struct MirArrayType, type);
            ptr = cl_scaled_gep(ctx, mir_type_sizeof(derived->elem), ptr, index);
            type = derived->elem;
            continue;
        }

        if (type->kind == MIR_TYPE_STRUCT) {
            assert(index->kind == MIR_VALUE_ICONST);
            auto derived = container_of(index, struct MirIntegerValue, value);

            size_t offset;
            type = cl_aggregate_element_offset(module, type, mpi_to_u64(derived->number), &offset);

            if (offset != 0) {
                ptr = cranelift_iadd_imm(ctx->builder, ptr, offset);
            }
            continue;
        }

        unreachable();
    }

    return ptr;
}

static CraneliftValue cl_emit_extractvalue(struct CLBuilder *ctx, struct ExtractValueInst *inst)
{
    struct MirModule *module = ctx->module->mir_module;

    size_t offset;
    struct MirType *element = cl_aggregate_element_offset(module, inst->src->type, inst->index, &offset);

    CraneliftValue addr = cl_value(ctx, inst->src);
    if (mir_type_is_aggregate(element))
        return offset > 0 ? cranelift_iadd_imm(ctx->builder, addr, offset) : addr;

    size_t align = mir_type_alignof(element);
    return cranelift_load(ctx->builder, cl_builtin_type(ctx->module, element), addr, offset, align);
}

static CraneliftValue cl_emit_insertvalue(struct CLBuilder *ctx, struct InsertValueInst *inst)
{
    struct MirModule *module = ctx->module->mir_module;

    size_t size = mir_type_sizeof(inst->dst->type);
    size_t align = mir_type_alignof(inst->dst->type);
    CraneliftStackSlot slot = cranelift_create_stack_slot(ctx->builder, size, align);

    CraneliftValue src = cl_value(ctx, inst->dst);
    CraneliftValue dst = cranelift_stack_addr(ctx->builder, slot, 0);
    cl_emit_small_memcpy(ctx, dst, src, size, align, align);

    size_t offset;
    struct MirType *element = cl_aggregate_element_offset(module, inst->dst->type, inst->index, &offset);

    CraneliftValue value = cl_value(ctx, inst->src);
    if (mir_type_is_aggregate(element)) {
        CraneliftValue field = offset > 0 ? cranelift_iadd_imm(ctx->builder, dst, offset) : dst;
        size_t size = mir_type_sizeof(element);
        size_t align = mir_type_alignof(element);
        cl_emit_small_memcpy(ctx, field, value, size, align, align);
    } else {
        size_t align = mir_type_alignof(element);
        cranelift_store(ctx->builder, dst, value, offset, align);
    }

    return dst;
}

static CraneliftValue cl_emit_math_unary(struct CLBuilder *ctx, struct UnaryInst *inst)
{
    CraneliftValue value = cl_value(ctx, inst->value);

    CraneliftFunction function;
    switch (inst->kind) {
    case MIR_INST_ACOS:
        function = cl_acos_function(ctx->module, inst->value->type);
        break;
    case MIR_INST_ASIN:
        function = cl_asin_function(ctx->module, inst->value->type);
        break;
    case MIR_INST_ATAN:
        function = cl_atan_function(ctx->module, inst->value->type);
        break;
    case MIR_INST_COS:
        function = cl_cos_function(ctx->module, inst->value->type);
        break;
    case MIR_INST_COSH:
        function = cl_cosh_function(ctx->module, inst->value->type);
        break;
    case MIR_INST_SIN:
        function = cl_sin_function(ctx->module, inst->value->type);
        break;
    case MIR_INST_SINH:
        function = cl_sinh_function(ctx->module, inst->value->type);
        break;
    case MIR_INST_TAN:
        function = cl_tan_function(ctx->module, inst->value->type);
        break;
    case MIR_INST_TANH:
        function = cl_tanh_function(ctx->module, inst->value->type);
        break;
    default:
        unreachable();
    }

    CraneliftValue result;
    cranelift_call(ctx->builder, ctx->module->module, function, &value, 1, &result);
    return result;
}

static CraneliftValue cl_emit_math_sincos(struct CLBuilder *ctx, struct UnaryInst *inst)
{
    CraneliftValue value = cl_value(ctx, inst->value);

    CraneliftFunction function;
    switch (inst->kind) {
    case MIR_INST_SINCOS:
        function = cl_sincos_function(ctx->module, inst->value->type);
        break;
    case MIR_INST_SINCOSPI:
        function = cl_sincospi_function(ctx->module, inst->value->type);
        break;
    default:
        unreachable();
    }

    size_t type_size = mir_type_sizeof(inst->value->type);
    size_t type_align = mir_type_alignof(inst->value->type);

    size_t offset = ALIGN(type_size, type_align);
    size_t size = ALIGN(offset + type_size, type_align);

    CraneliftStackSlot slot = cranelift_create_stack_slot(ctx->builder, size, type_align);
    CraneliftValue dst = cranelift_stack_addr(ctx->builder, slot, 0);
    CraneliftValue cos = cranelift_iadd_imm(ctx->builder, dst, offset);

    CraneliftValue args[] = {value, dst, cos};
    cranelift_call(ctx->builder, ctx->module->module, function, args, 3, nullptr);

    return dst;
}

static CraneliftValue cl_emit_unary(struct CLBuilder *ctx, struct UnaryInst *inst)
{
    CraneliftValue value = cl_value(ctx, inst->value);
    switch (inst->kind) {
    case MIR_INST_BNOT:
        return cranelift_bnot(ctx->builder, value);
    case MIR_INST_FABS:
        return cranelift_fabs(ctx->builder, value);
    case MIR_INST_CEIL:
        return cranelift_fceil(ctx->builder, value);
    case MIR_INST_FLOOR:
        return cranelift_ffloor(ctx->builder, value);
    case MIR_INST_ACOS:
    case MIR_INST_ASIN:
    case MIR_INST_ATAN:
    case MIR_INST_COS:
    case MIR_INST_COSH:
    case MIR_INST_SIN:
    case MIR_INST_SINH:
    case MIR_INST_TAN:
    case MIR_INST_TANH:
        return cl_emit_math_unary(ctx, inst);
    case MIR_INST_SINCOS:
    case MIR_INST_SINCOSPI:
        return cl_emit_math_sincos(ctx, inst);
    case MIR_INST_FNEG:
        return cranelift_fneg(ctx->builder, value);
    case MIR_INST_INEG:
        return cranelift_ineg(ctx->builder, value);
    case MIR_INST_INEG_NSW:
        return cranelift_ineg(ctx->builder, value);
    case MIR_INST_POPCNT:
        return cranelift_popcnt(ctx->builder, value);
    case MIR_INST_BSWAP:
        return cranelift_bswap(ctx->builder, value);
    case MIR_INST_BITREV:
        return cranelift_bitrev(ctx->builder, value);
    default:
        unreachable();
    }
}

static CraneliftValue cl_emit_clmul(struct CLBuilder *ctx, struct BinaryInst *inst)
{
    struct MirType *type = inst->lhs->type;
    const int N = mir_type_sizeof(type) * 8;

    CraneliftValue lhs = cl_value(ctx, inst->lhs);
    CraneliftValue rhs = cl_value(ctx, inst->rhs);
    CraneliftValue result = cl_emit_iconst(ctx, type, mpi_umin_new(N));

    for (int i = 0; i < N; i++) {
        CraneliftValue mask = cranelift_sshr_imm(ctx->builder, cranelift_ishl_imm(ctx->builder, rhs, N - 1 - i), N - 1);
        CraneliftValue term = cranelift_band(ctx->builder, cranelift_ishl_imm(ctx->builder, lhs, i), mask);
        result = cranelift_bxor(ctx->builder, result, term);
    }

    return result;
}

static CraneliftValue cl_emit_pext(struct CLBuilder *ctx, struct BinaryInst *inst)
{
    struct MirType *type = inst->lhs->type;
    const int N = mir_type_sizeof(type) * 8;

    CraneliftValue rhs = cl_value(ctx, inst->rhs);
    CraneliftValue lhs = cranelift_band(ctx->builder, cl_value(ctx, inst->lhs), rhs);

    CraneliftValue index = cl_emit_iconst(ctx, type, mpi_umin_new(N));
    CraneliftValue result = cl_emit_iconst(ctx, type, mpi_umin_new(N));

    for (int i = 0; i < N; i++) {
        CraneliftValue bit = cranelift_band_imm(ctx->builder, cranelift_ushr_imm(ctx->builder, rhs, i), 1);
        CraneliftValue source = cranelift_band_imm(ctx->builder, cranelift_ushr_imm(ctx->builder, lhs, i), 1);

        result = cranelift_bor(ctx->builder, result, cranelift_ishl(ctx->builder, source, index));
        index = cranelift_iadd(ctx->builder, index, bit);
    }

    return result;
}

static CraneliftValue cl_emit_pdep(struct CLBuilder *ctx, struct BinaryInst *inst)
{
    struct MirType *type = inst->lhs->type;
    const int N = mir_type_sizeof(type) * 8;

    CraneliftValue lhs = cl_value(ctx, inst->lhs);
    CraneliftValue rhs = cl_value(ctx, inst->rhs);

    CraneliftValue index = cl_emit_iconst(ctx, type, mpi_umin_new(N));
    CraneliftValue result = cl_emit_iconst(ctx, type, mpi_umin_new(N));

    for (int i = 0; i < N; i++) {
        CraneliftValue bit = cranelift_band_imm(ctx->builder, cranelift_ushr_imm(ctx->builder, rhs, i), 1);
        CraneliftValue source = cranelift_band_imm(ctx->builder, cranelift_ushr(ctx->builder, lhs, index), 1);

        CraneliftValue deposit = cranelift_band(ctx->builder, source, bit);
        result = cranelift_bor(ctx->builder, result, cranelift_ishl_imm(ctx->builder, deposit, i));
        index = cranelift_iadd(ctx->builder, index, bit);
    }

    return result;
}

static CraneliftValue cl_emit_fshl(struct CLBuilder *ctx, struct FunnelShiftInst *inst)
{
    struct MirType *type = inst->lhs->type;
    const int N = mir_type_sizeof(type) * 8;

    CraneliftValue shift = cranelift_urem_imm(ctx->builder, cl_value(ctx, inst->amount), N);
    CraneliftValue inverse = cranelift_iadd_imm(ctx->builder, cranelift_ineg(ctx->builder, shift), N);

    CraneliftValue hi = cranelift_ishl(ctx->builder, cl_value(ctx, inst->lhs), shift);
    CraneliftValue lo = cranelift_ushr(ctx->builder, cl_value(ctx, inst->rhs), inverse);

    CraneliftValue zero = cranelift_icmp_eq_imm(ctx->builder, shift, 0);
    return cranelift_select(ctx->builder, zero, hi, cranelift_bor(ctx->builder, hi, lo));
}

static CraneliftValue cl_emit_fshr(struct CLBuilder *ctx, struct FunnelShiftInst *inst)
{
    struct MirType *type = inst->lhs->type;
    const int N = mir_type_sizeof(type) * 8;

    CraneliftValue shift = cranelift_urem_imm(ctx->builder, cl_value(ctx, inst->amount), N);
    CraneliftValue inverse = cranelift_iadd_imm(ctx->builder, cranelift_ineg(ctx->builder, shift), N);

    CraneliftValue hi = cranelift_ishl(ctx->builder, cl_value(ctx, inst->lhs), inverse);
    CraneliftValue lo = cranelift_ushr(ctx->builder, cl_value(ctx, inst->rhs), shift);

    CraneliftValue zero = cranelift_icmp_eq_imm(ctx->builder, shift, 0);
    return cranelift_select(ctx->builder, zero, lo, cranelift_bor(ctx->builder, hi, lo));
}

static CraneliftValue cl_emit_count_zero(struct CLBuilder *ctx, struct CountZeroInst *inst)
{
    CraneliftValue value = cl_value(ctx, inst->value);
    return inst->kind == MIR_INST_CLZ ? cranelift_clz(ctx->builder, value) : cranelift_ctz(ctx->builder, value);
}

static CraneliftValue cl_fpclass_range(struct CLBuilder *ctx, CraneliftValue bits, u32 mask, u64 low, u64 high,
                                       CraneliftValue result)
{
    if (!mask)
        return result;

    CraneliftType type = cranelift_typeof(ctx->builder, bits);
    u64 sign = u64(1) << (type == CRANELIFT_TYPE_I32 ? 31 : 63);

    bool negative = mask & (MPF_FPCLASS_NINF | MPF_FPCLASS_NNORMAL | MPF_FPCLASS_NSUBNORMAL | MPF_FPCLASS_NZERO);
    bool positive = mask & (MPF_FPCLASS_PINF | MPF_FPCLASS_PNORMAL | MPF_FPCLASS_PSUBNORMAL | MPF_FPCLASS_PZERO);
    bool magnitude = (mask & MPF_FPCLASS_NAN) || (negative && positive);

    if (magnitude) {
        bits = cranelift_band_imm(ctx->builder, bits, sign - 1);
    } else if (negative) {
        low |= sign;
        high |= sign;
    }

    CraneliftValue match;
    if (low == high) {
        match = cranelift_icmp_eq_imm(ctx->builder, bits, low);
    } else if (magnitude && high == sign - 1) {
        match = cranelift_icmp_uge_imm(ctx->builder, bits, low);
    } else {
        if (low) {
            bits = cranelift_iadd_imm(ctx->builder, bits, -s64(low));
        }
        match = cranelift_icmp_ule_imm(ctx->builder, bits, high - low);
    }

    return result == u32(-1) ? match : cranelift_bor(ctx->builder, result, match);
}

static CraneliftValue cl_emit_fpclass(struct CLBuilder *ctx, struct IsFPClassInst *inst)
{
    u32 mask = inst->mask;
    if (!mask || mask == 0x3ff)
        return cranelift_iconst(ctx->builder, CRANELIFT_TYPE_I8, !!mask);

    CraneliftValue value = cl_value(ctx, inst->value);
    CraneliftType type = cranelift_typeof(ctx->builder, value);
    assert(type == CRANELIFT_TYPE_F32 || type == CRANELIFT_TYPE_F64);

    u64 minimum = u64(1) << (type == CRANELIFT_TYPE_F32 ? 23 : 52);
    u64 sign = u64(1) << (type == CRANELIFT_TYPE_F32 ? 31 : 63);
    u64 infinity = sign - minimum;
    u64 quiet = infinity + (minimum >> 1);

    type = (type == CRANELIFT_TYPE_F32 ? CRANELIFT_TYPE_I32 : CRANELIFT_TYPE_I64);
    CraneliftValue bits = cranelift_bitcast(ctx->builder, value, type);

    CraneliftValue result = u32(-1);
    switch (mask) {
    case MPF_FPCLASS_ZERO | MPF_FPCLASS_SUBNORMAL | MPF_FPCLASS_NORMAL:
        return cl_fpclass_range(ctx, bits, mask, 0, infinity - 1, result);
    case MPF_FPCLASS_NZERO | MPF_FPCLASS_NSUBNORMAL | MPF_FPCLASS_NNORMAL | MPF_FPCLASS_NINF:
    case MPF_FPCLASS_PZERO | MPF_FPCLASS_PSUBNORMAL | MPF_FPCLASS_PNORMAL | MPF_FPCLASS_PINF:
        return cl_fpclass_range(ctx, bits, mask, 0, infinity, result);
    }

    if ((mask & MPF_FPCLASS_NAN) == MPF_FPCLASS_NAN) {
        result = cl_fpclass_range(ctx, bits, MPF_FPCLASS_NAN, infinity + 1, sign - 1, result);
    } else {
        result = cl_fpclass_range(ctx, bits, mask & MPF_FPCLASS_SNAN, infinity + 1, quiet - 1, result);
        result = cl_fpclass_range(ctx, bits, mask & MPF_FPCLASS_QNAN, quiet, sign - 1, result);
    }

    result = cl_fpclass_range(ctx, bits, mask & MPF_FPCLASS_INF, infinity, infinity, result);
    result = cl_fpclass_range(ctx, bits, mask & MPF_FPCLASS_NORMAL, minimum, infinity - 1, result);
    result = cl_fpclass_range(ctx, bits, mask & MPF_FPCLASS_SUBNORMAL, 1, minimum - 1, result);
    return cl_fpclass_range(ctx, bits, mask & MPF_FPCLASS_ZERO, 0, 0, result);
}

static CraneliftValue cl_emit_fmaxnum(struct CLBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs)
{
    CraneliftValue lhs_nan = cranelift_fcmp_une(ctx->builder, lhs, lhs);
    CraneliftValue rhs_nan = cranelift_fcmp_une(ctx->builder, rhs, rhs);

    CraneliftValue result = cranelift_fmax(ctx->builder, lhs, rhs);
    result = cranelift_select(ctx->builder, lhs_nan, rhs, result);
    result = cranelift_select(ctx->builder, rhs_nan, lhs, result);

    return result;
}

static CraneliftValue cl_emit_fminnum(struct CLBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs)
{
    CraneliftValue lhs_nan = cranelift_fcmp_une(ctx->builder, lhs, lhs);
    CraneliftValue rhs_nan = cranelift_fcmp_une(ctx->builder, rhs, rhs);

    CraneliftValue result = cranelift_fmin(ctx->builder, lhs, rhs);
    result = cranelift_select(ctx->builder, lhs_nan, rhs, result);
    result = cranelift_select(ctx->builder, rhs_nan, lhs, result);

    return result;
}

static CraneliftValue cl_emit_fcmp_uno(struct CLBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs)
{
    CraneliftValue lhs_nan = cranelift_fcmp_une(ctx->builder, lhs, lhs);
    CraneliftValue rhs_nan = cranelift_fcmp_une(ctx->builder, rhs, rhs);
    return cranelift_bor(ctx->builder, lhs_nan, rhs_nan);
}

static CraneliftValue cl_emit_binary(struct CLBuilder *ctx, struct BinaryInst *inst)
{
    CraneliftValue lhs = cl_value(ctx, inst->lhs);
    CraneliftValue rhs = cl_value(ctx, inst->rhs);

    switch (inst->kind) {
    case MIR_INST_ATAN2: {
        CraneliftValue args[2] = {lhs, rhs};
        CraneliftValue result;
        cranelift_call(ctx->builder, ctx->module->module, cl_atan2_function(ctx->module, inst->lhs->type), args, 2,
                       &result);
        return result;
    }
    case MIR_INST_FADD:
        return cranelift_fadd(ctx->builder, lhs, rhs);
    case MIR_INST_FSUB:
        return cranelift_fsub(ctx->builder, lhs, rhs);
    case MIR_INST_FMUL:
        return cranelift_fmul(ctx->builder, lhs, rhs);
    case MIR_INST_FDIV:
        return cranelift_fdiv(ctx->builder, lhs, rhs);
    case MIR_INST_FMAXNUM:
        return cl_emit_fmaxnum(ctx, lhs, rhs);
    case MIR_INST_FMINNUM:
        return cl_emit_fminnum(ctx, lhs, rhs);
    case MIR_INST_FMAXIMUM:
        return cranelift_fmax(ctx->builder, lhs, rhs);
    case MIR_INST_FMINIMUM:
        return cranelift_fmin(ctx->builder, lhs, rhs);
    case MIR_INST_FCOPYSIGN:
        return cranelift_fcopysign(ctx->builder, lhs, rhs);
    case MIR_INST_IADD:
    case MIR_INST_IADD_NSW:
        return cranelift_iadd(ctx->builder, lhs, rhs);
    case MIR_INST_ISUB:
    case MIR_INST_ISUB_NUW:
    case MIR_INST_ISUB_NSW:
        return cranelift_isub(ctx->builder, lhs, rhs);
    case MIR_INST_IMUL:
    case MIR_INST_IMUL_NSW:
        return cranelift_imul(ctx->builder, lhs, rhs);
    case MIR_INST_SDIV:
    case MIR_INST_SDIV_EXACT:
        return cranelift_sdiv(ctx->builder, lhs, rhs);
    case MIR_INST_UDIV:
        return cranelift_udiv(ctx->builder, lhs, rhs);
    case MIR_INST_SREM:
        return cranelift_srem(ctx->builder, lhs, rhs);
    case MIR_INST_UREM:
        return cranelift_urem(ctx->builder, lhs, rhs);
    case MIR_INST_SMAX:
        return cranelift_smax(ctx->builder, lhs, rhs);
    case MIR_INST_SMIN:
        return cranelift_smin(ctx->builder, lhs, rhs);
    case MIR_INST_UMAX:
        return cranelift_umax(ctx->builder, lhs, rhs);
    case MIR_INST_UMIN:
        return cranelift_umin(ctx->builder, lhs, rhs);
    case MIR_INST_BAND:
        return cranelift_band(ctx->builder, lhs, rhs);
    case MIR_INST_BOR:
        return cranelift_bor(ctx->builder, lhs, rhs);
    case MIR_INST_BXOR:
        return cranelift_bxor(ctx->builder, lhs, rhs);
    case MIR_INST_ISHL:
        return cranelift_ishl(ctx->builder, lhs, rhs);
    case MIR_INST_USHR:
        return cranelift_ushr(ctx->builder, lhs, rhs);
    case MIR_INST_SSHR:
        return cranelift_sshr(ctx->builder, lhs, rhs);
    case MIR_INST_ROTL:
        return cranelift_rotl(ctx->builder, lhs, rhs);
    case MIR_INST_ROTR:
        return cranelift_rotr(ctx->builder, lhs, rhs);
    case MIR_INST_FCMP_OEQ:
        return cranelift_fcmp_eq(ctx->builder, lhs, rhs);
    case MIR_INST_FCMP_ONE:
        return cranelift_fcmp_ne(ctx->builder, lhs, rhs);
    case MIR_INST_FCMP_UNO:
        return cl_emit_fcmp_uno(ctx, lhs, rhs);
    case MIR_INST_FCMP_OGT:
        return cranelift_fcmp_gt(ctx->builder, lhs, rhs);
    case MIR_INST_FCMP_OGE:
        return cranelift_fcmp_ge(ctx->builder, lhs, rhs);
    case MIR_INST_FCMP_OLT:
        return cranelift_fcmp_lt(ctx->builder, lhs, rhs);
    case MIR_INST_FCMP_OLE:
        return cranelift_fcmp_le(ctx->builder, lhs, rhs);
    case MIR_INST_FCMP_UEQ:
        return cranelift_fcmp_ueq(ctx->builder, lhs, rhs);
    case MIR_INST_FCMP_UNE:
        return cranelift_fcmp_une(ctx->builder, lhs, rhs);
    case MIR_INST_FCMP_UGT:
        return cranelift_fcmp_ugt(ctx->builder, lhs, rhs);
    case MIR_INST_FCMP_UGE:
        return cranelift_fcmp_uge(ctx->builder, lhs, rhs);
    case MIR_INST_FCMP_ULT:
        return cranelift_fcmp_ult(ctx->builder, lhs, rhs);
    case MIR_INST_FCMP_ULE:
        return cranelift_fcmp_ule(ctx->builder, lhs, rhs);
    case MIR_INST_ICMP_EQ:
        return cranelift_icmp_eq(ctx->builder, lhs, rhs);
    case MIR_INST_ICMP_NE:
        return cranelift_icmp_ne(ctx->builder, lhs, rhs);
    case MIR_INST_ICMP_SGT:
        return cranelift_icmp_sgt(ctx->builder, lhs, rhs);
    case MIR_INST_ICMP_SGE:
        return cranelift_icmp_sge(ctx->builder, lhs, rhs);
    case MIR_INST_ICMP_SLT:
        return cranelift_icmp_slt(ctx->builder, lhs, rhs);
    case MIR_INST_ICMP_SLE:
        return cranelift_icmp_sle(ctx->builder, lhs, rhs);
    case MIR_INST_ICMP_UGT:
        return cranelift_icmp_ugt(ctx->builder, lhs, rhs);
    case MIR_INST_ICMP_UGE:
        return cranelift_icmp_uge(ctx->builder, lhs, rhs);
    case MIR_INST_ICMP_ULT:
        return cranelift_icmp_ult(ctx->builder, lhs, rhs);
    case MIR_INST_ICMP_ULE:
        return cranelift_icmp_ule(ctx->builder, lhs, rhs);
    default:
        unreachable();
    }
}

static CraneliftValue cl_emit_signed_bound(struct CLBuilder *ctx, struct MirType *type, u8 bits, CraneliftValue value)
{
    CraneliftValue negative = cranelift_icmp_slt_imm(ctx->builder, value, 0);

    CraneliftValue minimum = cl_emit_iconst(ctx, type, mpi_smin_new(bits));
    CraneliftValue maximum = cl_emit_iconst(ctx, type, mpi_smax_new(bits));
    return cranelift_select(ctx->builder, negative, minimum, maximum);
}

static CraneliftValue cl_emit_saturate(struct CLBuilder *ctx, struct BinaryInst *inst)
{
    CraneliftValue lhs = cl_value(ctx, inst->lhs);
    CraneliftValue rhs = cl_value(ctx, inst->rhs);

    struct MirType *type = inst->lhs->type;
    u8 bits = mir_type_sizeof(type) * 8;

    CraneliftValue result, overflow, saturated;
    switch (inst->kind) {
    case MIR_INST_SADD_SAT:
        result = cranelift_sadd_overflow(ctx->builder, lhs, rhs, &overflow);
        saturated = cl_emit_signed_bound(ctx, type, bits, lhs);
        break;
    case MIR_INST_UADD_SAT:
        result = cranelift_uadd_overflow(ctx->builder, lhs, rhs, &overflow);
        saturated = cl_emit_iconst(ctx, type, mpi_umax_new(bits));
        break;
    case MIR_INST_SSUB_SAT:
        result = cranelift_ssub_overflow(ctx->builder, lhs, rhs, &overflow);
        saturated = cl_emit_signed_bound(ctx, type, bits, lhs);
        break;
    case MIR_INST_USUB_SAT:
        result = cranelift_usub_overflow(ctx->builder, lhs, rhs, &overflow);
        saturated = cl_emit_iconst(ctx, type, mpi_umin_new(bits));
        break;
    default:
        unreachable();
    }

    return cranelift_select(ctx->builder, overflow, saturated, result);
}

static CraneliftValue cl_emit_overflow(struct CLBuilder *ctx, struct BinaryInst *inst)
{
    CraneliftValue lhs = cl_value(ctx, inst->lhs);
    CraneliftValue rhs = cl_value(ctx, inst->rhs);

    CraneliftValue result, overflow;
    switch (inst->kind) {
    case MIR_INST_SADD_OVERFLOW:
        result = cranelift_sadd_overflow(ctx->builder, lhs, rhs, &overflow);
        break;
    case MIR_INST_UADD_OVERFLOW:
        result = cranelift_uadd_overflow(ctx->builder, lhs, rhs, &overflow);
        break;
    case MIR_INST_SSUB_OVERFLOW:
        result = cranelift_ssub_overflow(ctx->builder, lhs, rhs, &overflow);
        break;
    case MIR_INST_USUB_OVERFLOW:
        result = cranelift_usub_overflow(ctx->builder, lhs, rhs, &overflow);
        break;
    case MIR_INST_SMUL_OVERFLOW:
        result = cranelift_smul_overflow(ctx->builder, lhs, rhs, &overflow);
        break;
    case MIR_INST_UMUL_OVERFLOW:
        result = cranelift_umul_overflow(ctx->builder, lhs, rhs, &overflow);
        break;
    default:
        unreachable();
    }

    struct MirType *result_type = inst->lhs->type;
    struct MirType *overflow_type = mir_type_i1();

    size_t result_alignment = mir_type_alignof(result_type);
    size_t overflow_alignment = mir_type_alignof(overflow_type);

    size_t alignment = max(result_alignment, overflow_alignment);
    size_t offset = ALIGN(mir_type_sizeof(result_type), overflow_alignment);
    size_t size = ALIGN(offset + mir_type_sizeof(overflow_type), alignment);

    CraneliftStackSlot slot = cranelift_create_stack_slot(ctx->builder, size, alignment);
    CraneliftValue dst = cranelift_stack_addr(ctx->builder, slot, 0);
    cranelift_store(ctx->builder, dst, result, 0, result_alignment);
    cranelift_store(ctx->builder, dst, overflow, offset, overflow_alignment);

    return dst;
}

static CraneliftValue cl_emit_ptr_to_int(struct CLBuilder *ctx, CraneliftValue value, CraneliftType type)
{
    if (type > CRANELIFT_TYPE_I64)
        return cranelift_uextend(ctx->builder, value, type);

    if (type < CRANELIFT_TYPE_I64)
        return cranelift_ireduce(ctx->builder, value, type);

    return value;
}

static CraneliftValue cl_emit_int_to_ptr(struct CLBuilder *ctx, CraneliftValue value)
{
    CraneliftType type = cranelift_typeof(ctx->builder, value);
    if (type < CRANELIFT_TYPE_I64)
        return cranelift_uextend(ctx->builder, value, CRANELIFT_TYPE_I64);

    if (type > CRANELIFT_TYPE_I64)
        return cranelift_ireduce(ctx->builder, value, CRANELIFT_TYPE_I64);

    return value;
}

static CraneliftValue cl_emit_cast(struct CLBuilder *ctx, struct CastInst *inst)
{
    CraneliftType type = cl_builtin_type(ctx->module, inst->type);
    CraneliftValue value = cl_value(ctx, inst->value);

    switch (inst->kind) {
    case MIR_INST_IREDUCE:
        return cranelift_ireduce(ctx->builder, value, type);
    case MIR_INST_SEXTEND:
        return cranelift_sextend(ctx->builder, value, type);
    case MIR_INST_UEXTEND:
        return cranelift_uextend(ctx->builder, value, type);
    case MIR_INST_SITOFP:
        return cranelift_fcvt_from_sint(ctx->builder, value, type);
    case MIR_INST_UITOFP:
        return cranelift_fcvt_from_uint(ctx->builder, value, type);
    case MIR_INST_FPTOSI:
        return cranelift_fcvt_to_sint(ctx->builder, value, type);
    case MIR_INST_FPTOUI:
        return cranelift_fcvt_to_uint(ctx->builder, value, type);
    case MIR_INST_FPEXT:
        return cranelift_fpromote(ctx->builder, value, type);
    case MIR_INST_FPTRUNC:
        return cranelift_fdemote(ctx->builder, value, type);
    case MIR_INST_BITCAST:
        return cranelift_bitcast(ctx->builder, value, type);
    case MIR_INST_PTRTOINT:
        return cl_emit_ptr_to_int(ctx, value, type);
    case MIR_INST_INTTOPTR:
        return cl_emit_int_to_ptr(ctx, value);
    default:
        unreachable();
    }
}

static void cl_emit_call(struct CLBuilder *ctx, struct CallInst *inst)
{
    struct MirSignature *signature = inst->signature;

    LIST_HEAD(return_tys);
    cl_type(ctx->module, &return_tys, signature->return_ty);

    size_t num_results = list_count_nodes(&return_tys);
    CraneliftValue *results = arena_bump(&ctx->arena, num_results * sizeof(CraneliftValue));

    struct MirFunction *function = nullptr;
    if (inst->callee->kind == MIR_VALUE_FUNCTION) {
        auto value = container_of(inst->callee, struct MirFunctionValue, value);
        function = value->function;
    }

    if (signature->variadic) {
        cl_call_variadic(ctx, signature, inst->callee, function, inst->args, results);
    } else {
        size_t num_values;
        CraneliftValue *values = cl_expand_values(ctx, inst->args, signature->num_params, &num_values);

        if (function != nullptr) {
            CraneliftFunction callee = ptr_entry_get(&ctx->module->functions, function);
            cranelift_call(ctx->builder, ctx->module->module, callee, values, num_values, results);
        } else {
            CraneliftValue callee = cl_value(ctx, inst->callee);
            struct CraneliftSignature *sig = call_signature_create(ctx->module, signature);
            cranelift_call_indirect(ctx->builder, sig, callee, values, num_values, results);
        }
    }

    if (signature->return_ty) {
        CraneliftValue value = cl_rebuild_values(ctx, signature->return_ty, results);
        ptr_entry_put(&ctx->arena, &ctx->values, &inst->inst, value);
    }
}

static CraneliftValue cl_emit_object_size(struct CLBuilder *ctx, struct ObjectSizeInst *inst)
{
    return cranelift_iconst(ctx->builder, CRANELIFT_TYPE_I64, inst->min ? 0 : -1);
}

static CraneliftValue cl_emit_select(struct CLBuilder *ctx, struct SelectInst *inst)
{
    return cranelift_select(ctx->builder, cl_value(ctx, inst->cond), cl_value(ctx, inst->true_value),
                            cl_value(ctx, inst->false_value));
}

static CraneliftValue cl_emit_ptrmask(struct CLBuilder *ctx, struct PtrMaskInst *inst)
{
    return cranelift_band(ctx->builder, cl_value(ctx, inst->ptr), cl_value(ctx, inst->mask));
}

static CraneliftValue cl_emit_fma(struct CLBuilder *ctx, struct FMulAddInst *inst)
{
    CraneliftValue value = cl_value(ctx, inst->lhs);
    CraneliftValue mul = cl_value(ctx, inst->mul);
    CraneliftValue add = cl_value(ctx, inst->add);
    return cranelift_fma(ctx->builder, value, mul, add);
}

static CraneliftValue cl_emit_fmuladd(struct CLBuilder *ctx, struct FMulAddInst *inst)
{
    CraneliftValue mul = cranelift_fmul(ctx->builder, cl_value(ctx, inst->lhs), cl_value(ctx, inst->mul));
    return cranelift_fadd(ctx->builder, mul, cl_value(ctx, inst->add));
}

static void cl_emit_inst(struct CLBuilder *ctx, struct MirInst *inst, struct MirInst **next)
{
    switch (inst->kind) {
    case MIR_INST_ALLOCA: {
        auto derived = container_of(inst, struct AllocaInst, inst);
        CraneliftValue value = cl_emit_alloca(ctx, derived);
        ptr_entry_put(&ctx->arena, &ctx->values, inst, value);
        break;
    }

    case MIR_INST_LOAD: {
        auto derived = container_of(inst, struct LoadInst, inst);
        CraneliftValue value = cl_emit_load(ctx, derived);
        ptr_entry_put(&ctx->arena, &ctx->values, inst, value);
        break;
    }

    case MIR_INST_FADD:
    case MIR_INST_FSUB:
    case MIR_INST_FMUL:
    case MIR_INST_FDIV:
    case MIR_INST_FMAXNUM:
    case MIR_INST_FMINNUM:
    case MIR_INST_FMAXIMUM:
    case MIR_INST_FMINIMUM:
    case MIR_INST_FCOPYSIGN:
    case MIR_INST_ATAN2:
    case MIR_INST_IADD:
    case MIR_INST_IADD_NSW:
    case MIR_INST_ISUB:
    case MIR_INST_ISUB_NUW:
    case MIR_INST_ISUB_NSW:
    case MIR_INST_IMUL:
    case MIR_INST_IMUL_NSW:
    case MIR_INST_SDIV:
    case MIR_INST_SDIV_EXACT:
    case MIR_INST_UDIV:
    case MIR_INST_SREM:
    case MIR_INST_UREM:
    case MIR_INST_SMAX:
    case MIR_INST_SMIN:
    case MIR_INST_UMAX:
    case MIR_INST_UMIN:
    case MIR_INST_BAND:
    case MIR_INST_BOR:
    case MIR_INST_BXOR:
    case MIR_INST_ISHL:
    case MIR_INST_USHR:
    case MIR_INST_SSHR:
    case MIR_INST_ROTL:
    case MIR_INST_ROTR:
    case MIR_INST_FCMP_OEQ:
    case MIR_INST_FCMP_ONE:
    case MIR_INST_FCMP_UNO:
    case MIR_INST_FCMP_OGT:
    case MIR_INST_FCMP_OGE:
    case MIR_INST_FCMP_OLT:
    case MIR_INST_FCMP_OLE:
    case MIR_INST_FCMP_UEQ:
    case MIR_INST_FCMP_UNE:
    case MIR_INST_FCMP_UGT:
    case MIR_INST_FCMP_UGE:
    case MIR_INST_FCMP_ULT:
    case MIR_INST_FCMP_ULE:
    case MIR_INST_ICMP_EQ:
    case MIR_INST_ICMP_NE:
    case MIR_INST_ICMP_SGT:
    case MIR_INST_ICMP_SGE:
    case MIR_INST_ICMP_SLT:
    case MIR_INST_ICMP_SLE:
    case MIR_INST_ICMP_UGT:
    case MIR_INST_ICMP_UGE:
    case MIR_INST_ICMP_ULT:
    case MIR_INST_ICMP_ULE: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        CraneliftValue value = cl_emit_binary(ctx, derived);
        ptr_entry_put(&ctx->arena, &ctx->values, inst, value);
        break;
    }

    case MIR_INST_ISFPCLASS: {
        auto derived = container_of(inst, struct IsFPClassInst, inst);
        CraneliftValue value = cl_emit_fpclass(ctx, derived);
        ptr_entry_put(&ctx->arena, &ctx->values, inst, value);
        break;
    }

    case MIR_INST_SADD_SAT:
    case MIR_INST_UADD_SAT:
    case MIR_INST_SSUB_SAT:
    case MIR_INST_USUB_SAT: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        CraneliftValue value = cl_emit_saturate(ctx, derived);
        ptr_entry_put(&ctx->arena, &ctx->values, inst, value);
        break;
    }

    case MIR_INST_CLMUL: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        CraneliftValue value = cl_emit_clmul(ctx, derived);
        ptr_entry_put(&ctx->arena, &ctx->values, inst, value);
        break;
    }

    case MIR_INST_PEXT: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        CraneliftValue value = cl_emit_pext(ctx, derived);
        ptr_entry_put(&ctx->arena, &ctx->values, inst, value);
        break;
    }

    case MIR_INST_PDEP: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        CraneliftValue value = cl_emit_pdep(ctx, derived);
        ptr_entry_put(&ctx->arena, &ctx->values, inst, value);
        break;
    }

    case MIR_INST_SADD_OVERFLOW:
    case MIR_INST_UADD_OVERFLOW:
    case MIR_INST_SSUB_OVERFLOW:
    case MIR_INST_USUB_OVERFLOW:
    case MIR_INST_SMUL_OVERFLOW:
    case MIR_INST_UMUL_OVERFLOW: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        CraneliftValue value = cl_emit_overflow(ctx, derived);
        ptr_entry_put(&ctx->arena, &ctx->values, inst, value);
        break;
    }

    case MIR_INST_FABS:
    case MIR_INST_CEIL:
    case MIR_INST_FLOOR:
    case MIR_INST_ACOS:
    case MIR_INST_ASIN:
    case MIR_INST_ATAN:
    case MIR_INST_COS:
    case MIR_INST_COSH:
    case MIR_INST_SIN:
    case MIR_INST_SINCOS:
    case MIR_INST_SINCOSPI:
    case MIR_INST_SINH:
    case MIR_INST_TAN:
    case MIR_INST_TANH:
    case MIR_INST_FNEG:
    case MIR_INST_INEG:
    case MIR_INST_INEG_NSW:
    case MIR_INST_BNOT:
    case MIR_INST_POPCNT:
    case MIR_INST_BSWAP:
    case MIR_INST_BITREV: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        CraneliftValue value = cl_emit_unary(ctx, derived);
        ptr_entry_put(&ctx->arena, &ctx->values, inst, value);
        break;
    }

    case MIR_INST_IABS: {
        auto derived = container_of(inst, struct IAbsInst, inst);
        CraneliftValue value = cranelift_iabs(ctx->builder, cl_value(ctx, derived->value));
        ptr_entry_put(&ctx->arena, &ctx->values, inst, value);
        break;
    }

    case MIR_INST_CLZ:
    case MIR_INST_CTZ: {
        auto derived = container_of(inst, struct CountZeroInst, inst);
        CraneliftValue value = cl_emit_count_zero(ctx, derived);
        ptr_entry_put(&ctx->arena, &ctx->values, inst, value);
        break;
    }

    case MIR_INST_FSHL: {
        auto derived = container_of(inst, struct FunnelShiftInst, inst);
        CraneliftValue value = cl_emit_fshl(ctx, derived);
        ptr_entry_put(&ctx->arena, &ctx->values, inst, value);
        break;
    }

    case MIR_INST_FSHR: {
        auto derived = container_of(inst, struct FunnelShiftInst, inst);
        CraneliftValue value = cl_emit_fshr(ctx, derived);
        ptr_entry_put(&ctx->arena, &ctx->values, inst, value);
        break;
    }

    case MIR_INST_IREDUCE:
    case MIR_INST_SEXTEND:
    case MIR_INST_UEXTEND:
    case MIR_INST_SITOFP:
    case MIR_INST_UITOFP:
    case MIR_INST_FPTOSI:
    case MIR_INST_FPTOUI:
    case MIR_INST_FPEXT:
    case MIR_INST_FPTRUNC:
    case MIR_INST_BITCAST:
    case MIR_INST_PTRTOINT:
    case MIR_INST_INTTOPTR: {
        auto derived = container_of(inst, struct CastInst, inst);
        CraneliftValue value = cl_emit_cast(ctx, derived);
        ptr_entry_put(&ctx->arena, &ctx->values, inst, value);
        break;
    }

    case MIR_INST_STORE: {
        auto derived = container_of(inst, struct StoreInst, inst);
        cl_emit_store(ctx, derived);
        break;
    }

    case MIR_INST_BR: {
        auto derived = container_of(inst, struct BrInst, inst);
        cl_emit_br(ctx, derived);
        break;
    }

    case MIR_INST_BRIF: {
        auto derived = container_of(inst, struct BrIfInst, inst);
        cl_emit_brif(ctx, derived);
        break;
    }

    case MIR_INST_SWITCH: {
        auto derived = container_of(inst, struct SwitchInst, inst);
        cl_emit_switch(ctx, derived);
        break;
    }

    case MIR_INST_PHI:
        break;

    case MIR_INST_RET: {
        auto derived = container_of(inst, struct RetInst, inst);
        cl_emit_ret(ctx, derived);
        break;
    }

    case MIR_INST_FENCE:
        cranelift_fence(ctx->builder);
        break;

    case MIR_INST_UNREACHABLE:
        cranelift_trap(ctx->builder);
        break;

    case MIR_INST_ASSUME:
    case MIR_INST_ASSUME_ALIGNED:
    case MIR_INST_ASSUME_SEPARATE_STORAGE:
        break;

    case MIR_INST_MEMCPY: {
        auto derived = container_of(inst, struct MemCpyInst, inst);
        cl_emit_memcpy(ctx, derived);
        break;
    }

    case MIR_INST_MEMMOVE: {
        auto derived = container_of(inst, struct MemCpyInst, inst);
        cl_emit_memmove(ctx, derived);
        break;
    }

    case MIR_INST_MEMSET: {
        auto derived = container_of(inst, struct MemSetInst, inst);
        cl_emit_memset(ctx, derived);
        break;
    }

    case MIR_INST_VA_START: {
        auto derived = container_of(inst, struct VAInst, inst);
        cl_emit_va_start(ctx, derived->ptr);
        break;
    }

    case MIR_INST_VA_END:
        break;

    case MIR_INST_VA_COPY: {
        auto derived = container_of(inst, struct VACopyInst, inst);
        *next = mir_transform_va_copy(&ctx->mir_builder, derived);
        break;
    }

    case MIR_INST_VA_ARG: {
        auto derived = container_of(inst, struct VAArgInst, inst);
        *next = mir_transform_va_arg(&ctx->mir_builder, derived);
        break;
    }

    case MIR_INST_GETELEMENTPTR:
    case MIR_INST_GETELEMENTPTR_NUW: {
        auto derived = container_of(inst, struct GetElementPtrInst, inst);
        CraneliftValue value = cl_emit_getelementptr(ctx, derived);
        ptr_entry_put(&ctx->arena, &ctx->values, inst, value);
        break;
    }

    case MIR_INST_EXTRACTVALUE: {
        auto derived = container_of(inst, struct ExtractValueInst, inst);
        CraneliftValue value = cl_emit_extractvalue(ctx, derived);
        ptr_entry_put(&ctx->arena, &ctx->values, inst, value);
        break;
    }

    case MIR_INST_INSERTVALUE: {
        auto derived = container_of(inst, struct InsertValueInst, inst);
        CraneliftValue value = cl_emit_insertvalue(ctx, derived);
        ptr_entry_put(&ctx->arena, &ctx->values, inst, value);
        break;
    }

    case MIR_INST_PTRMASK: {
        auto derived = container_of(inst, struct PtrMaskInst, inst);
        CraneliftValue value = cl_emit_ptrmask(ctx, derived);
        ptr_entry_put(&ctx->arena, &ctx->values, inst, value);
        break;
    }

    case MIR_INST_CALL: {
        auto derived = container_of(inst, struct CallInst, inst);
        cl_emit_call(ctx, derived);
        break;
    }

    case MIR_INST_OBJECT_SIZE: {
        auto derived = container_of(inst, struct ObjectSizeInst, inst);
        CraneliftValue value = cl_emit_object_size(ctx, derived);
        ptr_entry_put(&ctx->arena, &ctx->values, inst, value);
        break;
    }

    case MIR_INST_IS_CONSTANT: {
        CraneliftValue value = cranelift_iconst(ctx->builder, CRANELIFT_TYPE_I8, 0);
        ptr_entry_put(&ctx->arena, &ctx->values, inst, value);
        break;
    }

    case MIR_INST_SELECT: {
        auto derived = container_of(inst, struct SelectInst, inst);
        CraneliftValue value = cl_emit_select(ctx, derived);
        ptr_entry_put(&ctx->arena, &ctx->values, inst, value);
        break;
    }

    case MIR_INST_FMA: {
        auto derived = container_of(inst, struct FMulAddInst, inst);
        CraneliftValue value = cl_emit_fma(ctx, derived);
        ptr_entry_put(&ctx->arena, &ctx->values, inst, value);
        break;
    }

    case MIR_INST_FMULADD: {
        auto derived = container_of(inst, struct FMulAddInst, inst);
        CraneliftValue value = cl_emit_fmuladd(ctx, derived);
        ptr_entry_put(&ctx->arena, &ctx->values, inst, value);
        break;
    }
    }
}

static CraneliftValue cl_rebuild_param(struct CLBuilder *ctx, struct MirType *type, CraneliftBlock block, size_t *index)
{
    if (!mir_type_is_aggregate(type))
        return cranelift_block_param(ctx->builder, block, (*index)++);

    LIST_HEAD(types);
    cl_type(ctx->module, &types, type);

    size_t count = list_count_nodes(&types);
    CraneliftValue *values = arena_bump(&ctx->arena, count * sizeof(CraneliftValue));

    for (size_t i = 0; i < count; i++) {
        values[i] = cranelift_block_param(ctx->builder, block, (*index)++);
    }

    return cl_rebuild_values(ctx, type, values);
}

static void cl_function_params(struct CLBuilder *ctx, struct MirBlock *entry)
{
    struct MirSignature *sig = ctx->function->signature;
    CraneliftBlock block = ptr_entry_get(&ctx->blocks, entry);

    size_t index = 0;
    auto param = list_first_entry_or_null(&ctx->function->params, struct MirParamValue, node);

    struct MirSignatureParam *it;
    list_for_each_entry (it, &sig->params, node) {
        CraneliftValue value;
        if (it->param == MIR_PARAM_NONE) {
            value = cl_rebuild_param(ctx, it->type, block, &index);
        } else {
            value = cranelift_block_param(ctx->builder, block, index++);
        }

        ptr_entry_put(&ctx->arena, &ctx->values, param, value);
        param = list_next_entry(param, node);
    }
}

static void cl_block_params(struct CLBuilder *ctx, struct MirBlock *block)
{
    struct MirBlock *entry = list_first_entry(&ctx->function->blocks, struct MirBlock, node);
    if (block == entry) {
        cl_function_params(ctx, block);
        return;
    }

    size_t index = 0;
    CraneliftBlock cranelift_block = ptr_entry_get(&ctx->blocks, block);

    struct MirInst *it;
    list_for_each_entry (it, &block->insts, node) {
        if (it->kind != MIR_INST_PHI)
            break;

        auto phi = container_of(it, struct PhiInst, inst);
        CraneliftValue value = cl_rebuild_param(ctx, phi->type, cranelift_block, &index);
        ptr_entry_put(&ctx->arena, &ctx->values, it, value);
    }
}

static CraneliftBlock cl_block(struct CLBuilder *ctx, struct MirBlock *block)
{
    uintptr_t found;
    if (ptr_entry_lookup(&ctx->blocks, block, &found))
        return found;

    CraneliftBlock new = cranelift_create_block(ctx->builder);
    ptr_entry_put(&ctx->arena, &ctx->blocks, block, new);

    struct MirBlock *entry = list_first_entry(&ctx->function->blocks, struct MirBlock, node);
    if (block == entry) {
        cranelift_append_block_function_params(ctx->builder, new);
        return new;
    }

    struct MirInst *inst;
    list_for_each_entry (inst, &block->insts, node) {
        if (inst->kind != MIR_INST_PHI)
            break;

        auto phi = container_of(inst, struct PhiInst, inst);

        LIST_HEAD(types);
        cl_type(ctx->module, &types, phi->type);

        struct CLType *it;
        list_for_each_entry (it, &types, node) {
            cranelift_append_block_param(ctx->builder, new, it->type);
        }
    }

    return new;
}

static inline enum CraneliftLinkage cl_linkage(enum MirLinkageKind linkage)
{
    switch (linkage) {
    case MIR_LINKAGE_LOCAL:
        return CRANELIFT_LINKAGE_LOCAL;
    case MIR_LINKAGE_IMPORT:
        return CRANELIFT_LINKAGE_IMPORT;
    case MIR_LINKAGE_EXPORT:
        return CRANELIFT_LINKAGE_EXPORT;
    default:
        unreachable();
    }
}

static const char *cl_global_name(struct CLModule *ctx, struct MirGlobal *global)
{
    size_t count = 0;
    if (global->linkage != MIR_LINKAGE_LOCAL)
        return global->name;

    struct MirGlobal *it;
    list_for_each_entry (it, &ctx->mir_module->globals, node) {
        if (it == global)
            break;

        if (!strcmp(it->name, global->name))
            count++;
    }

    if (count == 0)
        return global->name;

    return fcc_aprintf(&ctx->arena, "%s.%zu", global->name, count);
}

static void cl_declare_globals(struct CLModule *ctx)
{
    struct MirGlobal *it;
    list_for_each_entry (it, &ctx->mir_module->globals, node) {
        CraneliftLinkage linkage = cl_linkage(it->linkage);
        const char *name = cl_global_name(ctx, it);
        CraneliftGlobal global = cranelift_declare_global(ctx->module, name, linkage, it->constant, !it->mangling);
        ptr_entry_put(&ctx->arena, &ctx->globals, it, global);
    }
}

static void cl_emit_globals(struct CLModule *ctx)
{
    struct MirGlobal *it;
    list_for_each_entry (it, &ctx->mir_module->globals, node) {
        if (it->init) {
            CraneliftGlobal global = ptr_entry_get(&ctx->globals, it);
            size_t size = mir_type_sizeof(it->type);
            struct CraneliftData *data = cranelift_data_create(size, it->alignment);
            cl_const(ctx, data, 0, it->init);
            cranelift_global_init(ctx->module, global, data);
        }
    }
}

static void cl_declare_functions(struct CLModule *ctx)
{
    struct MirFunction *fn;
    list_for_each_entry (fn, &ctx->mir_module->functions, node) {
        CraneliftLinkage linkage = cl_linkage(fn->linkage);
        struct CraneliftSignature *sig = function_signature_create(ctx, fn->signature);
        CraneliftFunction value = cranelift_declare_function(ctx->module, sig, fn->name, linkage, !fn->mangling);
        ptr_entry_put(&ctx->arena, &ctx->functions, fn, value);
    }
}

static void cl_emit_functions(struct CLModule *ctx)
{
    struct MirFunction *fn;
    list_for_each_entry (fn, &ctx->mir_module->functions, node) {
        if (list_empty(&fn->blocks))
            continue;

        struct CLBuilder builder;
        cl_builder_init(&builder, ctx, fn);

        struct MirBlock *block;
        list_for_each_entry (block, &fn->blocks, node) {
            cl_builder_append(&builder, block);

            struct MirInst *inst, *next;
            list_for_each_entry_safe (inst, next, &block->insts, node) {
                cl_emit_inst(&builder, inst, &next);
            }
        }

        cl_builder_dispose(&builder);
    }
}

void cranelift_emit_impl(struct MirModule *ctx, struct driver *driver, const char *path)
{
    struct CLModule cl;
    cl_module_init(&cl, ctx, driver);

    cl_declare_globals(&cl);
    cl_declare_functions(&cl);
    cl_emit_globals(&cl);
    cl_emit_functions(&cl);

    if (driver->asm_only)
        cranelift_write_ir(cl.module, path);
    else
        cranelift_write_obj(cl.module, path);

    cl_module_dispose(&cl);
}
