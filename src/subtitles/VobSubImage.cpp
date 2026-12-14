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

#include "VobSubImage.h"

#include <algorithm>

CVobSubImage::CVobSubImage()
{
	iLang = iIdx = -1;
	fForced = false;
	start = delay = 0;
	rect = CRect(0,0,0,0);
	lpPixels = lpTemp1 = lpTemp2 = NULL;
	org = CSize(0,0);
}

CVobSubImage::~CVobSubImage()
{
	Free();
}

bool CVobSubImage::Alloc(int w, int h)
{
	// if there is nothing to crop TrimSubImage might even add a 1 pixel
	// wide border around the text, that's why we need a bit more memory
	// to be allocated.

	if(lpTemp1 == NULL || w*h > org.cx*org.cy || (w+2)*(h+2) > (org.cx+2)*(org.cy+2))
	{
		Free();

		lpTemp1 = new (std::nothrow) RGBQUAD[w*h];
		if(!lpTemp1) return(false);

		lpTemp2 = new (std::nothrow) RGBQUAD[(w+2)*(h+2)];
		if(!lpTemp2) {delete [] lpTemp1; lpTemp1 = NULL; return(false);}

		org.cx = w; 
		org.cy = h;
	}

	lpPixels = lpTemp1;

	return(true);
}

void CVobSubImage::Free()
{
	if(lpTemp1) delete [] lpTemp1;
	lpTemp1 = NULL;

	if(lpTemp2) delete [] lpTemp2;
	lpTemp2 = NULL;

	lpPixels = NULL;
}

bool CVobSubImage::Decode(BYTE* lpData, int packetsize, int datasize,
						  bool fCustomPal, 
						  int tridx, 
						  RGBQUAD* orgpal /*[16]*/, RGBQUAD* cuspal /*[4]*/,
						  bool fTrim)
{
	GetPacketInfo(lpData, packetsize, datasize);

	if(rect.Width() <= 0 || rect.Height() <= 0 || datasize > packetsize) return(false);
	if(!Alloc(rect.Width(), rect.Height())) return(false);
	nEnd = datasize;

	lpPixels = lpTemp1;

	nPlane = 0;
	fAligned = 1;

	this->fCustomPal = fCustomPal;
	this->orgpal = orgpal;
	this->tridx = tridx;
	this->cuspal = cuspal;

	CPoint p(rect.left, rect.top);

	int end0 = std::min<int>(nOffset[1], datasize);
	int end1 = datasize;

	while((nPlane == 0 && nOffset[0] < end0) || (nPlane == 1 && nOffset[1] < end1))
	{
		DWORD code;

		if((code = GetNibble(lpData)) >= 0x4
		|| (code = (code << 4) | GetNibble(lpData)) >= 0x10
		|| (code = (code << 4) | GetNibble(lpData)) >= 0x40
		|| (code = (code << 4) | GetNibble(lpData)) >= 0x100)
		{
			DrawPixels(p, code >> 2, code & 3);
			if((p.x += code >> 2) < rect.right) continue;
		}

		DrawPixels(p, rect.right - p.x, code & 3);

		if(!fAligned) GetNibble(lpData); // align to byte

		p.x = rect.left;
		p.y++;
		nPlane = 1 - nPlane;
	}

	rect.bottom = std::min<LONG>(p.y, rect.bottom);

	if(fTrim) TrimSubImage();

	return(true);
}

