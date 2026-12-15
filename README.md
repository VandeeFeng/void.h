# void.h

Declare an `Agent` and an `AgentBlock` with C initializers. `AGENT_BLOCK(block);` marks the insertion point.

`Agent.provider` and `Agent.model` select the Phi provider and model. When `.provider` is omitted, the build does not pass `--provider`; Phi selects the provider. `AgentBlock.prompt` supplies the task. Agent selection follows this order:

1. If `.arg` supplies `--agent`, use that name.
2. Otherwise, if `Agent.prompt` is set, write it to `.phi/agents/void-<agent-variable>/agent.md` before invoking Phi. The override must not be empty. Uppercase letters become lowercase and underscores become hyphens. If two jobs would use the same generated name, one gets a numeric prefix. Each generation replaces its `agent.md`; other files in the directory are left alone.
3. Otherwise, use `Agent.agent` if set. If no Agent is selected or the named Agent is not found, generate without `--agent`. Other Phi errors fail the build.

Each Agent job attaches the source files containing its blocks, once per file. The default tools are `bash`, `read`.

Use `Agent.arg` to override Phi options, for example `.arg = "--temperature 0.2 --max-tokens=2048 --tools read,edit"`. Use whitespace-separated options with `--option value` or `--option=value`; shell quoting and expansion are not supported. Unknown or malformed options are silently ignored. The last valid value wins, and `--agent` overrides both `.agent` and the temporary Agent selected by `.prompt`.

Supported options: `--agent`, `--provider`, `--model`, `--switch`, `--no-switch`, `--tools` (`-t`, a comma-separated allowlist), `--no-tools`, `--exclude-tools`, `--no-context-files` (`-n`), `--no-session`, `--models`, `--max-tokens`, `--temperature`, `--thinking`, `--sandbox`, and `--log-file`. The build controls `--print`, the source attachment, and the generation prompt. Phi still validates whether named providers, models, and other resources actually exist.

Phi inherits `PHI_CONFIG_DIR` from the environment. If unset, Phi uses its default (`~/.phi`), including the existing model catalog.

## Demo

Install Phi, configure OpenRouter credentials, and run from the project root on a POSIX system with a C compiler:

```sh
cc -o nob nob.c
./nob
./.void/build/main
```

`./nob` generates code for `main.c` and `geometric.c` and links them into one program. `main.c` owns `main()` and passes its bounds to `print_geometric_sequence()` in `geometric.c`.

The generated headers and `.void/build/main` are published after compilation and linking succeed. A Phi or compiler failure leaves previous outputs in place. Review `.void/VOID/main.h` and `.void/VOID/geometric.h` before running the demo. It prints Fibonacci, arithmetic, and geometric sequences within 1–100.

Once the header exists, recompile with the generated code without invoking Phi:

```sh
./nob rebuild
```

Alternatively, compile directly without Nob:

```sh
cc -std=c11 main.c geometric.c -o .void/build/main
```

Run `./nob` again to regenerate the header after changing a prompt or its source context.

Build logs show the Phi command (with the prompt replaced by `<prompt>`), the compiler command, and the published paths. Generated C is not echoed; it is saved to temporary `.inc` fragments that are removed when the build exits. Phi and compiler diagnostics remain visible. Named Agent diagnostics are buffered until Phi exits so the build can detect an unknown Agent and retry.

Declare each block and its local Agent before its marker. Use one initializer field per line and string literals for text fields. Set `AgentBlock.agent` to `&agent_name` and put each marker on its own line. Use unique source basenames and unique block names within each source. Generated blocks are statements, not preprocessor directives.

## Multiple sources

```sh
./nob main.c geometric.c
```

The first source names the executable (`.void/build/main`). By default an Agent serves only its own `.c` file: use `static` for local definitions with names reused in other files. All blocks referencing that definition share one Phi job.

For a cross-file Agent, define it once in any listed `.c` file, without `static`:

```c
#include "void.h"

const Agent global_agent = {
    .model = "openrouter/free",
    .global = true,
};
```

`void.h` declares `extern const Agent global_agent;`. Blocks in any listed source can set `.agent = &global_agent`. Omit `.global` or set it to `false` for a local Agent. The build scans only the listed `.c` files; it does not read Agent definitions from headers.

Different Agent jobs can run in parallel (up to four with Nob). A global Agent gets a single job with all its blocks and their distinct source attachments. If a job fails or returns invalid output, the build stops without compiling. Once every job passes output checks, one compiler invocation compiles and links the program. Compilation or linking failure preserves the previous headers and executable.

## Build without Nob

Compile a separate build entry point from the project root:

```c
#define _POSIX_C_SOURCE 200809L
#define VOID_BUILD
#include "void.h"

int main(void)
{
    const char *compiler[] = {"cc", "-std=c11", "-Wall", "-Wextra", "-pedantic", NULL};
    const char *sources[] = {"main.c", "geometric.c", NULL};
    return void_build_many(sources, compiler, VOID_DEFAULT_JOBS);
}
```

Pass the compiler and its flags as a null-terminated array. For multiple sources, use `void_build_many(sources, compiler, jobs)` with a null-terminated source array and a positive Phi job limit. It compiles each source with only its own staged header. `void_build` still uses `-include` for the single-source case. To support direct compilation after generation, include `.void/VOID/<source-name>.h` (with the `.c` extension removed) in your source under `#ifndef VOID_BLOCKS_INCLUDED`, as in `main.c`.
