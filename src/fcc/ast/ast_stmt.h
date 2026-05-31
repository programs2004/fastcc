#ifndef AST_STMT_H
#define AST_STMT_H

#include "ast_decl.h"

struct Stmt {
    enum StmtClass {
        AttributedStmt,
        BreakStmt,
        CompoundStmt,
        ContinueStmt,
        DeclStmt,
        DoStmt,
        ExprStmt,
        ForStmt,
        GotoStmt,
        IfStmt,
        LabelStmt,
        NullStmt,
        ReturnStmt,
        CaseStmt,
        DefaultStmt,
        SwitchStmt,
        WhileStmt,
    } kind;

    struct SrcLoc Loc;
    struct list_head node;
};

struct AttributedStmt {
    union {
        struct Stmt;
        struct Stmt stmt;
    };

    struct Stmt *Sub;
    struct list_head attrs;
};

struct Stmt *CreateAttributedStmt(struct ASTContext *ctx, struct SrcLoc Loc, struct Stmt *Sub, struct list_head *attrs);

struct JumpContext {
    bool scope_break;
    bool scope_continue;
};

struct BreakStmt {
    union {
        struct Stmt;
        struct Stmt stmt;
    };
};

struct Stmt *CreateBreakStmt(struct ASTContext *ctx, struct JumpContext *scope, struct SrcLoc Loc);

struct CompoundStmt {
    union {
        struct Stmt;
        struct Stmt stmt;
    };

    struct list_head stmts;
};

struct Stmt *CreateCompoundStmt(struct ASTContext *ctx, struct SrcLoc Loc, struct list_head *stmts);

struct ContinueStmt {
    union {
        struct Stmt;
        struct Stmt stmt;
    };
};

struct Stmt *CreateContinueStmt(struct ASTContext *ctx, struct JumpContext *scope, struct SrcLoc Loc);

struct DeclStmt {
    union {
        struct Stmt;
        struct Stmt stmt;
    };

    struct DeclGroup *decls;
};

struct Stmt *CreateDeclStmt(struct ASTContext *ctx, struct SrcLoc Loc, struct DeclGroup *decls);

struct DoStmt {
    union {
        struct Stmt;
        struct Stmt stmt;
    };

    struct Expr *cond;
    struct Stmt *body;
};

struct Stmt *CreateDoStmt(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *cond, struct Stmt *body);

struct ExprStmt {
    union {
        struct Stmt;
        struct Stmt stmt;
    };

    struct Expr *expr;
};

struct Stmt *CreateExprStmt(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *expr);

struct ForStmt {
    union {
        struct Stmt;
        struct Stmt stmt;
    };

    struct Stmt *init;
    struct Expr *cond;
    struct Expr *iter;
    struct Stmt *body;
};

struct Stmt *CreateForStmt(struct ASTContext *ctx, struct SrcLoc Loc, struct Stmt *init, struct Expr *cond,
                           struct Expr *iter, struct Stmt *body);

struct GotoStmt {
    union {
        struct Stmt;
        struct Stmt stmt;
    };

    struct LabelDecl *target_decl;
};

struct Stmt *CreateGotoStmt(struct ASTContext *ctx, struct SrcLoc Loc, struct LabelDecl *label);

struct IfStmt {
    union {
        struct Stmt;
        struct Stmt stmt;
    };

    struct Expr *cond;
    struct Stmt *then_stmt;
    struct Stmt *else_stmt;
};

struct Stmt *CreateIfStmt(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *cond, struct Stmt *then_stmt,
                          struct Stmt *else_stmt);

struct LabelStmt {
    union {
        struct Stmt;
        struct Stmt stmt;
    };

    struct LabelDecl *decl;
    struct Stmt *Sub;
};

struct Stmt *CreateLabelStmt(struct ASTContext *ctx, struct SrcLoc Loc, struct LabelDecl *decl, struct Stmt *Sub);

struct NullStmt {
    union {
        struct Stmt;
        struct Stmt stmt;
    };
};

struct Stmt *CreateNullStmt(struct ASTContext *ctx, struct SrcLoc Loc);

struct ReturnStmt {
    union {
        struct Stmt;
        struct Stmt stmt;
    };

    struct Expr *result;
    struct VarDecl *nrvo;
};

struct Stmt *CreateReturnStmt(struct ASTContext *ctx, struct FunctionDecl *fn_decl, struct SrcLoc Loc,
                              struct Expr *result);

struct SwitchContext {
    bool exist_default;
    struct QualType *ty_cond;
    struct list_head cases;
};

struct SwitchContext *CreateSwitchContext(struct ASTContext *ctx, struct QualType *ty_cond);

struct SwitchStmt {
    union {
        struct Stmt;
        struct Stmt stmt;
    };

    struct Expr *cond;
    struct Stmt *body;
    struct SwitchContext *scope;
};

struct Stmt *CreateSwitchStmt(struct ASTContext *ctx, struct SwitchContext *scope, struct SrcLoc Loc, struct Expr *cond,
                              struct Stmt *body);

struct CaseStmt {
    union {
        struct Stmt;
        struct Stmt stmt;
    };

    struct Expr *Cond;
    struct APInt *Cond_v;
    struct Stmt *Sub;
    struct list_head sw_node;
};

struct Stmt *CreateCaseStmt(struct ASTContext *ctx, struct SwitchContext *scope, struct SrcLoc Loc, struct Expr *LHS);

static inline void UpdateCaseStmt(struct CaseStmt *stmt, struct Stmt *Sub)
{
    stmt->Sub = Sub;
}

struct DefaultStmt {
    union {
        struct Stmt;
        struct Stmt stmt;
    };

    struct Stmt *Sub;
};

struct Stmt *CreateDefaultStmt(struct ASTContext *ctx, struct SwitchContext *scope, struct SrcLoc Loc);

static inline void UpdateDefaultStmt(struct DefaultStmt *stmt, struct Stmt *Sub)
{
    stmt->Sub = Sub;
}

struct WhileStmt {
    union {
        struct Stmt;
        struct Stmt stmt;
    };

    struct Expr *cond;
    struct Stmt *body;
};

struct Stmt *CreateWhileStmt(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *cond, struct Stmt *body);

#endif
