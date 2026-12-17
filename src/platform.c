#include "platform.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>

void *reservePages(size_t bytes)
{
    void *p = VirtualAlloc(NULL, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!p) {
        fprintf(stderr, "VirtualAlloc failed: %lu\n", GetLastError());
    }
    return p;
}

bool releasePages(void *memory)
{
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
