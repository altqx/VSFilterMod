/*
 *	Copyright (C) 2003-2006 Gabest
 *	http://www.gabest.org
 *
 *  This Program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2, or (at your option)
 *  any later version.
 */

#include "BaseVideoFilter.h"
#include "dsutil/DSUtil.h"

#include <cstdlib>

using namespace vsfm_dshow;

CBaseVideoFilter::CBaseVideoFilter(LPCTSTR pName, LPUNKNOWN lpunk, HRESULT* phr, REFCLSID clsid, long cBuffers)
    : CTransformFilter(pName, lpunk, clsid)
    , m_win(0), m_hin(0), m_arxin(0), m_aryin(0)
    , m_wout(0), m_hout(0), m_arxout(0), m_aryout(0)
    , m_cBuffers(cBuffers)
    , m_fNeedSetAspect(false)
    , m_w(0), m_h(0), m_arx(0), m_ary(0)
{
    HRESULT hr = S_OK;
    if (phr)
        *phr = S_OK;

    m_pInput = new (std::nothrow) CBaseVideoInputPin(NAME("CBaseVideoInputPin"), this, &hr, L"Video");
    if (!m_pInput)
        hr = E_OUTOFMEMORY;
    if (FAILED(hr)) {
        if (phr) *phr = hr;
        return;
    }

    m_pOutput = new (std::nothrow) CBaseVideoOutputPin(NAME("CBaseVideoOutputPin"), this, &hr, L"Output");
    if (!m_pOutput)
        hr = E_OUTOFMEMORY;
    if (FAILED(hr)) {
        delete m_pInput;
        m_pInput = nullptr;
        if (phr) *phr = hr;
        return;
    }
}

CBaseVideoFilter::~CBaseVideoFilter() = default;

void CBaseVideoFilter::SetAspect(SIZE aspect)
{
    m_fNeedSetAspect = true;
    m_arx = aspect.cx;
    m_ary = aspect.cy;
}

int CBaseVideoFilter::GetPinCount()
{
    return 2;
}

CBasePin* CBaseVideoFilter::GetPin(int n)
{
    if (n == 0) return m_pInput;
    if (n == 1) return m_pOutput;
    return nullptr;
}

HRESULT CBaseVideoFilter::Receive(IMediaSample* pIn)
{
    CAutoLock cAutoLock(&m_csReceive);

    AM_SAMPLE2_PROPERTIES* const pProps = m_pInput->SampleProps();
    if (pProps->dwStreamId != AM_STREAM_MEDIA)
        return m_pOutput->Deliver(pIn);

    AM_MEDIA_TYPE* pmt = nullptr;
    if (SUCCEEDED(pIn->GetMediaType(&pmt)) && pmt) {
        CMediaType mt(*pmt);
        m_pInput->SetMediaType(&mt);
        DeleteMediaType(pmt);
    }

    return Transform(pIn);
}

HRESULT CBaseVideoFilter::GetDeliveryBuffer(int w, int h, IMediaSample** ppOut)
{
    CheckPointer(ppOut, E_POINTER);

    HRESULT hr = ReconnectOutput(w, h);
    if (FAILED(hr))
        return hr;

    if (FAILED(hr = m_pOutput->GetDeliveryBuffer(ppOut, nullptr, nullptr, 0)))
        return hr;

    AM_MEDIA_TYPE* pmt = nullptr;
    if (SUCCEEDED((*ppOut)->GetMediaType(&pmt)) && pmt) {
        CMediaType mt(*pmt);
        m_pOutput->SetMediaType(&mt);
        DeleteMediaType(pmt);
    }

    (*ppOut)->SetDiscontinuity(FALSE);
    (*ppOut)->SetSyncPoint(TRUE);

    if (GetCLSID(m_pOutput->GetConnected()) == CLSID_OverlayMixer)
        (*ppOut)->SetDiscontinuity(TRUE);

    return S_OK;
}

