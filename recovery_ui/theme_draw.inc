// Included by dashboard.inc. Drawing for every theme other than the default:
// the layout presets on home, the six Activity presets and the install
// centrepieces. Rules that keep each frame cheap on software minui:
// - bodies are opaque fills or crops of a pre-rendered backdrop image;
// - nothing large is alpha-blended (glass, glow, scanlines are baked by
//   tools/themes/build.py);
// - live parts repaint their own patch opaquely before drawing.
using theme::Rect;

// ---- Big type: a 5x7 matrix font drawn with opaque fills or dots, in the
// current colour.
static const char* const kBigChars = "0123456789%ABCDEFGHIJKLMNOPQRSTUVWXYZ.:-/ ";
static const unsigned char kBigRows[][7] = {
  { 14, 17, 19, 21, 25, 17, 14 }, { 4, 12, 4, 4, 4, 4, 14 }, { 14, 17, 1, 2, 4, 8, 31 },
  { 31, 2, 4, 2, 1, 17, 14 }, { 2, 6, 10, 18, 31, 2, 2 }, { 31, 16, 30, 1, 1, 17, 14 },
  { 6, 8, 16, 30, 17, 17, 14 }, { 31, 1, 2, 4, 8, 8, 8 }, { 14, 17, 17, 14, 17, 17, 14 },
  { 14, 17, 17, 15, 1, 2, 12 }, { 24, 25, 2, 4, 8, 19, 3 },
  { 14, 17, 17, 31, 17, 17, 17 }, { 30, 17, 17, 30, 17, 17, 30 }, { 14, 17, 16, 16, 16, 17, 14 },
  { 28, 18, 17, 17, 17, 18, 28 }, { 31, 16, 16, 30, 16, 16, 31 }, { 31, 16, 16, 30, 16, 16, 16 },
  { 14, 17, 16, 23, 17, 17, 15 }, { 17, 17, 17, 31, 17, 17, 17 }, { 14, 4, 4, 4, 4, 4, 14 },
  { 7, 2, 2, 2, 2, 18, 12 }, { 17, 18, 20, 24, 20, 18, 17 }, { 16, 16, 16, 16, 16, 16, 31 },
  { 17, 27, 21, 21, 17, 17, 17 }, { 17, 17, 25, 21, 19, 17, 17 }, { 14, 17, 17, 17, 17, 17, 14 },
  { 30, 17, 17, 30, 16, 16, 16 }, { 14, 17, 17, 17, 21, 18, 13 }, { 30, 17, 17, 30, 20, 18, 17 },
  { 15, 16, 16, 14, 1, 1, 30 }, { 31, 4, 4, 4, 4, 4, 4 }, { 17, 17, 17, 17, 17, 17, 14 },
  { 17, 17, 17, 17, 17, 10, 4 }, { 17, 17, 17, 21, 21, 21, 10 }, { 17, 17, 10, 4, 10, 17, 17 },
  { 17, 17, 10, 4, 4, 4, 4 }, { 31, 1, 2, 4, 8, 16, 31 }, { 0, 0, 0, 0, 0, 12, 12 },
  { 0, 12, 12, 0, 12, 12, 0 }, { 0, 0, 0, 31, 0, 0, 0 }, { 1, 2, 2, 4, 8, 8, 16 }, { 0, 0, 0, 0, 0, 0, 0 },
};
static int BigWidth(const std::string& s, int cell) { return static_cast<int>(s.size()) * 6 * cell - cell; }
static void BigText(int x, int y, const std::string& s, int cell, bool dots) {
  for (char ch : s) {
    const char c = static_cast<char>(toupper(static_cast<unsigned char>(ch)));
    const char* at = c ? strchr(kBigChars, c) : nullptr;
    if (at) {
      const unsigned char* rows = kBigRows[at - kBigChars];
      for (int r = 0; r < 7; ++r)
        for (int b = 0; b < 5; ++b) {
          if (!(rows[r] & (16 >> b))) continue;
          const int px = x + b * cell, py = y + r * cell;
          if (px < 0 || py < 0 || px + cell > 1080 || py + cell > 2400) continue;
          if (dots) {
            const int rad = std::max(1, cell * 2 / 5), cx = px + cell / 2, cy = py + cell / 2;
            for (int dy = -rad; dy < rad; ++dy) {
              const double yy = dy + 0.5;
              const int half = static_cast<int>(std::sqrt(std::max(0.0, rad * rad - yy * yy)) + 0.5);
              if (half > 0) gr_fill(cx - half, cy + dy, cx + half, cy + dy + 1);
            }
          } else {
            const int gap = std::max(1, cell / 8);
            gr_fill(px, py, px + cell - gap, py + cell - gap);
          }
        }
    }
    x += 6 * cell;
  }
}

// Big type: the theme's big_font atlas when it has one, else the block font.
int ScreenRecoveryUI::BigW(const std::string& s, int cell) const {
  if (!big_font_w_) return BigWidth(s, cell);
  int w = 0;
  for (char c : s) w += c >= ' ' && c < 127 ? big_adv_[c - ' '] : big_font_w_;
  return w;
}
// Mid-size display type: the mid_font atlas, proportional; falls back to bold TText.
int ScreenRecoveryUI::MidW(const std::string& s) const {
  if (!mid_font_w_) return BW(s, true);
  int w = 0;
  for (char c : s) w += c >= ' ' && c < 127 ? mid_adv_[c - ' '] : mid_font_w_;
  return w;
}
void ScreenRecoveryUI::MidT(int x, int y, const std::string& s) const {
  if (!mid_font_w_) {
    BText(x, y, s, true);
    return;
  }
  auto* self = const_cast<ScreenRecoveryUI*>(this);
  std::swap(self->theme_font_, self->mid_font_);
  std::swap(self->theme_font_w_, self->mid_font_w_);
  std::swap(self->theme_font_h_, self->mid_font_h_);
  const int x0 = x;
  TextRun(true, x, y, x, 0, s);
  for (char c : s) {
    if (c < ' ' || c >= 127) continue;
    TText(x - mid_left_[c - ' '], y, std::string(1, c), false);
    x += mid_adv_[c - ' '];
  }
  TextRun(false, x0, y, x, theme_font_h_, s);
  std::swap(self->theme_font_, self->mid_font_);
  std::swap(self->theme_font_w_, self->mid_font_w_);
  std::swap(self->theme_font_h_, self->mid_font_h_);
}
int ScreenRecoveryUI::NameW(const std::string& s) const {
  if (!name_font_w_) return BW(s, true);
  int w = 0;
  for (char c : s) w += c >= ' ' && c < 127 ? name_adv_[c - ' '] : name_font_w_;
  return w;
}
void ScreenRecoveryUI::NameT(int x, int y, const std::string& s) const {
  if (!name_font_w_) {
    BText(x, y, s, true);
    return;
  }
  auto* self = const_cast<ScreenRecoveryUI*>(this);
  std::swap(self->theme_font_, self->name_font_);
  std::swap(self->theme_font_w_, self->name_font_w_);
  std::swap(self->theme_font_h_, self->name_font_h_);
  const int x0 = x;
  TextRun(true, x, y, x, 0, s);
  for (char c : s) {
    if (c < ' ' || c >= 127) continue;
    TText(x - name_left_[c - ' '], y, std::string(1, c), false);
    x += name_adv_[c - ' '];
  }
  TextRun(false, x0, y, x, theme_font_h_, s);
  std::swap(self->theme_font_, self->name_font_);
  std::swap(self->theme_font_w_, self->name_font_w_);
  std::swap(self->theme_font_h_, self->name_font_h_);
}
int ScreenRecoveryUI::BigH(int cell) const { return big_font_w_ ? big_font_h_ : cell * 7; }
void ScreenRecoveryUI::BigT(int x, int y, const std::string& s, int cell, bool dots) const {
  if (!big_font_w_) {
    BigText(x, y, s, cell, dots);
    return;
  }
  auto* self = const_cast<ScreenRecoveryUI*>(this);
  std::swap(self->theme_font_, self->big_font_);
  std::swap(self->theme_font_w_, self->big_font_w_);
  std::swap(self->theme_font_h_, self->big_font_h_);
  const int x0 = x;
  TextRun(true, x, y, x, 0, s);
  for (char c : s) {
    if (c < ' ' || c >= 127) continue;
    TText(x - big_left_[c - ' '], y, std::string(1, c), false);
    x += big_adv_[c - ' '];
  }
  TextRun(false, x0, y, x, theme_font_h_, s);
  std::swap(self->theme_font_, self->big_font_);
  std::swap(self->theme_font_w_, self->big_font_w_);
  std::swap(self->theme_font_h_, self->big_font_h_);
}

