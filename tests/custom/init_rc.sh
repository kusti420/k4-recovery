#!/bin/bash
# The touch reprobe must never block init: a hanging stm_ts probe (firmware wait)
# would stall recovery start. Both trigger points (on init, on boot) must stay.
set -euo pipefail
rc=${1:-etc/init.rc}
if grep -nE '^[[:space:]]*exec[[:space:]].*drivers_probe' "$rc"; then
  echo "FAIL $rc: blocking exec of the touch reprobe (use exec_background)" >&2
  exit 1
fi
for trigger in init boot; do
  awk -v t="on $trigger" '$0==t{s=1;next} /^on /{s=0} s&&/^[[:space:]]*exec_background .*drivers_probe/{f=1} END{exit !f}' "$rc" || {
    echo "FAIL $rc: no background touch reprobe in 'on $trigger'" >&2
    exit 1
  }
done
# /tmp is RAM: it must have a size cap, or a big push into it takes the phone down.
for rc in etc/init.rc; do
  grep -Eq '^[[:space:]]*mount tmpfs tmpfs /tmp .*size=[0-9]+[kmg]' "$rc" || {
    echo "FAIL $rc: /tmp tmpfs has no size cap" >&2
    exit 1
  }
done
