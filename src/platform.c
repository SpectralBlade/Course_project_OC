#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif

#include "platform.h"

#include <stdio.h>

#if defined(_WIN32)

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

void *reservePages(size_t bytes)
{
    void *p = VirtualAlloc(NULL, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!p) {
        fprintf(stderr, "VirtualAlloc failed: %lu\n", GetLastError());
    }
    return p;
}

bool releasePages(void *memory, size_t bytes)
{
    (void)bytes;
    if (!VirtualFree(memory, 0, MEM_RELEASE)) {
        fprintf(stderr, "VirtualFree failed: %lu\n", GetLastError());
        return false;
    }
    return true;
}

int64_t timerFrequency(void)
{
    LARGE_INTEGER frequency;
    return QueryPerformanceFrequency(&frequency) ? frequency.QuadPart : 0;
}

int64_t timerTicks(void)
{
    LARGE_INTEGER time;
    return QueryPerformanceCounter(&time) ? time.QuadPart : -1;
}

#elif defined(__linux__)

#include <sys/mman.h>
#include <time.h>

void *reservePages(size_t bytes)
{
    void *p = mmap(NULL, bytes, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) {
        perror("mmap");
        return NULL;
    }
    return p;
}

bool releasePages(void *memory, size_t bytes)
{
    if (munmap(memory, bytes) != 0) {
        perror("munmap");
        return false;
    }
    return true;
}

int64_t timerFrequency(void)
{
    return INT64_C(1000000000);
}

int64_t timerTicks(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) {
        return -1;
    }
    const int64_t frequency = timerFrequency();
    if (now.tv_sec < 0 || now.tv_sec > (INT64_MAX - now.tv_nsec) / frequency) {
        return -1;
    }
    return (int64_t)now.tv_sec * frequency + now.tv_nsec;
}

#else
#error Unsupported operating system
#endif
