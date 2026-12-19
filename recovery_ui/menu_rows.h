#pragma once
// One rule for which menu rows are on screen, shared by TextMenu::DrawItems
// (what is drawn) and ScreenRecoveryUI::SelectMenu (what a tap can hit), so a
// tap never invokes a row the user cannot see. minui cannot clip, so a row cut
// by either edge of the menu area is not drawn at all.
namespace menu_rows {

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
