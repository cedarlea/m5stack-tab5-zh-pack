#!/usr/bin/env python3
"""Four-gate acceptance check for M5Stack Tab5 (ESP32-P4) pure-app images,
plus SHA256SUMS generation for GitHub Releases.

Gates (all must pass):
  0. First byte 0xE9 (pure app image, not a merged/factory image)
  1. Chip ID: 18 (ESP32-P4)
  2. Minimal chip revision <= v1.3
  3. Checksum (valid) and Validation hash (valid)
  4. File size < 0x6E0000 (6.87 MB, fits a LOADOUT OTA slot on SD)

Usage:
    python verify_tab5_bin.py <bin> [<bin> ...] [--sums SHA256SUMS.txt]
"""
from __future__ import annotations

import argparse
import hashlib
import re
import shutil
import subprocess
import sys
from pathlib import Path

SLOT_LIMIT = 0x6E0000
MAX_MIN_REV = (1, 3)


def esptool_cmd() -> list[str]:
    exe = shutil.which("esptool") or shutil.which("esptool.py")
    return [exe] if exe else [sys.executable, "-m", "esptool"]


def check(path: Path) -> tuple[bool, list[str]]:
    lines, ok = [], True
    data = path.read_bytes()
    size = len(data)

    def gate(cond: bool, msg: str):
        nonlocal ok
        ok &= cond
        lines.append(f"  [{'PASS' if cond else 'FAIL'}] {msg}")

    gate(data[:1] == b"\xE9", f"magic byte 0x{data[0]:02X} (expect 0xE9, pure app image)")
    out = subprocess.run(esptool_cmd() + ["--chip", "esp32p4", "image-info", str(path)],
                         capture_output=True, text=True, encoding="utf-8", errors="replace").stdout
    m = re.search(r"Chip ID:\s*(\d+)", out)
    gate(bool(m) and m.group(1) == "18", f"Chip ID {m.group(1) if m else '?'} (expect 18 / ESP32-P4)")
    m = re.search(r"Minimal chip revision:\s*v(\d+)\.(\d+)", out)
    rev = (int(m.group(1)), int(m.group(2))) if m else None
    gate(rev is not None and rev <= MAX_MIN_REV, f"min chip revision v{rev[0]}.{rev[1]}" if rev else "min chip revision ?")
    cs = re.search(r"Checksum:.*\((valid|invalid)\)", out)
    vh = re.search(r"Validation hash:.*\((valid|invalid)\)", out)
    gate(bool(cs and vh and cs.group(1) == "valid" and vh.group(1) == "valid"),
         f"checksum {cs.group(1) if cs else '?'} / validation hash {vh.group(1) if vh else '?'}")
    gate(size < SLOT_LIMIT, f"size {size:,} B = {size/1024/1024:.2f} MiB (limit {SLOT_LIMIT:,} B)")
    return ok, lines


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("bins", nargs="+")
    ap.add_argument("--sums")
    a = ap.parse_args()
    all_ok, sums = True, []
    for b in a.bins:
        p = Path(b)
        ok, lines = check(p)
        all_ok &= ok
        print(f"{'OK  ' if ok else 'FAIL'} {p.name}")
        print("\n".join(lines))
        sums.append(f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.name}")
    if a.sums:
        Path(a.sums).write_text("\n".join(sums) + "\n", encoding="utf-8")
        print(f"[sha256] -> {a.sums}")
    return 0 if all_ok else 1


if __name__ == "__main__":
    sys.exit(main())
