#ifndef CSUGGEST_INTERNAL_H
#define CSUGGEST_INTERNAL_H

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <csuggest.h>

/* Full definition of the opaque state (private). `set` and `source` use a
 * flat preorder index over the whole command tree: root options first,
 * then each subcommand's options in order, recursively. The three
 * buffers (set/source, positionals, config arena) grow on demand through
 * the state's allocator; they start NULL and are allocated lazily.
 *
 * `error_token` is a borrowed pointer (an argv token, an option long
 * name, or a file path) describing the failure; NULL when there is none.
 * Config-file string values are copied into `arena` and remain valid as
 * long as the state is alive. */
struct csuggest_state {
    const csuggest_cmd *root;
    const csuggest_cmd *matched;  /* deepest command matched */
    int error;
    int error_arg;                /* argv index of the offending token, -1 if none */
    const char *error_token;      /* borrowed, see above */
    csuggest_allocator alloc;     /* copy of the allocator used by this state */
    unsigned char *set;           /* 1 if the option was set (any layer) */
    unsigned char *source;        /* 0 default, 1 file, 2 env, 3 cli */
    int set_cap;                  /* capacity of set/source arrays */
    int source_cap;
    char **pos_argv;              /* borrowed argv pointers */
    int pos_argc;
    int pos_cap;
    char *arena;                  /* config-file string values */
    size_t arena_used;
    size_t arena_cap;
};

/* State memory management (state.c). Grow *ptr (element size elem,
 * current capacity *cap) to cover `need` elements, doubling from 16.
 * The new region is zeroed. Returns CSUGGEST_OK or
 * CSUGGEST_ERR_NOSPACE. */
int csu_grow_array(csuggest_state *st, void **ptr, int *cap, size_t elem,
                   int need);
/* Ensure set/source cover flat index `flat`. */
int csu_ensure_option(csuggest_state *st, int flat);
/* 1 when option `flat` was set by any layer (0 when out of range). */
int csu_is_set(const csuggest_state *st, int flat);
/* Source layer of option `flat` (0 default when out of range). */
int csu_source_of(const csuggest_state *st, int flat);
/* Append a positional (grows the array). */
int csu_push_positional(csuggest_state *st, char *tok);

/* Tree helpers (parse.c). */
int csu_total_options(const csuggest_cmd *root);
int csu_flat_index(const csuggest_cmd *root, const csuggest_cmd *cmd, int local);
int csu_option_by_flat(const csuggest_cmd *root, int flat,
                       const csuggest_cmd **cmd_out,
                       const csuggest_option **opt_out);
const csuggest_option *csu_find_long(const csuggest_cmd *cmd,
                                     const char *name, size_t len);
const csuggest_option *csu_find_short(const csuggest_cmd *cmd, char c);
const csuggest_cmd *csu_find_sub(const csuggest_cmd *cmd,
                                 const char *name, size_t len);
/* Scoped lookup: `cmd` first, then the root command (global options).
 * Sets *owner_out to the command that owns the option, when non-NULL. */
const csuggest_option *csu_find_long_scoped(const csuggest_cmd *root,
                                            const csuggest_cmd *cmd,
                                            const char *name, size_t len,
                                            const csuggest_cmd **owner_out);
const csuggest_option *csu_find_short_scoped(const csuggest_cmd *root,
                                             const csuggest_cmd *cmd, char c,
                                             const csuggest_cmd **owner_out);

/* Value conversion (parse.c). */
int csu_parse_long(const char *s, long *out);
int csu_parse_double(const char *s, double *out);
int csu_iequals(const char *a, const char *b);

/* Command path (parse.c). Fills path[0..len-1] from root to cmd; returns
 * the path length, or -1 when cmd is not in the tree or cap is too small. */
int csu_cmd_path_nodes(const csuggest_cmd *root, const csuggest_cmd *cmd,
                       const csuggest_cmd **path, int cap);

/* Command path as a space-joined string, e.g. "prod sub" (completion.c).
 * Empty for the root command. Truncates to cap - 1. */
void csu_cmd_path(const csuggest_cmd *root, const csuggest_cmd *cmd,
                  char *buf, size_t cap);

