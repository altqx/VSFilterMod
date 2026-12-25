/*
 *	Copyright (C) 2003-2006 Gabest
 *	http://www.gabest.org
 *
 *  This Program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2, or (at your option)
 *  any later version.
 *
 *  This Program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with GNU Make; see the file COPYING.  If not, write to
 *  the Free Software Foundation, 675 Mass Ave, Cambridge, MA 02139, USA.
 *  http://www.gnu.org/copyleft/gpl.html
 *
 */

#pragma once

#include "../compat/vsfm_compat.h"
#include "VobSubImage.h"

#include <cstdint>
#include <memory>
#include <vector>

#define VOBSUBIDXVER 7

extern CString FindLangFromId(WORD id);

class CVobSubSettings
{
protected:
    bool Render(SubPicDesc& spd, RECT& bbox);

public:
    CSize m_size;
    int m_x, m_y;
    CPoint m_org;
    int m_scale_x, m_scale_y;	// % (signed: negative coordinates in GetDestrect())
    int m_alpha;				// %
    int m_fSmooth;				// 0: OFF, 1: ON, 2: OLD (means no filtering at all)
    int m_fadein, m_fadeout;	// ms
    bool m_fAlign;
    int m_alignhor, m_alignver; // 0: left/top, 1: center, 2: right/bottom
    unsigned int m_toff;				// ms
    bool m_fOnlyShowForcedSubs;
    bool m_fCustomPal;
    int m_tridx;
    RGBQUAD m_orgpal[16], m_cuspal[4];

    CVobSubImage m_img;

    CVobSubSettings()
    {
        InitSettings();
    }
    void InitSettings();

    bool GetCustomPal(RGBQUAD* cuspal, int& tridx);
    void SetCustomPal(RGBQUAD* cuspal, int tridx);

    void GetDestrect(CRect& r);
    void GetDestrect(CRect& r, int w, int h);

    void SetAlignment(bool fAlign, int x, int y, int hor, int ver);
};

class CVobSubFile : public CVobSubSettings
{
protected:
    CString m_title;

    void TrimExtension(CString& fn);
    bool ReadIdx(CString fn, int& ver), ReadSub(CString fn), ReadIfo(CString fn);

    std::vector<BYTE> m_sub;

    BYTE* GetPacket(int idx, int& packetsize, int& datasize, int iLang = -1);
    bool GetFrame(int idx, int iLang = -1);
    int GetFrameIdxByTimeStamp(__int64 time);

public:
    typedef struct
    {
        __int64 filepos;
        __int64 start, stop;
        bool fForced;
        char vobid, cellid;
        __int64 celltimestamp;
        bool fValid;
    } SubPos;

    typedef struct
    {
        int id;
        CString name, alt;
        CAtlArray<SubPos> subpos;
    } SubLang;

    int m_iLang;
    SubLang m_langs[32];

public:
    CVobSubFile();

    bool Open(CString fn);
    void Close();

    const CString& GetTitle() const { return m_title; }
    int GetStreamCount() const;
    int GetStream() const;
    bool SetStream(int iStream);
    bool GetStreamName(int iStream, CString& name) const;

    size_t GetStartPosition(REFERENCE_TIME rt);
    size_t GetNext(size_t pos);
    REFERENCE_TIME GetStart(size_t pos);
    REFERENCE_TIME GetStop(size_t pos);

    /* The interval [start, stop) of the picture shown at rt (100 ns units),
     * false when none is. */
    bool GetInterval(REFERENCE_TIME rt, REFERENCE_TIME& start, REFERENCE_TIME& stop);
    bool Render(SubPicDesc& spd, REFERENCE_TIME rt, RECT& bbox);
};

class CVobSubStream : public CVobSubSettings
{
    CString m_name;
    CCritSec m_csSubPics;

    struct SubPic
    {
        uint64_t id;
        REFERENCE_TIME tStart, tStop;
        std::vector<BYTE> data;
    };
    std::vector<std::unique_ptr<SubPic>> m_subpics;
    uint64_t m_nextId;
    uint64_t m_decodedId;

public:
    CVobSubStream();
    ~CVobSubStream();

    void Open(CString name, const BYTE* pData, int len);
    void Add(REFERENCE_TIME tStart, REFERENCE_TIME tStop, const BYTE* pData, int len);
    void RemoveAll();

    const CString& GetName() const { return m_name; }

    size_t GetStartPosition(REFERENCE_TIME rt);
    size_t GetNext(size_t pos);
    REFERENCE_TIME GetStart(size_t pos);
    REFERENCE_TIME GetStop(size_t pos);
    bool Render(SubPicDesc& spd, REFERENCE_TIME rt, RECT& bbox);
};
