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

#include "VobSubFile.h"
#include "TextFile.h"

#include <algorithm>
#include <cstdio>
#include <memory>

//

#define LANG2(a, b) (unsigned short)(((a) << 8) | (b))

struct lang_type
{
    unsigned short id;
    LPCSTR lang_long;
} lang_tbl[] =
{
    {LANG2('-', '-'), "(Not detected)"},
    {LANG2('c', 'c'), "Closed Caption"},
    {LANG2('a', 'a'), "Afar"},
    {LANG2('a', 'b'), "Abkhazian"},
    {LANG2('a', 'f'), "Afrikaans"},
    {LANG2('a', 'm'), "Amharic"},
    {LANG2('a', 'r'), "Arabic"},
    {LANG2('a', 's'), "Assamese"},
    {LANG2('a', 'y'), "Aymara"},
    {LANG2('a', 'z'), "Azerbaijani"},
    {LANG2('b', 'a'), "Bashkir"},
    {LANG2('b', 'e'), "Byelorussian"},
    {LANG2('b', 'g'), "Bulgarian"},
    {LANG2('b', 'h'), "Bihari"},
    {LANG2('b', 'i'), "Bislama"},
    {LANG2('b', 'n'), "Bengali; Bangla"},
    {LANG2('b', 'o'), "Tibetan"},
    {LANG2('b', 'r'), "Breton"},
    {LANG2('c', 'a'), "Catalan"},
    {LANG2('c', 'o'), "Corsican"},
    {LANG2('c', 's'), "Czech"},
    {LANG2('c', 'y'), "Welsh"},
    {LANG2('d', 'a'), "Dansk"},
    {LANG2('d', 'e'), "Deutsch"},
    {LANG2('d', 'z'), "Bhutani"},
    {LANG2('e', 'l'), "Greek"},
    {LANG2('e', 'n'), "English"},
    {LANG2('e', 'o'), "Esperanto"},
    {LANG2('e', 's'), "Espanol"},
    {LANG2('e', 't'), "Estonian"},
    {LANG2('e', 'u'), "Basque"},
    {LANG2('f', 'a'), "Persian"},
    {LANG2('f', 'i'), "Finnish"},
    {LANG2('f', 'j'), "Fiji"},
    {LANG2('f', 'o'), "Faroese"},
    {LANG2('f', 'r'), "Francais"},
    {LANG2('f', 'y'), "Frisian"},
    {LANG2('g', 'a'), "Irish"},
    {LANG2('g', 'd'), "Scots Gaelic"},
    {LANG2('g', 'l'), "Galician"},
    {LANG2('g', 'n'), "Guarani"},
    {LANG2('g', 'u'), "Gujarati"},
    {LANG2('h', 'a'), "Hausa"},
    {LANG2('h', 'e'), "Hebrew"},
    {LANG2('h', 'i'), "Hindi"},
    {LANG2('h', 'r'), "Hrvatski"},
    {LANG2('h', 'u'), "Hungarian"},
    {LANG2('h', 'y'), "Armenian"},
    {LANG2('i', 'a'), "Interlingua"},
    {LANG2('i', 'd'), "Indonesian"},
    {LANG2('i', 'e'), "Interlingue"},
    {LANG2('i', 'k'), "Inupiak"},
    {LANG2('i', 'n'), "Indonesian"},
    {LANG2('i', 's'), "Islenska"},
    {LANG2('i', 't'), "Italiano"},
    {LANG2('i', 'u'), "Inuktitut"},
    {LANG2('i', 'w'), "Hebrew"},
    {LANG2('j', 'a'), "Japanese"},
    {LANG2('j', 'i'), "Yiddish"},
    {LANG2('j', 'w'), "Javanese"},
    {LANG2('k', 'a'), "Georgian"},
    {LANG2('k', 'k'), "Kazakh"},
    {LANG2('k', 'l'), "Greenlandic"},
    {LANG2('k', 'm'), "Cambodian"},
    {LANG2('k', 'n'), "Kannada"},
    {LANG2('k', 'o'), "Korean"},
    {LANG2('k', 's'), "Kashmiri"},
    {LANG2('k', 'u'), "Kurdish"},
    {LANG2('k', 'y'), "Kirghiz"},
    {LANG2('l', 'a'), "Latin"},
    {LANG2('l', 'n'), "Lingala"},
    {LANG2('l', 'o'), "Laothian"},
    {LANG2('l', 't'), "Lithuanian"},
    {LANG2('l', 'v'), "Latvian, Lettish"},
    {LANG2('m', 'g'), "Malagasy"},
    {LANG2('m', 'i'), "Maori"},
    {LANG2('m', 'k'), "Macedonian"},
    {LANG2('m', 'l'), "Malayalam"},
    {LANG2('m', 'n'), "Mongolian"},
    {LANG2('m', 'o'), "Moldavian"},
    {LANG2('m', 'r'), "Marathi"},
    {LANG2('m', 's'), "Malay"},
    {LANG2('m', 't'), "Maltese"},
    {LANG2('m', 'y'), "Burmese"},
    {LANG2('n', 'a'), "Nauru"},
    {LANG2('n', 'e'), "Nepali"},
    {LANG2('n', 'l'), "Nederlands"},
    {LANG2('n', 'o'), "Norsk"},
    {LANG2('o', 'c'), "Occitan"},
    {LANG2('o', 'm'), "(Afan) Oromo"},
    {LANG2('o', 'r'), "Oriya"},
    {LANG2('p', 'a'), "Punjabi"},
    {LANG2('p', 'l'), "Polish"},
    {LANG2('p', 's'), "Pashto, Pushto"},
    {LANG2('p', 't'), "Portugues"},
    {LANG2('q', 'u'), "Quechua"},
    {LANG2('r', 'm'), "Rhaeto-Romance"},
    {LANG2('r', 'n'), "Kirundi"},
    {LANG2('r', 'o'), "Romanian"},
    {LANG2('r', 'u'), "Russian"},
    {LANG2('r', 'w'), "Kinyarwanda"},
    {LANG2('s', 'a'), "Sanskrit"},
    {LANG2('s', 'd'), "Sindhi"},
    {LANG2('s', 'g'), "Sangho"},
    {LANG2('s', 'h'), "Serbo-Croatian"},
    {LANG2('s', 'i'), "Sinhalese"},
    {LANG2('s', 'k'), "Slovak"},
    {LANG2('s', 'l'), "Slovenian"},
    {LANG2('s', 'm'), "Samoan"},
    {LANG2('s', 'n'), "Shona"},
    {LANG2('s', 'o'), "Somali"},
    {LANG2('s', 'q'), "Albanian"},
    {LANG2('s', 'r'), "Serbian"},
    {LANG2('s', 's'), "Siswati"},
    {LANG2('s', 't'), "Sesotho"},
    {LANG2('s', 'u'), "Sundanese"},
    {LANG2('s', 'v'), "Svenska"},
    {LANG2('s', 'w'), "Swahili"},
    {LANG2('t', 'a'), "Tamil"},
    {LANG2('t', 'e'), "Telugu"},
    {LANG2('t', 'g'), "Tajik"},
    {LANG2('t', 'h'), "Thai"},
    {LANG2('t', 'i'), "Tigrinya"},
    {LANG2('t', 'k'), "Turkmen"},
    {LANG2('t', 'l'), "Tagalog"},
    {LANG2('t', 'n'), "Setswana"},
    {LANG2('t', 'o'), "Tonga"},
    {LANG2('t', 'r'), "Turkish"},
    {LANG2('t', 's'), "Tsonga"},
    {LANG2('t', 't'), "Tatar"},
    {LANG2('t', 'w'), "Twi"},
    {LANG2('u', 'g'), "Uighur"},
    {LANG2('u', 'k'), "Ukrainian"},
    {LANG2('u', 'r'), "Urdu"},
    {LANG2('u', 'z'), "Uzbek"},
    {LANG2('v', 'i'), "Vietnamese"},
    {LANG2('v', 'o'), "Volapuk"},
    {LANG2('w', 'o'), "Wolof"},
    {LANG2('x', 'h'), "Xhosa"},
    {LANG2('y', 'i'), "Yiddish"},				// formerly ji
    {LANG2('y', 'o'), "Yoruba"},
    {LANG2('z', 'a'), "Zhuang"},
    {LANG2('z', 'h'), "Chinese"},
    {LANG2('z', 'u'), "Zulu"},
};

