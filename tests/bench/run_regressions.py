#!/usr/bin/env python3
"""Compile and run targeted regression tests for VSFilterMod speed/memory pass."""

import argparse
import os
import platform
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parent.parent
sys.path.insert(0, str(HERE))
import generate_scripts  # noqa: E402


def write_sla_seek_script(path: Path) -> None:
    font_lines = ["[Fonts]", f"fontname: {generate_scripts.FONT_PATH.name}"]
    font_lines.extend(generate_scripts.ssa_encode(generate_scripts.FONT_PATH.read_bytes()))
    font_block = "\n".join(font_lines) + "\n"
    # Non-\pos, non-\org subtitles sharing layer 0 across 4 segments:
    # - Blocker events with odd font sizes shift the cached anchor lines vertically
    #   by non-multiples of 8 (1/8px), forcing subpixel re-rasterization when
    #   CScreenLayoutAllocator::AdvanceToSegment evicts SubRect on >=2-segment seeks.
    # - Also includes a \blur0.3 event for end-to-end blur rendering coverage.
    events = [
        "Dialogue: 0,0:00:00.00,0:00:02.00,Default,,0,0,0,,{\\fs37}Segment 0 Blocker Line A",
        "Dialogue: 0,0:00:00.00,0:00:02.00,Default,,0,0,0,,{\\fs41}Segment 0 Blocker Line B",
        "Dialogue: 0,0:00:02.00,0:00:04.00,Default,,0,0,0,,{\\fs35}Segment 1 Middle Line",
        "Dialogue: 0,0:00:04.00,0:00:06.00,Default,,0,0,0,,{\\fs53}Segment 2 Tall Blocker",
        "Dialogue: 0,0:00:06.00,0:00:08.00,Default,,0,0,0,,{\\fs29}Segment 3 Short Blocker",
        "Dialogue: 0,0:00:00.00,0:00:10.00,Default,,0,0,0,,{\\fs33\\blur0.3}Cached SLA Anchor Alpha",
        "Dialogue: 0,0:00:00.00,0:00:10.00,Default,,0,0,0,,{\\fs39}Cached SLA Anchor Beta",
        "Dialogue: 0,0:00:00.00,0:00:10.00,Default,,0,0,0,,{\\fs43}Cached SLA Anchor Gamma",
    ]
    text = (
        "[Script Info]\n"
        "ScriptType: v4.00+\n"
        "PlayResX: 640\n"
        "PlayResY: 360\n"
        "WrapStyle: 0\n"
        "ScaledBorderAndShadow: yes\n"
        "Collisions: Normal\n"
        "\n"
        "[V4+ Styles]\n"
        "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, "
        "Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, "
        "Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
        "Style: Default,Caladea,36,&H00FFFFFF,&H000000FF,&H00101010,&H80000000,"
        "0,0,0,0,100,100,0,0,1,2,1,2,20,20,20,1\n"
        "\n"
        "[Events]\n"
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
        + "\n".join(events)
        + "\n\n"
        + font_block
    )
    path.write_text(text, encoding="utf-8")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--plugin", required=True, help="Path to built vsfiltermod.{so,dll,dylib}")
    ap.add_argument("--sanitize", action="store_true", help="Compile harness with ASan+UBSan")
    args = ap.parse_args()

    plugin = Path(args.plugin).resolve()
    with tempfile.TemporaryDirectory(prefix="vsfm_reg_") as td:
        tdir = Path(td)
        script = tdir / "sla_seek.ass"
        write_sla_seek_script(script)

        exe = tdir / ("regression_tests.exe" if os.name == "nt" else "regression_tests")
        srcs = [
            str(HERE / "regression_tests.cpp"),
            str(REPO / "src" / "compat" / "det_math.cpp"),
        ]
        if os.name == "nt":
            cmd = ["cl", "/O2", "/std:c++17", "/EHsc", *srcs, f"/Fe:{exe}"]
        else:
            cxx = os.environ.get("CXX") or shutil.which("c++") or shutil.which("g++") or shutil.which("clang++")
            cmd = [cxx, "-O2", "-std=c++17", *srcs, "-o", str(exe), "-lm"]
            if args.sanitize:
                cmd.extend(["-fsanitize=address,undefined", "-fno-omit-frame-pointer"])
            if platform.system() != "Darwin":
                cmd.append("-ldl")
        subprocess.run(cmd, check=True)
        subprocess.run([str(exe), str(plugin), str(script)], check=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
