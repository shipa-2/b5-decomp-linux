#pragma once

#include "types.hpp"

struct HWND__;
struct tagMSG;
struct XOVERLAPPED;

// FLAG PC-platform leaf: native keyboard UI ownership, not an XAM implementation.
// Pump/ProcessMessage/OwnerClosing run only on the existing main window thread.
// Other calls never use HWNDs or dereference title storage from that thread.
namespace CgsSystem { namespace KeyboardPC
{
    u32 Begin(u32 luUser, u32 luFlags, const u16* lpDefault, const u16* lpTitle,
              const u16* lpPrompt, u16* lpResult, u32 luCapacity, XOVERLAPPED* lpOverlapped);
    bool TryResult(XOVERLAPPED* lpOverlapped, u32* lpResult, u32& lrStatus);
    bool TryCancel(XOVERLAPPED* lpOverlapped, u32& lrStatus);
    void Pump(HWND__* lpOwner);
    bool ProcessMessage(tagMSG* lpMessage);
    void OwnerClosing(HWND__* lpOwner);
    void Forget(XOVERLAPPED* lpOverlapped);
    bool IsCapturingInput();
    bool BlockGameInput(bool lbControlsNeutral);
    bool BlockDebugInput(bool lbControlsNeutral);
} }
