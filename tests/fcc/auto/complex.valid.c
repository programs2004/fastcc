// RUN: %cc -fsyntax-only %s
// RUN: %cc -ast-dump -fno-color-diagnostics %s | FileCheck --strict-whitespace %s

typedef float _Complex CF;
typedef _Complex double CD;
typedef long _Complex double CLD;
typedef _Complex int CI;
typedef unsigned long _Complex CUL;
typedef _Complex short CS;
typedef _Complex char CC;
typedef _Complex _Float16 CH;

static_assert(sizeof(CF) == 2 * sizeof(float));
static_assert(sizeof(CD) == 2 * sizeof(double));
static_assert(sizeof(CLD) == 2 * sizeof(long double));
static_assert(sizeof(CI) == 2 * sizeof(int));
static_assert(sizeof(CH) == 2 * sizeof(_Float16));
static_assert(alignof(CD) == alignof(double));
static_assert(alignof(CLD) == alignof(long double));
static_assert(alignof(CI) == alignof(int));

extern CD redeclared;
extern _Complex double redeclared;
static_assert(sizeof(const CF[3]) == 6 * sizeof(float));

_Complex double mixed(_Complex float a, double b)
{
    return a + b;
}

void conversions(_Complex float f, _Complex int i, _Complex short s, unsigned long u, double d)
{
    _Complex float from_real = d;
    _Complex float from_int_complex = i;
    _Complex int from_float_complex = f;
    double to_real = i;
    bool truth = f;
    bool int_truth = i;
    _Complex double widened = f;
    _Complex long integral_widened = i;
    float real_part = f;
    int int_part = i;
    _Complex int from_integer = 1;
    _Complex double pair = {1.0, 2.0};
    _Complex int int_pair = {1, 2};
    _Complex double empty = {};
    _Complex double explicit_float = (_Complex double)i;
    int explicit_real = (int)f;
    _Complex int conjugate = ~i;
    static_assert(_Generic(f + d, _Complex double: 1, default: 0));
    static_assert(_Generic(i + u, _Complex unsigned long: 1, default: 0));
    static_assert(_Generic(s + s, _Complex short: 1, default: 0));
    static_assert(_Generic(s + f, _Complex float: 1, default: 0));
    static_assert(_Generic((CC)0 + s, _Complex short: 1, default: 0));
    static_assert(_Generic(f == d, int: 1, default: 0));
    static_assert(_Generic(1 ? f : d, _Complex double: 1, default: 0));
}

