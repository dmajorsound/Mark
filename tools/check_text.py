#!/usr/bin/env python3
# Every character MARK shows must be in its built-in fonts, and every text with a non-ASCII character must be read
# as UTF-8 ("..."_u). Otherwise Windows and macOS could show different or missing characters.
import glob, re, sys
from fontTools.ttLib import TTFont
cmaps = [set(TTFont(f).getBestCmap()) for f in glob.glob("resources/fonts/*.ttf")]
common = set.intersection(*cmaps)
bad = 0
def call_spans(text):
    """(start, end) of every T( TF( tr( trf( N( call, strings respected"""
    spans = []
    for m in re.finditer(r'(?<![A-Za-z0-9_])(T|TF|tr|trf|N)\(', text):
        depth, i, q = 0, m.end() - 1, False
        while i < len(text):
            c = text[i]
            if c == '"' and text[i - 1] != "\\": q = not q
            elif not q:
                if c == "(": depth += 1
                elif c == ")":
                    depth -= 1
                    if depth == 0: break
            i += 1
        spans.append((m.start(), i))
    return spans

for p in sorted(glob.glob("src/app/*.cpp") + glob.glob("src/app/*.h") + glob.glob("src/core/*.cpp")):
    whole = open(p, encoding="utf-8").read()
    spans = call_spans(whole)
    # a file that reads all its literals as UTF-8 itself says so (Texts.cpp: juce::String::fromUTF8 for every text)
    allUtf8 = "text-check: every literal is read as UTF-8" in whole
    offset = 0
    for n, line in enumerate(whole.split("\n"), 1):
        for m in re.finditer(r'"((?:[^"\\\n]|\\.)*)"(_u)?', line):
            text, u = m.group(1), m.group(2)
            if line.lstrip().startswith("//"): continue
            if any(ord(c) > 127 for c in text):
                pos = offset + m.start()
                # T("...") / TF / tr / trf / N read their text as UTF-8 themselves
                wrapped = any(a <= pos <= b for a, b in spans)
                if not u and not wrapped and not allUtf8 and "/core/" not in p:
                    print(f"{p}:{n}: non-ASCII text without _u: {text}"); bad += 1
                for c in text:
                    if ord(c) > 127 and ord(c) not in common:
                        print(f"{p}:{n}: '{c}' (U+{ord(c):04X}) is not in every built-in font"); bad += 1
        offset += len(line) + 1
# the German table: every character must be in the fonts too
for n, line in enumerate(open("resources/i18n/de.txt", encoding="utf-8"), 1):
    if line.lstrip().startswith("#"): continue
    for c in line.rstrip("\n"):
        if ord(c) > 127 and ord(c) not in common:
            print(f"resources/i18n/de.txt:{n}: '{c}' (U+{ord(c):04X}) is not in every built-in font"); bad += 1
print("text check:", "ok" if bad == 0 else f"{bad} problem(s)")
sys.exit(1 if bad else 0)
