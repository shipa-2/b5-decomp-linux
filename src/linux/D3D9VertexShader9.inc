class StubIDirect3DVertexShader9 : public IDirect3DVertexShader9
{
public:
    HRESULT QueryInterface(REFIID riid, void** ppvObject) override { return E_NOTIMPL; }
    ULONG AddRef() override { return 0; }
    ULONG Release() override { return 0; }
    HRESULT GetDevice(struct IDirect3DDevice9** ppDevice) override { return E_NOTIMPL; }
    HRESULT GetFunction(void*, UINT* pSizeOfData) override { return E_NOTIMPL; }
};
