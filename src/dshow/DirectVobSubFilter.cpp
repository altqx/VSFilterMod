/*
 *	Copyright (C) 2003-2006 Gabest
 *	http://www.gabest.org
 *
 *  This Program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2, or (at your option)
 *  any later version.
 */

#include "DirectVobSubFilter.h"
#include "MinimalPPage.h"
#include "dsutil/DSUtil.h"

#include <cmath>
#include <cstdio>

using namespace vsfm_dshow;

namespace {

const wchar_t* kSecDefPaths  = L"DefTextPathes";
const wchar_t* kSecPrefLangs = L"PrefLangs";

bool GetFileWriteTime(const std::wstring& fn, FILETIME& out)
{
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExW(fn.c_str(), GetFileExInfoStandard, &data))
        return false;
    out = data.ftLastWriteTime;
    return true;
}

bool FileTimeEquals(const FILETIME& a, const FILETIME& b)
{
    return a.dwLowDateTime == b.dwLowDateTime && a.dwHighDateTime == b.dwHighDateTime;
}

int MapCoreMatrix(VsfmCoreYccMatrix m)
{
    switch (m) {
    case VSFM_YCC_MATRIX_BT709:  return YCbCrMatrix_BT709;
    case VSFM_YCC_MATRIX_BT2020: return YCbCrMatrix_BT2020;
    case VSFM_YCC_MATRIX_AUTO:   return YCbCrMatrix_AUTO;
    default:                     return YCbCrMatrix_BT601;
    }
}

int MapCoreRange(VsfmCoreYccRange r)
{
    switch (r) {
    case VSFM_YCC_RANGE_PC:   return YCbCrRange_PC;
    case VSFM_YCC_RANGE_AUTO: return YCbCrRange_AUTO;
    default:                  return YCbCrRange_TV;
    }
}

} // namespace

//
// CTextInputPin
//

CTextInputPin::CTextInputPin(CDirectVobSubFilter* pFilter, CCritSec* pLock, HRESULT* phr)
    : CSubtitleInputPin(pFilter, pLock, phr)
    , m_pDVS(pFilter)
{
}

void CTextInputPin::AddSubStream(ISubStream* pSubStream)
{
    m_pDVS->AddSubStream(pSubStream);
}

void CTextInputPin::RemoveSubStream(ISubStream* pSubStream)
{
    m_pDVS->RemoveSubStream(pSubStream);
}

void CTextInputPin::InvalidateSubtitle(REFERENCE_TIME rtStart, ISubStream* pSubStream)
{
    m_pDVS->InvalidateSubtitle(rtStart, reinterpret_cast<DWORD_PTR>(pSubStream));
}

//
// CDirectVobSubFilter
//

CDirectVobSubFilter::CDirectVobSubFilter(LPUNKNOWN punk, HRESULT* phr, const GUID& clsid)
    : CBaseVideoFilter(NAME("CDirectVobSubFilter"), punk, phr, clsid)
    , m_hdc(nullptr)
    , m_hbm(nullptr)
    , m_hfont(nullptr)
    , m_fps(25.0)
    , m_fLoading(true)
    , m_fMSMpeg4Fix(false)
    , m_nSubtitleId(static_cast<DWORD_PTR>(-1))
    , m_hEndThreadEvent(nullptr)
    , m_hRefreshEvent(nullptr)
{
    LOGFONTW lf = {};
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfOutPrecision = OUT_CHARACTER_PRECIS;
    lf.lfClipPrecision = CLIP_DEFAULT_PRECIS;
    lf.lfQuality = ANTIALIASED_QUALITY;
    HDC hdc = GetDC(nullptr);
    lf.lfHeight = -MulDiv(10, GetDeviceCaps(hdc, LOGPIXELSY), 72);
    ReleaseDC(nullptr, hdc);
    lf.lfWeight = FW_BOLD;
    wcscpy_s(lf.lfFaceName, L"Arial");
    m_hfont = CreateFontIndirectW(&lf);

    if (RegReadString(kSecDefPaths, L"Path0").empty()) {
        RegWriteString(kSecDefPaths, L"Path0", L".");
        RegWriteString(kSecDefPaths, L"Path1", L"c:\\subtitles");
        RegWriteString(kSecDefPaths, L"Path2", L".\\subtitles");
    }

    HRESULT hr = S_OK;
    m_pTextInput.push_back(new CTextInputPin(this, m_pLock, &hr));

    m_hEndThreadEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    m_hRefreshEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    CAMThread::Create();

    std::memset(&m_CurrentVIH2, 0, sizeof(m_CurrentVIH2));
}

CDirectVobSubFilter::~CDirectVobSubFilter()
{
    {
        CAutoLock cAutoLock(&m_csQueueLock);
        if (m_pSubPicQueue)
            m_pSubPicQueue->Invalidate();
        m_pSubPicQueue = nullptr;
        m_pSubPicAllocator = nullptr;
        m_pSubStreams.clear();
    }

    if (m_hEndThreadEvent)
        SetEvent(m_hEndThreadEvent);
    CAMThread::Close();
    if (m_hEndThreadEvent)
        CloseHandle(m_hEndThreadEvent);
    if (m_hRefreshEvent)
        CloseHandle(m_hRefreshEvent);

    if (m_hfont)
        DeleteObject(m_hfont);
    if (m_hbm)
        DeleteObject(m_hbm);
    if (m_hdc)
        DeleteDC(m_hdc);

    for (auto* pin : m_pTextInput)
        delete pin;
    m_pTextInput.clear();
}

STDMETHODIMP CDirectVobSubFilter::NonDelegatingQueryInterface(REFIID riid, void** ppv)
{
    CheckPointer(ppv, E_POINTER);

    return
        QI(IDirectVobSub)
        QI(IDirectVobSub2)
        QI(IFilterVersion)
        QI(ISpecifyPropertyPages)
        QI(IAMStreamSelect)
        __super::NonDelegatingQueryInterface(riid, ppv);
}

void CDirectVobSubFilter::GetOutputSize(int& w, int& h, int& arx, int& ary, int& /*RealWidth*/, int& /*RealHeight*/)
{
    SIZE s = {w, h};
    SIZE os = s;
    AdjustFrameSize(s);
    w = s.cx;
    h = s.cy;

    if (w != os.cx && os.cx > 0) {
        while (arx < 100 && arx > 0) { arx *= 10; ary *= 10; }
        arx = arx * w / os.cx;
    }
    if (h != os.cy && os.cy > 0) {
        while (ary < 100 && ary > 0) { arx *= 10; ary *= 10; }
        ary = ary * h / os.cy;
    }
}

