#pragma once
#include <algorithm>
#include <string>
#include "include/recovery_ui/text_utf8.h"
// One rule for which menu rows are on screen, shared by TextMenu::DrawItems
// (what is drawn) and ScreenRecoveryUI::SelectMenu (what a tap can hit), so a
// tap never invokes a row the user cannot see. minui cannot clip, so a row cut
// by either edge of the menu area is not drawn at all.
namespace menu_rows {

inline bool Package(const std::string& row) {
  return row.rfind("[ZIP] ", 0) == 0 || row.rfind("[IMG] ", 0) == 0 || row.rfind("[MAP] ", 0) == 0;
}

// Keep the type tag separate when fitting the name. The browser may have
// already elided its middle, so shrink from the middle again at each limit.
template <typename Fits>
std::string FitPackage(const std::string& row, Fits fits) {
  if (fits(row)) return row;
  const std::string tag = row.substr(0, 6), name = row.substr(6);
  // Keep the version near the start while reserving the last eight
  // characters for the extension and the distinguishing part of the name.
  const size_t split = name.find("...");
  for (size_t n = name.size(); n > 7; --n) {
    const size_t head = std::min(split, n > 11 ? n - 11 : 1);
    const size_t tail = n - 3 - head;
    auto candidate = tag + text_utf8::Head(name, head) + "..." + text_utf8::Tail(name, tail);
    if (fits(candidate)) return candidate;
  }
  // Narrow stock menus can have fewer columns than the tag and extension.
  for (size_t n = std::min<size_t>(name.size(), 7); n > 0; --n) {
    auto suffix = text_utf8::Tail(name, n);
    if (fits(suffix)) return suffix;
  }
  return {};
}

inline std::string Limit(const std::string& row, size_t cols) {
  if (!Package(row)) return text_utf8::Head(row, cols);
  return FitPackage(row, [cols](const auto& text) { return text.size() <= cols; });
}


// Row drawn at |row_y| (bar of |bar_height|) inside [area_top, area_bottom).
inline bool Visible(int row_y, int bar_height, int area_top, int area_bottom) {
  return row_y >= area_top && row_y + bar_height <= area_bottom;
}

// Index relative to the first visible item of the row under |y|, or -1 when
// |y| is on no drawn row (outside the area, a cut row, the spacing, past the
// last item). Rows sit |offset_px| higher while a drag is between two rows.
inline int RowAt(int y, int area_top, int pitch, int bar_height, int offset_px,
                 int display_rows, int items_after_start) {
  const int area_bottom = area_top + display_rows * pitch;
  if (pitch <= 0 || y < area_top || y >= area_bottom) return -1;
  const int rel = (y - area_top + offset_px) / pitch;
  const int row_y = area_top + rel * pitch - offset_px;
  if (rel >= items_after_start || !Visible(row_y, bar_height, area_top, area_bottom)) return -1;
  if (y > row_y + bar_height) return -1;  // the spacing between two rows
  return rel;
}

}  // namespace menu_rows
