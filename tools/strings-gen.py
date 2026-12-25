#!/usr/bin/env python3
"""Megler's own texts in every language it has, as a header the build compiles in (docs/I18N.md).

    python tools/strings-gen.py OUT.h

Reads app/Megler/strings/<tag>.json -- one file per language, a JSON object of key to text, a plural a JSON object of its
CLDR categories ("one", "few", "many", "other") to texts -- and writes OUT.h, which shell/Text.cpp includes: each
language's entries sorted by key (a plural's forms as "key#category"), and the languages, English first. tools/build-appx.sh
writes it into its object folder, tools/report-test.sh into its own; it is never in the repository, and is written only
when it changes (the one object that includes it is then compiled again).

What it refuses: a file that is not JSON, a key or a text that is not a string (or a plural's object of strings), a key
twice. Whether every language has every key, the same placeholders and the plural forms it needs is the tests' to say
(core/tests/mg_report_windows.cpp, testText): a key a language lacks is shown in English meanwhile.
"""

import json
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STRINGS = os.path.join(ROOT, "app", "Megler", "strings")
# The order Settings lists them in; a file of another language comes after these.
ORDER = ["en", "ru", "de", "es", "pt-BR", "fr", "vi", "zh-CN"]
CATEGORIES = ("zero", "one", "two", "few", "many", "other")


def c_literal(text):
    """A C string literal of UTF-8 bytes, every byte not plain ASCII as an octal escape (which takes no more than three
    digits, so the character after it cannot be read into it), in pieces short enough for any compiler."""
    pieces, piece = [], []
    for b in text.encode("utf-8"):
        if b == 0x5C:
            piece.append("\\\\")
        elif b == 0x22:
            piece.append('\\"')
        elif b == 0x0A:
            piece.append("\\n")
        elif b == 0x09:
            piece.append("\\t")
        elif 0x20 <= b < 0x7F and b != 0x3F:  # ('?' too: no trigraph can form)
            piece.append(chr(b))
        else:
            piece.append("\\%03o" % b)
        if len(piece) >= 1500:
            pieces.append('"' + "".join(piece) + '"')
            piece = []
    if piece or not pieces:
        pieces.append('"' + "".join(piece) + '"')
    return "\n        ".join(pieces)


def load(path):
    def no_twice(pairs):
        seen = {}
        for k, v in pairs:
            if k in seen:
                raise ValueError("the key %r twice" % k)
            seen[k] = v
        return seen

    with open(path, encoding="utf-8-sig") as f:
        data = json.load(f, object_pairs_hook=no_twice)
    if not isinstance(data, dict):
        raise ValueError("not a JSON object")
    entries = []
    for key, value in data.items():
        if not key or "#" in key:
            raise ValueError("the key %r: keys are not empty and have no '#'" % key)
        if isinstance(value, str):
            entries.append((key, value))
        elif isinstance(value, dict) and value:
            for category, form in value.items():
                if category not in CATEGORIES or not isinstance(form, str):
                    raise ValueError("the plural %r: its forms are strings under %s" % (key, ", ".join(CATEGORIES)))
                entries.append((key + "#" + category, form))
        else:
            raise ValueError("the key %r: a text, or a plural's object of forms" % key)
    entries.sort(key=lambda e: e[0].encode("utf-8"))
    return entries


def main():
    if len(sys.argv) != 2:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    out_path = sys.argv[1]
    tags = [name[:-5] for name in os.listdir(STRINGS) if name.endswith(".json")]
    if "en" not in tags:
        print("app/Megler/strings has no en.json, the texts' source", file=sys.stderr)
        return 2
    tags.sort(key=lambda t: (ORDER.index(t) if t in ORDER else len(ORDER), t))
    lines = [
        "// Written by tools/strings-gen.py from app/Megler/strings/*.json for this build: never edited, never in the repository.",
        "#pragma once",
        "namespace megler::app::i18n::data {",
        "struct Entry { const char* key; const char* value; };",
        "struct Language { const char* tag; const Entry* entries; unsigned count; };",
    ]
    names = []
    for i, tag in enumerate(tags):
        try:
            entries = load(os.path.join(STRINGS, tag + ".json"))
        except (ValueError, json.JSONDecodeError) as e:
            print("app/Megler/strings/%s.json: %s" % (tag, e), file=sys.stderr)
            return 1
        name = "lang%d" % i
        names.append((tag, name, len(entries)))
        lines.append("static const Entry %s[] = {" % name)
        for key, value in entries:
            lines.append("    {%s,\n        %s}," % (c_literal(key), c_literal(value)))
        lines.append("};")
    lines.append("static const Language languages[] = {")
    for tag, name, count in names:
        lines.append('    {"%s", %s, %d},' % (tag, name, count))
    lines.append("};")
    lines.append("} // namespace megler::app::i18n::data")
    text = "\n".join(lines) + "\n"
    old = None
    if os.path.exists(out_path):
        with open(out_path, encoding="utf-8") as f:
            old = f.read()
    if text != old:
        with open(out_path, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
    print("    texts: %s" % ", ".join("%s (%d)" % (tag, count) for tag, _, count in names))
    return 0


if __name__ == "__main__":
    sys.exit(main())
