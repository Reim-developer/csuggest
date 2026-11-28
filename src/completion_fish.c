#include <string.h>

#include "internal.h"

/* Escape for single-quoted fish strings: ' -> \', \ -> \\, tab -> space. */
static int fish_escape(FILE *out, int *total, const char *s) {
    for (; *s; s++) {
        if (*s == '\'') {
            if (csu_emit(out, total, "\\'") != 0)
                return -1;
        } else if (*s == '\\') {
            if (csu_emit(out, total, "\\\\") != 0)
                return -1;
        } else if (*s == '\t') {
            if (csu_emit(out, total, " ") != 0)
                return -1;
        } else {
            if (csu_emitf(out, total, "%c", *s) != 0)
                return -1;
        }
    }
    return 0;
}

/* Escape one item of a `complete -a` list for a DOUBLE-quoted argument:
 * the file text is unescaped once by fish's double-quote parser and once
 * by the -a list parser (which parses the value as fish tokens, so a
 * bare quote, paren, brace, wildcard or `$` in the value is a syntax
 * error or an expansion). Every character the second parse must see
 * escaped therefore needs two backslashes in the file: a space becomes
 * `\ ` in the value (file `\\ `), a backslash becomes `\\` in the value
 * (file `\\\\`), `"` becomes `\"` in the value (file `\\"`), and so on
 * for `$`, `'`, `(`, `)`, `{`, `}`, `*`, `?`. A literal `\t`
 * (backslash-t, two characters) written in the file survives both levels
 * and is the description separator the -a parser recognizes; a real tab
 * byte is just an item separator, so it must never appear here. */
static int fish_escape_dq_arg(FILE *out, int *total, const char *s) {
    const char *esc;
    for (; *s; s++) {
        switch (*s) {
        case '\\':
            esc = "\\\\\\\\";
            break;
        case ' ':
        case '\t':
            esc = "\\\\ ";
            break;
        case '"':
            esc = "\\\\\"";
            break;
        case '$':
            esc = "\\\\$";
            break;
        case '\'':
            esc = "\\\\'";
            break;
        case '(':
            esc = "\\\\(";
            break;
        case ')':
            esc = "\\\\)";
            break;
        case '{':
            esc = "\\\\{";
            break;
        case '}':
            esc = "\\\\}";
            break;
        case '*':
            esc = "\\\\*";
            break;
        case '?':
            esc = "\\\\?";
            break;
        default:
            esc = NULL;
            break;
        }
        if (esc) {
            if (csu_emit(out, total, esc) != 0)
                return -1;
        } else {
            if (csu_emitf(out, total, "%c", *s) != 0)
                return -1;
        }
    }
    return 0;
}

/* Build the -n condition for `cmd` into buf. Returns 0 when a condition
 * applies, 1 when no condition is needed. `for_list` selects the condition
 * for the subcommand-listing line (root: __fish_use_subcommand). */
static int fish_condition(const csuggest_cmd *root, const csuggest_cmd *cmd,
                          int for_list, char *buf, size_t cap) {
    const csuggest_cmd *path[64];
    int len = csu_cmd_path_nodes(root, cmd, path, 64);
    size_t n = 0;
    int i;
    if (cap == 0)
        return 1;
    buf[0] = '\0';
    if (len <= 1) {
        int visible_subs = 0;
        if (for_list) {
            if (root->subcommand_count == 0)
                return 1;
            snprintf(buf, cap, "__fish_use_subcommand");
            return 0;
        }
        for (i = 0; i < root->subcommand_count; i++) {
            if (csu_cmd_visible(&root->subcommands[i]))
                visible_subs = 1;
        }
        if (!visible_subs)
            return 1;
        n = (size_t)snprintf(buf, cap, "not __fish_seen_subcommand_from");
        for (i = 0; i < root->subcommand_count; i++) {
            const csuggest_cmd *sub = &root->subcommands[i];
            size_t m;
            if (!csu_cmd_visible(sub))
                continue;
            if (n + 1 >= cap)
                return 1;
            buf[n++] = ' ';
            buf[n] = '\0';
            m = strlen(sub->name);
            if (n + m >= cap)
                return 1;
            memcpy(buf + n, sub->name, m);
            n += m;
            buf[n] = '\0';
        }
        return 0;
    }
    for (i = 1; i < len; i++) {
        size_t m;
        if (i > 1) {
            if (n + 6 >= cap)
                return 1;
            memcpy(buf + n, "; and ", 6);
            n += 6;
            buf[n] = '\0';
        }
        m = (size_t)snprintf(buf + n, cap - n, "__fish_seen_subcommand_from %s",
                             path[i]->name);
        if (m >= cap - n)
            return 1;
        n += m;
    }
    return 0;
}

