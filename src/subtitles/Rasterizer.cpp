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

#include "../compat/vsfm_compat.h"
#include "../compat/simd_compat.h"
#include <string.h>
#include <math.h>
#include <new>
#include <vector>
#include <algorithm>
#include "Rasterizer.h"
#include "SeparableFilter.h"

#ifndef _MAX	/* avoid collision with common (nonconforming) macros */
#define _MAX	(max)
#define _MIN	(min)
#define _IMPL_MAX max
#define _IMPL_MIN min
#else
#define _IMPL_MAX _MAX
#define _IMPL_MIN _MIN
#endif

int Rasterizer::getOverlayWidth()
{
    return mOverlayWidth * 8;
}

Rasterizer::Rasterizer()
    : fFirstSet(false), mpPathTypes(NULL), mpPathPoints(NULL), mPathPoints(0),
      mWidth(0), mHeight(0), mWideBorder(0), mpEdgeBuffer(NULL), mEdgeHeapSize(0),
      mEdgeNext(0), mpScanBuffer(NULL), mpOverlayBuffer(NULL)
{
    mOverlayWidth = mOverlayHeight = 0;
    mPathOffsetX = mPathOffsetY = 0;
    mOffsetX = mOffsetY = 0;
}

Rasterizer::~Rasterizer()
{
    _TrashPath();
    _TrashOverlay();
}

void Rasterizer::_TrashPath()
{
    free(mpPathTypes);
    free(mpPathPoints);
    mpPathTypes = NULL;
    mpPathPoints = NULL;
    mPathPoints = 0;
}

void Rasterizer::_TrashOverlay()
{
    delete [] mpOverlayBuffer;
    mpOverlayBuffer = NULL;
}

void Rasterizer::_ReallocEdgeBuffer(int edges)
{
    Edge* grown = (Edge*)realloc(mpEdgeBuffer, sizeof(Edge) * edges);
    if (!grown) throw std::bad_alloc();
    mpEdgeBuffer = grown;
    mEdgeHeapSize = edges;
}

void Rasterizer::_EvaluateBezier(int ptbase, bool fBSpline)
{
    const POINT* pt0 = mpPathPoints + ptbase;
    const POINT* pt1 = mpPathPoints + ptbase + 1;
    const POINT* pt2 = mpPathPoints + ptbase + 2;
    const POINT* pt3 = mpPathPoints + ptbase + 3;

    double x0 = pt0->x;
    double x1 = pt1->x;
    double x2 = pt2->x;
    double x3 = pt3->x;
    double y0 = pt0->y;
    double y1 = pt1->y;
    double y2 = pt2->y;
    double y3 = pt3->y;

    double cx3, cx2, cx1, cx0, cy3, cy2, cy1, cy0;

    if(fBSpline)
    {
        // 1   [-1 +3 -3 +1]
        // - * [+3 -6 +3  0]
        // 6   [-3  0 +3  0]
        //	   [+1 +4 +1  0]

        double _1div6 = 1.0 / 6.0;

        cx3 = _1div6 * (-  x0 + 3 * x1 - 3 * x2 + x3);
        cx2 = _1div6 * (3 * x0 - 6 * x1 + 3 * x2);
        cx1 = _1div6 * (-3 * x0	   + 3 * x2);
        cx0 = _1div6 * (x0 + 4 * x1 + 1 * x2);

        cy3 = _1div6 * (-  y0 + 3 * y1 - 3 * y2 + y3);
        cy2 = _1div6 * (3 * y0 - 6 * y1 + 3 * y2);
        cy1 = _1div6 * (-3 * y0     + 3 * y2);
        cy0 = _1div6 * (y0 + 4 * y1 + 1 * y2);
    }
    else // bezier
    {
        // [-1 +3 -3 +1]
        // [+3 -6 +3  0]
        // [-3 +3  0  0]
        // [+1  0  0  0]

        cx3 = -  x0 + 3 * x1 - 3 * x2 + x3;
        cx2 =  3 * x0 - 6 * x1 + 3 * x2;
        cx1 = -3 * x0 + 3 * x1;
        cx0 =    x0;

        cy3 = -  y0 + 3 * y1 - 3 * y2 + y3;
        cy2 =  3 * y0 - 6 * y1 + 3 * y2;
        cy1 = -3 * y0 + 3 * y1;
        cy0 =    y0;
    }

    //
    // This equation is from Graphics Gems I.
    //
    // The idea is that since we're approximating a cubic curve with lines,
    // any error we incur is due to the curvature of the line, which we can
    // estimate by calculating the maximum acceleration of the curve.  For
    // a cubic, the acceleration (second derivative) is a line, meaning that
    // the absolute maximum acceleration must occur at either the beginning
    // (|c2|) or the end (|c2+c3|).  Our bounds here are a little more
    // conservative than that, but that's okay.
    //
    // If the acceleration of the parametric formula is zero (c2 = c3 = 0),
    // that component of the curve is linear and does not incur any error.
    // If a=0 for both X and Y, the curve is a line segment and we can
    // use a step size of 1.

    double maxaccel1 = fabs(2 * cy2) + fabs(6 * cy3);
    double maxaccel2 = fabs(2 * cx2) + fabs(6 * cx3);

    double maxaccel = maxaccel1 > maxaccel2 ? maxaccel1 : maxaccel2;
    double h = 1.0;

    if(maxaccel > 8.0) h = sqrt(8.0 / maxaccel);

    if(!fFirstSet)
    {
        firstp.x = (LONG)cx0;
        firstp.y = (LONG)cy0;
        lastp = firstp;
        fFirstSet = true;
    }

    for(double t = 0; t < 1.0; t += h)
    {
        double x = cx0 + t * (cx1 + t * (cx2 + t * cx3));
        double y = cy0 + t * (cy1 + t * (cy2 + t * cy3));
        _EvaluateLine(lastp.x, lastp.y, (int)x, (int)y);
    }

    double x = cx0 + cx1 + cx2 + cx3;
    double y = cy0 + cy1 + cy2 + cy3;
    _EvaluateLine(lastp.x, lastp.y, (int)x, (int)y);
}

void Rasterizer::_EvaluateLine(int pt1idx, int pt2idx)
{
    const POINT* pt1 = mpPathPoints + pt1idx;
    const POINT* pt2 = mpPathPoints + pt2idx;

    _EvaluateLine(pt1->x, pt1->y, pt2->x, pt2->y);
}

void Rasterizer::_EvaluateLine(int x0, int y0, int x1, int y1)
{
    if(lastp.x != x0 || lastp.y != y0)
    {
        _EvaluateLine(lastp.x, lastp.y, x0, y0);
    }

    if(!fFirstSet)
    {
        firstp.x = x0;
        firstp.y = y0;
        fFirstSet = true;
    }
    lastp.x = x1;
    lastp.y = y1;

    if(y1 > y0)	// down
    {
        __int64 xacc = (__int64)x0 << 13;

        // prestep y0 down

        int dy = y1 - y0;
        int y = ((y0 + 3)&~7) + 4;
        int iy = y >> 3;

        y1 = (y1 - 5) >> 3;

        if(iy <= y1)
        {
            __int64 invslope = ((__int64)(x1 - x0) * 65536) / dy;

            while(mEdgeNext + y1 + 1 - iy > mEdgeHeapSize)
                _ReallocEdgeBuffer(mEdgeHeapSize * 2);

            xacc += (invslope * (y - y0)) >> 3;

            while(iy <= y1)
            {
                int ix = (int)((xacc + 32768) >> 16);

                mpEdgeBuffer[mEdgeNext].next = mpScanBuffer[iy];
                mpEdgeBuffer[mEdgeNext].posandflag = ix * 2 + 1;

                mpScanBuffer[iy] = mEdgeNext++;

                ++iy;
                xacc += invslope;
            }
        }
    }
    else if(y1 < y0) // up
    {
        __int64 xacc = (__int64)x1 << 13;

        // prestep y1 down

        int dy = y0 - y1;
        int y = ((y1 + 3)&~7) + 4;
        int iy = y >> 3;

        y0 = (y0 - 5) >> 3;

        if(iy <= y0)
        {
            __int64 invslope = ((__int64)(x0 - x1) * 65536) / dy;

            while(mEdgeNext + y0 + 1 - iy > mEdgeHeapSize)
                _ReallocEdgeBuffer(mEdgeHeapSize * 2);

            xacc += (invslope * (y - y1)) >> 3;

            while(iy <= y0)
            {
                int ix = (int)((xacc + 32768) >> 16);

                mpEdgeBuffer[mEdgeNext].next = mpScanBuffer[iy];
                mpEdgeBuffer[mEdgeNext].posandflag = ix * 2;

                mpScanBuffer[iy] = mEdgeNext++;

                ++iy;
                xacc += invslope;
            }
        }
    }
}

/* Installs a complete glyph path, replacing whatever was there.
 * (Was BeginPath + TextOutW + EndPath + GetPath.) */
bool Rasterizer::SetPath(const vsfm::GlyphPath& path)
{
    _TrashPath();

    const size_t n = path.points.size();
    if (n == 0) return true;

    mpPathTypes = (BYTE*)malloc(sizeof(BYTE) * n);
    mpPathPoints = (POINT*)malloc(sizeof(POINT) * n);

    if (!mpPathTypes || !mpPathPoints) {
        _TrashPath();
        return false;
    }

    memcpy(mpPathPoints, path.points.data(), sizeof(POINT) * n);
    memcpy(mpPathTypes, path.types.data(), sizeof(BYTE) * n);
    mPathPoints = n;

    return true;
}

/* Appends a glyph path offset by (dx, dy), optionally clearing first.
 * (Was PartialBeginPath + TextOutW + PartialEndPath.) */
bool Rasterizer::AppendPath(const vsfm::GlyphPath& path, long dx, long dy, bool bClearPath)
{
    if (bClearPath)
        _TrashPath();

    const size_t n = path.points.size();
    if (n == 0) return true;

    const size_t total = mPathPoints + n;

    BYTE* pNewTypes = (BYTE*)realloc(mpPathTypes, total * sizeof(BYTE));
    POINT* pNewPoints = (POINT*)realloc(mpPathPoints, total * sizeof(POINT));

    if (pNewTypes) mpPathTypes = pNewTypes;
    if (pNewPoints) mpPathPoints = pNewPoints;

    if (!pNewTypes || !pNewPoints)
        return false;

    for (size_t i = 0; i < n; ++i) {
        mpPathPoints[mPathPoints + i].x = path.points[i].x + dx;
        mpPathPoints[mPathPoints + i].y = path.points[i].y + dy;
        mpPathTypes[mPathPoints + i] = path.types[i];
    }

    mPathPoints = total;
    return true;
}

