/*
 * csri_render: render one frame of a subtitle script through a CSRI DLL
 * (VSFilterMod.dll) and write it as a binary PPM.
 *
 *   csri_render <renderer.dll> <script> <width> <height> <time-seconds> <out.ppm>
 *               [background RRGGBB] [file|mem] [bgr_|bgra|native [background alpha]]
 *
 * The frame starts as the background colour and alpha; the renderer draws on
 * it in CSRI_F_BGR_ ("RGB32") or CSRI_F_BGRA. The colour goes to out.ppm and
 * the fourth byte of every pixel (alpha, or BGR_'s padding) to out.ppm with
 * ".alpha.pgm" in place of ".ppm". The program prints how many pixels differ
 * from the background and their bounding box, so a test can assert on them
 * without an image library. "native" draws through vsfm_render_native on a
 * cleared native surface and lays that over the frame as CSRI_F_BGRA does.
 * Exit status: 0 rendered, 2 bad usage, 3 DLL or entry points missing,
 * 4 open failed, 5 format refused, 6 vsfm_render_native drew outside the
 * bbox it returned or failed.
 */

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
typedef HMODULE lib_handle;
static lib_handle lib_open(const char *path)
{
    wchar_t wpath[1024];
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, 1024)) return 0;
    return LoadLibraryW(wpath);
}
static void *lib_sym(lib_handle h, const char *name) { return (void *)GetProcAddress(h, name); }
#else
#include <dlfcn.h>
typedef void *lib_handle;
static lib_handle lib_open(const char *path) { return dlopen(path, RTLD_NOW); }
static void *lib_sym(lib_handle h, const char *name) { return dlsym(h, name); }
#endif

enum { CSRI_F_BGRA = 2, CSRI_F_BGR_ = 0x102 };
struct csri_fmt { int pixfmt; unsigned width, height; };
struct csri_frame { int pixfmt; unsigned char *planes[4]; ptrdiff_t strides[4]; };

typedef void *(*renderer_default_fn)(void);
typedef void *(*open_file_fn)(void *, const char *, void *);
typedef void *(*open_mem_fn)(void *, const void *, size_t, void *);
typedef int (*request_fmt_fn)(void *, const struct csri_fmt *);
typedef void (*render_fn)(void *, struct csri_frame *, double);
typedef void (*close_fn)(void *);
typedef int (*hikari_abi_fn)(void);
typedef int (*render_native_fn)(void *, unsigned char *, ptrdiff_t, long long, int *);

/* CSRI_F_BGRA's straight-alpha blend of the native surface over a frame. */
static void lay_native_over(const unsigned char *s, unsigned char *d, size_t pixels)
{
    for (size_t i = 0; i < pixels; i++, s += 4, d += 4) {
        unsigned through = s[3];
        if (through == 255 && !s[0] && !s[1] && !s[2]) continue;
        unsigned below = (d[3] * through + 127) / 255;
        unsigned alpha = (255 - through) + below;
        if (!alpha) continue;
        for (int c = 0; c < 3; c++) {
            unsigned v = (s[c] * 255u + d[c] * below + alpha / 2) / alpha;
            d[c] = (unsigned char)(v > 255 ? 255 : v);
        }
        d[3] = (unsigned char)alpha;
    }
}

