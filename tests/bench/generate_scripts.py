#!/usr/bin/env python3
"""Generate deterministic synthetic heavy sign & karaoke benchmark scripts.

Every script embeds the repository's bundled Caladea-Regular.ttf in [Fonts]
and deterministic PNG textures in [Graphics], so Linux, macOS, and Windows
produce identical glyphs and pixel digests without depending on installed
system fonts.
"""

import math
import os
import struct
import sys
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
FONT_PATH = HERE.parent / "consistency" / "fonts" / "Caladea-Regular.ttf"


def ssa_encode(data: bytes) -> list[str]:
    chars = []
    for i in range(0, len(data), 3):
        chunk = data[i:i + 3]
        n = len(chunk)
        b = chunk + b"\0" * (3 - n)
        v = (b[0] << 16) | (b[1] << 8) | b[2]
        group = [(v >> 18) & 63, (v >> 12) & 63, (v >> 6) & 63, v & 63]
        chars.extend(chr(c + 33) for c in group[:n + 1])
    text = "".join(chars)
    return [text[i:i + 80] for i in range(0, len(text), 80)]


def make_png(w: int, h: int, pix) -> bytes:
    raw = b"".join(
        b"\0" + bytes(c for x in range(w) for c in pix(x, y))
        for y in range(h)
    )

    def chunk(tag: bytes, payload: bytes) -> bytes:
        crc = zlib.crc32(tag + payload) & 0xFFFFFFFF
        return struct.pack(">I", len(payload)) + tag + payload + struct.pack(">I", crc)

    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(raw, level=6))
        + chunk(b"IEND", b"")
    )


