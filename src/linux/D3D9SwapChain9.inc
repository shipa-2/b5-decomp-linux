class StubIDirect3DSwapChain9 : public IDirect3DSwapChain9
{
public:
    HRESULT QueryInterface(REFIID riid, void **ppvObject) override { return E_NOTIMPL; }
    ULONG AddRef() override { return 0; }
    ULONG Release() override { return 0; }
    HRESULT Present(const RECT *src_rect, const RECT *dst_rect, HWND dst_window_override, const RGNDATA *dirty_region, DWORD flags) override { return E_NOTIMPL; }
    HRESULT GetFrontBufferData(struct IDirect3DSurface9 *pDestSurface) override { return E_NOTIMPL; }
    HRESULT GetBackBuffer(UINT iBackBuffer, D3DBACKBUFFER_TYPE Type, struct IDirect3DSurface9 **ppBackBuffer) override { return E_NOTIMPL; }
    HRESULT GetRasterStatus(D3DRASTER_STATUS *pRasterStatus) override { return E_NOTIMPL; }
    HRESULT GetDisplayMode(D3DDISPLAYMODE *pMode) override { return E_NOTIMPL; }
    HRESULT GetDevice(struct IDirect3DDevice9 **ppDevice) override { return E_NOTIMPL; }
    HRESULT GetPresentParameters(D3DPRESENT_PARAMETERS *pPresentationParameters) override { return E_NOTIMPL; }
};
