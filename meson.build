project('vsfiltermod', 'c', 'cpp',
    version : '1.4.0-hikari.5',
    license : 'GPL-2.0-or-later',
    meson_version : '>=0.59.0',
    default_options : [
        'cpp_std=c++17',
        'c_std=c11',
        'buildtype=release',
        'b_ndebug=if-release',
        'warning_level=1',
        # The CSRI loader resolves exactly eight symbols by name; everything
        # else stays private so nothing collides with the host application
        # (Aegisub already links libass, which has its own rasterizer).
        'cpp_visibility=hidden',
        'c_visibility=hidden',
    ])

cxx = meson.get_compiler('cpp')
host_system = host_machine.system()
host_cpu = host_machine.cpu_family()

# ---------------------------------------------------------------------------
# Compile flags
# ---------------------------------------------------------------------------

add_project_arguments('-D_VSMOD', language : ['c', 'cpp'])

dshow_opt = get_option('directshow')
if dshow_opt.enabled()
    if host_system != 'windows' or cxx.get_id() != 'msvc'
        error('directshow option requires Windows with MSVC')
    endif
    enable_dshow = true
elif dshow_opt.auto()
    enable_dshow = (host_system == 'windows' and cxx.get_id() == 'msvc')
else
    enable_dshow = false
endif

if host_system == 'windows'
    win_defs = ['-DUNICODE', '-D_UNICODE']
    if not enable_dshow
        win_defs += ['-DWIN32_LEAN_AND_MEAN', '-DNOMINMAX']
    endif
    add_project_arguments(win_defs, language : ['c', 'cpp'])
endif

if cxx.get_id() == 'msvc'
    add_project_arguments('/utf-8', '/wd4996', language : ['c', 'cpp'])
else
    add_project_arguments(
        '-Wno-unused-parameter',
        '-Wno-unused-variable',
        '-Wno-sign-compare',
        '-Wno-write-strings',
        '-fno-strict-aliasing',   # the rasterizer type-puns pixel buffers
        language : ['c', 'cpp'])
endif

# Output must not depend on the target CPU. GCC and Clang fuse a * b + c into
# a single FMA wherever the target has one -- every AArch64 core, so Apple
# Silicon and ARM Linux -- and an FMA rounds once where x86-64 rounds twice.
# That moves glyph points by a fraction of a pixel and changes the edges of
# animated (\move, \t, \org) lines. MSVC does not contract under its default
# /fp:precise; never build with /fp:fast or -ffast-math.
if cxx.get_id() != 'msvc'
    add_project_arguments(
        cxx.get_supported_arguments('-ffp-contract=off'),
        language : ['c', 'cpp'])
endif

# Integer arithmetic on values from a script (\fs99999999, PlayResX: -2147483648,
# timestamps of a million hours) can overflow. Upstream's x86 build simply
# wrapped; -fwrapv makes that the defined behaviour for GCC and Clang, so their
# optimizers cannot turn such input into different results on different
# compilers. (MSVC wraps without being asked.)
if cxx.get_id() != 'msvc'
    add_project_arguments(
        cxx.get_supported_arguments('-fwrapv'),
        language : ['c', 'cpp'])
endif

# 32-bit x86 must do float arithmetic in SSE registers, not on the x87 stack
# with its 80-bit intermediates, or glyph positions would differ from every
# other build. x86-64 always uses SSE.
if host_cpu == 'x86'
    if cxx.get_id() == 'msvc'
        add_project_arguments('/arch:SSE2', language : ['c', 'cpp'])
    else
        add_project_arguments('-msse2', '-mfpmath=sse', language : ['c', 'cpp'])
    endif
endif

# A CSRI plugin is dlopen'd by the host application, which will not have the
# compiler's runtime DLLs on its search path. Link them in statically so the
# plugin is a single file that can just be dropped into a csri directory.
# (MSVC is handled by b_vscrt; only the GCC-family Windows toolchains need
# this.)
if host_system == 'windows' and cxx.get_id() != 'msvc'
    add_project_link_arguments(
        '-static-libgcc', '-static-libstdc++',
        '-Wl,-Bstatic,--whole-archive', '-lwinpthread',
        '-Wl,--no-whole-archive,-Bdynamic',
        language : ['c', 'cpp'])