HRESULT CDirectVobSubFilter::Transform(IMediaSample* pIn)
{
    REFERENCE_TIME rtStart = 0, rtStop = 0;
    if (SUCCEEDED(pIn->GetTime(&rtStart, &rtStop))) {
        double dRate = m_pInput->CurrentRate();
        if (dRate == 0.0)
            dRate = 1.0;

        m_tPrev = m_pInput->CurrentStartTime() + static_cast<REFERENCE_TIME>(dRate * rtStart);

        REFERENCE_TIME rtAvgTimePerFrame = rtStop - rtStart;
        ComPtr<ISubClock> subClock;
        {
            CAutoLock propsLock(&m_propsLock);
            subClock = m_pSubClock;
        }
        if (auto pSC2 = subClock.As<ISubClock2>()) {
            REFERENCE_TIME rt = 0;
            if (pSC2->GetAvgTimePerFrame(&rt) == S_OK && rt > 0)
                rtAvgTimePerFrame = rt;
        }
        if (rtAvgTimePerFrame > 0)
            m_fps = 10000000.0 / rtAvgTimePerFrame / dRate;
    }

    const REFERENCE_TIME rtNow = CalcCurrentTime();
    {
        CAutoLock cAutoLock(&m_csQueueLock);
        if (m_pSubPicQueue) {
            m_pSubPicQueue->SetTime(rtNow);
            m_pSubPicQueue->SetFPS(m_fps);
        }
    }

    BYTE* pDataIn = nullptr;
    if (FAILED(pIn->GetPointer(&pDataIn)) || !pDataIn)
        return S_FALSE;

    const CMediaType& mt = m_pInput->CurrentMediaType();
    BITMAPINFOHEADER bihIn;
    ExtractBIH(&mt, &bihIn);

    const bool fYV12 = (mt.subtype == MEDIASUBTYPE_YV12 || mt.subtype == vsfm_guid::MEDIASUBTYPE_I420 || mt.subtype == MEDIASUBTYPE_IYUV);
    const bool fP010 = (mt.subtype == vsfm_guid::MEDIASUBTYPE_P010 || mt.subtype == vsfm_guid::MEDIASUBTYPE_P016);
    const bool fNV12 = (mt.subtype == vsfm_guid::MEDIASUBTYPE_NV12);
    const int bpp = fYV12 ? 8 : fP010 ? 16 : fNV12 ? 8 : bihIn.biBitCount;
    const DWORD black = fYV12 ? 0x10101010 : fP010 ? 0x10001000 : fNV12 ? 0x10101010 : (bihIn.biCompression == '2YUY') ? 0x80108010 : 0;
    const DWORD blackUV = fYV12 ? 0x80808080 : fP010 ? 0x80008000 : fNV12 ? 0x80808080 : 0;

    SIZE sub = {m_w, m_h};
    SIZE in = {bihIn.biWidth, std::abs(bihIn.biHeight)};

    if (m_pTempPicBuff.empty())
        InitSubPicQueue();
    if (m_pTempPicBuff.empty())
        return E_OUTOFMEMORY;

    if (FAILED(Copy(m_pTempPicBuff.data(), pDataIn, sub, in, bpp, mt.subtype, black)))
        return E_FAIL;

    if (fYV12) {
        BYTE* pSubV = m_pTempPicBuff.data() + ((sub.cx * bpp) >> 3) * sub.cy;
        BYTE* pInV = pDataIn + ((in.cx * bpp) >> 3) * in.cy;
        SIZE subUV = {sub.cx >> 1, sub.cy >> 1};
        SIZE inUV = {in.cx >> 1, in.cy >> 1};
        BYTE* pSubU = pSubV + ((subUV.cx * bpp) >> 3) * subUV.cy;
        BYTE* pInU = pInV + ((inUV.cx * bpp) >> 3) * inUV.cy;
        if (FAILED(Copy(pSubV, pInV, subUV, inUV, bpp, mt.subtype, 0x80808080)))
            return E_FAIL;
        if (FAILED(Copy(pSubU, pInU, subUV, inUV, bpp, mt.subtype, 0x80808080)))
            return E_FAIL;
    } else if (fNV12 || fP010) {
        BYTE* pSubUV = m_pTempPicBuff.data() + ((sub.cx * bpp) >> 3) * sub.cy;
        BYTE* pInUV = pDataIn + ((in.cx * bpp) >> 3) * in.cy;
        SIZE subUV = {sub.cx, sub.cy >> 1};
        SIZE inUV = {in.cx, in.cy >> 1};
        if (FAILED(Copy(pSubUV, pInUV, subUV, inUV, bpp, mt.subtype, blackUV, true)))
            return E_FAIL;
    }

    SubPicDesc spd = m_spd;

    ComPtr<IMediaSample> pOut;
    BYTE* pDataOut = nullptr;
    HRESULT hr = GetDeliveryBuffer(spd.w, spd.h, &pOut);
    if (FAILED(hr) || FAILED(hr = pOut->GetPointer(&pDataOut)))
        return hr;

    pOut->SetTime(&rtStart, &rtStop);
    pOut->SetMediaTime(nullptr, nullptr);
    pOut->SetDiscontinuity(pIn->IsDiscontinuity() == S_OK);
    pOut->SetSyncPoint(pIn->IsSyncPoint() == S_OK);
    pOut->SetPreroll(pIn->IsPreroll() == S_OK);

    BITMAPINFOHEADER bihOut;
    ExtractBIH(&m_pOutput->CurrentMediaType(), &bihOut);

    const bool fInputFlipped = bihIn.biHeight >= 0 && bihIn.biCompression <= 3;
    const bool fOutputFlipped = bihOut.biHeight >= 0 && bihOut.biCompression <= 3;

    bool flipPic = false, flipSub = false;
    {
        CAutoLock propsLock(&m_propsLock);
        flipPic = m_fFlipPicture;
        flipSub = m_fFlipSubtitles;
    }

    bool fFlip = (fInputFlipped != fOutputFlipped);
    if (flipPic) fFlip = !fFlip;
    if (m_fMSMpeg4Fix) fFlip = !fFlip;

    bool fFlipSub = fOutputFlipped;
    if (flipSub) fFlipSub = !fFlipSub;

    {
        CAutoLock cAutoLock(&m_csQueueLock);
        if (m_pSubPicQueue) {
            ComPtr<ISubPic> pSubPic;
            if (m_pSubPicQueue->LookupSubPic(rtNow, pSubPic) && pSubPic) {
                RECT r = {0, 0, 0, 0};
                pSubPic->GetDirtyRect(&r);
                if (fFlip ^ fFlipSub)
                    spd.h = -spd.h;
                pSubPic->AlphaBlt(&r, &r, &spd);
            }
        }
    }

    CopyBuffer(pDataOut, static_cast<BYTE*>(spd.bits), spd.w,
               std::abs(spd.h) * (fFlip ? -1 : 1), spd.pitch, mt.subtype);

    PrintMessages(pDataOut);
    return m_pOutput->Deliver(pOut);
}

CBasePin* CDirectVobSubFilter::GetPin(int n)
{
    if (n < __super::GetPinCount())
        return __super::GetPin(n);
    n -= __super::GetPinCount();
    CAutoLock cAutoLock(&m_csQueueLock);
    if (n >= 0 && n < static_cast<int>(m_pTextInput.size()))
        return m_pTextInput[static_cast<size_t>(n)];
    return nullptr;
}

int CDirectVobSubFilter::GetPinCount()
{
    CAutoLock cAutoLock(&m_csQueueLock);
    return __super::GetPinCount() + static_cast<int>(m_pTextInput.size());
}

STDMETHODIMP CDirectVobSubFilter::JoinFilterGraph(IFilterGraph* pGraph, LPCWSTR pName)
{
    return __super::JoinFilterGraph(pGraph, pName);
}

STDMETHODIMP CDirectVobSubFilter::QueryFilterInfo(FILTER_INFO* pInfo)
{
    CheckPointer(pInfo, E_POINTER);
    if (!get_Forced())
        return __super::QueryFilterInfo(pInfo);

    wcscpy_s(pInfo->achName, L"DirectVobSub (forced auto-loading version)");
    pInfo->pGraph = m_pGraph;
    if (pInfo->pGraph)
        pInfo->pGraph->AddRef();
    return S_OK;
}

