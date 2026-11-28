extern "C" {
#include <csuggest.h>
}

#include <gtest/gtest.h>

#include <cstdio>
#include <cstdlib>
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

const char *g_mode_choices[] = { "fast", "slow", nullptr };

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
    g_run_opts, 6, nullptr, 0, nullptr, nullptr, 0,
};

const csuggest_cmd g_subcommands[] = {
    g_run_cmd,
};

const csuggest_cmd g_root_cmd = {
    "tool",
    "Test tool",
    nullptr,
    g_global_opts, 5,
    g_subcommands, 1,
    nullptr, nullptr, 0,
};

const char *kConfigPath = "csuggest_test_tmp.conf";

/* Portable setenv/unsetenv: POSIX on Linux/macOS, _putenv_s on Windows. */
#ifdef _WIN32
static void test_setenv(const char *name, const char *value) {
    _putenv_s(name, value);
}
static void test_unsetenv(const char *name) {
    /* _putenv_s with an empty value deletes the variable. */
    _putenv_s(name, "");
}
#else
static void test_setenv(const char *name, const char *value) {
    setenv(name, value, 1);
}
static void test_unsetenv(const char *name) {
    unsetenv(name);
}
#endif

void clear_env() {
    test_unsetenv("TOOL_MODE");
    test_unsetenv("TOOL_COUNT");
    test_unsetenv("TOOL_VERBOSE");
    test_unsetenv("TOOL_RATIO");
    test_unsetenv("TOOL_RUN_OUTPUT");
    test_unsetenv("TOOL_RUN_TAG");
    test_unsetenv("TOOL_RUN_DIR");
    test_unsetenv("TOOL_BOGUS");
}

bool write_config(const char *content) {
    FILE *fp = std::fopen(kConfigPath, "w");
    if (!fp)
        return false;
    std::fputs(content, fp);
    std::fclose(fp);
    return true;
}

std::string read_all(FILE *fp) {
    std::string s;
    char buf[1024];
    size_t n;
    rewind(fp);
    while ((n = std::fread(buf, 1, sizeof(buf), fp)) > 0)
        s.append(buf, n);
    return s;
}

bool line_has(const std::string &out, const std::string &opt,
              const std::string &value, const std::string &source) {
    size_t pos = 0;
    while (true) {
        size_t nl = out.find('\n', pos);
        std::string line =
            out.substr(pos, nl == std::string::npos ? nl : nl - pos);
        if (line.find(opt) != std::string::npos &&
            line.find(value) != std::string::npos &&
            line.find(source) != std::string::npos)
            return true;
        if (nl == std::string::npos)
            return false;
        pos = nl + 1;
    }
}

class ConfigTest : public ::testing::Test {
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
        clear_env();
        std::remove(kConfigPath);
        st_ = csuggest_state_new(&g_root_cmd, nullptr);
        ASSERT_NE(st_, nullptr);
    }

    void TearDown() override {
        csuggest_state_free(st_);
        st_ = nullptr;
        clear_env();
        std::remove(kConfigPath);
    }

    int parse(const std::vector<const char *> &args) {
        std::vector<char *> argv;
        argv.push_back(const_cast<char *>("tool"));
        for (const char *a : args)
            argv.push_back(const_cast<char *>(a));
        return csuggest_parse(st_, static_cast<int>(argv.size()),
                              argv.data());
    }

    std::string show_config() {
        FILE *fp = tmpfile();
        if (!fp)
            return "";
        csuggest_show_config(st_, fp);
        std::string out = read_all(fp);
        fclose(fp);
        return out;
    }

    csuggest_state *st_ = nullptr;
};

TEST_F(ConfigTest, FileBasic) {
    ASSERT_TRUE(write_config("mode = slow\ncount = 7\n"));
    ASSERT_EQ(csuggest_load_file(st_, kConfigPath), CSUGGEST_OK);
    EXPECT_STREQ(g_mode, "slow");
    EXPECT_EQ(g_count, 7);
    EXPECT_TRUE(line_has(show_config(), "--mode", "slow", "file"));
    EXPECT_TRUE(line_has(show_config(), "--count", "7", "file"));
}

