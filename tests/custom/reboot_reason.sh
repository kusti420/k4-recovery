#!/bin/bash
# Samsung sm7325 kernel (drivers/samsung/debug/sec_debug.c, sec_debug_update_restart_reason)
# writes the PMIC restart reason only for an empty command or one whose prefix is in its
# table. Any other command returns early and leaves the previous reason, e.g. 0x01
# (recovery) from "adb reboot recovery", so the bootloader boots recovery again.
# Every Reboot() target in recovery must therefore be one of: exactly "recovery",
# "bootloader", "fastboot", or start with "userrequested" (NORMALBOOT, 0x14).
# Also: start_recovery() clears the BCB (FinishRecovery) before it returns a reboot.
set -euo pipefail
cd "${1:-.}"
fail=0
while IFS= read -r hit; do
  file=${hit%%:*}; rest=${hit#*:}; line=${rest%%:*}
  arg=$(sed -E 's/.*Reboot\((.*)\);.*/\1/' <<<"$rest")
  case "$arg" in
    '"recovery"'|'"bootloader"'|'"fastboot"'|'"userrequested'*) ;;
    *) echo "FAIL $file:$line: Reboot($arg) is not a target the Samsung kernel turns into a restart reason" >&2; fail=1 ;;
  esac
done < <(grep -nE '(^|[^A-Za-z_])Reboot\(' recovery.cpp recovery_main.cpp recovery_ui/ui.cpp install/*.cpp | grep -v '^[^:]*:[0-9]*: *//' | grep -v 'void Reboot\|SetEnableReboot\|AskToReboot')
# The menu entry "System" must map to Device::REBOOT, and REBOOT must send userrequested.
grep -q '{ "System", Device::REBOOT }' recovery_ui/device.cpp || { echo "FAIL: Reboot > System is not Device::REBOOT" >&2; fail=1; }
awk '/case Device::REBOOT:/{s=1;next} s&&/Reboot\(/{print; exit}' recovery_main.cpp | grep -q 'Reboot("userrequested' \
  || { echo "FAIL: Device::REBOOT does not send userrequested" >&2; fail=1; }
# BCB clear order: FinishRecovery precedes the 'return next_action' of start_recovery.
awk '/FinishRecovery\(ui\);/{f=NR} /^  return next_action;/{r=NR} END{exit !(f && r && f<r)}' recovery.cpp \
  || { echo "FAIL: FinishRecovery (BCB clear) is not before start_recovery returns" >&2; fail=1; }
exit $fail
