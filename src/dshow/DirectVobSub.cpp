/*
 *	Copyright (C) 2003-2006 Gabest
 *	http://www.gabest.org
 *
 *  This Program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2, or (at your option)
 *  any later version.
 */

#include "DirectVobSub.h"

using namespace vsfm_dshow;

namespace {

const wchar_t* kSecGeneral = L"General";
const wchar_t* kSecText    = L"Text Settings";
const wchar_t* kSecVobSub  = L"VobSub Settings";
const wchar_t* kSecTiming  = L"Timing";

} // namespace

CDirectVobSub::CDirectVobSub()
{
    m_iSelectedLanguage = 0;
    m_fHideSubtitles = !!RegReadInt(kSecGeneral, L"Hide", 0);
    m_fDoPreBuffering = !!RegReadInt(kSecGeneral, L"DoPreBuffering", 0);
    m_fOverridePlacement = !!RegReadInt(kSecText, L"OverridePlacement", 0);
    m_PlacementXperc = static_cast<int>(RegReadInt(kSecText, L"Xperc", 50));
    m_PlacementYperc = static_cast<int>(RegReadInt(kSecText, L"Yperc", 90));
    m_fBufferVobSub = !!RegReadInt(kSecVobSub, L"Buffer", 1);
    m_fOnlyShowForcedVobSubs = !!RegReadInt(kSecVobSub, L"OnlyShowForcedSubs", 0);
    m_fPolygonize = !!RegReadInt(kSecVobSub, L"Polygonize", 0);
    m_fAdvancedRenderer = true;
    m_fFlipPicture = !!RegReadInt(kSecGeneral, L"FlipPicture", 0);
    m_fFlipSubtitles = !!RegReadInt(kSecGeneral, L"FlipSubtitles", 0);
    m_fOSD = !!RegReadInt(kSecGeneral, L"ShowOSDStats", 0);
    m_fSaveFullPath = !!RegReadInt(kSecGeneral, L"SaveFullPath", 0);
    m_nReloaderDisableCount = RegReadInt(kSecGeneral, L"DisableReloader", 0) ? 1 : 0;
    m_SubtitleDelay = static_cast<int>(RegReadInt(kSecTiming, L"SubtitleDelay", 0));
    m_SubtitleSpeedMul = static_cast<int>(RegReadInt(kSecTiming, L"SubtitleSpeedMul", 1000));
    m_SubtitleSpeedDiv = static_cast<int>(RegReadInt(kSecTiming, L"SubtitleSpeedDiv", 1000));
    if (m_SubtitleSpeedDiv <= 0)
        m_SubtitleSpeedDiv = 1000;
    m_fMediaFPSEnabled = !!RegReadInt(kSecTiming, L"MediaFPSEnabled", 0);
    m_ePARCompensationType = static_cast<VsfmPARCompensationType>(
        RegReadInt(kSecText, L"AutoPARCompensation", 0));

    m_MediaFPS = 25.0;
    double storedFps = 25.0;
    if (RegReadBinary(kSecTiming, L"MediaFPS", &storedFps, sizeof(storedFps)) && storedFps > 0.0)
        m_MediaFPS = storedFps;

    m_ZoomRect.left = m_ZoomRect.top = 0.0f;
    m_ZoomRect.right = m_ZoomRect.bottom = 1.0f;
    m_fForced = false;
}

CDirectVobSub::~CDirectVobSub()
{
    CAutoLock cAutoLock(&m_propsLock);
}

STDMETHODIMP CDirectVobSub::get_FileName(WCHAR* fn)
{
    CAutoLock cAutoLock(&m_propsLock);
    if (!fn)
        return E_POINTER;
    wcsncpy_s(fn, MAX_PATH, m_FileName.c_str(), _TRUNCATE);
    return S_OK;
}

