#include <csuggest/parse.h>

#include <errno.h>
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

const csuggest_option *csu_find_long_scoped(const csuggest_cmd *root,
                                            const csuggest_cmd *cmd,
                                            const char *name, size_t len,
                                            const csuggest_cmd **owner_out) {
    const csuggest_option *opt = csu_find_long(cmd, name, len);
    if (opt) {
        if (owner_out)
            *owner_out = cmd;
        return opt;
    }
    if (cmd != root) {
        opt = csu_find_long(root, name, len);
        if (opt) {
            if (owner_out)
                *owner_out = root;
            return opt;
        }
    }
    return NULL;
}

const csuggest_option *csu_find_short_scoped(const csuggest_cmd *root,
                                             const csuggest_cmd *cmd, char c,
                                             const csuggest_cmd **owner_out) {
    const csuggest_option *opt = csu_find_short(cmd, c);
    if (opt) {
        if (owner_out)
            *owner_out = cmd;
        return opt;
    }
    if (cmd != root) {
        opt = csu_find_short(root, c);
        if (opt) {
            if (owner_out)
                *owner_out = root;
            return opt;
        }
    }
    return NULL;
}

/* ------------------------------------------------------------------ */
/* Value conversion                                                    */
/* ------------------------------------------------------------------ */

int csu_parse_long(const char *s, long *out) {
    char *end = NULL;
    long v;
    if (!s || *s == '\0')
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
    if (!s || *s == '\0')
        return CSUGGEST_ERR_INVALID;
    errno = 0;
    v = strtod(s, &end);
    if (errno == ERANGE || end == s || *end != '\0')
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

int csu_set_value(csuggest_state *st, const csuggest_cmd *cmd,
                  const csuggest_option *opt, const char *value,
                  int source, int copy) {
    int flat;

    /* Ensure tracking covers this option before writing anything, so a
     * short allocator fails before any side effect. */
    flat = csu_flat_index(st->root, cmd, (int)(opt - cmd->options));
    if (flat >= 0) {
        int rc0 = csu_ensure_option(st, flat);
        if (rc0 != CSUGGEST_OK)
            return rc0;
    }
    if (opt->type == CSUGGEST_FLAG) {
        if (value && !csu_iequals(value, "true") && strcmp(value, "1") != 0)
            return CSUGGEST_ERR_INVALID;
        if (opt->dest)
            *(int *)opt->dest = 1;
    } else if (value == NULL) {
        return CSUGGEST_ERR_MISSING;
    } else if (opt->type == CSUGGEST_INT) {
        long v;
        int rc = csu_parse_long(value, &v);
        if (rc != CSUGGEST_OK)
            return rc;
        if (opt->dest)
            *(long *)opt->dest = v;
    } else if (opt->type == CSUGGEST_DOUBLE) {
        double v;
        int rc = csu_parse_double(value, &v);
        if (rc != CSUGGEST_OK)
            return rc;
        if (opt->dest)
            *(double *)opt->dest = v;
    } else if (opt->type == CSUGGEST_CHOICE) {
        const char *match = NULL;
        int i;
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
    } else if (opt->type == CSUGGEST_MULTI) {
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
    } else { /* CSUGGEST_STRING, CSUGGEST_PATH, CSUGGEST_DIR */
        const char *stored = value;
        if (copy) {
            stored = csu_arena_copy(st, value);
            if (!stored)
                return CSUGGEST_ERR_NOSPACE;
        }
        if (opt->dest)
            *(const char **)opt->dest = stored;
    }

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

#define CSUGGEST_MAX_DEPTH 64

int csuggest_parse(csuggest_state *st, int argc, char **argv) {
    const csuggest_cmd *cmd;
    const csuggest_cmd *path[CSUGGEST_MAX_DEPTH];
    int depth = 0;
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
    path[depth++] = cmd;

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
            const char *value;
            int value_arg;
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
            if (opt->type == CSUGGEST_FLAG) {
                if (eq) {
                    set_error(st, CSUGGEST_ERR_INVALID, i, tok);
                    return CSUGGEST_ERR_INVALID;
                }
                rc = csu_set_value(st, owner, opt, NULL, 3, 0);
                if (rc != CSUGGEST_OK) {
                    set_error(st, rc, i, tok);
                    return rc;
                }
                continue;
            }
            if (eq) {
                value = eq + 1;
                value_arg = i;
            } else {
                if (i + 1 >= argc) {
                    set_error(st, CSUGGEST_ERR_MISSING, i, tok);
                    return CSUGGEST_ERR_MISSING;
                }
                value = argv[++i];
                value_arg = i;
            }
            rc = csu_set_value(st, owner, opt, value, 3, 0);
            if (rc != CSUGGEST_OK) {
                set_error(st, rc, value_arg, argv[value_arg]);
                return rc;
            }
            continue;
        }
        if (tok[0] == '-' && tok[1] != '\0' && tok[1] != '-') {
            /* Short option cluster: -v, -abc, -rVALUE, -r VALUE. */
            size_t j;
            for (j = 1; tok[j] != '\0'; j++) {
                char c = tok[j];
                const csuggest_option *opt;
                const csuggest_cmd *owner = cmd;
                const char *value;
                int value_arg;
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
                if (opt->type == CSUGGEST_FLAG) {
                    rc = csu_set_value(st, owner, opt, NULL, 3, 0);
                    if (rc != CSUGGEST_OK) {
                        set_error(st, rc, i, tok);
                        return rc;
                    }
                    continue;
                }
                if (tok[j + 1] != '\0') {
                    value = tok + j + 1;
                    value_arg = i;
                } else {
                    if (i + 1 >= argc) {
                        set_error(st, CSUGGEST_ERR_MISSING, i, tok);
                        return CSUGGEST_ERR_MISSING;
                    }
                    value = argv[++i];
                    value_arg = i;
                }
                rc = csu_set_value(st, owner, opt, value, 3, 0);
                if (rc != CSUGGEST_OK) {
                    set_error(st, rc, value_arg, argv[value_arg]);
                    return rc;
                }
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
                if (depth < CSUGGEST_MAX_DEPTH)
                    path[depth++] = cmd;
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
        int d;
        for (d = 0; d < depth; d++) {
            const csuggest_cmd *c = path[d];
            int k;
            for (k = 0; k < c->option_count; k++) {
                const csuggest_option *opt = &c->options[k];
                int flat;
                if (!(opt->flags & CSUGGEST_OPT_REQUIRED))
                    continue;
                flat = csu_flat_index(st->root, c, k);
                if (flat < 0)
                    continue; /* option not in the tree: cannot verify */
                if (csu_is_set(st, flat))
                    continue;
                set_error(st, CSUGGEST_ERR_MISSING, -1, opt->long_name);
                return CSUGGEST_ERR_MISSING;
            }
        }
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
