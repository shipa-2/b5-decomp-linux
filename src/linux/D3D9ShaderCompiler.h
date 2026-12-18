#pragma once

#include <d3d9.h>
#include <vkd3d_shader.h>

#include <cstdint>
#include <cstdio>
#include <vector>

inline std::vector<DWORD> D3D9TranslateShader(const std::vector<DWORD>& bytecode, bool isPixel,
    const vkd3d_shader_varying_map* varyingMap = nullptr, uint32_t varyingCount = 0)
{
    vkd3d_shader_resource_binding constantBinding = {};
    constantBinding.type = VKD3D_SHADER_DESCRIPTOR_TYPE_CBV;
    constantBinding.register_index = VKD3D_SHADER_D3DBC_FLOAT_CONSTANT_REGISTER;
    constantBinding.shader_visibility = isPixel ? VKD3D_SHADER_VISIBILITY_PIXEL : VKD3D_SHADER_VISIBILITY_VERTEX;
    constantBinding.flags = VKD3D_SHADER_BINDING_FLAG_BUFFER;
    constantBinding.binding.set = isPixel ? 1 : 0;
    constantBinding.binding.binding = 0;
    constantBinding.binding.count = 1;
    std::vector<vkd3d_shader_resource_binding> bindings;
    bindings.push_back(constantBinding);
    std::vector<vkd3d_shader_combined_resource_sampler> samplers;
    for (uint32_t stage = 0; stage < 16; ++stage)
    {
        vkd3d_shader_resource_binding resource = {};
        resource.type = VKD3D_SHADER_DESCRIPTOR_TYPE_SRV;
        resource.register_index = stage;
        resource.shader_visibility = isPixel ? VKD3D_SHADER_VISIBILITY_PIXEL : VKD3D_SHADER_VISIBILITY_VERTEX;
        resource.flags = VKD3D_SHADER_BINDING_FLAG_IMAGE;
        resource.binding.set = isPixel ? 1 : 0;
        resource.binding.binding = stage + 1;
        resource.binding.count = 1;
        bindings.push_back(resource);

        vkd3d_shader_resource_binding samplerState = resource;
        samplerState.type = VKD3D_SHADER_DESCRIPTOR_TYPE_SAMPLER;
        samplerState.binding.binding = stage + 17;
        bindings.push_back(samplerState);

        vkd3d_shader_combined_resource_sampler sampler = {};
        sampler.resource_index = stage;
        sampler.sampler_index = stage;
        sampler.shader_visibility = resource.shader_visibility;
        sampler.flags = VKD3D_SHADER_BINDING_FLAG_IMAGE;
        sampler.binding = resource.binding;
        samplers.push_back(sampler);
    }
    vkd3d_shader_interface_info interfaceInfo = {};
    interfaceInfo.type = VKD3D_SHADER_STRUCTURE_TYPE_INTERFACE_INFO;
    interfaceInfo.bindings = bindings.data();
    interfaceInfo.binding_count = static_cast<uint32_t>(bindings.size());
    interfaceInfo.combined_samplers = samplers.data();
    interfaceInfo.combined_sampler_count = static_cast<uint32_t>(samplers.size());
    vkd3d_shader_varying_map_info varyingInfo = {};
    varyingInfo.type = VKD3D_SHADER_STRUCTURE_TYPE_VARYING_MAP_INFO;
    varyingInfo.next = &interfaceInfo;
    varyingInfo.varying_map = varyingMap;
    varyingInfo.varying_count = varyingCount;
    vkd3d_shader_spirv_target_info target = {};
    target.type = VKD3D_SHADER_STRUCTURE_TYPE_SPIRV_TARGET_INFO;
    target.environment = VKD3D_SHADER_SPIRV_ENVIRONMENT_VULKAN_1_0;
    target.next = varyingCount ? static_cast<const void*>(&varyingInfo) : static_cast<const void*>(&interfaceInfo);
    vkd3d_shader_compile_info compile = {};
    compile.type = VKD3D_SHADER_STRUCTURE_TYPE_COMPILE_INFO;
    compile.next = &target;
    compile.source.code = bytecode.data();
    compile.source.size = bytecode.size() * sizeof(DWORD);
    compile.source_type = VKD3D_SHADER_SOURCE_D3D_BYTECODE;
    compile.target_type = VKD3D_SHADER_TARGET_SPIRV_BINARY;
    compile.log_level = VKD3D_SHADER_LOG_WARNING;
    vkd3d_shader_code output = {};
    char* messages = nullptr;
    const int result = vkd3d_shader_compile(&compile, &output, &messages);
    if (messages)
    {
        std::fprintf(stderr, "[vkd3d-shader] %s\n", messages);
        vkd3d_shader_free_messages(messages);
    }
    if (result < 0) return {};
    const auto* words = static_cast<const DWORD*>(output.code);
    std::vector<DWORD> spirv(words, words + output.size / sizeof(DWORD));
    vkd3d_shader_free_shader_code(&output);
    return spirv;
}

inline bool D3D9CopyShaderBytecode(const DWORD* bytecode, std::vector<DWORD>& out)
{
    out.clear();
    if (!bytecode) return false;
    for (size_t count = 0; count < 65536; ++count)
    {
        const DWORD token = bytecode[count];
        out.push_back(token);
        if (token == 0xffff) return true;
        if ((token & 0xffff) == 0xfffe)
        {
            const DWORD skip = token >> 16;
            if (skip == 0 || count + skip + 1 >= 65536) return false;
            for (DWORD index = 0; index < skip; ++index) out.push_back(bytecode[++count]);
        }
    }
    out.clear();
    return false;
}

inline bool D3D9ScanShaderSignatures(const std::vector<DWORD>& bytecode, vkd3d_shader_scan_signature_info& signatures)
{
    signatures = {};
    signatures.type = VKD3D_SHADER_STRUCTURE_TYPE_SCAN_SIGNATURE_INFO;
    vkd3d_shader_compile_info scan = {};
    scan.type = VKD3D_SHADER_STRUCTURE_TYPE_COMPILE_INFO;
    scan.next = &signatures;
    scan.source.code = bytecode.data();
    scan.source.size = bytecode.size() * sizeof(DWORD);
    scan.source_type = VKD3D_SHADER_SOURCE_D3D_BYTECODE;
    scan.target_type = VKD3D_SHADER_TARGET_NONE;
    return vkd3d_shader_scan(&scan, nullptr) >= 0;
}
