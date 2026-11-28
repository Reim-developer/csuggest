#include <csuggest/parse.h>

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "internal.h"

/* ------------------------------------------------------------------ */
/* Tree helpers                                                        */
/* ------------------------------------------------------------------ */

static int count_options(const csuggest_cmd *cmd) {
    int n = cmd->option_count;
    int i;
    for (i = 0; i < cmd->subcommand_count; i++)
        n += count_options(&cmd->subcommands[i]);
    return n;
}

int csu_total_options(const csuggest_cmd *root) {
    return root ? count_options(root) : 0;
}

static int flat_index_rec(const csuggest_cmd *node, const csuggest_cmd *cmd,
                          int local, int *counter) {
    int i;
    if (node == cmd) {
        int idx;
        if (local < 0 || local >= node->option_count)
            return -1;
        idx = *counter + local;
        return idx;
    }
    *counter += node->option_count;
    for (i = 0; i < node->subcommand_count; i++) {
        int r = flat_index_rec(&node->subcommands[i], cmd, local, counter);
        if (r >= 0)
            return r;
    }
    return -1;
}

int csu_flat_index(const csuggest_cmd *root, const csuggest_cmd *cmd,
                   int local) {
    int counter = 0;
    if (!root || !cmd)
        return -1;
    return flat_index_rec(root, cmd, local, &counter);
}

static int option_by_flat_rec(const csuggest_cmd *node, int flat,
                              int *counter, const csuggest_cmd **cmd_out,
                              const csuggest_option **opt_out) {
    int i;
    if (flat >= *counter && flat < *counter + node->option_count) {
        *cmd_out = node;
        *opt_out = &node->options[flat - *counter];
        return 0;
    }
    *counter += node->option_count;
    for (i = 0; i < node->subcommand_count; i++) {
        if (option_by_flat_rec(&node->subcommands[i], flat, counter,
                               cmd_out, opt_out) == 0)
            return 0;
    }
    return -1;
}

int csu_option_by_flat(const csuggest_cmd *root, int flat,
                       const csuggest_cmd **cmd_out,
                       const csuggest_option **opt_out) {
    int counter = 0;
    if (!root || flat < 0)
        return -1;
    return option_by_flat_rec(root, flat, &counter, cmd_out, opt_out);
}

static int path_rec(const csuggest_cmd *node, const csuggest_cmd *target,
                    const csuggest_cmd **path, int depth, int cap,
                    int *out_len) {
    int i;
    if (depth >= cap)
        return -1;
    path[depth] = node;
    if (node == target) {
        *out_len = depth + 1;
        return 0;
    }
    for (i = 0; i < node->subcommand_count; i++) {
        if (path_rec(&node->subcommands[i], target, path, depth + 1, cap,
                     out_len) == 0)
            return 0;
    }
    return -1;
}

int csu_cmd_path_nodes(const csuggest_cmd *root, const csuggest_cmd *cmd,
                       const csuggest_cmd **path, int cap) {
    int len = 0;
    if (!root || !cmd || !path || cap <= 0)
        return -1;
    if (path_rec(root, cmd, path, 0, cap, &len) != 0)
        return -1;
    return len;
}

const csuggest_option *csu_find_long(const csuggest_cmd *cmd,
                                     const char *name, size_t len) {
    int i;
    if (!cmd || !name)
        return NULL;
    for (i = 0; i < cmd->option_count; i++) {
        const csuggest_option *opt = &cmd->options[i];
        if (opt->long_name && strlen(opt->long_name) == len &&
            strncmp(opt->long_name, name, len) == 0)
            return opt;
    }
    return NULL;
}

const csuggest_option *csu_find_short(const csuggest_cmd *cmd, char c) {
    int i;
    if (!cmd || c == 0)
        return NULL;
    for (i = 0; i < cmd->option_count; i++) {
        if (cmd->options[i].short_name == c)
            return &cmd->options[i];
    }
    return NULL;
}

