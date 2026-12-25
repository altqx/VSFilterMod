#!/usr/bin/env python3
"""Run VSFilterMod speed & memory benchmarks and verify bit-exact golden SHA-256s.

Usage:
    # Freeze goldens from unoptimized baseline:
    python3 tests/bench/run_bench.py --plugin build-base/vsfiltermod.so --freeze-golden

    # Verify & compare multiple builds:
    python3 tests/bench/run_bench.py \
        --target upstream=../vsfm-upstream/build-upstream/vsfiltermod.so \
        --target before=build-base/vsfiltermod.so \
        --target after=build-opt/vsfiltermod.so \
        --check-golden after
"""

import argparse
import json
import os
import platform
import shutil
import statistics
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import generate_scripts  # noqa: E402

GOLDEN_FILE = HERE / "expected_sha256.txt"

# (name, filename, width, height, start_sec, fps, nframes, pixfmt, open_mode, hash_stride)
CASES = [
    ("01_heavy_karaoke",      "01_heavy_karaoke.ass",      1920, 1080, 1.0, 24000/1001, 20, "bgr_", "file", 2),
    ("02_fbf_typeset_sign",   "02_fbf_typeset_sign.ass",   1920, 1080, 0.5, 25.0,       30, "bgr_", "file", 3),
    ("03_heavy_blur_bevel",   "03_heavy_blur_bevel.ass",   1920, 1080, 0.2, 24000/1001, 10, "bgr_", "file", 2),
    ("04_img_and_grad",       "04_img_and_grad.ass",       1920, 1080, 0.2, 24000/1001, 20, "bgr_", "file", 2),
    ("05_distort_jitter_frs", "05_distort_jitter_frs.ass", 1920, 1080, 0.2, 24000/1001, 20, "bgr_", "file", 2),
    ("06_csri_bgra_live",     "06_csri_bgra_live.ass",     1920, 1080, 1.0, 24000/1001, 60, "bgra", "mem",  6),
]


def compile_harness(build_dir: Path) -> Path:
    src = HERE / "vsfm_bench.c"
    exe = build_dir / ("vsfm_bench.exe" if os.name == "nt" else "vsfm_bench")
    if exe.exists() and exe.stat().st_mtime >= src.stat().st_mtime:
        return exe
    if os.name == "nt":
        cmd = ["cl", "/O2", "/W3", str(src), f"/Fe:{exe}", "psapi.lib"]
    else:
        cc = os.environ.get("CC") or shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
        cmd = [cc, "-O2", "-std=c11", str(src), "-o", str(exe), "-lm"]
        if platform.system() != "Darwin":
            cmd.append("-ldl")
    subprocess.run(cmd, check=True)
    return exe


def run_one(exe: Path, plugin: Path, script: Path, case: tuple, runs: int, warmup: int) -> dict:
    _, _, w, h, start_s, fps, nframes, pixfmt, open_mode, hash_stride = case
    cmd = [
        str(exe), str(plugin), str(script),
        str(w), str(h), f"{start_s:.6f}", f"{fps:.6f}",
        str(nframes), pixfmt, open_mode, str(hash_stride),
    ]
    for _ in range(warmup):
        subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL)

    samples = []
    for _ in range(runs):
        out = subprocess.check_output(cmd, text=True).strip()
        samples.append(json.loads(out))

    hashes = {s["frame_sha256"] for s in samples}
    if len(hashes) != 1:
        raise RuntimeError(f"Non-deterministic hash across runs for {case[0]}: {hashes}")

    return {
        "open_ms": statistics.median(s["open_ms"] for s in samples),
        "render_mean_ms": statistics.median(s["render_mean_ms"] for s in samples),
        "render_median_ms": statistics.median(s["render_median_ms"] for s in samples),
        "render_p95_ms": statistics.median(s["render_p95_ms"] for s in samples),
        "peak_rss_mib": max(s["peak_rss_mib"] for s in samples),
        "changed_pixels": samples[0]["changed_pixels"],
        "frame_sha256": samples[0]["frame_sha256"],
    }


