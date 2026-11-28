#include <string.h>

#include "internal.h"

/* The bash script lives in templates/bash.tmpl; this emitter only fills
 * in the program name and the sanitized function name. */
int csu_emit_bash(const csuggest_cmd *root, FILE *out) {
    int total = 0;
    char func[128];
    csu_tmpl_var vars[2];
    csu_sanitize(func, sizeof(func), root->name);
    vars[0].token = "__CSUGGEST_PROG__";
    vars[0].value = root->name;
    vars[1].token = "__CSUGGEST_FUNC__";
    vars[1].value = func;
    if (csu_render_template(out, &total, csu_tmpl_bash, csu_tmpl_bash_len,
                            vars, 2) != 0)
        return CSUGGEST_ERR_IO;
    return total;
}
