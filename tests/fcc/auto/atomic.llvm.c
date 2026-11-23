// RUN: %cc -fllvm -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.fcc.ll %s
// RUN: clang -std=c23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.clang.ll %s
// RUN: llvm-diff %t.aarch64-linux.fcc.ll %t.aarch64-linux.clang.ll
// RUN: %cc -fllvm -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.fcc.ll %s
// RUN: clang -std=c23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.clang.ll %s
// RUN: llvm-diff %t.aarch64-darwin.fcc.ll %t.aarch64-darwin.clang.ll
// RUN: %cc -fllvm -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.fcc.ll %s
// RUN: clang -std=c23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.clang.ll %s
// RUN: llvm-diff %t.x86_64-linux.fcc.ll %t.x86_64-linux.clang.ll
// RUN: %cc -fllvm -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.fcc.ll %s
// RUN: clang -std=c23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.clang.ll %s
// RUN: llvm-diff %t.x86_64-darwin.fcc.ll %t.x86_64-darwin.clang.ll

_Atomic int gi = 1;
_Atomic(unsigned) gu;
_Atomic(char) gc = 'a';
_Atomic(short) gs;
_Atomic(bool) gb = true;
_Atomic(float) gf = 1.5f;
_Atomic(double) gd;
_Atomic(long double) gld = 2.0L;
_Atomic(__int128) g128;
_Atomic(int *) gp;
_Atomic(int) *gpi = &gi;

enum Color {
    RED,
    GREEN,
    BLUE,
};

_Atomic(enum Color) gcolor;
_Atomic(signed char) gsc;
_Atomic(_Float16) gh;

struct Counter {
    int id;
    _Atomic int value;
    _Atomic(char) flag;
};

int load_int(void)
{
    return gi;
}

bool load_bool(void)
{
    return gb;
}

double load_float(void)
{
    return gf + gd;
}

long double load_long_double(void)
{
    return gld;
}

__int128 load_int128(void)
{
    return g128;
}

int *load_pointer(void)
{
    return gp;
}

void store_values(int i, bool b, float f, long double ld, __int128 w, int *p)
{
    gi = i;
    gb = b;
    gf = f;
    gld = ld;
    g128 = w;
    gp = p;
}

int assign_value(int i)
{
    return gi = i;
}

int convert_on_assign(double d)
{
    gi = d;
    return gs = d;
}

int compound_rmw(int v)
{
    gi += v;
    gi -= v;
    gi &= v;
    gi |= v;
    return gi ^= v;
}

char compound_rmw_char(int v)
{
    return gc += v;
}

int compound_rmw_convert(double d)
{
    return gi += d;
}

int compound_loop(int v)
{
    gi *= v;
    gi /= v;
    gi %= v;
    gi <<= v;
    return gi >>= v;
}

unsigned compound_loop_unsigned(unsigned v)
{
    return gu /= v;
}

short compound_loop_short(long v)
{
    gs *= v;
    return gs >>= 1;
}

bool compound_loop_bool(int v)
{
    gb &= v;
    return gb += v;
}

double compound_loop_float(float f, double d)
{
    gf += f;
    gf *= d;
    return gd -= d;
}

long double compound_loop_long_double(long double v)
{
    return gld *= v;
}

int increment_int(void)
{
    gi++;
    --gi;
    int pre = ++gi;
    return pre + gi--;
}

double increment_float(void)
{
    gf++;
    --gd;
    return gf-- + ++gd;
}

long double increment_long_double(void)
{
    gld++;
    return --gld;
}

__int128 increment_int128(void)
{
    return g128++;
}

int *increment_pointer(void)
{
    gp++;
    return --gp;
}

bool increment_bool(void)
{
    gb--;
    return ++gb;
}

enum Color enumeration(void)
{
    gcolor++;
    return gcolor |= BLUE;
}

signed char compound_loop_signed_char(int v)
{
    gsc /= v;
    return gsc--;
}

_Float16 half(_Float16 v)
{
    gh += v;
    gh++;
    return gh * v;
}

int static_counter(void)
{
    static _Atomic int counter;
    return ++counter;
}

int conditions(void)
{
    if (gi)
        return 1;

    while (gb)
        gb = false;

    return !gp ? gi : gu;
}

void discard(void)
{
    (void)gi;
    (void)gb;
}

int locals(int i)
{
    _Atomic int a = i;
    _Atomic(long double) ld = 1.0L;
    _Atomic(bool) b = i;
    _Atomic int array[3] = {1, 2};
    _Atomic(long double) ld_array[3] = {ld};
    struct Counter counter = {1, 2, 3};
    struct Counter partial = {.id = i};

    a += array[i]++;
    b = ld_array[i];
    counter.value *= a;
    return a + b + counter.flag + partial.value;
}

int members(struct Counter *c, _Atomic int *p, int i)
{
    c->value = i;
    c->flag++;
    *p += c->value;
    return p[i]--;
}

int parameter(_Atomic int x)
{
    x++;
    x *= 2;
    return x;
}

_Atomic int atomic_result(int i)
{
    return i;
}

void variadic(int, ...);

void call_atomic(void)
{
    parameter(gi);
    parameter(3);
    atomic_result(gi);
    variadic(1, gi, gc, gf, gb, gp);
}
