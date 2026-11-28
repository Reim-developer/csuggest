/* todo.c — second csuggest example: a task tracker with two levels of
 * subcommands, positionals at the leaves, MULTI and INT/DOUBLE options,
 * and a completer that uses its ctx.
 *
 * Unlike deploy (one subcommand level, no positionals), todo exercises:
 *   todo task add <TITLE> [--priority low|medium|high] [--tags T ...]
 *                      [--due-in DAYS] [--estimate HOURS] [--urgent]
 *   todo task list [--all] [--priority P] [--tag T ...]
 *   todo task done <ID> [--force]
 * Config file (todo.conf) sections are dotted paths: [task.add],
 * [task.list]. Environment prefix is TODO (e.g. TODO_TASK_ADD_PRIORITY).
 * Handlers only print the resolved values; this example keeps no state. */

#include <csuggest.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* --- storage: caller-owned, plain variables --- */
static int verbose;
static int show_config;
static int internal_flag;

static const char *add_priority = "medium"; /* default */
static const char *tag_items[8];
static csuggest_str_list add_tags = { tag_items, 0, 8 };
static long add_due_in = -1;      /* -1: none */
static double add_estimate = -1;  /* -1: none */
static int add_urgent;

static int list_all;
static const char *list_priority; /* NULL: no filter */
static const char *list_tag_items[8];
static csuggest_str_list list_tags = { list_tag_items, 0, 8 };

static int done_force;

static const char *priority_choices[] = { "low", "medium", "high", NULL };
static const char *known_tags[] = { "work", "home", "urgent", "personal",
                                    NULL };

/* Dynamic completer: the tag list comes from ctx (caller-owned). */
static int complete_tag(void *ctx, const char *prefix,
                        csuggest_candidate *out, int cap) {
    const char *const *tags = ctx;
    size_t plen = strlen(prefix);
    int n = 0;
    int i;
    for (i = 0; tags[i] && n < cap; i++) {
        if (strncmp(tags[i], prefix, plen) == 0) {
            snprintf(out[n].text, sizeof(out[n].text), "%s", tags[i]);
            out[n].description = "tag";
            n++;
        }
    }
    return n;
}

static void print_tags(const csuggest_str_list *tags) {
    int i;
    if (tags->count == 0) {
        printf("(none)");
        return;
    }
    for (i = 0; i < tags->count; i++)
        printf("%s%s", i > 0 ? "," : "", tags->items[i]);
}

static int run_add(void *ctx, const csuggest_cmd *cmd, int argc,
                   char **argv) {
    (void)ctx;
    (void)cmd;
    if (argc < 1) {
        fprintf(stderr, "todo: error: task add requires a title\n");
        return 2;
    }
    if (argc > 1) {
        fprintf(stderr, "todo: error: task add takes exactly one title\n");
        return 2;
    }
    printf("added task: title='%s' priority=%s tags=", argv[0],
           add_priority);
    print_tags(&add_tags);
    if (add_due_in < 0)
        printf(" due_in=(none)");
    else
        printf(" due_in=%ld", add_due_in);
    if (add_estimate < 0)
        printf(" estimate=(none)");
    else
        printf(" estimate=%.1f", add_estimate);
    printf(" urgent=%d\n", add_urgent);
    return 0;
}

static int run_list(void *ctx, const csuggest_cmd *cmd, int argc,
                    char **argv) {
    (void)ctx;
    (void)cmd;
    (void)argc;
    (void)argv;
    printf("listing tasks: all=%d priority=%s tags=",
           list_all, list_priority ? list_priority : "(any)");
    print_tags(&list_tags);
    printf("\n");
    return 0;
}

static int run_done(void *ctx, const csuggest_cmd *cmd, int argc,
                    char **argv) {
    char *end = NULL;
    long id;
    (void)ctx;
    (void)cmd;
    if (argc < 1) {
        fprintf(stderr, "todo: error: task done requires an id\n");
        return 2;
    }
    if (argc > 1) {
        fprintf(stderr, "todo: error: task done takes exactly one id\n");
        return 2;
    }
    id = strtol(argv[0], &end, 10);
    if (end == argv[0] || *end != '\0' || id <= 0) {
        fprintf(stderr, "todo: error: invalid task id '%s'\n", argv[0]);
        return 2;
    }
    printf("done task %ld (force=%d)\n", id, done_force);
    return 0;
}