const csuggest_cmd *csu_find_sub(const csuggest_cmd *cmd, const char *name,
                                 size_t len) {
    int i;
    if (!cmd || !name)
        return NULL;
    for (i = 0; i < cmd->subcommand_count; i++) {
        const csuggest_cmd *sub = &cmd->subcommands[i];
        if (strlen(sub->name) == len && strncmp(sub->name, name, len) == 0)
            return sub;
    }
    return NULL;
}

/* Finder: return the option matching the key in `cmd`, or NULL. The
 * key is a long name (len bytes) or a one-character short name
 * (len == 1). `csu_find_long` already has this shape; `csu_find_short`
 * is adapted by find_short_key below. */
typedef const csuggest_option *(*csu_option_finder)(
    const csuggest_cmd *cmd, const char *name, size_t len);

static const csuggest_option *find_short_key(const csuggest_cmd *cmd,
                                             const char *name, size_t len) {
    if (len != 1)
        return NULL;
    return csu_find_short(cmd, name[0]);
}

/* Scoped lookup: `cmd` first, then the root command (global options).
 * Sets *owner_out to the command that owns the option, when non-NULL. */
static const csuggest_option *csu_find_scoped(const csuggest_cmd *root,
                                              const csuggest_cmd *cmd,
                                              csu_option_finder find,
                                              const char *name, size_t len,
                                              const csuggest_cmd **owner_out) {
    const csuggest_option *opt = find(cmd, name, len);
    if (opt) {
        if (owner_out)
            *owner_out = cmd;
        return opt;
    }
    if (cmd != root) {
        opt = find(root, name, len);
        if (opt) {
            if (owner_out)
                *owner_out = root;
            return opt;
        }
    }
    return NULL;
}

const csuggest_option *csu_find_long_scoped(const csuggest_cmd *root,
                                            const csuggest_cmd *cmd,
                                            const char *name, size_t len,
                                            const csuggest_cmd **owner_out) {
    return csu_find_scoped(root, cmd, csu_find_long, name, len, owner_out);
}

const csuggest_option *csu_find_short_scoped(const csuggest_cmd *root,
                                             const csuggest_cmd *cmd, char c,
                                             const csuggest_cmd **owner_out) {
    const char name[2] = { c, '\0' };
    return csu_find_scoped(root, cmd, find_short_key, name, 1, owner_out);
}

/* ------------------------------------------------------------------ */
/* Value conversion                                                    */
/* ------------------------------------------------------------------ */

int csu_parse_long(const char *s, long *out) {
    char *end = NULL;
    long v;
    if (!s || *s == '\0')
        return CSUGGEST_ERR_INVALID;
    /* strtol skips leading whitespace, but a value with a leading space
     * is not a clean integer: reject it so " 42" and "42 " are treated
     * alike (both invalid). */
    if (isspace((unsigned char)*s))
        return CSUGGEST_ERR_INVALID;
    errno = 0;
    v = strtol(s, &end, 10);
    if (errno == ERANGE || end == s || *end != '\0')
        return CSUGGEST_ERR_INVALID;
    *out = v;
    return CSUGGEST_OK;
}

int csu_parse_double(const char *s, double *out) {
    char *end = NULL;
    double v;
    const char *p;
    if (!s || *s == '\0')
        return CSUGGEST_ERR_INVALID;
    /* As above: strtod skips leading whitespace; reject it. */
    if (isspace((unsigned char)*s))
        return CSUGGEST_ERR_INVALID;
    /* strtod accepts hex floats ("0x1p4") and the words "nan"/"inf", none
     * of which is a decimal number a CLI user means. Reject them so a
     * DOUBLE value is always a finite decimal. */
    p = s;
    if (*p == '+' || *p == '-')
        p++;
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X'))
        return CSUGGEST_ERR_INVALID;
    errno = 0;
    v = strtod(s, &end);
    if (errno == ERANGE || end == s || *end != '\0')
        return CSUGGEST_ERR_INVALID;
    if (!isfinite(v))
        return CSUGGEST_ERR_INVALID;
    *out = v;
    return CSUGGEST_OK;
}