int find_lang(unsigned short id)
{
    int mid, lo = 0, hi = countof(lang_tbl) - 1;

    while(lo < hi)
    {
        mid = (lo + hi) >> 1;
        if(id < lang_tbl[mid].id) hi = mid;
        else if(id > lang_tbl[mid].id) lo = mid + 1;
        else return(mid);
    }

    return(id == lang_tbl[lo].id ? lo : 0);
}

CString FindLangFromId(WORD id)
{
    return CString(lang_tbl[find_lang(id)].lang_long);
}

//
// CVobSubFile
//

CVobSubFile::CVobSubFile()
{
    Close();
}

namespace {

struct FileCloser
{
    void operator()(FILE* f) const { if(f) fclose(f); }
};
typedef std::unique_ptr<FILE, FileCloser> FilePtr;

FilePtr OpenBinary(const CString& fn)
{
#if defined(_WIN32)
    return FilePtr(_wfopen(CStringW(fn), L"rb"));
#else
    return FilePtr(fopen(CStringA(fn), "rb"));
#endif
}

bool ReadBE32(FILE* f, DWORD& v)
{
    BYTE b[4];
    if(fread(b, 1, 4, f) != 4) return(false);
    v = ((DWORD)b[0] << 24) | ((DWORD)b[1] << 16) | ((DWORD)b[2] << 8) | b[3];
    return(true);
}

DWORD ReadLE32(const BYTE* p)
{
    return (DWORD)p[0] | ((DWORD)p[1] << 8) | ((DWORD)p[2] << 16) | ((DWORD)p[3] << 24);
}

}

//

void CVobSubFile::TrimExtension(CString& fn)
{
    int i = fn.ReverseFind('.');
    if(i > 0)
    {
        CString ext = fn.Mid(i).MakeLower();
        if(ext == _T(".ifo") || ext == _T(".idx") || ext == _T(".sub")
           || ext == _T(".sst") || ext == _T(".son") || ext == _T(".rar"))
            fn = fn.Left(i);
    }
}

bool CVobSubFile::Open(CString fn)
{
    TrimExtension(fn);

    do
    {
        Close();

        int ver;
        if(!ReadIdx(fn + _T(".idx"), ver))
            break;

        if(ver < 6 && !ReadIfo(fn + _T(".ifo")))
            break;

        if(!ReadSub(fn + _T(".sub")))
            break;

        m_title = fn;

        for(ptrdiff_t i = 0; i < 32; i++)
        {
            CAtlArray<SubPos>& sp = m_langs[i].subpos;

            for(ptrdiff_t j = 0; j < sp.GetCount(); j++)
            {
                sp[j].stop = sp[j].start;
                sp[j].fForced = false;

                int packetsize = 0, datasize = 0;
                BYTE* buff = GetPacket(j, packetsize, datasize, i);
                if(!buff) continue;

                m_img.delay = j < (sp.GetCount() - 1) ? sp[j+1].start - sp[j].start : 3000;
                m_img.GetPacketInfo(buff, packetsize, datasize);
                if(j < (sp.GetCount() - 1)) m_img.delay = std::min(m_img.delay, sp[j+1].start - sp[j].start);

                sp[j].stop = sp[j].start + m_img.delay;
                sp[j].fForced = m_img.fForced;

                if(j > 0 && sp[j-1].stop > sp[j].start)
                    sp[j-1].stop = sp[j].start;

                delete [] buff;
            }
        }

        return(true);
    }
    while(false);

    Close();

    return(false);
}

void CVobSubFile::Close()
{
    InitSettings();
    m_title.Empty();
    m_sub.clear();
    m_img.Invalidate();
    m_iLang = -1;
    for(ptrdiff_t i = 0; i < 32; i++)
    {
        m_langs[i].id = 0;
        m_langs[i].name.Empty();
        m_langs[i].alt.Empty();
        m_langs[i].subpos.RemoveAll();
    }
}

//

