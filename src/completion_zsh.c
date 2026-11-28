#include <string.h>

#include "internal.h"

/* Escape for single-quoted zsh specs: \ -> \\, ' -> '\'', [ -> \[,
 * ] -> \], : -> \: */
static int zsh_escape(FILE *out, int *total, const char *s) {
    for (; *s; s++) {
        if (*s == '\'') {
            if (csu_emit(out, total, "'\\''") != 0)
                return -1;
        } else if (*s == '\\' || *s == '[' || *s == ']' || *s == ':') {
            if (csu_emitf(out, total, "\\%c", *s) != 0)
                return -1;
        } else {
            if (csu_emitf(out, total, "%c", *s) != 0)
                return -1;
        }
    }
    return 0;
}

/* Escape one item of an _arguments action list: \ -> \\, ' -> '\'',
 * space -> '\ ', ( -> \(, ) -> \), [ -> \[, ] -> \], : -> \:.
 * The spec is single-quoted in the shell, so a literal ' must close and
 * reopen the quote; every other escape is a backslash escape that zsh's
 * word parser unescapes when the list is read. */
static int zsh_escape_action_item(FILE *out, int *total, const char *s) {
    for (; *s; s++) {
        if (*s == '\'') {
            if (csu_emit(out, total, "'\\''") != 0)
                return -1;
        } else if (*s == '\\' || *s == ' ' || *s == '(' || *s == ')' ||
                   *s == '[' || *s == ']' || *s == ':') {
            if (csu_emitf(out, total, "\\%c", *s) != 0)
                return -1;
        } else {
            if (csu_emitf(out, total, "%c", *s) != 0)
                return -1;
        }
    }
    return 0;
}