HRESULT CDirectVobSubFilter::SetMediaType(PIN_DIRECTION dir, const CMediaType* pmt)
{
    HRESULT hr = __super::SetMediaType(dir, pmt);
    if (FAILED(hr))
        return hr;

    if (dir == PINDIR_INPUT) {
        CAutoLock cAutoLock(&m_csReceive);
        REFERENCE_TIME atpf = 0;
        if (pmt->formattype == FORMAT_VideoInfo && pmt->cbFormat >= sizeof(VIDEOINFOHEADER))
            atpf = reinterpret_cast<const VIDEOINFOHEADER*>(pmt->Format())->AvgTimePerFrame;
        else if (pmt->formattype == FORMAT_VideoInfo2 && pmt->cbFormat >= sizeof(VIDEOINFOHEADER2)) {
            m_CurrentVIH2 = *reinterpret_cast<const VIDEOINFOHEADER2*>(pmt->Format());
            atpf = m_CurrentVIH2.AvgTimePerFrame;
        }
        m_fps = atpf ? (10000000.0 / atpf) : 25.0;
        InitSubPicQueue();
    }

    return hr;
}

HRESULT CDirectVobSubFilter::CheckConnect(PIN_DIRECTION dir, IPin* pPin)
{
    return __super::CheckConnect(dir, pPin);
}

HRESULT CDirectVobSubFilter::CompleteConnect(PIN_DIRECTION dir, IPin* pReceivePin)
{
    if (dir == PINDIR_INPUT && m_pGraph) {
        ComPtr<IBaseFilter> pFilter;
        if ((SUCCEEDED(m_pGraph->FindFilterByName(L"DivX MPEG-4 DVD Video Decompressor ", &pFilter))
             && (GetFileVersion(L"divx_c32.ax") >> 48) <= 4)
            || SUCCEEDED(m_pGraph->FindFilterByName(L"Microcrap MPEG-4 Video Decompressor", &pFilter))
            || (SUCCEEDED(m_pGraph->FindFilterByName(L"Microsoft MPEG-4 Video Decompressor", &pFilter))
                && (GetFileVersion(L"mpg4ds32.ax") >> 48) <= 3)) {
            m_fMSMpeg4Fix = true;
        }
    } else if (dir == PINDIR_OUTPUT) {
        m_pInput->SetMediaType(&m_pInput->CurrentMediaType());
    }

    return __super::CompleteConnect(dir, pReceivePin);
}

HRESULT CDirectVobSubFilter::BreakConnect(PIN_DIRECTION dir)
{
    if (dir == PINDIR_INPUT) {
        if (m_pOutput->IsConnected()) {
            m_pOutput->GetConnected()->Disconnect();
            m_pOutput->Disconnect();
        }
    } else if (dir == PINDIR_OUTPUT) {
        CAutoLock cAutoLock(&m_csQueueLock);
        m_pSubPicQueue = nullptr;
    }

    return __super::BreakConnect(dir);
}

HRESULT CDirectVobSubFilter::StartStreaming()
{
    m_fLoading = false;
    InitSubPicQueue();
    bool fpsEnabled = false;
    double mediaFps = 25.0;
    {
        CAutoLock propsLock(&m_propsLock);
        fpsEnabled = m_fMediaFPSEnabled;
        mediaFps = m_MediaFPS;
    }
    put_MediaFPS(fpsEnabled, mediaFps);
    return __super::StartStreaming();
}

HRESULT CDirectVobSubFilter::StopStreaming()
{
    InvalidateSubtitle();
    return __super::StopStreaming();
}

HRESULT CDirectVobSubFilter::NewSegment(REFERENCE_TIME tStart, REFERENCE_TIME tStop, double dRate)
{
    m_tPrev = tStart;
    return __super::NewSegment(tStart, tStop, dRate);
}

REFERENCE_TIME CDirectVobSubFilter::CalcCurrentTime()
{
    ComPtr<ISubClock> subClock;
    int delay = 0, mul = 1000, div = 1000;
    {
        CAutoLock propsLock(&m_propsLock);
        subClock = m_pSubClock;
        delay = m_SubtitleDelay;
        mul = m_SubtitleSpeedMul;
        div = m_SubtitleSpeedDiv > 0 ? m_SubtitleSpeedDiv : 1000;
    }
    REFERENCE_TIME rt = subClock ? subClock->GetTime() : static_cast<REFERENCE_TIME>(m_tPrev);
    return (rt - 10000LL * delay) * mul / div;
}

void CDirectVobSubFilter::InitSubPicQueue()
{
    CAutoLock receiveLock(&m_csReceive);
    CAutoLock cAutoLock(&m_csQueueLock);

    m_pSubPicQueue = nullptr;
    if (m_w <= 0 || m_h <= 0)
        return;

    const GUID& subtype = m_pInput->CurrentMediaType().subtype;
    BITMAPINFOHEADER bihIn;
    ExtractBIH(&m_pInput->CurrentMediaType(), &bihIn);

    m_spd.type = -1;
    if (subtype == MEDIASUBTYPE_YV12) m_spd.type = MSP_YV12;
    else if (subtype == vsfm_guid::MEDIASUBTYPE_I420 || subtype == MEDIASUBTYPE_IYUV) m_spd.type = MSP_IYUV;
    else if (subtype == vsfm_guid::MEDIASUBTYPE_NV12) m_spd.type = MSP_NV12;
    else if (subtype == vsfm_guid::MEDIASUBTYPE_P010) m_spd.type = MSP_P010;
    else if (subtype == vsfm_guid::MEDIASUBTYPE_P016) m_spd.type = MSP_P016;
    else if (subtype == MEDIASUBTYPE_YUY2) m_spd.type = MSP_YUY2;
    else if (subtype == MEDIASUBTYPE_RGB32 || subtype == MEDIASUBTYPE_ARGB32) m_spd.type = MSP_RGB32;
    else if (subtype == MEDIASUBTYPE_RGB24) m_spd.type = MSP_RGB24;
    else if (subtype == MEDIASUBTYPE_RGB565) m_spd.type = MSP_RGB16;
    else if (subtype == MEDIASUBTYPE_RGB555) m_spd.type = MSP_RGB15;

    const bool isRgb = (m_spd.type == MSP_RGB32 || m_spd.type == MSP_RGB24
                        || m_spd.type == MSP_RGB16 || m_spd.type == MSP_RGB15);
    m_spd.w = m_w;
    m_spd.h = m_h;
    m_spd.bpp = (m_spd.type == MSP_YV12 || m_spd.type == MSP_IYUV || m_spd.type == MSP_NV12) ? 8
              : (m_spd.type == MSP_P010 || m_spd.type == MSP_P016) ? 16
              : bihIn.biBitCount;
    m_spd.pitch = isRgb ? ((((m_spd.w * m_spd.bpp) >> 3) + 3) & ~3)
                        : ((m_spd.w * m_spd.bpp) >> 3);

    const size_t minBytes = (std::max)(
        static_cast<size_t>(4) * static_cast<size_t>(m_w) * static_cast<size_t>(m_h),
        static_cast<size_t>(m_spd.pitch) * static_cast<size_t>(m_h) * 2);
    m_pTempPicBuff.assign(minBytes, 0);
    m_spd.bits = m_pTempPicBuff.data();

    SIZE maxSz = {m_w, m_h};
    m_pSubPicAllocator = new CMemSubPicAllocator(m_spd.type, maxSz);
    ComPtr<ISubPicAllocator> pAlloc(m_pSubPicAllocator.Get());

    SIZE video = {bihIn.biWidth, std::abs(bihIn.biHeight)};
    SIZE window = video;
    if (AdjustFrameSize(window)) {
        video.cx *= 2;
        video.cy *= 2;
    }

    pAlloc->SetCurSize(window);
    RECT vidrect = {
        (window.cx - video.cx) / 2,
        (window.cy - video.cy) / 2,
        (window.cx - video.cx) / 2 + video.cx,
        (window.cy - video.cy) / 2 + video.cy
    };
    pAlloc->SetCurVidRect(vidrect);

    bool doPreBuffering = false;
    {
        CAutoLock propsLock(&m_propsLock);
        doPreBuffering = m_fDoPreBuffering;
    }

    HRESULT hr = S_OK;
    if (doPreBuffering)
        m_pSubPicQueue = new CSubPicQueue(10, FALSE, pAlloc.Get(), &hr);
    else
        m_pSubPicQueue = new CSubPicQueueNoThread(pAlloc.Get(), &hr);
    if (FAILED(hr))
        m_pSubPicQueue = nullptr;

    UpdateSubtitle(false);

    if (m_hbm) { DeleteObject(m_hbm); m_hbm = nullptr; }
    if (m_hdc) { DeleteDC(m_hdc); m_hdc = nullptr; }

    struct {
        BITMAPINFOHEADER bih;
        DWORD mask[3];
    } b = {{sizeof(BITMAPINFOHEADER), m_w, -m_h, 1, 32, BI_BITFIELDS, 0, 0, 0, 0, 0},
           {0xFF0000, 0x00FF00, 0x0000FF}};
    m_hdc = CreateCompatibleDC(nullptr);
    m_hbm = CreateDIBSection(m_hdc, reinterpret_cast<BITMAPINFO*>(&b), DIB_RGB_COLORS, nullptr, nullptr, 0);
    if (m_hbm) {
        BITMAP bm = {};
        GetObjectW(m_hbm, sizeof(bm), &bm);
        if (bm.bmBits)
            memsetd(bm.bmBits, 0xFF000000, bm.bmHeight * bm.bmWidthBytes);
    }
}