/* Limits on what is drawn, in eighths of a pixel; see ScanConvert. */
static const int64_t kMaxShapeExtent = (int64_t)1 << 20;
static const int64_t kMaxShapeArea = (int64_t)1 << 34;

namespace {

struct ScanScratch
{
    void* edges = nullptr;
    size_t edgeCap = 0;
    std::vector<size_t> scan;
    std::vector<int> heap;

    ~ScanScratch() { free(edges); }
};

ScanScratch& GetScanScratch()
{
    thread_local ScanScratch s;
    return s;
}

struct BoxBlurScratch
{
    std::vector<BYTE> planeA;
    std::vector<BYTE> planeB;
    std::vector<uint16_t> hbuf[3];
};

BoxBlurScratch& GetBoxBlurScratch()
{
    thread_local BoxBlurScratch s;
    return s;
}

inline void ComputeH121(const BYTE* src, uint16_t* dst, int w)
{
    int i = 1;
#if defined(VSFM_HAVE_SSE2)
    const __m128i zero = _mm_setzero_si128();
    for (; i + 8 <= w - 1; i += 8) {
        __m128i a = _mm_unpacklo_epi8(_mm_loadl_epi64((const __m128i*)(src + i - 1)), zero);
        __m128i b = _mm_unpacklo_epi8(_mm_loadl_epi64((const __m128i*)(src + i)), zero);
        __m128i c = _mm_unpacklo_epi8(_mm_loadl_epi64((const __m128i*)(src + i + 1)), zero);
        __m128i sum = _mm_add_epi16(_mm_add_epi16(a, c), _mm_slli_epi16(b, 1));
        _mm_storeu_si128((__m128i*)(dst + i), sum);
    }
#endif
    for (; i < w - 1; ++i)
        dst[i] = (uint16_t)(src[i - 1] + (src[i] << 1) + src[i + 1]);
}

inline void CombineV121(const uint16_t* h0, const uint16_t* h1, const uint16_t* h2, BYTE* dst, int w)
{
    int i = 1;
#if defined(VSFM_HAVE_SSE2)
    for (; i + 8 <= w - 1; i += 8) {
        __m128i a = _mm_loadu_si128((const __m128i*)(h0 + i));
        __m128i b = _mm_loadu_si128((const __m128i*)(h1 + i));
        __m128i c = _mm_loadu_si128((const __m128i*)(h2 + i));
        __m128i sum = _mm_srli_epi16(_mm_add_epi16(_mm_add_epi16(a, c), _mm_slli_epi16(b, 1)), 4);
        __m128i packed = _mm_packus_epi16(sum, sum);
        _mm_storel_epi64((__m128i*)(dst + i), packed);
    }
#endif
    for (; i < w - 1; ++i)
        dst[i] = (BYTE)((h0[i] + (h1[i] << 1) + h2[i]) >> 4);
}

} // namespace

bool Rasterizer::ScanConvert()
{
    size_t lastmoveto = -1;
    size_t i;

    // Drop any outlines we may have.

    mOutline.clear();
    mWideOutline.clear();
    mWideBorder = 0;

    // Determine bounding box

    if(!mPathPoints)
    {
        mPathOffsetX = mPathOffsetY = 0;
        mWidth = mHeight = 0;
        return 0;
    }

    /* 64-bit on every platform: ptrdiff_t is 32 bits on 32-bit Windows, where
     * the extent of a path with extreme coordinates would overflow. */
    int64_t minx = INT_MAX;
    int64_t miny = INT_MAX;
    int64_t maxx = INT_MIN;
    int64_t maxy = INT_MIN;

    for(i = 0; i < mPathPoints; ++i)
    {
        int64_t ix = mpPathPoints[i].x;
        int64_t iy = mpPathPoints[i].y;

        if(ix < minx) minx = ix;
        if(ix > maxx) maxx = ix;
        if(iy < miny) miny = iy;
        if(iy > maxy) maxy = iy;
    }

    minx = (minx >> 3) & ~7;
    miny = (miny >> 3) & ~7;
    maxx = (maxx + 7) >> 3;
    maxy = (maxy + 7) >> 3;

    for(i = 0; i < mPathPoints; ++i)
    {
        mpPathPoints[i].x -= minx * 8;
        mpPathPoints[i].y -= miny * 8;
    }

    if(minx > maxx || miny > maxy)
    {
        mWidth = mHeight = 0;
        mPathOffsetX = mPathOffsetY = 0;
        _TrashPath();
        return true;
    }

    /* A shape no screen could show -- "m -2147483648 0 l 400 0 ..." or a
     * glyph stretched by \fscy10000000 -- would otherwise be scan-converted
     * and filled in full: tens of millions of spans, gigabytes of memory and
     * minutes of work for one frame. Anything wider or taller than 2^17
     * pixels (thirty times an 8K frame), or larger than 2^28 pixels in area
     * (thirty 4K frames), is not drawn. Width and height here are in eighths
     * of a pixel. */
    const int64_t width = maxx + 1 - minx, height = maxy + 1 - miny;
    if(width > kMaxShapeExtent || height > kMaxShapeExtent || width * height > kMaxShapeArea)
    {
        mWidth = mHeight = 0;
        mPathOffsetX = mPathOffsetY = 0;
        _TrashPath();
        return true;
    }

    mWidth = (int)width;
    mHeight = (int)height;

    mPathOffsetX = (int)minx;
    mPathOffsetY = (int)miny;

    // Initialize edge buffer from thread-local scratch. We use edge 0 as a sentinel.
    ScanScratch& scratch = GetScanScratch();
    mEdgeNext = 1;
    if (!scratch.edges || scratch.edgeCap < 2048) {
        void* grown = realloc(scratch.edges, sizeof(Edge) * 2048);
        if (!grown) return false;
        scratch.edges = grown;
        scratch.edgeCap = 2048;
    }
    mpEdgeBuffer = (Edge*)scratch.edges;
    mEdgeHeapSize = scratch.edgeCap;
    scratch.edges = nullptr;
    scratch.edgeCap = 0;

    struct ScanScratchGuard {
        Rasterizer* self;
        ScanScratch& sc;
        ~ScanScratchGuard() {
            if (self->mEdgeHeapSize > 65536) {
                free(self->mpEdgeBuffer);
                sc.edges = nullptr;
                sc.edgeCap = 0;
            } else {
                sc.edges = self->mpEdgeBuffer;
                sc.edgeCap = self->mEdgeHeapSize;
            }
            self->mpEdgeBuffer = NULL;
            self->mEdgeHeapSize = 0;
            self->mpScanBuffer = NULL;
            if (sc.scan.capacity() > 65536) {
                std::vector<size_t>().swap(sc.scan);
            }
        }
    } scratchGuard{ this, scratch };

    // Initialize scanline list.
    scratch.scan.assign((size_t)mHeight, 0);
    mpScanBuffer = scratch.scan.data();

    // Scan convert the outline.  Yuck, Bezier curves....

    // Unfortunately, Windows 95/98 GDI has a bad habit of giving us text
    // paths with all but the first figure left open, so we can't rely
    // on the PT_CLOSEFIGURE flag being used appropriately.

    fFirstSet = false;
    firstp.x = firstp.y = 0;
    lastp.x = lastp.y = 0;

    for(i = 0; i < mPathPoints; ++i)
    {
        BYTE t = mpPathTypes[i] & ~PT_CLOSEFIGURE;

        switch(t)
        {
        case PT_MOVETO:
            if(lastmoveto >= 0 && firstp != lastp)
                _EvaluateLine(lastp.x, lastp.y, firstp.x, firstp.y);
            lastmoveto = i;
            fFirstSet = false;
            lastp = mpPathPoints[i];
            break;
        case PT_MOVETONC:
            break;
        case PT_LINETO:
            if(mPathPoints - (i - 1) >= 2) _EvaluateLine(i - 1, i);
            break;
        case PT_BEZIERTO:
            if(mPathPoints - (i - 1) >= 4) _EvaluateBezier(i - 1, false);
            i += 2;
            break;
        case PT_BSPLINETO:
            if(mPathPoints - (i - 1) >= 4) _EvaluateBezier(i - 1, true);
            i += 2;
            break;
        case PT_BSPLINEPATCHTO:
            if(mPathPoints - (i - 3) >= 4) _EvaluateBezier(i - 3, true);
            break;
        }
    }

    if(lastmoveto >= 0 && firstp != lastp)
        _EvaluateLine(lastp.x, lastp.y, firstp.x, firstp.y);

    // Free the path since we don't need it anymore.

    _TrashPath();

    // Convert the edges to spans.  We couldn't do this before because some of
    // the regions may have winding numbers >+1 and it would have been a pain
    // to try to adjust the spans on the fly.  We use one heap to detangle
    // a scanline's worth of edges from the singly-linked lists, and another
    // to collect the actual scans.

    std::vector<int>& heap = scratch.heap;
    heap.clear();

    mOutline.reserve(mEdgeNext / 2);

    __int64 y = 0;

    for(y = 0; y < mHeight; ++y)
    {
        size_t ptr = mpScanBuffer[y];
        if (!ptr) continue;

        int count = 0;

        // Detangle scanline into edge heap.

        for(; ptr; ptr = mpEdgeBuffer[ptr].next)
        {
            heap.push_back(mpEdgeBuffer[ptr].posandflag);
        }

        // Sort edge heap.  Note that we conveniently made the opening edges
        // one more than closing edges at the same spot, so we won't have any
        // problems with abutting spans.

        std::sort(heap.begin(), heap.end());

        // Process edges and add spans.  Since we only check for a non-zero
        // winding number, it doesn't matter which way the outlines go!

        const int* itX1 = heap.data();
        const int* itX2 = itX1 + heap.size();
        const uint64_t yKey = ((uint64_t)y << 32) + 0x4000000040000000ULL;

        size_t x1 = 0, x2;

        for(; itX1 != itX2; ++itX1)
        {
            size_t x = (size_t)*itX1;

            if(!count)
                x1 = (x >> 1);

            if(x & 1)
                ++count;
            else
                --count;

            if(!count)
            {
                x2 = (x >> 1);

                if(x2 > x1)
                    mOutline.emplace_back(yKey + x1, yKey + x2);
            }
        }

        heap.clear();
    }

    // All done!

    return true;
}

using namespace std;

