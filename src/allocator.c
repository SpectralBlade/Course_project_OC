#include "allocator.h"

#include <limits.h>
#include <stdint.h>

typedef struct Block {
    size_t span;
    struct Block *next;
} Block;

#define ALIGNMENT _Alignof(max_align_t)
#define ROUND_UP(n) (((n) + ALIGNMENT - 1) / ALIGNMENT * ALIGNMENT)
#define HEADER ROUND_UP(sizeof(Block))
#define MIN_BLOCK (HEADER + ALIGNMENT)
#define CLASS_COUNT (sizeof(size_t) * CHAR_BIT)

struct Allocator {
    AllocatorKind kind;
    size_t first;
    size_t limit;
    size_t cursor;
    Block *heads[];
};

static unsigned char *base(Allocator *a)
{
    return (unsigned char *)a;
}

static bool size_class(size_t need, size_t *span, size_t *index)
{
    size_t bytes = 1;
    size_t k = 0;
    while (bytes < need) {
        if (bytes > SIZE_MAX / 2) {
            return false;
        }
        bytes *= 2;
        ++k;
    }
    *span = bytes;
    *index = k;
    return true;
}

Allocator *createMemoryAllocator(void *realMemory, size_t memory_size,
                                 AllocatorKind kind)
{
    if (!realMemory || (uintptr_t)realMemory % ALIGNMENT != 0 ||
        (kind != BEST_FIT && kind != POWER_OF_TWO)) {
        return NULL;
    }

    const size_t count = kind == BEST_FIT ? 1 : CLASS_COUNT;
    const size_t first = ROUND_UP(sizeof(Allocator) + count * sizeof(Block *));
    const size_t limit = memory_size - memory_size % ALIGNMENT;
    size_t minimum = MIN_BLOCK;
    size_t index;
    if (kind == POWER_OF_TWO && !size_class(minimum, &minimum, &index)) {
        return NULL;
    }
    if (limit < first + minimum || memory_size > UINTPTR_MAX - (uintptr_t)realMemory) {
        return NULL;
    }

    Allocator *a = realMemory;
    a->kind = kind;
    a->first = first;
    a->limit = limit;
    a->cursor = first;
    for (size_t i = 0; i < count; ++i) {
        a->heads[i] = NULL;
    }
    if (kind == BEST_FIT) {
        Block *initial = (Block *)(base(a) + first);
        initial->span = limit - first;
        initial->next = NULL;
        a->heads[0] = initial;
        a->cursor = limit;
    }
    return a;
}

static Block *best_fit_alloc(Allocator *a, size_t need)
{
    Block **best = NULL;
    for (Block **link = &a->heads[0]; *link; link = &(*link)->next) {
        const size_t span = (*link)->span;
        if (span >= need && (!best || span < (*best)->span)) {
            best = link;
            if (span == need) {
                break;
            }
        }
    }
    if (!best) {
        return NULL;
    }

    Block *b = *best;
    if (b->span - need >= MIN_BLOCK) {
        Block *rest = (Block *)((unsigned char *)b + need);
        rest->span = b->span - need;
        rest->next = b->next;
        b->span = need;
        *best = rest;
    } else {
        *best = b->next;
    }
    return b;
}

static void best_fit_free(Allocator *a, Block *b)
{
    Block **link = &a->heads[0];
    Block *left = NULL;
    while (*link && (uintptr_t)*link < (uintptr_t)b) {
        left = *link;
        link = &left->next;
    }
    Block *right = *link;
    b->next = right;
    *link = b;
    if (right && (unsigned char *)b + b->span == (unsigned char *)right) {
        b->span += right->span;
        b->next = right->next;
    }
    if (left && (unsigned char *)left + left->span == (unsigned char *)b) {
        left->span += b->span;
        left->next = b->next;
    }
}

static Block *power_alloc(Allocator *a, size_t need)
{
    size_t span, k;
    if (!size_class(need, &span, &k)) {
        return NULL;
    }
    Block *b = a->heads[k];
    if (b) {
        a->heads[k] = b->next;
    } else {
        if (span > a->limit - a->cursor) {
            return NULL;
        }
        b = (Block *)(base(a) + a->cursor);
        b->span = span;
        a->cursor += span;
    }
    return b;
}

void *alloc(Allocator *a, size_t block_size)
{
    if (!a || !block_size || block_size > SIZE_MAX - HEADER - (ALIGNMENT - 1)) {
        return NULL;
    }
    const size_t need = HEADER + ROUND_UP(block_size);
    Block *b = a->kind == BEST_FIT ? best_fit_alloc(a, need) : power_alloc(a, need);
    if (!b) {
        return NULL;
    }
    b->next = b;
    return (unsigned char *)b + HEADER;
}

bool freeBlock(Allocator *a, void *block)
{
    if (!a) {
        return false;
    }
    if (!block) {
        return true;
    }
    const uintptr_t address = (uintptr_t)block;
    const uintptr_t start = (uintptr_t)a;
    if (address < start + a->first + HEADER || address >= start + a->cursor ||
        address % ALIGNMENT != 0) {
        return false;
    }
    Block *b = (Block *)((unsigned char *)block - HEADER);
    if (b->next != b || b->span < MIN_BLOCK || b->span > start + a->cursor - (uintptr_t)b) {
        return false;
    }
    if (a->kind == BEST_FIT) {
        best_fit_free(a, b);
    } else {
        size_t span, k;
        if (!size_class(b->span, &span, &k) || span != b->span) {
            return false;
        }
        b->next = a->heads[k];
        a->heads[k] = b;
    }
    return true;
}