// CHECK:      |-TypedefDecl {{.+}} CF '_Complex float'
// CHECK-NEXT: | `-ComplexType {{.+}} '_Complex float'
// CHECK-NEXT: |   `-BuiltinType {{.+}} 'float'
// CHECK:      |-TypedefDecl {{.+}} CD '_Complex double'
// CHECK-NEXT: | `-ComplexType {{.+}} '_Complex double'
// CHECK-NEXT: |   `-BuiltinType {{.+}} 'double'
// CHECK:      |-TypedefDecl {{.+}} CI '_Complex int'
// CHECK-NEXT: | `-ComplexType {{.+}} '_Complex int'
// CHECK-NEXT: |   `-BuiltinType {{.+}} 'int'
// CHECK:      |-FunctionDecl {{.+}} mixed '_Complex double (_Complex float, double)'
// CHECK:      |   `-ReturnStmt
// CHECK-NEXT: |     `-BinaryOperator {{.+}} '_Complex double' '+'
// CHECK-NEXT: |       |-ImplicitCastExpr {{.+}} '_Complex double' <FloatingComplexCast>
// CHECK-NEXT: |       | `-ImplicitCastExpr {{.+}} '_Complex float' <LValueToRValue>
// CHECK-NEXT: |       |   `-DeclRefExpr {{.+}} '_Complex float' lvalue ParmVar {{.+}} 'a' '_Complex float'
// CHECK-NEXT: |       `-ImplicitCastExpr {{.+}} 'double' <LValueToRValue>
// CHECK-NEXT: |         `-DeclRefExpr {{.+}} 'double' lvalue ParmVar {{.+}} 'b' 'double'
// CHECK:          | `-VarDecl {{.+}} from_real '_Complex float' cinit
// CHECK-NEXT:     |   `-ImplicitCastExpr {{.+}} '_Complex float' <FloatingRealToComplex>
// CHECK-NEXT:     |     `-ImplicitCastExpr {{.+}} 'float' <FloatingCast>
// CHECK-NEXT:     |       `-ImplicitCastExpr {{.+}} 'double' <LValueToRValue>
// CHECK-NEXT:     |         `-DeclRefExpr {{.+}} 'double' lvalue ParmVar {{.+}} 'd' 'double'
// CHECK:          | `-VarDecl {{.+}} from_int_complex '_Complex float' cinit
// CHECK-NEXT:     |   `-ImplicitCastExpr {{.+}} '_Complex float' <IntegralComplexToFloatingComplex>
// CHECK-NEXT:     |     `-ImplicitCastExpr {{.+}} '_Complex int' <LValueToRValue>
// CHECK-NEXT:     |       `-DeclRefExpr {{.+}} '_Complex int' lvalue ParmVar {{.+}} 'i' '_Complex int'
// CHECK:          | `-VarDecl {{.+}} from_float_complex '_Complex int' cinit
// CHECK-NEXT:     |   `-ImplicitCastExpr {{.+}} '_Complex int' <FloatingComplexToIntegralComplex>
// CHECK-NEXT:     |     `-ImplicitCastExpr {{.+}} '_Complex float' <LValueToRValue>
// CHECK-NEXT:     |       `-DeclRefExpr {{.+}} '_Complex float' lvalue ParmVar {{.+}} 'f' '_Complex float'
// CHECK:          | `-VarDecl {{.+}} to_real 'double' cinit
// CHECK-NEXT:     |   `-ImplicitCastExpr {{.+}} 'double' <IntegralToFloating>
// CHECK-NEXT:     |     `-ImplicitCastExpr {{.+}} 'int' <IntegralComplexToReal>
// CHECK-NEXT:     |       `-ImplicitCastExpr {{.+}} '_Complex int' <LValueToRValue>
// CHECK-NEXT:     |         `-DeclRefExpr {{.+}} '_Complex int' lvalue ParmVar {{.+}} 'i' '_Complex int'
// CHECK:          | `-VarDecl {{.+}} truth 'bool' cinit
// CHECK-NEXT:     |   `-ImplicitCastExpr {{.+}} 'bool' <FloatingComplexToBoolean>
// CHECK-NEXT:     |     `-ImplicitCastExpr {{.+}} '_Complex float' <LValueToRValue>
// CHECK-NEXT:     |       `-DeclRefExpr {{.+}} '_Complex float' lvalue ParmVar {{.+}} 'f' '_Complex float'
// CHECK:          | `-VarDecl {{.+}} int_truth 'bool' cinit
// CHECK-NEXT:     |   `-ImplicitCastExpr {{.+}} 'bool' <IntegralComplexToBoolean>
// CHECK-NEXT:     |     `-ImplicitCastExpr {{.+}} '_Complex int' <LValueToRValue>
// CHECK-NEXT:     |       `-DeclRefExpr {{.+}} '_Complex int' lvalue ParmVar {{.+}} 'i' '_Complex int'
// CHECK:          | `-VarDecl {{.+}} widened '_Complex double' cinit
// CHECK-NEXT:     |   `-ImplicitCastExpr {{.+}} '_Complex double' <FloatingComplexCast>
// CHECK-NEXT:     |     `-ImplicitCastExpr {{.+}} '_Complex float' <LValueToRValue>
// CHECK-NEXT:     |       `-DeclRefExpr {{.+}} '_Complex float' lvalue ParmVar {{.+}} 'f' '_Complex float'
// CHECK:          | `-VarDecl {{.+}} integral_widened '_Complex long' cinit
// CHECK-NEXT:     |   `-ImplicitCastExpr {{.+}} '_Complex long' <IntegralComplexCast>
// CHECK-NEXT:     |     `-ImplicitCastExpr {{.+}} '_Complex int' <LValueToRValue>
// CHECK-NEXT:     |       `-DeclRefExpr {{.+}} '_Complex int' lvalue ParmVar {{.+}} 'i' '_Complex int'
// CHECK:          | `-VarDecl {{.+}} real_part 'float' cinit
// CHECK-NEXT:     |   `-ImplicitCastExpr {{.+}} 'float' <FloatingComplexToReal>
// CHECK-NEXT:     |     `-ImplicitCastExpr {{.+}} '_Complex float' <LValueToRValue>
// CHECK-NEXT:     |       `-DeclRefExpr {{.+}} '_Complex float' lvalue ParmVar {{.+}} 'f' '_Complex float'
// CHECK:          | `-VarDecl {{.+}} int_part 'int' cinit
// CHECK-NEXT:     |   `-ImplicitCastExpr {{.+}} 'int' <IntegralComplexToReal>
// CHECK-NEXT:     |     `-ImplicitCastExpr {{.+}} '_Complex int' <LValueToRValue>
// CHECK-NEXT:     |       `-DeclRefExpr {{.+}} '_Complex int' lvalue ParmVar {{.+}} 'i' '_Complex int'
// CHECK:          | `-VarDecl {{.+}} from_integer '_Complex int' cinit
// CHECK-NEXT:     |   `-ImplicitCastExpr {{.+}} '_Complex int' <IntegralRealToComplex>
// CHECK-NEXT:     |     `-IntegerLiteral {{.+}} 'int' 1
// CHECK:          | `-VarDecl {{.+}} pair '_Complex double' cinit
// CHECK-NEXT:     |   `-InitListExpr {{.+}} '_Complex double'
// CHECK-NEXT:     |     |-FloatingLiteral {{.+}} 'double' 1.000000e+00
// CHECK-NEXT:     |     `-FloatingLiteral {{.+}} 'double' 2.000000e+00
// CHECK:          | `-VarDecl {{.+}} int_pair '_Complex int' cinit
// CHECK-NEXT:     |   `-InitListExpr {{.+}} '_Complex int'
// CHECK-NEXT:     |     |-IntegerLiteral {{.+}} 'int' 1
// CHECK-NEXT:     |     `-IntegerLiteral {{.+}} 'int' 2
// CHECK:          | `-VarDecl {{.+}} empty '_Complex double' cinit
// CHECK-NEXT:     |   `-InitListExpr {{.+}} '_Complex double'
// CHECK:          | `-VarDecl {{.+}}_float '_Complex double' cinit
// CHECK-NEXT:     |   `-CStyleCastExpr {{.+}} '_Complex double' <IntegralComplexToFloatingComplex>
// CHECK-NEXT:     |     `-ImplicitCastExpr {{.+}} '_Complex int' <LValueToRValue>
// CHECK-NEXT:     |       `-DeclRefExpr {{.+}} '_Complex int' lvalue ParmVar {{.+}} 'i' '_Complex int'
// CHECK:          | `-VarDecl {{.+}}_real 'int' cinit
// CHECK-NEXT:     |   `-CStyleCastExpr {{.+}} 'int' <FloatingToIntegral>
// CHECK-NEXT:     |     `-ImplicitCastExpr {{.+}} 'float' <FloatingComplexToReal>
// CHECK-NEXT:     |       `-ImplicitCastExpr {{.+}} '_Complex float' <LValueToRValue>
// CHECK-NEXT:     |         `-DeclRefExpr {{.+}} '_Complex float' lvalue ParmVar {{.+}} 'f' '_Complex float'
// CHECK:          | `-VarDecl {{.+}} conjugate '_Complex int' cinit
// CHECK-NEXT:     |   `-UnaryOperator {{.+}} '_Complex int' prefix '~'
// CHECK-NEXT:     |     `-ImplicitCastExpr {{.+}} '_Complex int' <LValueToRValue>
// CHECK-NEXT:     |       `-DeclRefExpr {{.+}} '_Complex int' lvalue ParmVar {{.+}} 'i' '_Complex int'