STDMETHODIMP CDirectVobSub::put_FileName(WCHAR* fn)
{
    CAutoLock cAutoLock(&m_propsLock);
    if (!fn)
        return E_POINTER;
    if (_wcsicmp(m_FileName.c_str(), fn) == 0)
        return S_FALSE;
    m_FileName = fn;
    return S_OK;
}

STDMETHODIMP CDirectVobSub::get_LanguageCount(int* nLangs)
{
    CAutoLock cAutoLock(&m_propsLock);
    return nLangs ? (*nLangs = 0, S_OK) : E_POINTER;
}

STDMETHODIMP CDirectVobSub::get_LanguageName(int /*iLanguage*/, WCHAR** /*ppName*/)
{
    return S_OK;
}

STDMETHODIMP CDirectVobSub::get_SelectedLanguage(int* iSelected)
{
    CAutoLock cAutoLock(&m_propsLock);
    return iSelected ? (*iSelected = m_iSelectedLanguage, S_OK) : E_POINTER;
}

STDMETHODIMP CDirectVobSub::put_SelectedLanguage(int iSelected)
{
    int nCount = 0;
    if (FAILED(get_LanguageCount(&nCount)) || iSelected < 0 || iSelected >= nCount)
        return E_FAIL;

    CAutoLock cAutoLock(&m_propsLock);
    if (m_iSelectedLanguage == iSelected)
        return S_FALSE;

    m_iSelectedLanguage = iSelected;
    return S_OK;
}

STDMETHODIMP CDirectVobSub::get_HideSubtitles(bool* fHideSubtitles)
{
    CAutoLock cAutoLock(&m_propsLock);
    return fHideSubtitles ? (*fHideSubtitles = m_fHideSubtitles, S_OK) : E_POINTER;
}

STDMETHODIMP CDirectVobSub::put_HideSubtitles(bool fHideSubtitles)
{
    CAutoLock cAutoLock(&m_propsLock);
    if (m_fHideSubtitles == fHideSubtitles)
        return S_FALSE;
    m_fHideSubtitles = fHideSubtitles;
    return S_OK;
}

STDMETHODIMP CDirectVobSub::get_PreBuffering(bool* fDoPreBuffering)
{
    CAutoLock cAutoLock(&m_propsLock);
    return fDoPreBuffering ? (*fDoPreBuffering = m_fDoPreBuffering, S_OK) : E_POINTER;
}

STDMETHODIMP CDirectVobSub::put_PreBuffering(bool fDoPreBuffering)
{
    CAutoLock cAutoLock(&m_propsLock);
    if (m_fDoPreBuffering == fDoPreBuffering)
        return S_FALSE;
    m_fDoPreBuffering = fDoPreBuffering;
    return S_OK;
}

STDMETHODIMP CDirectVobSub::get_Placement(bool* fOverridePlacement, int* xperc, int* yperc)
{
    CAutoLock cAutoLock(&m_propsLock);
    if (fOverridePlacement) *fOverridePlacement = m_fOverridePlacement;
    if (xperc) *xperc = m_PlacementXperc;
    if (yperc) *yperc = m_PlacementYperc;
    return S_OK;
}

STDMETHODIMP CDirectVobSub::put_Placement(bool fOverridePlacement, int xperc, int yperc)
{
    CAutoLock cAutoLock(&m_propsLock);
    if (m_fOverridePlacement == fOverridePlacement && m_PlacementXperc == xperc && m_PlacementYperc == yperc)
        return S_FALSE;
    m_fOverridePlacement = fOverridePlacement;
    m_PlacementXperc = xperc;
    m_PlacementYperc = yperc;
    return S_OK;
}

STDMETHODIMP CDirectVobSub::get_VobSubSettings(bool* fBuffer, bool* fOnlyShowForcedSubs, bool* fPolygonize)
{
    CAutoLock cAutoLock(&m_propsLock);
    if (fBuffer) *fBuffer = m_fBufferVobSub;
    if (fOnlyShowForcedSubs) *fOnlyShowForcedSubs = m_fOnlyShowForcedVobSubs;
    if (fPolygonize) *fPolygonize = m_fPolygonize;
    return S_OK;
}

