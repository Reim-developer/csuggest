#include <csuggest/help.h>

#include <stdarg.h>
#include <string.h>

#include <csuggest/error.h>

#include "internal.h"

/* Write helpers: accumulate byte counts, return -1 on I/O error. */
static int emit(FILE *out, int *total, const char *s) {
    int n = fputs(s, out);
    if (n < 0)
        return -1;
    *total += n;
    return 0;
}

static int emitf(FILE *out, int *total, const char *fmt, ...) {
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

/* Build the invocation string for an option, e.g. "-r, --region <REGION>"
 * or "    --dry-run". Returns its length (truncated to cap - 1). */
static size_t build_invocation(const csuggest_option *opt, char *buf,
                               size_t cap) {
    size_t n = 0;
    if (opt->short_name && opt->long_name) {
        n = (size_t)snprintf(buf, cap, "-%c, --%s", opt->short_name,
                             opt->long_name);
    } else if (opt->long_name) {
        n = (size_t)snprintf(buf, cap, "    --%s", opt->long_name);
    } else if (opt->short_name) {
        n = (size_t)snprintf(buf, cap, "-%c", opt->short_name);
    } else {
        n = (size_t)snprintf(buf, cap, "(?)");
    }
    if (n >= cap)
        n = cap - 1;
    if (csu_takes_value(opt) && opt->value_name) {
        size_t m = (size_t)snprintf(buf + n, cap - n, " <%s>",
                                    opt->value_name);
        n += m;
        if (n >= cap)
            n = cap - 1;
    }
    return strlen(buf);
}

/* Append " (a, b, c)" for choices and " [default: X]" for defaults. */
static int emit_suffixes(FILE *out, int *total,
                         const csuggest_option *opt) {
    if (opt->type == CSUGGEST_CHOICE && opt->choices) {
        int first = 1;
        int i;
        if (emit(out, total, " (") != 0)
            return -1;
        for (i = 0; opt->choices[i]; i++) {
            if (!first && emit(out, total, ", ") != 0)
                return -1;
            if (emit(out, total, opt->choices[i]) != 0)
                return -1;
            first = 0;
        }
        if (emit(out, total, ")") != 0)
            return -1;
    }
    if (opt->flags & CSUGGEST_OPT_HIDE_DEFAULT)
        return 0;
    if (opt->type == CSUGGEST_STRING || opt->type == CSUGGEST_CHOICE ||
        opt->type == CSUGGEST_PATH || opt->type == CSUGGEST_DIR) {
        const char *d = opt->dest ? *(const char **)opt->dest : NULL;
        if (d && emitf(out, total, " [default: %s]", d) != 0)
            return -1;
    } else if (opt->type == CSUGGEST_INT) {
        if (opt->dest &&
            emitf(out, total, " [default: %ld]", *(long *)opt->dest) != 0)
            return -1;
    } else if (opt->type == CSUGGEST_DOUBLE) {
        if (opt->dest &&
            emitf(out, total, " [default: %g]", *(double *)opt->dest) != 0)
            return -1;
    }
    return 0;
}

static int help_is_shadowed(const csuggest_cmd *cmd) {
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

/* Render one option list under the given heading (without the trailing
 * colon). When include_help is set, the built-in -h, --help line is
 * appended unless the command shadows it. Hidden options are skipped. */
static int emit_option_list(FILE *out, int *total,
                            const csuggest_cmd *cmd, const char *heading,
                            int include_help) {
    int max_inv = 0;
    int shadowed = 0;
    int i;

    {
        char inv[256];
        for (i = 0; i < cmd->option_count; i++) {
            const csuggest_option *opt = &cmd->options[i];
            size_t w;
            if (!csu_option_visible(opt))
                continue;
            w = build_invocation(opt, inv, sizeof(inv));
            if ((int)w > max_inv)
                max_inv = (int)w;
        }
        if (include_help) {
            shadowed = help_is_shadowed(cmd);
            if (!shadowed && (int)strlen("-h, --help") > max_inv)
                max_inv = (int)strlen("-h, --help");
        }
    }
    if (emitf(out, total, "\n%s:\n", heading) != 0)
        return -1;
    for (i = 0; i < cmd->option_count; i++) {
        const csuggest_option *opt = &cmd->options[i];
        char inv[256];
        int has_text;
        if (!csu_option_visible(opt))
            continue;
        build_invocation(opt, inv, sizeof(inv));
        has_text = opt->help != NULL ||
                   (opt->type == CSUGGEST_CHOICE && opt->choices != NULL) ||
                   ((opt->type == CSUGGEST_STRING ||
                     opt->type == CSUGGEST_CHOICE ||
                     opt->type == CSUGGEST_PATH ||
                     opt->type == CSUGGEST_DIR) &&
                    opt->dest && *(const char **)opt->dest != NULL) ||
                   ((opt->type == CSUGGEST_INT ||
                     opt->type == CSUGGEST_DOUBLE) &&
                    opt->dest != NULL);
        if (emitf(out, total, "  %-*s", max_inv, inv) != 0)
            return -1;
        if (has_text) {
            if (emit(out, total, "   ") != 0)
                return -1;
            if (opt->help && emit(out, total, opt->help) != 0)
                return -1;
            if (emit_suffixes(out, total, opt) != 0)
                return -1;
        }
        if (emit(out, total, "\n") != 0)
            return -1;
    }
    if (include_help && !shadowed) {
        if (emitf(out, total, "  %-*s   %s\n", max_inv, "-h, --help",
                  "Show this help and exit") != 0)
            return -1;
    }
    return 0;
}

int csuggest_print_help(const csuggest_cmd *root, const csuggest_cmd *cmd,
                        FILE *out) {
    int total = 0;
    const csuggest_cmd *path_nodes[64];
    int path_len = 0;
    int has_path;
    int max_name = 0;
    int i;

    if (!cmd || !out)
        return CSUGGEST_ERR_INVALID;

    has_path = root != NULL &&
               (path_len = csu_cmd_path_nodes(root, cmd, path_nodes, 64)) > 0;

    /* Usage line. */
    if (emit(out, &total, "Usage: ") != 0)
        return CSUGGEST_ERR_IO;
    if (has_path) {
        for (i = 0; i < path_len; i++) {
            if (i > 0 && emit(out, &total, " ") != 0)
                return CSUGGEST_ERR_IO;
            if (emit(out, &total, path_nodes[i]->name) != 0)
                return CSUGGEST_ERR_IO;
        }
    } else {
        if (emit(out, &total, cmd->name) != 0)
            return CSUGGEST_ERR_IO;
    }
    if (cmd->subcommand_count > 0) {
        if (emit(out, &total, " [options] <command>\n") != 0)
            return CSUGGEST_ERR_IO;
    } else {
        if (emit(out, &total, " [options]\n") != 0)
            return CSUGGEST_ERR_IO;
    }

    /* Description (long help, else the one-line help). */
    if (emit(out, &total, "\n") != 0)
        return CSUGGEST_ERR_IO;
    if (cmd->description) {
        if (emitf(out, &total, "%s\n", cmd->description) != 0)
            return CSUGGEST_ERR_IO;
    } else if (cmd->help) {
        if (emitf(out, &total, "%s\n", cmd->help) != 0)
            return CSUGGEST_ERR_IO;
    }

    /* Commands section. */
    for (i = 0; i < cmd->subcommand_count; i++) {
        const csuggest_cmd *sub = &cmd->subcommands[i];
        size_t w;
        if (!csu_cmd_visible(sub))
            continue;
        w = strlen(sub->name);
        if ((int)w > max_name)
            max_name = (int)w;
    }
    if (max_name > 0) {
        if (emit(out, &total, "\nCommands:\n") != 0)
            return CSUGGEST_ERR_IO;
        for (i = 0; i < cmd->subcommand_count; i++) {
            const csuggest_cmd *sub = &cmd->subcommands[i];
            if (!csu_cmd_visible(sub))
                continue;
            if (sub->help) {
                if (emitf(out, &total, "  %-*s  %s\n", max_name,
                          sub->name, sub->help) != 0)
                    return CSUGGEST_ERR_IO;
            } else {
                if (emitf(out, &total, "  %s\n", sub->name) != 0)
                    return CSUGGEST_ERR_IO;
            }
        }
    }

    /* Options section. */
    if (emit_option_list(out, &total, cmd, "Options", 1) != 0)
        return CSUGGEST_ERR_IO;

    /* Global options: root options apply everywhere, so a subcommand's
     * help lists them under their own heading (hidden ones stay hidden,
     * and the built-in -h line is not repeated). No section when the
     * matched command is the root, or when the root has no visible
     * options. */
    if (root != NULL && root != cmd) {
        int visible = 0;
        for (i = 0; i < root->option_count; i++) {
            if (csu_option_visible(&root->options[i])) {
                visible = 1;
                break;
            }
        }
        if (visible &&
            emit_option_list(out, &total, root, "Global options", 0) != 0)
            return CSUGGEST_ERR_IO;
    }

    return total;
}

int csuggest_print_error(const csuggest_state *st, FILE *out) {
    const char *prog;
    int total = 0;

    if (!st || !out)
        return CSUGGEST_ERR_INVALID;
    prog = (st->root && st->root->name) ? st->root->name : "csuggest";
    if (emitf(out, &total, "%s: error: ", prog) != 0)
        return CSUGGEST_ERR_IO;
    switch (st->error) {
    case CSUGGEST_ERR_UNKNOWN:
        /* A token is an option only when it starts with '-' and has more
         * characters: a bare "-" is a non-option token (a mistyped
         * subcommand here), not an option. */
        if (st->error_token && st->error_token[0] == '-' &&
            st->error_token[1] != '\0') {
            if (emitf(out, &total, "unknown option '%s'",
                      st->error_token) != 0)
                return CSUGGEST_ERR_IO;
        } else if (st->error_token) {
            if (emitf(out, &total, "unknown command '%s'",
                      st->error_token) != 0)
                return CSUGGEST_ERR_IO;
        } else if (emit(out, &total, "unknown option or command") != 0) {
            return CSUGGEST_ERR_IO;
        }
        break;
    case CSUGGEST_ERR_MISSING:
        if (st->error_arg >= 0 && st->error_token) {
            if (emitf(out, &total, "missing value for option '%s'",
                      st->error_token) != 0)
                return CSUGGEST_ERR_IO;
        } else if (st->error_token) {
            if (emitf(out, &total, "missing required option '--%s'",
                      st->error_token) != 0)
                return CSUGGEST_ERR_IO;
        } else if (emit(out, &total, "missing required option") != 0) {
            return CSUGGEST_ERR_IO;
        }
        break;
    case CSUGGEST_ERR_INVALID:
        if (st->error_arg >= 0 && st->error_token) {
            if (emitf(out, &total, "invalid value '%s'",
                      st->error_token) != 0)
                return CSUGGEST_ERR_IO;
        } else if (st->error_token) {
            if (emitf(out, &total, "invalid value for option '--%s'",
                      st->error_token) != 0)
                return CSUGGEST_ERR_IO;
        } else if (emit(out, &total, "invalid value") != 0) {
            return CSUGGEST_ERR_IO;
        }
        break;
    case CSUGGEST_ERR_NOSPACE:
        if (st->error_token) {
            if (emitf(out, &total, "not enough space '%s'",
                      st->error_token) != 0)
                return CSUGGEST_ERR_IO;
        } else if (emit(out, &total, "not enough space") != 0) {
            return CSUGGEST_ERR_IO;
        }
        break;
    case CSUGGEST_ERR_IO:
        if (st->error_token) {
            if (emitf(out, &total, "I/O error '%s'", st->error_token) != 0)
                return CSUGGEST_ERR_IO;
        } else if (emit(out, &total, "I/O error") != 0) {
            return CSUGGEST_ERR_IO;
        }
        break;
    case CSUGGEST_ERR_NOHANDLER:
        if (st->error_token) {
            if (emitf(out, &total, "no handler for command '%s'",
                      st->error_token) != 0)
                return CSUGGEST_ERR_IO;
        } else if (emit(out, &total, "no handler for command") != 0) {
            return CSUGGEST_ERR_IO;
        }
        break;
    default:
        if (emit(out, &total, csuggest_strerror(st->error)) != 0)
            return CSUGGEST_ERR_IO;
        break;
    }
    if (emit(out, &total, "\n") != 0)
        return CSUGGEST_ERR_IO;
    return total;
}
