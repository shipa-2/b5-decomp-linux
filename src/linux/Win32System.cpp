#include <Windows.h>
#include "LinuxMessage.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <dlfcn.h>
#include <execinfo.h>
#include <fcntl.h>
#include <fstream>
#include <limits.h>
#include <mutex>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/sysinfo.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace
{
    thread_local DWORD glLastError = 0;
    std::atomic<DWORD> gNextThreadId{1};
    std::mutex gMessageMutex;
    std::vector<MSG> gMessages;
    void (*gpMessagePump)() = nullptr;
    std::mutex gMappingMutex;
    std::unordered_map<void*, std::size_t> gMappings;

    enum class HandleKind { File, Event, Mutex, IpcMutex, Thread };

    struct EventState
    {
        std::mutex mMutex;
        std::condition_variable mCondition;
        bool mbManualReset = false;
        bool mbSignalled = false;
    };

    struct ThreadState
    {
        std::mutex mMutex;
        std::condition_variable mCondition;
        std::thread mThread;
        bool mbComplete = false;
        bool mbStarted = false;
        bool mbDetached = false;
        LPTHREAD_START_ROUTINE mpEntry = nullptr;
        LPVOID mpParameter = nullptr;
        DWORD muThreadId = 0;
    };

    struct NativeHandle
    {
        HandleKind meKind;
        int miFd = -1;
        EventState* mpEvent = nullptr;
        std::recursive_mutex* mpMutex = nullptr;
        ThreadState* mpThread = nullptr;
    };

    NativeHandle* Native(HANDLE handle)
    {
        return static_cast<NativeHandle*>(handle);
    }

    template <typename T>
    HANDLE MakeHandle(HandleKind kind, T* state)
    {
        NativeHandle* handle = new NativeHandle;
        Native(handle)->meKind = kind;
        if constexpr (std::is_same_v<T, EventState>) Native(handle)->mpEvent = state;
        if constexpr (std::is_same_v<T, ThreadState>) Native(handle)->mpThread = state;
        return handle;
    }

    void RunThread(ThreadState* state)
    {
        {
            std::unique_lock lock(state->mMutex);
            state->mCondition.wait(lock, [state] { return state->mbStarted; });
        }
        state->mpEntry(state->mpParameter);
        {
            std::lock_guard lock(state->mMutex);
            state->mbComplete = true;
        }
        state->mCondition.notify_all();
        bool detached;
        {
            std::lock_guard lock(state->mMutex);
            detached = state->mbDetached;
        }
        if (detached) delete state;
    }

    std::string NativePath(LPCSTR path)
    {
        std::string result = path ? path : "";
        std::replace(result.begin(), result.end(), '\\', '/');
        struct stat status;
        if (result.empty() || stat(result.c_str(), &status) == 0) return result;

        std::string resolved = result.front() == '/' ? "/" : ".";
        size_t offset = result.front() == '/' ? 1 : 0;
        while (offset < result.size())
        {
            const size_t separator = result.find('/', offset);
            const std::string component = result.substr(offset, separator == std::string::npos
                ? std::string::npos : separator - offset);
            const std::string prefix = resolved == "." || resolved == "/" ? resolved : resolved + "/";
            const std::string exact = prefix == "." ? "./" + component : prefix + component;
            if (stat(exact.c_str(), &status) == 0)
                resolved = exact;
            else
            {
                DIR* directory = opendir(resolved.c_str());
                bool found = false;
                if (directory)
                {
                    while (dirent* entry = readdir(directory))
                    {
                        if (strcasecmp(entry->d_name, component.c_str()) == 0)
                        {
                            resolved = prefix == "." ? std::string("./") + entry->d_name : prefix + entry->d_name;
                            found = true;
                            break;
                        }
                    }
                    closedir(directory);
                }
                if (!found) resolved = exact;
            }
            if (separator == std::string::npos) break;
            offset = separator + 1;
        }
        return resolved.front() == '/' ? resolved : resolved.substr(2);
    }

    int OpenFlags(DWORD access, DWORD disposition)
    {
        int flags;
        if ((access & (GENERIC_READ | GENERIC_WRITE)) == (GENERIC_READ | GENERIC_WRITE)) flags = O_RDWR;
        else if (access & (GENERIC_WRITE | FILE_APPEND_DATA)) flags = O_WRONLY;
        else flags = O_RDONLY;
        if (access & FILE_APPEND_DATA) flags |= O_APPEND;
        switch (disposition)
        {
        case CREATE_NEW: flags |= O_CREAT | O_EXCL; break;
        case CREATE_ALWAYS: flags |= O_CREAT | O_TRUNC; break;
        case OPEN_EXISTING: break;
        case OPEN_ALWAYS: flags |= O_CREAT; break;
        case TRUNCATE_EXISTING: flags |= O_TRUNC; break;
        default: errno = EINVAL; return -1;
        }
        return flags;
    }

    ULONGLONG FileTimeValue(const FILETIME& value)
    {
        return (static_cast<ULONGLONG>(value.dwHighDateTime) << 32) | value.dwLowDateTime;
    }

    FILETIME FileTimeFromTicks(ULONGLONG ticks)
    {
        return {static_cast<DWORD>(ticks), static_cast<DWORD>(ticks >> 32)};
    }

    constexpr ULONGLONG KU_FILETIME_UNIX_EPOCH = 116444736000000000ULL;

    FILETIME FileTimeFromSystemClock(std::chrono::system_clock::time_point point)
    {
        const auto ticks = std::chrono::duration_cast<std::chrono::nanoseconds>(point.time_since_epoch()).count() / 100;
        return FileTimeFromTicks(static_cast<ULONGLONG>(ticks) + KU_FILETIME_UNIX_EPOCH);
    }

    void FillSystemTime(SYSTEMTIME* output, const std::tm& brokenDown, WORD milliseconds)
    {
        output->wYear = static_cast<WORD>(brokenDown.tm_year + 1900);
        output->wMonth = static_cast<WORD>(brokenDown.tm_mon + 1);
        output->wDayOfWeek = static_cast<WORD>(brokenDown.tm_wday);
        output->wDay = static_cast<WORD>(brokenDown.tm_mday);
        output->wHour = static_cast<WORD>(brokenDown.tm_hour);
        output->wMinute = static_cast<WORD>(brokenDown.tm_min);
        output->wSecond = static_cast<WORD>(brokenDown.tm_sec);
        output->wMilliseconds = milliseconds;
    }

    std::string WideToUtf8(LPCWSTR text)
    {
        std::string result;
        if (!text) return result;
        while (*text)
        {
            const uint32_t codepoint = static_cast<uint32_t>(*text++);
            if (codepoint < 0x80) result.push_back(static_cast<char>(codepoint));
            else if (codepoint < 0x800)
            {
                result.push_back(static_cast<char>(0xc0 | (codepoint >> 6)));
                result.push_back(static_cast<char>(0x80 | (codepoint & 0x3f)));
            }
            else
            {
                result.push_back(static_cast<char>(0xe0 | (codepoint >> 12)));
                result.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3f)));
                result.push_back(static_cast<char>(0x80 | (codepoint & 0x3f)));
            }
        }
        return result;
    }

    std::string LockPath(LPCSTR name)
    {
        std::string safe = name ? name : "BurnoutParadiseexe";
        std::replace(safe.begin(), safe.end(), '\\', '_');
        std::replace(safe.begin(), safe.end(), '/', '_');
        return "/tmp/" + safe + ".lock";
    }
}

