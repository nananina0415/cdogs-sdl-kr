"""Compare the extracted English text and its call sites with the source snapshot."""

import argparse
import ast
import json
from pathlib import Path
import re
import struct
import subprocess
import sys
import unittest


ROOT = Path(__file__).resolve().parents[2]
BASELINE = "5e024f1743f8cd5500f1aebfb4822a599ee5855a"
EXTRACTION = "d70fbda22d6e1575cfed0250a7723a3ff25fd4c3"
CATALOG = ROOT / "src/cdogs/text_catalog.h"
RESOURCE_PREFIX = "@cdogs:"
C_STRING = r'"(?:[^"\\]|\\.)*"'
C_TOKEN = re.compile(
    rf'{C_STRING}|//[^\n]*|/\*[\s\S]*?\*/|\'(?:[^\'\\]|\\.)*\'|\bTXT_[A-Z0-9_]+\b'
)


def git(*arguments):
    return subprocess.run(
        ["git", "-C", str(ROOT), *arguments], check=True, stdout=subprocess.PIPE
    ).stdout


def c_string_bytes(literal):
    escaped = "".join(
        char if char.isascii() else "".join(f"\\{byte:03o}" for byte in char.encode("utf-8"))
        for char in literal
    )
    return ast.literal_eval("b" + escaped)


def read_catalog():
    catalog = CATALOG.read_text(encoding="utf-8")
    macros = dict(re.findall(rf"^#define (TXT_[A-Z0-9_]+) ({C_STRING})$", catalog, re.M))
    resources = {
        RESOURCE_PREFIX + key: c_string_bytes(value)
        for key, value in re.findall(
            rf"^CDOGS_DATA_TEXT\(([A-Z0-9_]+), ({C_STRING})\)$", catalog, re.M
        )
    }
    return macros, resources


def remove_display_wrappers(source):
    source = re.sub(
        r"^#include <cdogs/(?:text_catalog|text)\.h>\n", "", source, flags=re.M
    )
    source = source.replace("GetDisplayText(", "GetString(")
    source = source.replace("LoadDisplayText(", "LoadStr(")
    while match := re.search(r"\bText(?:ItemName|OptionValue)\(", source):
        depth = 1
        end = match.end()
        while depth:
            depth += (source[end] == "(") - (source[end] == ")")
            end += 1
        source = source[:match.start()] + source[match.end():end - 1] + source[end:]
    source = source.replace(
        '\tconst char *name = TextOptionLabel(c->Name);\n'
        '\tif (!name)\n\t{\n\t\tCamelToTitle(nameBuf, c->Name);\n'
        '\t\tname = nameBuf;\n\t}',
        '\tCamelToTitle(nameBuf, c->Name);',
    )
    for argument in ("(int *)&c->u.Int.Value", "(int *)&c->u.Enum.Value", "&c->u.Bool.Value"):
        source = source.replace(f"name, {argument}", f"nameBuf, {argument}")
    source = source.replace(
        "buf[strlen(buf) - 1] = '\\0';\n\t\tchar *str = TextCopyData(buf);",
        "char *str;\n\t\tCSTRDUP(str, buf);\n\t\tstr[strlen(buf) - 1] = '\\0';",
    )
    for output, argument in (
        ("credit.name", "nameBuf"),
        ("credit.message", "buf + 1"),
        ("*title", "setting.title"),
        ("dest->Title", "src->title"),
        ("dest->Description", "src->description"),
        ("e.u.Menu.Text", "quiz->question"),
        ("m.Text", "quiz->answers[j]"),
    ):
        source = source.replace(
            f"{output} = TextCopyData({argument});", f"CSTRDUP({output}, {argument});"
        )
    return source


