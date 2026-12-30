// RUN: %cpp -DCOMMAND=1 -DCOMMAND=2 %s | FileCheck %s

// CHECK: 2
COMMAND

#undef COMMAND

// CHECK: COMMAND
COMMAND

#define OBJECT first
#define OBJECT second

// CHECK: second
OBJECT

#define FUNCTION(a) a first
#define FUNCTION(a) a second

// CHECK: x second
FUNCTION(x)

#define KIND object
#define KIND() function

// CHECK: function
KIND()