bool CDirectVobSubFilter::AdjustFrameSize(SIZE& s)
{
    int horizontal = 0, vertical = 0, resx2 = 2, resx2minw = 384, resx2minh = 288;
    get_ExtendPicture(&horizontal, &vertical, &resx2, &resx2minw, &resx2minh);

    bool fRet = (resx2 == 1) || (resx2 == 2 && s.cx * s.cy <= resx2minw * resx2minh);
    if (fRet) {
        s.cx <<= 1;
        s.cy <<= 1;
    }

    int h = 0;
    switch (vertical & 0x7f) {
    case 1:
        h = s.cx * 9 / 16;
        if (s.cy < h || (vertical & 0x80)) s.cy = (h + 3) & ~3;
        break;
    case 2:
        h = s.cx * 3 / 4;
        if (s.cy < h || (vertical & 0x80)) s.cy = (h + 3) & ~3;
        break;
    case 3:
        h = 480;
        if (s.cy < h || (vertical & 0x80)) s.cy = (h + 3) & ~3;
        break;
    case 4:
        h = 576;
        if (s.cy < h || (vertical & 0x80)) s.cy = (h + 3) & ~3;
        break;
    default:
        break;
    }

    if (horizontal == 1) {
        s.cx = (s.cx + 31) & ~31;
        s.cy = (s.cy + 1) & ~1;
    }

    return fRet;
}

//
// IAMStreamSelect
//

STDMETHODIMP CDirectVobSubFilter::Count(DWORD* pcStreams)
{
    if (!pcStreams)
        return E_POINTER;

    int nLangs = 0;
    get_LanguageCount(&nLangs);
    *pcStreams = static_cast<DWORD>(nLangs + 4);
    return S_OK;
}

static constexpr int kMaxPrefLangs = 5;

int CDirectVobSubFilter::FindPreferedLanguage(bool /*fHideToo*/)
{
    int nLangs = 0;
    get_LanguageCount(&nLangs);
    if (nLangs <= 0)
        return 0;

    for (int i = 0; i < kMaxPrefLangs; i++) {
        wchar_t key[32];
        swprintf_s(key, L"Lang%d", i);
        std::wstring lang = RegReadString(kSecPrefLangs, key);
        if (lang.empty())
            continue;

        for (int ret = 0; ret < nLangs; ret++) {
            WCHAR* pName = nullptr;
            if (SUCCEEDED(get_LanguageName(ret, &pName)) && pName) {
                bool match = (_wcsicmp(pName, lang.c_str()) == 0);
                CoTaskMemFree(pName);
                if (match)
                    return ret;
            }
        }
    }
    return 0;
}

void CDirectVobSubFilter::UpdatePreferedLanguages(const std::wstring& l)
{
    std::wstring langs[kMaxPrefLangs + 1];
    int j = 0, k = -1;
    for (int i = 0; i < kMaxPrefLangs; i++) {
        wchar_t key[32];
        swprintf_s(key, L"Lang%d", i);
        langs[j] = RegReadString(kSecPrefLangs, key);
        if (!langs[j].empty()) {
            if (_wcsicmp(langs[j].c_str(), l.c_str()) == 0)
                k = j;
            j++;
        }
    }
    if (k == -1) {
        langs[k = j] = l;
        j++;
    }
    while (k > 0) {
        std::swap(langs[k], langs[k - 1]);
        k--;
    }
    for (int i = 0; i < j && i < kMaxPrefLangs; i++) {
        wchar_t key[32];
        swprintf_s(key, L"Lang%d", i);
        RegWriteString(kSecPrefLangs, key, langs[i].c_str());
    }
}

STDMETHODIMP CDirectVobSubFilter::Enable(long lIndex, DWORD dwFlags)
{
    if (!(dwFlags & AMSTREAMSELECTENABLE_ENABLE))
        return E_NOTIMPL;

    int nLangs = 0;
    get_LanguageCount(&nLangs);
    if (lIndex < 0 || lIndex >= nLangs + 4)
        return E_INVALIDARG;

    long i = lIndex - 1;
    if (i == -1 && !m_fLoading) {
        put_HideSubtitles(false);
    } else if (i >= 0 && i < nLangs) {
        put_HideSubtitles(false);
        put_SelectedLanguage(static_cast<int>(i));
        WCHAR* pName = nullptr;
        if (SUCCEEDED(get_LanguageName(static_cast<int>(i), &pName)) && pName) {
            UpdatePreferedLanguages(pName);
            CoTaskMemFree(pName);
        }
    } else if (i == nLangs && !m_fLoading) {
        put_HideSubtitles(true);
    } else if ((i == nLangs + 1 || i == nLangs + 2) && !m_fLoading) {
        bool flipSub = false;
        {
            CAutoLock propsLock(&m_propsLock);
            flipSub = m_fFlipSubtitles;
        }
        put_Flip(i == nLangs + 2, flipSub);
    }

    return S_OK;
}

