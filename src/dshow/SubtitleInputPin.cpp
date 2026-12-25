/*
 *  Embedded DirectShow subtitle input pin.
 *
 *  This Program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2, or (at your option)
 *  any later version.
 */

#include "SubtitleInputPin.h"
#include "dsutil/DSUtil.h"

#include <cwctype>

using namespace vsfm_dshow;

namespace {

std::wstring ToLowerW(LPCWSTR s)
{
    if (!s)
        return L"";
    std::wstring out(s);
    for (wchar_t& c : out)
        c = static_cast<wchar_t>(std::towlower(c));
    return out;
}

bool EndsWithW(const std::wstring& s, const wchar_t* suffix)
{
    const size_t slen = std::wcslen(suffix);
    return s.size() >= slen && s.compare(s.size() - slen, slen, suffix) == 0;
}

bool IsPngData(const BYTE* pData, DWORD len)
{
    static const BYTE kPngSig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    return len > sizeof(kPngSig) && std::memcmp(pData, kPngSig, sizeof(kPngSig)) == 0;
}

bool IsFontAttachment(LPCWSTR name, LPCWSTR mime, const BYTE* pData, DWORD len)
{
    if (!pData || len < 12)
        return false;

    const std::wstring lowerName = ToLowerW(name);
    if (EndsWithW(lowerName, L".ttf") || EndsWithW(lowerName, L".otf")
        || EndsWithW(lowerName, L".ttc") || EndsWithW(lowerName, L".otc"))
        return true;

    const std::wstring lowerMime = ToLowerW(mime);
    if (lowerMime.find(L"truetype") != std::wstring::npos
        || lowerMime.find(L"opentype") != std::wstring::npos
        || lowerMime.find(L"font") != std::wstring::npos)
        return true;

    // SFNT / TrueType Collection magic bytes.
    if ((pData[0] == 0x00 && pData[1] == 0x01 && pData[2] == 0x00 && pData[3] == 0x00)
        || std::memcmp(pData, "OTTO", 4) == 0
        || std::memcmp(pData, "ttcf", 4) == 0
        || std::memcmp(pData, "true", 4) == 0)
        return true;

    return false;
}

/* DirectWrite's IDWriteLocalFontFileLoader cannot see GDI memory fonts loaded
 * by splitters (AddFontMemResourceEx). Forward both PNGs and embedded fonts
 * from the splitter's IDSMResourceBag into the FreeType core. */
void ForwardContainerResources(IFilterGraph* pGraph, VsfmCoreSub* core)
{
    if (!pGraph)
        return;

    ComPtr<IEnumFilters> pEF;
    if (FAILED(pGraph->EnumFilters(&pEF)) || !pEF)
        return;

    for (ComPtr<IBaseFilter> pBF; pEF->Next(1, &pBF, nullptr) == S_OK; pBF = nullptr) {
        ComPtr<IDSMResourceBag> pRB = pBF.As<IDSMResourceBag>();
        if (!pRB)
            continue;

        const DWORD count = pRB->ResGetCount();
        for (DWORD i = 0; i < count; i++) {
            BSTR name = nullptr, desc = nullptr, mime = nullptr;
            BYTE* pData = nullptr;
            DWORD len = 0;
            DWORD_PTR tag = 0;
            if (SUCCEEDED(pRB->ResGet(i, &name, &desc, &mime, &pData, &len, &tag)) && pData && len > 0) {
                if (core && IsPngData(pData, len) && name)
                    vsfm_core_add_attached_image(core, name, pData, len);
                else if (IsFontAttachment(name, mime, pData, len))
                    vsfm_core_add_memory_font(pData, len);
            }
            if (pData) CoTaskMemFree(pData);
            if (name) SysFreeString(name);
            if (desc) SysFreeString(desc);
            if (mime) SysFreeString(mime);
        }
    }
}

} // namespace

CSubtitleInputPin::CSubtitleInputPin(CBaseFilter* pFilter, CCritSec* pLock, HRESULT* phr)
    : CBaseInputPin(NAME("CSubtitleInputPin"), pFilter, pLock, phr, L"Input")
{
    m_bCanReconnectWhenActive = TRUE;
}

