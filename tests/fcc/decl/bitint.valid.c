// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

constexpr unsigned _BitInt(128) a = 314159265358979323846264338327uwb;
constexpr unsigned _BitInt(128) b = 27182818284590452353uwb;

static_assert(a + b == 314159265386162142130854790680uwb);
static_assert(a - b == 314159265331796505561673885974uwb);
static_assert(a * b == 235251451493565809144720867523333850391uwb);
static_assert(a / b == 11557273497uwb);
static_assert(a % b == 24715085367696149886uwb);

static_assert((a & b) == 7496247302818989697uwb);
static_assert((a | b) == 314159265378665894828035800983uwb);
static_assert((a ^ b) == 314159265371169647525216811286uwb);
static_assert(~a == 340282366606779198104395283585503873128uwb);
static_assert(~b == 340282366920938463436191789147177759102uwb);

static_assert(_Generic((unsigned _BitInt(32))0 + 0, unsigned int: 1, default: 0));
static_assert(_Generic(0 + (unsigned _BitInt(32))0, unsigned int: 1, default: 0));
static_assert(_Generic((unsigned _BitInt(64))0 + 0LL, unsigned long long: 1, default: 0));
static_assert(_Generic((_BitInt(64))0 + 0ULL, unsigned long long: 1, default: 0));
static_assert(_Generic((unsigned _BitInt(32))0 + (_BitInt(32))0, unsigned _BitInt(32): 1, default: 0));
static_assert(_Generic((_BitInt(31))0 + (unsigned _BitInt(30))0, _BitInt(31): 1, default: 0));
static_assert(_Generic((unsigned _BitInt(33))0 + 0LL, long long: 1, default: 0));
static_assert(_Generic((unsigned _BitInt(128))0 + (__int128)0, unsigned __int128: 1, default: 0));
