#pragma once
// User-visible wording shared by the code and the host renders, so the two
// cannot drift. Style rule: docs/UI-STRINGS.md (tests/custom/strings.py).
#include <string>
#include <vector>

namespace ui_strings {

// One confirmation for every destructive action: what is erased, what follows,
// and "No" first (the default selection).
struct Confirm {
  const char* title;
  const char* erases;
  const char* consequence;
  const char* yes;
  const char* done;  // shown after it worked
};

constexpr Confirm kFormatData{
    "Format data?",
    "Erases all apps, settings, photos, downloads and other files in internal storage, "
    "plus /cache and /metadata.",
    "This cannot be undone.",
    "Yes, format data",
    "Data was formatted.",
};
constexpr Confirm kWipeCache{
    "Wipe cache?",
    "Erases /cache: update packages, recovery logs and the saved recovery settings and theme.",
    "This cannot be undone.",
    "Yes, wipe cache",
    "Cache was wiped.",
};
constexpr Confirm kFormatSystem{
    "Format system?",
    "Erases the installed operating system.",
    "The phone will not start until you install a ROM.",
    "Yes, format system",
    "System was formatted. Install a ROM before you reboot.",
};
constexpr Confirm kResetSettings{
    "Reset settings?",
    "Sets every recovery setting and the theme back to the default.",
    "Your files are not touched.",
    "Yes, reset settings",
    "Settings were reset.",
};
constexpr Confirm kRebootNoSystem{
    "Reboot without an OS?",
    "System was formatted and no ROM was installed since.",
    "The phone will not start until you install a ROM.",
    "Reboot anyway",
    "",
};

// Header lines break at a word: the page font fits about 36 characters and
// the engine itself would cut mid-word.
constexpr size_t kHeaderColumns = 34;
inline void Wrap(const std::string& text, std::vector<std::string>* out) {
  std::string line;
  size_t pos = 0;
  while (pos < text.size()) {
    size_t end = text.find(' ', pos);
    if (end == std::string::npos) end = text.size();
    const std::string word = text.substr(pos, end - pos);
    if (!line.empty() && line.size() + 1 + word.size() > kHeaderColumns) {
      out->push_back(line);
      line.clear();
    }
    line += (line.empty() ? "" : " ") + word;
    pos = end + 1;
  }
  if (!line.empty()) out->push_back(line);
}
inline std::vector<std::string> Headers(const Confirm& c) {
  std::vector<std::string> out{c.title};
  Wrap(c.erases, &out);
  Wrap(c.consequence, &out);
  return out;
}
inline std::vector<std::string> Items(const Confirm& c) { return {"No", c.yes}; }
constexpr size_t kYes = 1;  // index of the "yes" row; 0 ("No") is the default

// Wipe menu.
constexpr const char* kWipeHeader = "Wipe";
constexpr const char* kWipeDataRow = "Format data (everything)";
constexpr const char* kWipeCacheRow = "Wipe cache";
constexpr const char* kWipeSystemRow = "Format system (removes OS)";

// Key-only navigation: the A52s has volume up/down and power, no Back key.
constexpr const char* kKeyHint = "Volume: move. Power: select. Hold power: back.";

}  // namespace ui_strings