class TextCatalogRegression(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.macros, cls.resources = read_catalog()
        paths = git("ls-tree", "-r", "-z", "--name-only", BASELINE).decode("utf-8")
        cls.paths = paths.rstrip("\0").split("\0")

    def test_영문_문구와_원래_호출부가_일치한다(self):
        checked = 0
        for name in self.paths:
            if not name.startswith("src/") or not name.endswith(".c"):
                continue
            data = git("show", f"{EXTRACTION}:{name}")
            if not any(marker in data for marker in (
                b"<cdogs/text_catalog.h>", b"<cdogs/text.h>", b"GetDisplayText(", b"LoadDisplayText("
            )) or name == "src/cdogs/json_utils.c":
                continue
            source = data.decode("utf-8").replace("\r\n", "\n")
            with self.subTest(file=name):
                restored = C_TOKEN.sub(
                    lambda token: self.macros.get(token[0], token[0]),
                    remove_display_wrappers(source),
                )
                original = git("show", f"{BASELINE}:{name}").decode("utf-8").replace("\r\n", "\n")
                self.assertEqual(restored, original)
                checked += 1
        self.assertGreater(checked, 0)

    def restore_json(self, value):
        if isinstance(value, dict):
            return {key: self.restore_json(item) for key, item in value.items()}
        if isinstance(value, list):
            return [self.restore_json(item) for item in value]
        if isinstance(value, str) and value.startswith(RESOURCE_PREFIX):
            return self.resources[value].decode("utf-8")
        return value

    def test_캠페인과_아이템_데이터의_문구와_식별자가_유지된다(self):
        for name in self.paths:
            if not name.startswith(("data/", "missions/", "dogfights/")):
                continue
            if Path(name).name not in (
                "campaign.json", "missions.json", "guns.json", "pickups.json",
                "ammo.json", "character_classes.json",
            ):
                continue
            with self.subTest(file=name):
                current = json.loads((ROOT / name).read_bytes())
                original = json.loads(git("show", f"{BASELINE}:{name}"))
                self.assertEqual(self.restore_json(current), original)

    def test_이름_생성_단어와_크레딧의_순서와_문구가_유지된다(self):
        reference = re.compile(rb"@cdogs:[A-Z0-9_]+")
        for name in ("data/prefixes.txt", "data/suffixes.txt", "data/suffixnames.txt", "doc/CREDITS"):
            with self.subTest(file=name):
                source = (ROOT / name).read_bytes().replace(b"\r\n", b"\n")
                original = git("show", f"{BASELINE}:{name}").replace(b"\r\n", b"\n")
                restored = reference.sub(lambda key: self.resources[key[0].decode("ascii")], source)
                self.assertEqual(restored, original)

    def test_퀴즈의_문항_보기와_정답_표시가_유지된다(self):
        name = "data/.wolf3d/N3Ddata.cdogscpn/language.enu"
        current = (ROOT / name).read_text(encoding="utf-8")
        original = git("show", f"{BASELINE}:{name}").decode("utf-8").replace("\r\n", "\n")
        restored = re.sub(
            r'"(@cdogs:NOAH_QUIZ_[A-Z0-9]+)"',
            lambda key: json.dumps(self.resources[key[1]].decode("utf-8"), ensure_ascii=False),
            current,
        )
        self.assertEqual(restored, original)

    def test_구형_캠페인의_문구와_맵_데이터가_유지된다(self):
        for name in self.paths:
            if not name.startswith("missions/") or not name.endswith(".cpn"):
                continue
            with self.subTest(file=name):
                original = git("show", f"{BASELINE}:{name}")
                current = (ROOT / name).read_bytes()
                if original.lstrip().startswith(b"{"):
                    self.assertEqual(self.restore_json(json.loads(current)), json.loads(original))
                    continue
                restored = bytearray(current)
                fields = [(8, 40), (88, 200)]
                mission_count = struct.unpack_from("<I", original, 288)[0]
                for mission in range(mission_count):
                    start = 292 + 1324 * mission
                    fields.extend(((start, 60), (start + 60, 400)))
                    count = struct.unpack_from("<I", original, start + 524)[0]
                    fields.extend((start + 528 + 80 * objective, 60) for objective in range(count))
                for offset, width in fields:
                    end = offset + width
                    key = current[offset:end].split(b"\0", 1)[0]
                    if key.startswith(RESOURCE_PREFIX.encode("ascii")):
                        expected = original[offset:end].split(b"\0", 1)[0]
                        self.assertEqual(self.resources[key.decode("ascii")], expected)
                        restored[offset:offset + len(key) + 1] = original[offset:offset + len(key) + 1]
                self.assertEqual(restored, original)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--baseline", default=BASELINE)
    args, unittest_args = parser.parse_known_args()
    BASELINE = args.baseline
    unittest.main(argv=[sys.argv[0], *unittest_args])
