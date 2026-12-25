/*
 *	Copyright (C) 2003-2006 Gabest
 *	http://www.gabest.org
 *
 *  This Program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2, or (at your option)
 *  any later version.
 */

#include "ISubPic.h"

using vsfm_dshow::ComPtr;

//
// ISubPicImpl
//

ISubPicImpl::ISubPicImpl()
    : CUnknown(NAME("ISubPicImpl"), nullptr)
    , m_rtStart(0), m_rtStop(0)
    , m_rtSegmentStart(0), m_rtSegmentStop(0)
    , m_rcDirty{0, 0, 0, 0}, m_maxsize{0, 0}, m_size{0, 0}, m_vidrect{0, 0, 0, 0}
    , m_VirtualTextureSize{0, 0}, m_VirtualTextureTopLeft{0, 0}
{
}

STDMETHODIMP ISubPicImpl::NonDelegatingQueryInterface(REFIID riid, void** ppv)
{
    return
        QI(ISubPic)
        __super::NonDelegatingQueryInterface(riid, ppv);
}

STDMETHODIMP_(REFERENCE_TIME) ISubPicImpl::GetStart() { return m_rtStart; }
STDMETHODIMP_(REFERENCE_TIME) ISubPicImpl::GetStop() { return m_rtStop; }
STDMETHODIMP_(REFERENCE_TIME) ISubPicImpl::GetSegmentStart() { return m_rtSegmentStart ? m_rtSegmentStart : m_rtStart; }
STDMETHODIMP_(REFERENCE_TIME) ISubPicImpl::GetSegmentStop() { return m_rtSegmentStop ? m_rtSegmentStop : m_rtStop; }
STDMETHODIMP_(void) ISubPicImpl::SetSegmentStart(REFERENCE_TIME rtStart) { m_rtSegmentStart = rtStart; }
STDMETHODIMP_(void) ISubPicImpl::SetSegmentStop(REFERENCE_TIME rtStop) { m_rtSegmentStop = rtStop; }
STDMETHODIMP_(void) ISubPicImpl::SetStart(REFERENCE_TIME rtStart) { m_rtStart = rtStart; }
STDMETHODIMP_(void) ISubPicImpl::SetStop(REFERENCE_TIME rtStop) { m_rtStop = rtStop; }

STDMETHODIMP ISubPicImpl::CopyTo(ISubPic* pSubPic)
{
    if (!pSubPic)
        return E_POINTER;

    pSubPic->SetStart(m_rtStart);
    pSubPic->SetStop(m_rtStop);
    pSubPic->SetSegmentStart(m_rtSegmentStart);
    pSubPic->SetSegmentStop(m_rtSegmentStop);
    pSubPic->SetDirtyRect(&m_rcDirty);
    pSubPic->SetSize(m_size, m_vidrect);
    pSubPic->SetVirtualTextureSize(m_VirtualTextureSize, m_VirtualTextureTopLeft);
    return S_OK;
}

STDMETHODIMP ISubPicImpl::GetDirtyRect(RECT* pDirtyRect)
{
    if (!pDirtyRect)
        return E_POINTER;
    *pDirtyRect = m_rcDirty;
    return S_OK;
}

STDMETHODIMP ISubPicImpl::GetSourceAndDest(SIZE* pSize, RECT* pRcSource, RECT* pRcDest)
{
    CheckPointer(pSize, E_POINTER);
    CheckPointer(pRcSource, E_POINTER);
    CheckPointer(pRcDest, E_POINTER);

    if (m_size.cx > 0 && m_size.cy > 0 && m_VirtualTextureSize.cx > 0 && m_VirtualTextureSize.cy > 0) {
        RECT rcTemp = m_rcDirty;
        InflateRect(&rcTemp, -1, -1);
        *pRcSource = rcTemp;

        OffsetRect(&rcTemp, m_VirtualTextureTopLeft.x, m_VirtualTextureTopLeft.y);
        pRcDest->left   = rcTemp.left   * pSize->cx / m_VirtualTextureSize.cx;
        pRcDest->top    = rcTemp.top    * pSize->cy / m_VirtualTextureSize.cy;
        pRcDest->right  = rcTemp.right  * pSize->cx / m_VirtualTextureSize.cx;
        pRcDest->bottom = rcTemp.bottom * pSize->cy / m_VirtualTextureSize.cy;
        return S_OK;
    }
    return E_INVALIDARG;
}