void Rasterizer::_OverlapRegion(tSpanBuffer& dst, tSpanBuffer& src, int dx, int dy)
{
    thread_local tSpanBuffer temp;
    temp.clear();
    if (temp.capacity() < dst.size() + src.size())
        temp.reserve(dst.size() + src.size());

    dst.swap(temp);
    dst.clear();
    if (dst.capacity() < temp.size() + src.size())
        dst.reserve(temp.size() + src.size());

    const tSpan* itA = temp.data();
    const tSpan* const itAE = itA + temp.size();
    const tSpan* itB = src.data();
    const tSpan* const itBE = itB + src.size();

    // Don't worry -- even if dy<0 this will still work! // G: hehe, the evil twin :)

    uint64_t offset1 = ((__int64)dy * ((__int64)1 << 32)) - dx;
    uint64_t offset2 = ((__int64)dy * ((__int64)1 << 32)) + dx;

    while(itA != itAE && itB != itBE)
    {
        if((*itB).first + offset1 < (*itA).first)
        {
            uint64_t x1 = (*itB).first + offset1;
            uint64_t x2 = (*itB).second + offset2;
            ++itB;

            for(;;)
            {
                if(itA == itAE || (*itA).first > x2)
                    break;
                do { x2 = _MAX(x2, (*itA++).second); }
                while(itA != itAE && (*itA).first <= x2);

                if(itB == itBE || (*itB).first + offset1 > x2)
                    break;
                do { x2 = _MAX(x2, (*itB++).second + offset2); }
                while(itB != itBE && (*itB).first + offset1 <= x2);
            }

            dst.emplace_back(x1, x2);
        }
        else
        {
            uint64_t x1 = (*itA).first;
            uint64_t x2 = (*itA).second;
            ++itA;

            for(;;)
            {
                if(itB == itBE || (*itB).first + offset1 > x2)
                    break;
                do { x2 = _MAX(x2, (*itB++).second + offset2); }
                while(itB != itBE && (*itB).first + offset1 <= x2);

                if(itA == itAE || (*itA).first > x2)
                    break;
                do { x2 = _MAX(x2, (*itA++).second); }
                while(itA != itAE && (*itA).first <= x2);
            }

            dst.emplace_back(x1, x2);
        }
    }

    if(itA != itAE)
        dst.insert(dst.end(), itA, itAE);

    while(itB != itBE)
    {
        dst.emplace_back((*itB).first + offset1, (*itB).second + offset2);
        ++itB;
    }

    if(temp.capacity() > 65536) tSpanBuffer().swap(temp);
}

bool Rasterizer::CreateWidenedRegion(int rx, int ry)
{
    if(rx < 0) rx = 0;
    if(ry < 0) ry = 0;

    /* \bord65535 widens a glyph to a million pixels square, which would take
     * minutes per frame. Past the limits ScanConvert applies to shapes, the
     * word is not drawn. Units are eighths of a pixel. */
    const int64_t w = (int64_t)mWidth + 2 * (int64_t)rx, h = (int64_t)mHeight + 2 * (int64_t)ry;
    /* The widening below overlaps the whole outline once per row of the
     * border's half circle, so its cost is the product of the two: a glyph
     * stretched a million pixels tall with \fscy and a border scaled with it
     * passes the size limits and would still take hours. Real subtitles stay
     * far below this bound: a full-frame 1080p glyph with \bord100, or a
     * 3000-pixel one with \bord300, does about 1/45 of it. */
    const int64_t work = (2 * (int64_t)ry + 1) * (int64_t)mOutline.size();
    if(w > kMaxShapeExtent || h > kMaxShapeExtent || w * h > kMaxShapeArea
       || work > ((int64_t)1 << 30))
    {
        mWidth = mHeight = 0;
        mOutline.clear();
        mWideOutline.clear();
        mWideBorder = 0;
        return true;
    }

    mWideBorder = std::max(rx, ry);
    mWideOutline.clear();

    if(mOutline.empty() || (rx == 0 && ry == 0))
        return true;

    if(ry > 0)
    {
        for(ptrdiff_t y = -ry; y <= ry; ++y)
        {
            int x = (int)(0.5 + sqrt(float(ry * ry - y * y)) * float(rx) / float(ry));
            _OverlapRegion(mWideOutline, mOutline, x, (int)y);
        }
    }
    else if(ry == 0 && rx > 0)
    {
        _OverlapRegion(mWideOutline, mOutline, rx, 0);
        _OverlapRegion(mWideOutline, mOutline, rx, 0);
    }

    return true;
}

void Rasterizer::DeleteOutlines()
{
    tSpanBuffer().swap(mWideOutline);
    tSpanBuffer().swap(mOutline);
}

bool Rasterizer::Rasterize(int xsub, int ysub, int fBlur, double fGaussianBlur)
{
    _TrashOverlay();

    if(!mWidth || !mHeight)
    {
        mOverlayWidth = mOverlayHeight = 0;
        return true;
    }

    /* Upper bounds, as libass has, on the two blurs: their cost grows with
     * the blur, and beyond these they are invisible anyway. */
    if(fBlur < 0) fBlur = 0;
    if(fBlur > 255) fBlur = 255;
    if(!(fGaussianBlur > 0)) fGaussianBlur = 0;        // also NaN
    if(fGaussianBlur > 256) fGaussianBlur = 256;

    xsub &= 7;
    ysub &= 7;

    int width = mWidth + xsub;
    int height = mHeight;// + ysub

    mOffsetX = mPathOffsetX - xsub;
    mOffsetY = mPathOffsetY - ysub;

    mWideBorder = (mWideBorder + 7)&~7;

    if(!mWideOutline.empty() || fBlur || fGaussianBlur > 0)
    {
        int bluradjust = 0;
        if(fGaussianBlur > 0)
            bluradjust += (int)(fGaussianBlur * 3 * 8 + 0.5) | 1;
        if(fBlur)
            bluradjust += 8;

        // Expand the buffer a bit when we're blurring, since that can also widen the borders a bit
        bluradjust = (bluradjust + 7)&~7;

        width += 2 * mWideBorder + bluradjust * 2;
        height += 2 * mWideBorder + bluradjust * 2;

        xsub += mWideBorder + bluradjust;
        ysub += mWideBorder + bluradjust;

        mOffsetX -= mWideBorder + bluradjust;
        mOffsetY -= mWideBorder + bluradjust;
    }

    mOverlayWidth = ((width + 7) >> 3) + 1;
    // fixed image height
    mOverlayHeight = ((height + 14) >> 3) + 1;

    if((int64_t)mOverlayWidth * mOverlayHeight > ((int64_t)1 << 28))
    {
        mOverlayWidth = mOverlayHeight = 0;     // see ScanConvert's limit
        return true;
    }

    mpOverlayBuffer = DNew BYTE[2 * mOverlayWidth * mOverlayHeight];
    memset(mpOverlayBuffer, 0, 2 * mOverlayWidth * mOverlayHeight);

    // Are we doing a border?

    tSpanBuffer* pOutline[2] = {&mOutline, &mWideOutline};

    for(ptrdiff_t i = countof(pOutline) - 1; i >= 0; i--)
    {
        tSpanBuffer::iterator it = pOutline[i]->begin();
        tSpanBuffer::iterator itEnd = pOutline[i]->end();

        for(; it != itEnd; ++it)
        {
            size_t y = (((*it).first >> 32) - 0x40000000 + ysub);
            size_t x1 = (((*it).first & 0xffffffff) - 0x40000000 + xsub);
            size_t x2 = (((*it).second & 0xffffffff) - 0x40000000 + xsub);

            if(x2 > x1)
            {
                size_t first = x1 >> 3;
                size_t last = (x2 - 1) >> 3;
                BYTE* dst = mpOverlayBuffer + 2 * (mOverlayWidth * (y >> 3) + first) + i;

                if(first == last)
                    *dst += x2 - x1;
                else
                {
                    *dst += ((first + 1) << 3) - x1;
                    dst += 2;

                    while(++first < last)
                    {
                        *dst += 0x08;
                        dst += 2;
                    }

                    *dst += x2 - (last << 3);
                }
            }
        }
    }

    // Do some gaussian blur magic
    if(fGaussianBlur > 0)
    {
        GaussianKernel filter(fGaussianBlur);
        if(mOverlayWidth >= filter.width && mOverlayHeight >= filter.width)
        {
            size_t pitch = (size_t)mOverlayWidth * 2;
            int border = !mWideOutline.empty() ? 1 : 0;
            SeparableGaussianBlurStride2(mpOverlayBuffer + border, mOverlayWidth, mOverlayHeight, (ptrdiff_t)pitch, filter.kernel, filter.width, filter.divisor);
        }
    }

    // If we're blurring, do an exact separable [1, 2, 1] x [1, 2, 1] 3x3 box blur
    if(fBlur > 0 && mOverlayWidth >= 3 && mOverlayHeight >= 3)
    {
        const int w = mOverlayWidth;
        const int h = mOverlayHeight;
        const int border = !mWideOutline.empty() ? 1 : 0;
        const size_t area = (size_t)w * (size_t)h;

        BoxBlurScratch& bs = GetBoxBlurScratch();
        bs.planeA.resize(area);
        if(fBlur > 1) bs.planeB.resize(area);
        for(int k = 0; k < 3; ++k) bs.hbuf[k].resize((size_t)w);

        BYTE* curPlane = bs.planeA.data();
        const BYTE* ov = mpOverlayBuffer + border;
        for(size_t p = 0; p < area; ++p)
            curPlane[p] = ov[p * 2];

        if(fBlur > 1)
        {
            BYTE* nxtPlane = bs.planeB.data();
            // Borders are untouched across passes; copy top/bottom/left/right once.
            memcpy(nxtPlane, curPlane, (size_t)w);
            memcpy(nxtPlane + (size_t)(h - 1) * (size_t)w, curPlane + (size_t)(h - 1) * (size_t)w, (size_t)w);
            for(int j = 1; j < h - 1; ++j)
            {
                nxtPlane[(size_t)j * (size_t)w] = curPlane[(size_t)j * (size_t)w];
                nxtPlane[(size_t)j * (size_t)w + (size_t)(w - 1)] = curPlane[(size_t)j * (size_t)w + (size_t)(w - 1)];
            }
        }

        BYTE* srcPlane = bs.planeA.data();
        BYTE* dstPlane = (fBlur > 1) ? bs.planeB.data() : nullptr;

        for(int pass = 0; pass < fBlur; ++pass)
        {
            uint16_t* h0 = bs.hbuf[0].data();
            uint16_t* h1 = bs.hbuf[1].data();
            uint16_t* h2 = bs.hbuf[2].data();
            ComputeH121(srcPlane, h0, w);
            ComputeH121(srcPlane + w, h1, w);

            const bool lastPass = (pass == fBlur - 1);
            for(int j = 1; j < h - 1; ++j)
            {
                ComputeH121(srcPlane + (size_t)(j + 1) * (size_t)w, h2, w);
                if(lastPass)
                {
                    BYTE* dstOv = mpOverlayBuffer + (size_t)j * (size_t)w * 2 + border;
                    for(int i = 1; i < w - 1; ++i)
                        dstOv[i * 2] = (BYTE)((h0[i] + (h1[i] << 1) + h2[i]) >> 4);
                }
                else
                {
                    CombineV121(h0, h1, h2, dstPlane + (size_t)j * (size_t)w, w);
                }
                uint16_t* tmp = h0; h0 = h1; h1 = h2; h2 = tmp;
            }
            if(!lastPass) std::swap(srcPlane, dstPlane);
        }
        if(bs.planeA.capacity() > (1u << 20)) std::vector<BYTE>().swap(bs.planeA);
        if(bs.planeB.capacity() > (1u << 20)) std::vector<BYTE>().swap(bs.planeB);
    }

    return true;
}