static const csuggest_option root_options[] = {
    { .short_name = 'v', .long_name = "verbose", .value_name = NULL,
      .help = "Verbose output", .type = CSUGGEST_FLAG, .dest = &verbose,
      .choices = NULL, .complete = CSUGGEST_COMPLETE_NONE,
      .completer = NULL, .completer_ctx = NULL, .flags = 0 },
    { .short_name = 0, .long_name = "show-config", .value_name = NULL,
      .help = "Show resolved config and exit", .type = CSUGGEST_FLAG,
      .dest = &show_config, .choices = NULL,
      .complete = CSUGGEST_COMPLETE_NONE, .completer = NULL,
      .completer_ctx = NULL, .flags = 0 },
    { .short_name = 0, .long_name = "internal", .value_name = NULL,
      .help = "Internal flag (hidden)", .type = CSUGGEST_FLAG,
      .dest = &internal_flag, .choices = NULL,
      .complete = CSUGGEST_COMPLETE_NONE, .completer = NULL,
      .completer_ctx = NULL, .flags = CSUGGEST_OPT_HIDDEN },
};

static const csuggest_option add_options[] = {
    { .short_name = 0, .long_name = "priority", .value_name = "PRIORITY",
      .help = "Task priority", .type = CSUGGEST_CHOICE,
      .dest = &add_priority, .choices = priority_choices,
      .complete = CSUGGEST_COMPLETE_CHOICE, .completer = NULL,
      .completer_ctx = NULL, .flags = 0 },
    { .short_name = 0, .long_name = "tags", .value_name = "TAG",
      .help = "Tags (repeatable)", .type = CSUGGEST_MULTI,
      .dest = &add_tags, .choices = NULL,
      .complete = CSUGGEST_COMPLETE_CUSTOM, .completer = complete_tag,
      .completer_ctx = known_tags, .flags = 0 },
    { .short_name = 0, .long_name = "due-in", .value_name = "DAYS",
      .help = "Due in this many days", .type = CSUGGEST_INT,
      .dest = &add_due_in, .choices = NULL,
      .complete = CSUGGEST_COMPLETE_NONE, .completer = NULL,
      .completer_ctx = NULL, .flags = CSUGGEST_OPT_HIDE_DEFAULT },
    { .short_name = 0, .long_name = "estimate", .value_name = "HOURS",
      .help = "Estimated hours", .type = CSUGGEST_DOUBLE,
      .dest = &add_estimate, .choices = NULL,
      .complete = CSUGGEST_COMPLETE_NONE, .completer = NULL,
      .completer_ctx = NULL, .flags = CSUGGEST_OPT_HIDE_DEFAULT },
    { .short_name = 0, .long_name = "urgent", .value_name = NULL,
      .help = "Mark urgent", .type = CSUGGEST_FLAG, .dest = &add_urgent,
      .choices = NULL, .complete = CSUGGEST_COMPLETE_NONE,
      .completer = NULL, .completer_ctx = NULL, .flags = 0 },
};

static const csuggest_option list_options[] = {
    { .short_name = 0, .long_name = "all", .value_name = NULL,
      .help = "Include done tasks", .type = CSUGGEST_FLAG,
      .dest = &list_all, .choices = NULL,
      .complete = CSUGGEST_COMPLETE_NONE, .completer = NULL,
      .completer_ctx = NULL, .flags = 0 },
    { .short_name = 0, .long_name = "priority", .value_name = "PRIORITY",
      .help = "Filter by priority", .type = CSUGGEST_CHOICE,
      .dest = &list_priority, .choices = priority_choices,
      .complete = CSUGGEST_COMPLETE_CHOICE, .completer = NULL,
      .completer_ctx = NULL, .flags = 0 },
    { .short_name = 0, .long_name = "tag", .value_name = "TAG",
      .help = "Filter by tag (repeatable)", .type = CSUGGEST_MULTI,
      .dest = &list_tags, .choices = NULL,
      .complete = CSUGGEST_COMPLETE_CUSTOM, .completer = complete_tag,
      .completer_ctx = known_tags, .flags = 0 },
};

static const csuggest_option done_options[] = {
    { .short_name = 0, .long_name = "force", .value_name = NULL,
      .help = "Skip confirmation", .type = CSUGGEST_FLAG,
      .dest = &done_force, .choices = NULL,
      .complete = CSUGGEST_COMPLETE_NONE, .completer = NULL,
      .completer_ctx = NULL, .flags = 0 },
};

static const csuggest_cmd add_cmd = {
    .name = "add",
    .help = "Add a task",
    .description = NULL,
    .options = add_options,
    .option_count = 5,
    .subcommands = NULL,
    .subcommand_count = 0,
    .handler = run_add,
    .ctx = NULL,
    .flags = 0,
};

