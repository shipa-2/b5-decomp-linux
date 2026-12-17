#pragma once

#ifndef _WIN32

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <ctime>
#include <condition_variable>
#include <mutex>
#include <pthread.h>
#include <sched.h>
#include <strings.h>
#include <thread>
#include <unistd.h>

using BOOL = int;
using INT = int;
using SHORT = short;
using BYTE = unsigned char;
using WORD = unsigned short;
using DWORD = std::uint32_t;
using UINT = unsigned int;
using UINT32 = std::uint32_t;
using UINT64 = std::uint64_t;
using LONG = std::int32_t;
using ULONG = std::uint32_t;
using LONGLONG = long long;
using ULONGLONG = unsigned long long;
using __time64_t = std::int64_t;
using ULONG64 = std::uint64_t;
using PULONG64 = ULONG64*;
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
using HMONITOR = void*;
using HDC = void*;
using PVOID = void*;
using USHORT = unsigned short;
using SIZE_T = std::size_t;
using errno_t = int;
using rsize_t = std::size_t;
using LONG_PTR = std::intptr_t;
using ULONG_PTR = std::uintptr_t;
struct HKEY__;
using HKEY = HKEY__*;
using LPBYTE = BYTE*;
using LPVOID = void*;
using LPCVOID = const void*;
using LPSTR = char*;
using LPCSTR = const char*;
using LPWSTR = wchar_t*;
using LPCWSTR = const wchar_t*;
using WCHAR = wchar_t;

