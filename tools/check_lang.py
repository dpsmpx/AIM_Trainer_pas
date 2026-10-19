#!/usr/bin/env python3
"""Полнота перевода интерфейса (D-54): у каждой русской строки в коде —
английская в таблице src/core/lang_en.cpp.

Строка в коде — литерал C++ с кириллицей (соседние литералы склеиваются,
как у компилятора). Не требуют перевода строки вызова, где есть SDL_Log
(журнал), и строки вызова с пометкой «не переводится» в комментарии — в
нём самом или в комментариях прямо над ним (журнал, отладочный заголовок,
файлы). Таблица — пары {"русская", "английская"}; строка таблицы, которой
нет в коде, и повтор — тоже ошибка.

  python3 tools/check_lang.py          проверка; код возврата 1 — есть находки
  python3 tools/check_lang.py --list   строки без перевода — по одной, для таблицы
"""

import re
import signal
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "src"
TABLE = SRC / "core" / "lang_en.cpp"
CYRILLIC = re.compile(r"[А-Яа-яЁё]")
MARK = re.compile(r"не переводится", re.IGNORECASE)


def tokens(text):
    """Литералы, комментарии и знаки ; { } , — с номерами строк."""
    out = []
    i = 0
    line = 1
    n = len(text)
    while i < n:
        c = text[i]
        if c == "\n":
            line += 1
            i += 1
        elif text.startswith("//", i):
            end = text.find("\n", i)
            end = n if end < 0 else end
            out.append(("comment", text[i:end], line))
            i = end
        elif text.startswith("/*", i):
            end = text.find("*/", i + 2)
            end = n if end < 0 else end + 2
            out.append(("comment", text[i:end], line))
            line += text.count("\n", i, end)
            i = end
        elif c == '"':
            j = i + 1
            while j < n and text[j] != '"':
                j += 2 if text[j] == "\\" else 1
            out.append(("str", text[i + 1:j], line))
            i = j + 1
        elif c == "'":
            j = i + 1
            while j < n and text[j] != "'":
                j += 2 if text[j] == "\\" else 1
            i = j + 1
        elif c in ";{},":
            out.append((c, c, line))
            i += 1
        elif c.isdigit():
            # Число целиком, с разделителями разрядов «1'000'000»: их «'» —
            # не начало символьного литерала.
            m = re.match(r"\d(?:[\w.]|'(?=\w))*", text[i:])
            i += len(m.group(0))
        else:
            m = re.match(r"[A-Za-z_]\w*", text[i:])
            if m:
                out.append(("id", m.group(0), line))
                i += len(m.group(0))
            else:
                # Любой другой знак разрывает склейку литералов: «? "а" : "б"».
                if not c.isspace():
                    out.append(("op", c, line))
                i += 1
    return out


def joined(toks):
    """Соседние литералы — одной строкой, как у компилятора."""
    out = []
    for t in toks:
        if t[0] == "str" and out and out[-1][0] == "str":
            out[-1] = ("str", out[-1][1] + t[1], out[-1][2])
        else:
            out.append(t)
    return out


def statements(toks):
    """Вызовы и объявления: токены между ; { }, с комментариями над ними.
    Комментарий за ; на той же строке — того вызова, что кончился."""
    groups = []
    current = []
    end_line = 0
    for t in toks:
        if t[0] in ";{}":
            if current:
                groups.append(current)
            current = []
            end_line = t[2]
        elif t[0] == "comment" and not current and groups and t[2] == end_line:
            groups[-1].append(t)
        else:
            current.append(t)
    if current:
        groups.append(current)
    return groups


def code_strings(path):
    """Русские строки файла, которым нужен перевод: (строка, номер строки)."""
    text = path.read_text(encoding="utf-8")
    found = []
    for group in statements(joined(tokens(text))):
        ids = {t[1] for t in group if t[0] == "id"}
        marked = any(t[0] == "comment" and MARK.search(t[1]) for t in group)
        if "SDL_Log" in ids or marked:
            continue
        for t in group:
            if t[0] == "str" and CYRILLIC.search(t[1]):
                found.append((t[1], t[2]))
    return found


def table_pairs():
    """Пары таблицы перевода: (русская, английская, номер строки)."""
    toks = [t for t in joined(tokens(TABLE.read_text(encoding="utf-8"))) if t[0] != "comment"]
    pairs = []
    for i in range(len(toks) - 4):
        a, b, c, d, e = toks[i:i + 5]
        if a[0] == "{" and b[0] == "str" and c[0] == "," and d[0] == "str" and e[0] == "}":
            pairs.append((b[1], d[1], b[2]))
    return pairs


def main():
    signal.signal(signal.SIGPIPE, signal.SIG_DFL)
    sources = [p for p in sorted(SRC.rglob("*")) if p.suffix in (".h", ".cpp") and p != TABLE]
    used = {}
    for path in sources:
        for value, line in code_strings(path):
            used.setdefault(value, f"{path.relative_to(ROOT)}:{line}")
    pairs = table_pairs() if TABLE.exists() else []
    table = {}
    problems = []
    for ru, en, line in pairs:
        if ru in table:
            problems.append(f"{TABLE.relative_to(ROOT)}:{line}: строка дважды: {ru}")
        table[ru] = en
        if not en:
            problems.append(f"{TABLE.relative_to(ROOT)}:{line}: пустой перевод: {ru}")
    missing = [(where, value) for value, where in used.items() if value not in table]
    if "--list" in sys.argv:
        for _, value in missing:
            print(value)
        return 0
    for where, value in missing:
        problems.append(f"{where}: нет перевода: {value}")
    for ru, _, line in pairs:
        if ru not in used:
            problems.append(f"{TABLE.relative_to(ROOT)}:{line}: строки нет в коде: {ru}")
    for p in problems:
        print(p)
    print(f"check_lang: строк интерфейса — {len(used)}, в таблице — {len(table)}, "
          f"находок — {len(problems)}")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
