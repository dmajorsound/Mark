#!/usr/bin/env python3
"""The language check (runs in CI and before every push).

1. Collects every text that MARK shows: T("..."), TF("..."), tr("..."), trf("..."), N("..."), the hints
   (setup(button, "...") and .set("hint", "...")) and the check labels (add("id", "Label", ...)).
2. Every one of them needs a German line in resources/i18n/de.txt:   "English" = "Deutsch"
3. Lists texts in the app that look like words shown to the user but are not wrapped (a forgotten T()).
   A line can say  // i18n: no  when its texts are not for people (keys, file names, CSV headers ...).

  python3 tools/check_i18n.py            the check (exit 1 on a problem)
  python3 tools/check_i18n.py --missing  only the texts without German, in de.txt format (to fill in)
"""
import os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = [os.path.join(ROOT, d) for d in ("src/core", "src/app", "src/media", "src/speech")]
TABLE = os.path.join(ROOT, "resources/i18n/de.txt")

LIT = r'"((?:[^"\\]|\\.)*)"(?:_u)?'


def unescape(s):
    return s.encode("utf-8").decode("unicode_escape").encode("latin-1").decode("utf-8") if "\\" in s else s


def strip_comments(line):
    # drop // comments that are not inside a string
    out, q, i = "", False, 0
    while i < len(line):
        c = line[i]
        if c == '"' and (i == 0 or line[i - 1] != "\\"):
            q = not q
        if not q and line.startswith("//", i):
            break
        out += c
        i += 1
    return out


def call_args(text, start):
    """the text inside the parentheses that open at text[start] (balanced, strings respected)"""
    depth, i, q = 0, start, False
    while i < len(text):
        c = text[i]
        if c == '"' and text[i - 1] != "\\":
            q = not q
        elif not q:
            if c == "(":
                depth += 1
            elif c == ")":
                depth -= 1
                if depth == 0:
                    return text[start + 1:i]
        i += 1
    return ""


def first_arg(args):
    depth, q = 0, False
    for i, c in enumerate(args):
        if c == '"' and (i == 0 or args[i - 1] != "\\"):
            q = not q
        elif not q:
            if c in "([{":
                depth += 1
            elif c in ")]}":
                depth -= 1
            elif c == "," and depth == 0:
                return args[:i]
    return args


def collect():
    keys = {}   # text -> first place
    files = []
    for d in SRC:
        for f in sorted(os.listdir(d)):
            if f.endswith((".cpp", ".h", ".mm")):
                files.append(os.path.join(d, f))
    for path in files:
        text = open(path, encoding="utf-8").read()
        rel = os.path.relpath(path, ROOT)
        for m in re.finditer(r'(?<![A-Za-z0-9_])(T|TF|tr|trf|N)\(', text):
            if m.group(1) in ("T", "TF", "tr", "trf", "N"):
                args = call_args(text, m.end() - 1)
                part = first_arg(args) if m.group(1) in ("TF", "trf") else args
                for s in re.findall(LIT, part):
                    if re.search(r"[A-Za-z]", s):
                        keys.setdefault(unescape(s), rel)
        for m in re.finditer(r'(?<![A-Za-z0-9_])setup\(\s*[A-Za-z_][A-Za-z0-9_.]*\s*,', text):
            args = call_args(text, text.index("(", m.start()))
            rest = args[args.index(",") + 1:]
            for s in re.findall(LIT, first_arg(rest)):
                if re.search(r"[A-Za-z]{2}", s):
                    keys.setdefault(unescape(s), rel)
        for m in re.finditer(r'\.set\("hint",\s*', text):
            args = call_args(text, text.rindex("(", 0, m.end()))
            rest = args[args.index(",") + 1:]
            for s in re.findall(LIT, first_arg(rest)):
                if re.search(r"[A-Za-z]{2}", s):
                    keys.setdefault(unescape(s), rel)
        if rel.endswith("Preset.cpp"):
            for m in re.finditer(r'add\("[a-z0-9]+",\s*' + LIT, text):
                keys.setdefault(unescape(m.group(1)), rel)
    return keys, files


