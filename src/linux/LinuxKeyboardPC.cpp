#include "GameShared/GameClasses/System/PC/CgsKeyboardPC.h"

#include <SDL3/SDL.h>
#include <Windows.h>

#include "GameShared/GameClasses/System/CgsXOverlapped.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <string>

namespace renderengine { extern HWND hWnd; }

namespace CgsSystem::KeyboardPC
{
    namespace
    {
        struct Operation
        {
            XOVERLAPPED* mpOverlapped = nullptr;
            u16* mpResult = nullptr;
            u32 muCapacity = 0;
            u32 muStatus = ERROR_IO_PENDING;
            std::wstring mAccepted;
        };

        std::mutex gMutex;
        std::shared_ptr<Operation> gpOperation;
        std::atomic<bool> gbCapturing{false};

        std::wstring Convert(const u16* text)
        {
            std::wstring result;
            if (text)
                while (*text) result.push_back(static_cast<wchar_t>(*text++));
            return result;
        }

        void CompleteLocked(const std::shared_ptr<Operation>& operation, u32 status)
        {
            if (!operation || operation->muStatus != ERROR_IO_PENDING) return;
            operation->muStatus = status;
            XOVERLAPPED* overlapped = operation->mpOverlapped;
            if (overlapped)
            {
                if (status == ERROR_SUCCESS && operation->mpResult && operation->muCapacity)
                {
                    const std::size_t count = std::min<std::size_t>(operation->mAccepted.size(), operation->muCapacity - 1);
                    for (std::size_t index = 0; index < count; ++index)
                        operation->mpResult[index] = static_cast<u16>(operation->mAccepted[index]);
                    operation->mpResult[count] = 0;
                    overlapped->InternalHigh = static_cast<u32>(count);
                }
                overlapped->InternalLow = status;
                overlapped->dwExtendedError = status == ERROR_SUCCESS ? 0 : status;
            }
            if (status != ERROR_IO_PENDING)
            {
                SDL_StopTextInput(reinterpret_cast<SDL_Window*>(renderengine::hWnd));
                gbCapturing.store(false, std::memory_order_release);
            }
        }
    }

    u32 Begin(u32, u32, const u16* defaultText, const u16*, const u16*, u16* result,
              u32 capacity, PXOVERLAPPED overlapped)
    {
        if (!overlapped || !result || capacity == 0) return ERROR_INVALID_PARAMETER;
        std::lock_guard lock(gMutex);
        if (gpOperation && gpOperation->muStatus == ERROR_IO_PENDING) return ERROR_IO_PENDING;
        gpOperation = std::make_shared<Operation>();
        gpOperation->mpOverlapped = overlapped;
        gpOperation->mpResult = result;
        gpOperation->muCapacity = capacity;
        gpOperation->mAccepted = Convert(defaultText);
        overlapped->InternalLow = ERROR_IO_PENDING;
        overlapped->InternalHigh = 0;
        overlapped->dwExtendedError = 0;
        SDL_StartTextInput(reinterpret_cast<SDL_Window*>(renderengine::hWnd));
        gbCapturing.store(true, std::memory_order_release);
        return ERROR_IO_PENDING;
    }

    bool TryResult(XOVERLAPPED* overlapped, u32* result, u32& status)
    {
        std::lock_guard lock(gMutex);
        if (!gpOperation || gpOperation->mpOverlapped != overlapped) return false;
        status = gpOperation->muStatus;
        if (result && status == ERROR_SUCCESS) *result = overlapped->InternalHigh;
        return true;
    }

    bool TryCancel(XOVERLAPPED* overlapped, u32& status)
    {
        std::lock_guard lock(gMutex);
        if (!gpOperation || gpOperation->mpOverlapped != overlapped) return false;
        CompleteLocked(gpOperation, 995);
        status = gpOperation->muStatus;
        return true;
    }

    void Pump(HWND__*)
    {
    }

    bool ProcessMessage(tagMSG* message)
    {
        if (!message || !gbCapturing.load(std::memory_order_acquire)) return false;
        std::lock_guard lock(gMutex);
        if (!gpOperation) return true;
        if (message->message == WM_TEXTINPUT)
        {
            if (gpOperation->mAccepted.size() + 1 < gpOperation->muCapacity)
                gpOperation->mAccepted.push_back(static_cast<wchar_t>(message->wParam));
            return true;
        }
        if (message->message != WM_KEYDOWN) return true;
        if (message->wParam == 0x0d) CompleteLocked(gpOperation, ERROR_SUCCESS);
        else if (message->wParam == 0x1b) CompleteLocked(gpOperation, 995);
        else if (message->wParam == 0x08 && !gpOperation->mAccepted.empty())
            gpOperation->mAccepted.pop_back();
        return true;
    }

    void OwnerClosing(HWND__*)
    {
        std::lock_guard lock(gMutex);
        CompleteLocked(gpOperation, 995);
    }

    void Forget(XOVERLAPPED* overlapped)
    {
        std::lock_guard lock(gMutex);
        if (gpOperation && gpOperation->mpOverlapped == overlapped)
            CompleteLocked(gpOperation, 995);
    }

    bool IsCapturingInput()
    {
        return gbCapturing.load(std::memory_order_acquire);
    }

    bool BlockGameInput(bool)
    {
        return IsCapturingInput();
    }

    bool BlockDebugInput(bool)
    {
        return IsCapturingInput();
    }
}
