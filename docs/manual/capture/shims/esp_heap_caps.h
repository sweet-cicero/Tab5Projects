#pragma once
#include <stddef.h>
#include <stdlib.h>

#ifndef MALLOC_CAP_SPIRAM
#define MALLOC_CAP_SPIRAM   (1 << 0)
#endif
#ifndef MALLOC_CAP_INTERNAL
#define MALLOC_CAP_INTERNAL (1 << 1)
#endif
#ifndef MALLOC_CAP_8BIT
#define MALLOC_CAP_8BIT     (1 << 2)
#endif

static inline void* heap_caps_malloc(size_t size, int) {
    return malloc(size);
}
