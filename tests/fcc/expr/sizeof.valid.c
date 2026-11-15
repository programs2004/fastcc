// RUN: %cc -fsyntax-only %s

int g;

int a = sizeof g;

int b = sizeof(int);

static_assert(sizeof g == sizeof(int));
static_assert(sizeof(char) == 1);
static_assert(sizeof(int[3]) == 3 * sizeof(int));