STDMETHODIMP CDirectVobSub::put_VobSubSettings(bool fBuffer, bool fOnlyShowForcedSubs, bool fPolygonize)
{
    CAutoLock cAutoLock(&m_propsLock);
    if (m_fBufferVobSub == fBuffer && m_fOnlyShowForcedVobSubs == fOnlyShowForcedSubs && m_fPolygonize == fPolygonize)
        return S_FALSE;
    m_fBufferVobSub = fBuffer;
    m_fOnlyShowForcedVobSubs = fOnlyShowForcedSubs;
    m_fPolygonize = fPolygonize;
    return S_OK;
}

STDMETHODIMP CDirectVobSub::get_TextSettings(void* /*lf*/, int /*lflen*/, COLORREF* /*color*/,
                                             bool* /*fShadow*/, bool* /*fOutline*/, bool* fAdvancedRenderer)
{
    CAutoLock cAutoLock(&m_propsLock);
    if (fAdvancedRenderer)
        *fAdvancedRenderer = m_fAdvancedRenderer;
    return E_NOTIMPL;
}

STDMETHODIMP CDirectVobSub::put_TextSettings(void* /*lf*/, int /*lflen*/, COLORREF /*color*/,
                                             bool /*fShadow*/, bool /*fOutline*/, bool fAdvancedRenderer)
{
    CAutoLock cAutoLock(&m_propsLock);
    m_fAdvancedRenderer = fAdvancedRenderer;
    return E_NOTIMPL;
}

STDMETHODIMP CDirectVobSub::get_Flip(bool* fPicture, bool* fSubtitles)
{
    CAutoLock cAutoLock(&m_propsLock);
    if (fPicture) *fPicture = m_fFlipPicture;
    if (fSubtitles) *fSubtitles = m_fFlipSubtitles;
    return S_OK;
}

STDMETHODIMP CDirectVobSub::put_Flip(bool fPicture, bool fSubtitles)
{
    CAutoLock cAutoLock(&m_propsLock);
    if (m_fFlipPicture == fPicture && m_fFlipSubtitles == fSubtitles)
        return S_FALSE;
    m_fFlipPicture = fPicture;
    m_fFlipSubtitles = fSubtitles;
    return S_OK;
}

STDMETHODIMP CDirectVobSub::get_OSD(bool* fOSD)
{
    CAutoLock cAutoLock(&m_propsLock);
    return fOSD ? (*fOSD = m_fOSD, S_OK) : E_POINTER;
}

STDMETHODIMP CDirectVobSub::put_OSD(bool fOSD)
{
    CAutoLock cAutoLock(&m_propsLock);
    if (m_fOSD == fOSD)
        return S_FALSE;
    m_fOSD = fOSD;
    return S_OK;
}

STDMETHODIMP CDirectVobSub::get_SaveFullPath(bool* fSaveFullPath)
{
    CAutoLock cAutoLock(&m_propsLock);
    return fSaveFullPath ? (*fSaveFullPath = m_fSaveFullPath, S_OK) : E_POINTER;
}

STDMETHODIMP CDirectVobSub::put_SaveFullPath(bool fSaveFullPath)
{
    CAutoLock cAutoLock(&m_propsLock);
    if (m_fSaveFullPath == fSaveFullPath)
        return S_FALSE;
    m_fSaveFullPath = fSaveFullPath;
    return S_OK;
}

STDMETHODIMP CDirectVobSub::get_SubtitleTiming(int* delay, int* speedmul, int* speeddiv)
{
    CAutoLock cAutoLock(&m_propsLock);
    if (delay) *delay = m_SubtitleDelay;
    if (speedmul) *speedmul = m_SubtitleSpeedMul;
    if (speeddiv) *speeddiv = m_SubtitleSpeedDiv;
    return S_OK;
}

