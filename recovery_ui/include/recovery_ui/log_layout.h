#pragma once
// Layout of installer text on the log page: tight rows so ASCII art stays one
// picture, blank lines collapsed to one half-height gap, long tokens wrapped at
// a separator rather than inside a word. tests/custom/align.cpp checks it.
#include <cctype>
#include <cstring>
#include <string>
#include <vector>

namespace log_layout {

// Row pitch for fixed-font log text: 1.125x the glyph height.
inline int Pitch(int glyph_h) { return glyph_h + (glyph_h + 7) / 8; }

// Where a full row of |len| chars wraps: just after the last space, '/', ','
// or ':' in its second half (the rest moves to the next row), or |len| when
// there is none (hard break).
inline size_t WrapAt(const char* row, size_t len) {
  for (size_t sp = len; sp > len / 2; --sp)
    if (strchr(" /,:", row[sp - 1])) return sp;
  return len;
}

// A line of installer art: no run of three letters (banner rows, rules).
inline bool ArtRow(const std::string& s) {
  if (s.find_first_not_of(' ') == std::string::npos) return false;
  int run = 0;
  for (char c : s) {
    run = isalpha(static_cast<unsigned char>(c)) ? run + 1 : 0;
    if (run >= 3) return false;
  }
  return true;
}

struct Row { std::string text; int h; };

// |newest_first|: the ring buffer read back from the newest row. Returns the
// rows to draw, oldest first, filling at most |room| px: consecutive blanks
// become one gap of half a pitch, no gap at the top or bottom, and a block of
// art rows is never cut at the top (shown whole or not at all).
inline std::vector<Row> Fit(const std::vector<std::string>& newest_first, int pitch, int room) {
  std::vector<Row> out;  // newest first while building
  int used = 0;
  size_t i = 0;
  while (i < newest_first.size() && newest_first[i].empty()) ++i;  // unused rows below the log
  for (; i < newest_first.size(); ++i) {
    const std::string& s = newest_first[i];
    if (s.empty()) {
      if (!out.empty() && out.back().text.empty()) continue;
      if (used + pitch / 2 > room) break;
      out.push_back({ "", pitch / 2 });
      used += pitch / 2;
      continue;
    }
    if (used + pitch > room) {
      // Cut inside a block of art: drop its visible part too.
      if (ArtRow(s))
        while (!out.empty() && ArtRow(out.back().text)) out.pop_back();
      break;
    }
    out.push_back({ s, pitch });
    used += pitch;
  }
  while (!out.empty() && out.back().text.empty()) out.pop_back();
  return { out.rbegin(), out.rend() };
}

}  // namespace log_layout