STDMETHODIMP ISubPicImpl::SetDirtyRect(RECT* pDirtyRect)
{
    if (!pDirtyRect)
        return E_POINTER;
    m_rcDirty = *pDirtyRect;
    return S_OK;
}

STDMETHODIMP ISubPicImpl::GetMaxSize(SIZE* pMaxSize)
{
    if (!pMaxSize)
        return E_POINTER;
    *pMaxSize = m_maxsize;
    return S_OK;
}

STDMETHODIMP ISubPicImpl::SetSize(SIZE size, RECT vidrect)
{
    m_size = size;
    m_vidrect = vidrect;

    if (m_size.cx > m_maxsize.cx && m_size.cx > 0) {
        m_size.cy = MulDiv(m_size.cy, m_maxsize.cx, m_size.cx);
        m_size.cx = m_maxsize.cx;
    }
    if (m_size.cy > m_maxsize.cy && m_size.cy > 0) {
        m_size.cx = MulDiv(m_size.cx, m_maxsize.cy, m_size.cy);
        m_size.cy = m_maxsize.cy;
    }
    if ((m_size.cx != size.cx || m_size.cy != size.cy) && size.cx > 0 && size.cy > 0) {
        m_vidrect.top    = MulDiv(m_vidrect.top, m_size.cx, size.cx);
        m_vidrect.bottom = MulDiv(m_vidrect.bottom, m_size.cx, size.cx);
        m_vidrect.left   = MulDiv(m_vidrect.left, m_size.cy, size.cy);
        m_vidrect.right  = MulDiv(m_vidrect.right, m_size.cy, size.cy);
    }
    m_VirtualTextureSize = m_size;
    return S_OK;
}

STDMETHODIMP ISubPicImpl::SetVirtualTextureSize(const SIZE pSize, const POINT pTopLeft)
{
    m_VirtualTextureSize = pSize;
    m_VirtualTextureTopLeft = pTopLeft;
    return S_OK;
}

//
// ISubPicAllocatorImpl
//

ISubPicAllocatorImpl::ISubPicAllocatorImpl(SIZE cursize, bool fDynamicWriteOnly, bool fPow2Textures)
    : CUnknown(NAME("ISubPicAllocatorImpl"), nullptr)
    , m_cursize(cursize)
    , m_fDynamicWriteOnly(fDynamicWriteOnly)
    , m_fPow2Textures(fPow2Textures)
{
    m_curvidrect = {0, 0, cursize.cx, cursize.cy};
}

STDMETHODIMP ISubPicAllocatorImpl::NonDelegatingQueryInterface(REFIID riid, void** ppv)
{
    return
        QI(ISubPicAllocator)
        __super::NonDelegatingQueryInterface(riid, ppv);
}

STDMETHODIMP ISubPicAllocatorImpl::SetCurSize(SIZE cursize)
{
    m_cursize = cursize;
    return S_OK;
}

STDMETHODIMP ISubPicAllocatorImpl::SetCurVidRect(RECT curvidrect)
{
    m_curvidrect = curvidrect;
    return S_OK;
}

STDMETHODIMP ISubPicAllocatorImpl::GetStatic(ISubPic** ppSubPic)
{
    if (!ppSubPic)
        return E_POINTER;

    if (!m_pStatic) {
        if (!Alloc(true, &m_pStatic) || !m_pStatic)
            return E_OUTOFMEMORY;
    }

    m_pStatic->SetSize(m_cursize, m_curvidrect);
    (*ppSubPic = m_pStatic.Get())->AddRef();
    return S_OK;
}