HRESULT CBaseVideoFilter::ReconnectOutput(int w, int h, bool bSendSample, int realWidth, int realHeight)
{
    CMediaType& mt = m_pOutput->CurrentMediaType();

    bool updateAspect = false;
    if (m_fNeedSetAspect) {
        int wout = 0, hout = 0, arxout = 0, aryout = 0;
        ExtractDim(&mt, wout, hout, arxout, aryout);
        if (arxout != m_arx || aryout != m_ary)
            updateAspect = true;
    }

    const int w_org = m_w;
    const int h_org = m_h;

    bool forceReconnect = false;
    if (w != m_w || h != m_h) {
        forceReconnect = true;
        m_w = w;
        m_h = h;
    }

    if (updateAspect || forceReconnect || m_w != static_cast<int>(m_wout) || m_h != static_cast<int>(m_hout)
        || m_arx != static_cast<int>(m_arxout) || m_ary != static_cast<int>(m_aryout)) {
        if (GetCLSID(m_pOutput->GetConnected()) == CLSID_VideoRenderer) {
            NotifyEvent(EC_ERRORABORT, 0, 0);
            return E_FAIL;
        }

        BITMAPINFOHEADER* bmi = nullptr;
        if (mt.formattype == FORMAT_VideoInfo) {
            auto* vih = reinterpret_cast<VIDEOINFOHEADER*>(mt.Format());
            int rw = (realWidth != -1 && realHeight != -1) ? realWidth : m_w;
            int rh = (realWidth != -1 && realHeight != -1) ? realHeight : m_h;
            SetRect(&vih->rcSource, 0, 0, rw, rh);
            SetRect(&vih->rcTarget, 0, 0, rw, rh);
            bmi = &vih->bmiHeader;
            bmi->biXPelsPerMeter = m_w * m_ary;
            bmi->biYPelsPerMeter = m_h * m_arx;
        } else if (mt.formattype == FORMAT_VideoInfo2) {
            auto* vih = reinterpret_cast<VIDEOINFOHEADER2*>(mt.Format());
            int rw = (realWidth != -1 && realHeight != -1) ? realWidth : m_w;
            int rh = (realWidth != -1 && realHeight != -1) ? realHeight : m_h;
            SetRect(&vih->rcSource, 0, 0, rw, rh);
            SetRect(&vih->rcTarget, 0, 0, rw, rh);
            bmi = &vih->bmiHeader;
            vih->dwPictAspectRatioX = m_arx;
            vih->dwPictAspectRatioY = m_ary;
        }

        if (bmi) {
            bmi->biWidth = m_w;
            bmi->biHeight = (bmi->biHeight < 0) ? -m_h : m_h;
            if (bmi->biCompression == BI_RGB || bmi->biCompression == BI_BITFIELDS) {
                const int rowBytes = ((((m_w * bmi->biBitCount) >> 3) + 3) & ~3);
                bmi->biSizeImage = static_cast<DWORD>(rowBytes * m_h);
            } else {
                bmi->biSizeImage = static_cast<DWORD>((m_w * m_h * bmi->biBitCount) >> 3);
            }
        }

        m_pOutput->GetConnected()->QueryAccept(&mt);
        ComPtr<IMediaSample> pOut;
        if (SUCCEEDED(m_pOutput->GetConnected()->ReceiveConnection(m_pOutput, &mt))) {
            if (bSendSample) {
                if (SUCCEEDED(m_pOutput->GetDeliveryBuffer(&pOut, nullptr, nullptr, 0))) {
                    AM_MEDIA_TYPE* pmt = nullptr;
                    if (SUCCEEDED(pOut->GetMediaType(&pmt)) && pmt) {
                        CMediaType mtNew(*pmt);
                        m_pOutput->SetMediaType(&mtNew);
                        DeleteMediaType(pmt);
                    } else if (bmi && bmi->biHeight != 0 && bmi->biBitCount != 0) {
                        long size = pOut->GetSize();
                        bmi->biWidth = size / std::abs(bmi->biHeight) * 8 / bmi->biBitCount;
                    }
                } else {
                    m_w = w_org;
                    m_h = h_org;
                    return E_FAIL;
                }
            }
        }

        m_wout = m_w;
        m_hout = m_h;
        m_arxout = m_arx;
        m_aryout = m_ary;
        NotifyEvent(EC_VIDEO_SIZE_CHANGED, MAKELPARAM(m_w, m_h), 0);
        return S_OK;
    }

    return S_FALSE;
}

HRESULT CBaseVideoFilter::CopyBuffer(BYTE* pOut, BYTE* pIn, int w, int h, int pitchIn, const GUID& subtype, bool fInterlaced)
{
    int abs_h = std::abs(h);
    BYTE* pInYUV[3] = {
        pIn,
        pIn + pitchIn * abs_h,
        pIn + pitchIn * abs_h + (pitchIn >> 1) * (abs_h >> 1)
    };
    return CopyBuffer(pOut, pInYUV, w, h, pitchIn, subtype, fInterlaced);
}

