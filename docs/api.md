# csuggest API reference

Version 0.1.0. All public declarations live in `include/csuggest.h` (umbrella)
and `include/csuggest/*.h`. Each module header is self-contained and may be
included on its own.

## Conventions

Memory and ownership rules. These apply to every function in the library.

1. Strings in user tables are borrowed. The library never copies, frees, or
   retains them beyond the call that uses them, except the `dest` pointers
   the caller provides.
2. All output goes to a `FILE *` opened by the caller, or into an array
   allocated by the caller with an explicit capacity. All memory the
   library owns is allocated through the state's allocator (see
   `csuggest_allocator` below); the default allocator is `malloc` /
   `realloc` / `free`. The only direct `malloc` / `realloc` / `free`
   calls in `src/` are in that default allocator, in `src/state.c`.
3. No global mutable state. All parse state lives in an opaque
   `csuggest_state`, created with `csuggest_state_new` and freed with
   `csuggest_state_free`. The caller never declares the struct itself.
4. The library never calls `exit()` and never writes to any stream except
   one passed in by the caller.
5. Errors are negative return codes. `csuggest_strerror` maps a code to a
   static string owned by the library.

Error codes:

| Code | Value | Meaning |
| --- | --- | --- |
| `CSUGGEST_OK` | 0 | Success |
| `CSUGGEST_HELP` | 1 | `--help` or `-h` was requested (not an error) |
| `CSUGGEST_ERR_UNKNOWN` | -1 | Unknown flag, subcommand, or shell |
| `CSUGGEST_ERR_MISSING` | -2 | Missing value or required option |
| `CSUGGEST_ERR_INVALID` | -3 | Bad value (integer, double, choice, flag, file) |
| `CSUGGEST_ERR_NOSPACE` | -4 | Allocator exhausted (heap out of memory, or arena full) |
| `CSUGGEST_ERR_IO` | -5 | File error |
| `CSUGGEST_ERR_NOHANDLER` | -6 | Dispatch with no handler |

## Types (`csuggest/types.h`)

### `csuggest_type`

| Value | `dest` type | Value |
| --- | --- | --- |
| `CSUGGEST_FLAG` | `int *` | Boolean; set to 1 when present |
| `CSUGGEST_STRING` | `const char **` | Borrowed pointer into `argv`, config arena, or env |
| `CSUGGEST_INT` | `long *` | Parsed with `strtol`, full validation |
| `CSUGGEST_DOUBLE` | `double *` | Parsed with `strtod`, full validation |
| `CSUGGEST_PATH` | `const char **` | String; completed as a file path |
| `CSUGGEST_DIR` | `const char **` | String; completed as a directory |
| `CSUGGEST_CHOICE` | `const char **` | One of `choices`; stored as the matching entry |
| `CSUGGEST_MULTI` | `csuggest_str_list *` | Repeatable string; borrowed pointers |

### `csuggest_str_list`

| Field | Meaning |
| --- | --- |
| `const char **items` | Caller-allocated array |
| `int count` | Entries filled by the library |
| `int cap` | Capacity of `items` |

### `csuggest_candidate`

| Field | Meaning |
| --- | --- |
| `char text[CSUGGEST_CANDIDATE_MAX]` | Caller-owned buffer, filled by the library or by a completer with a bounded copy |
| `const char *description` | Borrowed string; may be `NULL` |

### `csuggest_completer`

```c
typedef int (*csuggest_completer)(void *ctx, const char *prefix,
                                  csuggest_candidate *out, int cap);
```

Fill at most `cap` candidates into `out` whose text starts with `prefix`.
Copy candidate text into `out[i].text` (bounded); set `out[i].description`
to a borrowed string. Return the count, or a negative error.

### `csuggest_complete_kind`

| Value | Completion of the option value |
| --- | --- |
| `CSUGGEST_COMPLETE_NONE` | No completion |
| `CSUGGEST_COMPLETE_FILE` | File names (shell builtin) |
| `CSUGGEST_COMPLETE_DIR` | Directory names (shell builtin) |
| `CSUGGEST_COMPLETE_CHOICE` | From the option's `choices` list |
| `CSUGGEST_COMPLETE_CUSTOM` | Via the `completer` callback |

### `csuggest_option`