extern "C" {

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
#define WM_NULL 0x0000
#define WM_KEYDOWN 0x0100
#define WM_KEYUP 0x0101
#define WM_CHAR 0x0102
#define WM_SYSKEYDOWN 0x0104
#define WM_TEXTINPUT 0x8001
#endif
#ifndef FAILED
#define FAILED(result) (static_cast<HRESULT>(result) < 0)
#define SUCCEEDED(result) (static_cast<HRESULT>(result) >= 0)
#define S_OK 0
#define S_FALSE 1
#define E_PENDING static_cast<HRESULT>(0x8000000aL)
#define E_OUTOFMEMORY static_cast<HRESULT>(0x8007000eL)
#define E_POINTER static_cast<HRESULT>(0x80004003L)
#define E_NOINTERFACE static_cast<HRESULT>(0x80004002L)
#define E_UNEXPECTED static_cast<HRESULT>(0x8000ffffL)
#define E_NOTIMPL static_cast<HRESULT>(0x80004001L)
#define E_FAIL static_cast<HRESULT>(0x80004005L)
#endif
#ifndef ERROR_SUCCESS
#define ERROR_SUCCESS 0
#define ERROR_FILE_NOT_FOUND 2
#define ERROR_NO_MORE_FILES 18
#define ERROR_GEN_FAILURE 31
#define ERROR_NOT_SUPPORTED 50
#define ERROR_INVALID_PARAMETER 87
#define ERROR_INSUFFICIENT_BUFFER 122
#define ERROR_INVALID_DATA 13
#define ERROR_BAD_PATHNAME 161
#define ERROR_CLASS_ALREADY_EXISTS 1410
#define ERROR_INVALID_WINDOW_HANDLE 1400
#define ERROR_IO_PENDING 997
#define KEY_QUERY_VALUE 0x0001
#define KEY_READ 0x20019
#define REG_SZ 1
#define HKEY_LOCAL_MACHINE reinterpret_cast<HKEY>(0x80000002ULL)
#endif
#ifndef ZeroMemory
#define ZeroMemory(destination, length) std::memset((destination), 0, (length))
#endif

struct RECT
{
    LONG left;
    LONG top;
    LONG right;
    LONG bottom;
};

struct POINT
{
    LONG x;
    LONG y;
};

struct PALETTEENTRY
{
    BYTE peRed;
    BYTE peGreen;
    BYTE peBlue;
    BYTE peFlags;
};

struct LUID
{
    DWORD LowPart;
    LONG HighPart;
};

struct __attribute__((packed)) BITMAPFILEHEADER
{
    WORD bfType;
    DWORD bfSize;
    WORD bfReserved1;
    WORD bfReserved2;
    DWORD bfOffBits;
};

struct BITMAPINFOHEADER
{
    DWORD biSize;
    LONG biWidth;
    LONG biHeight;
    WORD biPlanes;
    WORD biBitCount;
    DWORD biCompression;
    DWORD biSizeImage;
    LONG biXPelsPerMeter;
    LONG biYPelsPerMeter;
    DWORD biClrUsed;
    DWORD biClrImportant;
};
#define BI_RGB 0
#define _S_IWRITE 0x0080
#define IMAGE_DOS_SIGNATURE 0x5a4d
#define IMAGE_NT_SIGNATURE 0x00004550
#define SW_SHOWNORMAL 1

struct IMAGE_DOS_HEADER
{
    WORD e_magic;
    WORD e_cblp;
    WORD e_cp;
    WORD e_crlc;
    WORD e_cparhdr;
    WORD e_minalloc;
    WORD e_maxalloc;
    WORD e_ss;
    WORD e_sp;
    WORD e_csum;
    WORD e_ip;
    WORD e_cs;
    WORD e_lfarlc;
    WORD e_ovno;
    WORD e_res[4];
    WORD e_oemid;
    WORD e_oeminfo;
    WORD e_res2[10];
    LONG e_lfanew;
};

struct IMAGE_NT_HEADERS
{
    DWORD Signature;
    struct
    {
        WORD Machine;
        WORD NumberOfSections;
        DWORD TimeDateStamp;
        DWORD PointerToSymbolTable;
        DWORD NumberOfSymbols;
        WORD SizeOfOptionalHeader;
        WORD Characteristics;
    } FileHeader;
    struct
    {
        WORD Magic;
        BYTE filler[54];
        DWORD SizeOfImage;
    } OptionalHeader;
};

struct RGNDATAHEADER
{
    DWORD dwSize;
    DWORD iType;
    DWORD nCount;
    DWORD nRgnSize;
    RECT rcBound;
};

struct RGNDATA
{
    RGNDATAHEADER rdh;
    char Buffer[1];
};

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
void PostQuitMessage(int liExitCode);
BOOL PostThreadMessageW(DWORD luThreadId, UINT luMessage, WPARAM luWParam, LPARAM liLParam);
BOOL PostMessageW(HWND lhWindow, UINT luMessage, WPARAM luWParam, LPARAM liLParam);
UINT MapVirtualKeyW(UINT luCode, UINT luMapType);
DWORD MsgWaitForMultipleObjectsEx(DWORD luCount, const HANDLE* lpHandles, DWORD luMilliseconds,
                                  DWORD luWakeMask, DWORD luFlags);

inline void Sleep(DWORD luMilliseconds)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(luMilliseconds));
}

#ifndef WINAPI
#define WINAPI
#define CALLBACK WINAPI
#endif
#ifndef CP_ACP
#define CP_ACP 0
#define CP_UTF8 65001
#endif
#ifndef _stricmp
#define _stricmp strcasecmp
#endif
#ifndef _strnicmp
#define _strnicmp strncasecmp
#endif
#ifndef strnicmp
#define strnicmp strncasecmp
#endif
#ifndef PeekMessage
#define PeekMessage PeekMessageW
#define DispatchMessage DispatchMessageW
#define VK_END 0x23
#endif
#ifndef _byteswap_ushort
#define _byteswap_ushort(value) __builtin_bswap16(static_cast<std::uint16_t>(value))
#define _byteswap_ulong(value) __builtin_bswap32(static_cast<std::uint32_t>(value))
#define _byteswap_uint64(value) __builtin_bswap64(static_cast<std::uint64_t>(value))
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

struct FILETIME
{
    DWORD dwLowDateTime;
    DWORD dwHighDateTime;
};

struct SYSTEMTIME
{
    WORD wYear;
    WORD wMonth;
    WORD wDayOfWeek;
    WORD wDay;
    WORD wHour;
    WORD wMinute;
    WORD wSecond;
    WORD wMilliseconds;
};

