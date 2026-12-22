// Included after dashboard.inc. The caller holds updateMutex for the frame.
// The default button uses inclusive right and bottom bounds (InConsoleButton).
static void DescribeConsoleButton(lab_ui::Page& page, const theme::Theme& t, bool home,
                                  bool selected) {
  const auto r = t.is_default() ? theme::Rect{kConsoleX, kConsoleY, kConsoleW + 1, kConsoleH + 1}
                 : home         ? theme::HomeGeometry(t).console
                                : theme::PageConsoleOf(t);
  page.Add("console", "Console", r.x, r.y, r.w, r.h, selected, true);
}

void ScreenRecoveryUI::DescribeHome(lab_ui::Page& page) {
  page.title = "Home";
  static constexpr const char* ids[] = {"home.install",  "home.wipe",   "home.backup",
                                        "home.restore",  "home.mount",  "home.files",
                                        "home.advanced", "home.reboot", "home.activity"};
  const auto g = theme::HomeGeometry(theme_.is_default() ? theme::Theme{} : theme_);
  for (int i = 0; i < 9; ++i) {
    const auto& r = i == 8 ? g.activity : g.item[i];
    page.Add(ids[i], menu_->TextItem(i), r.x, r.y, r.w, r.h, menu_->selection() == i, true);
  }
  DescribeConsoleButton(page, theme_, true, false);
}

void ScreenRecoveryUI::DescribeConsole(lab_ui::Page& page) {
  page.title = "Console";
  const int hidden = std::max(0, static_cast<int>(console_lines_.size()) - console_rows_);
  page.more_above = console_px_ < hidden * console_line_h_;
  page.more_below = console_px_ > 0;
  // ShowConsole owns its own back button. During installation the input
  // thread swallows Back until a reader is waiting (install_console::Decide).
  page.Add("back", "Back", kBackX, kBackY, kBackSize + 1, kBackSize + 1, false,
           !install_console_ || ReaderWaiting());
  DescribeConsoleButton(page, theme_, false, true);
  const int mid = (kPageTop + kActivityTop) / 2;
  page.Add("console.older", "Scroll up", 0, kPageTop, ScreenWidth(), mid - kPageTop, false,
           page.more_above);
  page.Add("console.newer", "Scroll down", 0, mid, ScreenWidth(), kActivityTop - mid, false,
           page.more_below);
  if (console_pill_w_) {
    page.Add("console.latest", "v  Jump to latest (" + std::to_string(console_scroll_) + ")",
             console_pill_x_, console_pill_y_ - 20, console_pill_w_ + 1, console_pill_h_ + 41,
             false, true);
  }
}