static inline void Col(theme::Rgb c) { gr_color(c.r, c.g, c.b, 255); }
static inline theme::Rgb StateTint(const theme::Theme& t, int state) {
  return state == 1 ? t.accent : state == 2 ? t.ok : state == 3 ? t.danger : t.idle;
}
// Like Fit, but a cut falls between words, never inside one.
static std::string FitWords(const std::string& s, int px, int cw) {
  const size_t n = static_cast<size_t>(std::max(0, px / std::max(1, cw)));
  if (s.size() <= n) return s;
  if (n <= 3) return s.substr(0, n);
  const size_t sp = s.rfind(' ', n - 3);
  return (sp == std::string::npos || sp == 0 ? s.substr(0, n - 3) : s.substr(0, sp)) + "...";
}
// A step for one short line: whole if it fits, else without its "(...)" or
// "from ..." tail, else cut between words.
static std::string FitWords(const std::string& s, int px, int cw);
static std::string ShortStep(const std::string& s, int px, int cw) {
  const size_t n = static_cast<size_t>(std::max(0, px / std::max(1, cw)));
  if (s.size() <= n) return s;
  std::string t = s;
  if (const size_t f = t.find(" from "); f != std::string::npos) t = t.substr(0, f);
  if (t.size() > n) {
    if (const size_t b = t.find(" ("); b != std::string::npos) t = t.substr(0, b);
  }
  return FitWords(t, px, cw);
}
static std::string Fit(const std::string& s, int px, int cw) {
  const size_t n = static_cast<size_t>(std::max(0, px / std::max(1, cw)));
  return s.size() <= n ? s : n > 3 ? s.substr(0, n - 3) + "..." : s.substr(0, n);
}
static std::string Lower(std::string s) {
  for (char& c : s) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
  return s;
}
static std::string Upper(std::string s) {
  for (char& c : s) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
  return s;
}

// ---- Text in the theme font (or the system font).
int ScreenRecoveryUI::TCW() const { return theme_font_w_ ? theme_font_w_ : char_width_; }
int ScreenRecoveryUI::TCH() const { return theme_font_h_ ? theme_font_h_ : char_height_; }
void ScreenRecoveryUI::TCenter(int cx, int y, const std::string& s, bool bold) const {
  BText(std::max(0, cx - BW(s, bold) / 2), y, s, bold);
}

// ---- Body text: proportional when the theme has body_font, measured with
// the baked advances; else the theme's fixed font. Console and installer
// output keep the fixed fonts (TText, DrawMonoLine).
int ScreenRecoveryUI::BW(const std::string& s, bool bold) const {
  if (!body_font_w_) return static_cast<int>(s.size()) * TCW();
  const auto& adv = body_adv_[bold ? 1 : 0];
  int w = 0;
  for (char c : s) w += c >= ' ' && c < 127 ? adv[c - ' '] : body_font_w_;
  return w;
}
void ScreenRecoveryUI::BText(int x, int y, const std::string& s, bool bold) const {
  if (!body_font_w_) return TText(x, y, s, bold);
  auto* self = const_cast<ScreenRecoveryUI*>(this);
  std::swap(self->theme_font_, self->body_font_);
  std::swap(self->theme_font_w_, self->body_font_w_);
  std::swap(self->theme_font_h_, self->body_font_h_);
  const int row = bold ? 1 : 0, x0 = x;
  TextRun(true, x, y, x, 0, s);
  for (char c : s) {
    if (c < ' ' || c >= 127) continue;
    if (c != ' ') TText(x - body_left_[row][c - ' '], y, std::string(1, c), bold);
    x += body_adv_[row][c - ' '];
  }
  TextRun(false, x0, y, x, theme_font_h_, s);
  std::swap(self->theme_font_, self->body_font_);
  std::swap(self->theme_font_w_, self->body_font_w_);
  std::swap(self->theme_font_h_, self->body_font_h_);
}
// Shortened with "..." to px of body text (either weight fits).
std::string ScreenRecoveryUI::BFit(const std::string& s, int px, int) const {
  auto w = [&](const std::string& x) { return std::max(BW(x, false), BW(x, true)); };
  if (w(s) <= px) return s;
  std::string t = s;
  while (!t.empty() && w(t + "...") > px) t.pop_back();
  while (!t.empty() && t.back() == ' ') t.pop_back();
  return t.empty() ? std::string() : t + "...";
}

// Opaque repaint of a patch of the current page behind live parts.
void ScreenRecoveryUI::Patch(int l, int t, int r, int b, theme::Rgb fill) const {
  l = std::max(l, 0), t = std::max(t, 0), r = std::min(r, 1080), b = std::min(b, 2400);
  if (r <= l || b <= t) return;
  const auto& img = act_home_ ? home_img_ : page_img_;
  if (img && theme_.activity_image) {
    DrawSurface(img.get(), l, t, r - l, b - t, l, t);
    return;
  }
  Col(fill);
  gr_fill(l, t, r, b);
}

void ScreenRecoveryUI::DrawBackdropThemed(bool home) const {
  const auto& img = home ? home_img_ : page_img_;
  if (img) {
    DrawSurface(img.get(), 0, 0, 1080, 2400, 0, 0);
    return;
  }
  gr_color(0, 0, 0, 255);
  gr_fill(0, 0, 1080, theme::kStatusBand);
  const theme::Theme& t = theme_;
  if (t.backdrop != theme::Backdrop::Gradient) {
    Col(t.bg);
    gr_fill(0, theme::kStatusBand, 1080, 2400);
    return;
  }
  for (int y = theme::kStatusBand; y < 2400; y += 16) {
    Col(theme::Mix(t.bg, t.bg2, y - theme::kStatusBand, 2400 - theme::kStatusBand));
    gr_fill(0, y, 1080, std::min(y + 16, 2400));
  }
}

void ScreenRecoveryUI::DrawCardThemed(int x, int y, int w, int h, int kind) const {
  using namespace style;
  const theme::Theme& t = theme_;
  if (y + h > 2400) h = 2400 - y;
  if (w <= 0 || h <= 0) return;
  const int r = std::min(t.radius, std::min(w, h) / 2);
  theme::Rgb top = t.surface, bottom = t.surface2, rim = t.rim;
  if (kind == 1) top = t.sel, bottom = t.sel2, rim = t.accent;
  if (kind == 2) top = t.press, bottom = t.press2, rim = t.ok;
  if (kind == 3) top = t.dsel, bottom = t.dsel2, rim = t.danger;
  if (kind == 4) top = t.dpress, bottom = t.dpress2, rim = t.danger;
  if (t.shadow)
    SoftShadow(x, y, w, h, r);
  if (kind && t.glow) Glow(x, y, w, h, r, rim, 90);
  RoundRect(x, y, w, h, r, top, bottom);
  if (t.rim_width || kind) Rim(x, y, w, h, r, kind ? std::max(3, t.rim_width) : t.rim_width, rim);
  if (kind) {
    Col(rim);
    gr_fill(x + 14, y + h / 2 - std::min(36, h / 3), x + 22, y + h / 2 + std::min(36, h / 3));
  }
}

// Back arrow drawn with fills, so it sits on any background.
void ScreenRecoveryUI::DrawBackArrow(bool selected) const {
  using namespace style;
  const theme::Theme& t = theme_;
  const int cx = kBackX + kBackSize / 2, cy = kBackY + kBackSize / 2;
  Dot(cx, cy, 52, selected ? t.sel : t.surface);
  if (selected) Rim(cx - 52, cy - 52, 104, 104, 52, 3, t.accent);
  Col(t.ink);
  for (int i = 0; i < 24; ++i) {
    gr_fill(cx + 10 - i, cy - 24 + i, cx + 16 - i, cy - 18 + i);
    gr_fill(cx + 10 - i, cy + 18 - i, cx + 16 - i, cy + 24 - i);
  }
}

