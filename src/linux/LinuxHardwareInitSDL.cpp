#include "GameShared/GameClasses/System/CgsHardwareInit.h"

#include <SDL3/SDL.h>
#include <Windows.h>

#include "GameShared/GameClasses/Core/CgsAssert.h"
#include "GameShared/GameClasses/Core/CgsStringUtils.h"
#include "GameShared/GameClasses/Development/Log/CgsLog.h"
#include "GameShared/GameClasses/Memory/CgsHeapMalloc.h"
#include "GameShared/GameClasses/System/CgsHarnessSlot.h"
#include "GameShared/GameClasses/System/PC/CgsKeyboardPC.h"
#include "LinuxMessage.h"
#include "SDKs/EATech/eajobs/job_scheduler.h"
#include "SDKs/EATech/eajobs/job_thread_parameters.h"
#include "SDKs/EATech/eajobs/jobs.h"
#include "pc/input/Gamepad.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <unistd.h>

namespace renderengine
{
    extern HWND hWnd;
    extern s32 gDisplayWidth;
    extern s32 gDisplayHeight;
    extern bool gFullscreen;
}

namespace
{
    constexpr const char* KAC_MUTEX_NAME = "BurnoutParadiseexe";
    constexpr const char* KAC_AUTO_TEST_PREFIX = "-autotest:";
    HANDLE ghSingleInstance = nullptr;
    DWORD gMainThreadId = 0;
    bool gbPartyEdition = false;

    SDL_Window* Window()
    {
        return reinterpret_cast<SDL_Window*>(renderengine::hWnd);
    }

    void Queue(UINT type, WPARAM wParam = 0, LPARAM lParam = 0)
    {
        MSG message = {};
        message.hwnd = renderengine::hWnd;
        message.message = type;
        message.wParam = wParam;
        message.lParam = lParam;
        message.time = GetTickCount();
        LinuxQueueMessage(message);
    }

    int VirtualKey(SDL_Scancode scancode)
    {
        if (scancode >= SDL_SCANCODE_A && scancode <= SDL_SCANCODE_Z) return 'A' + scancode - SDL_SCANCODE_A;
        if (scancode >= SDL_SCANCODE_1 && scancode <= SDL_SCANCODE_9) return '1' + scancode - SDL_SCANCODE_1;
        if (scancode >= SDL_SCANCODE_F1 && scancode <= SDL_SCANCODE_F12) return 0x70 + scancode - SDL_SCANCODE_F1;
        switch (scancode)
        {
        case SDL_SCANCODE_0: return '0';
        case SDL_SCANCODE_RETURN: return 0x0d;
        case SDL_SCANCODE_ESCAPE: return 0x1b;
        case SDL_SCANCODE_BACKSPACE: return 0x08;
        case SDL_SCANCODE_TAB: return 0x09;
        case SDL_SCANCODE_SPACE: return 0x20;
        case SDL_SCANCODE_LEFT: return 0x25;
        case SDL_SCANCODE_UP: return 0x26;
        case SDL_SCANCODE_RIGHT: return 0x27;
        case SDL_SCANCODE_DOWN: return 0x28;
        case SDL_SCANCODE_LSHIFT:
        case SDL_SCANCODE_RSHIFT: return 0x10;
        case SDL_SCANCODE_LCTRL:
        case SDL_SCANCODE_RCTRL: return 0x11;
        case SDL_SCANCODE_LALT:
        case SDL_SCANCODE_RALT: return 0x12;
        default: return 0;
        }
    }

    void PollEvents()
    {
        SDL_Event event;
        while (SDL_PollEvent(&event))
        {
            switch (event.type)
            {
            case SDL_EVENT_QUIT:
                CgsSystem::HardwareInit::RequestShutdown();
                break;
            case SDL_EVENT_KEY_DOWN:
            case SDL_EVENT_KEY_UP:
                if (event.key.scancode == SDL_SCANCODE_F11 && event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat)
                {
                    renderengine::gFullscreen = !renderengine::gFullscreen;
                    SDL_SetWindowFullscreen(Window(), renderengine::gFullscreen);
                }
                Queue(event.type == SDL_EVENT_KEY_DOWN ? WM_KEYDOWN : WM_KEYUP, VirtualKey(event.key.scancode));
                break;
            case SDL_EVENT_TEXT_INPUT:
            {
                wchar_t wide[2] = {};
                MultiByteToWideChar(CP_UTF8, 0, event.text.text, 1, wide, 2);
                Queue(WM_TEXTINPUT, wide[0]);
                break;
            }
            case SDL_EVENT_WINDOW_FOCUS_GAINED:
            case SDL_EVENT_WINDOW_FOCUS_LOST:
                Queue(0x001c, event.type == SDL_EVENT_WINDOW_FOCUS_GAINED);
                CgsInput::PCGamepad::SetInputAllowed(event.type == SDL_EVENT_WINDOW_FOCUS_GAINED);
                break;
            case SDL_EVENT_WINDOW_RESIZED:
                if (!renderengine::gFullscreen)
                {
                    renderengine::gDisplayWidth = event.window.data1;
                    renderengine::gDisplayHeight = event.window.data2;
                }
                break;
            default: break;
            }
        }
    }

