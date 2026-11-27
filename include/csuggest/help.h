#ifndef CSUGGEST_HELP_H
#define CSUGGEST_HELP_H

#include <stdio.h>

#include <csuggest/types.h>

/* Print help for `cmd` to a caller-opened FILE. `root` is the tree root,
 * used to build the Usage path (e.g. "deploy prod"); it may be NULL, in
 * which case only `cmd->name` is shown. Returns bytes written, or a
 * negative error. Hidden options and commands are omitted. */
int csuggest_print_help(const csuggest_cmd *root, const csuggest_cmd *cmd,
                        FILE *out);

/* Print one error line for the state to a caller-opened FILE, e.g.
 * "deploy: error: unknown option '--foo'". Returns bytes written, or a
 * negative error. */
int csuggest_print_error(const csuggest_state *st, FILE *out);

#endif /* CSUGGEST_HELP_H */
