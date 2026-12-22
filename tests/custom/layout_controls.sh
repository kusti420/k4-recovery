#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
work=$(mktemp -d tests/custom/layout.XXXXXXXX)
trap 'rm -rf "$work"' EXIT
bash tests/custom/storage_source.sh
bash tests/custom/lab_snapshot.sh
ids=(default)
for dir in themes/*/; do
  test -f "$dir/theme.conf"
  ids+=("$(basename "$dir")")
done
for check in picker_controls home_controls menu_controls modal_controls panel_focus package_rows; do
  g++ -fno-rtti -Irecovery_ui/include -O2 -std=c++17 -Wall -Wextra -Werror "tests/custom/$check.cpp" -o "$work/$check" $(pkg-config --cflags --libs cairo)
  if [[ $check == picker_controls ]]; then
    rc=0
    "$work/$check" --move-row > "$work/red" || rc=$?
    test "$rc" = 1
    grep -E ', [1-9][0-9]* mismatches$' "$work/red"
    "$work/$check"
  else
    "$work/$check" "${ids[@]}"
  fi
done