static int emit_fish_option(FILE *out, int *total, const csuggest_cmd *root,
                            const csuggest_cmd *owner,
                            const csuggest_option *opt, const char *prog,
                            const char *cond,
                            const csuggest_cmd *shadow) {
    int has_short = opt->short_name != 0 &&
                    !(shadow && csu_find_short(shadow, opt->short_name));
    int has_long = opt->long_name != NULL &&
                   !(shadow && csu_find_long(shadow, opt->long_name,
                                             strlen(opt->long_name)));
    if (!has_short && !has_long)
        return 0; /* fully shadowed by the current command */
    if (csu_emitf(out, total, "complete -c %s", prog) != 0)
        return -1;
    if (cond) {
        if (csu_emit(out, total, " -n '") != 0)
            return -1;
        if (csu_emit(out, total, cond) != 0)
            return -1;
        if (csu_emit(out, total, "'") != 0)
            return -1;
    }
    if (has_short) {
        if (csu_emitf(out, total, " -s %c", opt->short_name) != 0)
            return -1;
    }
    if (has_long) {
        if (csu_emitf(out, total, " -l %s", opt->long_name) != 0)
            return -1;
    }
    /* A value-taking option requires its parameter: without -r, fish only
     * offers the -a list attached (--opt=value) and completes the next
     * word (--opt <TAB>) with files instead. */
    if (csu_takes_value(opt)) {
        if (csu_emit(out, total, " -r") != 0)
            return -1;
    }
    switch (opt->complete) {
    case CSUGGEST_COMPLETE_CHOICE: {
        int j;
        if (opt->choices) {
            if (csu_emit(out, total, " -a \"") != 0)
                return -1;
            for (j = 0; opt->choices[j]; j++) {
                if (j > 0 && csu_emit(out, total, " ") != 0)
                    return -1;
                /* Choices are data: escape them, or a space, quote or
                 * paren in a choice splits it or breaks the parsing. */
                if (fish_escape_dq_arg(out, total, opt->choices[j]) != 0)
                    return -1;
            }
            if (csu_emit(out, total, "\"") != 0)
                return -1;
        }
        if (csu_emit(out, total, " -f") != 0)
            return -1;
        break;
    }
    case CSUGGEST_COMPLETE_CUSTOM: {
        char path[128];
        csu_cmd_path(root, owner, path, sizeof(path));
        if (csu_emit(out, total, " -a '(") != 0)
            return -1;
        if (csu_emit(out, total, prog) != 0)
            return -1;
        if (csu_emit(out, total, " __complete") != 0)
            return -1;
        if (path[0] != '\0' && csu_emitf(out, total, " %s", path) != 0)
            return -1;
        if (opt->long_name) {
            if (csu_emitf(out, total, " --%s", opt->long_name) != 0)
                return -1;
        } else if (opt->short_name) {
            if (csu_emitf(out, total, " -%c", opt->short_name) != 0)
                return -1;
        }
        if (csu_emit(out, total, " \"\")' -f") != 0)
            return -1;
        break;
    }
    case CSUGGEST_COMPLETE_DIR:
        if (csu_emit(out, total, " -a '(__fish_complete_directories)'") != 0)
            return -1;
        break;
    case CSUGGEST_COMPLETE_FILE:
        break;
    case CSUGGEST_COMPLETE_NONE:
    default:
        if (csu_takes_value(opt) && csu_emit(out, total, " -f") != 0)
            return -1;
        break;
    }
    if (opt->help) {
        if (csu_emit(out, total, " -d '") != 0)
            return -1;
        if (fish_escape(out, total, opt->help) != 0)
            return -1;
        if (csu_emit(out, total, "'") != 0)
            return -1;
    }
    if (csu_emit(out, total, "\n") != 0)
        return -1;
    return 0;
}

