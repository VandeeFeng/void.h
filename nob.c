#define _POSIX_C_SOURCE 200809L
#define NOB_IMPLEMENTATION
#include "nob.h"

#define VOID_BUILD
#include "void.h"

int main(int argc, char **argv)
{
    NOB_GO_REBUILD_URSELF_PLUS(argc, argv, "nob.h", "void.h");

    Nob_Cmd compiler = {0};
    nob_cc(&compiler);
    nob_cc_flags(&compiler);
    nob_cmd_append(&compiler, "-std=c11", "-pedantic", NULL);
    int status = void_build("main.c", compiler.items);
    nob_cmd_free(compiler);
    return status;
}
