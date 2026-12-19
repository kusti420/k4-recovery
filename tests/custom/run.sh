#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
work=$(mktemp -d tests/custom/run.XXXXXXXX)
trap 'rm -rf "$work"' EXIT
for test in home manual image backup files; do
  g++ -fno-rtti -Irecovery_ui/include -Wall -Wextra -Werror -std=c++17 "tests/custom/$test.cpp" -o "$work/$test" -lcrypto
  "$work/$test"
  echo "PASS $test"
done
python3 tests/custom/transfer.py
g++ -fno-rtti -Irecovery_ui/include -std=c++17 -Wall -Wextra -Werror tests/custom/render.cpp -o "$work/render" $(pkg-config --cflags --libs cairo)
"$work/render" "$work/home.png"
echo "PASS dashboard rendering and camera clearance"
g++ -fno-rtti -Irecovery_ui/include -std=c++17 -Wall -Wextra -Werror tests/custom/pages.cpp -o "$work/pages" $(pkg-config --cflags --libs cairo)
pages=${PAGES_OUT:-$work}
mkdir -p "$pages"
"$work/pages" "$pages"
echo "PASS sub page rendering, row pitch and camera clearance"
g++ -fno-rtti -Irecovery_ui/include -O2 -std=c++17 -Wall -Wextra -Werror tests/custom/bench.cpp -o "$work/bench" $(pkg-config --cflags --libs cairo)
"$work/bench"
echo "PASS draw cost budget"
g++ -fno-rtti -Irecovery_ui/include -std=c++17 -Wall -Wextra -Werror tests/custom/settings.cpp -o "$work/settings" $(pkg-config --cflags --libs cairo)
settings_out=${SETTINGS_OUT:-$work}
mkdir -p "$settings_out"
"$work/settings" "$work" "$settings_out"
echo "PASS settings file and settings page rendering"
g++ -fno-rtti -Irecovery_ui/include -std=c++17 -Wall -Wextra -Werror tests/custom/text.cpp -o "$work/text" $(pkg-config --cflags --libs cairo)
text_out=${TEXT_OUT:-$work}
mkdir -p "$text_out"
"$work/text" "$text_out"
echo "PASS installer output keeps its columns"