/* Function name for a command: _prog_path_segments, sanitized. */
static void zsh_func_name(char *dst, size_t cap, const char *prog,
                          const csuggest_cmd *root,
                          const csuggest_cmd *cmd) {
    char path[128];
    char raw[256];
    size_t i;
    size_t n = 0;
    csu_cmd_path(root, cmd, path, sizeof(path));
    if (path[0] != '\0')
        snprintf(raw, sizeof(raw), "%s %s", prog, path);
    else
        snprintf(raw, sizeof(raw), "%s", prog);
    dst[0] = '_';
    n = 1;
    for (i = 0; raw[i] != '\0' && n + 1 < cap; i++) {
        char c = raw[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_')
            dst[n++] = c;
        else
            dst[n++] = '_';
    }
    dst[n] = '\0';
}

/* Helper function name for a custom completer option: _prog_path_optname. */
static void zsh_helper_name(char *dst, size_t cap, const char *prog,
                            const csuggest_cmd *root,
                            const csuggest_cmd *cmd,
                            const csuggest_option *opt) {
    char func[128];
    char optname[64];
    zsh_func_name(func, sizeof(func), prog, root, cmd);
    if (opt->long_name)
        snprintf(optname, sizeof(optname), "%s", opt->long_name);
    else
        snprintf(optname, sizeof(optname), "%c", opt->short_name);
    csu_sanitize(optname, sizeof(optname), optname);
    snprintf(dst, cap, "%s_%s", func, optname);
}

static int emit_zsh_helpers(FILE *out, int *total, const csuggest_cmd *root,
                            const csuggest_cmd *cmd, const char *prog) {
    int i;
    int rc;
    for (i = 0; i < cmd->option_count; i++) {
        const csuggest_option *opt = &cmd->options[i];
        char helper[192];
        char path[128];
        if (!csu_option_visible(opt))
            continue;
        if (opt->complete != CSUGGEST_COMPLETE_CUSTOM || !opt->completer)
            continue;
        zsh_helper_name(helper, sizeof(helper), prog, root, cmd, opt);
        csu_cmd_path(root, cmd, path, sizeof(path));
        if (csu_emitf(out, total, "%s() {\n", helper) != 0)
            return -1;
        if (csu_emit(out, total, "    local -a _vals\n") != 0)
            return -1;
        if (csu_emitf(out, total,
                      "    _vals=( ${(f)\"$(%s __complete",
                      prog) != 0)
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
        if (csu_emit(out, total,
                      " \"\" 2>/dev/null | cut -f1)\"} )\n") != 0)
            return -1;
        if (csu_emit(out, total, "    compadd -a _vals\n") != 0)
            return -1;
        if (csu_emit(out, total, "}\n\n") != 0)
            return -1;
    }
    for (i = 0; i < cmd->subcommand_count; i++) {
        if (!csu_cmd_visible(&cmd->subcommands[i]))
            continue;
        rc = emit_zsh_helpers(out, total, root, &cmd->subcommands[i], prog);
        if (rc != 0)
            return rc;
    }
    return 0;
}

/* Emit the :label:action part of an _arguments spec. `owner` is the command
 * that owns the option (used for the custom-completer helper name). */
static int emit_zsh_action(FILE *out, int *total, const csuggest_cmd *root,
                           const csuggest_cmd *owner,
                           const csuggest_option *opt, const char *prog) {
    const char *label;
    if (!csu_takes_value(opt))
        return 0;
    label = opt->value_name ? opt->value_name : "value";
    if (csu_emitf(out, total, ":%s:", label) != 0)
        return -1;
    switch (opt->complete) {
    case CSUGGEST_COMPLETE_CHOICE: {
        int i;
        if (csu_emit(out, total, "(") != 0)
            return -1;
        if (opt->choices) {
            for (i = 0; opt->choices[i]; i++) {
                if (i > 0 && csu_emit(out, total, " ") != 0)
                    return -1;
                /* Choices are data, not identifiers: escape them, or a
                 * space, quote, or paren in a choice breaks the script. */
                if (zsh_escape_action_item(out, total, opt->choices[i]) != 0)
                    return -1;
            }
        }
        if (csu_emit(out, total, ")") != 0)
            return -1;
        break;
    }
    case CSUGGEST_COMPLETE_CUSTOM:
        if (opt->completer) {
            char helper[192];
            zsh_helper_name(helper, sizeof(helper), prog, root, owner, opt);
            if (csu_emit(out, total, helper) != 0)
                return -1;
        }
        break;
    case CSUGGEST_COMPLETE_FILE:
        if (csu_emit(out, total, "_files") != 0)
            return -1;
        break;
    case CSUGGEST_COMPLETE_DIR:
        if (csu_emit(out, total, "_files -/") != 0)
            return -1;
        break;
    case CSUGGEST_COMPLETE_NONE:
    default:
        break; /* empty action: no completion */
    }
    return 0;
}

static int zsh_opt_spec_count(const csuggest_cmd *source,
                              const csuggest_cmd *shadow) {
    int n = 0;
    int i;
    for (i = 0; i < source->option_count; i++) {
        const csuggest_option *opt = &source->options[i];
        if (!csu_option_visible(opt))
            continue;
        if (opt->short_name &&
            !(shadow && csu_find_short(shadow, opt->short_name)))
            n++;
        if (opt->long_name &&
            !(shadow && csu_find_long(shadow, opt->long_name,
                                      strlen(opt->long_name))))
            n++;
    }
    return n;
}

static int zsh_spec_count(const csuggest_cmd *root,
                          const csuggest_cmd *cmd) {
    int n = zsh_opt_spec_count(cmd, NULL);
    if (cmd != root)
        n += zsh_opt_spec_count(root, cmd);
    if (!csu_help_shadowed(cmd))
        n += 2;
    return n;
}

static int emit_zsh_one(FILE *out, int *total, const char *prefix,
                        const char *help, const csuggest_cmd *root,
                        const csuggest_cmd *cmd,
                        const csuggest_option *opt, const char *prog,
                        int is_last) {
    if (csu_emitf(out, total, "                '%s[", prefix) != 0)
        return -1;
    if (help && zsh_escape(out, total, help) != 0)
        return -1;
    if (csu_emit(out, total, "]") != 0)
        return -1;
    if (opt && emit_zsh_action(out, total, root, cmd, opt, prog) != 0)
        return -1;
    if (csu_emit(out, total, is_last ? "'\n" : "' \\\n") != 0)
        return -1;
    return 0;
}

static int emit_zsh_opt_specs(FILE *out, int *total,
                              const csuggest_cmd *root,
                              const csuggest_cmd *source,
                              const csuggest_cmd *shadow, const char *prog,
                              int *idx, int count) {
    int i;
    for (i = 0; i < source->option_count; i++) {
        const csuggest_option *opt = &source->options[i];
        char prefix[64];
        int rc;
        if (!csu_option_visible(opt))
            continue;
        if (opt->short_name &&
            !(shadow && csu_find_short(shadow, opt->short_name))) {
            (*idx)++;
            snprintf(prefix, sizeof(prefix), "-%c%s", opt->short_name,
                     csu_takes_value(opt) ? "+" : "");
            rc = emit_zsh_one(out, total, prefix, opt->help, root, source,
                              opt, prog, *idx == count);
            if (rc != 0)
                return rc;
        }
        if (opt->long_name &&
            !(shadow &&
              csu_find_long(shadow, opt->long_name,
                            strlen(opt->long_name)))) {
            (*idx)++;
            snprintf(prefix, sizeof(prefix), "--%s%s", opt->long_name,
                     csu_takes_value(opt) ? "=" : "");
            rc = emit_zsh_one(out, total, prefix, opt->help, root, source,
                              opt, prog, *idx == count);
            if (rc != 0)
                return rc;
        }
    }
    return 0;
}

static int emit_zsh_specs(FILE *out, int *total, const csuggest_cmd *root,
                          const csuggest_cmd *cmd, const char *prog) {
    int count = zsh_spec_count(root, cmd);
    int idx = 0;
    int rc;
    rc = emit_zsh_opt_specs(out, total, root, cmd, NULL, prog, &idx, count);
    if (rc != 0)
        return rc;
    /* Global (root) options apply after the subcommand too. */
    if (cmd != root) {
        rc = emit_zsh_opt_specs(out, total, root, root, cmd, prog, &idx,
                                count);
        if (rc != 0)
            return rc;
    }
    if (!csu_help_shadowed(cmd)) {
        idx++;
        rc = emit_zsh_one(out, total, "-h", "Show this help and exit", root,
                          cmd, NULL, prog, idx == count);
        if (rc != 0)
            return rc;
        idx++;
        rc = emit_zsh_one(out, total, "--help", "Show this help and exit",
                          root, cmd, NULL, prog, idx == count);
        if (rc != 0)
            return rc;
    }
    return 0;
}

/* Emit the indent (first alternative) or a '|' separator (later ones)
 * for one alternative of the subcommand-scan case. */
static int emit_zsh_case_sep(FILE *out, int *total, int *first) {
    if (*first) {
        if (csu_emit(out, total, "            ") != 0)
            return -1;
        *first = 0;
    } else if (csu_emit(out, total, "|") != 0) {
        return -1;
    }
    return 0;
}

static int emit_zsh_cmd(FILE *out, int *total, const csuggest_cmd *root,
                        const csuggest_cmd *cmd, const char *prog) {
    char func[128];
    int has_sub = 0;
    int i;
    int rc;
    zsh_func_name(func, sizeof(func), prog, root, cmd);
    for (i = 0; i < cmd->subcommand_count; i++) {
        if (csu_cmd_visible(&cmd->subcommands[i]))
            has_sub = 1;
    }
    if (csu_emitf(out, total, "%s() {\n", func) != 0)
        return -1;
    if (has_sub) {
        if (csu_emit(out, total, "    local -a _cmds\n") != 0)
            return -1;
        if (csu_emit(out, total, "    _cmds=(\n") != 0)
            return -1;
        for (i = 0; i < cmd->subcommand_count; i++) {
            const csuggest_cmd *sub = &cmd->subcommands[i];
            if (!csu_cmd_visible(sub))
                continue;
            if (csu_emitf(out, total, "        '%s", sub->name) != 0)
                return -1;
            if (sub->help) {
                if (csu_emit(out, total, ":") != 0)
                    return -1;
                if (zsh_escape(out, total, sub->help) != 0)
                    return -1;
            }
            if (csu_emit(out, total, "'\n") != 0)
                return -1;
        }
        if (csu_emit(out, total, "    )\n") != 0)
            return -1;
        if (csu_emit(out, total,
                      "    local _idx=${1:-2} _sub=\"\" _i\n") != 0)
            return -1;
        if (csu_emit(out, total, "    _i=$_idx\n") != 0)
            return -1;
        if (csu_emit(out, total, "    while (( _i < CURRENT )); do\n") != 0)
            return -1;
        if (csu_emit(out, total,
                      "        case \"${words[_i]}\" in\n") != 0)
            return -1;
        {
            int first = 1;
            int s;
            /* Value-taking options of this command, plus the globals: the
             * word after one of them is a value, not a subcommand. Each
             * option contributes every form it has: a value given as
             * `-c 5` must skip just like one given as `--count 5`. */
            for (s = 0; s < 2; s++) {
                const csuggest_cmd *src = s == 0 ? cmd : root;
                if (s == 1 && cmd == root)
                    break;
                for (i = 0; i < src->option_count; i++) {
                    const csuggest_option *opt = &src->options[i];
                    if (!csu_option_visible(opt) || !csu_takes_value(opt))
                        continue;
                    if (opt->long_name) {
                        if (emit_zsh_case_sep(out, total, &first) != 0)
                            return -1;
                        if (csu_emitf(out, total, "--%s", opt->long_name) != 0)
                            return -1;
                    }
                    if (opt->short_name) {
                        if (emit_zsh_case_sep(out, total, &first) != 0)
                            return -1;
                        if (csu_emitf(out, total, "-%c", opt->short_name) != 0)
                            return -1;
                    }
                }
            }
            if (!first &&
                csu_emit(out, total,
                         ") _i=$(( _i + 2 )); continue ;;\n") != 0)
                return -1;
        }
        if (csu_emit(out, total,
                      "            -*) _i=$(( _i + 1 )); continue ;;\n") != 0)
            return -1;
        if (csu_emit(out, total,
                      "            *) _sub=\"${words[_i]}\"; _i=$(( _i + 1 )); break ;;\n") != 0)
            return -1;
        if (csu_emit(out, total, "        esac\n") != 0)
            return -1;
        if (csu_emit(out, total, "    done\n") != 0)
            return -1;
        if (csu_emit(out, total, "    case \"$_sub\" in\n") != 0)
            return -1;
        if (csu_emit(out, total, "        \"\")\n") != 0)
            return -1;
        if (zsh_spec_count(root, cmd) > 0) {
            if (csu_emit(out, total, "            _arguments -s \\\n") != 0)
                return -1;
            if (emit_zsh_specs(out, total, root, cmd, prog) != 0)
                return -1;
        }
        if (csu_emitf(out, total,
                      "            _describe -t commands '%s command' _cmds\n",
                      cmd->name) != 0)
            return -1;
        if (csu_emit(out, total, "            ;;\n") != 0)
            return -1;
        for (i = 0; i < cmd->subcommand_count; i++) {
            const csuggest_cmd *sub = &cmd->subcommands[i];
            char subfunc[128];
            if (!csu_cmd_visible(sub))
                continue;
            zsh_func_name(subfunc, sizeof(subfunc), prog, root, sub);
            if (csu_emitf(out, total, "        %s)\n", sub->name) != 0)
                return -1;
            if (csu_emitf(out, total, "            %s $_i\n", subfunc) != 0)
                return -1;
            if (csu_emit(out, total, "            ;;\n") != 0)
                return -1;
        }
        if (csu_emit(out, total, "    esac\n") != 0)
            return -1;
    } else {
        if (zsh_spec_count(root, cmd) > 0) {
            if (csu_emit(out, total, "    _arguments -s \\\n") != 0)
                return -1;
            if (emit_zsh_specs(out, total, root, cmd, prog) != 0)
                return -1;
        }
    }
    if (csu_emit(out, total, "}\n\n") != 0)
        return -1;
    for (i = 0; i < cmd->subcommand_count; i++) {
        if (!csu_cmd_visible(&cmd->subcommands[i]))
            continue;
        rc = emit_zsh_cmd(out, total, root, &cmd->subcommands[i], prog);
        if (rc != 0)
            return rc;
    }
    return 0;
}

/* The zsh header and footer live in templates/zsh_header.tmpl and
 * templates/zsh_footer.tmpl; the helpers and per-command functions in
 * between are generated from the tree and stay in C. */
int csu_emit_zsh(const csuggest_cmd *root, FILE *out) {
    int total = 0;
    char func[128];
    csu_tmpl_var vars[2];
    zsh_func_name(func, sizeof(func), root->name, root, root);
    vars[0].token = "__CSUGGEST_PROG__";
    vars[0].value = root->name;
    vars[1].token = "__CSUGGEST_FUNC__";
    vars[1].value = func;
    if (csu_render_template(out, &total, csu_tmpl_zsh_header,
                            csu_tmpl_zsh_header_len, vars, 2) != 0)
        return CSUGGEST_ERR_IO;
    if (emit_zsh_helpers(out, &total, root, root, root->name) != 0)
        return CSUGGEST_ERR_IO;
    if (emit_zsh_cmd(out, &total, root, root, root->name) != 0)
        return CSUGGEST_ERR_IO;
    /* Register the function for the command; do not call it here: the
     * completion system invokes it when the user presses TAB. Calling it
     * at load time would run with CURRENT/words unset. */
    if (csu_render_template(out, &total, csu_tmpl_zsh_footer,
                            csu_tmpl_zsh_footer_len, vars, 2) != 0)
        return CSUGGEST_ERR_IO;
    return total;
}
