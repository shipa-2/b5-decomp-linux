class StubIDirect3DBaseTexture9 : public IDirect3DBaseTexture9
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
    D3DRESOURCETYPE GetType() override { return D3DRTYPE_TEXTURE; }
    DWORD SetLOD(DWORD LODNew) override { return 0; }
    DWORD GetLOD() override { return 0; }
    DWORD GetLevelCount() override { return 0; }
    HRESULT SetAutoGenFilterType(D3DTEXTUREFILTERTYPE FilterType) override { return E_NOTIMPL; }
    D3DTEXTUREFILTERTYPE GetAutoGenFilterType() override { return D3DTEXF_LINEAR; }
    void GenerateMipSubLevels() override {  }
};
