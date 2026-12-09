#!/usr/bin/env python3
"""Write QA-passed translations back into C/C++ sources at exact positions.

Inputs : strings_zh.json (from translate_qwen4.py) + optional manual_overrides.json
Checks : every replacement verifies the original literal byte-for-byte at
         (file, line, col); any mismatch aborts without writing.
         CJK characters must be GB2312-encodable (M5GFX efontCN coverage).
Output : patched sources (UTF-8, no BOM, LF) + apply_report.json + chars.txt

Usage:
    python apply_translations.py <project_dir> <strings_zh.json> [--overrides manual_overrides.json]
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from collections import defaultdict
from pathlib import Path

ID_RE = re.compile(r"^(?P<file>.+):L(?P<line>\d+):C(?P<col>\d+)$")
CJK_RE = re.compile(r"[\u3400-\u9fff\uf900-\ufaff]")


def line_col_to_offset(text: str, line: int, col: int) -> int:
    off = 0
    for _ in range(line - 1):
        off = text.index("\n", off) + 1
    return off + col - 1


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("project_dir")
    ap.add_argument("strings_zh")
    ap.add_argument("--overrides")
    a = ap.parse_args()
    proj = Path(a.project_dir)

    plan = defaultdict(list)  # file -> [(line, col, en, zh, source)]
    zh_data = json.loads(Path(a.strings_zh).read_text(encoding="utf-8"))
    for e in zh_data["entries"]:
        if e["zh"] and e["zh"] != e["en"]:
            m = ID_RE.match(e["id"])
            plan[m["file"]].append((int(m["line"]), int(m["col"]), e["en"], e["zh"], "qwen4"))

    overrides = []
    if a.overrides and Path(a.overrides).exists():
        overrides = json.loads(Path(a.overrides).read_text(encoding="utf-8"))["overrides"]
    override_ids = {o["id"] for o in overrides}
    # Human review edits take precedence over model output for the same literal.
    for rel in list(plan):
        plan[rel] = [op for op in plan[rel] if f"{rel}:L{op[0]}:C{op[1]}" not in override_ids]

    errors, applied, chars = [], 0, set()
    new_texts = {}
    for rel in sorted(set(plan) | {ID_RE.match(o["id"])["file"] for o in overrides}):
        path = proj / rel
        text = path.read_text(encoding="utf-8")
        ops = list(plan.get(rel, []))
        for o in overrides:
            m = ID_RE.match(o["id"])
            if m["file"] != rel:
                continue
            off = line_col_to_offset(text, int(m["line"]), int(m["col"]))
            end = text.index('"', off + 1)
            while text[end - 1] == "\\":
                end = text.index('"', end + 1)
            en = text[off + 1 : end]
            zh = en
            for old, new in o["subs"]:
                if old not in zh:
                    errors.append(f"{o['id']}: override substring {old!r} not found in {en[:60]!r}")
                zh = zh.replace(old, new)
            ops.append((int(m["line"]), int(m["col"]), en, zh, "manual"))

        for line, col, en, zh, src in sorted(ops, key=lambda x: (x[0], x[1]), reverse=True):
            off = line_col_to_offset(text, line, col)
            expect = '"' + en + '"'
            if text[off : off + len(expect)] != expect:
                errors.append(f"{rel}:L{line}:C{col}: source mismatch, expected {expect[:60]!r}, "
                              f"found {text[off:off+len(expect)][:60]!r}")
                continue
            for ch in CJK_RE.findall(zh):
                chars.add(ch)
                try:
                    ch.encode("gb2312")
                except UnicodeEncodeError:
                    errors.append(f"{rel}:L{line}:C{col}: char {ch!r} outside GB2312 / efontCN coverage")
            text = text[:off] + '"' + zh + '"' + text[off + len(expect):]
            applied += 1
        new_texts[path] = text

    report = {"applied": applied, "errors": errors, "unique_cjk_chars": len(chars)}
    out_dir = Path(a.strings_zh).parent
    (out_dir / "apply_report.json").write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
    (out_dir / "chars.txt").write_text("".join(sorted(chars)), encoding="utf-8")
    if errors:
        print("[apply] ABORTED, nothing written:")
        for e in errors:
            print("   ", e)
        return 1
    for path, text in new_texts.items():
        path.write_bytes(text.encode("utf-8"))  # UTF-8 without BOM, LF preserved
    print(f"[apply] {applied} literals replaced, {len(chars)} unique CJK chars -> {out_dir}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
