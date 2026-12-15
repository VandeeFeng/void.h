#ifndef VOID_H
#define VOID_H

typedef struct Agent {
    const char *model;
    const char *prompt;
    const char *agent;
    const char *provider;
    const char *arg;
} Agent;

typedef struct AgentBlock {
    const Agent *agent;
    const char *prompt;
} AgentBlock;

#define AGENT_BLOCK(block) \
    _Static_assert(0, "AGENT_BLOCK " #block " must be expanded with ./nob")

#ifdef VOID_BUILD

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define VOID_DIR ".void"
#define VOID_GENERATED VOID_DIR "/generated"
#define VOID_OUTPUT VOID_DIR "/build"
#define VOID_IDENTIFIER "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_"

static void void_fail(const char *message)
{
    fprintf(stderr, "void: %s\n", message);
    exit(EXIT_FAILURE);
}

static void void_mkdir(const char *path)
{
    if (mkdir(path, 0777) < 0 && errno != EEXIST) {
        perror(path);
        exit(EXIT_FAILURE);
    }
}

static char void_stage[] = VOID_OUTPUT "/.stage-XXXXXX";
static char void_stage_fragments[256];

static void void_remove_flat(const char *path)
{
    DIR *directory = opendir(path);
    if (!directory) return;
    struct dirent *entry;
    while ((entry = readdir(directory))) {
        if (strcmp(entry->d_name, ".") && strcmp(entry->d_name, "..")) {
            unlinkat(dirfd(directory), entry->d_name, 0);
        }
    }
    closedir(directory);
    rmdir(path);
}

static void void_clean_stage(void)
{
    void_remove_flat(void_stage_fragments);
    char path[sizeof void_stage + sizeof "/generated"];
    snprintf(path, sizeof path, "%s/generated", void_stage);
    rmdir(path);
    snprintf(path, sizeof path, "%s/build", void_stage);
    void_remove_flat(path);
    void_remove_flat(void_stage);
}

static void void_publish(const char *source, const char *destination)
{
    if (rename(source, destination) < 0) {
        perror(destination);
        exit(EXIT_FAILURE);
    }
}

static void void_redirect(const char *path, int destination)
{
    if (!path) return;
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) {
        perror(path);
        _exit(126);
    }
    if (fd != destination) {
        if (dup2(fd, destination) < 0) _exit(126);
        close(fd);
    }
}

static void void_print_arg(const char *arg)
{
    const char *safe = VOID_IDENTIFIER "-./:@=+,";
    if (*arg && !arg[strspn(arg, safe)]) {
        fputs(arg, stderr);
        return;
    }
    fputc('\'', stderr);
    for (; *arg; ++arg) {
        if (*arg == '\'') fputs("'\\''", stderr);
        else fputc(*arg, stderr);
    }
    fputc('\'', stderr);
}

/* Mirror Phi's stdout to the log without changing the staged fragment. */
static bool void_capture(int fd, FILE *fragment)
{
    char buffer[4096];
    bool success = true;
    char last = '\n';
    for (;;) {
        ssize_t length = read(fd, buffer, sizeof buffer);
        if (length == 0) break;
        if (length < 0) {
            if (errno == EINTR) continue;
            perror("void: read Phi output");
            success = false;
            break;
        }
        fwrite(buffer, 1, (size_t)length, stderr);
        fflush(stderr);
        if (success && fwrite(buffer, 1, (size_t)length, fragment) != (size_t)length) {
            perror("void: write fragment");
            success = false;
        }
        last = buffer[length - 1];
    }
    if (last != '\n') fputc('\n', stderr);
    return success;
}