STDMETHODIMP CDirectVobSub::put_SubtitleTiming(int delay, int speedmul, int speeddiv)
{
    CAutoLock cAutoLock(&m_propsLock);
    if (m_SubtitleDelay == delay && m_SubtitleSpeedMul == speedmul && m_SubtitleSpeedDiv == speeddiv)
        return S_FALSE;
    m_SubtitleDelay = delay;
    m_SubtitleSpeedMul = speedmul;
    if (speeddiv > 0)
        m_SubtitleSpeedDiv = speeddiv;
    return S_OK;
}

STDMETHODIMP CDirectVobSub::get_MediaFPS(bool* fEnabled, double* fps)
{
    CAutoLock cAutoLock(&m_propsLock);
    if (fEnabled) *fEnabled = m_fMediaFPSEnabled;
    if (fps) *fps = m_MediaFPS;
    return S_OK;
}

STDMETHODIMP CDirectVobSub::put_MediaFPS(bool fEnabled, double fps)
{
    CAutoLock cAutoLock(&m_propsLock);
    if (m_fMediaFPSEnabled == fEnabled && m_MediaFPS == fps)
        return S_FALSE;
    m_fMediaFPSEnabled = fEnabled;
    if (fps > 0.0)
        m_MediaFPS = fps;
    return S_OK;
}

STDMETHODIMP CDirectVobSub::get_ZoomRect(NORMALIZEDRECT* rect)
{
    CAutoLock cAutoLock(&m_propsLock);
    if (!rect)
        return E_POINTER;
    *rect = m_ZoomRect;
    return S_OK;
}

STDMETHODIMP CDirectVobSub::put_ZoomRect(NORMALIZEDRECT* rect)
{
    CAutoLock cAutoLock(&m_propsLock);
    if (!rect)
        return E_POINTER;
    if (std::memcmp(&m_ZoomRect, rect, sizeof(m_ZoomRect)) == 0)
        return S_FALSE;
    m_ZoomRect = *rect;
    return S_OK;
}

STDMETHODIMP CDirectVobSub::UpdateRegistry()
{
    CAutoLock cAutoLock(&m_propsLock);
    RegWriteInt(kSecGeneral, L"Hide", m_fHideSubtitles ? 1 : 0);
    RegWriteInt(kSecGeneral, L"DoPreBuffering", m_fDoPreBuffering ? 1 : 0);
    RegWriteInt(kSecText, L"OverridePlacement", m_fOverridePlacement ? 1 : 0);
    RegWriteInt(kSecText, L"Xperc", static_cast<UINT>(m_PlacementXperc));
    RegWriteInt(kSecText, L"Yperc", static_cast<UINT>(m_PlacementYperc));
    RegWriteInt(kSecVobSub, L"Buffer", m_fBufferVobSub ? 1 : 0);
    RegWriteInt(kSecVobSub, L"OnlyShowForcedSubs", m_fOnlyShowForcedVobSubs ? 1 : 0);
    RegWriteInt(kSecVobSub, L"Polygonize", m_fPolygonize ? 1 : 0);
    RegWriteInt(kSecGeneral, L"FlipPicture", m_fFlipPicture ? 1 : 0);
    RegWriteInt(kSecGeneral, L"FlipSubtitles", m_fFlipSubtitles ? 1 : 0);
    RegWriteInt(kSecGeneral, L"ShowOSDStats", m_fOSD ? 1 : 0);
    RegWriteInt(kSecGeneral, L"SaveFullPath", m_fSaveFullPath ? 1 : 0);
    RegWriteInt(kSecTiming, L"SubtitleDelay", static_cast<UINT>(m_SubtitleDelay));
    RegWriteInt(kSecTiming, L"SubtitleSpeedMul", static_cast<UINT>(m_SubtitleSpeedMul));
    RegWriteInt(kSecTiming, L"SubtitleSpeedDiv", static_cast<UINT>(m_SubtitleSpeedDiv));
    RegWriteInt(kSecTiming, L"MediaFPSEnabled", m_fMediaFPSEnabled ? 1 : 0);
    RegWriteBinary(kSecTiming, L"MediaFPS", &m_MediaFPS, sizeof(m_MediaFPS));
    RegWriteInt(kSecText, L"AutoPARCompensation", static_cast<UINT>(m_ePARCompensationType));
    return S_OK;
}

