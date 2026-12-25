/*
 *  Pure-Win32 DirectShow property page for VSFilterMod (no MFC).
 *  Controls: subtitle file + browse, track/VobSub language selector,
 *  delay (ms), and show/hide subtitles toggle.
 *
 *  This Program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2, or (at your option)
 *  any later version.
 */

#pragma once

#include "dshow_common.h"
#include "IDirectVobSub.h"

class __declspec(uuid("0180E49C-13BF-46db-9AFD-9F52292E1C22"))
CDVSMinimalPPage : public CBasePropertyPage
{
    vsfm_dshow::ComPtr<IDirectVobSub> m_pDVS;
    bool m_bInitializing;

    void RefreshFromFilter();
    void RefreshTracks();
    void BrowseSubtitleFile();
    void SetDirty();

public:
    CDVSMinimalPPage(LPUNKNOWN lpunk, HRESULT* phr);

    HRESULT OnConnect(IUnknown* pUnknown) override;
    HRESULT OnDisconnect() override;
    HRESULT OnActivate() override;
    HRESULT OnDeactivate() override;
    HRESULT OnApplyChanges() override;
    INT_PTR OnReceiveMessage(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) override;
};
