#!/bin/bash
set -eu
d=$(mktemp -d tests/custom/resume.XXXXXXXX)
trap 'rm -rf "$d"' EXIT
# Replay the queued bottom-button taps using the event gate from OnInputEvent.
sed -n '/^  \/\/ Begin resumed input/,/^  \/\/ End resumed input/p' recovery_ui/ui.cpp > "$d/gate.inc"
g++ -std=c++17 -Irecovery_ui/include -I"$d" -Wall -Wextra -Werror tests/custom/resume_touch.cpp -o "$d/test"
"$d/test"
