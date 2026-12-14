#!/usr/bin/env python3
"""Incorpora i file dell'interfaccia web (cartella ui/) in un header C++: l'exe non ha bisogno di file esterni."""
import os
import sys

src, out = sys.argv[1], sys.argv[2]
MIME = {".html": "text/html; charset=utf-8", ".js": "application/javascript; charset=utf-8",
        ".css": "text/css; charset=utf-8", ".svg": "image/svg+xml", ".ico": "image/x-icon", ".png": "image/png"}
lines = ["// generato da tools/embed.py: non modificare", "#pragma once", "#include <cstddef>", "",
         "struct UiFile { const char* path; const char* mime; const unsigned char* data; size_t size; };", ""]
entries = []
for i, name in enumerate(sorted(os.listdir(src))):
    p = os.path.join(src, name)
    if not os.path.isfile(p):
        continue
    data = open(p, "rb").read()
    if name == "index.html": data = data.replace(b"@VERSION@", open("VERSION","rb").read().strip())
    body = ",".join(str(b) for b in data)
    lines.append(f"static const unsigned char ui_f{i}[] = {{{body}}};")
    mime = MIME.get(os.path.splitext(name)[1].lower(), "application/octet-stream")
    entries.append(f'  {{"/{name}", "{mime}", ui_f{i}, {len(data)}}},')
lines.append("static const UiFile UI_FILES[] = {")
lines += entries
lines.append("  {nullptr, nullptr, nullptr, 0}};")
open(out, "w").write("\n".join(lines) + "\n")
