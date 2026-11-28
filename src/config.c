#include <csuggest/config.h>

#include <errno.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "internal.h"

#define CSUGGEST_CONFIG_LINE 4096
#define CSUGGEST_ENV_NAME_MAX 256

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

/* Trim leading and trailing whitespace in place; returns `s`. */
static char *trim(char *s) {
    char *start = s;
    char *end;
    while (*start == ' ' || *start == '\t' || *start == '\r' ||
           *start == '\n')
        start++;
    if (start != s)
        memmove(s, start, strlen(start) + 1);
    end = s + strlen(s);
    while (end > s && (end[-1] == ' ' || end[-1] == '\t' ||
                       end[-1] == '\r' || end[-1] == '\n'))
        *--end = '\0';
    return s;
}

/* 1 for "true"/"1", 0 for "false"/"0", -1 for anything else. */
static int parse_bool(const char *s) {
    if (csu_iequals(s, "true") || strcmp(s, "1") == 0)
        return 1;
    if (csu_iequals(s, "false") || strcmp(s, "0") == 0)
        return 0;
    return -1;
}

static const csuggest_cmd *find_cmd_by_path(const csuggest_cmd *root,
                                            const char *path) {
    const csuggest_cmd *cmd = root;
    const char *p = path;
    while (*p) {
        const char *dot = strchr(p, '.');
        size_t len = dot ? (size_t)(dot - p) : strlen(p);
        cmd = csu_find_sub(cmd, p, len);
        if (!cmd)
            return NULL;
        if (!dot)
            break;
        p = dot + 1;
        if (*p == '\0')
            return NULL;
    }
    return cmd;
}

static int fail_with(FILE *fp, csuggest_state *st, int err,
                     const char *token) {
    if (fp)
        fclose(fp);
    st->error = err;
    st->error_arg = -1;
    st->error_token = token;
    return err;
}

int csuggest_load_file(csuggest_state *st, const char *path) {
    FILE *fp;
    char line[CSUGGEST_CONFIG_LINE];
    const csuggest_cmd *section = NULL;
    int first = 1;

    if (!st || !st->root || !path)
        return CSUGGEST_ERR_INVALID;
    fp = fopen(path, "r");
    if (!fp) {
        if (errno == ENOENT)
            return CSUGGEST_OK;
        return fail_with(NULL, st, CSUGGEST_ERR_IO, path);
    }
    while (fgets(line, sizeof(line), fp)) {
        size_t rawlen;
        char *s;
        char *eq;
        char *key;
        char *value;
        const csuggest_cmd *cmd;
        const csuggest_option *opt;
        int rc;
        if (first) {
            first = 0;
            /* A UTF-8 byte-order mark at the start of the file (written
             * by Windows editors) is not config syntax: skip it so the
             * first section or key still parses. */
            if ((unsigned char)line[0] == 0xEF &&
                (unsigned char)line[1] == 0xBB &&
                (unsigned char)line[2] == 0xBF)
                memmove(line, line + 3, strlen(line + 3) + 1);
        }
        rawlen = strlen(line);
        if (rawlen > 0 && line[rawlen - 1] != '\n' && !feof(fp)) {
            /* Line continues past the buffer: discard the rest. */
            char drain[256];
            while (fgets(drain, sizeof(drain), fp)) {
                if (strchr(drain, '\n'))
                    break;
            }
            return fail_with(fp, st, CSUGGEST_ERR_INVALID, NULL);
        }
        s = trim(line);
        if (*s == '\0' || *s == '#' || *s == ';')
            continue;
        if (*s == '[') {
            char *close = strchr(s, ']');
            char *name;
            if (!close || close[1] != '\0')
                return fail_with(fp, st, CSUGGEST_ERR_INVALID, NULL);
            *close = '\0';
            name = trim(s + 1);
            if (*name == '\0')
                return fail_with(fp, st, CSUGGEST_ERR_INVALID, NULL);
            section = find_cmd_by_path(st->root, name);
            if (!section)
                return fail_with(fp, st, CSUGGEST_ERR_INVALID, NULL);
            continue;
        }
        eq = strchr(s, '=');
        if (!eq)
            return fail_with(fp, st, CSUGGEST_ERR_INVALID, NULL);
        *eq = '\0';
        key = trim(s);
        value = trim(eq + 1);
        if (*key == '\0')
            return fail_with(fp, st, CSUGGEST_ERR_INVALID, NULL);
        cmd = section ? section : st->root;
        opt = csu_find_long(cmd, key, strlen(key));
        if (!opt)
            /* Unknown key: name it (arena copy: the line buffer dies on
             * return). When the arena is full the token is NULL. */
            return fail_with(fp, st, CSUGGEST_ERR_INVALID,
                             csu_arena_copy(st, key));
        if (opt->type == CSUGGEST_FLAG) {
            int b = parse_bool(value);
            if (b < 0)
                return fail_with(fp, st, CSUGGEST_ERR_INVALID,
                                 opt->long_name);
            if (b == 0)
                continue; /* "false" leaves the flag unset */
            rc = csu_layer_set(st, cmd, opt, NULL, 1, 0);
        } else {
            if (*value == '\0' && opt->type != CSUGGEST_STRING &&
                opt->type != CSUGGEST_PATH && opt->type != CSUGGEST_DIR)
                return fail_with(fp, st, CSUGGEST_ERR_INVALID,
                                 opt->long_name);
            rc = csu_layer_set(st, cmd, opt, value, 1, 1);
        }
        if (rc != CSUGGEST_OK)
            return fail_with(fp, st, rc, opt->long_name);
    }
    if (ferror(fp))
        return fail_with(fp, st, CSUGGEST_ERR_IO, path);
    fclose(fp);
    return CSUGGEST_OK;
}