LPCSTR B5NativePath(LPCSTR path)
{
    static thread_local std::string resolved;
    resolved = NativePath(path);
    return resolved.c_str();
}

DWORD GetLastError() { return glLastError; }
void SetLastError(DWORD error) { glLastError = error; }

ULONGLONG GetTickCount64()
{
    return static_cast<ULONGLONG>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}

DWORD GetTickCount() { return static_cast<DWORD>(GetTickCount64()); }

DWORD GetEnvironmentVariableA(LPCSTR name, LPSTR buffer, DWORD size)
{
    const char* value = std::getenv(name);
    if (!value)
    {
        glLastError = ERROR_FILE_NOT_FOUND;
        return 0;
    }
    const DWORD length = static_cast<DWORD>(std::strlen(value));
    if (!buffer || size == 0) return length + 1;
    if (size <= length)
    {
        if (size) buffer[0] = '\0';
        return length + 1;
    }
    std::memcpy(buffer, value, length + 1);
    return length;
}

LPSTR GetCommandLineA()
{
    static std::string commandLine;
    static std::once_flag once;
    std::call_once(once, []
    {
        std::ifstream input("/proc/self/cmdline", std::ios::binary);
        std::string argument;
        bool first = true;
        while (std::getline(input, argument, '\0'))
        {
            if (!first) commandLine.push_back(' ');
            if (argument.find_first_of(" \t\"") != std::string::npos)
                commandLine += "\"" + argument + "\"";
            else commandLine += argument;
            first = false;
        }
    });
    return commandLine.data();
}

