/*
 *  Pure-Win32 DirectShow property page for VSFilterMod (no MFC).
 *
 *  This Program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2, or (at your option)
 *  any later version.
 */

#include "MinimalPPage.h"
#include "resource.h"

#include <cwchar>

using namespace vsfm_dshow;

CDVSMinimalPPage::CDVSMinimalPPage(LPUNKNOWN lpunk, HRESULT* phr)
    : CBasePropertyPage(NAME("CDVSMinimalPPage"), lpunk, IDD_DVS_MINIMAL_PAGE, IDS_DVS_MINIMAL_TITLE)
    , m_bInitializing(false)
{
    if (phr)
        *phr = S_OK;
}

HRESULT CDVSMinimalPPage::OnConnect(IUnknown* pUnknown)
{
    if (!pUnknown)
        return E_POINTER;
    m_pDVS = QueryAs<IDirectVobSub>(pUnknown);
    return m_pDVS ? S_OK : E_NOINTERFACE;
}

HRESULT CDVSMinimalPPage::OnDisconnect()
{
    m_pDVS = nullptr;
    return S_OK;
}

void CDVSMinimalPPage::SetDirty()
{
    if (m_bInitializing)
        return;
    m_bDirty = TRUE;
    if (m_pPageSite)
        m_pPageSite->OnStatusChange(PROPPAGESTATUS_DIRTY);
}

void CDVSMinimalPPage::RefreshTracks()
{
    if (!m_Dlg || !m_pDVS)
        return;

    HWND hCombo = GetDlgItem(m_Dlg, IDC_TRACK_COMBO);
    SendMessageW(hCombo, CB_RESETCONTENT, 0, 0);

    int count = 0;
    if (SUCCEEDED(m_pDVS->get_LanguageCount(&count))) {
        for (int i = 0; i < count; i++) {
            WCHAR* name = nullptr;
            if (SUCCEEDED(m_pDVS->get_LanguageName(i, &name)) && name) {
                SendMessageW(hCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name));
                CoTaskMemFree(name);
            } else {
                wchar_t fallback[32];
                swprintf_s(fallback, L"Track %d", i + 1);
                SendMessageW(hCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(fallback));
            }
        }
    }

    int selected = 0;
    if (SUCCEEDED(m_pDVS->get_SelectedLanguage(&selected)) && selected >= 0 && selected < count)
        SendMessageW(hCombo, CB_SETCURSEL, static_cast<WPARAM>(selected), 0);
}

void CDVSMinimalPPage::RefreshFromFilter()
{
    if (!m_Dlg || !m_pDVS)
        return;

    m_bInitializing = true;

    wchar_t fn[MAX_PATH] = {};
    if (SUCCEEDED(m_pDVS->get_FileName(fn)))
        SetDlgItemTextW(m_Dlg, IDC_SUB_FILE_EDIT, fn);

    RefreshTracks();

    int delay = 0, mul = 1000, div = 1000;
    if (SUCCEEDED(m_pDVS->get_SubtitleTiming(&delay, &mul, &div)))
        SetDlgItemInt(m_Dlg, IDC_DELAY_EDIT, static_cast<UINT>(delay), TRUE);

    bool hide = false;
    if (SUCCEEDED(m_pDVS->get_HideSubtitles(&hide)))
        CheckDlgButton(m_Dlg, IDC_ENABLE_CHECK, hide ? BST_UNCHECKED : BST_CHECKED);

    m_bInitializing = false;
}

void CDVSMinimalPPage::BrowseSubtitleFile()
{
    wchar_t path[MAX_PATH] = {};
    GetDlgItemTextW(m_Dlg, IDC_SUB_FILE_EDIT, path, MAX_PATH);

    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = m_Dlg;
    ofn.lpstrFilter =
        L"Subtitle Files (*.ass;*.ssa;*.srt;*.sub;*.smi;*.psb;*.idx)\0"
        L"*.ass;*.ssa;*.srt;*.sub;*.smi;*.psb;*.idx\0"
        L"All Files (*.*)\0*.*\0\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;

    if (GetOpenFileNameW(&ofn)) {
        SetDlgItemTextW(m_Dlg, IDC_SUB_FILE_EDIT, path);
        SetDirty();
    }
}

HRESULT CDVSMinimalPPage::OnActivate()
{
    RefreshFromFilter();
    return S_OK;
}

HRESULT CDVSMinimalPPage::OnDeactivate()
{
    m_Dlg = nullptr;
    return S_OK;
}

HRESULT CDVSMinimalPPage::OnApplyChanges()
{
    if (!m_hwnd || !m_Dlg || !IsWindow(m_Dlg) || !m_pDVS)
        return E_UNEXPECTED;

    wchar_t fn[MAX_PATH] = {};
    GetDlgItemTextW(m_Dlg, IDC_SUB_FILE_EDIT, fn, MAX_PATH);
    wchar_t curFn[MAX_PATH] = {};
    m_pDVS->get_FileName(curFn);
    if (_wcsicmp(fn, curFn) != 0) {
        HRESULT hr = m_pDVS->put_FileName(fn);
        if (FAILED(hr) && fn[0] != L'\0')
            return hr;
        m_bInitializing = true;
        RefreshTracks();
        m_bInitializing = false;
    } else {
        LRESULT sel = SendDlgItemMessageW(m_Dlg, IDC_TRACK_COMBO, CB_GETCURSEL, 0, 0);
        if (sel != CB_ERR)
            m_pDVS->put_SelectedLanguage(static_cast<int>(sel));
    }

    BOOL translated = FALSE;
    int delay = static_cast<int>(GetDlgItemInt(m_Dlg, IDC_DELAY_EDIT, &translated, TRUE));
    if (translated) {
        int curDelay = 0, mul = 1000, div = 1000;
        m_pDVS->get_SubtitleTiming(&curDelay, &mul, &div);
        m_pDVS->put_SubtitleTiming(delay, mul, div);
    }

    const bool show = (IsDlgButtonChecked(m_Dlg, IDC_ENABLE_CHECK) == BST_CHECKED);
    m_pDVS->put_HideSubtitles(!show);

    m_pDVS->UpdateRegistry();
    m_bDirty = FALSE;
    return S_OK;
}

INT_PTR CDVSMinimalPPage::OnReceiveMessage(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (uMsg == WM_COMMAND) {
        const WORD id = LOWORD(wParam);
        const WORD code = HIWORD(wParam);
        if (id == IDC_SUB_FILE_BROWSE && code == BN_CLICKED) {
            BrowseSubtitleFile();
            return TRUE;
        }
        if ((id == IDC_SUB_FILE_EDIT && code == EN_CHANGE)
            || (id == IDC_DELAY_EDIT && code == EN_CHANGE)
            || (id == IDC_TRACK_COMBO && code == CBN_SELCHANGE)
            || (id == IDC_ENABLE_CHECK && code == BN_CLICKED)) {
            SetDirty();
            return TRUE;
        }
    }
    return CBasePropertyPage::OnReceiveMessage(hwnd, uMsg, wParam, lParam);
}
