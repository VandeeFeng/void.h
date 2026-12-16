#include <stdio.h>
#include "sequences.h"

#ifndef VOID_BLOCKS_INCLUDED
#include ".void/VOID/geometric.c.inc"
#endif

static const Agent void2 = {
    .provider = "openrouter",
    .model = "openrouter/free",
    .prompt = "Return only portable C statements for insertion into the source. Do not edit files or use Markdown.",
};

void print_geometric_sequence(int min_value, int max_value)
{
    VOID_BLOCK(print_geometric, &void2,
        "Print a geometric sequence starting at min_value with a common ratio of 2. Print one term per line while the term is at most max_value. Use the existing bounds.");
}
