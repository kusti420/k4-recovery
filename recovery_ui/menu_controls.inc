// Included after home_controls.inc. Snapshot under updateMutex, after DrawItems
// has measured the header and calibrated DisplayRows for this frame.
void ScreenRecoveryUI::DescribeMenu(lab_ui::Page& page) {
  page.title = page_name_;
  if (page.title.empty()) {
    const auto headers = menu_->TextHeaders();
    page.title = headers.empty() ? "Menu" : headers.front();
  }
  const int selected = menu_->selection();
  if (!menu_->IsMain()) {
    page.Add("back", "Back", kBackX, kBackY, kBackSize + 1, kBackSize + 1, selected == -1, true);
  }

  const int bar = MenuItemHeight(), pitch = bar + MenuItemSpacing();
  const int first = static_cast<int>(menu_->ShownFrom());
  const int count = static_cast<int>(menu_->ItemsCount());
  const int rows = static_cast<int>(menu_->DisplayRows());
  const int offset = menu_->PixelOffset();
  const int bottom = std::min(kActivityTop, menu_start_y_ + rows * pitch);
  page.more_above = first > 0 || offset > 0;
  int next = first;
  // A partially scrolled first row can expose one extra full row at the end.
  for (int rel = 0; rel <= rows && first + rel < count; ++rel) {
    const int y = menu_start_y_ + rel * pitch - offset;
    if (y >= bottom ||
        menu_rows::RowAt(y, menu_start_y_, pitch, bar, offset, rows, count - first) != rel) continue;
    const int index = first + rel;
    // SelectMenu tests y only. RowAt includes the bar's last pixel but
    // excludes the bottom edge of the viewport.
    page.Add("row:" + std::to_string(index), menu_->TextItem(index), 0, y, ScreenWidth(),
             std::min(bar + 1, bottom - y), selected == index, true);
    next = index + 1;
  }
  page.more_below = next < count;
  DescribeConsoleButton(page, theme_, false, false);
}
