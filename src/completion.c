#include <csuggest/completion.h>

#include <string.h>

#include "internal.h"

void csu_cmd_path(const csuggest_cmd *root, const csuggest_cmd *cmd,
                  char *buf, size_t cap) {
    const csuggest_cmd *path[64];
    int len;
    size_t n = 0;
    int i;
    if (!buf || cap == 0)
        return;
    buf[0] = '\0';
    len = csu_cmd_path_nodes(root, cmd, path, 64);
    if (len < 0)
        return;
    for (i = 1; i < len; i++) { /* skip the root name */
        size_t m = strlen(path[i]->name);
        if (n > 0) {
            if (n + 1 >= cap)
                return;
            buf[n++] = ' ';
            buf[n] = '\0';
        }
        if (n + m >= cap)
            return;
        memcpy(buf + n, path[i]->name, m);
        n += m;
        buf[n] = '\0';
    }
}

typedef struct complete_ctx {
    csuggest_candidate *out;
    int cap;
    int count;
    int overflow; /* set when more candidates exist than cap */
} complete_ctx;

static int starts_with(const char *s, const char *prefix) {
    size_t n = strlen(prefix);
    return strncmp(s, prefix, n) == 0;
}

static void emit_candidate(complete_ctx *ctx, const char *text,
                           const char *desc) {
    if (ctx->count < ctx->cap) {
        csuggest_candidate *c = &ctx->out[ctx->count];
        snprintf(c->text, sizeof(c->text), "%s", text);
        c->description = desc;
        ctx->count++;
    } else {
        ctx->overflow = 1;
    }
}

/* Complete the value of `opt` with the given prefix. Returns 0, or a
 * negative error from a custom completer. */
static int complete_value(const csuggest_option *opt, const char *prefix,
                          complete_ctx *ctx) {
    int i;
    switch (opt->complete) {
    case CSUGGEST_COMPLETE_CHOICE:
        if (opt->choices) {
            for (i = 0; opt->choices[i]; i++) {
                if (starts_with(opt->choices[i], prefix))
                    emit_candidate(ctx, opt->choices[i], opt->help);
            }
        }
        return CSUGGEST_OK;
    case CSUGGEST_COMPLETE_CUSTOM:
        if (opt->completer) {
            int room = ctx->cap - ctx->count;
            int n;
            if (room < 0)
                room = 0;
            n = opt->completer(opt->completer_ctx, prefix,
                               ctx->out + ctx->count, room);
            if (n < 0)
                return n;
            if (n > room)
                n = room; /* a completer must not overfill; clamp defensively */
            ctx->count += n;
        }
        return CSUGGEST_OK;
    case CSUGGEST_COMPLETE_FILE:
    case CSUGGEST_COMPLETE_DIR:
    case CSUGGEST_COMPLETE_NONE:
    default:
        /* Filenames are completed by the shell; nothing to offer. */
        return CSUGGEST_OK;
    }
}

/* Emit long option-name candidates of `cmd` matching `prefix`, skipping
 * names already present in `skip` (used to dedup globals). */
static void emit_long_names(complete_ctx *ctx, const csuggest_cmd *cmd,
                            const char *prefix,
                            const csuggest_cmd *skip) {
    int i;
    for (i = 0; i < cmd->option_count; i++) {
        const csuggest_option *opt = &cmd->options[i];
        char buf[CSUGGEST_CANDIDATE_MAX];
        if (!csu_option_visible(opt) || !opt->long_name)
            continue;
        if (skip &&
            csu_find_long(skip, opt->long_name, strlen(opt->long_name)))
            continue;
        snprintf(buf, sizeof(buf), "--%s", opt->long_name);
        if (starts_with(buf, prefix) && strcmp(buf, prefix) != 0)
            emit_candidate(ctx, buf, opt->help);
    }
}

static void emit_short_names(complete_ctx *ctx, const csuggest_cmd *cmd,
                             const char *prefix,
                             const csuggest_cmd *skip) {
    int i;
    for (i = 0; i < cmd->option_count; i++) {
        const csuggest_option *opt = &cmd->options[i];
        char buf[4];
        if (!csu_option_visible(opt) || !opt->short_name)
            continue;
        if (skip && csu_find_short(skip, opt->short_name))
            continue;
        snprintf(buf, sizeof(buf), "-%c", opt->short_name);
        if (starts_with(buf, prefix) && strcmp(buf, prefix) != 0)
            emit_candidate(ctx, buf, opt->help);
    }
}

/* If `word` is an option token of `cmd` (or a global option) that expects
 * a value and the value is not attached, return that option; else NULL. */
