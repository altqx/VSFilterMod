/*
 *	Copyright (C) 2003-2006 Gabest
 *	http://www.gabest.org
 *
 *  This Program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2, or (at your option)
 *  any later version.
 */

#include "MemSubPic.h"
#include "../dsutil/DSUtil.h"

#include <cstdlib>

#if defined(_M_IX86) || defined(_M_X64)
#include <emmintrin.h>
#define VSFM_DSHOW_SSE2 1
#endif

#define DEFINE_YUV_MATRIX(Kr,Kg,Kb) { \
    {   Kr            ,  Kg           ,   Kb            , 0}, \
    {  -Kr /((1-Kb)*2), -Kg/((1-Kb)*2),(1-Kb)/((1-Kb)*2), 0}, \
    {(1-Kr)/((1-Kr)*2), -Kg/((1-Kr)*2),  -Kb /((1-Kr)*2), 0}  \
}

#define DEFINE_YUV_MATRIX_INV(Kr,Kg,Kb) { \
    {   1,  0             ,  2*(1-Kr)      , 0}, \
    {   1, -2*(1-Kb)*Kb/Kg, -2*(1-Kr)*Kr/Kg, 0}, \
    {   1,  2*(1-Kb)      ,  0             , 0}  \
}

static const float MATRIX_BT_601[3][4]      = DEFINE_YUV_MATRIX(0.299f, 0.587f, 0.114f);
static const float MATRIX_BT_601_INV[3][4]  = DEFINE_YUV_MATRIX_INV(0.299f, 0.587f, 0.114f);
static const float MATRIX_BT_709[3][4]      = DEFINE_YUV_MATRIX(0.2126f, 0.7152f, 0.0722f);
static const float MATRIX_BT_709_INV[3][4]  = DEFINE_YUV_MATRIX_INV(0.2126f, 0.7152f, 0.0722f);
static const float MATRIX_BT_2020[3][4]     = DEFINE_YUV_MATRIX(0.2627f, 0.678f, 0.0593f);
static const float MATRIX_BT_2020_INV[3][4] = DEFINE_YUV_MATRIX_INV(0.2627f, 0.678f, 0.0593f);

static const int YUV_PC[3][4] = {
    {255,   0,   0,   0},
    {  0, 255,   0, 128},
    {  0,   0, 255, 128}
};
static const int YUV_TV[3][4] = {
    {219,   0,   0,  16},
    {  0, 224,   0, 128},
    {  0,   0, 224, 128}
};

static unsigned char Clip_base[256 * 3];
static unsigned char* const Clip = Clip_base + 256;

static int c2y_cyb, c2y_cyg, c2y_cyr, c2y_cu, c2y_cv;
static int y2c_cbu, y2c_cgu, y2c_cgv, y2c_crv;
int c2y_yb[256];
int c2y_yg[256];
int c2y_yr[256];
static int y2c_bu[256], y2c_gu[256], y2c_gv[256], y2c_rv[256];
static int cy_cy, cy_cy2;

static const float (*MATRIX)[4] = MATRIX_BT_601;
static const float (*MATRIX_INV)[4] = MATRIX_BT_601_INV;
static const int (*RANGE)[4] = YUV_TV;

static CCritSec s_csColorConv;
static int s_lastYCbCrMatrix = -1;
static int s_lastYCbCrRange = -1;

CCritSec& GetColorConvLock()
{
    return s_csColorConv;
}

