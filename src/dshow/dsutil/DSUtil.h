/*
 *  Pure-Win32 DirectShow graph, media-type, file-finder, and pixel blit helpers.
 *
 *  This Program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2, or (at your option)
 *  any later version.
 */

#pragma once

#include "../dshow_common.h"
#include "moreuuids.h"

namespace vsfm_dshow {

ComPtr<IBaseFilter> GetUpStreamFilter(IBaseFilter* pBF, IPin* pInputPin = nullptr);
ComPtr<IPin> GetFirstPin(IBaseFilter* pBF, PIN_DIRECTION dir = PINDIR_INPUT);
ComPtr<IBaseFilter> FindFilter(LPCWSTR clsid, IFilterGraph* pFG);
ComPtr<IBaseFilter> FindFilter(const CLSID& clsid, IFilterGraph* pFG);
std::wstring GetFilterName(IBaseFilter* pBF);
std::wstring GetPinName(IPin* pPin);
CLSID GetCLSID(IBaseFilter* pBF);
CLSID GetCLSID(IPin* pPin);
void ShowPPage(IUnknown* pUnk, HWND hParentWnd);

void memsetd(void* dst, unsigned int c, int nbytes);
bool ExtractBIH(const AM_MEDIA_TYPE* pmt, BITMAPINFOHEADER* bih);
bool ExtractBIH(IMediaSample* pMS, BITMAPINFOHEADER* bih);
bool ExtractDim(const AM_MEDIA_TYPE* pmt, int& w, int& h, int& arx, int& ary);
void CorrectMediaType(AM_MEDIA_TYPE* pmt);
std::wstring Subtype2String(const GUID& subtype);
unsigned __int64 GetFileVersion(LPCWSTR fn);

std::wstring ISO6392ToLanguage(LPCSTR code);
LCID ISO6392ToLcid(LPCSTR code);

void GetSubFileNames(const std::wstring& fn, const std::vector<std::wstring>& paths,
                     std::vector<std::wstring>& ret);

bool BitBltFromI420ToI420(int w, int h, BYTE* dsty, BYTE* dstu, BYTE* dstv, int dstpitch,
                          const BYTE* srcy, const BYTE* srcu, const BYTE* srcv, int srcpitch);
bool BitBltFromI420ToYUY2(int w, int h, BYTE* dst, int dstpitch,
                          const BYTE* srcy, const BYTE* srcu, const BYTE* srcv, int srcpitch,
                          bool fInterlaced = false);
bool BitBltFromI420ToRGB(int w, int h, BYTE* dst, int dstpitch, int dbpp,
                         const BYTE* srcy, const BYTE* srcu, const BYTE* srcv, int srcpitch);
bool BitBltFromNV12ToYUY2(int w, int h, BYTE* dst, int dstpitch,
                          const BYTE* srcy, const BYTE* srcuv, int srcpitch);
bool BitBltFromNV12ToRGB(int w, int h, BYTE* dst, int dstpitch, int dbpp,
                         const BYTE* srcy, const BYTE* srcuv, int srcpitch);
bool BitBltFromP010ToYUY2(int w, int h, BYTE* dst, int dstpitch,
                          const BYTE* srcy, const BYTE* srcuv, int srcpitch);
bool BitBltFromP010ToRGB(int w, int h, BYTE* dst, int dstpitch, int dbpp,
                         const BYTE* srcy, const BYTE* srcuv, int srcpitch);
bool BitBltFromYUY2ToYUY2(int w, int h, BYTE* dst, int dstpitch, const BYTE* src, int srcpitch);
bool BitBltFromYUY2ToRGB(int w, int h, BYTE* dst, int dstpitch, int dbpp, const BYTE* src, int srcpitch);
bool BitBltFromRGBToRGB(int w, int h, BYTE* dst, int dstpitch, int dbpp,
                        const BYTE* src, int srcpitch, int sbpp);

void AvgLines8(BYTE* dst, DWORD h, DWORD pitch, DWORD rowBytes);
void AvgLines555(BYTE* dst, DWORD h, DWORD pitch, DWORD rowBytes);
void AvgLines565(BYTE* dst, DWORD h, DWORD pitch, DWORD rowBytes);

std::wstring GetCurrentProcessExeNameLower();

} // namespace vsfm_dshow
