#ifndef COURSE_ALLOCATOR_H
#define COURSE_ALLOCATOR_H

#include <stdbool.h>
#include <stddef.h>

typedef struct Allocator Allocator;

typedef enum {
    BEST_FIT,
    POWER_OF_TWO
} AllocatorKind;

Allocator *createMemoryAllocator(void *realMemory, size_t memory_size,
                                 AllocatorKind kind);

void *alloc(Allocator *allocator, size_t block_size);

bool freeBlock(Allocator *allocator, void *block);

#endif