///////////////////////////////////////////////////////////////////////////
//
// Blend kernels.
//
// Upstream had these twice: SSE2 versions, which every x86 CPU of the last
// twenty years ran, and plain C versions for CPUs without SSE2, each with its
// own copy of every Draw_* routine. The C copies had drifted -- some switched
// karaoke colours where the SSE2 ones did not and vice versa -- so a build
// without SSE2 (AArch64) rendered \kf, gradients and clips
// differently. There is now one set of routines, the ones upstream ran, on
// the C kernels below. Those compute exactly what the SSE2 ones did, for
// every input: each channel is (dst * (256 - a) + src * (a + 1)) >> 8, which
// fits in 16 bits either way, and the destination alpha is scaled alone.

static inline void pixmix(DWORD *dst, DWORD color, DWORD alpha)
{
    if (!alpha) return;
    DWORD ca = color >> 24;
    if (!ca) return;
    DWORD a = (((alpha) * ca + (1 << 5)) >> 6) & 0xff;
    DWORD ia = 256 - a;
    a += 1;

    DWORD d = *dst;
    *dst = ((((d & 0x00ff00ff) * ia + (color & 0x00ff00ff) * a) & 0xff00ff00) >> 8)
           | ((((d & 0x0000ff00) * ia + (color & 0x0000ff00) * a) & 0x00ff0000) >> 8)
           | ((((d >> 8) & 0x00ff0000) * ia) & 0xff000000);
}

static inline void pixmix2(DWORD *dst, DWORD color, DWORD shapealpha, DWORD clipalpha)
{
    if (!shapealpha || !clipalpha) return;
    DWORD ca = color >> 24;
    if (!ca) return;
    DWORD a = (((shapealpha) * (clipalpha) * ca + (1 << 11)) >> 12) & 0xff;
    DWORD ia = 256 - a;
    a += 1;

    DWORD d = *dst;
    *dst = ((((d & 0x00ff00ff) * ia + (color & 0x00ff00ff) * a) & 0xff00ff00) >> 8)
           | ((((d & 0x0000ff00) * ia + (color & 0x0000ff00) * a) & 0x00ff0000) >> 8)
           | ((((d >> 8) & 0x00ff0000) * ia) & 0xff000000);
}

// a - b clamped to 0, in each 16-bit half, as PSUBUSW did.
static inline DWORD safe_subtract(DWORD a, DWORD b)
{
    const DWORD lo = (a & 0xffff) > (b & 0xffff) ? (a & 0xffff) - (b & 0xffff) : 0;
    const DWORD hi = (a >> 16) > (b >> 16) ? (a >> 16) - (b >> 16) : 0;
    return (hi << 16) | lo;
}

static inline DWORD safe_sub_byte(BYTE a, BYTE b)
{
    return a > b ? (DWORD)(a - b) : 0u;
}

#if defined(VSFM_HAVE_SSE2)
static inline void pixmix_pair_sse2(DWORD* dst, __m128i cVec, __m128i zero, __m128i c256, __m128i c1,
                                    DWORD a0, DWORD a1)
{
    __m128i aLo = _mm_set1_epi16((short)a0);
    __m128i aHi = _mm_set1_epi16((short)a1);
    __m128i aVec = _mm_unpacklo_epi64(aLo, aHi);
    __m128i iaVec = _mm_sub_epi16(c256, aVec);
    __m128i a1Vec = _mm_add_epi16(aVec, c1);
    __m128i dVec = _mm_unpacklo_epi8(_mm_loadl_epi64((const __m128i*)dst), zero);
    __m128i res = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(dVec, iaVec), _mm_mullo_epi16(cVec, a1Vec)), 8);
    _mm_storel_epi64((__m128i*)dst, _mm_packus_epi16(res, res));
}
#endif

static inline void BlendSolidBodySpan(DWORD* dst, const BYTE* s, int wtStart, int wtEnd, DWORD color)
{
    const DWORD ca = color >> 24;
    if (!ca || wtStart >= wtEnd) return;
    int wt = wtStart;
#if defined(VSFM_HAVE_SSE2)
    const __m128i zero = _mm_setzero_si128();
    const __m128i c256 = _mm_set1_epi16(256);
    const __m128i c1 = _mm_set1_epi16(1);
    const DWORD rgb0 = color & 0x00ffffffu;
    const __m128i cVec = _mm_unpacklo_epi8(_mm_set1_epi32((int)rgb0), zero);
    for (; wt + 4 <= wtEnd; wt += 4)
    {
        const BYTE* p = s + wt * 2;
        const DWORD s0 = p[0];
        const DWORD s1 = p[2];
        const DWORD s2 = p[4];
        const DWORD s3 = p[6];
        if ((s0 | s1 | s2 | s3) == 0) continue;
        if (s0 | s1)
            pixmix_pair_sse2(dst + wt, cVec, zero, c256, c1,
                             ((s0 * ca + 32) >> 6) & 0xffu,
                             ((s1 * ca + 32) >> 6) & 0xffu);
        if (s2 | s3)
            pixmix_pair_sse2(dst + wt + 2, cVec, zero, c256, c1,
                             ((s2 * ca + 32) >> 6) & 0xffu,
                             ((s3 * ca + 32) >> 6) & 0xffu);
    }
#endif
    for (; wt < wtEnd; ++wt)
    {
        const DWORD cov = s[wt * 2];
        if (cov) pixmix(&dst[wt], color, cov);
    }
}

static inline void BlendSolidNoBodySpan(DWORD* dst, const BYTE* src, int wtStart, int wtEnd, DWORD color)
{
    const DWORD ca = color >> 24;
    if (!ca || wtStart >= wtEnd) return;
    int wt = wtStart;
#if defined(VSFM_HAVE_SSE2)
    const __m128i zero = _mm_setzero_si128();
    const __m128i c256 = _mm_set1_epi16(256);
    const __m128i c1 = _mm_set1_epi16(1);
    const DWORD rgb0 = color & 0x00ffffffu;
    const __m128i cVec = _mm_unpacklo_epi8(_mm_set1_epi32((int)rgb0), zero);
    for (; wt + 4 <= wtEnd; wt += 4)
    {
        const BYTE* p = src + wt * 2;
        const DWORD s0 = safe_sub_byte(p[1], p[0]);
        const DWORD s1 = safe_sub_byte(p[3], p[2]);
        const DWORD s2 = safe_sub_byte(p[5], p[4]);
        const DWORD s3 = safe_sub_byte(p[7], p[6]);
        if ((s0 | s1 | s2 | s3) == 0) continue;
        if (s0 | s1)
            pixmix_pair_sse2(dst + wt, cVec, zero, c256, c1,
                             ((s0 * ca + 32) >> 6) & 0xffu,
                             ((s1 * ca + 32) >> 6) & 0xffu);
        if (s2 | s3)
            pixmix_pair_sse2(dst + wt + 2, cVec, zero, c256, c1,
                             ((s2 * ca + 32) >> 6) & 0xffu,
                             ((s3 * ca + 32) >> 6) & 0xffu);
    }
#endif
    for (; wt < wtEnd; ++wt)
    {
        const DWORD cov = safe_sub_byte(src[wt * 2 + 1], src[wt * 2]);
        if (cov) pixmix(&dst[wt], color, cov);
    }
}

static inline void BlendSolidClipBodySpan(DWORD* dst, const BYTE* s, const BYTE* clipRow,
                                          int wtStart, int wtEnd, DWORD color)
{
    const DWORD ca = color >> 24;
    if (!ca || wtStart >= wtEnd) return;
    int wt = wtStart;
#if defined(VSFM_HAVE_SSE2)
    const __m128i zero = _mm_setzero_si128();
    const __m128i c256 = _mm_set1_epi16(256);
    const __m128i c1 = _mm_set1_epi16(1);
    const DWORD rgb0 = color & 0x00ffffffu;
    const __m128i cVec = _mm_unpacklo_epi8(_mm_set1_epi32((int)rgb0), zero);
    for (; wt + 4 <= wtEnd; wt += 4)
    {
        const BYTE* p = s + wt * 2;
        const DWORD s0 = p[0];
        const DWORD s1 = p[2];
        const DWORD s2 = p[4];
        const DWORD s3 = p[6];
        if ((s0 | s1 | s2 | s3) == 0) continue;
        uint32_t cchunk;
        memcpy(&cchunk, clipRow + wt, 4);
        if (cchunk == 0) continue;
        const DWORD m0 = s0 * (cchunk & 0xffu);
        const DWORD m1 = s1 * ((cchunk >> 8) & 0xffu);
        const DWORD m2 = s2 * ((cchunk >> 16) & 0xffu);
        const DWORD m3 = s3 * ((cchunk >> 24) & 0xffu);
        if (m0 | m1)
            pixmix_pair_sse2(dst + wt, cVec, zero, c256, c1,
                             ((m0 * ca + 2048) >> 12) & 0xffu,
                             ((m1 * ca + 2048) >> 12) & 0xffu);
        if (m2 | m3)
            pixmix_pair_sse2(dst + wt + 2, cVec, zero, c256, c1,
                             ((m2 * ca + 2048) >> 12) & 0xffu,
                             ((m3 * ca + 2048) >> 12) & 0xffu);
    }
#endif
    for (; wt < wtEnd; ++wt)
    {
        const DWORD cov = s[wt * 2];
        const DWORD cl = clipRow[wt];
        if (cov && cl) pixmix2(&dst[wt], color, cov, cl);
    }
}