STDMETHODIMP ISubPicAllocatorImpl::AllocDynamic(ISubPic** ppSubPic)
{
    if (!ppSubPic)
        return E_POINTER;

    if (!Alloc(false, ppSubPic) || !*ppSubPic)
        return E_OUTOFMEMORY;

    (*ppSubPic)->SetSize(m_cursize, m_curvidrect);
    return S_OK;
}

STDMETHODIMP_(bool) ISubPicAllocatorImpl::IsDynamicWriteOnly()
{
    return m_fDynamicWriteOnly;
}

STDMETHODIMP ISubPicAllocatorImpl::ChangeDevice(IUnknown* pDev)
{
    m_pStatic = nullptr;
    return S_OK;
}

//
// ISubPicQueueImpl
//

ISubPicQueueImpl::ISubPicQueueImpl(ISubPicAllocator* pAllocator, HRESULT* phr)
    : CUnknown(NAME("ISubPicQueueImpl"), nullptr)
    , m_pAllocator(pAllocator)
    , m_fps(25.0)
    , m_rtNow(0)
    , m_rtNowLast(0)
{
    if (phr)
        *phr = pAllocator ? S_OK : E_FAIL;
}

ISubPicQueueImpl::~ISubPicQueueImpl() = default;

STDMETHODIMP ISubPicQueueImpl::NonDelegatingQueryInterface(REFIID riid, void** ppv)
{
    return
        QI(ISubPicQueue)
        __super::NonDelegatingQueryInterface(riid, ppv);
}

STDMETHODIMP ISubPicQueueImpl::SetSubPicProvider(ISubPicProvider* pSubPicProvider)
{
    CAutoLock cAutoLock(&m_csSubPicProvider);
    m_pSubPicProvider = pSubPicProvider;
    Invalidate();
    return S_OK;
}

STDMETHODIMP ISubPicQueueImpl::GetSubPicProvider(ISubPicProvider** pSubPicProvider)
{
    if (!pSubPicProvider)
        return E_POINTER;

    CAutoLock cAutoLock(&m_csSubPicProvider);
    *pSubPicProvider = nullptr;
    if (m_pSubPicProvider) {
        *pSubPicProvider = m_pSubPicProvider.Get();
        (*pSubPicProvider)->AddRef();
    }
    return *pSubPicProvider ? S_OK : E_FAIL;
}

STDMETHODIMP ISubPicQueueImpl::SetFPS(double fps)
{
    m_fps = fps;
    return S_OK;
}

STDMETHODIMP ISubPicQueueImpl::SetTime(REFERENCE_TIME rtNow)
{
    m_rtNow = rtNow;
    return S_OK;
}

HRESULT ISubPicQueueImpl::RenderTo(ISubPic* pSubPic, REFERENCE_TIME rtStart, REFERENCE_TIME rtStop, double fps, BOOL bIsAnimated)
{
    HRESULT hr = E_FAIL;
    if (!pSubPic)
        return hr;

    ComPtr<ISubPicProvider> pSubPicProvider;
    if (FAILED(GetSubPicProvider(&pSubPicProvider)) || !pSubPicProvider)
        return hr;

    if (FAILED(pSubPicProvider->Lock()))
        return hr;

    SubPicDesc spd;
    if (SUCCEEDED(pSubPic->ClearDirtyRect(0xFF000000)) && SUCCEEDED(pSubPic->Lock(spd))) {
        RECT r = {0, 0, 0, 0};
        hr = pSubPicProvider->Render(spd, bIsAnimated ? rtStart : ((rtStart + rtStop) / 2), fps, r);
        pSubPic->SetStart(rtStart);
        pSubPic->SetStop(rtStop);
        pSubPic->Unlock(&r);
    }

    pSubPicProvider->Unlock();
    return hr;
}

//
// CSubPicQueue
//

