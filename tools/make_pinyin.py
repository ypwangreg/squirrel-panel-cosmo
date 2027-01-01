#!/usr/bin/env python3
"""data/pinyin.txt from Unicode's Unihan_Readings.txt: one line per syllable, its characters after it."""
import sys, unicodedata, collections
t = collections.defaultdict(list)
for line in open(sys.argv[1], encoding="utf-8"):
    f = line.rstrip("\n").split("\t")
    if len(f) != 3 or f[1] != "kMandarin": continue
    s = unicodedata.normalize("NFD", f[2].split()[0]).replace("u\u0308", "v")
    s = "".join(c for c in s if c.isascii() and c.isalpha())
    t[s].append(chr(int(f[0][2:], 16)))
with open(sys.argv[2], "w", encoding="utf-8") as o:
    for s in sorted(t): o.write(s + "\t" + "".join(t[s]) + "\n")
