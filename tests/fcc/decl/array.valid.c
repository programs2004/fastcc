// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

float fa[11], *afp[17];

extern int *x;
extern int y[];

const char *ptr = "string";
const char str[] = "string";