int csu_iequals(const char *a, const char *b) {
    if (!a || !b)
        return 0;
    while (*a && *b) {
        char ca = *a;
        char cb = *b;
        if (ca >= 'A' && ca <= 'Z')
            ca = (char)(ca + 32);
        if (cb >= 'A' && cb <= 'Z')
            cb = (char)(cb + 32);
        if (ca != cb)
            return 0;
        a++;
        b++;
    }
    return *a == *b;
}

/* ------------------------------------------------------------------ */
/* Value assignment                                                    */
/* ------------------------------------------------------------------ */

/* Value setters, one per csuggest_type. Each writes the converted value
 * into opt->dest and returns CSUGGEST_OK, or a negative error. The
 * wrapper (csu_set_value) ensures tracking and rejects a NULL value for
 * non-flag types before dispatching, and marks the option set after a
 * successful write. */
typedef int (*csu_setter)(csuggest_state *st, const csuggest_cmd *cmd,
                          const csuggest_option *opt, const char *value,
                          int source, int copy);

static int set_flag(csuggest_state *st, const csuggest_cmd *cmd,
                    const csuggest_option *opt, const char *value,
                    int source, int copy) {
    (void)st;
    (void)cmd;
    (void)source;
    (void)copy;
    if (value && !csu_iequals(value, "true") && strcmp(value, "1") != 0)
        return CSUGGEST_ERR_INVALID;
    if (opt->dest)
        *(int *)opt->dest = 1;
    return CSUGGEST_OK;
}

static int set_int(csuggest_state *st, const csuggest_cmd *cmd,
                   const csuggest_option *opt, const char *value,
                   int source, int copy) {
    long v;
    int rc;
    (void)st;
    (void)cmd;
    (void)source;
    (void)copy;
    rc = csu_parse_long(value, &v);
    if (rc != CSUGGEST_OK)
        return rc;
    if (opt->dest)
        *(long *)opt->dest = v;
    return CSUGGEST_OK;
}

static int set_double(csuggest_state *st, const csuggest_cmd *cmd,
                      const csuggest_option *opt, const char *value,
                      int source, int copy) {
    double v;
    int rc;
    (void)st;
    (void)cmd;
    (void)source;
    (void)copy;
    rc = csu_parse_double(value, &v);
    if (rc != CSUGGEST_OK)
        return rc;
    if (opt->dest)
        *(double *)opt->dest = v;
    return CSUGGEST_OK;
}

static int set_choice(csuggest_state *st, const csuggest_cmd *cmd,
                      const csuggest_option *opt, const char *value,
                      int source, int copy) {
    const char *match = NULL;
    int i;
    (void)st;
    (void)cmd;
    (void)source;
    (void)copy;
    if (opt->choices) {
        for (i = 0; opt->choices[i]; i++) {
            if (strcmp(opt->choices[i], value) == 0) {
                match = opt->choices[i];
                break;
            }
        }
    }
    if (!match)
        return CSUGGEST_ERR_INVALID;
    if (opt->dest)
        *(const char **)opt->dest = match;
    return CSUGGEST_OK;
}

static int set_multi(csuggest_state *st, const csuggest_cmd *cmd,
                     const csuggest_option *opt, const char *value,
                     int source, int copy) {
    csuggest_str_list *list = (csuggest_str_list *)opt->dest;
    const char *stored = value;
    if (copy) {
        stored = csu_arena_copy(st, value);
        if (!stored)
            return CSUGGEST_ERR_NOSPACE;
    }
    if (list) {
        int flat0 = csu_flat_index(st->root, cmd,
                                   (int)(opt - cmd->options));
        /* A higher layer replaces a lower layer's values. */
        if (flat0 >= 0 && csu_is_set(st, flat0) &&
            csu_source_of(st, flat0) < source)
            list->count = 0;
        if (list->count >= list->cap)
            return CSUGGEST_ERR_NOSPACE;
        list->items[list->count++] = stored;
    }
    return CSUGGEST_OK;
}

