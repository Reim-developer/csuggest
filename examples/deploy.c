#include <csuggest.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* --- storage: caller-owned, plain variables --- */
static int verbose;
static int show_config;
static const char *region = "us";   /* default */
static int dry_run;
static const char *tag;
static const char *manifest;

static const char *region_choices[] = { "us", "eu", "asia", NULL };
static const char *known_tags[] = { "v1.4.0", "v1.4.1", "v1.5.0-rc1", NULL };

/* Dynamic completer: copies candidate text into the caller-owned buffer. */
static int complete_tag(void *ctx, const char *prefix,
                        csuggest_candidate *out, int cap) {
    size_t plen = strlen(prefix);
    int n = 0;
    int i;
    (void)ctx;
    for (i = 0; known_tags[i] && n < cap; i++) {
        if (strncmp(known_tags[i], prefix, plen) == 0) {
            snprintf(out[n].text, sizeof(out[n].text), "%s", known_tags[i]);
            out[n].description = "image tag";
            n++;
        }
    }
    return n;
}

static int run_prod(void *ctx, const csuggest_cmd *cmd, int argc,
                    char **argv) {
    (void)ctx;
    (void)cmd;
    (void)argc;
    (void)argv;
    printf("deploying to prod: region=%s dry_run=%d tag=%s manifest=%s\n",
           region, dry_run, tag ? tag : "(latest)",
           manifest ? manifest : "(none)");
    return 0;
}

static int run_staging(void *ctx, const csuggest_cmd *cmd, int argc,
                       char **argv) {
    (void)ctx;
    (void)cmd;
    (void)argc;
    (void)argv;
    printf("deploying to staging\n");
    return 0;
}

static const csuggest_option global_options[] = {
    { 'v', "verbose", NULL, "Verbose output",
      CSUGGEST_FLAG, &verbose, NULL, CSUGGEST_COMPLETE_NONE, NULL, NULL, 0 },
    { 0, "show-config", NULL, "Show resolved config and exit",
      CSUGGEST_FLAG, &show_config, NULL, CSUGGEST_COMPLETE_NONE, NULL, NULL,
      0 },
};

static const csuggest_option prod_options[] = {
    { 'r', "region", "REGION", "Target region",
      CSUGGEST_CHOICE, &region, region_choices, CSUGGEST_COMPLETE_CHOICE,
      NULL, NULL, 0 },
    { 0, "dry-run", NULL, "Print the plan without applying it",
      CSUGGEST_FLAG, &dry_run, NULL, CSUGGEST_COMPLETE_NONE, NULL, NULL, 0 },
    { 0, "tag", "TAG", "Image tag to deploy",
      CSUGGEST_STRING, &tag, NULL, CSUGGEST_COMPLETE_CUSTOM, complete_tag,
      NULL, 0 },
    { 0, "manifest", "FILE", "Manifest file",
      CSUGGEST_PATH, &manifest, NULL, CSUGGEST_COMPLETE_FILE, NULL, NULL, 0 },
};

static const csuggest_cmd prod_cmd = {
    .name = "prod",
    .help = "Deploy to production",
    .description = NULL,
    .options = prod_options,
    .option_count = 4,
    .subcommands = NULL,
    .subcommand_count = 0,
    .handler = run_prod,
    .ctx = NULL,
    .flags = 0,
};

static const csuggest_cmd staging_cmd = {
    .name = "staging",
    .help = "Deploy to staging",
    .description = NULL,
    .options = NULL,
    .option_count = 0,
    .subcommands = NULL,
    .subcommand_count = 0,
    .handler = run_staging,
    .ctx = NULL,
    .flags = 0,
};

/* Filled in main(): MSVC in C mode rejects struct values in a static
   initializer (C2099), so the table cannot be initialized here. */
static csuggest_cmd root_subcommands[2];

static const csuggest_cmd root_cmd = {
    .name = "deploy",
    .help = "Deploy the service",
    .description = "Builds the image and rolls it out.",
    .options = global_options,
    .option_count = 2,
    .subcommands = root_subcommands,
    .subcommand_count = 2,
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

    /* The subcommand table is filled here, not in a static initializer:
       struct values are not constant expressions in C (MSVC C2099). */
    root_subcommands[0] = prod_cmd;
    root_subcommands[1] = staging_cmd;

    /* 1. Dynamic completion: the shell runs `deploy __complete ...`. */
    rc = csuggest_handle_complete(&root_cmd, argc, argv, stdout);
    if (rc != 0)
        return rc < 0 ? 2 : 0;

    /* 2. Static script: `deploy completion bash|zsh|fish|powershell`. */
    if (argc >= 2 && strcmp(argv[1], "completion") == 0) {
        if (argc < 3) {
            fprintf(stderr,
                    "deploy: error: completion requires a shell argument "
                    "(bash, zsh, fish, powershell)\n");
            return 2;
        }
        rc = csuggest_emit_completion(&root_cmd, argv[2], stdout);
        if (rc < 0) {
            int i;
            fprintf(stderr, "deploy: error: unknown shell '%s' (supported:",
                    argv[2]);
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
        fprintf(stderr, "deploy: error: out of memory\n");
        return 2;
    }

    /* 3. Layered config: defaults < file < env < CLI. Missing file is fine. */
    cfg = getenv("DEPLOY_CONFIG");
    if (csuggest_load_file(st, cfg ? cfg : "deploy.conf") != CSUGGEST_OK) {
        csuggest_print_error(st, stderr);
        ret = 2;
        goto done;
    }
    if (csuggest_load_env(st, "DEPLOY") != CSUGGEST_OK) {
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