STDMETHODIMP CDirectVobSub::HasConfigDialog(int /*iSelected*/)
{
    return E_NOTIMPL;
}

STDMETHODIMP CDirectVobSub::ShowConfigDialog(int /*iSelected*/, HWND /*hWndParent*/)
{
    return E_NOTIMPL;
}

STDMETHODIMP CDirectVobSub::IsSubtitleReloaderLocked(bool* fLocked)
{
    CAutoLock cAutoLock(&m_propsLock);
    if (!fLocked)
        return E_POINTER;
    bool fDisabled = false;
    get_SubtitleReloader(&fDisabled);
    *fLocked = fDisabled || m_nReloaderDisableCount > 0;
    return S_OK;
}

STDMETHODIMP CDirectVobSub::LockSubtitleReloader(bool fLock)
{
    CAutoLock cAutoLock(&m_propsLock);
    if (fLock)
        m_nReloaderDisableCount++;
    else if (m_nReloaderDisableCount > 0)
        m_nReloaderDisableCount--;
    return S_OK;
}

STDMETHODIMP CDirectVobSub::get_SubtitleReloader(bool* fDisabled)
{
    CAutoLock cAutoLock(&m_propsLock);
    if (fDisabled)
        *fDisabled = !!RegReadInt(kSecGeneral, L"DisableReloader", 0);
    return S_OK;
}

STDMETHODIMP CDirectVobSub::put_SubtitleReloader(bool fDisable)
{
    CAutoLock cAutoLock(&m_propsLock);
    bool cur = false;
    get_SubtitleReloader(&cur);
    if (cur == fDisable)
        return S_FALSE;
    RegWriteInt(kSecGeneral, L"DisableReloader", fDisable ? 1 : 0);
    return S_OK;
}

STDMETHODIMP CDirectVobSub::get_ExtendPicture(int* horizontal, int* vertical, int* resx2,
                                              int* resx2minw, int* resx2minh)
{
    CAutoLock cAutoLock(&m_propsLock);
    if (horizontal) *horizontal = static_cast<int>(RegReadInt(kSecGeneral, L"Mod32Fix", 0) & 1);
    if (vertical) *vertical = static_cast<int>(RegReadInt(kSecGeneral, L"ExtPic", 0));
    if (resx2) *resx2 = static_cast<int>(RegReadInt(kSecGeneral, L"ResX2", 2) & 3);
    if (resx2minw) *resx2minw = static_cast<int>(RegReadInt(kSecGeneral, L"ResX2MinW", 384));
    if (resx2minh) *resx2minh = static_cast<int>(RegReadInt(kSecGeneral, L"ResX2MinH", 288));
    return S_OK;
}

STDMETHODIMP CDirectVobSub::put_ExtendPicture(int horizontal, int vertical, int resx2,
                                              int resx2minw, int resx2minh)
{
    CAutoLock cAutoLock(&m_propsLock);
    int cur[5] = {};
    get_ExtendPicture(cur, cur + 1, cur + 2, cur + 3, cur + 4);
    if (cur[0] == horizontal && cur[1] == vertical && cur[2] == resx2
        && cur[3] == resx2minw && cur[4] == resx2minh)
        return S_FALSE;
    RegWriteInt(kSecGeneral, L"Mod32Fix", static_cast<UINT>(horizontal & 1));
    RegWriteInt(kSecGeneral, L"ExtPic", static_cast<UINT>(vertical));
    RegWriteInt(kSecGeneral, L"ResX2", static_cast<UINT>(resx2 & 3));
    RegWriteInt(kSecGeneral, L"ResX2MinW", static_cast<UINT>(resx2minw));
    RegWriteInt(kSecGeneral, L"ResX2MinH", static_cast<UINT>(resx2minh));
    return S_OK;
}

