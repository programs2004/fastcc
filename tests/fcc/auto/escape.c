// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:"

// CHECK: warning: unknown escape sequence '\z'
const char *str = "A\zBC";