def load_table():
    t = {}
    if not os.path.exists(TABLE):
        return t
    for line in open(TABLE, encoding="utf-8"):
        m = re.match(r'\s*' + LIT + r'\s*=\s*' + LIT + r'\s*$', line.rstrip("\n"))
        if m:
            t[unescape(m.group(1))] = unescape(m.group(2))
    return t


# words that make a text look like it is meant for people
def looks_shown(s):
    if not re.search(r"[A-Za-z]{2,}", s):
        return False
    if re.fullmatch(r"[a-z0-9_.\-/]+", s):        # keys, ids, file names
        return False
    if re.fullmatch(r"[A-Za-z0-9_]+", s) and not re.match(r"[A-Z][a-z]", s):
        return False
    if s.startswith(("http", "#", "*.", ".", "%", "{", "<", "@")) or "://" in s:
        return False
    return True


SKIP_LINE = re.compile(r'i18n: no|#include|getValue\(|setValue\(|setProperty\(|getProperty\(|hasProperty\(|\[\s*"|'
                       r'getProperties\(\)\.(set|contains|remove)\("(?!hint)|getChildFile\(|== "|!= "|JSON|DBG\(|jassert|std::printf|'
                       r'withFileExtension|hasFileExtension|launchInDefaultBrowser|juce::URL|static_assert|extern "C"|\.find\("|addEntry')


def unwrapped(files):
    out = []
    for path in files:
        rel = os.path.relpath(path, ROOT)
        # Feedback.cpp writes the student's sheet in both languages itself; SheetLayout.cpp is mostly CSS
        if not rel.startswith("src/app") or rel.endswith(("Pdf_other.cpp", "SpellCheck_other.cpp", "Lang.h", "Feedback.cpp", "SheetLayout.cpp", "Texts.cpp")):
            continue
        text = open(path, encoding="utf-8").read()
        # blank out the wrapped calls, then look at what is left
        def blank(m):
            return " " * len(m.group(0))
        for name in ("T", "TF", "tr", "trf", "N"):
            pos = 0
            while True:
                m = re.compile(r'(?<![A-Za-z0-9_])' + name + r'\(').search(text, pos)
                if not m:
                    break
                args = call_args(text, m.end() - 1)
                end = m.end() + len(args) + 1
                text = text[:m.start()] + " " * (end - m.start()) + text[end:]
                pos = m.start() + 1
        for m in list(re.finditer(r'(?<![A-Za-z0-9_])setup\(', text)) + list(re.finditer(r'\.set\("hint",', text)):
            start = text.index("(", m.start())
            args = call_args(text, start)
            text = text[:start] + " " * (len(args) + 2) + text[start + len(args) + 2:]
        for n, line in enumerate(text.split("\n"), 1):
            if SKIP_LINE.search(line):
                continue
            line = strip_comments(line)
            for s in re.findall(LIT, line):
                if looks_shown(s):
                    out.append(f"{rel}:{n}: {s}")
    return out


def main():
    keys, files = collect()
    table = load_table()
    missing = [k for k in keys if k not in table]
    if "--missing" in sys.argv:
        for k in missing:
            print('"%s" = ""' % k.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n"))
        return 0
    problems = 0
    for k in missing:
        print(f"no German for {keys[k]}: {k}")
        problems += 1
    for u in unwrapped(files):
        print("not translated (wrap in T()):", u)
        problems += 1
    # switching German -> English while MARK runs turns the German on screen back into English
    # (src/core/I18n.cpp retranslate): one German text may stand for several English texts only when
    # they differ in capitals alone, else a button can come back as the wrong word ("Prüfen": Review / Check it).
    # Texts with {1} are filled in and never turned back, so they may share. When one English text is the
    # German word itself ("Marker" = "Marker" / "Markers", "OK" / "Pass"), that one is always picked: allowed.
    by_de = {}
    for en, de in table.items():
        if "{" not in en:
            by_de.setdefault(de, set()).add(en)
    for de, ens in sorted(by_de.items()):
        if len({e.lower() for e in ens}) > 1 and de not in ens:
            print(f'one German text for different English texts: "{de}" = ' + " / ".join(f'"{e}"' for e in sorted(ens)))
            problems += 1
    unused = [k for k in table if k not in keys]
    print(f"language check: {len(keys)} texts, {len(table)} in de.txt, {len(unused)} unused, {problems} problem(s)")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
