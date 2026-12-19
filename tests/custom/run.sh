#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
work=$(mktemp -d tests/custom/run.XXXXXXXX)
trap 'rm -rf "$work"' EXIT
for test in home manual image backup files; do
  g++ -fno-rtti -Wall -Wextra -Werror -std=c++17 "tests/custom/$test.cpp" -o "$work/$test" -lcrypto
  "$work/$test"
  echo "PASS $test"
done
python3 tests/custom/transfer.py
g++ -fno-rtti -std=c++17 -Wall -Wextra -Werror tests/custom/render.cpp -o "$work/render" $(pkg-config --cflags --libs cairo)
"$work/render" "$work/home.png"
echo "PASS dashboard rendering and camera clearance"
g++ -fno-rtti -std=c++17 -Wall -Wextra -Werror tests/custom/pages.cpp -o "$work/pages" $(pkg-config --cflags --libs cairo)
pages=${PAGES_OUT:-$work}
mkdir -p "$pages"
"$work/pages" "$pages"
echo "PASS sub page rendering, row pitch and camera clearance"
g++ -fno-rtti -O2 -std=c++17 -Wall -Wextra -Werror tests/custom/bench.cpp -o "$work/bench" $(pkg-config --cflags --libs cairo)
"$work/bench"
echo "PASS draw cost budget"
python3 -I tests/custom/theme_pngs.py
echo "PASS theme images load in minui"
g++ -fno-rtti -O2 -std=c++17 -Wall -Wextra -Werror tests/custom/themes.cpp -o "$work/themes" $(pkg-config --cflags --libs cairo)
# THEMES_OUT=dir keeps the renders (home, install, sub page, console per theme).
"$work/themes" ${THEMES_OUT:-}
echo "PASS every theme: geometry, keys and touch, Activity, camera clearance, draw budget"
