# void.h

[void.h](./void.h) uses [Phi](https://github.com/VandeeFeng/phi) to generate C snippets for `VOID_BLOCK` markers at build time.

I like writing code by hand, but I’m not very good at it. Void.h is exactly for this situation.

In a `VOID_BLOCK`, I can describe the intended code when I don’t know how to implement it. Unlike a regular comment, it produces a runnable compiled artifact.

```c
typedef struct Agent {
    const char *model;    // Phi model.
    const char *prompt;   // Instructions for a generated Agent.
    const char *agent;    // Name of an existing Phi Agent.
    const char *provider; // If unset, omit --provider and let Phi choose.
    Void_Args args;       // Phi options and whether to inherit defaults.
    bool global;         // Allow blocks in other source files to use this Agent.
} Agent;
```

`VOID_BLOCK(name, &agent, "prompt");` defines a block and marks where generated statements or declarations go. See [main.c](./example/main.c) and [sequences.h](./example/sequences.h).

**Agent selection** (first match wins):

```text
Agent.args --agent  >  Agent.prompt (generated Agent)  >  Agent.agent
```

When selected, `Agent.prompt` must not be empty. Before invoking Phi, the build writes it to `.phi/agents/void-<agent-variable>/agent.md`, lowercasing the name and replacing underscores with hyphens. Colliding jobs get distinct names via a numeric prefix. Each generation replaces only `agent.md`.

With no selection, generation runs without `--agent`. If a named Agent is not found, the build retries without `--agent`. Other Phi errors fail the build.

**`Agent.args`** takes `{ "options", mode }` on one line. The mode defaults to `VOID_ARGS_WITH_DEFAULTS` and can be omitted. Omit the entire field to use the defaults unchanged.

```c
.args = {"--tools bash,read,grep"},
.args = {"--tools bash,read,grep", VOID_ARGS_NO_DEFAULTS},
.args = {"", VOID_ARGS_NO_DEFAULTS},
```

`VOID_ARGS_NO_DEFAULTS` skips `--no-switch`, `--tools bash,read`, `--no-session`, and `--no-context-files` unless explicitly supplied. It does not change agent selection, `.model`, or `.provider`.

Separate options by whitespace and use `--option value` or `--option=value`. No shell quoting or expansion. Unknown or malformed options inside the string are silently ignored; the last valid value wins.

```text
--agent  --provider  --model  --models
--switch  --no-switch  --sandbox  --log-file
--tools (-t, comma-separated allowlist)  --no-tools  --exclude-tools
--no-context-files (-n)  --no-session
--max-tokens  --temperature  --thinking
```

The build controls `--print`, the generation prompt, and attachments: one per source file containing blocks for that job. Phi validates that named providers, models, and other resources exist.

Phi inherits `PHI_CONFIG_DIR` from the environment. If unset, Phi uses its default (`~/.phi`), including the existing model catalog.

## Demo

On a POSIX system with a C compiler, install Phi and configure OpenRouter credentials. From the `example` directory, build with [Nob](https://github.com/tsoding/nob.h):

```sh
cd example
cc -o nob nob.c
./nob
```

`./nob` generates code for `main.c`, `geometric.c`, and `sequences.h`, then compiles and links the two `.c` files into `.void/build/main`. Review the generated files in `.void/VOID/` before running:

```sh
./.void/build/main
```

The demo prints Fibonacci, arithmetic, and geometric sequences within 1–100. Rerun `./nob` after changing a prompt or its source context. Use `./nob build` to compile and link the demo with its existing generated headers, without invoking Phi. Run `./nob help`, `./nob -h`, or `./nob --help` for the command list and examples.

To generate headers without compiling or linking:

```sh
./nob void                 # All project .c and .h files with VOID_BLOCKs
./nob void -f geometric.c  # Only this .c file
./nob void -f sequences.h  # Only this .h file
./nob void -d ./src/       # .c and .h files in src and its subdirectories
```

Directory paths are relative to the working directory (`example` for the demo); `src`, `src/`, `./src`, and `./src/` are equivalent. Scoped generation can use global Agents defined elsewhere in the project, but only updates headers for the selected sources. Source discovery skips the root `nob.c`, the `.git`, `.phi`, and `.void` directories, and symlinks encountered during traversal.

Logs show commands, diagnostics, and published paths, but hide prompts (`<prompt>`) and generated C. Staged files are removed on exit. Named Agent diagnostics are buffered to detect when to retry without `--agent`.

Define a local `Agent` before its blocks, with one initializer field per line and string literals for text fields. Start each `VOID_BLOCK` on its own line and pass `&agent_name`. Write the prompt as one string literal, either on the same line or on the next line with the closing `);`. Use unique basenames within each input group and unique block names within each file. Generated snippets cannot contain preprocessor directives.

## Multiple sources

```sh
./nob main.c geometric.c sequences.h
```

The first `.c` file names the executable (`.void/build/main`). Nob separates `.c` and `.h` arguments into two groups. The build scans only listed inputs; it does not follow `#include`s. Agents are local unless `.global = true`.

To share an Agent across files, define it once in a listed `.c` file without `static`:

```c
#include "void.h"

const Agent global_agent = {
    .model = "openrouter/free",
    .global = true,
};
```

`void.h` declares `extern const Agent global_agent;`, so blocks in any listed source can pass `&global_agent` as the second argument to `VOID_BLOCK`.

Each Agent gets one job for all its blocks and their distinct source attachments. Nob runs up to four jobs in parallel. Once every job produces valid output, one compiler invocation compiles and links the program. Generation or compiler failures leave the previous headers and executable intact.

## Blocks in headers

Put `VOID_BLOCK` at file scope inside the header's normal include guard. Make any `Agent` defined in the header `static`. Define shared `.global = true` Agents in a `.c` file, not in a header.

For `sequences.h`, include its generated fragment with `#include "sequences.h.inc"` inside the guard, before the markers. After each marker, `#undef VOID_BLOCK_<block-name>` to keep the macro local to the header. Use names that don't collide with identifiers already in scope. The block prompt should request complete declarations (types, prototypes, or `extern` declarations), not function bodies or object definitions.

The build generates the fragment once, even when multiple `.c` files include `sequences.h`. It compiles against the staged fragment and publishes it as `.void/VOID/sequences.h.inc` only after successful compilation and linking. `./nob build` uses the published fragment. For direct compilation, pass `-iquote .void/VOID` from the project root (the `example` directory for this demo).

## Build without Nob

Compile a separate build entry point from the `example` directory:

```c
#define _POSIX_C_SOURCE 200809L
#define VOID_BUILD
#include "../void.h"

int main(void)
{
    const char *compiler[] = {"cc", "-std=c11", "-Wall", "-Wextra", "-pedantic", NULL};
    const char *sources[] = {"main.c", "geometric.c", NULL};
    const char *headers[] = {"sequences.h", NULL};
    return void_build_many_headers(sources, headers, compiler, VOID_DEFAULT_JOBS);
}
```

Pass null-terminated arrays and a positive job limit. For generation without compiling, use `void_generate_many_headers(sources, headers, selected_c, selected_h, jobs)`; a `NULL` selection array selects the entire group. For `.c`-only projects, `void_build`, `void_build_many`, and `void_generate_many` still work unchanged.

Generated fragments use `.void/VOID/<filename>.inc`, preserving the input extension (e.g. `main.c.inc` and `sequences.h.inc`). Include both `.c.inc` and `.h.inc` by filename, e.g. `#include "main.c.inc"`. Keep generated fragments out of source directories so they do not shadow the selected build output. Keep the `.c.inc` include under `#ifndef VOID_BLOCKS_INCLUDED`, as in [main.c](./example/main.c).

## License

This project is licensed under the [MIT License](./LICENSE). The bundled [nob.h](./example/nob.h) retains its original license notices.
