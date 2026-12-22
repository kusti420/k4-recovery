#pragma once
// Text entry made of menu rows: works by touch and by keys, drawn by the theme.
// Pick a group of characters, then one character from it.
#include <string>
#include <vector>

namespace custom_keyboard {
inline const std::vector<std::string>& Groups() {
  static const std::vector<std::string> groups = {
      "abcdefghi", "jklmnopqr", "stuvwxyz", "0123456789", ".-_/:=+,~", "|><&;*'\"$()[]!?#@%",
  };
  return groups;
}
enum Fixed : size_t { kDone, kCancel, kBackspace, kSpace, kShift, kFixedCount };

inline std::vector<std::string> Rows(bool shift) {
  std::vector<std::string> rows = {"Done", "Cancel", "Delete last", "Space",
                                   shift ? "Capitals: on" : "Capitals: off"};
  for (auto& g : Groups()) {
    std::string row;
    for (char c : g) {
      row += shift && c >= 'a' && c <= 'z' ? char(c - 32) : c;
      row += ' ';
    }
    rows.push_back(row.substr(0, row.size() - 1));
  }
  return rows;
}
inline std::vector<std::string> Keys(size_t group, bool shift) {
  std::vector<std::string> keys{"Back"};
  for (char c : Groups()[group]) keys.push_back(std::string(1, shift && c >= 'a' && c <= 'z' ? char(c - 32) : c));
  return keys;
}
// Applies one fixed row; returns false when entry ends (Done or Cancel).
inline bool ApplyFixed(size_t row, std::string* text, bool* shift, bool* accepted) {
  switch (row) {
    case kDone: *accepted = true; return false;
    case kCancel: *accepted = false; return false;
    case kBackspace: if (!text->empty()) text->pop_back(); return true;
    case kSpace: *text += ' '; return true;
    case kShift: *shift = !*shift; return true;
  }
  return true;
}

// choose(header, items, initial) is ShowMenu; returns true with *text on Done.
template <typename Choose>
bool Edit(Choose choose, const std::string& title, std::string* text, size_t limit = 255) {
  std::string value = *text;
  bool shift = false, accepted = false;
  size_t row = kDone;
  for (;;) {
    auto rows = Rows(shift);
    row = choose(std::vector<std::string>{title, value + "_"}, rows, row);
    if (row >= rows.size()) return false;
    if (row < kFixedCount) {
      if (!ApplyFixed(row, &value, &shift, &accepted)) break;
      continue;
    }
    auto keys = Keys(row - kFixedCount, shift);
    size_t k = choose(std::vector<std::string>{title, value + "_"}, keys, 1);
    if (k > 0 && k < keys.size() && value.size() < limit) value += keys[k];
  }
  if (accepted) *text = value;
  return accepted;
}
}  // namespace custom_keyboard