def format_ass_time(ms: int) -> str:
    cs = max(0, ms // 10)
    h = cs // 360000
    cs %= 360000
    m = cs // 6000
    cs %= 6000
    s = cs // 100
    cs %= 100
    return f"{h}:{m:02d}:{s:02d}.{cs:02d}"


def header(styles: list[str]) -> str:
    lines = [
        "[Script Info]",
        "ScriptType: v4.00+",
        "PlayResX: 1920",
        "PlayResY: 1080",
        "WrapStyle: 0",
        "ScaledBorderAndShadow: yes",
        "",
        "[V4+ Styles]",
        "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding",
    ]
    lines.extend(styles)
    return "\n".join(lines) + "\n"


def write_script(path: Path, body: str, font_block: str, graphics_block: str = "") -> None:
    parts = [body.rstrip("\n"), ""]
    if graphics_block:
        parts.append(graphics_block.rstrip("\n"))
        parts.append("")
    parts.append(font_block.rstrip("\n"))
    parts.append("")
    path.write_text("\n".join(parts), encoding="utf-8-sig", newline="\n")


def gen_01_heavy_karaoke(out_dir: Path, font_block: str) -> None:
    styles = [
        "Style: K1,Caladea,64,&H00FFFFFF,&H0040A0FF,&H00181828,&H80000000,-1,0,0,0,100,100,1,0,1,3,2,2,40,40,40,1",
        "Style: K2,Caladea,54,&H00FFE080,&H00FF8040,&H00201010,&H80000000,0,-1,0,0,100,100,2,0,1,3,2,8,40,40,40,1",
    ]
    syllables = ["Hi", "ka", "ri", "no", "na", "ka", "de", "yo", "ru", "wo", "ko", "e", "te", "yu", "ku", "yo"]
    events = [
        "[Events]",
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text",
    ]
    # 400 karaoke lines overlapping across 0..10s, heavy \kf + \t + \bord3\shad2\blur2
    for idx in range(400):
        t0 = (idx % 50) * 160
        t1 = t0 + 2400
        style = "K1" if (idx % 2 == 0) else "K2"
        y = 110 + (idx % 10) * 92
        x = 960 + ((idx % 5) - 2) * 70
        parts = [f"{{\\an5\\pos({x},{y})\\bord3\\shad2\\blur2\\t(0,800,\\fscx115\\fscy115\\1c&H0080FF&)\\t(800,1600,\\fscx100\\fscy100\\1c&HFFFFFF&)}}"]
        for s_idx, syl in enumerate(syllables):
            dur = 12 + ((idx + s_idx) % 8)
            parts.append(f"{{\\kf{dur}}}{syl}")
        events.append(f"Dialogue: {idx % 4},{format_ass_time(t0)},{format_ass_time(t1)},{style},,0,0,0,,{''.join(parts)}")
    write_script(out_dir / "01_heavy_karaoke.ass", header(styles) + "\n" + "\n".join(events), font_block)


def gen_02_fbf_typeset_sign(out_dir: Path, font_block: str) -> None:
    styles = [
        "Style: Sign,Caladea,56,&H00F8F0E8,&H000000FF,&H00101020,&H80000000,-1,0,0,0,100,100,0,0,1,2,1,5,20,20,20,1",
    ]
    events = [
        "[Events]",
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text",
    ]
    # 15,000 frame-by-frame sign events across 20 seconds (stresses CreateSegments,
    # m_subtitleCache eviction, CClipper vector clip masks, ScanConvert)
    total_frames = 500
    events_per_frame = 30
    frame_ms = 40
    for f in range(total_frames):
        t0 = f * frame_ms
        t1 = (f + 1) * frame_ms
        st = format_ass_time(t0)
        et = format_ass_time(t1)
        for k in range(events_per_frame):
            cx = 220 + (k % 6) * 290 + ((f * 7 + k * 13) % 40) - 20
            cy = 140 + (k // 6) * 190 + ((f * 5 + k * 11) % 30) - 15
            ang = ((f * 3 + k * 17) % 360) - 180
            if k % 3 == 0:
                # Vector clipped sign
                x0, y0 = cx - 140, cy - 55
                x1, y1 = cx + 140, cy + 55
                clip = f"\\clip(m {x0} {y0} l {x1} {y0 + 10} {x1 - 15} {y1} {x0 + 15} {y1 - 8})"
                txt = f"{{\\pos({cx},{cy})\\org({cx - 50},{cy - 30})\\frz{ang}{clip}\\bord2}}SIGN-{k:02d}"
            elif k % 3 == 1:
                # Vector drawing shape
                txt = f"{{\\pos({cx},{cy})\\frz{ang}\\1c&H40B0FF&\\bord2\\p1}}m 0 0 l 90 12 75 56 -12 42{{\\p0}}"
            else:
                txt = f"{{\\pos({cx},{cy})\\frz{ang}\\fscx110\\fscy95}}Frame {f:03d}"
            events.append(f"Dialogue: {k % 3},{st},{et},Sign,,0,0,0,,{txt}")
    write_script(out_dir / "02_fbf_typeset_sign.ass", header(styles) + "\n" + "\n".join(events), font_block)


def gen_03_heavy_blur_bevel(out_dir: Path, font_block: str) -> None:
    styles = [
        "Style: Big,Caladea,110,&H00FFFFFF,&H000000FF,&H00203060,&H80000000,-1,0,0,0,100,100,4,0,1,10,3,5,20,20,20,1",
    ]
    events = [
        "[Events]",
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text",
    ]
    # 20 simultaneous large signs with heavy \bord10 + \blur6 + \be4 + animated \t
    for i in range(20):
        x = 320 + (i % 4) * 420
        y = 140 + (i // 4) * 195
        blur = 5.0 + (i % 4)
        be = 3 + (i % 3)
        bord = 8 + (i % 5)
        txt = (
            f"{{\\pos({x},{y})\\fs108\\bord{bord}\\blur{blur:.1f}\\be{be}\\fsp4"
            f"\\t(0,2000,\\1c&H40E0FF&\\3c&H802010&\\fscx108)}}"
            f"BLUR {i:02d}"
        )
        events.append(f"Dialogue: {i % 3},0:00:00.00,0:00:05.00,Big,,0,0,0,,{txt}")
    write_script(out_dir / "03_heavy_blur_bevel.ass", header(styles) + "\n" + "\n".join(events), font_block)


def gen_04_img_and_grad(out_dir: Path, font_block: str) -> None:
    tex = make_png(
        64, 64,
        lambda x, y: (
            (x * 4) & 255,
            (y * 4) & 255,
            ((x + y) * 2) & 255,
            200 + ((x ^ y) & 55),
        ),
    )
    tex2 = make_png(
        32, 32,
        lambda x, y: (
            255 if (x // 8 + y // 8) % 2 == 0 else 40,
            180 if y < 16 else 80,
            220 if x < 16 else 60,
            255,
        ),
    )
    (out_dir / "bench_tex.png").write_bytes(tex)
    g_lines = ["[Graphics]", "filename: bench_att.png"] + ssa_encode(tex2)
    graphics_block = "\n".join(g_lines)

    styles = [
        "Style: Grad,Caladea,88,&H00FFFFFF,&H000000FF,&H00101010,&H80000000,-1,0,0,0,100,100,2,0,1,5,3,5,20,20,20,1",
    ]
    events = [
        "[Events]",
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text",
    ]
    for i in range(20):
        x = 340 + (i % 4) * 410
        y = 140 + (i // 4) * 195
        if i % 3 == 0:
            # \1img + \3img with animated offset + \movevc clip
            txt = (
                f"{{\\pos({x},{y})\\bord5\\shad3"
                f"\\1img(bench_tex.png,{i*3},{i*5})\\3img(bench_att.png,{i*2},{i})"
                f"\\t(0,3000,\\1img(bench_tex.png,{i*3+64},{i*5+48}))"
                f"\\clip(m 0 0 l 640 0 640 240 0 240)\\movevc({x-320},{y-120},{x-280},{y-100},0,3000)}}"
                f"TEXTURE {i:02d}"
            )
        elif i % 3 == 1:
            # 4-corner gradient fill + alpha gradient + outline gradient
            txt = (
                f"{{\\pos({x},{y})\\bord5\\shad2"
                f"\\1vc(&H0040FF&,&H00FF80&,&HFF8020&,&HFFFF40&)"
                f"\\1va(&H00&,&H30&,&H60&,&H10&)"
                f"\\3vc(&H101040&,&H401010&,&H104010&,&H404040&)"
                f"\\t(0,3000,\\1vc(&HFF4000&,&H80FF00&,&H2080FF&,&H40FFFF&))}}"
                f"GRADIENT {i:02d}"
            )
        else:
            # Attached PNG fill + animated fade
            txt = (
                f"{{\\pos({x},{y})\\bord4\\1img(bench_att.png,{i*5},{i*3})"
                f"\\fad(400,400)\\t(0,3000,\\1img(bench_att.png,{i*5+32},{i*3+32}))}}"
                f"ATTACHED {i:02d}"
            )
        events.append(f"Dialogue: {i % 3},0:00:00.00,0:00:05.00,Grad,,0,0,0,,{txt}")
    write_script(out_dir / "04_img_and_grad.ass", header(styles) + "\n" + "\n".join(events), font_block, graphics_block)


def gen_05_distort_jitter_frs(out_dir: Path, font_block: str) -> None:
    styles = [
        "Style: Fx,Caladea,62,&H00FFFFFF,&H000000FF,&H00201030,&H80000000,-1,-1,0,0,100,100,2,0,1,3,2,5,20,20,20,1",
    ]
    events = [
        "[Events]",
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text",
    ]
    for i in range(36):
        x = 260 + (i % 4) * 460
        y = 95 + (i // 4) * 108
        frs = ((i * 19) % 70) - 35
        d1 = 0.05 + (i % 4) * 0.04
        d2 = -0.06 + (i % 3) * 0.05
        txt = (
            f"{{\\pos({x},{y})\\b1\\i1\\frs{frs}\\distort({d1:.2f},{d2:.2f},1.08,0.12,0.92,1.10)"
            f"\\rndx4\\rndy3\\rnds{i+1}\\jitter(4,4,3,3,80,{i+7})\\bord3\\shad2}}"
            f"Distort & Rotate #{i:02d}"
        )
        events.append(f"Dialogue: {i % 3},0:00:00.00,0:00:05.00,Fx,,0,0,0,,{txt}")
    write_script(out_dir / "05_distort_jitter_frs.ass", header(styles) + "\n" + "\n".join(events), font_block)


def gen_06_csri_bgra_live(out_dir: Path, font_block: str) -> None:
    styles = [
        "Style: Dial,Caladea,54,&H00FFFFFF,&H000000FF,&H00181818,&H80000000,0,0,0,0,100,100,0,0,1,2.5,1.5,2,60,60,42,1",
        "Style: Note,Caladea,42,&H00E8F8FF,&H000000FF,&H00302010,&H80000000,-1,0,0,0,100,100,0,0,1,2,1,8,40,40,30,1",
    ]
    events = [
        "[Events]",
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text",
    ]
    # Realistic live-scrub mix: dialogue lines + floating notes + blurred top sign
    for i in range(120):
        t0 = i * 250
        t1 = t0 + 1800
        events.append(
            f"Dialogue: 0,{format_ass_time(t0)},{format_ass_time(t1)},Dial,,0,0,0,,"
            f"Line {i:03d}: The quick brown fox jumps over the lazy dog."
        )
        if i % 3 == 0:
            x = 300 + (i * 97) % 1320
            y = 120 + (i * 53) % 300
            events.append(
                f"Dialogue: 1,{format_ass_time(t0)},{format_ass_time(t1)},Note,,0,0,0,,"
                f"{{\\pos({x},{y})\\blur2\\bord2\\fad(150,150)}}Sign Note #{i:03d}"
            )
    write_script(out_dir / "06_csri_bgra_live.ass", header(styles) + "\n" + "\n".join(events), font_block)


def generate_all(out_dir: Path) -> None:
    out_dir.mkdir(parents=True, exist_ok=True)
    font_data = FONT_PATH.read_bytes()
    font_block = "\n".join(["[Fonts]", "fontname: Caladea-Regular_0.ttf"] + ssa_encode(font_data))
    gen_01_heavy_karaoke(out_dir, font_block)
    gen_02_fbf_typeset_sign(out_dir, font_block)
    gen_03_heavy_blur_bevel(out_dir, font_block)
    gen_04_img_and_grad(out_dir, font_block)
    gen_05_distort_jitter_frs(out_dir, font_block)
    gen_06_csri_bgra_live(out_dir, font_block)


if __name__ == "__main__":
    dest = Path(sys.argv[1]) if len(sys.argv) > 1 else HERE / "scripts"
    generate_all(dest)
    print(f"Generated 6 benchmark scripts in {dest}")
