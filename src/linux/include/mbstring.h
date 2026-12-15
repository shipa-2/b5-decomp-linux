#pragma once
#include <strings.h>

inline int _mbsicmp(const unsigned char* lpLeft, const unsigned char* lpRight)
{
    return strcasecmp(reinterpret_cast<const char*>(lpLeft), reinterpret_cast<const char*>(lpRight));
}
