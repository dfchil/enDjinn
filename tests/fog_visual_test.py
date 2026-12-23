#!/usr/bin/env python3
"""pc-enDjinn's fog against the PVR's rules, from a captured frame of
tests/apps/fog: per cell, the colour the table, vertex, mode-2 and no-fog
rows must have, in the fogged upper half and in the unfogged reference
lower half that the app draws in that colour."""

from __future__ import annotations

import argparse
import os
from pathlib import Path
import subprocess
import tempfile
import time

APP = Path(__file__).resolve().parent / "apps" / "fog"
CAPTURE_FRAME = 30
SCALE = 2  # the capture is 1280x960
CELL_W, CELL_H, LEFT, TOP, ROW_GAP = 64, 80, 32, 40, 30
TABLE_COLOR = (255, 127, 63)   # pvr_fog_table_color(1, 1, 0.5, 0.25)
VERTEX_COLOR = (63, 255, 127)  # pvr_fog_vertex_color(0.25, 1, 0.5)
TOLERANCE = 2


def read_ppm(path: Path) -> tuple[int, int, bytes]:
    data = path.read_bytes()
    parts = data.split(b"\n", 3)
    if parts[0] != b"P6" or parts[2] != b"255":
        raise AssertionError(f"{path}: expected an 8-bit binary PPM")
    width, height = (int(v) for v in parts[1].split())
    return width, height, parts[3]


def capture(binary: Path, output: Path) -> None:
    environment = dict(os.environ)
    environment.update({
        "ENJ_OFFSCREEN_CAPTURE": "1",
        "ENJ_SCREENSHOT_PATH": str(output),
        "ENJ_SCREENSHOT_FRAME": str(CAPTURE_FRAME),
    })
    log_path = output.with_suffix(".log")
    minimum = 1280 * 960 * 3
    with log_path.open("wb") as log:
        process = subprocess.Popen([str(binary)], cwd=APP, env=environment,
                                   stdout=log, stderr=subprocess.STDOUT)
        try:
            deadline = time.monotonic() + 25.0
            while time.monotonic() < deadline:
                if output.exists() and output.stat().st_size >= minimum:
                    time.sleep(0.1)
                    return
                if process.poll() is not None:
                    raise AssertionError(f"exited early:\n{log_path.read_text()}")
                time.sleep(0.01)
            raise AssertionError(f"capture timed out:\n{log_path.read_text()}")
        finally:
            if process.poll() is None:
                process.terminate()
                process.wait()


def table_fog(k: int) -> int:
    """The table byte at cell k: entry 16k's start, ramp value 16k / 128."""
    return int(255.0 * (16 * k) / 128.0)


def expected(row: int, k: int) -> tuple[int, int, int]:
    if row in (0, 2):  # table, table mode 2 over black
        f = table_fog(k) / 255.0
        return tuple(round(c * f) for c in TABLE_COLOR)  # type: ignore[return-value]
    if row == 1:  # vertex fog from the offset alpha
        a = (k * 255 // 7) / 255.0
        return tuple(round(c * a) for c in VERTEX_COLOR)  # type: ignore[return-value]
    return (128, 128, 128)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--binary", type=Path, required=True)
    args = parser.parse_args()
    names = ["table", "vertex", "table2", "none"]
    failures = []
    with tempfile.TemporaryDirectory(prefix="enj-fog-") as directory:
        output = Path(directory) / "fog.ppm"
        capture(args.binary.resolve(), output)
        width, _, pixels = read_ppm(output)
        for row in range(4):
            for half, label in ((1, ""), (3, " ref")):
                seen = []
                for k in range(8):
                    x = (LEFT + k * (CELL_W + 8) + CELL_W // 2) * SCALE
                    y = (TOP + row * (CELL_H + ROW_GAP) + half * CELL_H // 4) * SCALE
                    offset = (y * width + x) * 3
                    got = tuple(pixels[offset:offset + 3])
                    want = expected(row, k)
                    seen.append(got)
                    if any(abs(g - w) > TOLERANCE for g, w in zip(got, want)):
                        failures.append(f"{names[row]}{label} cell {k}: {got} != {want}")
                print(f"  {names[row] + label:10}: " + " ".join("%02x%02x%02x" % c for c in seen))
    for failure in failures:
        print(failure)
    print("fog_visual_test: " + ("FAILED" if failures else "ok"))
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