/* STRING, PATH, and DIR all store a (possibly arena-copied) string. */
static int set_string(csuggest_state *st, const csuggest_cmd *cmd,
                      const csuggest_option *opt, const char *value,
                      int source, int copy) {
    const char *stored = value;
    (void)cmd;
    (void)source;
    if (copy) {
        stored = csu_arena_copy(st, value);
        if (!stored)
            return CSUGGEST_ERR_NOSPACE;
    }
    if (opt->dest)
        *(const char **)opt->dest = stored;
    return CSUGGEST_OK;
}

static const csu_setter csu_setters[] = {
    [CSUGGEST_FLAG] = set_flag,
    [CSUGGEST_STRING] = set_string,
    [CSUGGEST_INT] = set_int,
    [CSUGGEST_DOUBLE] = set_double,
    [CSUGGEST_PATH] = set_string,
    [CSUGGEST_DIR] = set_string,
    [CSUGGEST_CHOICE] = set_choice,
    [CSUGGEST_MULTI] = set_multi,
};

int csu_set_value(csuggest_state *st, const csuggest_cmd *cmd,
                  const csuggest_option *opt, const char *value,
                  int source, int copy) {
    int flat;
    csu_setter setter;
    int rc;

    /* Ensure tracking covers this option before writing anything, so a
     * short allocator fails before any side effect. */
    flat = csu_flat_index(st->root, cmd, (int)(opt - cmd->options));
    if (flat >= 0) {
        int rc0 = csu_ensure_option(st, flat);
        if (rc0 != CSUGGEST_OK)
            return rc0;
    }
    if (opt->type != CSUGGEST_FLAG && value == NULL)
        return CSUGGEST_ERR_MISSING;
    if (opt->type < 0 ||
        (size_t)opt->type >= sizeof(csu_setters) / sizeof(csu_setters[0]))
        return CSUGGEST_ERR_INVALID;
    setter = csu_setters[opt->type];
    if (!setter)
        return CSUGGEST_ERR_INVALID;
    rc = setter(st, cmd, opt, value, source, copy);
    if (rc != CSUGGEST_OK)
        return rc;

    /* Tracking was ensured at the top, so this cannot fail. */
    if (flat >= 0) {
        st->set[flat] = 1;
        st->source[flat] = (unsigned char)source;
    }
    return CSUGGEST_OK;
}

int csu_layer_set(csuggest_state *st, const csuggest_cmd *cmd,
                  const csuggest_option *opt, const char *value,
                  int source, int copy) {
    int flat = csu_flat_index(st->root, cmd, (int)(opt - cmd->options));
    /* A layer only fills options not yet set by a layer of equal or higher
     * precedence; it overwrites lower layers. Within one layer, a repeated
     * key is first-wins, except MULTI which appends. */
    if (flat >= 0 && csu_is_set(st, flat)) {
        if (csu_source_of(st, flat) > source)
            return CSUGGEST_OK;
        if (csu_source_of(st, flat) == source &&
            opt->type != CSUGGEST_MULTI)
            return CSUGGEST_OK;
    }
    return csu_set_value(st, cmd, opt, value, source, copy);
}

/* ------------------------------------------------------------------ */
/* Public API                                                          */
/* ------------------------------------------------------------------ */

static void set_error(csuggest_state *st, int err, int arg,
                      const char *token) {
    st->error = err;
    st->error_arg = arg;
    st->error_token = token;
}

/* Apply one parsed option: flag check, value acquisition, set_value,
 * and error reporting. `attached` is the value attached to the token
 * (`--name=value` or `-rVALUE`), or NULL to take the next argv element.
 * A flag with an attached value is an error; a flag never consumes the
 * next element. On error the state records it and the error is
 * returned; on success CSUGGEST_OK. `*i` advances when the value came
 * from the next argv element. */