HRESULT CBaseVideoFilter::CopyBuffer(BYTE* pOut, BYTE** ppIn, int w, int h, int pitchIn, const GUID& subtype, bool fInterlaced)
{
    BITMAPINFOHEADER bihOut;
    ExtractBIH(&m_pOutput->CurrentMediaType(), &bihOut);

    int pitchOut = 0;
    if (bihOut.biCompression == BI_RGB || bihOut.biCompression == BI_BITFIELDS)
        pitchOut = ((((bihOut.biWidth * bihOut.biBitCount) >> 3) + 3) & ~3);

    if (h < 0) {
        h = -h;
        ppIn[0] += pitchIn * (h - 1);
        if (subtype == vsfm_guid::MEDIASUBTYPE_I420 || subtype == MEDIASUBTYPE_IYUV || subtype == MEDIASUBTYPE_YV12) {
            ppIn[1] += (pitchIn >> 1) * ((h >> 1) - 1);
            ppIn[2] += (pitchIn >> 1) * ((h >> 1) - 1);
        } else if (subtype == vsfm_guid::MEDIASUBTYPE_NV12 || subtype == vsfm_guid::MEDIASUBTYPE_P010 || subtype == vsfm_guid::MEDIASUBTYPE_P016) {
            ppIn[1] += pitchIn * ((h >> 1) - 1);
        }
        pitchIn = -pitchIn;
    }

    if (subtype == vsfm_guid::MEDIASUBTYPE_I420 || subtype == MEDIASUBTYPE_IYUV || subtype == MEDIASUBTYPE_YV12) {
        BYTE* pIn = ppIn[0];
        BYTE* pInU = ppIn[1];
        BYTE* pInV = ppIn[2];
        if (subtype == MEDIASUBTYPE_YV12)
            std::swap(pInU, pInV);

        BYTE* pOutU = pOut + bihOut.biWidth * h;
        BYTE* pOutV = pOut + bihOut.biWidth * h * 5 / 4;
        if (bihOut.biCompression == '21VY')
            std::swap(pOutU, pOutV);

        if (bihOut.biCompression == '2YUY') {
            BitBltFromI420ToYUY2(w, h, pOut, bihOut.biWidth * 2, pIn, pInU, pInV, pitchIn, fInterlaced);
        } else if (bihOut.biCompression == '024I' || bihOut.biCompression == 'VUYI' || bihOut.biCompression == '21VY') {
            BitBltFromI420ToI420(w, h, pOut, pOutU, pOutV, bihOut.biWidth, pIn, pInU, pInV, pitchIn);
        } else if (bihOut.biCompression == '21VN') {
            const int pitchOutY = bihOut.biWidth;
            const int pitchInUV = pitchIn / 2;
            BYTE* pOutUV = pOut + pitchOutY * h;
            for (int y = 0; y < h; y++)
                std::memcpy(pOut + pitchOutY * y, pIn + pitchIn * y, static_cast<size_t>(w));
            for (int y = 0; y < h / 2; y++) {
                BYTE* dst = pOutUV + pitchOutY * y;
                const BYTE* srcU = pInU + pitchInUV * y;
                const BYTE* srcV = pInV + pitchInUV * y;
                for (int x = 0; x < w / 2; x++) {
                    dst[x * 2] = srcU[x];
                    dst[x * 2 + 1] = srcV[x];
                }
            }
        } else if (bihOut.biCompression == BI_RGB || bihOut.biCompression == BI_BITFIELDS) {
            if (!BitBltFromI420ToRGB(w, h, pOut, pitchOut, bihOut.biBitCount, pIn, pInU, pInV, pitchIn)) {
                for (int y = 0; y < h; y++, pOut += pitchOut)
                    std::memset(pOut, 0, static_cast<size_t>(std::abs(pitchOut)));
            }
        }
    } else if (subtype == MEDIASUBTYPE_YUY2) {
        if (bihOut.biCompression == '2YUY') {
            BitBltFromYUY2ToYUY2(w, h, pOut, bihOut.biWidth * 2, ppIn[0], pitchIn);
        } else if (bihOut.biCompression == BI_RGB || bihOut.biCompression == BI_BITFIELDS) {
            if (!BitBltFromYUY2ToRGB(w, h, pOut, pitchOut, bihOut.biBitCount, ppIn[0], pitchIn)) {
                for (int y = 0; y < h; y++, pOut += pitchOut)
                    std::memset(pOut, 0, static_cast<size_t>(std::abs(pitchOut)));
            }
        }
    } else if (subtype == MEDIASUBTYPE_ARGB32 || subtype == MEDIASUBTYPE_RGB32
               || subtype == MEDIASUBTYPE_RGB24 || subtype == MEDIASUBTYPE_RGB565) {
        int sbpp = (subtype == MEDIASUBTYPE_ARGB32 || subtype == MEDIASUBTYPE_RGB32) ? 32
                 : (subtype == MEDIASUBTYPE_RGB24) ? 24
                 : (subtype == MEDIASUBTYPE_RGB565) ? 16 : 0;
        if (bihOut.biCompression == BI_RGB || bihOut.biCompression == BI_BITFIELDS) {
            if (!BitBltFromRGBToRGB(w, h, pOut, pitchOut, bihOut.biBitCount, ppIn[0], pitchIn, sbpp)) {
                for (int y = 0; y < h; y++, pOut += pitchOut)
                    std::memset(pOut, 0, static_cast<size_t>(std::abs(pitchOut)));
            }
        }
    } else if (subtype == vsfm_guid::MEDIASUBTYPE_NV12) {
        if (w <= 0 || h <= 0 || (w & 1) || (h & 1) || bihOut.biWidth < w)
            return VFW_E_TYPE_NOT_ACCEPTED;
        const BYTE* pInY = ppIn[0];
        const BYTE* pInUV = ppIn[1];
        if (bihOut.biCompression == '21VN') {
            const int pitchOutPlane = bihOut.biWidth;
            const int h2 = h / 2;
            BYTE* pOutY = pOut;
            BYTE* pOutUV = pOut + static_cast<ptrdiff_t>(pitchOutPlane) * h;
            for (int y = 0; y < h; ++y, pInY += pitchIn, pOutY += pitchOutPlane)
                std::memcpy(pOutY, pInY, static_cast<size_t>(w));
            for (int y = 0; y < h2; ++y, pInUV += pitchIn, pOutUV += pitchOutPlane)
                std::memcpy(pOutUV, pInUV, static_cast<size_t>(w));
        } else if (bihOut.biCompression == '2YUY') {
            if (!BitBltFromNV12ToYUY2(w, h, pOut, bihOut.biWidth * 2, pInY, pInUV, pitchIn))
                return VFW_E_TYPE_NOT_ACCEPTED;
        } else if (bihOut.biCompression == '024I' || bihOut.biCompression == 'VUYI' || bihOut.biCompression == '21VY') {
            const int pitchOutY = bihOut.biWidth;
            const int pitchOutUV = pitchOutY / 2;
            const int h2 = h / 2;
            const int w2 = w / 2;
            BYTE* pOutY = pOut;
            BYTE* pOutU = pOut + static_cast<ptrdiff_t>(pitchOutY) * h;
            BYTE* pOutV = pOutU + static_cast<ptrdiff_t>(pitchOutUV) * h2;
            if (bihOut.biCompression == '21VY')
                std::swap(pOutU, pOutV);
            for (int y = 0; y < h; ++y, pInY += pitchIn, pOutY += pitchOutY)
                std::memcpy(pOutY, pInY, static_cast<size_t>(w));
            for (int y = 0; y < h2; ++y, pInUV += pitchIn, pOutU += pitchOutUV, pOutV += pitchOutUV) {
                for (int x = 0; x < w2; ++x) {
                    pOutU[x] = pInUV[x * 2];
                    pOutV[x] = pInUV[x * 2 + 1];
                }
            }
        } else if (bihOut.biCompression == BI_RGB || bihOut.biCompression == BI_BITFIELDS) {
            if (!BitBltFromNV12ToRGB(w, h, pOut, pitchOut, bihOut.biBitCount, pInY, pInUV, pitchIn)) {
                for (int y = 0; y < h; y++, pOut += pitchOut)
                    std::memset(pOut, 0, static_cast<size_t>(std::abs(pitchOut)));
            }
        } else {
            return VFW_E_TYPE_NOT_ACCEPTED;
        }
    } else if (subtype == vsfm_guid::MEDIASUBTYPE_P010
               || subtype == vsfm_guid::MEDIASUBTYPE_P016) {
        if (w <= 0 || h <= 0 || (w & 1) || (h & 1) || bihOut.biWidth < w)
            return VFW_E_TYPE_NOT_ACCEPTED;
        const BYTE* pInY = ppIn[0];
        const BYTE* pInUV = ppIn[1];
        if ((subtype == vsfm_guid::MEDIASUBTYPE_P010 && bihOut.biCompression == '010P')
            || (subtype == vsfm_guid::MEDIASUBTYPE_P016 && bihOut.biCompression == '610P')) {
            const int pitchOutPlane = bihOut.biWidth * 2;
            const int rowBytes = w * 2;
            const int h2 = h / 2;
            BYTE* pOutY = pOut;
            BYTE* pOutUV = pOut + static_cast<ptrdiff_t>(pitchOutPlane) * h;
            for (int y = 0; y < h; ++y, pInY += pitchIn, pOutY += pitchOutPlane)
                std::memcpy(pOutY, pInY, static_cast<size_t>(rowBytes));
            for (int y = 0; y < h2; ++y, pInUV += pitchIn, pOutUV += pitchOutPlane)
                std::memcpy(pOutUV, pInUV, static_cast<size_t>(rowBytes));
        } else if (bihOut.biCompression == '21VN') {
            const int pitchOutPlane = bihOut.biWidth;
            const int h2 = h / 2;
            BYTE* pOutY = pOut;
            BYTE* pOutUV = pOut + static_cast<ptrdiff_t>(pitchOutPlane) * h;
            for (int y = 0; y < h; ++y, pInY += pitchIn, pOutY += pitchOutPlane) {
                const WORD* sy = reinterpret_cast<const WORD*>(pInY);
                for (int x = 0; x < w; ++x)
                    pOutY[x] = static_cast<BYTE>(sy[x] >> 8);
            }
            for (int y = 0; y < h2; ++y, pInUV += pitchIn, pOutUV += pitchOutPlane) {
                const WORD* suv = reinterpret_cast<const WORD*>(pInUV);
                for (int x = 0; x < w; ++x)
                    pOutUV[x] = static_cast<BYTE>(suv[x] >> 8);
            }
        } else if (bihOut.biCompression == '2YUY') {
            if (!BitBltFromP010ToYUY2(w, h, pOut, bihOut.biWidth * 2, pInY, pInUV, pitchIn))
                return VFW_E_TYPE_NOT_ACCEPTED;
        } else if (bihOut.biCompression == '024I' || bihOut.biCompression == 'VUYI' || bihOut.biCompression == '21VY') {
            const int pitchOutY = bihOut.biWidth;
            const int pitchOutUV = pitchOutY / 2;
            const int h2 = h / 2;
            const int w2 = w / 2;
            BYTE* pOutY = pOut;
            BYTE* pOutU = pOut + static_cast<ptrdiff_t>(pitchOutY) * h;
            BYTE* pOutV = pOutU + static_cast<ptrdiff_t>(pitchOutUV) * h2;
            if (bihOut.biCompression == '21VY')
                std::swap(pOutU, pOutV);
            for (int y = 0; y < h; ++y, pInY += pitchIn, pOutY += pitchOutY) {
                const WORD* sy = reinterpret_cast<const WORD*>(pInY);
                for (int x = 0; x < w; ++x)
                    pOutY[x] = static_cast<BYTE>(sy[x] >> 8);
            }
            for (int y = 0; y < h2; ++y, pInUV += pitchIn, pOutU += pitchOutUV, pOutV += pitchOutUV) {
                const WORD* suv = reinterpret_cast<const WORD*>(pInUV);
                for (int x = 0; x < w2; ++x) {
                    pOutU[x] = static_cast<BYTE>(suv[x * 2] >> 8);
                    pOutV[x] = static_cast<BYTE>(suv[x * 2 + 1] >> 8);
                }
            }
        } else if (bihOut.biCompression == BI_RGB || bihOut.biCompression == BI_BITFIELDS) {
            if (!BitBltFromP010ToRGB(w, h, pOut, pitchOut, bihOut.biBitCount, pInY, pInUV, pitchIn)) {
                for (int y = 0; y < h; y++, pOut += pitchOut)
                    std::memset(pOut, 0, static_cast<size_t>(std::abs(pitchOut)));
            }
        } else {
            return VFW_E_TYPE_NOT_ACCEPTED;
        }
    } else {
        return VFW_E_TYPE_NOT_ACCEPTED;
    }

    return S_OK;
}

