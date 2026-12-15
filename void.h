/* void.h - MIT License - https://github.com/VandeeFeng/void.h

   Use Phi to generate C snippets for AGENT_BLOCK markers at build time.

   # Quick Example

   main.c:

   ```c
   #include <stdio.h>
   #include "void.h"

   #ifndef VOID_BLOCKS_INCLUDED
   #include ".void/VOID/main.h"
   #endif

   static const Agent agent = {
       .model = "openrouter/free",
   };

   int main(void)
   {
       const AgentBlock greeting = {
           .agent = &agent,
           .prompt = "Print a greeting using puts.",
       };
       AGENT_BLOCK(greeting);
       return 0;
   }
   ```

   build.c:

   ```c
   #define _POSIX_C_SOURCE 200809L
   #define VOID_BUILD
   #include "void.h"

   int main(void)
   {
       const char *compiler[] = {"cc", "-std=c11", NULL};
       return void_build("main.c", compiler);
   }
   ```

   Configure Phi, then run:

   ```sh
   cc -std=c11 build.c -o build
   ./build
   ./.void/build/main
   ```

   See the repository README for configuration and multi-source builds.
*/

#ifndef VOID_H
#define VOID_H

#include <stdbool.h>

typedef struct Agent {
    const char *model;
    const char *prompt;
    const char *agent;
    const char *provider;
    const char *arg;
    bool global;
} Agent;

extern const Agent global_agent;

typedef struct AgentBlock {
    const Agent *agent;
    const char *prompt;
} AgentBlock;

#define AGENT_BLOCK(block) \
    _Static_assert(_Generic(&(block), AgentBlock *: 1, const AgentBlock *: 1, default: 0), \
        "AGENT_BLOCK requires an AgentBlock"); \
    VOID_BLOCK_##block

#ifdef VOID_BUILD

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define VOID_DIR ".void"
#define VOID_GENERATED VOID_DIR "/VOID"
#define VOID_OUTPUT VOID_DIR "/build"
#define VOID_IDENTIFIER "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_"

enum { VOID_DEFAULT_JOBS = 4 };

static void void_fail(const char *message)
{
    fprintf(stderr, "void: %s\n", message);
    exit(EXIT_FAILURE);
}

static void void_close_output(FILE *file, const char *message)
{
    bool failed = ferror(file);
    if (fclose(file) != 0 || failed) void_fail(message);
}

static void void_mkdir(const char *path)
{
    if (mkdir(path, 0777) < 0 && errno != EEXIST) {
        perror(path);
        exit(EXIT_FAILURE);
    }
}

static char void_stage[sizeof VOID_OUTPUT "/.stage-XXXXXX"];
static pid_t void_stage_owner;

static void void_clean_stage(void)
{
    if (getpid() != void_stage_owner) return;
    DIR *directory = opendir(void_stage);
    if (!directory) return;
    struct dirent *entry;
    while ((entry = readdir(directory))) {
        if (strcmp(entry->d_name, ".") && strcmp(entry->d_name, "..")) {
            unlinkat(dirfd(directory), entry->d_name, 0);
        }
    }
    closedir(directory);
    rmdir(void_stage);
}