static int apply_option(csuggest_state *st, int argc, char **argv, int *i,
                        const csuggest_cmd *owner,
                        const csuggest_option *opt, const char *attached,
                        const char *tok) {
    const char *value;
    int value_arg;
    int rc;
    if (opt->type == CSUGGEST_FLAG) {
        if (attached) {
            set_error(st, CSUGGEST_ERR_INVALID, *i, tok);
            return CSUGGEST_ERR_INVALID;
        }
        rc = csu_set_value(st, owner, opt, NULL, 3, 0);
        if (rc != CSUGGEST_OK) {
            set_error(st, rc, *i, tok);
            return rc;
        }
        return CSUGGEST_OK;
    }
    if (attached) {
        value = attached;
        value_arg = *i;
    } else {
        if (*i + 1 >= argc) {
            set_error(st, CSUGGEST_ERR_MISSING, *i, tok);
            return CSUGGEST_ERR_MISSING;
        }
        value = argv[++(*i)];
        value_arg = *i;
    }
    rc = csu_set_value(st, owner, opt, value, 3, 0);
    if (rc != CSUGGEST_OK) {
        set_error(st, rc, value_arg, argv[value_arg]);
        return rc;
    }
    return CSUGGEST_OK;
}

/* 1 when `target` is `node` or in the subtree rooted at `node`. */
static int csu_tree_contains(const csuggest_cmd *node,
                             const csuggest_cmd *target) {
    int i;
    if (!node || !target)
        return 0;
    if (node == target)
        return 1;
    for (i = 0; i < node->subcommand_count; i++) {
        if (csu_tree_contains(&node->subcommands[i], target))
            return 1;
    }
    return 0;
}

/* Check required options on the path from `cmd` to `matched` (inclusive).
 * Returns CSUGGEST_OK, or CSUGGEST_ERR_MISSING with the state's error set
 * to the first missing required option. The walk is recursive, so unlike
 * a fixed-size path array it has no depth cliff: a required option on a
 * command 100 levels deep is enforced just like one on the root. */
static int check_required(csuggest_state *st, const csuggest_cmd *cmd,
                          const csuggest_cmd *matched) {
    int k;
    for (k = 0; k < cmd->option_count; k++) {
        const csuggest_option *opt = &cmd->options[k];
        int flat;
        if (!(opt->flags & CSUGGEST_OPT_REQUIRED))
            continue;
        flat = csu_flat_index(st->root, cmd, k);
        if (flat < 0)
            continue; /* option not in the tree: cannot verify */
        if (csu_is_set(st, flat))
            continue;
        set_error(st, CSUGGEST_ERR_MISSING, -1, opt->long_name);
        return CSUGGEST_ERR_MISSING;
    }
    if (cmd == matched)
        return CSUGGEST_OK;
    {
        int i;
        for (i = 0; i < cmd->subcommand_count; i++) {
            const csuggest_cmd *sub = &cmd->subcommands[i];
            if (csu_tree_contains(sub, matched))
                return check_required(st, sub, matched);
        }
    }
    return CSUGGEST_OK;
}

