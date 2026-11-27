/* State lifecycle and memory management.
 *
 * This is the ONLY file in src/ that calls malloc/realloc/free directly,
 * and only inside the default allocator below. Every other allocation in
 * the library goes through the state's csuggest_allocator. */
#include <csuggest/parse.h>

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "internal.h"

/* ------------------------------------------------------------------ */
/* Default allocator: malloc/realloc/free, ctx NULL.                   */
/* ------------------------------------------------------------------ */

static void *default_alloc(void *ctx, size_t size) {
    (void)ctx;
    return malloc(size);
}

static void *default_realloc(void *ctx, void *ptr, size_t size) {
    (void)ctx;
    return realloc(ptr, size);
}

static void default_free(void *ctx, void *ptr) {
    (void)ctx;
    free(ptr);
}

const csuggest_allocator csuggest_default_allocator = {
    default_alloc, default_realloc, default_free, NULL
};

/* ------------------------------------------------------------------ */
/* Stack-arena allocator: carves from a caller-provided buffer.        */
/*                                                                     */
/* Layout: the arena bookkeeping struct is stored at the first         */
/* 16-byte-aligned address in the buffer; the usable area follows it.  */
/* Each allocation is a 16-byte header (the requested size, plus pad)  */
/* followed by the data, so returned pointers are 16-byte aligned and  */
/* realloc can find the old size. `free` is a no-op: arena space is    */
/* never reclaimed, and realloc abandons the old block.                */
/* ------------------------------------------------------------------ */

#define CSU_STACK_ALIGN 16

typedef struct stack_arena {
    char *base;   /* first usable byte */
    size_t cap;   /* usable bytes */
    size_t used;
} stack_arena;

static size_t stack_align_up(size_t n, size_t a) {
    return (n + a - 1) & ~(a - 1);
}

static void *stack_alloc(void *ctx, size_t size) {
    stack_arena *a = (stack_arena *)ctx;
    size_t total;
    char *block;
    if (!a)
        return NULL;
    if (size == 0)
        size = 1;
    total = CSU_STACK_ALIGN + stack_align_up(size, CSU_STACK_ALIGN);
    if (a->used + total > a->cap)
        return NULL;
    block = a->base + a->used;
    *(size_t *)block = size;
    a->used += total;
    return block + CSU_STACK_ALIGN;
}

static void *stack_realloc(void *ctx, void *ptr, size_t size) {
    stack_arena *a = (stack_arena *)ctx;
    size_t old_size;
    void *nptr;
    if (!ptr)
        return stack_alloc(ctx, size);
    if (!a)
        return NULL;
    if (size == 0)
        size = 1;
    old_size = *(size_t *)((char *)ptr - CSU_STACK_ALIGN);
    nptr = stack_alloc(ctx, size);
    if (!nptr)
        return NULL;
    memcpy(nptr, ptr, old_size < size ? old_size : size);
    return nptr;
}

static void stack_free(void *ctx, void *ptr) {
    (void)ctx;
    (void)ptr;
}

void csuggest_stack_allocator(void *buf, size_t cap,
                              csuggest_allocator *out) {
    uintptr_t hdr;
    uintptr_t data;
    stack_arena *arena;
    if (!out)
        return;
    out->alloc = stack_alloc;
    out->realloc = stack_realloc;
    out->free = stack_free;
    out->ctx = NULL;
    if (!buf || cap == 0)
        return; /* no room for bookkeeping: every allocation fails */
    hdr = stack_align_up((uintptr_t)buf, CSU_STACK_ALIGN);
    if (hdr + sizeof(stack_arena) > (uintptr_t)buf + cap)
        return; /* header would write past the buffer */
    data = stack_align_up(hdr + sizeof(stack_arena), CSU_STACK_ALIGN);
    arena = (stack_arena *)hdr;
    arena->base = (char *)data;
    arena->cap = data < (uintptr_t)buf + cap
                     ? (size_t)((uintptr_t)buf + cap - data)
                     : 0;
    arena->used = 0;
    out->ctx = arena;
}

/* ------------------------------------------------------------------ */
/* State lifecycle                                                     */
/* ------------------------------------------------------------------ */

csuggest_state *csuggest_state_new(const csuggest_cmd *root,
                                   const csuggest_allocator *alloc) {
    csuggest_allocator a = alloc ? *alloc : csuggest_default_allocator;
    csuggest_state *st;
    if (!root)
        return NULL;
    if (!a.alloc || !a.realloc || !a.free)
        return NULL; /* incomplete allocator */
    st = (csuggest_state *)a.alloc(a.ctx, sizeof(*st));
    if (!st)
        return NULL;
    memset(st, 0, sizeof(*st));
    st->alloc = a;
    st->root = root;
    st->matched = root;
    st->error = CSUGGEST_OK;
    st->error_arg = -1;
    return st;
}

