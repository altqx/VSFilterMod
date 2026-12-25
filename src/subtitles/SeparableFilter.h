/*
    Copyright 2007  Niels Martin Hansen

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License along
    with this program; if not, write to the Free Software Foundation, Inc.,
    51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.

    Contact:
    E-mail: <jiifurusu@gmail.com>
    IRC: jfs in #aegisub on irc.rizon.net

 */

#pragma once

#include <math.h>
#include <stdint.h>
#include <string.h>
#include <algorithm>
#include <vector>
#include "../compat/det_math.h"
#include "../compat/simd_compat.h"

namespace vsfm_blur {

/* Exact unsigned division accum / divisor for 0 <= accum <= 255 * divisor
 * and 2 <= divisor <= 16383 using ((uint64_t)accum * magic) >> 36. */
inline uint64_t MakeDivMagic36(int divisor)
{
    return (((uint64_t)1 << 36) + (uint64_t)divisor - 1) / (uint64_t)divisor;
}

inline unsigned char FinishAccum(int accum, int divisor, bool useMagic, uint64_t magic)
{
    int v;
    if (accum <= 0) return 0;
    if (divisor == 1) v = accum;
    else if (useMagic) v = (int)(((uint64_t)(unsigned int)accum * magic) >> 36);
    else v = accum / divisor;
    return (unsigned char)(v > 255 ? 255 : v);
}

inline void AccumulateRowU32(uint32_t* acc, const unsigned char* src, int width, int kv)
{
    if (kv == 0) return;
    int x = 0;
#if defined(VSFM_HAVE_SSE2)
    if (kv > 0 && kv <= 257) {
        const __m128i zero = _mm_setzero_si128();
        const __m128i k16 = _mm_set1_epi16((short)kv);
        for (; x + 16 <= width; x += 16) {
            __m128i s = _mm_loadu_si128((const __m128i*)(src + x));
            __m128i lo = _mm_unpacklo_epi8(s, zero);
            __m128i hi = _mm_unpackhi_epi8(s, zero);
            __m128i plo = _mm_mullo_epi16(lo, k16);
            __m128i phi = _mm_mullo_epi16(hi, k16);

            __m128i a0 = _mm_loadu_si128((const __m128i*)(acc + x));
            __m128i a1 = _mm_loadu_si128((const __m128i*)(acc + x + 4));
            __m128i a2 = _mm_loadu_si128((const __m128i*)(acc + x + 8));
            __m128i a3 = _mm_loadu_si128((const __m128i*)(acc + x + 12));

            _mm_storeu_si128((__m128i*)(acc + x),      _mm_add_epi32(a0, _mm_unpacklo_epi16(plo, zero)));
            _mm_storeu_si128((__m128i*)(acc + x + 4),  _mm_add_epi32(a1, _mm_unpackhi_epi16(plo, zero)));
            _mm_storeu_si128((__m128i*)(acc + x + 8),  _mm_add_epi32(a2, _mm_unpacklo_epi16(phi, zero)));
            _mm_storeu_si128((__m128i*)(acc + x + 12), _mm_add_epi32(a3, _mm_unpackhi_epi16(phi, zero)));
        }
    }
#endif
    for (; x < width; ++x)
        acc[x] += (uint32_t)src[x] * (uint32_t)kv;
}

inline void AccumulateRowU16(uint16_t* acc, const unsigned char* src, int width, int kv)
{
    if (kv == 0) return;
    int x = 0;
#if defined(VSFM_HAVE_SSE2)
    const __m128i zero = _mm_setzero_si128();
    const __m128i k16 = _mm_set1_epi16((short)kv);
    for (; x + 16 <= width; x += 16) {
        __m128i s = _mm_loadu_si128((const __m128i*)(src + x));
        __m128i lo = _mm_unpacklo_epi8(s, zero);
        __m128i hi = _mm_unpackhi_epi8(s, zero);
        __m128i a0 = _mm_loadu_si128((const __m128i*)(acc + x));
        __m128i a1 = _mm_loadu_si128((const __m128i*)(acc + x + 8));
        _mm_storeu_si128((__m128i*)(acc + x),     _mm_add_epi16(a0, _mm_mullo_epi16(lo, k16)));
        _mm_storeu_si128((__m128i*)(acc + x + 8), _mm_add_epi16(a1, _mm_mullo_epi16(hi, k16)));
    }
#endif
    for (; x < width; ++x)
        acc[x] = (uint16_t)(acc[x] + (uint16_t)src[x] * (uint16_t)kv);
}

inline int WrapIndex(int idx, int limit)
{
    if (idx < 0) idx += limit;
    if (idx >= limit) idx -= limit;
    return idx;
}

struct BlurScratch
{
    std::vector<unsigned char> plane;
    std::vector<unsigned char> paddedRow;
    std::vector<uint32_t> acc32;
    std::vector<uint16_t> acc16;
};

inline BlurScratch& GetBlurScratch()
{
    thread_local BlurScratch s;
    return s;
}

} // namespace vsfm_blur

