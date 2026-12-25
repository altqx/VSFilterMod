/*
 *  VSFilterMod DirectShow-to-Core C ABI implementation.
 *
 *  Compiled inside the cross-platform FreeType core static library (with
 *  src/compat/). Wraps CRenderedTextSubtitle, CVobSubFile, CVobSubStream,
 *  and FontEngine behind vsfm_dshow_core.h so DirectShow TUs never see core
 *  or compat headers.
 *
 *  This Program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2, or (at your option)
 *  any later version.
 */

#include "vsfm_dshow_core.h"

#include "../compat/vsfm_compat.h"
#include "../font/font_engine.h"
#include "../subtitles/RTS.h"
#include "../subtitles/VobSubFile.h"

#include <cstring>
#include <memory>
#include <vector>

namespace {

template <typename F>
void NoThrow(F&& f)
{
    try {
        f();
    } catch (...) {
    }
}

constexpr uint16_t kGab1Language        = 0;
constexpr uint16_t kGab1Entry           = 1;
constexpr uint16_t kGab1LanguageUnicode = 2;
constexpr uint16_t kGab1EntryUnicode    = 3;
constexpr uint16_t kGab1RawTextSubtitle = 4;

int CopyWideOut(const CStringW& src, wchar_t* buf, size_t buf_chars)
{
    const int len = src.GetLength();
    if (buf && buf_chars > 0) {
        const size_t n = (size_t)len < buf_chars - 1 ? (size_t)len : buf_chars - 1;
        if (n > 0)
            std::memcpy(buf, (const wchar_t*)src, n * sizeof(wchar_t));
        buf[n] = L'\0';
    }
    return len;
}

CStringW ReadUtf16Le(const uint8_t* bytes, size_t byteLen)
{
    const size_t count = byteLen / 2;
    if (!bytes || count == 0)
        return CStringW();
    std::vector<wchar_t> tmp(count + 1, L'\0');
    for (size_t i = 0; i < count; i++) {
        uint16_t u = 0;
        std::memcpy(&u, bytes + i * 2, 2);
        tmp[i] = static_cast<wchar_t>(u);
    }
    return CStringW(tmp.data(), (int)count);
}

bool HasUtf8Bom(const uint8_t* data, size_t len)
{
    return len >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF;
}

bool OpenTextWithBom(CRenderedTextSubtitle* rts, const void* data, size_t len,
                     int charset, const CString& name)
{
    if (!data || len == 0)
        return false;
    const auto* bytes = static_cast<const uint8_t*>(data);
    if (HasUtf8Bom(bytes, len))
        return rts->Open(const_cast<BYTE*>(bytes), (int)len, charset, name);

    std::vector<BYTE> buf;
    buf.reserve(len + 3);
    buf.push_back(0xEF);
    buf.push_back(0xBB);
    buf.push_back(0xBF);
    buf.insert(buf.end(), bytes, bytes + len);
    return rts->Open(buf.data(), (int)buf.size(), charset, name);
}

VsfmCoreYccMatrix MapMatrix(int m)
{
    switch (m) {
    case CSimpleTextSubtitle::YCbCrMatrix_BT601:  return VSFM_YCC_MATRIX_BT601;
    case CSimpleTextSubtitle::YCbCrMatrix_BT709:  return VSFM_YCC_MATRIX_BT709;
    case CSimpleTextSubtitle::YCbCrMatrix_BT2020: return VSFM_YCC_MATRIX_BT2020;
    default:                                      return VSFM_YCC_MATRIX_AUTO;
    }
}

VsfmCoreYccRange MapRange(int r)
{
    switch (r) {
    case CSimpleTextSubtitle::YCbCrRange_PC: return VSFM_YCC_RANGE_PC;
    case CSimpleTextSubtitle::YCbCrRange_TV: return VSFM_YCC_RANGE_TV;
    default:                                 return VSFM_YCC_RANGE_AUTO;
    }
}

} // namespace