struct OVERLAPPED
{
    ULONG_PTR Internal;
    ULONG_PTR InternalHigh;
    DWORD Offset;
    DWORD OffsetHigh;
    HANDLE hEvent;
};
using LPOVERLAPPED = OVERLAPPED*;
using LPTHREAD_START_ROUTINE = DWORD(WINAPI*)(LPVOID);

#ifndef INVALID_HANDLE_VALUE
#define INVALID_HANDLE_VALUE reinterpret_cast<HANDLE>(static_cast<std::intptr_t>(-1))
#define GENERIC_READ 0x80000000u
#define GENERIC_WRITE 0x40000000u
#define FILE_APPEND_DATA 0x0004u
#define FILE_SHARE_READ 0x00000001u
#define FILE_SHARE_WRITE 0x00000002u
#define CREATE_NEW 1
#define CREATE_ALWAYS 2
#define OPEN_EXISTING 3
#define OPEN_ALWAYS 4
#define TRUNCATE_EXISTING 5
#define FILE_ATTRIBUTE_NORMAL 0x00000080u
#define FILE_ATTRIBUTE_DIRECTORY 0x00000010u
#define INVALID_FILE_ATTRIBUTES 0xffffffffu
#define FILE_BEGIN 0
#define FILE_CURRENT 1
#define FILE_END 2
#define MOVEFILE_REPLACE_EXISTING 0x00000001u
#define INFINITE 0xffffffffu
#define WAIT_OBJECT_0 0
#define WAIT_TIMEOUT 0x00000102u
#define WAIT_FAILED 0xffffffffu
#define QS_ALLINPUT 0x04ffu
#define MWMO_INPUTAVAILABLE 0x0004u
#define CREATE_SUSPENDED 0x00000004u
#define MUTEX_ALL_ACCESS 0x001f0001u
#define EVENT_MODIFY_STATE 0x0002u
#define SYNCHRONIZE 0x00100000u
#define MEM_COMMIT 0x00001000u
#define MEM_RESERVE 0x00002000u
#define MEM_RELEASE 0x00008000u
#define PAGE_READWRITE 0x04u
#define MemExtendedParameterAddressRequirements 1
#endif

struct MEM_ADDRESS_REQUIREMENTS
{
    PVOID LowestStartingAddress;
    PVOID HighestEndingAddress;
    SIZE_T Alignment;
};

struct MEM_EXTENDED_PARAMETER
{
    DWORD Type;
    PVOID Pointer;
};

struct MEMORYSTATUS
{
    DWORD dwLength;
    DWORD dwMemoryLoad;
    SIZE_T dwTotalPhys;
    SIZE_T dwAvailPhys;
    SIZE_T dwTotalPageFile;
    SIZE_T dwAvailPageFile;
    SIZE_T dwTotalVirtual;
    SIZE_T dwAvailVirtual;
};

LPVOID VirtualAlloc(LPVOID lpAddress, SIZE_T luSize, DWORD luAllocationType, DWORD luProtect);
BOOL VirtualFree(LPVOID lpAddress, SIZE_T luSize, DWORD luFreeType);
void GlobalMemoryStatus(MEMORYSTATUS* lpStatus);
BOOL IsBadReadPtr(const void* lpAddress, std::size_t luSize);
#ifndef _TRUNCATE
#define _TRUNCATE static_cast<std::size_t>(-1)
#endif

LPCSTR B5NativePath(LPCSTR path);
DWORD GetLastError();
void SetLastError(DWORD luError);
DWORD GetTickCount();
ULONGLONG GetTickCount64();
DWORD GetEnvironmentVariableA(LPCSTR lpName, LPSTR lpBuffer, DWORD luSize);
LPSTR GetCommandLineA();
void OutputDebugStringA(LPCSTR lpOutputString);
void MemoryBarrier();
USHORT CaptureStackBackTrace(DWORD luFramesToSkip, DWORD luFramesToCapture,
                             PVOID* lpBackTrace, DWORD* lpBackTraceHash);
int MultiByteToWideChar(UINT luCodePage, DWORD luFlags, LPCSTR lpMultiByte, int liMultiByte,
                        LPWSTR lpWideChar, int liWideChar);