static bool void_run(const char *const args[], const char *output, const char *errors)
{
    fputs("void: $", stderr);
    for (size_t i = 0; args[i]; ++i) {
        fputc(' ', stderr);
        if (output && !args[i + 1]) fputs("<prompt>", stderr);
        else void_print_arg(args[i]);
    }
    fputc('\n', stderr);
    fflush(stderr);

    int stream[2];
    FILE *fragment = NULL;
    if (output) {
        int fd = open(output, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
        if (fd < 0) {
            perror(output);
            return false;
        }
        fragment = fdopen(fd, "w");
        if (!fragment) {
            perror(output);
            close(fd);
            return false;
        }
        if (pipe(stream) < 0) {
            perror("void: pipe");
            fclose(fragment);
            return false;
        }
    }

    pid_t child = fork();
    if (child < 0) void_fail("fork failed");
    if (child == 0) {
        if (fragment) {
            close(stream[0]);
            if (stream[1] != STDOUT_FILENO) {
                if (dup2(stream[1], STDOUT_FILENO) < 0) {
                    perror("void: redirect Phi output");
                    _exit(126);
                }
                close(stream[1]);
            }
        }
        void_redirect(errors, STDERR_FILENO);
        execvp(args[0], (char *const *)args);
        perror(args[0]);
        _exit(127);
    }

    bool captured = true;
    if (fragment) {
        close(stream[1]);
        captured = void_capture(stream[0], fragment);
        close(stream[0]);
        if (fclose(fragment) != 0) {
            perror(output);
            captured = false;
        }
    }

    int status;
    while (waitpid(child, &status, 0) < 0) {
        if (errno != EINTR) void_fail("waitpid failed");
    }
    return captured && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

/* The build reader accepts literal fields on separate lines, not C expressions. */
static char *void_string_field(char *line, const char *field)
{
    line += strspn(line, " \t");
    size_t length = strlen(field);
    if (strncmp(line, field, length) != 0) return NULL;
    line += length;
    line += strspn(line, " \t");
    if (*line++ != '=') return NULL;
    line += strspn(line, " \t");
    if (*line++ != '"') return NULL;
    char *value = line;
    char *out = line;
    while (*line && *line != '"' && *line != '\n') {
        char ch = *line++;
        if (ch == '\\') {
            switch (*line++) {
            case 'n': ch = '\n'; break;
            case 'r': ch = '\r'; break;
            case 't': ch = '\t'; break;
            case '\\': ch = '\\'; break;
            case '"': ch = '"'; break;
            default: void_fail("unsupported escape in Agent or AgentBlock");
            }
        }
        *out++ = ch;
    }
    if (*line++ != '"' || strspn(line, " \t\r\n,") != strlen(line)) {
        void_fail("expected one string literal per field");
    }
    *out = '\0';
    char *copy = strdup(value);
    if (!copy) void_fail("out of memory");
    return copy;
}

static void void_read_decl(FILE *input, long limit, const char *type,
    const char *name, const char *field, char **value, char **prompt,
    char **phi_agent, char **provider, char **arg)
{
    rewind(input);
    char *line = NULL;
    size_t capacity = 0;
    int found = 0;
    while (ftell(input) < limit && getline(&line, &capacity, input) >= 0) {
        char *decl = line + strspn(line, " \t");
        if (!strncmp(decl, "static ", 7)) decl += 7 + strspn(decl + 7, " \t");
        if (!strncmp(decl, "const ", 6)) decl += 6 + strspn(decl + 6, " \t");
        char label[121], ident[121];
        int body = 0;
        if (sscanf(decl, "%120s %120[" VOID_IDENTIFIER "] = {%n", label, ident, &body) != 2 ||
            !body || strcmp(type, label) || strcmp(name, ident)) continue;
        if (found++) void_fail("duplicate Agent or AgentBlock declaration");
        if (strspn(decl + body, " \t\r\n") != strlen(decl + body)) {
            void_fail("expected fields on separate lines");
        }
        int closed = 0;
        while (ftell(input) < limit && getline(&line, &capacity, input) >= 0) {
            char *entry = line + strspn(line, " \t");
            if (!strncmp(entry, "};", 2)) { closed = 1; break; }
            if (!*value && !strcmp(field, ".agent")) {
                int end = 0;
                if (sscanf(entry, ".agent = &%120[" VOID_IDENTIFIER "]%n", ident, &end) == 1 &&
                    end && strspn(entry + end, " \t\r\n,") == strlen(entry + end)) {
                    *value = strdup(ident);
                    if (!*value) void_fail("out of memory");
                }
            } else if (!*value) {
                *value = void_string_field(entry, field);
            }
            if (!*prompt) *prompt = void_string_field(entry, ".prompt");
            if (phi_agent && !*phi_agent) *phi_agent = void_string_field(entry, ".agent");
            if (provider && !*provider) *provider = void_string_field(entry, ".provider");
            if (arg && !*arg) *arg = void_string_field(entry, ".arg");
        }
        if (!closed) void_fail("unterminated Agent or AgentBlock declaration");
    }
    free(line);
    if (!found || (!phi_agent && (!*value || !**value || !*prompt))) {
        fprintf(stderr, "void: missing or unsupported %s declaration: %s\n", type, name);
        exit(EXIT_FAILURE);
    }
}

static bool void_run_phi(const char *args[], const char *output, const char *agent)
{
    if (!agent || !*agent) {
        args[2] = args[0];
        return void_run(args + 2, output, NULL);
    }

    char diagnostics[sizeof void_stage + sizeof "/phi.stderr"];
    snprintf(diagnostics, sizeof diagnostics, "%s/phi.stderr", void_stage);
    bool success = void_run(args, output, diagnostics);
    FILE *errors = fopen(diagnostics, "r");
    if (!errors) void_fail("cannot read Phi diagnostics");
    unlink(diagnostics);

    char *line = NULL;
    size_t capacity = 0;
    const char *prefix = "Error: unknown or invalid agent \"";
    size_t prefix_size = strlen(prefix);
    size_t name_size = strlen(agent);
    int missing = !success && getline(&line, &capacity, errors) >= 0 &&
        strncmp(line, prefix, prefix_size) == 0 &&
        strncmp(line + prefix_size, agent, name_size) == 0 &&
        strcmp(line + prefix_size + name_size, "\"\n") == 0;
    free(line);
    if (!missing) {
        rewind(errors);
        int byte;
        while ((byte = fgetc(errors)) != EOF) fputc(byte, stderr);
    }
    fclose(errors);
    if (!missing) return success;

    fprintf(stderr, "void: Phi Agent '%s' not found; retrying without --agent\n", agent);
    args[2] = args[0];
    return void_run(args + 2, output, NULL);
}

static bool void_run_override(const char *args[], const char *output,
    const char *agent_name, const char *prompt)
{
    const char prefix[] = ".phi/agents/void-";
    char directory[sizeof prefix + 120];
    snprintf(directory, sizeof directory, "%s%s", prefix, agent_name);
    char *name = directory + sizeof ".phi/agents/" - 1;
    for (char *ch = name; *ch; ++ch) {
        if (*ch >= 'A' && *ch <= 'Z') *ch += 'a' - 'A';
        else if (*ch == '_') *ch = '-';
    }

    void_mkdir(".phi");
    void_mkdir(".phi/agents");
    if (mkdir(directory, 0700) < 0) {
        if (errno == EEXIST) {
            fprintf(stderr, "void: temporary Phi Agent directory already exists: %s\n", directory);
        } else {
            perror(directory);
        }
        return false;
    }
    char definition[sizeof directory + sizeof "/agent.md"];
    snprintf(definition, sizeof definition, "%s/agent.md", directory);

    FILE *file = fopen(definition, "w");
    int success = 0;
    if (!file) {
        perror(definition);
    } else {
        int written = fprintf(file, "---\nname: %s\ndescription: Generate C statements\n---\n%s\n", name, prompt);
        if (fclose(file) != 0 || written < 0) {
            fprintf(stderr, "void: cannot write temporary Phi Agent: %s\n", definition);
        } else {
            args[2] = name;
            success = void_run(args, output, NULL);
            args[2] = NULL;
        }
        unlink(definition);
    }
    rmdir(directory);
    return success;
}

typedef enum Void_Arg_Kind {
    VOID_FLAG, VOID_TEXT, VOID_COUNT, VOID_TEMPERATURE, VOID_THINKING, VOID_LIST
} Void_Arg_Kind;

static bool void_valid_arg(Void_Arg_Kind kind, const char *value)
{
    if (kind == VOID_FLAG) return value == NULL;
    if (!value || !*value || *value == '-') return false;
    if (kind == VOID_COUNT) {
        if (value[strspn(value, "0123456789")]) return false;
        errno = 0;
        uintmax_t count = strtoumax(value, NULL, 10);
        return errno == 0 && count > 0 && count <= UINT64_MAX;
    }
    if (kind == VOID_TEMPERATURE) {
        if (value[strspn(value, "0123456789.eE+-")]) return false;
        char *end;
        errno = 0;
        double temperature = strtod(value, &end);
        return errno == 0 && end != value && !*end && temperature >= 0 && temperature <= 2;
    }
    if (kind == VOID_THINKING) {
        const char *levels[] = {"off", "minimal", "low", "medium", "high", "xhigh", "max"};
        for (size_t i = 0; i < sizeof levels / sizeof *levels; ++i) {
            if (!strcmp(value, levels[i])) return true;
        }
        return false;
    }
    if (kind == VOID_LIST) {
        while (*value) {
            size_t length = strspn(value, VOID_IDENTIFIER "-:.*");
            if (!length || *value == '-') return false;
            value += length;
            if (!*value) return true;
            if (*value++ != ',') return false;
        }
        return false;
    }
    return true;
}

static void void_generate(const char *path, const char *id, const char *source,
    const char *agent_name, const Agent *agent, const char *block_prompt)
{
    const char *format = "Implement only AGENT_BLOCK(%s) in the attached C source. "
        "Print only the C statements for that position, without Markdown or explanation.\n\nTask: %s";
    size_t prompt_size = strlen(format) + strlen(id) + strlen(block_prompt) + 1;
    char *prompt = malloc(prompt_size);
    if (!prompt) void_fail("out of memory");
    snprintf(prompt, prompt_size, format, id, block_prompt);

    enum { AGENT, PROVIDER, MODEL, SWITCH, NO_SWITCH, TOOLS, NO_TOOLS };
    struct {
        const char *name;
        const char *alias;
        Void_Arg_Kind kind;
        const char *value;
        bool enabled;
    } options[] = {
        [AGENT] = {"--agent", NULL, VOID_TEXT, agent->agent, false},
        [PROVIDER] = {"--provider", NULL, VOID_TEXT, agent->provider, agent->provider != NULL},
        [MODEL] = {"--model", NULL, VOID_TEXT, agent->model, true},
        [SWITCH] = {"--switch", NULL, VOID_TEXT, NULL, false},
        [NO_SWITCH] = {"--no-switch", NULL, VOID_FLAG, NULL, true},
        [TOOLS] = {"--tools", "-t", VOID_LIST, "bash,read", true},
        [NO_TOOLS] = {"--no-tools", NULL, VOID_FLAG, NULL, false},
        {"--no-session", NULL, VOID_FLAG, NULL, true},
        {"--no-context-files", "-n", VOID_FLAG, NULL, true},
        {"--exclude-tools", NULL, VOID_LIST, NULL, false},
        {"--models", NULL, VOID_TEXT, NULL, false},
        {"--max-tokens", NULL, VOID_COUNT, NULL, false},
        {"--temperature", NULL, VOID_TEMPERATURE, NULL, false},
        {"--thinking", NULL, VOID_THINKING, NULL, false},
        {"--sandbox", NULL, VOID_FLAG, NULL, false},
        {"--log-file", NULL, VOID_TEXT, NULL, false},
    };
    const size_t option_count = sizeof options / sizeof *options;
    char *extra = strdup(agent->arg ? agent->arg : "");
    if (!extra) void_fail("out of memory");
    const char *space = " \t\r\n\v\f";
    char *state = NULL;
    char *word = strtok_r(extra, space, &state);
    while (word) {
        if (!strcmp(word, "--")) break;
        char *value = strchr(word, '=');
        if (value) *value++ = '\0';
        size_t index = 0;
        while (index < option_count && strcmp(word, options[index].name) &&
            (!options[index].alias || strcmp(word, options[index].alias))) ++index;
        word = strtok_r(NULL, space, &state);
        if (index == option_count) continue;
        if (!value && options[index].kind != VOID_FLAG && word && *word != '-') {
            value = word;
            word = strtok_r(NULL, space, &state);
        }
        if (!void_valid_arg(options[index].kind, value)) continue;
        options[index].value = value;
        options[index].enabled = true;
        switch (index) {
        case SWITCH: options[NO_SWITCH].enabled = false; break;
        case NO_SWITCH: options[SWITCH].enabled = false; break;
        case TOOLS: options[NO_TOOLS].enabled = false; break;
        case NO_TOOLS: options[TOOLS].enabled = false; break;
        }
    }
    if (!void_valid_arg(VOID_TEXT, options[MODEL].value)) void_fail("expected a Phi model");
    if (options[PROVIDER].enabled && !*options[PROVIDER].value) {
        void_fail("Agent.provider must not be empty");
    }

    const char *args[3 + 2 * (sizeof options / sizeof *options) + 5] = {
        "phi", "--agent", options[AGENT].value
    };
    size_t count = 3;
    for (size_t i = 1; i < option_count; ++i) {
        if (!options[i].enabled) continue;
        args[count++] = options[i].name;
        if (options[i].value) args[count++] = options[i].value;
    }
    args[count++] = "--print";
    args[count++] = "--";
    args[count++] = source;
    args[count++] = prompt;
    args[count] = NULL;
    fprintf(stderr, "void: generating AGENT_BLOCK(%s)\n", id);
    bool success;
    if (agent->prompt && !options[AGENT].enabled) {
        if (!agent->prompt[strspn(agent->prompt, " \t\r\n")]) {
            void_fail("Agent.prompt override must not be empty");
        }
        success = void_run_override(args, path, agent_name, agent->prompt);
    } else {
        success = void_run_phi(args, path, options[AGENT].value);
    }
    free(extra);
    free(prompt);
    if (!success) {
        fprintf(stderr, "void: Phi failed for AGENT_BLOCK(%s)\n", id);
        exit(EXIT_FAILURE);
    }

    FILE *fragment = fopen(path, "r");
    if (!fragment) void_fail("cannot read generated fragment");
    int byte;
    do {
        byte = fgetc(fragment);
    } while (byte != EOF && isspace(byte));
    bool read_failed = ferror(fragment);
    fclose(fragment);
    if (read_failed) void_fail("cannot read generated fragment");
    if (byte == EOF) {
        fprintf(stderr, "void: Phi produced no code for AGENT_BLOCK(%s)\n", id);
        exit(EXIT_FAILURE);
    }
    fprintf(stderr, "void: staged fragment %s\n", path);
}

/* The caller supplies a NULL-terminated compiler command without input or output paths. */
static int void_build(const char *source, const char *const compiler[])
{
    if (!compiler || !compiler[0] || !*compiler[0]) void_fail("expected a compiler command");

    const char *slash = strrchr(source, '/');
    const char *name = slash ? slash + 1 : source;
    size_t name_length = strlen(name);
    if (name_length <= 2 || name_length > 120 || strcmp(name + name_length - 2, ".c") ||
        strspn(name, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-") != name_length) {
        void_fail("expected a .c filename using letters, digits, _, . or -");
    }

    FILE *input = fopen(source, "r");
    if (!input) {
        perror(source);
        return EXIT_FAILURE;
    }

    char fragments[256], combined[256], binary[256];
    snprintf(fragments, sizeof fragments, VOID_GENERATED "/%s", name);
    snprintf(combined, sizeof combined, VOID_OUTPUT "/%s", name);
    snprintf(binary, sizeof binary, VOID_OUTPUT "/%.*s", (int)name_length - 2, name);
    void_mkdir(VOID_DIR);
    void_mkdir(VOID_GENERATED);
    void_mkdir(VOID_OUTPUT);
    if (!mkdtemp(void_stage)) void_fail("cannot create staging directory");
    if (atexit(void_clean_stage) != 0) void_fail("cannot register staging cleanup");

    char stage_generated[sizeof void_stage + sizeof "/generated"];
    char stage_build[sizeof void_stage + sizeof "/build"];
    snprintf(stage_generated, sizeof stage_generated, "%s/generated", void_stage);
    snprintf(stage_build, sizeof stage_build, "%s/build", void_stage);
    snprintf(void_stage_fragments, sizeof void_stage_fragments, "%s/%s", stage_generated, name);
    void_mkdir(stage_generated);
    void_mkdir(void_stage_fragments);
    void_mkdir(stage_build);
    char stage_source[256], stage_binary[256];
    snprintf(stage_source, sizeof stage_source, "%s/%s", stage_build, name);
    snprintf(stage_binary, sizeof stage_binary, "%s/%.*s", stage_build, (int)name_length - 2, name);

    char *attachment = malloc(strlen(source) + 4);
    if (!attachment) void_fail("out of memory");
    sprintf(attachment, "%s%s", source[0] == '/' ? "@" : "@./", source);

    FILE *decls = fopen(source, "r");
    if (!decls) void_fail("cannot read declarations");
    FILE *output = fopen(stage_source, "w");
    if (!output) void_fail("cannot write combined source");

    char *line = NULL;
    size_t capacity = 0;
    while (getline(&line, &capacity, input) >= 0) {
        char id[121];
        int end = 0;
        if (sscanf(line, " AGENT_BLOCK( %120[" VOID_IDENTIFIER "] ); %n", id, &end) == 1 &&
            end && !line[end]) {
            long limit = ftell(input) - (long)strlen(line);
            char *agent = NULL, *block_prompt = NULL, *model = NULL, *agent_prompt = NULL;
            char *phi_agent = NULL, *provider = NULL, *arg = NULL;
            void_read_decl(decls, limit, "AgentBlock", id, ".agent", &agent, &block_prompt, NULL, NULL, NULL);
            void_read_decl(decls, limit, "Agent", agent, ".model", &model, &agent_prompt,
                &phi_agent, &provider, &arg);
            char fragment[512];
            snprintf(fragment, sizeof fragment, "%s/%s.inc", void_stage_fragments, id);
            const Agent config = {
                .model = model, .prompt = agent_prompt, .agent = phi_agent, .provider = provider, .arg = arg
            };
            void_generate(fragment, id, attachment, agent, &config, block_prompt);
            free(arg);
            free(provider);
            free(phi_agent);
            free(agent);
            free(block_prompt);
            free(model);
            free(agent_prompt);
            fprintf(output,
                "_Static_assert(_Generic(&(%s), AgentBlock *: 1, const AgentBlock *: 1, default: 0), "
                "\"AGENT_BLOCK requires an AgentBlock\");\n"
                "#include \"../generated/%s/%s.inc\"\n", id, name, id);
        } else {
            fputs(line, output);
        }
    }
    if (ferror(input) || !feof(input)) void_fail("cannot read source");
    fclose(input);
    fclose(decls);
    free(line);
    free(attachment);
    if (ferror(output) || fclose(output) != 0) void_fail("cannot write combined source");

    size_t dir_length = slash ? (size_t)(slash - source) + 1 : 1;
    char *source_dir = strndup(slash ? source : ".", dir_length);
    if (!source_dir) void_fail("out of memory");
    const char *paths[] = {"-iquote", source_dir, stage_source, "-o", stage_binary, NULL};
    size_t compiler_count = 0;
    while (compiler[compiler_count]) ++compiler_count;
    const char **args = malloc(compiler_count * sizeof *args + sizeof paths);
    if (!args) void_fail("out of memory");
    memcpy(args, compiler, compiler_count * sizeof *args);
    memcpy(args + compiler_count, paths, sizeof paths);
    fprintf(stderr, "void: compiling and linking %s\n", source);
    bool success = void_run(args, NULL, NULL);
    free(args);
    free(source_dir);
    if (!success) {
        fputs("void: compilation or linking failed\n", stderr);
        return EXIT_FAILURE;
    }

    void_mkdir(fragments);
    DIR *directory = opendir(void_stage_fragments);
    if (!directory) void_fail("cannot read staged fragments");
    struct dirent *entry;
    while ((entry = readdir(directory))) {
        if (entry->d_name[0] == '.') continue;
        char from[sizeof void_stage_fragments + sizeof entry->d_name + 1];
        char to[sizeof fragments + sizeof entry->d_name + 1];
        snprintf(from, sizeof from, "%s/%s", void_stage_fragments, entry->d_name);
        snprintf(to, sizeof to, "%s/%s", fragments, entry->d_name);
        void_publish(from, to);
    }
    closedir(directory);
    void_publish(stage_source, combined);
    void_publish(stage_binary, binary);
    fprintf(stderr, "void: published %s, %s and %s\n", fragments, combined, binary);
    return EXIT_SUCCESS;
}

#endif
#endif