/* Append `src` uppercased ('-' -> '_') to `buf` at offset `n`.
 * Returns the new offset, or (size_t)-1 on overflow. */
static size_t append_upper(char *buf, size_t cap, size_t n,
                           const char *src) {
    size_t i;
    for (i = 0; src[i] != '\0'; i++) {
        char c = src[i];
        if (n + 1 >= cap)
            return (size_t)-1;
        if (c >= 'a' && c <= 'z')
            c = (char)(c - 32);
        else if (c == '-')
            c = '_';
        buf[n++] = c;
    }
    buf[n] = '\0';
    return n;
}

/* Build the env var name for an option. Returns 0, or -1 when the name
 * does not fit in `buf`. */
static int build_env_name(const char *prefix, const csuggest_cmd *root,
                          const csuggest_cmd *cmd, const char *long_name,
                          char *buf, size_t cap) {
    const csuggest_cmd *path[64];
    int len;
    size_t n;
    int i;
    if (cap == 0)
        return -1;
    buf[0] = '\0';
    n = append_upper(buf, cap, 0, prefix);
    if (n == (size_t)-1)
        return -1;
    len = csu_cmd_path_nodes(root, cmd, path, 64);
    if (len < 0)
        return -1;
    for (i = 1; i < len; i++) { /* skip the root name */
        if (n + 1 >= cap)
            return -1;
        buf[n++] = '_';
        buf[n] = '\0';
        n = append_upper(buf, cap, n, path[i]->name);
        if (n == (size_t)-1)
            return -1;
    }
    if (n + 1 >= cap)
        return -1;
    buf[n++] = '_';
    buf[n] = '\0';
    n = append_upper(buf, cap, n, long_name);
    if (n == (size_t)-1)
        return -1;
    return 0;
}

int csuggest_load_env(csuggest_state *st, const char *prefix) {
    int total;
    int flat;

    if (!st || !st->root || !prefix || *prefix == '\0')
        return CSUGGEST_ERR_INVALID;
    total = csu_total_options(st->root);
    for (flat = 0; flat < total; flat++) {
        const csuggest_cmd *cmd = NULL;
        const csuggest_option *opt = NULL;
        char name[CSUGGEST_ENV_NAME_MAX];
        const char *value;
        int rc;
        if (csu_option_by_flat(st->root, flat, &cmd, &opt) != 0)
            continue;
        if (!opt->long_name)
            continue; /* env vars are named by long name */
        if (build_env_name(prefix, st->root, cmd, opt->long_name, name,
                           sizeof(name)) != 0)
            continue; /* name too long: cannot be set from env */
        value = getenv(name);
        if (!value)
            continue;
        if (opt->type == CSUGGEST_FLAG) {
            int b = parse_bool(value);
            if (b < 0) {
                st->error = CSUGGEST_ERR_INVALID;
                st->error_arg = -1;
                st->error_token = opt->long_name;
                return CSUGGEST_ERR_INVALID;
            }
            if (b == 0)
                continue; /* "false" leaves the flag unset */
            rc = csu_layer_set(st, cmd, opt, NULL, 2, 0);
        } else {
            rc = csu_layer_set(st, cmd, opt, value, 2, 0);
        }
        if (rc != CSUGGEST_OK) {
            st->error = rc;
            st->error_arg = -1;
            st->error_token = opt->long_name;
            return rc;
        }
    }
    return CSUGGEST_OK;
}

