#include "allocator.h"
#include "platform.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); \
        return false; \
    } \
} while (0)

enum { POOL = 64 * 1024 };
static const AllocatorKind kinds[] = { BEST_FIT, POWER_OF_TWO };

static bool basic(unsigned char *memory)
{
    CHECK(!createMemoryAllocator(NULL, POOL, BEST_FIT));
    CHECK(!createMemoryAllocator(memory, POOL, (AllocatorKind)99));
    CHECK(!alloc(NULL, 1));
    CHECK(!freeBlock(NULL, NULL));
    for (size_t i = 0; i < 2; ++i) {
        CHECK(!createMemoryAllocator(memory, 1, kinds[i]));
        CHECK(!createMemoryAllocator(memory + 1, POOL - 1, kinds[i]));
        Allocator *a = createMemoryAllocator(memory, POOL / 2, kinds[i]);
        Allocator *other = createMemoryAllocator(memory + POOL / 2, POOL / 2, kinds[i]);
        CHECK(a && other && freeBlock(a, NULL));
        CHECK(!alloc(a, 0) && !alloc(a, SIZE_MAX) && !alloc(a, SIZE_MAX / 2 + 1));
        CHECK(!alloc(a, POOL));
        void *p = alloc(a, 31);
        CHECK(p && (uintptr_t)p % _Alignof(max_align_t) == 0);
        CHECK(!freeBlock(other, p));
        CHECK(!freeBlock(a, (unsigned char *)p + 1));
        CHECK(freeBlock(a, p));
        CHECK(!freeBlock(a, p));
        CHECK(alloc(a, 31) == p);
    }
    return true;
}

static bool best_fit(unsigned char *memory)
{
    Allocator *a = createMemoryAllocator(memory, POOL, BEST_FIT);
    void *large = alloc(a, 512);
    void *guard = alloc(a, 32);
    void *small = alloc(a, 192);
    void *end = alloc(a, 32);
    CHECK(large && guard && small && end);
    CHECK(freeBlock(a, large) && freeBlock(a, small));
    CHECK(alloc(a, 128) == small);
    CHECK(freeBlock(a, small));
    CHECK(freeBlock(a, guard));
    CHECK(alloc(a, 720) == large);
    CHECK(freeBlock(a, large) && freeBlock(a, end));
    CHECK(alloc(a, POOL - 128) == large);
    return true;
}

static bool power_of_two(unsigned char *memory)
{
    Allocator *a = createMemoryAllocator(memory, POOL, POWER_OF_TWO);
    unsigned char *p = alloc(a, 70);
    unsigned char *q = alloc(a, 90);
    unsigned char *r = alloc(a, 200);
    unsigned char *s = alloc(a, 220);
    CHECK(p && q && r && s);
    CHECK(q - p == 128 && r - q == 128 && s - r == 256);
    CHECK(freeBlock(a, p) && freeBlock(a, q) && freeBlock(a, r));
    CHECK(alloc(a, 201) == r);
    CHECK(alloc(a, 80) == q);
    CHECK(alloc(a, 71) == p);
    return true;
}

static bool exhaustion(unsigned char *memory)
{
    void *blocks[POOL / 65];
    const size_t bytes = POOL - 13;
    for (size_t i = 0; i < 2; ++i) {
        memset(memory, 0xA5, POOL);
        Allocator *a = createMemoryAllocator(memory, bytes, kinds[i]);
        size_t count = 0;
        void *p;
        while ((p = alloc(a, 65)) != NULL) {
            CHECK(count < sizeof blocks / sizeof blocks[0]);
            CHECK((uintptr_t)p >= (uintptr_t)memory);
            CHECK((uintptr_t)p <= (uintptr_t)memory + bytes - 65);
            memset(p, 0x42, 65);
            blocks[count++] = p;
        }
        CHECK(count > 0 && !alloc(a, 65));
        for (size_t j = 0; j < count; ++j) {
            CHECK(freeBlock(a, blocks[j]));
        }
        for (size_t j = 0; j < count; ++j) {
            CHECK(alloc(a, 65));
        }
        CHECK(!alloc(a, 65));
        for (size_t j = bytes; j < POOL; ++j) {
            CHECK(memory[j] == 0xA5);
        }
    }
    return true;
}

typedef struct {
    unsigned char *data;
    size_t size;
    unsigned char pattern;
} Slot;

static bool intact(const Slot *slot)
{
    for (size_t j = 0; j < slot->size; ++j) {
        CHECK(slot->data[j] == slot->pattern);
    }
    return true;
}

static bool stress(unsigned char *memory)
{
    enum { SLOTS = 150, STEPS = 30000 };
    for (size_t i = 0; i < 2; ++i) {
        Allocator *a = createMemoryAllocator(memory, POOL, kinds[i]);
        CHECK(a);
        Slot slots[SLOTS] = {0};
        uint32_t seed = 19;
        size_t successes = 0;
        for (size_t step = 0; step < STEPS; ++step) {
            seed = (uint32_t)((uint64_t)seed * 1664525u + 1013904223u);
            Slot *s = &slots[(seed >> 16) % SLOTS];
            if (s->data) {
                CHECK(intact(s) && freeBlock(a, s->data));
                s->data = NULL;
                continue;
            }
            s->size = seed % 1536u + 1;
            s->data = alloc(a, s->size);
            if (!s->data) {
                continue;
            }
            ++successes;
            const uintptr_t start = (uintptr_t)s->data;
            CHECK(start % _Alignof(max_align_t) == 0);
            CHECK(start >= (uintptr_t)memory && start <= (uintptr_t)memory + POOL - s->size);
            for (size_t j = 0; j < SLOTS; ++j) {
                if (&slots[j] != s && slots[j].data) {
                    const uintptr_t other = (uintptr_t)slots[j].data;
                    CHECK(start + s->size <= other || other + slots[j].size <= start);
                }
            }
            s->pattern = (unsigned char)step;
            memset(s->data, s->pattern, s->size);
        }
        CHECK(successes > SLOTS);
        for (size_t j = 0; j < SLOTS; ++j) {
            if (slots[j].data) {
                CHECK(intact(&slots[j]) && freeBlock(a, slots[j].data));
            }
        }
    }
    return true;
}

int main(int argc, char **argv)
{
    const struct {
        const char *name;
        bool (*run)(unsigned char *);
    } tests[] = {
        { "basic", basic }, { "best_fit", best_fit }, { "power_of_two", power_of_two },
        { "exhaustion", exhaustion }, { "stress", stress }
    };
    if (argc != 2) {
        return EXIT_FAILURE;
    }
    for (size_t i = 0; i < sizeof tests / sizeof tests[0]; ++i) {
        if (strcmp(argv[1], tests[i].name) == 0) {
            unsigned char *memory = reservePages(POOL);
            if (!memory) {
                return EXIT_FAILURE;
            }
            bool passed = tests[i].run(memory);
            return releasePages(memory, POOL) && passed ? EXIT_SUCCESS : EXIT_FAILURE;
        }
    }
    return EXIT_FAILURE;
}
