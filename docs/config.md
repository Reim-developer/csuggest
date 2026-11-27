# Layered configuration

Option values resolve from four layers, in ascending precedence:

| Precedence | Layer | Source value in `show_config` |
| --- | --- | --- |
| Lowest | Default (initial value of `dest`) | `default` |
| 2 | Config file | `file` |
| 3 | Environment variable | `env` |
| Highest | Command line | `cli` |

Rules:

- A layer overwrites values set by lower layers.
- Within one layer, a repeated key is first-wins, except `MULTI` options,
  which append.
- For `MULTI` options, a higher layer replaces the lower layer's values;
  the same layer appends.
- Call the loaders in ascending precedence order: file, then env, then
  `csuggest_parse` (which always writes and marks source `cli`).

## Config file

`csuggest_load_file(st, path)` loads an INI-like file. A missing file is
not an error (returns `CSUGGEST_OK`); an unreadable file returns
`CSUGGEST_ERR_IO`.

Format:

- Lines before any section apply to the root command.
- `[name]` sections apply to the subcommand of that name. Dotted paths
  address nested subcommands, e.g. `[a.b]`.
- Lines are `key = value`. The key is a long option name. Surrounding
  whitespace is trimmed.
- `#` and `;` start full-line comments. Blank lines are ignored.
- Flag values accept `true`, `false`, `1`, `0`. Other values are
  `CSUGGEST_ERR_INVALID`.
- Values are parsed per the option type (integer, double, choice, string).
- An unknown section or key is `CSUGGEST_ERR_INVALID`.
- String values loaded from a file are copied into the state's arena,
  which grows dynamically through the state's allocator (starting at
  256 bytes, doubling). Arena exhaustion is `CSUGGEST_ERR_NOSPACE`; in
  stack-arena mode the bound is the caller's buffer.

Example (`deploy.conf`):

```ini
[prod]
region = eu
dry-run = true
```

## Environment variables

`csuggest_load_env(st, prefix)` reads variables named from the prefix, the
command path, and the long option name, uppercased, joined with `_`, with
`-` mapped to `_`.

| Option | Variable with prefix `DEPLOY` |
| --- | --- |
| root `--verbose` | `DEPLOY_VERBOSE` |
| `prod --region` | `DEPLOY_PROD_REGION` |
| `prod --dry-run` | `DEPLOY_PROD_DRY_RUN` |

Options without a long name are skipped. Flag variables accept `1` or
`true` to set, `0` or `false` to leave unset; any other value is
`CSUGGEST_ERR_INVALID`. A bad value for a typed option is
`CSUGGEST_ERR_INVALID`.

## `show_config`

`csuggest_show_config(st, out)` prints the resolved configuration for the
matched command (root options plus the matched subcommand's options) as
aligned `option value source` columns. Flags render as `0`/`1`; unset
strings render as `(none)`; `MULTI` values render comma-joined or
`(none)`.

```console
$ deploy prod --show-config
option         value   source
--verbose      0       default
--show-config  1       cli
--region       eu      file
--dry-run      0       default
--tag          (none)  default
--manifest     (none)  default
```

## Wiring in `main`

```c
const char *cfg = getenv("DEPLOY_CONFIG");
csuggest_load_file(&st, cfg ? cfg : "deploy.conf"); /* missing file: not an error */
csuggest_load_env(&st, "DEPLOY");
rc = csuggest_parse(&st, argc, argv);
```

The config file path itself cannot come from a CLI option in the same
parse, because layering runs before parsing. Use a fixed default path, an
environment variable, or pre-scan `argv` for the path before loading.
