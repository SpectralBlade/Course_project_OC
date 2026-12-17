#ifndef COURSE_PLATFORM_H
#define COURSE_PLATFORM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void *reservePages(size_t bytes);
bool releasePages(void *memory, size_t bytes);
int64_t timerFrequency(void);
int64_t timerTicks(void);

#endif
