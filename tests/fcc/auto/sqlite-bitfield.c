// RUN: %cc -std=c23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.fcc.ll %s
// RUN: clang -std=c23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.clang.ll %s
// RUN: llvm-diff %t.aarch64-linux.fcc.ll %t.aarch64-linux.clang.ll
// RUN: %cc -std=c23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.fcc.ll %s
// RUN: clang -std=c23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.clang.ll %s
// RUN: llvm-diff %t.aarch64-darwin.fcc.ll %t.aarch64-darwin.clang.ll
// RUN: %cc -std=c23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.fcc.ll %s
// RUN: clang -std=c23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.clang.ll %s
// RUN: llvm-diff %t.x86_64-linux.fcc.ll %t.x86_64-linux.clang.ll
// RUN: %cc -std=c23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.fcc.ll %s
// RUN: clang -std=c23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.clang.ll %s
// RUN: llvm-diff %t.x86_64-darwin.fcc.ll %t.x86_64-darwin.clang.ll

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef unsigned Bool;
typedef unsigned bft;
typedef u64 Bitmask;

struct SqliteColumn {
    char *zCnName;
    unsigned notNull : 4;
    unsigned eCType : 4;
    char affinity;
    u8 szEst;
    u8 hName;
    u16 iDflt;
    u16 colFlags;
};

struct SqliteExprListItem {
    void *pExpr;
    char *zEName;
    struct {
        u8 sortFlags;
        unsigned eEName : 2;
        unsigned done : 1;
        unsigned reusable : 1;
        unsigned bSorterRef : 1;
        unsigned bNulls : 1;
        unsigned bUsed : 1;
        unsigned bUsingTerm : 1;
        unsigned bNoExpand : 1;
    } fg;
    union {
        struct {
            u16 iOrderByCol;
            u16 iAlias;
        } x;
        int iConstExprReg;
    } u;
};

struct SqliteSrcItem {
    char *zName;
    char *zAlias;
    void *pSTab;
    struct {
        u8 jointype;
        unsigned notIndexed : 1;
        unsigned isIndexedBy : 1;
        unsigned isSubquery : 1;
        unsigned isTabFunc : 1;
        unsigned isCorrelated : 1;
        unsigned isMaterialized : 1;
        unsigned viaCoroutine : 1;
        unsigned isRecursive : 1;
        unsigned fromDDL : 1;
        unsigned isCte : 1;
        unsigned notCte : 1;
        unsigned isUsing : 1;
        unsigned isOn : 1;
        unsigned isSynthUsing : 1;
        unsigned isNestedFrom : 1;
        unsigned rowidUsed : 1;
        unsigned fixedSchema : 1;
        unsigned hadSchema : 1;
        unsigned fromExists : 1;
    } fg;
    int iCursor;
    Bitmask colUsed;
    union {
        char *zIndexedBy;
        void *pFuncArg;
        u32 nRow;
    } u1;
    union {
        void *pIBIndex;
        void *pCteUse;
    } u2;
    union {
        void *pOn;
        void *pUsing;
    } u3;
    union {
        void *pSchema;
        char *zDatabase;
        void *pSubq;
    } u4;
};

struct SqliteVdbeCursor {
    u8 eCurType;
    signed char iDb;
    u8 nullRow;
    u8 deferredMoveto;
    u8 isTable;
    Bool isEphemeral : 1;
    Bool useRandomRowid : 1;
    Bool isOrdered : 1;
    Bool noReuse : 1;
    Bool colCache : 1;
    u16 seekHit;
    union {
        void *pBtx;
        u32 *aAltMap;
    } ub;
    long long seqCount;
};

struct SqliteDateTime {
    long long iJD;
    int Y, M, D;
    int h, m;
    int tz;
    double s;
    char validJD;
    char validYMD;
    char validHMS;
    char nFloor;
    unsigned rawS : 1;
    unsigned isError : 1;
    unsigned useSubsec : 1;
    unsigned isUtc : 1;
    unsigned isLocal : 1;
};

static_assert(sizeof(struct SqliteColumn) == 16);
static_assert(sizeof(struct SqliteExprListItem) == 24);
static_assert(sizeof(struct SqliteSrcItem) == 72);
static_assert(sizeof(struct SqliteVdbeCursor) == 24);
static_assert(sizeof(struct SqliteDateTime) == 48);

int sqlite_column_flags(struct SqliteColumn *column)
{
    column->notNull = 3;
    column->eCType = 5;
    return column->notNull + column->eCType;
}

int sqlite_expr_list_flags(struct SqliteExprListItem *item)
{
    item->fg.eEName = 2;
    item->fg.bNoExpand = 1;
    return item->fg.eEName + item->fg.bNoExpand;
}

int sqlite_src_item_flags(struct SqliteSrcItem *item)
{
    item->fg.isNestedFrom = 1;
    item->fg.fromExists = 1;
    return item->fg.isNestedFrom + item->fg.fromExists;
}

int sqlite_vdbe_cursor_flags(struct SqliteVdbeCursor *cursor)
{
    cursor->isEphemeral = 1;
    cursor->colCache = 1;
    return cursor->isEphemeral + cursor->colCache;
}

int sqlite_datetime_flags(struct SqliteDateTime *date)
{
    date->rawS = 1;
    date->isLocal = 1;
    return date->rawS + date->isLocal;
}
