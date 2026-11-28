extern "C" {
#include <csuggest.h>
}

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

namespace {

int g_verbose = 0;
int g_force = 0;
long g_count = 0;
double g_ratio = 0.0;
const char *g_mode = "fast";
const char *g_outfile = nullptr;
const char *g_input = nullptr;
const char *g_dir = nullptr;
const char *g_tag_items[8];
csuggest_str_list g_tags = { g_tag_items, 0, 8 };
const char *g_req = nullptr;
int g_secret = 0;
int g_run_called = 0;
int g_run_argc = 0;
const char *g_run_argv0 = nullptr;
int g_empty_called = 0;

const char *g_mode_choices[] = { "fast", "slow", nullptr };

int run_handler(void *ctx, const csuggest_cmd *cmd, int argc, char **argv) {
    (void)ctx;
    (void)cmd;
    g_run_called = 1;
    g_run_argc = argc;
    g_run_argv0 = argc > 0 ? argv[0] : nullptr;
    return 0;
}

int empty_handler(void *ctx, const csuggest_cmd *cmd, int argc,
                  char **argv) {
    (void)ctx;
    (void)cmd;
    (void)argc;
    (void)argv;
    g_empty_called = 1;
    return 0;
}

const csuggest_option g_global_opts[] = {
    { 'v', "verbose", nullptr, "Verbose output", CSUGGEST_FLAG, &g_verbose,
      nullptr, CSUGGEST_COMPLETE_NONE, nullptr, nullptr, 0 },
    { 'f', "force", nullptr, "Force", CSUGGEST_FLAG, &g_force, nullptr,
      CSUGGEST_COMPLETE_NONE, nullptr, nullptr, 0 },
    { 'c', "count", "N", "Count", CSUGGEST_INT, &g_count, nullptr,
      CSUGGEST_COMPLETE_NONE, nullptr, nullptr, 0 },
    { 0, "ratio", "X", "Ratio", CSUGGEST_DOUBLE, &g_ratio, nullptr,
      CSUGGEST_COMPLETE_NONE, nullptr, nullptr, 0 },
    { 0, "mode", "MODE", "Mode", CSUGGEST_CHOICE, &g_mode, g_mode_choices,
      CSUGGEST_COMPLETE_CHOICE, nullptr, nullptr, 0 },
};

const csuggest_option g_run_opts[] = {
    { 'o', "output", "FILE", "Output file", CSUGGEST_STRING, &g_outfile,
      nullptr, CSUGGEST_COMPLETE_NONE, nullptr, nullptr, 0 },
    { 'i', "input", "FILE", "Input file", CSUGGEST_PATH, &g_input, nullptr,
      CSUGGEST_COMPLETE_FILE, nullptr, nullptr, 0 },
    { 'd', "dir", "DIR", "Directory", CSUGGEST_DIR, &g_dir, nullptr,
      CSUGGEST_COMPLETE_DIR, nullptr, nullptr, 0 },
    { 't', "tag", "TAG", "Tag", CSUGGEST_MULTI, &g_tags, nullptr,
      CSUGGEST_COMPLETE_NONE, nullptr, nullptr, 0 },
    { 0, "req", "VAL", "Required", CSUGGEST_STRING, &g_req, nullptr,
      CSUGGEST_COMPLETE_NONE, nullptr, nullptr, CSUGGEST_OPT_REQUIRED },
    { 0, "secret", nullptr, "Secret", CSUGGEST_FLAG, &g_secret, nullptr,
      CSUGGEST_COMPLETE_NONE, nullptr, nullptr, CSUGGEST_OPT_HIDDEN },
};

const csuggest_cmd g_run_cmd = {
    "run", "Run the thing", nullptr,
    g_run_opts, 6, nullptr, 0, run_handler, nullptr, 0,
};

const csuggest_cmd g_empty_cmd = {
    "empty", "Empty command", nullptr,
    nullptr, 0, nullptr, 0, empty_handler, nullptr, 0,
};

const csuggest_cmd g_hidden_cmd = {
    "hidden", "Hidden command", nullptr,
    nullptr, 0, nullptr, 0, nullptr, nullptr, CSUGGEST_CMD_HIDDEN,
};

const csuggest_cmd g_subcommands[] = {
    g_run_cmd,
    g_empty_cmd,
    g_hidden_cmd,
};

const csuggest_cmd g_root_cmd = {
    "tool",
    "Test tool",
    "A test tool.",
    g_global_opts, 5,
    g_subcommands, 3,
    nullptr, nullptr, 0,
};

class ParseTest : public ::testing::Test {
protected:
    void SetUp() override {
        g_verbose = 0;
        g_force = 0;
        g_count = 0;
        g_ratio = 0.0;
        g_mode = "fast";
        g_outfile = nullptr;
        g_input = nullptr;
        g_dir = nullptr;
        g_tags.count = 0;
        g_req = nullptr;
        g_secret = 0;
        g_run_called = 0;
        g_run_argc = 0;
        g_run_argv0 = nullptr;
        g_empty_called = 0;
        st_ = csuggest_state_new(&g_root_cmd, nullptr);
        ASSERT_NE(st_, nullptr);
    }