STDMETHODIMP CDirectVobSubFilter::Info(long lIndex, AM_MEDIA_TYPE** ppmt, DWORD* pdwFlags,
                                       LCID* plcid, DWORD* pdwGroup, WCHAR** ppszName,
                                       IUnknown** ppObject, IUnknown** ppUnk)
{
    int nLangs = 0;
    get_LanguageCount(&nLangs);
    if (lIndex < 0 || lIndex >= nLangs + 4)
        return E_INVALIDARG;

    long i = lIndex - 1;
    if (ppmt) *ppmt = CreateMediaType(&m_pInput->CurrentMediaType());

    if (pdwFlags) {
        bool hideSub = false, flipPic = false;
        int selectedLang = 0;
        {
            CAutoLock propsLock(&m_propsLock);
            hideSub = m_fHideSubtitles;
            selectedLang = m_iSelectedLanguage;
            flipPic = m_fFlipPicture;
        }
        *pdwFlags = 0;
        if ((i == -1 && !hideSub)
            || (i >= 0 && i < nLangs && i == selectedLang)
            || (i == nLangs && hideSub)
            || (i == nLangs + 1 && !flipPic)
            || (i == nLangs + 2 && flipPic)) {
            *pdwFlags |= AMSTREAMSELECTINFO_ENABLED;
        }
    }

    if (plcid) *plcid = 0;
    if (pdwGroup) *pdwGroup = 0x648E51;

    if (ppszName) {
        *ppszName = nullptr;
        const wchar_t* label = nullptr;
        if (i == -1) label = L"Show Subtitles";
        else if (i >= 0 && i < nLangs) get_LanguageName(static_cast<int>(i), ppszName);
        else if (i == nLangs) label = L"Hide Subtitles";
        else if (i == nLangs + 1) {
            label = L"Original Picture";
            if (pdwGroup) (*pdwGroup)++;
        } else if (i == nLangs + 2) {
            label = L"Flipped Picture";
            if (pdwGroup) (*pdwGroup)++;
        }

        if (label) {
            size_t len = std::wcslen(label) + 1;
            *ppszName = static_cast<WCHAR*>(CoTaskMemAlloc(len * sizeof(WCHAR)));
            if (!*ppszName)
                return S_FALSE;
            std::memcpy(*ppszName, label, len * sizeof(WCHAR));
        }
    }

    if (ppObject) *ppObject = nullptr;
    if (ppUnk) *ppUnk = nullptr;
    return S_OK;
}

STDMETHODIMP CDirectVobSubFilter::GetClassID(CLSID* pClsid)
{
    if (!pClsid)
        return E_POINTER;
    *pClsid = m_clsid;
    return NOERROR;
}

STDMETHODIMP CDirectVobSubFilter::GetPages(CAUUID* pPages)
{
    CheckPointer(pPages, E_POINTER);
    pPages->cElems = 1;
    pPages->pElems = static_cast<GUID*>(CoTaskMemAlloc(sizeof(GUID)));
    if (!pPages->pElems)
        return E_OUTOFMEMORY;
    pPages->pElems[0] = __uuidof(CDVSMinimalPPage);
    return NOERROR;
}

//
// IDirectVobSub overrides
//

STDMETHODIMP CDirectVobSubFilter::put_FileName(WCHAR* fn)
{
    HRESULT hr = CDirectVobSub::put_FileName(fn);
    if (hr == S_OK && !Open()) {
        CAutoLock propsLock(&m_propsLock);
        m_FileName.clear();
        hr = E_FAIL;
    }
    return hr;
}

STDMETHODIMP CDirectVobSubFilter::get_LanguageCount(int* nLangs)
{
    if (!nLangs)
        return E_POINTER;
    CAutoLock cAutoLock(&m_csQueueLock);
    *nLangs = 0;
    for (auto& s : m_pSubStreams)
        *nLangs += s->GetStreamCount();
    return S_OK;
}

STDMETHODIMP CDirectVobSubFilter::get_LanguageName(int iLanguage, WCHAR** ppName)
{
    if (!ppName)
        return E_POINTER;

    CAutoLock cAutoLock(&m_csQueueLock);
    int i = iLanguage;
    for (auto& s : m_pSubStreams) {
        int count = s->GetStreamCount();
        if (i < count)
            return s->GetStreamInfo(i, ppName, nullptr);
        i -= count;
    }
    return E_INVALIDARG;
}

STDMETHODIMP CDirectVobSubFilter::put_SelectedLanguage(int iSelected)
{
    CAutoLock queueLock(&m_csQueueLock);
    HRESULT hr = CDirectVobSub::put_SelectedLanguage(iSelected);
    if (hr == NOERROR)
        UpdateSubtitle(false);
    return hr;
}

STDMETHODIMP CDirectVobSubFilter::put_HideSubtitles(bool fHideSubtitles)
{
    HRESULT hr = CDirectVobSub::put_HideSubtitles(fHideSubtitles);
    if (hr == NOERROR)
        UpdateSubtitle(false);
    return hr;
}

STDMETHODIMP CDirectVobSubFilter::put_PreBuffering(bool fDoPreBuffering)
{
    HRESULT hr = CDirectVobSub::put_PreBuffering(fDoPreBuffering);
    if (hr == NOERROR)
        InitSubPicQueue();
    return hr;
}

STDMETHODIMP CDirectVobSubFilter::put_Placement(bool fOverridePlacement, int xperc, int yperc)
{
    HRESULT hr = CDirectVobSub::put_Placement(fOverridePlacement, xperc, yperc);
    if (hr == NOERROR)
        UpdateSubtitle(true);
    return hr;
}

STDMETHODIMP CDirectVobSubFilter::put_VobSubSettings(bool fBuffer, bool fOnlyShowForcedSubs, bool fPolygonize)
{
    HRESULT hr = CDirectVobSub::put_VobSubSettings(fBuffer, fOnlyShowForcedSubs, fPolygonize);
    if (hr == NOERROR)
        UpdateSubtitle(true);
    return hr;
}

STDMETHODIMP CDirectVobSubFilter::put_TextSettings(void* lf, int lflen, COLORREF color,
                                                   bool fShadow, bool fOutline, bool fAdvancedRenderer)
{
    HRESULT hr = CDirectVobSub::put_TextSettings(lf, lflen, color, fShadow, fOutline, fAdvancedRenderer);
    if (hr == NOERROR)
        InvalidateSubtitle();
    return hr;
}

STDMETHODIMP CDirectVobSubFilter::put_SubtitleTiming(int delay, int speedmul, int speeddiv)
{
    HRESULT hr = CDirectVobSub::put_SubtitleTiming(delay, speedmul, speeddiv);
    if (hr == NOERROR)
        InvalidateSubtitle();
    return hr;
}

STDMETHODIMP CDirectVobSubFilter::get_MediaFPS(bool* fEnabled, double* fps)
{
    HRESULT hr = CDirectVobSub::get_MediaFPS(fEnabled, fps);
    if (auto pMS = QueryAs<IMediaSeeking>(m_pGraph)) {
        double rate = 1.0;
        if (SUCCEEDED(pMS->GetRate(&rate))) {
            const double effective = rate * m_fps;
            {
                CAutoLock propsLock(&m_propsLock);
                m_MediaFPS = effective;
            }
            if (fps) *fps = effective;
        }
    }
    return hr;
}

STDMETHODIMP CDirectVobSubFilter::put_MediaFPS(bool fEnabled, double fps)
{
    HRESULT hr = CDirectVobSub::put_MediaFPS(fEnabled, fps);
    if (auto pMS = QueryAs<IMediaSeeking>(m_pGraph)) {
        bool mediaFpsEnabled = false;
        double mediaFps = 25.0;
        {
            CAutoLock propsLock(&m_propsLock);
            mediaFpsEnabled = m_fMediaFPSEnabled;
            mediaFps = m_MediaFPS;
        }
        if (hr == NOERROR && m_fps > 0.0)
            hr = pMS->SetRate(mediaFpsEnabled ? (mediaFps / m_fps) : 1.0);
        double dRate = 1.0;
        if (SUCCEEDED(pMS->GetRate(&dRate))) {
            CAutoLock propsLock(&m_propsLock);
            m_MediaFPS = dRate * m_fps;
        }
    }
    return hr;
}

