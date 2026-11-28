#ifndef CSUGGEST_TYPES_H
#define CSUGGEST_TYPES_H

#include <stddef.h>

typedef enum csuggest_type {
    CSUGGEST_FLAG,    /* boolean; dest is int* */
    CSUGGEST_STRING,  /* dest is const char** */
    CSUGGEST_INT,     /* dest is long* */
    CSUGGEST_DOUBLE,  /* dest is double* */
    CSUGGEST_PATH,    /* string, completed as a file; dest is const char** */
    CSUGGEST_DIR,     /* string, completed as a directory; dest is const char** */
    CSUGGEST_CHOICE,  /* one of choices; dest is const char** */
    CSUGGEST_MULTI,   /* repeatable string; dest is csuggest_str_list* */
} csuggest_type;

typedef struct csuggest_str_list {
    const char **items;  /* caller-allocated array (borrowed argv pointers) */
    int count;           /* filled by the library */
    int cap;             /* capacity of items */
} csuggest_str_list;

#ifndef CSUGGEST_CANDIDATE_MAX
#define CSUGGEST_CANDIDATE_MAX 128
#endif

typedef struct csuggest_candidate {
    /* Caller-owned buffer, filled by the library or by a completer with a
     * bounded copy. Valid as long as the caller's array is alive. */
    char text[CSUGGEST_CANDIDATE_MAX];
    const char *description;  /* borrowed; may be NULL */
} csuggest_candidate;

/* Dynamic value completer. Fill at most `cap` candidates into `out`: copy
 * candidate text into out[i].text (bounded) and set out[i].description to
 * a borrowed string. Return count, or a negative error. */
typedef int (*csuggest_completer)(void *ctx, const char *prefix,
                                  csuggest_candidate *out, int cap);

typedef enum csuggest_complete_kind {
    CSUGGEST_COMPLETE_NONE,    /* no completion for this value */
    CSUGGEST_COMPLETE_FILE,    /* filenames (shell builtin) */
    CSUGGEST_COMPLETE_DIR,     /* directories (shell builtin) */
    CSUGGEST_COMPLETE_CHOICE,  /* from the option's choices list */
    CSUGGEST_COMPLETE_CUSTOM,  /* via completer callback */
} csuggest_complete_kind;

enum {
    CSUGGEST_OPT_REQUIRED = 1 << 0,
    CSUGGEST_OPT_HIDDEN   = 1 << 1,
    /* Help omits the "[default: X]" suffix for this option. Use it when
     * the dest's initial value is a sentinel (e.g. -1 for "unset") rather
     * than a meaningful default. */
    CSUGGEST_OPT_HIDE_DEFAULT = 1 << 2,
};

enum {
    CSUGGEST_CMD_HIDDEN = 1 << 0,
};

typedef struct csuggest_option {
    char short_name;              /* 'v', or 0 */
    const char *long_name;        /* "verbose", or NULL */
    const char *value_name;       /* "FILE" (shown in help), or NULL for flags */
    const char *help;
    csuggest_type type;
    void *dest;                   /* caller-owned storage, see csuggest_type */
    const char *const *choices;   /* NULL-terminated, for CSUGGEST_CHOICE */
    csuggest_complete_kind complete;
    csuggest_completer completer; /* for CSUGGEST_COMPLETE_CUSTOM */
    void *completer_ctx;          /* caller-owned, never freed by the lib */
    int flags;                    /* CSUGGEST_OPT_* */
} csuggest_option;

typedef struct csuggest_cmd csuggest_cmd;
typedef int (*csuggest_handler)(void *ctx, const csuggest_cmd *cmd,
                                int argc, char **argv); /* argv = positionals */

struct csuggest_cmd {
    const char *name;
    const char *help;             /* one-line help */
    const char *description;      /* long help, may be NULL */
    const csuggest_option *options;
    int option_count;
    const csuggest_cmd *subcommands;
    int subcommand_count;
    csuggest_handler handler;    /* may be NULL: caller dispatches on the
                                   * matched command */
    void *ctx;                    /* passed to handler, caller-owned */
    int flags;                    /* CSUGGEST_CMD_HIDDEN */
};

enum {
    CSUGGEST_OK = 0,
    CSUGGEST_HELP = 1,            /* not an error: --help/-h was requested */
    CSUGGEST_ERR_UNKNOWN = -1,    /* unknown flag or subcommand */
    CSUGGEST_ERR_MISSING = -2,    /* missing value or required option */
    CSUGGEST_ERR_INVALID = -3,    /* bad value (int/double/choice/file) */
    CSUGGEST_ERR_NOSPACE = -4,    /* caller array too small, or the state
                                   * allocator is exhausted */
    CSUGGEST_ERR_IO = -5,         /* file error */
    CSUGGEST_ERR_NOHANDLER = -6,  /* dispatch with no handler */
};

/* Opaque parse state. The definition is private (src/internal.h); external
 * code creates it with csuggest_state_new, frees it with
 * csuggest_state_free, and reads it through the accessors in parse.h.
 * The state owns its internal buffers (option tracking, positionals,
 * config-file string storage), all allocated through the state's
 * allocator. The caller's tables (options, commands, choices, dest
 * pointers) and the parsed value strings that point into argv or the
 * environment remain caller-owned and borrowed. */
typedef struct csuggest_state csuggest_state;

/* Pluggable allocator. `alloc`/`realloc`/`free` follow malloc semantics:
 * realloc(NULL, size) behaves like alloc(size), realloc(ptr, 0) may free
 * or return a unique pointer, and free(NULL) is a no-op. `ctx` is
 * caller-owned context, passed through to every call. An allocator with
 * any function pointer NULL is rejected by csuggest_state_new. */
typedef struct csuggest_allocator {
    void *(*alloc)(void *ctx, size_t size);
    void *(*realloc)(void *ctx, void *ptr, size_t size);
    void (*free)(void *ctx, void *ptr);
    void *ctx;
} csuggest_allocator;

/* Default allocator: malloc/realloc/free, ctx NULL. This is the only
 * place in the library that calls malloc/realloc/free directly. */
extern const csuggest_allocator csuggest_default_allocator;

/* Fill `*out` with a stack-arena allocator carving from the caller's
 * buffer `[buf, buf + cap)`. The buffer must stay alive as long as any
 * state using the allocator. `alloc` bump-allocates; `realloc` allocates
 * a new block and copies (arena space is not reclaimed, so growth
 * consumes arena); `free` is a no-op. Exhaustion makes `alloc` return
 * NULL and the library reports CSUGGEST_ERR_NOSPACE. A buffer too small
 * to hold the arena bookkeeping yields an allocator whose every
 * allocation fails. */
void csuggest_stack_allocator(void *buf, size_t cap,
                              csuggest_allocator *out);

#endif /* CSUGGEST_TYPES_H */
