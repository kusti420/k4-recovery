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
