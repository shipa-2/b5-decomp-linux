class StubIDirect3DSurface9 : public IDirect3DSurface9
{
public:
    HRESULT QueryInterface(REFIID riid, void** ppvObject) override { return E_NOTIMPL; }
    ULONG AddRef() override { return 0; }
    ULONG Release() override { return 0; }
    HRESULT GetDevice(struct IDirect3DDevice9** ppDevice) override { return E_NOTIMPL; }
    HRESULT SetPrivateData(REFGUID guid, const void *data, DWORD data_size, DWORD flags) override { return E_NOTIMPL; }
    HRESULT GetPrivateData(REFGUID refguid, void* pData, DWORD* pSizeOfData) override { return E_NOTIMPL; }
    HRESULT FreePrivateData(REFGUID refguid) override { return E_NOTIMPL; }
    DWORD SetPriority(DWORD PriorityNew) override { return 0; }
    DWORD GetPriority() override { return 0; }
    void PreLoad() override {  }
    D3DRESOURCETYPE GetType() override { return D3DRTYPE_SURFACE; }
    HRESULT GetContainer(REFIID riid, void** ppContainer) override { return E_NOTIMPL; }
    HRESULT GetDesc(D3DSURFACE_DESC* pDesc) override { return E_NOTIMPL; }
    HRESULT LockRect(D3DLOCKED_RECT *locked_rect, const RECT *rect, DWORD flags) override { return E_NOTIMPL; }
    HRESULT UnlockRect() override { return E_NOTIMPL; }
    HRESULT GetDC(HDC* phdc) override { return E_NOTIMPL; }
    HRESULT ReleaseDC(HDC hdc) override { return E_NOTIMPL; }
};
