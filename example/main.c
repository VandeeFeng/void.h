#include <stdio.h>
#include "sequences.h"
/* #include "../void.h" */ // Already included by sequences.h.

#ifndef VOID_BLOCKS_INCLUDED
#include ".void/VOID/main.c.inc"
#endif

const Agent void1 = {
    .provider = "openrouter",
    .model = "openrouter/free",
    .prompt = "Return only portable C statements for insertion into the source. Do not edit files or use Markdown.",
    .global = true,
};

int main(void)
{
    const int min_value = 1;
    const int max_value = 100;

    VOID_BLOCK(print_fibonacci, &void1,
        "Generate C statements that compute the Fibonacci sequence starting with 0, 1 and print each term from min_value through max_value inclusive, one per line. Use the existing bounds and preserve repeated terms.");
    printf("\n");

    VOID_BLOCK(print_arithmetic, &void1,
        "Print an arithmetic sequence starting at min_value with a common difference of 2. Print one term per line and stop before exceeding max_value. Use the existing bounds.");
    printf("\n");

    print_geometric_sequence(min_value, max_value);
    return 0;
}