void CVobSubImage::GetPacketInfo(BYTE* lpData, int packetsize, int datasize)
{
//	delay = 0;

	int i, nextctrlblk = datasize;
	WORD pal = 0, tr = 0;

	do
	{
		i = nextctrlblk;
		if(i < 0 || i + 4 > packetsize) return;

		int t = (lpData[i] << 8) | lpData[i+1]; i += 2;
		nextctrlblk = (lpData[i] << 8) | lpData[i+1]; i += 2;

		if(nextctrlblk > packetsize || nextctrlblk < datasize)
		{
			return;
		}

		bool fBreak = false;

		while(!fBreak && i < packetsize)
		{
			int len = 0;

			switch(lpData[i])
			{
				case 0x00: len = 0; break;
				case 0x01: len = 0; break;
				case 0x02: len = 0; break;
				case 0x03: len = 2; break;
				case 0x04: len = 2; break;
				case 0x05: len = 6; break;
				case 0x06: len = 4; break;
				default: len = 0; break;
			}

			if(i+len >= packetsize)
			{
				break;
			}

			switch(lpData[i++])
			{
				case 0x00: // forced start displaying
					fForced = true;
					break;
				case 0x01: // start displaying
					fForced = false;
					break;
				case 0x02: // stop displaying
					delay = 1024 * t / 90;
					break;
				case 0x03:
					pal = (lpData[i] << 8) | lpData[i+1]; i += 2;
					break;
				case 0x04:
					tr = (lpData[i] << 8) | lpData[i+1]; i += 2;
//tr &= 0x00f0;
					break;
				case 0x05:
					rect = CRect((lpData[i] << 4) + (lpData[i+1] >> 4), 
						(lpData[i+3] << 4) + (lpData[i+4] >> 4), 
						((lpData[i+1] & 0x0f) << 8) + lpData[i+2] + 1, 
						((lpData[i+4] & 0x0f) << 8) + lpData[i+5] + 1);
					i += 6;
					break;
				case 0x06:
					nOffset[0] = (lpData[i] << 8) + lpData[i+1]; i += 2;
					nOffset[1] = (lpData[i] << 8) + lpData[i+1]; i += 2;
					break;
				case 0xff: // end of ctrlblk
					fBreak = true;
					continue;
				default: // skip this ctrlblk
					fBreak = true;
					break;
			}
		}
	}
	while(i <= nextctrlblk && i < packetsize);

	for(i = 0; i < 4; i++) 
	{
		this->pal[i].pal = (pal >> (i << 2)) & 0xf;
		this->pal[i].tr = (tr >> (i << 2)) & 0xf;
	}
}

BYTE CVobSubImage::GetNibble(BYTE* lpData)
{
	WORD& off = nOffset[nPlane];
	if(off >= nEnd)
	{
		off = 0xffff;
		return(0);
	}
	BYTE ret = (lpData[off] >> (fAligned << 2)) & 0x0f;
	fAligned = !fAligned;
	off += fAligned;
	return(ret);
}

void CVobSubImage::DrawPixels(CPoint p, int length, int colorid)
{
	if(length <= 0
	|| p.x + length < rect.left
	|| p.x >= rect.right
	|| p.y < rect.top
	|| p.y >= rect.bottom) 
	{
		return;
	}

	if(p.x < rect.left) p.x = rect.left;
	if(p.x + length >= rect.right) length = rect.right - p.x;

	RGBQUAD* ptr = &lpPixels[rect.Width() * (p.y - rect.top) + (p.x - rect.left)];

	RGBQUAD c;

	if(!fCustomPal) 
	{
		c = orgpal[pal[colorid].pal];
		c.rgbReserved = (pal[colorid].tr<<4)|pal[colorid].tr;
	}
	else
	{
		c = cuspal[colorid];
	}

	while(length-- > 0) *ptr++ = c;
}

void CVobSubImage::TrimSubImage()
{
	CRect r;
	r.left = rect.Width();
	r.top = rect.Height();
	r.right = 0;
	r.bottom = 0;

	RGBQUAD* ptr = lpTemp1;

	for(ptrdiff_t j = 0, y = rect.Height(); j < y; j++)
	{
		for(ptrdiff_t i = 0, x = rect.Width(); i < x; i++, ptr++)
		{
			if(ptr->rgbReserved)
			{
				if(r.top > j) r.top = j;
				if(r.bottom < j) r.bottom = j;
				if(r.left > i) r.left = i; 
				if(r.right < i) r.right = i; 
			}
		}
	}

	if(r.left > r.right || r.top > r.bottom) return;

	r += CRect(0, 0, 1, 1);

	r &= CRect(CPoint(0,0), rect.Size());

	int w = r.Width(), h = r.Height();

	DWORD offset = r.top*rect.Width() + r.left;

	r += CRect(1, 1, 1, 1);

	DWORD* src = (DWORD*)&lpTemp1[offset];
	DWORD* dst = (DWORD*)&lpTemp2[1 + w + 1];

	memset(lpTemp2, 0, (1 + w + 1)*sizeof(RGBQUAD));

	for(ptrdiff_t height = h; height; height--, src += rect.Width())
	{
		*dst++ = 0;
		memcpy(dst, src, w*sizeof(RGBQUAD)); dst += w; 
		*dst++ = 0;
	}

	memset(dst, 0, (1 + w + 1)*sizeof(RGBQUAD));

	lpPixels = lpTemp2;

	rect = r + rect.TopLeft();
}

////////////////////////////////