bool CVobSubFile::ReadIdx(CString fn, int& ver)
{
    CTextFile f;
    if(!f.Open(fn))
        return(false);

    bool fError = false;

    int id = -1, delay = 0, vobid = -1, cellid = -1;
    __int64 celltimestamp = 0;

    CString str;
    for(ptrdiff_t line = 0; !fError && f.ReadString(str); line++)
    {
        str.Trim();

        if(line == 0)
        {
            TCHAR buff[] = _T("VobSub index file, v");

            const TCHAR* s = str;

            int i = str.Find(buff);
            if(i < 0 || _stscanf(&s[i+_tcslen(buff)], _T("%d"), &ver) != 1
               || ver > VOBSUBIDXVER)
            {
                fError = true;
                continue;
            }
        }
        else if(!str.GetLength())
        {
            continue;
        }
        else if(str[0] == _T('#'))
        {
            TCHAR buff[] = _T("Vob/Cell ID:");

            const TCHAR* s = str;

            int i = str.Find(buff);
            if(i >= 0)
            {
                long long pts = 0;
                if(_stscanf(&s[i+_tcslen(buff)], _T("%d, %d (PTS: %lld)"), &vobid, &cellid, &pts) == 3)
                    celltimestamp = pts;
            }

            continue;
        }

        int i = str.Find(':');
        if(i <= 0) continue;

        CString entry = str.Left(i).MakeLower();

        str = str.Mid(i + 1);
        str.Trim();
        if(str.IsEmpty()) continue;

        if(entry == _T("size"))
        {
            int x, y;
            if(_stscanf(str, _T("%dx%d"), &x, &y) != 2) fError = true;
            m_size.cx = x;
            m_size.cy = y;
        }
        else if(entry == _T("org"))
        {
            if(_stscanf(str, _T("%d,%d"), &m_x, &m_y) != 2) fError = true;
            else m_org = CPoint(m_x, m_y);
        }
        else if(entry == _T("scale"))
        {
            if(ver < 5)
            {
                int scale = 100;
                if(_stscanf(str, _T("%d%%"), &scale) != 1) fError = true;
                m_scale_x = m_scale_y = scale;
            }
            else
            {
                if(_stscanf(str, _T("%d%%,%d%%"), &m_scale_x, &m_scale_y) != 2) fError = true;
            }
        }
        else if(entry == _T("alpha"))
        {
            if(_stscanf(str, _T("%d"), &m_alpha) != 1) fError = true;
        }
        else if(entry == _T("smooth"))
        {
            str.MakeLower();

            if(str.Find(_T("old")) >= 0 || str.Find(_T("2")) >= 0) m_fSmooth = 2;
            else if(str.Find(_T("on")) >= 0 || str.Find(_T("1")) >= 0) m_fSmooth = 1;
            else if(str.Find(_T("off")) >= 0 || str.Find(_T("0")) >= 0) m_fSmooth = 0;
            else fError = true;
        }
        else if(entry == _T("fadein/out"))
        {
            if(_stscanf(str, _T("%d,%d"), &m_fadein, &m_fadeout) != 2) fError = true;
        }
        else if(entry == _T("align"))
        {
            str.MakeLower();

            int i = 0, j = 0;
            for(CString token = str.Tokenize(_T(" "), i);
                j < 3 && !fError && !token.IsEmpty();
                token = str.Tokenize(_T(" "), i), j++)
            {
                if(j == 0)
                {
                    if(token == _T("on") || token == _T("1")) m_fAlign = true;
                    else if(token == _T("off") || token == _T("0")) m_fAlign = false;
                    else fError = true;
                }
                else if(j == 1)
                {
                    if(token == _T("at"))
                    {
                        j--;
                        continue;
                    }

                    if(token == _T("left")) m_alignhor = 0;
                    else if(token == _T("center")) m_alignhor = 1;
                    else if(token == _T("right")) m_alignhor = 2;
                    else fError = true;
                }
                else if(j == 2)
                {
                    if(token == _T("top")) m_alignver = 0;
                    else if(token == _T("center")) m_alignver = 1;
                    else if(token == _T("bottom")) m_alignver = 2;
                    else fError = true;
                }
            }
        }
        else if(entry == _T("time offset"))
        {
            bool fNegative = false;
            if(str[0] == '-') fNegative = true;
            str.TrimLeft(_T("+-"));

            TCHAR c;
            int hh, mm, ss, ms;
            int n = _stscanf(str, _T("%d%c%d%c%d%c%d"), &hh, &c, &mm, &c, &ss, &c, &ms);

            if(n == 1)
                m_toff = hh * (fNegative ? -1 : 1);
            else if(n == 4 + 3)
                m_toff = (hh * 60 * 60 * 1000 + mm * 60 * 1000 + ss * 1000 + ms) * (fNegative ? -1 : 1);
            else
                m_toff = fError = true;
        }
        else if(entry == _T("forced subs"))
    {
            str.MakeLower();

            if(str.Find(_T("on")) >= 0 || str.Find(_T("1")) >= 0) m_fOnlyShowForcedSubs = true;
            else if(str.Find(_T("off")) >= 0 || str.Find(_T("0")) >= 0) m_fOnlyShowForcedSubs = false;
            else fError = true;
        }
        else if(entry == _T("langidx"))
        {
            if(_stscanf(str, _T("%d"), &m_iLang) != 1) fError = true;
        }
        else if(entry == _T("palette"))
        {
            if(_stscanf(str, _T("%x,%x,%x,%x,%x,%x,%x,%x,%x,%x,%x,%x,%x,%x,%x,%x"),
                        &m_orgpal[0], &m_orgpal[1], &m_orgpal[2], &m_orgpal[3],
                        &m_orgpal[4], &m_orgpal[5], &m_orgpal[6], &m_orgpal[7],
                        &m_orgpal[8], &m_orgpal[9], &m_orgpal[10], &m_orgpal[11],
                        &m_orgpal[12], &m_orgpal[13], &m_orgpal[14], &m_orgpal[15]
                       ) != 16) fError = true;
        }
        else if(entry == _T("custom colors"))
        {
            str.MakeLower();

            if(str.Find(_T("on")) == 0 || str.Find(_T("1")) == 0) m_fCustomPal = true;
            else if(str.Find(_T("off")) == 0 || str.Find(_T("0")) == 0) m_fCustomPal = false;
            else fError = true;

            i = str.Find(_T("tridx:"));
            if(i < 0)
            {
                fError = true;
                continue;
            }
            str = str.Mid(i + (int)_tcslen(_T("tridx:")));

            int tridx;
            if(_stscanf(str, _T("%x"), &tridx) != 1)
            {
                fError = true;
                continue;
            }
            tridx = ((tridx & 0x1000) >> 12) | ((tridx & 0x100) >> 7) | ((tridx & 0x10) >> 2) | ((tridx & 1) << 3);

            i = str.Find(_T("colors:"));
            if(i < 0)
            {
                fError = true;
                continue;
            }
            str = str.Mid(i + (int)_tcslen(_T("colors:")));

            RGBQUAD pal[4];
            if(_stscanf(str, _T("%x,%x,%x,%x"), &pal[0], &pal[1], &pal[2], &pal[3]) != 4)
            {
                fError = true;
                continue;
            }

            SetCustomPal(pal, tridx);
        }
        else if(entry == _T("id"))
        {
            str.MakeLower();

            int langid = ((str[0] & 0xff) << 8) | (str[1] & 0xff);

            i = str.Find(_T("index:"));
            if(i < 0)
            {
                fError = true;
                continue;
            }
            str = str.Mid(i + (int)_tcslen(_T("index:")));

            if(_stscanf(str, _T("%d"), &id) != 1 || id < 0 || id >= 32)
            {
                fError = true;
                continue;
            }

            m_langs[id].id = langid;
            m_langs[id].name = lang_tbl[find_lang(langid)].lang_long;
            m_langs[id].alt = lang_tbl[find_lang(langid)].lang_long;

            delay = 0;
        }
        else if(id >= 0 && entry == _T("alt"))
        {
            m_langs[id].alt = str;
        }
        else if(id >= 0 && entry == _T("delay"))
        {
            bool fNegative = false;
            if(str[0] == '-') fNegative = true;
            str.TrimLeft(_T("+-"));

            TCHAR c;
            int hh, mm, ss, ms;
            if(_stscanf(str, _T("%d%c%d%c%d%c%d"), &hh, &c, &mm, &c, &ss, &c, &ms) != 4 + 3)
            {
                fError = true;
                continue;
            }

            delay += (hh * 60 * 60 * 1000 + mm * 60 * 1000 + ss * 1000 + ms) * (fNegative ? -1 : 1);
        }
        else if(id >= 0 && entry == _T("timestamp"))
        {
            SubPos sb;

            sb.vobid = vobid;
            sb.cellid = cellid;
            sb.celltimestamp = celltimestamp;
            sb.fValid = true;

            bool fNegative = false;
            if(str[0] == '-') fNegative = true;
            str.TrimLeft(_T("+-"));

            TCHAR c;
            int hh, mm, ss, ms;
            if(_stscanf(str, _T("%d%c%d%c%d%c%d"), &hh, &c, &mm, &c, &ss, &c, &ms) != 4 + 3)
            {
                fError = true;
                continue;
            }

            sb.start = (hh * 60 * 60 * 1000 + mm * 60 * 1000 + ss * 1000 + ms) * (fNegative ? -1 : 1) + delay;

            i = str.Find(_T("filepos:"));
            if(i < 0)
            {
                fError = true;
                continue;
            }
            str = str.Mid(i + (int)_tcslen(_T("filepos:")));

            unsigned long long filepos;
            if(_stscanf(str, _T("%llx"), &filepos) != 1)
            {
                fError = true;
                continue;
            }
            sb.filepos = (__int64)filepos;

            if(delay < 0 && m_langs[id].subpos.GetCount() > 0)
            {
                __int64 ts = m_langs[id].subpos[m_langs[id].subpos.GetCount() - 1].start;

                if(sb.start < ts)
                {
                    delay += (int)(ts - sb.start);
                    sb.start = ts;
                }
            }

            m_langs[id].subpos.Add(sb);
        }
        else fError = true;
    }

    return(!fError);
}