int WideCharToMultiByte(UINT luCodePage, DWORD luFlags, LPCWSTR lpWideChar, int liWideChar,
                        LPSTR lpMultiByte, int liMultiByte, LPCSTR lpDefaultChar, BOOL* lpUsedDefaultChar);

inline void SecureZeroMemory(void* lpMemory, std::size_t luSize)
{
    volatile unsigned char* bytes = static_cast<volatile unsigned char*>(lpMemory);
    while (luSize--) *bytes++ = 0;
}

HANDLE CreateFileA(LPCSTR lpFileName, DWORD luDesiredAccess, DWORD luShareMode,
                   LPVOID lpSecurityAttributes, DWORD luCreationDisposition,
                   DWORD luFlagsAndAttributes, HANDLE lhTemplateFile);
BOOL ReadFile(HANDLE lhFile, LPVOID lpBuffer, DWORD luBytesToRead, DWORD* lpBytesRead,
              LPOVERLAPPED lpOverlapped);
BOOL WriteFile(HANDLE lhFile, LPCVOID lpBuffer, DWORD luBytesToWrite, DWORD* lpBytesWritten,
               LPOVERLAPPED lpOverlapped);
BOOL CloseHandle(HANDLE lhObject);
DWORD SetFilePointer(HANDLE lhFile, LONG liDistanceToMove, LONG* lpDistanceToMoveHigh,
                     DWORD luMoveMethod);
BOOL SetFilePointerEx(HANDLE lhFile, LARGE_INTEGER liDistanceToMove, LARGE_INTEGER* lpNewFilePointer,
                      DWORD luMoveMethod);
DWORD GetFileSize(HANDLE lhFile, DWORD* lpFileSizeHigh);
BOOL GetFileSizeEx(HANDLE lhFile, LARGE_INTEGER* lpFileSize);
BOOL FlushFileBuffers(HANDLE lhFile);
BOOL DeleteFileA(LPCSTR lpFileName);
BOOL MoveFileExA(LPCSTR lpExistingFileName, LPCSTR lpNewFileName, DWORD luFlags);
BOOL CreateDirectoryA(LPCSTR lpPathName, LPVOID lpSecurityAttributes);
DWORD GetFileAttributesA(LPCSTR lpFileName);
DWORD GetFullPathNameA(LPCSTR lpFileName, DWORD luBufferLength, LPSTR lpBuffer, LPSTR* lpFilePart);
DWORD GetCurrentDirectory(DWORD luBufferLength, LPSTR lpBuffer);
BOOL GetFileTime(HANDLE lhFile, FILETIME* lpCreationTime, FILETIME* lpLastAccessTime,
                 FILETIME* lpLastWriteTime);

HANDLE CreateEventA(LPVOID lpEventAttributes, BOOL lbManualReset, BOOL lbInitialState,
                    LPCSTR lpName);
HANDLE CreateEventW(LPVOID lpEventAttributes, BOOL lbManualReset, BOOL lbInitialState,
                    LPCWSTR lpName);
BOOL SetEvent(HANDLE lhEvent);
BOOL ResetEvent(HANDLE lhEvent);
DWORD WaitForSingleObject(HANDLE lhHandle, DWORD luMilliseconds);
HANDLE CreateMutexA(LPVOID lpMutexAttributes, BOOL lbInitialOwner, LPCSTR lpName);
HANDLE OpenMutex(DWORD luDesiredAccess, BOOL lbInheritHandle, LPCSTR lpName);
HANDLE OpenEventA(DWORD luDesiredAccess, BOOL lbInheritHandle, LPCSTR lpName);
SHORT GetAsyncKeyState(int liVirtualKey);
HWND GetForegroundWindow();
BOOL GetClientRect(HWND lhWindow, RECT* lpRect);
BOOL IsIconic(HWND lhWindow);
BOOL ShowWindow(HWND lhWindow, int liCommand);
DWORD GetWindowThreadProcessId(LPVOID lpWindow, DWORD* lpProcessId);
DWORD GetCurrentProcessId();
BOOL ReleaseMutex(HANDLE lhMutex);
HANDLE CreateThread(LPVOID lpThreadAttributes, SIZE_T luStackSize, LPTHREAD_START_ROUTINE lpStartAddress,
                    LPVOID lpParameter, DWORD luCreationFlags, DWORD* lpThreadId);