struct VsfmCoreSub
{
    mutable CCritSec lock;
    VsfmCoreKind kind = VSFM_CORE_NONE;
    CString path;
    int charset = DEFAULT_CHARSET;
    uint32_t lcid = 0;

    std::unique_ptr<CRenderedTextSubtitle> rts;
    std::unique_ptr<CVobSubFile> vobsubFile;
    std::unique_ptr<CVobSubStream> vobsubStream;

    bool hasOrigDefaultStyle = false;
    STSStyle origDefaultStyle;
};

extern "C" {

VsfmCoreSub* vsfm_core_open_file(const wchar_t* path, int charset)
{
    if (!path || !path[0])
        return nullptr;

    VsfmCoreSub* result = nullptr;
    NoThrow([&] {
        std::unique_ptr<VsfmCoreSub> sub(new VsfmCoreSub());
        sub->path = CString(path);
        sub->charset = charset;

        std::unique_ptr<CVobSubFile> vsf(new CVobSubFile());
        if (vsf->Open(sub->path) && vsf->GetStreamCount() > 0) {
            sub->kind = VSFM_CORE_VOBSUB_FILE;
            sub->vobsubFile = std::move(vsf);
            result = sub.release();
            return;
        }

        std::unique_ptr<CRenderedTextSubtitle> rts(new CRenderedTextSubtitle(&sub->lock));
        if (rts->Open(sub->path, charset)) {
            sub->kind = VSFM_CORE_TEXT_FILE;
            sub->lcid = (uint32_t)rts->m_lcid;
            sub->hasOrigDefaultStyle = rts->GetDefaultStyle(sub->origDefaultStyle);
            sub->rts = std::move(rts);
            result = sub.release();
        }
    });
    return result;
}

VsfmCoreSub* vsfm_core_open_text_mem(const void* data, size_t len, int charset,
                                     const wchar_t* name, uint32_t lcid)
{
    if (!data || len == 0)
        return nullptr;

    VsfmCoreSub* result = nullptr;
    NoThrow([&] {
        std::unique_ptr<VsfmCoreSub> sub(new VsfmCoreSub());
        sub->charset = charset;
        sub->lcid = lcid;

        std::unique_ptr<CRenderedTextSubtitle> rts(new CRenderedTextSubtitle(&sub->lock));
        CString subName = name ? CString(name) : CString(_T("Memory"));
        if (rts->Open(static_cast<BYTE*>(const_cast<void*>(data)), (int)len, charset, subName)) {
            rts->m_lcid = (LCID)lcid;
            sub->kind = VSFM_CORE_TEXT_STREAM;
            sub->hasOrigDefaultStyle = rts->GetDefaultStyle(sub->origDefaultStyle);
            sub->rts = std::move(rts);
            result = sub.release();
        }
    });
    return result;
}

VsfmCoreSub* vsfm_core_create_text_stream(const void* header, size_t header_len,
                                          int sver_hint, const wchar_t* name, uint32_t lcid)
{
    VsfmCoreSub* result = nullptr;
    NoThrow([&] {
        std::unique_ptr<VsfmCoreSub> sub(new VsfmCoreSub());
        sub->kind = VSFM_CORE_TEXT_STREAM;
        sub->lcid = lcid;

        std::unique_ptr<CRenderedTextSubtitle> rts(new CRenderedTextSubtitle(&sub->lock));
        rts->m_name = name ? CString(name) : CString(_T("Embedded"));
        rts->m_lcid = (LCID)lcid;
        rts->m_dstScreenSize = CSize(384, 288);
        rts->CreateDefaultStyle(DEFAULT_CHARSET);

        if (header && header_len > 0)
            OpenTextWithBom(rts.get(), header, header_len, DEFAULT_CHARSET, rts->m_name);

        if (sver_hint >= 4 && rts->m_sver < sver_hint)
            rts->m_sver = sver_hint;

        sub->hasOrigDefaultStyle = rts->GetDefaultStyle(sub->origDefaultStyle);
        sub->rts = std::move(rts);
        result = sub.release();
    });
    return result;
}

VsfmCoreSub* vsfm_core_create_vobsub_stream(const void* idx_header, size_t len,
                                            const wchar_t* name, uint32_t lcid)
{
    VsfmCoreSub* result = nullptr;
    NoThrow([&] {
        std::unique_ptr<VsfmCoreSub> sub(new VsfmCoreSub());
        sub->kind = VSFM_CORE_VOBSUB_STREAM;
        sub->lcid = lcid;

        std::unique_ptr<CVobSubStream> vss(new CVobSubStream());
        vss->Open(name ? CString(name) : CString(_T("VobSub")),
                  static_cast<const BYTE*>(idx_header), (int)len);
        sub->vobsubStream = std::move(vss);
        result = sub.release();
    });
    return result;
}

void vsfm_core_destroy(VsfmCoreSub* sub)
{
    NoThrow([&] { delete sub; });
}

VsfmCoreKind vsfm_core_kind(const VsfmCoreSub* sub)
{
    return sub ? sub->kind : VSFM_CORE_NONE;
}

int vsfm_core_reload(VsfmCoreSub* sub)
{
    if (!sub)
        return 0;

    int ok = 0;
    NoThrow([&] {
        CAutoLock guard(&sub->lock);
        if (sub->kind == VSFM_CORE_VOBSUB_FILE && sub->vobsubFile) {
            const int prevStream = sub->vobsubFile->GetStream();
            if (sub->vobsubFile->Open(sub->path) && sub->vobsubFile->GetStreamCount() > 0) {
                sub->vobsubFile->SetStream(prevStream);
                ok = 1;
            }
        } else if (sub->kind == VSFM_CORE_TEXT_FILE && sub->rts) {
            if (sub->rts->Open(sub->path, sub->charset)) {
                sub->hasOrigDefaultStyle = sub->rts->GetDefaultStyle(sub->origDefaultStyle);
                ok = 1;
            }
        }
    });
    return ok;
}

int vsfm_core_add_attached_image(VsfmCoreSub* sub, const wchar_t* name,
                                 const uint8_t* data, size_t len)
{
    if (!sub || !name || !data || len == 0)
        return 0;

    int ok = 0;
    NoThrow([&] {
        CAutoLock guard(&sub->lock);
        if (sub->rts)
            ok = sub->rts->AddAttachedImage(CString(name), data, len) ? 1 : 0;
    });
    return ok;
}

int vsfm_core_add_memory_font(const uint8_t* data, size_t len)
{
    if (!data || len == 0)
        return 0;

    int ok = 0;
    NoThrow([&] {
        ok = vsfm::FontEngine::Get().AddMemoryFont(data, len) ? 1 : 0;
    });
    return ok;
}

int vsfm_core_push_packet(VsfmCoreSub* sub, VsfmCorePacketKind kind,
                          int64_t rt_start, int64_t rt_stop,
                          const uint8_t* data, size_t len)
{
    if (!sub || !data || len == 0)
        return 0;

    int changed = 0;
    NoThrow([&] {
        CAutoLock guard(&sub->lock);
        const int msStart = (int)(rt_start / 10000);
        const int msStop = (int)(rt_stop / 10000);

        if (kind == VSFM_PKT_VOBSUB) {
            if (sub->vobsubStream) {
                sub->vobsubStream->Add(rt_start, rt_stop, data, (int)len);
                changed = 1;
            }
            return;
        }

        if (!sub->rts)
            return;
        CRenderedTextSubtitle* rts = sub->rts.get();

        switch (kind) {
        case VSFM_PKT_UTF8: {
            CStringW str = UTF8To16(CStringA((const char*)data, (int)len)).Trim();
            if (!str.IsEmpty()) {
                rts->Add(str, true, msStart, msStop);
                changed = 1;
            }
            break;
        }
        case VSFM_PKT_SSA:
        case VSFM_PKT_ASS2: {
            CStringW str = UTF8To16(CStringA((const char*)data, (int)len)).Trim();
            if (!str.IsEmpty()) {
                STSEntry stse;
                const int fields = (kind == VSFM_PKT_ASS2) ? 10 : 9;
                CAtlList<CStringW> sl;
                Explode(str, sl, ',', fields);
                if (sl.GetCount() == fields) {
                    stse.readorder = vsfm::WcsToL(sl.RemoveHead(), NULL, 10);
                    stse.layer = vsfm::WcsToL(sl.RemoveHead(), NULL, 10);
                    stse.style = sl.RemoveHead();
                    stse.actor = sl.RemoveHead();
                    stse.marginRect.left = vsfm::WcsToL(sl.RemoveHead(), NULL, 10);
                    stse.marginRect.right = vsfm::WcsToL(sl.RemoveHead(), NULL, 10);
                    stse.marginRect.top = stse.marginRect.bottom = vsfm::WcsToL(sl.RemoveHead(), NULL, 10);
                    if (fields == 10)
                        stse.marginRect.bottom = vsfm::WcsToL(sl.RemoveHead(), NULL, 10);
                    stse.effect = sl.RemoveHead();
                    stse.str = sl.RemoveHead();
                }
                if (!stse.str.IsEmpty()) {
                    rts->Add(stse.str, true, msStart, msStop,
                             stse.style, stse.actor, stse.effect,
                             stse.marginRect, stse.layer, stse.readorder);
                    changed = 1;
                }
            }
            break;
        }
        case VSFM_PKT_PLAIN_A: {
            if (len > 0 && data[0] != 0) {
                CStringA str((const char*)data, (int)len);
                str.Replace("\r\n", "\n");
                str.Trim();
                if (!str.IsEmpty()) {
                    rts->Add(AToW(str), false, msStart, msStop);
                    changed = 1;
                }
            }
            break;
        }
        case VSFM_PKT_GAB1: {
            if (len <= 5)
                break;
            size_t pos = 5;
            while (pos + 4 <= len) {
                uint16_t tag = 0, size = 0;
                std::memcpy(&tag, data + pos, 2);
                std::memcpy(&size, data + pos + 2, 2);
                pos += 4;
                if (pos + size > len)
                    break;

                if (tag == kGab1Language && size > 0) {
                    rts->m_name = CString(CStringA((const char*)(data + pos), size));
                } else if (tag == kGab1Entry && size >= 8) {
                    int32_t s0 = 0, s1 = 0;
                    std::memcpy(&s0, data + pos, 4);
                    std::memcpy(&s1, data + pos + 4, 4);
                    CStringA line((const char*)(data + pos + 8), size - 8);
                    rts->Add(AToW(line), false, s0, s1);
                    changed = 1;
                } else if (tag == kGab1LanguageUnicode && size >= 2) {
                    rts->m_name = CString(ReadUtf16Le(data + pos, size));
                } else if (tag == kGab1EntryUnicode && size >= 8) {
                    int32_t s0 = 0, s1 = 0;
                    std::memcpy(&s0, data + pos, 4);
                    std::memcpy(&s1, data + pos + 4, 4);
                    CStringW line = ReadUtf16Le(data + pos + 8, size - 8);
                    rts->Add(line, true, s0, s1);
                    changed = 1;
                }
                pos += size;
            }
            break;
        }
        case VSFM_PKT_GAB2: {
            if (len <= 5)
                break;
            size_t pos = 5;
            while (pos + 6 <= len) {
                uint16_t tag = 0;
                uint32_t size = 0;
                std::memcpy(&tag, data + pos, 2);
                std::memcpy(&size, data + pos + 2, 4);
                pos += 6;
                if (size > len - pos)
                    break;

                if (tag == kGab1LanguageUnicode && size >= 2) {
                    rts->m_name = CString(ReadUtf16Le(data + pos, size));
                } else if (tag == kGab1RawTextSubtitle && size > 0) {
                    rts->Open(const_cast<BYTE*>(data + pos), (int)size, DEFAULT_CHARSET, rts->m_name);
                    sub->hasOrigDefaultStyle = rts->GetDefaultStyle(sub->origDefaultStyle);
                    changed = 1;
                }
                pos += size;
            }
            break;
        }
        default:
            break;
        }
    });
    return changed;
}

void vsfm_core_clear_stream(VsfmCoreSub* sub)
{
    if (!sub)
        return;

    NoThrow([&] {
        CAutoLock guard(&sub->lock);
        if (sub->rts) {
            sub->rts->RemoveAll();
            sub->rts->CreateSegments();
            sub->rts->Deinit();
        } else if (sub->vobsubStream) {
            sub->vobsubStream->RemoveAll();
        }
    });
}

int vsfm_core_get_stream_count(const VsfmCoreSub* sub)
{
    if (!sub)
        return 0;

    int count = 0;
    NoThrow([&] {
        CAutoLock guard(&sub->lock);
        if (sub->vobsubFile)
            count = sub->vobsubFile->GetStreamCount();
        else if (sub->rts || sub->vobsubStream)
            count = 1;
    });
    return count;
}

int vsfm_core_get_stream(const VsfmCoreSub* sub)
{
    if (!sub)
        return 0;

    int stream = 0;
    NoThrow([&] {
        CAutoLock guard(&sub->lock);
        if (sub->vobsubFile)
            stream = sub->vobsubFile->GetStream();
    });
    return stream;
}

int vsfm_core_set_stream(VsfmCoreSub* sub, int index)
{
    if (!sub)
        return 0;

    int ok = 0;
    NoThrow([&] {
        CAutoLock guard(&sub->lock);
        if (sub->vobsubFile)
            ok = sub->vobsubFile->SetStream(index) ? 1 : 0;
        else if (sub->rts || sub->vobsubStream)
            ok = (index == 0) ? 1 : 0;
    });
    return ok;
}

int vsfm_core_get_stream_info(const VsfmCoreSub* sub, int index,
                              wchar_t* buf, size_t buf_chars, uint32_t* out_lcid)
{
    if (!sub)
        return -1;

    int len = -1;
    NoThrow([&] {
        CAutoLock guard(&sub->lock);
        if (sub->vobsubFile) {
            CString name;
            if (sub->vobsubFile->GetStreamName(index, name)) {
                len = CopyWideOut(CStringW(name), buf, buf_chars);
                if (out_lcid)
                    *out_lcid = 0;
            }
        } else if (index == 0 && sub->rts) {
            CStringW name(sub->rts->m_name);
            if (name.IsEmpty())
                name = L"External";
            len = CopyWideOut(name, buf, buf_chars);
            if (out_lcid)
                *out_lcid = (uint32_t)sub->rts->m_lcid;
        } else if (index == 0 && sub->vobsubStream) {
            CStringW name(sub->vobsubStream->GetName());
            if (name.IsEmpty())
                name = L"VobSub";
            len = CopyWideOut(name, buf, buf_chars);
            if (out_lcid)
                *out_lcid = sub->lcid;
        }
    });
    return len;
}

void vsfm_core_set_vobsub_forced(VsfmCoreSub* sub, int only_forced)
{
    if (!sub)
        return;

    NoThrow([&] {
        CAutoLock guard(&sub->lock);
        if (sub->vobsubFile) {
            sub->vobsubFile->m_fOnlyShowForcedSubs = (only_forced != 0);
            sub->vobsubFile->m_img.Invalidate();
        } else if (sub->vobsubStream) {
            sub->vobsubStream->m_fOnlyShowForcedSubs = (only_forced != 0);
            sub->vobsubStream->m_img.Invalidate();
        }
    });
}

void vsfm_core_set_vobsub_alignment(VsfmCoreSub* sub, int override_align,
                                    int x_perc, int y_perc, int hor, int ver)
{
    if (!sub)
        return;

    NoThrow([&] {
        CAutoLock guard(&sub->lock);
        if (sub->vobsubFile)
            sub->vobsubFile->SetAlignment(override_align != 0, x_perc, y_perc, hor, ver);
        else if (sub->vobsubStream)
            sub->vobsubStream->SetAlignment(override_align != 0, x_perc, y_perc, hor, ver);
    });
}

void vsfm_core_set_text_placement(VsfmCoreSub* sub, int override_placement,
                                  int x_perc, int y_perc)
{
    if (!sub)
        return;

    NoThrow([&] {
        CAutoLock guard(&sub->lock);
        if (!sub->rts)
            return;
        CRenderedTextSubtitle* rts = sub->rts.get();
        if (!sub->hasOrigDefaultStyle)
            sub->hasOrigDefaultStyle = rts->GetDefaultStyle(sub->origDefaultStyle);

        STSStyle s = sub->origDefaultStyle;
        if (override_placement) {
            s.scrAlignment = 2;
            const int w = rts->m_dstScreenSize.cx;
            const int h = rts->m_dstScreenSize.cy;
            const int mw = w - s.marginRect.left - s.marginRect.right;
            s.marginRect.bottom = h - MulDiv(h, y_perc, 100);
            s.marginRect.left = MulDiv(w, x_perc, 100) - mw / 2;
            s.marginRect.right = w - (s.marginRect.left + mw);
        }
        rts->SetDefaultStyle(s);
        rts->Deinit();
    });
}

void vsfm_core_set_par_compensation(VsfmCoreSub* sub, VsfmCoreParComp mode, double par)
{
    if (!sub)
        return;

    NoThrow([&] {
        CAutoLock guard(&sub->lock);
        if (!sub->rts)
            return;
        sub->rts->m_ePARCompensationType =
            static_cast<CSimpleTextSubtitle::EPARCompensationType>(mode);
        sub->rts->m_dPARCompensation = (par > 0.0) ? par : 1.0;
        sub->rts->Deinit();
    });
}

void vsfm_core_get_ycbcr(const VsfmCoreSub* sub, VsfmCoreYccMatrix* out_matrix,
                         VsfmCoreYccRange* out_range)
{
    VsfmCoreYccMatrix m = VSFM_YCC_MATRIX_BT601;
    VsfmCoreYccRange r = VSFM_YCC_RANGE_TV;

    if (sub) {
        NoThrow([&] {
            CAutoLock guard(&sub->lock);
            if (sub->rts) {
                m = MapMatrix(sub->rts->m_eYCbCrMatrix);
                r = MapRange(sub->rts->m_eYCbCrRange);
            }
        });
    }

    if (out_matrix)
        *out_matrix = m;
    if (out_range)
        *out_range = r;
}

void vsfm_core_lock(VsfmCoreSub* sub)
{
    if (sub)
        NoThrow([&] { sub->lock.Lock(); });
}

void vsfm_core_unlock(VsfmCoreSub* sub)
{
    if (sub)
        NoThrow([&] { sub->lock.Unlock(); });
}

VsfmCorePos vsfm_core_get_start_pos(VsfmCoreSub* sub, int64_t rt, double fps)
{
    if (!sub)
        return 0;

    VsfmCorePos pos = 0;
    NoThrow([&] {
        if (sub->rts)
            pos = reinterpret_cast<VsfmCorePos>(sub->rts->GetStartPosition(rt, fps));
        else if (sub->vobsubFile)
            pos = static_cast<VsfmCorePos>(sub->vobsubFile->GetStartPosition(rt));
        else if (sub->vobsubStream)
            pos = static_cast<VsfmCorePos>(sub->vobsubStream->GetStartPosition(rt));
    });
    return pos;
}

VsfmCorePos vsfm_core_get_next_pos(VsfmCoreSub* sub, VsfmCorePos pos)
{
    if (!sub || !pos)
        return 0;

    VsfmCorePos next = 0;
    NoThrow([&] {
        if (sub->rts)
            next = reinterpret_cast<VsfmCorePos>(sub->rts->GetNext(reinterpret_cast<POSITION>(pos)));
        else if (sub->vobsubFile)
            next = static_cast<VsfmCorePos>(sub->vobsubFile->GetNext(static_cast<size_t>(pos)));
        else if (sub->vobsubStream)
            next = static_cast<VsfmCorePos>(sub->vobsubStream->GetNext(static_cast<size_t>(pos)));
    });
    return next;
}

int64_t vsfm_core_get_start(VsfmCoreSub* sub, VsfmCorePos pos, double fps)
{
    if (!sub || !pos)
        return 0;

    int64_t t = 0;
    NoThrow([&] {
        if (sub->rts)
            t = sub->rts->GetStart(reinterpret_cast<POSITION>(pos), fps);
        else if (sub->vobsubFile)
            t = sub->vobsubFile->GetStart(static_cast<size_t>(pos));
        else if (sub->vobsubStream)
            t = sub->vobsubStream->GetStart(static_cast<size_t>(pos));
    });
    return t;
}

int64_t vsfm_core_get_stop(VsfmCoreSub* sub, VsfmCorePos pos, double fps)
{
    if (!sub || !pos)
        return 0;

    int64_t t = 0;
    NoThrow([&] {
        if (sub->rts)
            t = sub->rts->GetStop(reinterpret_cast<POSITION>(pos), fps);
        else if (sub->vobsubFile)
            t = sub->vobsubFile->GetStop(static_cast<size_t>(pos));
        else if (sub->vobsubStream)
            t = sub->vobsubStream->GetStop(static_cast<size_t>(pos));
    });
    return t;
}

int vsfm_core_is_animated(VsfmCoreSub* sub, VsfmCorePos pos)
{
    if (!sub || !pos)
        return 0;

    int animated = 0;
    NoThrow([&] {
        if (sub->rts)
            animated = sub->rts->IsAnimated(reinterpret_cast<POSITION>(pos)) ? 1 : 0;
    });
    return animated;
}

int vsfm_core_render(VsfmCoreSub* sub, const VsfmCoreSubPic* pic,
                     int64_t rt, double fps, VsfmCoreRect* out_bbox)
{
    if (out_bbox)
        *out_bbox = {0, 0, 0, 0};
    if (!sub || !pic || !pic->bits || pic->w <= 0 || pic->h <= 0 || pic->bpp != 32)
        return -1;

    int rc = -1;
    NoThrow([&] {
        SubPicDesc spd;
        spd.type = pic->type;
        spd.w = pic->w;
        spd.h = pic->h;
        spd.bpp = pic->bpp;
        spd.pitch = pic->pitch;
        spd.bits = pic->bits;
        spd.vidrect.left = pic->vidrect.left;
        spd.vidrect.top = pic->vidrect.top;
        spd.vidrect.right = pic->vidrect.right;
        spd.vidrect.bottom = pic->vidrect.bottom;

        RECT bbox = {0, 0, 0, 0};
        if (sub->rts) {
            HRESULT hr = sub->rts->Render(spd, rt, fps, bbox);
            rc = (hr == S_OK) ? 1 : (hr == S_FALSE ? 0 : -1);
        } else if (sub->vobsubFile) {
            rc = sub->vobsubFile->Render(spd, rt, bbox) ? 1 : 0;
        } else if (sub->vobsubStream) {
            rc = sub->vobsubStream->Render(spd, rt, bbox) ? 1 : 0;
        }

        if (out_bbox) {
            out_bbox->left = bbox.left;
            out_bbox->top = bbox.top;
            out_bbox->right = bbox.right;
            out_bbox->bottom = bbox.bottom;
        }
    });
    return rc;
}

} // extern "C"
