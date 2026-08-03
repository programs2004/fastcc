// RUN: %cc -E -P %s 2>&1 | FileCheck %s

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
