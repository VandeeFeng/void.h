# void.h

[void.h](./void.h) uses [Phi](https://github.com/VandeeFeng/phi) to generate C snippets for `AGENT_BLOCK` markers at build time.

I like writing code by hand, but I’m not very good at it. Void.h is exactly for this situation.

In an AGENT_BLOCK, I can describe the intended code when I don’t know how to implement it. Unlike a regular comment, it produces a runnable compiled artifact.

```c
typedef struct Agent {
    const char *model;    // Phi model.
    const char *prompt;   // Instructions for a generated Agent.
    const char *agent;    // Name of an existing Phi Agent.
    const char *provider; // If unset, omit --provider and let Phi choose.
    const char *arg;      // Phi option overrides.
    bool global;         // Allow blocks in other source files to use this Agent.
} Agent;

typedef struct AgentBlock {
    const Agent *agent;  // Agent used for this block.
    const char *prompt;  // Task for this block.
} AgentBlock;
```

`AGENT_BLOCK(block);` marks where the generated statements go. See [main.c](./example/main.c) for a complete example.

**Agent selection** (first match wins):

```text
Agent.arg --agent  >  Agent.prompt (generated Agent)  >  Agent.agent
```

When selected, `Agent.prompt` must not be empty. Before invoking Phi, the build writes it to `.phi/agents/void-<agent-variable>/agent.md`, lowercasing the name and replacing underscores with hyphens. Colliding jobs get distinct names via a numeric prefix. Each generation replaces only `agent.md`.

With no selection, generation runs without `--agent`. If a named Agent is not found, the build retries without `--agent`. Other Phi errors fail the build.

**`Agent.arg`** overrides Phi options (e.g. `--temperature 0.2 --max-tokens=2048 --tools read,edit`). Separate options by whitespace and use `--option value` or `--option=value`. No shell quoting or expansion. Unknown or malformed options are silently ignored; the last valid value wins.

```text
--agent  --provider  --model  --models
--switch  --no-switch  --sandbox  --log-file
--tools (-t, comma-separated allowlist)  --no-tools  --exclude-tools
--no-context-files (-n)  --no-session
--max-tokens  --temperature  --thinking
```

Default tools: `bash`, `read`. The build controls `--print`, the generation prompt, and attachments: one per source file containing blocks for that job. Phi validates that named providers, models, and other resources exist.

Phi inherits `PHI_CONFIG_DIR` from the environment. If unset, Phi uses its default (`~/.phi`), including the existing model catalog.

## Demo

On a POSIX system with a C compiler, install Phi and configure OpenRouter credentials. From the `example` directory, build with [Nob](https://github.com/tsoding/nob.h):

```sh
cd example
cc -o nob nob.c
./nob
```

`./nob` generates code for `main.c` and `geometric.c` and links them into `.void/build/main`. Review `.void/VOID/main.h` and `.void/VOID/geometric.h` before running:

```sh
./.void/build/main
```

The demo prints Fibonacci, arithmetic, and geometric sequences within 1–100. Rerun `./nob` after changing a prompt or its source context. Use `./nob build` to compile and link the demo with its existing generated headers, without invoking Phi. Run `./nob help`, `./nob -h`, or `./nob --help` for the command list and examples.

To generate headers without compiling or linking:

```sh
./nob void                 # All project C sources with AGENT_BLOCKs
./nob void -f geometric.c  # Only this source
./nob void -d ./src/       # Sources in src and its subdirectories, if present
```

Directory paths are relative to the working directory (`example` for the demo); `src`, `src/`, `./src`, and `./src/` are equivalent. Scoped generation can use global Agents defined elsewhere in the project, but only updates headers for the selected sources. Source discovery skips the root `nob.c`, the `.git`, `.phi`, and `.void` directories, and symlinks encountered during traversal.

Logs show commands, diagnostics, and published paths, but hide prompts (`<prompt>`) and generated C. Temporary `.inc` files are removed on exit. Named Agent diagnostics are buffered to detect when to retry without `--agent`.

Declare the block and its local Agent before `AGENT_BLOCK(block);`. Use one initializer field per line, string literals for text fields, and `&agent_name` for `AgentBlock.agent`. Put each marker on its own line. Use unique source basenames and unique block names within each source. Generate statements, not preprocessor directives.

## Multiple sources

```sh
./nob main.c geometric.c
```

The first source names the executable (`.void/build/main`). Agents are local unless `.global = true`; use `static` if reusing a local name across files. The build scans only the listed `.c` files, not headers.

To share an Agent across files, define it once in a listed `.c` file without `static`:

```c
#include "void.h"

const Agent global_agent = {
    .model = "openrouter/free",
    .global = true,
};
```

`void.h` declares `extern const Agent global_agent;`, so blocks in any listed source can set `.agent = &global_agent`.

Each Agent gets one job for all its blocks and their distinct source attachments. Nob runs up to four jobs in parallel. Once every job produces valid output, one compiler invocation compiles and links the program. Generation or compiler failures leave the previous headers and executable intact.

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
    return void_build_many(sources, compiler, VOID_DEFAULT_JOBS);
}
```

Pass null-terminated arrays for the sources and compiler command, and a positive job limit. Each source uses its own staged header; `void_build` uses `-include` for a single source.

For direct compilation after generation, include `.void/VOID/<source-basename>.h` (without `.c`) under `#ifndef VOID_BLOCKS_INCLUDED`, as in [main.c](./example/main.c).

## License

This project is licensed under the [MIT License](./LICENSE). The bundled [nob.h](./example/nob.h) retains its original license notices.