static const csuggest_option *pending_value_option(
    const csuggest_cmd *root, const csuggest_cmd *cmd, const char *word) {
    if (word[0] == '-' && word[1] == '-' && word[2] != '\0') {
        const csuggest_option *opt;
        if (strchr(word, '='))
            return NULL; /* value attached */
        opt = csu_find_long_scoped(root, cmd, word + 2, strlen(word + 2),
                                   NULL);
        if (opt && csu_takes_value(opt))
            return opt;
        return NULL;
    }
    if (word[0] == '-' && word[1] != '\0' && word[1] != '-') {
        size_t len = strlen(word);
        size_t j;
        for (j = 1; j < len; j++) {
            const csuggest_option *opt =
                csu_find_short_scoped(root, cmd, word[j], NULL);
            if (!opt)
                return NULL;
            if (csu_takes_value(opt)) {
                if (j + 1 < len)
                    return NULL; /* value attached */
                return opt;
            }
        }
        return NULL;
    }
    return NULL;
}

/* Walk the tree following completed words. Returns the current command and,
 * via `pending`, the option whose value is being completed (the last
 * completed word was such an option and its value was not given yet).
 * Via `end_opts`, whether a "--" was seen (only positionals follow). */
static const csuggest_cmd *walk(const csuggest_cmd *root, char *const *words,
                                int word_count,
                                const csuggest_option **pending,
                                int *end_opts) {
    const csuggest_cmd *cmd = root;
    int consumed_last = 0;
    int i;
    *pending = NULL;
    *end_opts = 0;
    for (i = 0; i < word_count; i++) {
        const char *w = words[i];
        const csuggest_option *popt;
        if (*end_opts)
            continue;
        if (strcmp(w, "--") == 0) {
            *end_opts = 1;
            continue;
        }
        popt = pending_value_option(root, cmd, w);
        if (popt) {
            /* The next word is this option's value: skip it. */
            if (i + 1 == word_count - 1)
                consumed_last = 1;
            i++;
            continue;
        }
        if (w[0] == '-' && w[1] != '\0')
            continue; /* other option token */
        {
            const csuggest_cmd *sub = csu_find_sub(cmd, w, strlen(w));
            if (sub) {
                cmd = sub;
                continue;
            }
            /* positional: ignore, keep scanning */
        }
    }
    if (word_count > 0 && !consumed_last && !*end_opts)
        *pending = pending_value_option(root, cmd, words[word_count - 1]);
    return cmd;
}

int csuggest_complete(const csuggest_cmd *root, char *const *words,
                      int word_count, const char *current,
                      csuggest_candidate *out, int cap) {
    complete_ctx ctx;
    const csuggest_cmd *cmd;
    const csuggest_option *pending = NULL;
    int end_opts = 0;
    int i;

    if (!root || !current || !out || cap < 0)
        return CSUGGEST_ERR_INVALID;
    if (word_count < 0)
        word_count = 0;
    if (!words)
        word_count = 0;
    ctx.out = out;
    ctx.cap = cap;
    ctx.count = 0;
    ctx.overflow = 0;

    cmd = walk(root, words, word_count, &pending, &end_opts);

    if (pending) {
        int rc = complete_value(pending, current, &ctx);
        if (rc != CSUGGEST_OK)
            return rc;
    } else if (!end_opts && current[0] == '-' && current[1] == '-') {
        const char *eq = strchr(current, '=');
        if (eq) {
            /* Complete the value after "--name=". */
            size_t name_len = (size_t)(eq - (current + 2));
            const csuggest_option *opt =
                csu_find_long_scoped(root, cmd, current + 2, name_len, NULL);
            if (opt && csu_takes_value(opt)) {
                int rc = complete_value(opt, eq + 1, &ctx);
                if (rc != CSUGGEST_OK)
                    return rc;
            }
        } else {
            /* Long option names matching the prefix: this command's, then
             * the globals (deduped). */
            emit_long_names(&ctx, cmd, current, NULL);
            if (cmd != root)
                emit_long_names(&ctx, root, current, cmd);
            if (!csu_help_shadowed(cmd) &&
                starts_with("--help", current) &&
                strcmp("--help", current) != 0)
                emit_candidate(&ctx, "--help", "Show this help and exit");
        }
    } else if (!end_opts && current[0] == '-') {
        /* Short cluster: a value-taking short with attached text completes
         * its value; otherwise complete option names. */
        size_t len = strlen(current);
        size_t j;
        int value_done = 0;
        for (j = 1; j < len; j++) {
            const csuggest_option *opt =
                csu_find_short_scoped(root, cmd, current[j], NULL);
            if (!opt)
                break;
            if (csu_takes_value(opt)) {
                int rc = complete_value(opt, current + j + 1, &ctx);
                if (rc != CSUGGEST_OK)
                    return rc;
                value_done = 1;
                break;
            }
        }
        if (!value_done) {
            if (current[1] == '\0') {
                /* Bare "-": offer all short and long names. */
                emit_short_names(&ctx, cmd, current, NULL);
                emit_long_names(&ctx, cmd, current, NULL);
                if (cmd != root) {
                    emit_short_names(&ctx, root, current, cmd);
                    emit_long_names(&ctx, root, current, cmd);
                }
                if (!csu_help_shadowed(cmd)) {
                    emit_candidate(&ctx, "-h", "Show this help and exit");
                    emit_candidate(&ctx, "--help",
                                   "Show this help and exit");
                }
            } else {
                /* "-x...": short names matching the prefix. */
                emit_short_names(&ctx, cmd, current, NULL);
                if (cmd != root)
                    emit_short_names(&ctx, root, current, cmd);
                if (!csu_help_shadowed(cmd) &&
                    starts_with("-h", current) &&
                    strcmp("-h", current) != 0)
                    emit_candidate(&ctx, "-h", "Show this help and exit");
            }
        }
    } else if (!end_opts) {
        /* Subcommand names matching the prefix. */
        for (i = 0; i < cmd->subcommand_count; i++) {
            const csuggest_cmd *sub = &cmd->subcommands[i];
            if (!csu_cmd_visible(sub))
                continue;
            if (starts_with(sub->name, current))
                emit_candidate(&ctx, sub->name, sub->help);
        }
    }

    if (ctx.overflow)
        return CSUGGEST_ERR_NOSPACE;
    return ctx.count;
}