static bool IsPackHeader(const BYTE* p)
{
    return p[0] == 0x00 && p[1] == 0x00 && p[2] == 0x01 && p[3] == 0xba;
}

bool CVobSubFile::ReadSub(CString fn)
{
    FilePtr f = OpenBinary(fn);
    if(!f) return(false);

    if(fseek(f.get(), 0, SEEK_END) != 0) return(false);
    long length = ftell(f.get());
    if(length < 0 || fseek(f.get(), 0, SEEK_SET) != 0) return(false);

    m_sub.assign((size_t)length, 0);

    size_t pos = 0, len;
    BYTE buff[2048];
    while((len = fread(buff, 1, sizeof(buff), f.get())) >= 4 && IsPackHeader(buff))
    {
        memcpy(&m_sub[pos], buff, len);
        pos += len;
    }

    return(true);
}

bool CVobSubFile::ReadIfo(CString fn)
{
    FilePtr f = OpenBinary(fn);
    if(!f) return(false);

    /* PGC1 */

    DWORD pos, offset;
    if(fseek(f.get(), 0xc0 + 0x0c, SEEK_SET) != 0 || !ReadBE32(f.get(), pos)) return(false);
    if(fseek(f.get(), (long)(pos * 0x800 + 0x0c), SEEK_SET) != 0 || !ReadBE32(f.get(), offset)) return(false);

    /* Subpic palette */

    if(fseek(f.get(), (long)(pos * 0x800 + offset + 0xa4), SEEK_SET) != 0) return(false);

    for(ptrdiff_t i = 0; i < 16; i++)
    {
        BYTE yuv[4];
        if(fread(yuv, 1, 4, f.get()) != 4) return(false);
        BYTE y = yuv[1], u = yuv[2], v = yuv[3];

        y = (y - 16) * 255 / 219;

        m_orgpal[i].rgbRed = (BYTE)std::min(std::max(1.0 * y + 1.4022 * (u - 128), 0.0), 255.0);
        m_orgpal[i].rgbGreen = (BYTE)std::min(std::max(1.0 * y - 0.3456 * (u - 128) - 0.7145 * (v - 128), 0.0), 255.0);
        m_orgpal[i].rgbBlue = (BYTE)std::min(std::max(1.0 * y + 1.7710 * (v - 128), 0.0), 255.0);
    }

    return(true);
}