int main(int argc, char **argv)
{
    if (argc < 7) {
        printf("usage: csri_render <dll> <script> <w> <h> <time> <out.ppm> [bg RRGGBB] [file|mem] [bgr_|bgra [bg alpha]]\n");
        return 2;
    }
    lib_handle dll = lib_open(argv[1]);
    if (!dll) { printf("cannot load %s\n", argv[1]); return 3; }
    renderer_default_fn rdef = (renderer_default_fn)lib_sym(dll, "csri_renderer_default");
    open_file_fn openf = (open_file_fn)lib_sym(dll, "csri_open_file");
    open_mem_fn openm = (open_mem_fn)lib_sym(dll, "csri_open_mem");
    request_fmt_fn reqfmt = (request_fmt_fn)lib_sym(dll, "csri_request_fmt");
    render_fn render = (render_fn)lib_sym(dll, "csri_render");
    close_fn closei = (close_fn)lib_sym(dll, "csri_close");
    if (!rdef || !openf || !openm || !reqfmt || !render || !closei) { printf("missing CSRI entry points\n"); return 3; }

    unsigned w = (unsigned)atoi(argv[3]), h = (unsigned)atoi(argv[4]);
    double t = atof(argv[5]);
    unsigned long bg = argc > 7 ? (unsigned long)strtol(argv[7], 0, 16) : 0x202020;
    int use_mem = argc > 8 && !strcmp(argv[8], "mem");
    int native = argc > 9 && !strcmp(argv[9], "native");
    int pixfmt = argc > 9 && (native || !strcmp(argv[9], "bgra")) ? CSRI_F_BGRA : CSRI_F_BGR_;
    unsigned char bga = argc > 10 ? (unsigned char)strtol(argv[10], 0, 16) : 0;
    if (!w || !h) return 2;

    void *rend = rdef();
    void *inst = 0;
    if (use_mem) {
        FILE *f = fopen(argv[2], "rb");
        if (!f) { printf("cannot read %s\n", argv[2]); return 4; }
        fseek(f, 0, SEEK_END);
        long n = ftell(f);
        fseek(f, 0, SEEK_SET);
        char *buf = (char *)malloc((size_t)n + 1);
        fread(buf, 1, (size_t)n, f);
        fclose(f);
        inst = openm(rend, buf, (size_t)n, 0);
        free(buf);
    } else {
        inst = openf(rend, argv[2], 0);
    }
    if (!inst) { printf("open failed\n"); return 4; }

    struct csri_fmt fmt = { pixfmt, w, h };
    if (reqfmt(inst, &fmt)) { printf("format refused\n"); closei(inst); return 5; }

    unsigned char *px = (unsigned char *)malloc((size_t)w * h * 4);
    unsigned char bb = bg & 0xff, bgc = (bg >> 8) & 0xff, br = (bg >> 16) & 0xff;
    for (size_t i = 0; i < (size_t)w * h; i++) {
        px[i * 4 + 0] = bb; px[i * 4 + 1] = bgc; px[i * 4 + 2] = br; px[i * 4 + 3] = bga;
    }
    struct csri_frame fr;
    fr.pixfmt = pixfmt;
    fr.planes[0] = px; fr.planes[1] = fr.planes[2] = fr.planes[3] = 0;
    fr.strides[0] = (ptrdiff_t)w * 4; fr.strides[1] = fr.strides[2] = fr.strides[3] = 0;
    if (native) {
        hikari_abi_fn abi = (hikari_abi_fn)lib_sym(dll, "vsfm_hikari_abi");
        render_native_fn render_native = (render_native_fn)lib_sym(dll, "vsfm_render_native");
        if (!abi || !render_native || abi() < 1) { printf("missing Hikari entry points\n"); closei(inst); return 3; }
        unsigned char *surface = (unsigned char *)malloc((size_t)w * h * 4);
        for (size_t i = 0; i < (size_t)w * h; i++) {
            surface[i * 4] = surface[i * 4 + 1] = surface[i * 4 + 2] = 0; surface[i * 4 + 3] = 255;
        }
        int box[4];
        if (render_native(inst, surface, (ptrdiff_t)w * 4, (long long)(t * 1000 + 0.5), box)) { printf("vsfm_render_native failed\n"); closei(inst); return 6; }
        long outside = 0;
        for (unsigned y = 0; y < h; y++)
            for (unsigned x = 0; x < w; x++) {
                const unsigned char *p = surface + ((size_t)y * w + x) * 4;
                int drawn = p[0] || p[1] || p[2] || p[3] != 255;
                if (drawn && ((int)x < box[0] || (int)x >= box[2] || (int)y < box[1] || (int)y >= box[3])) outside++;
            }
        printf("native bbox=%d,%d-%d,%d outside=%ld\n", box[0], box[1], box[2], box[3], outside);
        if (outside) { closei(inst); return 6; }
        lay_native_over(surface, px, (size_t)w * h);
        free(surface);
    } else {
        render(inst, &fr, t);
    }
    closei(inst);

    /* CSRI frames are top-down. */
    long changed = 0;
    unsigned x0 = w, y0 = h, x1 = 0, y1 = 0;
    unsigned char *rgb = (unsigned char *)malloc((size_t)w * h * 3);
    for (unsigned y = 0; y < h; y++)
        for (unsigned x = 0; x < w; x++) {
            unsigned char *p = px + ((size_t)y * w + x) * 4;
            unsigned char *o = rgb + ((size_t)y * w + x) * 3;
            o[0] = p[2]; o[1] = p[1]; o[2] = p[0];
            if (p[0] != bb || p[1] != bgc || p[2] != br || (pixfmt == CSRI_F_BGRA && p[3] != bga)) {
                changed++;
                if (x < x0) x0 = x;
                if (y < y0) y0 = y;
                if (x > x1) x1 = x;
                if (y > y1) y1 = y;
            }
        }
    FILE *out = fopen(argv[6], "wb");
    if (!out) { printf("cannot write %s\n", argv[6]); return 4; }
    fprintf(out, "P6\n%u %u\n255\n", w, h);
    fwrite(rgb, 1, (size_t)w * h * 3, out);
    fclose(out);

    /* The fourth bytes, as a greyscale image beside the colour. */
    size_t n = strlen(argv[6]);
    char *apath = (char *)malloc(n + 16);
    size_t stem = n > 4 && !strcmp(argv[6] + n - 4, ".ppm") ? n - 4 : n;
    for (size_t i = 0; i < stem; i++) apath[i] = argv[6][i];
    const char *suffix = ".alpha.pgm";
    for (size_t i = 0; i <= 10; i++) apath[stem + i] = suffix[i];
    for (size_t i = 0; i < (size_t)w * h; i++) rgb[i] = px[i * 4 + 3];
    out = fopen(apath, "wb");
    if (!out) { printf("cannot write %s\n", apath); return 4; }
    fprintf(out, "P5\n%u %u\n255\n", w, h);
    fwrite(rgb, 1, (size_t)w * h, out);
    fclose(out);
    free(apath);
    free(rgb);
    free(px);
    if (changed)
        printf("changed=%ld bbox=%u,%u-%u,%u\n", changed, x0, y0, x1, y1);
    else
        printf("changed=0\n");
    return 0;
}