HRESULT CBaseVideoFilter::CheckInputType(const CMediaType* mtIn)
{
    BITMAPINFOHEADER bih;
    if (!ExtractBIH(mtIn, &bih))
        return VFW_E_TYPE_NOT_ACCEPTED;

    return mtIn->majortype == MEDIATYPE_Video
           && (mtIn->subtype == MEDIASUBTYPE_YV12
               || mtIn->subtype == vsfm_guid::MEDIASUBTYPE_I420
               || mtIn->subtype == MEDIASUBTYPE_IYUV
               || mtIn->subtype == vsfm_guid::MEDIASUBTYPE_NV12
               || mtIn->subtype == vsfm_guid::MEDIASUBTYPE_P010
               || mtIn->subtype == vsfm_guid::MEDIASUBTYPE_P016
               || mtIn->subtype == MEDIASUBTYPE_YUY2
               || mtIn->subtype == MEDIASUBTYPE_ARGB32
               || mtIn->subtype == MEDIASUBTYPE_RGB32
               || mtIn->subtype == MEDIASUBTYPE_RGB24
               || mtIn->subtype == MEDIASUBTYPE_RGB565)
           && (mtIn->formattype == FORMAT_VideoInfo
               || mtIn->formattype == FORMAT_VideoInfo2)
           && bih.biHeight != 0
           ? S_OK
           : VFW_E_TYPE_NOT_ACCEPTED;
}