// Filter an image in horizontal direction with a one-dimensional filter
// PixelWidth is the distance in bytes between pixels
template<ptrdiff_t PixelDist>
void SeparableFilterX(unsigned char *src, unsigned char *dst, int width, int height, ptrdiff_t stride, int *kernel, int kernel_size, int divisor)
{
    const int half = kernel_size / 2;
    const bool useMagic = (divisor >= 2 && divisor <= 16383);
    const uint64_t magic = useMagic ? vsfm_blur::MakeDivMagic36(divisor) : 0;

    vsfm_blur::BlurScratch& sc = vsfm_blur::GetBlurScratch();
    sc.paddedRow.resize((size_t)(width + 2 * half));
    unsigned char* padded = sc.paddedRow.data();

    const bool canU16 = (divisor > 0 && divisor <= 257);
    if (canU16) sc.acc16.resize((size_t)width);
    else sc.acc32.resize((size_t)width);

    for (int y = 0; y < height; y++) {
        const unsigned char* in = src + y * stride;
        unsigned char* out = dst + y * stride;

        if (PixelDist == 1) {
            memcpy(padded + half, in, (size_t)width);
        } else {
            for (int x = 0; x < width; ++x)
                padded[half + x] = in[x * PixelDist];
        }
        for (int k = 0; k < half; ++k) {
            padded[k] = padded[half + vsfm_blur::WrapIndex(k - half, width)];
            padded[half + width + k] = padded[half + vsfm_blur::WrapIndex(width + k, width)];
        }

        if (canU16) {
            uint16_t* acc = sc.acc16.data();
            memset(acc, 0, (size_t)width * sizeof(uint16_t));
            for (int k = 0; k < kernel_size; ++k)
                vsfm_blur::AccumulateRowU16(acc, padded + k, width, kernel[k]);
            for (int x = 0; x < width; ++x)
                out[x * PixelDist] = vsfm_blur::FinishAccum(acc[x], divisor, useMagic, magic);
        } else {
            uint32_t* acc = sc.acc32.data();
            memset(acc, 0, (size_t)width * sizeof(uint32_t));
            for (int k = 0; k < kernel_size; ++k)
                vsfm_blur::AccumulateRowU32(acc, padded + k, width, kernel[k]);
            for (int x = 0; x < width; ++x)
                out[x * PixelDist] = vsfm_blur::FinishAccum((int)acc[x], divisor, useMagic, magic);
        }
    }
}