void ScreenRecoveryUI::DrawPageHeaderThemed(bool back, bool back_selected) {
  const theme::Theme& t = theme_;
  DrawStatusBar();
  // Headline mode: the page name, else the theme title, both in display type
  // (the backdrop then carries no baked title: build.py leaves it out).
  const bool headline = t.page_name && (t.page_name_set || !page_img_);
  const std::string head = !page_name_.empty() ? page_name_ : t.title_text;
  if (!headline && !page_img_ && title_img_) {
    // Pre-rendered title, shifted right of the back arrow.
    const int x = back ? kBackX + kBackSize + 16 : 0;
    const int w = std::min<int>(gr_get_width(title_img_.get()), 1080 - x);
    DrawSurface(title_img_.get(), 0, 0, w, std::min<int>(gr_get_height(title_img_.get()), 244), x, 150);
  }
  if (headline && !head.empty()) {
    // Sub page: the page name is the headline, in the theme's display type.
    const int x = back ? kBackX + kBackSize + 40 : 60, room = 1040 - x;
    const std::string name = t.page_upper ? Upper(head) : head;
    Col(t.ink);
    const bool ask = name.back() == '?';
    if (!ask && big_font_w_ && BigW(name, 0) <= room && BigH(0) <= 230) {
      BigT(x, 273 - BigH(0) / 2, name, 0, false);
    } else if (!ask && name_font_w_ && NameW(name) <= room) {
      NameT(x, 273 - name_font_h_ / 2, name);  // a step down: still display type
    } else if (mid_font_w_ && MidW(name) <= room) {
      MidT(x, 273 - mid_font_h_ / 2, name);
    } else {
      // Two lines by words in the largest type that fits them; never cut.
      const size_t mid_sp = name.find(' ', name.size() / 2);
      const size_t sp = mid_sp != std::string::npos ? mid_sp : name.rfind(' ');
      const std::string a1 = sp == std::string::npos ? name : name.substr(0, sp);
      const std::string a2 = sp == std::string::npos ? "" : name.substr(sp + 1);
      if (mid_font_w_ && MidW(a1) <= room && MidW(a2) <= room && 2 * mid_font_h_ <= 240) {
        MidT(x, 273 - mid_font_h_ + 4, a1);
        MidT(x, 273 - 4, a2);
      } else {
        const int cols = std::max(1, room / std::max(1, TCW()));
        const int n = static_cast<int>(name.size() + cols - 1) / cols;
        for (int i = 0; i < n; ++i) BText(x, 273 - n * (TCH() + 4) / 2 + i * (TCH() + 4), name.substr(i * cols, cols), true);
      }
    }
    Col(t.rim);
    gr_fill(52, 396, 1028, 396 + std::max(1, t.rim_width));
  } else if (!page_img_) {
    const int x = back ? kBackX + kBackSize + 40 : 60;
    Col(t.ink);
    BText(x, 200, t.title_text, true);
    if (!t.subtitle_text.empty()) {
      Col(t.mute);
      BText(x, 200 + TCH() + 16, BFit(t.subtitle_text, 1040 - x, TCW()), false);
    }
    Col(t.rim);
    gr_fill(52, 396, 1028, 398);
  }
  if (back) DrawBackArrow(back_selected);
}

// ---- Home.
void ScreenRecoveryUI::DrawSelection(const Rect& r) const {
  using namespace style;
  const theme::Theme& t = theme_;
  // The Activity background follows the operation, including a working
  // slab filled with the accent itself. Use the same sampled state here.
  const bool panel = menu_->selection() == 8;
  const auto focus = panel ? theme::Readable(t.accent, ActBody(), 3.0) : t.accent;
  if (panel && act_style_ == theme::Activity::Ring) {
    // Follow the dial, clear of the tick labels a rectangular rim would
    // cross. A live arc restores 34px squares (24.1px half-diagonal).
    // Keep the entire stroke beyond that band and inside the ticks.
    const int outer = ring_.r + 30;
    Rim(ring_.cx - outer, ring_.cy - outer, outer * 2, outer * 2, outer, 4, focus);
    return;
  }
  const int radius = panel && (act_style_ == theme::Activity::Card || act_style_ == theme::Activity::Sheet)
                         ? t.act_radius : t.radius;
  const int rr = std::min(radius, std::min(r.w, r.h) / 2);
  switch (t.select) {
    case theme::Select::Glow:
      Glow(r.x, r.y, r.w, r.h, rr, focus, 120);
      Rim(r.x, r.y, r.w, r.h, rr, 3, focus);
      break;
    case theme::Select::Rim:
    case theme::Select::Sprite:
      Rim(r.x, r.y, r.w, r.h, rr, 4, focus);
      break;
    case theme::Select::Bar:
      Col(focus);
      gr_fill(r.x, r.y + 8, r.x + 10, r.y + r.h - 8);
      break;
  }
}

void ScreenRecoveryUI::DrawHomeItem(int i, const Rect& r, bool selected) {
  using namespace style;
  const theme::Theme& t = theme_;
  if (home_img_) {
    if (selected && home_sel_img_) DrawSurface(home_sel_img_.get(), r.x, r.y, r.w, r.h, r.x, r.y);
    else if (selected) DrawSelection(r);
    return;
  }
  const std::string label = menu_ ? menu_->TextItem(i) : "";
  switch (t.layout) {
    case theme::Layout::Radial: {
      const int cx = r.x + r.w / 2, cy = r.y + r.h / 2, R = std::min(r.w, r.h) / 2;
      Dot(cx, cy, R, selected ? t.accent : t.rim);
      Dot(cx, cy, R - 4, selected ? t.sel : t.surface);
      Col(t.ink);
      TCenter(cx, cy - TCH() / 2, BFit(label, r.w - 20, TCW()), selected);
      return;
    }
    case theme::Layout::Terminal: {
      if (selected) {
        Col(t.sel);
        gr_fill(r.x, r.y, r.x + r.w, r.y + r.h);
      }
      Col(selected ? t.ink : t.text);
      BText(r.x + 30, r.y + (r.h - TCH()) / 2, Lower("[" + std::to_string(i + 1) + "] " + label), selected);
      return;
    }
    case theme::Layout::Timeline: {
      // While a job runs with a known percent the rail is its progress: the
      // rail fills top to bottom and the nodes it has passed fill in.
      const bool run = activity_.state == 1 && activity_.show_percent;
      const int pass = run ? activity_.percent * 8 : -1;  // in 1/100 nodes
      const bool lit = run && pass >= i * 100 + 50;
      const int rx = r.x - 50;  // rail column, outside the action
      Col(t.rim);
      const int rail_top = i == 0 ? r.y + r.h / 2 : std::max(0, r.y - 30);  // the rail starts at the first node
      gr_fill(rx - 2, rail_top, rx + 2, std::min(2400, r.y + r.h + 30));
      if (run && pass > i * 100) {
        const int top = rail_top, span = r.y + r.h + 30 - rail_top;
        const int fill = std::min(span, span * (pass - i * 100) / 100);
        Col(t.accent);
        gr_fill(rx - 4, top, rx + 4, std::min(2400, top + fill));
      }
      Dot(rx, r.y + r.h / 2, 24, selected || lit ? t.accent : t.rim);
      Dot(rx, r.y + r.h / 2, 18, selected || lit ? t.accent : t.bg);
      Col(selected ? t.ink : t.text);
      if (mid_font_w_ && mid_font_h_ <= r.h) MidT(r.x + 30, r.y + (r.h - mid_font_h_) / 2, label);
      else BText(r.x + 30, r.y + (r.h - TCH()) / 2, label, selected);
      return;
    }
    default:
      DrawCardThemed(r.x, r.y, r.w, r.h, selected ? 1 : 0);
      Col(selected ? t.ink : t.text);
      BText(r.x + 40, r.y + (r.h - TCH()) / 2, BFit(label, r.w - 60, TCW()), selected);
      return;
  }
}

void ScreenRecoveryUI::DrawConsoleButtonThemed(const Rect& r) const {
  DrawCardThemed(r.x, r.y, r.w, r.h, console_open_ ? 1 : 0);
  Col(theme_.accent2);
  TCenter(r.x + r.w / 2, r.y + (r.h - TCH()) / 2, ">_ Console", true);
}

void ScreenRecoveryUI::DrawDashboardThemed() {
  geo_ = theme::HomeGeometry(theme_);
  DrawBackdropThemed(true);
  if (!home_img_ && title_img_) {
    DrawSurface(title_img_.get(), 0, 0, gr_get_width(title_img_.get()),
                std::min<int>(gr_get_height(title_img_.get()), geo_.title.h), 0, geo_.title.y);
  } else if (!home_img_) {
    Col(theme_.ink);
    BText(60, geo_.title.y + 54, theme_.title_text, true);
    if (!theme_.subtitle_text.empty()) {
      Col(theme_.mute);
      BText(60, geo_.title.y + 54 + TCH() + 16, BFit(theme_.subtitle_text, 980, TCW()), false);
    }
  }
  DrawStatusBar();
  const int sel = menu_->selection();
  // In index order, so each card of a card stack covers the one before.
  for (int i = 0; i < 8; ++i) DrawHomeItem(i, geo_.item[i], i == sel);
  DrawSampledActivity();
  if (!geo_.console_inside && !home_img_) DrawConsoleButtonThemed(geo_.console);
  if (sel == 8) DrawSelection(geo_.activity);
}

// ---- Activity presets. act_rect_, act_style_ and act_home_ are set by DrawActivity.
static theme::Activity PageStyle(theme::Activity s) {
  return s == theme::Activity::Statusbar ? theme::Activity::Slab
         : s == theme::Activity::Ring    ? theme::Activity::Card
                                         : s;
}

