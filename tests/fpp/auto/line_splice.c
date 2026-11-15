// RUN: %cpp %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

const char a = '\
A';

const char *b = "\
A";

const char *c = "\ 
A";

// CHECK: warning: backslash and newline separated by space
// CHECK: const char a = 'A';
// CHECK: const char *b = "A";
// CHECK: const char *c = "A";