endif

# ---------------------------------------------------------------------------
# Dependencies
# ---------------------------------------------------------------------------

deps = []

deps += dependency('freetype2', version : '>=2.8', fallback : ['freetype2', 'freetype_dep'])
deps += dependency('libpng', version : '>=1.6', fallback : ['libpng', 'libpng_dep'])
deps += dependency('threads')

# Thai, Arabic, Devanagari ...: which form a letter takes and where its marks
# stand is in the font's tables. GDI has Uniscribe read them; here HarfBuzz.
harfbuzz_dep = dependency('harfbuzz', version : '>=3.0', required : get_option('harfbuzz'), fallback : ['harfbuzz', 'libharfbuzz_dep'])
if harfbuzz_dep.found()
    deps += harfbuzz_dep
    add_project_arguments('-DVSFM_HARFBUZZ', language : ['c', 'cpp'])
endif

font_backend = get_option('font_backend')
if font_backend == 'auto'
    if host_system == 'windows'
        font_backend = 'dwrite'
    elif host_system == 'darwin'
        font_backend = 'coretext'
    else
        font_backend = 'fontconfig'
    endif
endif

font_src = []

if font_backend == 'fontconfig'
    deps += dependency('fontconfig', version : '>=2.11')
    add_project_arguments('-DVSFM_FONT_FONTCONFIG', language : ['c', 'cpp'])
    font_src += files('src/font/font_provider_fontconfig.cpp')
elif font_backend == 'coretext'
    deps += dependency('appleframeworks', modules : ['CoreFoundation', 'CoreText'])
    add_project_arguments('-DVSFM_FONT_CORETEXT', language : ['c', 'cpp'])
    font_src += files('src/font/font_provider_coretext.cpp')
elif font_backend == 'dwrite'
    deps += cxx.find_library('dwrite')
    deps += cxx.find_library('ole32')
    add_project_arguments('-DVSFM_FONT_DWRITE', language : ['c', 'cpp'])
    font_src += files('src/font/font_provider_dwrite.cpp')
else
    error('unknown font_backend: ' + font_backend)
endif

# iconv backs the legacy code page conversions that SSA's charset field needs.
# glibc has it built in; macOS and musl need the separate library.
if host_system != 'windows'
    if not cxx.has_function('iconv_open', prefix : '#include <iconv.h>')
        deps += dependency('iconv')
    endif
endif

# ---------------------------------------------------------------------------
# Sources
# ---------------------------------------------------------------------------

vsfm_src = files(
    'src/compat/cstring_compat.cpp',
    'src/compat/text_compat.cpp',
    'src/compat/cpu_compat.cpp',
    'src/compat/det_float.cpp',
    'src/compat/num_compat.cpp',
    'src/compat/det_math.cpp',

    'src/font/font_engine.cpp',

    'src/subtitles/RTS.cpp',
    'src/subtitles/STS.cpp',
    'src/subtitles/Rasterizer.cpp',
    'src/subtitles/TextFile.cpp',
    'src/subtitles/VobSubFile.cpp',
    'src/subtitles/VobSubImage.cpp',
) + font_src

if host_system == 'linux'
    vsfm_src += files('src/compat/glibc_compat.c')
endif

# The version lives in the project() call above and nowhere else: it is
# configured into vsfm_version.h (and, on Windows, the file properties).
version_parts = meson.project_version().split('-')[0].split('.')
version_conf = configuration_data()
version_conf.set('VERSION', meson.project_version())
version_conf.set('MAJOR', version_parts[0])
version_conf.set('MINOR', version_parts[1])
version_conf.set('PATCH', version_parts[2])
configure_file(input : 'src/vsfm_version.h.in', output : 'vsfm_version.h',
               configuration : version_conf)