theme::Rgb ScreenRecoveryUI::ActBody() const {
  const theme::Theme& t = theme_;
  const Activity& a = activity_;
  if (act_style_ == theme::Activity::Slab && t.activity_image) return t.surface;
  if (act_style_ == theme::Activity::Slab)
    return a.state == 1 ? t.accent : a.state == 2 ? t.ok : a.state == 3 ? t.danger : t.surface;
  if (act_style_ == theme::Activity::ConsoleTail) return t.bg;
  if (act_style_ == theme::Activity::Statusbar) return t.track;
  return t.act;
}

void ScreenRecoveryUI::DrawActivityThemed() {
  using namespace style;
  const theme::Theme& t = theme_;
  const Activity& a = activity_;
  const Rect r = act_rect_;
  const theme::Rgb body = ActBody(), tint = StateTint(t, a.state);
  const bool on_body = act_style_ == theme::Activity::Slab && a.state && !t.activity_image;
  const theme::Rgb ink = theme::Readable(on_body ? t.bg : t.ink, body, 3.0),
                   mute = theme::Readable(on_body ? t.bg : t.mute, body);
  const std::string pct = a.show_percent ? std::to_string(a.percent) + "%" : "";
  const std::string adb = a.usb ? "ADB on" : "ADB off";
  const bool baked = theme_.activity_image && (act_home_ ? home_img_ : page_img_);
  const bool inner_console = !act_home_ || geo_.console_inside;
  const int cw = TCW(), ch = TCH();
  live_bar_ = {};
  ring_ = {};
  switch (act_style_) {
    case theme::Activity::Card:
    case theme::Activity::Sheet: {
      const int rr = std::min(t.act_radius, r.h / 2);
      if (!baked) {
        RoundRect(r.x, r.y, r.w, r.h, rr, t.act, t.act2);
        if (t.rim_width || a.state) Rim(r.x, r.y, r.w, r.h, rr, a.state ? 2 : t.rim_width, a.state ? tint : t.rim);
      }
      int y = r.y + 34;
      if (act_style_ == theme::Activity::Sheet) {
        Col(t.rim);
        gr_fill(r.x + r.w / 2 - 60, r.y + 16, r.x + r.w / 2 + 60, r.y + 26);
        y += 20;
      } else {
        Col(t.accent2);
        BText(r.x + 48, y, "ACTIVITY", true);
        y += ch + 24;
      }
      Col(a.usb ? t.ok : t.mute);
      BText(r.x + r.w - 48 - BW(adb, true), r.y + 34 + (act_style_ == theme::Activity::Sheet ? 20 : 0), adb, true);
      // The percent keeps one right edge whether USB reads on or off.
      const int adb_w = act_style_ == theme::Activity::Sheet ? std::max(BW("ADB on  ", true), BW("ADB off  ", true)) : 0;
      Col(ink);
      BText(r.x + 48, y, BFit(a.label, r.w - 96 - adb_w - BW(pct + " ", true), cw), true);
      if (!pct.empty()) {
        Col(a.state == 2 ? t.ok : t.accent2);
        BText(r.x + r.w - 48 - adb_w - BW(pct, true), y, pct, true);
      }
      live_bar_ = { r.x + 48, y + ch + 24, r.w - 96, 22 };
      Col(mute);
      BText(r.x + 48, live_bar_.y + 50, BFit(a.detail, r.w - 96 - (inner_console ? 300 : 0), cw), false);
      break;
    }
    case theme::Activity::Slab: {
      if (!baked || a.state) Patch(r.x, r.y, r.x + r.w, r.y + r.h, body);
      // Keep the headline's baseline area stable as the text changes. Use
      // the largest face that fits after reserving the adjacent readout.
      auto headline = [&](int top, int room, const std::string& text, bool big) {
        const int height = big ? BigH(1) : mid_font_h_;
        if (big && BigW(text, 1) <= room) {
          BigT(r.x + 40, top, text, 1, false);
        } else if (MidW(text) <= room) {
          MidT(r.x + 40, top + (height - mid_font_h_) / 2, text);
        } else {
          const int h = body_font_w_ ? body_font_h_ : ch;
          BText(r.x + 40, top + (height - h) / 2, BFit(text, room, cw), true);
        }
      };
      int y = r.y + 30;
      if (!act_home_ && theme::PageBar(t) && mid_font_w_) {
        // Edge-to-edge slab as on home: the state in display type (grey when
        // idle, like home's IDLE.), USB on the right, the step in body type,
        // the bar along the foot. The console bar below is drawn further down.
        const bool done = a.state != 3 && a.show_percent && a.percent >= 100;
        const std::string word = done ? "DONE" : !pct.empty() ? pct : Upper(a.label) + ".";
        Col(a.state ? ink : theme::Readable(t.mute, body, 3.0));
        headline(r.y + 14, 1000 - std::max(MidW("ADB OFF"), MidW("ADB ON")) - 24, word, false);
        Col(ink);
        MidT(1040 - MidW(Upper(adb)), r.y + 14, Upper(adb));
        Col(mute);
        const std::string step = done ? "Complete" : a.detail.empty() ? a.label : a.detail;
        PropT(40, r.y + 14 + mid_font_h_ + 4, PropFit(step, 1000), false);
        live_bar_ = { 40, r.y + r.h - 22, 1000, 10 };
        break;
      }
      if (r.h < 480 && mid_font_w_ && big_font_w_) {
        // Short poster slab (sub pages): state and percent in display type,
        // the step on one line, the bar, the USB line beside the console button.
        const int w = r.w - 80;
        Col(ink);
        const bool done = a.state != 3 && a.show_percent && a.percent >= 100;
        headline(y - 6, w - (pct.empty() ? 0 : MidW(pct) + 24), done ? "DONE" : Upper(a.label), false);
        if (!pct.empty()) MidT(r.x + r.w - 40 - MidW(pct), y - 6, pct);
        y += mid_font_h_ - 2;
        Col(mute);
        BText(r.x + 40, y, done ? "Complete" : ShortStep(a.detail, w, cw), false);
        live_bar_ = { r.x + 40, y + ch + 22, w, 16 };
        Col(ink);
        MidT(r.x + 40, r.y + r.h - mid_font_h_ - 18, Upper(adb));
        break;
      }
      if (r.h >= 480 && mid_font_w_ && big_font_w_) {
        // Poster slab (big_font + mid_font): the word or percent, the step in
        // display type (two lines at most), the bar, then the USB line in display type.
        const std::string big = !pct.empty() ? pct : Upper(a.label) + ".";
        if (t.hazard && a.state == 1) {
          // Hazard stripe: slanted opaque blocks across the top of the panel.
          Col(t.accent);
          for (int row = 0; row < 24; ++row)
            for (int bx = r.x + 40 - 24; bx < r.x + r.w - 40; bx += 36) {
              const int l = std::max(r.x + 40, bx + 24 - row), rr = std::min(r.x + r.w - 40, bx + 24 - row + 18);
              if (rr > l) gr_fill(l, y + row, rr, y + row + 1);
            }
          y += 40;
        }
        Col(a.state ? ink : t.mute);
        headline(y, r.w - 80, big, true);
        y += BigH(1) + 8;
        const int w = r.w - 80;
        const bool done = a.state != 3 && a.show_percent && a.percent >= 100;
        std::string line = done ? "COMPLETE" : a.state ? Upper(a.detail.empty() ? a.label : a.detail) : "";
        Col(ink);
        for (int n = 0; n < 2 && !line.empty(); ++n) {
          size_t cut = line.size();
          while (cut > 0 && MidW(line.substr(0, cut)) > w) {
            const size_t sp = line.rfind(' ', cut - 1);
            cut = sp == std::string::npos || sp == 0 ? cut - 1 : sp;
          }
          if (n == 1 && cut < line.size()) {
            while (cut > 0 && MidW(line.substr(0, cut) + "...") > w) --cut;
            MidT(r.x + 40, y, line.substr(0, cut) + "...");
            line.clear();
          } else {
            MidT(r.x + 40, y, line.substr(0, cut));
            line = cut < line.size() ? line.substr(line[cut] == ' ' ? cut + 1 : cut) : "";
          }
          y += mid_font_h_ - 4;
        }
        if (!a.state) {
          Col(mute);
          BText(r.x + 40, y, BFit(a.detail, w, cw), false);
          y += ch + 16;
        }
        live_bar_ = { r.x + 40, y + 12, w, 20 };
        Col(ink);
        MidT(r.x + 40, std::min(r.y + r.h - mid_font_h_ - 20, live_bar_.y + 48), Upper(adb));
        break;
      }
      if (r.h >= 480 && !a.state && !t.idle_prompt.empty()) {
        // A shell waiting for a command: the prompt, then the state lines.
        Col(ink);
        MidT(r.x + 40, y + 10, t.idle_prompt);
        y += (mid_font_w_ ? mid_font_h_ : ch) + 40;
      } else if (r.h >= 480) {
        const std::string big = !pct.empty() ? pct : Upper(a.label).substr(0, 8);
        const int cell = std::max(4, std::min(26, (r.w - 80) / std::max(1, BigWidth(big, 1))));
        Col(a.state ? ink : t.mute);
        BigT(r.x + 40, y + 10, big, cell, false);
        y += BigH(cell) + 50;
      }
      Col(ink);
      BText(r.x + 40, y, BFit(Upper(a.label), r.w - 80, cw), true);
      Col(mute);
      BText(r.x + 40, y + ch + 14, BFit(a.detail, r.w - 80, cw), false);
      live_bar_ = { r.x + 40, y + 2 * ch + 40, r.w - 80 - (inner_console && r.h < 480 ? 320 : 0), 20 };
      Col(ink);
      BText(r.x + 40, std::min(r.y + r.h - ch - 30, live_bar_.y + 50), adb, true);
      break;
    }
    case theme::Activity::Statusbar: {
      live_bar_ = r;
      Patch(r.x, r.y, r.x + r.w, r.y + r.h, t.track);
      // Progress runs along the bottom edge, like the pulse: never under text.
      if (a.percent && !a.pulse) {
        Col(tint);
        gr_fill(r.x, r.y + r.h - 10, r.x + r.w * a.percent / 100, r.y + r.h);
      }
      Col(t.ink);
      BText(r.x + 40, r.y + 28, BFit((pct.empty() ? "" : pct + "  -  ") + a.label, r.w - 80, cw), true);
      BText(r.x + 40, std::min(r.y + 28 + ch + 16, r.y + r.h - 10 - 8 - ch), BFit(adb + "  -  " + a.detail, r.w - 80, cw), false);
      break;
    }
    case theme::Activity::ConsoleTail: {
      // Text inset: 20 px in the panel, never nearer than 40 px to the screen edge.
      const int ix = std::max(r.x + 20, 40) - r.x;
      if (!baked) Patch(r.x, r.y, r.x + r.w, r.y + r.h, t.bg);
      const int line_h = ch + 14;
      int y = r.y + 20;
      if (r.h > 900) {
        // Split console: the header strip carries the progress fill.
        Col(t.surface);
        gr_fill(r.x, r.y, r.x + r.w, r.y + 110);
        if (a.percent) {
          Col(t.sel);
          gr_fill(r.x, r.y, r.x + r.w * a.percent / 100, r.y + 110);
        }
        Col(t.ink);
        TText(r.x + 40, r.y + (110 - ch) / 2, Fit(Lower("console - " + a.label + (pct.empty() ? "" : "  " + pct)), r.w - 280, cw), true);
        Col(a.usb ? t.ok : t.mute);
        TText(r.x + r.w - 40 - 7 * cw, r.y + (110 - ch) / 2, Lower(adb), false);
        y = r.y + 140;
      } else {
        // Lines stay inside the panel and left of a console button in it. On
        // sub pages the button row holds no text at all: lines end above it
        // and the "$ jobs" prompt goes, so the state, detail and adb lines fit.
        const bool page_pill = !act_home_ && inner_console;
        const int bottom = page_pill ? theme::kPageConsole.y - 8 : r.y + r.h - 10;
        if (page_pill) y = r.y + 10;
        auto room = [&](int yy) {
          return r.w - 2 * ix - (inner_console && yy + ch > r.y + r.h - 120 ? 320 : 0);
        };
        auto line = [&](theme::Rgb c, const std::string& text, bool bold) {
          if (y + ch > bottom) return;
          Col(c);
          TText(r.x + ix, y, Fit(text, room(y), cw), bold);
          y += line_h;
        };
        if (!page_pill) line(t.text, "$ jobs", false);
        line(a.state ? t.ink : t.mute, a.state ? "[1]+ " + Lower(a.label) : "(no jobs running)", a.state != 0);
        if (a.show_percent || a.pulse) {
          const int n = std::clamp((room(y) / std::max(1, cw)) - 7, 8, 24), lit = a.pulse ? 0 : n * a.percent / 100;
          line(tint, "[" + std::string(lit, '#') + std::string(n - lit, '.') + "] " + pct, true);
        }
        line(t.text, "> " + a.detail, false);
        line(a.usb ? t.ok : t.mute, a.usb ? "adb: on" : "adb: off", false);
        y += 10;
      }
      // Tail of the recovery log, dimmer.
      // Tight rows: installer art stays one picture (log_layout.h).
      const int tail_h = log_layout::Pitch(ch);
      const int tail_bottom = !act_home_ && inner_console && r.h <= 900 ? theme::kPageConsole.y - 8 : r.y + r.h - 20;
      const int rows = std::max(0, (tail_bottom - y) / tail_h);
      // An invisible tail must not rewrap the console's scroll buffer.
      if (console_open_ && rows == 0) break;
      // Only the foreground console owns its row breaks and scroll pitch.
      // A visible tail shares those rows, even if its own font is smaller.
      if (console_open_) ReadConsole(console_layout::Columns(mono_w_), std::max(1, log_layout::Pitch(mono_h_)));
      else ReadConsole(std::max(12, (r.w - 2 * ix) / std::max(1, cw)), tail_h);
      const int total = static_cast<int>(console_lines_.size());
      Col(t.mute);
      for (int i = std::max(0, total - rows); i < total; ++i, y += tail_h) {
        const int indent = console_lines_[i].first ? 0 : 2 * cw;
        TText(r.x + ix + indent, y, Fit(console_lines_[i].text, r.w - 2 * ix - indent, cw), false);
      }
      if (rows) live_bar_ = { r.x + ix, y, cw, ch };
      break;
    }
    case theme::Activity::Ring: {
      const int cx = r.x + r.w / 2, cy = r.y + r.h / 2, R = std::min(r.w, r.h) / 2 - 24;
      if (!baked) Dot(cx, cy, R + 24, t.act);
      ring_ = { cx, cy, R };
      DrawRingLive();
      Col(t.ink);
      if (t.ring_arc && a.state == 0 && !a.pulse && home_sel_img_) {
        // Idle hub art from the selected-state image.
        DrawSurface(home_sel_img_.get(), r.x, r.y, r.w, r.h, r.x, r.y);
      } else if (!pct.empty() && DrawDigits(cx, cy - 24, pct)) {
        Col(t.mute);
        TCenter(cx, cy + t.ring_digits.h / 2 - 8, BFit(Lower(a.label), 2 * R - 80, cw), false);
      } else if (!pct.empty()) {
        const int cell = std::max(4, R / 14);
        BigT(cx - BigW(pct, cell) / 2, cy - BigH(cell) / 2, pct, cell, false);
      } else {
        TCenter(cx, cy - ch / 2, BFit(a.label, 2 * R - 80, cw), true);
      }
      // Step and ADB below the ring (or below the whole radial menu).
      const int below = t.layout == theme::Layout::Radial ? 1640 : r.y + r.h + 30;
      Col(t.text);
      TCenter(540, below, BFit(a.state ? a.label + "  -  " + a.detail : a.detail, 1000, cw), false);
      Col(a.usb ? t.ok : t.mute);
      TCenter(540, below + ch + 20, adb, true);
      break;
    }
  }
  // Every style the live frames animate is drawn by the full frame the same
  // way, or the two buffers disagree and the part flashes at the flip rate
  // (tests/custom/fights.cpp: the console-tail cursor, the status bar pulse).
  if (act_style_ == theme::Activity::Card || act_style_ == theme::Activity::Sheet ||
      act_style_ == theme::Activity::Slab ||
      ((act_style_ == theme::Activity::ConsoleTail || act_style_ == theme::Activity::Statusbar) && activity_.state == 1))
    DrawActivityLiveThemed();
  // The console button inside the panel, also its touch target.
  if (!act_home_ && theme::PageBar(t)) {
    // Home's console bar, the same place and look: ink slab, the word and an arrow.
    const Rect c = theme::PageConsoleOf(t);
    const theme::Rgb fill = console_open_ ? t.accent : t.ink;
    Patch(c.x, c.y, c.x + c.w, c.y + c.h, fill);
    Col(theme::Readable(t.bg, fill, 4.5));
    MidT(40, c.y + (c.h - mid_font_h_) / 2, "CONSOLE");
    const int ax = 40 + MidW("CONSOLE") + 24, ay = c.y + c.h / 2;
    gr_fill(ax, ay - 4, ax + 44, ay + 4);
    for (int k = 0; k < 18; ++k) {
      gr_fill(ax + 26 + k, ay - 22 + k, ax + 34 + k, ay - 14 + k);
      gr_fill(ax + 26 + k, ay + 14 - k, ax + 34 + k, ay + 22 - k);
    }
  } else if (inner_console) {
    const Rect c = act_home_ ? geo_.console : theme::kPageConsole;
    const int rr = std::min(t.radius, c.h / 2);
    RoundRect(c.x, c.y, c.w, c.h, rr, console_open_ ? t.sel : Mix(body, t.ink, 1, 8),
              console_open_ ? t.sel2 : Mix(body, t.ink, 1, 10));
    // A clear button on any panel: the frame stands 3:1 off the panel body and
    // the label 4.5:1 off the pill (retro-crt: amber ink on an amber slab was
    // a faint frameless word).
    const theme::Rgb pill = console_open_ ? t.sel : Mix(body, t.ink, 1, 8);
    Rim(c.x, c.y, c.w, c.h, rr, 3, theme::Readable(console_open_ ? t.accent : Mix(body, t.ink, 1, 3), body, 3.0));
    Col(theme::Readable(on_body && !console_open_ ? t.bg : t.ink, pill, 4.5));
    // The label fits inside the pill with 16 px each side, or gets shorter.
    std::string label = ">_ Console";
    if (BW(label) > c.w - 32) label = "Console";
    if (BW(label) > c.w - 32) label = ">_";
    TCenter(c.x + c.w / 2, c.y + (c.h - ch) / 2, label, true);
  }
}

