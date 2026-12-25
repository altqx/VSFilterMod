/*
 *  DirectShow COM server registration, class factory table, and DllMain
 *  for VSFilterMod (pure Win32, zero MFC).
 *
 *  This Program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2, or (at your option)
 *  any later version.
 */

#include "DirectVobSubFilter.h"
#include "MinimalPPage.h"
#include "dsutil/DSUtil.h"

using namespace vsfm_dshow;

extern "C" BOOL WINAPI DllEntryPoint(HINSTANCE, ULONG, LPVOID);

BOOL WINAPI DllMain(HINSTANCE hInstance, DWORD dwReason, LPVOID lpReserved)
{
    return DllEntryPoint(hInstance, dwReason, lpReserved);
}

static const AMOVIESETUP_MEDIATYPE sudPinTypesIn[] = {
    {&MEDIATYPE_NULL, &MEDIASUBTYPE_NULL},
    {&MEDIATYPE_Video, &MEDIASUBTYPE_YUY2},
    {&MEDIATYPE_Video, &MEDIASUBTYPE_YV12},
    {&MEDIATYPE_Video, &vsfm_guid::MEDIASUBTYPE_I420},
    {&MEDIATYPE_Video, &MEDIASUBTYPE_IYUV},
    {&MEDIATYPE_Video, &vsfm_guid::MEDIASUBTYPE_NV12},
    {&MEDIATYPE_Video, &vsfm_guid::MEDIASUBTYPE_P010},
    {&MEDIATYPE_Video, &vsfm_guid::MEDIASUBTYPE_P016},
    {&MEDIATYPE_Video, &MEDIASUBTYPE_RGB32},
    {&MEDIATYPE_Video, &MEDIASUBTYPE_RGB565},
    {&MEDIATYPE_Video, &MEDIASUBTYPE_RGB555},
    {&MEDIATYPE_Video, &MEDIASUBTYPE_RGB24},
};

static const AMOVIESETUP_MEDIATYPE sudPinTypesIn2[] = {
    {&MEDIATYPE_Text, &MEDIASUBTYPE_None},
    {&vsfm_guid::MEDIATYPE_Subtitle, &MEDIASUBTYPE_None},
};

static const AMOVIESETUP_MEDIATYPE sudPinTypesOut[] = {
    {&MEDIATYPE_Video, &MEDIASUBTYPE_None},
};

static const AMOVIESETUP_PIN sudpPins[] = {
    {const_cast<LPWSTR>(L"Input"),  FALSE, FALSE, FALSE, FALSE, &CLSID_NULL, nullptr, countof(sudPinTypesIn),  sudPinTypesIn},
    {const_cast<LPWSTR>(L"Output"), FALSE, TRUE,  FALSE, FALSE, &CLSID_NULL, nullptr, countof(sudPinTypesOut), sudPinTypesOut},
    {const_cast<LPWSTR>(L"Input2"), TRUE,  FALSE, FALSE, TRUE,  &CLSID_NULL, nullptr, countof(sudPinTypesIn2), sudPinTypesIn2},
};

static const AMOVIESETUP_FILTER sudFilter[] = {
    {&__uuidof(CDirectVobSubFilter),  L"DirectVobSub",                       MERIT_DO_NOT_USE,    countof(sudpPins), sudpPins, CLSID_LegacyAmFilterCategory},
    {&__uuidof(CDirectVobSubFilter2), L"DirectVobSub (auto-loading version)", MERIT_PREFERRED + 2, countof(sudpPins), sudpPins, CLSID_LegacyAmFilterCategory},
};

CFactoryTemplate g_Templates[] = {
    {sudFilter[0].strName, sudFilter[0].clsID, CreateInstance<CDirectVobSubFilter>,  nullptr, &sudFilter[0]},
    {sudFilter[1].strName, sudFilter[1].clsID, CreateInstance<CDirectVobSubFilter2>, nullptr, &sudFilter[1]},
    {L"DVSMinimalPPage",   &__uuidof(CDVSMinimalPPage), CreateInstance<CDVSMinimalPPage>, nullptr, nullptr},
};

int g_cTemplates = countof(g_Templates);

STDAPI DllRegisterServer()
{
    return AMovieDllRegisterServer2(TRUE);
}

STDAPI DllUnregisterServer()
{
    return AMovieDllRegisterServer2(FALSE);
}

extern "C" void CALLBACK DirectVobSub(HWND hwnd, HINSTANCE /*hinst*/, LPSTR /*lpszCmdLine*/, int /*nCmdShow*/)
{
    if (FAILED(CoInitialize(nullptr)))
        return;

    ComPtr<IBaseFilter> pFilter;
    if (SUCCEEDED(pFilter.CoCreateInstance(__uuidof(CDirectVobSubFilter)))
        && pFilter.As<ISpecifyPropertyPages>()) {
        ShowPPage(pFilter.Get(), hwnd);
    }

    CoUninitialize();
}
