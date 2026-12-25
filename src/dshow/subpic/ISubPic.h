/*
 *	Copyright (C) 2003-2006 Gabest
 *	http://www.gabest.org
 *
 *  This Program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2, or (at your option)
 *  any later version.
 */

#pragma once

#include "../dshow_common.h"

#include <list>

#pragma pack(push, 1)
struct SubPicDesc
{
    int type;
    int w, h, bpp, pitch, pitchUV;
    void* bits;
    BYTE* bitsU;
    BYTE* bitsV;
    RECT vidrect;

    SubPicDesc()
        : type(0), w(0), h(0), bpp(0), pitch(0), pitchUV(0)
        , bits(nullptr), bitsU(nullptr), bitsV(nullptr)
    {
        vidrect = {0, 0, 0, 0};
    }
};
#pragma pack(pop)

struct __declspec(uuid("449E11F3-52D1-4a27-AA61-E2733AC92CC0"))
ISubPic : public IUnknown
{
    STDMETHOD_(void*, GetObject)() PURE;

    STDMETHOD_(REFERENCE_TIME, GetStart)() PURE;
    STDMETHOD_(REFERENCE_TIME, GetStop)() PURE;
    STDMETHOD_(void, SetStart)(REFERENCE_TIME rtStart) PURE;
    STDMETHOD_(void, SetStop)(REFERENCE_TIME rtStop) PURE;

    STDMETHOD(GetDesc)(SubPicDesc& spd) PURE;
    STDMETHOD(CopyTo)(ISubPic* pSubPic) PURE;

    STDMETHOD(ClearDirtyRect)(DWORD color) PURE;
    STDMETHOD(GetDirtyRect)(RECT* pDirtyRect) PURE;
    STDMETHOD(SetDirtyRect)(RECT* pDirtyRect) PURE;

    STDMETHOD(GetMaxSize)(SIZE* pMaxSize) PURE;
    STDMETHOD(SetSize)(SIZE pSize, RECT vidrect) PURE;

    STDMETHOD(Lock)(SubPicDesc& spd) PURE;
    STDMETHOD(Unlock)(RECT* pDirtyRect) PURE;

    STDMETHOD(AlphaBlt)(RECT* pSrc, RECT* pDst, SubPicDesc* pTarget = nullptr) PURE;
    STDMETHOD(GetSourceAndDest)(SIZE* pSize, RECT* pRcSource, RECT* pRcDest) PURE;
    STDMETHOD(SetVirtualTextureSize)(const SIZE pSize, const POINT pTopLeft) PURE;

    STDMETHOD_(REFERENCE_TIME, GetSegmentStart)() PURE;
    STDMETHOD_(REFERENCE_TIME, GetSegmentStop)() PURE;
    STDMETHOD_(void, SetSegmentStart)(REFERENCE_TIME rtStart) PURE;
    STDMETHOD_(void, SetSegmentStop)(REFERENCE_TIME rtStop) PURE;
};

class ISubPicImpl : public CUnknown, public ISubPic
{
protected:
    REFERENCE_TIME m_rtStart, m_rtStop;
    REFERENCE_TIME m_rtSegmentStart, m_rtSegmentStop;
    RECT  m_rcDirty;
    SIZE  m_maxsize;
    SIZE  m_size;
    RECT  m_vidrect;
    SIZE  m_VirtualTextureSize;
    POINT m_VirtualTextureTopLeft;

public:
    ISubPicImpl();

    DECLARE_IUNKNOWN;
    STDMETHODIMP NonDelegatingQueryInterface(REFIID riid, void** ppv);

    STDMETHODIMP_(REFERENCE_TIME) GetStart();
    STDMETHODIMP_(REFERENCE_TIME) GetStop();
    STDMETHODIMP_(void) SetStart(REFERENCE_TIME rtStart);
    STDMETHODIMP_(void) SetStop(REFERENCE_TIME rtStop);

    STDMETHODIMP CopyTo(ISubPic* pSubPic);

    STDMETHODIMP GetDirtyRect(RECT* pDirtyRect);
    STDMETHODIMP SetDirtyRect(RECT* pDirtyRect);

    STDMETHODIMP GetMaxSize(SIZE* pMaxSize);
    STDMETHODIMP SetSize(SIZE size, RECT vidrect);

    STDMETHODIMP GetSourceAndDest(SIZE* pSize, RECT* pRcSource, RECT* pRcDest);
    STDMETHODIMP SetVirtualTextureSize(const SIZE pSize, const POINT pTopLeft);

