extern "C" {
#include <csuggest.h>
}

#include <gtest/gtest.h>

#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>

namespace {

int g_verbose = 0;
const char *g_region = "us";
int g_dry = 0;
const char *g_tag = nullptr;
const char *g_manifest = nullptr;
int g_secret = 0;

const char *g_region_choices[] = { "us", "eu", "asia", nullptr };
const char *g_known_tags[] = { "v1.4.0", "v1.4.1", "v1.5.0-rc1", nullptr };

int complete_tag(void *ctx, const char *prefix, csuggest_candidate *out,
                 int cap) {
    (void)ctx;
    size_t plen = std::strlen(prefix);
    int n = 0;
    for (int i = 0; g_known_tags[i] && n < cap; i++) {
        if (std::strncmp(g_known_tags[i], prefix, plen) == 0) {
            std::snprintf(out[n].text, sizeof(out[n].text), "%s",
                          g_known_tags[i]);
            out[n].description = "image tag";
            n++;
        }
    }
    return n;
}

const csuggest_option g_global_opts[] = {
    { 'v', "verbose", nullptr, "Verbose output", CSUGGEST_FLAG, &g_verbose,
      nullptr, CSUGGEST_COMPLETE_NONE, nullptr, nullptr, 0 },
};

const csuggest_option g_prod_opts[] = {
    { 'r', "region", "REGION", "Target region", CSUGGEST_CHOICE, &g_region,
      g_region_choices, CSUGGEST_COMPLETE_CHOICE, nullptr, nullptr, 0 },
    { 0, "dry-run", nullptr, "Print the plan without applying it",
      CSUGGEST_FLAG, &g_dry, nullptr, CSUGGEST_COMPLETE_NONE, nullptr,
      nullptr, 0 },
    { 0, "tag", "TAG", "Image tag to deploy", CSUGGEST_STRING, &g_tag,
      nullptr, CSUGGEST_COMPLETE_CUSTOM, complete_tag, nullptr, 0 },
    { 0, "manifest", "FILE", "Manifest file", CSUGGEST_PATH, &g_manifest,
      nullptr, CSUGGEST_COMPLETE_FILE, nullptr, nullptr, 0 },
    { 0, "secret", nullptr, "Secret", CSUGGEST_FLAG, &g_secret, nullptr,
      CSUGGEST_COMPLETE_NONE, nullptr, nullptr, CSUGGEST_OPT_HIDDEN },
};

const csuggest_cmd g_prod_cmd = {
    "prod", "Deploy to production", nullptr,
    g_prod_opts, 5, nullptr, 0, nullptr, nullptr, 0,
};

const csuggest_cmd g_staging_cmd = {
    "staging", "Deploy to staging", nullptr,
    nullptr, 0, nullptr, 0, nullptr, nullptr, 0,
};

const csuggest_cmd g_hidden_cmd = {
    "hidden", "Hidden command", nullptr,
    nullptr, 0, nullptr, 0, nullptr, nullptr, CSUGGEST_CMD_HIDDEN,
};

const csuggest_cmd g_subcommands[] = {
    g_prod_cmd,
    g_staging_cmd,
    g_hidden_cmd,
};

const csuggest_cmd g_root_cmd = {
    "tool",
    "Test tool",
    nullptr,
    g_global_opts, 1,
    g_subcommands, 3,
    nullptr, nullptr, 0,
};

std::string read_all(FILE *fp) {
    std::string s;
    char buf[1024];
    size_t n;
    rewind(fp);
    while ((n = std::fread(buf, 1, sizeof(buf), fp)) > 0)
        s.append(buf, n);
    return s;
}

int complete(const std::vector<const char *> &words, const char *current,
             csuggest_candidate *out, int cap) {
    std::vector<char *> w;
    for (const char *s : words)
        w.push_back(const_cast<char *>(s));
    return csuggest_complete(&g_root_cmd, w.data(),
                             static_cast<int>(w.size()), current, out, cap);
}

std::set<std::string> texts(csuggest_candidate *out, int n) {
    std::set<std::string> s;
    for (int i = 0; i < n; i++)
        s.insert(out[i].text);
    return s;
}

std::string emit_root(const csuggest_cmd *root, const char *shell) {
    FILE *fp = tmpfile();
    if (!fp)
        return "";
    int rc = csuggest_emit_completion(root, shell, fp);
    std::string out = read_all(fp);
    fclose(fp);
    /* Emitters return bytes written (>= 0) on success, negative on error. */
    if (rc < 0)
        return "<error>";
    return out;
}

std::string emit(const char *shell) {
    return emit_root(&g_root_cmd, shell);
}

TEST(Completion, Subcommands) {
    csuggest_candidate out[16];
    int n = complete({}, "", out, 16);
    ASSERT_EQ(n, 2);
    std::set<std::string> t = texts(out, n);
    EXPECT_TRUE(t.count("prod"));
    EXPECT_TRUE(t.count("staging"));
    EXPECT_FALSE(t.count("hidden"));
    EXPECT_STREQ(out[0].description, "Deploy to production");
}

TEST(Completion, SubcommandPrefix) {
    csuggest_candidate out[16];
    int n = complete({}, "p", out, 16);
    ASSERT_EQ(n, 1);
    EXPECT_STREQ(out[0].text, "prod");
}

TEST(Completion, SubcommandPrefixNoMatch) {
    csuggest_candidate out[16];
    EXPECT_EQ(complete({}, "z", out, 16), 0);
}

TEST(Completion, FlagsAfterDashDash) {
    csuggest_candidate out[16];
    /* current "--": only long options match the prefix. */
    int n = complete({ "prod" }, "--", out, 16);
    ASSERT_EQ(n, 6);
    std::set<std::string> t = texts(out, n);
    EXPECT_TRUE(t.count("--region"));
    EXPECT_TRUE(t.count("--dry-run"));
    EXPECT_TRUE(t.count("--tag"));
    EXPECT_TRUE(t.count("--manifest"));
    EXPECT_TRUE(t.count("--verbose"));
    EXPECT_TRUE(t.count("--help"));
    EXPECT_FALSE(t.count("-r"));
    EXPECT_FALSE(t.count("-v"));
    EXPECT_FALSE(t.count("-h"));
    EXPECT_FALSE(t.count("--secret"));
}

TEST(Completion, FlagsBareDash) {
    csuggest_candidate out[16];
    int n = complete({ "prod" }, "-", out, 16);
    ASSERT_EQ(n, 9);
    std::set<std::string> t = texts(out, n);
    EXPECT_TRUE(t.count("--region"));
    EXPECT_TRUE(t.count("-r"));
}

TEST(Completion, Choices) {
    csuggest_candidate out[16];
    int n = complete({ "prod", "--region" }, "", out, 16);
    ASSERT_EQ(n, 3);
    std::set<std::string> t = texts(out, n);
    EXPECT_TRUE(t.count("us"));
    EXPECT_TRUE(t.count("eu"));
    EXPECT_TRUE(t.count("asia"));
    EXPECT_STREQ(out[0].description, "Target region");
}

TEST(Completion, ChoicesPrefix) {
    csuggest_candidate out[16];
    int n = complete({ "prod", "--region" }, "e", out, 16);
    ASSERT_EQ(n, 1);
    EXPECT_STREQ(out[0].text, "eu");
}

TEST(Completion, ChoicesAfterEquals) {
    csuggest_candidate out[16];
    int n = complete({ "prod" }, "--region=e", out, 16);
    ASSERT_EQ(n, 1);
    EXPECT_STREQ(out[0].text, "eu");
}

TEST(Completion, ChoicesShortAttached) {
    csuggest_candidate out[16];
    int n = complete({ "prod" }, "-re", out, 16);
    ASSERT_EQ(n, 1);
    EXPECT_STREQ(out[0].text, "eu");
}

TEST(Completion, CustomCompleter) {
    csuggest_candidate out[16];
    int n = complete({ "prod", "--tag" }, "", out, 16);
    ASSERT_EQ(n, 3);
    std::set<std::string> t = texts(out, n);
    EXPECT_TRUE(t.count("v1.4.0"));
    EXPECT_TRUE(t.count("v1.4.1"));
    EXPECT_TRUE(t.count("v1.5.0-rc1"));
    EXPECT_STREQ(out[0].description, "image tag");
}

TEST(Completion, CustomCompleterPrefix) {
    csuggest_candidate out[16];
    int n = complete({ "prod", "--tag" }, "v1.4", out, 16);
    ASSERT_EQ(n, 2);
    EXPECT_STREQ(out[0].text, "v1.4.0");
    EXPECT_STREQ(out[1].text, "v1.4.1");
}

TEST(Completion, FileKindReturnsNone) {
    csuggest_candidate out[16];
    EXPECT_EQ(complete({ "prod", "--manifest" }, "", out, 16), 0);
}

TEST(Completion, HiddenOptionExcluded) {
    csuggest_candidate out[16];
    EXPECT_EQ(complete({ "prod" }, "--s", out, 16), 0);
}

TEST(Completion, ValueAfterEqualsUnknownOption) {
    csuggest_candidate out[16];
    EXPECT_EQ(complete({ "prod" }, "--nope=x", out, 16), 0);
}

TEST(Completion, AfterDoubleDash) {
    csuggest_candidate out[16];
    EXPECT_EQ(complete({ "prod", "--" }, "", out, 16), 0);
}

TEST(Completion, PositionalsIgnoredInWalk) {
    csuggest_candidate out[16];
    int n = complete({ "prod", "file.txt", "--region" }, "", out, 16);
    ASSERT_EQ(n, 3);
    EXPECT_STREQ(out[0].text, "us");
}

TEST(Completion, GlobalFlagConsumed) {
    csuggest_candidate out[16];
    EXPECT_EQ(complete({ "prod", "--verbose" }, "", out, 16), 0);
}

TEST(Completion, NospaceFillsCap) {
    csuggest_candidate out[1];
    int rc = complete({ "prod", "--region" }, "", out, 1);
    EXPECT_EQ(rc, CSUGGEST_ERR_NOSPACE);
    EXPECT_STREQ(out[0].text, "us");
}

TEST(Completion, HandleCompleteChoices) {
    FILE *fp = tmpfile();
    ASSERT_NE(fp, nullptr);
    char *argv[] = { const_cast<char *>("tool"),
                     const_cast<char *>("__complete"),
                     const_cast<char *>("prod"),
                     const_cast<char *>("--region"),
                     const_cast<char *>("") };
    int rc = csuggest_handle_complete(&g_root_cmd, 5, argv, fp);
    EXPECT_EQ(rc, 1);
    std::string out = read_all(fp);
    fclose(fp);
    EXPECT_NE(out.find("us\tTarget region"), std::string::npos);
    EXPECT_NE(out.find("eu\tTarget region"), std::string::npos);
    EXPECT_NE(out.find("asia\tTarget region"), std::string::npos);
}

TEST(Completion, HandleCompleteSubcommands) {
    FILE *fp = tmpfile();
    ASSERT_NE(fp, nullptr);
    char *argv[] = { const_cast<char *>("tool"),
                     const_cast<char *>("__complete") };
    int rc = csuggest_handle_complete(&g_root_cmd, 2, argv, fp);
    EXPECT_EQ(rc, 1);
    std::string out = read_all(fp);
    fclose(fp);
    EXPECT_NE(out.find("prod\tDeploy to production"), std::string::npos);
    EXPECT_NE(out.find("staging\tDeploy to staging"), std::string::npos);
}

TEST(Completion, HandleCompleteCustom) {
    FILE *fp = tmpfile();
    ASSERT_NE(fp, nullptr);
    char *argv[] = { const_cast<char *>("tool"),
                     const_cast<char *>("__complete"),
                     const_cast<char *>("prod"),
                     const_cast<char *>("--tag"),
                     const_cast<char *>("v1.4") };
    int rc = csuggest_handle_complete(&g_root_cmd, 5, argv, fp);
    EXPECT_EQ(rc, 1);
    std::string out = read_all(fp);
    fclose(fp);
    EXPECT_NE(out.find("v1.4.0\timage tag"), std::string::npos);
    EXPECT_NE(out.find("v1.4.1\timage tag"), std::string::npos);
}

TEST(Completion, HandleCompleteNotARequest) {
    FILE *fp = tmpfile();
    ASSERT_NE(fp, nullptr);
    char *argv[] = { const_cast<char *>("tool"),
                     const_cast<char *>("--help") };
    EXPECT_EQ(csuggest_handle_complete(&g_root_cmd, 2, argv, fp), 0);
    fclose(fp);
}

TEST(Completion, EmitterBash) {
    std::string out = emit("bash");
    EXPECT_NE(out.find("complete -F _tool tool"), std::string::npos);
    EXPECT_NE(out.find("__complete"), std::string::npos);
    EXPECT_NE(out.find("_tool()"), std::string::npos);
}

TEST(Completion, EmitterFish) {
    std::string out = emit("fish");
    EXPECT_NE(out.find("complete -c tool"), std::string::npos);
    EXPECT_NE(out.find("us eu asia"), std::string::npos);
    EXPECT_NE(out.find("__complete prod --tag"), std::string::npos);
}

TEST(Completion, EmitterZsh) {
    std::string out = emit("zsh");
    EXPECT_NE(out.find("#compdef tool"), std::string::npos);
    EXPECT_NE(out.find("_arguments"), std::string::npos);
    EXPECT_NE(out.find("(us eu asia)"), std::string::npos);
    EXPECT_NE(out.find("_tool_prod_tag"), std::string::npos);
    /* Regression: the script must register the function, not call it at
     * load time (a trailing `_tool "$@"` runs completion with CURRENT and
     * words unset). */
    EXPECT_NE(out.find("compdef _tool tool"), std::string::npos);
    EXPECT_EQ(out.find("_tool \"$@\""), std::string::npos);
}

TEST(Completion, EmitterPowershell) {
    std::string out = emit("powershell");
    EXPECT_NE(out.find("Register-ArgumentCompleter"), std::string::npos);
    EXPECT_NE(out.find("__complete"), std::string::npos);
    EXPECT_NE(out.find("-CommandName 'tool'"), std::string::npos);
}

TEST(Completion, EmitterUnknownShell) {
    FILE *fp = tmpfile();
    ASSERT_NE(fp, nullptr);
    EXPECT_EQ(csuggest_emit_completion(&g_root_cmd, "tcsh", fp),
              CSUGGEST_ERR_INVALID);
    fclose(fp);
}

/* A value option with a short name must be recognized in its short form
 * by the zsh subcommand scan: `tool -c 5 run <TAB>` has to dispatch to
 * run, just like `tool --count 5 run <TAB>`. */
TEST(Completion, ZshCaseListsShortForm) {
    static long count = 0;
    static int verbose = 0;
    static const csuggest_option root_opts[] = {
        { 'c', "count", "N", "Count", CSUGGEST_INT, &count, nullptr,
          CSUGGEST_COMPLETE_NONE, nullptr, nullptr, 0 },
        { 'v', "verbose", nullptr, "Verbose", CSUGGEST_FLAG, &verbose,
          nullptr, CSUGGEST_COMPLETE_NONE, nullptr, nullptr, 0 },
    };
    static const csuggest_cmd run_cmd = {
        "run", "Run it", nullptr, nullptr, 0, nullptr, 0, nullptr, nullptr,
        0,
    };
    static const csuggest_cmd subs[] = { run_cmd };
    static const csuggest_cmd root = {
        "tool", "Tool", nullptr, root_opts, 2, subs, 1, nullptr, nullptr, 0,
    };
    std::string out = emit_root(&root, "zsh");
    EXPECT_NE(out.find("--count|-c)"), std::string::npos);
    /* The _arguments specs are unchanged: both forms listed separately. */
    EXPECT_NE(out.find("'-c+"), std::string::npos);
    EXPECT_NE(out.find("'--count="), std::string::npos);
}

/* Choices are data, not identifiers: a space, quote, or paren in a
 * choice must be escaped, or the generated zsh script is a syntax
 * error. */
TEST(Completion, ZshChoicesEscaped) {
    static const char *mode = "fast";
    static const char *weird_choices[] = {
        "a b", "o'clock", "x)y", "with:colon", "back\\slash", nullptr,
    };
    static const csuggest_option run_opts[] = {
        { 0, "mode", "MODE", "Mode", CSUGGEST_CHOICE, &mode, weird_choices,
          CSUGGEST_COMPLETE_CHOICE, nullptr, nullptr, 0 },
    };
    static const csuggest_cmd run_cmd = {
        "run", "Run it", nullptr, run_opts, 1, nullptr, 0, nullptr, nullptr,
        0,
    };
    static const csuggest_cmd subs[] = { run_cmd };
    static const csuggest_cmd root = {
        "tool", "Tool", nullptr, nullptr, 0, subs, 1, nullptr, nullptr, 0,
    };
    std::string out = emit_root(&root, "zsh");
    EXPECT_NE(out.find("(a\\ b o'\\''clock x\\)y with\\:colon "
                       "back\\\\slash)"),
              std::string::npos);
}

/* Choices are data, not identifiers: a space or quote in a choice must
 * be escaped, or the generated fish script splits it into two candidates
 * or breaks the quoting. */
TEST(Completion, FishChoicesEscaped) {
    static const char *mode = "fast";
    static const char *weird_choices[] = {
        "a b", "o'clock", "x)y", "with:colon", "back\\slash", nullptr,
    };
    static const csuggest_option run_opts[] = {
        { 0, "mode", "MODE", "Mode", CSUGGEST_CHOICE, &mode, weird_choices,
          CSUGGEST_COMPLETE_CHOICE, nullptr, nullptr, 0 },
    };
    static const csuggest_cmd run_cmd = {
        "run", "Run it", nullptr, run_opts, 1, nullptr, 0, nullptr, nullptr,
        0,
    };
    static const csuggest_cmd subs[] = { run_cmd };
    static const csuggest_cmd root = {
        "tool", "Tool", nullptr, nullptr, 0, subs, 1, nullptr, nullptr, 0,
    };
    std::string out = emit_root(&root, "fish");
    EXPECT_NE(out.find("-a \"a\\\\ b o\\\\'clock x\\\\)y with:colon "
                       "back\\\\\\\\slash\""),
              std::string::npos);
}

/* A multi-word subcommand description in the fish -a list must be a
 * real description, not bogus candidates: the -a argument is
 * double-quoted, the separator is a literal `\t`, and spaces are
 * escaped (a real tab byte is just an item separator, so the old
 * format offered "to" and "production" as candidates). */
TEST(Completion, FishSubcommandHelpEscaped) {
    std::string out = emit("fish");
    EXPECT_NE(out.find("prod\\tDeploy\\\\ to\\\\ production"),
              std::string::npos);
    EXPECT_NE(out.find("staging\\tDeploy\\\\ to\\\\ staging"),
              std::string::npos);
}

/* A value-taking option requires its parameter: without -r, fish only
 * offers the -a list attached (--opt=value) and completes the next word
 * with files instead. Flags take no -r. */
TEST(Completion, FishValueOptionRequiresParameter) {
    std::string out = emit("fish");
    EXPECT_NE(out.find("-l region -r -a \"us eu asia\""), std::string::npos);
    EXPECT_NE(out.find("-l tag -r -a '(tool __complete prod --tag"),
              std::string::npos);
    EXPECT_NE(out.find("-l manifest -r -d 'Manifest file'"),
              std::string::npos);
    EXPECT_NE(out.find("-l dry-run -d 'Print the plan without applying it'"),
              std::string::npos);
}

TEST(Completion, ShellEnumeration) {
    EXPECT_EQ(csuggest_completion_shell_count(), 4);
    EXPECT_STREQ(csuggest_completion_shell_name(0), "bash");
    EXPECT_STREQ(csuggest_completion_shell_name(1), "zsh");
    EXPECT_STREQ(csuggest_completion_shell_name(2), "fish");
    EXPECT_STREQ(csuggest_completion_shell_name(3), "powershell");
    /* Each doc names its shell's mechanism. */
    ASSERT_NE(csuggest_completion_shell_doc(0), nullptr);
    EXPECT_NE(std::strstr(csuggest_completion_shell_doc(0), "__complete"),
              nullptr);
    ASSERT_NE(csuggest_completion_shell_doc(1), nullptr);
    EXPECT_NE(std::strstr(csuggest_completion_shell_doc(1), "_arguments"),
              nullptr);
    ASSERT_NE(csuggest_completion_shell_doc(2), nullptr);
    EXPECT_NE(std::strstr(csuggest_completion_shell_doc(2), "complete -c"),
              nullptr);
    ASSERT_NE(csuggest_completion_shell_doc(3), nullptr);
    EXPECT_NE(std::strstr(csuggest_completion_shell_doc(3),
                          "Register-ArgumentCompleter"),
              nullptr);
    EXPECT_EQ(csuggest_completion_shell_name(-1), nullptr);
    EXPECT_EQ(csuggest_completion_shell_name(4), nullptr);
    EXPECT_EQ(csuggest_completion_shell_doc(-1), nullptr);
    EXPECT_EQ(csuggest_completion_shell_doc(4), nullptr);
}

}  // namespace