void OutputDebugStringA(LPCSTR text)
{
    if (text) std::fputs(text, stderr);
}

void MemoryBarrier() { std::atomic_thread_fence(std::memory_order_seq_cst); }

HANDLE CreateFileA(LPCSTR fileName, DWORD access, DWORD, LPVOID, DWORD disposition, DWORD, HANDLE)
{
    const int flags = OpenFlags(access, disposition);
    const int fd = flags < 0 ? -1 : open(NativePath(fileName).c_str(), flags, 0666);
    if (fd < 0)
    {
        glLastError = errno;
        return INVALID_HANDLE_VALUE;
    }
    NativeHandle* handle = new NativeHandle;
    Native(handle)->meKind = HandleKind::File;
    Native(handle)->miFd = fd;
    return handle;
}

BOOL ReadFile(HANDLE handle, LPVOID buffer, DWORD bytesToRead, DWORD* bytesRead, LPOVERLAPPED)
{
    if (!handle || handle == INVALID_HANDLE_VALUE || Native(handle)->meKind != HandleKind::File)
    {
        glLastError = EBADF;
        return FALSE;
    }
    ssize_t result;
    do result = read(Native(handle)->miFd, buffer, bytesToRead); while (result < 0 && errno == EINTR);
    if (result < 0)
    {
        glLastError = errno;
        return FALSE;
    }
    if (bytesRead) *bytesRead = static_cast<DWORD>(result);
    return TRUE;
}

BOOL WriteFile(HANDLE handle, LPCVOID buffer, DWORD bytesToWrite, DWORD* bytesWritten, LPOVERLAPPED)
{
    if (!handle || handle == INVALID_HANDLE_VALUE || Native(handle)->meKind != HandleKind::File)
    {
        glLastError = EBADF;
        return FALSE;
    }
    ssize_t result;
    do result = write(Native(handle)->miFd, buffer, bytesToWrite); while (result < 0 && errno == EINTR);
    if (result < 0)
    {
        glLastError = errno;
        return FALSE;
    }
    if (bytesWritten) *bytesWritten = static_cast<DWORD>(result);
    return TRUE;
}

BOOL CloseHandle(HANDLE handle)
{
    if (!handle || handle == INVALID_HANDLE_VALUE)
    {
        glLastError = EBADF;
        return FALSE;
    }
    switch (Native(handle)->meKind)
    {
    case HandleKind::File:
    case HandleKind::IpcMutex:
        if (Native(handle)->miFd >= 0 && close(Native(handle)->miFd) != 0)
        {
            glLastError = errno;
            return FALSE;
        }
        break;
    case HandleKind::Event: delete Native(handle)->mpEvent; break;
    case HandleKind::Mutex: delete Native(handle)->mpMutex; break;
    case HandleKind::Thread:
    {
        ThreadState* thread = Native(handle)->mpThread;
        if (thread->mThread.joinable())
        {
            std::lock_guard lock(thread->mMutex);
            if (thread->mbComplete) thread->mThread.join();
            else
            {
                thread->mThread.detach();
                thread->mbDetached = true;
            }
        }
        if (!thread->mbDetached) delete thread;
        break;
    }
    }
    delete Native(handle);
    return TRUE;
}

BOOL SetFilePointerEx(HANDLE handle, LARGE_INTEGER distance, LARGE_INTEGER* newPointer, DWORD method)
{
    if (!handle || handle == INVALID_HANDLE_VALUE || Native(handle)->meKind != HandleKind::File)
    {
        glLastError = EBADF;
        return FALSE;
    }
    const off_t result = lseek(Native(handle)->miFd, static_cast<off_t>(distance.QuadPart), static_cast<int>(method));
    if (result < 0)
    {
        glLastError = errno;
        return FALSE;
    }
    if (newPointer) newPointer->QuadPart = result;
    return TRUE;
}

DWORD SetFilePointer(HANDLE handle, LONG distance, LONG* distanceHigh, DWORD method)
{
    LONGLONG offset = distance;
    if (distanceHigh) offset |= static_cast<LONGLONG>(*distanceHigh) << 32;
    LARGE_INTEGER request;
    request.QuadPart = offset;
    LARGE_INTEGER result;
    if (!SetFilePointerEx(handle, request, &result, method)) return 0xffffffffu;
    if (distanceHigh) *distanceHigh = result.HighPart;
    return result.LowPart;
}