void ScreenRecoveryUI::DrawRingLive() {
  using namespace style;
  const theme::Theme& t = theme_;
  const Activity& a = activity_;
  if (!ring_.r) return;
  if (t.ring_arc) {
    // Continuous arc: 180 overlapping dots on a track; nothing lit while idle.
    const int n = 180, lit = n * a.percent / 100, head = static_cast<int64_t>(now() * 90) % n;
    const theme::Rgb tint = StateTint(t, a.state == 0 ? 1 : a.state);
    if (a.state == 0 && !a.pulse) return;
    // Restore the entire arc before blending its track. An antialiased
    // track cannot erase its own edges on a two-flip-old buffer.
    for (int i = 0; i < n; ++i) {
      const double ang = -M_PI / 2 + 2 * M_PI * i / n;
      const int px = ring_.cx + static_cast<int>(ring_.r * std::cos(ang)), py = ring_.cy + static_cast<int>(ring_.r * std::sin(ang));
      Patch(px - 17, py - 17, px + 17, py + 17, t.act);
    }
    // The image already carries its track. On a solid disc draw the
    // original wider track after the last overlapping patch.
    if (!t.activity_image) {
      for (int i = 0; i < n; i += 2) {
        const double ang = -M_PI / 2 + 2 * M_PI * i / n;
        Dot(ring_.cx + static_cast<int>(ring_.r * std::cos(ang)),
            ring_.cy + static_cast<int>(ring_.r * std::sin(ang)), 17, t.hero_off);
      }
    }
    for (int i = 0; i < n; ++i) {
      const double ang = -M_PI / 2 + 2 * M_PI * i / n;
      const int bx = ring_.cx + static_cast<int>(ring_.r * std::cos(ang));
      const int by = ring_.cy + static_cast<int>(ring_.r * std::sin(ang));
      const bool on = a.pulse ? (head - i + n) % n < 40 : a.state != 0 && i < lit;
      Dot(bx, by, 15, on ? tint : t.hero_off);
    }
    return;
  }
  const int beads = 48, lit = beads * a.percent / 100;
  const int head = static_cast<int64_t>(now() * 24) % beads;
  const theme::Rgb tint = StateTint(t, a.state == 0 ? 2 : a.state);
  for (int i = 0; i < beads; ++i) {
    const double ang = -M_PI / 2 + 2 * M_PI * i / beads;
    const int bx = ring_.cx + static_cast<int>(ring_.r * std::cos(ang));
    const int by = ring_.cy + static_cast<int>(ring_.r * std::sin(ang));
    if (a.pulse) Patch(bx - 13, by - 13, bx + 13, by + 13, t.act);
    theme::Rgb c = t.hero_off;
    if (a.pulse) {
      const int d = (head - i + beads) % beads;
      if (d < 10) c = Mix(tint, t.hero_off, d, 10);
    } else if (i < lit || (a.state == 0 && i < beads * batt_capacity_ / 100)) {
      c = tint;
    }
    Dot(bx, by, 11, c);
  }
}