static int emit_fish_cmd(FILE *out, int *total, const csuggest_cmd *root,
                         const csuggest_cmd *cmd, const char *prog) {
    char cond[512];
    int has_cond;
    int any_sub = 0;
    int first;
    int i;
    int rc;

    for (i = 0; i < cmd->subcommand_count; i++) {
        if (csu_cmd_visible(&cmd->subcommands[i]))
            any_sub = 1;
    }
    if (any_sub) {
        if (csu_emitf(out, total, "complete -c %s -f", prog) != 0)
            return -1;
        has_cond = fish_condition(root, cmd, 1, cond, sizeof(cond)) == 0;
        if (has_cond) {
            if (csu_emit(out, total, " -n '") != 0)
                return -1;
            if (csu_emit(out, total, cond) != 0)
                return -1;
            if (csu_emit(out, total, "'") != 0)
                return -1;
        }
        if (csu_emit(out, total, " -a \"") != 0)
            return -1;
        first = 1;
        for (i = 0; i < cmd->subcommand_count; i++) {
            const csuggest_cmd *sub = &cmd->subcommands[i];
            if (!csu_cmd_visible(sub))
                continue;
            if (!first && csu_emit(out, total, " ") != 0)
                return -1;
            first = 0;
            /* The -a list is double-quoted and the description separator
             * is a literal `\t` (backslash-t): fish's -a parser only
             * recognizes that two-character sequence as a description
             * separator, and a real tab byte is just an item separator
             * (the old format offered the description words as bogus
             * candidates). */
            if (fish_escape_dq_arg(out, total, sub->name) != 0)
                return -1;
            if (sub->help) {
                if (csu_emit(out, total, "\\t") != 0)
                    return -1;
                if (fish_escape_dq_arg(out, total, sub->help) != 0)
                    return -1;
            }
        }
        if (csu_emit(out, total, "\"\n") != 0)
            return -1;
    }
    has_cond = fish_condition(root, cmd, 0, cond, sizeof(cond)) == 0;
    for (i = 0; i < cmd->option_count; i++) {
        const csuggest_option *opt = &cmd->options[i];
        if (!csu_option_visible(opt))
            continue;
        rc = emit_fish_option(out, total, root, cmd, opt, prog,
                              has_cond ? cond : NULL, NULL);
        if (rc != 0)
            return rc;
    }
    /* Global (root) options apply after the subcommand too. */
    if (cmd != root) {
        for (i = 0; i < root->option_count; i++) {
            const csuggest_option *opt = &root->options[i];
            if (!csu_option_visible(opt))
                continue;
            rc = emit_fish_option(out, total, root, root, opt, prog,
                                  has_cond ? cond : NULL, cmd);
            if (rc != 0)
                return rc;
        }
    }
    if (!csu_help_shadowed(cmd)) {
        if (csu_emitf(out, total, "complete -c %s", prog) != 0)
            return -1;
        if (has_cond) {
            if (csu_emit(out, total, " -n '") != 0)
                return -1;
            if (csu_emit(out, total, cond) != 0)
                return -1;
            if (csu_emit(out, total, "'") != 0)
                return -1;
        }
        if (csu_emit(out, total,
                      " -s h -l help -d 'Show this help and exit'\n") != 0)
            return -1;
    }
    for (i = 0; i < cmd->subcommand_count; i++) {
        if (!csu_cmd_visible(&cmd->subcommands[i]))
            continue;
        rc = emit_fish_cmd(out, total, root, &cmd->subcommands[i], prog);
        if (rc != 0)
            return rc;
    }
    return 0;
}

/* The fish header lives in templates/fish_header.tmpl; the `complete`
 * lines are generated from the tree and stay in C. */
int csu_emit_fish(const csuggest_cmd *root, FILE *out) {
    int total = 0;
    csu_tmpl_var vars[1];
    vars[0].token = "__CSUGGEST_PROG__";
    vars[0].value = root->name;
    if (csu_render_template(out, &total, csu_tmpl_fish_header,
                            csu_tmpl_fish_header_len, vars, 1) != 0)
        return CSUGGEST_ERR_IO;
    if (emit_fish_cmd(out, &total, root, root, root->name) != 0)
        return CSUGGEST_ERR_IO;
    return total;
}
