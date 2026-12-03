import ast
import json
from pathlib import Path
import re
import sys


STRING = r'"(?:[^"\\]|\\.)*"'
ROW = re.compile(
    rf"^#define (TXT_\w+) ({STRING})$|"
    rf"^CDOGS_(DATA_TEXT|ITEM_TEXT|OPTION_LABEL|OPTION_VALUE)"
    rf"\((\w+|{STRING}), ({STRING})\)$",
    re.M,
)


def read_catalog(path):
    result = {}
    for match in ROW.finditer(path.read_text(encoding="utf-8")):
        ui, literal, kind, key, value = match.groups()
        key = ("UI", ui) if ui else (kind, key)
        if key in result:
            raise ValueError(f"Duplicate text key {key}")
        result[key] = ast.literal_eval(literal if ui else value)
    return result


def literal(value):
    return json.dumps(value, ensure_ascii=False)


def main(english, korean, output):
    originals = read_catalog(english)
    translations = read_catalog(korean)
    if not originals or originals.keys() != translations.keys():
        raise ValueError("The English and Korean catalogs have different keys")
    ui_texts = {}
    display_texts = {}
    for (kind, key), original in originals.items():
        translated = translations[kind, key]
        if original == translated:
            continue
        if kind == "UI":
            ui_texts[key] = translated
        display_texts.setdefault(original, translated)
    rows = []
    for table, strings in (("uiTextsKo", ui_texts), ("displayTextsKo", display_texts)):
        rows.append(f"static const struct TextEntry {table}[] = {{")
        for key, text in sorted(strings.items(), key=lambda row: row[0].encode("utf-8")):
            rows.append(f"    {{{literal(key)}, {literal(text)}}},")
        rows.append("};")
    output.write_text("\n".join(rows) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main(*map(Path, sys.argv[1:]))