static inline void BlendSolidClipNoBodySpan(DWORD* dst, const BYTE* src, const BYTE* clipRow,
                                            int wtStart, int wtEnd, DWORD color)
{
    const DWORD ca = color >> 24;
    if (!ca || wtStart >= wtEnd) return;
    int wt = wtStart;
#if defined(VSFM_HAVE_SSE2)
    const __m128i zero = _mm_setzero_si128();
    const __m128i c256 = _mm_set1_epi16(256);
    const __m128i c1 = _mm_set1_epi16(1);
    const DWORD rgb0 = color & 0x00ffffffu;
    const __m128i cVec = _mm_unpacklo_epi8(_mm_set1_epi32((int)rgb0), zero);
    for (; wt + 4 <= wtEnd; wt += 4)
    {
        uint32_t cchunk;
        memcpy(&cchunk, clipRow + wt, 4);
        if (cchunk == 0) continue;
        const BYTE* p = src + wt * 2;
        const DWORD m0 = safe_sub_byte(p[1], p[0]) * (cchunk & 0xffu);
        const DWORD m1 = safe_sub_byte(p[3], p[2]) * ((cchunk >> 8) & 0xffu);
        const DWORD m2 = safe_sub_byte(p[5], p[4]) * ((cchunk >> 16) & 0xffu);
        const DWORD m3 = safe_sub_byte(p[7], p[6]) * ((cchunk >> 24) & 0xffu);
        if ((m0 | m1 | m2 | m3) == 0) continue;
        if (m0 | m1)
            pixmix_pair_sse2(dst + wt, cVec, zero, c256, c1,
                             ((m0 * ca + 2048) >> 12) & 0xffu,
                             ((m1 * ca + 2048) >> 12) & 0xffu);
        if (m2 | m3)
            pixmix_pair_sse2(dst + wt + 2, cVec, zero, c256, c1,
                             ((m2 * ca + 2048) >> 12) & 0xffu,
                             ((m3 * ca + 2048) >> 12) & 0xffu);
    }
#endif
    for (; wt < wtEnd; ++wt)
    {
        const DWORD cov = safe_sub_byte(src[wt * 2 + 1], src[wt * 2]);
        const DWORD cl = clipRow[wt];
        if (cov && cl) pixmix2(&dst[wt], color, cov, cl);
    }
}

static inline std::vector<BYTE>& GetClipRowScratch()
{
    thread_local std::vector<BYTE> buf;
    return buf;
}

#ifdef _VSMOD
#define vsfm_div_255_fast(x) (((x) + 1 + (((x) + 1) >> 8)) >> 8)

template<bool IsBody, bool HasClip>
static inline void BlendGradRowSpan(DWORD* dst, const BYTE* s, const BYTE* clipRow, BYTE uniformClip,
                                    int wtStart, int wtEnd, int rowH, const MOD_GRADIENT& mg, int typ)
{
    if (wtStart >= wtEnd) return;
    if (HasClip && !clipRow && uniformClip == 0) return;

    const int mode = mg.mode[typ];
    if (mode == 0)
    {
        const DWORD col = mg.colors[typ] | (mg.alphas[typ] << 24);
        if (!HasClip || (!clipRow && uniformClip == 0x40))
        {
            if (IsBody) BlendSolidBodySpan(dst, s, wtStart, wtEnd, col);
            else BlendSolidNoBodySpan(dst, s, wtStart, wtEnd, col);
        }
        else if (clipRow)
        {
            if (IsBody) BlendSolidClipBodySpan(dst, s, clipRow, wtStart, wtEnd, col);
            else BlendSolidClipNoBodySpan(dst, s, clipRow, wtStart, wtEnd, col);
        }
        else
        {
            for (int wt = wtStart; wt < wtEnd; ++wt)
            {
                const DWORD cov = IsBody ? s[wt * 2] : safe_sub_byte(s[wt * 2 + 1], s[wt * 2]);
                if (cov) pixmix2(&dst[wt], col, cov, uniformClip);
            }
        }
        return;
    }

    if (mode == 2)
    {
        const MOD_PNGIMAGE& img = mg.b_images[typ];
        const long long w = img.width, h_img = img.height;
        if (w <= 0 || h_img <= 0) return;

        long long wy = ((long long)rowH + img.yoffset + mg.clipDiff) % h_img;
        if (wy < 0) wy += h_img;
        const int ty = (int)wy;
        const bool nlastpixy = (ty < img.height - 1);
        const BYTE* const row1 = img.pointer[img.height - 1 - ty];
        const BYTE* const row2 = nlastpixy ? img.pointer[img.height - ty - 2] : nullptr;

        long long wx = ((long long)wtStart + mg.xoffset + img.xoffset) % w;
        if (wx < 0) wx += w;
        int tx = (int)wx;
        const int wInt = (int)w;
        const int bpp = img.bpp;
        const int subx = mg.subpixx;
        const int suby = mg.subpixy;
        const int isubx = 8 - subx;
        const int isuby = 8 - suby;
        const int imgAlpha = img.alpha;
        const int fadMul = 0xff - mg.fadalpha;
        const bool noSubpix = (subx == 0 && suby == 0);
        const bool uniformFullClip = HasClip && !clipRow && uniformClip == 0x40;

        for (int wt = wtStart; wt < wtEnd; ++wt)
        {
            const DWORD cov = IsBody ? s[wt * 2] : safe_sub_byte(s[wt * 2 + 1], s[wt * 2]);
            const DWORD cl = HasClip ? (clipRow ? clipRow[wt] : uniformClip) : 0x40u;
            if (cov && (!HasClip || cl))
            {
                const BYTE* dst11 = row1 + tx * bpp;
                BYTE r = dst11[0];
                BYTE g = dst11[1];
                BYTE b = dst11[2];
                BYTE a = (bpp == 4) ? dst11[3] : 0xFF;

                if (!noSubpix || (tx == 0 && nlastpixy))
                {
                    const bool nlastpixx = (tx > 0);
                    if (nlastpixx && !nlastpixy)
                    {
                        const BYTE* dst12 = dst11 - bpp;
                        r = (BYTE)((r * isubx + dst12[0] * subx) >> 3);
                        g = (BYTE)((g * isubx + dst12[1] * subx) >> 3);
                        b = (BYTE)((b * isubx + dst12[2] * subx) >> 3);
                        if (bpp == 4) a = (BYTE)((a * isubx + dst12[3] * subx) >> 3);
                    }
                    else if (nlastpixy && !nlastpixx)
                    {
                        const BYTE* dst21 = row2 + tx * bpp;
                        r = (BYTE)((r * suby + dst21[0] * isuby) >> 3);
                        g = (BYTE)((g * suby + dst21[1] * isuby) >> 3);
                        b = (BYTE)((b * suby + dst21[2] * isuby) >> 3);
                        if (bpp == 4) a = (BYTE)((a * suby + dst21[3] * isuby) >> 3);
                    }
                    else if (nlastpixy && nlastpixx)
                    {
                        const BYTE* dst12 = dst11 - bpp;
                        const BYTE* dst21 = row2 + tx * bpp;
                        const BYTE* dst22 = dst21 - bpp;
                        r = (BYTE)((((dst21[0] * isubx + dst22[0] * subx) >> 3) * suby + ((r * isubx + dst12[0] * subx) >> 3) * isuby) >> 3);
                        g = (BYTE)((((dst21[1] * isubx + dst22[1] * subx) >> 3) * suby + ((g * isubx + dst12[1] * subx) >> 3) * isuby) >> 3);
                        b = (BYTE)((((dst21[2] * isubx + dst22[2] * subx) >> 3) * suby + ((b * isubx + dst12[2] * subx) >> 3) * isuby) >> 3);
                        if (bpp == 4) a = (BYTE)((((dst21[3] * isubx + dst22[3] * subx) >> 3) * suby + ((a * isubx + dst12[3] * subx) >> 3) * isuby) >> 3);
                    }
                }
                const BYTE al = (BYTE)vsfm_div_255_fast(vsfm_div_255_fast(a * imgAlpha) * fadMul);
                const DWORD colorb = ((DWORD)al << 24) | ((DWORD)r << 16) | ((DWORD)g << 8) | (DWORD)b;
                if (!HasClip || uniformFullClip) pixmix(&dst[wt], colorb, cov);
                else pixmix2(&dst[wt], colorb, cov, cl);
            }
            if (++tx == wInt) tx = 0;
        }
        return;
    }

    if (mode == 1)
    {
        const double y = (double)rowH / (double)mg.height;
        const double ny = 1.0 - y;
        const double invWDiv = (double)mg.width;
        const int xoff = mg.xoffset;
        const DWORD c0 = mg.color[typ][0], c1 = mg.color[typ][1], c2 = mg.color[typ][2], c3 = mg.color[typ][3];
        const DWORD c00 = c0 & 0xff, c10 = c1 & 0xff, c20 = c2 & 0xff, c30 = c3 & 0xff;
        const DWORD c01 = (c0 >> 8) & 0xff, c11 = (c1 >> 8) & 0xff, c21 = (c2 >> 8) & 0xff, c31 = (c3 >> 8) & 0xff;
        const DWORD c02 = (c0 >> 16) & 0xff, c12 = (c1 >> 16) & 0xff, c22 = (c2 >> 16) & 0xff, c32 = (c3 >> 16) & 0xff;
        const BYTE a0 = mg.alpha[typ][0], a1 = mg.alpha[typ][1], a2 = mg.alpha[typ][2], a3 = mg.alpha[typ][3];
        const DWORD fadMul = 0xffu - mg.fadalpha;
        const bool uniformFullClip = HasClip && !clipRow && uniformClip == 0x40;

        for (int wt = wtStart; wt < wtEnd; ++wt)
        {
            const DWORD cov = IsBody ? s[wt * 2] : safe_sub_byte(s[wt * 2 + 1], s[wt * 2]);
            const DWORD cl = HasClip ? (clipRow ? clipRow[wt] : uniformClip) : 0x40u;
            if (!cov || (HasClip && !cl)) continue;

            const double x = ((double)wt + xoff) / invWDiv;
            const double nx = 1.0 - x;
            DWORD colorb =
                ((DWORD)(c00 * nx * y + c10 * x * y + c20 * ny * nx + c30 * x * ny) & 0xff)
                | (((DWORD)(c01 * nx * y + c11 * x * y + c21 * ny * nx + c31 * x * ny) & 0xff) << 8)
                | (((DWORD)(c02 * nx * y + c12 * x * y + c22 * ny * nx + c32 * x * ny) & 0xff) << 16);
            const DWORD al = (DWORD)(a0 * nx * y + a1 * x * y + a2 * ny * nx + a3 * x * ny) & 0xff;
            colorb |= (((0xff - al) * fadMul) & 0xff00) << 16;

            if (!HasClip || uniformFullClip) pixmix(&dst[wt], colorb, cov);
            else pixmix2(&dst[wt], colorb, cov, cl);
        }
    }
}
#endif

/* The column at which a karaoke colour switch happens, clamped to the row.
 * Upstream clamped it only from above; a switch point far to the left (a
 * \bord of 2^31, say) made the second-colour loop start at a negative
 * column and read and write outside the overlay and the frame. */