// Filter an image in vertical direction with a one-dimensional filter (row-major)
template<ptrdiff_t PixelDist>
void SeparableFilterY(unsigned char *src, unsigned char *dst, int width, int height, ptrdiff_t stride, int *kernel, int kernel_size, int divisor)
{
    const int half = kernel_size / 2;
    const bool useMagic = (divisor >= 2 && divisor <= 16383);
    const uint64_t magic = useMagic ? vsfm_blur::MakeDivMagic36(divisor) : 0;

    vsfm_blur::BlurScratch& sc = vsfm_blur::GetBlurScratch();
    const bool canU16 = (divisor > 0 && divisor <= 257);
    if (canU16) sc.acc16.resize((size_t)width);
    else sc.acc32.resize((size_t)width);

    if (PixelDist == 1) {
        for (int y = 0; y < height; ++y) {
            unsigned char* out = dst + y * stride;
            if (canU16) {
                uint16_t* acc = sc.acc16.data();
                memset(acc, 0, (size_t)width * sizeof(uint16_t));
                for (int k = 0; k < kernel_size; ++k) {
                    const int sy = vsfm_blur::WrapIndex(y + k - half, height);
                    vsfm_blur::AccumulateRowU16(acc, src + sy * stride, width, kernel[k]);
                }
                for (int x = 0; x < width; ++x)
                    out[x] = vsfm_blur::FinishAccum(acc[x], divisor, useMagic, magic);
            } else {
                uint32_t* acc = sc.acc32.data();
                memset(acc, 0, (size_t)width * sizeof(uint32_t));
                for (int k = 0; k < kernel_size; ++k) {
                    const int sy = vsfm_blur::WrapIndex(y + k - half, height);
                    vsfm_blur::AccumulateRowU32(acc, src + sy * stride, width, kernel[k]);
                }
                for (int x = 0; x < width; ++x)
                    out[x] = vsfm_blur::FinishAccum((int)acc[x], divisor, useMagic, magic);
            }
        }
        return;
    }

    for (int y = 0; y < height; ++y) {
        unsigned char* out = dst + y * stride;
        uint32_t* acc = sc.acc32.data();
        if (sc.acc32.size() < (size_t)width) { sc.acc32.resize((size_t)width); acc = sc.acc32.data(); }
        memset(acc, 0, (size_t)width * sizeof(uint32_t));
        for (int k = 0; k < kernel_size; ++k) {
            const int kv = kernel[k];
            if (kv == 0) continue;
            const int sy = vsfm_blur::WrapIndex(y + k - half, height);
            const unsigned char* in = src + sy * stride;
            for (int x = 0; x < width; ++x)
                acc[x] += (uint32_t)in[x * PixelDist] * (uint32_t)kv;
        }
        for (int x = 0; x < width; ++x)
            out[x * PixelDist] = vsfm_blur::FinishAccum((int)acc[x], divisor, useMagic, magic);
    }
}

/* Combined X+Y Gaussian blur on a stride-2 interlaced overlay channel using a
 * single contiguous 1-byte-per-pixel intermediate plane (half memory, full SIMD). */
