/*
 *  COM adapter bridging ISubPicProvider + ISubStream to the opaque core ABI.
 *
 *  This Program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2, or (at your option)
 *  any later version.
 */

#include "CoreSubStream.h"

#include <vector>

CCoreSubStream::CCoreSubStream(VsfmCoreSub* core)
    : CUnknown(NAME("CCoreSubStream"), nullptr)
    , m_core(core)
{
}

CCoreSubStream::~CCoreSubStream()
{
    if (m_core) {
        vsfm_core_destroy(m_core);
        m_core = nullptr;
    }
}

STDMETHODIMP CCoreSubStream::NonDelegatingQueryInterface(REFIID riid, void** ppv)
{
    CheckPointer(ppv, E_POINTER);
    *ppv = nullptr;

    if (riid == __uuidof(CCoreSubStream)) {
        *ppv = static_cast<CCoreSubStream*>(this);
        AddRef();
        return S_OK;
    }

    return
        QI(IPersist)
        QI(ISubStream)
        QI(ISubPicProvider)
        __super::NonDelegatingQueryInterface(riid, ppv);
}

STDMETHODIMP CCoreSubStream::Lock()
{
    if (!m_core)
        return E_FAIL;
    vsfm_core_lock(m_core);
    return S_OK;
}

STDMETHODIMP CCoreSubStream::Unlock()
{
    if (!m_core)
        return E_FAIL;
    vsfm_core_unlock(m_core);
    return S_OK;
}

STDMETHODIMP_(POSITION) CCoreSubStream::GetStartPosition(REFERENCE_TIME rt, double fps)
{
    return reinterpret_cast<POSITION>(vsfm_core_get_start_pos(m_core, rt, fps));
}

STDMETHODIMP_(POSITION) CCoreSubStream::GetNext(POSITION pos)
{
    return reinterpret_cast<POSITION>(vsfm_core_get_next_pos(m_core, reinterpret_cast<VsfmCorePos>(pos)));
}

STDMETHODIMP_(REFERENCE_TIME) CCoreSubStream::GetStart(POSITION pos, double fps)
{
    return vsfm_core_get_start(m_core, reinterpret_cast<VsfmCorePos>(pos), fps);
}

STDMETHODIMP_(REFERENCE_TIME) CCoreSubStream::GetStop(POSITION pos, double fps)
{
    return vsfm_core_get_stop(m_core, reinterpret_cast<VsfmCorePos>(pos), fps);
}

STDMETHODIMP_(bool) CCoreSubStream::IsAnimated(POSITION pos)
{
    return vsfm_core_is_animated(m_core, reinterpret_cast<VsfmCorePos>(pos)) != 0;
}

STDMETHODIMP CCoreSubStream::Render(SubPicDesc& spd, REFERENCE_TIME rt, double fps, RECT& bbox)
{
    VsfmCoreSubPic pic = {};
    pic.type = spd.type;
    pic.w = spd.w;
    pic.h = spd.h;
    pic.bpp = spd.bpp;
    pic.pitch = spd.pitch;
    pic.bits = spd.bits;
    pic.vidrect.left = spd.vidrect.left;
    pic.vidrect.top = spd.vidrect.top;
    pic.vidrect.right = spd.vidrect.right;
    pic.vidrect.bottom = spd.vidrect.bottom;

    VsfmCoreRect out = {0, 0, 0, 0};
    int rc = vsfm_core_render(m_core, &pic, rt, fps, &out);
    bbox.left = out.left;
    bbox.top = out.top;
    bbox.right = out.right;
    bbox.bottom = out.bottom;

    if (rc > 0)
        return S_OK;
    if (rc == 0)
        return S_FALSE;
    return E_FAIL;
}

STDMETHODIMP CCoreSubStream::GetTextureSize(POSITION /*pos*/, SIZE& /*MaxTextureSize*/,
                                            SIZE& /*VirtualSize*/, POINT& /*VirtualTopLeft*/)
{
    return E_NOTIMPL;
}

STDMETHODIMP CCoreSubStream::GetClassID(CLSID* pClassID)
{
    if (!pClassID)
        return E_POINTER;
    *pClassID = __uuidof(CCoreSubStream);
    return S_OK;
}

STDMETHODIMP_(int) CCoreSubStream::GetStreamCount()
{
    return vsfm_core_get_stream_count(m_core);
}

STDMETHODIMP CCoreSubStream::GetStreamInfo(int i, WCHAR** ppName, LCID* pLCID)
{
    uint32_t lcid = 0;
    int len = vsfm_core_get_stream_info(m_core, i, nullptr, 0, &lcid);
    if (len < 0)
        return E_INVALIDARG;

    if (ppName) {
        *ppName = static_cast<WCHAR*>(CoTaskMemAlloc(static_cast<size_t>(len + 1) * sizeof(WCHAR)));
        if (!*ppName)
            return E_OUTOFMEMORY;
        vsfm_core_get_stream_info(m_core, i, *ppName, static_cast<size_t>(len + 1), nullptr);
    }
    if (pLCID)
        *pLCID = static_cast<LCID>(lcid);
    return S_OK;
}

STDMETHODIMP_(int) CCoreSubStream::GetStream()
{
    return vsfm_core_get_stream(m_core);
}

STDMETHODIMP CCoreSubStream::SetStream(int iStream)
{
    return vsfm_core_set_stream(m_core, iStream) ? S_OK : E_FAIL;
}

STDMETHODIMP CCoreSubStream::Reload()
{
    return vsfm_core_reload(m_core) ? S_OK : E_FAIL;
}
