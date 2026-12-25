/*
 *  Embedded DirectShow subtitle input pin (MEDIATYPE_Text, MEDIATYPE_Subtitle:
 *  UTF8, SSA, ASS, ASS2, VOBSUB). Forwards MKV PNG images and embedded fonts
 *  from IDSMResourceBag across vsfm_dshow_core.h.
 *
 *  This Program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2, or (at your option)
 *  any later version.
 */

#pragma once

#include "CoreSubStream.h"

class CSubtitleInputPin : public CBaseInputPin
{
    CCritSec m_csReceive;
    vsfm_dshow::ComPtr<CCoreSubStream> m_pSubStream;

protected:
    virtual void AddSubStream(ISubStream* pSubStream) = 0;
    virtual void RemoveSubStream(ISubStream* pSubStream) = 0;
    virtual void InvalidateSubtitle(REFERENCE_TIME rtStart, ISubStream* pSubStream) = 0;

public:
    CSubtitleInputPin(CBaseFilter* pFilter, CCritSec* pLock, HRESULT* phr);

    HRESULT CheckMediaType(const CMediaType* pmt);
    HRESULT CompleteConnect(IPin* pReceivePin);
    HRESULT BreakConnect();
    STDMETHODIMP ReceiveConnection(IPin* pConnector, const AM_MEDIA_TYPE* pmt);
    STDMETHODIMP NewSegment(REFERENCE_TIME tStart, REFERENCE_TIME tStop, double dRate);
    STDMETHODIMP Receive(IMediaSample* pSample);

    ISubStream* GetSubStream() const { return m_pSubStream.Get(); }
};
