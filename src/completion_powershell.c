#include <string.h>

#include "internal.h"

/* Escape for single-quoted PowerShell strings into a buffer: ' -> ''.
 * Returns 0, or -1 when the escaped string does not fit. */
static int ps_escape_str(char *dst, size_t cap, const char *s) {
    size_t n = 0;
    if (cap == 0)
        return -1;
    for (; *s; s++) {
        if (*s == '\'') {
            if (n + 2 >= cap)
                return -1;
            dst[n++] = '\'';
            dst[n++] = '\'';
        } else {
            if (n + 1 >= cap)
                return -1;
            dst[n++] = *s;
        }
    }
    dst[n] = '\0';
    return 0;
}

/* The PowerShell script lives in templates/powershell.tmpl; this emitter
 * only fills in the program name (single-quote escaped). */
int csu_emit_powershell(const csuggest_cmd *root, FILE *out) {
    int total = 0;
    char prog[256];
    csu_tmpl_var vars[1];
    if (ps_escape_str(prog, sizeof(prog), root->name) != 0)
        return CSUGGEST_ERR_IO;
    vars[0].token = "__CSUGGEST_PROG__";
    vars[0].value = prog;
    if (csu_render_template(out, &total, csu_tmpl_powershell,
                            csu_tmpl_powershell_len, vars, 1) != 0)
        return CSUGGEST_ERR_IO;
    return total;
}