int csuggest_parse(csuggest_state *st, int argc, char **argv) {
    const csuggest_cmd *cmd;
    int end_opts = 0;
    int i;

    if (!st || !argv || argc < 1)
        return CSUGGEST_ERR_INVALID;
    if (!st->root) {
        set_error(st, CSUGGEST_ERR_INVALID, -1, NULL);
        return CSUGGEST_ERR_INVALID;
    }
    cmd = st->root;
    st->matched = cmd;
    st->error = CSUGGEST_OK;
    st->error_arg = -1;
    st->error_token = NULL;
    st->pos_argc = 0;
    /* A state may be parsed again with a new argv. The CLI layer is this
     * parse's: forget what a previous parse set, so a required option is
     * not satisfied by stale tracking and a MULTI list does not look
     * already-set by the CLI. File (1) and env (2) layers are kept: they
     * were loaded before this parse and still apply. Caller-owned dests
     * (including a MULTI list's count) are the caller's to reset between
     * parses. */
    if (st->set && st->source) {
        int cap = st->set_cap < st->source_cap ? st->set_cap
                                               : st->source_cap;
        int k;
        for (k = 0; k < cap; k++) {
            if (st->source[k] == 3) {
                st->set[k] = 0;
                st->source[k] = 0;
            }
        }
    }

    for (i = 1; i < argc; i++) {
        char *tok = argv[i];
        if (end_opts) {
            if (csu_push_positional(st, tok) != CSUGGEST_OK) {
                set_error(st, CSUGGEST_ERR_NOSPACE, i, tok);
                return CSUGGEST_ERR_NOSPACE;
            }
            continue;
        }
        if (strcmp(tok, "--") == 0) {
            end_opts = 1;
            continue;
        }
        if (tok[0] == '-' && tok[1] == '-' && tok[2] != '\0') {
            /* Long option: --name or --name=value. */
            const char *name = tok + 2;
            char *eq = strchr(tok, '=');
            size_t name_len =
                eq ? (size_t)(eq - name) : strlen(name);
            const csuggest_option *opt;
            const csuggest_cmd *owner = cmd;
            int rc;
            if (name_len == 4 && strncmp(name, "help", 4) == 0 && !eq) {
                st->matched = cmd;
                return CSUGGEST_HELP;
            }
            opt = csu_find_long_scoped(st->root, cmd, name, name_len,
                                       &owner);
            if (!opt) {
                set_error(st, CSUGGEST_ERR_UNKNOWN, i, tok);
                return CSUGGEST_ERR_UNKNOWN;
            }
            rc = apply_option(st, argc, argv, &i, owner, opt,
                              eq ? eq + 1 : NULL, tok);
            if (rc != CSUGGEST_OK)
                return rc;
            continue;
        }
        if (tok[0] == '-' && tok[1] != '\0' && tok[1] != '-') {
            /* Short option cluster: -v, -abc, -rVALUE, -r VALUE. */
            size_t j;
            for (j = 1; tok[j] != '\0'; j++) {
                char c = tok[j];
                const csuggest_option *opt;
                const csuggest_cmd *owner = cmd;
                const char *attached;
                int rc;
                if (c == 'h') {
                    st->matched = cmd;
                    return CSUGGEST_HELP;
                }
                opt = csu_find_short_scoped(st->root, cmd, c, &owner);
                if (!opt) {
                    set_error(st, CSUGGEST_ERR_UNKNOWN, i, tok);
                    return CSUGGEST_ERR_UNKNOWN;
                }
                /* A flag takes no value; the rest of the cluster is more
                 * options. A value option takes the rest as its value,
                 * or the next argv element when the rest is empty. */
                attached = opt->type == CSUGGEST_FLAG
                               ? NULL
                               : (tok[j + 1] != '\0' ? tok + j + 1 : NULL);
                rc = apply_option(st, argc, argv, &i, owner, opt, attached,
                                  tok);
                if (rc != CSUGGEST_OK)
                    return rc;
                if (opt->type != CSUGGEST_FLAG)
                    break; /* value consumed the rest of the cluster */
            }
            continue;
        }
        /* Non-option token: subcommand or positional. */
        {
            const csuggest_cmd *sub =
                csu_find_sub(cmd, tok, strlen(tok));
            if (sub) {
                cmd = sub;
                st->matched = cmd;
                continue;
            }
            /* A command with subcommands takes no positionals: an
             * unmatched token is a mistyped subcommand, not a value.
             * A bare typo must fail loudly, never print help with
             * exit 0. Leaf commands (no subcommands) take
             * positionals below. */
            if (cmd->subcommand_count > 0) {
                set_error(st, CSUGGEST_ERR_UNKNOWN, i, tok);
                return CSUGGEST_ERR_UNKNOWN;
            }
            if (csu_push_positional(st, tok) != CSUGGEST_OK) {
                set_error(st, CSUGGEST_ERR_NOSPACE, i, tok);
                return CSUGGEST_ERR_NOSPACE;
            }
        }
    }

    /* Required options along the matched path. */
    {
        int rc = check_required(st, st->root, st->matched);
        if (rc != CSUGGEST_OK)
            return rc;
    }

    return CSUGGEST_OK;
}

int csuggest_dispatch(csuggest_state *st) {
    if (!st || !st->matched)
        return CSUGGEST_ERR_INVALID;
    if (!st->matched->handler) {
        set_error(st, CSUGGEST_ERR_NOHANDLER, -1, st->matched->name);
        return CSUGGEST_ERR_NOHANDLER;
    }
    return st->matched->handler(st->matched->ctx, st->matched,
                                st->pos_argc, st->pos_argv);
}
