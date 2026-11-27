#ifndef CSUGGEST_CONFIG_H
#define CSUGGEST_CONFIG_H

#include <stdio.h>

#include <csuggest/types.h>

/* Load option values from a config file. INI-like: lines before any section
 * apply to the root command; `[name]` sections apply to the subcommand of
 * that name (dotted paths for nested subcommands, e.g. `[a.b]`). Lines are
 * `key = value` with the key being a long option name; `#` and `;` start
 * full-line comments; blank lines are ignored. A missing file is not an
 * error (returns CSUGGEST_OK). A layer overwrites values set by lower
 * layers; within one file, a repeated key is first-wins, except MULTI
 * options, which append. Returns a negative error on malformed input or
 * unreadable files. */
int csuggest_load_file(csuggest_state *st, const char *path);

/* Load option values from environment variables. The variable name is the
 * prefix, the command path and the long option name, uppercased, joined with
 * `_`, with `-` mapped to `_` (e.g. prefix DEPLOY, command prod, option
 * region -> DEPLOY_PROD_REGION). Flag variables accept "1"/"true" to set
 * and "0"/"false" to leave unset. A layer overwrites values set by lower
 * layers; within one layer, a repeated variable is first-wins, except MULTI
 * options, which append. */
int csuggest_load_env(csuggest_state *st, const char *prefix);

/* Print the resolved configuration for the matched command (root options
 * plus the matched subcommand's options) as aligned `option value source`
 * columns, where source is one of default/file/env/cli. Returns bytes
 * written, or a negative error. */
int csuggest_show_config(const csuggest_state *st, FILE *out);

#endif /* CSUGGEST_CONFIG_H */