CSubPicQueue::CSubPicQueue(int nMaxSubPic, BOOL bDisableAnim, ISubPicAllocator* pAllocator, HRESULT* phr)
    : ISubPicQueueImpl(pAllocator, phr)
    , m_nMaxSubPic(nMaxSubPic)
    , m_bDisableAnim(bDisableAnim)
    , m_rtQueueMin(0)
    , m_rtQueueMax(0)
    , m_rtInvalidate(-1)
    , m_fBreakBuffering(false)
{
    for (int i = 0; i < EVENT_COUNT; i++)
        m_ThreadEvents[i] = nullptr;

    if (phr && FAILED(*phr))
        return;

    if (m_nMaxSubPic < 1) {
        if (phr)
            *phr = E_INVALIDARG;
        return;
    }

    for (int i = 0; i < EVENT_COUNT; i++)
        m_ThreadEvents[i] = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    CAMThread::Create();
}

CSubPicQueue::~CSubPicQueue()
{
    m_fBreakBuffering = true;
    if (m_ThreadEvents[EVENT_EXIT])
        SetEvent(m_ThreadEvents[EVENT_EXIT]);
    CAMThread::Close();
    for (int i = 0; i < EVENT_COUNT; i++) {
        if (m_ThreadEvents[i])
            CloseHandle(m_ThreadEvents[i]);
    }
}

STDMETHODIMP CSubPicQueue::SetFPS(double fps)
{
    HRESULT hr = __super::SetFPS(fps);
    if (FAILED(hr))
        return hr;
    SetEvent(m_ThreadEvents[EVENT_TIME]);
    return S_OK;
}

STDMETHODIMP CSubPicQueue::SetTime(REFERENCE_TIME rtNow)
{
    HRESULT hr = __super::SetTime(rtNow);
    if (FAILED(hr))
        return hr;
    SetEvent(m_ThreadEvents[EVENT_TIME]);
    return S_OK;
}

STDMETHODIMP CSubPicQueue::Invalidate(REFERENCE_TIME rtInvalidate)
{
    m_rtInvalidate = rtInvalidate;
    m_fBreakBuffering = true;
    SetEvent(m_ThreadEvents[EVENT_TIME]);
    return S_OK;
}

STDMETHODIMP_(bool) CSubPicQueue::LookupSubPic(REFERENCE_TIME rtNow, ComPtr<ISubPic>& ppSubPic)
{
    CAutoLock cQueueLock(&m_csQueueLock);

    REFERENCE_TIME rtBestStop = 0x7fffffffffffffffLL;
    for (auto& pSubPic : m_Queue) {
        REFERENCE_TIME rtStart = pSubPic->GetStart();
        REFERENCE_TIME rtStop = pSubPic->GetStop();
        REFERENCE_TIME rtSegmentStop = pSubPic->GetSegmentStop();
        if (rtNow >= rtStart && rtNow < rtSegmentStop) {
            REFERENCE_TIME diff = rtNow - rtStop;
            if (diff < rtBestStop) {
                rtBestStop = diff;
                ppSubPic = pSubPic;
            }
        }
    }

    return static_cast<bool>(ppSubPic);
}

STDMETHODIMP CSubPicQueue::GetStats(int& nSubPics, REFERENCE_TIME& rtNow, REFERENCE_TIME& rtStart, REFERENCE_TIME& rtStop)
{
    CAutoLock cQueueLock(&m_csQueueLock);
    nSubPics = static_cast<int>(m_Queue.size());
    rtNow = m_rtNow;
    rtStart = (m_rtQueueMin == 0x7fffffffffffffffLL) ? 0 : m_rtQueueMin;
    rtStop = (m_rtQueueMax == -1LL) ? 0 : m_rtQueueMax;
    return S_OK;
}

