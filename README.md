# void.h

Declare an `Agent` and an `AgentBlock` with C initializers. `AGENT_BLOCK(block);` marks the insertion point.

`Agent.provider` and `Agent.model` select the Phi provider and model. When `.provider` is omitted, the build does not pass `--provider`; Phi selects the provider. `AgentBlock.prompt` supplies the task. Agent selection follows this order:

1. If `.arg` supplies `--agent`, use that name.
2. Otherwise, if `Agent.prompt` is set, use it as the definition of a temporary project Agent under `.phi/agents/`. The override must not be empty. The temporary Agent is named `void-<agent-variable>` (for example, `void-example-agent`). Uppercase letters become lowercase and underscores become hyphens. The directory is removed after generation; an existing directory with the same name is not overwritten.
3. Otherwise, use `Agent.agent` if set. If no Agent is selected or the named Agent is not found, generate without `--agent`. Other Phi errors fail the build.

Each Phi invocation attaches the source file passed to `void_build`. The default tools are `bash`, `read`, `edit`, and `write`.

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

After bootstrapping, run `./nob` for each build. `nob.c` selects the source and compiler arguments; `void.h` handles generation, compilation, and publishing without depending on [nob.h](https://github.com/tsoding/nob.h). It replaces the generated fragments, `.void/build/main.c`, and `.void/build/main` only after compilation and linking succeed. A Phi or compiler failure leaves the previous successful outputs in place. The original `main.c` is unchanged. Review `.void/generated/main.c/print_fibonacci.inc` before running the demo, which should print the Fibonacci terms from 1 through 200 inclusive (from `1`, `1` through `144`), one per line.

Build logs go to stderr and show the Phi invocation (without the prompt), generated C, the full compiler command, and the published paths. Phi output is shown as it arrives and also saved to the staged fragment. Named Agent diagnostics are buffered until Phi exits so the build can detect an unknown Agent and retry.

The prototype reads declarations from the same source file before the marker. Use one initializer field per line and string literals for `Agent` fields and `AgentBlock.prompt`. Set `AgentBlock.agent` to `&agent_name`. Put each marker on its own line. Use unique source basenames and block names. Plain `cc main.c` cannot invoke Phi from a header; use a build entry point such as `./nob`.

## Build without Nob

Compile a separate build entry point from the project root:

```c
#define _POSIX_C_SOURCE 200809L
#define VOID_BUILD
#include "void.h"

int main(void)
{
    const char *compiler[] = {"cc", "-std=c11", "-Wall", "-Wextra", "-pedantic", NULL};
    return void_build("main.c", compiler);
}
```

Pass the compiler and its flags as a null-terminated array. `void_build` adds the include directory and staged input and output paths.
