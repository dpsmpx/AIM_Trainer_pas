#!/bin/bash
# Обход актуальных экранов «Конструктора» и меню тестом ScreensTest.
#   tools/helpers/screens_tour.sh КАТАЛОГ [condensed|mono]
# Снимки BMP; проверяется отсутствие обрезанного и непереведённого текста.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OUT="${1:?КАТАЛОГ для снимков}"
FONT="${2:-condensed}"
case "$FONT" in
    condensed) filter='*ScreensTest*Condensed*' ;;
    mono) filter='*ScreensTest*Mono*' ;;
    *) echo "неизвестный шрифт: $FONT" >&2; exit 2 ;;
esac
TESTS="$ROOT/build/linux-gcc/tests"
[ -x "$TESTS/aim_app_tests" ] || { echo "сначала собрать linux-gcc" >&2; exit 1; }
mkdir -p "$OUT"
OUT="$(cd "$OUT" && pwd)"
(
    cd "$TESTS"
    ./aim_app_tests --gtest_filter="$filter" --gtest_list_tests | grep -q EveryScreenDrawsAndTextFits
    env -u DISPLAY -u WAYLAND_DISPLAY AIM_SNAPSHOT_DIR="$OUT" ./aim_app_tests \
        --gtest_filter="$filter"
)
echo "снимки BMP — $OUT"