    void ShutdownWatchdog()
    {
        std::this_thread::sleep_for(std::chrono::seconds(5));
        if (CgsDev::Log::gpDebugPrint)
            *CgsDev::Log::gpDebugPrint << "[exit-diag] shutdown watchdog expired after 5000 ms\n";
        std::_Exit(0);
    }
}

char CgsSystem::HardwareInit::macRootPath[knHardwarePathMaxLength];
char CgsSystem::HardwareInit::macFOPENPath[knHardwarePathMaxLength];
char CgsSystem::HardwareInit::macAutoTestScriptToRun[64];
char CgsSystem::HardwareInit::macTitleIdFromCmdLine[10];
CgsMemory::HeapMallocCoreAllocator CgsSystem::HardwareInit::mJobManagerAllocator;
EA::Jobs::JobScheduler CgsSystem::HardwareInit::mJobManager;
char CgsSystem::HardwareInit::macJobManagerBuffer[400 * 1024];
volatile bool CgsSystem::HardwareInit::mbHardwareRequestsShutdown;
bool CgsSystem::HardwareInit::mbIsGuideOnScreen;
bool CgsSystem::HardwareInit::mbHasDetectedAutomaticTestingFile;

EA::Jobs::JobScheduler* CgsSystem::JobManager()
{
    return &HardwareInit::mJobManager;
}

void CgsSystem::HardwareInit::RequestShutdown()
{
    if (mbHardwareRequestsShutdown) return;
    if (CgsDev::Log::gpDebugPrint)
        *CgsDev::Log::gpDebugPrint << "[exit-diag] RequestShutdown -- the run was asked to end\n";
    mbHardwareRequestsShutdown = true;
    PostQuitMessage(0);
    std::thread(ShutdownWatchdog).detach();
}

void CgsSystem::HardwareInit::InitializeHardware(const char* commandLine)
{
    gMainThreadId = GetCurrentThreadId();
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO))
    {
        std::fprintf(stderr, "SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) failed: %s\n", SDL_GetError());
        std::exit(1);
    }

    char path[MAX_PATH];
    GetCurrentDirectory(sizeof(path), path);
    CgsCore::SnPrintf(macFOPENPath, sizeof(macFOPENPath), "%s/", path);
    CgsCore::SnPrintf(macRootPath, sizeof(macRootPath), "p_hdd:/%s/", path);
    gbPartyEdition = DetermineIsPartyEditionVersion();
    mbHardwareRequestsShutdown = false;

    char autoTestPath[MAX_PATH];
    CgsCore::SnPrintf(autoTestPath, sizeof(autoTestPath), "%sautotest.txt", macFOPENPath);
    if (FILE* file = std::fopen(autoTestPath, "r"))
    {
        if (std::fgets(macAutoTestScriptToRun, sizeof(macAutoTestScriptToRun), file))
            mbHasDetectedAutomaticTestingFile = true;
        std::fclose(file);
    }
    if (commandLine)
    {
        if (const char* autoTest = std::strstr(commandLine, KAC_AUTO_TEST_PREFIX))
        {
            autoTest += std::strlen(KAC_AUTO_TEST_PREFIX);
            const char* end = std::strpbrk(autoTest, " \"");
            const std::size_t length = end ? static_cast<std::size_t>(end - autoTest) : std::strlen(autoTest);
            const std::size_t count = std::min<std::size_t>(length, sizeof(macAutoTestScriptToRun) - 1);
            std::memcpy(macAutoTestScriptToRun, autoTest, count);
            macAutoTestScriptToRun[count] = '\0';
            mbHasDetectedAutomaticTestingFile = true;
        }
    }

    const bool fullscreen = renderengine::gFullscreen;
    SDL_Window* window = SDL_CreateWindow("Burnout Paradise",
        renderengine::gDisplayWidth, renderengine::gDisplayHeight,
        SDL_WINDOW_RESIZABLE | SDL_WINDOW_VULKAN | (fullscreen ? SDL_WINDOW_FULLSCREEN : 0));
    if (!window)
    {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        std::exit(1);
    }
    renderengine::hWnd = reinterpret_cast<HWND>(window);
    LinuxSetMessagePump(PollEvents);
    CgsInput::PCGamepad::SetKeyboardWindow(renderengine::hWnd);
    if (!CgsInput::PCGamepad::Initialize())
        CgsDev::Log::WriteToLog("[input] SDL3 gamepad initialization failed; keyboard remains available\n");

    mJobManagerAllocator.Construct(macJobManagerBuffer, sizeof(macJobManagerBuffer));
    EA::Jobs::SetAllocator(&mJobManagerAllocator);
    mJobManager.SetProfiling(true);
    mJobManager.Initialize(128, 128);
    for (s32 index = 0; index < 3; ++index)
    {
        EA::Jobs::JobThreadParameters parameters;
        mJobManager.AddThread(parameters);
    }
}

