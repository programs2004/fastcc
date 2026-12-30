// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: incomplete definition of type 'struct Incomplete'
struct Incomplete;
int incomplete(struct Incomplete *p) { return p->a; }

// CHECK: error: no member named 'b' in 'struct Arrow'
struct Arrow { int a; };
int arrow(struct Arrow *p) { return p->b; }

// CHECK: error: no member named 'b' in 'struct Dot'
struct Dot { int a; };
int dot(struct Dot s) { return s.b; }

// CHECK: error: member reference base type 'int' is not a structure or union
int pointer(int *p) { return p->a; }

// CHECK: error: member reference base type 'int' is not a structure or union
int integer(int i) { return i.a; }

// CHECK: error: no member named 'b' in 'struct (unnamed at {{.*}}member.invalid.c:22:1)'
struct { int a; } object;
int unnamed(void) { return object.b; }