    STDMETHODIMP_(REFERENCE_TIME) GetSegmentStart();
    STDMETHODIMP_(REFERENCE_TIME) GetSegmentStop();
    STDMETHODIMP_(void) SetSegmentStart(REFERENCE_TIME rtStart);
    STDMETHODIMP_(void) SetSegmentStop(REFERENCE_TIME rtStop);
};

struct __declspec(uuid("CF7C3C23-6392-4a42-9E72-0736CFF793CB"))
ISubPicAllocator : public IUnknown
{
    STDMETHOD(SetCurSize)(SIZE size) PURE;
    STDMETHOD(SetCurVidRect)(RECT curvidrect) PURE;

    STDMETHOD(GetStatic)(ISubPic** ppSubPic) PURE;
    STDMETHOD(AllocDynamic)(ISubPic** ppSubPic) PURE;

    STDMETHOD_(bool, IsDynamicWriteOnly)() PURE;

    STDMETHOD(ChangeDevice)(IUnknown* pDev) PURE;
    STDMETHOD(SetMaxTextureSize)(SIZE MaxTextureSize) PURE;
};

class ISubPicAllocatorImpl : public CUnknown, public ISubPicAllocator
{
    vsfm_dshow::ComPtr<ISubPic> m_pStatic;

protected:
    SIZE m_cursize;
    RECT m_curvidrect;
    bool m_fDynamicWriteOnly;
    bool m_fPow2Textures;

    virtual bool Alloc(bool fStatic, ISubPic** ppSubPic) = 0;

public:
    ISubPicAllocatorImpl(SIZE cursize, bool fDynamicWriteOnly, bool fPow2Textures);

    DECLARE_IUNKNOWN;
    STDMETHODIMP NonDelegatingQueryInterface(REFIID riid, void** ppv);

    STDMETHODIMP SetCurSize(SIZE cursize);
    STDMETHODIMP SetCurVidRect(RECT curvidrect);
    STDMETHODIMP GetStatic(ISubPic** ppSubPic);
    STDMETHODIMP AllocDynamic(ISubPic** ppSubPic);
    STDMETHODIMP_(bool) IsDynamicWriteOnly();
    STDMETHODIMP ChangeDevice(IUnknown* pDev);
    STDMETHODIMP SetMaxTextureSize(SIZE MaxTextureSize) { return E_NOTIMPL; }
};

struct __declspec(uuid("D62B9A1A-879A-42db-AB04-88AA8F243CFD"))
ISubPicProvider : public IUnknown
{
    STDMETHOD(Lock)() PURE;
    STDMETHOD(Unlock)() PURE;

    STDMETHOD_(POSITION, GetStartPosition)(REFERENCE_TIME rt, double fps) PURE;
    STDMETHOD_(POSITION, GetNext)(POSITION pos) PURE;

    STDMETHOD_(REFERENCE_TIME, GetStart)(POSITION pos, double fps) PURE;
    STDMETHOD_(REFERENCE_TIME, GetStop)(POSITION pos, double fps) PURE;

    STDMETHOD_(bool, IsAnimated)(POSITION pos) PURE;

    STDMETHOD(Render)(SubPicDesc& spd, REFERENCE_TIME rt, double fps, RECT& bbox) PURE;
    STDMETHOD(GetTextureSize)(POSITION pos, SIZE& MaxTextureSize, SIZE& VirtualSize, POINT& VirtualTopLeft) PURE;
};

struct __declspec(uuid("C8334466-CD1E-4ad1-9D2D-8EE8519BD180"))
ISubPicQueue : public IUnknown
{
    STDMETHOD(SetSubPicProvider)(ISubPicProvider* pSubPicProvider) PURE;
    STDMETHOD(GetSubPicProvider)(ISubPicProvider** pSubPicProvider) PURE;

    STDMETHOD(SetFPS)(double fps) PURE;
    STDMETHOD(SetTime)(REFERENCE_TIME rtNow) PURE;

    STDMETHOD(Invalidate)(REFERENCE_TIME rtInvalidate = -1) PURE;
    STDMETHOD_(bool, LookupSubPic)(REFERENCE_TIME rtNow, vsfm_dshow::ComPtr<ISubPic>& ppSubPic) PURE;

    STDMETHOD(GetStats)(int& nSubPics, REFERENCE_TIME& rtNow, REFERENCE_TIME& rtStart, REFERENCE_TIME& rtStop) PURE;
    STDMETHOD(GetStats)(int nSubPic, REFERENCE_TIME& rtStart, REFERENCE_TIME& rtStop) PURE;
};

