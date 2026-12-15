#include "GameShared/GameClasses/System/PC/CgsCrashHandlerPC.h"

#include "GameShared/GameClasses/Development/Log/CgsLog.h"

#include <Windows.h>

#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <execinfo.h>
#include <thread>
#include <unistd.h>

namespace CgsSystem::CrashHandler
{
    namespace
    {
        std::atomic<bool> gbHandled{false};

        void HandleSignal(int signal)
        {
            if (gbHandled.exchange(true)) std::_Exit(128 + signal);
            CgsDev::Log::WriteToLogEmergency("[crash] fatal signal received; native backtrace follows on stderr\n");
            void* frames[128];
            const int count = backtrace(frames, 128);
            backtrace_symbols_fd(frames, count, STDERR_FILENO);
            std::_Exit(128 + signal);
        }
    }

    void Install()
    {
        std::signal(SIGSEGV, HandleSignal);
        std::signal(SIGBUS, HandleSignal);
        std::signal(SIGILL, HandleSignal);
        std::signal(SIGFPE, HandleSignal);
        std::signal(SIGABRT, HandleSignal);
        std::set_terminate([]
        {
            HandleSignal(SIGABRT);
        });
    }

    void PollProcessHealth()
    {
        static thread_local ULONGLONG suLastReport = 0;
        const ULONGLONG now = GetTickCount64();
        if (suLastReport && now - suLastReport < 10000) return;
        suLastReport = now;
        std::FILE* status = std::fopen("/proc/self/statm", "r");
        if (!status) return;
        unsigned long pages = 0;
        unsigned long resident = 0;
        if (std::fscanf(status, "%lu %lu", &pages, &resident) == 2 && CgsDev::Log::gpDebugPrint)
        {
            const long pageSize = sysconf(_SC_PAGESIZE);
            *CgsDev::Log::gpDebugPrint << "[process-health] virtualMiB=" << (pages * pageSize >> 20)
                << " residentMiB=" << (resident * pageSize >> 20) << "\n";
        }
        std::fclose(status);
    }
}
