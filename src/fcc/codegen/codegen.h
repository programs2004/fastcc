#ifndef CODEGEN_H
#define CODEGEN_H

#include "ast_decl.h"
#include "ast_expr.h"
#include "hir.h"

#include "linux/hashtable.h"

struct codegen {
    struct arena arena;
    struct target *target;
    struct break_ctx *brk;
    struct ASTContext *ast;

    struct HirModule *module;
    struct HirBuilder builder;
    struct FunctionDecl *fn_decl;

    struct list_head deferred;

    DECLARE_HASHTABLE(types, 10);
    DECLARE_HASHTABLE(blocks, 10);
    DECLARE_HASHTABLE(values, 12);
    DECLARE_HASHTABLE(globals, 10);
    DECLARE_HASHTABLE(strings, 12);
    DECLARE_HASHTABLE(functions, 12);
};

void codegen_init(struct codegen *ctx, struct ASTContext *ast, struct HirModule *module);

void codegen_store_scalar(struct codegen *ctx, struct HirValue *addr, struct HirValue *value);

struct LValue {
    struct HirValue *addr;
    struct HirValue *index;
    struct BitFieldInfo *bitfield;
};

static inline struct LValue lvalue_new(struct HirValue *addr, struct BitFieldInfo *bitfield)
{
    return (struct LValue){.addr = addr, .bitfield = bitfield};
}

static inline struct LValue lvalue_vector_element(struct HirValue *addr, struct HirValue *index)
{
    return (struct LValue){.addr = addr, .index = index};
}

struct HirValue *lvalue_load(struct codegen *ctx, struct LValue lvalue);

struct HirValue *lvalue_store(struct codegen *ctx, struct LValue lvalue, struct HirValue *value);

struct AggValueSlot {
    bool zeroed;
    bool potentially_aliased;
    struct HirValue *addr;
};

void value_slot_init(struct AggValueSlot *slot, struct HirValue *addr, bool aliased);

void value_slot_ignore(struct AggValueSlot *slot);

void value_slot_ensure(struct codegen *ctx, struct Expr *expr, struct AggValueSlot *slot);

void codegen_zero_init(struct codegen *ctx, struct LValue dst);

struct break_ctx {
    enum break_kind {
        BREAK_LOOP,
        BREAK_SWITCH,
    } kind;

    struct break_ctx *prev;
    struct HirBlock *bb_break;
};

struct loop_ctx {
    union {
        struct break_ctx;
        struct break_ctx brk;
    };

    struct HirBlock *bb_continue;
};

void loop_push(struct codegen *ctx, struct loop_ctx *loop, struct HirBlock *bb_break, struct HirBlock *bb_continue);

struct switch_ctx {
    union {
        struct break_ctx;
        struct break_ctx brk;
    };

    struct CaseStmt *entry;
    struct HirSwitchInst *inst;
    struct HirBlock *bb_case;
    struct HirBlock *bb_default;
};

void switch_push(struct codegen *ctx, struct switch_ctx *sw, struct HirBlock *bb_break, struct HirBlock *bb_default,
                 struct HirSwitchInst *inst);

void break_pop(struct codegen *ctx);

struct LValue codegen_member(struct codegen *ctx, struct ValueDecl *decl, struct HirValue *ptr);

struct HirValue *codegen_call(struct codegen *ctx, struct CallExpr *expr);

struct HirType *codegen_get_type(struct codegen *ctx, struct RecordDecl *key);

void codegen_put_type(struct codegen *ctx, struct RecordDecl *key, struct HirType *type);

struct HirBlock *codegen_get_block(struct codegen *ctx, struct Decl *key);

void codegen_put_block(struct codegen *ctx, struct Decl *key, struct HirBlock *addr);

struct HirValue *codegen_get_value(struct codegen *ctx, struct Decl *key);

void codegen_put_value(struct codegen *ctx, struct Decl *key, struct HirValue *addr);

struct HirGlobal *codegen_get_global(struct codegen *ctx, struct Decl *key);

void codegen_put_global(struct codegen *ctx, struct Decl *key, struct HirGlobal *addr);

struct HirFunction *codegen_get_function(struct codegen *ctx, const char *name);

void codegen_put_function(struct codegen *ctx, const char *name, struct HirFunction *function);

struct FunctionEmit {
    struct FunctionDecl *decl;
    struct list_head node;
};

void codegen_put_deferred(struct codegen *ctx, struct FunctionDecl *decl);

void codegen_del_deferred(struct codegen *ctx, struct FunctionDecl *decl);

void codegen_translation_unit(struct codegen *ctx, struct TranslationUnitDecl *unit);

#endif
