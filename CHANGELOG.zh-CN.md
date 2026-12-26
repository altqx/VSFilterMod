# 更新日志

[English](CHANGELOG.md) | **简体中文**

## 1.4.0-hikari.3

### Linux ABI 兼容性

- 在非 Windows 平台的 `CRenderedTextSubtitle::RenderPool` 中使用 POSIX
  `pthread_mutex_t`/`pthread_cond_t` 替代 `std::condition_variable`，使 Linux
  `vsfiltermod.so` 不再依赖 `GLIBCXX_3.4.30`，保持兼容 `GLIBCXX_3.4.29`（AlmaLinux 9 / RHEL 9 基线）。

## 1.4.0-hikari.2

在跨平台 FreeType 核心上带回 Windows DirectShow 滤镜，完成位精确的性能与内存优化，
并修复 DirectShow 播放器的下游媒体类型协商问题。

### DirectShow 滤镜（Windows）

- 基于跨平台 FreeType 核心重建无 MFC 依赖的 `DirectVobSub` 与
  `DirectVobSub (auto-loading version)` 滤镜
  （[#6](https://github.com/altqx/VSFilterMod/pull/6)，
  [altqx/hikari#2348](https://github.com/altqx/hikari/issues/2348)）。
- 当下游渲染器拒绝直通时支持 `NV12`/`P010`/`P016` 向 `YUY2`、`RGB32`、`RGB24`、
  `YV12`、`I420`、`IYUV` 的转换，同时优先保留零拷贝直通
  （[#8](https://github.com/altqx/VSFilterMod/pull/8)）；已在 Windows 11 x64 的
  MPC-HC 2.8.7 与 MPC-BE 1.9.3 中通过外挂 `.ass` 与内封 MKV 字幕实测验证。

### 性能与内存

- 引入 128 项强引用 LRU 字体缓存、单字体字形索引与 26.6 轮廓/度量缓存及单次打开复用
  （[#7](https://github.com/altqx/VSFilterMod/pull/7)，
  [altqx/hikari#2528](https://github.com/altqx/hikari/issues/2528)）。
- 优化段索引（`O(N log M)`）、`CAtlMap` 摘链（`O(1)`）、紧包围盒 `CClipper` 遮罩、
  动画字幕即时回收、SSE2 分离式模糊与 `pixmix`/`pixmix2` 内核，以及保持位精确渲染一致性的
  确定性渲染线程池。

## 1.4.0-hikari.1

HikariSub 使用的 altqx 分支：基于 cgyihai 的跨平台 1.4.0，带回旧 Windows 分支的修复、
VobSub，以及若干 CSRI 扩展。

### 未包含：DirectShow 滤镜

本版本不含 DirectShow 滤镜。以 DirectShow 滤镜方式加载 VSFilterMod 的播放器
（MPC-HC、MPC-BE、PotPlayer）请继续使用
[r5.3.1-hikari.2](https://github.com/altqx/VSFilterMod/releases/tag/r5.3.1-hikari.2)，
直到它回归（[altqx/hikari#2348](https://github.com/altqx/hikari/issues/2348)）。

### 渲染

- 读取带反斜杠路径之后的 `\$img` 偏移（Masaiki#3）。
- `\$img` 按文件名查找 `[Graphics]` 中附带的图片，不论路径与大小写（Masaiki#4）；
  在 POSIX 上相对路径同样以脚本所在目录为基准。
- 接近 2^31 的 `\1img` 偏移不再使渲染器卡死。
- `\$img` 载入的图片随字幕一同释放。

### CSRI

- `CSRI_F_BGRA` 帧以直通 alpha 叠加到帧原有内容上，而不再是 VSFilter 内部的反转 alpha。
- HikariSub 扩展（按名称查找，不影响其他宿主）：`vsfm_hikari_abi`、
  `vsfm_render_native`（原生表面加绘制矩形，时间为整数毫秒）与
  `vsfm_add_memory_font`（相同字体字节只注册一次）。

### VobSub

- `VobSub` 在所有平台的 AviSynth+ 与 VapourSynth 中回归，支持轨道、延迟、强制字幕、
  颜色、调色板、位置、缩放、透明度与对齐选项（Masaiki#6）。`.idx`/`.sub` 读取带边界检查。

### 测试

- `render-consistency` 同时检查 HikariSub 的旧版截图脚本，保证 Linux、Windows 与
  macOS 的输出逐字节一致。
- `csri-cases` 在所有平台运行 CSRI 渲染用例。

## 1.4.0

### CSRI

- 新增：插件导出 `csri_typesub_tags_json()`——以静态 UTF-8 JSON 文档自我描述
  渲染器认识的扩展标签（`\1img`..`\4img`、`\1vc`/`\1va` 渐变色与渐变透明度、
  `\jitter`、`\distort`、`\mover`/`\moves3`/`\moves4`/`\movevc`、`
nd`
  家族、`\z`、`\frs`、`\fsc`）。编辑器（TypeSub）加载插件后查询该符号并把
  标签表合并进自动补全，今后新增标签不再需要编辑器跟版。该符号是可选的：
  不认识它的宿主不受影响。

### 修复

- VFR 时间码读取器按 C 区域设置的 `%f` 解析帧率列：在小数点用逗号的系统上
  解析错误、帧计时漂移。现已改为区域无关解析。
- `csri_open_file`/`csri_open_mem` 合并为同一实例初始化路径；其余 POSIX
  移植与构建文档工作。

## 1.3.0

### VapourSynth

- 新增：插件同时也是 VapourSynth 插件，`vsfm.TextSubMod(clip, file, charset, fps,
  vfr, accurate)`，标识符、命名空间和参数都与原版相同，基于 API 4（VapourSynth R55
  及更新版本）。
- YUV420P8 和 RGB24 的渲染结果与原版滤镜完全相同。9 到 16 位的 4:2:0 与 4:2:2 YUV、
  YUV422P8、灰度和高位深 RGB 按同样的算法以片段自身精度混合，不再像原版那样拆成两个
  8 位的一半；`accurate=` 仍可传入，但不起作用。
- CI 在 Linux、macOS 和 Windows 上把插件载入 VapourSynth，并用同一个
  `tests/vsplugin/expected.txt` 检查输出。
- AviSynth+ 与 VapourSynth 入口共用一套渲染流程（`src/vsfilter/sub_source.cpp`），
  AviSynth 的输出不变。

### 修复

- 被拉伸到几十万像素的字形（`\fscy10000000` 或样式的 ScaleY）在描边时可能耗费
  数分钟和数 GB 内存。现在宽或高超过 131072 像素的图形不再绘制（原上限为 2^20），
  描边扩展的计算量也设了上限，约为 1080p 全屏字形加 `\bord100` 的 45 倍。由模糊测试发现。
- 没有值的标头行（`YCbCr Matrix:`、`Collisions:`、`ScaledBorderAndShadow:`）
  会让解析器抛出异常并导致 Aegisub 崩溃（原版同样如此）。现在这些字段保持默认值。
- 到达画面最后一行的 `\clip` / `\iclip` 行会越过裁剪遮罩末尾读取一行（堆越界读，
  原版的 bug，由 AddressSanitizer 下的模糊测试发现）。原版遮罩错开一行的行为保持不变，
  被裁剪的行外观与以前相同；在画面底边改用最后一行。
- C++ 异常不会再传入宿主程序：CSRI、AviSynth 和 VapourSynth 入口都会捕获异常，
  抛出异常的格式解析器按语法错误处理。
- `tests/regressions/`：曾导致崩溃或卡死的字幕，每个都有单独的测试，并作为模糊测试的种子。
- `fuzz_render` 会按迭代编号报告耗时 5 秒以上的输入，`VSFM_FUZZ_DUMP=N` 可保存第 N
  次迭代的输入。

## 1.2.0

### 所有平台输出一致

只要字体相同，Windows、Linux、macOS（x86 与 ARM，32 位与 64 位）现在把每一条字幕
渲染成完全相同的像素。每次改动都会由 CI 在所有平台上检查。

- 禁止 FMA 合并（`-ffp-contract=off`）：ARM 构建对 `a * b + c` 的舍入与 x86 不同，
  会让动画行偏移不到一个像素。
- 字形变换只保留一条路径。原来的 SSE 与 C 两条路径在 `\distort` 下结果不同，
  `\rnd` 抖动的抽取顺序也不同。原版使用的近似倒数指令（RCPPS）在 Intel 与 AMD
  上结果不同，现在按 Intel 的结果逐位复现。
- 混合绘制只保留一套。原来 SSE2 与 C 两份已经分叉（`\1vc` 渐变、裁剪下的 `\kf`
  变色）。
- `sin`、`cos`、`exp`、`log`、`pow` 改用内置的逐位确定的实现，不再依赖各平台的
  C 库。
- `\c&H80FF00FF&` 等超范围数值在所有平台上都按 Windows（32 位 `long`）的方式解析；
  无论宿主程序设置了什么系统语言，小数点一律按 `.` 读取。
- 极端数值导致的有符号整数溢出按原版的方式回绕，不再是未定义行为。
- 字号的浮点转整数越界时按 x86 的行为处理。

### 字体

- `[Fonts]` 内嵌字体能用 GDI 认的所有名字找到：Windows 家族名、排版家族名、
  完整名称、各语言的本地化名称，以及老式中日韩字体里 GBK/Big5/Shift-JIS 编码的名称。
- 同一家族内嵌了多个字体文件时，按请求的字重和斜体选择（原来是最后一个生效）。
- 内嵌可变字体的命名实例按 GDI 的方式列出。
- 缺字回退时先查内嵌字体，再交给平台自己的回退。
- 新增共享字体文件夹：`vsfmrender --fontdir DIR`，Aegisub 与 AviSynth 使用环境变量
  `VSFM_FONT_DIRS`。
- 新增字体诊断：`vsfmrender --font-report`、`--strict-fonts`，以及 `VSFM_FONT_LOG=1`。

### 修复

- 格式错误的 SubViewer 风格行可能让解析器（以及 Aegisub）陷入死循环。
- Scroll 特效会错误地进入移动矢量裁剪的代码（原版 VSFilterMod 的 bug）。
- 读取未初始化的光栅化器标志；对负数进行未定义的移位。
- vsfmrender 判断相同帧时会逐像素比较，而不只比较哈希值。

### 构建

- 新增平台：Windows x86（32 位）、Windows ARM64、macOS 通用二进制（arm64 + x86_64）。
- macOS 版本自包含（FreeType 与 libpng 已静态链接），支持 macOS 11+（Apple Silicon）
  与 10.15+（Intel）。Linux 版本同样私有地静态链接 FreeType 与 libpng，支持
  glibc 2.35+（Ubuntu 22.04 及更新的发行版）。
- 所有平台使用同一个固定版本的 FreeType。
- 不再使用 sse2neon。
- 新增 `vsfmrender --version`；Windows 二进制文件带有版本信息。
- 发布包附带 `SHA256SUMS` 校验文件。

### 测试

- `tests/consistency`：覆盖各种 Mod 标签的文字与绘图测试用例，使用内置字体渲染，
  在每个平台上与同一个 `expected.txt` 逐像素比较。
- 用于字体查找测试的生成字体（`tests/consistency/fonts`）。
- AddressSanitizer / UndefinedBehaviorSanitizer CI 任务，以及针对字幕解析与渲染的
  模糊测试（`tests/fuzz_render.cpp`）。