HRESULT CBaseVideoFilter::CheckTransform(const CMediaType* mtIn, const CMediaType* mtOut)
{
    if (FAILED(CheckInputType(mtIn)) || mtOut->majortype != MEDIATYPE_Video)
        return VFW_E_TYPE_NOT_ACCEPTED;

    if (mtIn->subtype == MEDIASUBTYPE_YV12 || mtIn->subtype == vsfm_guid::MEDIASUBTYPE_I420
        || mtIn->subtype == MEDIASUBTYPE_IYUV) {
        if (mtOut->subtype != MEDIASUBTYPE_YV12
            && mtOut->subtype != vsfm_guid::MEDIASUBTYPE_I420
            && mtOut->subtype != MEDIASUBTYPE_IYUV
            && mtOut->subtype != vsfm_guid::MEDIASUBTYPE_NV12
            && mtOut->subtype != MEDIASUBTYPE_YUY2
            && mtOut->subtype != MEDIASUBTYPE_ARGB32
            && mtOut->subtype != MEDIASUBTYPE_RGB32
            && mtOut->subtype != MEDIASUBTYPE_RGB24
            && mtOut->subtype != MEDIASUBTYPE_RGB565)
            return VFW_E_TYPE_NOT_ACCEPTED;
    } else if (mtIn->subtype == vsfm_guid::MEDIASUBTYPE_NV12) {
        if (mtOut->subtype != vsfm_guid::MEDIASUBTYPE_NV12
            && mtOut->subtype != MEDIASUBTYPE_YV12
            && mtOut->subtype != vsfm_guid::MEDIASUBTYPE_I420
            && mtOut->subtype != MEDIASUBTYPE_IYUV
            && mtOut->subtype != MEDIASUBTYPE_YUY2
            && mtOut->subtype != MEDIASUBTYPE_ARGB32
            && mtOut->subtype != MEDIASUBTYPE_RGB32
            && mtOut->subtype != MEDIASUBTYPE_RGB24
            && mtOut->subtype != MEDIASUBTYPE_RGB565)
            return VFW_E_TYPE_NOT_ACCEPTED;
    } else if (mtIn->subtype == vsfm_guid::MEDIASUBTYPE_P010
               || mtIn->subtype == vsfm_guid::MEDIASUBTYPE_P016) {
        if (mtOut->subtype != mtIn->subtype
            && mtOut->subtype != vsfm_guid::MEDIASUBTYPE_NV12
            && mtOut->subtype != MEDIASUBTYPE_YV12
            && mtOut->subtype != vsfm_guid::MEDIASUBTYPE_I420
            && mtOut->subtype != MEDIASUBTYPE_IYUV
            && mtOut->subtype != MEDIASUBTYPE_YUY2
            && mtOut->subtype != MEDIASUBTYPE_ARGB32
            && mtOut->subtype != MEDIASUBTYPE_RGB32
            && mtOut->subtype != MEDIASUBTYPE_RGB24
            && mtOut->subtype != MEDIASUBTYPE_RGB565)
            return VFW_E_TYPE_NOT_ACCEPTED;
    } else if (mtIn->subtype == MEDIASUBTYPE_YUY2) {
        if (mtOut->subtype != MEDIASUBTYPE_YUY2
            && mtOut->subtype != MEDIASUBTYPE_ARGB32
            && mtOut->subtype != MEDIASUBTYPE_RGB32
            && mtOut->subtype != MEDIASUBTYPE_RGB24
            && mtOut->subtype != MEDIASUBTYPE_RGB565)
            return VFW_E_TYPE_NOT_ACCEPTED;
    } else if (mtIn->subtype == MEDIASUBTYPE_ARGB32 || mtIn->subtype == MEDIASUBTYPE_RGB32
               || mtIn->subtype == MEDIASUBTYPE_RGB24 || mtIn->subtype == MEDIASUBTYPE_RGB565) {
        if (mtOut->subtype != MEDIASUBTYPE_ARGB32
            && mtOut->subtype != MEDIASUBTYPE_RGB32
            && mtOut->subtype != MEDIASUBTYPE_RGB24
            && mtOut->subtype != MEDIASUBTYPE_RGB565)
            return VFW_E_TYPE_NOT_ACCEPTED;
    }

    return S_OK;
}