/* A UTF-8 byte-order mark at the start of the file (written by Windows
 * editors) must not break the first section or key. */
TEST_F(ConfigTest, FileUtf8BomBeforeSection) {
    ASSERT_TRUE(write_config("\xEF\xBB\xBF"
                             "[run]\noutput = bom.txt\n"));
    ASSERT_EQ(csuggest_load_file(st_, kConfigPath), CSUGGEST_OK);
    ASSERT_NE(g_outfile, nullptr);
    EXPECT_STREQ(g_outfile, "bom.txt");
}

TEST_F(ConfigTest, FileUtf8BomBeforeKey) {
    ASSERT_TRUE(write_config("\xEF\xBB\xBF"
                             "mode = slow\n"));
    ASSERT_EQ(csuggest_load_file(st_, kConfigPath), CSUGGEST_OK);
    EXPECT_STREQ(g_mode, "slow");
}

TEST_F(ConfigTest, FileSection) {
    ASSERT_TRUE(write_config("[run]\noutput = out.txt\n"));
    ASSERT_EQ(csuggest_load_file(st_, kConfigPath), CSUGGEST_OK);
    EXPECT_STREQ(g_outfile, "out.txt");
}

TEST_F(ConfigTest, FileMissingIsOk) {
    EXPECT_EQ(csuggest_load_file(st_, "csuggest_no_such_file.conf"),
              CSUGGEST_OK);
    EXPECT_TRUE(line_has(show_config(), "--mode", "fast", "default"));
}

TEST_F(ConfigTest, FileUnknownKey) {
    ASSERT_TRUE(write_config("bogus = 1\n"));
    EXPECT_EQ(csuggest_load_file(st_, kConfigPath), CSUGGEST_ERR_INVALID);
    /* Regression: the error names the offending key. */
    ASSERT_NE(csuggest_error_token(st_), nullptr);
    EXPECT_STREQ(csuggest_error_token(st_), "bogus");
    FILE *fp = tmpfile();
    ASSERT_NE(fp, nullptr);
    ASSERT_GT(csuggest_print_error(st_, fp), 0);
    std::string out = read_all(fp);
    fclose(fp);
    EXPECT_NE(out.find("bogus"), std::string::npos);
}

TEST_F(ConfigTest, FileUnknownSection) {
    ASSERT_TRUE(write_config("[nope]\nx = 1\n"));
    EXPECT_EQ(csuggest_load_file(st_, kConfigPath), CSUGGEST_ERR_INVALID);
}

TEST_F(ConfigTest, FileRootKeyInSection) {
    ASSERT_TRUE(write_config("[run]\ncount = 1\n"));
    EXPECT_EQ(csuggest_load_file(st_, kConfigPath), CSUGGEST_ERR_INVALID);
}

TEST_F(ConfigTest, FileBadInt) {
    ASSERT_TRUE(write_config("count = 12x\n"));
    EXPECT_EQ(csuggest_load_file(st_, kConfigPath), CSUGGEST_ERR_INVALID);
}

TEST_F(ConfigTest, FileBadChoice) {
    ASSERT_TRUE(write_config("mode = bogus\n"));
    EXPECT_EQ(csuggest_load_file(st_, kConfigPath), CSUGGEST_ERR_INVALID);
}

TEST_F(ConfigTest, FileBadBool) {
    ASSERT_TRUE(write_config("verbose = maybe\n"));
    EXPECT_EQ(csuggest_load_file(st_, kConfigPath), CSUGGEST_ERR_INVALID);
}

