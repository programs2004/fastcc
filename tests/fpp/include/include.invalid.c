// RUN: not %cpp %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: expected "FILENAME" or <FILENAME>
#include FILENAME

// CHECK: warning: extra tokens at end of #include directive
#include "include.invalid.h" EOL

// CHECK: error: 'FILENAME' file not found
#include "FILENAME"

// CHECK: error: 'FILENAME' file not found
#include <FILENAME>

// CHECK: error: 'A/FILENAME' file not found
#define A
#include <A/FILENAME>

// CHECK: warning: #include_next in primary source file; will search from start of include path
#include_next "include.invalid.h"

// CHECK: warning: #include_next in primary source file; will search from start of include path
// CHECK: warning: extra tokens at end of #include_next directive
#include_next "include.invalid.h" EOL

// CHECK: warning: #include_next in primary source file; will search from start of include path
#if __has_include_next("include.invalid.h")
#endif
