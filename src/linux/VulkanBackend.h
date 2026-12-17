#pragma once

#include <Windows.h>

namespace VulkanBackend
{
    bool Initialize(HWND lhWindow);
    bool Present(const void* pixels = nullptr, unsigned width = 0, unsigned height = 0);
    void Shutdown();
}
