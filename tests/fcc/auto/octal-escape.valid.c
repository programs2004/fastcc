// RUN: %cc -fsyntax-only %s

constexpr char string[] = "\1012";

static_assert(sizeof(string) == 3);
static_assert(string[0] == 'A' && string[1] == '2');
static_assert(sizeof("\0001") == 3);
static_assert('\101' == 'A');
