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

#include "ISubPic.h"

enum {
    MSP_RGB32, MSP_RGB24, MSP_RGB16, MSP_RGB15,
    MSP_YUY2, MSP_YV12, MSP_IYUV, MSP_AYUV,
    MSP_RGBA, MSP_NV12, MSP_P010, MSP_P016
};

enum DshowYCbCrMatrix {
    YCbCrMatrix_BT601 = 0,
    YCbCrMatrix_BT709 = 1,
    YCbCrMatrix_BT2020 = 2,
    YCbCrMatrix_AUTO = 3
};

enum DshowYCbCrRange {
    YCbCrRange_PC = 0,
    YCbCrRange_TV = 1,
    YCbCrRange_AUTO = 2
};

CCritSec& GetColorConvLock();
void ColorConvInitOther(int inYCbCrMatrix, int inYCbCrRange);
void ColorConvInit();

extern int c2y_yb[256];
extern int c2y_yg[256];
extern int c2y_yr[256];

class CMemSubPic : public ISubPicImpl
{
    SubPicDesc m_spd;
    int m_eYCbCrMatrix;
    int m_eYCbCrRange;

protected:
    STDMETHODIMP_(void*) GetObject();

public:
    CMemSubPic(SubPicDesc& spd, int inYCbCrMatrix, int inYCbCrRange);
    virtual ~CMemSubPic();

    STDMETHODIMP GetDesc(SubPicDesc& spd);
    STDMETHODIMP CopyTo(ISubPic* pSubPic);
    STDMETHODIMP ClearDirtyRect(DWORD color);
    STDMETHODIMP Lock(SubPicDesc& spd);
    STDMETHODIMP Unlock(RECT* pDirtyRect);
    STDMETHODIMP AlphaBlt(RECT* pSrc, RECT* pDst, SubPicDesc* pTarget);
};

class CMemSubPicAllocator : public ISubPicAllocatorImpl
{
    int m_type;
    SIZE m_maxsize;
    int m_eYCbCrMatrix;
    int m_eYCbCrRange;

    bool Alloc(bool fStatic, ISubPic** ppSubPic);

public:
    CMemSubPicAllocator(int type, SIZE maxsize,
                        int inYCbCrMatrix = YCbCrMatrix_BT601,
                        int inYCbCrRange = YCbCrRange_TV);

    void SetYCbCrMatrix(int inYCbCrMatrix, int inYCbCrRange)
    {
        m_eYCbCrMatrix = inYCbCrMatrix;
        m_eYCbCrRange = inYCbCrRange;
    }

    void GetYCbCrMatrix(int& outYCbCrMatrix, int& outYCbCrRange) const
    {
        outYCbCrMatrix = m_eYCbCrMatrix;
        outYCbCrRange = m_eYCbCrRange;
    }
};
