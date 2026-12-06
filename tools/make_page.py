#!/usr/bin/env python3
"""Builds the web pages into ticker32/page.h, from web/index.html (home), web/admin.html (every setting) and
web/setup.html (the setup network's: only Wi-Fi) and web/page.css, with uiFramework32 (the look and the scripts the
32 projects share: see uiFramework32/tools/uipage.py); and the home screen app's manifest and icons, from
web/manifest.webmanifest and web/app-icon.svg (the icons need rsvg-convert). Run from anywhere:
python3 tools/make_page.py
"""
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
WEB = ROOT / "web"
sys.path.insert(0, str(ROOT / "uiFramework32" / "tools"))
import uipage  # noqa: E402


def app():  # the home screen app: its manifest and icons (PNGs from web/app-icon.svg)
    out = ["const char MANIFEST[] PROGMEM = R\"MANIFEST(" + (WEB / "manifest.webmanifest").read_text().strip() + ")MANIFEST\";\n"]
    for size in (192, 512):
        png = subprocess.run(["rsvg-convert", "-w", str(size), "-h", str(size), str(WEB / "app-icon.svg")],
                             check=True, capture_output=True).stdout
        out.append(uipage.c_array(f"APP_ICON_{size}", png))
        print(f"app icon {size}px: {len(png)} bytes")
    return "".join(out)


uipage.build(ROOT, ROOT / "ticker32" / "page.h",
             [("index.html", "PAGE_GZ"), ("admin.html", "ADMIN_GZ"), ("setup.html", "SETUP_GZ")], extra=app)
