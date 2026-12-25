/*
 *	Copyright (C) 2003-2006 Gabest
 *	http://www.gabest.org
 *
 *  Portable C++ frame copy, 2x scaler, and OSD overlay for CDirectVobSubFilter
 *  (zero inline assembly; builds cleanly on x86, x64, and ARM64).
 *
 *  This Program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2, or (at your option)
 *  any later version.
 */

#include "DirectVobSubFilter.h"
#include "dsutil/DSUtil.h"

#include <cmath>
#include <cstdio>

using namespace vsfm_dshow;

namespace {

void AvgLines16(BYTE* dst, int h, int pitch, int width)
{
    if (h <= 1)
        return;

    BYTE* end = dst + (h - 2) * pitch;
    for (BYTE* top = dst; top < end; top += pitch * 2) {
        const WORD* row0 = reinterpret_cast<const WORD*>(top);
        WORD* row1 = reinterpret_cast<WORD*>(top + pitch);
        const WORD* row2 = reinterpret_cast<const WORD*>(top + pitch * 2);
        for (int x = 0; x < width; x++)
            row1[x] = static_cast<WORD>((static_cast<unsigned>(row0[x]) + row2[x] + 1) >> 1);
    }

    if (!(h & 1) && h >= 2)
        std::memcpy(dst + (h - 1) * pitch, dst + (h - 2) * pitch, static_cast<size_t>(width) * sizeof(WORD));
}

void BltLineRGB32(DWORD* d, const BYTE* sub, int w, const GUID& subtype)
{
    if (subtype == MEDIASUBTYPE_YV12 || subtype == vsfm_guid::MEDIASUBTYPE_I420
        || subtype == MEDIASUBTYPE_IYUV || subtype == vsfm_guid::MEDIASUBTYPE_NV12) {
        BYTE* db = reinterpret_cast<BYTE*>(d);
        BYTE* dbtend = db + w;
        for (; db < dbtend; sub += 4, db++) {
            if (sub[3] < 0xff)
                *db = static_cast<BYTE>((c2y_yb[sub[0]] + c2y_yg[sub[1]] + c2y_yr[sub[2]] + 0x108000) >> 16);
        }
    } else if (subtype == vsfm_guid::MEDIASUBTYPE_P010 || subtype == vsfm_guid::MEDIASUBTYPE_P016) {
        WORD* ds = reinterpret_cast<WORD*>(d);
        WORD* dstend = ds + w;
        for (; ds < dstend; sub += 4, ds++) {
            if (sub[3] < 0xff) {
                int y = (c2y_yb[sub[0]] + c2y_yg[sub[1]] + c2y_yr[sub[2]] + 0x108000) >> 16;
                *ds = static_cast<WORD>(y << 8);
            }
        }
    } else if (subtype == MEDIASUBTYPE_YUY2) {
        WORD* ds = reinterpret_cast<WORD*>(d);
        WORD* dstend = ds + w;
        for (; ds < dstend; sub += 4, ds++) {
            if (sub[3] < 0xff) {
                int y = (c2y_yb[sub[0]] + c2y_yg[sub[1]] + c2y_yr[sub[2]] + 0x108000) >> 16;
                *ds = static_cast<WORD>(0x8000 | y);
            }
        }
    } else if (subtype == MEDIASUBTYPE_RGB555) {
        WORD* ds = reinterpret_cast<WORD*>(d);
        WORD* dstend = ds + w;
        for (; ds < dstend; sub += 4, ds++) {
            if (sub[3] < 0xff) {
                DWORD p = *reinterpret_cast<const DWORD*>(sub);
                *ds = static_cast<WORD>(((p >> 9) & 0x7c00) | ((p >> 6) & 0x03e0) | ((p >> 3) & 0x001f));
            }
        }
    } else if (subtype == MEDIASUBTYPE_RGB565) {
        WORD* ds = reinterpret_cast<WORD*>(d);
        WORD* dstend = ds + w;
        for (; ds < dstend; sub += 4, ds++) {
            if (sub[3] < 0xff) {
                DWORD p = *reinterpret_cast<const DWORD*>(sub);
                *ds = static_cast<WORD>(((p >> 8) & 0xf800) | ((p >> 5) & 0x07e0) | ((p >> 3) & 0x001f));
            }
        }
    } else if (subtype == MEDIASUBTYPE_RGB24) {
        BYTE* dt = reinterpret_cast<BYTE*>(d);
        BYTE* dstend = dt + w * 3;
        for (; dt < dstend; sub += 4, dt += 3) {
            if (sub[3] < 0xff) {
                dt[0] = sub[0];
                dt[1] = sub[1];
                dt[2] = sub[2];
            }
        }
    } else if (subtype == MEDIASUBTYPE_RGB32 || subtype == MEDIASUBTYPE_ARGB32) {
        DWORD* dstend = d + w;
        for (; d < dstend; sub += 4, d++) {
            if (sub[3] < 0xff)
                *d = *reinterpret_cast<const DWORD*>(sub) & 0xffffff;
        }
    }
}

void Scale2x(const GUID& subtype, BYTE* d, int dpitch, const BYTE* s, int spitch,
             int w, int h, bool fInterleavedChroma)
{
    if (w <= 0 || h <= 0)
        return;

    if (subtype == MEDIASUBTYPE_YV12 || subtype == vsfm_guid::MEDIASUBTYPE_I420 || subtype == MEDIASUBTYPE_IYUV) {
        for (int y = 0; y < h; y++) {
            const BYTE* s1 = s + y * spitch;
            BYTE* d1 = d + y * 2 * dpitch;
            for (int x = 0; x + 1 < w; x++, s1++, d1 += 2) {
                d1[0] = s1[0];
                d1[1] = static_cast<BYTE>((s1[0] + s1[1]) >> 1);
            }
            d1[0] = d1[1] = s1[0];
        }
        AvgLines8(d, static_cast<DWORD>(h * 2), static_cast<DWORD>(dpitch), static_cast<DWORD>(w * 2));
    } else if (subtype == vsfm_guid::MEDIASUBTYPE_NV12) {
        for (int y = 0; y < h; y++) {
            const BYTE* s1 = s + y * spitch;
            BYTE* d1 = d + y * 2 * dpitch;
            if (fInterleavedChroma) {
                const int pairs = w / 2;
                for (int x = 0; x + 1 < pairs; x++, s1 += 2, d1 += 4) {
                    d1[0] = s1[0];
                    d1[1] = s1[1];
                    d1[2] = static_cast<BYTE>((s1[0] + s1[2]) >> 1);
                    d1[3] = static_cast<BYTE>((s1[1] + s1[3]) >> 1);
                }
                if (pairs > 0) {
                    d1[0] = d1[2] = s1[0];
                    d1[1] = d1[3] = s1[1];
                }
            } else {
                for (int x = 0; x + 1 < w; x++, s1++, d1 += 2) {
                    d1[0] = s1[0];
                    d1[1] = static_cast<BYTE>((s1[0] + s1[1]) >> 1);
                }
                d1[0] = d1[1] = s1[0];
            }
        }
        AvgLines8(d, static_cast<DWORD>(h * 2), static_cast<DWORD>(dpitch), static_cast<DWORD>(w * 2));
    } else if (subtype == vsfm_guid::MEDIASUBTYPE_P010 || subtype == vsfm_guid::MEDIASUBTYPE_P016) {
        for (int y = 0; y < h; y++) {
            const BYTE* s1 = s + y * spitch;
            BYTE* d1 = d + y * 2 * dpitch;
            if (fInterleavedChroma) {
                const int pairs = w / 2;
                for (int x = 0; x + 1 < pairs; x++, s1 += 4, d1 += 8) {
                    const WORD* src = reinterpret_cast<const WORD*>(s1);
                    WORD* dst = reinterpret_cast<WORD*>(d1);
                    dst[0] = src[0];
                    dst[1] = src[1];
                    dst[2] = static_cast<WORD>((static_cast<unsigned>(src[0]) + src[2]) >> 1);
                    dst[3] = static_cast<WORD>((static_cast<unsigned>(src[1]) + src[3]) >> 1);
                }
                if (pairs > 0) {
                    const WORD* src = reinterpret_cast<const WORD*>(s1);
                    WORD* dst = reinterpret_cast<WORD*>(d1);
                    dst[0] = dst[2] = src[0];
                    dst[1] = dst[3] = src[1];
                }
            } else {
                for (int x = 0; x + 1 < w; x++, s1 += 2, d1 += 4) {
                    const WORD* src = reinterpret_cast<const WORD*>(s1);
                    WORD* dst = reinterpret_cast<WORD*>(d1);
                    dst[0] = src[0];
                    dst[1] = static_cast<WORD>((static_cast<unsigned>(src[0]) + src[1]) >> 1);
                }
                const WORD* src = reinterpret_cast<const WORD*>(s1);
                WORD* dst = reinterpret_cast<WORD*>(d1);
                dst[0] = dst[1] = src[0];
            }
        }
        AvgLines16(d, h * 2, dpitch, w * 2);
    } else if (subtype == MEDIASUBTYPE_YUY2) {
        for (int y = 0; y < h; y++) {
            const BYTE* s1 = s + y * spitch;
            BYTE* d1 = d + y * 2 * dpitch;
            const int pairs = w >> 1;
            for (int x = 0; x + 1 < pairs; x++, s1 += 4, d1 += 8) {
                d1[0] = s1[0];
                d1[1] = s1[1];
                d1[2] = static_cast<BYTE>((s1[0] + s1[2]) >> 1);
                d1[3] = s1[3];
                d1[4] = s1[2];
                d1[5] = static_cast<BYTE>((s1[1] + s1[5]) >> 1);
                d1[6] = static_cast<BYTE>((s1[2] + s1[4]) >> 1);
                d1[7] = static_cast<BYTE>((s1[3] + s1[7]) >> 1);
            }
            if (pairs > 0) {
                d1[0] = s1[0];
                d1[1] = s1[1];
                d1[2] = static_cast<BYTE>((s1[0] + s1[2]) >> 1);
                d1[3] = s1[3];
                d1[4] = s1[2];
                d1[5] = s1[1];
                d1[6] = s1[2];
                d1[7] = s1[3];
            }
        }
        AvgLines8(d, static_cast<DWORD>(h * 2), static_cast<DWORD>(dpitch), static_cast<DWORD>((w >> 1) * 8));
    } else if (subtype == MEDIASUBTYPE_RGB555) {
        for (int y = 0; y < h; y++) {
            const WORD* s1 = reinterpret_cast<const WORD*>(s + y * spitch);
            WORD* d1 = reinterpret_cast<WORD*>(d + y * 2 * dpitch);
            for (int x = 0; x + 1 < w; x++, s1++, d1 += 2) {
                d1[0] = s1[0];
                d1[1] = static_cast<WORD>(
                    ((((s1[0] & 0x7c00) + (s1[1] & 0x7c00)) >> 1) & 0x7c00)
                    | ((((s1[0] & 0x03e0) + (s1[1] & 0x03e0)) >> 1) & 0x03e0)
                    | ((((s1[0] & 0x001f) + (s1[1] & 0x001f)) >> 1) & 0x001f));
            }
            d1[0] = d1[1] = s1[0];
        }
        AvgLines555(d, static_cast<DWORD>(h * 2), static_cast<DWORD>(dpitch), static_cast<DWORD>(w * 4));
    } else if (subtype == MEDIASUBTYPE_RGB565) {
        for (int y = 0; y < h; y++) {
            const WORD* s1 = reinterpret_cast<const WORD*>(s + y * spitch);
            WORD* d1 = reinterpret_cast<WORD*>(d + y * 2 * dpitch);
            for (int x = 0; x + 1 < w; x++, s1++, d1 += 2) {
                d1[0] = s1[0];
                d1[1] = static_cast<WORD>(
                    ((((s1[0] & 0xf800) + (s1[1] & 0xf800)) >> 1) & 0xf800)
                    | ((((s1[0] & 0x07e0) + (s1[1] & 0x07e0)) >> 1) & 0x07e0)
                    | ((((s1[0] & 0x001f) + (s1[1] & 0x001f)) >> 1) & 0x001f));
            }
            d1[0] = d1[1] = s1[0];
        }
        AvgLines565(d, static_cast<DWORD>(h * 2), static_cast<DWORD>(dpitch), static_cast<DWORD>(w * 4));
    } else if (subtype == MEDIASUBTYPE_RGB24) {
        for (int y = 0; y < h; y++) {
            const BYTE* s1 = s + y * spitch;
            BYTE* d1 = d + y * 2 * dpitch;
            for (int x = 0; x + 1 < w; x++, s1 += 3, d1 += 6) {
                d1[0] = s1[0]; d1[1] = s1[1]; d1[2] = s1[2];
                d1[3] = static_cast<BYTE>((s1[0] + s1[3]) >> 1);
                d1[4] = static_cast<BYTE>((s1[1] + s1[4]) >> 1);
                d1[5] = static_cast<BYTE>((s1[2] + s1[5]) >> 1);
            }
            d1[0] = d1[3] = s1[0];
            d1[1] = d1[4] = s1[1];
            d1[2] = d1[5] = s1[2];
        }
        AvgLines8(d, static_cast<DWORD>(h * 2), static_cast<DWORD>(dpitch), static_cast<DWORD>(w * 6));
    } else if (subtype == MEDIASUBTYPE_RGB32 || subtype == MEDIASUBTYPE_ARGB32) {
        for (int y = 0; y < h; y++) {
            const BYTE* s1 = s + y * spitch;
            BYTE* d1 = d + y * 2 * dpitch;
            for (int x = 0; x + 1 < w; x++, s1 += 4, d1 += 8) {
                d1[0] = s1[0]; d1[1] = s1[1]; d1[2] = s1[2]; d1[3] = s1[3];
                d1[4] = static_cast<BYTE>((s1[0] + s1[4]) >> 1);
                d1[5] = static_cast<BYTE>((s1[1] + s1[5]) >> 1);
                d1[6] = static_cast<BYTE>((s1[2] + s1[6]) >> 1);
                d1[7] = static_cast<BYTE>((s1[3] + s1[7]) >> 1);
            }
            std::memcpy(d1, s1, 4);
            std::memcpy(d1 + 4, s1, 4);
        }
        AvgLines8(d, static_cast<DWORD>(h * 2), static_cast<DWORD>(dpitch), static_cast<DWORD>(w * 8));
    }
}

} // namespace

