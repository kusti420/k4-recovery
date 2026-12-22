#!/bin/bash
set -euo pipefail
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
for mode in release lab; do
  opts=()
  if [[ $mode == lab ]]; then opts=(-DK4_LAB_UI); fi
  g++ -Irecovery_ui/include -std=c++17 -Wall -Wextra -Werror "${opts[@]}" tests/custom/lab_snapshot.cpp -o "$out/check"
  mkdir "$out/$mode"
  (cd "$out/$mode" && ../check > result)
done
python3 -I - "$out/lab/result" <<'PY'
import json,sys
assert json.load(open(sys.argv[1])) == dict(title='Install "zip"\n',more_below=True,more_above=False,
    controls=[dict(id='row:3', label='A\\B\t魚',x=113,y=514,w=700,h=173,selected=True,enabled=False)])
PY
grep -q 'lab_ui::Serve(' recovery_ui/screen_ui.cpp
grep -q 'lab_ui::Pending()' recovery_ui/screen_ui.cpp
echo "PASS idle and live lab hook, escaped control labels, release disabled"
grep -q 'else if (page.title == "Log")' recovery_ui/screen_ui.cpp
