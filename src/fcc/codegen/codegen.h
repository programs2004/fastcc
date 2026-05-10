#ifndef CODEGEN_H
#define CODEGEN_H

#include "ast_decl.h"
#include "ast_expr.h"
#include "ast_type.h"
#include "ir.h"

struct codegen {
    struct arena arena;
    struct target *target;
    struct break_ctx *brk;
    struct ASTContext *ast;

    struct ir_module *module;
    struct ir_builder *builder;

    struct ir_value *fn_return;
    struct ir_block *fn_return_block;

    struct rb_root types;
    struct rb_root blocks;
    struct rb_root consts;
    struct rb_root values;
    struct rb_root globals;
    struct rb_root functions;
};

void codegen_init(struct codegen *ctx, struct ASTContext *ast, struct ir_module *module);

struct break_ctx {
    enum break_kind {
        BREAK_LOOP,
        BREAK_SWITCH,
    } kind;

    struct break_ctx *prev;
    struct ir_block *bb_break;
};

struct loop_ctx {
    union {
        struct break_ctx;
        struct break_ctx brk;
    };

    struct ir_block *bb_continue;
};

void loop_push(struct codegen *ctx, struct loop_ctx *loop, struct ir_block *bb_break, struct ir_block *bb_continue);

struct switch_ctx {
    union {
        struct break_ctx;
        struct break_ctx brk;
    };

    bool has_default;
    size_t bb_offset;
    struct ir_block **bb_cases;
    struct ir_block *bb_default;
};

void switch_push(struct codegen *ctx, struct switch_ctx *sw, struct ir_block *bb_break, struct ir_block *bb_default,
                 struct ir_block *bb_cases[]);

void break_pop(struct codegen *ctx);

struct ir_value *codegen_alloca(struct codegen *ctx, struct QualType *type);

struct ir_value *codegen_load(struct codegen *ctx, struct QualType *type, struct ir_value *addr);

void codegen_store(struct codegen *ctx, struct QualType *type, struct ir_value *dst, struct ir_value *value);

enum abi_type_kind {
    ABI_TYPE_COERCE,
    ABI_TYPE_DIRECT,
    ABI_TYPE_INDIRECT,
};

struct abi_type {
    enum abi_type_kind kind;
    bool noundef;
    struct ir_type *type;
    struct ir_type *byval;
    enum ir_extend_kind extend;
};

struct abi_registers {
    bool gp_first;
    size_t num_gp;
    size_t num_fp;
};

void codegen_classify_return(struct codegen *ctx, struct QualType *type, struct abi_type *abi);

void codegen_classify_argument(struct codegen *ctx, struct QualType *type, struct abi_type *abi);

void codegen_classify_registers(struct codegen *ctx, struct QualType *type, struct abi_registers *abi);

void codegen_return(struct codegen *ctx, struct QualType *return_ty, struct ir_value *slot);

struct ir_value *codegen_argument_store(struct codegen *ctx, struct QualType *type, struct ir_value *value);

struct ir_signature *codegen_function_signature(struct codegen *ctx, struct FunctionProtoType *proto_ty);

struct ir_value *codegen_call(struct codegen *ctx, struct CallExpr *expr);

void codegen_call_aggregate(struct codegen *ctx, struct CallExpr *expr, struct ir_value *dst);

struct ir_type *codegen_get_type(struct codegen *ctx, struct Decl *key);

void codegen_put_type(struct codegen *ctx, struct Decl *key, struct ir_type *addr);

struct ir_block *codegen_get_block(struct codegen *ctx, struct Decl *key);

void codegen_put_block(struct codegen *ctx, struct Decl *key, struct ir_block *addr);

struct ir_const *codegen_get_const(struct codegen *ctx, struct Decl *key);

void codegen_put_const(struct codegen *ctx, struct Decl *key, struct ir_const *cnst);

struct ir_value *codegen_get_value(struct codegen *ctx, struct Decl *key);

void codegen_put_value(struct codegen *ctx, struct Decl *key, struct ir_value *addr);

struct ir_global *codegen_get_global(struct codegen *ctx, struct Decl *key);

void codegen_put_global(struct codegen *ctx, struct Decl *key, struct ir_global *addr);

struct ir_function *codegen_get_function(struct codegen *ctx, struct Decl *key);

void codegen_put_function(struct codegen *ctx, struct Decl *key, struct ir_function *addr);

void codegen_translation_unit(struct codegen *ctx, struct TranslationUnitDecl *unit);

#endif