HRESULT CSubtitleInputPin::CheckMediaType(const CMediaType* pmt)
{
    if (!pmt)
        return E_POINTER;

    const bool ok =
        (pmt->majortype == MEDIATYPE_Text
         && (pmt->subtype == MEDIASUBTYPE_NULL || pmt->subtype == FOURCCMap(static_cast<DWORD>(0))))
        || (pmt->majortype == vsfm_guid::MEDIATYPE_Subtitle
            && (pmt->subtype == vsfm_guid::MEDIASUBTYPE_UTF8
                || pmt->subtype == vsfm_guid::MEDIASUBTYPE_SSA
                || pmt->subtype == vsfm_guid::MEDIASUBTYPE_ASS
                || pmt->subtype == vsfm_guid::MEDIASUBTYPE_ASS2
                || pmt->subtype == vsfm_guid::MEDIASUBTYPE_VOBSUB));

    return ok ? S_OK : E_FAIL;
}

HRESULT CSubtitleInputPin::CompleteConnect(IPin* pReceivePin)
{
    VsfmCoreSub* core = nullptr;

    if (m_mt.majortype == MEDIATYPE_Text) {
        std::wstring name = GetPinName(pReceivePin) + L" (embedded)";
        core = vsfm_core_create_text_stream(nullptr, 0, 0, name.c_str(), 0);
        if (!core)
            return E_FAIL;
        ForwardContainerResources(m_pFilter ? m_pFilter->GetFilterGraph() : nullptr, core);
    } else if (m_mt.majortype == vsfm_guid::MEDIATYPE_Subtitle) {
        const auto* psi = (m_mt.pbFormat && m_mt.cbFormat >= sizeof(DWORD))
            ? reinterpret_cast<const SUBTITLEINFO*>(m_mt.pbFormat) : nullptr;
        DWORD dwOffset = 0;
        std::wstring name;
        LCID lcid = 0;

        if (psi && m_mt.cbFormat >= sizeof(SUBTITLEINFO)) {
            dwOffset = psi->dwOffset;
            name = ISO6392ToLanguage(psi->IsoLang);
            lcid = ISO6392ToLcid(psi->IsoLang);
            if (name.empty())
                name = L"Unknown";
            if (psi->TrackName[0]) {
                wchar_t trackBuf[257];
                std::memcpy(trackBuf, psi->TrackName, sizeof(psi->TrackName));
                trackBuf[256] = L'\0';
                if (trackBuf[0]) {
                    name += L" (";
                    name += trackBuf;
                    name += L")";
                }
            }
        } else if (psi) {
            dwOffset = psi->dwOffset;
        }

        const BYTE* header = nullptr;
        size_t headerLen = 0;
        if (m_mt.pbFormat && dwOffset <= m_mt.cbFormat && m_mt.cbFormat > dwOffset) {
            header = m_mt.pbFormat + dwOffset;
            headerLen = m_mt.cbFormat - dwOffset;
        }

        if (m_mt.subtype == vsfm_guid::MEDIASUBTYPE_UTF8
            || m_mt.subtype == vsfm_guid::MEDIASUBTYPE_SSA
            || m_mt.subtype == vsfm_guid::MEDIASUBTYPE_ASS
            || m_mt.subtype == vsfm_guid::MEDIASUBTYPE_ASS2) {
            int sverHint = 0;
            if (m_mt.subtype == vsfm_guid::MEDIASUBTYPE_SSA) sverHint = 4;
            else if (m_mt.subtype == vsfm_guid::MEDIASUBTYPE_ASS) sverHint = 5;
            else if (m_mt.subtype == vsfm_guid::MEDIASUBTYPE_ASS2) sverHint = 6;

            core = vsfm_core_create_text_stream(header, headerLen, sverHint,
                                                name.empty() ? L"Embedded" : name.c_str(),
                                                static_cast<uint32_t>(lcid));
            if (!core)
                return E_FAIL;
            ForwardContainerResources(m_pFilter ? m_pFilter->GetFilterGraph() : nullptr, core);
        } else if (m_mt.subtype == vsfm_guid::MEDIASUBTYPE_VOBSUB) {
            core = vsfm_core_create_vobsub_stream(header, headerLen,
                                                  name.empty() ? L"VobSub" : name.c_str(),
                                                  static_cast<uint32_t>(lcid));
            if (!core)
                return E_FAIL;
        }
    }

    if (!core)
        return E_FAIL;

    ComPtr<CCoreSubStream> subStream(new (std::nothrow) CCoreSubStream(core));
    if (!subStream) {
        vsfm_core_destroy(core);
        return E_OUTOFMEMORY;
    }

    {
        CAutoLock cAutoLock(&m_csReceive);
        m_pSubStream = subStream;
    }

    AddSubStream(subStream.Get());
    return __super::CompleteConnect(pReceivePin);
}