static inline int SwitchColumn(const RasterizerNfo& rnfo)
{
    const int64_t gran = (int64_t)(int)rnfo.sw[3] + 1 - rnfo.xo;
    return (int)std::max<int64_t>(0, std::min<int64_t>(gran, rnfo.w));
}

void Rasterizer::Draw_noAlpha_spFF_Body(RasterizerNfo& rnfo)
{
    int h = rnfo.h;
    DWORD color = rnfo.color;
    if (!(color >> 24)) return;

    BYTE* s = rnfo.s;
    DWORD* dst = rnfo.dst;
    while(h--)
    {
        BlendSolidBodySpan(dst, s, 0, rnfo.w, color);
        s += 2 * rnfo.overlayp;
        dst = (DWORD*)((char *)dst + rnfo.pitch);
    }
}

void Rasterizer::Draw_noAlpha_spFF_noBody(RasterizerNfo& rnfo)
{
    int h = rnfo.h;
    DWORD color = rnfo.color;
    if (!(color >> 24)) return;

    BYTE* src = rnfo.src;
    DWORD* dst = rnfo.dst;
    while(h--)
    {
        BlendSolidNoBodySpan(dst, src, 0, rnfo.w, color);
        src += 2 * rnfo.overlayp;
        dst = (DWORD*)((char *)dst + rnfo.pitch);
    }
}

void Rasterizer::Draw_noAlpha_sp_Body(RasterizerNfo& rnfo)
{
    int h = rnfo.h;
    DWORD color = rnfo.color;
    BYTE* s = rnfo.s;
    DWORD* dst = rnfo.dst;
    int gran = SwitchColumn(rnfo);
    DWORD color2 = rnfo.sw[2];
    if (!(color >> 24) && !(color2 >> 24)) return;
    while(h--)
    {
        BlendSolidBodySpan(dst, s, 0, gran, color);
        BlendSolidBodySpan(dst, s, gran, rnfo.w, color2);
        s += 2 * rnfo.overlayp;
        dst = (DWORD*)((char *)dst + rnfo.pitch);
    }
}

void Rasterizer::Draw_noAlpha_sp_noBody(RasterizerNfo& rnfo)
{
    int h = rnfo.h;
    DWORD color = rnfo.color;
    BYTE* src = rnfo.src;
    DWORD* dst = rnfo.dst;
    int gran = SwitchColumn(rnfo);
    DWORD color2 = rnfo.sw[2];
    if (!(color >> 24) && !(color2 >> 24)) return;
    while(h--)
    {
        BlendSolidNoBodySpan(dst, src, 0, gran, color);
        BlendSolidNoBodySpan(dst, src, gran, rnfo.w, color2);
        src += 2 * rnfo.overlayp;
        dst = (DWORD*)((char *)dst + rnfo.pitch);
    }
}

void Rasterizer::Draw_Alpha_spFF_Body(RasterizerNfo& rnfo)
{
    int h = rnfo.h;
    DWORD color = rnfo.color;
    if (!(color >> 24)) return;

    BYTE* s = rnfo.s;
    DWORD* dst = rnfo.dst;
#ifdef _VSMOD
    const MOD_MOVEVC& mod_vc = *rnfo.mod_vc;
    auto& scratch = GetClipRowScratch();
    if ((int)scratch.size() < rnfo.w) scratch.resize((size_t)rnfo.w);
    while(h--)
    {
        BYTE uniform = 0;
        const BYTE* clipRow = mod_vc.GetRowAlpha(h, rnfo.w, scratch.data(), uniform);
        if (clipRow)
            BlendSolidClipBodySpan(dst, s, clipRow, 0, rnfo.w, color);
        else if (uniform == 0x40)
            BlendSolidBodySpan(dst, s, 0, rnfo.w, color);
        else if (uniform != 0)
            for(int wt = 0; wt < rnfo.w; ++wt)
                if (s[wt * 2]) pixmix2(&dst[wt], color, s[wt * 2], uniform);
        s += 2 * rnfo.overlayp;
        dst = (DWORD*)((char *)dst + rnfo.pitch);
    }
#else
    BYTE* am = rnfo.am;
    while(h--)
    {
        BlendSolidClipBodySpan(dst, s, am, 0, rnfo.w, color);
        am += rnfo.spdw;
        s += 2 * rnfo.overlayp;
        dst = (DWORD*)((char *)dst + rnfo.pitch);
    }
#endif
}

void Rasterizer::Draw_Alpha_spFF_noBody(RasterizerNfo& rnfo)
{
    int h = rnfo.h;
    DWORD color = rnfo.color;
    if (!(color >> 24)) return;

    BYTE* src = rnfo.src;
    DWORD* dst = rnfo.dst;
#ifdef _VSMOD
    const MOD_MOVEVC& mod_vc = *rnfo.mod_vc;
    auto& scratch = GetClipRowScratch();
    if ((int)scratch.size() < rnfo.w) scratch.resize((size_t)rnfo.w);
    while(h--)
    {
        BYTE uniform = 0;
        const BYTE* clipRow = mod_vc.GetRowAlpha(h, rnfo.w, scratch.data(), uniform);
        if (clipRow)
            BlendSolidClipNoBodySpan(dst, src, clipRow, 0, rnfo.w, color);
        else if (uniform == 0x40)
            BlendSolidNoBodySpan(dst, src, 0, rnfo.w, color);
        else if (uniform != 0)
            for(int wt = 0; wt < rnfo.w; ++wt) {
                DWORD cov = safe_sub_byte(src[wt * 2 + 1], src[wt * 2]);
                if (cov) pixmix2(&dst[wt], color, cov, uniform);
            }
        src += 2 * rnfo.overlayp;
        dst = (DWORD*)((char *)dst + rnfo.pitch);
    }
#else
    BYTE* am = rnfo.am;
    while(h--)
    {
        BlendSolidClipNoBodySpan(dst, src, am, 0, rnfo.w, color);
        am += rnfo.spdw;
        src += 2 * rnfo.overlayp;
        dst = (DWORD*)((char *)dst + rnfo.pitch);
    }
#endif
}

void Rasterizer::Draw_Alpha_sp_Body(RasterizerNfo& rnfo)
{
    int h = rnfo.h;
    DWORD color = rnfo.color;
    BYTE* s = rnfo.s;
    DWORD* dst = rnfo.dst;
    int gran = SwitchColumn(rnfo);
    DWORD color2 = rnfo.sw[2];
    if (!(color >> 24) && !(color2 >> 24)) return;
#ifdef _VSMOD
    const MOD_MOVEVC& mod_vc = *rnfo.mod_vc;
    auto& scratch = GetClipRowScratch();
    if ((int)scratch.size() < rnfo.w) scratch.resize((size_t)rnfo.w);
    while(h--)
    {
        BYTE uniform = 0;
        const BYTE* clipRow = mod_vc.GetRowAlpha(h, rnfo.w, scratch.data(), uniform);
        if (clipRow)
        {
            BlendSolidClipBodySpan(dst, s, clipRow, 0, gran, color);
            BlendSolidClipBodySpan(dst, s, clipRow, gran, rnfo.w, color2);
        }
        else if (uniform == 0x40)
        {
            BlendSolidBodySpan(dst, s, 0, gran, color);
            BlendSolidBodySpan(dst, s, gran, rnfo.w, color2);
        }
        else if (uniform != 0)
        {
            for(int wt = 0; wt < gran; ++wt)
                if (s[wt * 2]) pixmix2(&dst[wt], color, s[wt * 2], uniform);
            for(int wt = gran; wt < rnfo.w; ++wt)
                if (s[wt * 2]) pixmix2(&dst[wt], color2, s[wt * 2], uniform);
        }
        s += 2 * rnfo.overlayp;
        dst = (DWORD*)((char *)dst + rnfo.pitch);
    }
#else
    BYTE* am = rnfo.am;
    while(h--)
    {
        BlendSolidClipBodySpan(dst, s, am, 0, gran, color);
        BlendSolidClipBodySpan(dst, s, am, gran, rnfo.w, color2);
        am += rnfo.spdw;
        s += 2 * rnfo.overlayp;
        dst = (DWORD*)((char *)dst + rnfo.pitch);
    }
#endif
}

void Rasterizer::Draw_Alpha_sp_noBody(RasterizerNfo& rnfo)
{
    int h = rnfo.h;
    DWORD color = rnfo.color;
    BYTE* src = rnfo.src;
    DWORD* dst = rnfo.dst;
    if (!(color >> 24)) return;
#ifdef _VSMOD
    const MOD_MOVEVC& mod_vc = *rnfo.mod_vc;
    auto& scratch = GetClipRowScratch();
    if ((int)scratch.size() < rnfo.w) scratch.resize((size_t)rnfo.w);
    while(h--)
    {
        BYTE uniform = 0;
        const BYTE* clipRow = mod_vc.GetRowAlpha(h, rnfo.w, scratch.data(), uniform);
        if (clipRow)
            BlendSolidClipNoBodySpan(dst, src, clipRow, 0, rnfo.w, color);
        else if (uniform == 0x40)
            BlendSolidNoBodySpan(dst, src, 0, rnfo.w, color);
        else if (uniform != 0)
            for(int wt = 0; wt < rnfo.w; ++wt) {
                DWORD cov = safe_sub_byte(src[wt * 2 + 1], src[wt * 2]);
                if (cov) pixmix2(&dst[wt], color, cov, uniform);
            }
        src += 2 * rnfo.overlayp;
        dst = (DWORD*)((char *)dst + rnfo.pitch);
    }
#else
    BYTE* am = rnfo.am;
    while(h--)
    {
        BlendSolidClipNoBodySpan(dst, src, am, 0, rnfo.w, color);
        am += rnfo.spdw;
        src += 2 * rnfo.overlayp;
        dst = (DWORD*)((char *)dst + rnfo.pitch);
    }
#endif
}

#ifdef _VSMOD // patch m004. gradient colors
void Rasterizer::Draw_Grad_noAlpha_spFF_Body(RasterizerNfo& rnfo)
{
    const MOD_GRADIENT& mod_grad = *rnfo.mod_grad;
    int typ = rnfo.typ;
    BYTE* s = rnfo.s;
    DWORD* dst = rnfo.dst;
    int h = rnfo.h;
    int w = rnfo.w;
    while(h--)
    {
        BlendGradRowSpan<true, false>(dst, s, nullptr, 0x40, 0, w, h, mod_grad, typ);
        s += 2 * rnfo.overlayp;
        dst = (DWORD*)((char *)dst + rnfo.pitch);
    }
}