inline void SeparableGaussianBlurStride2(unsigned char* src, int width, int height, ptrdiff_t stride,
                                         const int* kernel, int kernel_size, int divisor)
{
    if (kernel_size == 3 && kernel[0] == 0 && kernel[2] == 0 && kernel[1] == divisor && divisor > 0)
        return;

    const int half = kernel_size / 2;
    const bool useMagic = (divisor >= 2 && divisor <= 16383);
    const uint64_t magic = useMagic ? vsfm_blur::MakeDivMagic36(divisor) : 0;
    const bool canU16 = (divisor > 0 && divisor <= 257);

    int kFirst = 0, kLast = kernel_size - 1;
    while (kFirst <= kLast && kernel[kFirst] == 0) ++kFirst;
    while (kLast >= kFirst && kernel[kLast] == 0) --kLast;

    vsfm_blur::BlurScratch& sc = vsfm_blur::GetBlurScratch();
    sc.plane.resize((size_t)width * (size_t)height);
    sc.paddedRow.resize((size_t)(width + 2 * half));
    unsigned char* plane = sc.plane.data();
    unsigned char* padded = sc.paddedRow.data();

    if (canU16) sc.acc16.resize((size_t)width);
    else sc.acc32.resize((size_t)width);

    // Pass 1: horizontal into contiguous plane
    for (int y = 0; y < height; ++y) {
        const unsigned char* in = src + y * stride;
        unsigned char* out = plane + (size_t)y * (size_t)width;

        bool nonZero = false;
        for (int x = 0; x < width; ++x) {
            unsigned char v = in[x * 2];
            padded[half + x] = v;
            nonZero |= (v != 0);
        }
        if (!nonZero) {
            memset(out, 0, (size_t)width);
            continue;
        }
        for (int k = 0; k < half; ++k) {
            padded[k] = padded[half + vsfm_blur::WrapIndex(k - half, width)];
            padded[half + width + k] = padded[half + vsfm_blur::WrapIndex(width + k, width)];
        }

        if (canU16) {
            uint16_t* acc = sc.acc16.data();
            memset(acc, 0, (size_t)width * sizeof(uint16_t));
            for (int k = kFirst; k <= kLast; ++k)
                vsfm_blur::AccumulateRowU16(acc, padded + k, width, kernel[k]);
            for (int x = 0; x < width; ++x)
                out[x] = vsfm_blur::FinishAccum(acc[x], divisor, useMagic, magic);
        } else {
            uint32_t* acc = sc.acc32.data();
            memset(acc, 0, (size_t)width * sizeof(uint32_t));
            for (int k = kFirst; k <= kLast; ++k)
                vsfm_blur::AccumulateRowU32(acc, padded + k, width, kernel[k]);
            for (int x = 0; x < width; ++x)
                out[x] = vsfm_blur::FinishAccum((int)acc[x], divisor, useMagic, magic);
        }
    }

    // Pass 2: vertical from contiguous plane back into stride-2 overlay
    for (int y = 0; y < height; ++y) {
        unsigned char* out = src + y * stride;
        if (canU16) {
            uint16_t* acc = sc.acc16.data();
            memset(acc, 0, (size_t)width * sizeof(uint16_t));
            for (int k = kFirst; k <= kLast; ++k) {
                const int sy = vsfm_blur::WrapIndex(y + k - half, height);
                vsfm_blur::AccumulateRowU16(acc, plane + (size_t)sy * (size_t)width, width, kernel[k]);
            }
            for (int x = 0; x < width; ++x)
                out[x * 2] = vsfm_blur::FinishAccum(acc[x], divisor, useMagic, magic);
        } else {
            uint32_t* acc = sc.acc32.data();
            memset(acc, 0, (size_t)width * sizeof(uint32_t));
            for (int k = kFirst; k <= kLast; ++k) {
                const int sy = vsfm_blur::WrapIndex(y + k - half, height);
                vsfm_blur::AccumulateRowU32(acc, plane + (size_t)sy * (size_t)width, width, kernel[k]);
            }
            for (int x = 0; x < width; ++x)
                out[x * 2] = vsfm_blur::FinishAccum((int)acc[x], divisor, useMagic, magic);
        }
    }
    if (sc.plane.capacity() > (1u << 20)) std::vector<unsigned char>().swap(sc.plane);
}

static inline double NormalDist(double sigma, double x)
{
    if(sigma <= 0 && x == 0) return 1;
    else if(sigma <= 0) return 0;
    else return vsfm::DetExp(-(x * x) / (2 * sigma * sigma)) / (sigma * sqrt(2 * 3.1415926535));
}

struct GaussianKernel
{
    int *kernel;
    int width;
    int divisor;
    bool ownsKernel;

    inline GaussianKernel(double sigma) : kernel(nullptr), width(0), divisor(0), ownsKernel(false)
    {
        struct Cached
        {
            double sigma = -1.0;
            int width = 0;
            int divisor = 0;
            std::vector<int> data;
        };
        thread_local Cached cache[8];
        thread_local int nextSlot = 0;

        for (int i = 0; i < 8; ++i) {
            if (cache[i].width > 0 && cache[i].sigma == sigma) {
                kernel = cache[i].data.data();
                width = cache[i].width;
                divisor = cache[i].divisor;
                return;
            }
        }

        Cached& slot = cache[nextSlot];
        nextSlot = (nextSlot + 1) & 7;

        slot.sigma = sigma;
        slot.width = (int)(sigma * 3 + 0.5) | 1;
        if (slot.width < 3) slot.width = 3;
        slot.data.resize((size_t)slot.width);
        slot.data[slot.width / 2] = (int)(NormalDist(sigma, 0) * 255);
        slot.divisor = slot.data[slot.width / 2];
        for (int x = slot.width / 2 - 1; x >= 0; x--) {
            int val = (int)(NormalDist(sigma, slot.width / 2 - x) * 255 + 0.5);
            slot.divisor += val * 2;
            slot.data[x] = val;
            slot.data[slot.width - x - 1] = val;
        }
        kernel = slot.data.data();
        width = slot.width;
        divisor = slot.divisor;
    }

    inline ~GaussianKernel()
    {
        if (ownsKernel) delete[] kernel;
    }
};