void ScreenRecoveryUI::DrawActivityLiveThemed() {
  using namespace style;
  const theme::Theme& t = theme_;
  const Activity& a = activity_;
  const double tm = now();
  if (act_style_ == theme::Activity::Ring) {
    if (a.pulse) DrawRingLive();
    return;
  }
  if (act_style_ == theme::Activity::Statusbar) {
    if (!a.pulse) return;
    const Rect r = live_bar_;
    Patch(r.x, r.y + r.h - 10, r.x + r.w, r.y + r.h, t.track);
    const int x = r.x + static_cast<int64_t>(tm * 500) % std::max(1, r.w - 240);
    Col(t.accent);
    gr_fill(x, r.y + r.h - 10, x + 240, r.y + r.h);
    return;
  }
  if (act_style_ == theme::Activity::ConsoleTail) {
    // Blinking block cursor below the last line.
    const Rect r = live_bar_;
    if (r.empty()) return;
    Patch(r.x, r.y, r.x + r.w, r.y + r.h, t.bg);
    if (static_cast<int64_t>(tm * 2) % 2 == 0) {
      Col(t.text);
      gr_fill(r.x, r.y, r.x + r.w, r.y + r.h);
    }
    return;
  }
  const Rect b = live_bar_;
  if (b.empty()) return;
  const theme::Rgb body = ActBody();
  const bool slab = act_style_ == theme::Activity::Slab;
  Patch(b.x - 2, b.y - 2, b.x + b.w + 2, b.y + b.h + 2, body);
  const int rr = slab ? 0 : b.h / 2;
  const theme::Rgb track = slab && a.state && !t.activity_image ? Mix(body, t.bg, 1, 2) : t.track;
  if (t.bar_segments && !a.pulse) {
    // Opaque blocks with 8 px gaps, lit up to the percent.
    // At least 1 px per block: a bar too narrow for its count gets fewer blocks.
    const int n = std::max(1, std::min(t.bar_segments, (b.w + 8) / 9)), pitch = (b.w + 8) / n, lit = n * a.percent / 100;
    for (int k = 0; k < n; ++k) {
      Col(k < lit ? StateTint(t, a.state == 0 ? 2 : a.state) : t.track);
      gr_fill(b.x + k * pitch, b.y, b.x + k * pitch + pitch - 8, b.y + b.h);
    }
    return;
  }
  RoundRect(b.x, b.y, b.w, b.h, rr, track, track);
  int l = b.x, w = 0;
  if (a.pulse) {
    l = b.x + static_cast<int64_t>(tm * 420) % std::max(1, b.w - 200);
    w = 200;
  } else if (a.percent) {
    w = std::max(b.h, b.w * a.percent / 100);
  }
  if (!w) return;
  const theme::Rgb fill = slab && a.state && !t.activity_image ? t.bg : StateTint(t, a.state == 0 ? 2 : a.state);
  RoundRect(l, b.y, w, b.h, rr, fill, fill);
}

