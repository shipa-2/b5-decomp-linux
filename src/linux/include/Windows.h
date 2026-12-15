#pragma once

#ifndef _WIN32

#include <chrono>
#include <cstddef>
#include <cstring>
#include <cstdint>
#include <pthread.h>
#include <sched.h>
#include <strings.h>
#include <thread>
#include <unistd.h>

using BOOL = int;
using INT = int;
using BYTE = unsigned char;
using WORD = unsigned short;
using DWORD = std::uint32_t;
using UINT = unsigned int;
using LONG = std::int32_t;
using ULONG = std::uint32_t;
using LONGLONG = long long;
using ULONGLONG = unsigned long long;
using ULONG64 = std::uint64_t;
using PULONG64 = ULONG64*;
using ULONG_PTR = std::uintptr_t;
using HRESULT = std::int32_t;
using WPARAM = std::uintptr_t;
using LPARAM = std::intptr_t;
using LRESULT = std::intptr_t;
using HANDLE = void*;
struct HWND__;
using HWND = HWND__*;
struct HINSTANCE__;
using HINSTANCE = HINSTANCE__*;
using HMODULE = void*;
struct HKEY__;
using HKEY = HKEY__*;
using LPBYTE = BYTE*;
using LPVOID = void*;
using LPCVOID = const void*;
using LPSTR = char*;
using LPCSTR = const char*;
using LPWSTR = wchar_t*;
using LPCWSTR = const wchar_t*;

#ifndef TRUE
#define TRUE 1
#endif
#ifndef FALSE
#define FALSE 0
#endif
#ifndef MAX_PATH
#define MAX_PATH 260
#endif
#ifndef PM_REMOVE
#define PM_REMOVE 0x0001
#endif
#ifndef WM_QUIT
#define WM_QUIT 0x0012
#endif
#ifndef ERROR_SUCCESS
#define ERROR_SUCCESS 0
#define ERROR_FILE_NOT_FOUND 2
#define KEY_QUERY_VALUE 0x0001
#define KEY_READ 0x20019
#define REG_SZ 1
#define HKEY_LOCAL_MACHINE reinterpret_cast<HKEY>(0x80000002ULL)
#endif
#ifndef ZeroMemory
#define ZeroMemory(destination, length) std::memset((destination), 0, (length))
#endif

struct tagMSG
{
    HWND hwnd;
    UINT message;
    WPARAM wParam;
    LPARAM lParam;
    DWORD time;
    LONG ptX;
    LONG ptY;
};
using MSG = tagMSG;

BOOL PeekMessageW(MSG* lpMsg, HWND hWnd, UINT luMsgFilterMin, UINT luMsgFilterMax, UINT luRemoveMsg);
BOOL TranslateMessage(const MSG* lpMsg);
LRESULT DispatchMessageW(const MSG* lpMsg);

inline void Sleep(DWORD luMilliseconds)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(luMilliseconds));
}

#ifndef WINAPI
#define WINAPI
#endif
#ifndef _stricmp
#define _stricmp strcasecmp
#endif
#ifndef _strnicmp
#define _strnicmp strncasecmp
#endif

union LARGE_INTEGER
{
    struct
    {
        DWORD LowPart;
        LONG HighPart;
    };
    LONGLONG QuadPart;
};

struct PROCESSOR_NUMBER
{
    WORD Group;
    BYTE Number;
    BYTE Reserved;
};

DWORD GetPrivateProfileStringA(LPCSTR lpAppName, LPCSTR lpKeyName, LPCSTR lpDefault,
                               LPSTR lpReturnedString, DWORD luSize, LPCSTR lpFileName);
UINT GetPrivateProfileIntA(LPCSTR lpAppName, LPCSTR lpKeyName, INT liDefault, LPCSTR lpFileName);
DWORD GetPrivateProfileSectionA(LPCSTR lpAppName, LPSTR lpReturnedString, DWORD luSize,
                                LPCSTR lpFileName);
BOOL WritePrivateProfileStringA(LPCSTR lpAppName, LPCSTR lpKeyName, LPCSTR lpString,
                                LPCSTR lpFileName);

using CRITICAL_SECTION = pthread_mutex_t;

inline void InitializeCriticalSection(CRITICAL_SECTION* lpCriticalSection)
{
    pthread_mutex_init(lpCriticalSection, nullptr);
}

inline void DeleteCriticalSection(CRITICAL_SECTION* lpCriticalSection)
{
    pthread_mutex_destroy(lpCriticalSection);
}

inline void EnterCriticalSection(CRITICAL_SECTION* lpCriticalSection)
{
    pthread_mutex_lock(lpCriticalSection);
}

inline void LeaveCriticalSection(CRITICAL_SECTION* lpCriticalSection)
{
    pthread_mutex_unlock(lpCriticalSection);
}

inline BOOL QueryPerformanceCounter(LARGE_INTEGER* lpPerformanceCount)
{
    lpPerformanceCount->QuadPart = std::chrono::steady_clock::now().time_since_epoch().count();
    return TRUE;
}

inline BOOL QueryPerformanceFrequency(LARGE_INTEGER* lpFrequency)
{
    lpFrequency->QuadPart = std::chrono::steady_clock::period::den;
    return TRUE;
}

inline DWORD GetCurrentThreadId()
{
    return static_cast<DWORD>(pthread_self());
}

inline HANDLE GetCurrentThread()
{
    return reinterpret_cast<HANDLE>(pthread_self());
}

inline void GetCurrentProcessorNumberEx(PROCESSOR_NUMBER* lpProcessor)
{
    lpProcessor->Group = 0;
    lpProcessor->Number = static_cast<BYTE>(sched_getcpu());
    lpProcessor->Reserved = 0;
}

inline LONG InterlockedIncrement(LONG volatile* lpAddend)
{
    return __atomic_add_fetch(lpAddend, 1, __ATOMIC_SEQ_CST);
}

inline DWORD GetModuleFileNameA(HMODULE, LPSTR lpFilename, DWORD luSize)
{
    if (luSize == 0) return 0;
    const ssize_t liLength = readlink("/proc/self/exe", lpFilename, luSize - 1);
    if (liLength < 0)
    {
        lpFilename[0] = '\0';
        return 0;
    }
    lpFilename[liLength] = '\0';
    return static_cast<DWORD>(liLength);
}

inline HMODULE GetModuleHandleA(LPCSTR)
{
    return nullptr;
}

inline void* GetProcAddress(HMODULE, LPCSTR)
{
    return nullptr;
}

#endif