/* Value assignment (parse.c).
 * csu_set_value always writes. csu_layer_set only fills options not yet set
 * by another layer (MULTI appends when set by the same layer).
 * `value` is NULL only for flags. `copy` arena-copies string values. */
int csu_set_value(csuggest_state *st, const csuggest_cmd *cmd,
                  const csuggest_option *opt, const char *value,
                  int source, int copy);
int csu_layer_set(csuggest_state *st, const csuggest_cmd *cmd,
                  const csuggest_option *opt, const char *value,
                  int source, int copy);
/* Copy a string into the state's config arena; NULL when it does not fit.
 * The copy lives as long as the state. */
const char *csu_arena_copy(csuggest_state *st, const char *s);

/* Shell emitters (completion_*.c). Each returns bytes written or negative. */
int csu_emit_bash(const csuggest_cmd *root, FILE *out);
int csu_emit_zsh(const csuggest_cmd *root, FILE *out);
int csu_emit_fish(const csuggest_cmd *root, FILE *out);
int csu_emit_powershell(const csuggest_cmd *root, FILE *out);

/* Template rendering (template.c). A variable pairs a placeholder token
 * with its replacement value. Tokens are plain identifiers
 * (e.g. __CSUGGEST_PROG__), so a template file is a valid shell script.
 * Values are written verbatim and never re-scanned. Rendering streams to
 * the caller's FILE: nothing is allocated. Returns 0, or -1 on I/O
 * error. */
typedef struct csu_tmpl_var {
    const char *token;
    const char *value;
} csu_tmpl_var;
int csu_render_template(FILE *out, int *total, const unsigned char *data,
                        size_t len, const csu_tmpl_var *vars, int nvars);

/* Embedded templates (generated by cmake/embed_templates.cmake from
 * files in templates/). */
extern const unsigned char csu_tmpl_bash[];
extern const size_t csu_tmpl_bash_len;
extern const unsigned char csu_tmpl_powershell[];
extern const size_t csu_tmpl_powershell_len;
extern const unsigned char csu_tmpl_zsh_header[];
extern const size_t csu_tmpl_zsh_header_len;
extern const unsigned char csu_tmpl_zsh_footer[];
extern const size_t csu_tmpl_zsh_footer_len;
extern const unsigned char csu_tmpl_fish_header[];
extern const size_t csu_tmpl_fish_header_len;

/* Byte-counting write helpers: accumulate into *total, return -1 on error. */
static inline int csu_emit(FILE *out, int *total, const char *s) {
    int n = fputs(s, out);
    if (n < 0)
        return -1;
    *total += n;
    return 0;
}

static inline int csu_emitf(FILE *out, int *total, const char *fmt, ...) {
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vfprintf(out, fmt, ap);
    va_end(ap);
    if (n < 0)
        return -1;
    *total += n;
    return 0;
}

static inline int csu_takes_value(const csuggest_option *opt) {
    return opt->type != CSUGGEST_FLAG;
}
/* Sanitize a name into a shell identifier: keep [A-Za-z0-9_], else '_'. */
static inline void csu_sanitize(char *dst, size_t cap, const char *src) {
    size_t i;
    for (i = 0; src[i] != '\0' && i + 1 < cap; i++) {
        char c = src[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_')
            dst[i] = c;
        else
            dst[i] = '_';
    }
    dst[i] = '\0';
}
static inline int csu_option_visible(const csuggest_option *opt) {
    return !(opt->flags & CSUGGEST_OPT_HIDDEN);
}
static inline int csu_cmd_visible(const csuggest_cmd *cmd) {
    return !(cmd->flags & CSUGGEST_CMD_HIDDEN);
}
/* True when the user defined their own --help/-h option (the built-in
 * help line is then omitted from help and completion). */
static inline int csu_help_shadowed(const csuggest_cmd *cmd) {
    int i;
    for (i = 0; i < cmd->option_count; i++) {
        const csuggest_option *opt = &cmd->options[i];
        if (opt->short_name == 'h')
            return 1;
        if (opt->long_name && strcmp(opt->long_name, "help") == 0)
            return 1;
    }
    return 0;
}

#endif /* CSUGGEST_INTERNAL_H */