STDMETHODIMP CDirectVobSub::get_LoadSettings(int* level, bool* fExternalLoad,
                                             bool* fWebLoad, bool* fEmbeddedLoad)
{
    CAutoLock cAutoLock(&m_propsLock);
    if (level) *level = static_cast<int>(RegReadInt(kSecGeneral, L"LoadLevel", 0) & 3);
    if (fExternalLoad) *fExternalLoad = !!RegReadInt(kSecGeneral, L"ExternalLoad", 1);
    if (fWebLoad) *fWebLoad = !!RegReadInt(kSecGeneral, L"WebLoad", 0);
    if (fEmbeddedLoad) *fEmbeddedLoad = !!RegReadInt(kSecGeneral, L"EmbeddedLoad", 1);
    return S_OK;
}

STDMETHODIMP CDirectVobSub::put_LoadSettings(int level, bool fExternalLoad,
                                             bool fWebLoad, bool fEmbeddedLoad)
{
    CAutoLock cAutoLock(&m_propsLock);
    int curLevel = 0;
    bool curB[3] = {};
    get_LoadSettings(&curLevel, curB, curB + 1, curB + 2);
    if (curLevel == level && curB[0] == fExternalLoad && curB[1] == fWebLoad && curB[2] == fEmbeddedLoad)
        return S_FALSE;
    RegWriteInt(kSecGeneral, L"LoadLevel", static_cast<UINT>(level & 3));
    RegWriteInt(kSecGeneral, L"ExternalLoad", fExternalLoad ? 1 : 0);
    RegWriteInt(kSecGeneral, L"WebLoad", fWebLoad ? 1 : 0);
    RegWriteInt(kSecGeneral, L"EmbeddedLoad", fEmbeddedLoad ? 1 : 0);
    return S_OK;
}

STDMETHODIMP CDirectVobSub::AdviseSubClock(ISubClock* pSubClock)
{
    CAutoLock cAutoLock(&m_propsLock);
    m_pSubClock = pSubClock;
    return S_OK;
}

STDMETHODIMP_(bool) CDirectVobSub::get_Forced()
{
    CAutoLock cAutoLock(&m_propsLock);
    return m_fForced;
}

STDMETHODIMP CDirectVobSub::put_Forced(bool fForced)
{
    CAutoLock cAutoLock(&m_propsLock);
    m_fForced = fForced;
    return S_OK;
}

STDMETHODIMP CDirectVobSub::get_TextSettings(void* /*pDefStyle*/)
{
    return E_NOTIMPL;
}

STDMETHODIMP CDirectVobSub::put_TextSettings(void* /*pDefStyle*/)
{
    return E_NOTIMPL;
}

STDMETHODIMP CDirectVobSub::get_AspectRatioSettings(VsfmPARCompensationType* ePARCompensationType)
{
    CAutoLock cAutoLock(&m_propsLock);
    if (!ePARCompensationType)
        return E_POINTER;
    *ePARCompensationType = m_ePARCompensationType;
    return S_OK;
}

STDMETHODIMP CDirectVobSub::put_AspectRatioSettings(VsfmPARCompensationType* ePARCompensationType)
{
    CAutoLock cAutoLock(&m_propsLock);
    if (!ePARCompensationType)
        return E_POINTER;
    if (m_ePARCompensationType == *ePARCompensationType)
        return S_FALSE;
    m_ePARCompensationType = *ePARCompensationType;
    return S_OK;
}

STDMETHODIMP_(DWORD) CDirectVobSub::GetFilterVersion()
{
    return 0x0234;
}
