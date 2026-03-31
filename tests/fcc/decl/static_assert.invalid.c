// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: expected '('
static_assert 1);

// CHECK: error: expected expression
static_assert();

// CHECK: error: expected ','
static_assert(1;

// CHECK: error: expected string literal for diagnostic message in static_assert
static_assert(1, );

// CHECK: error: expected ')'
static_assert(1, "";

// CHECK: error: expected ';' after 'static_assert'
static_assert(1)

// CHECK: warning: expression is not an integer constant expression
static_assert(1.0);

// CHECK: error: static assertion failed
static_assert(0);

// CHECK: error: static assertion failed: message
static_assert(0, "message");
