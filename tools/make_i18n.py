#!/usr/bin/env python3
"""web/i18n/*.json: the strings of Squirrel Panel that the page uses, and our own (tools/strings.json).

make_i18n.py FOLDER_OF_SQUIRREL_PANEL   takes them from its Resources/*.lproj/Localizable.strings
make_i18n.py --check                    only looks whether every string the page uses is there
"""
import json, pathlib, re, sys
root = pathlib.Path(__file__).resolve().parent.parent
own = json.loads((root / "tools/strings.json").read_text("utf-8"))
js = (root / "web/app.js").read_text("utf-8")
c = "".join(p.read_text("utf-8") for p in (root / "src").glob("*.c"))
used = set(re.findall(r'"([a-zA-Z]+(?:\.[A-Za-z0-9_]+)+)[|"]', js + c))
prefixes = tuple(set(re.findall(r'"([a-zA-Z]+\.(?:[A-Za-z0-9]+\.)*)"', js)))  # t("nav." + page)
langs = ["en", "zh-Hans", "zh-Hant"]
if sys.argv[1] != "--check":
    for i, l in enumerate(langs):
        s = (pathlib.Path(sys.argv[1]) / f"Resources/{l}.lproj/Localizable.strings").read_text("utf-8")
        d = {}
        for k, v in re.findall(r'^"?([\w.]+)"?\s*=\s*"((?:[^"\\]|\\.)*)";', s, re.M):
            n = iter(range(9))
            v = re.sub(r"\\(.)", lambda m: {"n": "\n", "t": "\t"}.get(m[1], m[1]), v)
            v = re.sub(r"%(?:(\d)\$)?[@d]", lambda m: "{%d}" % (int(m[1]) - 1 if m[1] else next(n)), v)
            if k in used or k.startswith(prefixes) or (k + ".detail") in used: d[k] = v
        d.update({k: v[i] for k, v in own.items()})
        (root / f"web/i18n/{l}.json").write_text(json.dumps(d, ensure_ascii=False, indent=0, sort_keys=True) + "\n", "utf-8")
have = [json.loads((root / f"web/i18n/{l}.json").read_text("utf-8")) for l in langs]
known = {k.split(".")[0] for k in have[0]}
missing = sorted(k for k in used if k.split(".")[0] in known and not all(k in h for h in have) and not re.search(r"\.(yaml|txt|json|dict|png|lua|exe|js|h|scheme)$", k))
print("strings:", [len(h) for h in have], "missing:", missing or "none")
sys.exit(bool(missing) or len({frozenset(h) for h in have}) != 1)
