// Theme picker gallery and preview (theme_picker.h). Shared by the phone
// (screen_ui.cpp) and the host tests (mock_ui.h), so the renders are the
// phone's draw. The gallery is drawn in the current theme; a tap previews a
// theme full screen (its own home) with an Apply / Cancel bar.

// Body text with proportional spacing from the glyph ink (theme key
// text_spacing = ink): a proportional face baked into fixed cells otherwise
// reads letter-spaced. Themes without the key keep TText.
int ScreenRecoveryUI::PropW(const std::string& s) const {
  if (!theme_.text_ink || !theme_font_w_ || text_adv_.size() != 96) return static_cast<int>(s.size()) * TCW();
  int w = 0;
  for (char c : s) w += c >= ' ' && c < 127 ? text_adv_[c - ' '] : theme_font_w_;
  return w;
}
void ScreenRecoveryUI::PropT(int x, int y, const std::string& s, bool bold) const {
  if (!theme_.text_ink || !theme_font_w_ || text_adv_.size() != 96) return TText(x, y, s, bold);
  const int x0 = x;
  TextRun(true, x, y, x, 0, s);
  for (char c : s) {
    if (c < ' ' || c >= 127) continue;
    if (c != ' ') TText(x - text_left_[c - ' '], y, std::string(1, c), bold);
    x += text_adv_[c - ' '];
  }
  TextRun(false, x0, y, x, theme_font_h_, s);
}
// The longest prefix of |s| that fits |px| (words first), with "..." when cut.
std::string ScreenRecoveryUI::PropFit(const std::string& s, int px) const {
  if (PropW(s) <= px) return s;
  std::string t = s;
  while (!t.empty() && PropW(t + "...") > px) t.pop_back();
  while (!t.empty() && t.back() == ' ') t.pop_back();
  return t + "...";
}

// The home Activity panel of the loaded theme (the default's fixed card).
theme::Rect ScreenRecoveryUI::t_home_activity() const {
  if (theme_.is_default()) return { kActX, kActY, kActW, kActH };
  return theme::HomeGeometry(theme_).activity;
}

void ScreenRecoveryUI::DrawThemePicker() {
  using namespace style;
  theme_picker::State& s = *picker_;
  if (s.mode == theme_picker::Mode::Preview) {
    // The previewed theme's own home, then the bar over its foot.
    // Its Activity panel gives way to the bar (picker_preview_): the home
    // above it is whole, the bar is the only thing at the foot.
    std::swap(menu_, picker_home_);
    // A panel that sits mostly above the bar stays (the home is whole); one
    // that the bar would cover is left out instead of cut.
    const theme::Rect act = t_home_activity();
    picker_preview_ = act.y + act.h / 2 > theme_picker::kPanelY - 120;
    DrawDashboard();
    picker_preview_ = false;
    std::swap(menu_, picker_home_);
    DrawPickerBar();
    return;
  }
  const theme::Theme& t = theme_;
  DrawBackdrop();
  page_name_ = "Theme";
  page_items_.clear();
  DrawPageHeader(true, false);
  const theme::Rgb bg = t.bg;
  Col(theme::Readable(t.mute, bg, 5.5));
  PropT(60, theme_picker::kHintY, "Tap a theme to preview it.", false);
  for (size_t i = 0; i < s.themes.size(); ++i) DrawPickerThumb(s, i);
  // The tiles fade out at the cut edge, well clear of the key hint below.
  for (int k = 0; k < theme_picker::kFade; k += 4) {
    const int y = s.view_bottom - theme_picker::kFade + k;
    // Fade towards what the backdrop has at this row (the default one is a gradient).
    const int g = t.is_default() ? (y - 400) * 255 / 2000 : 0;
    const theme::Rgb under = t.is_default() ? theme::Rgb{ g * 18 / 255, g * 10 / 255, g * 9 / 255 } : bg;
    gr_color(under.r, under.g, under.b, 40 + 215 * k / theme_picker::kFade);
    gr_fill(theme_picker::kCol[0] - 16, y, theme_picker::kCol[1] + theme_picker::kThumbW + 16, y + 4);
  }
  // The same fade at the top edge, under the hint line: no half tile cut hard.
  for (int k = 0; k < theme_picker::kFade; k += 4) {
    const int y = theme_picker::kTop + k;
    const int g = t.is_default() ? (y - 400) * 255 / 2000 : 0;
    const theme::Rgb under = t.is_default() ? theme::Rgb{ g * 18 / 255, g * 10 / 255, g * 9 / 255 } : bg;
    gr_color(under.r, under.g, under.b, 255 - 215 * k / theme_picker::kFade);
    gr_fill(theme_picker::kCol[0] - 16, y, theme_picker::kCol[1] + theme_picker::kThumbW + 16, y + 4);
  }
  // Key-only users: the same hint line as every sub page.
  Col(theme::Readable(t.mute, bg, 5.5));
  DrawTextLine(60, kActivityTop - char_height_ - 16, ui_strings::kKeyHint, false);  // ViewBottom's line
  DrawActivity();
}

