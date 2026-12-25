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

#include <unknwn.h>
#include <strmif.h>

enum VsfmPARCompensationType
{
    VSFM_EPCT_Disabled = 0,
    VSFM_EPCT_Downscale = 1,
    VSFM_EPCT_Upscale = 2,
    VSFM_EPCT_AccurateSize = 3
};

struct __declspec(uuid("EBE1FB08-3957-47ca-AF13-5827E5442E56"))
IDirectVobSub : public IUnknown
{
    STDMETHOD(get_FileName)(WCHAR* fn) PURE;
    STDMETHOD(put_FileName)(WCHAR* fn) PURE;

    STDMETHOD(get_LanguageCount)(int* nLangs) PURE;
    STDMETHOD(get_LanguageName)(int iLanguage, WCHAR** ppName) PURE;
    STDMETHOD(get_SelectedLanguage)(int* iSelected) PURE;
    STDMETHOD(put_SelectedLanguage)(int iSelected) PURE;

    STDMETHOD(get_HideSubtitles)(bool* fHideSubtitles) PURE;
    STDMETHOD(put_HideSubtitles)(bool fHideSubtitles) PURE;

    STDMETHOD(get_PreBuffering)(bool* fDoPreBuffering) PURE;
    STDMETHOD(put_PreBuffering)(bool fDoPreBuffering) PURE;

    STDMETHOD(get_Placement)(bool* fOverridePlacement, int* xperc, int* yperc) PURE;
    STDMETHOD(put_Placement)(bool fOverridePlacement, int xperc, int yperc) PURE;

    STDMETHOD(get_VobSubSettings)(bool* fBuffer, bool* fOnlyShowForcedSubs, bool* fPolygonize) PURE;
    STDMETHOD(put_VobSubSettings)(bool fBuffer, bool fOnlyShowForcedSubs, bool fPolygonize) PURE;

    STDMETHOD(get_TextSettings)(void* lf, int lflen, COLORREF* color,
                                bool* fShadow, bool* fOutline, bool* fAdvancedRenderer) PURE;
    STDMETHOD(put_TextSettings)(void* lf, int lflen, COLORREF color,
                                bool fShadow, bool fOutline, bool fAdvancedRenderer) PURE;

    STDMETHOD(get_Flip)(bool* fPicture, bool* fSubtitles) PURE;
    STDMETHOD(put_Flip)(bool fPicture, bool fSubtitles) PURE;

    STDMETHOD(get_OSD)(bool* fOSD) PURE;
    STDMETHOD(put_OSD)(bool fOSD) PURE;

    STDMETHOD(get_SaveFullPath)(bool* fSaveFullPath) PURE;
    STDMETHOD(put_SaveFullPath)(bool fSaveFullPath) PURE;

    STDMETHOD(get_SubtitleTiming)(int* delay, int* speedmul, int* speeddiv) PURE;
    STDMETHOD(put_SubtitleTiming)(int delay, int speedmul, int speeddiv) PURE;

    STDMETHOD(get_MediaFPS)(bool* fEnabled, double* fps) PURE;
    STDMETHOD(put_MediaFPS)(bool fEnabled, double fps) PURE;

    STDMETHOD(get_ColorFormat)(int* iPosition) PURE;
    STDMETHOD(put_ColorFormat)(int iPosition) PURE;

    STDMETHOD(get_ZoomRect)(NORMALIZEDRECT* rect) PURE;
    STDMETHOD(put_ZoomRect)(NORMALIZEDRECT* rect) PURE;

    STDMETHOD(UpdateRegistry)() PURE;

    STDMETHOD(HasConfigDialog)(int iSelected) PURE;
    STDMETHOD(ShowConfigDialog)(int iSelected, HWND hWndParent) PURE;

    STDMETHOD(IsSubtitleReloaderLocked)(bool* fLocked) PURE;
    STDMETHOD(LockSubtitleReloader)(bool fLock) PURE;
    STDMETHOD(get_SubtitleReloader)(bool* fDisabled) PURE;
    STDMETHOD(put_SubtitleReloader)(bool fDisable) PURE;

    STDMETHOD(get_ExtendPicture)(int* horizontal, int* vertical, int* resx2,
                                 int* resx2minw, int* resx2minh) PURE;
    STDMETHOD(put_ExtendPicture)(int horizontal, int vertical, int resx2,
                                 int resx2minw, int resx2minh) PURE;

    STDMETHOD(get_LoadSettings)(int* level, bool* fExternalLoad,
                                bool* fWebLoad, bool* fEmbeddedLoad) PURE;
    STDMETHOD(put_LoadSettings)(int level, bool fExternalLoad,
                                bool fWebLoad, bool fEmbeddedLoad) PURE;
};

struct __declspec(uuid("FE6EC6A0-21CA-4970-9EF0-B296F7F38AF0"))
ISubClock : public IUnknown
{
    STDMETHOD(SetTime)(REFERENCE_TIME rt) PURE;
    STDMETHOD_(REFERENCE_TIME, GetTime)() PURE;
};

struct __declspec(uuid("0665B760-FBC1-46C3-A35F-E471527C96A4"))
ISubClock2 : public ISubClock
{
    STDMETHOD(SetAvgTimePerFrame)(REFERENCE_TIME rt) PURE;
    STDMETHOD(GetAvgTimePerFrame)(REFERENCE_TIME* prt) PURE;
};

struct __declspec(uuid("AB52FC9C-2415-4dca-BC1C-8DCC2EAE8150"))
IDirectVobSub2 : public IDirectVobSub
{
    STDMETHOD(AdviseSubClock)(ISubClock* pSubClock) PURE;
    STDMETHOD_(bool, get_Forced)() PURE;
    STDMETHOD(put_Forced)(bool fForced) PURE;

    /* Preserves exact IID_IDirectVobSub2 vtable layout without exposing core STSStyle. */
    STDMETHOD(get_TextSettings)(void* pDefStyle) PURE;
    STDMETHOD(put_TextSettings)(void* pDefStyle) PURE;

    STDMETHOD(get_AspectRatioSettings)(VsfmPARCompensationType* ePARCompensationType) PURE;
    STDMETHOD(put_AspectRatioSettings)(VsfmPARCompensationType* ePARCompensationType) PURE;
};
