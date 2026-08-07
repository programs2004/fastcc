// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:"

// CHECK: warning: value of #pragma pack(show) == 8
#pragma pack(show)
#pragma pack(push, named, 2)
// CHECK: warning: specifying both a name and alignment to 'pop' is undefined
#pragma pack(pop, named, 1)
// CHECK: warning: value of #pragma pack(show) == 1
#pragma pack(show)
// CHECK: failed: stack empty
#pragma pack(pop)
// CHECK: warning: expected #pragma pack parameter to be '1', '2', '4', '8', or '16'
#pragma pack(32u)
// CHECK: warning: missing '(' after '#pragma pack' - ignoring
#pragma pack
// CHECK: warning: expected #pragma pack parameter to be '1', '2', '4', '8', or '16'
#pragma pack(3)
// CHECK: warning: expected #pragma pack parameter to be '1', '2', '4', '8', or '16'
#pragma pack(32)
// CHECK: warning: unknown action for '#pragma pack' - ignored
#pragma pack(foo)
// CHECK: warning: missing ')' after '#pragma pack' - ignoring
#pragma pack(1, 2)
// CHECK: warning: missing ')' after '#pragma pack' - ignoring
#pragma pack(1
// CHECK: warning: expected #pragma pack parameter to be '1', '2', '4', '8', or '16'
#pragma pack(push, 3)
// CHECK: warning: expected #pragma pack parameter to be '1', '2', '4', '8', or '16'
#pragma pack(push, foo, 3)
// CHECK: warning: missing ')' after '#pragma pack' - ignoring
#pragma pack(push, foo, 3, 4)
// CHECK: warning: missing ')' after '#pragma pack' - ignoring
#pragma pack(push, foo 1)
// CHECK: warning: expected integer or identifier in '#pragma pack' - ignored
#pragma pack(push, foo,)
// CHECK: warning: expected integer or identifier in '#pragma pack' - ignored
#pragma pack(pop, foo, bar)
// CHECK: warning: missing ')' after '#pragma pack' - ignoring
#pragma pack(show, 1)
// CHECK: failed: stack empty
#pragma pack(pop)
// CHECK: warning: missing ')' after '#pragma pack' - ignoring
#pragma pack(
// CHECK: warning: extra tokens at end of '#pragma pack' - ignored
#pragma pack(1) extra
// CHECK: warning: extra tokens at end of '#pragma pack' - ignored
#pragma pack() extra
// CHECK: warning: missing ')' after '#pragma pack' - ignoring
#pragma pack(, 1)
// CHECK: warning: missing ')' after '#pragma pack' - ignoring
#pragma pack("1")
// CHECK: warning: missing ')' after '#pragma pack' - ignoring
#pragma pack(*)
// CHECK: warning: expected integer or identifier in '#pragma pack' - ignored
#pragma pack(push, )
// CHECK: warning: missing ')' after '#pragma pack' - ignoring
#pragma pack(push, 1
// CHECK: warning: missing ')' after '#pragma pack' - ignoring
#pragma pack(push, foo
// CHECK: warning: missing ')' after '#pragma pack' - ignoring
#pragma pack(push, foo, 1
// CHECK: warning: missing ')' after '#pragma pack' - ignoring
#pragma pack(push, 1, 2)
// CHECK: warning: unknown action for '#pragma pack' - ignored
#pragma pack(pushx)
// CHECK: failed: stack empty
#pragma pack(pop, 1)
// CHECK: warning: expected #pragma pack parameter to be '1', '2', '4', '8', or '16'
#pragma pack(pop, 3)
// CHECK: warning: missing ')' after '#pragma pack' - ignoring
#pragma pack(push 1)
// CHECK: warning: missing ')' after '#pragma pack' - ignoring
#pragma pack(pop 1)
// CHECK: warning: expected integer or identifier in '#pragma pack' - ignored
#pragma pack(pop,)
// CHECK: warning: expected integer or identifier in '#pragma pack' - ignored
#pragma pack(pop, foo,)
// CHECK: warning: expected integer or identifier in '#pragma pack' - ignored
#pragma pack(push,, 1)
// CHECK: warning: expected integer or identifier in '#pragma pack' - ignored
#pragma pack(push, foo, bar)
// CHECK: warning: missing ')' after '#pragma pack' - ignoring
#pragma pack(pop, foo
// CHECK: warning: expected integer or identifier in '#pragma pack' - ignored
#pragma pack(pop,
// CHECK: warning: missing ')' after '#pragma pack' - ignoring
#pragma pack(pop foo)
// CHECK: expected integer or identifier in '#pragma pack' - ignored
#pragma pack(pop, a, a)
// CHECK: warning: specifying both a name and alignment to 'pop' is undefined
// CHECK: failed: stack empty
#pragma pack(pop, a, 1)
// CHECK: warning: expected #pragma pack parameter to be '1', '2', '4', '8', or '16'
#pragma pack(pop, a, 3)
// CHECK: warning: missing ')' after '#pragma pack' - ignoring
#pragma pack(pop, a 1)
// CHECK: warning: missing ')' after '#pragma pack' - ignoring
#pragma pack(pop, 1, a)
// CHECK: warning: missing ')' after '#pragma pack' - ignoring
#pragma pack(pop, 1, 1)
// CHECK: warning: unterminated '#pragma pack (push, ...)' at end of file
#pragma pack(push)