STDMETHODIMP CDirectVobSubFilter::get_ZoomRect(NORMALIZEDRECT* /*rect*/) { return E_NOTIMPL; }
STDMETHODIMP CDirectVobSubFilter::put_ZoomRect(NORMALIZEDRECT* /*rect*/) { return E_NOTIMPL; }
STDMETHODIMP CDirectVobSubFilter::put_TextSettings(void* /*pDefStyle*/) { return E_NOTIMPL; }

STDMETHODIMP CDirectVobSubFilter::put_AspectRatioSettings(VsfmPARCompensationType* ePARCompensationType)
{
    HRESULT hr = CDirectVobSub::put_AspectRatioSettings(ePARCompensationType);
    if (hr == NOERROR)
        UpdateSubtitle(false);
    return hr;
}

STDMETHODIMP CDirectVobSubFilter::HasConfigDialog(int /*iSelected*/) { return E_FAIL; }
STDMETHODIMP CDirectVobSubFilter::ShowConfigDialog(int /*iSelected*/, HWND /*hWndParent*/) { return E_FAIL; }

//
// Subtitle management
//

bool CDirectVobSubFilter::Open()
{
    CAutoLock cAutoLock(&m_csQueueLock);

    m_pSubStreams.clear();
    std::vector<std::wstring> watchedFiles;

    std::vector<std::wstring> paths;
    for (int i = 0; i < 10; i++) {
        wchar_t key[32];
        swprintf_s(key, L"Path%d", i);
        std::wstring p = RegReadString(kSecDefPaths, key);
        if (!p.empty())
            paths.push_back(p);
    }
    if (paths.empty()) {
        paths.push_back(L".");
        paths.push_back(L".\\subtitles");
    }

    std::wstring fileName;
    {
        CAutoLock propsLock(&m_propsLock);
        fileName = m_FileName;
    }

    std::vector<std::wstring> found;
    GetSubFileNames(fileName, paths, found);

    for (const std::wstring& fn : found) {
        VsfmCoreSub* core = vsfm_core_open_file(fn.c_str(), DEFAULT_CHARSET);
        if (!core)
            continue;

        ComPtr<CCoreSubStream> stream(new (std::nothrow) CCoreSubStream(core));
        if (!stream) {
            vsfm_core_destroy(core);
            continue;
        }

        if (vsfm_core_kind(core) == VSFM_CORE_VOBSUB_FILE && fn.size() >= 4) {
            watchedFiles.push_back(fn.substr(0, fn.size() - 4) + L".sub");
        }
        watchedFiles.push_back(fn);
        m_pSubStreams.emplace_back(stream.Get());
    }

    for (auto* pin : m_pTextInput) {
        if (pin->IsConnected()) {
            ComPtr<ISubStream> subStream = pin->GetSubStream();
            if (subStream)
                m_pSubStreams.emplace_back(std::move(subStream));
        }
    }

    {
        CAutoLock frdLock(&m_csFrdLock);
        m_frdFiles = std::move(watchedFiles);
    }

    if (put_SelectedLanguage(FindPreferedLanguage()) != NOERROR)
        UpdateSubtitle(false);

    if (m_hRefreshEvent)
        SetEvent(m_hRefreshEvent);

    return !m_pSubStreams.empty();
}

void CDirectVobSubFilter::UpdateSubtitle(bool fApplyDefStyle)
{
    CAutoLock cAutoLock(&m_csQueueLock);
    if (!m_pSubPicQueue)
        return;

    InvalidateSubtitle();

    bool hideSub = false;
    int selectedLang = 0;
    {
        CAutoLock propsLock(&m_propsLock);
        hideSub = m_fHideSubtitles;
        selectedLang = m_iSelectedLanguage;
    }

    ComPtr<ISubStream> pSubStream;
    if (!hideSub) {
        int i = selectedLang;
        for (auto& s : m_pSubStreams) {
            int count = s->GetStreamCount();
            if (i >= 0 && i < count) {
                s->SetStream(i);
                pSubStream = s;
                break;
            }
            i -= count;
        }
    }

    SetSubtitle(pSubStream.Get(), fApplyDefStyle);
}

void CDirectVobSubFilter::SetSubtitle(ISubStream* pSubStream, bool fApplyDefStyle)
{
    CAutoLock cAutoLock(&m_csQueueLock);

    bool overridePlacement = false, onlyForced = false;
    int placementX = 50, placementY = 90;
    VsfmPARCompensationType parCompType = VSFM_EPCT_Disabled;
    {
        CAutoLock propsLock(&m_propsLock);
        overridePlacement = m_fOverridePlacement;
        placementX = m_PlacementXperc;
        placementY = m_PlacementYperc;
        onlyForced = m_fOnlyShowForcedVobSubs;
        parCompType = m_ePARCompensationType;
    }

    int ycbcrMatrix = YCbCrMatrix_BT601;
    int ycbcrRange = YCbCrRange_TV;

    if (pSubStream) {
        if (auto coreStream = QueryAs<CCoreSubStream>(pSubStream)) {
            VsfmCoreSub* core = coreStream->Core();
            VsfmCoreKind kind = vsfm_core_kind(core);

            if (kind == VSFM_CORE_VOBSUB_FILE || kind == VSFM_CORE_VOBSUB_STREAM) {
                if (fApplyDefStyle || overridePlacement || onlyForced) {
                    vsfm_core_set_vobsub_alignment(core, overridePlacement ? 1 : 0,
                                                   placementX, placementY, 1, 1);
                    vsfm_core_set_vobsub_forced(core, onlyForced ? 1 : 0);
                }
            } else if (kind == VSFM_CORE_TEXT_FILE || kind == VSFM_CORE_TEXT_STREAM) {
                if (fApplyDefStyle || overridePlacement) {
                    vsfm_core_set_text_placement(core, overridePlacement ? 1 : 0,
                                                 placementX, placementY);
                }

                double par = 1.0;
                if (m_CurrentVIH2.dwPictAspectRatioX != 0 && m_CurrentVIH2.dwPictAspectRatioY != 0
                    && m_CurrentVIH2.bmiHeader.biWidth != 0 && m_CurrentVIH2.bmiHeader.biHeight != 0) {
                    par = (static_cast<double>(std::abs(m_CurrentVIH2.bmiHeader.biWidth))
                           / static_cast<double>(std::abs(m_CurrentVIH2.bmiHeader.biHeight)))
                        / (static_cast<double>(m_CurrentVIH2.dwPictAspectRatioX)
                           / static_cast<double>(m_CurrentVIH2.dwPictAspectRatioY));
                }
                vsfm_core_set_par_compensation(core, static_cast<VsfmCoreParComp>(parCompType), par);

                VsfmCoreYccMatrix cm = VSFM_YCC_MATRIX_BT601;
                VsfmCoreYccRange cr = VSFM_YCC_RANGE_TV;
                vsfm_core_get_ycbcr(core, &cm, &cr);
                ycbcrMatrix = MapCoreMatrix(cm);
                ycbcrRange = MapCoreRange(cr);
            }
        }
    }

    if (m_pSubPicAllocator)
        m_pSubPicAllocator->SetYCbCrMatrix(ycbcrMatrix, ycbcrRange);

    if (!fApplyDefStyle && pSubStream) {
        int i = 0;
        for (auto& s : m_pSubStreams) {
            if (s.Get() == pSubStream) {
                CAutoLock propsLock(&m_propsLock);
                m_iSelectedLanguage = i + s->GetStream();
                break;
            }
            i += s->GetStreamCount();
        }
    }

    m_nSubtitleId = reinterpret_cast<DWORD_PTR>(pSubStream);

    if (m_pSubPicQueue)
        m_pSubPicQueue->SetSubPicProvider(QueryAs<ISubPicProvider>(pSubStream).Get());
}

