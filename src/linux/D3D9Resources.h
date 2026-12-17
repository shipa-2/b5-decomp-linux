#pragma once

#include <d3d9.h>
#include <vkd3d_shader.h>
#include "VulkanBackend.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <vector>

#include "D3D9BaseTexture9.inc"
#include "D3D9Texture9.inc"
#include "D3D9VolumeTexture9.inc"
#include "D3D9CubeTexture9.inc"
#include "D3D9Surface9.inc"
#include "D3D9VertexDeclaration9.inc"
#include "D3D9VertexBuffer9.inc"
#include "D3D9IndexBuffer9.inc"
#include "D3D9VertexShader9.inc"
#include "D3D9PixelShader9.inc"
#include "D3D9SwapChain9.inc"

inline std::vector<DWORD> D3D9TranslateShader(const std::vector<DWORD>& bytecode)
{
    vkd3d_shader_spirv_target_info target = {};
    target.type = VKD3D_SHADER_STRUCTURE_TYPE_SPIRV_TARGET_INFO;
    target.environment = VKD3D_SHADER_SPIRV_ENVIRONMENT_VULKAN_1_0;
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

class D3D9Surface final : public StubIDirect3DSurface9
{
    std::atomic<ULONG> mReferences{1};
    IDirect3DDevice9* mpDevice;
    IUnknown* mpContainer;
    D3DSURFACE_DESC mDesc = {};
    std::vector<BYTE> mPixels;

public:
    D3D9Surface(IDirect3DDevice9* device, IUnknown* container, UINT width, UINT height,
                D3DFORMAT format, D3DMULTISAMPLE_TYPE multisample, DWORD quality, BOOL lockable)
        : mpDevice(device), mpContainer(container), mPixels(static_cast<std::size_t>(width) * height * 4)
    {
        if (mpDevice) mpDevice->AddRef();
        if (mpContainer) mpContainer->AddRef();
        mDesc.Format = format;
        mDesc.Type = D3DRTYPE_SURFACE;
        mDesc.Usage = lockable ? D3DUSAGE_DYNAMIC : 0;
        mDesc.Pool = D3DPOOL_DEFAULT;
        mDesc.MultiSampleType = multisample;
        mDesc.MultiSampleQuality = quality;
        mDesc.Width = width;
        mDesc.Height = height;
    }

    ~D3D9Surface()
    {
        if (mpDevice) mpDevice->Release();
        if (mpContainer) mpContainer->Release();
    }

    HRESULT QueryInterface(REFIID iid, void** object) override
    {
        if (!object) return E_POINTER;
        if (InlineIsEqualGUID(iid, __uuidof(IUnknown)) || InlineIsEqualGUID(iid, __uuidof(IDirect3DSurface9))
            || InlineIsEqualGUID(iid, __uuidof(IDirect3DResource9)))
        {
            AddRef();
            *object = this;
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }

    ULONG AddRef() override { return mReferences.fetch_add(1, std::memory_order_relaxed) + 1; }
    ULONG Release() override
    {
        const ULONG remaining = mReferences.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (!remaining) delete this;
        return remaining;
    }

    HRESULT GetDevice(IDirect3DDevice9** device) override
    {
        if (!device) return E_POINTER;
        if (mpDevice) mpDevice->AddRef();
        *device = mpDevice;
        return S_OK;
    }

    HRESULT SetPrivateData(REFGUID, const void*, DWORD, DWORD) override { return S_OK; }
    HRESULT GetPrivateData(REFGUID, void*, DWORD*) override { return D3DERR_NOTFOUND; }
    HRESULT FreePrivateData(REFGUID) override { return S_OK; }
    DWORD SetPriority(DWORD) override { return 0; }
    DWORD GetPriority() override { return 0; }
    void PreLoad() override {}
    D3DRESOURCETYPE GetType() override { return D3DRTYPE_SURFACE; }

    HRESULT GetContainer(REFIID iid, void** container) override
    {
        if (!container) return E_POINTER;
        if (InlineIsEqualGUID(iid, __uuidof(IDirect3DSurface9))
            || (mpContainer && InlineIsEqualGUID(iid, __uuidof(IDirect3DTexture9))))
        {
            IUnknown* result = mpContainer ? mpContainer : static_cast<IUnknown*>(this);
            result->AddRef();
            *container = result;
            return S_OK;
        }
        *container = nullptr;
        return E_NOINTERFACE;
    }

    HRESULT GetDesc(D3DSURFACE_DESC* desc) override
    {
        if (!desc) return E_POINTER;
        *desc = mDesc;
        return S_OK;
    }

    BYTE* Pixels() { return mPixels.data(); }
    const BYTE* Pixels() const { return mPixels.data(); }

    HRESULT LockRect(D3DLOCKED_RECT* locked, const RECT* rect, DWORD) override
    {
        if (!locked) return E_POINTER;
        if (rect && (rect->left < 0 || rect->top < 0 || rect->right > static_cast<LONG>(mDesc.Width)
            || rect->bottom > static_cast<LONG>(mDesc.Height) || rect->right < rect->left || rect->bottom < rect->top))
            return D3DERR_INVALIDCALL;
        locked->Pitch = static_cast<INT>(mDesc.Width * 4);
        locked->pBits = rect ? mPixels.data() + (static_cast<size_t>(rect->top) * mDesc.Width + rect->left) * 4 : mPixels.data();
        return S_OK;
    }

    HRESULT UnlockRect() override { return S_OK; }
    HRESULT GetDC(HDC*) override { return E_NOTIMPL; }
    HRESULT ReleaseDC(HDC) override { return E_NOTIMPL; }
};

class D3D9Texture final : public StubIDirect3DTexture9
{
    std::atomic<ULONG> mReferences{1};
    IDirect3DDevice9* mpDevice;
    D3DSURFACE_DESC mDesc = {};
    D3D9Surface* mpSurface;

public:
    D3D9Texture(IDirect3DDevice9* device, UINT width, UINT height, UINT levels,
                DWORD usage, D3DFORMAT format, D3DPOOL pool) : mpDevice(device)
    {
        if (mpDevice) mpDevice->AddRef();
        mDesc.Format = format;
        mDesc.Type = D3DRTYPE_TEXTURE;
        mDesc.Usage = usage;
        mDesc.Pool = pool;
        mDesc.MultiSampleType = D3DMULTISAMPLE_NONE;
        mDesc.Width = width;
        mDesc.Height = height;
        mpSurface = new D3D9Surface(device, this, width, height, format, D3DMULTISAMPLE_NONE, 0, TRUE);
    }

    ~D3D9Texture()
    {
        mpSurface->Release();
        if (mpDevice) mpDevice->Release();
    }

    HRESULT QueryInterface(REFIID iid, void** object) override
    {
        if (!object) return E_POINTER;
        if (InlineIsEqualGUID(iid, __uuidof(IUnknown)) || InlineIsEqualGUID(iid, __uuidof(IDirect3DTexture9))
            || InlineIsEqualGUID(iid, __uuidof(IDirect3DBaseTexture9)) || InlineIsEqualGUID(iid, __uuidof(IDirect3DResource9)))
        {
            AddRef();
            *object = this;
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }

    ULONG AddRef() override { return mReferences.fetch_add(1, std::memory_order_relaxed) + 1; }
    ULONG Release() override
    {
        const ULONG remaining = mReferences.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (!remaining) delete this;
        return remaining;
    }

    HRESULT GetDevice(IDirect3DDevice9** device) override
    {
        if (!device) return E_POINTER;
        if (mpDevice) mpDevice->AddRef();
        *device = mpDevice;
        return S_OK;
    }

    HRESULT SetPrivateData(REFGUID, const void*, DWORD, DWORD) override { return S_OK; }
    HRESULT GetPrivateData(REFGUID, void*, DWORD*) override { return D3DERR_NOTFOUND; }
    HRESULT FreePrivateData(REFGUID) override { return S_OK; }
    DWORD SetPriority(DWORD) override { return 0; }
    DWORD GetPriority() override { return 0; }
    void PreLoad() override {}
    D3DRESOURCETYPE GetType() override { return D3DRTYPE_TEXTURE; }
    DWORD SetLOD(DWORD) override { return 0; }
    DWORD GetLOD() override { return 0; }
    DWORD GetLevelCount() override { return 1; }
    HRESULT SetAutoGenFilterType(D3DTEXTUREFILTERTYPE) override { return S_OK; }
    D3DTEXTUREFILTERTYPE GetAutoGenFilterType() override { return D3DTEXF_LINEAR; }
    void GenerateMipSubLevels() override {}

    HRESULT GetLevelDesc(UINT, D3DSURFACE_DESC* desc) override
    {
        if (!desc) return E_POINTER;
        *desc = mDesc;
        return S_OK;
    }

    HRESULT GetSurfaceLevel(UINT, IDirect3DSurface9** surface) override
    {
        if (!surface) return E_POINTER;
        mpSurface->AddRef();
        *surface = mpSurface;
        return S_OK;
    }

    HRESULT LockRect(UINT, D3DLOCKED_RECT* locked, const RECT* rect, DWORD flags) override
    {
        return mpSurface->LockRect(locked, rect, flags);
    }
    HRESULT UnlockRect(UINT) override { return mpSurface->UnlockRect(); }
    HRESULT AddDirtyRect(const RECT*) override { return S_OK; }
};

class D3D9CubeTexture final : public StubIDirect3DCubeTexture9
{
    std::atomic<ULONG> mReferences{1};
    IDirect3DDevice9* mpDevice;
    D3D9Surface* maFaces[6] = {};

public:
    D3D9CubeTexture(IDirect3DDevice9* device, UINT edge, DWORD usage, D3DFORMAT format, D3DPOOL)
        : mpDevice(device)
    {
        if (mpDevice) mpDevice->AddRef();
        for (D3D9Surface*& face : maFaces)
            face = new D3D9Surface(device, this, edge, edge, format, D3DMULTISAMPLE_NONE, 0, TRUE);
    }

    ~D3D9CubeTexture()
    {
        for (D3D9Surface* face : maFaces) face->Release();
        if (mpDevice) mpDevice->Release();
    }

    HRESULT QueryInterface(REFIID iid, void** object) override
    {
        if (!object) return E_POINTER;
        if (InlineIsEqualGUID(iid, __uuidof(IUnknown)) || InlineIsEqualGUID(iid, __uuidof(IDirect3DCubeTexture9))
            || InlineIsEqualGUID(iid, __uuidof(IDirect3DBaseTexture9)) || InlineIsEqualGUID(iid, __uuidof(IDirect3DResource9)))
        {
            AddRef();
            *object = this;
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    ULONG AddRef() override { return mReferences.fetch_add(1, std::memory_order_relaxed) + 1; }
    ULONG Release() override
    {
        const ULONG remaining = mReferences.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (!remaining) delete this;
        return remaining;
    }
    HRESULT GetDevice(IDirect3DDevice9** device) override
    {
        if (!device) return E_POINTER;
        if (mpDevice) mpDevice->AddRef();
        *device = mpDevice;
        return S_OK;
    }
    HRESULT SetPrivateData(REFGUID, const void*, DWORD, DWORD) override { return S_OK; }
    HRESULT GetPrivateData(REFGUID, void*, DWORD*) override { return D3DERR_NOTFOUND; }
    HRESULT FreePrivateData(REFGUID) override { return S_OK; }
    DWORD SetPriority(DWORD) override { return 0; }
    DWORD GetPriority() override { return 0; }
    void PreLoad() override {}
    D3DRESOURCETYPE GetType() override { return D3DRTYPE_CUBETEXTURE; }
    DWORD SetLOD(DWORD) override { return 0; }
    DWORD GetLOD() override { return 0; }
    DWORD GetLevelCount() override { return 1; }
    HRESULT SetAutoGenFilterType(D3DTEXTUREFILTERTYPE) override { return S_OK; }
    D3DTEXTUREFILTERTYPE GetAutoGenFilterType() override { return D3DTEXF_LINEAR; }
    void GenerateMipSubLevels() override {}
    HRESULT GetLevelDesc(UINT, D3DSURFACE_DESC* desc) override
    {
        if (!desc) return E_POINTER;
        return maFaces[0]->GetDesc(desc);
    }
    HRESULT GetCubeMapSurface(D3DCUBEMAP_FACES face, UINT, IDirect3DSurface9** surface) override
    {
        if (!surface || face >= 6) return D3DERR_INVALIDCALL;
        maFaces[face]->AddRef();
        *surface = maFaces[face];
        return S_OK;
    }
    HRESULT LockRect(D3DCUBEMAP_FACES face, UINT, D3DLOCKED_RECT* locked, const RECT* rect, DWORD flags) override
    {
        return maFaces[face]->LockRect(locked, rect, flags);
    }
    HRESULT UnlockRect(D3DCUBEMAP_FACES face, UINT) override { return maFaces[face]->UnlockRect(); }
    HRESULT AddDirtyRect(D3DCUBEMAP_FACES, const RECT*) override { return S_OK; }
};

class D3D9VolumeTexture final : public StubIDirect3DVolumeTexture9
{
    std::atomic<ULONG> mReferences{1};
    IDirect3DDevice9* mpDevice;
    D3DVOLUME_DESC mDesc = {};

public:
    D3D9VolumeTexture(IDirect3DDevice9* device, UINT width, UINT height, UINT depth,
                      DWORD usage, D3DFORMAT format, D3DPOOL pool) : mpDevice(device)
    {
        if (mpDevice) mpDevice->AddRef();
        mDesc.Width = width;
        mDesc.Height = height;
        mDesc.Depth = depth;
        mDesc.Format = format;
        mDesc.Type = D3DRTYPE_VOLUMETEXTURE;
        mDesc.Usage = usage;
        mDesc.Pool = pool;
    }

    ~D3D9VolumeTexture() { if (mpDevice) mpDevice->Release(); }

    HRESULT QueryInterface(REFIID iid, void** object) override
    {
        if (!object) return E_POINTER;
        if (InlineIsEqualGUID(iid, __uuidof(IUnknown)) || InlineIsEqualGUID(iid, __uuidof(IDirect3DVolumeTexture9))
            || InlineIsEqualGUID(iid, __uuidof(IDirect3DBaseTexture9)) || InlineIsEqualGUID(iid, __uuidof(IDirect3DResource9)))
        {
            AddRef();
            *object = this;
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    ULONG AddRef() override { return mReferences.fetch_add(1, std::memory_order_relaxed) + 1; }
    ULONG Release() override
    {
        const ULONG remaining = mReferences.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (!remaining) delete this;
        return remaining;
    }
    HRESULT GetDevice(IDirect3DDevice9** device) override
    {
        if (!device) return E_POINTER;
        if (mpDevice) mpDevice->AddRef();
        *device = mpDevice;
        return S_OK;
    }
    HRESULT SetPrivateData(REFGUID, const void*, DWORD, DWORD) override { return S_OK; }
    HRESULT GetPrivateData(REFGUID, void*, DWORD*) override { return D3DERR_NOTFOUND; }
    HRESULT FreePrivateData(REFGUID) override { return S_OK; }
    DWORD SetPriority(DWORD) override { return 0; }
    DWORD GetPriority() override { return 0; }
    void PreLoad() override {}
    D3DRESOURCETYPE GetType() override { return D3DRTYPE_VOLUMETEXTURE; }
    DWORD SetLOD(DWORD) override { return 0; }
    DWORD GetLOD() override { return 0; }
    DWORD GetLevelCount() override { return 1; }
    HRESULT SetAutoGenFilterType(D3DTEXTUREFILTERTYPE) override { return S_OK; }
    D3DTEXTUREFILTERTYPE GetAutoGenFilterType() override { return D3DTEXF_LINEAR; }
    void GenerateMipSubLevels() override {}
    HRESULT GetLevelDesc(UINT, D3DVOLUME_DESC* desc) override
    {
        if (!desc) return E_POINTER;
        *desc = mDesc;
        return S_OK;
    }
    HRESULT GetVolumeLevel(UINT, IDirect3DVolume9**) override { return E_NOTIMPL; }
    HRESULT LockBox(UINT, D3DLOCKED_BOX*, const D3DBOX*, DWORD) override { return E_NOTIMPL; }
    HRESULT UnlockBox(UINT) override { return S_OK; }
    HRESULT AddDirtyBox(const D3DBOX*) override { return S_OK; }
};

class D3D9Declaration final : public StubIDirect3DVertexDeclaration9
{
    std::atomic<ULONG> mReferences{1};
    IDirect3DDevice9* mpDevice;
    std::vector<D3DVERTEXELEMENT9> mElements;

public:
    explicit D3D9Declaration(IDirect3DDevice9* device, const D3DVERTEXELEMENT9* elements) : mpDevice(device)
    {
        if (mpDevice) mpDevice->AddRef();
        if (elements)
            while (elements->Stream != 0xff) mElements.push_back(*elements++);
        mElements.push_back(D3DDECL_END());
    }
    ~D3D9Declaration() { if (mpDevice) mpDevice->Release(); }
    HRESULT QueryInterface(REFIID iid, void** object) override
    {
        if (!object) return E_POINTER;
        if (InlineIsEqualGUID(iid, __uuidof(IUnknown)) || InlineIsEqualGUID(iid, __uuidof(IDirect3DVertexDeclaration9)))
        {
            AddRef();
            *object = this;
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    ULONG AddRef() override { return mReferences.fetch_add(1, std::memory_order_relaxed) + 1; }
    ULONG Release() override
    {
        const ULONG remaining = mReferences.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (!remaining) delete this;
        return remaining;
    }
    HRESULT GetDevice(IDirect3DDevice9** device) override
    {
        if (!device) return E_POINTER;
        if (mpDevice) mpDevice->AddRef();
        *device = mpDevice;
        return S_OK;
    }
    HRESULT GetDeclaration(D3DVERTEXELEMENT9* elements, UINT* count) override
    {
        if (!count) return E_POINTER;
        if (*count < mElements.size())
        {
            *count = static_cast<UINT>(mElements.size());
            return D3DERR_MOREDATA;
        }
        if (elements) std::copy(mElements.begin(), mElements.end(), elements);
        *count = static_cast<UINT>(mElements.size());
        return S_OK;
    }
};

class D3D9VertexBuffer final : public StubIDirect3DVertexBuffer9
{
    std::atomic<ULONG> mReferences{1};
    IDirect3DDevice9* mpDevice;
    std::vector<BYTE> mData;
    D3DVERTEXBUFFER_DESC mDesc = {};

public:
    D3D9VertexBuffer(IDirect3DDevice9* device, UINT length, DWORD usage, DWORD fvf, D3DPOOL pool)
        : mpDevice(device), mData(length)
    {
        if (mpDevice) mpDevice->AddRef();
        mDesc.Format = D3DFMT_VERTEXDATA;
        mDesc.Type = D3DRTYPE_VERTEXBUFFER;
        mDesc.Usage = usage;
        mDesc.Pool = pool;
        mDesc.FVF = fvf;
        mDesc.Size = length;
    }
    ~D3D9VertexBuffer() { if (mpDevice) mpDevice->Release(); }
    HRESULT QueryInterface(REFIID iid, void** object) override
    {
        if (!object) return E_POINTER;
        if (InlineIsEqualGUID(iid, __uuidof(IUnknown)) || InlineIsEqualGUID(iid, __uuidof(IDirect3DVertexBuffer9))
            || InlineIsEqualGUID(iid, __uuidof(IDirect3DResource9)))
        {
            AddRef();
            *object = this;
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    ULONG AddRef() override { return mReferences.fetch_add(1, std::memory_order_relaxed) + 1; }
    ULONG Release() override
    {
        const ULONG remaining = mReferences.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (!remaining) delete this;
        return remaining;
    }
    HRESULT GetDevice(IDirect3DDevice9** device) override
    {
        if (!device) return E_POINTER;
        if (mpDevice) mpDevice->AddRef();
        *device = mpDevice;
        return S_OK;
    }
    HRESULT SetPrivateData(REFGUID, const void*, DWORD, DWORD) override { return S_OK; }
    HRESULT GetPrivateData(REFGUID, void*, DWORD*) override { return D3DERR_NOTFOUND; }
    HRESULT FreePrivateData(REFGUID) override { return S_OK; }
    DWORD SetPriority(DWORD) override { return 0; }
    DWORD GetPriority() override { return 0; }
    void PreLoad() override {}
    D3DRESOURCETYPE GetType() override { return D3DRTYPE_VERTEXBUFFER; }
    HRESULT Lock(UINT offset, UINT size, void** data, DWORD) override
    {
        if (!data || offset > mData.size() || size > mData.size() - offset) return D3DERR_INVALIDCALL;
        *data = mData.data() + offset;
        return S_OK;
    }
    HRESULT Unlock() override { return S_OK; }
    HRESULT GetDesc(D3DVERTEXBUFFER_DESC* desc) override
    {
        if (!desc) return E_POINTER;
        *desc = mDesc;
        return S_OK;
    }
};

class D3D9IndexBuffer final : public StubIDirect3DIndexBuffer9
{
    std::atomic<ULONG> mReferences{1};
    IDirect3DDevice9* mpDevice;
    std::vector<BYTE> mData;
    D3DINDEXBUFFER_DESC mDesc = {};

public:
    D3D9IndexBuffer(IDirect3DDevice9* device, UINT length, DWORD usage, D3DFORMAT format, D3DPOOL pool)
        : mpDevice(device), mData(length)
    {
        if (mpDevice) mpDevice->AddRef();
        mDesc.Format = format;
        mDesc.Type = D3DRTYPE_INDEXBUFFER;
        mDesc.Usage = usage;
        mDesc.Pool = pool;
        mDesc.Size = length;
    }
    ~D3D9IndexBuffer() { if (mpDevice) mpDevice->Release(); }
    HRESULT QueryInterface(REFIID iid, void** object) override
    {
        if (!object) return E_POINTER;
        if (InlineIsEqualGUID(iid, __uuidof(IUnknown)) || InlineIsEqualGUID(iid, __uuidof(IDirect3DIndexBuffer9))
            || InlineIsEqualGUID(iid, __uuidof(IDirect3DResource9)))
        {
            AddRef();
            *object = this;
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    ULONG AddRef() override { return mReferences.fetch_add(1, std::memory_order_relaxed) + 1; }
    ULONG Release() override
    {
        const ULONG remaining = mReferences.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (!remaining) delete this;
        return remaining;
    }
    HRESULT GetDevice(IDirect3DDevice9** device) override
    {
        if (!device) return E_POINTER;
        if (mpDevice) mpDevice->AddRef();
        *device = mpDevice;
        return S_OK;
    }
    HRESULT SetPrivateData(REFGUID, const void*, DWORD, DWORD) override { return S_OK; }
    HRESULT GetPrivateData(REFGUID, void*, DWORD*) override { return D3DERR_NOTFOUND; }
    HRESULT FreePrivateData(REFGUID) override { return S_OK; }
    DWORD SetPriority(DWORD) override { return 0; }
    DWORD GetPriority() override { return 0; }
    void PreLoad() override {}
    D3DRESOURCETYPE GetType() override { return D3DRTYPE_INDEXBUFFER; }
    HRESULT Lock(UINT offset, UINT size, void** data, DWORD) override
    {
        if (!data || offset > mData.size() || size > mData.size() - offset) return D3DERR_INVALIDCALL;
        *data = mData.data() + offset;
        return S_OK;
    }
    HRESULT Unlock() override { return S_OK; }
    HRESULT GetDesc(D3DINDEXBUFFER_DESC* desc) override
    {
        if (!desc) return E_POINTER;
        *desc = mDesc;
        return S_OK;
    }
};

class D3D9VertexShader final : public StubIDirect3DVertexShader9
{
    std::atomic<ULONG> mReferences{1};
    IDirect3DDevice9* mpDevice;
    std::vector<DWORD> mBytecode;
    std::vector<DWORD> mSpirv;

public:
    explicit D3D9VertexShader(IDirect3DDevice9* device, const DWORD* bytecode) : mpDevice(device)
    {
        if (mpDevice) mpDevice->AddRef();
        do
        {
            mBytecode.push_back(*bytecode);
            if ((*bytecode & 0xffff) == 0xfffe) bytecode += *bytecode >> 16;
        } while (*bytecode++ != 0xffff);
        mSpirv = D3D9TranslateShader(mBytecode);
    }
    const std::vector<DWORD>& Spirv() const { return mSpirv; }
    ~D3D9VertexShader() { if (mpDevice) mpDevice->Release(); }
    HRESULT QueryInterface(REFIID iid, void** object) override
    {
        if (!object) return E_POINTER;
        if (InlineIsEqualGUID(iid, __uuidof(IUnknown)) || InlineIsEqualGUID(iid, __uuidof(IDirect3DVertexShader9)))
        {
            AddRef();
            *object = this;
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    ULONG AddRef() override { return mReferences.fetch_add(1, std::memory_order_relaxed) + 1; }
    ULONG Release() override
    {
        const ULONG remaining = mReferences.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (!remaining) delete this;
        return remaining;
    }
    HRESULT GetDevice(IDirect3DDevice9** device) override
    {
        if (!device) return E_POINTER;
        if (mpDevice) mpDevice->AddRef();
        *device = mpDevice;
        return S_OK;
    }
    HRESULT GetFunction(void* data, UINT* size) override
    {
        if (!size) return E_POINTER;
        const UINT bytes = static_cast<UINT>(mBytecode.size() * sizeof(DWORD));
        if (data && *size < bytes) return D3DERR_INVALIDCALL;
        if (data) std::memcpy(data, mBytecode.data(), bytes);
        *size = bytes;
        return S_OK;
    }
};

class D3D9PixelShader final : public StubIDirect3DPixelShader9
{
    std::atomic<ULONG> mReferences{1};
    IDirect3DDevice9* mpDevice;
    std::vector<DWORD> mBytecode;
    std::vector<DWORD> mSpirv;

public:
    explicit D3D9PixelShader(IDirect3DDevice9* device, const DWORD* bytecode) : mpDevice(device)
    {
        if (mpDevice) mpDevice->AddRef();
        do
        {
            mBytecode.push_back(*bytecode);
            if ((*bytecode & 0xffff) == 0xfffe) bytecode += *bytecode >> 16;
        } while (*bytecode++ != 0xffff);
        mSpirv = D3D9TranslateShader(mBytecode);
    }
    const std::vector<DWORD>& Spirv() const { return mSpirv; }
    ~D3D9PixelShader() { if (mpDevice) mpDevice->Release(); }
    HRESULT QueryInterface(REFIID iid, void** object) override
    {
        if (!object) return E_POINTER;
        if (InlineIsEqualGUID(iid, __uuidof(IUnknown)) || InlineIsEqualGUID(iid, __uuidof(IDirect3DPixelShader9)))
        {
            AddRef();
            *object = this;
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    ULONG AddRef() override { return mReferences.fetch_add(1, std::memory_order_relaxed) + 1; }
    ULONG Release() override
    {
        const ULONG remaining = mReferences.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (!remaining) delete this;
        return remaining;
    }
    HRESULT GetDevice(IDirect3DDevice9** device) override
    {
        if (!device) return E_POINTER;
        if (mpDevice) mpDevice->AddRef();
        *device = mpDevice;
        return S_OK;
    }
    HRESULT GetFunction(void* data, UINT* size) override
    {
        if (!size) return E_POINTER;
        const UINT bytes = static_cast<UINT>(mBytecode.size() * sizeof(DWORD));
        if (data && *size < bytes) return D3DERR_INVALIDCALL;
        if (data) std::memcpy(data, mBytecode.data(), bytes);
        *size = bytes;
        return S_OK;
    }
};

class D3D9SwapChain final : public StubIDirect3DSwapChain9
{
    std::atomic<ULONG> mReferences{1};
    IDirect3DDevice9* mpDevice;
    D3D9Surface* mpBackBuffer;

public:
    D3D9SwapChain(IDirect3DDevice9* device, const D3DPRESENT_PARAMETERS& parameters)
        : mpDevice(device), mpBackBuffer(new D3D9Surface(device, nullptr,
            parameters.BackBufferWidth, parameters.BackBufferHeight,
            parameters.BackBufferFormat, D3DMULTISAMPLE_NONE, 0, TRUE))
    {
        if (mpDevice) mpDevice->AddRef();
    }
    ~D3D9SwapChain()
    {
        mpBackBuffer->Release();
        if (mpDevice) mpDevice->Release();
    }
    HRESULT QueryInterface(REFIID iid, void** object) override
    {
        if (!object) return E_POINTER;
        if (InlineIsEqualGUID(iid, __uuidof(IUnknown)) || InlineIsEqualGUID(iid, __uuidof(IDirect3DSwapChain9)))
        {
            AddRef();
            *object = this;
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    ULONG AddRef() override { return mReferences.fetch_add(1, std::memory_order_relaxed) + 1; }
    ULONG Release() override
    {
        const ULONG remaining = mReferences.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (!remaining) delete this;
        return remaining;
    }
    HRESULT Present(const RECT*, const RECT*, HWND, const RGNDATA*, DWORD) override
    {
        D3DSURFACE_DESC desc;
        mpBackBuffer->GetDesc(&desc);
        return VulkanBackend::Present(mpBackBuffer->Pixels(), desc.Width, desc.Height) ? S_OK : D3DERR_NOTAVAILABLE;
    }
    HRESULT GetFrontBufferData(IDirect3DSurface9*) override { return E_NOTIMPL; }
    HRESULT GetBackBuffer(UINT, D3DBACKBUFFER_TYPE, IDirect3DSurface9** surface) override
    {
        if (!surface) return E_POINTER;
        mpBackBuffer->AddRef();
        *surface = mpBackBuffer;
        return S_OK;
    }
    HRESULT GetRasterStatus(D3DRASTER_STATUS*) override { return E_NOTIMPL; }
    HRESULT GetDisplayMode(D3DDISPLAYMODE* mode) override
    {
        if (!mode) return E_POINTER;
        mode->Width = 1280;
        mode->Height = 720;
        mode->RefreshRate = 60;
        mode->Format = D3DFMT_X8R8G8B8;
        return S_OK;
    }
    HRESULT GetDevice(IDirect3DDevice9** device) override
    {
        if (!device) return E_POINTER;
        if (mpDevice) mpDevice->AddRef();
        *device = mpDevice;
        return S_OK;
    }
    HRESULT GetPresentParameters(D3DPRESENT_PARAMETERS*) override { return E_NOTIMPL; }
};