void Rasterizer::Draw_Grad_noAlpha_spFF_noBody(RasterizerNfo& rnfo)
{
    const MOD_GRADIENT& mod_grad = *rnfo.mod_grad;
    int typ = rnfo.typ;
    BYTE* src = rnfo.src;
    DWORD* dst = rnfo.dst;
    int h = rnfo.h;
    int w = rnfo.w;
    while(h--)
    {
        BlendGradRowSpan<false, false>(dst, src, nullptr, 0x40, 0, w, h, mod_grad, typ);
        src += 2 * rnfo.overlayp;
        dst = (DWORD*)((char *)dst + rnfo.pitch);
    }
}

void Rasterizer::Draw_Grad_noAlpha_sp_Body(RasterizerNfo& rnfo)
{
    const MOD_GRADIENT& mod_grad = *rnfo.mod_grad;
    BYTE* s = rnfo.s;
    DWORD* dst = rnfo.dst;
    int h = rnfo.h;
    int w = rnfo.w;
    int gran = SwitchColumn(rnfo);
    while(h--)
    {
        BlendGradRowSpan<true, false>(dst, s, nullptr, 0x40, 0, gran, h, mod_grad, 0);
        BlendGradRowSpan<true, false>(dst, s, nullptr, 0x40, gran, w, h, mod_grad, 1);
        s += 2 * rnfo.overlayp;
        dst = (DWORD*)((char *)dst + rnfo.pitch);
    }
}

void Rasterizer::Draw_Grad_noAlpha_sp_noBody(RasterizerNfo& rnfo)
{
    const MOD_GRADIENT& mod_grad = *rnfo.mod_grad;
    BYTE* src = rnfo.src;
    DWORD* dst = rnfo.dst;
    int h = rnfo.h;
    int w = rnfo.w;
    int gran = SwitchColumn(rnfo);
    while(h--)
    {
        BlendGradRowSpan<false, false>(dst, src, nullptr, 0x40, 0, gran, h, mod_grad, 0);
        BlendGradRowSpan<false, false>(dst, src, nullptr, 0x40, gran, w, h, mod_grad, 1);
        src += 2 * rnfo.overlayp;
        dst = (DWORD*)((char *)dst + rnfo.pitch);
    }
}

void Rasterizer::Draw_Grad_Alpha_spFF_Body(RasterizerNfo& rnfo)
{
    BYTE* s = rnfo.s;
    DWORD* dst = rnfo.dst;
    const MOD_GRADIENT& mod_grad = *rnfo.mod_grad;
    const MOD_MOVEVC& mod_vc = *rnfo.mod_vc;
    int typ = rnfo.typ;
    int h = rnfo.h;
    int w = rnfo.w;
    auto& scratch = GetClipRowScratch();
    if ((int)scratch.size() < w) scratch.resize((size_t)w);
    while(h--)
    {
        BYTE uniform = 0;
        const BYTE* clipRow = mod_vc.GetRowAlpha(h, w, scratch.data(), uniform);
        BlendGradRowSpan<true, true>(dst, s, clipRow, uniform, 0, w, h, mod_grad, typ);
        s += 2 * rnfo.overlayp;
        dst = (DWORD*)((char *)dst + rnfo.pitch);
    }
}

void Rasterizer::Draw_Grad_Alpha_spFF_noBody(RasterizerNfo& rnfo)
{
    BYTE* src = rnfo.src;
    DWORD* dst = rnfo.dst;
    const MOD_GRADIENT& mod_grad = *rnfo.mod_grad;
    const MOD_MOVEVC& mod_vc = *rnfo.mod_vc;
    int typ = rnfo.typ;
    int h = rnfo.h;
    int w = rnfo.w;
    auto& scratch = GetClipRowScratch();
    if ((int)scratch.size() < w) scratch.resize((size_t)w);
    while(h--)
    {
        BYTE uniform = 0;
        const BYTE* clipRow = mod_vc.GetRowAlpha(h, w, scratch.data(), uniform);
        BlendGradRowSpan<false, true>(dst, src, clipRow, uniform, 0, w, h, mod_grad, typ);
        src += 2 * rnfo.overlayp;
        dst = (DWORD*)((char *)dst + rnfo.pitch);
    }
}

void Rasterizer::Draw_Grad_Alpha_sp_Body(RasterizerNfo& rnfo)
{
    const MOD_GRADIENT& mod_grad = *rnfo.mod_grad;
    const MOD_MOVEVC& mod_vc = *rnfo.mod_vc;
    BYTE* s = rnfo.s;
    DWORD* dst = rnfo.dst;
    int h = rnfo.h;
    int w = rnfo.w;
    int gran = SwitchColumn(rnfo);
    auto& scratch = GetClipRowScratch();
    if ((int)scratch.size() < w) scratch.resize((size_t)w);
    while(h--)
    {
        BYTE uniform = 0;
        const BYTE* clipRow = mod_vc.GetRowAlpha(h, w, scratch.data(), uniform);
        BlendGradRowSpan<true, true>(dst, s, clipRow, uniform, 0, gran, h, mod_grad, 0);
        BlendGradRowSpan<true, true>(dst, s, clipRow, uniform, gran, w, h, mod_grad, 1);
        s += 2 * rnfo.overlayp;
        dst = (DWORD*)((char *)dst + rnfo.pitch);
    }
}

void Rasterizer::Draw_Grad_Alpha_sp_noBody(RasterizerNfo& rnfo)
{
    const MOD_GRADIENT& mod_grad = *rnfo.mod_grad;
    const MOD_MOVEVC& mod_vc = *rnfo.mod_vc;
    BYTE* src = rnfo.src;
    DWORD* dst = rnfo.dst;
    int h = rnfo.h;
    int w = rnfo.w;
    int gran = SwitchColumn(rnfo);
    auto& scratch = GetClipRowScratch();
    if ((int)scratch.size() < w) scratch.resize((size_t)w);
    while(h--)
    {
        BYTE uniform = 0;
        const BYTE* clipRow = mod_vc.GetRowAlpha(h, w, scratch.data(), uniform);
        BlendGradRowSpan<false, true>(dst, src, clipRow, uniform, 0, gran, h, mod_grad, 0);
        BlendGradRowSpan<false, true>(dst, src, clipRow, uniform, gran, w, h, mod_grad, 1);
        src += 2 * rnfo.overlayp;
        dst = (DWORD*)((char *)dst + rnfo.pitch);
    }
}
#endif
// Render a subpicture onto a surface.
// spd is the surface to render on.
// clipRect is a rectangular clip region to render inside.
// pAlphaMask is an alpha clipping mask.
// xsub and ysub ???
// switchpts seems to be an array of fill colours interlaced with coordinates.
//    switchpts[i*2] contains a colour and switchpts[i*2+1] contains the coordinate to use that colour from
// fBody tells whether to render the body of the subs.
// fBorder tells whether to render the border of the subs.
#ifdef _VSMOD // patch m004. gradient colors
CRect Rasterizer::Draw(SubPicDesc& spd, CRect& clipRect, BYTE* pAlphaMask, int xsub, int ysub,
                       const DWORD* switchpts, bool fBody, bool fBorder, int typ, MOD_GRADIENT& mod_grad, MOD_MOVEVC& mod_vc)
#else
CRect Rasterizer::Draw(SubPicDesc& spd, CRect& clipRect, BYTE* pAlphaMask, int xsub, int ysub,
                       const DWORD* switchpts, bool fBody, bool fBorder)
