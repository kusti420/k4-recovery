// Whether recovery keeps "boot-recovery" in the BCB for the rest of the session.
//
// Stock recovery writes the BCB back at start so that pending work (an update,
// a wipe) resumes after a power loss, and clears it only in FinishRecovery(),
// i.e. on a reboot chosen in the menu. A plain "reboot recovery" from Android
// leaves "boot-recovery" with no options, so a reboot through adb, a crash or
// a forced reset then landed in recovery again, however the session ended
// (credential rejected, skipped, any number of tries). With nothing to resume
// the flag is cleared at start instead, so every later reboot reaches Android.
#pragma once

#include <string>
#include <vector>

namespace bcb_keep {

// |options|: the recovery arguments without argv[0].
inline bool Keep(const std::string& boot_command, const std::vector<std::string>& options) {
  if (boot_command != "boot-recovery") return false;
  for (const auto& o : options)
    if (!o.empty() && o[0] != '\0') return true;
  return false;
}

// Plain recovery boot: clear the BCB at start.
inline bool ClearAtStart(const std::string& boot_command, const std::vector<std::string>& options) {
  return boot_command == "boot-recovery" && !Keep(boot_command, options);
}

}  // namespace bcb_keep