BYTE* CVobSubFile::GetPacket(int idx, int& packetsize, int& datasize, int iLang)
{
    BYTE* ret = NULL;

    if(iLang < 0 || iLang >= 32) iLang = m_iLang;
    CAtlArray<SubPos>& sp = m_langs[iLang].subpos;

    do
    {
        if(idx < 0 || idx >= sp.GetCount())
            break;

        if(sp[idx].filepos < 0 || (size_t)sp[idx].filepos > m_sub.size())
            break;
        size_t subpos = (size_t)sp[idx].filepos;

        BYTE buff[0x800];
        auto readBlock = [&]() -> bool
        {
            if(m_sub.size() - subpos < sizeof(buff)) return(false);
            memcpy(buff, &m_sub[subpos], sizeof(buff));
            subpos += sizeof(buff);
            return(true);
        };
        if(!readBlock())
            break;

        // let's check a few things to make sure...
        if(ReadLE32(&buff[0x00]) != 0xba010000
           || ReadLE32(&buff[0x0e]) != 0xbd010000
           || !(buff[0x15] & 0x80)
           || (buff[0x17] & 0xf0) != 0x20
           || (buff[buff[0x16] + 0x17] & 0xe0) != 0x20
           || (buff[buff[0x16] + 0x17] & 0x1f) != iLang)
            break;

        packetsize = (buff[buff[0x16] + 0x18] << 8) + buff[buff[0x16] + 0x19];
        datasize = (buff[buff[0x16] + 0x1a] << 8) + buff[buff[0x16] + 0x1b];

        if(packetsize <= 0) break;
        ret = new (std::nothrow) BYTE[packetsize];
        if(!ret) break;

        int i = 0, sizeleft = packetsize;
        for(ptrdiff_t size;
            i < packetsize;
            i += size, sizeleft -= size)
        {
            int hsize = 0x18 + buff[0x16];
            size = std::min(sizeleft, 0x800 - hsize);
            memcpy(&ret[i], &buff[hsize], size);

            if(size != sizeleft)
            {
                while(readBlock())
                {
                    if(buff[0x16] + 0x17 < (int)sizeof(buff) && buff[buff[0x16] + 0x17] == (iLang | 0x20))
                        break;
                }
            }
        }

        if(i != packetsize || sizeleft > 0)
            delete [] ret, ret = NULL;
    }
    while(false);

    return(ret);
}

bool CVobSubFile::GetFrame(int idx, int iLang)
{
    if(iLang < 0 || iLang >= 32) iLang = m_iLang;
    CAtlArray<SubPos>& sp = m_langs[iLang].subpos;

    if(idx < 0 || idx >= sp.GetCount())
        return(false);

    if(m_img.iLang != iLang || m_img.iIdx != idx)
    {
        int packetsize = 0, datasize = 0;
        std::unique_ptr<BYTE[]> buff(GetPacket(idx, packetsize, datasize, iLang));
        if(!buff || packetsize <= 0 || datasize <= 0) return(false);

        m_img.start = sp[idx].start;
        m_img.delay = idx < (sp.GetCount() - 1)
                      ? sp[idx+1].start - sp[idx].start
                      : 3000;

        bool ret = m_img.Decode(buff.get(), packetsize, datasize, m_fCustomPal, m_tridx, m_orgpal, m_cuspal, true);

        if(idx < (sp.GetCount() - 1))
            m_img.delay = std::min(m_img.delay, sp[idx+1].start - m_img.start);

        if(!ret) return(false);

        m_img.iIdx = idx;
        m_img.iLang = iLang;
    }

    return(m_fOnlyShowForcedSubs ? m_img.fForced : true);
}

int CVobSubFile::GetFrameIdxByTimeStamp(__int64 time)
{
    if(m_iLang < 0 || m_iLang >= 32)
        return(-1);

    CAtlArray<SubPos>& sp = m_langs[m_iLang].subpos;

    int i = 0, j = (int)sp.GetCount() - 1, ret = -1;

    if(j >= 0 && time >= sp[j].start)
        return(j);

    while(i < j)
    {
        int mid = (i + j) >> 1;
        int midstart = (int)sp[mid].start;

        if(time == midstart)
        {
            ret = mid;
            break;
        }
        else if(time < midstart)
        {
            ret = -1;
            if(j == mid) mid--;
            j = mid;
        }
        else if(time > midstart)
        {
            ret = mid;
            if(i == mid) mid++;
            i = mid;
        }
    }

    return(ret);
}

//

int CVobSubFile::GetStreamCount() const
{
    int count = 0;
    for(ptrdiff_t i = 0; i < 32; i++)
        if(m_langs[i].subpos.GetCount()) count++;
    return count;
}

int CVobSubFile::GetStream() const
{
    int stream = 0;
    for(ptrdiff_t i = 0; i < m_iLang && i < 32; i++)
        if(!m_langs[i].subpos.IsEmpty()) stream++;
    return stream;
}

bool CVobSubFile::SetStream(int iStream)
{
    if(iStream < 0) return false;
    for(ptrdiff_t i = 0; i < 32; i++)
    {
        if(m_langs[i].subpos.IsEmpty())
            continue;
        if(iStream-- == 0)
        {
            m_iLang = (int)i;
            m_img.Invalidate();
            return true;
        }
    }
    return false;
}

bool CVobSubFile::GetStreamName(int iStream, CString& name) const
{
    if(iStream < 0) return false;
    for(ptrdiff_t i = 0; i < 32; i++)
    {
        if(m_langs[i].subpos.IsEmpty())
            continue;
        if(iStream-- == 0)
        {
            name = m_langs[i].alt;
            return true;
        }
    }
    return false;
}

size_t CVobSubFile::GetStartPosition(REFERENCE_TIME rt)
{
    if(m_iLang < 0 || m_iLang >= 32)
        return 0;

    rt /= 10000;
    int i = GetFrameIdxByTimeStamp(rt);
    if(i < 0) i = 0;

    const int count = (int)m_langs[m_iLang].subpos.GetCount();
    while(i < count)
    {
        if(GetFrame(i) && rt < (m_img.start + m_img.delay))
            return (size_t)(i + 1);
        i++;
    }

    return 0;
}

size_t CVobSubFile::GetNext(size_t pos)
{
    if(pos == 0 || m_iLang < 0 || m_iLang >= 32)
        return 0;

    const int count = (int)m_langs[m_iLang].subpos.GetCount();
    for(int i = (int)pos; i < count; i++)
    {
        if(GetFrame(i))
            return (size_t)(i + 1);
    }

    return 0;
}

REFERENCE_TIME CVobSubFile::GetStart(size_t pos)
{
    if(pos == 0) return 0;
    int i = (int)pos - 1;
    return GetFrame(i) ? 10000LL * m_img.start : 0;
}

REFERENCE_TIME CVobSubFile::GetStop(size_t pos)
{
    if(pos == 0) return 0;
    int i = (int)pos - 1;
    return GetFrame(i) ? 10000LL * (m_img.start + m_img.delay) : 0;
}

bool CVobSubFile::GetInterval(REFERENCE_TIME rt, REFERENCE_TIME& start, REFERENCE_TIME& stop)
{
    rt /= 10000;

    int i = GetFrameIdxByTimeStamp(rt);

    if(!GetFrame(i))
        return(false);

    if(rt >= (m_img.start + m_img.delay))
    {
        if(!GetFrame(++i))
            return(false);
    }

    start = 10000LL * m_img.start;
    stop = 10000LL * (m_img.start + m_img.delay);
    return(true);
}

