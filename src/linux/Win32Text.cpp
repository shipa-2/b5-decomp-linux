#include <Windows.h>

#include <cstdint>
#include <cstring>

namespace
{
    bool NextUtf8(const unsigned char*& cursor, const unsigned char* end, std::uint32_t& codepoint)
    {
        if (cursor == end) return false;
        const unsigned char first = *cursor++;
        if (first < 0x80)
        {
            codepoint = first;
            return true;
        }
        unsigned needed;
        std::uint32_t value;
        if ((first & 0xe0) == 0xc0) { needed = 1; value = first & 0x1f; }
        else if ((first & 0xf0) == 0xe0) { needed = 2; value = first & 0x0f; }
        else if ((first & 0xf8) == 0xf0) { needed = 3; value = first & 0x07; }
        else return false;
        if (static_cast<std::size_t>(end - cursor) < needed) return false;
        while (needed--)
        {
            const unsigned char next = *cursor++;
            if ((next & 0xc0) != 0x80) return false;
            value = (value << 6) | (next & 0x3f);
        }
        codepoint = value;
        return true;
    }

    int WriteWide(std::uint32_t codepoint, wchar_t* output, int capacity, int index)
    {
        wchar_t units[2];
        int count = 1;
        if (codepoint <= 0xffff) units[0] = static_cast<wchar_t>(codepoint);
        else
        {
            codepoint -= 0x10000;
            units[0] = static_cast<wchar_t>(0xd800 + (codepoint >> 10));
            units[1] = static_cast<wchar_t>(0xdc00 + (codepoint & 0x3ff));
            count = 2;
        }
        if (output && index + count < capacity)
            for (int unit = 0; unit < count; ++unit) output[index + unit] = units[unit];
        return count;
    }
}

extern "C" int MultiByteToWideChar(UINT, DWORD, LPCSTR input, int inputLength, LPWSTR output, int outputCapacity)
{
    if (!input || inputLength < -1 || outputCapacity < 0) return 0;
    const unsigned char* cursor = reinterpret_cast<const unsigned char*>(input);
    const unsigned char* end = inputLength == -1 ? cursor + std::strlen(input) : cursor + inputLength;
    int written = 0;
    while (cursor < end)
    {
        std::uint32_t codepoint;
        if (!NextUtf8(cursor, end, codepoint)) return 0;
        written += WriteWide(codepoint, output, outputCapacity, written);
    }
    if (inputLength == -1)
    {
        if (output && written < outputCapacity) output[written] = 0;
        ++written;
    }
    return output && written > outputCapacity ? 0 : written;
}

extern "C" int WideCharToMultiByte(UINT, DWORD, LPCWSTR input, int inputLength, LPSTR output, int outputCapacity,
                                   LPCSTR, BOOL*)
{
    if (!input || inputLength < -1 || outputCapacity < 0) return 0;
    int written = 0;
    const bool nulTerminated = inputLength == -1;
    const wchar_t* cursor = input;
    while (nulTerminated ? *cursor : inputLength-- > 0)
    {
        std::uint32_t codepoint = static_cast<std::uint32_t>(*cursor++);
        if (codepoint >= 0xd800 && codepoint <= 0xdbff)
        {
            const std::uint32_t low = static_cast<std::uint32_t>(*cursor++);
            codepoint = 0x10000 + ((codepoint - 0xd800) << 10) + (low - 0xdc00);
        }
        unsigned char bytes[4];
        int count;
        if (codepoint < 0x80) { bytes[0] = static_cast<unsigned char>(codepoint); count = 1; }
        else if (codepoint < 0x800)
        {
            bytes[0] = 0xc0 | (codepoint >> 6); bytes[1] = 0x80 | (codepoint & 0x3f); count = 2;
        }
        else if (codepoint < 0x10000)
        {
            bytes[0] = 0xe0 | (codepoint >> 12); bytes[1] = 0x80 | ((codepoint >> 6) & 0x3f);
            bytes[2] = 0x80 | (codepoint & 0x3f); count = 3;
        }
        else
        {
            bytes[0] = 0xf0 | (codepoint >> 18); bytes[1] = 0x80 | ((codepoint >> 12) & 0x3f);
            bytes[2] = 0x80 | ((codepoint >> 6) & 0x3f); bytes[3] = 0x80 | (codepoint & 0x3f); count = 4;
        }
        if (output && written + count < outputCapacity) std::memcpy(output + written, bytes, count);
        written += count;
    }
    if (nulTerminated)
    {
        if (output && written < outputCapacity) output[written] = 0;
        ++written;
    }
    return output && written > outputCapacity ? 0 : written;
}