STDMETHODIMP CSubPicQueue::GetStats(int nSubPic, REFERENCE_TIME& rtStart, REFERENCE_TIME& rtStop)
{
    CAutoLock cQueueLock(&m_csQueueLock);
    rtStart = rtStop = -1;
    if (nSubPic < 0 || nSubPic >= static_cast<int>(m_Queue.size()))
        return E_INVALIDARG;

    auto it = m_Queue.begin();
    std::advance(it, nSubPic);
    rtStart = (*it)->GetStart();
    rtStop = (*it)->GetStop();
    return S_OK;
}

REFERENCE_TIME CSubPicQueue::UpdateQueue()
{
    CAutoLock cQueueLock(&m_csQueueLock);

    REFERENCE_TIME rtNow = m_rtNow;
    REFERENCE_TIME rtNowCompare = rtNow;

    if (rtNow < m_rtNowLast) {
        m_Queue.clear();
        m_rtNowLast = rtNow;
    } else {
        m_rtNowLast = rtNow;
        m_rtQueueMin = 0x7fffffffffffffffLL;
        m_rtQueueMax = -1LL;

        REFERENCE_TIME rtBestStop = 0x7fffffffffffffffLL;
        auto saveIt = m_Queue.end();
        for (auto it = m_Queue.begin(); it != m_Queue.end(); ++it) {
            ISubPic* pSubPic = it->Get();
            REFERENCE_TIME rtStart = pSubPic->GetStart();
            REFERENCE_TIME rtStop = pSubPic->GetStop();
            REFERENCE_TIME rtSegmentStop = pSubPic->GetSegmentStop();
            if (rtNow >= rtStart && rtNow < rtSegmentStop) {
                REFERENCE_TIME diff = rtNow - rtStop;
                if (diff < rtBestStop) {
                    rtBestStop = diff;
                    saveIt = it;
                }
            }
        }

        for (auto it = m_Queue.begin(); it != m_Queue.end();) {
            ISubPic* pSubPic = it->Get();
            REFERENCE_TIME rtStart = pSubPic->GetStart();
            REFERENCE_TIME rtStop = pSubPic->GetStop();

            if (rtStop <= rtNowCompare && it != saveIt) {
                it = m_Queue.erase(it);
                continue;
            }
            if (rtStop > rtNow)
                rtNow = rtStop;
            m_rtQueueMin = (std::min)(m_rtQueueMin, rtStart);
            m_rtQueueMax = (std::max)(m_rtQueueMax, rtStop);
            ++it;
        }
    }

    return rtNow;
}

int CSubPicQueue::GetQueueCount()
{
    CAutoLock cQueueLock(&m_csQueueLock);
    return static_cast<int>(m_Queue.size());
}

void CSubPicQueue::AppendQueue(ISubPic* pSubPic)
{
    CAutoLock cQueueLock(&m_csQueueLock);
    m_Queue.emplace_back(pSubPic);
}

