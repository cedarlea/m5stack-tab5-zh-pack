#!/usr/bin/env python3
"""Deterministic zh-CN code patches for 0day1day/loadout-tab5 v1.0.0.

Run AFTER apply_translations.py (these patches insert lines and would shift the
line/column ids used by the string table). Every rule asserts its exact match
count; a mismatch aborts without writing anything.

Usage:
    python loadout_patches.py <loadout_root>
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

SIZES = (16, 18, 20, 22, 24, 28, 36, 44)
FONT_RE = re.compile(r"&lv_font_montserrat_(%s)\b" % "|".join(map(str, SIZES)))
INC = '#include "assets/lv_font_zh.h"  // zh-CN: CJK subset fonts, fallback -> montserrat\n'

UI_FILES = {
    # file: (anchor include line after which the zh header is inserted, expected font refs)
    "app/apps/app_launcher/view/view.cpp": ('#include "assets/fa_icons.h"', 63),
    "app/apps/utils/ui/window.cpp": ("#include <apps/utils/audio/audio.h>", 1),
    "app/apps/utils/ui/toast.cpp": ("#include <queue>", 1),
    "app/apps/app_startup_anim/app_startup_anim.cpp": ("#include <string>", 2),
}

DEFAULT_FONT = (
    "    lv_obj_t* scr = lv_screen_active();\n"
    "    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);\n",
    "    lv_obj_t* scr = lv_screen_active();\n"
    "    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);\n"
    "    // zh-CN: widgets without an explicit font inherit the CJK font (default was montserrat_22)\n"
    "    lv_obj_set_style_text_font(scr, &lv_font_zh_22, 0);\n"
    "    lv_obj_set_style_text_font(lv_layer_top(), &lv_font_zh_22, 0);\n",
)

# Web dashboard served to phones/PCs at http://192.168.4.1 (browser renders CJK itself).
WEB = [
    ("<!DOCTYPE html><html><head>\n", "<!DOCTYPE html><html lang=\"zh-CN\"><head><meta charset=\"utf-8\">\n"),
    ("<div class=lab>Power</div>", "<div class=lab>电源</div>"),
    ("<div class=lab>LCD Brightness <span", "<div class=lab>LCD 亮度 <span"),
    ("<div class=lab>Speaker Volume <span", "<div class=lab>扬声器音量 <span"),
    ("<div class=lab>Firmwares on SD</div>", "<div class=lab>SD 卡中的固件</div>"),
    (">UPLOAD TO SD</button>", ">上传到 SD</button>"),
    ("<div class=lab>AP password (LOADOUT, min 8 chars)</div>", "<div class=lab>热点密码 (LOADOUT, 至少 8 个字符)</div>"),
    ('placeholder="new AP password"', 'placeholder="新热点密码"'),
    (">SAVE &amp; REBOOT</button>", ">保存并重启</button>"),
    ("<div class=lab>Home WiFi (internet, for OTA)</div>", "<div class=lab>家庭 Wi-Fi (上网, 用于 OTA)</div>"),
    ('placeholder="home SSID"', 'placeholder="家庭 Wi-Fi 名称 (SSID)"'),
    ('placeholder="home password"', 'placeholder="家庭 Wi-Fi 密码"'),
    (">CONNECT &amp; REBOOT</button>", ">连接并重启</button>"),
    ("confirm('Reboot Tab5?')", "confirm('确定重启 Tab5?')"),
    ('">REBOOT</button>', '">重启</button>'),
    ("<li style=color:#7a8a82>none</li>", "<li style=color:#7a8a82>无</li>"),
    ("'Pick a .bin first'", "'请先选择 .bin 文件'"),
    ("'Uploading '+f.name+' ...'", "'正在上传 '+f.name+' ...'"),
    ("'Upload failed'", "'上传失败'"),
    ("'Password too short'", "'密码太短 (至少 8 个字符)'"),
    ("'Enter home SSID'", "'请输入家庭 Wi-Fi 名称'"),
    ('httpd_resp_sendstr(req, "AP password too short");', 'httpd_resp_sendstr(req, "热点密码太短 (至少 8 个字符)");'),
]
WEB_CT = ('httpd_resp_set_type(req, "text/html");', 'httpd_resp_set_type(req, "text/html; charset=utf-8");')


def sub_exact(text: str, old: str, new: str, expected: int, where: str, errs: list) -> str:
    n = text.count(old)
    if n != expected:
        errs.append(f"{where}: expected {expected} x {old[:70]!r}, found {n}")
        return text
    return text.replace(old, new)


def main() -> int:
    root = Path(sys.argv[1])
    errs: list[str] = []
    out: dict[Path, str] = {}

    for rel, (anchor, refs) in UI_FILES.items():
        p = root / rel
        t = p.read_text(encoding="utf-8")
        if "assets/lv_font_zh.h" in t:
            print(f"[skip] {rel}: already patched")
            continue
        n = len(FONT_RE.findall(t))
        if n != refs:
            errs.append(f"{rel}: expected {refs} montserrat refs, found {n}")
        t = FONT_RE.sub(r"&lv_font_zh_\1", t)
        m = list(re.finditer(r"^" + re.escape(anchor) + r"[^\n]*\n", t, re.M))
        if len(m) != 1:
            errs.append(f"{rel}: expected 1 include anchor line {anchor!r}, found {len(m)}")
        else:
            t = t[: m[0].end()] + INC + t[m[0].end():]
        if rel.endswith("view.cpp"):
            t = sub_exact(t, DEFAULT_FONT[0], DEFAULT_FONT[1], 1, rel, errs)
            # UTF-8 headroom: CJK is 3 bytes/char, widen the flash progress buffer
            t = sub_exact(t, 'char b[40]; snprintf(b, sizeof(b), "刷入中', 'char b[64]; snprintf(b, sizeof(b), "刷入中', 1, rel, errs)
        out[p] = t
        print(f"[ok]   {rel}: {n} font refs -> lv_font_zh_N")

    wifi = root / "platforms/tab5/main/hal/components/hal_wifi.cpp"
    t = wifi.read_text(encoding="utf-8")
    if 'lang="zh-CN"' not in t:
        for old, new in WEB:
            t = sub_exact(t, old, new, 1, "hal_wifi.cpp(web)", errs)
        t = sub_exact(t, WEB_CT[0], WEB_CT[1], 1, "hal_wifi.cpp", errs)
        out[wifi] = t
        print(f"[ok]   hal_wifi.cpp: {len(WEB)} web dashboard strings + utf-8 content type")

    if errs:
        print("[patch] ABORTED, nothing written:")
        for e in errs:
            print("   ", e)
        return 1
    for p, t in out.items():
        p.write_bytes(t.encode("utf-8"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
