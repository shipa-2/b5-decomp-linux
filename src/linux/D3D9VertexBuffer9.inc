class StubIDirect3DVertexBuffer9 : public IDirect3DVertexBuffer9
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
    D3DRESOURCETYPE GetType() override { return D3DRTYPE_VERTEXBUFFER; }
    HRESULT Lock(UINT OffsetToLock, UINT SizeToLock, void** ppbData, DWORD Flags) override { return E_NOTIMPL; }
    HRESULT Unlock() override { return E_NOTIMPL; }
    HRESULT GetDesc(D3DVERTEXBUFFER_DESC* pDesc) override { return E_NOTIMPL; }
};