bool CVobSubFile::Render(SubPicDesc& spd, REFERENCE_TIME rt, RECT& bbox)
{
    if(spd.bpp != 32) return(false);

    rt /= 10000;

    if(!GetFrame(GetFrameIdxByTimeStamp(rt)))
        return(false);

    if(rt >= (m_img.start + m_img.delay))
        return(false);

    return CVobSubSettings::Render(spd, bbox);
}

// StretchBlt

static void PixelAtBiLinear(RGBQUAD& c, int x, int y, CVobSubImage& src)
{
    int w = src.rect.Width(),
        h = src.rect.Height();

    int x1 = (x >> 16), y1 = (y >> 16) * w,
        x2 = std::min(x1 + 1, w - 1), y2 = std::min(y1 + w, (h - 1) * w);

    RGBQUAD* ptr = src.lpPixels;

    RGBQUAD c11 = ptr[y1 + x1],	c12 = ptr[y1 + x2],
            c21 = ptr[y2 + x1],	c22 = ptr[y2 + x2];

    __int64 u2 = x & 0xffff,
            v2 = y & 0xffff,
            u1 = 0x10000 - u2,
            v1 = 0x10000 - v2;

    int v1u1 = int(v1 * u1 >> 16) * c11.rgbReserved,
        v1u2 = int(v1 * u2 >> 16) * c12.rgbReserved,
        v2u1 = int(v2 * u1 >> 16) * c21.rgbReserved,
        v2u2 = int(v2 * u2 >> 16) * c22.rgbReserved;

    c.rgbRed = (c11.rgbRed * v1u1 + c12.rgbRed * v1u2
                + c21.rgbRed * v2u1 + c22.rgbRed * v2u2) >> 24;
    c.rgbGreen = (c11.rgbGreen * v1u1 + c12.rgbGreen * v1u2
                  + c21.rgbGreen * v2u1 + c22.rgbGreen * v2u2) >> 24;
    c.rgbBlue = (c11.rgbBlue * v1u1 + c12.rgbBlue * v1u2
                 + c21.rgbBlue * v2u1 + c22.rgbBlue * v2u2) >> 24;
    c.rgbReserved = (v1u1 + v1u2
                     + v2u1 + v2u2) >> 16;
}

static void StretchBlt(SubPicDesc& spd, CRect dstrect, CVobSubImage& src, int alpha)
{
    if(dstrect.IsRectEmpty()) return;

    if((dstrect & CRect(0, 0, spd.w, spd.h)).IsRectEmpty()) return;

    int sw = src.rect.Width(),
        sh = src.rect.Height(),
        dw = dstrect.Width(),
        dh = dstrect.Height();

    int srcx = 0,
        srcy = 0,
        srcdx = (sw << 16) / dw >> 1,
        srcdy = (sh << 16) / dh >> 1;

    if(dstrect.left < 0)
    {
        srcx = -dstrect.left * (srcdx << 1);
        dstrect.left = 0;
    }
    if(dstrect.top < 0)
    {
        srcy = -dstrect.top * (srcdy << 1);
        dstrect.top = 0;
    }
    if(dstrect.right > spd.w)
    {
        dstrect.right = spd.w;
    }
    if(dstrect.bottom > spd.h)
    {
        dstrect.bottom = spd.h;
    }

    if((dstrect & CRect(0, 0, spd.w, spd.h)).IsRectEmpty()) return;

    dw = dstrect.Width();
    dh = dstrect.Height();

    for(ptrdiff_t y = dstrect.top; y < dstrect.bottom; y++, srcy += (srcdy << 1))
    {
        RGBQUAD* ptr = (RGBQUAD*) & ((BYTE*)spd.bits)[y*spd.pitch] + dstrect.left;
        RGBQUAD* endptr = ptr + dw;

        for(ptrdiff_t sx = srcx; ptr < endptr; sx += (srcdx << 1), ptr++)
        {
//			PixelAtBiLinear(*ptr,	sx,			srcy,		src);
////
            RGBQUAD cc[4];

            PixelAtBiLinear(cc[0],	sx,			srcy,		src);
            PixelAtBiLinear(cc[1],	sx + srcdx,	srcy,		src);
            PixelAtBiLinear(cc[2],	sx,			srcy + srcdy,	src);
            PixelAtBiLinear(cc[3],	sx + srcdx,	srcy + srcdy,	src);

            ptr->rgbRed = (cc[0].rgbRed + cc[1].rgbRed + cc[2].rgbRed + cc[3].rgbRed) >> 2;
            ptr->rgbGreen = (cc[0].rgbGreen + cc[1].rgbGreen + cc[2].rgbGreen + cc[3].rgbGreen) >> 2;
            ptr->rgbBlue = (cc[0].rgbBlue + cc[1].rgbBlue + cc[2].rgbBlue + cc[3].rgbBlue) >> 2;
            ptr->rgbReserved = (cc[0].rgbReserved + cc[1].rgbReserved + cc[2].rgbReserved + cc[3].rgbReserved) >> 2;
////
            if(alpha < 100) ptr->rgbReserved = (BYTE)(ptr->rgbReserved * std::max(alpha, 0) / 100); // the .idx "alpha"

            ptr->rgbRed = ptr->rgbRed * ptr->rgbReserved >> 8;
            ptr->rgbGreen = ptr->rgbGreen * ptr->rgbReserved >> 8;
            ptr->rgbBlue = ptr->rgbBlue * ptr->rgbReserved >> 8;
            ptr->rgbReserved = ~ptr->rgbReserved;

        }
    }
}

//
// CVobSubSettings
//

void CVobSubSettings::InitSettings()
{
    m_size = CSize(720, 480);
    m_toff = m_x = m_y = 0;
    m_org = CPoint(0, 0);
    m_scale_x = m_scale_y = m_alpha = 100;
    m_fadein = m_fadeout = 50;
    m_fSmooth = 0;
    m_fAlign = false;
    m_alignhor = m_alignver = 0;
    m_fOnlyShowForcedSubs = false;
    m_fCustomPal = false;
    m_tridx = 0;
    memset(m_orgpal, 0, sizeof(m_orgpal));
    memset(m_cuspal, 0, sizeof(m_cuspal));
}

