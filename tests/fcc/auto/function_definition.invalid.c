// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s

// CHECK: error: expected ';' after top level declarator
int value { 1 };

// CHECK: error: unknown type name 'missing'
missing function(void) { return 0; }