// One thumbnail, clipped to the grid view; corners follow the theme radius.
void ScreenRecoveryUI::DrawPickerThumb(const theme_picker::State& s, size_t i) {
  using namespace style;
  using namespace theme_picker;
  const theme::Theme& t = theme_;
  const Box b = s.Thumb(i);
  const int top = kTop, bottom = s.view_bottom;
  const int foot = b.y + b.h + kNameGap + kNameH;
  if (foot <= top || b.y >= bottom) return;
  const int r = std::min(t.radius, 40);
  const bool saved = i == s.saved, focus = i == s.focus;
  // Focus: a ring 10 px out; drawn first so the thumbnail covers its inside.
  if (focus && b.y - 12 >= top && b.y + b.h + 12 <= bottom) {
    const theme::Rgb ring = saved ? t.accent : t.ink;
    if (r) {
      Rim(b.x - 12, b.y - 12, b.w + 24, b.h + 24, r + 12, 5, ring);
    } else {
      Color(ring);
      gr_fill(b.x - 12, b.y - 12, b.x + b.w + 12, b.y - 7);
      gr_fill(b.x - 12, b.y + b.h + 7, b.x + b.w + 12, b.y + b.h + 12);
      gr_fill(b.x - 12, b.y - 7, b.x - 7, b.y + b.h + 7);
      gr_fill(b.x + b.w + 7, b.y - 7, b.x + b.w + 12, b.y + b.h + 7);
    }
  }
  GRSurfaceT* img = PickerThumb(s.themes[i].id);
  const int y0 = std::max(b.y, top), y1 = std::min(b.y + b.h, bottom);
  if (img && y1 > y0) {
    // Corner rows one by one, inset by the arc; the rest in one blit.
    auto row_in = [&](int dy) {
      const int k = dy < r ? dy : dy >= b.h - r ? b.h - 1 - dy : -1;
      if (k < 0) return 0;
      const double d = r - k - 0.5;
      return static_cast<int>(r - std::sqrt(std::max(0.0, double(r) * r - d * d)) + 0.5);
    };
    int y = y0;
    while (y < y1) {
      const int dy = y - b.y, in = row_in(dy);
      int run = 1;
      if (in == 0) {
        const int flat_end = std::min(y1, b.y + b.h - r);
        run = std::max(1, flat_end - y);
      }
      DrawSurface(img, in, dy, b.w - 2 * in, run, b.x + in, y);
      y += run;
    }
  } else if (y1 > y0) {
    // No thumbnail: a quiet card with the name in it.
    const theme::Rgb card = theme::Mix(t.bg, t.ink, 1, 12);
    RoundRect(b.x, y0, b.w, y1 - y0, r, card, card);
    Rim(b.x, y0, b.w, y1 - y0, r, std::max(1, t.rim_width), theme::Mix(t.bg, t.ink, 1, 4));
    const int mid = b.y + b.h / 2 - TCH();
    if (mid >= top && mid + 2 * TCH() + 16 <= bottom) {
      Col(theme::Readable(t.ink, card, 4.5));
      const std::string n = PropFit(s.themes[i].name, b.w - 48);
      PropT(b.x + (b.w - PropW(n)) / 2, mid, n, true);
      Col(theme::Readable(t.mute, card, 4.5));
      PropT(b.x + (b.w - PropW("No preview")) / 2, mid + TCH() + 16, "No preview", false);
    }
  }
  // Name under the thumbnail, whole or not at all, clear of the fade; the
  // saved theme carries a check badge before its name (never on the art).
  const int ny = b.y + b.h + kNameGap;
  const bool name_shown = ny >= top && ny + std::max(TCH(), 44) <= bottom - kFade;
  const int bx = b.x, by = ny + (TCH() - 44) / 2;
  if (saved && name_shown) {
    if (r) Dot(bx + 22, by + 22, 22, t.accent);
    else RoundRect(bx, by, 44, 44, 0, t.accent, t.accent);
    const theme::Rgb ink = theme::Readable(t.ink, t.accent, 3.0);
    Color(ink);
    // The check: short stroke down-right, long stroke up-right, 5 px wide.
    for (int k = 0; k <= 7; ++k) gr_fill(bx + 11 + k, by + 21 + k, bx + 16 + k, by + 26 + k);
    for (int k = 0; k <= 15; ++k) gr_fill(bx + 18 + k, by + 28 - k, bx + 23 + k, by + 33 - k);
  }
  if (name_shown) {
    const std::string name = t.row_upper ? Upper(s.themes[i].name) : s.themes[i].name;
    const int nx = saved ? b.x + 60 : b.x;
    const std::string fit = PropFit(name, b.x + b.w - nx);
    Col(theme::Readable(saved ? t.accent : t.ink, t.bg, 4.5));
    PropT(nx, ny, fit, saved || focus);
  }
}

