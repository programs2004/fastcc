// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: warning: typedef requires a name
typedef;

// CHECK: error: a type specifier is required for all declarations
typedef a;

// CHECK: error: unknown type name 'x'
typedef x b;

// CHECK: error: unknown type name 'x'
x typedef c;

// CHECK: error: expected ';' after top level declarator
typedef int i;
typedef i i d;