static void *void_grow(void *items, size_t *capacity, size_t width)
{
    if (*capacity > SIZE_MAX / width / 2) void_fail("too many build inputs");
    *capacity = *capacity ? *capacity * 2 : 8;
    void *next = realloc(items, *capacity * width);
    if (!next) void_fail("out of memory");
    return next;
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

static void void_print_arg(FILE *log, const char *arg)
{
    const char *safe = VOID_IDENTIFIER "-./:@=+,";
    if (*arg && !arg[strspn(arg, safe)]) {
        fputs(arg, log);
        return;
    }
    fputc('\'', log);
    for (; *arg; ++arg) {
        if (*arg == '\'') fputs("'\\''", log);
        else fputc(*arg, log);
    }
    fputc('\'', log);
}

static pid_t void_wait(pid_t child, int *status, int flags)
{
    pid_t result;
    do {
        result = waitpid(child, status, flags);
    } while (result < 0 && errno == EINTR);
    return result;
}

static int void_run(const char *const args[], const char *output, const char *errors)
{
    char *line = NULL;
    size_t length = 0;
    FILE *log = open_memstream(&line, &length);
    if (!log) void_fail("cannot allocate command log");
    fputs("void: $", log);
    for (size_t i = 0; args[i]; ++i) {
        fputc(' ', log);
        if (output && !args[i + 1]) fputs("<prompt>", log);
        else void_print_arg(log, args[i]);
    }
    fputc('\n', log);
    void_close_output(log, "cannot format command log");
    // Emit the complete command in one write instead of interleaving arguments from workers.
    ssize_t written;
    do {
        written = write(STDERR_FILENO, line, length);
    } while (written < 0 && errno == EINTR);
    free(line);

    pid_t child = fork();
    if (child < 0) void_fail("fork failed");
    if (child == 0) {
        void_redirect(errors, STDERR_FILENO);
        void_redirect(output, STDOUT_FILENO);
        execvp(args[0], (char *const *)args);
        perror(args[0]);
        _exit(127);
    }

    int status;
    if (void_wait(child, &status, 0) < 0) void_fail("waitpid failed");
    return status;
}

static bool void_phi_ok(int status)
{
    if (WIFEXITED(status)) {
        int code = WEXITSTATUS(status);
        if (code == 0) return true;
        fprintf(stderr, "void: Phi exited with code %d\n", code);
    } else if (WIFSIGNALED(status)) {
        fprintf(stderr, "void: Phi terminated by signal %d\n", WTERMSIG(status));
    }
    return false;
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

static bool void_run_phi(const char *args[], const char *output, const char *agent)
{
    if (!agent || !*agent) {
        args[2] = args[0];
        return void_phi_ok(void_run(args + 2, output, NULL));
    }

    char diagnostics[256];
    snprintf(diagnostics, sizeof diagnostics, "%s.stderr", output);
    int status = void_run(args, output, diagnostics);
    FILE *errors = fopen(diagnostics, "r");
    if (!errors) void_fail("cannot read Phi diagnostics");
    unlink(diagnostics);

    char *line = NULL;
    size_t capacity = 0;
    const char *prefix = "Error: unknown or invalid agent \"";
    size_t prefix_size = strlen(prefix);
    size_t name_size = strlen(agent);
    bool missing = WIFEXITED(status) && WEXITSTATUS(status) != 0 &&
        getline(&line, &capacity, errors) >= 0 &&
        strncmp(line, prefix, prefix_size) == 0 &&
        strncmp(line + prefix_size, agent, name_size) == 0 &&
        strcmp(line + prefix_size + name_size, "\"\n") == 0;
    free(line);
    if (!missing) {
        rewind(errors);
        char buffer[4096];
        size_t length;
        while ((length = fread(buffer, 1, sizeof buffer, errors)) > 0) {
            fwrite(buffer, 1, length, stderr);
        }
    }
    fclose(errors);
    if (!missing) return void_phi_ok(status);

    fprintf(stderr, "void: Phi Agent '%s' not found; retrying without --agent\n", agent);
    args[2] = args[0];
    return void_phi_ok(void_run(args + 2, output, NULL));
}

static bool void_run_override(const char *args[], const char *output,
    const char *agent_name, const char *prompt)
{
    char directory[256];
    snprintf(directory, sizeof directory, ".phi/agents/%s", agent_name);

    void_mkdir(".phi");
    void_mkdir(".phi/agents");
    if (mkdir(directory, 0700) < 0 && errno != EEXIST) {
        perror(directory);
        return false;
    }
    char definition[sizeof directory + sizeof "/agent.md"];
    char pending[sizeof directory + sizeof "/.agent-XXXXXX"];
    snprintf(definition, sizeof definition, "%s/agent.md", directory);
    snprintf(pending, sizeof pending, "%s/.agent-XXXXXX", directory);

    int fd = mkstemp(pending);
    if (fd < 0) {
        perror(pending);
        return false;
    }
    FILE *file = fdopen(fd, "w");
    if (!file) {
        perror(pending);
        close(fd);
        unlink(pending);
        return false;
    }
    int written = fprintf(file, "---\nname: %s\ndescription: Generate C snippets\n---\n%s\n", agent_name, prompt);
    if (fclose(file) != 0 || written < 0) {
        fprintf(stderr, "void: cannot write Phi Agent: %s\n", definition);
        unlink(pending);
        return false;
    }
    if (rename(pending, definition) < 0) {
        perror(definition);
        unlink(pending);
        return false;
    }
    args[2] = agent_name;
    bool success = void_phi_ok(void_run(args, output, NULL));
    args[2] = NULL;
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

static void void_generate(const char *path, const char *agent_name, const char *override_name,
    const Agent *agent, const char *const attachments[], size_t attachment_count, const char *prompt)
{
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
    char *extra = NULL;
    if (agent->arg && *agent->arg) {
        extra = strdup(agent->arg);
        if (!extra) void_fail("out of memory");
    }
    const char *space = " \t\r\n\v\f";
    char *state = NULL;
    char *word = extra ? strtok_r(extra, space, &state) : NULL;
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

    const char **args = calloc(3 + 2 * option_count + 4 + attachment_count, sizeof *args);
    if (!args) void_fail("out of memory");
    args[0] = "phi";
    args[1] = "--agent";
    args[2] = options[AGENT].value;
    size_t count = 3;
    for (size_t i = 1; i < option_count; ++i) {
        if (!options[i].enabled) continue;
        args[count++] = options[i].name;
        if (options[i].value) args[count++] = options[i].value;
    }
    args[count++] = "--print";
    args[count++] = "--";
    for (size_t i = 0; i < attachment_count; ++i) args[count++] = attachments[i];
    args[count++] = prompt;
    args[count] = NULL;
    bool success;
    if (agent->prompt && !options[AGENT].enabled) {
        if (!agent->prompt[strspn(agent->prompt, " \t\r\n")]) {
            void_fail("Agent.prompt override must not be empty");
        }
        success = void_run_override(args, path, override_name, agent->prompt);
    } else {
        success = void_run_phi(args, path, options[AGENT].value);
    }
    free(extra);
    free(args);
    if (!success) {
        fprintf(stderr, "void: Phi failed for Agent %s\n", agent_name);
        exit(EXIT_FAILURE);
    }
}

static void void_write_block(FILE *header, const char *id, FILE *fragment,
    const char *terminator, char **buffer, size_t *capacity)
{
    fprintf(header, "#define VOID_BLOCK_%s", id);
    bool in_comment = false;
    bool nonempty = false;
    size_t line_number = 0;
    ssize_t length;
    bool closed = false;
    size_t terminator_length = terminator ? strlen(terminator) : 0;
    while ((length = getline(buffer, capacity, fragment)) >= 0) {
        char *line = *buffer;
        ++line_number;
        if (memchr(line, '\0', (size_t)length)) void_fail("NUL in generated code");
        if (terminator) {
            size_t body_length = (size_t)length;
            if (body_length && line[body_length - 1] == '\n') --body_length;
            if (body_length && line[body_length - 1] == '\r') --body_length;
            if (body_length == terminator_length && !memcmp(line, terminator, body_length)) {
                closed = true;
                break;
            }
            if (!strncmp(line, "@@VOID_BLOCK", sizeof "@@VOID_BLOCK" - 1)) {
                void_fail("missing @@VOID_END@@ in Phi batch response");
            }
        }
        while (length > 0 && isspace((unsigned char)line[length - 1])) --length;
        if (length > 0) nonempty = true;
        if ((length > 0 && line[length - 1] == '\\') ||
            (length >= 3 && memcmp(line + length - 3, "?" "?/", 3) == 0)) {
            fprintf(stderr, "void: AGENT_BLOCK(%s): escaped newline on generated line %zu\n",
                id, line_number);
            exit(EXIT_FAILURE);
        }
        char quote = 0;
        char *end = line;
        for (; *end && *end != '\n'; ++end) {
            if (in_comment) {
                if (end[0] == '*' && end[1] == '/') {
                    in_comment = false;
                    ++end;
                }
            } else if (quote) {
                if (*end == quote) quote = 0;
                else if (*end == '\\' && end[1] && end[1] != '\n') ++end;
            } else if (*end == '"' || *end == '\'') {
                quote = *end;
            } else if (end[0] == '/' && end[1] == '*') {
                in_comment = true;
                ++end;
            } else if (end[0] == '/' && end[1] == '/') {
                break; /* A line comment would consume the rest of the macro. */
            } else if (*end == '#' || (end[0] == '%' && end[1] == ':') ||
                strncmp(end, "?" "?=", 3) == 0) {
                fprintf(stderr, "void: AGENT_BLOCK(%s): generated line %zu contains a preprocessor directive; "
                    "put includes in the source file\n", id, line_number);
                exit(EXIT_FAILURE);
            }
        }
        while (end > line && isspace((unsigned char)end[-1])) --end;
        if (end > line) {
            fputs(" \\\n", header);
            fwrite(line, 1, (size_t)(end - line), header);
        }
    }
    if (ferror(fragment)) void_fail("cannot read generated fragment");
    if (terminator && !closed) void_fail("missing @@VOID_END@@ in Phi batch response");
    if (!terminator && !feof(fragment)) void_fail("cannot read generated fragment");
    if (!nonempty) {
        fprintf(stderr, "void: Phi produced no code for AGENT_BLOCK(%s)\n", id);
        exit(EXIT_FAILURE);
    }
    if (in_comment) {
        fprintf(stderr, "void: AGENT_BLOCK(%s): unterminated comment in generated code\n", id);
        exit(EXIT_FAILURE);
    }
    fputc('\n', header);
}

typedef struct Void_Source {
    const char *path;
    char *attachment;
    char published[256];
    char header[128];
    char wrapper[128];
    size_t first_block, block_count;
    bool selected;
} Void_Source;

typedef struct Void_Decl {
    char name[121];
    Agent config;
    size_t source;
    size_t first_block, last_block, block_count;
    char override[192];
} Void_Decl;

typedef struct Void_Block {
    char name[121];
    char agent[121];
    char *prompt;
    size_t source, local, next;
} Void_Block;

typedef struct Void_Build {
    Void_Source *sources;
    size_t source_count;
    Void_Decl *agents;
    size_t agent_count, agent_capacity;
    Void_Block *blocks;
    size_t block_count, block_capacity;
} Void_Build;

static bool void_fields(FILE *file, char **line, size_t *capacity,
    Agent *config, Void_Block *block)
{
    bool scope_read = false;
    while (getline(line, capacity, file) >= 0) {
        char *entry = *line + strspn(*line, " \t");
        if (!strncmp(entry, "};", 2)) return true;
        if (block) {
            if (!*block->agent) {
                char name[121];
                int end = 0;
                if (sscanf(entry, ".agent = &%120[" VOID_IDENTIFIER "]%n", name, &end) == 1 &&
                    end && !entry[end + strspn(entry + end, " \t\r\n,")]) {
                    strcpy(block->agent, name);
                }
            }
            if (!block->prompt) block->prompt = void_string_field(entry, ".prompt");
            continue;
        }
        if (!strncmp(entry, ".global", 7)) {
            const char *value = entry + 7 + strspn(entry + 7, " \t");
            if (*value == '=') {
                ++value;
                value += strspn(value, " \t");
                size_t length = strcspn(value, " \t\r\n,");
                if (scope_read || value[length + strspn(value + length, " \t\r\n,")]) {
                    void_fail("expected one boolean literal for Agent.global");
                }
                if (length == 4 && !memcmp(value, "true", 4)) config->global = true;
                else if (length != 5 || memcmp(value, "false", 5)) {
                    void_fail("Agent.global must be true or false");
                }
                scope_read = true;
            }
        }
        if (!config->model) config->model = void_string_field(entry, ".model");
        if (!config->prompt) config->prompt = void_string_field(entry, ".prompt");
        if (!config->agent) config->agent = void_string_field(entry, ".agent");
        if (!config->provider) config->provider = void_string_field(entry, ".provider");
        if (!config->arg) config->arg = void_string_field(entry, ".arg");
    }
    return false;
}

static void void_scan(Void_Build *build, size_t source_index)
{
    Void_Source *source = &build->sources[source_index];
    FILE *file = fopen(source->path, "r");
    if (!file) {
        perror(source->path);
        exit(EXIT_FAILURE);
    }
    source->first_block = build->block_count;
    size_t first_agent = build->agent_count;
    Void_Block *decls = NULL;
    size_t decl_count = 0, decl_capacity = 0;
    char *line = NULL;
    size_t capacity = 0;
    while (getline(&line, &capacity, file) >= 0) {
        char name[121];
        int end = 0;
        if (sscanf(line, " AGENT_BLOCK( %120[" VOID_IDENTIFIER "] ); %n", name, &end) == 1 &&
            end && !line[end]) {
            if (!source->selected) continue;
            Void_Block *decl = NULL;
            bool duplicate = false;
            for (size_t i = 0; i < decl_count; ++i) {
                if (strcmp(decls[i].name, name)) continue;
                if (decls[i].source != SIZE_MAX) {
                    fprintf(stderr, "void: duplicate AGENT_BLOCK(%s) in %s\n", name, source->path);
                    exit(EXIT_FAILURE);
                }
                if (!decl) decl = &decls[i];
                else duplicate = true;
            }
            if (duplicate) void_fail("duplicate Agent or AgentBlock declaration");
            if (!decl || !*decl->agent || !decl->prompt) {
                fprintf(stderr, "void: missing or unsupported AgentBlock declaration: %s (%s)\n",
                    name, source->path);
                exit(EXIT_FAILURE);
            }
            decl->source = source_index;
            decl->next = SIZE_MAX;
            for (size_t i = first_agent; i < build->agent_count; ++i) {
                if (strcmp(build->agents[i].name, decl->agent)) continue;
                if (decl->local != SIZE_MAX) void_fail("duplicate Agent or AgentBlock declaration");
                decl->local = i;
            }
            if (build->block_count == build->block_capacity) {
                build->blocks = void_grow(build->blocks, &build->block_capacity, sizeof *build->blocks);
            }
            build->blocks[build->block_count++] = *decl;
            continue;
        }

        char *decl = line + strspn(line, " \t");
        bool is_static = !strncmp(decl, "static ", 7);
        if (is_static) decl += 7 + strspn(decl + 7, " \t");
        if (!strncmp(decl, "const ", 6)) decl += 6 + strspn(decl + 6, " \t");
        while (isspace((unsigned char)*decl)) ++decl;
        bool is_agent = !strncmp(decl, "Agent", 5) && isspace((unsigned char)decl[5]);
        if (is_agent) decl += 5;
        else if (source->selected && !strncmp(decl, "AgentBlock", 10) &&
            isspace((unsigned char)decl[10])) decl += 10;
        else continue;
        end = 0;
        if (sscanf(decl, " %120[" VOID_IDENTIFIER "] = {%n", name, &end) != 1 || !end) continue;
        if (decl[end + strspn(decl + end, " \t\r\n")]) void_fail("expected fields on separate lines");
        if (is_agent) {
            Void_Decl agent = {.source = source_index};
            strcpy(agent.name, name);
            if (!void_fields(file, &line, &capacity, &agent.config, NULL)) {
                void_fail("unterminated Agent or AgentBlock declaration");
            }
            if (is_static && agent.config.global) void_fail("a global Agent definition cannot be static");
            if (build->agent_count == build->agent_capacity) {
                build->agents = void_grow(build->agents, &build->agent_capacity, sizeof *build->agents);
            }
            build->agents[build->agent_count++] = agent;
        } else {
            Void_Block block = {.source = SIZE_MAX, .local = SIZE_MAX};
            strcpy(block.name, name);
            if (!void_fields(file, &line, &capacity, NULL, &block)) {
                void_fail("unterminated Agent or AgentBlock declaration");
            }
            if (decl_count == decl_capacity) decls = void_grow(decls, &decl_capacity, sizeof *decls);
            decls[decl_count++] = block;
        }
    }
    if (ferror(file) || !feof(file)) void_fail("cannot read source");
    for (size_t i = 0; i < decl_count; ++i) {
        if (decls[i].source == SIZE_MAX) free(decls[i].prompt);
    }
    source->block_count = build->block_count - source->first_block;
    free(decls);
    free(line);
    fclose(file);
}

static void void_group(Void_Build *build)
{
    for (size_t i = 0; i < build->agent_count; ++i) {
        if (!build->agents[i].config.global) continue;
        for (size_t j = 0; j < i; ++j) {
            if (build->agents[j].config.global && !strcmp(build->agents[j].name, build->agents[i].name)) {
                fprintf(stderr, "void: duplicate global Agent definition: %s\n", build->agents[i].name);
                exit(EXIT_FAILURE);
            }
        }
    }
    for (size_t i = 0; i < build->block_count; ++i) {
        Void_Block *block = &build->blocks[i];
        size_t index = block->local;
        if (index == SIZE_MAX) {
            for (size_t j = 0; j < build->agent_count; ++j) {
                if (build->agents[j].config.global && !strcmp(build->agents[j].name, block->agent)) {
                    index = j;
                    break;
                }
            }
        }
        if (index == SIZE_MAX) {
            fprintf(stderr, "void: missing or unsupported Agent declaration: %s (%s)\n",
                block->agent, build->sources[block->source].path);
            exit(EXIT_FAILURE);
        }
        Void_Decl *agent = &build->agents[index];
        if (agent->block_count++) build->blocks[agent->last_block].next = i;
        else agent->first_block = i;
        agent->last_block = i;
    }
    for (size_t i = 0; i < build->agent_count; ++i) {
        Void_Decl *agent = &build->agents[i];
        if (!agent->block_count) continue;
        snprintf(agent->override, sizeof agent->override, "void-%s", agent->name);
        for (char *ch = agent->override; *ch; ++ch) {
            if (*ch >= 'A' && *ch <= 'Z') *ch += 'a' - 'A';
            else if (*ch == '_') *ch = '-';
        }
        for (size_t j = 0; j < i; ++j) {
            if (strcmp(agent->override, build->agents[j].override)) continue;
            char base[sizeof agent->name];
            strcpy(base, agent->override + sizeof "void-" - 1);
            snprintf(agent->override, sizeof agent->override, "void-%zu-%s", i, base);
            break;
        }
    }
}

static void void_block_path(char path[128], size_t index)
{
    snprintf(path, 128, "%s/block-%zu.inc", void_stage, index);
}

static void void_pack_block(const Void_Block *block, size_t index, FILE *code,
    const char *terminator, char **line, size_t *capacity)
{
    char path[128];
    void_block_path(path, index);
    FILE *packed = fopen(path, "w");
    if (!packed) void_fail("cannot stage generated block");
    void_write_block(packed, block->name, code, terminator, line, capacity);
    void_close_output(packed, "cannot stage generated block");
}

static void void_unpack_batch(const Void_Build *build, const Void_Decl *agent, FILE *output)
{
    char *line = NULL;
    size_t capacity = 0;
    size_t index = agent->first_block;
    if (agent->block_count == 1) {
        void_pack_block(&build->blocks[index], index, output, NULL, &line, &capacity);
        free(line);
        return;
    }
    for (size_t number = 1; index != SIZE_MAX; ++number) {
        char marker[64];
        snprintf(marker, sizeof marker, "@@VOID_BLOCK %zu@@", number);
        ssize_t length;
        do {
            length = getline(&line, &capacity, output);
            if (length < 0) void_fail("missing block in Phi batch response");
        } while (strspn(line, " \t\r\n") == (size_t)length);
        size_t marker_length = strlen(marker);
        if ((size_t)length < marker_length || strncmp(line, marker, marker_length) ||
            marker_length + strspn(line + marker_length, "\r\n") != (size_t)length) {
            void_fail("expected ordered @@VOID_BLOCK marker in Phi batch response");
        }
        void_pack_block(&build->blocks[index], index, output, "@@VOID_END@@", &line, &capacity);
        index = build->blocks[index].next;
    }
    ssize_t length;
    while ((length = getline(&line, &capacity, output)) >= 0) {
        if (strspn(line, " \t\r\n") != (size_t)length) void_fail("extra output after Phi batch response");
    }
    if (ferror(output) || !feof(output)) void_fail("cannot read Phi batch response");
    free(line);
}

static const char void_batch_prompt[] =
    "Implement all listed AGENT_BLOCKs in order. For each, print a line @@VOID_BLOCK N@@ "
    "(N is the listed number), then its C snippet, then a line @@VOID_END@@. "
    "Do not print any other text. Do not edit files or use preprocessor directives "
    "(including #include and #define), escaped newlines or Markdown.\n";

static const char void_single_prompt[] =
    "Implement only AGENT_BLOCK(%s) in the attached C source. "
    "Print only the C snippet for that position, not a complete file or function. "
    "Do not emit #include, #define, other preprocessor directives, escaped newlines, "
    "Markdown or explanation.\n\nTask: %s";

static void void_generate_job(const Void_Build *build, size_t job)
{
    const Void_Decl *agent = &build->agents[job];
    char *prompt = NULL;
    size_t prompt_size = 0;
    FILE *message = open_memstream(&prompt, &prompt_size);
    size_t attachment_limit = build->source_count;
    if (agent->block_count < attachment_limit) attachment_limit = agent->block_count;
    const char **attachments = calloc(attachment_limit, sizeof *attachments);
    if (!message || !attachments) void_fail("cannot allocate Phi request");
    size_t attachment_count = 0, previous = SIZE_MAX, number = 0;
    if (agent->block_count > 1) {
        fputs(void_batch_prompt, message);
    }
    for (size_t i = agent->first_block; i != SIZE_MAX; i = build->blocks[i].next) {
        const Void_Block *block = &build->blocks[i];
        const Void_Source *source = &build->sources[block->source];
        if (block->source != previous) attachments[attachment_count++] = source->attachment;
        previous = block->source;
        if (agent->block_count == 1) {
            fprintf(message, void_single_prompt, block->name, block->prompt);
        } else {
            fprintf(message, "\n%zu. %s: AGENT_BLOCK(%s)\nTask: %s\n",
                ++number, source->path, block->name, block->prompt);
        }
    }
    void_close_output(message, "cannot build Phi prompt");
    char path[128];
    snprintf(path, sizeof path, "%s/job-%zu.out", void_stage, job);
    void_generate(path, agent->name, agent->override, &agent->config, attachments, attachment_count, prompt);
    free(prompt);
    free(attachments);
    FILE *output = fopen(path, "r");
    if (!output) void_fail("cannot read Phi output");
    void_unpack_batch(build, agent, output);
    fclose(output);
}

static bool void_run_jobs(const Void_Build *build, size_t limit)
{
    pid_t *workers = calloc(build->agent_count, sizeof *workers);
    if (build->agent_count && !workers) void_fail("out of memory");
    size_t active = 0, next = 0;
    bool success = true;
    while (active || next < build->agent_count) {
        // Drain finished workers before dispatching any more jobs.
        int status;
        pid_t child = 0;
        if (active) {
            int flags = active == limit || next == build->agent_count ? 0 : WNOHANG;
            child = void_wait(-1, &status, flags);
        }
        if (child > 0) {
            size_t job = 0;
            while (job < build->agent_count && workers[job] != child) ++job;
            if (job == build->agent_count) continue;
            workers[job] = 0;
            --active;
            if (WIFEXITED(status) && !WEXITSTATUS(status)) continue;
            kill(-child, SIGKILL);
            fprintf(stderr, "void: generation failed for Agent %s (%s)\n", build->agents[job].name,
                build->sources[build->agents[job].source].path);
            success = false;
            break;
        }
        if (child < 0 && active) {
            perror("waitpid");
            success = false;
            break;
        }
        if (next == build->agent_count) break;
        size_t job = next++;
        if (!build->agents[job].block_count) continue;
        // Cancel the worker and Phi together, including any tools Phi starts.
        child = fork();
        if (child == 0) {
            if (setpgid(0, 0) < 0) _exit(EXIT_FAILURE);
            void_generate_job(build, job);
            _exit(EXIT_SUCCESS);
        }
        if (child < 0) {
            perror("fork");
            success = false;
            break;
        }
        setpgid(child, child);
        workers[job] = child;
        ++active;
    }
    if (!success) {
        for (size_t i = 0; i < build->agent_count; ++i) {
            if (workers[i]) {
                kill(-workers[i], SIGKILL);
                kill(workers[i], SIGKILL);
            }
        }
        for (size_t i = 0; i < build->agent_count; ++i) {
            if (workers[i]) void_wait(workers[i], NULL, 0);
        }
    }
    free(workers);
    return success;
}

static void void_stage_headers(const Void_Build *build)
{
    for (size_t i = 0; i < build->source_count; ++i) {
        const Void_Source *source = &build->sources[i];
        if (!source->published[0]) continue;
        FILE *header = fopen(source->header, "w");
        if (!header) void_fail("cannot write generated header");
        fputs("#ifndef VOID_BLOCKS_INCLUDED\n#define VOID_BLOCKS_INCLUDED\n", header);
        for (size_t j = source->first_block; j < source->first_block + source->block_count; ++j) {
            char path[128], buffer[4096];
            void_block_path(path, j);
            FILE *block = fopen(path, "r");
            if (!block) void_fail("cannot read staged block");
            size_t length;
            while ((length = fread(buffer, 1, sizeof buffer, block)) > 0) {
                if (fwrite(buffer, 1, length, header) != length) void_fail("cannot write generated header");
            }
            if (ferror(block)) void_fail("cannot read staged block");
            fclose(block);
        }
        fputs("#endif\n", header);
        void_close_output(header, "cannot write generated header");
    }
}

static bool void_compile_stage(const Void_Build *build, const char *const compiler[],
    const char *executable)
{
    size_t count = 0;
    while (compiler[count]) ++count;
    const char **args = calloc(count + build->source_count + 5, sizeof *args);
    if (!args) void_fail("out of memory");
    memcpy(args, compiler, count * sizeof *args);
    if (build->source_count == 1) {
        args[count++] = "-include";
        args[count++] = build->sources[0].header;
        args[count++] = build->sources[0].attachment + 1;
    } else {
        for (size_t i = 0; i < build->source_count; ++i) {
            const Void_Source *source = &build->sources[i];
            // Each translation unit needs only its own generated macros.
            FILE *wrapper = fopen(source->wrapper, "w");
            if (!wrapper) void_fail("cannot write staged compiler input");
            const char *header_name = strrchr(source->header, '/') + 1;
            fprintf(wrapper, "#include \"%s\"\n#include \"%s%s\"\n", header_name,
                source->path[0] == '/' ? "" : "../../../", source->path);
            void_close_output(wrapper, "cannot write staged compiler input");
            args[count++] = source->wrapper;
        }
    }
    args[count++] = "-o";
    args[count] = executable;
    fprintf(stderr, "void: compiling and linking %zu source file(s)\n", build->source_count);
    int status = void_run(args, NULL, NULL);
    free(args);
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0) return true;
    fputs("void: compilation or linking failed\n", stderr);
    return false;
}

static int void_process(const char *const sources[], const bool selected[],
    const char *const compiler[], size_t jobs)
{
    if (!sources || !sources[0]) void_fail("expected at least one C source");
    if (!jobs) void_fail("expected at least one Phi worker");

    Void_Build build = {0};
    while (sources[build.source_count]) ++build.source_count;
    build.sources = calloc(build.source_count, sizeof *build.sources);
    if (!build.sources) void_fail("out of memory");

    void_mkdir(VOID_DIR);
    void_mkdir(VOID_GENERATED);
    void_mkdir(VOID_OUTPUT);
    strcpy(void_stage, VOID_OUTPUT "/.stage-XXXXXX");
    if (!mkdtemp(void_stage)) void_fail("cannot create staging directory");
    if (!void_stage_owner && atexit(void_clean_stage) != 0) void_fail("cannot register staging cleanup");
    void_stage_owner = getpid();

    char binary[256];
    for (size_t i = 0; i < build.source_count; ++i) {
        Void_Source *source = &build.sources[i];
        source->path = sources[i];
        source->selected = !selected || selected[i];
        if (!compiler) {
            void_scan(&build, i);
            if (!source->block_count) continue;
        }
        const char *slash = strrchr(source->path, '/');
        const char *name = slash ? slash + 1 : source->path;
        size_t length = strlen(name);
        if (length <= 2 || length > 120 || strcmp(name + length - 2, ".c") ||
            strspn(name, VOID_IDENTIFIER ".-") != length) {
            void_fail("expected a .c filename using letters, digits, _, . or -");
        }
        if (compiler && build.source_count > 1 &&
            (strpbrk(source->path, "\"\\\r\n") || strstr(source->path, "??"))) {
            void_fail("multi-source paths cannot contain quotes, backslashes, newlines or trigraphs");
        }
        snprintf(source->published, sizeof source->published, VOID_GENERATED "/%.*s.h", (int)length - 2, name);
        for (size_t j = 0; j < i; ++j) {
            if (!strcmp(source->published, build.sources[j].published)) {
                void_fail("source basenames must be unique within a build");
            }
        }
        if (i == 0) snprintf(binary, sizeof binary, VOID_OUTPUT "/%.*s", (int)length - 2, name);
        snprintf(source->header, sizeof source->header, "%s/source-%zu.h", void_stage, i);
        snprintf(source->wrapper, sizeof source->wrapper, "%s/source-%zu.c", void_stage, i);
        source->attachment = malloc(strlen(source->path) + 4);
        if (!source->attachment) void_fail("out of memory");
        sprintf(source->attachment, "%s%s", source->path[0] == '/' ? "@" : "@./", source->path);
        if (compiler) void_scan(&build, i);
    }
    void_group(&build);
    int result = EXIT_FAILURE;
    if (void_run_jobs(&build, jobs)) {
        void_stage_headers(&build);
        char executable[128];
        snprintf(executable, sizeof executable, "%s/program", void_stage);
        if (!compiler || void_compile_stage(&build, compiler, executable)) {
            for (size_t i = 0; i < build.source_count; ++i) {
                const Void_Source *source = &build.sources[i];
                if (!source->published[0]) continue;
                void_publish(source->header, source->published);
                fprintf(stderr, "void: published %s\n", source->published);
            }
            if (compiler) {
                void_publish(executable, binary);
                fprintf(stderr, "void: published %s\n", binary);
            }
            result = EXIT_SUCCESS;
        }
    }
    void_clean_stage();
    for (size_t i = 0; i < build.source_count; ++i) free(build.sources[i].attachment);
    for (size_t i = 0; i < build.block_count; ++i) free(build.blocks[i].prompt);
    for (size_t i = 0; i < build.agent_count; ++i) {
        Agent *agent = &build.agents[i].config;
        free((char *)agent->model);
        free((char *)agent->prompt);
        free((char *)agent->agent);
        free((char *)agent->provider);
        free((char *)agent->arg);
    }
    free(build.sources);
    free(build.blocks);
    free(build.agents);
    return result;
}

/* Commands are NULL-terminated. The first source names the executable. */
static int void_build_many(const char *const sources[], const char *const compiler[], size_t jobs)
{
    if (!compiler || !compiler[0] || !*compiler[0]) void_fail("expected a compiler command");
    return void_process(sources, NULL, compiler, jobs);
}

static inline int void_generate_many(const char *const sources[], const bool selected[], size_t jobs)
{
    return void_process(sources, selected, NULL, jobs);
}

static inline int void_build(const char *source, const char *const compiler[])
{
    const char *sources[] = {source, NULL};
    return void_build_many(sources, compiler, VOID_DEFAULT_JOBS);
}

#endif
#endif

/*
MIT License

Copyright (c) 2026 VandeeFeng

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/