DWORD ResumeThread(HANDLE lhThread);

void GetSystemTime(SYSTEMTIME* lpSystemTime);
void GetLocalTime(SYSTEMTIME* lpSystemTime);
BOOL SystemTimeToFileTime(const SYSTEMTIME* lpSystemTime, FILETIME* lpFileTime);
BOOL FileTimeToSystemTime(const FILETIME* lpFileTime, SYSTEMTIME* lpSystemTime);
BOOL FileTimeToLocalFileTime(const FILETIME* lpFileTime, FILETIME* lpLocalFileTime);

DWORD GetPrivateProfileStringA(LPCSTR lpAppName, LPCSTR lpKeyName, LPCSTR lpDefault,
                               LPSTR lpReturnedString, DWORD luSize, LPCSTR lpFileName);
UINT GetPrivateProfileIntA(LPCSTR lpAppName, LPCSTR lpKeyName, INT liDefault, LPCSTR lpFileName);
DWORD GetPrivateProfileSectionA(LPCSTR lpAppName, LPSTR lpReturnedString, DWORD luSize,
                                LPCSTR lpFileName);
BOOL WritePrivateProfileStringA(LPCSTR lpAppName, LPCSTR lpKeyName, LPCSTR lpString,
                                LPCSTR lpFileName);

inline char* _strlwr(char* lpString)
{
    for (char* cursor = lpString; cursor && *cursor; ++cursor)
        *cursor = static_cast<char>(std::tolower(static_cast<unsigned char>(*cursor)));
    return lpString;
}

inline errno_t strcpy_s(char* lpDestination, rsize_t luSize, const char* lpSource)
{
    if (!lpDestination || !lpSource || luSize == 0) return 22;
    const size_t length = std::strlen(lpSource);
    if (length >= luSize)
    {
        lpDestination[0] = '\0';
        return 34;
    }
    std::memcpy(lpDestination, lpSource, length + 1);
    return 0;
}

inline errno_t strncpy_s(char* lpDestination, rsize_t luSize, const char* lpSource, rsize_t luCount)
{
    if (!lpDestination || !lpSource || luSize == 0) return 22;
    const size_t sourceLength = std::strlen(lpSource);
    const size_t length = luCount == _TRUNCATE ? sourceLength : std::min<size_t>(sourceLength, luCount);
    if (length >= luSize)
    {
        lpDestination[0] = '\0';
        return 34;
    }
    std::memcpy(lpDestination, lpSource, length);
    lpDestination[length] = '\0';
    return 0;
}

inline errno_t strncat_s(char* lpDestination, rsize_t luSize, const char* lpSource, rsize_t luCount)
{
    if (!lpDestination || !lpSource) return 22;
    const size_t destinationLength = std::strlen(lpDestination);
    const size_t sourceLength = std::strlen(lpSource);
    const size_t length = luCount == _TRUNCATE ? sourceLength : std::min<size_t>(sourceLength, luCount);
    if (destinationLength + length >= luSize) return 34;
    std::memcpy(lpDestination + destinationLength, lpSource, length);
    lpDestination[destinationLength + length] = '\0';
    return 0;
}

inline int vsprintf_s(char* lpBuffer, rsize_t luSize, const char* lpFormat, va_list lrArgs)
{
    return std::vsnprintf(lpBuffer, luSize, lpFormat, lrArgs);
}

inline int _vsnprintf_s(char* lpBuffer, rsize_t luSize, rsize_t, const char* lpFormat, va_list lrArgs)
{
    return std::vsnprintf(lpBuffer, luSize, lpFormat, lrArgs);
}

inline int _snprintf_s(char* lpBuffer, rsize_t luSize, rsize_t luCount, const char* lpFormat, ...)
{
    va_list args;
    va_start(args, lpFormat);
    const int result = _vsnprintf_s(lpBuffer, luSize, luCount, lpFormat, args);
    va_end(args);
    return result;
}

inline int localtime_s(std::tm* lpResult, const std::time_t* lpTime)
{
    return localtime_r(lpTime, lpResult) ? 0 : 22;
}

