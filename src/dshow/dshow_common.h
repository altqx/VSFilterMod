/*
 *  Common pure-Win32/COM definitions for the VSFilterMod DirectShow filter.
 *
 *  Must NEVER include src/compat/, src/subtitles/, or src/font/.
 *  Uses zero MFC and zero ATL headers so it builds on x86, x64, and ARM64
 *  with the standard Windows SDK and static CRT (/MT).
 *
 *  This Program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2, or (at your option)
 *  any later version.
 */

#pragma once

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif

#include <streams.h>
#include <dvdmedia.h>
#include <olectl.h>
#include <commdlg.h>
#include <shellapi.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#ifndef countof
#define countof(a) (sizeof(a) / sizeof((a)[0]))
#endif

#ifndef QI
#define QI(i) (riid == __uuidof(i)) ? GetInterface(static_cast<i*>(this), ppv) :
#endif

#ifndef QI2
#define QI2(i) (riid == IID_##i) ? GetInterface(static_cast<i*>(this), ppv) :
#endif

namespace vsfm_dshow {

template <typename T>
class ComPtr
{
    T* m_ptr = nullptr;

public:
    ComPtr() = default;
    ComPtr(std::nullptr_t) : m_ptr(nullptr) {}

    ComPtr(T* p) : m_ptr(p)
    {
        if (m_ptr)
            m_ptr->AddRef();
    }

    ComPtr(const ComPtr& o) : m_ptr(o.m_ptr)
    {
        if (m_ptr)
            m_ptr->AddRef();
    }

    ComPtr(ComPtr&& o) noexcept : m_ptr(o.m_ptr)
    {
        o.m_ptr = nullptr;
    }

    ~ComPtr()
    {
        Release();
    }

    ComPtr& operator=(std::nullptr_t)
    {
        Release();
        return *this;
    }

    ComPtr& operator=(T* p)
    {
        if (m_ptr != p) {
            if (p)
                p->AddRef();
            if (m_ptr)
                m_ptr->Release();
            m_ptr = p;
        }
        return *this;
    }

    ComPtr& operator=(const ComPtr& o)
    {
        return *this = o.m_ptr;
    }

    ComPtr& operator=(ComPtr&& o) noexcept
    {
        if (this != std::addressof(o)) {
            Release();
            m_ptr = o.m_ptr;
            o.m_ptr = nullptr;
        }
        return *this;
    }

    void Release()
    {
        if (m_ptr) {
            T* p = m_ptr;
            m_ptr = nullptr;
            p->Release();
        }
    }

    void Attach(T* p)
    {
        if (m_ptr)
            m_ptr->Release();
        m_ptr = p;
    }

    T* Detach()
    {
        T* p = m_ptr;
        m_ptr = nullptr;
        return p;
    }

    T* Get() const { return m_ptr; }
    operator T*() const { return m_ptr; }
    T* operator->() const { return m_ptr; }
    explicit operator bool() const { return m_ptr != nullptr; }
    bool operator!() const { return m_ptr == nullptr; }

    T** operator&()
    {
        Release();
        return &m_ptr;
    }

    HRESULT CoCreateInstance(REFCLSID rclsid, LPUNKNOWN pUnkOuter = nullptr,
                             DWORD dwClsContext = CLSCTX_INPROC_SERVER)
    {
        Release();
        return ::CoCreateInstance(rclsid, pUnkOuter, dwClsContext, __uuidof(T),
                                  reinterpret_cast<void**>(&m_ptr));
    }

    template <typename U>
    HRESULT QueryInterface(U** pp) const
    {
        if (!pp)
            return E_POINTER;
        *pp = nullptr;
        return m_ptr ? m_ptr->QueryInterface(__uuidof(U), reinterpret_cast<void**>(pp)) : E_NOINTERFACE;
    }

    template <typename U>
    ComPtr<U> As() const
    {
        ComPtr<U> out;
        if (m_ptr)
            m_ptr->QueryInterface(__uuidof(U), reinterpret_cast<void**>(&out));
        return out;
    }
};

template <typename U>
ComPtr<U> QueryAs(IUnknown* unk)
{
    ComPtr<U> out;
    if (unk)
        unk->QueryInterface(__uuidof(U), reinterpret_cast<void**>(&out));
    return out;
}

class PinInfo : public PIN_INFO
{
public:
    PinInfo() { pFilter = nullptr; dir = PINDIR_INPUT; achName[0] = L'\0'; }
    ~PinInfo()
    {
        if (pFilter)
            pFilter->Release();
    }
};

class FilterInfo : public FILTER_INFO
{
public:
    FilterInfo() { pGraph = nullptr; achName[0] = L'\0'; }
    ~FilterInfo()
    {
        if (pGraph)
            pGraph->Release();
    }
};

template <class T>
static CUnknown* WINAPI CreateInstance(LPUNKNOWN lpunk, HRESULT* phr)
{
    *phr = S_OK;
    CUnknown* punk = new (std::nothrow) T(lpunk, phr);
    if (!punk)
        *phr = E_OUTOFMEMORY;
    return punk;
}

inline int RectWidth(const RECT& r) { return r.right - r.left; }
inline int RectHeight(const RECT& r) { return r.bottom - r.top; }
inline bool RectIsEmpty(const RECT& r) { return r.left >= r.right || r.top >= r.bottom; }
inline RECT MakeRect(LONG l, LONG t, LONG r, LONG b)
{
    RECT rc = {l, t, r, b};
    return rc;
}

UINT RegReadInt(LPCWSTR section, LPCWSTR name, UINT defVal);
void RegWriteInt(LPCWSTR section, LPCWSTR name, UINT val);
std::wstring RegReadString(LPCWSTR section, LPCWSTR name, LPCWSTR defVal = L"");
void RegWriteString(LPCWSTR section, LPCWSTR name, LPCWSTR val);
bool RegReadBinary(LPCWSTR section, LPCWSTR name, void* buf, DWORD bufSize);
void RegWriteBinary(LPCWSTR section, LPCWSTR name, const void* buf, DWORD bufSize);

} // namespace vsfm_dshow

struct __declspec(uuid("A0DD28E1-61C0-4539-A7E6-14544AFF092E"))
IFilterVersion : public IUnknown
{
    STDMETHOD_(DWORD, GetFilterVersion)() PURE;
};

struct __declspec(uuid("EBAFBCBE-BDE0-489A-9789-05D5692E3A93"))
IDSMResourceBag : public IUnknown
{
    STDMETHOD_(DWORD, ResGetCount)() PURE;
    STDMETHOD(ResGet)(DWORD iIndex, BSTR* ppName, BSTR* ppDesc, BSTR* ppMime,
                      BYTE** ppData, DWORD* pDataLen, DWORD_PTR* pTag) PURE;
    STDMETHOD(ResSet)(DWORD iIndex, LPCWSTR pName, LPCWSTR pDesc, LPCWSTR pMime,
                      BYTE* pData, DWORD len, DWORD_PTR tag) PURE;
    STDMETHOD(ResAppend)(LPCWSTR pName, LPCWSTR pDesc, LPCWSTR pMime,
                         BYTE* pData, DWORD len, DWORD_PTR tag) PURE;
    STDMETHOD(ResRemoveAt)(DWORD iIndex) PURE;
    STDMETHOD(ResRemoveAll)(DWORD_PTR tag) PURE;
};
