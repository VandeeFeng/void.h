#define _XOPEN_SOURCE 700
#define NOB_IMPLEMENTATION
#include "nob.h"

#define VOID_BUILD
#include "../void.h"

static bool is_source(const char *path, const char *suffix)
{
    size_t length = strlen(path);
    size_t suffix_length = strlen(suffix);
    return length > suffix_length && !strcmp(path + length - suffix_length, suffix);
}

typedef struct Project_Inputs {
    Nob_File_Paths sources, headers;
} Project_Inputs;

static bool collect_source(Nob_Walk_Entry entry)
{
    const char *slash = strrchr(entry.path, '/');
    const char *name = slash ? slash + 1 : entry.path;
    if (entry.type == NOB_FILE_DIRECTORY && entry.level &&
        (!strcmp(name, ".git") || !strcmp(name, ".phi") || !strcmp(name, VOID_DIR))) {
        *entry.action = NOB_WALK_SKIP;
    } else if (entry.type == NOB_FILE_REGULAR && strcmp(entry.path, "./nob.c")) {
        Project_Inputs *inputs = entry.data;
        if (is_source(name, ".c")) nob_da_append(&inputs->sources, nob_temp_strdup(entry.path + 2));
        else if (is_source(name, ".h")) nob_da_append(&inputs->headers, nob_temp_strdup(entry.path + 2));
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
        if (!directory && (type != NOB_FILE_REGULAR ||
            (!is_source(path, ".c") && !is_source(path, ".h")))) {
            void_fail("-f requires a .c or .h file");
        }
        const char *relative = path + root_length;
        target = nob_temp_strdup(*relative ? relative + 1 : relative);
        free(path);
    }

    Project_Inputs inputs = {0};
    enum { SOURCES, HEADERS };
    struct {
        Nob_File_Paths *paths;
        bool *selected;
    } groups[] = {
        [SOURCES] = {&inputs.sources, NULL},
        [HEADERS] = {&inputs.headers, NULL},
    };
    int result = EXIT_FAILURE;
    if (!nob_walk_dir(".", collect_source, .data = &inputs)) goto defer;

    bool scoped = target && *target;
    size_t length = scoped ? strlen(target) : 0;
    bool matched = false;
    for (size_t i = 0; i < NOB_ARRAY_LEN(groups); ++i) {
        Nob_File_Paths *paths = groups[i].paths;
        if (paths->count > 1) qsort(paths->items, paths->count, sizeof *paths->items, compare_sources);
        if (scoped && paths->count) {
            bool *selected = calloc(paths->count, sizeof *selected);
            if (!selected) void_fail("out of memory");
            groups[i].selected = selected;
            for (size_t j = 0; j < paths->count; ++j) {
                const char *path = paths->items[j];
                selected[j] = directory
                    ? !strncmp(path, target, length) && path[length] == '/'
                    : !strcmp(path, target);
                matched |= selected[j];
            }
        }
        nob_da_append(paths, NULL);
    }
    if (scoped && !matched) {
        nob_log(NOB_ERROR, "No project C or H sources match %s", argv[3]);
        goto defer;
    }
    result = void_generate_many_headers(inputs.sources.items, inputs.headers.items,
        groups[SOURCES].selected, groups[HEADERS].selected, VOID_DEFAULT_JOBS);

defer:
    for (size_t i = 0; i < NOB_ARRAY_LEN(groups); ++i) {
        free(groups[i].selected);
        nob_da_free(*groups[i].paths);
    }
    return result;
}

static void print_help(void)
{
    puts("Usage: ./nob [COMMAND | SOURCE.c ... [HEADER.h ...]]\n"
         "\n"
         "Commands:\n"
         "  (no arguments)     Generate and compile the default sources. (./nob)\n"
         "  build              Compile using existing headers without calling Phi. (./nob build)\n"
         "  void               Generate all project headers for VOID_BLOCKs without compiling. (./nob void)\n"
         "  void -f FILE      Generate only for the specified .c or .h file. (./nob void -f sequences.h)\n"
         "  void -d DIRECTORY  Generate recursively in a relative directory. (./nob void -d ./)\n"
         "  help, -h, --help   Show this help. (./nob help)\n"
         "  SOURCE.c ...      Generate listed .c and .h inputs, then compile only .c files.\n"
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
    const char *demo_headers[] = {"sequences.h", NULL};
    int status;
    if (compile_only) {
        void_mkdir(VOID_DIR);
        void_mkdir(VOID_OUTPUT);
        for (size_t i = 0; demo_sources[i]; ++i) nob_cmd_append(&compiler, demo_sources[i]);
        nob_cmd_append(&compiler, "-iquote", VOID_GENERATED, "-o", VOID_OUTPUT "/main");
        status = nob_cmd_run_opt(&compiler, (Nob_Cmd_Opt){0}) ? EXIT_SUCCESS : EXIT_FAILURE;
    } else {
        Project_Inputs inputs = {0};
        for (int i = 1; i < argc; ++i) {
            if (is_source(argv[i], ".c")) nob_da_append(&inputs.sources, argv[i]);
            else if (is_source(argv[i], ".h")) nob_da_append(&inputs.headers, argv[i]);
            else void_fail("expected .c or .h inputs");
        }
        if (argc > 1) {
            nob_da_append(&inputs.sources, NULL);
            nob_da_append(&inputs.headers, NULL);
        }
        nob_cmd_append(&compiler, NULL);
        const char *const *sources = argc == 1 ? demo_sources : inputs.sources.items;
        const char *const *headers = argc == 1 ? demo_headers : inputs.headers.items;
        status = void_build_many_headers(sources, headers, compiler.items, VOID_DEFAULT_JOBS);
        nob_da_free(inputs.sources);
        nob_da_free(inputs.headers);
    }
    nob_cmd_free(compiler);
    return status;
}
