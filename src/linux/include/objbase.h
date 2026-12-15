#pragma once

#include "Windows.h"
#include <wine/windows/guiddef.h>

#ifndef EXTERN_C
#define EXTERN_C extern "C"
#endif
#define interface struct
#define DECLSPEC_NOVTABLE
#define DECLSPEC_UUID(value) __declspec(uuid(value))
#define COM_DECLSPEC_NOTHROW
#define STDMETHODCALLTYPE
#define STDMETHODVCALLTYPE
#define STDMETHOD(method) virtual HRESULT STDMETHODCALLTYPE method
#define STDMETHOD_(type, method) virtual type STDMETHODCALLTYPE method
#define STDMETHODV(method) virtual HRESULT STDMETHODCALLTYPE method
#define STDMETHODV_(type, method) virtual type STDMETHODCALLTYPE method
#define PURE = 0
#define THIS_
#define THIS void
#define DECLARE_INTERFACE(iface) interface DECLSPEC_NOVTABLE iface
#define DECLARE_INTERFACE_(iface, base) interface DECLSPEC_NOVTABLE iface : public base
#define DECLARE_INTERFACE_IID_(iface, base, iid) interface DECLSPEC_UUID(iid) DECLSPEC_NOVTABLE iface : public base
#define BEGIN_INTERFACE
#define END_INTERFACE
#define MAKE_HRESULT(severity, facility, code) \
    static_cast<HRESULT>(((static_cast<DWORD>(severity) << 31) | (static_cast<DWORD>(facility) << 16) | static_cast<DWORD>(code)))
#define __MSABI_LONG(value) static_cast<LONG>(value)

struct IUnknown
{
    virtual HRESULT QueryInterface(REFIID, void**) = 0;
    virtual ULONG AddRef() = 0;
    virtual ULONG Release() = 0;
};
__CRT_UUID_DECL(IUnknown, 0x00000000, 0x0000, 0x0000, 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46)
