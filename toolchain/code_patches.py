#!/usr/bin/env python3
"""Deterministic code-level patches applied BEFORE string extraction.

These are layout / font / UTF-8 safety changes required for Chinese rendering.
They are hand-written rules (not LLM output). Each rule asserts the exact
expected number of matches so a silent no-op or over-match fails loudly.
"""
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1] / "custom_apps"

HELPERS_02 = '''// ---- zh-CN localization helpers (M5GFX built-in efontCN fonts) ----
// UTF-8 safe, pixel-width based truncation (String::substring would cut CJK bytes in half).
String fitText(M5GFX& d, const String& s, int maxW) {
    if (d.textWidth(s.c_str()) <= maxW) return s;
    String out = s;
    while (out.length() > 0 && d.textWidth((out + "...").c_str()) > maxW) {
        int i = out.length() - 1;
        while (i > 0 && (((uint8_t)out[i]) & 0xC0) == 0x80) --i;  // back to UTF-8 lead byte
        out.remove(i);
    }
    return out + "...";
}

struct TouchBtn {'''

PATCHES = {
    "01_hw_bringup_cn/src/main.cpp": [
        ("d.setTextSize(2);", "fontL(d);", 8),
        ("d.setTextSize(1.5f);", "fontM(d);", 4),
        ("int textW = strlen(b.label) * 12;", "int textW = d.textWidth(b.label);", 1),
        ("d.print(g_toast.substring(0, 74));", "d.print(fitText(d, g_toast, LEFT_W - 52));", 1),
        ("d.print(g_kbLastEventInfo.substring(0, 42));",
         "d.print(fitText(d, g_kbLastEventInfo, RIGHT_W - 32));", 1),
    ],
    "02_rf433_studio_cn/src/main.cpp": [
        ("&fonts::Font2", "&fonts::efontCN_16", 4),
        ("struct TouchBtn {", HELPERS_02, 1),
        ("d.print(g_toast.substring(0, 62));", "d.print(fitText(d, g_toast, LEFT_W - 44));", 1),
        ("d.print(s.name.substring(0, 16));", "d.print(fitText(d, s.name, colW - 24));", 1),
        ("s.webhook_event.substring(0, 22).c_str()",
         "fitText(d, s.webhook_event, colW - 90).c_str()", 1),
    ],
    # Privacy: do not ship any personal LAN address as a default; configure via /tab5_config.json.
    "02_rf433_studio_cn/src/tab5_common.h": [
        ("re:" + r'String bridge_url = "http://[^"]+";', 'String bridge_url = "";', 1),
    ],
}


def main() -> int:
    for rel, rules in PATCHES.items():
        path = ROOT / rel
        text = path.read_text(encoding="utf-8")
        for old, new, expected in rules:
            if old.startswith("re:"):
                pat = re.compile(old[3:])
                n = len(pat.findall(text))
                if n == 0 and new in text:
                    print(f"[skip] {rel}: already patched -> {new!r}")
                    continue
                if n != expected:
                    print(f"[FAIL] {rel}: expected {expected} x /{old[3:]}/, found {n}")
                    return 1
                text = pat.sub(new, text)
                print(f"[ok]   {rel}: {expected} x /{old[3:]}/")
                continue
            n = text.count(old)
            if n != expected:
                if text.count(new.splitlines()[0]) >= 1 and n == 0:
                    print(f"[skip] {rel}: already patched -> {old[:50]!r}")
                    continue
                print(f"[FAIL] {rel}: expected {expected} x {old!r}, found {n}")
                return 1
            text = text.replace(old, new)
            print(f"[ok]   {rel}: {expected} x {old[:60]!r}")
        path.write_text(text, encoding="utf-8", newline="\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
