#!/usr/bin/env python3
# Every character MARK shows must be in its built-in fonts, and every text with a non-ASCII character must be read
# as UTF-8 ("..."_u). Otherwise Windows and macOS could show different or missing characters.
import glob, re, sys
from fontTools.ttLib import TTFont
cmaps = [set(TTFont(f).getBestCmap()) for f in glob.glob("resources/fonts/*.ttf")]
common = set.intersection(*cmaps)
bad = 0
for p in sorted(glob.glob("src/app/*.cpp") + glob.glob("src/app/*.h") + glob.glob("src/core/*.cpp")):
    for n, line in enumerate(open(p, encoding="utf-8"), 1):
        for m in re.finditer(r'"((?:[^"\\\n]|\\.)*)"(_u)?', line):
            text, u = m.group(1), m.group(2)
            if line.lstrip().startswith("//"): continue
            if any(ord(c) > 127 for c in text):
                if not u and "/core/" not in p:
                    print(f"{p}:{n}: non-ASCII text without _u: {text}"); bad += 1
                for c in text:
                    if ord(c) > 127 and ord(c) not in common:
                        print(f"{p}:{n}: '{c}' (U+{ord(c):04X}) is not in every built-in font"); bad += 1
print("text check:", "ok" if bad == 0 else f"{bad} problem(s)")
sys.exit(1 if bad else 0)
