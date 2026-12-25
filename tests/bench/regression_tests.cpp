/* Regression tests for speed/memory pass edge cases:
 *  1. SeparableFilter / GaussianKernel bit-exactness across sigma=0.3 (kv > 257)
 *     and full [0..255] buffers (verifies no 16-bit SSE2 overflow + sentinel safety).
 *  2. >= 2-segment seek on cached non-\pos SLA-positioned subtitles (verifies
 *     DeleteOutlines() never causes re-laid-out subtitles to vanish).
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fstream>
#include <string>
#include <vector>

#include "../../src/subtitles/SeparableFilter.h"
#include "../../src/vsfilter/csri.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
typedef HMODULE lib_t;
static lib_t lib_open(const char* p) { return LoadLibraryA(p); }
static void* lib_sym(lib_t h, const char* s) { return (void*)GetProcAddress(h, s); }
static void lib_close(lib_t h) { FreeLibrary(h); }
#else
#include <dlfcn.h>
typedef void* lib_t;
static lib_t lib_open(const char* p) { return dlopen(p, RTLD_NOW); }
static void* lib_sym(lib_t h, const char* s) { return dlsym(h, s); }
static void lib_close(lib_t h) { dlclose(h); }
#endif

typedef csri_rend* (*fn_renderer_default)(void);
typedef csri_inst* (*fn_open_mem)(csri_rend*, const void*, size_t, struct csri_openflag*);
typedef void (*fn_close)(csri_inst*);
typedef int (*fn_request_fmt)(csri_inst*, const struct csri_fmt*);
typedef void (*fn_render)(csri_inst*, struct csri_frame*, double);

static void RefSeparableX(const unsigned char* src, unsigned char* dst,
                          int width, int height, ptrdiff_t stride,
                          const int* kernel, int kernel_size, int divisor,
                          ptrdiff_t pixelDist)
{
    const int half = kernel_size / 2;
    for (int y = 0; y < height; ++y) {
        const unsigned char* in = src + y * stride;
        unsigned char* out = dst + y * stride;
        for (int x = 0; x < width; ++x) {
            int accum = 0;
            for (int k = 0; k < kernel_size; ++k) {
                int sx = x + k - half;
                if (sx < 0) sx += width;
                if (sx >= width) sx -= width;
                accum += (int)in[sx * pixelDist] * kernel[k];
            }
            int v = accum <= 0 ? 0 : (divisor == 1 ? accum : accum / divisor);
            out[x * pixelDist] = (unsigned char)(v > 255 ? 255 : v);
        }
    }
}

static void RefSeparableY(const unsigned char* src, unsigned char* dst,
                          int width, int height, ptrdiff_t stride,
                          const int* kernel, int kernel_size, int divisor,
                          ptrdiff_t pixelDist)
{
    const int half = kernel_size / 2;
    for (int y = 0; y < height; ++y) {
        unsigned char* out = dst + y * stride;
        for (int x = 0; x < width; ++x) {
            int accum = 0;
            for (int k = 0; k < kernel_size; ++k) {
                int sy = y + k - half;
                if (sy < 0) sy += height;
                if (sy >= height) sy -= height;
                accum += (int)src[sy * stride + x * pixelDist] * kernel[k];
            }
            int v = accum <= 0 ? 0 : (divisor == 1 ? accum : accum / divisor);
            out[x * pixelDist] = (unsigned char)(v > 255 ? 255 : v);
        }
    }
}

static bool TestSeparableFilterParity()
{
    // Verify sentinel safety: sigma == -1.0 must not return an uninitialized cache slot.
    {
        GaussianKernel neg(-1.0);
        if (!neg.kernel || neg.width < 3 || neg.divisor <= 0) {
            fprintf(stderr, "FAIL: GaussianKernel(-1.0) returned invalid kernel\n");
            return false;
        }
    }

    // Verify sigma = 0.3 produces kernel[1] > 257 (the exact SSE2 16-bit overflow case).
    {
        GaussianKernel k03(0.3);
        if (k03.width != 3 || k03.kernel[1] <= 257) {
            fprintf(stderr, "FAIL: expected GaussianKernel(0.3) center tap > 257, got width=%d center=%d\n",
                    k03.width, k03.kernel[k03.width / 2]);
            return false;
        }
    }

    const double sigmas[] = { 0.28, 0.3, 0.35, 0.39, 0.4, 0.5, 1.5, 5.0 };
    const int W = 97;
    const int H = 33;

    // Full-range [0..255] pattern including dense 255 blocks to trigger 255 * kv overflow.
    std::vector<unsigned char> img1((size_t)(W * H));
    std::vector<unsigned char> img2((size_t)(W * H * 2));
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            unsigned char v;
            if ((x >= 8 && x < 40) && (y >= 4 && y < 20))
                v = 255;
            else
                v = (unsigned char)((x * 37 + y * 73 + 19) & 0xFF);
            img1[(size_t)(y * W + x)] = v;
            img2[(size_t)((y * W + x) * 2)] = v;
            img2[(size_t)((y * W + x) * 2 + 1)] = (unsigned char)(255 - v);
        }
    }

    for (double sigma : sigmas) {
        GaussianKernel gk(sigma);

        // 1. SeparableFilterX<1> + SeparableFilterY<1>
        std::vector<unsigned char> gotX((size_t)(W * H), 0);
        std::vector<unsigned char> refX((size_t)(W * H), 0);
        std::vector<unsigned char> gotXY((size_t)(W * H), 0);
        std::vector<unsigned char> refXY((size_t)(W * H), 0);

        SeparableFilterX<1>(img1.data(), gotX.data(), W, H, W, gk.kernel, gk.width, gk.divisor);
        RefSeparableX(img1.data(), refX.data(), W, H, W, gk.kernel, gk.width, gk.divisor, 1);
        if (gotX != refX) {
            fprintf(stderr, "FAIL: SeparableFilterX<1> mismatch at sigma=%.3f\n", sigma);
            return false;
        }

        SeparableFilterY<1>(gotX.data(), gotXY.data(), W, H, W, gk.kernel, gk.width, gk.divisor);
        RefSeparableY(refX.data(), refXY.data(), W, H, W, gk.kernel, gk.width, gk.divisor, 1);
        if (gotXY != refXY) {
            fprintf(stderr, "FAIL: SeparableFilterY<1> mismatch at sigma=%.3f\n", sigma);
            return false;
        }

        // 2. SeparableGaussianBlurStride2 (both even and odd channels)
        for (int ch = 0; ch < 2; ++ch) {
            std::vector<unsigned char> got2 = img2;
            std::vector<unsigned char> tmp2 = img2;
            std::vector<unsigned char> ref2 = img2;
            SeparableGaussianBlurStride2(got2.data() + ch, W, H, W * 2, gk.kernel, gk.width, gk.divisor);
            RefSeparableX(img2.data() + ch, tmp2.data() + ch, W, H, W * 2, gk.kernel, gk.width, gk.divisor, 2);
            RefSeparableY(tmp2.data() + ch, ref2.data() + ch, W, H, W * 2, gk.kernel, gk.width, gk.divisor, 2);
            if (got2 != ref2) {
                fprintf(stderr, "FAIL: SeparableGaussianBlurStride2 ch=%d mismatch at sigma=%.3f\n", ch, sigma);
                return false;
            }
        }
    }

    printf("PASS: TestSeparableFilterParity (sigma=0.28..5.0 + sentinel, full [0..255] exact parity)\n");
    return true;
}

static size_t CountNonZeroPixels(const std::vector<unsigned char>& fb, int w, int h)
{
    size_t count = 0;
    for (int i = 0; i < w * h; ++i) {
        if (fb[i * 4] || fb[i * 4 + 1] || fb[i * 4 + 2]) ++count;
    }
    return count;
}

static bool TestSlaSeekCachedSubtitle(const char* pluginPath, const char* scriptPath)
{
    std::ifstream ifs(scriptPath, std::ios::binary);
    if (!ifs) {
        fprintf(stderr, "FAIL: cannot open script %s\n", scriptPath);
        return false;
    }
    std::string script((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());

    lib_t lib = lib_open(pluginPath);
    if (!lib) {
        fprintf(stderr, "FAIL: cannot load plugin %s\n", pluginPath);
        return false;
    }
    auto pDefault = (fn_renderer_default)lib_sym(lib, "csri_renderer_default");
    auto pOpenMem = (fn_open_mem)lib_sym(lib, "csri_open_mem");
    auto pClose = (fn_close)lib_sym(lib, "csri_close");
    auto pReqFmt = (fn_request_fmt)lib_sym(lib, "csri_request_fmt");
    auto pRender = (fn_render)lib_sym(lib, "csri_render");
    if (!pDefault || !pOpenMem || !pClose || !pReqFmt || !pRender) {
        fprintf(stderr, "FAIL: missing CSRI symbols\n");
        lib_close(lib);
        return false;
    }

    csri_rend* rend = pDefault();
    const int W = 640, H = 360;
    struct csri_fmt fmt = { CSRI_F_BGR_, (unsigned)W, (unsigned)H };

    auto renderAt = [&](csri_inst* inst, double t) {
        std::vector<unsigned char> fb((size_t)(W * H * 4), 0);
        struct csri_frame fr;
        memset(&fr, 0, sizeof(fr));
        fr.pixfmt = CSRI_F_BGR_;
        fr.planes[0] = fb.data();
        fr.strides[0] = W * 4;
        pRender(inst, &fr, t);
        return fb;
    };

    // Instance 1: render seg 0 (t=0.5s), then seek >= 2 segments to seg 2 (t=5.0s),
    // then seek >= 2 segments to seg 4 (t=9.0s), then seek back >= 2 segments to seg 0 (t=0.5s).
    csri_inst* seekInst = pOpenMem(rend, script.data(), script.size(), nullptr);
    if (!seekInst || pReqFmt(seekInst, &fmt) != 0) {
        fprintf(stderr, "FAIL: csri_open_mem / request_fmt failed\n");
        lib_close(lib);
        return false;
    }
    auto f_05_initial = renderAt(seekInst, 0.5);
    auto f_50_seek = renderAt(seekInst, 5.0);
    auto f_90_seek = renderAt(seekInst, 9.0);
    auto f_05_back = renderAt(seekInst, 0.5);
    pClose(seekInst);

    // Fresh instances rendering t=5.0s and t=9.0s directly without prior seek.
    csri_inst* fresh50 = pOpenMem(rend, script.data(), script.size(), nullptr);
    pReqFmt(fresh50, &fmt);
    auto f_50_fresh = renderAt(fresh50, 5.0);
    pClose(fresh50);

    csri_inst* fresh90 = pOpenMem(rend, script.data(), script.size(), nullptr);
    pReqFmt(fresh90, &fmt);
    auto f_90_fresh = renderAt(fresh90, 9.0);
    pClose(fresh90);

    lib_close(lib);

    const size_t px05 = CountNonZeroPixels(f_05_initial, W, H);
    const size_t px50 = CountNonZeroPixels(f_50_seek, W, H);
    const size_t px90 = CountNonZeroPixels(f_90_seek, W, H);

    if (px05 == 0 || px50 == 0 || px90 == 0) {
        fprintf(stderr, "FAIL: vanished subtitle on SLA seek (px05=%zu px50=%zu px90=%zu)\n",
                px05, px50, px90);
        return false;
    }
    if (f_50_seek != f_50_fresh) {
        fprintf(stderr, "FAIL: >=2-segment seek frame at t=5.0s differs from fresh render!\n");
        return false;
    }
    if (f_90_seek != f_90_fresh) {
        fprintf(stderr, "FAIL: >=2-segment seek frame at t=9.0s differs from fresh render!\n");
        return false;
    }
    if (f_05_back != f_05_initial) {
        fprintf(stderr, "FAIL: backward seek frame at t=0.5s differs from initial render!\n");
        return false;
    }
    if (f_50_seek == f_90_seek) {
        fprintf(stderr, "FAIL: test script did not move SLA subtitle between t=5.0s and t=9.0s\n");
        return false;
    }

    printf("PASS: TestSlaSeekCachedSubtitle (px05=%zu px50=%zu px90=%zu, bit-exact across >=2-segment seeks)\n",
           px05, px50, px90);
    return true;
}

int main(int argc, char** argv)
{
    if (!TestSeparableFilterParity())
        return 1;
    if (argc >= 3) {
        if (!TestSlaSeekCachedSubtitle(argv[1], argv[2]))
            return 1;
    }
    return 0;
}
