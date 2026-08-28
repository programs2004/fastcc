// RUN: %cpp %s | FileCheck %s

#define EMPTY

// CHECK: # include <file.h>
EMPTY # include <file.h>