| Field | Meaning |
| --- | --- |
| `char short_name` | Short name, e.g. `'v'`; `0` for none |
| `const char *long_name` | Long name, e.g. `"verbose"`; `NULL` for none |
| `const char *value_name` | Placeholder shown in help, e.g. `"FILE"`; `NULL` for flags |
| `const char *help` | Help text |
| `csuggest_type type` | Value type |
| `void *dest` | Caller-owned storage; see the type table |
| `const char *const *choices` | `NULL`-terminated list, for `CSUGGEST_CHOICE` |
| `csuggest_complete_kind complete` | How to complete the value |
| `csuggest_completer completer` | For `CSUGGEST_COMPLETE_CUSTOM` |
| `void *completer_ctx` | Caller-owned context; never freed by the library |
| `int flags` | `CSUGGEST_OPT_REQUIRED`, `CSUGGEST_OPT_HIDDEN`, `CSUGGEST_OPT_HIDE_DEFAULT` (help omits the `[default: X]` suffix; use when the initial value is a sentinel, not a meaningful default) |

### `csuggest_cmd`

| Field | Meaning |
| --- | --- |
| `const char *name` | Command name, e.g. `"prod"` |
| `const char *help` | One-line help |
| `const char *description` | Long help; may be `NULL` |
| `const csuggest_option *options` | Option table |
| `int option_count` | Number of options |
| `const csuggest_cmd *subcommands` | Subcommand table |
| `int subcommand_count` | Number of subcommands |
| `csuggest_handler handler` | Handler; may be `NULL` |
| `void *ctx` | Passed to the handler; caller-owned |
| `int flags` | `CSUGGEST_CMD_HIDDEN` |

Handler signature:

```c
typedef int (*csuggest_handler)(void *ctx, const csuggest_cmd *cmd,
                                int argc, char **argv);
```

`argv` is the parsed positionals (borrowed pointers).

### `csuggest_state`

An opaque handle. The definition is private; the caller creates it with
`csuggest_state_new` and frees it with `csuggest_state_free`. State is
read through accessors (see Parse below). Internally it holds the matched
command, the last error (code, `argv` index, token), per-option
set/source tracking, the parsed positionals, and a copy arena for string
values loaded from config files. All three buffers grow dynamically
through the state's allocator, so there is no fixed option count,
positional count, or arena size.

### `csuggest_allocator`

```c
typedef struct csuggest_allocator {
    void *(*alloc)(void *ctx, size_t size);
    void *(*realloc)(void *ctx, void *ptr, size_t size);
    void (*free)(void *ctx, void *ptr);
    void *ctx;
} csuggest_allocator;
```

`alloc` / `realloc` / `free` follow `malloc` semantics: `realloc(NULL)`
is `alloc`, `free(NULL)` is a no-op. `ctx` is caller-owned and never
touched by the library. A NULL function pointer is rejected by
`csuggest_state_new`.

Two allocators are provided:

| Allocator | Behavior |
| --- | --- |
| `csuggest_default_allocator` | `malloc` / `realloc` / `free`, `ctx` is `NULL`. Used when `csuggest_state_new` is called with `alloc == NULL`. Heap, unbounded. |
| Stack arena | `void csuggest_stack_allocator(void *buf, size_t cap, csuggest_allocator *out);` — fills `*out` with an allocator carving from the caller's buffer. `alloc` bump-allocates; `realloc` allocates a new block and copies (arena space is not reclaimed, so growth consumes arena); `free` is a no-op. Exhaustion makes `alloc` return `NULL` and the library reports `CSUGGEST_ERR_NOSPACE`. The caller's buffer must outlive the state. |

```c
/* Heap (default), unbounded. */
csuggest_state *st = csuggest_state_new(&root, NULL);

/* Stack arena: no heap use at all. */
char buf[4096];
csuggest_allocator alloc;
csuggest_stack_allocator(buf, sizeof buf, &alloc);
csuggest_state *st = csuggest_state_new(&root, &alloc);
```

### Limits

| Macro | Default | Meaning |
| --- | --- | --- |
| `CSUGGEST_CANDIDATE_MAX` | 128 | Maximum candidate text length |

There are no fixed caps on option count, positional count, or config
string storage: the internal buffers grow dynamically. In stack-arena
mode the total is bounded by the caller's buffer instead.

## Parse (`csuggest/parse.h`)

```c
csuggest_state *csuggest_state_new(const csuggest_cmd *root,
                                   const csuggest_allocator *alloc);
void csuggest_state_free(csuggest_state *st);
int csuggest_parse(csuggest_state *st, int argc, char **argv);
int csuggest_dispatch(csuggest_state *st);

const csuggest_cmd *csuggest_matched(const csuggest_state *st);
int csuggest_error(const csuggest_state *st);
int csuggest_error_arg(const csuggest_state *st);
const char *csuggest_error_token(const csuggest_state *st);
int csuggest_positional_count(const csuggest_state *st);
char *csuggest_positional(const csuggest_state *st, int i);
```

