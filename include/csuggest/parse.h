#ifndef CSUGGEST_PARSE_H
#define CSUGGEST_PARSE_H

#include <csuggest/types.h>

/* Create parse state for `root`. `alloc` selects the allocator; NULL
 * means the default (heap) allocator. Returns NULL when `root` is NULL,
 * when the allocator is incomplete (any function pointer NULL), or when
 * allocation fails. The returned state must be freed with
 * csuggest_state_free. */
csuggest_state *csuggest_state_new(const csuggest_cmd *root,
                                   const csuggest_allocator *alloc);

/* Free the state and all memory the library allocated through its
 * allocator, including the state itself. A no-op on NULL. Safe in
 * stack-arena mode (free is a no-op there); the caller's buffer lifetime
 * is the caller's. */
void csuggest_state_free(csuggest_state *st);

/* Accessors. Each is safe on a NULL state: matched returns NULL, error
 * returns CSUGGEST_ERR_INVALID, error_arg returns -1, error_token
 * returns NULL, positional_count returns 0, and positional returns
 * NULL. */
const csuggest_cmd *csuggest_matched(const csuggest_state *st);
int csuggest_error(const csuggest_state *st);
int csuggest_error_arg(const csuggest_state *st);
const char *csuggest_error_token(const csuggest_state *st);
int csuggest_positional_count(const csuggest_state *st);
/* The i-th positional (borrowed argv pointer), or NULL when i is out of
 * range. */
char *csuggest_positional(const csuggest_state *st, int i);

/* Parse argv against the command tree.
 *
 * Long options: `--name` and `--name=value`. Short options: `-v`, combined
 * flag shorts `-abc`; a short option taking a value consumes the rest of the
 * token as its value, else the next argv element. `--` ends option parsing.
 * The first non-option token matching a subcommand name descends; root
 * options are global and apply before and after the subcommand, while a
 * subcommand's options apply only after descending. A non-option token at a
 * command with subcommands that matches no subcommand is an error
 * (CSUGGEST_ERR_UNKNOWN). At a leaf command (no subcommands), remaining
 * non-option tokens are positionals (borrowed argv pointers).
 *
 * `--help` and `-h` are built-in: returns CSUGGEST_HELP with the matched
 * command set to the command help was asked for. On error returns a
 * negative code and fills the state's error, error_arg, and error_token.
 * Parse always writes option values and marks them as set by the CLI
 * layer. */
int csuggest_parse(csuggest_state *st, int argc, char **argv);

/* Call the matched command's handler with the parsed positionals. Returns
 * the handler's return value, or CSUGGEST_ERR_NOHANDLER when the matched
 * command has no handler. Call only after csuggest_parse returned
 * CSUGGEST_OK. */
int csuggest_dispatch(csuggest_state *st);

#endif /* CSUGGEST_PARSE_H */