static const csuggest_cmd list_cmd = {
    .name = "list",
    .help = "List tasks",
    .description = NULL,
    .options = list_options,
    .option_count = 3,
    .subcommands = NULL,
    .subcommand_count = 0,
    .handler = run_list,
    .ctx = NULL,
    .flags = 0,
};

static const csuggest_cmd done_cmd = {
    .name = "done",
    .help = "Mark a task done",
    .description = NULL,
    .options = done_options,
    .option_count = 1,
    .subcommands = NULL,
    .subcommand_count = 0,
    .handler = run_done,
    .ctx = NULL,
    .flags = 0,
};

/* Filled in main(): MSVC in C mode rejects struct values in a static
   initializer (C2099), so the tables cannot be initialized here. The
   pointers to the tables are address constants and are set below. */
static csuggest_cmd task_subcommands[3];
static csuggest_cmd root_subcommands[1];

static const csuggest_cmd task_cmd = {
    .name = "task",
    .help = "Manage tasks",
    .description = NULL,
    .options = NULL,
    .option_count = 0,
    .subcommands = task_subcommands,
    .subcommand_count = 3,
    .handler = NULL,
    .ctx = NULL,
    .flags = 0,
};

static const csuggest_cmd root_cmd = {
    .name = "todo",
    .help = "Example task tracker",
    .description = "Tracks tasks. This example keeps no state.",
    .options = root_options,
    .option_count = 3,
    .subcommands = root_subcommands,
    .subcommand_count = 1,
    .handler = NULL,
    .ctx = NULL,
    .flags = 0,
};

int main(int argc, char **argv) {
    csuggest_state *st;
    const char *cfg;
    int rc;
    int ret = 0;

    (void)verbose;
    (void)internal_flag;

    /* The subcommand tables are filled here, not in static initializers:
       struct values are not constant expressions in C (MSVC C2099). */
    task_subcommands[0] = add_cmd;
    task_subcommands[1] = list_cmd;
    task_subcommands[2] = done_cmd;
    root_subcommands[0] = task_cmd;

    /* 1. Dynamic completion: the shell runs `todo __complete ...`. */
    rc = csuggest_handle_complete(&root_cmd, argc, argv, stdout);
    if (rc != 0)
        return rc < 0 ? 2 : 0;

    /* 2. Static script: `todo completion bash|zsh|fish|powershell`. */
    if (argc >= 2 && strcmp(argv[1], "completion") == 0) {
        if (argc < 3) {
            fprintf(stderr,
                    "todo: error: completion requires a shell argument "
                    "(bash, zsh, fish, powershell)\n");
            return 2;
        }
        rc = csuggest_emit_completion(&root_cmd, argv[2], stdout);
        if (rc < 0) {
            int i;
            fprintf(stderr,
                    "todo: error: unknown shell '%s' (supported:", argv[2]);
            for (i = 0; i < csuggest_completion_shell_count(); i++)
                fprintf(stderr, "%s%s", i > 0 ? ", " : " ",
                        csuggest_completion_shell_name(i));
            fprintf(stderr, ")\n");
            return 2;
        }
        return 0;
    }

    /* NULL allocator: heap default, unbounded. */
    st = csuggest_state_new(&root_cmd, NULL);
    if (!st) {
        fprintf(stderr, "todo: error: out of memory\n");
        return 2;
    }

    /* 3. Layered config: defaults < file < env < CLI. Missing file is fine. */
    cfg = getenv("TODO_CONFIG");
    if (csuggest_load_file(st, cfg ? cfg : "todo.conf") != CSUGGEST_OK) {
        csuggest_print_error(st, stderr);
        ret = 2;
        goto done;
    }
    if (csuggest_load_env(st, "TODO") != CSUGGEST_OK) {
        csuggest_print_error(st, stderr);
        ret = 2;
        goto done;
    }
    rc = csuggest_parse(st, argc, argv);
    if (rc == CSUGGEST_HELP) {
        csuggest_print_help(&root_cmd, csuggest_matched(st), stdout);
        goto done;
    }
    if (rc != CSUGGEST_OK) {
        csuggest_print_error(st, stderr);
        ret = 2;
        goto done;
    }
    if (show_config) {
        csuggest_show_config(st, stdout);
        goto done;
    }
    rc = csuggest_dispatch(st);
    if (rc == CSUGGEST_ERR_NOHANDLER) {
        csuggest_print_help(&root_cmd, csuggest_matched(st), stdout);
        goto done;
    }
    ret = rc;

done:
    csuggest_state_free(st);
    return ret;
}
