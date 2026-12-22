// Called under updateMutex while the gallery or its preview owns input.
void ScreenRecoveryUI::DescribePicker(lab_ui::Page& page) {
  const auto& s = *picker_;
  const bool preview = s.mode == theme_picker::Mode::Preview;
  page.more_above = !preview && s.scroll > 0;
  page.more_below = !preview && s.scroll < s.MaxScroll();
  if (preview) {
    page.title = s.themes[s.shown].name;
    const auto cancel = theme_picker::kCancelBtn;
    const auto apply = theme_picker::kApplyBtn;
    page.Add("cancel", "Cancel", cancel.x, cancel.y, cancel.w, cancel.h, false, true);
    page.Add("apply", "Apply", apply.x, apply.y, apply.w, apply.h, false, true);
    return;
  }
  page.title = "Theme";
  // ShowThemePicker tests the far edges of the back arrow inclusively.
  page.Add("back", "Back", kBackX, kBackY, kBackSize + 1, kBackSize + 1, false, true);
  for (size_t i = 0; i < s.themes.size(); ++i) {
    const auto b = s.Thumb(i);
    // Hit includes the name line. Report only the part that accepts taps.
    const int top = std::max(b.y, theme_picker::kTop);
    const int bottom = std::min(b.y + b.h + theme_picker::kNameGap + theme_picker::kNameH,
                                s.view_bottom);
    if (bottom > top) {
      page.Add("theme:" + std::to_string(i), s.themes[i].name, b.x, top, b.w, bottom - top,
               i == s.focus, true);
    }
  }
}
