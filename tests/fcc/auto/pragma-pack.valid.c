// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

#pragma pack(push, 4)

struct PackFour {
    char c;
    double d;
    void *p;
};

static_assert(sizeof(struct PackFour) == 20);
static_assert(alignof(struct PackFour) == 4);

#pragma pack(pop)

struct NaturalAlignment {
    char c;
    double d;
};

static_assert(sizeof(struct NaturalAlignment) == 16);
static_assert(alignof(struct NaturalAlignment) == 8);

#pragma pack(1)

struct PackOne {
    char c;
    int i;
};

static_assert(sizeof(struct PackOne) == 5);
static_assert(alignof(struct PackOne) == 1);

#pragma pack()

struct ResetAlignment {
    char c;
    double d;
};

static_assert(sizeof(struct ResetAlignment) == 16);
static_assert(alignof(struct ResetAlignment) == 8);

#pragma pack(push, 1)
#pragma pack(push)

struct ConsecutivePack {
    char c;
    int i;
};

static_assert(sizeof(struct ConsecutivePack) == 5);
static_assert(alignof(struct ConsecutivePack) == 1);

#pragma pack(pop)
#pragma pack(pop)

struct RestoredAlignment {
    char c;
    double d;
};

static_assert(sizeof(struct RestoredAlignment) == 16);
static_assert(alignof(struct RestoredAlignment) == 8);

#define PACK_ALIGNMENT 4
#pragma pack(PACK_ALIGNMENT)

struct MacroPack {
    char c;
    double d;
};

static_assert(sizeof(struct MacroPack) == 12);
static_assert(alignof(struct MacroPack) == 4);

#pragma pack(push, named, 2)

struct NamedPack {
    char c;
    int i;
};

static_assert(sizeof(struct NamedPack) == 6);
static_assert(alignof(struct NamedPack) == 2);

#pragma pack(pop, named)
#pragma pack(push, 2)
#pragma pack(pop, 1)

struct PopWithAlignment {
    char c;
    int i;
};

static_assert(sizeof(struct PopWithAlignment) == 5);
static_assert(alignof(struct PopWithAlignment) == 1);

#pragma pack()
