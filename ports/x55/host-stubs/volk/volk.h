// Host-only stand-in for the ThreadSanitizer tests, where VOLK is not
// installed: just the aligned allocation used by dsp/buffer.
#pragma once
#include <stdlib.h>
static inline size_t volk_get_alignment() { return 32; }
static inline void* volk_malloc(size_t size, size_t alignment) {
    void* memory = NULL;
    return posix_memalign(&memory, alignment, size ? size : 1) ? NULL : memory;
}
static inline void volk_free(void* memory) { free(memory); }
