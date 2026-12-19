// Included by screen_ui.cpp (and tests/custom/mock_ui.h) after dashboard.inc.
// The /data unlock page: title, message, masked entry, error and attempts,
// then the PIN pad, password keyboard or pattern grid (credential_pad.h).
// Runs under updateMutex.
void ScreenRecoveryUI::DrawCredential() {
  using credential::Kind;
  const theme::Theme& t = theme_;
  const size_t cols = static_cast<size_t>(std::max(1, (1080 - 48) / std::max(1, TCW())));
  auto fit = [&](const std::string& s) { return s.size() <= cols ? s : s.substr(0, cols - 3) + "..."; };
  DrawBackdrop();
  page_name_ = cred_title_;  // not the page that was open before (it showed "Log")
  DrawPageHeader(false, false);
  style::Color(t.mute);
  TCenter(540, credential::kMessageY, fit(cred_msg_), false);

  // Entry field.
  style::RoundRect(90, credential::kFieldY, 900, credential::kFieldH, t.radius, t.surface, t.surface2);
  style::Rim(90, credential::kFieldY, 900, credential::kFieldH, t.radius, std::max(1, t.rim_width), t.rim);
  style::Color(cred_pad_.entry.empty() && cred_pad_.kind != Kind::kPattern ? t.mute : t.ink);
  const std::string shown = cred_pad_.entry.empty() && cred_pad_.kind != Kind::kPattern
                                ? std::string("Enter ") + credential::Noun(cred_pad_.kind)
                                : cred_pad_.Masked();
  TCenter(540, credential::kFieldY + (credential::kFieldH - TCH()) / 2, fit(shown), true);

  // One line under the field: the last error and how many tries were made.
  std::string note = cred_err_;
  if (cred_attempts_ > 0)
    note += (note.empty() ? "" : " - ") + std::to_string(cred_attempts_) + (cred_attempts_ == 1 ? " try" : " tries");
  if (!note.empty()) {
    style::Color(cred_err_.empty() ? t.mute : t.danger);
    TCenter(540, credential::kErrorY - TCH() / 2, fit(note), true);
  }
  const auto keys = cred_pad_.Keys();
  if (cred_pad_.kind == Kind::kPattern) {
    // Path between the chosen dots: squares stepped along each segment.
    auto centre = [](char c, int* x, int* y) {
      const int i = c - '1';
      *x = 540 + (i % 3 - 1) * credential::kPatternStep;
      *y = credential::kPatternTop + (i / 3) * credential::kPatternStep;
    };
    style::Color(t.accent, 200);
    for (size_t i = 1; i < cred_pad_.entry.size(); ++i) {
      int x0, y0, x1, y1;
      centre(cred_pad_.entry[i - 1], &x0, &y0);
      centre(cred_pad_.entry[i], &x1, &y1);
      const int steps = std::max(std::abs(x1 - x0), std::abs(y1 - y0)) / 6 + 1;
      for (int s = 0; s <= steps; ++s) {
        const int x = x0 + (x1 - x0) * s / steps, y = y0 + (y1 - y0) * s / steps;
        gr_fill(x - 8, y - 8, x + 8, y + 8);
      }
    }
  }
  for (size_t i = 0; i < keys.size(); ++i) {
    const auto& k = keys[i];
    const bool focused = static_cast<int>(i) == cred_pad_.focus;
    if (k.action <= credential::kDot0 && k.action > credential::kDot0 - 9) {
      const char c = static_cast<char>('1' + (credential::kDot0 - k.action));
      const bool on = cred_pad_.entry.find(c) != std::string::npos;
      const int cx = k.r.x + k.r.w / 2, cy = k.r.y + k.r.h / 2;
      if (focused) style::Dot(cx, cy, 70, t.sel);
      style::Dot(cx, cy, on ? 40 : 26, on ? t.accent : t.idle);
      continue;
    }
    const bool skip = k.action == credential::kSkip, ok = k.action == credential::kOk;
    theme::Rgb top = focused ? t.sel : t.surface, bottom = focused ? t.sel2 : t.surface2;
    if (ok && cred_pad_.Ready()) top = t.press, bottom = t.press2;
    style::RoundRect(k.r.x, k.r.y, k.r.w, k.r.h, t.radius, top, bottom);
    style::Rim(k.r.x, k.r.y, k.r.w, k.r.h, t.radius, std::max(1, t.rim_width), focused ? t.accent : t.rim);
    style::Color(skip ? t.mute : t.ink);
    TCenter(k.r.x + k.r.w / 2, k.r.y + (k.r.h - TCH()) / 2, k.label, !skip);
  }
  DrawActivity();
}
