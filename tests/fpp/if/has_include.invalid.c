// RUN: not %cc -E -P %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: missing '(' after '__has_include'
#if __has_include
#endif

// CHECK: error: expected "FILENAME" or <FILENAME>
#if __has_include(
#endif

// CHECK: error: missing ')' after '__has_include'
#if __has_include(""
#endif

// CHECK: error: empty filename
#if __has_include("")
#endif

// CHECK: error: empty filename
#if __has_include(<>)
#endif
