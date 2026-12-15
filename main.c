#include <stdio.h>
#include "void.h"

#ifndef VOID_BLOCKS_INCLUDED
#include ".void/VOID/main.h"
#endif

static const Agent example_agent = {
    .provider = "openrouter",
    .model = "openrouter/free",
    .prompt = "Return only portable C statements for insertion into the source. Do not edit files or use Markdown.",
};

int main(void)
{
    const int min_value = 1;
    const int max_value = 200;

    const AgentBlock print_fibonacci = {
        .agent = &example_agent,
        .prompt = "Generate C statements that compute the Fibonacci sequence starting with 0, 1 and print each term from min_value through max_value inclusive, one per line. Use the existing bounds and preserve repeated terms."
    };
    AGENT_BLOCK(print_fibonacci);
    return 0;
}
