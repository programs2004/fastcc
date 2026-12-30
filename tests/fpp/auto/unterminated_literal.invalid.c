// RUN: not %cpp %s 2>/dev/null | FileCheck %s
// RUN: not %cpp %s 2>&1 >/dev/null | FileCheck %s --check-prefix=ERROR --implicit-check-not="error:" --implicit-check-not="warning:"

// ERROR: error: missing terminating " character
// ERROR: error: expected "FILENAME" or <FILENAME>
#include "

// ERROR: error: missing terminating " character
// ERROR: error: expected "FILENAME" or <FILENAME>
#include "name

// ERROR: error: missing terminating " character
// ERROR: error: invalid filename for #line directive
#line 3 "

#define A 1

// CHECK: "string
// ERROR: error: missing terminating " character
"string
#undef A

// CHECK: A
A

// CHECK: 'character
// ERROR: error: missing terminating ' character
'character
#define A 2

// CHECK: 2
A
