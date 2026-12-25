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

#include "DirectVobSub.h"
#include "BaseVideoFilter.h"
#include "SubtitleInputPin.h"
#include "subpic/MemSubPic.h"

#include <memory>
#include <vector>

class CDirectVobSubFilter;

class CTextInputPin : public CSubtitleInputPin
{
    CDirectVobSubFilter* m_pDVS;

protected:
    void AddSubStream(ISubStream* pSubStream) override;
    void RemoveSubStream(ISubStream* pSubStream) override;
    void InvalidateSubtitle(REFERENCE_TIME rtStart, ISubStream* pSubStream) override;

public:
    CTextInputPin(CDirectVobSubFilter* pFilter, CCritSec* pLock, HRESULT* phr);
};

class __declspec(uuid("93A22E7A-5091-45ef-BA61-6DA26156A5D0"))
CDirectVobSubFilter
    : public CBaseVideoFilter
    , public CDirectVobSub
    , public ISpecifyPropertyPages
    , public IAMStreamSelect
    , public CAMThread
{
    friend class CTextInputPin;

    CCritSec m_csQueueLock;
    vsfm_dshow::ComPtr<ISubPicQueue> m_pSubPicQueue;
    vsfm_dshow::ComPtr<CMemSubPicAllocator> m_pSubPicAllocator;
    void InitSubPicQueue();
    SubPicDesc m_spd;

    bool AdjustFrameSize(SIZE& s);

protected:
    void GetOutputSize(int& w, int& h, int& arx, int& ary, int& RealWidth, int& RealHeight) override;
    HRESULT Transform(IMediaSample* pIn) override;

public:
    CDirectVobSubFilter(LPUNKNOWN punk, HRESULT* phr, const GUID& clsid = __uuidof(CDirectVobSubFilter));
    virtual ~CDirectVobSubFilter();

    DECLARE_IUNKNOWN;
    STDMETHODIMP NonDelegatingQueryInterface(REFIID riid, void** ppv);

    // CBaseFilter
    CBasePin* GetPin(int n) override;
    int GetPinCount() override;
    STDMETHODIMP JoinFilterGraph(IFilterGraph* pGraph, LPCWSTR pName) override;
    STDMETHODIMP QueryFilterInfo(FILTER_INFO* pInfo) override;

    // CTransformFilter
    HRESULT SetMediaType(PIN_DIRECTION dir, const CMediaType* pMediaType) override;
    HRESULT CheckConnect(PIN_DIRECTION dir, IPin* pPin) override;
    HRESULT CompleteConnect(PIN_DIRECTION dir, IPin* pReceivePin) override;
    HRESULT BreakConnect(PIN_DIRECTION dir) override;
    HRESULT StartStreaming() override;
    HRESULT StopStreaming() override;
    HRESULT NewSegment(REFERENCE_TIME tStart, REFERENCE_TIME tStop, double dRate) override;

    std::vector<CTextInputPin*> m_pTextInput;

    // IDirectVobSub
    STDMETHODIMP put_FileName(WCHAR* fn) override;
    STDMETHODIMP get_LanguageCount(int* nLangs) override;
    STDMETHODIMP get_LanguageName(int iLanguage, WCHAR** ppName) override;
    STDMETHODIMP put_SelectedLanguage(int iSelected) override;
    STDMETHODIMP put_HideSubtitles(bool fHideSubtitles) override;
    STDMETHODIMP put_PreBuffering(bool fDoPreBuffering) override;
    STDMETHODIMP put_Placement(bool fOverridePlacement, int xperc, int yperc) override;
    STDMETHODIMP put_VobSubSettings(bool fBuffer, bool fOnlyShowForcedSubs, bool fPolygonize) override;
    STDMETHODIMP put_TextSettings(void* lf, int lflen, COLORREF color,
                                  bool fShadow, bool fOutline, bool fAdvancedRenderer) override;
    STDMETHODIMP put_SubtitleTiming(int delay, int speedmul, int speeddiv) override;
    STDMETHODIMP get_MediaFPS(bool* fEnabled, double* fps) override;
    STDMETHODIMP put_MediaFPS(bool fEnabled, double fps) override;
    STDMETHODIMP get_ZoomRect(NORMALIZEDRECT* rect) override;
    STDMETHODIMP put_ZoomRect(NORMALIZEDRECT* rect) override;
    STDMETHODIMP HasConfigDialog(int iSelected) override;
    STDMETHODIMP ShowConfigDialog(int iSelected, HWND hWndParent) override;

    // IDirectVobSub2
    STDMETHODIMP put_TextSettings(void* pDefStyle) override;
    STDMETHODIMP put_AspectRatioSettings(VsfmPARCompensationType* ePARCompensationType) override;

    // ISpecifyPropertyPages
    STDMETHODIMP GetPages(CAUUID* pPages) override;

    // IAMStreamSelect
    STDMETHODIMP Count(DWORD* pcStreams) override;
    STDMETHODIMP Enable(long lIndex, DWORD dwFlags) override;
    STDMETHODIMP Info(long lIndex, AM_MEDIA_TYPE** ppmt, DWORD* pdwFlags, LCID* plcid,
                      DWORD* pdwGroup, WCHAR** ppszName, IUnknown** ppObject, IUnknown** ppUnk) override;

    // IPersist
    STDMETHODIMP GetClassID(CLSID* pClsid) override;

protected:
    HDC m_hdc;
    HBITMAP m_hbm;
    HFONT m_hfont;
    void PrintMessages(BYTE* pOut);

    std::vector<BYTE> m_pTempPicBuff;
    HRESULT Copy(BYTE* pSub, BYTE* pIn, SIZE sub, SIZE in, int bpp, const GUID& subtype,
                 DWORD black, bool fInterleavedChroma = false);

    CRefTime m_tPrev;
    REFERENCE_TIME CalcCurrentTime();

    double m_fps;
    bool m_fLoading;
    bool m_fMSMpeg4Fix;

    VIDEOINFOHEADER2 m_CurrentVIH2;

    std::vector<vsfm_dshow::ComPtr<ISubStream>> m_pSubStreams;
    DWORD_PTR m_nSubtitleId;

    bool Open();
    void UpdateSubtitle(bool fApplyDefStyle = true);
    void SetSubtitle(ISubStream* pSubStream, bool fApplyDefStyle = true);
    void InvalidateSubtitle(REFERENCE_TIME rtInvalidate = -1, DWORD_PTR nSubtitleId = static_cast<DWORD_PTR>(-1));

    void AddSubStream(ISubStream* pSubStream);
    void RemoveSubStream(ISubStream* pSubStream);

    int FindPreferedLanguage(bool fHideToo = true);
    void UpdatePreferedLanguages(const std::wstring& l);

    // File reloader thread
    CCritSec m_csFrdLock;
    HANDLE m_hEndThreadEvent;
    HANDLE m_hRefreshEvent;
    std::vector<std::wstring> m_frdFiles;
    std::vector<FILETIME> m_frdMtime;
    void SetupFRD(std::vector<std::wstring>& paths, std::vector<HANDLE>& handles);
    DWORD ThreadProc() override;
};

class __declspec(uuid("9852A670-F845-491b-9BE6-EBD841B8A613"))
CDirectVobSubFilter2 : public CDirectVobSubFilter
{
    bool ShouldWeAutoload(IFilterGraph* pGraph);
    void GetRidOfInternalScriptRenderer();

public:
    CDirectVobSubFilter2(LPUNKNOWN punk, HRESULT* phr, const GUID& clsid = __uuidof(CDirectVobSubFilter2));

    HRESULT CheckConnect(PIN_DIRECTION dir, IPin* pPin) override;
    STDMETHODIMP JoinFilterGraph(IFilterGraph* pGraph, LPCWSTR pName) override;
    HRESULT CheckInputType(const CMediaType* mtIn) override;
};