/* Shell completion registry: one entry per supported shell, with a
 * one-line description of the mechanism. The table is the single source
 * of truth for `csuggest_emit_completion` and the enumeration API. */
typedef struct csuggest_completion_shell {
    const char *name;  /* "bash" */
    const char *doc;   /* one line: shell + mechanism */
    int (*emit)(const csuggest_cmd *root, FILE *out);
} csuggest_completion_shell;

static const csuggest_completion_shell csu_shells[] = {
    { "bash", "Bash: dynamic shim calling `prog __complete`",
      csu_emit_bash },
    { "zsh", "Zsh: `#compdef` script with `_arguments` per command",
      csu_emit_zsh },
    { "fish",
      "Fish: static `complete -c` lines, `(prog __complete ...)` for custom values",
      csu_emit_fish },
    { "powershell",
      "PowerShell: `Register-ArgumentCompleter` calling `prog __complete`",
      csu_emit_powershell },
};

int csuggest_completion_shell_count(void) {
    return (int)(sizeof(csu_shells) / sizeof(csu_shells[0]));
}

const char *csuggest_completion_shell_name(int i) {
    if (i < 0 || i >= csuggest_completion_shell_count())
        return NULL;
    return csu_shells[i].name;
}

const char *csuggest_completion_shell_doc(int i) {
    if (i < 0 || i >= csuggest_completion_shell_count())
        return NULL;
    return csu_shells[i].doc;
}

int csuggest_emit_completion(const csuggest_cmd *root, const char *shell,
                             FILE *out) {
    int i;
    if (!root || !shell || !out)
        return CSUGGEST_ERR_INVALID;
    for (i = 0; i < csuggest_completion_shell_count(); i++) {
        if (strcmp(shell, csu_shells[i].name) == 0)
            return csu_shells[i].emit(root, out);
    }
    return CSUGGEST_ERR_INVALID;
}

int csuggest_handle_complete(const csuggest_cmd *root, int argc, char **argv,
                             FILE *out) {
    csuggest_candidate buf[256];
    char *const *words;
    int word_count;
    const char *current;
    int rc;
    int n;
    int i;

    if (!root || !argv || !out)
        return CSUGGEST_ERR_INVALID;
    if (argc < 2 || strcmp(argv[1], "__complete") != 0)
        return 0;
    if (argc < 3) {
        words = NULL;
        word_count = 0;
        current = "";
    } else {
        words = argv + 2;
        word_count = argc - 3;
        current = argv[argc - 1];
    }
    rc = csuggest_complete(root, words, word_count, current, buf, 256);
    if (rc == CSUGGEST_ERR_NOSPACE) {
        n = 256;
    } else if (rc < 0) {
        return rc;
    } else {
        n = rc;
    }
    for (i = 0; i < n; i++) {
        if (buf[i].description)
            fprintf(out, "%s\t%s\n", buf[i].text, buf[i].description);
        else
            fprintf(out, "%s\n", buf[i].text);
    }
    if (ferror(out))
        return CSUGGEST_ERR_IO;
    return 1;
}
