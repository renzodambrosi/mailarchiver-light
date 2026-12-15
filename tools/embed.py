#!/usr/bin/env python3
"""Incorpora i file dell'interfaccia web (cartella ui/) in un header C++: l'exe non ha bisogno di file esterni."""
import os
import re
import json
import sys

src, out = sys.argv[1], sys.argv[2]
MIME = {".html": "text/html; charset=utf-8", ".js": "application/javascript; charset=utf-8",
        ".css": "text/css; charset=utf-8", ".svg": "image/svg+xml", ".ico": "image/x-icon", ".png": "image/png"}
lines = ["// generato da tools/embed.py: non modificare", "#pragma once", "#include <cstddef>", "",
         "struct UiFile { const char* path; const char* mime; const unsigned char* data; size_t size; };", ""]
entries = []
# Build both locales from the same templates. Only static UI strings are
# translated. No archive data goes through these build-time substitutions.
def catalogue(name):
    with open(os.path.join(src, name), encoding="utf-8") as file:
        return json.load(file)

def english_page(page):
    labels = catalogue("en.json")
    def label(match):
        value = match.group().strip()
        return match.group().replace(value, labels[value]) if value in labels else match.group()
    tokens = r'(?<=>)[^<>]+(?=<)|(?<=title=")[^"]+|(?<=placeholder=")[^"]+|(?<=aria-label=")[^"]+'
    page = re.sub(tokens, label, page)
    return page.replace('lang="it"', 'lang="en"').replace('/static/app.js', '/static/app.en.js')

def english_script(script):
    strings = catalogue("en-js.json")
    tokens = "|".join(map(re.escape, sorted(strings, key=len, reverse=True)))
    return re.sub(tokens, lambda m: strings[m.group()], script)

assets = {}
for name in sorted(os.listdir(src)):
    p = os.path.join(src, name)
    if os.path.isfile(p) and os.path.splitext(name)[1] in MIME:
        assets[name] = open(p, "rb").read()
assets["index.html"] = assets["index.html"].replace(b"@VERSION@", open("VERSION","rb").read().strip())
assets["index.en.html"] = english_page(assets["index.html"].decode()).encode()
assets["app.en.js"] = english_script(assets["app.js"].decode()).encode()
for i, (name, data) in enumerate(assets.items()):
    body = ",".join(str(b) for b in data)
    lines.append(f"static const unsigned char ui_f{i}[] = {{{body}}};")
    mime = MIME.get(os.path.splitext(name)[1].lower(), "application/octet-stream")
    entries.append(f'  {{"/{name}", "{mime}", ui_f{i}, {len(data)}}},')
lines.append("static const UiFile UI_FILES[] = {")
lines += entries
lines.append("  {nullptr, nullptr, nullptr, 0}};")
open(out, "w").write("\n".join(lines) + "\n")
