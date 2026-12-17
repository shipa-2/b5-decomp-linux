class StubIDirect3DVertexDeclaration9 : public IDirect3DVertexDeclaration9
{
public:
    HRESULT QueryInterface(REFIID riid, void** ppvObject) override { return E_NOTIMPL; }
    ULONG AddRef() override { return 0; }
    ULONG Release() override { return 0; }
    HRESULT GetDevice(struct IDirect3DDevice9** ppDevice) override { return E_NOTIMPL; }
    HRESULT GetDeclaration(D3DVERTEXELEMENT9*, UINT* pNumElements) override { return E_NOTIMPL; }
};
