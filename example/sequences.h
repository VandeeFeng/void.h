#ifndef SEQUENCES_H
#define SEQUENCES_H

#include "../void.h"
#include "sequences.h.inc"

static const Agent sequence = {
    .provider = "openrouter",
    .model = "openrouter/free",
};

VOID_BLOCK(sequence_api, &sequence,
    "Declare void print_geometric_sequence(int min_value, int max_value);");
#undef VOID_BLOCK_sequence_api

#endif
