#include <Windows.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace
{
    std::string Trim(std::string_view value)
    {
        const auto isSpace = [](unsigned char c) { return std::isspace(c) != 0; };
        while (!value.empty() && isSpace(value.front())) value.remove_prefix(1);
        while (!value.empty() && isSpace(value.back())) value.remove_suffix(1);
        return std::string(value);
    }

    bool EqualInsensitive(std::string_view a, std::string_view b)
    {
        return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(),
            [](unsigned char ac, unsigned char bc) {
                return std::tolower(ac) == std::tolower(bc);
            });
    }

    struct Entry
    {
        std::string mSection;
        std::string mKey;
        std::string mValue;
    };

    std::vector<Entry> ReadEntries(LPCSTR lpFileName)
    {
        std::ifstream file(lpFileName);
        std::vector<Entry> entries;
        std::string section;
        std::string line;
        while (std::getline(file, line))
        {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const std::string text = Trim(line);
            if (text.size() >= 2 && text.front() == '[' && text.back() == ']')
            {
                section = Trim(std::string_view(text).substr(1, text.size() - 2));
                continue;
            }
            if (text.empty() || text.front() == ';' || text.front() == '#') continue;
            const size_t equals = text.find('=');
            if (equals == std::string::npos) continue;
            entries.push_back({section, Trim(std::string_view(text).substr(0, equals)),
                               Trim(std::string_view(text).substr(equals + 1))});
        }
        return entries;
    }

    void CopyResult(const std::string& value, LPSTR lpReturnedString, DWORD luSize)
    {
        if (luSize == 0) return;
        const size_t count = std::min<size_t>(value.size(), luSize - 1);
        std::copy_n(value.begin(), count, lpReturnedString);
        lpReturnedString[count] = '\0';
    }
}

DWORD GetPrivateProfileStringA(LPCSTR lpAppName, LPCSTR lpKeyName, LPCSTR lpDefault,
                               LPSTR lpReturnedString, DWORD luSize, LPCSTR lpFileName)
{
    std::string value = lpDefault ? lpDefault : "";
    for (const Entry& entry : ReadEntries(lpFileName))
    {
        if (EqualInsensitive(entry.mSection, lpAppName) && EqualInsensitive(entry.mKey, lpKeyName))
        {
            value = entry.mValue;
            break;
        }
    }
    CopyResult(value, lpReturnedString, luSize);
    return luSize == 0 ? 0 : static_cast<DWORD>(std::min<size_t>(value.size(), luSize - 1));
}

UINT GetPrivateProfileIntA(LPCSTR lpAppName, LPCSTR lpKeyName, INT liDefault, LPCSTR lpFileName)
{
    char value[128];
    if (!GetPrivateProfileStringA(lpAppName, lpKeyName, "", value, sizeof(value), lpFileName))
        return static_cast<UINT>(liDefault);
    char* end = nullptr;
    errno = 0;
    const long parsed = std::strtol(value, &end, 0);
    return errno == 0 && end != value ? static_cast<UINT>(parsed) : static_cast<UINT>(liDefault);
}

DWORD GetPrivateProfileSectionA(LPCSTR lpAppName, LPSTR lpReturnedString, DWORD luSize,
                                LPCSTR lpFileName)
{
    if (luSize < 2) return 0;
    DWORD used = 0;
    for (const Entry& entry : ReadEntries(lpFileName))
    {
        if (!EqualInsensitive(entry.mSection, lpAppName)) continue;
        const std::string item = entry.mKey + "=" + entry.mValue;
        if (used + item.size() + 2 >= luSize) break;
        std::copy(item.begin(), item.end(), lpReturnedString + used);
        used += static_cast<DWORD>(item.size());
        lpReturnedString[used++] = '\0';
    }
    lpReturnedString[used++] = '\0';
    if (used == 1) lpReturnedString[used++] = '\0';
    return used - 2;
}

BOOL WritePrivateProfileStringA(LPCSTR lpAppName, LPCSTR lpKeyName, LPCSTR lpString,
                                LPCSTR lpFileName)
{
    std::ifstream input(lpFileName);
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(input, line))
    {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
    }

    const std::string replacement = std::string(lpKeyName) + "=" + (lpString ? lpString : "");
    bool inSection = false;
    bool sectionFound = false;
    bool written = false;
    for (size_t index = 0; index < lines.size(); ++index)
    {
        const std::string text = Trim(lines[index]);
        if (text.size() >= 2 && text.front() == '[' && text.back() == ']')
        {
            if (inSection && !written)
            {
                lines.insert(lines.begin() + index, replacement);
                written = true;
                break;
            }
            inSection = EqualInsensitive(Trim(std::string_view(text).substr(1, text.size() - 2)), lpAppName);
            sectionFound = sectionFound || inSection;
            continue;
        }
        if (!inSection) continue;
        const size_t equals = text.find('=');
        if (equals != std::string::npos &&
            EqualInsensitive(Trim(std::string_view(text).substr(0, equals)), lpKeyName))
        {
            lines[index] = replacement;
            written = true;
            break;
        }
    }
    if (!written && sectionFound) lines.push_back(replacement);
    if (!sectionFound)
    {
        if (!lines.empty() && !lines.back().empty()) lines.emplace_back();
        lines.push_back("[" + std::string(lpAppName) + "]");
        lines.push_back(replacement);
    }

    std::ofstream output(lpFileName, std::ios::trunc);
    if (!output) return FALSE;
    for (const std::string& outputLine : lines) output << outputLine << '\n';
    return output.good() ? TRUE : FALSE;
}