static void render_name(const csuggest_option *opt, char *buf, size_t cap) {
    if (opt->long_name)
        snprintf(buf, cap, "--%s", opt->long_name);
    else if (opt->short_name)
        snprintf(buf, cap, "-%c", opt->short_name);
    else
        snprintf(buf, cap, "(?)");
}

static void render_value(const csuggest_option *opt, char *buf, size_t cap) {
    size_t n = 0;
    int i;
    if (cap == 0)
        return;
    buf[0] = '\0';
    switch (opt->type) {
    case CSUGGEST_FLAG:
        snprintf(buf, cap, "%d", opt->dest ? *(int *)opt->dest : 0);
        break;
    case CSUGGEST_INT:
        snprintf(buf, cap, "%ld", opt->dest ? *(long *)opt->dest : 0L);
        break;
    case CSUGGEST_DOUBLE:
        snprintf(buf, cap, "%g", opt->dest ? *(double *)opt->dest : 0.0);
        break;
    case CSUGGEST_MULTI: {
        csuggest_str_list *list = (csuggest_str_list *)opt->dest;
        if (!list || list->count == 0) {
            snprintf(buf, cap, "(none)");
            break;
        }
        for (i = 0; i < list->count; i++) {
            int m;
            if (n + 1 >= cap)
                break;
            m = snprintf(buf + n, cap - n, "%s%s", i > 0 ? ", " : "",
                         list->items[i]);
            if (m < 0)
                break;
            n += (size_t)m;
            if (n >= cap) {
                n = cap - 1;
                break;
            }
        }
        break;
    }
    default: { /* STRING, CHOICE, PATH, DIR */
        const char *d = opt->dest ? *(const char **)opt->dest : NULL;
        snprintf(buf, cap, "%s", d ? d : "(none)");
        break;
    }
    }
}

static const char *source_name(int source) {
    switch (source) {
    case 1:
        return "file";
    case 2:
        return "env";
    case 3:
        return "cli";
    default:
        return "default";
    }
}

int csuggest_show_config(const csuggest_state *st, FILE *out) {
    const csuggest_cmd *path[64];
    int depth;
    int max_opt = 6; /* "option" */
    int max_val = 5; /* "value" */
    int total = 0;
    int d;
    int i;

    if (!st || !out || !st->root)
        return CSUGGEST_ERR_INVALID;
    depth = csu_cmd_path_nodes(st->root,
                               st->matched ? st->matched : st->root, path,
                               64);
    if (depth < 0) {
        depth = 1;
        path[0] = st->root;
    }
    for (d = 0; d < depth; d++) {
        for (i = 0; i < path[d]->option_count; i++) {
            const csuggest_option *opt = &path[d]->options[i];
            char name[64];
            char val[256];
            size_t w;
            render_name(opt, name, sizeof(name));
            w = strlen(name);
            if ((int)w > max_opt)
                max_opt = (int)w;
            render_value(opt, val, sizeof(val));
            w = strlen(val);
            if ((int)w > max_val)
                max_val = (int)w;
        }
    }
    if (emitf(out, &total, "%-*s  %-*s  %s\n", max_opt, "option", max_val,
              "value", "source") != 0)
        return CSUGGEST_ERR_IO;
    for (d = 0; d < depth; d++) {
        for (i = 0; i < path[d]->option_count; i++) {
            const csuggest_option *opt = &path[d]->options[i];
            char name[64];
            char val[256];
            int flat = csu_flat_index(st->root, path[d], i);
            int source = flat >= 0 ? csu_source_of(st, flat) : 0;
            render_name(opt, name, sizeof(name));
            render_value(opt, val, sizeof(val));
            if (emitf(out, &total, "%-*s  %-*s  %s\n", max_opt, name,
                      max_val, val, source_name(source)) != 0)
                return CSUGGEST_ERR_IO;
        }
    }
    return total;
}
