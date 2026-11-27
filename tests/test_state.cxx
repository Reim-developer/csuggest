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
const char *g_req = nullptr;
const char *g_output = nullptr;

const csuggest_option g_root_opts[] = {
    { 'v', "verbose", nullptr, "Verbose output", CSUGGEST_FLAG, &g_verbose,
      nullptr, CSUGGEST_COMPLETE_NONE, nullptr, nullptr, 0 },
};

const csuggest_option g_run_opts[] = {
    { 0, "req", "VAL", "Required", CSUGGEST_STRING, &g_req, nullptr,
      CSUGGEST_COMPLETE_NONE, nullptr, nullptr, CSUGGEST_OPT_REQUIRED },
    { 'o', "output", "FILE", "Output file", CSUGGEST_STRING, &g_output,
      nullptr, CSUGGEST_COMPLETE_NONE, nullptr, nullptr, 0 },
};

const csuggest_cmd g_run_cmd = {
    "run", "Run the thing", nullptr,
    g_run_opts, 2, nullptr, 0, nullptr, nullptr, 0,
};

const csuggest_cmd g_subcommands[] = { g_run_cmd };

const csuggest_cmd g_root_cmd = {
    "tool", "Test tool", nullptr,
    g_root_opts, 1, g_subcommands, 1, nullptr, nullptr, 0,
};

int parse_args(csuggest_state *st, const std::vector<const char *> &args) {
    std::vector<char *> argv;
    argv.push_back(const_cast<char *>("tool"));
    for (const char *a : args)
        argv.push_back(const_cast<char *>(a));
    return csuggest_parse(st, static_cast<int>(argv.size()), argv.data());
}

/* Counting allocator: tracks live blocks. alloc/realloc/free follow
 * malloc semantics; realloc replaces one live block with one live block,
 * so the live count is unchanged by it. */
struct CountingAlloc {
    csuggest_allocator alloc;
    int live = 0;
    int allocs = 0;
    int frees = 0;
};

void *counting_alloc(void *ctx, size_t size) {
    auto *c = static_cast<CountingAlloc *>(ctx);
    void *p = std::malloc(size);
    if (p) {
        c->allocs++;
        c->live++;
    }
    return p;
}

void *counting_realloc(void *ctx, void *ptr, size_t size) {
    auto *c = static_cast<CountingAlloc *>(ctx);
    if (!ptr) {
        void *p = std::malloc(size);
        if (p) {
            c->allocs++;
            c->live++;
        }
        return p;
    }
    return std::realloc(ptr, size);
}

void counting_free(void *ctx, void *ptr) {
    auto *c = static_cast<CountingAlloc *>(ctx);
    if (!ptr)
        return;
    c->frees++;
    c->live--;
    std::free(ptr);
}

void init_counting(CountingAlloc *c) {
    c->live = 0;
    c->allocs = 0;
    c->frees = 0;
    c->alloc.alloc = counting_alloc;
    c->alloc.realloc = counting_realloc;
    c->alloc.free = counting_free;
    c->alloc.ctx = c;
}

void *null_alloc(void *, size_t) { return nullptr; }
void *null_realloc(void *, void *, size_t) { return nullptr; }
void null_free(void *, void *) {}

const csuggest_allocator kFailingAllocator = { null_alloc, null_realloc,
                                               null_free, nullptr };

TEST(State, NewDefaultAllocator) {
    g_req = nullptr;
    csuggest_state *st = csuggest_state_new(&g_root_cmd, nullptr);
    ASSERT_NE(st, nullptr);
    ASSERT_EQ(parse_args(st, { "run", "--req", "x" }), CSUGGEST_OK);
    EXPECT_STREQ(g_req, "x");
    csuggest_state_free(st);
}

TEST(State, NewNullRoot) {
    EXPECT_EQ(csuggest_state_new(nullptr, nullptr), nullptr);
}

TEST(State, FreeNullIsSafe) {
    csuggest_state_free(nullptr);
}

TEST(State, AccessorsNullState) {
    EXPECT_EQ(csuggest_matched(nullptr), nullptr);
    EXPECT_EQ(csuggest_error(nullptr), CSUGGEST_ERR_INVALID);
    EXPECT_EQ(csuggest_error_arg(nullptr), -1);
    EXPECT_EQ(csuggest_error_token(nullptr), nullptr);
    EXPECT_EQ(csuggest_positional_count(nullptr), 0);
    EXPECT_EQ(csuggest_positional(nullptr, 0), nullptr);
}

TEST(State, FailingAllocatorReturnsNull) {
    EXPECT_EQ(csuggest_state_new(&g_root_cmd, &kFailingAllocator), nullptr);
}

TEST(State, IncompleteAllocatorRejected) {
    csuggest_allocator broken = { nullptr, nullptr, nullptr, nullptr };
    EXPECT_EQ(csuggest_state_new(&g_root_cmd, &broken), nullptr);
}