BOOL GetFileSizeEx(HANDLE handle, LARGE_INTEGER* size)
{
    if (!handle || handle == INVALID_HANDLE_VALUE || Native(handle)->meKind != HandleKind::File || !size)
    {
        glLastError = EBADF;
        return FALSE;
    }
    struct stat status;
    if (fstat(Native(handle)->miFd, &status) != 0)
    {
        glLastError = errno;
        return FALSE;
    }
    size->QuadPart = status.st_size;
    return TRUE;
}

DWORD GetFileSize(HANDLE handle, DWORD* sizeHigh)
{
    LARGE_INTEGER size;
    if (!GetFileSizeEx(handle, &size)) return 0xffffffffu;
    if (sizeHigh) *sizeHigh = size.HighPart;
    return size.LowPart;
}

BOOL FlushFileBuffers(HANDLE handle)
{
    if (!handle || handle == INVALID_HANDLE_VALUE || Native(handle)->meKind != HandleKind::File) return FALSE;
    if (fsync(Native(handle)->miFd) == 0) return TRUE;
    glLastError = errno;
    return FALSE;
}

BOOL DeleteFileA(LPCSTR fileName)
{
    if (unlink(NativePath(fileName).c_str()) == 0) return TRUE;
    glLastError = errno;
    return FALSE;
}

BOOL MoveFileExA(LPCSTR existing, LPCSTR replacement, DWORD)
{
    if (rename(NativePath(existing).c_str(), NativePath(replacement).c_str()) == 0) return TRUE;
    glLastError = errno;
    return FALSE;
}

BOOL CreateDirectoryA(LPCSTR path, LPVOID)
{
    if (mkdir(NativePath(path).c_str(), 0777) == 0 || errno == EEXIST) return TRUE;
    glLastError = errno;
    return FALSE;
}

