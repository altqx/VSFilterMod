//------------------------------------------------------------------------------
// File: VideoCtl.cpp
//
// Desc: DirectShow base classes -- property-page resource helpers used by cprop.cpp.
//
// Copyright (c) 1992-2001 Microsoft Corporation.  All rights reserved.
//------------------------------------------------------------------------------

#include <streams.h>

LPTSTR WINAPI StringFromResource(__out_ecount(STR_MAX_LENGTH) LPTSTR pBuffer, int iResourceID)
{
    if(LoadString(g_hInst, iResourceID, pBuffer, STR_MAX_LENGTH) == 0)
    {
        return TEXT("");
    }
    return pBuffer;
}

#ifdef UNICODE
LPSTR WINAPI StringFromResource(__out_ecount(STR_MAX_LENGTH) LPSTR pBuffer, int iResourceID)
{
    if(LoadStringA(g_hInst, iResourceID, pBuffer, STR_MAX_LENGTH) == 0)
    {
        return "";
    }
    return pBuffer;
}
#endif

#ifndef UNICODE
LPWSTR WINAPI WideStringFromResource(__out_ecount(STR_MAX_LENGTH) LPWSTR pBuffer, int iResourceID)
{
    *pBuffer = 0;
    if(g_amPlatform == VER_PLATFORM_WIN32_NT)
    {
        LoadStringW(g_hInst, iResourceID, pBuffer, STR_MAX_LENGTH);
    }
    else
    {
        CHAR szBuffer[STR_MAX_LENGTH];
        DWORD dwStringLength = LoadString(g_hInst, iResourceID, szBuffer, STR_MAX_LENGTH);
        if(dwStringLength++)
        {
            MultiByteToWideChar(CP_ACP, 0, szBuffer, dwStringLength, pBuffer, STR_MAX_LENGTH);
        }
    }
    return pBuffer;
}
#endif

BOOL WINAPI GetDialogSize(int iResourceID,
                          DLGPROC pDlgProc,
                          LPARAM lParam,
                          __out SIZE *pResult)
{
    RECT rc;
    HWND hwnd = CreateDialogParam(g_hInst,
                                  MAKEINTRESOURCE(iResourceID),
                                  GetDesktopWindow(),
                                  pDlgProc,
                                  lParam);
    if(hwnd == NULL)
    {
        return FALSE;
    }

    GetWindowRect(hwnd, &rc);
    pResult->cx = rc.right - rc.left;
    pResult->cy = rc.bottom - rc.top;

    DestroyWindow(hwnd);
    return TRUE;
}