DWORD CSubPicQueue::ThreadProc()
{
    BOOL bDisableAnim = m_bDisableAnim;
    SetThreadPriority(m_hThread, bDisableAnim ? THREAD_PRIORITY_LOWEST : THREAD_PRIORITY_ABOVE_NORMAL);

    bool bAgain = true;
    for (;;) {
        DWORD ret = WaitForMultipleObjects(EVENT_COUNT, m_ThreadEvents, FALSE, bAgain ? 0 : INFINITE);
        bAgain = false;

        if (ret == WAIT_TIMEOUT) {
        } else if ((ret - WAIT_OBJECT_0) != EVENT_TIME) {
            break;
        }

        double fps = m_fps > 0.0 ? m_fps : 25.0;
        REFERENCE_TIME rtTimePerFrame = static_cast<REFERENCE_TIME>(10000000.0 / fps);
        if (rtTimePerFrame < 1)
            rtTimePerFrame = 1;
        REFERENCE_TIME rtNow = UpdateQueue();
        int nMaxSubPic = m_nMaxSubPic;

        ComPtr<ISubPicProvider> pSubPicProvider;
        if (SUCCEEDED(GetSubPicProvider(&pSubPicProvider)) && pSubPicProvider
            && SUCCEEDED(pSubPicProvider->Lock())) {
            for (POSITION pos = pSubPicProvider->GetStartPosition(rtNow, fps);
                 pos && !m_fBreakBuffering && GetQueueCount() < nMaxSubPic;
                 pos = pSubPicProvider->GetNext(pos)) {
                REFERENCE_TIME rtStart = pSubPicProvider->GetStart(pos, fps);
                REFERENCE_TIME rtStop = pSubPicProvider->GetStop(pos, fps);

                if (m_rtNow >= rtStart && m_rtNow >= rtStop)
                    continue;
                if (rtStart >= m_rtNow + 60 * 10000000LL)
                    break;

                if (rtNow < rtStop) {
                    REFERENCE_TIME rtCurrent = (std::max)(rtNow, rtStart);
                    bool bIsAnimated = pSubPicProvider->IsAnimated(pos) && !bDisableAnim;
                    while (rtCurrent < rtStop && !m_fBreakBuffering) {
                        SIZE maxTextureSize = {0, 0}, virtualSize = {0, 0};
                        POINT virtualTopLeft = {0, 0};
                        HRESULT hr2 = pSubPicProvider->GetTextureSize(pos, maxTextureSize, virtualSize, virtualTopLeft);
                        if (SUCCEEDED(hr2))
                            m_pAllocator->SetMaxTextureSize(maxTextureSize);

                        ComPtr<ISubPic> pStatic;
                        if (FAILED(m_pAllocator->GetStatic(&pStatic)))
                            break;

                        HRESULT hr;
                        if (bIsAnimated) {
                            if (rtCurrent < m_rtNow + rtTimePerFrame)
                                rtCurrent = (std::min)(m_rtNow + rtTimePerFrame, rtStop - 1);
                            REFERENCE_TIME rtEndThis = (std::min)(rtCurrent + rtTimePerFrame, rtStop);
                            hr = RenderTo(pStatic, rtCurrent, rtEndThis, fps, bIsAnimated);
                            pStatic->SetSegmentStart(rtStart);
                            pStatic->SetSegmentStop(rtStop);
                            rtCurrent = rtEndThis;
                        } else {
                            hr = RenderTo(pStatic, rtStart, rtStop, fps, bIsAnimated);
                            rtCurrent = rtStop;
                        }

                        if (FAILED(hr))
                            break;
                        if (hr != S_OK)
                            continue;

                        ComPtr<ISubPic> pDynamic;
                        if (FAILED(m_pAllocator->AllocDynamic(&pDynamic))
                            || FAILED(pStatic->CopyTo(pDynamic)))
                            break;

                        if (SUCCEEDED(hr2))
                            pDynamic->SetVirtualTextureSize(virtualSize, virtualTopLeft);

                        AppendQueue(pDynamic);
                        bAgain = true;

                        if (GetQueueCount() >= nMaxSubPic)
                            break;
                    }
                }
            }
            pSubPicProvider->Unlock();
        }

        if (m_fBreakBuffering) {
            bAgain = true;
            CAutoLock cQueueLock(&m_csQueueLock);
            REFERENCE_TIME rtInvalidate = m_rtInvalidate;
            for (auto it = m_Queue.begin(); it != m_Queue.end();) {
                if ((*it)->GetStop() > rtInvalidate)
                    it = m_Queue.erase(it);
                else
                    ++it;
            }
            m_fBreakBuffering = false;
        }
    }

    return 0;
}

//
// CSubPicQueueNoThread
//

CSubPicQueueNoThread::CSubPicQueueNoThread(ISubPicAllocator* pAllocator, HRESULT* phr)
    : ISubPicQueueImpl(pAllocator, phr)
{
}

CSubPicQueueNoThread::~CSubPicQueueNoThread() = default;

STDMETHODIMP CSubPicQueueNoThread::Invalidate(REFERENCE_TIME rtInvalidate)
{
    CAutoLock cQueueLock(&m_csLock);
    m_pSubPic = nullptr;
    return S_OK;
}