TEST_F(ConfigTest, FileFlagTrue) {
    ASSERT_TRUE(write_config("verbose = true\n"));
    ASSERT_EQ(csuggest_load_file(st_, kConfigPath), CSUGGEST_OK);
    EXPECT_EQ(g_verbose, 1);
    EXPECT_TRUE(line_has(show_config(), "--verbose", "1", "file"));
}

TEST_F(ConfigTest, FileFlagOne) {
    ASSERT_TRUE(write_config("verbose = 1\n"));
    ASSERT_EQ(csuggest_load_file(st_, kConfigPath), CSUGGEST_OK);
    EXPECT_EQ(g_verbose, 1);
}

TEST_F(ConfigTest, FileFlagFalseLeavesUnset) {
    ASSERT_TRUE(write_config("verbose = false\n"));
    ASSERT_EQ(csuggest_load_file(st_, kConfigPath), CSUGGEST_OK);
    EXPECT_EQ(g_verbose, 0);
    EXPECT_TRUE(line_has(show_config(), "--verbose", "0", "default"));
}

TEST_F(ConfigTest, FileCommentsAndBlanks) {
    ASSERT_TRUE(write_config("# comment\n; comment\n\nmode = slow\n"));
    ASSERT_EQ(csuggest_load_file(st_, kConfigPath), CSUGGEST_OK);
    EXPECT_STREQ(g_mode, "slow");
}

TEST_F(ConfigTest, FileNoEquals) {
    ASSERT_TRUE(write_config("mode slow\n"));
    EXPECT_EQ(csuggest_load_file(st_, kConfigPath), CSUGGEST_ERR_INVALID);
}

TEST_F(ConfigTest, FileStringEmpty) {
    ASSERT_TRUE(write_config("[run]\noutput = \n"));
    ASSERT_EQ(csuggest_load_file(st_, kConfigPath), CSUGGEST_OK);
    ASSERT_NE(g_outfile, nullptr);
    EXPECT_STREQ(g_outfile, "");
}

TEST_F(ConfigTest, FileDuplicateKeyFirstWins) {
    ASSERT_TRUE(write_config("mode = slow\nmode = fast\n"));
    ASSERT_EQ(csuggest_load_file(st_, kConfigPath), CSUGGEST_OK);
    EXPECT_STREQ(g_mode, "slow");
}

TEST_F(ConfigTest, FileMultiAppend) {
    ASSERT_TRUE(write_config("[run]\ntag = a\ntag = b\n"));
    ASSERT_EQ(csuggest_load_file(st_, kConfigPath), CSUGGEST_OK);
    EXPECT_EQ(g_tags.count, 2);
    EXPECT_STREQ(g_tags.items[0], "a");
    EXPECT_STREQ(g_tags.items[1], "b");
}

TEST_F(ConfigTest, FileStringLivesInArena) {
    ASSERT_TRUE(write_config("[run]\noutput = some/path.txt\n"));
    ASSERT_EQ(csuggest_load_file(st_, kConfigPath), CSUGGEST_OK);
    EXPECT_STREQ(g_outfile, "some/path.txt");
}

TEST_F(ConfigTest, FileDir) {
    ASSERT_TRUE(write_config("[run]\ndir = /var/data\n"));
    ASSERT_EQ(csuggest_load_file(st_, kConfigPath), CSUGGEST_OK);
    ASSERT_NE(g_dir, nullptr);
    EXPECT_STREQ(g_dir, "/var/data");
    /* show_config walks the matched path: descend into run first. */
    ASSERT_EQ(parse({ "run", "--req", "x" }), CSUGGEST_OK);
    EXPECT_TRUE(line_has(show_config(), "--dir", "/var/data", "file"));
}

TEST_F(ConfigTest, FilePath) {
    ASSERT_TRUE(write_config("[run]\ninput = /some/file\n"));
    ASSERT_EQ(csuggest_load_file(st_, kConfigPath), CSUGGEST_OK);
    ASSERT_NE(g_input, nullptr);
    EXPECT_STREQ(g_input, "/some/file");
}