def load_goldens() -> dict[str, str]:
    goldens = {}
    if not GOLDEN_FILE.exists():
        return goldens
    for line in GOLDEN_FILE.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        name, digest = line.split(None, 1)
        goldens[name] = digest.strip()
    return goldens


def save_goldens(results: dict[str, dict]) -> None:
    lines = ["# Frozen unoptimized altqx/VSFilterMod main frame SHA-256 digests"]
    for case in CASES:
        name = case[0]
        if name in results:
            lines.append(f"{name} {results[name]['frame_sha256']}")
    GOLDEN_FILE.write_text("\n".join(lines) + "\n", encoding="utf-8")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--plugin", help="Single plugin path (shorthand for --target default=PATH)")
    ap.add_argument("--target", action="append", default=[], help="name=path/to/vsfiltermod.{so,dll}")
    ap.add_argument("--runs", type=int, default=3, help="Measured runs per case (median taken)")
    ap.add_argument("--warmup", type=int, default=1, help="Warmup runs per case")
    ap.add_argument("--filter", help="Substring filter on case name")
    ap.add_argument("--work-dir", help="Directory for generated scripts and compiled harness")
    ap.add_argument("--freeze-golden", action="store_true", help="Write expected_sha256.txt from run")
    ap.add_argument("--check-golden", action="append", default=[], help="Target name(s) that must match expected_sha256.txt")
    ap.add_argument("--json-out", help="Write raw JSON results to file")
    args = ap.parse_args()

    targets = []
    if args.plugin:
        targets.append(("default", Path(args.plugin).resolve()))
    for t in args.target:
        name, path = t.split("=", 1)
        targets.append((name, Path(path).resolve()))
    if not targets:
        ap.error("Provide --plugin or at least one --target name=path")

    tmp_dir = None
    if args.work_dir:
        work_dir = Path(args.work_dir).resolve()
        work_dir.mkdir(parents=True, exist_ok=True)
    else:
        tmp_dir = tempfile.TemporaryDirectory(prefix="vsfm_bench_")
        work_dir = Path(tmp_dir.name)

    try:
        scripts_dir = work_dir / "scripts"
        generate_scripts.generate_all(scripts_dir)
        exe = compile_harness(work_dir)

        selected = [c for c in CASES if not args.filter or args.filter in c[0]]
        all_results = {}
        for tname, tpath in targets:
            all_results[tname] = {}
            for case in selected:
                cname = case[0]
                script = scripts_dir / case[1]
                res = run_one(exe, tpath, script, case, args.runs, args.warmup)
                all_results[tname][cname] = res
                print(
                    f"[{tname:10s}] {cname:22s}  open={res['open_ms']:7.2f}ms  "
                    f"mean={res['render_mean_ms']:7.3f}ms/f  p95={res['render_p95_ms']:7.3f}ms  "
                    f"rss={res['peak_rss_mib']:6.1f}MiB  sha={res['frame_sha256'][:12]}",
                    flush=True,
                )

        if args.freeze_golden:
            first_target = targets[0][0]
            save_goldens(all_results[first_target])
            print(f"\nFroze golden SHA-256 digests to {GOLDEN_FILE}")

        if args.json_out:
            Path(args.json_out).write_text(json.dumps(all_results, indent=2) + "\n", encoding="utf-8")

        failed = False
        if args.check_golden:
            goldens = load_goldens()
            for tname in args.check_golden:
                for case in selected:
                    cname = case[0]
                    got = all_results[tname][cname]["frame_sha256"]
                    exp = goldens.get(cname)
                    if exp is None:
                        print(f"FAIL [{tname}] {cname}: missing from {GOLDEN_FILE}")
                        failed = True
                    elif got != exp:
                        print(f"FAIL [{tname}] {cname}: sha256 mismatch! expected={exp} got={got}")
                        failed = True
                    else:
                        print(f"PASS [{tname}] {cname}: bit-exact SHA-256 match ({got[:16]}...)")

        return 1 if failed else 0
    finally:
        if tmp_dir is not None:
            tmp_dir.cleanup()


if __name__ == "__main__":
    sys.exit(main())