STDMETHODIMP_(bool) CSubPicQueueNoThread::LookupSubPic(REFERENCE_TIME rtNow, ComPtr<ISubPic>& ppSubPic)
{
    ComPtr<ISubPic> pSubPic;
    {
        CAutoLock cAutoLock(&m_csLock);
        if (!m_pSubPic) {
            if (FAILED(m_pAllocator->AllocDynamic(&m_pSubPic)))
                return false;
        }
        pSubPic = m_pSubPic;
    }

    if (pSubPic->GetStart() <= rtNow && rtNow < pSubPic->GetStop()) {
        ppSubPic = pSubPic;
    } else {
        ComPtr<ISubPicProvider> pSubPicProvider;
        GetSubPicProvider(&pSubPicProvider);
        if (pSubPicProvider && SUCCEEDED(pSubPicProvider->Lock())) {
            double fps = m_fps;
            POSITION pos = pSubPicProvider->GetStartPosition(rtNow, fps);
            if (pos != nullptr) {
                REFERENCE_TIME rtStart = pSubPicProvider->GetStart(pos, fps);
                REFERENCE_TIME rtStop = pSubPicProvider->GetStop(pos, fps);

                if (pSubPicProvider->IsAnimated(pos)) {
                    rtStart = rtNow;
                    rtStop = rtNow + 1;
                }

                if (rtStart <= rtNow && rtNow < rtStop) {
                    SIZE maxTextureSize = {0, 0}, virtualSize = {0, 0};
                    POINT virtualTopLeft = {0, 0};
                    HRESULT hr2 = pSubPicProvider->GetTextureSize(pos, maxTextureSize, virtualSize, virtualTopLeft);
                    if (SUCCEEDED(hr2))
                        m_pAllocator->SetMaxTextureSize(maxTextureSize);

                    if (m_pAllocator->IsDynamicWriteOnly()) {
                        ComPtr<ISubPic> pStatic;
                        if (SUCCEEDED(m_pAllocator->GetStatic(&pStatic))
                            && SUCCEEDED(RenderTo(pStatic, rtStart, rtStop, fps, FALSE))
                            && SUCCEEDED(pStatic->CopyTo(pSubPic)))
                            ppSubPic = pSubPic;
                    } else {
                        if (SUCCEEDED(RenderTo(pSubPic, rtStart, rtStop, fps, FALSE)))
                            ppSubPic = pSubPic;
                    }
                    if (SUCCEEDED(hr2))
                        pSubPic->SetVirtualTextureSize(virtualSize, virtualTopLeft);
                }
            }

            pSubPicProvider->Unlock();

            if (ppSubPic) {
                CAutoLock cAutoLock(&m_csLock);
                m_pSubPic = ppSubPic;
            }
        }
    }

    return static_cast<bool>(ppSubPic);
}

STDMETHODIMP CSubPicQueueNoThread::GetStats(int& nSubPics, REFERENCE_TIME& rtNow, REFERENCE_TIME& rtStart, REFERENCE_TIME& rtStop)
{
    CAutoLock cAutoLock(&m_csLock);
    nSubPics = 0;
    rtNow = m_rtNow;
    rtStart = rtStop = 0;
    if (m_pSubPic) {
        nSubPics = 1;
        rtStart = m_pSubPic->GetStart();
        rtStop = m_pSubPic->GetStop();
    }
    return S_OK;
}

STDMETHODIMP CSubPicQueueNoThread::GetStats(int nSubPic, REFERENCE_TIME& rtStart, REFERENCE_TIME& rtStop)
{
    CAutoLock cAutoLock(&m_csLock);
    if (!m_pSubPic || nSubPic != 0)
        return E_INVALIDARG;
    rtStart = m_pSubPic->GetStart();
    rtStop = m_pSubPic->GetStop();
    return S_OK;
}