// ---- Install centrepieces.
void ScreenRecoveryUI::DrawInstallThemed() {
  using namespace style;
  const theme::Theme& t = theme_;
  const bool determinate = progressBarType == DETERMINATE;
  const int percent =
      determinate ? std::clamp(static_cast<int>((progressScopeStart + progress * progressScopeSize) * 100), 0, 100) : 0;
  const bool error = current_icon_ == ERROR;
  const std::string step = last_step_.empty() ? "Recovery operation" : last_step_;
  // One phase is one rail entry: live counts ("(2.1 / 6.0 GiB)", "from x") do not start a new one.
  std::string phase = step;
  if (const size_t f = phase.find(" from "); f != std::string::npos) phase = phase.substr(0, f);
  if (const size_t b = phase.find(" ("); b != std::string::npos) phase = phase.substr(0, b);
  if (steps_.empty() || steps_.back() != phase) {
    steps_.push_back(phase);
    if (steps_.size() > 6) steps_.erase(steps_.begin());
  }
  const int cw = TCW(), ch = TCH();
  switch (t.install) {
    case theme::Install::Ring:
    case theme::Install::Sheet: {
      if (t.install == theme::Install::Sheet) {
        RoundRect(0, 760, 1080, 1180, 48, t.surface, t.surface);
        Col(t.rim);
        gr_fill(480, 784, 600, 796);
        Col(t.ink);
        TCenter(540, 830, error ? "Failed" : determinate && percent >= 100 ? "Installed" : "Installing", true);
        hero_cx_ = 540, hero_cy_ = 1240, hero_r_ = 220;
      } else {
        hero_cx_ = 540, hero_cy_ = 1080, hero_r_ = 300;
      }
      DrawHeroRing();
      // Finished: say so; the last step and the warning are over.
      const bool done = determinate && percent >= 100 && !error;
      Col(t.text);
      TCenter(540, hero_cy_ + hero_r_ + 100, done ? "Complete" : BFit(step, 960, cw), false);
      Col(t.mute);
      if (!done) TCenter(540, hero_cy_ + hero_r_ + 160, "Do not power off", false);
      break;
    }
    case theme::Install::Steps: {
      // The rail lists the distinct steps seen so far; the last one runs.
      const int x = 120, y0 = 520, pitch = 200;
      const int n = static_cast<int>(steps_.size());
      Col(t.accent);
      gr_fill(x - 4, y0, x + 4, y0 + (n - 1) * pitch + 1);
      for (int i = 0; i < n; ++i) {
        const int y = y0 + i * pitch;
        const bool now_step = i == n - 1;
        Dot(x, y, 28, now_step && error ? t.danger : t.accent);
        Dot(x, y, 20, now_step ? t.bg : t.accent);
        Col(now_step ? t.ink : t.mute);
        // Steps behind the running one are over: "Installing x" reads "Installed x";
        // when the whole install is done the running node says "Complete".
        const bool done = determinate && percent >= 100 && !error;
        std::string label = now_step && done ? "Complete" : steps_[i];
        // A phase behind the running one has finished.
        if (!now_step && label.rfind("Installing ", 0) == 0) label = "Installed " + label.substr(11);
        if (now_step && !done) label = step;  // the running phase shows its live counts
        BText(x + 70, y - ch / 2, BFit(label, 1080 - x - 130, cw), now_step);
        if (now_step) {
          RoundRect(x + 70, y + ch, 800, 18, 9, t.track, t.track);
          if (determinate && percent) RoundRect(x + 70, y + ch, std::max(18, 800 * percent / 100), 18, 9, t.accent, t.accent);
          Col(t.mute);
          BText(x + 70, y + ch + 40, error ? "Failed" : determinate ? std::to_string(percent) + "% overall" : "Working", false);
        }
      }
      break;
    }
    case theme::Install::Big: {
      const std::string big = error ? "ERROR" : determinate ? std::to_string(percent) + "%" : "WORKING";
      const int cell = std::min(40, 960 / std::max(1, BigWidth(big, 1)));
      Col(error ? t.danger : t.ink);
      BigT(540 - BigW(big, cell) / 2, 560, big, cell, t.big_dots);
      Col(t.text);
      // The step under the number, two lines at most, cut only between words;
      // the bar and the warning follow it (no empty band).
      const std::string s = determinate && percent >= 100 && !error ? "DONE" : Upper(step);
      const size_t cols = static_cast<size_t>(960 / std::max(1, cw));
      int ty = 560 + BigH(cell) + 60;
      std::string first = s, second;
      if (s.size() > cols) {
        size_t sp = s.rfind(' ', cols);
        if (sp == std::string::npos || sp == 0) sp = cols;
        first = s.substr(0, sp);
        second = FitWords(s.substr(sp + (s[sp] == ' ' ? 1 : 0)), 960, cw);
        if (second.find(' ') == std::string::npos) second.clear();  // a lone fragment says nothing
      }
      TCenter(540, ty, first, true);
      if (!second.empty()) TCenter(540, ty += ch + 16, second, true);
      const int bar_y = ty + ch + 80;
      // Segmented bar: 20 opaque blocks.
      for (int k = 0; k < 20; ++k) {
        Col(determinate && k < percent / 5 ? t.accent : t.track);
        gr_fill(90 + k * 46, bar_y, 90 + k * 46 + 36, bar_y + 90);
      }
      Col(t.danger);
      const std::string warn = determinate && percent >= 100 ? "" : "DO NOT POWER OFF";
      if (mid_font_w_) MidT(540 - MidW(warn) / 2, bar_y + 130, warn);
      else TCenter(540, bar_y + 160, warn, true);
      break;
    }
  }
}

// ---- Sub page rows and headings (docs/THEMES.md "Sub pages").
// Row box (x, y, w, h) is the stock menu bar, so touch rows stay unchanged.
void ScreenRecoveryUI::DrawRowThemed(int x, int y, int w, int h, int kind) const {
  using namespace style;
  const theme::Theme& t = theme_;
  if (y + h > 2400) h = 2400 - y;
  if (w <= 0 || h <= 0) return;
  switch (t.row_style) {
    case theme::RowStyle::Card:
      return DrawCardThemed(x, y, w, h, kind);
    case theme::RowStyle::List: {
      // Full-bleed row between the screen margins, hairline below.
      const int l = 0, r = 1080;
      const theme::Rgb body = RowGround(kind);
      // Rows live on sub pages only: an unselected row on a baked page
      // (activity_image) takes its ground from page_image, never from
      // whichever backdrop the last Activity draw used (act_home_ can still
      // say home during a live frame).
      if (!kind && page_img_ && t.activity_image) {
        DrawSurface(page_img_.get(), l, y, r - l, std::min(y + h, 2400) - y, l, y);
      } else if (t.activity_image) {
        Col(body);  // Patch would copy a backdrop over the selection
        gr_fill(l, y, r, std::min(y + h, 2400));
      } else {
        Patch(l, y, r, y + h, body);
      }
      Col(t.rim);
      gr_fill(l, y + h - std::max(1, t.rim_width), r, y + h);
      break;
    }
    case theme::RowStyle::Flat: {
      if (kind) {
        Col(kind >= 3 ? t.danger : t.accent);
        gr_fill(x, y + 12, x + 8, y + h - 12);
      }
      break;
    }
  }
}

theme::Rgb ScreenRecoveryUI::RowGround(int kind) const {
  const theme::Theme& t = theme_;
  if (t.row_style == theme::RowStyle::Flat) return t.bg;
  switch (kind) {
    case 1: return t.sel;
    case 2: return t.press;
    case 3: return t.dsel;
    case 4: return t.dpress;
    default: return t.row_style == theme::RowStyle::List ? t.bg : t.surface;
  }
}

// Title of a plain row in the theme's type, the marker at its right end.
void ScreenRecoveryUI::DrawRowTextThemed(int x, int y, int w, int h, const std::string& item, bool selected) const {
  const theme::Theme& t = theme_;
  const int pad = t.row_style == theme::RowStyle::List ? 64 - x : 40;
  const theme::Rgb ground = RowGround(selected ? 1 : 0);
  int idx = -1;
  for (size_t i = 0; i < page_items_.size(); ++i)
    if (page_items_[i] == item) idx = static_cast<int>(i);
  // "Label     value" rows (Settings): the value takes the marker's place.
  std::string title = item, value;
  const bool package = menu_rows::Package(item);
  if (const size_t gap = item.find("  "); !package && gap != std::string::npos && gap > 0) {
    const size_t v = item.find_first_not_of(' ', gap);
    if (v != std::string::npos) title = item.substr(0, gap), value = item.substr(v);
  }
  std::string marker;
  if (!value.empty()) marker = value;
  else if (t.row_marker == theme::RowMarker::Chevron) marker = ">";
  else if (t.row_marker == theme::RowMarker::Index && idx >= 0)
    marker = (idx + 1 < 10 ? "0" : "") + std::to_string(idx + 1);
  // Full-bleed rows end left of the scroll bar (theme::kScrollBarLeft) when the menu scrolls.
  const int right = t.row_style == theme::RowStyle::List ? (rows_scroll_ ? theme::kScrollBarLeft - 24 : 1080 - 40) : x + w - 40;
  const int mw = BW(marker);
  if (!marker.empty()) {
    Col(theme::Readable(selected ? t.ink : t.mute, ground));
    BText(right - mw, y + (h - TCH()) / 2, marker, false);
  }
  // File and path names keep their case.
  const bool name_like = title.find('.') != std::string::npos || (!title.empty() && (title[0] == '/' || title.back() == '/'));
  const std::string text = t.row_upper && !name_like ? Upper(title) : title;
  const int room = right - (x + pad) - (mw ? mw + 24 : 0);
  Col(theme::Readable(selected ? t.ink : t.text, ground));
  if (t.row_display && mid_font_w_ && MidW(text) <= room && mid_font_h_ <= h - 8) {
    MidT(x + pad, y + (h - mid_font_h_) / 2, text);
  } else {
    const auto fitted = package ? menu_rows::FitPackage(text, [&](const std::string& name) {
      return std::max(BW(name, false), BW(name, true)) <= room;
    }) : BFit(text, room, TCW());
    BText(x + pad, y + (h - TCH()) / 2, fitted, selected);
  }
}