HRESULT CBaseVideoFilter::CheckOutputType(const CMediaType& mtOut)
{
    int wout = 0, hout = 0, arxout = 0, aryout = 0;
    return ExtractDim(&mtOut, wout, hout, arxout, aryout)
           && m_h == std::abs(hout)
           && mtOut.subtype != MEDIASUBTYPE_ARGB32
           ? S_OK
           : VFW_E_TYPE_NOT_ACCEPTED;
}

HRESULT CBaseVideoFilter::DecideBufferSize(IMemAllocator* pAllocator, ALLOCATOR_PROPERTIES* pProperties)
{
    if (!m_pInput->IsConnected())
        return E_UNEXPECTED;

    BITMAPINFOHEADER bih;
    ExtractBIH(&m_pOutput->CurrentMediaType(), &bih);

    pProperties->cBuffers = m_cBuffers;
    pProperties->cbBuffer = bih.biSizeImage;
    pProperties->cbAlign = 1;
    pProperties->cbPrefix = 0;

    ALLOCATOR_PROPERTIES actual;
    HRESULT hr = pAllocator->SetProperties(pProperties, &actual);
    if (FAILED(hr))
        return hr;

    return (pProperties->cBuffers > actual.cBuffers || pProperties->cbBuffer > actual.cbBuffer)
           ? E_FAIL
           : NOERROR;
}

static VIDEO_OUTPUT_FORMATS g_DefaultFormats[] = {
    {&MEDIASUBTYPE_YV12, 3, 12, '21VY'},
    {&vsfm_guid::MEDIASUBTYPE_I420, 3, 12, '024I'},
    {&MEDIASUBTYPE_IYUV, 3, 12, 'VUYI'},
    {&vsfm_guid::MEDIASUBTYPE_NV12, 1, 12, '21VN'},
    {&vsfm_guid::MEDIASUBTYPE_P010, 1, 24, '010P'},
    {&vsfm_guid::MEDIASUBTYPE_P016, 1, 24, '610P'},
    {&MEDIASUBTYPE_YUY2, 1, 16, '2YUY'},
    {&MEDIASUBTYPE_ARGB32, 1, 32, BI_RGB},
    {&MEDIASUBTYPE_RGB32, 1, 32, BI_RGB},
    {&MEDIASUBTYPE_RGB24, 1, 24, BI_RGB},
    {&MEDIASUBTYPE_RGB565, 1, 16, BI_RGB},
    {&MEDIASUBTYPE_ARGB32, 1, 32, BI_BITFIELDS},
    {&MEDIASUBTYPE_RGB32, 1, 32, BI_BITFIELDS},
    {&MEDIASUBTYPE_RGB24, 1, 24, BI_BITFIELDS},
    {&MEDIASUBTYPE_RGB565, 1, 16, BI_BITFIELDS},
};

void CBaseVideoFilter::GetOutputFormats(int& nNumber, VIDEO_OUTPUT_FORMATS** ppFormats)
{
    nNumber = static_cast<int>(countof(g_DefaultFormats));
    *ppFormats = g_DefaultFormats;
}