# Windows version resources for the plugin and vsfmrender. When DirectShow is
# enabled, combine the version block and the property-page dialog resource into
# one .rc so MSVC cvtres.exe never sees two separate resource files.
version_rc = {}
if host_system == 'windows'
    winmod = import('windows')
    plugin_desc = enable_dshow ? 'VSFilterMod subtitle renderer (DirectShow, CSRI, AviSynth+ and VapourSynth)' : 'VSFilterMod subtitle renderer (CSRI, AviSynth+ and VapourSynth plugin)'
    foreach target, info : {
        'plugin' : [plugin_desc, 'vsfiltermod', 'vsfiltermod.dll', 'VFT_DLL'],
        'renderer' : ['VSFilterMod BDN+XML renderer', 'vsfmrender', 'vsfmrender.exe', 'VFT_APP'],
    }
        rc_conf = configuration_data()
        rc_conf.merge_from(version_conf)
        rc_conf.set('DESCRIPTION', info[0])
        rc_conf.set('NAME', info[1])
        rc_conf.set('FILENAME', info[2])
        rc_conf.set('FILETYPE', info[3])
        rc = configure_file(input : 'src/vsfm_version.rc.in',
                            output : info[1] + '_version.rc',
                            configuration : rc_conf)
        if target == 'plugin' and enable_dshow
            combined_conf = configuration_data()
            combined_conf.set('VERSION_RC', (meson.current_build_dir() / (info[1] + '_version.rc')).replace('\\', '/'))
            combined_conf.set('DSHOW_RC', (meson.current_source_dir() / 'src/dshow/vsfm_dshow.rc').replace('\\', '/'))
            combined_rc = configure_file(input : 'src/dshow/vsfm_plugin.rc.in',
                                         output : 'vsfiltermod_plugin.rc',
                                         configuration : combined_conf)
            version_rc += {target : winmod.compile_resources(combined_rc,
                include_directories : include_directories('src/dshow'),
                depend_files : [rc, files('src/dshow/vsfm_dshow.rc', 'src/dshow/resource.h')])}
        else
            version_rc += {target : winmod.compile_resources(rc)}
        endif
    endforeach
endif

inc = include_directories('.', 'src', 'src/vsfilter', 'include')

# ---------------------------------------------------------------------------
# Isolated core and DirectShow static libraries (Windows MSVC only)
#
# Core TUs compile with src/compat/ and strict /fp:precise. DirectShow TUs
# compile in separate static libraries that never see src/compat/,
# src/subtitles/, or src/font/, crossing only src/dshow/vsfm_dshow_core.h.
# ---------------------------------------------------------------------------