TEST_F(ConfigTest, FileDouble) {
    ASSERT_TRUE(write_config("ratio = 2.5\n"));
    ASSERT_EQ(csuggest_load_file(st_, kConfigPath), CSUGGEST_OK);
    EXPECT_DOUBLE_EQ(g_ratio, 2.5);
    EXPECT_TRUE(line_has(show_config(), "--ratio", "2.5", "file"));
}

TEST_F(ConfigTest, FileBadDouble) {
    ASSERT_TRUE(write_config("ratio = abc\n"));
    EXPECT_EQ(csuggest_load_file(st_, kConfigPath), CSUGGEST_ERR_INVALID);
}

TEST_F(ConfigTest, FileDirectoryIsIoError) {
    /* "." is a directory on every platform; "/tmp" is POSIX-only. */
    EXPECT_EQ(csuggest_load_file(st_, "."), CSUGGEST_ERR_IO);
}

TEST_F(ConfigTest, EnvBasic) {
    test_setenv("TOOL_MODE", "slow");
    test_setenv("TOOL_COUNT", "3");
    ASSERT_EQ(csuggest_load_env(st_, "TOOL"), CSUGGEST_OK);
    EXPECT_STREQ(g_mode, "slow");
    EXPECT_EQ(g_count, 3);
    EXPECT_TRUE(line_has(show_config(), "--mode", "slow", "env"));
}

TEST_F(ConfigTest, EnvSubcommand) {
    test_setenv("TOOL_RUN_OUTPUT", "out.txt");
    ASSERT_EQ(csuggest_load_env(st_, "TOOL"), CSUGGEST_OK);
    EXPECT_STREQ(g_outfile, "out.txt");
}

TEST_F(ConfigTest, EnvDir) {
    test_setenv("TOOL_RUN_DIR", "/tmp");
    ASSERT_EQ(csuggest_load_env(st_, "TOOL"), CSUGGEST_OK);
    ASSERT_NE(g_dir, nullptr);
    EXPECT_STREQ(g_dir, "/tmp");
}

TEST_F(ConfigTest, EnvFlagOne) {
    test_setenv("TOOL_VERBOSE", "1");
    ASSERT_EQ(csuggest_load_env(st_, "TOOL"), CSUGGEST_OK);
    EXPECT_EQ(g_verbose, 1);
}

TEST_F(ConfigTest, EnvFlagZeroLeavesUnset) {
    test_setenv("TOOL_VERBOSE", "0");
    ASSERT_EQ(csuggest_load_env(st_, "TOOL"), CSUGGEST_OK);
    EXPECT_EQ(g_verbose, 0);
    EXPECT_TRUE(line_has(show_config(), "--verbose", "0", "default"));
}

TEST_F(ConfigTest, EnvBadInt) {
    test_setenv("TOOL_COUNT", "12x");
    EXPECT_EQ(csuggest_load_env(st_, "TOOL"), CSUGGEST_ERR_INVALID);
    ASSERT_NE(csuggest_error_token(st_), nullptr);
    EXPECT_STREQ(csuggest_error_token(st_), "count");
}

TEST_F(ConfigTest, EnvFlagBadValue) {
    test_setenv("TOOL_VERBOSE", "maybe");
    EXPECT_EQ(csuggest_load_env(st_, "TOOL"), CSUGGEST_ERR_INVALID);
}

TEST_F(ConfigTest, EnvUnknownIgnored) {
    test_setenv("TOOL_BOGUS", "1");
    EXPECT_EQ(csuggest_load_env(st_, "TOOL"), CSUGGEST_OK);
}

TEST_F(ConfigTest, PrecedenceFileEnv) {
    ASSERT_TRUE(write_config("mode = slow\n"));
    ASSERT_EQ(csuggest_load_file(st_, kConfigPath), CSUGGEST_OK);
    test_setenv("TOOL_MODE", "fast");
    ASSERT_EQ(csuggest_load_env(st_, "TOOL"), CSUGGEST_OK);
    EXPECT_STREQ(g_mode, "fast");
    EXPECT_TRUE(line_has(show_config(), "--mode", "fast", "env"));
}

