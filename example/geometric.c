#include <stdio.h>
#include "../void.h"

#ifndef VOID_BLOCKS_INCLUDED
#include ".void/VOID/geometric.h"
#endif

static const Agent void2 = {
    .provider = "openrouter",
    .model = "openrouter/free",
    .prompt = "Return only portable C statements for insertion into the source. Do not edit files or use Markdown.",
};

void print_geometric_sequence(int min_value, int max_value)
{
    const AgentBlock print_geometric = {
        .agent = &void2,
        .prompt = "Print a geometric sequence starting at min_value with a common ratio of 2. Print one term per line while the term is at most max_value. Use the existing bounds.",
    };
    AGENT_BLOCK(print_geometric);
}
