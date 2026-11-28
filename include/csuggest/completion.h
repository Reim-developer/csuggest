#ifndef CSUGGEST_COMPLETION_H
#define CSUGGEST_COMPLETION_H

#include <stdio.h>

#include <csuggest/types.h>

/* Emit a shell completion script for `root` to a caller-opened FILE.
 * `shell` is "bash", "zsh", "fish" or "powershell". Returns bytes written,
 * CSUGGEST_ERR_INVALID for an unknown shell, or CSUGGEST_ERR_IO on I/O
 * error. The program name in the scripts is root->name. */
int csuggest_emit_completion(const csuggest_cmd *root, const char *shell,
                             FILE *out);

/* The shells `csuggest_emit_completion` supports, in registry order.
 * `csuggest_completion_shell_count` returns the number of shells.
 * `csuggest_completion_shell_name` / `csuggest_completion_shell_doc`
 * return the shell's name and a one-line description of the mechanism it
 * uses, or NULL when `i` is out of range. */
int csuggest_completion_shell_count(void);
const char *csuggest_completion_shell_name(int i);
const char *csuggest_completion_shell_doc(int i);

/* Dynamic completion. `words` are the completed words, `current` is the
 * word being completed (may be ""). Fills at most `cap` candidates into
 * caller-allocated `out`. Returns the number of candidates, or
 * CSUGGEST_ERR_NOSPACE when more candidates exist than `cap` (the first
 * `cap` are still filled). */
int csuggest_complete(const csuggest_cmd *root, char *const *words,
                      int word_count, const char *current,
                      csuggest_candidate *out, int cap);

/* Handle a `prog __complete ...` invocation. Returns 1 when argv was a
 * completion request (answer written to `out`, one candidate per line as
 * `text<TAB>description`), 0 when it was not, negative on error. */
int csuggest_handle_complete(const csuggest_cmd *root, int argc, char **argv,
                             FILE *out);

#endif /* CSUGGEST_COMPLETION_H */