dshow_libs = []
dshow_deps = []
dshow_inc = []
if enable_dshow
    vsfm_core_lib = static_library('vsfm_core',
        vsfm_src + files('src/dshow/vsfm_dshow_core.cpp'),
        include_directories : inc,
        cpp_args : ['-DWIN32_LEAN_AND_MEAN', '-DNOMINMAX'],
        dependencies : deps,
        gnu_symbol_visibility : 'hidden')

    dshow_inc = include_directories('src/dshow', 'src/dshow/BaseClasses', 'src/dshow/dsutil', 'src/dshow/subpic')

    baseclasses_src = files(
        'src/dshow/BaseClasses/amfilter.cpp',
        'src/dshow/BaseClasses/amvideo.cpp',
        'src/dshow/BaseClasses/arithutil.cpp',
        'src/dshow/BaseClasses/combase.cpp',
        'src/dshow/BaseClasses/cprop.cpp',
        'src/dshow/BaseClasses/ctlutil.cpp',
        'src/dshow/BaseClasses/dllentry.cpp',
        'src/dshow/BaseClasses/dllsetup.cpp',
        'src/dshow/BaseClasses/mtype.cpp',
        'src/dshow/BaseClasses/transfrm.cpp',
        'src/dshow/BaseClasses/videoctl.cpp',
        'src/dshow/BaseClasses/wxdebug.cpp',
        'src/dshow/BaseClasses/wxlist.cpp',
        'src/dshow/BaseClasses/wxutil.cpp',
    )

    baseclasses_lib = static_library('vsfm_baseclasses',
        baseclasses_src,
        include_directories : dshow_inc,
        cpp_args : ['/permissive', '/wd4996', '/wd4267', '/wd4244', '/wd4458', '/wd4312', '/wd4311'],
        override_options : ['warning_level=0'])

    dshow_filter_src = files(
        'src/dshow/dsutil/DSUtil.cpp',
        'src/dshow/subpic/ISubPic.cpp',
        'src/dshow/subpic/MemSubPic.cpp',
        'src/dshow/BaseVideoFilter.cpp',
        'src/dshow/CoreSubStream.cpp',
        'src/dshow/SubtitleInputPin.cpp',
        'src/dshow/DirectVobSub.cpp',
        'src/dshow/DirectVobSubFilter.cpp',
        'src/dshow/Copy.cpp',
        'src/dshow/MinimalPPage.cpp',
    )

    dshow_lib = static_library('vsfm_dshow',
        dshow_filter_src,
        include_directories : dshow_inc,
        cpp_args : ['-DNOMINMAX', '/wd4996'])

    # Link VSFilter.cpp as a direct object into vsfiltermod.dll so our DllMain
    # resolves before LIBCMT's dll_dllmain_stub.obj (avoiding LNK2005) while
    # keeping VSFilter.cpp isolated from src/compat/.
    dshow_entry_lib = static_library('vsfm_dshow_entry',
        files('src/dshow/VSFilter.cpp'),
        include_directories : dshow_inc,
        cpp_args : ['-DNOMINMAX', '/wd4996'],
        build_by_default : false)

    dshow_deps += [
        cxx.find_library('strmiids'),
        cxx.find_library('winmm'),
        cxx.find_library('oleaut32'),
        cxx.find_library('uuid'),
        cxx.find_library('comdlg32'),
        cxx.find_library('advapi32'),
        cxx.find_library('gdi32'),
        cxx.find_library('user32'),
        cxx.find_library('version'),
    ]
    dshow_def = host_cpu == 'x86' ? 'src/dshow/VSFilterMod.def' : 'src/dshow/VSFilterMod64.def'
    dshow_libs += [dshow_lib, baseclasses_lib]
endif

# ---------------------------------------------------------------------------
# The CSRI plugin
#
# Aegisub's CSRI loader looks for shared objects on CSRI_PATH (POSIX) or beside
# the executable in csri/ (Windows), and resolves csri_* by name. No import
# library, no versioned soname, no 'lib' prefix on POSIX: the loader dlopen()s
# whatever files it finds.
# ---------------------------------------------------------------------------

# The AviSynth+ entry points (TextSubMod / MaskSubMod) and the VapourSynth one
# (vsfm.TextSubMod) live in the same library, as upstream's did, so one file
# serves Aegisub (CSRI), AviSynth scripts such as avs2bdnxml's, and
# VapourSynth scripts. Neither frame server is linked: AviSynth's C API is
# resolved at plugin init from the module that loaded us, and VapourSynth
# hands its API to the entry point.
plugin_src = files('src/vsfilter/csriapi.cpp')
plugin_deps = []
if get_option('avisynth') or get_option('vapoursynth')
    plugin_src += files(
        'src/vsfilter/sub_source.cpp',
        'src/vsfilter/vfr.cpp',
        'src/subpic/mem_subpic.cpp',
    )
endif
if get_option('avisynth')
    plugin_src += files('src/vsfilter/avisynth_plugin.cpp')
    if host_system != 'windows'
        plugin_deps += cxx.find_library('dl', required : false)
    endif
endif
if get_option('vapoursynth')
    plugin_src += files('src/vsfilter/vapoursynth_plugin.cpp')
endif