TEST(State, CountingAllocatorNoLeak) {
    CountingAlloc c;
    init_counting(&c);
    csuggest_state *st = csuggest_state_new(&g_root_cmd, &c.alloc);
    ASSERT_NE(st, nullptr);
    g_req = nullptr;
    g_output = nullptr;
    /* File first, then CLI: the file value exercises the arena, and the
     * CLI value must win. */
    const char *path = "csuggest_state_tmp.conf";
    FILE *fp = std::fopen(path, "w");
    ASSERT_NE(fp, nullptr);
    std::fputs("[run]\noutput = cfg.txt\n", fp);
    std::fclose(fp);
    EXPECT_EQ(csuggest_load_file(st, path), CSUGGEST_OK);
    EXPECT_STREQ(g_output, "cfg.txt");
    std::remove(path);
    ASSERT_EQ(parse_args(st, { "run", "--req", "x", "-o", "out.txt", "a",
                               "b", "c" }),
              CSUGGEST_OK);
    EXPECT_STREQ(g_output, "out.txt");
    EXPECT_EQ(csuggest_positional_count(st), 3);
    EXPECT_STREQ(csuggest_positional(st, 0), "a");
    EXPECT_GT(c.allocs, 0);
    csuggest_state_free(st);
    EXPECT_EQ(c.live, 0);
}

TEST(State, ManyOptionsPastOldCap) {
    static int vals[200];
    static char names[200][16];
    static csuggest_option opts[200];
    static const char *req_val = nullptr;
    for (int i = 0; i < 200; i++) {
        std::snprintf(names[i], sizeof(names[i]), "opt%03d", i);
        vals[i] = 0;
        opts[i] = csuggest_option{ 0, names[i], nullptr, "Option",
                                   CSUGGEST_FLAG, &vals[i], nullptr,
                                   CSUGGEST_COMPLETE_NONE, nullptr, nullptr,
                                   0 };
    }
    opts[150] = csuggest_option{ 0, "opt150", "VAL", "Required value",
                                 CSUGGEST_STRING, &req_val, nullptr,
                                 CSUGGEST_COMPLETE_NONE, nullptr, nullptr,
                                 CSUGGEST_OPT_REQUIRED };
    csuggest_cmd root = { "tool", "Many-option tool", nullptr,
                          opts, 200, nullptr, 0, nullptr, nullptr, 0 };
    req_val = nullptr;

    csuggest_state *st = csuggest_state_new(&root, nullptr);
    ASSERT_NE(st, nullptr);
    /* Required option 150 (flat index 150, past the old 128 cap) is
     * tracked: missing without it, found with it. */
    EXPECT_EQ(parse_args(st, {}), CSUGGEST_ERR_MISSING);
    EXPECT_EQ(csuggest_error_arg(st), -1);
    csuggest_state_free(st);

    st = csuggest_state_new(&root, nullptr);
    ASSERT_NE(st, nullptr);
    ASSERT_EQ(parse_args(st, { "--opt150", "hello", "--opt199" }),
              CSUGGEST_OK);
    EXPECT_STREQ(req_val, "hello");
    EXPECT_EQ(vals[199], 1);
    EXPECT_EQ(vals[0], 0);
    csuggest_state_free(st);
}

TEST(State, StackArenaNormalOperation) {
    char buf[8192];
    csuggest_allocator a;
    csuggest_stack_allocator(buf, sizeof(buf), &a);
    csuggest_state *st = csuggest_state_new(&g_root_cmd, &a);
    ASSERT_NE(st, nullptr);
    g_verbose = 0;
    g_req = nullptr;
    g_output = nullptr;
    ASSERT_EQ(parse_args(st, { "run", "--req", "x", "-o", "out.txt" }),
              CSUGGEST_OK);
    EXPECT_STREQ(g_req, "x");
    EXPECT_STREQ(g_output, "out.txt");
    const char *path = "csuggest_state_tmp.conf";
    FILE *fp = std::fopen(path, "w");
    ASSERT_NE(fp, nullptr);
    std::fputs("verbose = true\n", fp);
    std::fclose(fp);
    EXPECT_EQ(csuggest_load_file(st, path), CSUGGEST_OK);
    EXPECT_EQ(g_verbose, 1);
    std::remove(path);
    csuggest_state_free(st); /* no-op free: the buffer stays valid */
}

TEST(State, StackArenaTooSmallForState) {
    char buf[32];
    csuggest_allocator a;
    csuggest_stack_allocator(buf, sizeof(buf), &a);
    EXPECT_EQ(csuggest_state_new(&g_root_cmd, &a), nullptr);
}

TEST(State, StackArenaExhaustedByPositionals) {
    char buf[1024];
    csuggest_allocator a;
    csuggest_stack_allocator(buf, sizeof(buf), &a);
    csuggest_state *st = csuggest_state_new(&g_root_cmd, &a);
    ASSERT_NE(st, nullptr);
    std::vector<const char *> args = { "run", "--req", "x" };
    for (int i = 0; i < 100; i++)
        args.push_back("p");
    EXPECT_EQ(parse_args(st, args), CSUGGEST_ERR_NOSPACE);
    csuggest_state_free(st);
}

TEST(State, StackArenaExhaustedByConfigString) {
    char buf[1024];
    csuggest_allocator a;
    csuggest_stack_allocator(buf, sizeof(buf), &a);
    csuggest_state *st = csuggest_state_new(&g_root_cmd, &a);
    ASSERT_NE(st, nullptr);
    const char *path = "csuggest_state_tmp.conf";
    FILE *fp = std::fopen(path, "w");
    ASSERT_NE(fp, nullptr);
    std::fputs("[run]\noutput = ", fp);
    for (int i = 0; i < 3000; i++)
        std::fputc('x', fp);
    std::fputc('\n', fp);
    std::fclose(fp);
    EXPECT_EQ(csuggest_load_file(st, path), CSUGGEST_ERR_NOSPACE);
    std::remove(path);
    csuggest_state_free(st);
}

}  // namespace
