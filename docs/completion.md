# Shell completion

csuggest generates shell completion from the command definition. Two
mechanisms exist: static scripts and a dynamic protocol. Both are driven
by the same command tree, so completion never drifts from the parser.

## Static scripts

```console
$ tool completion bash > /etc/bash_completion.d/tool
$ tool completion zsh > /usr/local/share/zsh/site-functions/_tool
$ tool completion fish > ~/.config/fish/completions/tool.fish
$ tool completion powershell > tool.ps1
```

`csuggest_emit_completion(root, shell, out)` writes the script for `shell`
(`"bash"`, `"zsh"`, `"fish"`, or `"powershell"`) to a caller-opened `FILE`.
It returns bytes written, `CSUGGEST_ERR_INVALID` for an unknown shell, or
`CSUGGEST_ERR_IO` on I/O error. The program name in the scripts is
`root->name`.

The shells live in one internal registry: each entry holds the shell name,
a one-line description of the mechanism, and the emitter function.
`csuggest_emit_completion` resolves `shell` by a linear lookup in that
registry. The registry is also exposed read-only through
`csuggest_completion_shell_count`,
`csuggest_completion_shell_name(i)`, and `csuggest_completion_shell_doc(i)`
(`NULL` when `i` is out of range), so callers can list the supported
shells, e.g. in an unknown-shell error message. There is no public
registration API: the shell set is fixed by the library.

| Shell | Generated script |
| --- | --- |
| bash | A `complete -F` shim. The shim calls `tool __complete` with the words typed so far; the binary answers, so the script never goes stale. |
| zsh | `#compdef tool` with `_arguments` for each command and a helper per custom completer that calls `tool __complete`. |
| fish | Static `complete -c` lines for subcommands, flags, and fixed choices; command substitution `(tool __complete ...)` for custom completers. File and directory options use the shell's file completion. |
| powershell | `Register-ArgumentCompleter` with a `ScriptBlock` that calls `tool __complete` and returns `CompletionResult` entries. |

### Templates

The static parts of the scripts live in `templates/` as real shell
scripts, not C string literals. Placeholders are plain identifiers:
`__CSUGGEST_PROG__` for the program name and `__CSUGGEST_FUNC__` for
the sanitized function name (bash, zsh). Because the placeholders are
valid identifiers, each template parses as its own shell: lint them
with `bash -n`, `zsh -n`, or `fish -n`.

| Template | Covers |
| --- | --- |
| `bash.tmpl` | The whole bash script. |
| `powershell.tmpl` | The whole PowerShell script. |
| `zsh_header.tmpl`, `zsh_footer.tmpl` | The `#compdef` header and the `compdef` footer. |
| `fish_header.tmpl` | The header comment. |

The remaining lines are generated from the command tree (one line per
option or subcommand) and stay in C: a template cannot hold a loop
without a template engine, and the walks are the library's job.

`cmake/embed_templates.cmake` embeds the templates as byte arrays in a
generated C file at configure time, so the library never reads files at
runtime. Editing a template re-runs configure
(`CMAKE_CONFIGURE_DEPENDS`). Rendering streams to the caller-provided
`FILE`: nothing is allocated.

## The `__complete` protocol

The shell calls the binary with the words typed so far; the last argument
is the word being completed (possibly empty):

```console
$ tool __complete prod --region ""
us      Target region
eu      Target region
asia    Target region
```

Output is one candidate per line, `text<TAB>description`. The description
is empty when the candidate has none. `csuggest_handle_complete` detects
an `argv[1]` of `"__complete"`, writes the answer to the caller-provided
`FILE`, and returns 1. It returns 0 when the invocation is not a
completion request, and a negative error on failure.

`csuggest_complete(root, words, word_count, current, out, cap)` is the
underlying function. `words` are the completed words, `current` is the
word being completed. It fills at most `cap` caller-allocated candidates
and returns the count, or `CSUGGEST_ERR_NOSPACE` when more candidates
exist than `cap` (the first `cap` are still filled).

Context is determined from the completed words:

1. Walk the command tree following completed subcommand words.
2. If the last completed word is an option expecting a value, complete
   that value: the `choices` list, the `completer` callback, or nothing
   for file/directory options (the shell completes file names itself).
3. If `current` starts with `-`, complete option names (long and short)
   of the current command, with descriptions.
4. If `current` is of the form `--name=`, complete the value after `=`.
5. Otherwise, complete the subcommand names of the current command.

Hidden options and commands are excluded from completion.

## What drives completion

| Option field | Effect |
| --- | --- |
| `complete` | `CSUGGEST_COMPLETE_NONE`, `_FILE`, `_DIR`, `_CHOICE`, or `_CUSTOM` |
| `choices` | Candidates for `CSUGGEST_COMPLETE_CHOICE` |
| `completer` / `completer_ctx` | Callback for `CSUGGEST_COMPLETE_CUSTOM`; `ctx` is caller-owned |
| `flags` (`CSUGGEST_OPT_HIDDEN`) | Option is parsed but excluded from help and completion |
| Command `flags` (`CSUGGEST_CMD_HIDDEN`) | Subcommand is parsed but excluded from help and completion |

## Wiring in `main`

Handle completion before parsing, so the shell's probe never runs the
application logic:

```c
int rc = csuggest_handle_complete(&root_cmd, argc, argv, stdout);
if (rc != 0) return rc < 0 ? 2 : 0;

if (argc >= 3 && strcmp(argv[1], "completion") == 0)
    return csuggest_emit_completion(&root_cmd, argv[2], stdout) < 0 ? 2 : 0;
```

## Testing

`tests/test_shell.sh` runs the generated scripts under real shells. It
sources the bash script with simulated `COMP_WORDS`/`COMP_CWORD` and
asserts the candidates, checks zsh syntax and dispatches the generated
function with stubbed `_arguments`/`_describe` helpers, and syntax-checks
fish when installed. Shells that are not installed are skipped.
