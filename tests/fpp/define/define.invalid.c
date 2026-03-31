// RUN: not %cc -E -P %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: macro name missing
#define

// CHECK: error: macro name must be an identifier
#define #

// CHECK: error: missing ')' in macro parameter list
#define X(

// CHECK: error: missing ')' in macro parameter list
#define X(a,

// CHECK: error: missing ')' in macro parameter list
#define X(...

// CHECK: error: missing ')' in macro parameter list
#define X(... ,

// CHECK: error: invalid token in macro parameter list
#define X( #

// CHECK: error: expected comma in macro parameter list
#define X(a, #

// CHECK: error: expected comma in macro parameter list
#define X(a

// CHECK: error: expected comma in macro parameter list
#define X(a b

// CHECK: error: expected identifier in macro parameter list
#define X(a, )

// CHECK: error: duplicate macro parameter name 'a'
#define X(a, a)

// CHECK: warning: ISO C99 requires whitespace after the macro name
#define X+1

// CHECK: warning: 'A' macro redefined
#define A a
#define A b

// CHECK: warning: 'B' macro redefined
#define B(a, b) a + b
#define B(a, b) b + a

// CHECK: warning: keyword is hidden by macro definition
#define true

// CHECK: warning: keyword is hidden by macro definition
#define false

// CHECK: warning: redefining builtin macro
#define __has_embed

// CHECK: warning: redefining builtin macro
#define __has_include

// CHECK: warning: redefining builtin macro
#define __has_c_attribute

// CHECK: warning: redefining builtin macro
#define __STDC__

// CHECK: error: too few arguments provided to function-like macro invocation
B(1)

// CHECK: error: too many arguments provided to function-like macro invocation
B(1, 2, 3)
