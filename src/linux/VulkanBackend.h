#pragma once

#include <Windows.h>

namespace VulkanBackend
{
    bool Initialize(HWND lhWindow);
    bool Present();
    void Shutdown();
}
