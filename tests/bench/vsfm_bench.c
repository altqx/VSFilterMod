/*
 * vsfm_bench: cross-platform CSRI benchmark and golden SHA-256 verifier.
 *
 * Usage:
 *   vsfm_bench <plugin.{so,dll,dylib}> <script.ass> <w> <h> <start_sec> <fps>
 *              <nframes> <bgr_|bgra> <file|mem> [hash_stride]
 *
 * Loads the CSRI plugin dynamically, opens the subtitle script, renders
 * nframes frames, hashes sampled frames with SHA-256 (outside the render
 * timer), and prints one JSON object to stdout with open_ms, render stats,
 * peak_rss_mib, changed_pixels, and frame_sha256.
 */

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
typedef HMODULE lib_handle;
static lib_handle lib_open(const char *path)
{
    wchar_t wpath[2048];
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, 2048)) return NULL;
    return LoadLibraryW(wpath);
}
static void *lib_sym(lib_handle h, const char *name) { return (void *)GetProcAddress(h, name); }
static void lib_close(lib_handle h) { if (h) FreeLibrary(h); }
static double now_ms(void)
{
    static LARGE_INTEGER freq;
    LARGE_INTEGER t;
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * 1000.0 / (double)freq.QuadPart;
}
static double peak_rss_mib(void)
{
    PROCESS_MEMORY_COUNTERS pmc;
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc)))
        return (double)pmc.PeakWorkingSetSize / (1024.0 * 1024.0);
    return 0.0;
}
#else
#include <dlfcn.h>
#include <sys/resource.h>
#include <time.h>
typedef void *lib_handle;
static lib_handle lib_open(const char *path) { return dlopen(path, RTLD_NOW); }
static void *lib_sym(lib_handle h, const char *name) { return dlsym(h, name); }
static void lib_close(lib_handle h) { if (h) dlclose(h); }
static double now_ms(void)
{
    struct timespec ts;
#if defined(CLOCK_MONOTONIC_RAW)
    clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
#else
    clock_gettime(CLOCK_MONOTONIC, &ts);
#endif
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}
static double peak_rss_mib(void)
{
    struct rusage ru;
    if (getrusage(RUSAGE_SELF, &ru) != 0) return 0.0;
#if defined(__APPLE__)
    return (double)ru.ru_maxrss / (1024.0 * 1024.0);
#else
    return (double)ru.ru_maxrss / 1024.0;
#endif
}
#endif

/* Minimal public-domain SHA-256 */
typedef struct {
    uint32_t state[8];
    uint64_t bitlen;
    uint8_t data[64];
    size_t datalen;
} sha256_ctx;

static const uint32_t k_sha256[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};

static inline uint32_t rotr32(uint32_t x, unsigned n) { return (x >> n) | (x << (32 - n)); }

static void sha256_transform(sha256_ctx *ctx, const uint8_t block[64])
{
    uint32_t m[64];
    for (int i = 0; i < 16; i++) {
        m[i] = ((uint32_t)block[i * 4] << 24) | ((uint32_t)block[i * 4 + 1] << 16)
             | ((uint32_t)block[i * 4 + 2] << 8) | (uint32_t)block[i * 4 + 3];
    }
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = rotr32(m[i - 15], 7) ^ rotr32(m[i - 15], 18) ^ (m[i - 15] >> 3);
        uint32_t s1 = rotr32(m[i - 2], 17) ^ rotr32(m[i - 2], 19) ^ (m[i - 2] >> 10);
        m[i] = m[i - 16] + s0 + m[i - 7] + s1;
    }
    uint32_t a = ctx->state[0], b = ctx->state[1], c = ctx->state[2], d = ctx->state[3];
    uint32_t e = ctx->state[4], f = ctx->state[5], g = ctx->state[6], h = ctx->state[7];
    for (int i = 0; i < 64; i++) {
        uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t t1 = h + S1 + ch + k_sha256[i] + m[i];
        uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = S0 + maj;
        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    ctx->state[0] += a; ctx->state[1] += b; ctx->state[2] += c; ctx->state[3] += d;
    ctx->state[4] += e; ctx->state[5] += f; ctx->state[6] += g; ctx->state[7] += h;
}

