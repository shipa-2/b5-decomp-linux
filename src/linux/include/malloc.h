#pragma once

#include <cstdlib>

inline void* _aligned_malloc(std::size_t size, std::size_t alignment)
{
    void* memory = nullptr;
    return posix_memalign(&memory, alignment, size) == 0 ? memory : nullptr;
}

inline void _aligned_free(void* memory)
{
    std::free(memory);
}
