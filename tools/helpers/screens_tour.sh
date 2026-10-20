#!/bin/bash
# Обход экранов C++-версии (D-27, D-43): с чистой папки игрока — туториал,
# каждый пункт меню, каждая панель, справка до конца, конструктор, каждый
# набор (отсчёт, замер, итог), реплей с итога и со страницы сценария, меню
# без эффектов — снимок каждого в КАТАЛОГ.
# Программа идёт с --text-check: надписи, которые не поместились в свой
# прямоугольник, — в конце, из журнала программы.
#
#   tools/helpers/screens_tour.sh КАТАЛОГ [condensed|mono]
#
# Второй аргумент — шрифт (настройка «Шрифт», по умолчанию condensed).
# Код выхода 1 — что-то не поместилось.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OUT="${1:?КАТАЛОГ для снимков}"
FONT="${2:-condensed}"
GUI="$ROOT/tools/gui.sh"
mkdir -p "$OUT"

gui() { "$GUI" port "$@"; }
shot() { gui shot "$OUT/$1.png"; }
bot() { timeout 30 python3 "$ROOT/tools/helpers/ref_bot.py" play :96 "$@" >/dev/null || true; }

gui stop >/dev/null 2>&1 || true
gui clean
AIM_PORT_ARGS=--text-check gui start >/dev/null
gui move 700 560
sleep 0.8
for step in 1 2 3 4; do
    shot "01_tutorial_$step"
    gui click 400 300
    sleep 0.3
done

if [ "$FONT" = mono ]; then
    # «Настройки» → строка «Шрифт» (core/layout.h: панель 590 px, ряд 8,
    # шаг 30).
    gui click 155 577
    sleep 0.3
    gui click 400 317
    gui key Escape
    sleep 0.3
fi

# Пункты меню: наборы и «Свой набор» — наведение; середина кнопки —
# 45 + i·25 (core/layout.h, preset_button).
for i in 0 1 2 3 4 5 6 7; do
    gui move 585 $(( 45 + i * 25 ))
    sleep 0.4
    shot "02_menu_item_$i"
done

# Кнопки внизу: середина кнопки — 55 + i·100, 577.
i=0
for name in help settings achievements history profiles; do
    gui click $(( 55 + i * 100 )) 577
    sleep 0.4
    shot "03_panel_$name"
    if [ "$name" = help ]; then
        gui key Page_Down Page_Down Page_Down
        sleep 0.3
        shot "03_panel_help_end"
    fi
    gui key Escape
    sleep 0.3
    i=$(( i + 1 ))
done

# Конструктор: как есть, со сменой цвета окна и с 3D (строка «Стимул» —
# первая, середина — y 157; «Сцена» у 3D — вторая, y 187).
gui click 585 220
sleep 0.4
shot 04_constructor
gui click 400 157
sleep 0.3
shot 04_constructor_screen
gui click 400 157
sleep 0.3
shot 04_constructor_peek
gui click 400 187
sleep 0.3
shot 04_constructor_yard
gui click 400 187
gui click 400 157
gui key Escape
sleep 0.3

# Наборы: отсчёт, замер, итог.
policies=(none lmb dual hover lmb none none)
for i in 0 1 2 3 4 5 6; do
    gui click 585 $(( 45 + i * 25 ))
    sleep 1.2
    shot "05_preset_${i}_countdown"
    sleep 2.2
    if [ "$i" = 0 ]; then
        # Замер на цвет: щелчки наугад — реакции и фальстарты.
        for _ in 1 2 3 4 5 6; do
            sleep 0.9
            gui click 400 300
        done
    elif [ "$i" -ge 5 ]; then
        # 3D: шаг вперёд (D-60) и выстрелы наугад; дисплей — как у gui.sh.
        DISPLAY="${AIM_PORT_DISPLAY:-:96}" xdotool keydown w
        sleep 0.8
        DISPLAY="${AIM_PORT_DISPLAY:-:96}" xdotool keyup w
        for _ in 1 2 3; do
            sleep 0.9
            gui click 400 300
        done
    else
        bot "${policies[$i]}" 4
    fi
    shot "05_preset_${i}_game"
    gui key Escape
    sleep 0.7
    shot "05_preset_${i}_over"
    if [ "$i" = 1 ]; then
        # Первый замер набора — рекорд: «▶ Реплей» — третья кнопка итога
        # (core/layout.h, result_button), назад — на итог (D-46).
        gui click 706 532
        sleep 1.5
        shot "05_preset_${i}_replay"
        gui key Escape
        sleep 0.3
        shot "05_preset_${i}_over_back"
    fi
    gui key space
    # Кнопки наборов въезжают по очереди: нижние — к 0,9 с.
    sleep 1.0
done

# Страница «Классики» — «★» во второй строке списка (core/layout.h,
# menu_row_page), реплей рекорда с неё — «▶ Реплей рекорда» (page_replay),
# Esc — назад на страницу, Esc — в меню (D-90).
gui click 708 66
sleep 0.4
shot 06_page_after
gui click 670 143
sleep 2
shot 06_replay
gui key Escape
sleep 0.3
gui key Escape
sleep 0.3

# Эффекты меню выключены (D-47): «Настройки» → ряд 10.
gui key Escape
gui click 155 577
sleep 0.3
gui click 400 377
sleep 0.2
shot 07_settings_effects_off
gui key Escape
sleep 0.3
shot 07_menu_effects_off

gui stop >/dev/null 2>&1 || true
LOG="$ROOT/build/gui/port/run.log"
echo "снимки — $OUT"
if grep -q "не помещается" "$LOG"; then
    grep "не помещается" "$LOG"
    exit 1
fi
echo "все надписи поместились"