static void sha256_init(sha256_ctx *ctx)
{
    ctx->datalen = 0;
    ctx->bitlen = 0;
    ctx->state[0] = 0x6a09e667; ctx->state[1] = 0xbb67ae85;
    ctx->state[2] = 0x3c6ef372; ctx->state[3] = 0xa54ff53a;
    ctx->state[4] = 0x510e527f; ctx->state[5] = 0x9b05688c;
    ctx->state[6] = 0x1f83d9ab; ctx->state[7] = 0x5be0cd19;
}

static void sha256_update(sha256_ctx *ctx, const uint8_t *data, size_t len)
{
    for (size_t i = 0; i < len; ) {
        if (ctx->datalen == 0 && len - i >= 64) {
            sha256_transform(ctx, data + i);
            ctx->bitlen += 512;
            i += 64;
        } else {
            size_t take = 64 - ctx->datalen;
            if (take > len - i) take = len - i;
            memcpy(ctx->data + ctx->datalen, data + i, take);
            ctx->datalen += take;
            i += take;
            if (ctx->datalen == 64) {
                sha256_transform(ctx, ctx->data);
                ctx->bitlen += 512;
                ctx->datalen = 0;
            }
        }
    }
}

static void sha256_final(sha256_ctx *ctx, uint8_t hash[32])
{
    uint64_t total_bits = ctx->bitlen + (uint64_t)ctx->datalen * 8;
    ctx->data[ctx->datalen++] = 0x80;
    if (ctx->datalen > 56) {
        while (ctx->datalen < 64) ctx->data[ctx->datalen++] = 0;
        sha256_transform(ctx, ctx->data);
        ctx->datalen = 0;
    }
    while (ctx->datalen < 56) ctx->data[ctx->datalen++] = 0;
    for (int i = 0; i < 8; i++)
        ctx->data[63 - i] = (uint8_t)(total_bits >> (i * 8));
    sha256_transform(ctx, ctx->data);
    for (int i = 0; i < 8; i++) {
        hash[i * 4 + 0] = (uint8_t)(ctx->state[i] >> 24);
        hash[i * 4 + 1] = (uint8_t)(ctx->state[i] >> 16);
        hash[i * 4 + 2] = (uint8_t)(ctx->state[i] >> 8);
        hash[i * 4 + 3] = (uint8_t)(ctx->state[i]);
    }
}

enum { CSRI_F_BGRA = 2, CSRI_F_BGR_ = 0x102 };
struct csri_fmt { int pixfmt; unsigned width, height; };
struct csri_frame { int pixfmt; unsigned char *planes[4]; ptrdiff_t strides[4]; };

typedef void *(*renderer_default_fn)(void);
typedef void *(*open_file_fn)(void *, const char *, void *);
typedef void *(*open_mem_fn)(void *, const void *, size_t, void *);
typedef int (*request_fmt_fn)(void *, const struct csri_fmt *);
typedef void (*render_fn)(void *, struct csri_frame *, double);
typedef void (*close_fn)(void *);

static int cmp_double(const void *a, const void *b)
{
    double da = *(const double *)a, db = *(const double *)b;
    return (da > db) - (da < db);
}