bool CVobSubSettings::GetCustomPal(RGBQUAD* cuspal, int& tridx)
{
    memcpy(cuspal, m_cuspal, sizeof(RGBQUAD) * 4);
    tridx = m_tridx;
    return(m_fCustomPal);
}

void CVobSubSettings::SetCustomPal(RGBQUAD* cuspal, int tridx)
{
    memcpy(m_cuspal, cuspal, sizeof(RGBQUAD) * 4);
    m_tridx = tridx & 0xf;
    for(ptrdiff_t i = 0; i < 4; i++) m_cuspal[i].rgbReserved = (tridx & (1 << i)) ? 0 : 0xff;
    m_img.Invalidate();
}

void CVobSubSettings::GetDestrect(CRect& r)
{
    int w = MulDiv(m_img.rect.Width(), m_scale_x, 100);
    int h = MulDiv(m_img.rect.Height(), m_scale_y, 100);

    if(!m_fAlign)
    {
        r.left = MulDiv(m_img.rect.left, m_scale_x, 100);
        r.right = MulDiv(m_img.rect.right, m_scale_x, 100);
        r.top = MulDiv(m_img.rect.top, m_scale_y, 100);
        r.bottom = MulDiv(m_img.rect.bottom, m_scale_y, 100);
    }
    else
    {
        switch(m_alignhor)
        {
        case 0:
            r.left = 0;
            r.right = w;
            break; // left
        case 1:
            r.left = -(w >> 1);
            r.right = -(w >> 1) + w;
            break; // center
        case 2:
            r.left = -w;
            r.right = 0;
            break; // right
        default:
            r.left = MulDiv(m_img.rect.left, m_scale_x, 100);
            r.right = MulDiv(m_img.rect.right, m_scale_x, 100);
            break;
        }

        switch(m_alignver)
        {
        case 0:
            r.top = 0;
            r.bottom = h;
            break; // top
        case 1:
            r.top = -(h >> 1);
            r.bottom = -(h >> 1) + h;
            break; // center
        case 2:
            r.top = -h;
            r.bottom = 0;
            break; // bottom
        default:
            r.top = MulDiv(m_img.rect.top, m_scale_y, 100);
            r.bottom = MulDiv(m_img.rect.bottom, m_scale_y, 100);
            break;
        }
    }

    r += m_org;
}

void CVobSubSettings::GetDestrect(CRect& r, int w, int h)
{
    GetDestrect(r);

    r.left = MulDiv(r.left, w, m_size.cx);
    r.right = MulDiv(r.right, w, m_size.cx);
    r.top = MulDiv(r.top, h, m_size.cy);
    r.bottom = MulDiv(r.bottom, h, m_size.cy);
}

void CVobSubSettings::SetAlignment(bool fAlign, int x, int y, int hor, int ver)
{
    m_fAlign = fAlign;
    if(fAlign)
    {
        m_org.x = MulDiv(m_size.cx, x, 100);
        m_org.y = MulDiv(m_size.cy, y, 100);
        m_alignhor = std::min(std::max(hor, 0), 2);
        m_alignver = std::min(std::max(ver, 0), 2);
    }
    else
    {
        m_org.x = m_x;
        m_org.y = m_y;
    }
}

bool CVobSubSettings::Render(SubPicDesc& spd, RECT& bbox)
{
    CRect r;
    GetDestrect(r, spd.w, spd.h);
    StretchBlt(spd, r, m_img, m_alpha);
    r &= CRect(CPoint(0, 0), CSize(spd.w, spd.h));
    bbox = r;
    return(!r.IsRectEmpty());
}

//
// CVobSubStream
//

CVobSubStream::CVobSubStream()
    : m_nextId(0)
    , m_decodedId(0)
{
}

CVobSubStream::~CVobSubStream()
{
}

