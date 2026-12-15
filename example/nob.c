#define _XOPEN_SOURCE 700
#define NOB_IMPLEMENTATION
#include "nob.h"

#define VOID_BUILD
#include "../void.h"

static bool is_c_source(const char *path)
{
    size_t length = strlen(path);
    return length > 2 && strcmp(path + length - 2, ".c") == 0;
}

static bool collect_source(Nob_Walk_Entry entry)
{
    const char *slash = strrchr(entry.path, '/');
    const char *name = slash ? slash + 1 : entry.path;
    if (entry.type == NOB_FILE_DIRECTORY && entry.level &&
        (!strcmp(name, ".git") || !strcmp(name, ".phi") || !strcmp(name, VOID_DIR))) {
        *entry.action = NOB_WALK_SKIP;
    } else if (entry.type == NOB_FILE_REGULAR && is_c_source(name) && strcmp(entry.path, "./nob.c")) {
        Nob_File_Paths *sources = entry.data;
        nob_da_append(sources, nob_temp_strdup(entry.path + 2));
    }
    return true;
}

static int compare_sources(const void *left, const void *right)
{
    return strcmp(*(const char *const *)left, *(const char *const *)right);
}

static int generate_sources(int argc, char **argv)
{
    const char *target = NULL;
    bool directory = false;
    if (argc != 2) {
        if (argc != 4 || (strcmp(argv[2], "-f") && strcmp(argv[2], "-d"))) {
            nob_log(NOB_ERROR, "Usage: ./nob void [-f FILE | -d DIRECTORY]");
            return EXIT_FAILURE;
        }
        directory = strcmp(argv[2], "-d") == 0;
        if (directory && argv[3][0] == '/') void_fail("-d requires a relative directory path");
        const char *root = nob_get_current_dir_temp();
        if (!root) return EXIT_FAILURE;
        char *path = realpath(argv[3], NULL);
        if (!path) {
            perror(argv[3]);
            return EXIT_FAILURE;
        }
        size_t root_length = strlen(root);
        if (root_length == 1 && root[0] == '/') root_length = 0;
        if (strncmp(root, path, root_length) || (path[root_length] && path[root_length] != '/')) {
            void_fail("generation target must be inside the project");
        }
        Nob_File_Type type = nob_get_file_type(path);
        if (directory && type != NOB_FILE_DIRECTORY) void_fail("-d requires a directory");
        if (!directory && (type != NOB_FILE_REGULAR || !is_c_source(path))) {
            void_fail("-f requires a .c file");
        }
        const char *relative = path + root_length;
        target = nob_temp_strdup(*relative ? relative + 1 : relative);
        free(path);
    }

    Nob_File_Paths sources = {0};
    if (!nob_walk_dir(".", collect_source, .data = &sources)) {
        nob_da_free(sources);
        return EXIT_FAILURE;
    }
    if (sources.count > 1) qsort(sources.items, sources.count, sizeof *sources.items, compare_sources);
    bool *selected = NULL;
    if (target && *target) {
        selected = calloc(sources.count, sizeof *selected);
        if (sources.count && !selected) void_fail("out of memory");
        size_t length = strlen(target);
        bool matched = false;
        for (size_t i = 0; i < sources.count; ++i) {
            const char *source = sources.items[i];
            if (directory) selected[i] = !strncmp(source, target, length) && source[length] == '/';
            else selected[i] = !strcmp(source, target);
            if (selected[i]) matched = true;
        }
        if (!matched) {
            nob_log(NOB_ERROR, "No project C sources match %s", argv[3]);
            free(selected);
            nob_da_free(sources);
            return EXIT_FAILURE;
        }
    }
    nob_da_append(&sources, NULL);
    int status = void_generate_many(sources.items, selected, VOID_DEFAULT_JOBS);
    free(selected);
    nob_da_free(sources);
    return status;
}

static void print_help(void)
{
    puts("Usage: ./nob [COMMAND | SOURCE.c ...]\n"
         "\n"
         "Commands:\n"
         "  (no arguments)     Generate and compile the default sources. (./nob)\n"
         "  build              Compile using existing headers without calling Phi. (./nob build)\n"
         "  void               Generate all project headers for AGENT_BLOCKs without compiling. (./nob void)\n"
         "  void -f FILE.c     Generate only for the specified C file. (./nob void -f geometric.c)\n"
         "  void -d DIRECTORY  Generate recursively in a relative directory. (./nob void -d ./)\n"
         "  help, -h, --help   Show this help. (./nob help)\n"
         "  SOURCE.c ...       Generate and compile the listed sources. (./nob main.c geometric.c)\n"
         "\n"
         "Directory forms src, src/, ./src, and ./src/ are equivalent.");
}

int main(int argc, char **argv)
{
    NOB_GO_REBUILD_URSELF_PLUS(argc, argv, "nob.h", "../void.h");

    if (argc > 1 && (!strcmp(argv[1], "help") || !strcmp(argv[1], "-h") || !strcmp(argv[1], "--help"))) {
        if (argc != 2) {
            nob_log(NOB_ERROR, "Usage: ./nob help | ./nob -h | ./nob --help");
            return EXIT_FAILURE;
        }
        print_help();
        return EXIT_SUCCESS;
    }
    if (argc > 1 && !strcmp(argv[1], "void")) return generate_sources(argc, argv);
    bool compile_only = argc > 1 && !strcmp(argv[1], "build");
    if (compile_only && argc != 2) {
        nob_log(NOB_ERROR, "Usage: ./nob build");
        return EXIT_FAILURE;
    }

    Nob_Cmd compiler = {0};
    nob_cc(&compiler);
    nob_cc_flags(&compiler);
    nob_cmd_append(&compiler, "-std=c11", "-pedantic");
    const char *demo_sources[] = {"main.c", "geometric.c", NULL};
    int status;
    if (compile_only) {
        void_mkdir(VOID_DIR);
        void_mkdir(VOID_OUTPUT);
        for (size_t i = 0; demo_sources[i]; ++i) nob_cmd_append(&compiler, demo_sources[i]);
        nob_cmd_append(&compiler, "-o", VOID_OUTPUT "/main");
        status = nob_cmd_run_opt(&compiler, (Nob_Cmd_Opt){0}) ? 0 : 1;
    } else {
        nob_cmd_append(&compiler, NULL);
        if (argc == 1) status = void_build_many(demo_sources, compiler.items, VOID_DEFAULT_JOBS);
        else status = void_build_many((const char *const *)(argv + 1), compiler.items, VOID_DEFAULT_JOBS);
    }
    nob_cmd_free(compiler);
    return status;
}