#endif
{
    CRect bbox(0, 0, 0, 0);

    if(!switchpts || !fBody && !fBorder) return(bbox);

    // Limit drawn area to intersection of rendering surface and rectangular clip area
    CRect r(0, 0, spd.w, spd.h);
    r &= clipRect;

    // Remember that all subtitle coordinates are specified in 1/8 pixels
    // (x+4)>>3 rounds to nearest whole pixel.
    // ??? What is xsub, ysub, mOffsetX and mOffsetY ?
    //
    // Clipped in 64 bits: with extreme positions or borders (\bord2147483647)
    // the 32-bit sums wrapped, a glyph far off screen passed the tests below
    // and was blitted outside the frame. Once clipped, every value lies
    // within the frame and the overlay and fits an int again.
    int64_t x64 = ((int64_t)xsub + mOffsetX + 4) >> 3;
    int64_t y64 = ((int64_t)ysub + mOffsetY + 4) >> 3;
    int64_t w64 = mOverlayWidth;
    int64_t h64 = mOverlayHeight;
    int64_t xo64 = 0, yo64 = 0;

    const int yBeforeClip = (int)std::max<int64_t>(INT_MIN, std::min<int64_t>(INT_MAX, y64));

    if(x64 < r.left)
    {
        xo64 = r.left - x64;
        w64 -= xo64;
        x64 = r.left;
    }
    if(y64 < r.top)
    {
        yo64 = r.top - y64;
        h64 -= yo64;
        y64 = r.top;
    }
    if(x64 + w64 > r.right) w64 = r.right - x64;
    if(y64 + h64 > r.bottom) h64 = r.bottom - y64;

    // Check if there's actually anything to render
    if(w64 <= 0 || h64 <= 0 || !mpOverlayBuffer) return(bbox);

    int x = (int)x64, y = (int)y64, w = (int)w64, h = (int)h64;
    int xo = (int)xo64, yo = (int)yo64;

    bbox.SetRect(x, y, x + w, y + h);
    bbox &= CRect(0, 0, spd.w, spd.h);

#ifdef _VSMOD // patch m006. moveable vector clip
    mod_vc.hfull = h;
    mod_vc.curpos = CPoint(x, y);
    mod_vc.alphamask = pAlphaMask;
#endif

    // fill rasterize info
    RasterizerNfo rnfo;
    // Grab the first colour
    rnfo.color = switchpts[0];
    // How would this differ from src?
    rnfo.dst = (DWORD*)((char *)spd.bits + (spd.pitch * y)) + x;
    rnfo.sw = switchpts;

    rnfo.w = w;
    rnfo.h = h;
    rnfo.xo = xo;
    rnfo.yo = yo;
    rnfo.overlayp = mOverlayWidth;
    rnfo.pitch = spd.pitch;
    rnfo.spdw = spd.w;
    // The alpha bitmap of the subtitles?
    rnfo.src = mpOverlayBuffer + 2 * (mOverlayWidth * yo + xo);
    // s points to what the "body" to use is
    // If we're rendering body fill and border, src+1 points to the array of
    // widened regions which contain both border and fill in one.
    rnfo.s = fBorder ? (rnfo.src + 1) : rnfo.src;
#ifdef _VSMOD // patch m006. moveable vector clip
    mod_grad.width = mOverlayWidth;
    mod_grad.height = mOverlayHeight;
    mod_grad.xoffset = xo;
    mod_grad.yoffset = yo;
    mod_grad.clipDiff = clipRect.bottom < yBeforeClip + mOverlayHeight ? yBeforeClip + mOverlayHeight - clipRect.bottom : 0;
    rnfo.mod_vc = &mod_vc;
    rnfo.mod_grad = &mod_grad;
    rnfo.typ = typ;
#else
    // The complex "vector clip mask" I think.
    rnfo.am = pAlphaMask ? (pAlphaMask + spd.w * y + x) : NULL;
#endif
    // Every remaining line in the bitmap to be rendered...
    // Basic case of no complex clipping mask
#ifdef _VSMOD // patch m004. gradient colors
    if (
        ((typ == 0) && ((mod_grad.mode[0] == 0) && (mod_grad.mode[1] == 0)))
        || ((typ != 0) && (mod_grad.mode[typ] == 0))
        )
        // No gradient
    {
#endif
        if (!pAlphaMask)
        {
            // If the first colour switching coordinate is at "infinite" we're
            // never switching and can use some simpler code.
            // ??? Is this optimisation really worth the extra readability issues it adds?
            if (switchpts[1] == 0xFFFFFFFF)
            {
                // fBody is true if we're rendering a fill or a shadow.
                if (fBody)
                {
                    Draw_noAlpha_spFF_Body(rnfo);
                }
                // Not painting body, ie. painting border without fill in it
                else
                {
                    Draw_noAlpha_spFF_noBody(rnfo);
                }
            }
            // not (switchpts[1] == 0xFFFFFFFF)
            else
            {
                // switchpts plays an important rule here
                //const long *sw = switchpts;

                if (fBody)
                {
                    Draw_noAlpha_sp_Body(rnfo);
                }
                // Not body
                else
                {
                    Draw_noAlpha_sp_noBody(rnfo);
                }
            }
        }
        // Here we *do* have an alpha mask
        else
        {
            if (switchpts[1] == 0xFFFFFFFF)
            {
                if (fBody)
                {
                    Draw_Alpha_spFF_Body(rnfo);
                }
                else
                {
                    Draw_Alpha_spFF_noBody(rnfo);
                }
            }
            else
            {
                //const long *sw = switchpts;

                if (fBody)
                {
                    Draw_Alpha_sp_Body(rnfo);
                }
                else
                {
                    Draw_Alpha_sp_noBody(rnfo);
                }
            }
        }
#ifdef _VSMOD // patch m004. gradient colors
    }
    else
    {
        if(!pAlphaMask)
        {
            // If the first colour switching coordinate is at "infinite" we're
            // never switching and can use some simpler code.
            // ??? Is this optimisation really worth the extra readability issues it adds?
            if(switchpts[1] == 0xFFFFFFFF)
            {
                // fBody is true if we're rendering a fill or a shadow.
                if(fBody)
                {
                    Draw_Grad_noAlpha_spFF_Body(rnfo);
                }
                // Not painting body, ie. painting border without fill in it
                else
                {
                    Draw_Grad_noAlpha_spFF_noBody(rnfo);
                }
            }
            // not (switchpts[1] == 0xFFFFFFFF)
            else
            {
                // switchpts plays an important rule here
                //const long *sw = switchpts;

                if(fBody)
                {
                    Draw_Grad_noAlpha_sp_Body(rnfo);
                }
                // Not body
                else
                {
                    Draw_Grad_noAlpha_sp_noBody(rnfo);
                }
            }
        }
        // Here we *do* have an alpha mask
        else
        {
            if(switchpts[1] == 0xFFFFFFFF)
            {
                if(fBody)
                {
                    Draw_Grad_Alpha_spFF_Body(rnfo);
                }
                else
                {
                    Draw_Grad_Alpha_spFF_noBody(rnfo);
                }
            }
            else
            {
                //const long *sw = switchpts;

                if(fBody)
                {
                    Draw_Grad_Alpha_sp_Body(rnfo);
                }
                else
                {
                    Draw_Grad_Alpha_sp_noBody(rnfo);
                }
            }
        }
    }

// patch m010. png background
//if(typ==0) rnfo.mod_grad.b_images[1].freeImage();
//rnfo.mod_grad.b_images[typ].freeImage();
#endif

    return bbox;
}


void Rasterizer::FillSolidRect(SubPicDesc& spd, int x, int y, int nWidth, int nHeight, DWORD lColor)
{
    for(int wy = y; wy < y + nHeight; wy++)
    {
        DWORD* dst = (DWORD*)((BYTE*)spd.bits + spd.pitch * wy) + x;

        for(int wt = 0; wt < nWidth; ++wt)
            pixmix(&dst[wt], lColor, 0x40);	// 0x40 because >> 6 in pixmix (to preserve tranparency)
    }
}

#ifdef _VSMOD // patch m006. moveable vector clip
MOD_MOVEVC::MOD_MOVEVC()
{
    clear();
}

void MOD_MOVEVC::clear()
{
    enable = false;
    size = CSize(0, 0);
    pos = CPoint(0, 0);
    spd = CSize(0, 0);
    curpos = CPoint(0, 0);
    hfull = 0;
    alphamask = NULL;
    isInverse = false;
    maskRect.SetRectEmpty();
    bgAlpha = 0;
    maskData = NULL;
}

BYTE MOD_MOVEVC::GetAlphaValue(int wx, int wy) const
{
    const int maskW = maskRect.Width();
    auto sampleCanvas = [&](int cx, int cy) -> BYTE {
        if (cx >= maskRect.left && cx < maskRect.right && cy >= maskRect.top && cy < maskRect.bottom)
            return maskData[(size_t)(cy - maskRect.top) * (size_t)maskW + (size_t)(cx - maskRect.left)];
        return bgAlpha;
    };

    if (!enable)
    {
        int rows = spd.cy;
        if (size.cy > 0 && size.cy < rows) rows = size.cy;
        int row = hfull - wy;
        if (row > rows - 1 - curpos.y) row = rows - 1 - curpos.y;
        if (row < -curpos.y) row = -curpos.y;
        return sampleCanvas(curpos.x + wx, curpos.y + row);
    }

    int xInCanvas = wx - pos.x + curpos.x;
    int yInCanvas = -pos.y + (hfull - wy) + curpos.y;
    if (xInCanvas < 0 || xInCanvas >= spd.cx || yInCanvas < 0 || yInCanvas >= spd.cy)
        return isInverse ? 0x40 : 0;
    if ((wx - pos.x) < -curpos.x + 1 || (wx - pos.x) > spd.cx - 1
        || (hfull - wy - pos.y) < -curpos.y + 1 || (hfull - wy - pos.y) > spd.cy - 1)
        return 0;
    return sampleCanvas(xInCanvas, yInCanvas);
}

const BYTE* MOD_MOVEVC::GetRowAlpha(int wy, int w, BYTE* scratch, BYTE& uniformVal) const
{
    const int maskW = maskRect.Width();
    if (!enable)
    {
        int rows = spd.cy;
        if (size.cy > 0 && size.cy < rows) rows = size.cy;
        int row = hfull - wy;
        if (row > rows - 1 - curpos.y) row = rows - 1 - curpos.y;
        if (row < -curpos.y) row = -curpos.y;
        const int cy = curpos.y + row;
        if (cy < maskRect.top || cy >= maskRect.bottom)
        {
            uniformVal = bgAlpha;
            return nullptr;
        }
        const int x0 = curpos.x;
        const int x1 = curpos.x + w;
        if (x1 <= maskRect.left || x0 >= maskRect.right)
        {
            uniformVal = bgAlpha;
            return nullptr;
        }
        const BYTE* mRow = maskData + (size_t)(cy - maskRect.top) * (size_t)maskW;
        if (x0 >= maskRect.left && x1 <= maskRect.right)
            return mRow + (x0 - maskRect.left);

        const int ovL = std::max(x0, (int)maskRect.left);
        const int ovR = std::min(x1, (int)maskRect.right);
        if (ovL > x0) memset(scratch, bgAlpha, (size_t)(ovL - x0));
        memcpy(scratch + (ovL - x0), mRow + (ovL - maskRect.left), (size_t)(ovR - ovL));
        if (x1 > ovR) memset(scratch + (ovR - x0), bgAlpha, (size_t)(x1 - ovR));
        return scratch;
    }

    const int yRel = hfull - wy - pos.y;
    const int yInCanvas = yRel + curpos.y;
    const BYTE oobVal = isInverse ? 0x40 : 0;
    if (yInCanvas < 0 || yInCanvas >= spd.cy)
    {
        uniformVal = oobVal;
        return nullptr;
    }
    const bool yEdgeZero = (yRel < -curpos.y + 1 || yRel > spd.cy - 1);
    const int xBase = curpos.x - pos.x;
    const bool inMaskY = (!yEdgeZero && yInCanvas >= maskRect.top && yInCanvas < maskRect.bottom);
    const BYTE* mRow = inMaskY ? (maskData + (size_t)(yInCanvas - maskRect.top) * (size_t)maskW) : nullptr;

    // Fast uniform check when the entire span is valid in canvas and outside maskRect
    const int xMin = xBase;
    const int xMax = xBase + w - 1;
    const int relMin = -pos.x;
    const int relMax = w - 1 - pos.x;
    if (xMin >= 0 && xMax < spd.cx && relMin >= -curpos.x + 1 && relMax <= spd.cx - 1)
    {
        if (yEdgeZero)
        {
            uniformVal = 0;
            return nullptr;
        }
        if (!inMaskY || xMax < maskRect.left || xMin >= maskRect.right)
        {
            uniformVal = bgAlpha;
            return nullptr;
        }
        if (xMin >= maskRect.left && xMax < maskRect.right)
            return mRow + (xMin - maskRect.left);
    }

    for (int wx = 0; wx < w; ++wx)
    {
        const int xInCanvas = wx + xBase;
        if (xInCanvas < 0 || xInCanvas >= spd.cx)
            scratch[wx] = oobVal;
        else if (yEdgeZero || (wx - pos.x) < -curpos.x + 1 || (wx - pos.x) > spd.cx - 1)
            scratch[wx] = 0;
        else if (inMaskY && xInCanvas >= maskRect.left && xInCanvas < maskRect.right)
            scratch[wx] = mRow[xInCanvas - maskRect.left];
        else
            scratch[wx] = bgAlpha;
    }
    return scratch;
}
#endif

RasterizerNfo::RasterizerNfo()
{
    /*
    w = 0;
    h = 0;
    spdw = 0;
    overlayp = 0;
    typ = 0;
    pitch = 0;
    color = 0;

    xo = 0;

    sw = NULL;
    s = NULL;
    src = NULL;
    dst = NULL;

    #ifdef _VSMOD
    mod_grad.clear();
    mod_vc.clear();
    #else
    am = NULL;
    #endif
    */
}