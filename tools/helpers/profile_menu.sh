#!/bin/bash
# Замер стоимости кадра меню (аудит C++-версии, AUD-39; D-27, D-69): сборка
# RelWithDebInfo в build/prof, меню под Callgrind на рендере SDL software
# без экрана — только внутри Screens::render, два прогона, КАДРОВ и
# 2×КАДРОВ кадров; итог — на кадр установившегося меню (разность прогонов:
# без запуска, шрифтов и атласа знаков первых кадров): инструкции кадра,
# своего кода (без SDL и SDL_ttf), вызовы отрисовки и выделения памяти.
#
#   tools/helpers/profile_menu.sh [КАДРОВ]     по умолчанию 120
#
# Нужны valgrind и python3. Растеризация рендера software (в
# SDL_RenderPresent) в итог не входит; «свой код» — ещё и без собственной
# стоимости функций SDL и SDL_ttf (подготовка треугольников и надписей
# внутри SDL: у Direct3D она — копия буфера). Это сравнимо между версиями
# кода, но не время кадра на Windows. Файлы игрока — во временной папке:
# профиль с пройденным туториалом, чтобы мерилось меню.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
FRAMES="${1:-120}"
OUT="$ROOT/build/prof"
command -v valgrind >/dev/null || { echo "нет valgrind" >&2; exit 1; }

cmake -S "$ROOT" -B "$OUT" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ -DBUILD_TESTING=OFF >/dev/null
cmake --build "$OUT" --target AimTrainer >/dev/null

WORK="$(mktemp -d)"
trap 'rm -rf "${WORK:?}"' EXIT

# Прогон на n кадров: сырой файл Callgrind, сводки собственной и
# инклюзивной стоимости.
profile() {
    local n="$1" dir="$WORK/run$1"
    mkdir -p "$dir"
    printf '# DP AIM Trainer profile v1\ntutorial_seen=1\n' > "$dir/profile1.ini"
    (cd "$dir" && AIM_TRAINER_DATA_DIR="$dir" SDL_VIDEO_DRIVER=dummy SDL_RENDER_DRIVER=software \
        SDL_AUDIO_DRIVER=dummy valgrind --tool=callgrind --callgrind-out-file="$dir/menu.cg" \
        '--toggle-collect=aim::app::Screens::render*' \
        "$OUT/AimTrainer" --frames "$n" >/dev/null 2>&1)
    callgrind_annotate --threshold=100 "$dir/menu.cg" > "$dir/self.txt" 2>/dev/null
    callgrind_annotate --inclusive=yes "$dir/menu.cg" > "$dir/inclusive.txt" 2>/dev/null
}
profile "$FRAMES"
profile "$((2 * FRAMES))"

python3 -I - "$WORK/run$FRAMES" "$WORK/run$((2 * FRAMES))" "$FRAMES" <<'EOF'
import collections
import re
import sys

short, long_, frames = sys.argv[1], sys.argv[2], int(sys.argv[3])

# Сводка callgrind_annotate: всего и стоимость по функциям.
def summary(path):
    total, cost = 0, {}
    for line in open(path, encoding="utf-8", errors="replace"):
        m = re.match(r"^\s*([\d,]+) \(.*PROGRAM TOTALS", line)
        if m:
            total = int(m.group(1).replace(",", ""))
            continue
        m = re.match(r"^\s*([\d,]+) \([^)]*\)\s+(\S*?):(.+?) \[", line)
        if m:
            key = (m.group(2), m.group(3))
            cost.setdefault(key, int(m.group(1).replace(",", "")))
    return total, cost

# Стоимость SDL и SDL_ttf — дуги вызовов из кода src/ в их функции, с
# тем, что те зовут сами (memset, roundf): сбор — только внутри
# Screens::render, так что дуги — только кадра меню. Строка за calls= —
# место и стоимость дуги.
def library(run):
    files, fn_file, total = {}, {}, 0
    fl = caller = callee_file = None
    pending = False
    for line in open(f"{run}/menu.cg", encoding="utf-8", errors="replace"):
        m = re.match(r"^(fl|fi|fe|cfi|cfl)=\((\d+)\)(?: (.*))?", line)
        if m:
            kind, ident, name = m.groups()
            if name:
                files[ident] = name.strip()
            if kind == "fl":
                fl = files.get(ident, "")
            elif kind in ("cfi", "cfl"):
                callee_file = files.get(ident, "")
            continue
        m = re.match(r"^fn=\((\d+)\)", line)
        if m:
            caller = fn_file.setdefault(m.group(1), fl or "")
            callee_file = None
            continue
        if line.startswith("cfn="):
            continue
        if line.startswith("calls="):
            pending = True
            continue
        if pending:
            pending = False
            ours = caller and "/src/" in caller and "_deps" not in caller
            if ours and callee_file and "_deps/sdl3" in callee_file:
                parts = line.split()
                if len(parts) >= 2:
                    total += int(parts[1])
            callee_file = None
    return total

# Число вызовов — из сырого файла: строки calls= после cfn=.
def calls(run):
    names, counts, callee = {}, collections.Counter(), None
    for line in open(f"{run}/menu.cg", encoding="utf-8", errors="replace"):
        m = re.match(r"^(fn|cfn)=\((\d+)\)(?: (.*))?", line)
        if m:
            kind, ident, name = m.groups()
            if name:
                names[ident] = name.strip()
            if kind == "cfn":
                callee = names.get(ident, ident)
            continue
        m = re.match(r"^calls=(\d+)", line)
        if m and callee:
            counts[callee] += int(m.group(1))
    return counts

ta, sa = summary(f"{short}/self.txt")
tb, sb = summary(f"{long_}/self.txt")
_, ia = summary(f"{short}/inclusive.txt")
_, ib = summary(f"{long_}/inclusive.txt")
ca, cb = calls(short), calls(long_)

def per(value):
    return f"{value / frames:,.0f}".replace(",", " ")

def inclusive(name):
    get = lambda c: max((v for (_, fn), v in c.items() if fn.startswith(name)), default=0)
    return get(ib) - get(ia)

def frame_calls(prefix):
    total = lambda c: sum(v for k, v in c.items() if k.startswith(prefix))
    return total(cb) - total(ca)

render = tb - ta
own = render - (library(long_) - library(short))
print(f"кадров: {frames} и {2 * frames}; на кадр установившегося меню")
print(f"aim::app::Screens::render: инструкций — {per(render)}")
print(f"  свой код (без SDL и SDL_ttf): инструкций — {per(own)}")
print(f"aim::app::MenuView::render_particles: инструкций — "
      f"{per(inclusive('aim::app::MenuView::render_particles'))}")
for label, prefix in (("SDL_RenderGeometry", "SDL_RenderGeometry_REAL"),
                      ("TTF_DrawRendererText", "TTF_DrawRendererText"),
                      ("TTF_CreateText", "TTF_CreateText"),
                      ("operator new", "operator new(unsigned long)")):
    print(f"{label}: вызовов — {per(frame_calls(prefix))}")
EOF
