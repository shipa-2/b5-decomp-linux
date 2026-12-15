#pragma once

#include <cstdint>

#if defined(__clang__) || defined(__GNUC__)
#define __debugbreak() __builtin_trap()
#define _byteswap_ushort(value) __builtin_bswap16(static_cast<std::uint16_t>(value))
#define _byteswap_ulong(value) __builtin_bswap32(static_cast<std::uint32_t>(value))
#define _byteswap_uint64(value) __builtin_bswap64(static_cast<std::uint64_t>(value))
#endif

inline long _InterlockedIncrement(volatile long* value)
{
    return __atomic_add_fetch(value, 1, __ATOMIC_SEQ_CST);
}

inline long _InterlockedDecrement(volatile long* value)
{
    return __atomic_sub_fetch(value, 1, __ATOMIC_SEQ_CST);
}

inline long _InterlockedExchange(volatile long* target, long value)
{
    return __atomic_exchange_n(target, value, __ATOMIC_SEQ_CST);
}

inline long _InterlockedCompareExchange(volatile long* destination, long exchange, long comparand)
{
    __atomic_compare_exchange_n(destination, &comparand, exchange, false,
                                __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return comparand;
}
