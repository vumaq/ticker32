#!/usr/bin/env python3
"""Generate ticker32/fonts.h: the price's big digits (its other fonts are uiFramework32's shared ones).

Inter (SIL OFL 1.1), with uiFramework32's tools/uifonts.py. Needs Pillow and the Inter fonts (fonts-inter).
Run: python3 tools/make_assets.py
"""
import pathlib
import string
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "uiFramework32" / "tools"))
import uifonts  # noqa: E402

PRICE = string.digits + ".,-$€£¥ " + string.ascii_uppercase  # (the letters: A$, NZ$, HK$ and the like)
uifonts.make_fonts(ROOT / "ticker32" / "fonts.h", [
    ("fPrice", "InterDisplay-SemiBold.otf", 60, PRICE),   # the price
    ("fPriceS", "InterDisplay-SemiBold.otf", 46, PRICE),  # ...when it's too wide for fPrice
])
