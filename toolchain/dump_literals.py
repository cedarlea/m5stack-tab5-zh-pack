#!/usr/bin/env python3
"""Dump every string literal (with line context) from given files for rule design."""
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
from extract_strings import iter_string_literals, offset_to_line_col

root = Path(sys.argv[1])
for rel in sys.argv[2:]:
    p = root / rel
    t = p.read_text(encoding="utf-8")
    lines = t.split("\n")
    for off, body in iter_string_literals(t):
        ln, col = offset_to_line_col(t, off)
        print(f"{rel}:{ln}:{col}\t{body[:70]}\t|| {lines[ln-1].strip()[:110]}")