void CVobSubStream::Open(CString name, const BYTE* pData, int len)
{
    CAutoLock cAutoLock(&m_csSubPics);

    InitSettings();
    m_subpics.clear();
    m_img.Invalidate();
    m_decodedId = 0;
    m_name = name;

    if(!pData || len <= 0)
        return;

    CAtlList<CString> lines;
    Explode(CString(CStringA((const char*)pData, len)), lines, '\n');
    while(lines.GetCount())
    {
        CString line = lines.RemoveHead().Trim();
        if(line.IsEmpty() || line[0] == _T('#'))
            continue;

        CAtlList<CString> sl;
        Explode(line, sl, ':', 2);
        if(sl.GetCount() != 2) continue;
        CString key = sl.GetHead().Trim().MakeLower();
        CString value = sl.GetTail().Trim();

        if(key == _T("size"))
        {
            int x = 0, y = 0;
            if(_stscanf(value, _T("%dx%d"), &x, &y) == 2 || _stscanf(value, _T("%dx %d"), &x, &y) == 2)
                m_size = CSize(x, y);
        }
        else if(key == _T("org"))
        {
            if(_stscanf(value, _T("%d, %d"), &m_x, &m_y) == 2 || _stscanf(value, _T("%d,%d"), &m_x, &m_y) == 2)
                m_org = CPoint(m_x, m_y);
        }
        else if(key == _T("scale"))
        {
            _stscanf(value, _T("%d%%, %d%%"), &m_scale_x, &m_scale_y);
        }
        else if(key == _T("alpha"))
        {
            _stscanf(value, _T("%d%%"), &m_alpha);
        }
        else if(key == _T("smooth"))
        {
            CString v = value;
            v.MakeUpper();
            m_fSmooth =
                v == _T("0") || v == _T("OFF") ? 0 :
                v == _T("1") || v == _T("ON") ? 1 :
                v == _T("2") || v == _T("OLD") ? 2 :
                0;
        }
        else if(key == _T("align"))
        {
            CString v = value;
            v.MakeUpper();
            CAtlList<CString> toks;
            Explode(v, toks, ' ');
            if(toks.GetCount() == 4)
            {
                POSITION p = toks.GetHeadPosition();
                toks.GetNext(p);
                toks.RemoveAt(p);
            }
            if(toks.GetCount() == 3)
            {
                m_fAlign = toks.RemoveHead() == _T("ON");
                CString hor = toks.GetHead(), ver = toks.GetTail();
                m_alignhor = hor == _T("LEFT") ? 0 : hor == _T("CENTER") ? 1 : hor == _T("RIGHT") ? 2 : 1;
                m_alignver = ver == _T("TOP") ? 0 : ver == _T("CENTER") ? 1 : ver == _T("BOTTOM") ? 2 : 2;
            }
        }
        else if(key == _T("fade in/out") || key == _T("fadein/out"))
        {
            _stscanf(value, _T("%d, %d"), &m_fadein, &m_fadeout);
        }
        else if(key == _T("time offset"))
        {
            m_toff = (unsigned int)_tcstol(value, NULL, 10);
        }
        else if(key == _T("forced subs"))
        {
            CString v = value;
            v.MakeUpper();
            m_fOnlyShowForcedSubs = (v == _T("1") || v == _T("ON"));
        }
        else if(key == _T("palette"))
        {
            CAtlList<CString> pals;
            Explode(value, pals, ',', 16);
            for(ptrdiff_t i = 0; i < 16 && pals.GetCount(); i++)
            {
                unsigned long c = (unsigned long)_tcstol(pals.RemoveHead().Trim(), NULL, 16);
                m_orgpal[i].rgbBlue = (BYTE)(c & 0xff);
                m_orgpal[i].rgbGreen = (BYTE)((c >> 8) & 0xff);
                m_orgpal[i].rgbRed = (BYTE)((c >> 16) & 0xff);
                m_orgpal[i].rgbReserved = 0;
            }
        }
        else if(key == _T("custom colors"))
        {
            CAtlList<CString> parts;
            CString first = Explode(value, parts, ',', 3);
            first.MakeUpper();
            m_fCustomPal = (first == _T("ON") || first == _T("1"));
            if(parts.GetCount() == 3)
            {
                parts.RemoveHead();
                CAtlList<CString> tridxList, colorsList;
                Explode(parts.RemoveHead(), tridxList, ':', 2);
                int tridx = 0;
                if(tridxList.GetCount() == 2 && tridxList.RemoveHead().Trim().MakeLower() == _T("tridx"))
                {
                    CString trs = tridxList.RemoveHead().Trim();
                    for(int i = 0; i < 4 && i < trs.GetLength(); i++)
                        tridx |= ((trs[i] == _T('1')) ? 1 : 0) << i;
                }
                Explode(parts.RemoveHead(), colorsList, ':', 2);
                RGBQUAD pal[4];
                memset(pal, 0, sizeof(pal));
                if(colorsList.GetCount() == 2 && colorsList.RemoveHead().Trim().MakeLower() == _T("colors"))
                {
                    CAtlList<CString> hexes;
                    Explode(colorsList.RemoveHead(), hexes, ',', 4);
                    for(ptrdiff_t i = 0; i < 4 && hexes.GetCount(); i++)
                    {
                        unsigned long c = (unsigned long)_tcstol(hexes.RemoveHead().Trim(), NULL, 16);
                        pal[i].rgbBlue = (BYTE)(c & 0xff);
                        pal[i].rgbGreen = (BYTE)((c >> 8) & 0xff);
                        pal[i].rgbRed = (BYTE)((c >> 16) & 0xff);
                        pal[i].rgbReserved = 0;
                    }
                }
                SetCustomPal(pal, tridx);
            }
        }
    }
}

void CVobSubStream::Add(REFERENCE_TIME tStart, REFERENCE_TIME tStop, const BYTE* pData, int len)
{
    if(!pData || len <= 4 || (((pData[0] << 8) | pData[1]) != len))
        return;

    CVobSubImage vsi;
    vsi.GetPacketInfo(const_cast<BYTE*>(pData), (pData[0] << 8) | pData[1], (pData[2] << 8) | pData[3]);

    std::unique_ptr<SubPic> p(new SubPic());
    p->tStart = tStart;
    p->tStop = vsi.delay > 0 ? (tStart + 10000LL * vsi.delay) : tStop;
    p->data.assign(pData, pData + len);

    CAutoLock cAutoLock(&m_csSubPics);
    p->id = ++m_nextId;
    while(!m_subpics.empty() && m_subpics.back()->tStart >= tStart)
    {
        if(m_subpics.back()->id == m_decodedId)
        {
            m_decodedId = 0;
            m_img.Invalidate();
        }
        m_subpics.pop_back();
    }
    m_subpics.push_back(std::move(p));
}

void CVobSubStream::RemoveAll()
{
    CAutoLock cAutoLock(&m_csSubPics);
    m_subpics.clear();
    m_decodedId = 0;
    m_img.Invalidate();
}

size_t CVobSubStream::GetStartPosition(REFERENCE_TIME rt)
{
    CAutoLock cAutoLock(&m_csSubPics);
    for(size_t i = m_subpics.size(); i > 0; i--)
    {
        const SubPic* sp = m_subpics[i - 1].get();
        if(sp->tStart <= rt)
        {
            if(sp->tStop <= rt)
                return (i < m_subpics.size()) ? (i + 1) : 0;
            return i;
        }
    }
    return m_subpics.empty() ? 0 : 1;
}

size_t CVobSubStream::GetNext(size_t pos)
{
    CAutoLock cAutoLock(&m_csSubPics);
    if(pos == 0 || pos >= m_subpics.size())
        return 0;
    return pos + 1;
}

REFERENCE_TIME CVobSubStream::GetStart(size_t pos)
{
    CAutoLock cAutoLock(&m_csSubPics);
    if(pos == 0 || pos > m_subpics.size())
        return 0;
    return m_subpics[pos - 1]->tStart;
}

REFERENCE_TIME CVobSubStream::GetStop(size_t pos)
{
    CAutoLock cAutoLock(&m_csSubPics);
    if(pos == 0 || pos > m_subpics.size())
        return 0;
    return m_subpics[pos - 1]->tStop;
}

bool CVobSubStream::Render(SubPicDesc& spd, REFERENCE_TIME rt, RECT& bbox)
{
    if(spd.bpp != 32)
        return false;

    CAutoLock cAutoLock(&m_csSubPics);
    for(size_t i = m_subpics.size(); i > 0; i--)
    {
        SubPic* sp = m_subpics[i - 1].get();
        if(sp->tStart <= rt && rt < sp->tStop)
        {
            if(m_decodedId != sp->id)
            {
                BYTE* pData = sp->data.data();
                if(!m_img.Decode(
                       pData, (pData[0] << 8) | pData[1], (pData[2] << 8) | pData[3],
                       m_fCustomPal, m_tridx, m_orgpal, m_cuspal, true))
                    return false;
                m_decodedId = sp->id;
            }

            if(m_fOnlyShowForcedSubs && !m_img.fForced)
                return false;

            return CVobSubSettings::Render(spd, bbox);
        }
    }

    return false;
}

/////////////////////////////////////////////////////////

