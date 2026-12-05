# csuggest

csuggest is a C99 library for building command-line interfaces: subcommands,
typed options, automatic help, shell completion generation, and layered
configuration (CLI > environment > config file > default). It has no
dependencies, allocates only through the caller's allocator, keeps no
global state, and never calls `exit()`.

## Quick start

```console
$ cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
$ cmake --build build
$ ctest --test-dir build
```

```c
#include <csuggest.h>
#include <stdio.h>
#include <string.h>

static int verbose;
static const char *name;

static int run_greet(void *ctx, const csuggest_cmd *cmd, int argc, char **argv) {
    (void)ctx; (void)cmd; (void)argc; (void)argv;
    printf("hello, %s\n", name ? name : "world");
    return 0;
}

static const csuggest_option greet_options[] = {
    { 0, "name", "NAME", "Name to greet", CSUGGEST_STRING, &name,
      NULL, CSUGGEST_COMPLETE_NONE, NULL, NULL, 0 },
};

static const csuggest_cmd root_subcommands[] = {
    {
        .name = "greet", .help = "Print a greeting",
        .options = greet_options, .option_count = 1,
        .handler = run_greet,
    },
};

static const csuggest_option root_options[] = {
    { 'v', "verbose", NULL, "Verbose output", CSUGGEST_FLAG, &verbose,
      NULL, CSUGGEST_COMPLETE_NONE, NULL, NULL, 0 },
};

static const csuggest_cmd root_cmd = {
    .name = "tool",
    .help = "Example tool",
    .options = root_options, .option_count = 1,
    .subcommands = root_subcommands,
    .subcommand_count = 1,
};

int main(int argc, char **argv) {
    csuggest_state *st;
    int rc;
    int ret = 0;

    rc = csuggest_handle_complete(&root_cmd, argc, argv, stdout);
    if (rc != 0) return rc < 0 ? 2 : 0;

    if (argc >= 3 && strcmp(argv[1], "completion") == 0)
        return csuggest_emit_completion(&root_cmd, argv[2], stdout) < 0 ? 2 : 0;

    st = csuggest_state_new(&root_cmd, NULL);
    if (!st) { fprintf(stderr, "tool: error: out of memory\n"); return 2; }

    csuggest_load_file(st, "tool.conf");
    csuggest_load_env(st, "TOOL");
    rc = csuggest_parse(st, argc, argv);
    if (rc == CSUGGEST_HELP) {
        csuggest_print_help(&root_cmd, csuggest_matched(st), stdout);
    } else if (rc != CSUGGEST_OK) {
        csuggest_print_error(st, stderr);
        ret = 2;
    } else {
        ret = csuggest_dispatch(st);
    }
    csuggest_state_free(st);
    return ret;
}
```

```console
$ tool greet --name Reim
hello, Reim
$ tool completion bash > /etc/bash_completion.d/tool
$ tool greet --name <TAB>   # no candidates: plain string option
```

Fuller examples are `examples/deploy.c` and `examples/todo.c`.

## Features

| Feature | Documentation |
| --- | --- |
| Subcommands, typed options, help | [docs/api.md](docs/api.md) |
| Shell completion (bash, zsh, fish, PowerShell) | [docs/completion.md](docs/completion.md) |
| Layered configuration (file, env, CLI) | [docs/config.md](docs/config.md) |
| Building, installing, testing | [docs/building.md](docs/building.md) |

## Requirements

C99 compiler, CMake 3.16 or later. No library dependencies. Tests require
a C++17 compiler and network access for the GoogleTest download.

## License

Dual-licensed under the MIT License or the Apache License, Version 2.0. See `LICENSE-MIT` and `LICENSE-APACHE`. Attribution notices are in the `NOTICE` file.
