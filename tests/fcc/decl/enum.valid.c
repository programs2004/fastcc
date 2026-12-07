// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

enum A : unsigned { A, B = 3, C } a = A;
enum A : unsigned { A, B = 3, C } b = B;
enum A c = C;

static_assert(A == 0 && B == 3 && C == 4);
static_assert(sizeof(enum A) == sizeof(unsigned));
static_assert(_Generic(&a, enum A *: 1, default: 0));

enum { D, E = D + 50 };
static_assert(D == 0 && E == 50);

enum { F = 1u, G = _Generic(F, int: F - 2, default: 0) };
static_assert(G == -1);

enum { H = 0x100000000L, I = _Generic(H, long: H + 1, default: 0) };
static_assert(I == 0x100000001L);

enum { J = 0x100000000L, K, L = _Generic(K, long: K + 1, default: 0) };
static_assert(K == 0x100000001L && L == 0x100000002L);

enum { M = 2147483647, N, O = _Generic(N, long: N + 1, default: 0) };
static_assert(N == 2147483648L && O == 2147483649L);

enum { P = 0xFFFFFFFFu, Q, R = _Generic(Q, unsigned long: Q + 1, default: 0) };
static_assert(Q == 0x100000000UL && R == 0x100000001UL);

enum : unsigned char { S = -1, T = _Generic(S, unsigned char: S, default: 0) };
static_assert(S == 255 && T == 255);

enum : unsigned char { U = -128, V = 255 };
static_assert(U == 128 && V == 255);

enum : bool { W = -1, X = 0 };
static_assert(W == 1 && X == 0);

enum { Y = 0x7FFFFFFFFFFFFFFFLL, Z = -0x7FFFFFFFFFFFFFFFLL - 1 };
static_assert(Y == 0x7FFFFFFFFFFFFFFFLL && Z < 0);

enum { AA = 0xFFFFFFFFFFFFFFFFULL };
static_assert(AA == 0xFFFFFFFFFFFFFFFFULL);
