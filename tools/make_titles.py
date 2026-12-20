#!/usr/bin/env python3
"""Builds ps2disc_cache.titles (serial -> game name) from the PCSX2 game database.

    python3 tools/make_titles.py GameIndex.yaml ps2disc_cache.titles
    python3 tools/make_titles.py --download ps2disc_cache.titles       # fetches GameIndex.yaml first

GameIndex.yaml is https://github.com/PCSX2/pcsx2/blob/master/bin/resources/GameIndex.yaml (PCSX2 is
GPL-3.0; the serials and titles in it come from sonyindex, serialstation, psxdatacenter and redump,
see the header of that file). The output has one game per line:

    SCES54219 Buzz! Junior - Jungle Party

the serial without the separators (upper case), one space, the title already in the form the plugin
uses for file names (clean() below is the same rule as clean_title() in src/plugin.c). Titles that
are not Latin text (no English name in the database) are left out: the plugin then falls back to the
volume label of the disc, and failing that to the serial.
"""
import re, sys, unicodedata, urllib.request

URL = "https://raw.githubusercontent.com/PCSX2/pcsx2/master/bin/resources/GameIndex.yaml"

def fix_mojibake(t):
    # "DÃ©fi" is UTF-8 that was read as Latin-1 once too often
    if re.search("[\u00c2\u00c3][\u0080-\u00bf]", t):
        try:
            return t.encode("latin-1").decode("utf-8")
        except (UnicodeEncodeError, UnicodeDecodeError):
            pass
    return t

def to_ascii(t):
    for a, b in (("\u2122", ""), ("\u00ae", ""), ("\u00a9", ""), ("\u2013", "-"), ("\u2014", "-"), ("\u2019", "'"), ("\u2018", "'"),
                 ("\u201c", ""), ("\u201d", ""), ("\u00d7", "x"), ("\u2026", "..."), ("\u00df", "ss"), ("\u00e6", "ae"), ("\u00c6", "AE"),
                 ("\u0153", "oe"), ("\u00f8", "o"), ("\u00d8", "O"), ("\u0142", "l"), ("\u0141", "L"), ("\u00f0", "d"), ("\u00fe", "th")):
        t = t.replace(a, b)
    return "".join(c for c in unicodedata.normalize("NFKD", t) if not unicodedata.combining(c))

def clean(raw):
    """The same rule as clean_title() in src/plugin.c."""
    out = []
    space = True
    for c in raw:
        if c == ":":
            if out and out[-1] != " ":
                out.append(" ")
            out.extend("- ")
            space = True
            continue
        if c == "[":
            c = "("
        elif c == "]":
            c = ")"
        elif c in "/\\_":
            c = " "
        if c == " ":
            if not space:
                out.append(" ")
                space = True
            continue
        if c == "." and not out:
            continue
        if (c.isascii() and c.isalnum()) or c in "-.()!&+,'":
            out.append(c)
            space = False
    t = "".join(out)
    return t.rstrip(" .")[:80].rstrip(" .")

def main(argv):
    if len(argv) == 3 and argv[1] == "--download":
        text = urllib.request.urlopen(URL, timeout=60).read().decode("utf-8")
        dst = argv[2]
    elif len(argv) == 3:
        text = open(argv[1], encoding="utf-8").read()
        dst = argv[2]
    else:
        sys.exit(__doc__)
    games = {}
    skipped = 0
    for key, body in re.findall(r'^([A-Z0-9]{4}-\d{5}):\n((?:  .*\n)+)', text, re.M):
        en = re.search(r'^  name-en: "(.*)"$', body, re.M)
        nm = re.search(r'^  name: "(.*)"$', body, re.M)
        raw = (en or nm)
        if not raw:
            continue
        raw = fix_mojibake(raw.group(1).replace('\\"', '"'))
        letters = [c for c in raw if c.isalpha()]
        if not letters or sum(1 for c in letters if ord(c) < 0x250) / len(letters) < 0.7:
            skipped += 1                       # Japanese, Chinese, Korean, ... with no English name
            continue
        title = clean(to_ascii(raw))
        if len(title) < 2:
            skipped += 1
            continue
        games[key.replace("-", "")] = title
    with open(dst, "w", encoding="ascii", newline="\n") as f:
        f.write("# PS2 serial -> game name, for ps2disc_cache. Built by tools/make_titles.py from the PCSX2 game\n")
        f.write("# database (GameIndex.yaml, GPL-3.0). Put lines of your own above this one: the first match wins.\n")
        for k in sorted(games):
            f.write("%s %s\n" % (k, games[k]))
    print("%d games written to %s (%d left out: no Latin title)" % (len(games), dst, skipped))

if __name__ == "__main__":
    main(sys.argv)