void ColorConvInitOther(int inYCbCrMatrix, int inYCbCrRange)
{
    CAutoLock lock(&s_csColorConv);
    if (inYCbCrMatrix == s_lastYCbCrMatrix && inYCbCrRange == s_lastYCbCrRange)
        return;

    if (inYCbCrMatrix == YCbCrMatrix_BT709) {
        MATRIX = MATRIX_BT_709;
        MATRIX_INV = MATRIX_BT_709_INV;
    } else if (inYCbCrMatrix == YCbCrMatrix_BT2020) {
        MATRIX = MATRIX_BT_2020;
        MATRIX_INV = MATRIX_BT_2020_INV;
    } else {
        MATRIX = MATRIX_BT_601;
        MATRIX_INV = MATRIX_BT_601_INV;
    }

    RANGE = (inYCbCrRange == YCbCrRange_PC) ? YUV_PC : YUV_TV;

    cy_cy   = static_cast<int>(255.0 / RANGE[0][0] * 65536 + 0.5);
    cy_cy2  = static_cast<int>(255.0 / RANGE[0][0] * 32768 + 0.5);
    c2y_cyb = static_cast<int>(MATRIX[0][2] * RANGE[0][0] / 255 * 65536 + 0.5);
    c2y_cyg = static_cast<int>(MATRIX[0][1] * RANGE[0][0] / 255 * 65536 + 0.5);
    c2y_cyr = static_cast<int>(MATRIX[0][0] * RANGE[0][0] / 255 * 65536 + 0.5);
    c2y_cu  = static_cast<int>(1.0 / (MATRIX_INV[2][1] * 255 / RANGE[1][1]) * 1024 + 0.5);
    c2y_cv  = static_cast<int>(1.0 / (MATRIX_INV[0][2] * 255 / RANGE[2][2]) * 1024 + 0.5);

    y2c_cbu = static_cast<int>((MATRIX_INV[2][1] * 255 / RANGE[1][1]) * 65536 + 0.5);
    y2c_cgu = static_cast<int>(MATRIX_INV[2][1] * 255 / RANGE[1][1] * (MATRIX[0][2] / MATRIX[0][1]) * 65536 + 0.5);
    y2c_cgv = static_cast<int>(MATRIX_INV[0][2] * 255 / RANGE[2][2] * (MATRIX[0][0] / MATRIX[0][1]) * 65536 + 0.5);
    y2c_crv = static_cast<int>((MATRIX_INV[0][2] * 255 / RANGE[2][2]) * 65536 + 0.5);

    for (int i = 0; i < 256; i++) {
        Clip_base[i] = 0;
        Clip_base[i + 256] = static_cast<unsigned char>(i);
        Clip_base[i + 512] = 255;
    }

    for (int i = 0; i < 256; i++) {
        c2y_yb[i] = c2y_cyb * i;
        c2y_yg[i] = c2y_cyg * i;
        c2y_yr[i] = c2y_cyr * i;
        y2c_bu[i] = y2c_cbu * (i - 128);
        y2c_gu[i] = y2c_cgu * (i - 128);
        y2c_gv[i] = y2c_cgv * (i - 128);
        y2c_rv[i] = y2c_crv * (i - 128);
    }

    s_lastYCbCrMatrix = inYCbCrMatrix;
    s_lastYCbCrRange = inYCbCrRange;
}

void ColorConvInit()
{
    ColorConvInitOther(YCbCrMatrix_BT601, YCbCrRange_TV);
}

static inline BYTE ClampByte(int v)
{
    return static_cast<BYTE>(v < 0 ? 0 : (v > 255 ? 255 : v));
}

static inline WORD ClampWord(int v)
{
    return static_cast<WORD>(v < 0 ? 0 : (v > 65535 ? 65535 : v));
}

static inline BYTE BlendYuy2Channel(int d, int bias, int alpha, int c)
{
    int v = (static_cast<int>(static_cast<short>((d - bias) * (alpha >> 1)))) >> 7;
    v += c;
    return ClampByte(v);
}

//
// CMemSubPic
//

CMemSubPic::CMemSubPic(SubPicDesc& spd, int inYCbCrMatrix, int inYCbCrRange)
    : m_spd(spd)
    , m_eYCbCrMatrix(inYCbCrMatrix)
    , m_eYCbCrRange(inYCbCrRange)
{
    m_maxsize = {spd.w, spd.h};
    m_rcDirty = {0, 0, spd.w, spd.h};
}

CMemSubPic::~CMemSubPic()
{
    delete[] static_cast<BYTE*>(m_spd.bits);
    m_spd.bits = nullptr;
}

STDMETHODIMP_(void*) CMemSubPic::GetObject()
{
    return &m_spd;
}

STDMETHODIMP CMemSubPic::GetDesc(SubPicDesc& spd)
{
    spd.type = m_spd.type;
    spd.w = m_size.cx;
    spd.h = m_size.cy;
    spd.bpp = m_spd.bpp;
    spd.pitch = m_spd.pitch;
    spd.bits = m_spd.bits;
    spd.bitsU = m_spd.bitsU;
    spd.bitsV = m_spd.bitsV;
    spd.vidrect = m_vidrect;
    return S_OK;
}