    void TearDown() override {
        csuggest_state_free(st_);
        st_ = nullptr;
    }

    int parse(const std::vector<const char *> &args) {
        std::vector<char *> argv;
        argv.push_back(const_cast<char *>("tool"));
        for (const char *a : args)
            argv.push_back(const_cast<char *>(a));
        return csuggest_parse(st_, static_cast<int>(argv.size()),
                              argv.data());
    }

    csuggest_state *st_ = nullptr;
};

TEST_F(ParseTest, FlagLong) {
    ASSERT_EQ(parse({ "--verbose" }), CSUGGEST_OK);
    EXPECT_EQ(g_verbose, 1);
}

TEST_F(ParseTest, FlagShort) {
    ASSERT_EQ(parse({ "-v" }), CSUGGEST_OK);
    EXPECT_EQ(g_verbose, 1);
}

TEST_F(ParseTest, FlagCombined) {
    ASSERT_EQ(parse({ "-vf" }), CSUGGEST_OK);
    EXPECT_EQ(g_verbose, 1);
    EXPECT_EQ(g_force, 1);
}

TEST_F(ParseTest, GlobalFlagAfterSubcommand) {
    ASSERT_EQ(parse({ "run", "--req", "x", "-v" }), CSUGGEST_OK);
    EXPECT_EQ(g_verbose, 1);
    EXPECT_EQ(csuggest_matched(st_), &g_subcommands[0]);
}

TEST_F(ParseTest, GlobalLongAfterSubcommand) {
    ASSERT_EQ(parse({ "run", "--req", "x", "--verbose" }), CSUGGEST_OK);
    EXPECT_EQ(g_verbose, 1);
}

TEST_F(ParseTest, GlobalFlagBeforeSubcommand) {
    ASSERT_EQ(parse({ "-v", "run", "--req", "x" }), CSUGGEST_OK);
    EXPECT_EQ(g_verbose, 1);
    EXPECT_EQ(csuggest_matched(st_), &g_subcommands[0]);
}

TEST_F(ParseTest, ShortValueAttached) {
    ASSERT_EQ(parse({ "-c42" }), CSUGGEST_OK);
    EXPECT_EQ(g_count, 42);
}

TEST_F(ParseTest, ShortValueSeparate) {
    ASSERT_EQ(parse({ "-c", "42" }), CSUGGEST_OK);
    EXPECT_EQ(g_count, 42);
}

TEST_F(ParseTest, LongValueEquals) {
    ASSERT_EQ(parse({ "--count=42" }), CSUGGEST_OK);
    EXPECT_EQ(g_count, 42);
}

TEST_F(ParseTest, LongValueSeparate) {
    ASSERT_EQ(parse({ "--count", "42" }), CSUGGEST_OK);
    EXPECT_EQ(g_count, 42);
}

TEST_F(ParseTest, DoubleValue) {
    ASSERT_EQ(parse({ "--ratio", "1.5" }), CSUGGEST_OK);
    EXPECT_DOUBLE_EQ(g_ratio, 1.5);
    ASSERT_EQ(parse({ "--ratio=2.25" }), CSUGGEST_OK);
    EXPECT_DOUBLE_EQ(g_ratio, 2.25);
}

TEST_F(ParseTest, NegativeNumberValue) {
    ASSERT_EQ(parse({ "--count", "-5" }), CSUGGEST_OK);
    EXPECT_EQ(g_count, -5);
}

TEST_F(ParseTest, RepeatedNonMultiLastWins) {
    ASSERT_EQ(parse({ "--count", "1", "--count", "2" }), CSUGGEST_OK);
    EXPECT_EQ(g_count, 2);
}

TEST_F(ParseTest, BadIntTrailingJunk) {
    EXPECT_EQ(parse({ "--count", "12x" }), CSUGGEST_ERR_INVALID);
    EXPECT_EQ(csuggest_error(st_), CSUGGEST_ERR_INVALID);
    EXPECT_EQ(csuggest_error_arg(st_), 2);
}

TEST_F(ParseTest, BadIntOverflow) {
    EXPECT_EQ(parse({ "--count", "9999999999999999999999" }),
              CSUGGEST_ERR_INVALID);
}

TEST_F(ParseTest, BadIntEmptyEquals) {
    EXPECT_EQ(parse({ "--count=" }), CSUGGEST_ERR_INVALID);
    EXPECT_EQ(csuggest_error_arg(st_), 1);
}

TEST_F(ParseTest, BadDouble) {
    EXPECT_EQ(parse({ "--ratio", "abc" }), CSUGGEST_ERR_INVALID);
}

/* strtol/strtod skip leading whitespace, but " 42" is not a clean value:
 * it must be rejected, like the trailing-space "42 " already is. */
TEST_F(ParseTest, BadIntLeadingSpace) {
    EXPECT_EQ(parse({ "--count", " 42" }), CSUGGEST_ERR_INVALID);
    EXPECT_EQ(parse({ "--count", "\t42" }), CSUGGEST_ERR_INVALID);
    EXPECT_EQ(parse({ "--count", "42 " }), CSUGGEST_ERR_INVALID);
}

TEST_F(ParseTest, BadDoubleLeadingSpace) {
    EXPECT_EQ(parse({ "--ratio", " 1.5" }), CSUGGEST_ERR_INVALID);
    EXPECT_EQ(parse({ "--ratio", "1.5 " }), CSUGGEST_ERR_INVALID);
}

/* strtod accepts "nan"/"inf" and hex floats ("0x1p4"); a DOUBLE option
 * takes a finite decimal number, so all of those are invalid. */
TEST_F(ParseTest, BadDoubleNanInf) {
    EXPECT_EQ(parse({ "--ratio", "nan" }), CSUGGEST_ERR_INVALID);
    EXPECT_EQ(parse({ "--ratio", "NaN" }), CSUGGEST_ERR_INVALID);
    EXPECT_EQ(parse({ "--ratio", "inf" }), CSUGGEST_ERR_INVALID);
    EXPECT_EQ(parse({ "--ratio", "-inf" }), CSUGGEST_ERR_INVALID);
    EXPECT_EQ(parse({ "--ratio", "infinity" }), CSUGGEST_ERR_INVALID);
}

TEST_F(ParseTest, BadDoubleHexFloat) {
    EXPECT_EQ(parse({ "--ratio", "0x1p4" }), CSUGGEST_ERR_INVALID);
    EXPECT_EQ(parse({ "--ratio", "0X1P4" }), CSUGGEST_ERR_INVALID);
    EXPECT_EQ(parse({ "--ratio", "-0x1p4" }), CSUGGEST_ERR_INVALID);
}

TEST_F(ParseTest, BadChoice) {
    EXPECT_EQ(parse({ "--mode", "bogus" }), CSUGGEST_ERR_INVALID);
    EXPECT_EQ(csuggest_error_arg(st_), 2);
}

TEST_F(ParseTest, ChoiceOk) {
    ASSERT_EQ(parse({ "--mode", "slow" }), CSUGGEST_OK);
    EXPECT_STREQ(g_mode, "slow");
}

TEST_F(ParseTest, DirValue) {
    ASSERT_EQ(parse({ "run", "--req", "x", "--dir", "/tmp" }), CSUGGEST_OK);
    ASSERT_NE(g_dir, nullptr);
    EXPECT_STREQ(g_dir, "/tmp");
}

TEST_F(ParseTest, DirValueEquals) {
    ASSERT_EQ(parse({ "run", "--req", "x", "--dir=/var" }), CSUGGEST_OK);
    ASSERT_NE(g_dir, nullptr);
    EXPECT_STREQ(g_dir, "/var");
}

TEST_F(ParseTest, DirValueShortAttached) {
    ASSERT_EQ(parse({ "run", "--req", "x", "-d/home" }), CSUGGEST_OK);
    ASSERT_NE(g_dir, nullptr);
    EXPECT_STREQ(g_dir, "/home");
}

/* A type outside the dispatch table is rejected, not stored as a string. */
TEST(ParseBogusType, InvalidTypeRejected) {
    static int dest = 0;
    static const csuggest_option opts[] = {
        { 0, "bogus", "VAL", "Bogus", static_cast<csuggest_type>(99), &dest,
          nullptr, CSUGGEST_COMPLETE_NONE, nullptr, nullptr, 0 },
    };
    static const csuggest_cmd root = {
        "tool", "Tool", nullptr, opts, 1, nullptr, 0, nullptr, nullptr, 0,
    };
    csuggest_state *st = csuggest_state_new(&root, nullptr);
    ASSERT_NE(st, nullptr);
    char *argv[] = { const_cast<char *>("tool"),
                     const_cast<char *>("--bogus"),
                     const_cast<char *>("x") };
    EXPECT_EQ(csuggest_parse(st, 3, argv), CSUGGEST_ERR_INVALID);
    csuggest_state_free(st);
}

/* A required option on a command deeper than the old 64-command path cap
 * must still be enforced. The chain is built bottom-up so each copy
 * carries the next link. */
TEST(ParseDeepTree, RequiredPastDepthCap) {
    static const char *req_val = nullptr;
    static char names[72][8];
    static csuggest_cmd cmds[72];
    static csuggest_cmd subs[72][1];
    static csuggest_cmd root_subs[1];
    static const csuggest_option leaf_opts[] = {
        { 0, "req", "VAL", "Required", CSUGGEST_STRING, &req_val, nullptr,
          CSUGGEST_COMPLETE_NONE, nullptr, nullptr, CSUGGEST_OPT_REQUIRED },
    };
    csuggest_cmd root = { "tool", "Tool", nullptr, nullptr, 0,
                          root_subs, 1, nullptr, nullptr, 0 };
    int i;
    for (i = 0; i < 72; i++) {
        std::snprintf(names[i], sizeof(names[i]), "c%02d", i);
        cmds[i] = csuggest_cmd{ names[i], "node", nullptr, nullptr, 0,
                                nullptr, 0, nullptr, nullptr, 0 };
    }
    cmds[71].options = leaf_opts;
    cmds[71].option_count = 1;
    for (i = 70; i >= 0; i--) {
        cmds[i].subcommands = subs[i];
        cmds[i].subcommand_count = 1;
        subs[i][0] = cmds[i + 1];
    }
    root_subs[0] = cmds[0];

    req_val = nullptr;
    {
        csuggest_state *st = csuggest_state_new(&root, nullptr);
        ASSERT_NE(st, nullptr);
        std::vector<char *> argv;
        argv.push_back(const_cast<char *>("tool"));
        for (i = 0; i < 72; i++)
            argv.push_back(names[i]);
        EXPECT_EQ(csuggest_parse(st, static_cast<int>(argv.size()),
                                 argv.data()),
                  CSUGGEST_ERR_MISSING);
        EXPECT_EQ(csuggest_error(st), CSUGGEST_ERR_MISSING);
        csuggest_state_free(st);
    }
    {
        csuggest_state *st = csuggest_state_new(&root, nullptr);
        ASSERT_NE(st, nullptr);
        std::vector<char *> argv;
        argv.push_back(const_cast<char *>("tool"));
        for (i = 0; i < 72; i++)
            argv.push_back(names[i]);
        argv.push_back(const_cast<char *>("--req"));
        argv.push_back(const_cast<char *>("deep"));
        ASSERT_EQ(csuggest_parse(st, static_cast<int>(argv.size()),
                                 argv.data()),
                  CSUGGEST_OK);
        EXPECT_STREQ(req_val, "deep");
        csuggest_state_free(st);
    }
}

TEST_F(ParseTest, EmptyStringValueOk) {
    ASSERT_EQ(parse({ "run", "--req", "x", "-o", "" }), CSUGGEST_OK);
    ASSERT_NE(g_outfile, nullptr);
    EXPECT_STREQ(g_outfile, "");
}

TEST_F(ParseTest, UnknownLong) {
    EXPECT_EQ(parse({ "--nope" }), CSUGGEST_ERR_UNKNOWN);
    EXPECT_EQ(csuggest_error(st_), CSUGGEST_ERR_UNKNOWN);
    EXPECT_EQ(csuggest_error_arg(st_), 1);
    ASSERT_NE(csuggest_error_token(st_), nullptr);
    EXPECT_STREQ(csuggest_error_token(st_), "--nope");
}

TEST_F(ParseTest, UnknownShort) {
    EXPECT_EQ(parse({ "-z" }), CSUGGEST_ERR_UNKNOWN);
    EXPECT_EQ(csuggest_error_arg(st_), 1);
}

TEST_F(ParseTest, UnknownAfterSubcommand) {
    EXPECT_EQ(parse({ "run", "--nope" }), CSUGGEST_ERR_UNKNOWN);
    EXPECT_EQ(csuggest_error_arg(st_), 2);
}

TEST_F(ParseTest, UnknownSubcommandErrors) {
    EXPECT_EQ(parse({ "frobnicate" }), CSUGGEST_ERR_UNKNOWN);
    EXPECT_EQ(csuggest_error(st_), CSUGGEST_ERR_UNKNOWN);
    EXPECT_EQ(csuggest_error_arg(st_), 1);
    ASSERT_NE(csuggest_error_token(st_), nullptr);
    EXPECT_STREQ(csuggest_error_token(st_), "frobnicate");
}

TEST_F(ParseTest, MissingValueLong) {
    EXPECT_EQ(parse({ "--count" }), CSUGGEST_ERR_MISSING);
    EXPECT_EQ(csuggest_error_arg(st_), 1);
}

TEST_F(ParseTest, MissingValueShort) {
    EXPECT_EQ(parse({ "-c" }), CSUGGEST_ERR_MISSING);
    EXPECT_EQ(csuggest_error_arg(st_), 1);
}

TEST_F(ParseTest, SubcommandDescend) {
    ASSERT_EQ(parse({ "run", "--req", "x" }), CSUGGEST_OK);
    EXPECT_EQ(csuggest_matched(st_), &g_subcommands[0]);
}

TEST_F(ParseTest, SubcommandOptionBeforeSubcommandFails) {
    EXPECT_EQ(parse({ "--output", "foo", "run" }), CSUGGEST_ERR_UNKNOWN);
}

TEST_F(ParseTest, PositionalsAfterDoubleDash) {
    ASSERT_EQ(parse({ "run", "--req", "x", "--", "foo", "bar" }),
              CSUGGEST_OK);
    EXPECT_EQ(csuggest_positional_count(st_), 2);
    EXPECT_STREQ(csuggest_positional(st_, 0), "foo");
    EXPECT_STREQ(csuggest_positional(st_, 1), "bar");
}

TEST_F(ParseTest, PositionalBare) {
    ASSERT_EQ(parse({ "run", "--req", "x", "file.txt" }), CSUGGEST_OK);
    EXPECT_EQ(csuggest_positional_count(st_), 1);
    EXPECT_STREQ(csuggest_positional(st_, 0), "file.txt");
}

TEST_F(ParseTest, SingleDashIsPositional) {
    ASSERT_EQ(parse({ "run", "--req", "x", "-" }), CSUGGEST_OK);
    EXPECT_EQ(csuggest_positional_count(st_), 1);
    EXPECT_STREQ(csuggest_positional(st_, 0), "-");
}

TEST_F(ParseTest, DoubleDashOnly) {
    ASSERT_EQ(parse({ "run", "--req", "x", "--" }), CSUGGEST_OK);
    EXPECT_EQ(csuggest_positional_count(st_), 0);
}

TEST_F(ParseTest, RequiredMissing) {
    EXPECT_EQ(parse({ "run" }), CSUGGEST_ERR_MISSING);
    EXPECT_EQ(csuggest_error_arg(st_), -1);
    ASSERT_NE(csuggest_error_token(st_), nullptr);
    EXPECT_STREQ(csuggest_error_token(st_), "req");
}

TEST_F(ParseTest, RequiredProvided) {
    ASSERT_EQ(parse({ "run", "--req", "v" }), CSUGGEST_OK);
    EXPECT_STREQ(g_req, "v");
}

/* A state parsed twice forgets the first parse's CLI layer: a required
 * option missing from the second argv is missing, and a MULTI option
 * starts fresh (the caller resets the list, as it owns it). */
TEST_F(ParseTest, ReparseForgetsCliLayer) {
    ASSERT_EQ(parse({ "run", "--req", "x", "-t", "a", "-t", "b" }),
              CSUGGEST_OK);
    EXPECT_EQ(g_tags.count, 2);
    EXPECT_EQ(parse({ "run" }), CSUGGEST_ERR_MISSING);
    EXPECT_EQ(csuggest_error(st_), CSUGGEST_ERR_MISSING);
    ASSERT_NE(csuggest_error_token(st_), nullptr);
    EXPECT_STREQ(csuggest_error_token(st_), "req");
    g_tags.count = 0;
    ASSERT_EQ(parse({ "run", "--req", "y", "-t", "c" }), CSUGGEST_OK);
    EXPECT_EQ(g_tags.count, 1);
    EXPECT_STREQ(g_tags.items[0], "c");
    EXPECT_STREQ(g_req, "y");
}

TEST_F(ParseTest, HelpLong) {
    EXPECT_EQ(parse({ "--help" }), CSUGGEST_HELP);
    EXPECT_EQ(csuggest_matched(st_), &g_root_cmd);
}

TEST_F(ParseTest, HelpShort) {
    EXPECT_EQ(parse({ "-h" }), CSUGGEST_HELP);
}

TEST_F(ParseTest, HelpSubcommand) {
    EXPECT_EQ(parse({ "run", "--help" }), CSUGGEST_HELP);
    EXPECT_EQ(csuggest_matched(st_), &g_subcommands[0]);
}

TEST_F(ParseTest, HelpCombined) {
    EXPECT_EQ(parse({ "-vh" }), CSUGGEST_HELP);
    EXPECT_EQ(g_verbose, 1);
}

TEST_F(ParseTest, MultiRepeat) {
    ASSERT_EQ(parse({ "run", "--req", "x", "-t", "a", "-t", "b", "--tag=c" }),
              CSUGGEST_OK);
    EXPECT_EQ(g_tags.count, 3);
    EXPECT_STREQ(g_tags.items[0], "a");
    EXPECT_STREQ(g_tags.items[1], "b");
    EXPECT_STREQ(g_tags.items[2], "c");
}

TEST_F(ParseTest, MultiOverflow) {
    EXPECT_EQ(parse({ "run", "--req", "x", "-t", "1", "-t", "2", "-t", "3",
                      "-t", "4", "-t", "5", "-t", "6", "-t", "7", "-t", "8",
                      "-t", "9" }),
              CSUGGEST_ERR_NOSPACE);
    EXPECT_EQ(csuggest_error_arg(st_), 21);
    EXPECT_EQ(g_tags.count, 8);
}

TEST_F(ParseTest, DispatchCallsHandler) {
    ASSERT_EQ(parse({ "run", "--req", "x", "a", "b" }), CSUGGEST_OK);
    EXPECT_EQ(csuggest_dispatch(st_), 0);
    EXPECT_EQ(g_run_called, 1);
    EXPECT_EQ(g_run_argc, 2);
    EXPECT_STREQ(g_run_argv0, "a");
}

TEST_F(ParseTest, DispatchNoHandler) {
    ASSERT_EQ(parse({}), CSUGGEST_OK);
    EXPECT_EQ(csuggest_dispatch(st_), CSUGGEST_ERR_NOHANDLER);
    EXPECT_EQ(csuggest_error(st_), CSUGGEST_ERR_NOHANDLER);
}

TEST_F(ParseTest, DispatchEmptyCommand) {
    ASSERT_EQ(parse({ "empty" }), CSUGGEST_OK);
    EXPECT_EQ(csuggest_dispatch(st_), 0);
    EXPECT_EQ(g_empty_called, 1);
}

TEST_F(ParseTest, HiddenCommandStillParses) {
    ASSERT_EQ(parse({ "hidden" }), CSUGGEST_OK);
    EXPECT_EQ(csuggest_matched(st_), &g_subcommands[2]);
    EXPECT_EQ(csuggest_dispatch(st_), CSUGGEST_ERR_NOHANDLER);
}

TEST_F(ParseTest, NoArgs) {
    ASSERT_EQ(parse({}), CSUGGEST_OK);
    EXPECT_EQ(csuggest_matched(st_), &g_root_cmd);
    EXPECT_EQ(csuggest_positional_count(st_), 0);
}

TEST_F(ParseTest, HelpText) {
    FILE *fp = tmpfile();
    ASSERT_NE(fp, nullptr);
    int n = csuggest_print_help(&g_root_cmd, &g_subcommands[0], fp);
    EXPECT_GT(n, 0);
    char buf[4096];
    rewind(fp);
    size_t got = fread(buf, 1, sizeof(buf) - 1, fp);
    buf[got] = '\0';
    fclose(fp);
    std::string out(buf, got);
    EXPECT_NE(out.find("Usage: tool run [options]"), std::string::npos);
    EXPECT_NE(out.find("-o, --output <FILE>"), std::string::npos);
    EXPECT_NE(out.find("--req <VAL>"), std::string::npos);
    EXPECT_EQ(out.find("--secret"), std::string::npos);
    EXPECT_NE(out.find("-h, --help"), std::string::npos);
    /* Root options are global: a subcommand's help lists them under
     * their own heading, after the command's own options. */
    size_t globals = out.find("Global options:");
    EXPECT_NE(globals, std::string::npos);
    EXPECT_LT(out.find("Options:"), globals);
    EXPECT_NE(out.find("--verbose", globals), std::string::npos);
    EXPECT_NE(out.find("--mode <MODE>", globals), std::string::npos);
    /* The built-in -h line is rendered once, not repeated in the
     * global section. */
    size_t help_count = 0;
    size_t pos = 0;
    while ((pos = out.find("-h, --help", pos)) != std::string::npos) {
        help_count++;
        pos += 10;
    }
    EXPECT_EQ(help_count, 1u);
}

TEST_F(ParseTest, RootHelpText) {
    FILE *fp = tmpfile();
    ASSERT_NE(fp, nullptr);
    ASSERT_GT(csuggest_print_help(&g_root_cmd, &g_root_cmd, fp), 0);
    char buf[4096];
    rewind(fp);
    size_t got = fread(buf, 1, sizeof(buf) - 1, fp);
    buf[got] = '\0';
    fclose(fp);
    std::string out(buf, got);
    EXPECT_NE(out.find("Usage: tool [options] <command>"), std::string::npos);
    EXPECT_NE(out.find("Commands:"), std::string::npos);
    EXPECT_NE(out.find("run"), std::string::npos);
    EXPECT_EQ(out.find("hidden"), std::string::npos);
    EXPECT_NE(out.find("--mode <MODE>"), std::string::npos);
    EXPECT_NE(out.find("(fast, slow)"), std::string::npos);
    EXPECT_NE(out.find("[default: fast]"), std::string::npos);
    /* The root's own help has no separate global section: its options
     * are already the Options section. */
    EXPECT_EQ(out.find("Global options:"), std::string::npos);
}

TEST_F(ParseTest, HelpGlobalSectionSkipsHiddenAndHonorsHideDefault) {
    long hidden_val = 0;
    long sentinel = -1;
    long shown = 7;
    const char *own = nullptr;
    const csuggest_option root_opts[] = {
        { 0, "internal", nullptr, "Internal", CSUGGEST_FLAG,
          &hidden_val, nullptr, CSUGGEST_COMPLETE_NONE, nullptr, nullptr,
          CSUGGEST_OPT_HIDDEN },
        { 0, "sentinel", "N", "Sentinel", CSUGGEST_INT,
          &sentinel, nullptr, CSUGGEST_COMPLETE_NONE, nullptr, nullptr,
          CSUGGEST_OPT_HIDE_DEFAULT },
        { 0, "shown", "N", "Shown", CSUGGEST_INT,
          &shown, nullptr, CSUGGEST_COMPLETE_NONE, nullptr, nullptr, 0 },
    };
    const csuggest_option sub_opts[] = {
        { 0, "own", "VAL", "Own option", CSUGGEST_STRING,
          &own, nullptr, CSUGGEST_COMPLETE_NONE, nullptr, nullptr, 0 },
    };
    const csuggest_cmd sub = {
        "sub", "Sub command", nullptr, sub_opts, 1, nullptr, 0,
        nullptr, nullptr, 0,
    };
    const csuggest_cmd subs[] = { sub };
    const csuggest_cmd root = {
        "tool", "Test tool", nullptr, root_opts, 3, subs, 1,
        nullptr, nullptr, 0,
    };
    FILE *fp = tmpfile();
    ASSERT_NE(fp, nullptr);
    ASSERT_GT(csuggest_print_help(&root, &subs[0], fp), 0);
    char buf[4096];
    rewind(fp);
    size_t got = fread(buf, 1, sizeof(buf) - 1, fp);
    buf[got] = '\0';
    fclose(fp);
    std::string out(buf, got);
    size_t globals = out.find("Global options:");
    EXPECT_NE(globals, std::string::npos);
    EXPECT_NE(out.find("--own <VAL>"), std::string::npos);
    EXPECT_LT(out.find("--own <VAL>"), globals);
    EXPECT_EQ(out.find("--internal"), std::string::npos);
    EXPECT_EQ(out.find("[default: -1]"), std::string::npos);
    EXPECT_NE(out.find("[default: 7]", globals), std::string::npos);
}

TEST_F(ParseTest, HelpNoGlobalSectionWhenRootHasNoOptions) {
    const char *own = nullptr;
    const csuggest_option sub_opts[] = {
        { 0, "own", "VAL", "Own option", CSUGGEST_STRING,
          &own, nullptr, CSUGGEST_COMPLETE_NONE, nullptr, nullptr, 0 },
    };
    const csuggest_cmd sub = {
        "sub", "Sub command", nullptr, sub_opts, 1, nullptr, 0,
        nullptr, nullptr, 0,
    };
    const csuggest_cmd subs[] = { sub };
    const csuggest_cmd root = {
        "tool", "Test tool", nullptr, nullptr, 0, subs, 1,
        nullptr, nullptr, 0,
    };
    FILE *fp = tmpfile();
    ASSERT_NE(fp, nullptr);
    ASSERT_GT(csuggest_print_help(&root, &subs[0], fp), 0);
    char buf[4096];
    rewind(fp);
    size_t got = fread(buf, 1, sizeof(buf) - 1, fp);
    buf[got] = '\0';
    fclose(fp);
    std::string out(buf, got);
    EXPECT_EQ(out.find("Global options:"), std::string::npos);
    EXPECT_NE(out.find("--own <VAL>"), std::string::npos);
}

TEST_F(ParseTest, HelpHidesDefaultWhenFlagged) {
    long hidden_count = -1;
    long shown_count = 5;
    const csuggest_option opts[] = {
        { 0, "hidden-count", "N", "Hidden default", CSUGGEST_INT,
          &hidden_count, nullptr, CSUGGEST_COMPLETE_NONE, nullptr, nullptr,
          CSUGGEST_OPT_HIDE_DEFAULT },
        { 0, "shown-count", "N", "Shown default", CSUGGEST_INT,
          &shown_count, nullptr, CSUGGEST_COMPLETE_NONE, nullptr, nullptr,
          0 },
    };
    const csuggest_cmd cmd = {
        "tool", "Test tool", nullptr, opts, 2, nullptr, 0,
        nullptr, nullptr, 0,
    };
    FILE *fp = tmpfile();
    ASSERT_NE(fp, nullptr);
    ASSERT_GT(csuggest_print_help(&cmd, &cmd, fp), 0);
    char buf[4096];
    rewind(fp);
    size_t got = fread(buf, 1, sizeof(buf) - 1, fp);
    buf[got] = '\0';
    fclose(fp);
    std::string out(buf, got);
    EXPECT_EQ(out.find("[default: -1]"), std::string::npos);
    EXPECT_NE(out.find("[default: 5]"), std::string::npos);
}

TEST_F(ParseTest, PrintErrorText) {
    FILE *fp = tmpfile();
    ASSERT_NE(fp, nullptr);
    ASSERT_EQ(parse({ "--nope" }), CSUGGEST_ERR_UNKNOWN);
    ASSERT_GT(csuggest_print_error(st_, fp), 0);
    char buf[1024];
    rewind(fp);
    size_t got = fread(buf, 1, sizeof(buf) - 1, fp);
    buf[got] = '\0';
    fclose(fp);
    EXPECT_STREQ(buf, "tool: error: unknown option '--nope'\n");
}

/* A bare "-" is not an option token (the parser treats it as a
 * non-option), so the error must call it a command, not an option. */
TEST_F(ParseTest, LoneDashErrorSaysCommand) {
    FILE *fp = tmpfile();
    ASSERT_NE(fp, nullptr);
    ASSERT_EQ(parse({ "-" }), CSUGGEST_ERR_UNKNOWN);
    ASSERT_GT(csuggest_print_error(st_, fp), 0);
    char buf[1024];
    rewind(fp);
    size_t got = fread(buf, 1, sizeof(buf) - 1, fp);
    buf[got] = '\0';
    fclose(fp);
    EXPECT_STREQ(buf, "tool: error: unknown command '-'\n");
}

TEST_F(ParseTest, Strerror) {
    EXPECT_STREQ(csuggest_strerror(CSUGGEST_OK), "success");
    EXPECT_STREQ(csuggest_strerror(CSUGGEST_ERR_UNKNOWN),
                 "unknown option or command");
    EXPECT_STREQ(csuggest_strerror(CSUGGEST_ERR_MISSING),
                 "missing required option or value");
    EXPECT_STREQ(csuggest_strerror(CSUGGEST_ERR_INVALID), "invalid value");
    EXPECT_STREQ(csuggest_strerror(CSUGGEST_ERR_NOSPACE), "not enough space");
    EXPECT_STREQ(csuggest_strerror(CSUGGEST_ERR_IO), "I/O error");
    EXPECT_STREQ(csuggest_strerror(CSUGGEST_ERR_NOHANDLER),
                 "no handler for command");
    EXPECT_STREQ(csuggest_strerror(-999), "unknown error");
}

}  // namespace
