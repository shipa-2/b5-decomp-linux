#include <d3d9.h>
#include <SDL3/SDL.h>
#include "VulkanBackend.h"

#include <atomic>
#include <cstring>

namespace
{
#include "D3D9.inc"
#include "D3D9Device9.inc"

    class D3D9Device;

    D3D9Device* gpDevice = nullptr;

    void FillDisplayMode(D3DDISPLAYMODE* mode)
    {
        std::memset(mode, 0, sizeof(*mode));
        const SDL_DisplayMode* current = SDL_GetCurrentDisplayMode(SDL_GetPrimaryDisplay());
        if (!current) current = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay());
        if (current)
        {
            mode->Width = current->w;
            mode->Height = current->h;
            mode->RefreshRate = static_cast<UINT>(current->refresh_rate);
        }
        mode->Format = D3DFMT_X8R8G8B8;
    }

    void FillCaps(D3DCAPS9* caps)
    {
        std::memset(caps, 0, sizeof(*caps));
        caps->DeviceType = D3DDEVTYPE_HAL;
        caps->AdapterOrdinal = 0;
        caps->MaxSimultaneousTextures = 16;
        caps->MaxTextureWidth = 16384;
        caps->MaxTextureHeight = 16384;
        caps->MaxVolumeExtent = 2048;
        caps->MaxVertexShaderConst = 256;
        caps->MaxStreams = 16;
        caps->MaxStreamStride = 4096;
        caps->StretchRectFilterCaps = D3DPTFILTERCAPS_MINFLINEAR | D3DPTFILTERCAPS_MAGFLINEAR;
        caps->VertexShaderVersion = D3DVS_VERSION(3, 0);
        caps->PixelShaderVersion = D3DPS_VERSION(3, 0);
        caps->PresentationIntervals = D3DPRESENT_INTERVAL_DEFAULT | D3DPRESENT_INTERVAL_IMMEDIATE;
    }

    class D3D9Device final : public StubIDirect3DDevice9
    {
        std::atomic<ULONG> mReferences{1};
        IDirect3D9* mpParent = nullptr;
        D3DCAPS9 mCaps = {};
        DWORD maRenderState[256] = {};
        IDirect3DBaseTexture9* maTextures[16] = {};
        D3DVIEWPORT9 mViewport = {};
        RECT mScissor = {};
        D3DMATRIX maTransforms[32] = {};
        bool mbInScene = false;
        unsigned mPresents = 0;

    public:
        explicit D3D9Device(IDirect3D9* parent) : mpParent(parent)
        {
            mpParent->AddRef();
            FillCaps(&mCaps);
        }

        ~D3D9Device()
        {
            VulkanBackend::Shutdown();
            mpParent->Release();
        }

        HRESULT QueryInterface(REFIID iid, void** object) override
        {
            if (!object) return E_POINTER;
            if (IsEqualIID(iid, __uuidof(IUnknown)) || IsEqualIID(iid, __uuidof(IDirect3DDevice9)))
            {
                AddRef();
                *object = this;
                return S_OK;
            }
            *object = nullptr;
            return E_NOINTERFACE;
        }

        ULONG AddRef() override
        {
            return mReferences.fetch_add(1, std::memory_order_relaxed) + 1;
        }

        ULONG Release() override
        {
            const ULONG remaining = mReferences.fetch_sub(1, std::memory_order_acq_rel) - 1;
            if (!remaining) delete this;
            return remaining;
        }

        HRESULT GetDirect3D(IDirect3D9** d3d) override
        {
            if (!d3d) return E_POINTER;
            mpParent->AddRef();
            *d3d = mpParent;
            return S_OK;
        }

        HRESULT GetDeviceCaps(D3DCAPS9* caps) override
        {
            if (!caps) return E_POINTER;
            *caps = mCaps;
            return S_OK;
        }

        HRESULT GetDisplayMode(UINT, D3DDISPLAYMODE* mode) override
        {
            if (!mode) return E_POINTER;
            FillDisplayMode(mode);
            return S_OK;
        }

        HRESULT TestCooperativeLevel() override { return S_OK; }
        UINT GetAvailableTextureMem() override { return 4096u * 1024u * 1024u; }
        UINT GetNumberOfSwapChains() override { return 1; }
        HRESULT Reset(D3DPRESENT_PARAMETERS*) override { return S_OK; }

        HRESULT BeginScene() override
        {
            if (mbInScene) return D3DERR_INVALIDCALL;
            mbInScene = true;
            return S_OK;
        }

        HRESULT EndScene() override
        {
            if (!mbInScene) return D3DERR_INVALIDCALL;
            mbInScene = false;
            return S_OK;
        }

        HRESULT Present(const RECT*, const RECT*, HWND, const RGNDATA*) override
        {
            if (mbInScene) return D3DERR_INVALIDCALL;
            if (mPresents++ == 0) SDL_Log("[d3d9] listener reached first Vulkan Present");
            return VulkanBackend::Present() ? S_OK : D3DERR_NOTAVAILABLE;
        }

        HRESULT SetRenderState(D3DRENDERSTATETYPE state, DWORD value) override
        {
            if (static_cast<unsigned>(state) >= 256) return D3DERR_INVALIDCALL;
            maRenderState[state] = value;
            return S_OK;
        }

        HRESULT GetRenderState(D3DRENDERSTATETYPE state, DWORD* value) override
        {
            if (!value || static_cast<unsigned>(state) >= 256) return D3DERR_INVALIDCALL;
            *value = maRenderState[state];
            return S_OK;
        }

        HRESULT SetViewport(const D3DVIEWPORT9* viewport) override
        {
            if (!viewport) return E_POINTER;
            mViewport = *viewport;
            return S_OK;
        }

        HRESULT GetViewport(D3DVIEWPORT9* viewport) override
        {
            if (!viewport) return E_POINTER;
            *viewport = mViewport;
            return S_OK;
        }

        HRESULT SetScissorRect(const RECT* rect) override
        {
            if (!rect) return E_POINTER;
            mScissor = *rect;
            return S_OK;
        }

        HRESULT GetScissorRect(RECT* rect) override
        {
            if (!rect) return E_POINTER;
            *rect = mScissor;
            return S_OK;
        }

        HRESULT SetTransform(D3DTRANSFORMSTATETYPE state, const D3DMATRIX* matrix) override
        {
            if (!matrix || static_cast<unsigned>(state) >= 32) return D3DERR_INVALIDCALL;
            maTransforms[state] = *matrix;
            return S_OK;
        }

        HRESULT GetTransform(D3DTRANSFORMSTATETYPE state, D3DMATRIX* matrix) override
        {
            if (!matrix || static_cast<unsigned>(state) >= 32) return D3DERR_INVALIDCALL;
            *matrix = maTransforms[state];
            return S_OK;
        }

        HRESULT SetTexture(DWORD stage, IDirect3DBaseTexture9* texture) override
        {
            if (stage >= 16) return D3DERR_INVALIDCALL;
            if (maTextures[stage] == texture) return S_OK;
            if (texture) texture->AddRef();
            if (maTextures[stage]) maTextures[stage]->Release();
            maTextures[stage] = texture;
            return S_OK;
        }

        HRESULT GetTexture(DWORD stage, IDirect3DBaseTexture9** texture) override
        {
            if (!texture || stage >= 16) return D3DERR_INVALIDCALL;
            if (maTextures[stage]) maTextures[stage]->AddRef();
            *texture = maTextures[stage];
            return S_OK;
        }
    };

    class D3D9Adapter final : public StubIDirect3D9
    {
        std::atomic<ULONG> mReferences{1};

    public:
        HRESULT QueryInterface(REFIID iid, void** object) override
        {
            if (!object) return E_POINTER;
            if (IsEqualIID(iid, __uuidof(IUnknown)) || IsEqualIID(iid, __uuidof(IDirect3D9)))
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

        UINT GetAdapterCount() override { return 1; }

        HRESULT GetAdapterIdentifier(UINT, DWORD, D3DADAPTER_IDENTIFIER9* identifier) override
        {
            if (!identifier) return E_POINTER;
            std::memset(identifier, 0, sizeof(*identifier));
            std::strncpy(identifier->Driver, "xeredise", sizeof(identifier->Driver) - 1);
            std::strncpy(identifier->Description, "Linux Vulkan D3D9 listener", sizeof(identifier->Description) - 1);
            return S_OK;
        }

        UINT GetAdapterModeCount(UINT, D3DFORMAT) override { return 1; }

        HRESULT EnumAdapterModes(UINT, D3DFORMAT, UINT mode, D3DDISPLAYMODE* displayMode) override
        {
            if (mode != 0 || !displayMode) return D3DERR_INVALIDCALL;
            FillDisplayMode(displayMode);
            return S_OK;
        }

        HRESULT GetAdapterDisplayMode(UINT, D3DDISPLAYMODE* mode) override
        {
            if (!mode) return E_POINTER;
            FillDisplayMode(mode);
            return S_OK;
        }

        HRESULT CheckDeviceType(UINT, D3DDEVTYPE, D3DFORMAT, D3DFORMAT, BOOL) override { return S_OK; }
        HRESULT CheckDeviceFormat(UINT, D3DDEVTYPE, D3DFORMAT, DWORD, D3DRESOURCETYPE, D3DFORMAT) override { return S_OK; }
        HRESULT CheckDeviceMultiSampleType(UINT, D3DDEVTYPE, D3DFORMAT, BOOL, D3DMULTISAMPLE_TYPE type, DWORD* quality) override
        {
            if (type == D3DMULTISAMPLE_NONE || type == D3DMULTISAMPLE_2_SAMPLES || type == D3DMULTISAMPLE_4_SAMPLES)
            {
                if (quality) *quality = 1;
                return S_OK;
            }
            return D3DERR_NOTAVAILABLE;
        }
        HRESULT CheckDepthStencilMatch(UINT, D3DDEVTYPE, D3DFORMAT, D3DFORMAT, D3DFORMAT) override { return S_OK; }
        HRESULT CheckDeviceFormatConversion(UINT, D3DDEVTYPE, D3DFORMAT, D3DFORMAT) override { return S_OK; }

        HRESULT GetDeviceCaps(UINT, D3DDEVTYPE, D3DCAPS9* caps) override
        {
            if (!caps) return E_POINTER;
            FillCaps(caps);
            return S_OK;
        }

        HMONITOR GetAdapterMonitor(UINT) override { return nullptr; }

        HRESULT CreateDevice(UINT, D3DDEVTYPE, HWND window, DWORD, D3DPRESENT_PARAMETERS*, IDirect3DDevice9** device) override
        {
            if (!device) return E_POINTER;
            if (gpDevice) return D3DERR_INVALIDCALL;
            if (!VulkanBackend::Initialize(window)) return D3DERR_NOTAVAILABLE;
            gpDevice = new D3D9Device(this);
            *device = gpDevice;
            return S_OK;
        }
    };
}

extern "C" IDirect3D9* Direct3DCreate9(UINT)
{
    return new D3D9Adapter;
}

extern "C" void D3DPERF_SetOptions(DWORD) {}
extern "C" DWORD D3DPERF_GetStatus() { return 0; }
extern "C" void D3DPERF_SetMarker(D3DCOLOR, const WCHAR*) {}
extern "C" void D3DPERF_SetRegion(D3DCOLOR, const WCHAR*) {}
extern "C" int D3DPERF_BeginEvent(D3DCOLOR, const WCHAR*) { return 0; }
extern "C" int D3DPERF_EndEvent() { return 0; }
extern "C" BOOL D3DPERF_QueryRepeatFrame() { return FALSE; }