HRESULT CBaseVideoFilter::GetMediaType(int iPosition, CMediaType* pmt)
{
    if (!m_pInput->IsConnected())
        return E_UNEXPECTED;

    bool foundDVDNavigator = false;
    ComPtr<IBaseFilter> pBF(this);
    ComPtr<IPin> pPin(m_pInput);
    for (; !foundDVDNavigator && (pBF = GetUpStreamFilter(pBF.Get(), pPin.Get())) != nullptr;
         pPin = GetFirstPin(pBF.Get()))
        foundDVDNavigator = (GetCLSID(pBF.Get()) == CLSID_DVDNavigator);

    if (foundDVDNavigator || m_pInput->CurrentMediaType().formattype == FORMAT_VideoInfo2)
        iPosition *= 2;

    VIDEO_OUTPUT_FORMATS* fmts = nullptr;
    int nFormatCount = 0;
    GetOutputFormats(nFormatCount, &fmts);
    if (iPosition < 0)
        return E_INVALIDARG;
    if (iPosition >= 2 * nFormatCount)
        return VFW_S_NO_MORE_ITEMS;

    CMediaType& mtIn = m_pInput->CurrentMediaType();
    int fmtIndex = iPosition / 2;
    int preferredIdx = -1;
    for (int i = 0; i < nFormatCount; ++i) {
        if (*fmts[i].subtype == mtIn.subtype) {
            preferredIdx = i;
            break;
        }
    }
    if (preferredIdx > 0) {
        if (fmtIndex == 0)
            fmtIndex = preferredIdx;
        else if (fmtIndex <= preferredIdx)
            fmtIndex -= 1;
    }

    pmt->majortype = MEDIATYPE_Video;
    pmt->subtype = *fmts[fmtIndex].subtype;

    int w = m_win, h = m_hin, arx = m_arxin, ary = m_aryin;
    int realWidth = -1, realHeight = -1;
    GetOutputSize(w, h, arx, ary, realWidth, realHeight);

    BITMAPINFOHEADER bihOut = {};
    bihOut.biSize = sizeof(bihOut);
    bihOut.biWidth = w;
    bihOut.biHeight = h;
    bihOut.biPlanes = fmts[fmtIndex].biPlanes;
    bihOut.biBitCount = fmts[fmtIndex].biBitCount;
    bihOut.biCompression = fmts[fmtIndex].biCompression;
    if (bihOut.biCompression == BI_RGB || bihOut.biCompression == BI_BITFIELDS) {
        const int64_t rowBytes = ((((static_cast<int64_t>(w) * bihOut.biBitCount) >> 3) + 3) & ~3LL);
        bihOut.biSizeImage = static_cast<DWORD>(rowBytes * h);
    } else {
        bihOut.biSizeImage = static_cast<DWORD>((static_cast<int64_t>(w) * h * bihOut.biBitCount) >> 3);
    }
    pmt->SetSampleSize(bihOut.biSizeImage);

    if (iPosition & 1) {
        pmt->formattype = FORMAT_VideoInfo;
        auto* vih = reinterpret_cast<VIDEOINFOHEADER*>(pmt->AllocFormatBuffer(sizeof(VIDEOINFOHEADER)));
        std::memset(vih, 0, sizeof(VIDEOINFOHEADER));
        vih->bmiHeader = bihOut;
        vih->bmiHeader.biXPelsPerMeter = vih->bmiHeader.biWidth * ary;
        vih->bmiHeader.biYPelsPerMeter = vih->bmiHeader.biHeight * arx;
    } else {
        pmt->formattype = FORMAT_VideoInfo2;
        auto* vih = reinterpret_cast<VIDEOINFOHEADER2*>(pmt->AllocFormatBuffer(sizeof(VIDEOINFOHEADER2)));
        std::memset(vih, 0, sizeof(VIDEOINFOHEADER2));
        vih->bmiHeader = bihOut;
        vih->dwPictAspectRatioX = arx;
        vih->dwPictAspectRatioY = ary;
        if (IsVideoInterlaced())
            vih->dwInterlaceFlags = AMINTERLACE_IsInterlaced | AMINTERLACE_DisplayModeBobOrWeave;
    }

    auto* vihOut = reinterpret_cast<VIDEOINFOHEADER*>(pmt->Format());
    const auto* vihIn = reinterpret_cast<const VIDEOINFOHEADER*>(mtIn.Format());
    if (vihOut && vihIn) {
        vihOut->AvgTimePerFrame = vihIn->AvgTimePerFrame;
        vihOut->dwBitRate = vihIn->dwBitRate;
        vihOut->dwBitErrorRate = vihIn->dwBitErrorRate;
    }

    CorrectMediaType(pmt);

    vihOut = reinterpret_cast<VIDEOINFOHEADER*>(pmt->Format());
    if (vihOut && vihIn && vihIn->rcSource.right != 0 && vihIn->rcSource.bottom != 0) {
        vihOut->rcSource = vihIn->rcSource;
        vihOut->rcTarget = vihIn->rcTarget;
    } else if (vihOut) {
        vihOut->rcSource.right = vihOut->rcTarget.right = m_win;
        vihOut->rcSource.bottom = vihOut->rcTarget.bottom = m_hin;
    }

    if (vihOut) {
        if (realWidth != -1 && vihOut->rcSource.right > realWidth)
            vihOut->rcSource.right = realWidth;
        if (realHeight != -1 && vihOut->rcSource.bottom > realHeight)
            vihOut->rcSource.bottom = realHeight;
    }

    return S_OK;
}