TEST_F(ConfigTest, PrecedenceEnvCli) {
    test_setenv("TOOL_MODE", "slow");
    ASSERT_EQ(csuggest_load_env(st_, "TOOL"), CSUGGEST_OK);
    ASSERT_EQ(parse({ "--mode", "fast" }), CSUGGEST_OK);
    EXPECT_STREQ(g_mode, "fast");
    EXPECT_TRUE(line_has(show_config(), "--mode", "fast", "cli"));
}

TEST_F(ConfigTest, PrecedenceFileCli) {
    ASSERT_TRUE(write_config("mode = slow\n"));
    ASSERT_EQ(csuggest_load_file(st_, kConfigPath), CSUGGEST_OK);
    ASSERT_EQ(parse({ "--mode", "fast" }), CSUGGEST_OK);
    EXPECT_STREQ(g_mode, "fast");
    EXPECT_TRUE(line_has(show_config(), "--mode", "fast", "cli"));
}

TEST_F(ConfigTest, MultiEnvOverridesFile) {
    ASSERT_TRUE(write_config("[run]\ntag = a\n"));
    ASSERT_EQ(csuggest_load_file(st_, kConfigPath), CSUGGEST_OK);
    test_setenv("TOOL_RUN_TAG", "c");
    ASSERT_EQ(csuggest_load_env(st_, "TOOL"), CSUGGEST_OK);
    EXPECT_EQ(g_tags.count, 1);
    EXPECT_STREQ(g_tags.items[0], "c");
}

TEST_F(ConfigTest, MultiCliOverridesFile) {
    ASSERT_TRUE(write_config("[run]\ntag = a\n"));
    ASSERT_EQ(csuggest_load_file(st_, kConfigPath), CSUGGEST_OK);
    ASSERT_EQ(parse({ "run", "--req", "x", "--tag", "b" }), CSUGGEST_OK);
    EXPECT_EQ(g_tags.count, 1);
    EXPECT_STREQ(g_tags.items[0], "b");
}

TEST_F(ConfigTest, MultiCliAppends) {
    ASSERT_EQ(parse({ "run", "--req", "x", "--tag", "a", "--tag", "b" }),
              CSUGGEST_OK);
    EXPECT_EQ(g_tags.count, 2);
    EXPECT_STREQ(g_tags.items[0], "a");
    EXPECT_STREQ(g_tags.items[1], "b");
}

TEST_F(ConfigTest, ShowConfig) {
    ASSERT_TRUE(write_config("mode = slow\ncount = 7\n"
                             "[run]\noutput = out.txt\n"));
    ASSERT_EQ(csuggest_load_file(st_, kConfigPath), CSUGGEST_OK);
    test_setenv("TOOL_COUNT", "9");
    ASSERT_EQ(csuggest_load_env(st_, "TOOL"), CSUGGEST_OK);
    ASSERT_EQ(parse({ "run", "--req", "x", "--mode", "fast" }), CSUGGEST_OK);
    FILE *fp = tmpfile();
    ASSERT_NE(fp, nullptr);
    ASSERT_GT(csuggest_show_config(st_, fp), 0);
    std::string out = read_all(fp);
    fclose(fp);
    EXPECT_TRUE(line_has(out, "--mode", "fast", "cli"));
    EXPECT_TRUE(line_has(out, "--count", "9", "env"));
    EXPECT_TRUE(line_has(out, "--output", "out.txt", "file"));
    EXPECT_TRUE(line_has(out, "--req", "x", "cli"));
    EXPECT_TRUE(line_has(out, "--verbose", "0", "default"));
    EXPECT_TRUE(line_has(out, "--secret", "0", "default"));
}

}  // namespace