inline std::tm* _localtime64(const __time64_t* lpTime)
{
    const std::time_t value = static_cast<std::time_t>(*lpTime);
    return std::localtime(&value);
}

inline errno_t _strdate_s(char* lpBuffer, rsize_t luSize)
{
    if (luSize < 9) return 34;
    const std::time_t now = std::time(nullptr);
    std::tm local;
    localtime_r(&now, &local);
    return std::strftime(lpBuffer, luSize, "%m/%d/%y", &local) ? 0 : 34;
}

inline errno_t _strtime_s(char* lpBuffer, rsize_t luSize)
{
    if (luSize < 9) return 34;
    const std::time_t now = std::time(nullptr);
    std::tm local;
    localtime_r(&now, &local);
    return std::strftime(lpBuffer, luSize, "%H:%M:%S", &local) ? 0 : 34;
}

inline UINT rand_s(unsigned int* lpValue)
{
    static thread_local unsigned seed = static_cast<unsigned>(std::time(nullptr)) ^ static_cast<unsigned>(pthread_self());
    *lpValue = static_cast<unsigned>(rand_r(&seed));
    return 0;
}

inline LONG RegOpenKeyExA(HKEY, LPCSTR, DWORD, DWORD, HKEY* lpResult)
{
    if (lpResult) *lpResult = nullptr;
    return ERROR_FILE_NOT_FOUND;
}

inline LONG RegQueryValueExA(HKEY, LPCSTR, LPVOID, DWORD* lpType, LPBYTE, DWORD* lpSize)
{
    if (lpType) *lpType = 0;
    if (lpSize) *lpSize = 0;
    return ERROR_FILE_NOT_FOUND;
}

inline LONG RegCloseKey(HKEY)
{
    return ERROR_SUCCESS;
}

struct CRITICAL_SECTION
{
    std::atomic<pthread_t> mOwner{0};
    std::atomic<UINT> mRecursion{0};
};
using SRWLOCK = pthread_rwlock_t;
#define SRWLOCK_INIT PTHREAD_RWLOCK_INITIALIZER

inline void InitializeSRWLock(SRWLOCK* lpLock) { pthread_rwlock_init(lpLock, nullptr); }
inline void AcquireSRWLockExclusive(SRWLOCK* lpLock) { pthread_rwlock_wrlock(lpLock); }
inline void ReleaseSRWLockExclusive(SRWLOCK* lpLock) { pthread_rwlock_unlock(lpLock); }
inline void AcquireSRWLockShared(SRWLOCK* lpLock) { pthread_rwlock_rdlock(lpLock); }
inline void ReleaseSRWLockShared(SRWLOCK* lpLock) { pthread_rwlock_unlock(lpLock); }

struct CONDITION_VARIABLE
{
    std::mutex mMutex;
    std::condition_variable mCondition;
};
#define CONDITION_VARIABLE_INIT {}

inline BOOL SleepConditionVariableSRW(CONDITION_VARIABLE* lpCondition, SRWLOCK* lpLock, DWORD luMilliseconds, ULONG)
{
    std::unique_lock lock(lpCondition->mMutex);
    pthread_rwlock_unlock(lpLock);
    const bool awakened = luMilliseconds == INFINITE
        ? (lpCondition->mCondition.wait(lock), true)
        : lpCondition->mCondition.wait_for(lock, std::chrono::milliseconds(luMilliseconds)) == std::cv_status::no_timeout;
    pthread_rwlock_wrlock(lpLock);
    return awakened ? TRUE : FALSE;
}

inline void WakeConditionVariable(CONDITION_VARIABLE* lpCondition) { lpCondition->mCondition.notify_one(); }
inline void WakeAllConditionVariable(CONDITION_VARIABLE* lpCondition) { lpCondition->mCondition.notify_all(); }

BOOL TryEnterCriticalSection(CRITICAL_SECTION* lpCriticalSection);

inline void InitializeCriticalSection(CRITICAL_SECTION* lpCriticalSection)
{
    lpCriticalSection->mOwner.store(0, std::memory_order_relaxed);
    lpCriticalSection->mRecursion.store(0, std::memory_order_relaxed);
}