HRESULT CBaseVideoFilter::SetMediaType(PIN_DIRECTION dir, const CMediaType* pmt)
{
    if (dir == PINDIR_INPUT) {
        m_w = m_h = m_arx = m_ary = 0;
        ExtractDim(pmt, m_w, m_h, m_arx, m_ary);
        m_win = m_w;
        m_hin = m_h;
        m_arxin = m_arx;
        m_aryin = m_ary;
        int realWidth = -1, realHeight = -1;
        GetOutputSize(m_w, m_h, m_arx, m_ary, realWidth, realHeight);

        DWORD a = m_arx, b = m_ary;
        while (a) {
            DWORD tmp = a;
            a = b % tmp;
            b = tmp;
        }
        if (b) {
            m_arx /= b;
            m_ary /= b;
        }
    } else if (dir == PINDIR_OUTPUT) {
        int wout = 0, hout = 0, arxout = 0, aryout = 0;
        ExtractDim(pmt, wout, hout, arxout, aryout);
        if (m_w == wout && m_h == hout && m_arx == arxout && m_ary == aryout) {
            m_wout = wout;
            m_hout = hout;
            m_arxout = arxout;
            m_aryout = aryout;
        }
    }

    return __super::SetMediaType(dir, pmt);
}

//
// CBaseVideoInputAllocator
//

CBaseVideoInputAllocator::CBaseVideoInputAllocator(HRESULT* phr)
    : CMemAllocator(NAME("CBaseVideoInputAllocator"), nullptr, phr)
{
    if (phr)
        *phr = S_OK;
}

void CBaseVideoInputAllocator::SetMediaType(const CMediaType& mt)
{
    m_mt = mt;
}

STDMETHODIMP CBaseVideoInputAllocator::GetBuffer(IMediaSample** ppBuffer, REFERENCE_TIME* pStartTime,
                                                 REFERENCE_TIME* pEndTime, DWORD dwFlags)
{
    if (!m_bCommitted)
        return VFW_E_NOT_COMMITTED;

    HRESULT hr = __super::GetBuffer(ppBuffer, pStartTime, pEndTime, dwFlags);
    if (SUCCEEDED(hr) && m_mt.majortype != GUID_NULL) {
        (*ppBuffer)->SetMediaType(&m_mt);
        m_mt.majortype = GUID_NULL;
    }
    return hr;
}

//
// CBaseVideoInputPin
//

CBaseVideoInputPin::CBaseVideoInputPin(LPCTSTR pObjectName, CBaseVideoFilter* pFilter, HRESULT* phr, LPCWSTR pName)
    : CTransformInputPin(pObjectName, pFilter, phr, pName)
{
}

CBaseVideoInputPin::~CBaseVideoInputPin() = default;

STDMETHODIMP CBaseVideoInputPin::GetAllocator(IMemAllocator** ppAllocator)
{
    CheckPointer(ppAllocator, E_POINTER);
    if (!m_pAllocator) {
        HRESULT hr = S_OK;
        auto* alloc = new (std::nothrow) CBaseVideoInputAllocator(&hr);
        if (!alloc)
            return E_OUTOFMEMORY;
        if (FAILED(hr)) {
            delete alloc;
            return hr;
        }
        m_pAllocator = alloc;
    }
    (*ppAllocator = m_pAllocator.Get())->AddRef();
    return S_OK;
}

STDMETHODIMP CBaseVideoInputPin::ReceiveConnection(IPin* pConnector, const AM_MEDIA_TYPE* pmt)
{
    CAutoLock cObjectLock(m_pLock);

    if (m_Connected) {
        CMediaType mt(*pmt);
        if (FAILED(CheckMediaType(&mt)))
            return VFW_E_TYPE_NOT_ACCEPTED;

        ALLOCATOR_PROPERTIES props, actual;
        ComPtr<IMemAllocator> pMemAllocator;
        if (FAILED(GetAllocator(&pMemAllocator))
            || FAILED(pMemAllocator->Decommit())
            || FAILED(pMemAllocator->GetProperties(&props)))
            return E_FAIL;

        BITMAPINFOHEADER bih;
        if (ExtractBIH(pmt, &bih) && bih.biSizeImage)
            props.cbBuffer = bih.biSizeImage;

        if (FAILED(pMemAllocator->SetProperties(&props, &actual))
            || FAILED(pMemAllocator->Commit())
            || props.cbBuffer != actual.cbBuffer)
            return E_FAIL;

        if (m_pAllocator)
            m_pAllocator->SetMediaType(mt);

        return SetMediaType(&mt);
    }

    return __super::ReceiveConnection(pConnector, pmt);
}

//
// CBaseVideoOutputPin
//

CBaseVideoOutputPin::CBaseVideoOutputPin(LPCTSTR pObjectName, CBaseVideoFilter* pFilter, HRESULT* phr, LPCWSTR pName)
    : CTransformOutputPin(pObjectName, pFilter, phr, pName)
{
}

HRESULT CBaseVideoOutputPin::CheckMediaType(const CMediaType* mtOut)
{
    if (IsConnected()) {
        HRESULT hr = static_cast<CBaseVideoFilter*>(m_pFilter)->CheckOutputType(*mtOut);
        if (FAILED(hr))
            return hr;
    }
    return __super::CheckMediaType(mtOut);
}
