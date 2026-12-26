/*
 *  Pure-Win32 DirectShow graph, media-type, registry, file-finder, and pixel
 *  blit helpers. Zero MFC/ATL and zero inline assembly (x86/x64/ARM64 clean).
 *
 *  This Program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2, or (at your option)
 *  any later version.
 */

#include "DSUtil.h"

#include <cwctype>
#include <cstdlib>

namespace vsfm_dshow {

namespace {

const wchar_t* kRegRoot = L"Software\\Gabest\\VSFilter";

std::wstring MakeRegPath(LPCWSTR section)
{
    if (!section || !section[0])
        return kRegRoot;
    return std::wstring(kRegRoot) + L"\\" + section;
}

inline BYTE ClampByte(int v)
{
    return static_cast<BYTE>(v < 0 ? 0 : (v > 255 ? 255 : v));
}

inline void YuvToRgbPixel(int y, int u, int v, BYTE& r, BYTE& g, BYTE& b)
{
    const int c = y - 16;
    const int d = u - 128;
    const int e = v - 128;
    r = ClampByte((298 * c + 409 * e + 128) >> 8);
    g = ClampByte((298 * c - 100 * d - 208 * e + 128) >> 8);
    b = ClampByte((298 * c + 516 * d + 128) >> 8);
}

inline void WriteRgbPixel(BYTE* dst, int dbpp, BYTE r, BYTE g, BYTE b)
{
    if (dbpp == 32) {
        dst[0] = b;
        dst[1] = g;
        dst[2] = r;
        dst[3] = 0;
    } else if (dbpp == 24) {
        dst[0] = b;
        dst[1] = g;
        dst[2] = r;
    } else if (dbpp == 16) {
        *reinterpret_cast<WORD*>(dst) =
            static_cast<WORD>(((r & 0xf8) << 8) | ((g & 0xfc) << 3) | (b >> 3));
    }
}

struct IsoLangEntry
{
    const char* name;
    const char* iso6392;
    LCID lcid;
};

static const IsoLangEntry kIsoLangs[] = {
    {"Arabic", "ara", MAKELCID(MAKELANGID(LANG_ARABIC, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Bulgarian", "bul", MAKELCID(MAKELANGID(LANG_BULGARIAN, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Catalan", "cat", MAKELCID(MAKELANGID(LANG_CATALAN, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Chinese", "chi", MAKELCID(MAKELANGID(LANG_CHINESE, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Chinese", "zho", MAKELCID(MAKELANGID(LANG_CHINESE, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Croatian", "hrv", MAKELCID(MAKELANGID(LANG_CROATIAN, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Czech", "cze", MAKELCID(MAKELANGID(LANG_CZECH, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Czech", "ces", MAKELCID(MAKELANGID(LANG_CZECH, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Danish", "dan", MAKELCID(MAKELANGID(LANG_DANISH, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Dutch", "dut", MAKELCID(MAKELANGID(LANG_DUTCH, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Dutch", "nld", MAKELCID(MAKELANGID(LANG_DUTCH, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"English", "eng", MAKELCID(MAKELANGID(LANG_ENGLISH, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Estonian", "est", MAKELCID(MAKELANGID(LANG_ESTONIAN, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Finnish", "fin", MAKELCID(MAKELANGID(LANG_FINNISH, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"French", "fre", MAKELCID(MAKELANGID(LANG_FRENCH, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"French", "fra", MAKELCID(MAKELANGID(LANG_FRENCH, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"German", "ger", MAKELCID(MAKELANGID(LANG_GERMAN, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"German", "deu", MAKELCID(MAKELANGID(LANG_GERMAN, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Greek", "gre", MAKELCID(MAKELANGID(LANG_GREEK, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Greek", "ell", MAKELCID(MAKELANGID(LANG_GREEK, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Hebrew", "heb", MAKELCID(MAKELANGID(LANG_HEBREW, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Hindi", "hin", MAKELCID(MAKELANGID(LANG_HINDI, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Hungarian", "hun", MAKELCID(MAKELANGID(LANG_HUNGARIAN, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Icelandic", "ice", MAKELCID(MAKELANGID(LANG_ICELANDIC, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Icelandic", "isl", MAKELCID(MAKELANGID(LANG_ICELANDIC, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Indonesian", "ind", MAKELCID(MAKELANGID(LANG_INDONESIAN, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Italian", "ita", MAKELCID(MAKELANGID(LANG_ITALIAN, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Japanese", "jpn", MAKELCID(MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Korean", "kor", MAKELCID(MAKELANGID(LANG_KOREAN, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Latvian", "lav", MAKELCID(MAKELANGID(LANG_LATVIAN, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Lithuanian", "lit", MAKELCID(MAKELANGID(LANG_LITHUANIAN, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Malay", "may", MAKELCID(MAKELANGID(LANG_MALAY, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Malay", "msa", MAKELCID(MAKELANGID(LANG_MALAY, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Norwegian", "nor", MAKELCID(MAKELANGID(LANG_NORWEGIAN, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Persian", "per", MAKELCID(MAKELANGID(LANG_PERSIAN, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Persian", "fas", MAKELCID(MAKELANGID(LANG_PERSIAN, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Polish", "pol", MAKELCID(MAKELANGID(LANG_POLISH, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Portuguese", "por", MAKELCID(MAKELANGID(LANG_PORTUGUESE, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Romanian", "rum", MAKELCID(MAKELANGID(LANG_ROMANIAN, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Romanian", "ron", MAKELCID(MAKELANGID(LANG_ROMANIAN, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Russian", "rus", MAKELCID(MAKELANGID(LANG_RUSSIAN, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Serbian", "srp", MAKELCID(MAKELANGID(LANG_SERBIAN, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Slovak", "slo", MAKELCID(MAKELANGID(LANG_SLOVAK, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Slovak", "slk", MAKELCID(MAKELANGID(LANG_SLOVAK, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Slovenian", "slv", MAKELCID(MAKELANGID(LANG_SLOVENIAN, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Spanish", "spa", MAKELCID(MAKELANGID(LANG_SPANISH, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Swedish", "swe", MAKELCID(MAKELANGID(LANG_SWEDISH, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Thai", "tha", MAKELCID(MAKELANGID(LANG_THAI, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Turkish", "tur", MAKELCID(MAKELANGID(LANG_TURKISH, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Ukrainian", "ukr", MAKELCID(MAKELANGID(LANG_UKRAINIAN, SUBLANG_DEFAULT), SORT_DEFAULT)},
    {"Undetermined", "und", 0},
    {"Vietnamese", "vie", MAKELCID(MAKELANGID(LANG_VIETNAMESE, SUBLANG_DEFAULT), SORT_DEFAULT)},
};

} // namespace

//
// Registry helpers (replaces MFC CWinApp::GetProfile* / WriteProfile*)
//

UINT RegReadInt(LPCWSTR section, LPCWSTR name, UINT defVal)
{
    DWORD val = defVal;
    DWORD sz = sizeof(val);
    const std::wstring path = MakeRegPath(section);
    if (RegGetValueW(HKEY_CURRENT_USER, path.c_str(), name, RRF_RT_REG_DWORD, nullptr, &val, &sz) == ERROR_SUCCESS)
        return val;
    return defVal;
}

void RegWriteInt(LPCWSTR section, LPCWSTR name, UINT val)
{
    DWORD d = val;
    const std::wstring path = MakeRegPath(section);
    RegSetKeyValueW(HKEY_CURRENT_USER, path.c_str(), name, REG_DWORD, &d, sizeof(d));
}

std::wstring RegReadString(LPCWSTR section, LPCWSTR name, LPCWSTR defVal)
{
    const std::wstring path = MakeRegPath(section);
    DWORD sz = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, path.c_str(), name, RRF_RT_REG_SZ, nullptr, nullptr, &sz) != ERROR_SUCCESS || sz == 0)
        return defVal ? defVal : L"";
    std::wstring out(sz / sizeof(wchar_t), L'\0');
    if (RegGetValueW(HKEY_CURRENT_USER, path.c_str(), name, RRF_RT_REG_SZ, nullptr, &out[0], &sz) != ERROR_SUCCESS)
        return defVal ? defVal : L"";
    while (!out.empty() && out.back() == L'\0')
        out.pop_back();
    return out;
}

void RegWriteString(LPCWSTR section, LPCWSTR name, LPCWSTR val)
{
    const std::wstring path = MakeRegPath(section);
    const wchar_t* s = val ? val : L"";
    RegSetKeyValueW(HKEY_CURRENT_USER, path.c_str(), name, REG_SZ,
                    s, static_cast<DWORD>((std::wcslen(s) + 1) * sizeof(wchar_t)));
}

bool RegReadBinary(LPCWSTR section, LPCWSTR name, void* buf, DWORD bufSize)
{
    const std::wstring path = MakeRegPath(section);
    DWORD sz = bufSize;
    return RegGetValueW(HKEY_CURRENT_USER, path.c_str(), name, RRF_RT_REG_BINARY,
                        nullptr, buf, &sz) == ERROR_SUCCESS && sz == bufSize;
}

void RegWriteBinary(LPCWSTR section, LPCWSTR name, const void* buf, DWORD bufSize)
{
    const std::wstring path = MakeRegPath(section);
    RegSetKeyValueW(HKEY_CURRENT_USER, path.c_str(), name, REG_BINARY, buf, bufSize);
}

//
// DirectShow graph & pin helpers
//

ComPtr<IPin> GetFirstPin(IBaseFilter* pBF, PIN_DIRECTION dir)
{
    if (!pBF)
        return nullptr;
    ComPtr<IEnumPins> pEP;
    if (FAILED(pBF->EnumPins(&pEP)) || !pEP)
        return nullptr;
    for (ComPtr<IPin> pPin; pEP->Next(1, &pPin, nullptr) == S_OK; pPin = nullptr) {
        PIN_DIRECTION pd;
        if (SUCCEEDED(pPin->QueryDirection(&pd)) && pd == dir)
            return pPin;
    }
    return nullptr;
}

ComPtr<IBaseFilter> GetUpStreamFilter(IBaseFilter* pBF, IPin* pInputPin)
{
    ComPtr<IPin> heldPin;
    if (!pInputPin) {
        heldPin = GetFirstPin(pBF, PINDIR_INPUT);
        pInputPin = heldPin.Get();
    }
    if (!pInputPin)
        return nullptr;
    ComPtr<IPin> pPin;
    if (FAILED(pInputPin->ConnectedTo(&pPin)) || !pPin)
        return nullptr;
    PinInfo pi;
    if (FAILED(pPin->QueryPinInfo(&pi)) || !pi.pFilter)
        return nullptr;
    return ComPtr<IBaseFilter>(pi.pFilter);
}

ComPtr<IBaseFilter> FindFilter(const CLSID& clsid, IFilterGraph* pFG)
{
    if (!pFG)
        return nullptr;
    ComPtr<IEnumFilters> pEF;
    if (FAILED(pFG->EnumFilters(&pEF)) || !pEF)
        return nullptr;
    for (ComPtr<IBaseFilter> pBF; pEF->Next(1, &pBF, nullptr) == S_OK; pBF = nullptr) {
        CLSID clsid2;
        if (SUCCEEDED(pBF->GetClassID(&clsid2)) && clsid == clsid2)
            return pBF;
    }
    return nullptr;
}

ComPtr<IBaseFilter> FindFilter(LPCWSTR clsidStr, IFilterGraph* pFG)
{
    CLSID clsid;
    if (!clsidStr || FAILED(CLSIDFromString(const_cast<LPOLESTR>(clsidStr), &clsid)))
        return nullptr;
    return FindFilter(clsid, pFG);
}

std::wstring GetFilterName(IBaseFilter* pBF)
{
    if (!pBF)
        return L"";
    FilterInfo fi;
    if (SUCCEEDED(pBF->QueryFilterInfo(&fi)))
        return fi.achName;
    return L"";
}

std::wstring GetPinName(IPin* pPin)
{
    if (!pPin)
        return L"";
    PinInfo pi;
    if (SUCCEEDED(pPin->QueryPinInfo(&pi)))
        return pi.achName;
    return L"";
}

CLSID GetCLSID(IBaseFilter* pBF)
{
    CLSID clsid = GUID_NULL;
    if (pBF)
        pBF->GetClassID(&clsid);
    return clsid;
}

CLSID GetCLSID(IPin* pPin)
{
    if (!pPin)
        return GUID_NULL;
    PinInfo pi;
    if (SUCCEEDED(pPin->QueryPinInfo(&pi)) && pi.pFilter)
        return GetCLSID(pi.pFilter);
    return GUID_NULL;
}

void ShowPPage(IUnknown* pUnk, HWND hParentWnd)
{
    ComPtr<ISpecifyPropertyPages> pSPP = QueryAs<ISpecifyPropertyPages>(pUnk);
    if (!pSPP)
        return;

    std::wstring title = L"DirectVobSub";
    if (auto pBF = QueryAs<IBaseFilter>(pUnk)) {
        std::wstring n = GetFilterName(pBF);
        if (!n.empty())
            title = n;
    }

    CAUUID caGUID = {0, nullptr};
    if (SUCCEEDED(pSPP->GetPages(&caGUID))) {
        IUnknown* lpUnk = pUnk;
        OleCreatePropertyFrame(
            hParentWnd, 0, 0, title.c_str(),
            1, &lpUnk,
            caGUID.cElems, caGUID.pElems,
            0, 0, nullptr);
        if (caGUID.pElems)
            CoTaskMemFree(caGUID.pElems);
    }
}

void memsetd(void* dst, unsigned int c, int nbytes)
{
    if (!dst || nbytes <= 0)
        return;
    BYTE* b = static_cast<BYTE*>(dst);
    const int n = nbytes >> 2;
    for (int i = 0; i < n; i++, b += 4)
        std::memcpy(b, &c, 4);
    const int rem = nbytes & 3;
    if (rem > 0)
        std::memcpy(b, &c, static_cast<size_t>(rem));
}

bool ExtractBIH(const AM_MEDIA_TYPE* pmt, BITMAPINFOHEADER* bih)
{
    if (!pmt || !bih || !pmt->pbFormat)
        return false;

    std::memset(bih, 0, sizeof(*bih));
    if (pmt->formattype == FORMAT_VideoInfo && pmt->cbFormat >= sizeof(VIDEOINFOHEADER)) {
        const auto* vih = reinterpret_cast<const VIDEOINFOHEADER*>(pmt->pbFormat);
        *bih = vih->bmiHeader;
        return true;
    }
    if (pmt->formattype == FORMAT_VideoInfo2 && pmt->cbFormat >= sizeof(VIDEOINFOHEADER2)) {
        const auto* vih = reinterpret_cast<const VIDEOINFOHEADER2*>(pmt->pbFormat);
        *bih = vih->bmiHeader;
        return true;
    }
    if (pmt->formattype == FORMAT_MPEGVideo && pmt->cbFormat >= sizeof(MPEG1VIDEOINFO)) {
        const auto* vih = &reinterpret_cast<const MPEG1VIDEOINFO*>(pmt->pbFormat)->hdr;
        *bih = vih->bmiHeader;
        return true;
    }
    if (pmt->formattype == FORMAT_MPEG2_VIDEO && pmt->cbFormat >= sizeof(MPEG2VIDEOINFO)) {
        const auto* vih = &reinterpret_cast<const MPEG2VIDEOINFO*>(pmt->pbFormat)->hdr;
        *bih = vih->bmiHeader;
        return true;
    }
    return false;
}

bool ExtractBIH(IMediaSample* pMS, BITMAPINFOHEADER* bih)
{
    if (!pMS)
        return false;
    AM_MEDIA_TYPE* pmt = nullptr;
    if (SUCCEEDED(pMS->GetMediaType(&pmt)) && pmt) {
        bool ok = ExtractBIH(pmt, bih);
        DeleteMediaType(pmt);
        return ok;
    }
    return false;
}

bool ExtractDim(const AM_MEDIA_TYPE* pmt, int& w, int& h, int& arx, int& ary)
{
    w = h = arx = ary = 0;
    if (!pmt || !pmt->pbFormat)
        return false;

    if ((pmt->formattype == FORMAT_VideoInfo || pmt->formattype == FORMAT_MPEGVideo)
        && pmt->cbFormat >= sizeof(VIDEOINFOHEADER)) {
        const auto* vih = reinterpret_cast<const VIDEOINFOHEADER*>(pmt->pbFormat);
        w = vih->bmiHeader.biWidth;
        h = std::abs(vih->bmiHeader.biHeight);
        arx = w * vih->bmiHeader.biYPelsPerMeter;
        ary = h * vih->bmiHeader.biXPelsPerMeter;
    } else if ((pmt->formattype == FORMAT_VideoInfo2 || pmt->formattype == FORMAT_MPEG2_VIDEO)
               && pmt->cbFormat >= sizeof(VIDEOINFOHEADER2)) {
        const auto* vih = reinterpret_cast<const VIDEOINFOHEADER2*>(pmt->pbFormat);
        w = vih->bmiHeader.biWidth;
        h = std::abs(vih->bmiHeader.biHeight);
        arx = static_cast<int>(vih->dwPictAspectRatioX);
        ary = static_cast<int>(vih->dwPictAspectRatioY);
    } else {
        return false;
    }

    if (!arx || !ary) {
        arx = w;
        ary = h;
    }
    return w > 0 && h > 0;
}

void CorrectMediaType(AM_MEDIA_TYPE* pmt)
{
    if (!pmt || !pmt->pbFormat)
        return;

    BITMAPINFOHEADER bih;
    if (!ExtractBIH(pmt, &bih) || bih.biCompression != BI_BITFIELDS)
        return;

    UINT masks[3] = {0, 0, 0};
    if (pmt->subtype == MEDIASUBTYPE_RGB32 || pmt->subtype == MEDIASUBTYPE_ARGB32
        || pmt->subtype == MEDIASUBTYPE_RGB24) {
        masks[0] = 0xFF0000;
        masks[1] = 0x00FF00;
        masks[2] = 0x0000FF;
    } else if (pmt->subtype == MEDIASUBTYPE_RGB565) {
        masks[0] = 0xF800;
        masks[1] = 0x07E0;
        masks[2] = 0x001F;
    } else if (pmt->subtype == MEDIASUBTYPE_RGB555) {
        masks[0] = 0x7C00;
        masks[1] = 0x03E0;
        masks[2] = 0x001F;
    } else {
        return;
    }

    CMediaType mt(*pmt);
    if (mt.formattype == FORMAT_VideoInfo) {
        const size_t baseSize = sizeof(VIDEOINFOHEADER);
        VIDEOINFOHEADER saved = *reinterpret_cast<const VIDEOINFOHEADER*>(mt.pbFormat);
        mt.AllocFormatBuffer(static_cast<ULONG>(baseSize + sizeof(masks)));
        std::memcpy(mt.pbFormat, &saved, baseSize);
        std::memcpy(mt.pbFormat + baseSize, masks, sizeof(masks));
    } else if (mt.formattype == FORMAT_VideoInfo2) {
        const size_t baseSize = sizeof(VIDEOINFOHEADER2);
        VIDEOINFOHEADER2 saved = *reinterpret_cast<const VIDEOINFOHEADER2*>(mt.pbFormat);
        mt.AllocFormatBuffer(static_cast<ULONG>(baseSize + sizeof(masks)));
        std::memcpy(mt.pbFormat, &saved, baseSize);
        std::memcpy(mt.pbFormat + baseSize, masks, sizeof(masks));
    }
    CopyMediaType(pmt, &mt);
}

std::wstring Subtype2String(const GUID& subtype)
{
    if (subtype == vsfm_guid::MEDIASUBTYPE_NV12) return L"NV12";
    if (subtype == vsfm_guid::MEDIASUBTYPE_P010) return L"P010";
    if (subtype == vsfm_guid::MEDIASUBTYPE_P016) return L"P016";
    if (subtype == vsfm_guid::MEDIASUBTYPE_I420) return L"I420";
    if (subtype == MEDIASUBTYPE_YV12) return L"YV12";
    if (subtype == MEDIASUBTYPE_IYUV) return L"IYUV";
    if (subtype == MEDIASUBTYPE_YUY2) return L"YUY2";
    if (subtype == MEDIASUBTYPE_RGB32) return L"RGB32";
    if (subtype == MEDIASUBTYPE_ARGB32) return L"ARGB32";
    if (subtype == MEDIASUBTYPE_RGB24) return L"RGB24";
    if (subtype == MEDIASUBTYPE_RGB565) return L"RGB565";
    if (subtype == MEDIASUBTYPE_RGB555) return L"RGB555";
    return L"Unknown";
}

unsigned __int64 GetFileVersion(LPCWSTR fn)
{
    if (!fn)
        return 0;
    DWORD dummy = 0;
    DWORD len = GetFileVersionInfoSizeW(fn, &dummy);
    if (!len)
        return 0;
    std::vector<BYTE> buf(len);
    VS_FIXEDFILEINFO* pvsf = nullptr;
    UINT uLen = 0;
    if (GetFileVersionInfoW(fn, 0, len, buf.data())
        && VerQueryValueW(buf.data(), L"\\", reinterpret_cast<void**>(&pvsf), &uLen)
        && pvsf) {
        return (static_cast<unsigned __int64>(pvsf->dwFileVersionMS) << 32) | pvsf->dwFileVersionLS;
    }
    return 0;
}

std::wstring ISO6392ToLanguage(LPCSTR code)
{
    if (!code || !code[0])
        return L"";
    char tmp[4] = {};
    for (int i = 0; i < 3 && code[i]; i++)
        tmp[i] = static_cast<char>(code[i] >= 'A' && code[i] <= 'Z' ? code[i] + 32 : code[i]);
    for (const auto& e : kIsoLangs) {
        if (std::strcmp(e.iso6392, tmp) == 0) {
            std::wstring w;
            for (const char* p = e.name; *p; ++p)
                w.push_back(static_cast<wchar_t>(static_cast<unsigned char>(*p)));
            return w;
        }
    }
    return L"";
}

LCID ISO6392ToLcid(LPCSTR code)
{
    if (!code || !code[0])
        return 0;
    char tmp[4] = {};
    for (int i = 0; i < 3 && code[i]; i++)
        tmp[i] = static_cast<char>(code[i] >= 'A' && code[i] <= 'Z' ? code[i] + 32 : code[i]);
    for (const auto& e : kIsoLangs) {
        if (std::strcmp(e.iso6392, tmp) == 0)
            return e.lcid;
    }
    return 0;
}

void GetSubFileNames(const std::wstring& fnIn, const std::vector<std::wstring>& paths,
                     std::vector<std::wstring>& ret)
{
    ret.clear();
    if (fnIn.empty())
        return;

    static const wchar_t* const kExts[2][7] = {
        {L".srt", L".sub", L".smi", L".psb", L".ssa", L".ass", L".idx"},
        {L".*.srt", L".*.sub", L".*.smi", L".*.psb", L".*.ssa", L".*.ass", L".*.dummyidx"},
    };

    std::wstring fn = fnIn;
    std::replace(fn.begin(), fn.end(), L'\\', L'/');

    if (fn.find(L"http://") != std::wstring::npos || fn.find(L"https://") != std::wstring::npos)
        return;

    size_t slash = fn.rfind(L'/');
    size_t l = (slash == std::wstring::npos) ? 0 : slash + 1;
    size_t dot = fn.rfind(L'.');
    size_t l2 = (dot == std::wstring::npos || dot < l) ? fn.size() : dot;

    std::wstring orgpath = fn.substr(0, l);
    std::wstring title = fn.substr(l, l2 - l);
    if (title.empty())
        return;

    // If the caller passed a direct subtitle file path that exists on disk, include it directly.
    DWORD directAttr = GetFileAttributesW(fnIn.c_str());
    bool isDirectSub = false;
    if (directAttr != INVALID_FILE_ATTRIBUTES && !(directAttr & FILE_ATTRIBUTE_DIRECTORY) && dot != std::wstring::npos) {
        std::wstring ext = fn.substr(dot);
        for (wchar_t& ch : ext)
            ch = static_cast<wchar_t>(std::towlower(ch));
        for (const wchar_t* e : kExts[0]) {
            if (ext == e) {
                isDirectSub = true;
                break;
            }
        }
    }
    if (isDirectSub) {
        std::wstring norm = fnIn;
        std::replace(norm.begin(), norm.end(), L'/', L'\\');
        ret.push_back(norm);
        return;
    }

    for (const std::wstring& rawPath : paths) {
        std::wstring path = rawPath;
        std::replace(path.begin(), path.end(), L'\\', L'/');
        if (!path.empty() && path.back() != L'/')
            path.push_back(L'/');
        if (path.find(L':') == std::wstring::npos && path.rfind(L"//", 0) != 0)
            path = orgpath + path;

        size_t pos;
        while ((pos = path.find(L"/./")) != std::wstring::npos)
            path.replace(pos, 3, L"/");
        std::replace(path.begin(), path.end(), L'/', L'\\');

        WIN32_FIND_DATAW wfd;
        HANDLE hFind = FindFirstFileW((path + title + L"*").c_str(), &wfd);
        if (hFind == INVALID_HANDLE_VALUE)
            continue;
        FindClose(hFind);

        for (int j = 0; j < 2; j++) {
            for (const wchar_t* extPat : kExts[j]) {
                hFind = FindFirstFileW((path + title + extPat).c_str(), &wfd);
                if (hFind == INVALID_HANDLE_VALUE)
                    continue;
                do {
                    if (wfd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                        continue;
                    std::wstring found = path + wfd.cFileName;
                    bool dup = false;
                    for (const auto& existing : ret) {
                        if (_wcsicmp(existing.c_str(), found.c_str()) == 0) {
                            dup = true;
                            break;
                        }
                    }
                    if (!dup)
                        ret.push_back(found);
                } while (FindNextFileW(hFind, &wfd));
                FindClose(hFind);
            }
        }
    }

    std::sort(ret.begin(), ret.end(), [](const std::wstring& a, const std::wstring& b) {
        return _wcsicmp(a.c_str(), b.c_str()) < 0;
    });
}

//
// Portable pixel blitters (x86 / x64 / ARM64)
//

bool BitBltFromI420ToI420(int w, int h, BYTE* dsty, BYTE* dstu, BYTE* dstv, int dstpitch,
                          const BYTE* srcy, const BYTE* srcu, const BYTE* srcv, int srcpitch)
{
    if (w <= 0 || h <= 0 || (w & 1))
        return false;

    if (w == srcpitch && w == dstpitch) {
        std::memcpy(dsty, srcy, static_cast<size_t>(h) * srcpitch);
        std::memcpy(dstu, srcu, static_cast<size_t>(h / 2) * (srcpitch / 2));
        std::memcpy(dstv, srcv, static_cast<size_t>(h / 2) * (srcpitch / 2));
        return true;
    }

    int rowY = (std::min)(w, (std::min)(std::abs(srcpitch), std::abs(dstpitch)));
    for (int y = 0; y < h; y++, srcy += srcpitch, dsty += dstpitch)
        std::memcpy(dsty, srcy, static_cast<size_t>(rowY));

    srcpitch >>= 1;
    dstpitch >>= 1;
    int rowUV = (std::min)(w >> 1, (std::min)(std::abs(srcpitch), std::abs(dstpitch)));
    for (int y = 0; y < h; y += 2, srcu += srcpitch, dstu += dstpitch)
        std::memcpy(dstu, srcu, static_cast<size_t>(rowUV));
    for (int y = 0; y < h; y += 2, srcv += srcpitch, dstv += dstpitch)
        std::memcpy(dstv, srcv, static_cast<size_t>(rowUV));
    return true;
}

bool BitBltFromI420ToYUY2(int w, int h, BYTE* dst, int dstpitch,
                          const BYTE* srcy, const BYTE* srcu, const BYTE* srcv, int srcpitch,
                          bool /*fInterlaced*/)
{
    if (w <= 0 || h <= 0 || (w & 1) || (h & 1))
        return false;
    if (srcpitch == 0)
        srcpitch = w;
    const int pitchUV = srcpitch / 2;

    for (int y = 0; y < h; y++) {
        WORD* dstw = reinterpret_cast<WORD*>(dst + y * dstpitch);
        const BYTE* sy = srcy + y * srcpitch;
        const BYTE* su = srcu + (y >> 1) * pitchUV;
        const BYTE* sv = srcv + (y >> 1) * pitchUV;
        for (int x = 0; x < w; x += 2) {
            *dstw++ = static_cast<WORD>((static_cast<WORD>(su[x >> 1]) << 8) | sy[x]);
            *dstw++ = static_cast<WORD>((static_cast<WORD>(sv[x >> 1]) << 8) | sy[x + 1]);
        }
    }
    return true;
}

bool BitBltFromI420ToRGB(int w, int h, BYTE* dst, int dstpitch, int dbpp,
                         const BYTE* srcy, const BYTE* srcu, const BYTE* srcv, int srcpitch)
{
    if (w <= 0 || h <= 0 || (w & 1) || (h & 1))
        return false;
    if (dbpp != 16 && dbpp != 24 && dbpp != 32)
        return false;

    const int step = dbpp >> 3;
    const int pitchUV = srcpitch / 2;
    for (int y = 0; y < h; y++) {
        const BYTE* sy = srcy + y * srcpitch;
        const BYTE* su = srcu + (y >> 1) * pitchUV;
        const BYTE* sv = srcv + (y >> 1) * pitchUV;
        BYTE* d = dst + y * dstpitch;
        for (int x = 0; x < w; x++, d += step) {
            BYTE r, g, b;
            YuvToRgbPixel(sy[x], su[x >> 1], sv[x >> 1], r, g, b);
            WriteRgbPixel(d, dbpp, r, g, b);
        }
    }
    return true;
}

bool BitBltFromNV12ToYUY2(int w, int h, BYTE* dst, int dstpitch,
                          const BYTE* srcy, const BYTE* srcuv, int srcpitch)
{
    if (!dst || !srcy || !srcuv || dstpitch == 0 || w <= 0 || h <= 0 || (w & 1) || (h & 1))
        return false;
    if (srcpitch == 0)
        srcpitch = w;

    for (int y = 0; y < h; y++) {
        WORD* dstw = reinterpret_cast<WORD*>(dst + static_cast<ptrdiff_t>(y) * dstpitch);
        const BYTE* sy = srcy + static_cast<ptrdiff_t>(y) * srcpitch;
        const BYTE* suv = srcuv + static_cast<ptrdiff_t>(y >> 1) * srcpitch;
        for (int x = 0; x < w; x += 2) {
            *dstw++ = static_cast<WORD>((static_cast<WORD>(suv[x]) << 8) | sy[x]);
            *dstw++ = static_cast<WORD>((static_cast<WORD>(suv[x + 1]) << 8) | sy[x + 1]);
        }
    }
    return true;
}

bool BitBltFromNV12ToRGB(int w, int h, BYTE* dst, int dstpitch, int dbpp,
                         const BYTE* srcy, const BYTE* srcuv, int srcpitch)
{
    if (!dst || !srcy || !srcuv || dstpitch == 0 || w <= 0 || h <= 0 || (w & 1) || (h & 1))
        return false;
    if (dbpp != 16 && dbpp != 24 && dbpp != 32)
        return false;
    if (srcpitch == 0)
        srcpitch = w;

    const int step = dbpp >> 3;
    for (int y = 0; y < h; y++) {
        const BYTE* sy = srcy + static_cast<ptrdiff_t>(y) * srcpitch;
        const BYTE* suv = srcuv + static_cast<ptrdiff_t>(y >> 1) * srcpitch;
        BYTE* d = dst + static_cast<ptrdiff_t>(y) * dstpitch;
        for (int x = 0; x < w; x++, d += step) {
            const int uvIdx = x & ~1;
            BYTE r, g, b;
            YuvToRgbPixel(sy[x], suv[uvIdx], suv[uvIdx + 1], r, g, b);
            WriteRgbPixel(d, dbpp, r, g, b);
        }
    }
    return true;
}

bool BitBltFromP010ToYUY2(int w, int h, BYTE* dst, int dstpitch,
                          const BYTE* srcy, const BYTE* srcuv, int srcpitch)
{
    if (!dst || !srcy || !srcuv || dstpitch == 0 || w <= 0 || h <= 0 || (w & 1) || (h & 1))
        return false;
    if (srcpitch == 0)
        srcpitch = w * 2;

    for (int y = 0; y < h; y++) {
        WORD* dstw = reinterpret_cast<WORD*>(dst + static_cast<ptrdiff_t>(y) * dstpitch);
        const WORD* sy = reinterpret_cast<const WORD*>(srcy + static_cast<ptrdiff_t>(y) * srcpitch);
        const WORD* suv = reinterpret_cast<const WORD*>(srcuv + static_cast<ptrdiff_t>(y >> 1) * srcpitch);
        for (int x = 0; x < w; x += 2) {
            *dstw++ = static_cast<WORD>((suv[x] & 0xFF00u) | (sy[x] >> 8));
            *dstw++ = static_cast<WORD>((suv[x + 1] & 0xFF00u) | (sy[x + 1] >> 8));
        }
    }
    return true;
}

bool BitBltFromP010ToRGB(int w, int h, BYTE* dst, int dstpitch, int dbpp,
                         const BYTE* srcy, const BYTE* srcuv, int srcpitch)
{
    if (!dst || !srcy || !srcuv || dstpitch == 0 || w <= 0 || h <= 0 || (w & 1) || (h & 1))
        return false;
    if (dbpp != 16 && dbpp != 24 && dbpp != 32)
        return false;
    if (srcpitch == 0)
        srcpitch = w * 2;

    const int step = dbpp >> 3;
    for (int y = 0; y < h; y++) {
        const WORD* sy = reinterpret_cast<const WORD*>(srcy + static_cast<ptrdiff_t>(y) * srcpitch);
        const WORD* suv = reinterpret_cast<const WORD*>(srcuv + static_cast<ptrdiff_t>(y >> 1) * srcpitch);
        BYTE* d = dst + static_cast<ptrdiff_t>(y) * dstpitch;
        for (int x = 0; x < w; x++, d += step) {
            const int uvIdx = x & ~1;
            BYTE r, g, b;
            YuvToRgbPixel(sy[x] >> 8, suv[uvIdx] >> 8, suv[uvIdx + 1] >> 8, r, g, b);
            WriteRgbPixel(d, dbpp, r, g, b);
        }
    }
    return true;
}

bool BitBltFromYUY2ToYUY2(int w, int h, BYTE* dst, int dstpitch, const BYTE* src, int srcpitch)
{
    if (w <= 0 || h <= 0)
        return false;
    const int rowBytes = (std::min)(w * 2, (std::min)(std::abs(srcpitch), std::abs(dstpitch)));
    for (int y = 0; y < h; y++, src += srcpitch, dst += dstpitch)
        std::memcpy(dst, src, static_cast<size_t>(rowBytes));
    return true;
}

bool BitBltFromYUY2ToRGB(int w, int h, BYTE* dst, int dstpitch, int dbpp, const BYTE* src, int srcpitch)
{
    if (w <= 0 || h <= 0 || (w & 1))
        return false;
    if (dbpp != 16 && dbpp != 24 && dbpp != 32)
        return false;

    const int step = dbpp >> 3;
    for (int y = 0; y < h; y++, src += srcpitch, dst += dstpitch) {
        const BYTE* s = src;
        BYTE* d = dst;
        for (int x = 0; x < w; x += 2, s += 4, d += step * 2) {
            BYTE r, g, b;
            YuvToRgbPixel(s[0], s[1], s[3], r, g, b);
            WriteRgbPixel(d, dbpp, r, g, b);
            YuvToRgbPixel(s[2], s[1], s[3], r, g, b);
            WriteRgbPixel(d + step, dbpp, r, g, b);
        }
    }
    return true;
}

bool BitBltFromRGBToRGB(int w, int h, BYTE* dst, int dstpitch, int dbpp,
                        const BYTE* src, int srcpitch, int sbpp)
{
    if (w <= 0 || h <= 0)
        return false;

    if (dbpp == sbpp) {
        int rowbytes = (w * dbpp) >> 3;
        if (rowbytes > 0 && rowbytes == srcpitch && rowbytes == dstpitch) {
            std::memcpy(dst, src, static_cast<size_t>(h) * rowbytes);
        } else {
            for (int y = 0; y < h; y++, src += srcpitch, dst += dstpitch)
                std::memcpy(dst, src, static_cast<size_t>(rowbytes));
        }
        return true;
    }

    if ((sbpp != 16 && sbpp != 24 && sbpp != 32) || (dbpp != 16 && dbpp != 24 && dbpp != 32))
        return false;

    for (int y = 0; y < h; y++, src += srcpitch, dst += dstpitch) {
        const BYTE* s = src;
        BYTE* d = dst;
        for (int x = 0; x < w; x++) {
            BYTE r = 0, g = 0, b = 0;
            if (sbpp == 32) {
                b = s[0]; g = s[1]; r = s[2];
                s += 4;
            } else if (sbpp == 24) {
                b = s[0]; g = s[1]; r = s[2];
                s += 3;
            } else {
                WORD p = *reinterpret_cast<const WORD*>(s);
                r = static_cast<BYTE>((p >> 8) & 0xf8);
                g = static_cast<BYTE>((p >> 3) & 0xfc);
                b = static_cast<BYTE>((p << 3) & 0xf8);
                s += 2;
            }
            WriteRgbPixel(d, dbpp, r, g, b);
            d += (dbpp >> 3);
        }
    }
    return true;
}

void AvgLines8(BYTE* dst, DWORD h, DWORD pitch, DWORD rowBytes)
{
    if (h <= 1 || rowBytes == 0)
        return;
    for (DWORD y = 0; y + 2 < h; y += 2) {
        const BYTE* r0 = dst + y * pitch;
        BYTE* r1 = dst + (y + 1) * pitch;
        const BYTE* r2 = dst + (y + 2) * pitch;
        for (DWORD x = 0; x < rowBytes; x++)
            r1[x] = static_cast<BYTE>((r0[x] + r2[x] + 1) >> 1);
    }
    if (!(h & 1) && h >= 2)
        std::memcpy(dst + (h - 1) * pitch, dst + (h - 2) * pitch, rowBytes);
}

void AvgLines555(BYTE* dst, DWORD h, DWORD pitch, DWORD rowBytes)
{
    if (h <= 1 || rowBytes < 2)
        return;
    const DWORD count = rowBytes / 2;
    for (DWORD y = 0; y + 2 < h; y += 2) {
        const WORD* r0 = reinterpret_cast<const WORD*>(dst + y * pitch);
        WORD* r1 = reinterpret_cast<WORD*>(dst + (y + 1) * pitch);
        const WORD* r2 = reinterpret_cast<const WORD*>(dst + (y + 2) * pitch);
        for (DWORD x = 0; x < count; x++) {
            r1[x] = static_cast<WORD>(
                ((((r0[x] & 0x7c00) + (r2[x] & 0x7c00)) >> 1) & 0x7c00)
                | ((((r0[x] & 0x03e0) + (r2[x] & 0x03e0)) >> 1) & 0x03e0)
                | ((((r0[x] & 0x001f) + (r2[x] & 0x001f)) >> 1) & 0x001f));
        }
    }
    if (!(h & 1) && h >= 2)
        std::memcpy(dst + (h - 1) * pitch, dst + (h - 2) * pitch, count * 2);
}

void AvgLines565(BYTE* dst, DWORD h, DWORD pitch, DWORD rowBytes)
{
    if (h <= 1 || rowBytes < 2)
        return;
    const DWORD count = rowBytes / 2;
    for (DWORD y = 0; y + 2 < h; y += 2) {
        const WORD* r0 = reinterpret_cast<const WORD*>(dst + y * pitch);
        WORD* r1 = reinterpret_cast<WORD*>(dst + (y + 1) * pitch);
        const WORD* r2 = reinterpret_cast<const WORD*>(dst + (y + 2) * pitch);
        for (DWORD x = 0; x < count; x++) {
            r1[x] = static_cast<WORD>(
                ((((r0[x] & 0xf800) + (r2[x] & 0xf800)) >> 1) & 0xf800)
                | ((((r0[x] & 0x07e0) + (r2[x] & 0x07e0)) >> 1) & 0x07e0)
                | ((((r0[x] & 0x001f) + (r2[x] & 0x001f)) >> 1) & 0x001f));
        }
    }
    if (!(h & 1) && h >= 2)
        std::memcpy(dst + (h - 1) * pitch, dst + (h - 2) * pitch, count * 2);
}

std::wstring GetCurrentProcessExeNameLower()
{
    wchar_t buf[MAX_PATH] = {};
    DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring s(buf, len);
    std::replace(s.begin(), s.end(), L'\\', L'/');
    size_t pos = s.rfind(L'/');
    if (pos != std::wstring::npos)
        s = s.substr(pos + 1);
    for (wchar_t& c : s)
        c = static_cast<wchar_t>(std::towlower(c));
    return s;
}

} // namespace vsfm_dshow
