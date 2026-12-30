// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

int g;

int a = sizeof g;

int b = sizeof(int);

static_assert(sizeof g == sizeof(int));
static_assert(sizeof(char) == 1);
static_assert(sizeof(int[3]) == 3 * sizeof(int));

int array[4];

static_assert(sizeof(array)[0] == sizeof(int));
static_assert(sizeof(int){1} == sizeof(int));
static_assert(sizeof(int[3]){1} == 3 * sizeof(int));