class ISubPicQueueImpl : public CUnknown, public ISubPicQueue
{
    CCritSec m_csSubPicProvider;
    vsfm_dshow::ComPtr<ISubPicProvider> m_pSubPicProvider;

protected:
    double m_fps;
    REFERENCE_TIME m_rtNow;
    REFERENCE_TIME m_rtNowLast;

    vsfm_dshow::ComPtr<ISubPicAllocator> m_pAllocator;

    HRESULT RenderTo(ISubPic* pSubPic, REFERENCE_TIME rtStart, REFERENCE_TIME rtStop, double fps, BOOL bIsAnimated);

public:
    ISubPicQueueImpl(ISubPicAllocator* pAllocator, HRESULT* phr);
    virtual ~ISubPicQueueImpl();

    DECLARE_IUNKNOWN;
    STDMETHODIMP NonDelegatingQueryInterface(REFIID riid, void** ppv);

    STDMETHODIMP SetSubPicProvider(ISubPicProvider* pSubPicProvider);
    STDMETHODIMP GetSubPicProvider(ISubPicProvider** pSubPicProvider);

    STDMETHODIMP SetFPS(double fps);
    STDMETHODIMP SetTime(REFERENCE_TIME rtNow);
};

class CSubPicQueue : public ISubPicQueueImpl, protected CAMThread
{
    int m_nMaxSubPic;
    BOOL m_bDisableAnim;

    std::list<vsfm_dshow::ComPtr<ISubPic>> m_Queue;

    CCritSec m_csQueueLock;
    REFERENCE_TIME UpdateQueue();
    void AppendQueue(ISubPic* pSubPic);
    int GetQueueCount();

    REFERENCE_TIME m_rtQueueMin;
    REFERENCE_TIME m_rtQueueMax;
    REFERENCE_TIME m_rtInvalidate;

    enum { EVENT_EXIT, EVENT_TIME, EVENT_COUNT };
    HANDLE m_ThreadEvents[EVENT_COUNT];
    volatile bool m_fBreakBuffering;

    DWORD ThreadProc();

public:
    CSubPicQueue(int nMaxSubPic, BOOL bDisableAnim, ISubPicAllocator* pAllocator, HRESULT* phr);
    virtual ~CSubPicQueue();

    STDMETHODIMP SetFPS(double fps);
    STDMETHODIMP SetTime(REFERENCE_TIME rtNow);

    STDMETHODIMP Invalidate(REFERENCE_TIME rtInvalidate = -1);
    STDMETHODIMP_(bool) LookupSubPic(REFERENCE_TIME rtNow, vsfm_dshow::ComPtr<ISubPic>& ppSubPic);

    STDMETHODIMP GetStats(int& nSubPics, REFERENCE_TIME& rtNow, REFERENCE_TIME& rtStart, REFERENCE_TIME& rtStop);
    STDMETHODIMP GetStats(int nSubPic, REFERENCE_TIME& rtStart, REFERENCE_TIME& rtStop);
};

class CSubPicQueueNoThread : public ISubPicQueueImpl
{
    CCritSec m_csLock;
    vsfm_dshow::ComPtr<ISubPic> m_pSubPic;

public:
    CSubPicQueueNoThread(ISubPicAllocator* pAllocator, HRESULT* phr);
    virtual ~CSubPicQueueNoThread();

    STDMETHODIMP Invalidate(REFERENCE_TIME rtInvalidate = -1);
    STDMETHODIMP_(bool) LookupSubPic(REFERENCE_TIME rtNow, vsfm_dshow::ComPtr<ISubPic>& ppSubPic);

    STDMETHODIMP GetStats(int& nSubPics, REFERENCE_TIME& rtNow, REFERENCE_TIME& rtStart, REFERENCE_TIME& rtStop);
    STDMETHODIMP GetStats(int nSubPic, REFERENCE_TIME& rtStart, REFERENCE_TIME& rtStop);
};

struct __declspec(uuid("DE11E2FB-02D3-45e4-A174-6B7CE2783BDB"))
ISubStream : public IPersist
{
    STDMETHOD_(int, GetStreamCount)() PURE;
    STDMETHOD(GetStreamInfo)(int i, WCHAR** ppName, LCID* pLCID) PURE;
    STDMETHOD_(int, GetStream)() PURE;
    STDMETHOD(SetStream)(int iStream) PURE;
    STDMETHOD(Reload)() PURE;
};
