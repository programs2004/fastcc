#ifndef LIRGEN_H
#define LIRGEN_H

#include "lir.h"
#include "mir.h"

void lirgen_module(struct LirModule *ctx, struct MirModule *module);

#endif
