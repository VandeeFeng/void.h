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
    nob_cmd_append(&compiler, "-std=c11", "-pedantic");
    int status;
    if (argc == 2 && strcmp(argv[1], "rebuild") == 0) {
        nob_cmd_append(&compiler, "main.c", "-o", ".void/build/main");
        status = nob_cmd_run_opt(&compiler, (Nob_Cmd_Opt){0}) ? 0 : 1;
    } else if (argc == 1) {
        nob_cmd_append(&compiler, NULL);
        status = void_build("main.c", compiler.items);
    } else {
        fprintf(stderr, "Usage: %s [rebuild]\n", argv[0]);
        status = 1;
    }
    nob_cmd_free(compiler);
    return status;
}
