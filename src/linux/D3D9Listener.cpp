#include <d3d9.h>
#include <SDL3/SDL.h>
#include "VulkanBackend.h"
#include "D3D9Resources.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>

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
        D3D9SwapChain* mpSwapChain = nullptr;
        D3D9Surface* mpRenderTarget = nullptr;
        D3D9Surface* mpDepthStencil = nullptr;
        IDirect3DVertexDeclaration9* mpVertexDeclaration = nullptr;
        IDirect3DVertexShader9* mpVertexShader = nullptr;
        IDirect3DPixelShader9* mpPixelShader = nullptr;
        float maVertexConstants[256][4] = {};
        float maPixelConstants[256][4] = {};
        DWORD mFvf = 0;
        std::vector<D3DVERTEXELEMENT9> mFvfElements;
        IDirect3DVertexBuffer9* mpStream0 = nullptr;
        UINT mStream0Offset = 0;
        UINT mStream0Stride = 0;
        IDirect3DIndexBuffer9* mpIndexBuffer = nullptr;

    public:
        explicit D3D9Device(IDirect3D9* parent) : mpParent(parent)
        {
            mpParent->AddRef();
            FillCaps(&mCaps);
            maRenderState[D3DRS_COLORWRITEENABLE] = 0x0000000f;
            mViewport = {0, 0, 1280, 720, 0.0f, 1.0f};
            mScissor = {0, 0, 1280, 720};
            D3DPRESENT_PARAMETERS parameters = {};
            parameters.BackBufferWidth = 1280;
            parameters.BackBufferHeight = 720;
            parameters.BackBufferFormat = D3DFMT_X8R8G8B8;
            mpSwapChain = new D3D9SwapChain(this, parameters);
        }

        ~D3D9Device()
        {
            if (mpSwapChain) mpSwapChain->Release();
            if (mpRenderTarget) mpRenderTarget->Release();
            if (mpDepthStencil) mpDepthStencil->Release();
            if (mpVertexDeclaration) mpVertexDeclaration->Release();
            if (mpVertexShader) mpVertexShader->Release();
            if (mpPixelShader) mpPixelShader->Release();
            if (mpStream0) mpStream0->Release();
            if (mpIndexBuffer) mpIndexBuffer->Release();
            for (IDirect3DBaseTexture9*& texture : maTextures)
                if (texture) texture->Release();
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

        HRESULT CreateTexture(UINT width, UINT height, UINT levels, DWORD usage, D3DFORMAT format,
                              D3DPOOL pool, IDirect3DTexture9** texture, HANDLE*) override
        {
            if (!texture || !width || !height) return D3DERR_INVALIDCALL;
            *texture = new D3D9Texture(this, width, height, levels, usage, format, pool);
            return S_OK;
        }

        HRESULT CreateVolumeTexture(UINT width, UINT height, UINT depth, UINT levels, DWORD usage,
                                    D3DFORMAT format, D3DPOOL pool, IDirect3DVolumeTexture9** texture, HANDLE*) override
        {
            if (!texture || !width || !height || !depth) return D3DERR_INVALIDCALL;
            *texture = new D3D9VolumeTexture(this, width, height, depth, usage, format, pool);
            return S_OK;
        }

        HRESULT CreateCubeTexture(UINT edge, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool,
                                  IDirect3DCubeTexture9** texture, HANDLE*) override
        {
            if (!texture || !edge) return D3DERR_INVALIDCALL;
            *texture = new D3D9CubeTexture(this, edge, usage, format, pool);
            return S_OK;
        }

        HRESULT CreateVertexBuffer(UINT length, DWORD usage, DWORD fvf, D3DPOOL pool,
                                   IDirect3DVertexBuffer9** buffer, HANDLE*) override
        {
            if (!buffer || !length) return D3DERR_INVALIDCALL;
            *buffer = new D3D9VertexBuffer(this, length, usage, fvf, pool);
            return S_OK;
        }

        HRESULT CreateIndexBuffer(UINT length, DWORD usage, D3DFORMAT format, D3DPOOL pool,
                                  IDirect3DIndexBuffer9** buffer, HANDLE*) override
        {
            if (!buffer || !length) return D3DERR_INVALIDCALL;
            *buffer = new D3D9IndexBuffer(this, length, usage, format, pool);
            return S_OK;
        }

        HRESULT CreateRenderTarget(UINT width, UINT height, D3DFORMAT format,
                                   D3DMULTISAMPLE_TYPE multisample, DWORD quality, BOOL lockable,
                                   IDirect3DSurface9** surface, HANDLE*) override
        {
            if (!surface || !width || !height) return D3DERR_INVALIDCALL;
            *surface = new D3D9Surface(this, nullptr, width, height, format, multisample, quality, lockable);
            return S_OK;
        }

        HRESULT CreateDepthStencilSurface(UINT width, UINT height, D3DFORMAT format,
                                          D3DMULTISAMPLE_TYPE multisample, DWORD quality, BOOL,
                                          IDirect3DSurface9** surface, HANDLE*) override
        {
            if (!surface || !width || !height) return D3DERR_INVALIDCALL;
            *surface = new D3D9Surface(this, nullptr, width, height, format, multisample, quality, FALSE);
            return S_OK;
        }

        HRESULT CreateOffscreenPlainSurface(UINT width, UINT height, D3DFORMAT format, D3DPOOL,
                                            IDirect3DSurface9** surface, HANDLE*) override
        {
            if (!surface || !width || !height) return D3DERR_INVALIDCALL;
            *surface = new D3D9Surface(this, nullptr, width, height, format, D3DMULTISAMPLE_NONE, 0, TRUE);
            return S_OK;
        }

        HRESULT CreateAdditionalSwapChain(D3DPRESENT_PARAMETERS* parameters, IDirect3DSwapChain9** swapChain) override
        {
            if (!parameters || !swapChain) return D3DERR_INVALIDCALL;
            *swapChain = new D3D9SwapChain(this, *parameters);
            return S_OK;
        }

        HRESULT GetSwapChain(UINT, IDirect3DSwapChain9** swapChain) override
        {
            if (!swapChain) return E_POINTER;
            mpSwapChain->AddRef();
            *swapChain = mpSwapChain;
            return S_OK;
        }

        HRESULT GetBackBuffer(UINT, UINT, D3DBACKBUFFER_TYPE type, IDirect3DSurface9** surface) override
        {
            return mpSwapChain->GetBackBuffer(0, type, surface);
        }

        HRESULT SetRenderTarget(DWORD, IDirect3DSurface9* target) override
        {
            if (mpRenderTarget == target) return S_OK;
            if (target) target->AddRef();
            if (mpRenderTarget) mpRenderTarget->Release();
            mpRenderTarget = static_cast<D3D9Surface*>(target);
            if (!target || mpRenderTarget == mpSwapChain->BackBuffer())
            {
                VulkanBackend::SetRenderTarget(nullptr);
            }
            else
            {
                D3DSURFACE_DESC desc;
                mpRenderTarget->GetDesc(&desc);
                const VulkanBackend::TextureBinding binding = {mpRenderTarget->GpuIdentity(), nullptr,
                    desc.Width, desc.Height, static_cast<uint32_t>(desc.Format), 0};
                VulkanBackend::SetRenderTarget(&binding);
            }
            return S_OK;
        }

        HRESULT GetRenderTarget(DWORD, IDirect3DSurface9** target) override
        {
            if (!target) return E_POINTER;
            if (mpRenderTarget) mpRenderTarget->AddRef();
            *target = mpRenderTarget;
            return S_OK;
        }

        HRESULT SetDepthStencilSurface(IDirect3DSurface9* target) override
        {
            if (mpDepthStencil == target) return S_OK;
            if (target) target->AddRef();
            if (mpDepthStencil) mpDepthStencil->Release();
            mpDepthStencil = static_cast<D3D9Surface*>(target);
            return S_OK;
        }

        HRESULT GetDepthStencilSurface(IDirect3DSurface9** target) override
        {
            if (!target) return E_POINTER;
            if (mpDepthStencil) mpDepthStencil->AddRef();
            *target = mpDepthStencil;
            return S_OK;
        }

        HRESULT StretchRect(IDirect3DSurface9* source, const RECT* sourceRect,
                            IDirect3DSurface9* destination, const RECT* destinationRect,
                            D3DTEXTUREFILTERTYPE) override
        {
            if (!source || !destination) return D3DERR_INVALIDCALL;
            auto* src = static_cast<D3D9Surface*>(source);
            auto* dst = static_cast<D3D9Surface*>(destination);
            D3DSURFACE_DESC srcDesc, dstDesc;
            src->GetDesc(&srcDesc);
            dst->GetDesc(&dstDesc);
            const RECT srcBounds = sourceRect ? *sourceRect : RECT{0, 0, static_cast<LONG>(srcDesc.Width), static_cast<LONG>(srcDesc.Height)};
            const RECT dstBounds = destinationRect ? *destinationRect : RECT{0, 0, static_cast<LONG>(dstDesc.Width), static_cast<LONG>(dstDesc.Height)};
            const LONG srcWidth = srcBounds.right - srcBounds.left;
            const LONG srcHeight = srcBounds.bottom - srcBounds.top;
            if (srcWidth <= 0 || srcHeight <= 0) return D3DERR_INVALIDCALL;
            const LONG left = std::max<LONG>(0, dstBounds.left);
            const LONG top = std::max<LONG>(0, dstBounds.top);
            const LONG right = std::min(static_cast<LONG>(dstDesc.Width), dstBounds.right);
            const LONG bottom = std::min(static_cast<LONG>(dstDesc.Height), dstBounds.bottom);
            for (LONG y = top; y < bottom; ++y)
            {
                const LONG srcY = srcBounds.top + (y - dstBounds.top) * srcHeight / (dstBounds.bottom - dstBounds.top);
                for (LONG x = left; x < right; ++x)
                {
                    const LONG srcX = srcBounds.left + (x - dstBounds.left) * srcWidth / (dstBounds.right - dstBounds.left);
                    if (srcX < 0 || srcY < 0 || srcX >= static_cast<LONG>(srcDesc.Width) || srcY >= static_cast<LONG>(srcDesc.Height)) continue;
                    std::memcpy(dst->Pixels() + (static_cast<size_t>(y) * dstDesc.Width + x) * 4,
                                src->Pixels() + (static_cast<size_t>(srcY) * srcDesc.Width + srcX) * 4, 4);
                }
            }
            return S_OK;
        }

        HRESULT ColorFill(IDirect3DSurface9* surface, const RECT* rect, D3DCOLOR color) override
        {
            if (!surface) return D3DERR_INVALIDCALL;
            auto* target = static_cast<D3D9Surface*>(surface);
            D3DSURFACE_DESC desc;
            target->GetDesc(&desc);
            const RECT bounds = rect ? *rect : RECT{0, 0, static_cast<LONG>(desc.Width), static_cast<LONG>(desc.Height)};
            const LONG left = std::max<LONG>(0, bounds.left);
            const LONG top = std::max<LONG>(0, bounds.top);
            const LONG right = std::min(static_cast<LONG>(desc.Width), bounds.right);
            const LONG bottom = std::min(static_cast<LONG>(desc.Height), bounds.bottom);
            for (LONG y = top; y < bottom; ++y)
                for (LONG x = left; x < right; ++x)
                    std::memcpy(target->Pixels() + (static_cast<size_t>(y) * desc.Width + x) * 4, &color, 4);
            return S_OK;
        }

        HRESULT Clear(DWORD, const D3DRECT*, DWORD flags, D3DCOLOR color, float, DWORD) override
        {
            if ((flags & D3DCLEAR_TARGET) && mpRenderTarget)
                ColorFill(mpRenderTarget, nullptr, color);
            if (flags & D3DCLEAR_TARGET)
                return VulkanBackend::Clear(color, true) ? S_OK : D3DERR_NOTAVAILABLE;
            if ((flags & (D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL)) && !mpDepthStencil)
                return D3DERR_INVALIDCALL;
            return S_OK;
        }

        HRESULT SetFVF(DWORD fvf) override
        {
            mFvf = fvf;
            if (mpVertexDeclaration) { mpVertexDeclaration->Release(); mpVertexDeclaration = nullptr; }
            mFvfElements.clear();
            uint16_t offset = 0;
            const DWORD position = fvf & D3DFVF_POSITION_MASK;
            if (position == D3DFVF_XYZRHW)
            {
                mFvfElements.push_back({0, offset, D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_POSITIONT, 0});
                offset += 16;
            }
            else if (position == D3DFVF_XYZ || position == D3DFVF_XYZW)
            {
                mFvfElements.push_back({0, offset, position == D3DFVF_XYZ ? D3DDECLTYPE_FLOAT3 : D3DDECLTYPE_FLOAT4,
                                        0, D3DDECLUSAGE_POSITION, 0});
                offset += position == D3DFVF_XYZ ? 12 : 16;
            }
            else if (position >= D3DFVF_XYZB1 && position <= D3DFVF_XYZB5)
            {
                const uint8_t weights = static_cast<uint8_t>((position - D3DFVF_XYZB1) / 2 + 1);
                mFvfElements.push_back({0, offset, weights == 1 ? D3DDECLTYPE_FLOAT1 : weights == 2 ? D3DDECLTYPE_FLOAT2
                    : weights == 3 ? D3DDECLTYPE_FLOAT3 : D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_POSITION, 0});
                offset += weights * 4;
                mFvfElements.push_back({0, offset, (fvf & D3DFVF_LASTBETA_D3DCOLOR) ? D3DDECLTYPE_D3DCOLOR : D3DDECLTYPE_UBYTE4,
                                        0, D3DDECLUSAGE_BLENDINDICES, 0});
                offset += 4;
            }
            if (fvf & D3DFVF_NORMAL)
            {
                mFvfElements.push_back({0, offset, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_NORMAL, 0});
                offset += 12;
            }
            if (fvf & D3DFVF_PSIZE)
            {
                mFvfElements.push_back({0, offset, D3DDECLTYPE_FLOAT1, 0, D3DDECLUSAGE_PSIZE, 0});
                offset += 4;
            }
            if (fvf & D3DFVF_DIFFUSE)
            {
                mFvfElements.push_back({0, offset, D3DDECLTYPE_D3DCOLOR, 0, D3DDECLUSAGE_COLOR, 0});
                offset += 4;
            }
            if (fvf & D3DFVF_SPECULAR)
            {
                mFvfElements.push_back({0, offset, D3DDECLTYPE_D3DCOLOR, 0, D3DDECLUSAGE_COLOR, 1});
                offset += 4;
            }
            const uint32_t texCount = (fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
            for (uint32_t index = 0; index < texCount; ++index)
            {
                const uint32_t format = (fvf >> (index * 2 + 16)) & 0x3;
                mFvfElements.push_back({0, offset, format == 0 ? D3DDECLTYPE_FLOAT2 : format == 1 ? D3DDECLTYPE_FLOAT3
                    : format == 2 ? D3DDECLTYPE_FLOAT4 : D3DDECLTYPE_FLOAT1, 0, D3DDECLUSAGE_TEXCOORD,
                    static_cast<uint8_t>(index)});
                offset += (format == 0 ? 2 : format == 1 ? 3 : format == 2 ? 4 : 1) * 4;
            }
            mFvfElements.push_back(D3DDECL_END());
            return S_OK;
        }

        HRESULT GetFVF(DWORD* fvf) override
        {
            if (!fvf) return E_POINTER;
            *fvf = mFvf;
            return S_OK;
        }

        const std::vector<D3DVERTEXELEMENT9>* ActiveElements() const
        {
            if (mpVertexDeclaration)
                return &static_cast<D3D9Declaration*>(mpVertexDeclaration)->Elements();
            return mFvfElements.empty() ? nullptr : &mFvfElements;
        }

        HRESULT DrawPrimitiveUP(D3DPRIMITIVETYPE primitiveType, UINT primitiveCount, const void* data, UINT stride) override
        {
            if (!data || !primitiveCount || !stride) return D3DERR_INVALIDCALL;
            VulkanBackend::DrawCall call = {};
            call.vertexSpirv = mpVertexShader ? &static_cast<D3D9VertexShader*>(mpVertexShader)->Spirv() : nullptr;
            call.pixelSpirv = mpPixelShader ? &static_cast<D3D9PixelShader*>(mpPixelShader)->Spirv() : nullptr;
            call.vertexBytecode = mpVertexShader ? &static_cast<D3D9VertexShader*>(mpVertexShader)->Bytecode() : nullptr;
            call.vertexSignatures = mpVertexShader ? &static_cast<D3D9VertexShader*>(mpVertexShader)->Signatures() : nullptr;
            call.pixelSignatures = mpPixelShader ? &static_cast<D3D9PixelShader*>(mpPixelShader)->Signatures() : nullptr;
            call.elements = ActiveElements();
            call.vertexConstants = maVertexConstants;
            call.pixelConstants = maPixelConstants;
            call.renderStates = maRenderState;
            call.primitiveType = primitiveType;
            call.primitiveCount = primitiveCount;
            call.data = data;
            call.stride = stride;
            call.viewport = mViewport;
            call.scissor = mScissor;
            for (uint32_t stage = 0; stage < 16; ++stage)
            {
                if (!maTextures[stage] || maTextures[stage]->GetType() != D3DRTYPE_TEXTURE) continue;
                const auto* texture = static_cast<const D3D9Texture*>(maTextures[stage]);
                call.textures[stage] = {texture, texture->Pixels(), texture->Width(), texture->Height(),
                    static_cast<uint32_t>(texture->Format()), texture->Revision()};
            }
            return VulkanBackend::Draw(call) ? S_OK : D3DERR_NOTAVAILABLE;
        }

        HRESULT DrawIndexedPrimitiveUP(D3DPRIMITIVETYPE primitiveType, UINT, UINT, UINT primitiveCount,
                                       const void* indexData, D3DFORMAT indexFormat, const void* data, UINT stride) override
        {
            if (!indexData || !data || !primitiveCount || !stride) return D3DERR_INVALIDCALL;
            const UINT indexCount = primitiveType == D3DPT_TRIANGLELIST ? primitiveCount * 3
                : primitiveType == D3DPT_TRIANGLESTRIP ? primitiveCount + 2 : primitiveCount + 1;
            std::vector<uint8_t> expanded(static_cast<size_t>(indexCount) * stride);
            for (UINT index = 0; index < indexCount; ++index)
            {
                const UINT vertex = indexFormat == D3DFMT_INDEX16
                    ? static_cast<const uint16_t*>(indexData)[index]
                    : static_cast<const uint32_t*>(indexData)[index];
                std::memcpy(expanded.data() + static_cast<size_t>(index) * stride,
                            static_cast<const uint8_t*>(data) + static_cast<size_t>(vertex) * stride, stride);
            }
            return DrawPrimitiveUP(primitiveType, primitiveCount, expanded.data(), stride);
        }

        HRESULT SetStreamSource(UINT stream, IDirect3DVertexBuffer9* buffer, UINT offset, UINT stride) override
        {
            if (stream != 0) return S_OK;
            if (mpStream0 == buffer) { mStream0Offset = offset; mStream0Stride = stride; return S_OK; }
            if (buffer) buffer->AddRef();
            if (mpStream0) mpStream0->Release();
            mpStream0 = buffer;
            mStream0Offset = offset;
            mStream0Stride = stride;
            return S_OK;
        }

        HRESULT GetStreamSource(UINT stream, IDirect3DVertexBuffer9** buffer, UINT* offset, UINT* stride) override
        {
            if (!buffer || stream != 0) return D3DERR_INVALIDCALL;
            if (mpStream0) mpStream0->AddRef();
            *buffer = mpStream0;
            if (offset) *offset = mStream0Offset;
            if (stride) *stride = mStream0Stride;
            return S_OK;
        }

        HRESULT SetIndices(IDirect3DIndexBuffer9* buffer) override
        {
            if (mpIndexBuffer == buffer) return S_OK;
            if (buffer) buffer->AddRef();
            if (mpIndexBuffer) mpIndexBuffer->Release();
            mpIndexBuffer = buffer;
            return S_OK;
        }

        HRESULT GetIndices(IDirect3DIndexBuffer9** buffer) override
        {
            if (!buffer) return E_POINTER;
            if (mpIndexBuffer) mpIndexBuffer->AddRef();
            *buffer = mpIndexBuffer;
            return S_OK;
        }

        HRESULT DrawPrimitive(D3DPRIMITIVETYPE primitiveType, UINT startVertex, UINT primitiveCount) override
        {
            if (!mpStream0 || !mStream0Stride) return D3DERR_INVALIDCALL;
            const auto* vb = static_cast<D3D9VertexBuffer*>(mpStream0);
            const size_t offset = static_cast<size_t>(mStream0Offset) + static_cast<size_t>(startVertex) * mStream0Stride;
            if (offset > vb->Size()) return D3DERR_INVALIDCALL;
            return DrawPrimitiveUP(primitiveType, primitiveCount, vb->Data() + offset, mStream0Stride);
        }

        HRESULT DrawIndexedPrimitive(D3DPRIMITIVETYPE primitiveType, INT baseVertexIndex, UINT, UINT,
                                     UINT startIndex, UINT primitiveCount) override
        {
            if (!mpStream0 || !mpIndexBuffer || !mStream0Stride) return D3DERR_INVALIDCALL;
            const auto* vb = static_cast<D3D9VertexBuffer*>(mpStream0);
            const auto* ib = static_cast<D3D9IndexBuffer*>(mpIndexBuffer);
            const UINT indexCount = primitiveType == D3DPT_TRIANGLELIST ? primitiveCount * 3
                : primitiveType == D3DPT_TRIANGLESTRIP ? primitiveCount + 2 : primitiveCount + 1;
            const bool is16 = ib->IndexFormat() == D3DFMT_INDEX16;
            const size_t indexBytes = is16 ? 2 : 4;
            if (static_cast<size_t>(startIndex) * indexBytes + static_cast<size_t>(indexCount) * indexBytes > ib->Size())
                return D3DERR_INVALIDCALL;
            const BYTE* indices = ib->Data() + static_cast<size_t>(startIndex) * indexBytes;
            const UINT maxVertices = (vb->Size() - std::min<UINT>(vb->Size(), mStream0Offset)) / mStream0Stride;
            std::vector<uint8_t> expanded(static_cast<size_t>(indexCount) * mStream0Stride);
            for (UINT index = 0; index < indexCount; ++index)
            {
                const INT raw = is16 ? reinterpret_cast<const uint16_t*>(indices)[index]
                                     : static_cast<INT>(reinterpret_cast<const uint32_t*>(indices)[index]);
                const int64_t vertex = static_cast<int64_t>(baseVertexIndex) + raw;
                if (vertex < 0 || static_cast<UINT>(vertex) >= maxVertices) continue;
                std::memcpy(expanded.data() + static_cast<size_t>(index) * mStream0Stride,
                            vb->Data() + mStream0Offset + static_cast<size_t>(vertex) * mStream0Stride, mStream0Stride);
            }
            return DrawPrimitiveUP(primitiveType, primitiveCount, expanded.data(), mStream0Stride);
        }

        HRESULT CreateVertexDeclaration(const D3DVERTEXELEMENT9* elements, IDirect3DVertexDeclaration9** declaration) override
        {
            if (!declaration || !elements) return E_POINTER;
            *declaration = new D3D9Declaration(this, elements);
            return S_OK;
        }

        HRESULT CreateVertexShader(const DWORD* bytecode, IDirect3DVertexShader9** shader) override
        {
            if (!shader || !bytecode) return E_POINTER;
            *shader = new D3D9VertexShader(this, bytecode);
            return S_OK;
        }

        HRESULT CreatePixelShader(const DWORD* bytecode, IDirect3DPixelShader9** shader) override
        {
            if (!shader || !bytecode) return E_POINTER;
            *shader = new D3D9PixelShader(this, bytecode);
            return S_OK;
        }

        HRESULT SetVertexDeclaration(IDirect3DVertexDeclaration9* declaration) override
        {
            if (mpVertexDeclaration == declaration) return S_OK;
            if (declaration) declaration->AddRef();
            if (mpVertexDeclaration) mpVertexDeclaration->Release();
            mpVertexDeclaration = declaration;
            if (declaration) mFvf = 0;
            return S_OK;
        }

        HRESULT GetVertexDeclaration(IDirect3DVertexDeclaration9** declaration) override
        {
            if (!declaration) return E_POINTER;
            if (mpVertexDeclaration) mpVertexDeclaration->AddRef();
            *declaration = mpVertexDeclaration;
            return S_OK;
        }

        HRESULT SetVertexShader(IDirect3DVertexShader9* shader) override
        {
            if (mpVertexShader == shader) return S_OK;
            if (shader) shader->AddRef();
            if (mpVertexShader) mpVertexShader->Release();
            mpVertexShader = shader;
            return S_OK;
        }

        HRESULT GetVertexShader(IDirect3DVertexShader9** shader) override
        {
            if (!shader) return E_POINTER;
            if (mpVertexShader) mpVertexShader->AddRef();
            *shader = mpVertexShader;
            return S_OK;
        }

        HRESULT SetPixelShader(IDirect3DPixelShader9* shader) override
        {
            if (mpPixelShader == shader) return S_OK;
            if (shader) shader->AddRef();
            if (mpPixelShader) mpPixelShader->Release();
            mpPixelShader = shader;
            return S_OK;
        }

        HRESULT GetPixelShader(IDirect3DPixelShader9** shader) override
        {
            if (!shader) return E_POINTER;
            if (mpPixelShader) mpPixelShader->AddRef();
            *shader = mpPixelShader;
            return S_OK;
        }

        HRESULT SetVertexShaderConstantF(UINT start, const float* data, UINT count) override
        {
            if (!data || start >= 256 || count > 256 - start) return D3DERR_INVALIDCALL;
            std::memcpy(maVertexConstants[start], data, count * 4 * sizeof(float));
            return S_OK;
        }

        HRESULT GetVertexShaderConstantF(UINT start, float* data, UINT count) override
        {
            if (!data || start >= 256 || count > 256 - start) return D3DERR_INVALIDCALL;
            std::memcpy(data, maVertexConstants[start], count * 4 * sizeof(float));
            return S_OK;
        }

        HRESULT SetPixelShaderConstantF(UINT start, const float* data, UINT count) override
        {
            if (!data || start >= 256 || count > 256 - start) return D3DERR_INVALIDCALL;
            std::memcpy(maPixelConstants[start], data, count * 4 * sizeof(float));
            return S_OK;
        }

        HRESULT GetPixelShaderConstantF(UINT start, float* data, UINT count) override
        {
            if (!data || start >= 256 || count > 256 - start) return D3DERR_INVALIDCALL;
            std::memcpy(data, maPixelConstants[start], count * 4 * sizeof(float));
            return S_OK;
        }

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
            IDirect3DSurface9* backBuffer = nullptr;
            if (FAILED(mpSwapChain->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &backBuffer))) return D3DERR_NOTAVAILABLE;
            D3DSURFACE_DESC desc;
            backBuffer->GetDesc(&desc);
            const bool presented = VulkanBackend::Present(static_cast<D3D9Surface*>(backBuffer)->Pixels(), desc.Width, desc.Height);
            backBuffer->Release();
            return presented ? S_OK : D3DERR_NOTAVAILABLE;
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

extern "C" IDirect3D9* Direct3DCreate9(UINT sdkVersion)
{
    using CreateFunction = IDirect3D9* (*)(UINT);
    static CreateFunction create = reinterpret_cast<CreateFunction>([] {
        void* library = dlopen("vendor/dxvk/libdxvk_d3d9.so", RTLD_NOW | RTLD_LOCAL);
        if (!library)
        {
            SDL_Log("[d3d9] DXVK unavailable, using fallback backend: %s", dlerror());
            return static_cast<void*>(nullptr);
        }
        return dlsym(library, "Direct3DCreate9");
    }());
    const char* renderer = std::getenv("B5Render");
    const bool useDxvk = !renderer || std::strcmp(renderer, "native") != 0;
    if (useDxvk && create)
    {
        if (!std::getenv("DXVK_WSI_DRIVER")) setenv("DXVK_WSI_DRIVER", "SDL3", 0);
        try
        {
            IDirect3D9* dxvk = create(sdkVersion);
            if (dxvk) return dxvk;
        }
        catch (const std::exception& error)
        {
            SDL_Log("[d3d9] DXVK initialization failed: %s", error.what());
        }
        SDL_Log("[d3d9] DXVK rejected SDK %u, using fallback backend", sdkVersion);
    }
    return new D3D9Adapter;
}

extern "C" void D3DPERF_SetOptions(DWORD) {}
extern "C" DWORD D3DPERF_GetStatus() { return 0; }
extern "C" void D3DPERF_SetMarker(D3DCOLOR, const WCHAR*) {}
extern "C" void D3DPERF_SetRegion(D3DCOLOR, const WCHAR*) {}
extern "C" int D3DPERF_BeginEvent(D3DCOLOR, const WCHAR*) { return 0; }
extern "C" int D3DPERF_EndEvent() { return 0; }
extern "C" BOOL D3DPERF_QueryRepeatFrame() { return FALSE; }