// Preview bar: one strip at the foot, Cancel and Apply; the name and the
// position ride on the buttons' strip edge, no empty band above it.
void ScreenRecoveryUI::DrawPickerBar() {
  using namespace style;
  using namespace theme_picker;
  const theme::Theme& t = theme_;
  const theme_picker::State& s = *picker_;
  const theme::Rgb panel = t.bg;
  gr_color(panel.r, panel.g, panel.b, 255);
  gr_fill(0, kPanelY, 1080, 2400);
  Col(t.rim);
  gr_fill(0, kPanelY, 1080, kPanelY + std::max(1, t.rim_width));
  const std::string pos = std::to_string(s.shown + 1) + " / " + std::to_string(s.themes.size());
  Col(theme::Readable(t.ink, panel, 4.5));
  PropT(60, kCaptionY, PropFit(s.themes[s.shown].name, 600), true);
  Col(theme::Readable(t.mute, panel, 5.5));
  PropT(1020 - PropW(pos), kCaptionY, pos, false);
  const int rr = std::min(t.radius, theme_picker::kBarH / 2);
  const theme::Rgb cancel = theme::Mix(panel, t.ink, 1, 8);
  RoundRect(kCancelBtn.x, kCancelBtn.y, kCancelBtn.w, kCancelBtn.h, rr, cancel, cancel);
  Rim(kCancelBtn.x, kCancelBtn.y, kCancelBtn.w, kCancelBtn.h, rr, std::max(2, t.rim_width), theme::Mix(panel, t.ink, 1, 3));
  RoundRect(kApplyBtn.x, kApplyBtn.y, kApplyBtn.w, kApplyBtn.h, rr, t.accent, t.accent);
  auto label = [&](const Box& b, const std::string& word, theme::Rgb fill) {
    Col(theme::Readable(t.ink, fill, 4.5));
    const std::string w = t.page_upper ? Upper(word) : word;
    if (mid_font_w_ && MidW(w) <= b.w - 64 && mid_font_h_ <= b.h - 24) {
      MidT(b.x + (b.w - MidW(w)) / 2, b.y + (b.h - mid_font_h_) / 2, w);
    } else {
      PropT(b.x + (b.w - PropW(w)) / 2, b.y + (b.h - TCH()) / 2, w, true);
    }
  };
  label(kCancelBtn, "Cancel", cancel);
  label(kApplyBtn, "Apply", t.accent);
}