# On ELF platforms, symbols of static libraries linked into the plugin (the
# FreeType and libpng subprojects, when used) stay private to it. The host
# application and fontconfig load the system FreeType; without this, calls in
# one copy could bind to the other.
plugin_link_args = []
if host_system != 'windows' and host_system != 'darwin'
    plugin_link_args += cxx.get_supported_link_arguments('-Wl,--exclude-libs,ALL')
endif
if host_system == 'linux'
    plugin_link_args += cxx.get_supported_link_arguments('-Wl,--wrap=hypotf')
endif

if enable_dshow
    csri_lib = shared_library('vsfiltermod',
        plugin_src + version_rc.get('plugin', []),
        objects : dshow_entry_lib.extract_all_objects(recursive : false),
        include_directories : inc,
        cpp_args : ['-DWIN32_LEAN_AND_MEAN', '-DNOMINMAX'],
        link_with : [vsfm_core_lib] + dshow_libs,
        dependencies : deps + plugin_deps + dshow_deps,
        vs_module_defs : dshow_def,
        name_prefix : '',
        gnu_symbol_visibility : 'hidden',
        link_args : plugin_link_args,
        install : true,
        install_dir : get_option('libdir') / 'csri')
else
    csri_lib = shared_library('vsfiltermod',
        vsfm_src + plugin_src + version_rc.get('plugin', []),
        include_directories : inc,
        dependencies : deps + plugin_deps,
        name_prefix : '',
        gnu_symbol_visibility : 'hidden',
        link_args : plugin_link_args,
        install : true,
        install_dir : get_option('libdir') / 'csri')
endif

# ---------------------------------------------------------------------------
# BDN+XML writer
# ---------------------------------------------------------------------------

if get_option('bdnxml')
    subdir('src/bdnxml')
endif

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------

