// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

static_assert(1);

static_assert(1, "message");
