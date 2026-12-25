"""Prepare fixtures and run the headless DirectShow parity test."""
import subprocess
import sys
from pathlib import Path


def main():
    if len(sys.argv) < 6:
        print("usage: run_parity.py <dshow_parity_test.exe> <vsfiltermod.dll> <cases-dir> <vobsub-dir> <font.ttf>")
        return 2

    exe = str(Path(sys.argv[1]).resolve())
    dll = str(Path(sys.argv[2]).resolve())
    cases_dir = Path(sys.argv[3]).resolve()
    vobsub_dir = Path(sys.argv[4]).resolve()
    font_path = str(Path(sys.argv[5]).resolve())

    tests_dir = Path(__file__).resolve().parent.parent
    if not (cases_dir / "text.ass").exists():
        subprocess.run([sys.executable, str(tests_dir / "csri" / "make_cases.py"), str(cases_dir)], check=True)
    if not (vobsub_dir / "test.idx").exists():
        subprocess.run([sys.executable, str(tests_dir / "vobsub" / "make_vobsub.py"), str(vobsub_dir)], check=True)

    run = subprocess.run([exe, dll, str(cases_dir), str(vobsub_dir), font_path])
    return run.returncode


if __name__ == "__main__":
    sys.exit(main())
