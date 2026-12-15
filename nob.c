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
    const char *demo_sources[] = {"main.c", "geometric.c", NULL};
    int status;
    if (argc == 2 && strcmp(argv[1], "rebuild") == 0) {
        for (size_t i = 0; demo_sources[i]; ++i) nob_cmd_append(&compiler, demo_sources[i]);
        nob_cmd_append(&compiler, "-o", ".void/build/main");
        status = nob_cmd_run_opt(&compiler, (Nob_Cmd_Opt){0}) ? 0 : 1;
    } else {
        nob_cmd_append(&compiler, NULL);
        if (argc == 1) status = void_build_many(demo_sources, compiler.items, VOID_DEFAULT_JOBS);
        else status = void_build_many((const char *const *)(argv + 1), compiler.items, VOID_DEFAULT_JOBS);
    }
    nob_cmd_free(compiler);
    return status;
}