// Header lines of a sub page under the headline. The first line already
// shown as the page name is skipped; a question reads in ink, the rest mute.
int ScreenRecoveryUI::DrawPageHeadings(int x, int y, const std::vector<std::string>& headers) const {
  const theme::Theme& t = theme_;
  // TextMenu scrolls the rows, never its header. Leave room for the key
  // hint, both gaps and the first three choices. At least two slots are
  // needed when scrolling because a drag can hide both partial rows.
  const int pitch = std::max(TCH() + 8, body_font_h_);
  const int rows = std::clamp(static_cast<int>(page_items_.size()), 1, 3);
  const int room = kActivityTop - char_height_ - 24 - y - 20 - rows * (3 * menu_char_height_ + 8) + 8;
  const size_t capacity = std::max(1, room / pitch);
  struct Line { std::string text; bool ask; };
  std::vector<Line> lines;
  size_t path_start = 0, path_count = 0;
  for (size_t i = 0; i < headers.size(); ++i) {
    std::string h = headers[i];
    if (i == 0 && !page_name_.empty() && h.rfind(page_name_, 0) == 0) {
      // "Mount / unmount  -  2 of 8 mounted" keeps "2 of 8 mounted".
      const size_t dash = h.find("  -  ");
      if (dash == std::string::npos) continue;
      h = h.substr(dash + 5);
    }
    const bool ask = h.find('?') != std::string::npos;
    auto wrapped = theme::WrapHeading(h, 1080 - 2 * x, [&](const std::string& line) { return BW(line, ask); });
    if (!h.empty() && h[0] == '/' && wrapped.size() > path_count) {
      path_start = lines.size();
      path_count = wrapped.size();
    }
    for (const auto& text : wrapped) lines.push_back({text, ask});
  }
  if (lines.size() > capacity) {
    // Omit the middle of a deep directory first, preserving the filename,
    // prompts and final components. Otherwise keep the heading's two ends.
    const size_t remove = lines.size() - capacity + 1;
    const size_t first = path_count >= remove ? path_start + (path_count > remove + 1 ? 1 : 0)
                                              : (lines.size() - remove) / 2;
    lines.erase(lines.begin() + first, lines.begin() + first + remove);
    lines.insert(lines.begin() + first, Line{"...", false});
  }
  int dy = 0;
  for (const auto& line : lines) {
    Col(line.ask ? t.ink : t.accent2);
    BText(x, y + dy, line.text, line.ask);
    dy += pitch;
  }
  return dy ? dy + 8 : 0;
}

// A short first header names the page ("Advanced", "Mount / unmount" is too
// long only when it carries counts); questions and paths are not names.
std::string ScreenRecoveryUI::PageNameOf(const std::vector<std::string>& headers) {
  if (headers.empty()) return {};
  std::string h = headers[0];
  if (h.rfind("Choose a package", 0) == 0) return "Install";  // the package picker
  if (const size_t dash = h.find("  -  "); dash != std::string::npos) h = h.substr(0, dash);
  // "Mount / unmount" reads as "Mount" in a headline.
  if (const size_t sl = h.find(" / "); sl != std::string::npos && h.size() > 12) h = h.substr(0, sl);
  // A short question is the headline of a confirm dialog.
  const bool ask = !h.empty() && h.back() == '?';
  if (h.empty() || h.size() > (ask ? 28u : 18u) || h.find(':') != std::string::npos || h[0] == '/') return {};
  for (size_t i = 0; i < h.size(); ++i)  // a path, not a name
    if (h[i] == '/' && i + 1 < h.size() && h[i + 1] != ' ') return {};
  return h;
}

// ---- Text-only pages (logs, install log, errors).
// The panel the log sits in: a card, or for list/flat rows a plain page
// under a hairline.
void ScreenRecoveryUI::DrawLogPanel(int x, int y, int w, int h) const {
  const theme::Theme& t = theme_;
  if (t.is_default() || t.row_style == theme::RowStyle::Card) return DrawCard(x, y, w, h, 0);
  Col(t.rim);
  gr_fill(52, y, 1028, y + std::max(1, t.rim_width));
}
int ScreenRecoveryUI::LogPitch() const {
  // Log rows are the fixed font: tight, so installer art stays one picture.
  return log_layout::Pitch(mono_h_);
}
// One log row: errors in danger, warnings in warn, the rest in text, every
// ink readable on the page; fixed font, so installer columns line up.
void ScreenRecoveryUI::DrawLogRow(int x, int y, const std::string& row) const {
  const theme::Theme& t = theme_;
  theme::Rgb ink = t.is_default() ? theme::Rgb{ 196, 196, 196 } : t.text;
  std::string low = row;
  std::transform(low.begin(), low.end(), low.begin(), ::tolower);
  if (row.rfind("E:", 0) == 0 || low.find("error") != std::string::npos || low.find("aborted") != std::string::npos ||
      low.find("failed") != std::string::npos)
    ink = t.danger;
  else if (row.rfind("W:", 0) == 0)
    ink = t.warn;
  const theme::Rgb ground = t.is_default() || t.row_style == theme::RowStyle::Card ? t.surface : t.bg;
  Col(theme::Readable(ink, ground));
  // Built-in fixed font in every theme: installer output keeps its columns.
  DrawMonoLine(x, y + (LogPitch() - mono_h_) / 2, row, false);
}

// Big percent from the ring_digits strip in home_sel_image: cells "0123456789%".
bool ScreenRecoveryUI::DrawDigits(int cx, int cy, const std::string& s) const {
  const Rect d = theme_.ring_digits;
  if (d.empty() || !home_sel_img_) return false;
  const int cw = d.w / 11;
  for (char c : s)
    if (c != '%' && (c < '0' || c > '9')) return false;
  int x = cx - cw * static_cast<int>(s.size()) / 2;
  for (char c : s) {
    const int k = c == '%' ? 10 : c - '0';
    DrawSurface(home_sel_img_.get(), d.x + k * cw, d.y, cw, d.h, x, cy - d.h / 2);
    x += cw;
  }
  return true;
}

// ---- Background animation layer (theme key rain_font; off by default).
// Falling glyph streams (theme::RainDrops) are drawn as the last layer of a
// full frame, but only into cells whose pixels, with a margin, are still bare
// background: the rain shows behind everything and never touches text or a
// control, so readability and contrast are those of the page without it.
// Every frame that shows a new step is a full frame (DrawAnimationFrame).
bool ScreenRecoveryUI::RainOn() const { return rain_font_ && !theme_.is_default() && Styled(); }

int ScreenRecoveryUI::RainTick() const {
  if (now() < rain_pause_until_ && rain_drawn_tick_ >= 0) return rain_drawn_tick_;
  return static_cast<int>(now() * std::max(1, theme_.rain_fps));
}

void ScreenRecoveryUI::DrawRain() {
  if (!RainOn() || picker_) return;
  const unsigned char* px = nullptr;
  int stride = 0;
  if (!RainFrame(&px, &stride) || !px) return;
  const int tick = RainTick();
  rain_drawn_tick_ = tick;
  std::vector<theme::RainDrop> drops;
  theme::RainDrops(tick, rain_w_, rain_h_, 94, &drops);
  std::vector<theme::Rect> block;
  RainBlockText(&block);
  if (act_home_ && HasDashboard() && !console_open_ && !cred_open_) {
    // No movement over an action (themes.cpp live check) or the console button.
    for (int i = 0; i < 8; ++i) block.push_back(geo_.item[i]);
    block.push_back(geo_.console);
  }
  if (console_open_) block.push_back(theme::PageActivityOf(theme_));
  const theme::Rgb bg = theme_.bg;
  const int lim = std::max({ bg.r, bg.g, bg.b }) + 12, m = 12;
  std::vector<const theme::RainDrop*> show;
  for (const auto& d : drops) {
    const int l = std::max(0, d.x - m), t = std::max(theme::kStatusBand, d.y - m);
    const int r = std::min(1080, d.x + rain_w_ + m), b = std::min(2400, d.y + rain_h_ + m);
    if (d.x + rain_w_ > 1080 || d.y + rain_h_ > 2400) continue;
    bool bare = true;
    for (const auto& k : block)
      if (l < k.x + k.w && k.x < r && t < k.y + k.h && k.y < b) { bare = false; break; }
    for (int y = t; y < b && bare; ++y) {
      const unsigned char* row = px + static_cast<long>(y) * stride;
      for (int x = l; x < r; ++x) {
        const unsigned char* p = row + x * 4;
        if (p[0] > lim || p[1] > lim || p[2] > lim) { bare = false; break; }
      }
    }
    if (bare) show.push_back(&d);
  }
  const theme::Rgb a = theme_.accent, white{ 255, 255, 255 };
  const int peak = std::clamp(theme_.rain_peak, 0, 100);
  for (const auto* d : show) {
    theme::Rgb c;
    if (d->level == 255) {
      c = theme::Mix(a, white, 1, 3);
      const int k = std::min(100, peak * 3 / 2);
      c = { c.r * k / 100, c.g * k / 100, c.b * k / 100 };
    } else {
      const int k = peak * d->level / 200;
      c = { a.r * k / 100, a.g * k / 100, a.b * k / 100 };
    }
    if (c.r + c.g + c.b < 24) continue;
    gr_color(c.r, c.g, c.b, 255);
    RainGlyph(d->x, d->y, d->glyph);
  }
}