`csuggest_state_new` returns `NULL` on allocation failure, or if `root`
is `NULL`, or if the allocator has a `NULL` function pointer. `alloc`
may be `NULL` for the heap default. `csuggest_state_free` frees all
library-owned memory through the state's allocator, including the state
itself; it is a no-op on `NULL` and safe in arena mode (where `free` is a
no-op and the caller's buffer owns the memory). Accessors on a `NULL`
state return neutral values (`matched` `NULL`, error
`CSUGGEST_ERR_INVALID`, `error_arg` `-1`, `error_token` `NULL`,
positional count `0`, positional `NULL`).

Parsing rules:

- Long options: `--name` and `--name=value`.
- Short options: `-v`; combined flag shorts `-abc`. A short option taking a
  value consumes the rest of the token as its value, otherwise the next
  `argv` element.
- `--` ends option parsing. Tokens after `--` are positionals.
- The first non-option token matching a subcommand name descends. Root
  options are global and apply before and after the subcommand. A
  subcommand's options apply only after descending.
- A non-option token at a command with subcommands that matches no
  subcommand is an error (`CSUGGEST_ERR_UNKNOWN`). At a leaf command (no
  subcommands), remaining non-option tokens are positionals.
- `--help` and `-h` are built in. `csuggest_parse` returns `CSUGGEST_HELP`
  with `matched` (via `csuggest_matched`) set to the command help was
  asked for.
- On error, `csuggest_parse` returns a negative code and records the
  error in the state, readable with `csuggest_error`,
  `csuggest_error_arg`, and `csuggest_error_token`. Parse always writes
  option values and marks them as set by the CLI layer (source 3).
- After parsing, missing required options return `CSUGGEST_ERR_MISSING`
  with `error_arg` set to `-1`.
- Value validation: integers and doubles must parse fully (trailing junk or
  overflow is `CSUGGEST_ERR_INVALID`); choices must be in the `choices`
  list; flags accept no value.

`csuggest_dispatch` calls the matched command's handler with the parsed
positionals and returns the handler's return value, or
`CSUGGEST_ERR_NOHANDLER` when the matched command has no handler. Call
only after `csuggest_parse` returned `CSUGGEST_OK`.

## Help (`csuggest/help.h`)

```c
int csuggest_print_help(const csuggest_cmd *root, const csuggest_cmd *cmd,
                        FILE *out);
int csuggest_print_error(const csuggest_state *st, FILE *out);
```

`csuggest_print_help` prints the `Usage:` line (built from the path from
`root` to `cmd`), the long description if present, a `Commands:` section
for commands with subcommands, and an `Options:` section. When `cmd` is a
subcommand, a `Global options:` section follows, listing the root's
options (root options apply everywhere, so they are documented where
they can be used); it is omitted when `cmd` is the root or when the root
has no visible options, and the built-in `-h, --help` line is not
repeated there. `root` may be `NULL`, in which case only `cmd->name` is
shown in the `Usage:` line. Hidden options and commands are omitted.
String, choice, path, and directory defaults are shown as `[default: X]`
when `*dest` is non-`NULL`. Returns bytes written, or a negative error.

`csuggest_print_error` prints one error line, e.g.
`deploy: error: unknown option '--foo'`. Returns bytes written, or a
negative error.

## Config (`csuggest/config.h`)

```c
int csuggest_load_file(csuggest_state *st, const char *path);
int csuggest_load_env(csuggest_state *st, const char *prefix);
int csuggest_show_config(const csuggest_state *st, FILE *out);
```

See `config.md` for the file format, environment naming, and precedence
rules.

## Completion (`csuggest/completion.h`)

```c
int csuggest_emit_completion(const csuggest_cmd *root, const char *shell,
                             FILE *out);
int csuggest_completion_shell_count(void);
const char *csuggest_completion_shell_name(int i);
const char *csuggest_completion_shell_doc(int i);
int csuggest_complete(const csuggest_cmd *root, char *const *words,
                      int word_count, const char *current,
                      csuggest_candidate *out, int cap);
int csuggest_handle_complete(const csuggest_cmd *root, int argc, char **argv,
                             FILE *out);
```

The supported shells live in one internal registry (name, one-line
description of the mechanism, emitter function). `csuggest_emit_completion`
looks `shell` up in that registry and returns `CSUGGEST_ERR_INVALID` for
an unknown shell. `csuggest_completion_shell_count` returns the number of
shells; `csuggest_completion_shell_name` / `csuggest_completion_shell_doc`
return the shell's name and description for index `i`, or `NULL` when `i`
is out of range.

See `completion.md` for the emitters and the `__complete` protocol.
