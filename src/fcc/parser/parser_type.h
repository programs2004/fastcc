#ifndef PARSER_TYPE
#define PARSER_TYPE

#include "ast_type.h"
#include "parser.h"

struct declspec {
    enum typespec {
        TS_None = 0,
        TS_Void = 1 << 0,
        TS_Bool = 1 << 1,
        TS_Char = 1 << 2,
        TS_Signed = 1 << 3,
        TS_Unsigned = 1 << 4,
        TS_Short = 1 << 5,
        TS_Long = 1 << 6,
        TS_LongLong = 1 << 7,
        TS_Int = 1 << 8,
        TS_Int128 = 1 << 9,
        TS_Float = 1 << 10,
        TS_Double = 1 << 11,
        TS_Float16 = 1 << 12,
        TS_Float128 = 1 << 13,
        TS_Complex = 1 << 14,
    } specs;
    enum typequal quals;

    bool is_invalid;
    struct SrcLoc Loc;
    struct list_head attrs;
    struct QualType *type;
    struct Decl *tag_decl;
};

void declspec_init(struct declspec *ctx, struct SrcLoc Loc);

bool declspec_empty(struct declspec *spec);

struct declarator {
    bool is_param;
    const char *symbol;
    struct SrcLoc Loc;
    struct declspec *spec;
    struct list_head attrs;
    struct list_head tails;
};

void declarator_init(struct declarator *ctx, struct declspec *spec, struct list_head *attrs, bool is_param);

void declarator_set_symbol(struct declarator *ctx, struct SrcLoc Loc, const char *symbol);

struct decltail {
    enum TailClass {
        ArrayTail,
        ParenTail,
        PointerTail,
        FunctionTail,
    } kind;

    struct list_head node;
};

struct pointer_tail {
    enum typequal Quals;
    union {
        struct decltail;
        struct decltail tail;
    };
};

struct decltail *GetPointerTail(struct parser *ctx, enum typequal quals);

struct paren_tail {
    union {
        struct decltail;
        struct decltail tail;
    };
};

struct decltail *GetParenTail(struct parser *ctx);

struct array_tail {
    union {
        struct decltail;
        struct decltail tail;
    };

    bool is_star;
    bool is_invalid;
    enum typequal qual;
    struct SrcLoc Loc;
    struct Expr *size;
};

struct decltail *GetArrayTail(struct parser *ctx, struct SrcLoc Loc, struct Expr *size, enum typequal qual,
                              bool is_star, bool is_invalid);

struct function_tail {
    union {
        struct decltail;
        struct decltail tail;
    };

    bool is_vararg;
    struct list_head params;
};

struct decltail *GetFunctionTail(struct parser *ctx, struct list_head *params, bool is_vararg);

static inline bool type_invalid(struct QualType *type)
{
    return !type;
}

struct QualType *type_from_declspec(struct parser *ctx, struct declspec *spec);

struct QualType *type_from_declarator(struct parser *ctx, struct declarator *decl);

bool is_attribute_specifier(struct parser *ctx);

bool is_declspec(struct parser *ctx);

bool is_storage_specifier(struct parser *ctx);

bool is_type_name(struct parser *ctx);

void parse_alignment_specifier(struct parser *ctx, struct list_head *attrs);

struct QualType *parse_enum_specifier(struct parser *ctx, struct declspec *spec);

struct QualType *parse_record_specifier(struct parser *ctx, struct declspec *spec);

struct QualType *parse_storage_specifiers(struct parser *ctx);

struct QualType *parse_type_name(struct parser *ctx);

struct QualType *parse_typeof_specifier(struct parser *ctx);

void parse_attribute_specifiers_opt(struct parser *ctx, struct list_head *attrs);

void parse_attribute_specifier(struct parser *ctx, struct list_head *attrs);

void parse_gnu_attribute_specifier(struct parser *ctx, struct list_head *attrs);

void parse_balanced_token(struct parser *ctx);

void parse_balanced_tokens(struct parser *ctx);

void parse_declspecs(struct parser *ctx, struct declspec *spec);

void parse_primary_specifier(struct parser *ctx, struct declspec *spec);

void parse_spec_qual(struct parser *ctx, struct declspec *spec);

void parse_spec_quals(struct parser *ctx, struct declspec *spec);

void parse_storage_specifier(struct parser *ctx, struct declspec *spec);

void parse_type_qualifier(struct parser *ctx, enum typequal *TQ);

void parse_type_qualifiers_opt(struct parser *ctx, enum typequal *TQ);

#endif
