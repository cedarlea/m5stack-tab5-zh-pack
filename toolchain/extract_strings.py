#!/usr/bin/env python3
"""Extract on-screen UI string literals from M5GFX / LVGL C/C++ sources.

Output: strings_en.json  -> {"entries": [{id, file, line, col, en, ctx}], "skipped": [...]}

`en` is the *raw* literal body exactly as written in the source (escape
sequences kept), so apply_translations.py can do an exact, position-verified
replacement.

Usage:
    python extract_strings.py <project_dir> <out_json> [--exclude exclude.json]
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

SRC_EXT = {".c", ".cpp", ".cc", ".h", ".hpp", ".ino"}

# Lines whose literals are never on-screen UI text.
SKIP_LINE_PATTERNS = [
    r"^\s*#\s*include",
    r"\bSerial\s*\.",
    r"\bESP_LOG[EWIDV]\s*\(",
    r"\blog_[ewidv]\s*\(",
    r"\bprintf\s*\(\s*\"\[",            # bare printf("[TAG] ...") logs
    r"\b(doc|obj|o|payload|w)\s*\[\s*\"",  # JSON keys
    r"\.addHeader\s*\(",
    r"\.collectHeaders\s*\(",
    r"\b(hasArg|arg|hasHeader|header)\s*\(\s*\"",
    r"\bg_server\s*\.\s*(send|on)\s*\(",
    r"\bstr(case)?cmp\s*\(",
    r"==\s*\"",
    r"\.protocol\s*=\s*\"",
    r"\bSD_MMC\s*\.",
    r"\bstrncpy\s*\(",
    r"\bheaderKeys\b",
    r"\bsnprintf\s*\(\s*hexBuf",
    r"\bconstexpr\s+const\s+char\s*\*\s*\w*PATH",
]
SKIP_LINE_RE = [re.compile(p) for p in SKIP_LINE_PATTERNS]

# Literal-level skips.
def literal_is_ui_candidate(body: str) -> bool:
    if not re.search(r"[A-Za-z]{2,}", body):
        return False  # pure symbols / format strings like "%s" or "_"
    if body.startswith("/") or body.startswith("http"):
        return False
    if re.fullmatch(r"0x%0?\d*l?X", body):
        return False
    if re.fullmatch(r"[A-Z0-9_]+", body) and len(body) <= 6 and body in {"OK", "NO", "RAW"}:
        return False
    if body.lstrip().startswith("<") or "{" in body or "function" in body or "document." in body:
        return False  # HTML / CSS / JS chunks handled by manual overrides
    return True


def iter_string_literals(text: str):
    """Yield (offset, body) for each "..." literal, skipping comments/char literals."""
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if text.startswith("//", i):
            j = text.find("\n", i)
            i = n if j < 0 else j
            continue
        if text.startswith("/*", i):
            j = text.find("*/", i + 2)
            i = n if j < 0 else j + 2
            continue
        if c == "'":
            j = i + 1
            while j < n and text[j] != "'":
                j += 2 if text[j] == "\\" else 1
            i = j + 1
            continue
        if c == '"':
            # C++11 raw string literal R"delim( ... )delim" -> skip entirely (handled by manual patches)
            if i > 0 and text[i - 1] == "R":
                lp = text.find("(", i)
                delim = text[i + 1 : lp]
                endm = text.find(")" + delim + '"', lp)
                i = n if endm < 0 else endm + len(delim) + 2
                continue
            j = i + 1
            while j < n and text[j] != '"':
                if text[j] == "\n":
                    break
                j += 2 if text[j] == "\\" else 1
            yield i, text[i + 1 : j]
            i = j + 1
            continue
        i += 1


def offset_to_line_col(text: str, offset: int):
    line = text.count("\n", 0, offset) + 1
    col = offset - (text.rfind("\n", 0, offset) + 1) + 1
    return line, col


def extract(project_dir: Path, exclude_ids: set[str], files: list[str] | None = None,
            extra_skip: list[re.Pattern] | None = None):
    entries, skipped = [], []
    if files:
        src_files = [project_dir / f for f in files]
    else:
        src_files = sorted(
            p for p in (project_dir / "src").rglob("*") if p.suffix in SRC_EXT
        )
    line_skips = SKIP_LINE_RE + (extra_skip or [])
    for path in src_files:
        rel = path.relative_to(project_dir).as_posix()
        text = path.read_text(encoding="utf-8")
        lines = text.split("\n")
        for off, body in iter_string_literals(text):
            line, col = offset_to_line_col(text, off)
            ctx = lines[line - 1].strip()
            eid = f"{rel}:L{line}:C{col}"
            reason = None
            if any(r.search(ctx) for r in line_skips):
                reason = "non-ui-line"
            elif not literal_is_ui_candidate(body):
                reason = "non-ui-literal"
            elif eid in exclude_ids:
                reason = "manual-exclude"
            rec = {"id": eid, "file": rel, "line": line, "col": col, "en": body, "ctx": ctx}
            if reason:
                rec["reason"] = reason
                skipped.append(rec)
            else:
                entries.append(rec)
    return entries, skipped


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("project_dir")
    ap.add_argument("out_json")
    ap.add_argument("--exclude", help="JSON list of entry ids to exclude after human review")
    ap.add_argument("--config", help="JSON {files:[...], skip_line_re:[...]} for non-src/ layouts")
    a = ap.parse_args()

    exclude_ids: set[str] = set()
    if a.exclude and Path(a.exclude).exists():
        exclude_ids = set(json.loads(Path(a.exclude).read_text(encoding="utf-8")))
    files, extra = None, None
    if a.config:
        cfg = json.loads(Path(a.config).read_text(encoding="utf-8"))
        files = cfg.get("files")
        extra = [re.compile(p) for p in cfg.get("skip_line_re", [])]

    entries, skipped = extract(Path(a.project_dir), exclude_ids, files, extra)
    out = Path(a.out_json)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(
        json.dumps({"entries": entries, "skipped": skipped}, ensure_ascii=False, indent=2),
        encoding="utf-8",
    )
    print(f"[extract] {len(entries)} UI strings, {len(skipped)} skipped -> {out}")


if __name__ == "__main__":
    sys.exit(main())