HRESULT CDirectVobSubFilter::Copy(BYTE* pSub, BYTE* pIn, SIZE sub, SIZE in, int bpp,
                                  const GUID& subtype, DWORD black, bool fInterleavedChroma)
{
    int wIn = in.cx, hIn = in.cy;
    const int wSub = sub.cx, hSub = sub.cy;
    if (wIn <= 0 || hIn <= 0 || wSub <= 0 || hSub <= 0)
        return NOERROR;

    const bool isRgb = (subtype == MEDIASUBTYPE_RGB32 || subtype == MEDIASUBTYPE_ARGB32
                        || subtype == MEDIASUBTYPE_RGB24 || subtype == MEDIASUBTYPE_RGB565
                        || subtype == MEDIASUBTYPE_RGB555);
    const int pitchIn = isRgb ? ((((wIn * bpp) >> 3) + 3) & ~3) : ((wIn * bpp) >> 3);
    const int pitchSub = isRgb ? ((((wSub * bpp) >> 3) + 3) & ~3) : ((wSub * bpp) >> 3);
    const bool fScale2x = (wIn * 2 <= wSub);

    if (fScale2x) {
        wIn <<= 1;
        hIn <<= 1;
    }

    int srcLeftPx = 0;
    int copyW = wIn;
    if (wIn > wSub) {
        srcLeftPx = ((wIn - wSub) >> 1) & ~1;
        copyW = wSub;
    }

    const int left = (wSub > copyW) ? (((wSub - copyW) >> 1) & ~1) : 0;
    const int dpLeft = (left * bpp) >> 3;
    const int dpMid = (copyW * bpp) >> 3;
    const int dpRight = pitchSub - dpLeft - dpMid;
    const int spLeft = (srcLeftPx * bpp) >> 3;

    int i = 0;
    int j = (hSub - hIn) >> 1;
    for (; i < j; i++, pSub += pitchSub)
        memsetd(pSub, black, pitchSub);

    j += hIn;
    if (hIn > hSub)
        pIn += pitchIn * ((hIn - hSub) >> (fScale2x ? 2 : 1));

    const int k = (std::min)(j, hSub);
    if (fScale2x) {
        const int scaledRows = ((k - i) >> 1) * 2;
        Scale2x(subtype, pSub + dpLeft, pitchSub, pIn, pitchIn, in.cx, scaledRows >> 1, fInterleavedChroma);
        for (int r = 0; r < scaledRows; r++, i++, pSub += pitchSub) {
            memsetd(pSub, black, dpLeft);
            memsetd(pSub + dpLeft + dpMid, black, dpRight);
        }
    } else {
        for (; i < k; i++, pIn += pitchIn, pSub += pitchSub) {
            memsetd(pSub, black, dpLeft);
            std::memcpy(pSub + dpLeft, pIn + spLeft, static_cast<size_t>(dpMid));
            memsetd(pSub + dpLeft + dpMid, black, dpRight);
        }
    }

    for (; i < hSub; i++, pSub += pitchSub)
        memsetd(pSub, black, pitchSub);

    return NOERROR;
}

