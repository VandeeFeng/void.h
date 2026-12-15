# void.h

Declare an `Agent` and an `AgentBlock` with C initializers. `AGENT_BLOCK(block);` marks the insertion point.

`Agent.provider` and `Agent.model` select the Phi provider and model. When `.provider` is omitted, the build does not pass `--provider`; Phi selects the provider. `AgentBlock.prompt` supplies the task. Agent selection follows this order:

1. If `.arg` supplies `--agent`, use that name.
2. Otherwise, if `Agent.prompt` is set, write it to `.phi/agents/void-<agent-variable>/agent.md` before invoking Phi. The override must not be empty. Uppercase letters become lowercase and underscores become hyphens. Each generation replaces `agent.md`; other files in the directory are left alone.
3. Otherwise, use `Agent.agent` if set. If no Agent is selected or the named Agent is not found, generate without `--agent`. Other Phi errors fail the build.

Each Phi invocation attaches the source file passed to `void_build`. The default tools are `bash`, `read`.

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

`./nob` asks Phi for C statements, packs them into `.void/VOID/main.h`, and compiles the original `main.c` with the staged header. The preprocessor expands `AGENT_BLOCK(print_fibonacci)` at the call site, so the generated statements can use `min_value` and `max_value`. No rewritten `.c` file is needed.

Only `.void/VOID/main.h` and `.void/build/main` are published after compilation and linking succeed. A Phi or compiler failure leaves previous outputs in place. A failed Phi invocation, empty output, or preprocessor directive in a generated block stops generation before the next block and before compilation. Review the generated code in `.void/VOID/main.h` before running the demo; it should print the Fibonacci terms from 1 through 200 inclusive, including the repeated `1`.

Once the header exists, recompile with the generated code without invoking Phi:

```sh
./nob rebuild
```

Alternatively, compile directly without Nob:

```sh
cc -std=c11 main.c -o .void/build/main
```

Run `./nob` again to regenerate the header after changing a prompt or its source context.

Build logs show the Phi command (with the prompt replaced by `<prompt>`), staged fragment paths, the compiler command, and the final header and executable paths on success. Generated C is not echoed; it is saved to temporary `.inc` fragments that are removed when the build exits. Phi and compiler diagnostics remain visible. Named Agent diagnostics are buffered until Phi exits so the build can detect an unknown Agent and retry.

The generator reads declarations from the same source file before the marker. Use one initializer field per line and string literals for `Agent` fields and `AgentBlock.prompt`. Set `AgentBlock.agent` to `&agent_name`. Put each marker on its own line. Use unique source basenames and block names. Generated blocks are statements, not preprocessor directives. A standard C macro cannot call Phi or inject an `#include` when it expands; generation happens before compilation.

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

Pass the compiler and its flags as a null-terminated array. `void_build` passes the original source, `-include` with the staged header, and the staged binary path. To support direct compilation after generation, include `.void/VOID/<source-name>.h` (with the `.c` extension removed) in your source under `#ifndef VOID_BLOCKS_INCLUDED`, as in `main.c`.