STDMETHODIMP CMemSubPic::CopyTo(ISubPic* pSubPic)
{
    HRESULT hr = __super::CopyTo(pSubPic);
    if (FAILED(hr))
        return hr;

    SubPicDesc src, dst;
    if (FAILED(GetDesc(src)) || FAILED(pSubPic->GetDesc(dst)))
        return E_FAIL;

    const int w = vsfm_dshow::RectWidth(m_rcDirty);
    const int h = vsfm_dshow::RectHeight(m_rcDirty);
    if (w <= 0 || h <= 0)
        return S_OK;

    BYTE* s = static_cast<BYTE*>(src.bits) + src.pitch * m_rcDirty.top + m_rcDirty.left * 4;
    BYTE* d = static_cast<BYTE*>(dst.bits) + dst.pitch * m_rcDirty.top + m_rcDirty.left * 4;
    for (int j = 0; j < h; j++, s += src.pitch, d += dst.pitch)
        std::memcpy(d, s, static_cast<size_t>(w) * 4);

    return S_OK;
}

STDMETHODIMP CMemSubPic::ClearDirtyRect(DWORD color)
{
    if (vsfm_dshow::RectIsEmpty(m_rcDirty))
        return S_FALSE;

    const int w = vsfm_dshow::RectWidth(m_rcDirty);
    const int h = vsfm_dshow::RectHeight(m_rcDirty);
    BYTE* p = static_cast<BYTE*>(m_spd.bits) + m_spd.pitch * m_rcDirty.top + m_rcDirty.left * (m_spd.bpp >> 3);
    for (int j = 0; j < h; j++, p += m_spd.pitch)
        vsfm_dshow::memsetd(p, color, w * 4);

    m_rcDirty = {0, 0, 0, 0};
    return S_OK;
}

STDMETHODIMP CMemSubPic::Lock(SubPicDesc& spd)
{
    return GetDesc(spd);
}