if get_option('tests')
    csri_loader_test = executable('csri_loader_test',
        files('tests/csri_loader_test.c'),
        dependencies : host_system == 'windows' ? [] : [cxx.find_library('dl', required : false)],
        build_by_default : false)

    test('csri-abi', csri_loader_test,
         args : [csri_lib.full_path()],
         depends : [csri_lib])

    csri_render = executable('csri_render',
        files('tests/csri/csri_render.c'),
        dependencies : host_system == 'windows' ? [] : [cxx.find_library('dl', required : false)],
        build_by_default : false)

    py_csri = find_program('python3', 'python', required : false)
    if py_csri.found()
        test('csri-cases', py_csri,
             args : [files('tests/csri/run_cases.py'), csri_render.full_path(), csri_lib.full_path(),
                     meson.current_build_dir() / 'csri-cases', meson.current_build_dir() / 'csri-frames'],
             depends : [csri_lib, csri_render],
             timeout : 300)
    endif

    det_float_test = executable('det_float_test',
        files('tests/det_float_test.cpp', 'src/compat/det_float.cpp',
              'src/compat/det_math.cpp'),
        include_directories : inc,
        build_by_default : false)

    test('det-float', det_float_test)

    num_compat_test = executable('num_compat_test',
        files('tests/num_compat_test.cpp', 'src/compat/num_compat.cpp'),
        include_directories : inc,
        build_by_default : false)

    test('num-compat', num_compat_test)

    # Not a test: run it explicitly, ideally in a -Db_sanitize=address,undefined
    # build (the CI sanitizer job does). See tests/fuzz_render.cpp.
    executable('fuzz_render',
        vsfm_src + files('src/vsfilter/csriapi.cpp', 'tests/fuzz_render.cpp'),
        include_directories : inc,
        dependencies : deps,
        gnu_symbol_visibility : 'default',
        build_by_default : false)

    # Renders tests/consistency/*.ass with the bundled font embedded, and
    # requires every event's pixels to match tests/consistency/expected.txt.
    # The same file is checked on every platform in CI, so a pass everywhere
    # means Windows, Linux and macOS render identically.
    if get_option('bdnxml')
        py = find_program('python3', 'python', required : false)
        if py.found()
            test('render-consistency', py,
                 args : [files('tests/consistency/run.py'),
                         '--renderer', vsfmrender.full_path(),
                         '--out', meson.current_build_dir() / 'consistency'],
                 depends : [vsfmrender],
                 timeout : 900)
        endif
    endif

    # Scripts that once crashed, hung or exhausted memory (tests/regressions):
    # each must render to BDN+XML, with at least one event, within the time
    # limit. They are fuzzer seeds too.
    if get_option('bdnxml')
        foreach name : ['clip-bottom-edge', 'empty-header-values', 'huge-stretch', 'img-huge-offset']
            test('regression-' + name, vsfmrender,
                 args : ['--quiet', '--size', '640x360', '--fps', '25',
                         files('tests/regressions' / name + '.ass'),
                         meson.current_build_dir() / 'regression-' + name + '.xml'],
                 timeout : 60)
        endforeach
    endif

    # Loads the plugin into VapourSynth and renders the consistency fixtures
    # onto clips of every supported format: checks the output against
    # tests/vsplugin/expected.txt and the formats against one another.
    # Skipped where the vapoursynth Python module is not installed.
    if get_option('vapoursynth')
        py_vs = find_program('python3', 'python', required : false)
        if py_vs.found()
            test('vobsub', py_vs,
                 args : [files('tests/vobsub/run.py'), csri_lib.full_path(),
                         meson.current_build_dir() / 'vobsub'],
                 depends : [csri_lib],
                 timeout : 120)
            test('vapoursynth', py_vs,
                 args : [files('tests/vsplugin/run.py'),
                         '--plugin', csri_lib.full_path(),
                         '--out', meson.current_build_dir() / 'vsplugin'],
                 depends : [csri_lib],
                 timeout : 300)
        endif
    endif

    # Type-checks the POSIX branch of the compatibility layer while building
    # on Windows, by undefining _WIN32 after the system headers are in. It
    # cannot stand in for a real Linux or macOS build -- iconv, fontconfig,
    # CoreText and the 32-bit wchar_t assumption are all out of its reach --
    # but it does catch typos in code a Windows build never instantiates.
    #
    # Compile only: its objects use the POSIX manglings (DWORD is uint32_t
    # there, not unsigned long), so they cannot link against the rest of a
    # Windows build. Compiling is the whole point. It needs the POSIX
    # <strings.h>, which MinGW has and MSVC does not.
    if enable_dshow
        dshow_parity_test = executable('dshow_parity_test',
            files('tests/dshow/dshow_parity_test.cpp'),
            include_directories : dshow_inc,
            cpp_args : ['-DNOMINMAX', '/wd4996'],
            link_with : [baseclasses_lib],
            dependencies : dshow_deps + [cxx.find_library('ole32')],
            build_by_default : false)

        py_dshow = find_program('python3', 'python', required : false)
        if py_dshow.found()
            test('dshow-parity', py_dshow,
                 args : [files('tests/dshow/run_parity.py'),
                         dshow_parity_test.full_path(),
                         csri_lib.full_path(),
                         meson.current_build_dir() / 'dshow-cases',
                         meson.current_build_dir() / 'dshow-vobsub',
                         files('tests/consistency/fonts/VSFMTest-Regular.ttf')],
                 depends : [csri_lib, dshow_parity_test],
                 timeout : 300)
        endif
    endif

    if host_system == 'windows' and cxx.has_header('strings.h')
        static_library('posix_headers_probe',
            files('tests/posix_headers_probe.cpp'),
            include_directories : inc,
            dependencies : deps,
            build_by_default : true)
    endif
endif

summary({
    'font backend'   : font_backend,
    'HarfBuzz'       : harfbuzz_dep.found(),
    'target'         : host_system + '/' + host_cpu,
    'DirectShow'     : enable_dshow,
    'BDN+XML writer' : get_option('bdnxml'),
    'AviSynth+ entry': get_option('avisynth'),
    'VapourSynth entry': get_option('vapoursynth'),
    'tests'          : get_option('tests'),
}, section : 'VSFilterMod')