void csuggest_state_free(csuggest_state *st) {
    csuggest_allocator a;
    if (!st)
        return;
    a = st->alloc; /* copy first: freeing st invalidates the struct */
    if (st->set)
        a.free(a.ctx, st->set);
    if (st->source)
        a.free(a.ctx, st->source);
    if (st->pos_argv)
        a.free(a.ctx, st->pos_argv);
    if (st->arena)
        a.free(a.ctx, st->arena);
    a.free(a.ctx, st);
}

/* ------------------------------------------------------------------ */
/* Accessors                                                           */
/* ------------------------------------------------------------------ */

const csuggest_cmd *csuggest_matched(const csuggest_state *st) {
    return st ? st->matched : NULL;
}

int csuggest_error(const csuggest_state *st) {
    return st ? st->error : CSUGGEST_ERR_INVALID;
}

int csuggest_error_arg(const csuggest_state *st) {
    return st ? st->error_arg : -1;
}

const char *csuggest_error_token(const csuggest_state *st) {
    return st ? st->error_token : NULL;
}

int csuggest_positional_count(const csuggest_state *st) {
    return st ? st->pos_argc : 0;
}

char *csuggest_positional(const csuggest_state *st, int i) {
    if (!st || i < 0 || i >= st->pos_argc)
        return NULL;
    return st->pos_argv[i];
}

/* ------------------------------------------------------------------ */
/* Dynamic buffers                                                     */
/* ------------------------------------------------------------------ */

int csu_grow_array(csuggest_state *st, void **ptr, int *cap, size_t elem,
                   int need) {
    int ncap;
    void *nptr;
    if (!st || !ptr || !cap || need < 0)
        return CSUGGEST_ERR_INVALID;
    if (need <= *cap)
        return CSUGGEST_OK;
    ncap = *cap > 0 ? *cap : 16;
    while (ncap < need)
        ncap *= 2;
    nptr = st->alloc.realloc(st->alloc.ctx, *ptr, (size_t)ncap * elem);
    if (!nptr)
        return CSUGGEST_ERR_NOSPACE;
    memset((char *)nptr + (size_t)(*cap) * elem, 0,
           (size_t)(ncap - *cap) * elem);
    *ptr = nptr;
    *cap = ncap;
    return CSUGGEST_OK;
}

int csu_ensure_option(csuggest_state *st, int flat) {
    int rc;
    if (!st || flat < 0)
        return CSUGGEST_ERR_INVALID;
    rc = csu_grow_array(st, (void **)&st->set, &st->set_cap, 1, flat + 1);
    if (rc != CSUGGEST_OK)
        return rc;
    return csu_grow_array(st, (void **)&st->source, &st->source_cap, 1,
                          flat + 1);
}

int csu_is_set(const csuggest_state *st, int flat) {
    if (!st || flat < 0 || flat >= st->set_cap)
        return 0;
    return st->set[flat] != 0;
}

int csu_source_of(const csuggest_state *st, int flat) {
    if (!st || flat < 0 || flat >= st->source_cap)
        return 0;
    return st->source[flat];
}

int csu_push_positional(csuggest_state *st, char *tok) {
    int rc;
    if (!st || !tok)
        return CSUGGEST_ERR_INVALID;
    rc = csu_grow_array(st, (void **)&st->pos_argv, &st->pos_cap,
                        sizeof(*st->pos_argv), st->pos_argc + 1);
    if (rc != CSUGGEST_OK)
        return rc;
    st->pos_argv[st->pos_argc++] = tok;
    return CSUGGEST_OK;
}

/* Copy a string into the state's config arena, growing it as needed.
 * Returns the stored pointer, or NULL when the allocator is exhausted.
 * The copy lives as long as the state. */
const char *csu_arena_copy(csuggest_state *st, const char *s) {
    size_t len;
    size_t need;
    size_t ncap;
    char *nbuf;
    char *dst;
    if (!st || !s)
        return NULL;
    len = strlen(s) + 1;
    need = st->arena_used + len;
    if (need > st->arena_cap) {
        ncap = st->arena_cap > 0 ? st->arena_cap : 256;
        while (ncap < need)
            ncap *= 2;
        nbuf = (char *)st->alloc.realloc(st->alloc.ctx, st->arena, ncap);
        if (!nbuf)
            return NULL;
        st->arena = nbuf;
        st->arena_cap = ncap;
    }
    dst = st->arena + st->arena_used;
    memcpy(dst, s, len);
    st->arena_used += len;
    return dst;
}