STDMETHODIMP CMemSubPic::Unlock(RECT* pDirtyRect)
{
    m_rcDirty = pDirtyRect ? *pDirtyRect : vsfm_dshow::MakeRect(0, 0, m_spd.w, m_spd.h);
    if (m_rcDirty.left < 0) m_rcDirty.left = 0;
    if (m_rcDirty.top < 0) m_rcDirty.top = 0;
    if (m_rcDirty.right > m_spd.w) m_rcDirty.right = m_spd.w;
    if (m_rcDirty.bottom > m_spd.h) m_rcDirty.bottom = m_spd.h;
    if (vsfm_dshow::RectIsEmpty(m_rcDirty))
        return S_OK;

    CAutoLock colorConvLock(&s_csColorConv);

    const bool isSubsampledYuv =
        m_spd.type == MSP_YUY2 || m_spd.type == MSP_YV12 || m_spd.type == MSP_IYUV
        || m_spd.type == MSP_NV12 || m_spd.type == MSP_P010 || m_spd.type == MSP_P016;
    const bool is420 =
        m_spd.type == MSP_YV12 || m_spd.type == MSP_IYUV
        || m_spd.type == MSP_NV12 || m_spd.type == MSP_P010 || m_spd.type == MSP_P016;

    if (isSubsampledYuv || m_spd.type == MSP_AYUV) {
        ColorConvInitOther(m_eYCbCrMatrix, m_eYCbCrRange);
        if (isSubsampledYuv) {
            m_rcDirty.left &= ~1;
            m_rcDirty.right = (m_rcDirty.right + 1) & ~1;
            if (m_rcDirty.right > m_spd.w)
                m_rcDirty.right = m_spd.w & ~1;
            if (is420) {
                m_rcDirty.top &= ~1;
                m_rcDirty.bottom = (m_rcDirty.bottom + 1) & ~1;
                if (m_rcDirty.bottom > m_spd.h)
                    m_rcDirty.bottom = m_spd.h & ~1;
            }
        }
    }

    const int w = vsfm_dshow::RectWidth(m_rcDirty);
    const int h = vsfm_dshow::RectHeight(m_rcDirty);
    if (w <= 0 || h <= 0)
        return S_OK;

    BYTE* top = static_cast<BYTE*>(m_spd.bits) + m_spd.pitch * m_rcDirty.top + m_rcDirty.left * 4;
    BYTE* bottom = top + m_spd.pitch * h;

    if (m_spd.type == MSP_RGB16) {
        for (; top < bottom; top += m_spd.pitch) {
            DWORD* s = reinterpret_cast<DWORD*>(top);
            DWORD* e = s + w;
            for (; s < e; s++)
                *s = ((*s >> 3) & 0x1f000000) | ((*s >> 8) & 0xf800) | ((*s >> 5) & 0x07e0) | ((*s >> 3) & 0x001f);
        }
    } else if (m_spd.type == MSP_RGB15) {
        for (; top < bottom; top += m_spd.pitch) {
            DWORD* s = reinterpret_cast<DWORD*>(top);
            DWORD* e = s + w;
            for (; s < e; s++)
                *s = ((*s >> 3) & 0x1f000000) | ((*s >> 9) & 0x7c00) | ((*s >> 6) & 0x03e0) | ((*s >> 3) & 0x001f);
        }
    } else if (isSubsampledYuv) {
        for (; top < bottom; top += m_spd.pitch) {
            BYTE* s = top;
            BYTE* e = s + w * 4;
            for (; s < e; s += 8) {
                if ((s[3] + s[7]) < 0x1fe) {
                    s[1] = static_cast<BYTE>((c2y_yb[s[0]] + c2y_yg[s[1]] + c2y_yr[s[2]] + (RANGE[0][3] << 16) + 0x8000) >> 16);
                    s[5] = static_cast<BYTE>((c2y_yb[s[4]] + c2y_yg[s[5]] + c2y_yr[s[6]] + (RANGE[0][3] << 16) + 0x8000) >> 16);
                    int scaled_y = (s[1] + s[5] - RANGE[0][3] * 2) * cy_cy2;
                    s[0] = Clip[(((((s[0] + s[4]) << 15) - scaled_y) >> 10) * c2y_cu + (RANGE[1][3] << 16) + 0x8000) >> 16];
                    s[4] = Clip[(((((s[2] + s[6]) << 15) - scaled_y) >> 10) * c2y_cv + (RANGE[2][3] << 16) + 0x8000) >> 16];
                } else {
                    s[1] = s[5] = static_cast<BYTE>(RANGE[0][3]);
                    s[0] = static_cast<BYTE>(RANGE[1][3]);
                    s[4] = static_cast<BYTE>(RANGE[2][3]);
                }
            }
        }
    } else if (m_spd.type == MSP_AYUV) {
        for (; top < bottom; top += m_spd.pitch) {
            BYTE* s = top;
            BYTE* e = s + w * 4;
            for (; s < e; s += 4) {
                if (s[3] < 0xff) {
                    int y = (c2y_yb[s[0]] + c2y_yg[s[1]] + c2y_yr[s[2]] + (RANGE[0][3] << 16) + 0x8000) >> 16;
                    int scaled_y = (y - RANGE[0][3]) * cy_cy;
                    s[1] = Clip[((((s[0] << 16) - scaled_y) >> 10) * c2y_cu + (RANGE[1][3] << 16) + 0x8000) >> 16];
                    s[0] = Clip[((((s[2] << 16) - scaled_y) >> 10) * c2y_cv + (RANGE[2][3] << 16) + 0x8000) >> 16];
                    s[2] = static_cast<BYTE>(y);
                } else {
                    s[0] = static_cast<BYTE>(RANGE[2][3]);
                    s[1] = static_cast<BYTE>(RANGE[1][3]);
                    s[2] = static_cast<BYTE>(RANGE[0][3]);
                }
            }
        }
    }

    return S_OK;
}

