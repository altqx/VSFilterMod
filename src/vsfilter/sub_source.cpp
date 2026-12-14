/*
 *  VSFilterMod cross-platform port -- the render path shared by the AviSynth+
 *  and VapourSynth entry points. See sub_source.h.
 *
 *  This Program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2, or (at your option)
 *  any later version.
 */

#include "sub_source.h"

#include <cctype>
#include <cstdlib>
#include <cstring>

#if !defined(_WIN32)
#include <sys/stat.h>
#endif

namespace vsfm {

namespace {

/* The subpicture queue's frame rate, which upstream's frame-server filters
 * never set. RTS only uses it for frame-timed formats (MicroDVD). */
const double kQueueFps = 25.0;

#if defined(_WIN32)
bool FileExists(const std::wstring& path)
{
    const DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring Convert(const char* s, UINT cp)
{
    const int n = MultiByteToWideChar(cp, 0, s, -1, nullptr, 0);
    std::wstring w(n > 0 ? (size_t)n : 0, L'\0');
    if (n > 0) MultiByteToWideChar(cp, 0, s, -1, &w[0], n);
    if (!w.empty() && w.back() == L'\0') w.pop_back();
    return w;
}
#endif

} // namespace

std::wstring ScriptPath(const char* s, bool preferUtf8)
{
    if (!s) return std::wstring();
#if defined(_WIN32)
    const std::wstring first = Convert(s, preferUtf8 ? CP_UTF8 : CP_ACP);
    if (FileExists(first)) return first;
    const std::wstring second = Convert(s, preferUtf8 ? CP_ACP : CP_UTF8);
    return FileExists(second) ? second : first;
#else
    (void)preferUtf8;
    return U82W(s, std::strlen(s));
#endif
}

SubtitleSource::SubtitleSource() = default;
SubtitleSource::~SubtitleSource() = default;

/* Nothing below lets a C++ exception escape: both callers are entered from
 * a frame server through a C ABI. A script that makes the parser or the
 * renderer throw fails to open, or draws nothing on that frame. */

bool SubtitleSource::Open(const std::wstring& path, int charset)
{
    try {
        m_rts.reset(new CRenderedTextSubtitle(&m_rtsLock));
        if (m_rts->Open(CString(path.c_str()), charset)) {
            m_matrix = m_rts->m_eYCbCrMatrix;
            m_range = m_rts->m_eYCbCrRange;
            return true;
        }
    } catch (...) {
    }
    m_rts.reset();
    return false;
}

bool SubtitleSource::OpenVobSub(const std::wstring& path)
{
    try {
        m_vobsub.reset(new CVobSubFile());
        if (m_vobsub->Open(CString(path.c_str()))) return true;
    } catch (...) {
    }
    m_vobsub.reset();
    return false;
}

namespace {

std::string Trimmed(std::string s)
{
    const char* ws = " \t";
    s.erase(0, s.find_first_not_of(ws));
    s.erase(s.find_last_not_of(ws) + 1);
    return s;
}

std::string Lower(std::string s)
{
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

bool ParseHexColors(const std::string& str, RGBQUAD* colors, int count)
{
    int n = 0;
    size_t pos = 0;
    while (pos <= str.size()) {
        size_t comma = str.find(',', pos);
        std::string token = Trimmed(str.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos));
        pos = comma == std::string::npos ? str.size() + 1 : comma + 1;
        if (token.empty()) return false;
        if (token[0] == '#') token.erase(0, 1);
        if (token.size() > 2 && token[0] == '0' && (token[1] == 'x' || token[1] == 'X')) token.erase(0, 2);
        if (token.empty() || token.size() > 6 || n >= count) return false;
        char* end = nullptr;
        unsigned long c = std::strtoul(token.c_str(), &end, 16);
        if (*end) return false;
        colors[n].rgbRed = (BYTE)(c >> 16);
        colors[n].rgbGreen = (BYTE)(c >> 8);
        colors[n].rgbBlue = (BYTE)c;
        colors[n].rgbReserved = 0;
        n++;
    }
    return n == count;
}

} // namespace

std::string SubtitleSource::ConfigureVobSub(const VobSubOptions& o)
{
    CVobSubFile* vsf = m_vobsub.get();
    if (!vsf) return "no subtitles are open";

    if (o.hasTrack) {
        if (o.track < 0 || o.track >= (int)countof(vsf->m_langs) || vsf->m_langs[o.track].subpos.IsEmpty()) {
            std::string tracks;
            for (int i = 0; i < (int)countof(vsf->m_langs); i++)
                if (!vsf->m_langs[i].subpos.IsEmpty())
                    tracks += (tracks.empty() ? "" : ", ") + std::to_string(i) + " ("
                              + std::string((const char*)CStringA(vsf->m_langs[i].alt)) + ")";
            return "track " + std::to_string(o.track) + " has no subtitles; tracks: "
                   + (tracks.empty() ? std::string("none") : tracks);
        }
        vsf->m_iLang = o.track;
    }
    if (o.hasDelay) m_vobsubDelay = 10000LL * o.delay;
    if (o.hasForced) vsf->m_fOnlyShowForcedSubs = o.forced;
    if ((o.hasScaleX && o.scaleX <= 0) || (o.hasScaleY && o.scaleY <= 0))
        return "scale_x and scale_y must be above 0";
    if (o.hasScaleX) vsf->m_scale_x = o.scaleX;
    if (o.hasScaleY) vsf->m_scale_y = o.scaleY;
    if (o.hasAlpha) {
        if (o.alpha < 0 || o.alpha > 100) return "alpha must be 0-100";
        vsf->m_alpha = o.alpha;
    }
    if (o.hasX) vsf->m_x = o.x;
    if (o.hasY) vsf->m_y = o.y;
    if (o.hasX || o.hasY) vsf->m_org = CPoint(vsf->m_x, vsf->m_y);

    if (!o.align.empty()) {
        const std::string a = Lower(Trimmed(o.align));
        if (a == "off" || a == "0") {
            vsf->m_fAlign = false;
        } else {
            const size_t space = a.find(' ');
            const std::string h = a.substr(0, space);
            const std::string v = space == std::string::npos ? std::string() : Trimmed(a.substr(space + 1));
            const int hor = h == "left" ? 0 : h == "center" ? 1 : h == "right" ? 2 : -1;
            const int ver = v == "top" ? 0 : v == "center" ? 1 : v == "bottom" ? 2 : -1;
            if (hor < 0 || ver < 0) return "align must be \"off\" or \"<left|center|right> <top|center|bottom>\"";
            vsf->m_fAlign = true;
            vsf->m_alignhor = hor;
            vsf->m_alignver = ver;
        }
    }

    if (!o.palette.empty()) {
        if (!ParseHexColors(o.palette, vsf->m_orgpal, 16))
            return "palette must be 16 RRGGBB colours separated by commas";
    }

    if (!o.colors.empty() || !o.tridx.empty()) {
        RGBQUAD pal[4];
        int tridx = 0;
        if (!o.colors.empty()) {
            if (!ParseHexColors(o.colors, pal, 4)) return "colors must be 4 RRGGBB colours separated by commas";
        } else {
            memcpy(pal, vsf->m_cuspal, sizeof(pal));
        }
        if (!o.tridx.empty()) {
            const std::string t = Trimmed(o.tridx);
            if (t.size() != 4 || t.find_first_not_of("01") != std::string::npos)
                return "tridx must be 4 binary digits, as in the .idx (\"1000\": the first colour is transparent)";
            for (int i = 0; i < 4; i++)
                if (t[i] == '1') tridx |= 1 << i;
        } else {
            tridx = vsf->m_tridx;
        }
        vsf->m_fCustomPal = true;
        vsf->SetCustomPal(pal, tridx);
    }

    vsf->m_img.Invalidate();
    m_cachedStart = m_cachedStop = 0;
    return std::string();
}

bool SubtitleSource::OpenVfr(const std::wstring& path)
{
    try {
        m_vfr = GetVFRTranslator(path);
    } catch (...) {
        m_vfr.reset();
    }
    return (bool)m_vfr;
}

REFERENCE_TIME SubtitleSource::Timestamp(int n, float fps) const
{
    if (m_vfr)
        return (REFERENCE_TIME)(10000000 * m_vfr->TimeStampFromFrameNumber(n));

    /* 10000000i64 * n / fps: the int64 operand is converted to float and the
     * division is single precision. volatile keeps a compiler from carrying
     * either in a wider register. */
    volatile float num = (float)(10000000LL * (long long)n);
    volatile float q = num / fps;
    return (REFERENCE_TIME)q;
}

const MemSubPic* SubtitleSource::Render(REFERENCE_TIME rt, int type, int w, int h)
{
    try {
        return RenderUnguarded(rt, type, w, h);
    } catch (...) {
        /* The subpicture may hold a partial render with no dirty rectangle
         * recorded to clear it by; start the next frame from a fresh one. */
        m_subpic.reset();
        m_cachedStart = m_cachedStop = 0;
        return nullptr;
    }
}

const MemSubPic* SubtitleSource::RenderUnguarded(REFERENCE_TIME rt, int type, int w, int h)
{
    if (m_vobsub) return RenderVobSub(rt - m_vobsubDelay, type, w, h);
    if (!m_rts) return nullptr;

    // CMemSubPicAllocator: one subpicture, typed after the first frame.
    if (!m_subpic)
        m_subpic.reset(new MemSubPic(w, h, type, m_matrix, m_range));

    // CSubPicQueueNoThread::LookupSubPic
    if (m_cachedStart <= rt && rt < m_cachedStop) return m_subpic.get();

    CAutoLock rtsGuard(&m_rtsLock);
    POSITION pos = m_rts->GetStartPosition(rt, kQueueFps);
    if (!pos) return nullptr;

    // IsAnimated() is always true, so the interval is [rt, rt + 1).
    const REFERENCE_TIME start = rt, stop = rt + 1;
    SubPicDesc& spd = m_subpic->Lock();
    CRect r(0, 0, 0, 0);
    m_rts->Render(spd, (start + stop) / 2, kQueueFps, r);
    m_subpic->Unlock(r);
    m_cachedStart = start;
    m_cachedStop = stop;
    return m_subpic.get();
}

/* A VobSub picture is not animated: upstream's queue rendered it once for
 * its whole [start, stop) and reused it across that interval. */
const MemSubPic* SubtitleSource::RenderVobSub(REFERENCE_TIME rt, int type, int w, int h)
{
    if (!m_subpic)
        m_subpic.reset(new MemSubPic(w, h, type, m_matrix, m_range));

    if (m_cachedStart <= rt && rt < m_cachedStop) return m_subpic.get();

    REFERENCE_TIME start = 0, stop = 0;
    if (!m_vobsub->GetInterval(rt, start, stop) || rt < start) return nullptr;

    SubPicDesc& spd = m_subpic->Lock();
    RECT r = { 0, 0, 0, 0 };
    m_vobsub->Render(spd, (start + stop) / 2, r);
    m_subpic->Unlock(r);
    m_cachedStart = start;
    m_cachedStop = stop;
    return m_subpic.get();
}

} // namespace vsfm