void CDirectVobSubFilter::InvalidateSubtitle(REFERENCE_TIME rtInvalidate, DWORD_PTR nSubtitleId)
{
    CAutoLock cAutoLock(&m_csQueueLock);
    if (m_pSubPicQueue) {
        if (nSubtitleId == static_cast<DWORD_PTR>(-1) || nSubtitleId == m_nSubtitleId)
            m_pSubPicQueue->Invalidate(rtInvalidate);
    }
}

void CDirectVobSubFilter::AddSubStream(ISubStream* pSubStream)
{
    CAutoLock cAutoLock(&m_csQueueLock);
    if (!pSubStream)
        return;

    bool exists = false;
    for (auto& s : m_pSubStreams) {
        if (s.Get() == pSubStream) {
            exists = true;
            break;
        }
    }
    if (!exists)
        m_pSubStreams.emplace_back(pSubStream);

    int freePins = 0;
    for (auto* pin : m_pTextInput) {
        if (!pin->IsConnected())
            freePins++;
    }
    if (freePins == 0) {
        HRESULT hr = S_OK;
        m_pTextInput.push_back(new CTextInputPin(this, m_pLock, &hr));
    }

    if (m_pSubPicQueue)
        UpdateSubtitle(false);
}

void CDirectVobSubFilter::RemoveSubStream(ISubStream* pSubStream)
{
    CAutoLock cAutoLock(&m_csQueueLock);
    for (auto it = m_pSubStreams.begin(); it != m_pSubStreams.end(); ++it) {
        if (it->Get() == pSubStream) {
            m_pSubStreams.erase(it);
            break;
        }
    }
    if (m_pSubPicQueue)
        UpdateSubtitle(false);
}

//
// File reloader thread
//

void CDirectVobSubFilter::SetupFRD(std::vector<std::wstring>& paths, std::vector<HANDLE>& handles)
{
    for (size_t i = 2; i < handles.size(); i++)
        FindCloseChangeNotification(handles[i]);

    paths.clear();
    handles.clear();
    handles.push_back(m_hEndThreadEvent);
    handles.push_back(m_hRefreshEvent);

    CAutoLock frdLock(&m_csFrdLock);
    m_frdMtime.assign(m_frdFiles.size(), FILETIME{0, 0});

    for (size_t i = 0; i < m_frdFiles.size(); i++) {
        GetFileWriteTime(m_frdFiles[i], m_frdMtime[i]);
        std::wstring dir = m_frdFiles[i];
        std::replace(dir.begin(), dir.end(), L'\\', L'/');
        size_t pos = dir.rfind(L'/');
        if (pos == std::wstring::npos)
            continue;
        dir = dir.substr(0, pos + 1);
        std::replace(dir.begin(), dir.end(), L'/', L'\\');

        bool dup = false;
        for (const auto& p : paths) {
            if (_wcsicmp(p.c_str(), dir.c_str()) == 0) {
                dup = true;
                break;
            }
        }
        if (!dup && handles.size() < MAXIMUM_WAIT_OBJECTS) {
            HANDLE h = FindFirstChangeNotificationW(dir.c_str(), FALSE, FILE_NOTIFY_CHANGE_LAST_WRITE);
            if (h != INVALID_HANDLE_VALUE) {
                paths.push_back(dir);
                handles.push_back(h);
            }
        }
    }
}

DWORD CDirectVobSubFilter::ThreadProc()
{
    SetThreadPriority(m_hThread, THREAD_PRIORITY_LOWEST);

    std::vector<std::wstring> paths;
    std::vector<HANDLE> handles;
    SetupFRD(paths, handles);

    for (;;) {
        DWORD idx = WaitForMultipleObjects(static_cast<DWORD>(handles.size()), handles.data(), FALSE, INFINITE);
        if (idx == WAIT_OBJECT_0)
            break;
        if (idx == WAIT_OBJECT_0 + 1) {
            SetupFRD(paths, handles);
            continue;
        }
        if (idx >= WAIT_OBJECT_0 + 2 && idx < WAIT_OBJECT_0 + handles.size()) {
            bool locked = true;
            IsSubtitleReloaderLocked(&locked);
            if (FindNextChangeNotification(handles[idx - WAIT_OBJECT_0]) == FALSE)
                break;
            if (locked)
                continue;

            Sleep(500);
            bool changed = false;
            {
                CAutoLock frdLock(&m_csFrdLock);
                for (size_t i = 0; i < m_frdFiles.size() && i < m_frdMtime.size(); i++) {
                    FILETIME ft = {0, 0};
                    if (GetFileWriteTime(m_frdFiles[i], ft) && !FileTimeEquals(ft, m_frdMtime[i])) {
                        changed = true;
                        break;
                    }
                }
            }
            if (changed) {
                Open();
                SetupFRD(paths, handles);
            }
        } else {
            break;
        }
    }

    for (size_t i = 2; i < handles.size(); i++)
        FindCloseChangeNotification(handles[i]);

    return 0;
}

//
// CDirectVobSubFilter2 (auto-loading version)
//

CDirectVobSubFilter2::CDirectVobSubFilter2(LPUNKNOWN punk, HRESULT* phr, const GUID& clsid)
    : CDirectVobSubFilter(punk, phr, clsid)
{
}

HRESULT CDirectVobSubFilter2::CheckConnect(PIN_DIRECTION dir, IPin* pPin)
{
    PinInfo pi;
    if (FAILED(pPin->QueryPinInfo(&pi)) || !pi.pFilter)
        return E_FAIL;

    if (QueryAs<IDirectVobSub>(pi.pFilter))
        return E_FAIL;

    if (dir == PINDIR_INPUT) {
        FilterInfo fi;
        if (SUCCEEDED(pi.pFilter->QueryFilterInfo(&fi)) && _wcsnicmp(fi.achName, L"Overlay Mixer", 13) == 0)
            return E_FAIL;
    }

    return __super::CheckConnect(dir, pPin);
}