void CDirectVobSubFilter::PrintMessages(BYTE* pOut)
{
    bool showOsd = false, mediaFpsEnabled = false;
    double mediaFps = 25.0;
    {
        CAutoLock propsLock(&m_propsLock);
        showOsd = m_fOSD;
        mediaFpsEnabled = m_fMediaFPSEnabled;
        mediaFps = m_MediaFPS;
    }
    if (!showOsd || !m_hdc || !m_hbm)
        return;

    const GUID& subtype = m_pOutput->CurrentMediaType().subtype;
    BITMAPINFOHEADER bihOut;
    ExtractBIH(&m_pOutput->CurrentMediaType(), &bihOut);

    wchar_t buf[512];
    swprintf_s(buf, L"in: %dx%d %ls\nout: %dx%d %ls\nfps: %.3f, time: %d ms",
               m_w, m_h, Subtype2String(m_pInput->CurrentMediaType().subtype).c_str(),
               bihOut.biWidth, std::abs(bihOut.biHeight), Subtype2String(subtype).c_str(),
               mediaFpsEnabled ? mediaFps : std::fabs(m_fps),
               static_cast<int>(CalcCurrentTime() / 10000));

    int ycbcrMatrix = YCbCrMatrix_BT601;
    int ycbcrRange = YCbCrRange_TV;
    {
        CAutoLock cAutoLock(&m_csQueueLock);
        if (m_pSubPicAllocator)
            m_pSubPicAllocator->GetYCbCrMatrix(ycbcrMatrix, ycbcrRange);
    }

    CAutoLock colorConvLock(&GetColorConvLock());
    ColorConvInitOther(ycbcrMatrix, ycbcrRange);

    HGDIOBJ hOldBitmap = SelectObject(m_hdc, m_hbm);
    HGDIOBJ hOldFont = SelectObject(m_hdc, m_hfont);

    SetTextColor(m_hdc, 0xffffff);
    SetBkMode(m_hdc, TRANSPARENT);
    SetMapMode(m_hdc, MM_TEXT);

    BITMAP bm = {};
    GetObjectW(m_hbm, sizeof(BITMAP), &bm);
    RECT r = {0, 0, bm.bmWidth, bm.bmHeight};
    DrawTextW(m_hdc, buf, -1, &r, DT_CALCRECT | DT_EXTERNALLEADING | DT_NOPREFIX | DT_WORDBREAK);
    OffsetRect(&r, 10, 10);
    RECT bounds = {0, 0, bm.bmWidth, bm.bmHeight};
    IntersectRect(&r, &r, &bounds);
    DrawTextW(m_hdc, buf, -1, &r, DT_LEFT | DT_TOP | DT_NOPREFIX | DT_WORDBREAK);

    BYTE* pIn = static_cast<BYTE*>(bm.bmBits);
    int pitchIn = (bm.bmWidthBytes + 3) & ~3;
    int pitchOut = (bihOut.biWidth * bihOut.biBitCount) >> 3;
    if (subtype == MEDIASUBTYPE_YV12 || subtype == vsfm_guid::MEDIASUBTYPE_I420
        || subtype == MEDIASUBTYPE_IYUV || subtype == vsfm_guid::MEDIASUBTYPE_NV12)
        pitchOut = bihOut.biWidth;
    else if (subtype == vsfm_guid::MEDIASUBTYPE_P010 || subtype == vsfm_guid::MEDIASUBTYPE_P016)
        pitchOut = bihOut.biWidth * 2;
    pitchOut = (pitchOut + 3) & ~3;

    if (bihOut.biHeight > 0 && bihOut.biCompression <= 3) {
        pOut += pitchOut * (std::abs(bihOut.biHeight) - 1);
        pitchOut = -pitchOut;
    }

    pIn += pitchIn * r.top;
    pOut += pitchOut * r.top;
    const int drawW = (std::min)(static_cast<int>(r.right), m_w);
    for (int h = RectHeight(r); h-- > 0; pIn += pitchIn, pOut += pitchOut) {
        BltLineRGB32(reinterpret_cast<DWORD*>(pOut), pIn, drawW, subtype);
        memsetd(pIn, 0xff000000, r.right * 4);
    }

    SelectObject(m_hdc, hOldBitmap);
    SelectObject(m_hdc, hOldFont);
}