inline long RtlInitializeCriticalSection(void* lpCriticalSection)
{
    InitializeCriticalSection(static_cast<CRITICAL_SECTION*>(lpCriticalSection));
    return 0;
}

inline void DeleteCriticalSection(CRITICAL_SECTION*)
{
}

long RtlDeleteCriticalSection(void* lpCriticalSection);

inline void EnterCriticalSection(CRITICAL_SECTION* lpCriticalSection)
{
    const pthread_t self = pthread_self();
    if (lpCriticalSection->mOwner.load(std::memory_order_relaxed) == self)
    {
        lpCriticalSection->mRecursion.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    pthread_t expected = 0;
    while (!lpCriticalSection->mOwner.compare_exchange_weak(expected, self,
           std::memory_order_acquire, std::memory_order_relaxed))
        expected = 0;
    lpCriticalSection->mRecursion.store(1, std::memory_order_relaxed);
}

inline void RtlEnterCriticalSection(void* lpCriticalSection)
{
    EnterCriticalSection(static_cast<CRITICAL_SECTION*>(lpCriticalSection));
}

inline void LeaveCriticalSection(CRITICAL_SECTION* lpCriticalSection)
{
    if (lpCriticalSection->mRecursion.fetch_sub(1, std::memory_order_release) == 1)
        lpCriticalSection->mOwner.store(0, std::memory_order_release);
}

inline void RtlLeaveCriticalSection(void* lpCriticalSection)
{
    LeaveCriticalSection(static_cast<CRITICAL_SECTION*>(lpCriticalSection));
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

extern "C++" {

inline LONG InterlockedIncrement(LONG volatile* lpAddend)
{
    return __atomic_add_fetch(lpAddend, 1, __ATOMIC_SEQ_CST);
}

inline long InterlockedIncrement(long volatile* lpAddend)
{
    return __atomic_add_fetch(lpAddend, 1, __ATOMIC_SEQ_CST);
}

inline long InterlockedDecrement(long volatile* lpAddend)
{
    return __atomic_sub_fetch(lpAddend, 1, __ATOMIC_SEQ_CST);
}

inline LONG InterlockedDecrement(LONG volatile* lpAddend)
{
    return __atomic_sub_fetch(lpAddend, 1, __ATOMIC_SEQ_CST);
}

inline long InterlockedExchange(long volatile* lpTarget, long liValue)
{
    return __atomic_exchange_n(lpTarget, liValue, __ATOMIC_SEQ_CST);
}

inline LONG InterlockedExchange(LONG volatile* lpTarget, LONG liValue)
{
    return __atomic_exchange_n(lpTarget, liValue, __ATOMIC_SEQ_CST);
}

inline long InterlockedCompareExchange(long volatile* lpDestination, long liExchange, long liComparand)
{
    __atomic_compare_exchange_n(lpDestination, &liComparand, liExchange, false,
                                __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return liComparand;
}

inline LONG InterlockedCompareExchange(LONG volatile* lpDestination, LONG liExchange, LONG liComparand)
{
    __atomic_compare_exchange_n(lpDestination, &liComparand, liExchange, false,
                                __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return liComparand;
}

inline long long InterlockedCompareExchange(long long volatile* lpDestination, long long liExchange,
                                            long long liComparand)
{
    __atomic_compare_exchange_n(lpDestination, &liComparand, liExchange, false,
                                __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return liComparand;
}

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

HMODULE LoadLibraryA(LPCSTR lpFileName);
HMODULE LoadLibraryW(LPCWSTR lpFileName);
BOOL FreeLibrary(HMODULE lhModule);

inline HMODULE GetModuleHandleA(LPCSTR)
{
    return nullptr;
}

inline HMODULE GetModuleHandleW(LPCWSTR)
{
    return nullptr;
}

inline HANDLE GetCurrentProcess()
{
    return INVALID_HANDLE_VALUE;
}

inline void TerminateProcess(HANDLE, UINT luExitCode)
{
    std::_Exit(static_cast<int>(luExitCode));
}

inline void DebugBreak()
{
    __builtin_trap();
}

void* GetProcAddress(HMODULE lhModule, LPCSTR lpProcName);

}

#endif