DWORD GetFileAttributesA(LPCSTR fileName)
{
    struct stat status;
    if (stat(NativePath(fileName).c_str(), &status) != 0)
    {
        glLastError = errno;
        return INVALID_FILE_ATTRIBUTES;
    }
    return S_ISDIR(status.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
}

DWORD GetFullPathNameA(LPCSTR fileName, DWORD bufferLength, LPSTR buffer, LPSTR* filePart)
{
    char path[PATH_MAX];
    const std::string native = NativePath(fileName);
    if (!realpath(native.c_str(), path))
    {
        if (native.empty() || native.front() != '/')
        {
            if (!getcwd(path, sizeof(path))) return 0;
            std::strncat(path, "/", sizeof(path) - std::strlen(path) - 1);
            std::strncat(path, native.c_str(), sizeof(path) - std::strlen(path) - 1);
        }
        else std::snprintf(path, sizeof(path), "%s", native.c_str());
    }
    const DWORD length = static_cast<DWORD>(std::strlen(path));
    if (!buffer || bufferLength <= length) return length + 1;
    std::memcpy(buffer, path, length + 1);
    if (filePart)
    {
        char* slash = std::strrchr(buffer, '/');
        *filePart = slash ? slash + 1 : buffer;
    }
    return length;
}

DWORD GetCurrentDirectory(DWORD bufferLength, LPSTR buffer)
{
    char path[PATH_MAX];
    if (!getcwd(path, sizeof(path))) return 0;
    const DWORD length = static_cast<DWORD>(std::strlen(path));
    if (!buffer || bufferLength <= length) return length + 1;
    std::memcpy(buffer, path, length + 1);
    return length;
}

BOOL GetFileTime(HANDLE handle, FILETIME* creation, FILETIME* access, FILETIME* write)
{
    if (!handle || handle == INVALID_HANDLE_VALUE || Native(handle)->meKind != HandleKind::File) return FALSE;
    struct stat status;
    if (fstat(Native(handle)->miFd, &status) != 0)
    {
        glLastError = errno;
        return FALSE;
    }
    const ULONGLONG created = static_cast<ULONGLONG>(status.st_ctim.tv_sec) * 10000000ULL
        + status.st_ctim.tv_nsec / 100 + KU_FILETIME_UNIX_EPOCH;
    const ULONGLONG accessed = static_cast<ULONGLONG>(status.st_atim.tv_sec) * 10000000ULL
        + status.st_atim.tv_nsec / 100 + KU_FILETIME_UNIX_EPOCH;
    const ULONGLONG written = static_cast<ULONGLONG>(status.st_mtim.tv_sec) * 10000000ULL
        + status.st_mtim.tv_nsec / 100 + KU_FILETIME_UNIX_EPOCH;
    if (creation) *creation = FileTimeFromTicks(created);
    if (access) *access = FileTimeFromTicks(accessed);
    if (write) *write = FileTimeFromTicks(written);
    return TRUE;
}

HANDLE CreateEventA(LPVOID, BOOL manualReset, BOOL initialState, LPCSTR name)
{
    if (name && *name)
    {
        glLastError = ENOTSUP;
        return nullptr;
    }
    EventState* event = new EventState;
    event->mbManualReset = manualReset != FALSE;
    event->mbSignalled = initialState != FALSE;
    return MakeHandle(HandleKind::Event, event);
}

HANDLE CreateEventW(LPVOID attributes, BOOL manualReset, BOOL initialState, LPCWSTR name)
{
    const std::string utf8Name = WideToUtf8(name);
    return CreateEventA(attributes, manualReset, initialState, utf8Name.empty() ? nullptr : utf8Name.c_str());
}

BOOL SetEvent(HANDLE handle)
{
    if (!handle || Native(handle)->meKind != HandleKind::Event) return FALSE;
    EventState* event = Native(handle)->mpEvent;
    {
        std::lock_guard lock(event->mMutex);
        event->mbSignalled = true;
    }
    if (event->mbManualReset) event->mCondition.notify_all();
    else event->mCondition.notify_one();
    return TRUE;
}

BOOL ResetEvent(HANDLE handle)
{
    if (!handle || Native(handle)->meKind != HandleKind::Event) return FALSE;
    std::lock_guard lock(Native(handle)->mpEvent->mMutex);
    Native(handle)->mpEvent->mbSignalled = false;
    return TRUE;
}

DWORD WaitForSingleObject(HANDLE handle, DWORD milliseconds)
{
    if (!handle || handle == INVALID_HANDLE_VALUE) return WAIT_FAILED;
    switch (Native(handle)->meKind)
    {
    case HandleKind::Event:
    {
        EventState* event = Native(handle)->mpEvent;
        std::unique_lock lock(event->mMutex);
        const auto predicate = [event] { return event->mbSignalled; };
        const bool signalled = milliseconds == INFINITE
            ? (event->mCondition.wait(lock, predicate), true)
            : event->mCondition.wait_for(lock, std::chrono::milliseconds(milliseconds), predicate);
        if (!signalled) return WAIT_TIMEOUT;
        if (!event->mbManualReset) event->mbSignalled = false;
        return WAIT_OBJECT_0;
    }
    case HandleKind::Thread:
    {
        ThreadState* thread = Native(handle)->mpThread;
        std::unique_lock lock(thread->mMutex);
        const auto predicate = [thread] { return thread->mbComplete; };
        const bool complete = milliseconds == INFINITE
            ? (thread->mCondition.wait(lock, predicate), true)
            : thread->mCondition.wait_for(lock, std::chrono::milliseconds(milliseconds), predicate);
        return complete ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
    }
    case HandleKind::Mutex:
    {
        std::recursive_mutex* mutex = Native(handle)->mpMutex;
        if (milliseconds == INFINITE)
        {
            mutex->lock();
            return WAIT_OBJECT_0;
        }
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
        while (!mutex->try_lock())
        {
            if (std::chrono::steady_clock::now() >= deadline) return WAIT_TIMEOUT;
            std::this_thread::yield();
        }
        return WAIT_OBJECT_0;
    }
    default: return WAIT_FAILED;
    }
}

HANDLE CreateMutexA(LPVOID, BOOL initialOwner, LPCSTR name)
{
    if (name && *name)
    {
        const int fd = open(LockPath(name).c_str(), O_RDWR | O_CREAT, 0666);
        if (fd < 0) return nullptr;
        if (flock(fd, LOCK_EX | LOCK_NB) != 0)
        {
            close(fd);
            glLastError = errno;
            return nullptr;
        }
        NativeHandle* handle = new NativeHandle;
        Native(handle)->meKind = HandleKind::IpcMutex;
        Native(handle)->miFd = fd;
        return handle;
    }
    std::recursive_mutex* mutex = new std::recursive_mutex;
    if (initialOwner) mutex->lock();
    HANDLE handle = new NativeHandle{HandleKind::Mutex};
    Native(handle)->mpMutex = mutex;
    return handle;
}

HANDLE OpenMutex(DWORD, BOOL, LPCSTR name)
{
    const int fd = open(LockPath(name).c_str(), O_RDWR);
    if (fd < 0) return nullptr;
    if (flock(fd, LOCK_EX | LOCK_NB) == 0)
    {
        flock(fd, LOCK_UN);
        close(fd);
        glLastError = ERROR_FILE_NOT_FOUND;
        return nullptr;
    }
    close(fd);
    return new NativeHandle{HandleKind::IpcMutex};
}

BOOL ReleaseMutex(HANDLE handle)
{
    if (!handle || Native(handle)->meKind != HandleKind::Mutex) return FALSE;
    Native(handle)->mpMutex->unlock();
    return TRUE;
}

HANDLE CreateThread(LPVOID, SIZE_T, LPTHREAD_START_ROUTINE entry, LPVOID parameter,
                    DWORD flags, DWORD* threadId)
{
    if (!entry) return nullptr;
    ThreadState* thread = new ThreadState;
    thread->mpEntry = entry;
    thread->mpParameter = parameter;
    thread->mbStarted = (flags & CREATE_SUSPENDED) == 0;
    thread->mThread = std::thread(RunThread, thread);
    thread->muThreadId = gNextThreadId.fetch_add(1, std::memory_order_relaxed);
    if (threadId) *threadId = thread->muThreadId;
    return MakeHandle(HandleKind::Thread, thread);
}

DWORD ResumeThread(HANDLE handle)
{
    if (!handle || Native(handle)->meKind != HandleKind::Thread) return static_cast<DWORD>(-1);
    ThreadState* thread = Native(handle)->mpThread;
    {
        std::lock_guard lock(thread->mMutex);
        thread->mbStarted = true;
    }
    thread->mCondition.notify_all();
    return 0;
}

BOOL TryEnterCriticalSection(CRITICAL_SECTION* criticalSection)
{
    const pthread_t self = pthread_self();
    if (criticalSection->mOwner.load(std::memory_order_relaxed) == self)
    {
        criticalSection->mRecursion.fetch_add(1, std::memory_order_relaxed);
        return TRUE;
    }
    pthread_t expected = 0;
    if (!criticalSection->mOwner.compare_exchange_strong(expected, self,
        std::memory_order_acquire, std::memory_order_relaxed)) return FALSE;
    criticalSection->mRecursion.store(1, std::memory_order_relaxed);
    return TRUE;
}

void GetSystemTime(SYSTEMTIME* systemTime)
{
    const auto now = std::chrono::system_clock::now();
    const std::time_t time = std::chrono::system_clock::to_time_t(now);
    std::tm brokenDown;
    gmtime_r(&time, &brokenDown);
    const auto milliseconds = static_cast<WORD>(
        std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000);
    FillSystemTime(systemTime, brokenDown, milliseconds);
}

void GetLocalTime(SYSTEMTIME* systemTime)
{
    const auto now = std::chrono::system_clock::now();
    const std::time_t time = std::chrono::system_clock::to_time_t(now);
    std::tm brokenDown;
    localtime_r(&time, &brokenDown);
    const auto milliseconds = static_cast<WORD>(
        std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000);
    FillSystemTime(systemTime, brokenDown, milliseconds);
}

BOOL SystemTimeToFileTime(const SYSTEMTIME* systemTime, FILETIME* fileTime)
{
    if (!systemTime || !fileTime) return FALSE;
    std::tm brokenDown = {};
    brokenDown.tm_year = systemTime->wYear - 1900;
    brokenDown.tm_mon = systemTime->wMonth - 1;
    brokenDown.tm_mday = systemTime->wDay;
    brokenDown.tm_hour = systemTime->wHour;
    brokenDown.tm_min = systemTime->wMinute;
    brokenDown.tm_sec = systemTime->wSecond;
    brokenDown.tm_isdst = 0;
    const std::time_t time = timegm(&brokenDown);
    if (time == static_cast<std::time_t>(-1)) return FALSE;
    const ULONGLONG ticks = static_cast<ULONGLONG>(time) * 10000000ULL
        + static_cast<ULONGLONG>(systemTime->wMilliseconds) * 10000ULL + KU_FILETIME_UNIX_EPOCH;
    *fileTime = FileTimeFromTicks(ticks);
    return TRUE;
}

BOOL FileTimeToSystemTime(const FILETIME* fileTime, SYSTEMTIME* systemTime)
{
    if (!fileTime || !systemTime) return FALSE;
    const ULONGLONG ticks = FileTimeValue(*fileTime);
    if (ticks < KU_FILETIME_UNIX_EPOCH) return FALSE;
    const ULONGLONG unixTicks = ticks - KU_FILETIME_UNIX_EPOCH;
    const std::time_t time = static_cast<std::time_t>(unixTicks / 10000000ULL);
    std::tm brokenDown;
    if (!gmtime_r(&time, &brokenDown)) return FALSE;
    FillSystemTime(systemTime, brokenDown, static_cast<WORD>((unixTicks % 10000000ULL) / 10000ULL));
    return TRUE;
}

BOOL FileTimeToLocalFileTime(const FILETIME* fileTime, FILETIME* localFileTime)
{
    SYSTEMTIME utc;
    if (!FileTimeToSystemTime(fileTime, &utc)) return FALSE;
    std::tm brokenDown = {};
    brokenDown.tm_year = utc.wYear - 1900;
    brokenDown.tm_mon = utc.wMonth - 1;
    brokenDown.tm_mday = utc.wDay;
    brokenDown.tm_hour = utc.wHour;
    brokenDown.tm_min = utc.wMinute;
    brokenDown.tm_sec = utc.wSecond;
    const std::time_t time = timegm(&brokenDown);
    localtime_r(&time, &brokenDown);
    SYSTEMTIME local;
    FillSystemTime(&local, brokenDown, utc.wMilliseconds);
    return SystemTimeToFileTime(&local, localFileTime);
}

void LinuxQueueMessage(const MSG& message)
{
    std::lock_guard lock(gMessageMutex);
    gMessages.push_back(message);
}

void LinuxSetMessagePump(void (*pump)())
{
    gpMessagePump = pump;
}

BOOL PeekMessageW(MSG* message, HWND, UINT, UINT, UINT removeMessage)
{
    if (!message) return FALSE;
    if (gpMessagePump) gpMessagePump();
    std::lock_guard lock(gMessageMutex);
    if (gMessages.empty()) return FALSE;
    *message = gMessages.front();
    if (removeMessage & PM_REMOVE) gMessages.erase(gMessages.begin());
    return TRUE;
}

BOOL TranslateMessage(const MSG*)
{
    return TRUE;
}

LRESULT DispatchMessageW(const MSG*)
{
    return 0;
}

void PostQuitMessage(int exitCode)
{
    MSG message = {};
    message.message = WM_QUIT;
    message.wParam = static_cast<WPARAM>(exitCode);
    LinuxQueueMessage(message);
}

DWORD MsgWaitForMultipleObjectsEx(DWORD count, const HANDLE* handles, DWORD milliseconds, DWORD, DWORD)
{
    if (count != 1 || !handles) return WAIT_FAILED;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
    for (;;)
    {
        MSG message;
        if (PeekMessageW(&message, nullptr, 0, 0, 0)) return WAIT_OBJECT_0 + 1;
        const DWORD remaining = milliseconds == INFINITE ? 10 : static_cast<DWORD>(std::max<LONGLONG>(0,
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count()));
        const DWORD result = WaitForSingleObject(handles[0], milliseconds == INFINITE ? 10 : std::min<DWORD>(remaining, 10));
        if (result != WAIT_TIMEOUT) return result;
        if (milliseconds != INFINITE && std::chrono::steady_clock::now() >= deadline) return WAIT_TIMEOUT;
    }
}

LPVOID VirtualAlloc(LPVOID address, SIZE_T size, DWORD, DWORD)
{
    if (size == 0) return nullptr;
    int flags = MAP_PRIVATE | MAP_ANONYMOUS;
    if (address) flags |= MAP_FIXED_NOREPLACE;
    void* result = mmap(address, size, PROT_READ | PROT_WRITE, flags, -1, 0);
    if (result == MAP_FAILED)
    {
        glLastError = errno;
        return nullptr;
    }
    {
        std::lock_guard lock(gMappingMutex);
        gMappings[result] = size;
    }
    return result;
}

BOOL VirtualFree(LPVOID address, SIZE_T size, DWORD)
{
    if (!address) return FALSE;
    if (size == 0)
    {
        std::lock_guard lock(gMappingMutex);
        const auto mapping = gMappings.find(address);
        if (mapping == gMappings.end()) return FALSE;
        size = mapping->second;
        gMappings.erase(mapping);
    }
    return munmap(address, size) == 0 ? TRUE : FALSE;
}

void GlobalMemoryStatus(MEMORYSTATUS* status)
{
    if (!status) return;
    struct sysinfo info;
    if (sysinfo(&info) != 0)
    {
        std::memset(status, 0, sizeof(*status));
        return;
    }
    const std::size_t unit = info.mem_unit;
    status->dwLength = sizeof(*status);
    status->dwTotalPhys = static_cast<SIZE_T>(info.totalram) * unit;
    status->dwAvailPhys = static_cast<SIZE_T>(info.freeram) * unit;
    status->dwTotalPageFile = (static_cast<SIZE_T>(info.totalram) + info.totalswap) * unit;
    status->dwAvailPageFile = (static_cast<SIZE_T>(info.freeram) + info.freeswap) * unit;
    status->dwMemoryLoad = status->dwTotalPhys
        ? static_cast<DWORD>(100 - status->dwAvailPhys * 100 / status->dwTotalPhys) : 0;
    status->dwTotalVirtual = status->dwTotalPageFile;
    status->dwAvailVirtual = status->dwAvailPageFile;
}

BOOL IsBadReadPtr(const void* address, std::size_t)
{
    return address == nullptr ? TRUE : FALSE;
}

BOOL PostThreadMessageW(DWORD, UINT type, WPARAM wParam, LPARAM lParam)
{
    MSG message = {};
    message.message = type;
    message.wParam = wParam;
    message.lParam = lParam;
    LinuxQueueMessage(message);
    return TRUE;
}

HMODULE LoadLibraryA(LPCSTR fileName)
{
    if (!fileName) return nullptr;
    void* module = dlopen(fileName, RTLD_NOW | RTLD_LOCAL);
    if (!module) glLastError = ERROR_FILE_NOT_FOUND;
    return module;
}

HMODULE LoadLibraryW(LPCWSTR fileName)
{
    const std::string utf8 = WideToUtf8(fileName);
    return LoadLibraryA(utf8.c_str());
}

BOOL FreeLibrary(HMODULE module)
{
    return module && dlclose(module) == 0 ? TRUE : FALSE;
}

void* GetProcAddress(HMODULE module, LPCSTR procName)
{
    return module && procName ? dlsym(module, procName) : nullptr;
}

USHORT CaptureStackBackTrace(DWORD skip, DWORD capacity, PVOID* backTrace, DWORD* backTraceHash)
{
    if (!backTrace || capacity == 0) return 0;
    const int count = backtrace(backTrace, static_cast<int>(capacity + skip));
    const USHORT captured = count > static_cast<int>(skip)
        ? static_cast<USHORT>(count - static_cast<int>(skip)) : 0;
    if (captured) std::memmove(backTrace, backTrace + skip, captured * sizeof(PVOID));
    if (backTraceHash) *backTraceHash = 0;
    return captured;
}

BOOL PostMessageW(HWND window, UINT type, WPARAM wParam, LPARAM lParam)
{
    MSG message = {};
    message.hwnd = window;
    message.message = type;
    message.wParam = wParam;
    message.lParam = lParam;
    LinuxQueueMessage(message);
    return TRUE;
}

UINT MapVirtualKeyW(UINT code, UINT)
{
    return code;
}

extern "C" unsigned int _controlfp(unsigned int value, unsigned int mask)
{
    unsigned short control = 0;
    __asm__ volatile("fnstcw %0" : "=m"(control));
    const unsigned short updated = static_cast<unsigned short>((control & ~mask) | (value & mask));
    __asm__ volatile("fldcw %0" : : "m"(updated));
    return control;
}

long RtlInitializeCriticalSection(void* criticalSection)
{
    InitializeCriticalSection(static_cast<CRITICAL_SECTION*>(criticalSection));
    return 0;
}

void RtlEnterCriticalSection(void* criticalSection)
{
    EnterCriticalSection(static_cast<CRITICAL_SECTION*>(criticalSection));
}

void RtlLeaveCriticalSection(void* criticalSection)
{
    LeaveCriticalSection(static_cast<CRITICAL_SECTION*>(criticalSection));
}

long RtlDeleteCriticalSection(void* criticalSection)
{
    DeleteCriticalSection(static_cast<CRITICAL_SECTION*>(criticalSection));
    return 0;
}
