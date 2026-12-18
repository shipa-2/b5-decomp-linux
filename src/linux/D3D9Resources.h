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

#include "D3D9ShaderCompiler.h"

inline UINT D3D9SurfacePitch(UINT width, D3DFORMAT format)
{
    switch (format)
    {
    case D3DFMT_DXT1: return ((width + 3) / 4) * 8;
    case D3DFMT_DXT3:
    case D3DFMT_DXT5: return ((width + 3) / 4) * 16;
    default: return width * 4;
    }
}

inline size_t D3D9SurfaceSize(UINT width, UINT height, D3DFORMAT format)
{
    switch (format)
    {
    case D3DFMT_DXT1:
    case D3DFMT_DXT3:
    case D3DFMT_DXT5: return static_cast<size_t>(D3D9SurfacePitch(width, format)) * ((height + 3) / 4);
    default: return static_cast<size_t>(width) * height * 4;
    }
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
        : mpDevice(device), mpContainer(container), mPixels(D3D9SurfaceSize(width, height, format))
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
    const void* GpuIdentity() const { return mpContainer ? static_cast<const void*>(mpContainer) : static_cast<const void*>(this); }

    HRESULT LockRect(D3DLOCKED_RECT* locked, const RECT* rect, DWORD) override
    {
        if (!locked) return E_POINTER;
        if (rect && (rect->left < 0 || rect->top < 0 || rect->right > static_cast<LONG>(mDesc.Width)
            || rect->bottom > static_cast<LONG>(mDesc.Height) || rect->right < rect->left || rect->bottom < rect->top))
            return D3DERR_INVALIDCALL;
        locked->Pitch = static_cast<INT>(D3D9SurfacePitch(mDesc.Width, mDesc.Format));
        if (!rect)
        {
            locked->pBits = mPixels.data();
            return S_OK;
        }
        if (mDesc.Format == D3DFMT_DXT1 || mDesc.Format == D3DFMT_DXT3 || mDesc.Format == D3DFMT_DXT5)
        {
            const UINT blockBytes = mDesc.Format == D3DFMT_DXT1 ? 8 : 16;
            locked->pBits = mPixels.data() + static_cast<size_t>(rect->top / 4) * locked->Pitch
                + (rect->left / 4) * blockBytes;
        }
        else
        {
            locked->pBits = mPixels.data() + (static_cast<size_t>(rect->top) * mDesc.Width + rect->left) * 4;
        }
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
    uint64_t mRevision = 1;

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
        VulkanBackend::ReleaseTexture(this);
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
    HRESULT UnlockRect(UINT) override { ++mRevision; return mpSurface->UnlockRect(); }
    HRESULT AddDirtyRect(const RECT*) override { ++mRevision; return S_OK; }

    const BYTE* Pixels() const { return mpSurface->Pixels(); }
    UINT Width() const { return mDesc.Width; }
    UINT Height() const { return mDesc.Height; }
    D3DFORMAT Format() const { return mDesc.Format; }
    uint64_t Revision() const { return mRevision; }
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

    const std::vector<D3DVERTEXELEMENT9>& Elements() const { return mElements; }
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

    const BYTE* Data() const { return mData.data(); }
    UINT Size() const { return static_cast<UINT>(mData.size()); }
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

    const BYTE* Data() const { return mData.data(); }
    UINT Size() const { return static_cast<UINT>(mData.size()); }
    D3DFORMAT IndexFormat() const { return mDesc.Format; }
};

class D3D9VertexShader final : public StubIDirect3DVertexShader9
{
    std::atomic<ULONG> mReferences{1};
    IDirect3DDevice9* mpDevice;
    std::vector<DWORD> mBytecode;
    std::vector<DWORD> mSpirv;
    vkd3d_shader_scan_signature_info mSignatures = {};

public:
    explicit D3D9VertexShader(IDirect3DDevice9* device, const DWORD* bytecode) : mpDevice(device)
    {
        if (mpDevice) mpDevice->AddRef();
        if (D3D9CopyShaderBytecode(bytecode, mBytecode))
        {
            D3D9ScanShaderSignatures(mBytecode, mSignatures);
            mSpirv = D3D9TranslateShader(mBytecode, false);
        }
    }
    const std::vector<DWORD>& Spirv() const { return mSpirv; }
    const std::vector<DWORD>& Bytecode() const { return mBytecode; }
    const vkd3d_shader_scan_signature_info& Signatures() const { return mSignatures; }
    ~D3D9VertexShader()
    {
        vkd3d_shader_free_scan_signature_info(&mSignatures);
        if (mpDevice) mpDevice->Release();
    }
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
    vkd3d_shader_scan_signature_info mSignatures = {};

public:
    explicit D3D9PixelShader(IDirect3DDevice9* device, const DWORD* bytecode) : mpDevice(device)
    {
        if (mpDevice) mpDevice->AddRef();
        if (D3D9CopyShaderBytecode(bytecode, mBytecode))
        {
            D3D9ScanShaderSignatures(mBytecode, mSignatures);
            mSpirv = D3D9TranslateShader(mBytecode, true);
        }
    }
    const std::vector<DWORD>& Spirv() const { return mSpirv; }
    const std::vector<DWORD>& Bytecode() const { return mBytecode; }
    const vkd3d_shader_scan_signature_info& Signatures() const { return mSignatures; }
    ~D3D9PixelShader()
    {
        vkd3d_shader_free_scan_signature_info(&mSignatures);
        if (mpDevice) mpDevice->Release();
    }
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
    D3D9Surface* BackBuffer() const { return mpBackBuffer; }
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
