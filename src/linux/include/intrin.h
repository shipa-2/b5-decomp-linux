#pragma once

#if defined(__clang__) || defined(__GNUC__)
#define __debugbreak() __builtin_trap()
#endif
