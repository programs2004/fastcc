// RUN: not %cc -E -P %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: expected "FILENAME" or <FILENAME>
#include FILENAME

// CHECK: warning: extra tokens at end of #include directive
#include "include.invalid.h" EOL

// CHECK: error: 'FILENAME' file not found
#include "FILENAME"

// CHECK: error: 'FILENAME' file not found
#include <FILENAME>
