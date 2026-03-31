// RUN: not %cc -E -P %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: macro name missing
#if defined
#endif

// CHECK: error: macro name must be an identifier
#if defined #
#endif

// CHECK: error: macro name missing
#if defined(
#endif

// CHECK: error: macro name must be an identifier
#if defined( #
#endif

// CHECK: error: missing ')' after 'defined'
#if defined(A
#endif

// CHECK: error: expected end of line in preprocessor expression
#if defined A)
#endif