int main(int argc, char **argv)
{
    if (argc < 10) {
        fprintf(stderr, "usage: vsfm_bench <plugin> <script> <w> <h> <start_s> <fps> <nframes> <bgr_|bgra> <file|mem> [hash_stride]\n");
        return 2;
    }
    const char *plugin_path = argv[1];
    const char *script_path = argv[2];
    unsigned w = (unsigned)atoi(argv[3]);
    unsigned h = (unsigned)atoi(argv[4]);
    double start_s = atof(argv[5]);
    double fps = atof(argv[6]);
    int nframes = atoi(argv[7]);
    int pixfmt = strcmp(argv[8], "bgra") == 0 ? CSRI_F_BGRA : CSRI_F_BGR_;
    int use_mem = strcmp(argv[9], "mem") == 0;
    int hash_stride = argc > 10 ? atoi(argv[10]) : 1;
    if (hash_stride < 1) hash_stride = 1;
    if (!w || !h || nframes <= 0 || fps <= 0.0) return 2;

    lib_handle dll = lib_open(plugin_path);
    if (!dll) { fprintf(stderr, "cannot load %s\n", plugin_path); return 3; }

    renderer_default_fn rdef = (renderer_default_fn)lib_sym(dll, "csri_renderer_default");
    open_file_fn openf = (open_file_fn)lib_sym(dll, "csri_open_file");
    open_mem_fn openm = (open_mem_fn)lib_sym(dll, "csri_open_mem");
    request_fmt_fn reqfmt = (request_fmt_fn)lib_sym(dll, "csri_request_fmt");
    render_fn render = (render_fn)lib_sym(dll, "csri_render");
    close_fn closei = (close_fn)lib_sym(dll, "csri_close");
    if (!rdef || !openf || !openm || !reqfmt || !render || !closei) {
        fprintf(stderr, "missing CSRI entry points\n");
        return 3;
    }

    char *mem_buf = NULL;
    size_t mem_len = 0;
    if (use_mem) {
        FILE *f = fopen(script_path, "rb");
        if (!f) { fprintf(stderr, "cannot read %s\n", script_path); return 4; }
        fseek(f, 0, SEEK_END);
        long n = ftell(f);
        fseek(f, 0, SEEK_SET);
        mem_buf = (char *)malloc((size_t)n + 1);
        mem_len = fread(mem_buf, 1, (size_t)n, f);
        fclose(f);
    }

    void *rend = rdef();
    double t0 = now_ms();
    void *inst = use_mem ? openm(rend, mem_buf, mem_len, NULL) : openf(rend, script_path, NULL);
    double open_ms = now_ms() - t0;
    free(mem_buf);
    if (!inst) { fprintf(stderr, "open failed for %s\n", script_path); return 4; }

    struct csri_fmt fmt = { pixfmt, w, h };
    if (reqfmt(inst, &fmt) != 0) {
        fprintf(stderr, "format refused\n");
        closei(inst);
        return 5;
    }

    size_t npixels = (size_t)w * h;
    size_t nbytes = npixels * 4;
    uint32_t *px = (uint32_t *)malloc(nbytes);
    uint32_t *bg = (uint32_t *)malloc(nbytes);
    double *times = (double *)malloc((size_t)nframes * sizeof(double));
    if (!px || !bg || !times) return 6;

    uint32_t bg_val = (pixfmt == CSRI_F_BGRA) ? 0x00202020u : 0x00202020u;
    for (size_t i = 0; i < npixels; i++) bg[i] = bg_val;

    struct csri_frame fr;
    memset(&fr, 0, sizeof(fr));
    fr.pixfmt = pixfmt;
    fr.planes[0] = (unsigned char *)px;
    fr.strides[0] = (ptrdiff_t)w * 4;

    sha256_ctx sha;
    sha256_init(&sha);
    uint64_t changed_total = 0;
    double render_total_ms = 0.0;

    for (int i = 0; i < nframes; i++) {
        memcpy(px, bg, nbytes);
        double pts = start_s + (double)i / fps;
        double ft0 = now_ms();
        render(inst, &fr, pts);
        double dt = now_ms() - ft0;
        times[i] = dt;
        render_total_ms += dt;

        if (i % hash_stride == 0) {
            sha256_update(&sha, (const uint8_t *)px, nbytes);
            for (size_t p = 0; p < npixels; p++) {
                if (px[p] != bg_val) changed_total++;
            }
        }
    }

    closei(inst);

    uint8_t digest[32];
    sha256_final(&sha, digest);
    char hex[65];
    for (int i = 0; i < 32; i++) sprintf(hex + i * 2, "%02x", digest[i]);
    hex[64] = '\0';

    qsort(times, (size_t)nframes, sizeof(double), cmp_double);
    double mean_ms = render_total_ms / nframes;
    double median_ms = times[nframes / 2];
    int p95_idx = (int)((nframes - 1) * 0.95);
    double p95_ms = times[p95_idx];
    double rss_mib = peak_rss_mib();

    printf("{\"open_ms\":%.3f,\"render_total_ms\":%.3f,\"render_mean_ms\":%.3f,"
           "\"render_median_ms\":%.3f,\"render_p95_ms\":%.3f,\"peak_rss_mib\":%.2f,"
           "\"changed_pixels\":%llu,\"frame_sha256\":\"%s\"}\n",
           open_ms, render_total_ms, mean_ms, median_ms, p95_ms, rss_mib,
           (unsigned long long)changed_total, hex);

    free(times);
    free(bg);
    free(px);
    lib_close(dll);
    return 0;
}
