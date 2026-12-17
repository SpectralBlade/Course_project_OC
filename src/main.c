#include "allocator.h"
#include "platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    MIB = 1024 * 1024,
    CAPACITY_POOL = MIB,
    TIMING_POOL = 8 * MIB,
    BATCH = 1024,
    RUNS = 11
};

typedef enum { FIXED, MIXED, FRAGMENTED } Workload;

typedef struct {
    double allocation[RUNS];
    double release[RUNS];
} Samples;

static const AllocatorKind kinds[] = { BEST_FIT, POWER_OF_TWO };
static const char *const labels[] = { "Best Fit", "Power 2^n" };

static size_t request_size(Workload workload, uint32_t *state)
{
    if (workload == FIXED) {
        return 64;
    }
    *state = (uint32_t)((uint64_t)*state * 1664525u + 1013904223u);
    return 1 + (*state >> 22);
}

static void print_fill(const char *scenario, size_t kind, size_t count, size_t payload)
{
    printf("%-17s %-11s %8zu %12zu %10.2f%%\n",
           scenario, labels[kind], count, payload,
           100.0 * (double)payload / CAPACITY_POOL);
}

static bool measure_capacity(void *memory, size_t kind, Workload workload)
{
    Allocator *a = createMemoryAllocator(memory, CAPACITY_POOL, kinds[kind]);
    if (!a) {
        return false;
    }
    size_t count = 0, payload = 0;
    uint32_t seed = 19;
    static void *fixed_blocks[CAPACITY_POOL / 64];
    for (;;) {
        const size_t request = request_size(workload, &seed);
        void *block = alloc(a, request);
        if (!block) {
            break;
        }
        if (request > CAPACITY_POOL - payload) {
            return false;
        }
        if (workload == FIXED) {
            fixed_blocks[count] = block;
        }
        ++count;
        payload += request;
    }
    if (count == 0) {
        return false;
    }
    if (workload == MIXED) {
        print_fill("1..1024 B", kind, count, payload);
        return true;
    }

    print_fill("64 B", kind, count, payload);
    while (count > 0) {
        if (!freeBlock(a, fixed_blocks[--count])) {
            return false;
        }
    }
    while (alloc(a, 200)) {
        ++count;
        if (count > CAPACITY_POOL / 200) {
            return false;
        }
    }
    print_fill("64 -> 200 B", kind, count, count * 200);
    return true;
}

static bool prepare_holes(Allocator *a, const size_t sizes[])
{
    void *holes[BATCH];
    for (size_t i = 0; i < BATCH; ++i) {
        holes[i] = alloc(a, sizes[BATCH - 1 - i]);
        if (!holes[i] || !alloc(a, 32)) {
            return false;
        }
    }
    for (size_t i = BATCH; i > 0; --i) {
        if (!freeBlock(a, holes[i - 1])) {
            return false;
        }
    }
    return true;
}

static bool time_batch(void *memory, AllocatorKind kind, Workload workload,
                       const size_t sizes[], double ns_per_tick,
                       double *allocation, double *release)
{
    memset(memory, 0, TIMING_POOL);
    Allocator *a = createMemoryAllocator(memory, TIMING_POOL, kind);
    if (!a || (workload == FRAGMENTED && !prepare_holes(a, sizes))) {
        return false;
    }

    void *blocks[BATCH];
    const int64_t t0 = timerTicks();
    for (size_t i = 0; i < BATCH; ++i) {
        blocks[i] = alloc(a, sizes[i]);
    }
    const int64_t t1 = timerTicks();
    for (size_t i = 0; i < BATCH; ++i) {
        if (!blocks[i]) {
            return false;
        }
    }
    const int64_t t2 = timerTicks();
    for (size_t i = BATCH; i > 0; --i) {
        if (!freeBlock(a, blocks[i - 1])) {
            return false;
        }
    }
    const int64_t t3 = timerTicks();
    if (t0 < 0 || t1 <= t0 || t2 < t1 || t3 <= t2) {
        return false;
    }
    *allocation = (double)(t1 - t0) * ns_per_tick / BATCH;
    *release = (double)(t3 - t2) * ns_per_tick / BATCH;
    return true;
}

static int compare_times(const void *left, const void *right)
{
    const double a = *(const double *)left;
    const double b = *(const double *)right;
    return (a > b) - (a < b);
}

static double median(double values[RUNS])
{
    qsort(values, RUNS, sizeof *values, compare_times);
    return values[RUNS / 2];
}

static bool measure_time(void *memory, Workload workload, double ns_per_tick)
{
    const char *const scenarios[] = { "64 B", "1..1024 B", "reuse holes" };
    size_t sizes[BATCH];
    uint32_t seed = 19;
    for (size_t i = 0; i < BATCH; ++i) {
        sizes[i] = request_size(workload, &seed);
    }

    Samples samples[2];
    for (size_t round = 0; round <= RUNS; ++round) {
        for (size_t j = 0; j < 2; ++j) {
            const size_t k = (round + j) % 2;
            double allocation, release;
            if (!time_batch(memory, kinds[k], workload, sizes, ns_per_tick,
                            &allocation, &release)) {
                return false;
            }
            if (round > 0) {
                samples[k].allocation[round - 1] = allocation;
                samples[k].release[round - 1] = release;
            }
        }
    }
    for (size_t k = 0; k < 2; ++k) {
        printf("%-17s %-11s %14.2f %14.2f\n", scenarios[workload], labels[k],
               median(samples[k].allocation), median(samples[k].release));
    }
    return true;
}

static bool benchmark(void *memory, int64_t frequency)
{
    printf("Variant 19 | Capacity: %d bytes | seed: 19\n", CAPACITY_POOL);
    puts("Scenario          Allocator     Blocks      Payload      Usage");
    for (size_t k = 0; k < 2; ++k) {
        if (!measure_capacity(memory, k, FIXED) || !measure_capacity(memory, k, MIXED)) {
            return false;
        }
    }
    printf("\nTime: median of %d runs, %d operations per batch, %d bytes\n",
           RUNS, BATCH, TIMING_POOL);
    puts("Scenario          Allocator         alloc ns        free ns");
    const double ns_per_tick = 1.0e9 / (double)frequency;
    return measure_time(memory, FIXED, ns_per_tick) &&
           measure_time(memory, MIXED, ns_per_tick) &&
           measure_time(memory, FRAGMENTED, ns_per_tick);
}

int main(void)
{
    const int64_t frequency = timerFrequency();
    if (frequency <= 0) {
        fputs("Timer frequency unavailable.\n", stderr);
        return EXIT_FAILURE;
    }
    void *memory = reservePages(TIMING_POOL);
    if (!memory) {
        return EXIT_FAILURE;
    }
    const bool success = benchmark(memory, frequency);
    if (!success) {
        fputs("Measurement failed: check pool capacity and timer.\n", stderr);
    }
    return releasePages(memory, TIMING_POOL) && success ? EXIT_SUCCESS : EXIT_FAILURE;
}