STDMETHODIMP CDirectVobSubFilter2::JoinFilterGraph(IFilterGraph* pGraph, LPCWSTR pName)
{
    if (pGraph) {
        ComPtr<IEnumFilters> pEF;
        if (SUCCEEDED(pGraph->EnumFilters(&pEF)) && pEF) {
            for (ComPtr<IBaseFilter> pBF; pEF->Next(1, &pBF, nullptr) == S_OK; pBF = nullptr) {
                if (pBF.Get() != static_cast<IBaseFilter*>(this) && pBF.As<IDirectVobSub>())
                    return E_FAIL;
            }
        }

        if (!get_Forced()) {
            ComPtr<IEnumFilters> pEF2;
            if (SUCCEEDED(pGraph->EnumFilters(&pEF2)) && pEF2) {
                for (ComPtr<IBaseFilter> pBF; pEF2->Next(1, &pBF, nullptr) == S_OK; pBF = nullptr) {
                    if (pBF.As<IDirectVobSub>())
                        continue;

                    ComPtr<IPin> pInPin = GetFirstPin(pBF.Get(), PINDIR_INPUT);
                    ComPtr<IPin> pOutPin = GetFirstPin(pBF.Get(), PINDIR_OUTPUT);
                    if (!pInPin)
                        continue;

                    ComPtr<IPin> pConn;
                    if (SUCCEEDED(pInPin->ConnectedTo(&pConn))
                        || (pOutPin && SUCCEEDED(pOutPin->ConnectedTo(&pConn))))
                        continue;

                    if (pOutPin && GetFilterName(pBF.Get()) == L"Overlay Mixer")
                        continue;

                    BITMAPINFOHEADER bih = {sizeof(BITMAPINFOHEADER), 384, 288, 1, 16, '2YUY', 384 * 288 * 2, 0, 0, 0, 0};
                    CMediaType cmt;
                    cmt.majortype = MEDIATYPE_Video;
                    cmt.subtype = MEDIASUBTYPE_YUY2;
                    cmt.formattype = FORMAT_VideoInfo;
                    cmt.bFixedSizeSamples = TRUE;
                    cmt.bTemporalCompression = TRUE;
                    cmt.lSampleSize = 384 * 288 * 2;
                    auto* vih = reinterpret_cast<VIDEOINFOHEADER*>(cmt.AllocFormatBuffer(sizeof(VIDEOINFOHEADER)));
                    std::memset(vih, 0, sizeof(VIDEOINFOHEADER));
                    vih->bmiHeader = bih;
                    vih->AvgTimePerFrame = 400000;

                    bool videoInputPin = SUCCEEDED(pInPin->QueryAccept(&cmt));
                    if (!videoInputPin) {
                        cmt.formattype = FORMAT_VideoInfo2;
                        auto* vih2 = reinterpret_cast<VIDEOINFOHEADER2*>(cmt.AllocFormatBuffer(sizeof(VIDEOINFOHEADER2)));
                        std::memset(vih2, 0, sizeof(VIDEOINFOHEADER2));
                        vih2->bmiHeader = bih;
                        vih2->AvgTimePerFrame = 400000;
                        vih2->dwPictAspectRatioX = 384;
                        vih2->dwPictAspectRatioY = 288;
                        videoInputPin = SUCCEEDED(pInPin->QueryAccept(&cmt));
                    }

                    if (videoInputPin) {
                        ComPtr<IBaseFilter> pDVS;
                        if (ShouldWeAutoload(pGraph)
                            && SUCCEEDED(pDVS.CoCreateInstance(__uuidof(CDirectVobSubFilter2)))) {
                            if (auto pDVS2 = pDVS.As<IDirectVobSub2>())
                                pDVS2->put_Forced(true);
                            if (auto pGC = QueryAs<IGraphConfig>(pGraph))
                                pGC->AddFilterToCache(pDVS.Get());
                        }
                        break;
                    }
                }
            }
        }
    }

    return __super::JoinFilterGraph(pGraph, pName);
}

HRESULT CDirectVobSubFilter2::CheckInputType(const CMediaType* mtIn)
{
    HRESULT hr = __super::CheckInputType(mtIn);
    if (FAILED(hr) || m_pInput->IsConnected())
        return hr;

    if (!ShouldWeAutoload(m_pGraph))
        return VFW_E_TYPE_NOT_ACCEPTED;

    GetRidOfInternalScriptRenderer();
    return NOERROR;
}

bool CDirectVobSubFilter2::ShouldWeAutoload(IFilterGraph* pGraph)
{
    static const wchar_t* const kBlacklisted[] = {
        L"wm8eutil.", L"explorer.", L"producer.",
        L"googledesktopindex.", L"googledesktopdisplay.", L"googledesktopcrawl."
    };
    const std::wstring exe = GetCurrentProcessExeNameLower();
    for (const wchar_t* b : kBlacklisted) {
        if (exe.find(b) != std::wstring::npos)
            return false;
    }

    int level = 0;
    bool externalLoad = true, webLoad = false, embeddedLoad = true;
    get_LoadSettings(&level, &externalLoad, &webLoad, &embeddedLoad);
    if (level < 0 || level >= 2)
        return false;

    bool fRet = false;
    if (level == 1)
        fRet = externalLoad = webLoad = embeddedLoad = true;

    // Detect any upstream splitter exposing a subtitle or text stream.
    if (!fRet && embeddedLoad && pGraph) {
        ComPtr<IEnumFilters> pEF;
        if (SUCCEEDED(pGraph->EnumFilters(&pEF)) && pEF) {
            for (ComPtr<IBaseFilter> pBF; !fRet && pEF->Next(1, &pBF, nullptr) == S_OK; pBF = nullptr) {
                if (pBF.As<IDirectVobSub>())
                    continue;
                ComPtr<IEnumPins> pEP;
                if (FAILED(pBF->EnumPins(&pEP)) || !pEP)
                    continue;
                for (ComPtr<IPin> pPin; !fRet && pEP->Next(1, &pPin, nullptr) == S_OK; pPin = nullptr) {
                    PIN_DIRECTION pd;
                    if (FAILED(pPin->QueryDirection(&pd)) || pd != PINDIR_OUTPUT)
                        continue;
                    ComPtr<IEnumMediaTypes> pEM;
                    if (FAILED(pPin->EnumMediaTypes(&pEM)) || !pEM)
                        continue;
                    AM_MEDIA_TYPE* pmt = nullptr;
                    while (pEM->Next(1, &pmt, nullptr) == S_OK) {
                        if (pmt->majortype == MEDIATYPE_Text || pmt->majortype == vsfm_guid::MEDIATYPE_Subtitle)
                            fRet = true;
                        DeleteMediaType(pmt);
                        if (fRet)
                            break;
                    }
                }
            }
        }
    }

    std::wstring fn;
    if (pGraph) {
        ComPtr<IEnumFilters> pEF;
        if (SUCCEEDED(pGraph->EnumFilters(&pEF)) && pEF) {
            for (ComPtr<IBaseFilter> pBF; pEF->Next(1, &pBF, nullptr) == S_OK; pBF = nullptr) {
                if (auto pFSF = pBF.As<IFileSourceFilter>()) {
                    LPOLESTR fnw = nullptr;
                    if (SUCCEEDED(pFSF->GetCurFile(&fnw, nullptr)) && fnw) {
                        fn = fnw;
                        CoTaskMemFree(fnw);
                        break;
                    }
                }
            }
        }
    }

    if ((externalLoad || webLoad)
        && (webLoad || (fn.find(L"http://") == std::wstring::npos && fn.find(L"mms://") == std::wstring::npos))) {
        bool prevHide = false;
        get_HideSubtitles(&prevHide);
        if (!fn.empty() && SUCCEEDED(put_FileName(const_cast<LPWSTR>(fn.c_str()))))
            fRet = true;
        if (prevHide)
            put_HideSubtitles(true);
    }

    return fRet;
}

void CDirectVobSubFilter2::GetRidOfInternalScriptRenderer()
{
    if (!m_pGraph)
        return;

    while (ComPtr<IBaseFilter> pBF = FindFilter(L"{48025243-2D39-11CE-875D-00608CB78066}", m_pGraph)) {
        ComPtr<IEnumPins> pEP;
        if (SUCCEEDED(pBF->EnumPins(&pEP)) && pEP) {
            for (ComPtr<IPin> pPin; pEP->Next(1, &pPin, nullptr) == S_OK; pPin = nullptr) {
                PIN_DIRECTION dir;
                ComPtr<IPin> pPinTo;
                if (SUCCEEDED(pPin->QueryDirection(&dir)) && dir == PINDIR_INPUT
                    && SUCCEEDED(pPin->ConnectedTo(&pPinTo)) && pPinTo) {
                    m_pGraph->Disconnect(pPinTo.Get());
                    m_pGraph->Disconnect(pPin.Get());
                    CBasePin* lastTextPin = GetPin(GetPinCount() - 1);
                    if (lastTextPin)
                        m_pGraph->ConnectDirect(pPinTo.Get(), lastTextPin, nullptr);
                }
            }
        }
        if (FAILED(m_pGraph->RemoveFilter(pBF.Get())))
            break;
    }
}
