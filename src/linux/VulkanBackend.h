#pragma once

#include <Windows.h>
#include <d3d9.h>
#include <cstdint>
#include <vector>

struct vkd3d_shader_scan_signature_info;

namespace VulkanBackend
{
    struct TextureBinding
    {
        const void* identity;
        const uint8_t* pixels;
        uint32_t width;
        uint32_t height;
        uint32_t format;
        uint64_t revision;
    };

    struct DrawCall
    {
        const std::vector<uint32_t>* vertexSpirv;
        const std::vector<uint32_t>* pixelSpirv;
        const std::vector<uint32_t>* vertexBytecode;
        const vkd3d_shader_scan_signature_info* vertexSignatures;
        const vkd3d_shader_scan_signature_info* pixelSignatures;
        const std::vector<D3DVERTEXELEMENT9>* elements;
        const float (*vertexConstants)[4];
        const float (*pixelConstants)[4];
        const uint32_t* renderStates;
        D3DPRIMITIVETYPE primitiveType;
        uint32_t primitiveCount;
        const void* data;
        uint32_t stride;
        D3DVIEWPORT9 viewport;
        RECT scissor;
        TextureBinding textures[16];
    };

    bool Initialize(HWND lhWindow);
    bool Clear(uint32_t color, bool clearColor);
    void SetRenderTarget(const TextureBinding* target);
    bool Draw(const DrawCall& call);
    bool Present(const void* pixels = nullptr, unsigned width = 0, unsigned height = 0);
    void ReleaseTexture(const void* identity);
    void Shutdown();
}
