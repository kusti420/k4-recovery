#!/bin/bash
# ADB turned off in Settings must stay off after a sideload or rescue: every
# ApplyFromAdb call in recovery.cpp is followed by KeepAdbSettingAfterSideload.
set -euo pipefail
src=${1:-recovery.cpp}
bad=$(awk '/ApplyFromAdb\(/ {call=FNR; next} call { if ($0 !~ /KeepAdbSettingAfterSideload\(\)/) print call; call=0 }' "$src")
if [ -n "$bad" ]; then
  echo "FAIL $src: ApplyFromAdb without KeepAdbSettingAfterSideload at line(s) $bad" >&2
  exit 1
fi
grep -q 'ApplyFromAdb(' "$src"
# "Enable ADB" is hidden when init.rc already opened adbd (the row showed while ADB was on).
grep -q 'ro.adb.secure.recovery", "") == "0") {' recovery_main.cpp || { echo "FAIL Enable ADB row shown while ADB is on" >&2; exit 1; }
grep -qE '^\s*setprop\s+ro\.adb\.secure\.recovery\s+0' etc/init.rc || { echo "FAIL init.rc no longer opens adbd: the Enable ADB row is needed" >&2; exit 1; }
