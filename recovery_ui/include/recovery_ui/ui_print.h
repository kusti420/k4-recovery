#pragma once
// The text of an updater "ui_print <text>" command line. Exactly one space
// separates the command from its text; every space after it is part of the
// installer's layout (the block-digit version banner indents its rows by 0-3
// spaces), so only the line end and trailing spaces go.
#include <string>

namespace ui_print {

inline std::string Payload(const std::string& line, size_t space) {
  if (space == std::string::npos || space >= line.size() || line[space] == '\n') return "";
  std::string s = line.substr(space + 1);
  while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
  return s;
}

}  // namespace ui_print
