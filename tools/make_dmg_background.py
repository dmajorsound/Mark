#!/usr/bin/env python3
# Draws the background of MARK's disk image window (installer/mac_dmg/background.png and @2x), like Ahh's.
from PIL import Image, ImageDraw, ImageFont
import os
R = os.path.join(os.path.dirname(__file__), "..")
F = os.path.join(R, "resources/fonts/")
icon = Image.open(os.path.join(R, "resources/MARK_icon.png")).convert("RGBA")
logo = Image.open(os.path.join(R, "resources/dm_logo.png")).convert("RGBA")
def bg(s):
    W, H = 640 * s, 420 * s
    im = Image.new("RGB", (W, H), "white"); d = ImageDraw.Draw(im)
    f = lambda n, w=400: ImageFont.truetype(F + f"Mulish-{w}.ttf", n * s)
    ic = icon.resize((28 * s, 28 * s), Image.LANCZOS)
    im.paste(ic, (24 * s, 20 * s), ic)
    d.text((62 * s, 34 * s), "MARK", font=f(20, 600), fill="#1e2124", anchor="lm")
    tw = d.textlength("MARK", font=f(20, 600))
    d.text((62 * s + tw + 12 * s, 35 * s), "QC and feedback for student mixes", font=f(12), fill="#4f555b", anchor="lm")
    lg = logo.copy(); lg.thumbnail((48 * s, 34 * s), Image.LANCZOS)
    im.paste(lg, (W - 24 * s - lg.width, 18 * s), lg)
    d.line((24 * s, 62 * s, W - 24 * s, 62 * s), fill="#d0d4d8", width=s)
    blue = "#3d7fc4"
    def num(x, y, n):
        r = 10 * s; d.ellipse((x - r, y - r, x + r, y + r), fill=blue)
        d.text((x, y), str(n), font=f(11, 600), fill="white", anchor="mm")
    num(150 * s, 89 * s, 1); num(330 * s, 89 * s, 2)
    d.line((420 * s, 90 * s, 420 * s, 220 * s), fill="#d0d4d8", width=s)
    steps = [(1, ["Double-click Install MARK and click through."]),
             (2, ["macOS says it can't be opened? Click Done, then double-click",
                  "Blocked? Open Privacy & Security, scroll down and click Open Anyway."]),
             (3, ["Double-click Install MARK again and choose Open."])]
    y = 271 * s
    for n, lines in steps:
        num(33 * s, y, n)
        for i, l in enumerate(lines): d.text((52 * s, y + i * 20 * s), l, font=f(12), fill="#1e2124", anchor="lm")
        y += (len(lines) * 20 + 5) * s
    d.text((24 * s, 394 * s), "Quit MARK first. The installer is free and not signed by Apple, so macOS asks once.", font=f(10), fill="#4f555b", anchor="lm")
    return im
bg(1).save(os.path.join(R, "installer/mac_dmg/background.png"))
bg(2).save(os.path.join(R, "installer/mac_dmg/background@2x.png"))
