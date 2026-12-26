# Changelog

**English** | [简体中文](CHANGELOG.zh-CN.md)

## 1.4.0-hikari.3

### Linux ABI compatibility

- Replaced `std::condition_variable` in `CRenderedTextSubtitle::RenderPool`
  with POSIX `pthread_mutex_t`/`pthread_cond_t` on non-Windows targets so Linux
  `vsfiltermod.so` no longer requires `GLIBCXX_3.4.30` and remains compatible
  with `GLIBCXX_3.4.29` (AlmaLinux 9 / RHEL 9 floor).

## 1.4.0-hikari.2

Brings back the Windows DirectShow filter on the cross-platform FreeType core,
adds a bit-exact speed and memory pass, and fixes downstream media-type
negotiation in DirectShow players.

### DirectShow filter (Windows)

- Rebuilt `DirectVobSub` and `DirectVobSub (auto-loading version)` on the
  cross-platform FreeType core with zero MFC dependencies
  ([#6](https://github.com/altqx/VSFilterMod/pull/6),
  [altqx/hikari#2348](https://github.com/altqx/hikari/issues/2348)).
- Added `NV12`/`P010`/`P016` conversion to `YUY2`, `RGB32`, `RGB24`, `YV12`,
  `I420`, and `IYUV` when downstream renderers reject pass-through while
  preserving zero-copy pass-through first
  ([#8](https://github.com/altqx/VSFilterMod/pull/8)); verified in MPC-HC 2.8.7
  and MPC-BE 1.9.3 on Windows 11 x64 with both external `.ass` and embedded MKV
  subtitles.

### Speed and memory

- Bounded 128-entry strong LRU font face cache, per-face glyph index and 26.6
  outline/metrics caches, and single-open face reuse across words and paths
  ([#7](https://github.com/altqx/VSFilterMod/pull/7),
  [altqx/hikari#2528](https://github.com/altqx/hikari/issues/2528)).
- `O(N log M)` segment indexing, `O(1)` map unlinking, cursor-based subtitle
  scanning, tight-bbox `CClipper` alpha masks, immediate animated subtitle
  reclamation, SSE2 separable blur/box-blur and `pixmix`/`pixmix2` kernels, and
  a deterministic per-renderer worker pool with bit-exact rendering parity.

## 1.4.0-hikari.1

The altqx fork for HikariSub: cgyihai's cross-platform 1.4.0 with the fixes
the old Windows-only fork carried, VobSub back, and a few CSRI extensions.

### Not included: the DirectShow filter

This release has no DirectShow filter. Players that load VSFilterMod as a
DirectShow filter (MPC-HC, MPC-BE, PotPlayer) should keep
[r5.3.1-hikari.2](https://github.com/altqx/VSFilterMod/releases/tag/r5.3.1-hikari.2)
until it returns ([altqx/hikari#2348](https://github.com/altqx/hikari/issues/2348)).

### Rendering

- `\$img` offsets after a path with backslashes are read (Masaiki#3).
- `\$img` finds images attached in `[Graphics]` by file name, whatever the
  path and case (Masaiki#4); relative paths resolve against the script's
  folder on POSIX too.
- `\1img` offsets near 2^31 no longer hang the renderer.
- Pictures loaded by `\$img` are freed with their subtitle.

### CSRI

- `CSRI_F_BGRA` frames get straight alpha laid over what the frame holds,
  instead of the inverted alpha VSFilter draws with.
- HikariSub extensions, looked up by name so other hosts are unaffected:
  `vsfm_hikari_abi`, `vsfm_render_native` (native surface plus the drawn
  rectangle, time in whole milliseconds) and `vsfm_add_memory_font`
  (the same font bytes are registered once).

### VobSub

- `VobSub` is back on every platform for AviSynth+ and VapourSynth, with
  track, delay, forced, colors, palette, position, scale, alpha and
  alignment options (Masaiki#6). The `.idx`/`.sub` reader is bounds-checked.

### Tests

- `render-consistency` also checks HikariSub's legacy-capture scripts, so
  Linux, Windows and macOS stay byte-identical on them.
- `csri-cases` runs the CSRI render cases on every platform.

## 1.4.0

### CSRI

- New: the plugin exports `csri_typesub_tags_json()`, a self-description of
  the extension tags this renderer understands (`\1img`..`\4img`, the
  `\1vc`/`\1va` gradient colors and alphas, `\jitter`, `\distort`,
  `\mover`/`\moves3`/`\moves4`/`\movevc`, the `
nd` family, `\z`,
  `\frs`, `\fsc`) as a static UTF-8 JSON document. Editors (TypeSub) look
  the symbol up after loading the plugin and merge the table into
  autocompletion, so adding a tag here no longer requires an editor release.
  The symbol is optional: hosts that do not know it are unaffected.

### Fixes

- The VFR timecode reader parsed the fps column with the C locale's `%f`:
  on systems whose locale uses a comma decimal separator the values misread
  and frame timing drifted. Parsing is locale-independent now.
- `csri_open_file`/`csri_open_mem` share one instance-setup path; remaining
  POSIX portability and build documentation work.

## 1.3.0

### VapourSynth

- New: the plugin is also a VapourSynth plugin, `vsfm.TextSubMod(clip, file,
  charset, fps, vfr, accurate)`, with the identifier, namespace and arguments
  of upstream's, written against API 4 (VapourSynth R55 and later).
- YUV420P8 and RGB24 render exactly as upstream's filter did. 9- to 16-bit
  YUV 4:2:0 and 4:2:2, YUV422P8, Gray and high-bit-depth RGB are blended with
  the same arithmetic at the clip's own precision, instead of upstream's
  split into two 8-bit halves; `accurate=` is accepted and has no effect.
- CI loads it into VapourSynth on Linux, macOS and Windows and checks the
  output against one `tests/vsplugin/expected.txt`.
- The AviSynth+ and VapourSynth entry points share one render path
  (`src/vsfilter/sub_source.cpp`); AviSynth output is unchanged.

### Fixes

- A glyph stretched to hundreds of thousands of pixels (`\fscy10000000`,
  or a style's ScaleY) could take minutes and gigabytes to outline. Shapes
  wider or taller than 131,072 pixels are no longer drawn (the limit was
  2^20), and widening an outline is capped at a cost about 45 times that of
  a full-frame 1080p glyph with `\bord100`. Found by the fuzzer.
- A header line with no value -- `YCbCr Matrix:`, `Collisions:`,
  `ScaledBorderAndShadow:` -- threw an exception out of the parser and
  crashed Aegisub (upstream does the same). The field keeps its default.
- A `\clip` / `\iclip` line reaching the bottom row of the frame read one
  row past the end of the clip mask (a heap over-read; upstream's bug, found
  by the fuzzer under AddressSanitizer). Upstream's one-row offset of the
  mask is kept, so clipped lines look as before; at the bottom edge the last
  row is used.
- No C++ exception can escape into a host any more: the CSRI, AviSynth and
  VapourSynth entry points catch them, and a format reader that throws fails
  like one that finds a syntax error.
- `tests/regressions/`: scripts that once crashed or hung, each rendered by
  a test of its own and used as fuzzer seeds.
- `fuzz_render` reports inputs that take 5 s or more by iteration number, and
  `VSFM_FUZZ_DUMP=N` saves iteration N's input.

## 1.2.0

### Identical output on every platform

Given the same fonts, Windows, Linux and macOS — on x86 and ARM, 32- and
64-bit — now render every subtitle to the same pixels. CI checks this on
every platform on every change.

- No FMA contraction (`-ffp-contract=off`): ARM builds rounded `a * b + c`
  differently from x86 and moved animated lines by a fraction of a pixel.
- One glyph-transform path instead of an SSE and a C one that disagreed under
  `\distort` and drew `\rnd` jitter in a different order. Upstream's
  approximate reciprocal (RCPPS), which differs between Intel and AMD CPUs, is
  reproduced bit for bit as Intel computes it.
- One set of blend routines instead of SSE2 and C copies that had drifted
  apart (`\1vc` gradients, `\kf` colour switching under clips).
- `sin`, `cos`, `exp`, `log` and `pow` are computed by built-in, bit-exact
  implementations instead of each platform's C library.
- `\c&H80FF00FF&` and other out-of-range values parse as on Windows (32-bit
  `long`) everywhere; numbers are read with `.` as the decimal point whatever
  the host application's locale.
- Signed integer overflow on extreme values wraps, as it did upstream, instead
  of being undefined.
- Out-of-range float-to-integer conversion of font sizes follows x86.

### Fonts

- `[Fonts]` attachments are found by every name GDI would find them by: the
  Windows family name, the typographic family, the full name, localized names
  in every language, and GBK/Big5/Shift-JIS-encoded names in older CJK fonts.
- Several attached faces of one family: the one matching the requested weight
  and slant is used (previously the last attached won).
- Named instances of attached variable fonts are listed as GDI lists them.
- Glyph fallback tries attached fonts before the platform's own fallback.
- New: a shared font folder — `vsfmrender --fontdir DIR`, or the
  `VSFM_FONT_DIRS` environment variable for Aegisub and AviSynth.
- New: font diagnostics — `vsfmrender --font-report`, `--strict-fonts`, and
  `VSFM_FONT_LOG=1`.

### Fixes

- A malformed SubViewer-style line could hang the parser (and Aegisub) in an
  infinite loop.
- A Scroll effect fell through into the moving-vector-clip code (an upstream
  VSFilterMod bug).
- Reads of an uninitialized rasterizer flag; undefined shifts of negative
  values.
- vsfmrender confirms identical frames by comparing pixels, not only a hash.

### Builds

- New platforms: Windows x86 (32-bit) and Windows ARM64; macOS universal
  (arm64 + x86_64).
- macOS builds are self-contained (FreeType and libpng linked in) and run on
  macOS 11+ (Apple Silicon) and 10.15+ (Intel). Linux builds link FreeType and
  libpng in privately too and run on glibc 2.35+ (Ubuntu 22.04 and later).
- Every platform uses the same pinned FreeType.
- sse2neon is no longer used.
- `vsfmrender --version`; Windows binaries carry version information.
- Release archives come with a `SHA256SUMS` file.

### Testing

- `tests/consistency`: text and drawing fixtures covering the mod tags,
  rendered with bundled fonts and compared pixel for pixel against a single
  `expected.txt` on every platform.
- Generated test fonts for font lookup (`tests/consistency/fonts`).
- AddressSanitizer / UndefinedBehaviorSanitizer CI job and a fuzzer for the
  script parser and renderer (`tests/fuzz_render.cpp`).
