// RUN: %cc -ast-dump -fno-color-diagnostics %s | FileCheck --strict-whitespace %s

int *restrict gp;
typedef int *IP;
IP restrict hp;

void f(int *restrict p, int *restrict q);

// CHECK: |-VarDecl {{.+}} gp 'int *restrict'
// CHECK: |-TypedefDecl {{.+}} IP 'int *'
// CHECK: |-VarDecl {{.+}} hp 'restrict IP'
// CHECK: `-FunctionDecl {{.+}} f 'void (int *restrict, int *restrict)'
// CHECK-NEXT:   |-ParmVarDecl {{.+}} p 'int *restrict'
// CHECK-NEXT:   `-ParmVarDecl {{.+}} q 'int *restrict'