HRESULT CSubtitleInputPin::BreakConnect()
{
    ComPtr<CCoreSubStream> oldSub;
    {
        CAutoLock cAutoLock(&m_csReceive);
        oldSub = std::move(m_pSubStream);
    }
    if (oldSub)
        RemoveSubStream(oldSub.Get());
    return __super::BreakConnect();
}

STDMETHODIMP CSubtitleInputPin::ReceiveConnection(IPin* pConnector, const AM_MEDIA_TYPE* pmt)
{
    if (m_Connected) {
        ComPtr<CCoreSubStream> oldSub;
        {
            CAutoLock cAutoLock(&m_csReceive);
            oldSub = std::move(m_pSubStream);
        }
        if (oldSub)
            RemoveSubStream(oldSub.Get());
        m_Connected->Release();
        m_Connected = nullptr;
    }
    return __super::ReceiveConnection(pConnector, pmt);
}

ComPtr<ISubStream> CSubtitleInputPin::GetSubStream()
{
    CAutoLock cAutoLock(&m_csReceive);
    return ComPtr<ISubStream>(m_pSubStream.Get());
}

STDMETHODIMP CSubtitleInputPin::NewSegment(REFERENCE_TIME tStart, REFERENCE_TIME tStop, double dRate)
{
    CAutoLock cAutoLock(&m_csReceive);
    if (m_pSubStream && m_pSubStream->Core())
        vsfm_core_clear_stream(m_pSubStream->Core());
    return __super::NewSegment(tStart, tStop, dRate);
}

STDMETHODIMP CSubtitleInputPin::Receive(IMediaSample* pSample)
{
    HRESULT hr = __super::Receive(pSample);
    if (FAILED(hr))
        return hr;

    REFERENCE_TIME tStart = 0, tStop = 0;
    pSample->GetTime(&tStart, &tStop);
    tStart += m_tStart;
    tStop += m_tStart;

    BYTE* pData = nullptr;
    hr = pSample->GetPointer(&pData);
    if (FAILED(hr) || !pData)
        return hr;

    const long len = pSample->GetActualDataLength();
    if (len <= 0)
        return S_OK;

    int changed = 0;
    ComPtr<CCoreSubStream> subStream;
    {
        CAutoLock cAutoLock(&m_csReceive);
        subStream = m_pSubStream;
        if (!subStream || !subStream->Core())
            return S_OK;

        VsfmCoreSub* core = subStream->Core();
        if (m_mt.majortype == MEDIATYPE_Text) {
            if (len >= 5 && std::memcmp(pData, "GAB1", 4) == 0)
                changed = vsfm_core_push_packet(core, VSFM_PKT_GAB1, tStart, tStop, pData, static_cast<size_t>(len));
            else if (len >= 5 && std::memcmp(pData, "GAB2", 4) == 0)
                changed = vsfm_core_push_packet(core, VSFM_PKT_GAB2, tStart, tStop, pData, static_cast<size_t>(len));
            else
                changed = vsfm_core_push_packet(core, VSFM_PKT_PLAIN_A, tStart, tStop, pData, static_cast<size_t>(len));
        } else if (m_mt.majortype == vsfm_guid::MEDIATYPE_Subtitle) {
            if (m_mt.subtype == vsfm_guid::MEDIASUBTYPE_UTF8)
                changed = vsfm_core_push_packet(core, VSFM_PKT_UTF8, tStart, tStop, pData, static_cast<size_t>(len));
            else if (m_mt.subtype == vsfm_guid::MEDIASUBTYPE_SSA || m_mt.subtype == vsfm_guid::MEDIASUBTYPE_ASS)
                changed = vsfm_core_push_packet(core, VSFM_PKT_SSA, tStart, tStop, pData, static_cast<size_t>(len));
            else if (m_mt.subtype == vsfm_guid::MEDIASUBTYPE_ASS2)
                changed = vsfm_core_push_packet(core, VSFM_PKT_ASS2, tStart, tStop, pData, static_cast<size_t>(len));
            else if (m_mt.subtype == vsfm_guid::MEDIASUBTYPE_VOBSUB)
                changed = vsfm_core_push_packet(core, VSFM_PKT_VOBSUB, tStart, tStop, pData, static_cast<size_t>(len));
        }
    }

    if (changed)
        InvalidateSubtitle(tStart, subStream.Get());

    return S_OK;
}
