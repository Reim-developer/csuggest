#include <string.h>

#include "internal.h"

/* Render a template: copy bytes verbatim, replacing each occurrence of a
 * placeholder token with its value. Tokens are plain identifiers
 * (e.g. __CSUGGEST_PROG__), so a template file is a valid shell script.
 * Values are written verbatim and never re-scanned. Rendering streams to
 * the caller's FILE: nothing is allocated. Returns 0, or -1 on I/O
 * error. */

/* Find the variable whose token matches the template at `pos`, or -1. */
static int match_var(const unsigned char *data, size_t len, size_t pos,
                     const csu_tmpl_var *vars, int nvars) {
    int v;
    for (v = 0; v < nvars; v++) {
        size_t tlen = strlen(vars[v].token);
        if (tlen > 0 && pos + tlen <= len &&
            memcmp(data + pos, vars[v].token, tlen) == 0)
            return v;
    }
    return -1;
}

int csu_render_template(FILE *out, int *total, const unsigned char *data,
                        size_t len, const csu_tmpl_var *vars, int nvars) {
    size_t i = 0;
    while (i < len) {
        int v;
        size_t start;
        size_t n;
        v = match_var(data, len, i, vars, nvars);
        if (v >= 0) {
            if (csu_emit(out, total, vars[v].value) != 0)
                return -1;
            i += strlen(vars[v].token);
            continue;
        }
        start = i;
        while (i < len && match_var(data, len, i, vars, nvars) < 0)
            i++;
        n = i - start;
        if (fwrite(data + start, 1, n, out) != n)
            return -1;
        *total += (int)n;
    }
    return 0;
}
