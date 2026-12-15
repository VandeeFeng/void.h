#include <stdio.h>
#include "../void.h"

#ifndef VOID_BLOCKS_INCLUDED
#include ".void/VOID/main.h"
#endif

const Agent void1 = {
    .provider = "openrouter",
    .model = "openrouter/free",
    .prompt = "Return only portable C statements for insertion into the source. Do not edit files or use Markdown.",
    .global = true,
};

void print_geometric_sequence(int min_value, int max_value);

int main(void)
{
    const int min_value = 1;
    const int max_value = 100;

    const AgentBlock print_fibonacci = {
        .agent = &void1,
        .prompt = "Generate C statements that compute the Fibonacci sequence starting with 0, 1 and print each term from min_value through max_value inclusive, one per line. Use the existing bounds and preserve repeated terms."
    };
    AGENT_BLOCK(print_fibonacci);
    printf("\n");

    const AgentBlock print_arithmetic = {
        .agent = &void1,
        .prompt = "Print an arithmetic sequence starting at min_value with a common difference of 2. Print one term per line and stop before exceeding max_value. Use the existing bounds."
    };
    AGENT_BLOCK(print_arithmetic);
    printf("\n");

    print_geometric_sequence(min_value, max_value);
    return 0;
}
