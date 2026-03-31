// RUN: not %cc -E -P %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: missing '(' after '__has_c_attribute'
#if __has_c_attribute #
#endif

// CHECK: error: builtin feature check macro requires a parenthesized identifier
#if __has_c_attribute( #
#endif

// CHECK: error: missing ')' after '#'
#if __has_c_attribute(A #
#endif
