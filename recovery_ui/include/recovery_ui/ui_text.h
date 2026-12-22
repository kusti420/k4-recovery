#pragma once
// Text that says what is happening right now (owner, 2026-12-19: after the
// pattern was entered the console still said "Package is on locked internal
// storage: enter the screen lock."). Such a line is hidden while it applies
// (the prompt or progress page covers the console) and wrong once the state
// is over, so it never goes to the console, the Activity detail or a header
// that outlives the state. The live state shows it instead: the credential
// page, the sideload page, the Activity panel computed from status files.
// The console keeps results and errors.
#include <string>

namespace ui_text {

// A line that describes a passing state rather than a result.
inline bool Transient(const std::string& line) {
  std::string low = line;
  for (char& c : low) c = (c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c;
  for (const char* p : { "enter the ", "waiting for", "starting:", "decrypting", "key installed",
                         "unlocking", "retrying", "locked internal storage: enter", "please wait",
                         "mounting partitions" }) {
    if (low.find(p) != std::string::npos) return true;
  }
  return false;
}

// The console line after the unlock prompt returned with user 0 open.
constexpr const char* kUnlocked = "Data unlocked";

// /tmp/automount.status after a /data step that ran on its own (command-file
// install, Mount page, sideload): what was there before. Its "run:Data: ..."
// steps are over; left in place they kept "Starting: mounts..." with the last
// decrypt step on the Activity panel. Empty: remove the file.
inline std::string AfterDataStep(const std::string& before) {
  if (before.rfind("run:", 0) == 0 && before.rfind("run:Data", 0) != 0) return before;  // automount goes on
  if (before.rfind("done:", 0) == 0) return before;
  return "";
}

}  // namespace ui_text
