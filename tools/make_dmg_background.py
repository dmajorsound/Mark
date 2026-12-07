#!/usr/bin/env python3
"""Draws the macOS disk image background of MARK in the design of the other dmajorsound installers (Ahh 1.1.1).

    python3 tools/make_dmg_background.py <Ahh background@2x.png>

The base is Ahh's window background (1280 x 840: step badges, dividers, dmajorsound logo top right). The script
clears Ahh's name, subtitle, step texts and footer and writes MARK's in the same places and sizes, then pastes
MARK's icon. Writes installer/mac_dmg/background@2x.png and background.png (640 x 420).
Fonts: IBM Plex Sans Regular (installer/mac_dmg/fonts) and Bold (title), SIL Open Font License.
Needs Pillow.
"""
import os, sys
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
DMG = os.path.join(HERE, "..", "installer", "mac_dmg")
REG = os.path.join(DMG, "fonts", "IBMPlexSans-Regular.ttf")
BOLD = os.path.join(DMG, "fonts", "IBMPlexSans-Bold.ttf")
ICON = os.path.join(HERE, "..", "resources", "MARK_icon.png")
WHITE = (255, 255, 255)
INK = (28, 28, 30)          # title and steps
GRAY = (85, 85, 88)         # subtitle and footer

TITLE, SUBTITLE = "MARK", "QC and feedback for student mixes"
STEPS = [  # (text, top of the ink at 2x) - the places of Ahh's lines
    ("Double-click Install MARK and click through.", 533),
    ("macOS says it can’t be opened? Click Done, then double-click", 573),
    ("Blocked? Open Privacy & Security, scroll down and click Open Anyway.", 613),
    ("Double-click Install MARK again and choose Open.", 661),
]
FOOTER = "Quit MARK first. The installer is not signed by Apple, so macOS blocks it the first time – step 2 lets it through."


def put(draw, xy, text, font, fill):
    """Draws text so that its ink starts exactly at xy (left, top)."""
    b = font.getbbox(text)
    draw.text((xy[0] - b[0], xy[1] - b[1]), text, font=font, fill=fill)
    return xy[0] + (b[2] - b[0])


def main():
    base, bold = sys.argv[1], BOLD
    im = Image.open(base).convert("RGB")
    d = ImageDraw.Draw(im)
    d.rectangle([40, 20, 1100, 116], fill=WHITE)       # Ahh's icon, name and subtitle (the logo stays)
    d.rectangle([100, 520, 1270, 705], fill=WHITE)     # the step texts (the badges stay)
    d.rectangle([0, 740, 1280, 840], fill=WHITE)       # the footer
    icon = Image.open(ICON).convert("RGBA").resize((56, 56), Image.LANCZOS)
    im.paste(icon, (48, 40), icon)
    right = put(d, (125, 37), TITLE, ImageFont.truetype(bold, 40), INK)
    sub = ImageFont.truetype(REG, 25.6)
    # the subtitle sits on the title's baseline, 26 px after it
    put(d, (right + 26, 53), SUBTITLE, sub, GRAY)
    step = ImageFont.truetype(REG, 25.7)
    for text, top in STEPS:
        b = step.getbbox(text)
        d.text((106 - b[0], top - step.getbbox("D")[1]), text, font=step, fill=INK)   # same baseline for every line
    put(d, (48, 780), FOOTER, ImageFont.truetype(REG, 23), GRAY)
    im.save(os.path.join(DMG, "background@2x.png"), optimize=True)
    im.resize((640, 420), Image.LANCZOS).save(os.path.join(DMG, "background.png"), optimize=True)
    print("background@2x.png and background.png written")


if __name__ == "__main__":
    main()