void CgsSystem::HardwareInit::EnableJobThread()
{
    CgsDev::Assert::BeginAssert();
    CgsDev::Assert::FireAssert("Not supported on xbox\n",
        "d:\\p4\\b5_main\\burnout\\main\\code\\gameshared\\gameclasses\\system\\X360/CgsHardwareInitX360.cpp", 247);
    CgsDev::Assert::EndAssert();
}

void CgsSystem::HardwareInit::ReleaseHardware()
{
    CgsSystem::KeyboardPC::OwnerClosing(renderengine::hWnd);
    mJobManager.Destroy();
    CgsInput::PCGamepad::Shutdown();
    mJobManagerAllocator.Destruct();
    EA::Jobs::SetAllocator(nullptr);
    LinuxSetMessagePump(nullptr);
    if (Window()) SDL_DestroyWindow(Window());
    renderengine::hWnd = nullptr;
    if (ghSingleInstance) CloseHandle(ghSingleInstance);
    ghSingleInstance = nullptr;
    SDL_Quit();
}

bool CgsSystem::HardwareInit::IsAlreadyRunning()
{
    char name[64];
    const char* instanceName = CgsSystem::HarnessSlot::Name(name, sizeof(name), KAC_MUTEX_NAME);
    if (OpenMutex(MUTEX_ALL_ACCESS, FALSE, instanceName)) return true;
    ghSingleInstance = CreateMutexA(nullptr, FALSE, instanceName);
    return false;
}

bool CgsSystem::HardwareInit::IsHardDiskAvailable()
{
    return true;
}

bool CgsSystem::HardwareInit::DetermineIsPartyEditionVersion()
{
    char path[1024];
    CgsCore::SnPrintf(path, sizeof(path), "%sPARTY.DAT", GetFOPENDirectory());
    if (FILE* file = std::fopen(path, "r"))
    {
        std::fclose(file);
        return true;
    }
    return false;
}

extern "C" {

SHORT GetAsyncKeyState(int virtualKey)
{
    if (!virtualKey) return 0;
    SDL_PumpEvents();
    const bool* keys = SDL_GetKeyboardState(nullptr);
    for (int scancode = 0; scancode < SDL_SCANCODE_COUNT; ++scancode)
        if (VirtualKey(static_cast<SDL_Scancode>(scancode)) == virtualKey && keys[scancode]) return static_cast<SHORT>(0x8000);
    return 0;
}

HWND GetForegroundWindow()
{
    return renderengine::hWnd;
}

BOOL GetClientRect(HWND window, RECT* rect)
{
    if (!window || !rect) return FALSE;
    SDL_GetWindowSize(reinterpret_cast<SDL_Window*>(window), &rect->right, &rect->bottom);
    rect->left = rect->top = 0;
    return TRUE;
}

BOOL IsIconic(HWND window)
{
    return (SDL_GetWindowFlags(reinterpret_cast<SDL_Window*>(window)) & SDL_WINDOW_MINIMIZED) ? TRUE : FALSE;
}

BOOL ShowWindow(HWND window, int)
{
    SDL_ShowWindow(reinterpret_cast<SDL_Window*>(window));
    return TRUE;
}

DWORD GetWindowThreadProcessId(LPVOID, DWORD* processId)
{
    if (processId) *processId = static_cast<DWORD>(getpid());
    return gMainThreadId;
}

DWORD GetCurrentProcessId()
{
    return static_cast<DWORD>(getpid());
}

HANDLE OpenEventA(DWORD, BOOL, LPCSTR)
{
    SetLastError(ENOTSUP);
    return nullptr;
}

}
