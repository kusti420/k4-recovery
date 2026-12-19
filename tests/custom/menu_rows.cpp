// A tap hits exactly the rows TextMenu::DrawItems draws: never a row cut by
// the menu edge during a drag, never a row below the drawn area.
#include "../../recovery_ui/menu_rows.h"
#include <cassert>
#include <vector>
int main() {
  const int top = 300, bar = 120, spacing = 16, pitch = bar + spacing, rows = 8;
  const int bottom = top + rows * pitch;
  for (int items : {3, 8, 40}) {
    for (int offset : {0, 1, 40, pitch / 2, pitch - 1}) {
      // DrawItems: rows from MenuStart, one extra while offset != 0.
      std::vector<int> drawn_y(items + 1, -1);
      const int last = std::min(items, rows + (offset ? 1 : 0));
      for (int i = 0; i < last; ++i) {
        const int row_y = top + i * pitch - offset;
        if (menu_rows::Visible(row_y, bar, top, bottom)) drawn_y[i] = row_y;
      }
      for (int y = 0; y < bottom + 3 * pitch; ++y) {
        const int rel = menu_rows::RowAt(y, top, pitch, bar, offset, rows, items);
        if (rel < 0) continue;
        assert(rel < items);
        assert(drawn_y[rel] >= 0);                              // drawn
        assert(y >= drawn_y[rel] && y <= drawn_y[rel] + bar);   // on it
      }
      for (int i = 0; i < last; ++i)
        if (drawn_y[i] >= 0)
          assert(menu_rows::RowAt(drawn_y[i] + bar / 2, top, pitch, bar, offset, rows, items) == i);
    }
  }
  // The review case: 40 items, dragged half a row; the half row at the bottom
  // (relative index rows) is not drawn and a tap on it does nothing.
  const int off = pitch / 2;
  assert(menu_rows::RowAt(bottom - 10, top, pitch, bar, off, rows, 40) == -1);
  // Below the drawn list area of a long list: nothing.
  assert(menu_rows::RowAt(bottom + pitch / 2, top, pitch, bar, 0, rows, 40) == -1);
}
