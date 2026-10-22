#!/usr/bin/env python3
"""Файл здоровья для проверки экрана «Здоровье» (D-88): profile1_health.csv
с сессиями ЗЗ-3 за 70 дней — норма, тренд и последняя сессия заданного вида.

    tools/helpers/health_fixture.py ПАПКА [usual|worse|doctor|better]

Сессии — по одной вечером, 60 ответов около 250 мс с разбросом; медиана
растёт на 0,2 мс в день (тренд); последняя — по второму аргументу: worse —
медленнее на 60 мс и 6 провалов, doctor — три последних дня так же, better
— быстрее на 40 мс. Дата последней — сегодня. Файл профиля не трогается.
"""

import datetime
import random
import sys
from pathlib import Path

HEADER = (
    "# DP AIM Trainer health v1\n"
    "# s,date,time,protocol,series,complete,slow_frames_pct,raw_input,focus_lost,resized,"
    "survey,sleep_h,sleepiness,caffeine,alcohol,unwell,hardware\n"
    "# p,kind,signal_ns,click_ns,reaction_ms,net_ms,display_ms,input_ms,correction_ms,button,"
    "raw\n"
)
KEY = "Linux; screen; 60 Hz; 1024x768; raw no; set -"


def session(when: datetime.datetime, base: float, lapses: int, rng: random.Random) -> str:
    out = [f"s,{when:%Y-%m-%d},{when:%H:%M:%S},3min,1,1,0.1,0,0,0,0,,,,,,{KEY}\n"]
    t = 1_000_000_000
    for i in range(60):
        rt = 400.0 if i < lapses else max(150.0, rng.gauss(base, 25.0))
        click = t + int(rt * 1e6)
        out.append(f"p,response,{t},{click},{rt:.1f},{rt:.1f},0,0,0,left,0\n")
        t = click + 2_000_000_000
    return "".join(out)


def main() -> None:
    folder = Path(sys.argv[1])
    kind = sys.argv[2] if len(sys.argv) > 2 else "usual"
    rng = random.Random(20261022)
    today = datetime.datetime.now().replace(hour=20, minute=0, second=0, microsecond=0)
    days = 70
    text = [HEADER]
    for d in range(days, -1, -1):
        when = today - datetime.timedelta(days=d)
        base = 250.0 + 0.2 * (days - d)
        lapses = 0
        last_days = 3 if kind == "doctor" else 1
        if d < last_days and kind in ("worse", "doctor"):
            base += 60.0
            lapses = 6
        elif d == 0 and kind == "better":
            base -= 40.0
        text.append(session(when, base, lapses, rng))
    (folder / "profile1_health.csv").write_text("".join(text), encoding="utf-8")


if __name__ == "__main__":
    main()