STDMETHODIMP CMemSubPic::AlphaBlt(RECT* pSrc, RECT* pDst, SubPicDesc* pTarget)
{
    if (!pSrc || !pDst || !pTarget)
        return E_POINTER;

    const SubPicDesc& src = m_spd;
    SubPicDesc dst = *pTarget;
    if (src.type != dst.type)
        return E_INVALIDARG;

    RECT rs = *pSrc;
    RECT rd = *pDst;
    if (dst.h < 0) {
        dst.h = -dst.h;
        rd.bottom = dst.h - rd.bottom;
        rd.top = dst.h - rd.top;
    }

    const int w = vsfm_dshow::RectWidth(rs);
    const int h = vsfm_dshow::RectHeight(rs);
    if (w != vsfm_dshow::RectWidth(rd) || h != std::abs(vsfm_dshow::RectHeight(rd)))
        return E_INVALIDARG;
    if (w <= 0 || h <= 0)
        return S_OK;

    CAutoLock colorConvLock(&s_csColorConv);
    if (dst.type == MSP_YUY2 || dst.type == MSP_YV12 || dst.type == MSP_IYUV
        || dst.type == MSP_NV12 || dst.type == MSP_P010 || dst.type == MSP_P016
        || dst.type == MSP_AYUV) {
        ColorConvInitOther(m_eYCbCrMatrix, m_eYCbCrRange);
    }

    BYTE* s = static_cast<BYTE*>(src.bits) + src.pitch * rs.top + rs.left * 4;
    BYTE* d = static_cast<BYTE*>(dst.bits) + dst.pitch * rd.top + ((rd.left * dst.bpp) >> 3);

    if (rd.top > rd.bottom) {
        if (dst.type == MSP_RGB32 || dst.type == MSP_RGB24
            || dst.type == MSP_RGB16 || dst.type == MSP_RGB15
            || dst.type == MSP_YUY2 || dst.type == MSP_AYUV
            || dst.type == MSP_P010 || dst.type == MSP_P016) {
            d = static_cast<BYTE*>(dst.bits) + dst.pitch * (rd.top - 1) + ((rd.left * dst.bpp) >> 3);
        } else if (dst.type == MSP_YV12 || dst.type == MSP_IYUV || dst.type == MSP_NV12) {
            d = static_cast<BYTE*>(dst.bits) + dst.pitch * (rd.top - 1) + ((rd.left * 8) >> 3);
        } else {
            return E_NOTIMPL;
        }
        dst.pitch = -dst.pitch;
    }

    for (int j = 0; j < h; j++, s += src.pitch, d += dst.pitch) {
        if (dst.type == MSP_RGBA) {
            const BYTE* s2 = s;
            const BYTE* s2end = s2 + w * 4;
            DWORD* d2 = reinterpret_cast<DWORD*>(d);
            for (; s2 < s2end; s2 += 4, d2++) {
                if (s2[3] < 0xff) {
                    const DWORD sp = *reinterpret_cast<const DWORD*>(s2);
                    const DWORD bd = 0x00000100 - static_cast<DWORD>(s2[3]);
                    const DWORD B = ((sp & 0x000000ff) << 8) / bd;
                    const DWORD V = ((sp & 0x0000ff00) / bd) << 8;
                    const DWORD R = (((sp & 0x00ff0000) >> 8) / bd) << 16;
                    *d2 = B | V | R | ((0xff000000 - (sp & 0xff000000)) & 0xff000000);
                }
            }
        } else if (dst.type == MSP_RGB32 || dst.type == MSP_AYUV) {
            const BYTE* s2 = s;
            const BYTE* s2end = s2 + w * 4;
            DWORD* d2 = reinterpret_cast<DWORD*>(d);
            for (; s2 < s2end; s2 += 4, d2++) {
                if (s2[3] < 0xff) {
                    const DWORD sp = *reinterpret_cast<const DWORD*>(s2);
                    *d2 = ((((*d2 & 0x00ff00ff) * s2[3]) >> 8) + (sp & 0x00ff00ff) & 0x00ff00ff)
                        | ((((*d2 & 0x0000ff00) * s2[3]) >> 8) + (sp & 0x0000ff00) & 0x0000ff00);
                }
            }
        } else if (dst.type == MSP_RGB24) {
            const BYTE* s2 = s;
            const BYTE* s2end = s2 + w * 4;
            BYTE* d2 = d;
            for (; s2 < s2end; s2 += 4, d2 += 3) {
                if (s2[3] < 0xff) {
                    d2[0] = static_cast<BYTE>(((d2[0] * s2[3]) >> 8) + s2[0]);
                    d2[1] = static_cast<BYTE>(((d2[1] * s2[3]) >> 8) + s2[1]);
                    d2[2] = static_cast<BYTE>(((d2[2] * s2[3]) >> 8) + s2[2]);
                }
            }
        } else if (dst.type == MSP_RGB16) {
            const BYTE* s2 = s;
            const BYTE* s2end = s2 + w * 4;
            WORD* d2 = reinterpret_cast<WORD*>(d);
            for (; s2 < s2end; s2 += 4, d2++) {
                if (s2[3] < 0x1f) {
                    const DWORD sp = *reinterpret_cast<const DWORD*>(s2);
                    *d2 = static_cast<WORD>(
                        (((((*d2 & 0xf81f) * s2[3]) >> 5) + (sp & 0xf81f)) & 0xf81f)
                        | (((((*d2 & 0x07e0) * s2[3]) >> 5) + (sp & 0x07e0)) & 0x07e0));
                }
            }
        } else if (dst.type == MSP_RGB15) {
            const BYTE* s2 = s;
            const BYTE* s2end = s2 + w * 4;
            WORD* d2 = reinterpret_cast<WORD*>(d);
            for (; s2 < s2end; s2 += 4, d2++) {
                if (s2[3] < 0x1f) {
                    const DWORD sp = *reinterpret_cast<const DWORD*>(s2);
                    *d2 = static_cast<WORD>(
                        (((((*d2 & 0x7c1f) * s2[3]) >> 5) + (sp & 0x7c1f)) & 0x7c1f)
                        | (((((*d2 & 0x03e0) * s2[3]) >> 5) + (sp & 0x03e0)) & 0x03e0));
                }
            }
        } else if (dst.type == MSP_YUY2) {
            DWORD* d2 = reinterpret_cast<DWORD*>(d);
            const BYTE* s2 = s;
            const BYTE* s2end = s2 + w * 4;
            for (; s2 < s2end; s2 += 8, d2++) {
                unsigned int ia = (s2[3] + s2[7]) >> 1;
                if (ia >= 0xff)
                    continue;
#if defined(VSFM_DSHOW_SSE2)
                unsigned int c = (static_cast<unsigned>(s2[4]) << 24)
                               | (static_cast<unsigned>(s2[5]) << 16)
                               | (static_cast<unsigned>(s2[0]) << 8)
                               | s2[1];
                unsigned int a4 = (ia << 24) | (static_cast<unsigned>(s2[7]) << 16) | (ia << 8) | s2[3];
                __m128i mm_zero = _mm_setzero_si128();
                __m128i mm_8181 = _mm_set_epi32(0, 0, 0x00800010, 0x00800010);
                __m128i mm_c = _mm_unpacklo_epi8(_mm_cvtsi32_si128(static_cast<int>(c)), mm_zero);
                __m128i mm_d = _mm_unpacklo_epi8(_mm_cvtsi32_si128(static_cast<int>(*d2)), mm_zero);
                __m128i mm_a = _mm_unpacklo_epi8(_mm_cvtsi32_si128(static_cast<int>(a4)), mm_zero);
                mm_a = _mm_srli_epi16(mm_a, 1);
                mm_d = _mm_sub_epi16(mm_d, mm_8181);
                mm_d = _mm_mullo_epi16(mm_d, mm_a);
                mm_d = _mm_srai_epi16(mm_d, 7);
                mm_d = _mm_adds_epi16(mm_d, mm_c);
                mm_d = _mm_packus_epi16(mm_d, mm_d);
                *d2 = static_cast<DWORD>(_mm_cvtsi128_si32(mm_d));
#else
                const DWORD dv = *d2;
                const BYTE y1 = BlendYuy2Channel(static_cast<int>(dv & 0xff), 0x10, s2[3], s2[1]);
                const BYTE uu = BlendYuy2Channel(static_cast<int>((dv >> 8) & 0xff), 0x80, static_cast<int>(ia), s2[0]);
                const BYTE y2 = BlendYuy2Channel(static_cast<int>((dv >> 16) & 0xff), 0x10, s2[7], s2[5]);
                const BYTE vv = BlendYuy2Channel(static_cast<int>((dv >> 24) & 0xff), 0x80, static_cast<int>(ia), s2[4]);
                *d2 = static_cast<DWORD>(y1) | (static_cast<DWORD>(uu) << 8)
                    | (static_cast<DWORD>(y2) << 16) | (static_cast<DWORD>(vv) << 24);
#endif
            }
        } else if (dst.type == MSP_YV12 || dst.type == MSP_IYUV || dst.type == MSP_NV12) {
            const BYTE* s2 = s;
            const BYTE* s2end = s2 + w * 4;
            BYTE* d2 = d;
            for (; s2 < s2end; s2 += 4, d2++) {
                if (s2[3] < 0xff)
                    d2[0] = ClampByte((((static_cast<int>(d2[0]) - RANGE[0][3]) * s2[3]) >> 8) + s2[1]);
            }
        } else if (dst.type == MSP_P010 || dst.type == MSP_P016) {
            const BYTE* s2 = s;
            const BYTE* s2end = s2 + w * 4;
            WORD* d2 = reinterpret_cast<WORD*>(d);
            const int bias16 = RANGE[0][3] << 8;
            const WORD mask = (dst.type == MSP_P010) ? 0xFFC0 : 0xFFFF;
            for (; s2 < s2end; s2 += 4, d2++) {
                if (s2[3] < 0xff) {
                    const int blended = (((static_cast<int>(d2[0]) - bias16) * static_cast<int>(s2[3])) >> 8)
                                      + (static_cast<int>(s2[1]) << 8);
                    d2[0] = static_cast<WORD>(ClampWord(blended) & mask);
                }
            }
        } else {
            return E_NOTIMPL;
        }
    }

    dst.pitch = std::abs(dst.pitch);

    if (dst.type == MSP_YV12 || dst.type == MSP_IYUV) {
        int h2 = h / 2;
        if (!dst.pitchUV)
            dst.pitchUV = dst.pitch / 2;

        BYTE* ss[2];
        ss[0] = static_cast<BYTE*>(src.bits) + src.pitch * rs.top + rs.left * 4;
        ss[1] = ss[0] + 4;

        if (!dst.bitsU || !dst.bitsV) {
            dst.bitsU = static_cast<BYTE*>(dst.bits) + dst.pitch * dst.h;
            dst.bitsV = dst.bitsU + dst.pitchUV * dst.h / 2;
            if (dst.type == MSP_YV12)
                std::swap(dst.bitsU, dst.bitsV);
        }

        BYTE* dd[2];
        dd[0] = dst.bitsU + dst.pitchUV * (rd.top / 2) + rd.left / 2;
        dd[1] = dst.bitsV + dst.pitchUV * (rd.top / 2) + rd.left / 2;
        if (rd.top > rd.bottom) {
            dd[0] = dst.bitsU + dst.pitchUV * (rd.top / 2 - 1) + rd.left / 2;
            dd[1] = dst.bitsV + dst.pitchUV * (rd.top / 2 - 1) + rd.left / 2;
            dst.pitchUV = -dst.pitchUV;
        }

        for (int i = 0; i < 2; i++) {
            s = ss[i];
            d = dd[i];
            BYTE* is = ss[1 - i];
            for (int j = 0; j < h2; j++, s += src.pitch * 2, d += dst.pitchUV, is += src.pitch * 2) {
                const BYTE* s2 = s;
                const BYTE* s2end = s2 + w * 4;
                BYTE* d2 = d;
                const BYTE* is2 = is;
                for (; s2 < s2end; s2 += 8, d2++, is2 += 8) {
                    unsigned int ia = (s2[3] + s2[3 + src.pitch] + is2[3] + is2[3 + src.pitch]) >> 2;
                    if (ia < 0xff)
                        *d2 = ClampByte((((static_cast<int>(*d2) - RANGE[i + 1][3]) * static_cast<int>(ia)) >> 8)
                                        + ((s2[0] + s2[src.pitch]) >> 1));
                }
            }
        }
    } else if (dst.type == MSP_NV12) {
        int h2 = h / 2;
        BYTE* ss[2];
        ss[0] = static_cast<BYTE*>(src.bits) + src.pitch * rs.top + rs.left * 4;
        ss[1] = ss[0] + 4;

        if (!dst.bitsU)
            dst.bitsU = static_cast<BYTE*>(dst.bits) + dst.pitch * dst.h;

        BYTE* dd[2];
        dd[0] = dst.bitsU + dst.pitch * (rd.top / 2) + rd.left;
        if (rd.top > rd.bottom) {
            dd[0] = dst.bitsU + dst.pitch * (rd.top / 2 - 1) + rd.left;
            dst.pitch = -dst.pitch;
        }
        dd[1] = dd[0] + 1;

        for (int i = 0; i < 2; i++) {
            s = ss[i];
            d = dd[i];
            BYTE* is = ss[1 - i];
            for (int j = 0; j < h2; j++, s += src.pitch * 2, d += dst.pitch, is += src.pitch * 2) {
                const BYTE* s2 = s;
                const BYTE* s2end = s2 + w * 4;
                BYTE* d2 = d;
                const BYTE* is2 = is;
                for (; s2 < s2end; s2 += 8, d2 += 2, is2 += 8) {
                    unsigned int ia = (s2[3] + s2[3 + src.pitch] + is2[3] + is2[3 + src.pitch]) >> 2;
                    if (ia < 0xff)
                        *d2 = ClampByte((((static_cast<int>(*d2) - RANGE[i + 1][3]) * static_cast<int>(ia)) >> 8)
                                        + ((s2[0] + s2[src.pitch]) >> 1));
                }
            }
        }
    } else if (dst.type == MSP_P010 || dst.type == MSP_P016) {
        int h2 = h / 2;
        BYTE* ss[2];
        ss[0] = static_cast<BYTE*>(src.bits) + src.pitch * rs.top + rs.left * 4;
        ss[1] = ss[0] + 4;

        if (!dst.bitsU)
            dst.bitsU = static_cast<BYTE*>(dst.bits) + dst.pitch * dst.h;

        BYTE* dd[2];
        dd[0] = dst.bitsU + dst.pitch * (rd.top / 2) + rd.left * 2;
        if (rd.top > rd.bottom) {
            dd[0] = dst.bitsU + dst.pitch * (rd.top / 2 - 1) + rd.left * 2;
            dst.pitch = -dst.pitch;
        }
        dd[1] = dd[0] + 2;

        const WORD mask = (dst.type == MSP_P010) ? 0xFFC0 : 0xFFFF;
        for (int i = 0; i < 2; i++) {
            s = ss[i];
            d = dd[i];
            BYTE* is = ss[1 - i];
            const int bias16 = RANGE[i + 1][3] << 8;
            for (int j = 0; j < h2; j++, s += src.pitch * 2, d += dst.pitch, is += src.pitch * 2) {
                const BYTE* s2 = s;
                const BYTE* s2end = s2 + w * 4;
                WORD* d2 = reinterpret_cast<WORD*>(d);
                const BYTE* is2 = is;
                for (; s2 < s2end; s2 += 8, d2 += 2, is2 += 8) {
                    unsigned int ia = (s2[3] + s2[3 + src.pitch] + is2[3] + is2[3 + src.pitch]) >> 2;
                    if (ia < 0xff) {
                        const int sub16 = (static_cast<int>(s2[0]) + static_cast<int>(s2[src.pitch])) << 7;
                        const int blended = (((static_cast<int>(d2[0]) - bias16) * static_cast<int>(ia)) >> 8) + sub16;
                        d2[0] = static_cast<WORD>(ClampWord(blended) & mask);
                    }
                }
            }
        }
    }

    return S_OK;
}

