#pragma once
#include <cstdlib>
constexpr unsigned MALLOC_CAP_SPIRAM = 1, MALLOC_CAP_INTERNAL = 2, MALLOC_CAP_8BIT = 4;
inline void* heap_caps_malloc(size_t size, unsigned) { return std::malloc(size); }
inline void* heap_caps_aligned_alloc(size_t alignment, size_t size, unsigned) {
    void* result = nullptr;
    return posix_memalign(&result, alignment, size) == 0 ? result : nullptr;
}
inline void heap_caps_free(void* ptr) { std::free(ptr); }
inline size_t heap_caps_get_total_size(unsigned) { return 8 * 1024 * 1024; }
inline size_t heap_caps_get_free_size(unsigned) { return 7 * 1024 * 1024; }