//
// CMemSubPicAllocator
//

CMemSubPicAllocator::CMemSubPicAllocator(int type, SIZE maxsize, int inYCbCrMatrix, int inYCbCrRange)
    : ISubPicAllocatorImpl(maxsize, false, false)
    , m_type(type)
    , m_maxsize(maxsize)
    , m_eYCbCrMatrix(inYCbCrMatrix)
    , m_eYCbCrRange(inYCbCrRange)
{
}

bool CMemSubPicAllocator::Alloc(bool fStatic, ISubPic** ppSubPic)
{
    if (!ppSubPic)
        return false;
    *ppSubPic = nullptr;

    SubPicDesc spd;
    spd.w = m_maxsize.cx;
    spd.h = m_maxsize.cy;
    spd.bpp = 32;
    spd.pitch = (spd.w * spd.bpp) >> 3;
    spd.type = m_type;
    spd.bits = new (std::nothrow) BYTE[static_cast<size_t>(spd.pitch) * spd.h];
    if (!spd.bits)
        return false;

    *ppSubPic = new (std::nothrow) CMemSubPic(spd, m_eYCbCrMatrix, m_eYCbCrRange);
    if (!*ppSubPic) {
        delete[] static_cast<BYTE*>(spd.bits);
        return false;
    }

    (*ppSubPic)->AddRef();
    return true;
}
