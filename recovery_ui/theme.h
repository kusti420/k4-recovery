#pragma once
// Recovery themes: a key=value file plus optional sprites. No exceptions, no
// RTTI, no allocation-heavy parsing: a bad file falls back to the default.
// See docs/THEMES.md for the format.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace theme {

struct Rgb { int r, g, b; };
inline bool operator==(Rgb a, Rgb b) { return a.r == b.r && a.g == b.g && a.b == b.b; }

// WCAG contrast. Readable() moves a text colour toward white or black (the
// side that is further from the ground) until it reaches `ratio` against
// `bg`: a theme's dim ink (mute, noise rows) stays dim but never unreadable.
inline double Channel(int c) {
  const double v = c / 255.0;
  return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4);
}
inline double Luminance(Rgb c) { return .2126 * Channel(c.r) + .7152 * Channel(c.g) + .0722 * Channel(c.b); }
inline double Contrast(Rgb a, Rgb b) {
  const double x = Luminance(a), y = Luminance(b);
  return (std::max(x, y) + .05) / (std::min(x, y) + .05);
}
inline Rgb Readable(Rgb fg, Rgb bg, double ratio = 4.5) {
  const Rgb to = Luminance(bg) < .18 ? Rgb{ 255, 255, 255 } : Rgb{ 0, 0, 0 };
  for (int k = 0; k <= 16 && Contrast(fg, bg) < ratio; ++k)
    fg = { fg.r + (to.r - fg.r) / 4 + (to.r > fg.r ? 1 : to.r < fg.r ? -1 : 0),
           fg.g + (to.g - fg.g) / 4 + (to.g > fg.g ? 1 : to.g < fg.g ? -1 : 0),
           fg.b + (to.b - fg.b) / 4 + (to.b > fg.b ? 1 : to.b < fg.b ? -1 : 0) };
  return { std::clamp(fg.r, 0, 255), std::clamp(fg.g, 0, 255), std::clamp(fg.b, 0, 255) };
}

struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
  bool in(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
  bool empty() const { return w <= 0 || h <= 0; }
};

enum class Layout { GridTiles, SingleList, CardStack, Radial, Timeline, Sheets,
                    SplitConsole, Terminal, Hud };
enum class Activity { Card, Slab, Statusbar, Sheet, ConsoleTail, Ring };
enum class Install { Ring, Steps, Big, Sheet };
enum class Backdrop { Solid, Gradient, Image };
enum class Select { Glow, Rim, Bar, Sprite };
// Sub page rows: card (rounded boxes), list (full-bleed rows on hairlines),
// flat (no box; selection is a bar). Marker at the right end of a row.
enum class RowStyle { Card, List, Flat };
enum class RowMarker { None, Chevron, Index };

struct Named { const char* name; int value; };
constexpr Named kLayouts[] = { { "grid-tiles", 0 }, { "single-list", 1 }, { "card-stack", 2 },
                               { "radial", 3 }, { "timeline", 4 }, { "sheets", 5 },
                               { "split-console", 6 }, { "terminal", 7 }, { "hud", 8 } };
constexpr Named kActivities[] = { { "card", 0 }, { "slab", 1 }, { "statusbar", 2 },
                                  { "sheet", 3 }, { "console-tail", 4 }, { "ring", 5 } };
constexpr Named kInstalls[] = { { "ring", 0 }, { "steps", 1 }, { "big", 2 }, { "sheet", 3 } };
constexpr Named kBackdrops[] = { { "solid", 0 }, { "gradient", 1 }, { "image", 2 } };
constexpr Named kSelects[] = { { "glow", 0 }, { "rim", 1 }, { "bar", 2 }, { "sprite", 3 } };
constexpr Named kRowStyles[] = { { "card", 0 }, { "list", 1 }, { "flat", 2 } };
constexpr Named kRowMarkers[] = { { "none", 0 }, { "chevron", 1 }, { "index", 2 } };

struct Theme {
  std::string id = "default", name, dir;
  Layout layout = Layout::GridTiles;
  Activity activity = Activity::Card;
  Install install = Install::Ring;
  Backdrop backdrop = Backdrop::Gradient;
  Select select = Select::Glow;
  // Sub pages (docs/THEMES.md "Sub pages"): the header shows the page name
  // (page_title = name) or the theme title; rows; type of the row titles.
  RowStyle row_style = RowStyle::Card;
  RowMarker row_marker = RowMarker::Chevron;
  // page_title defaults to name, or to theme when page_image bakes the title.
  bool page_name = true, page_name_set = false, page_upper = false, row_display = false, row_upper = false;
  // Palette.
  Rgb bg{ 0, 0, 0 }, bg2{ 18, 10, 9 }, surface{ 34, 34, 38 }, surface2{ 24, 24, 27 },
      rim{ 48, 48, 54 }, ink{ 255, 255, 255 }, text{ 216, 216, 216 }, mute{ 150, 140, 138 },
      accent{ 252, 58, 7 }, accent2{ 255, 113, 74 }, ok{ 46, 204, 113 }, warn{ 255, 200, 110 },
      danger{ 240, 52, 52 }, idle{ 70, 70, 78 };
  // Card states for sub page rows: selected, pressed, destructive selected/pressed.
  Rgb sel{ 62, 40, 33 }, sel2{ 44, 30, 27 }, press{ 0, 104, 70 }, press2{ 0, 78, 52 },
      dsel{ 72, 26, 26 }, dsel2{ 50, 20, 21 }, dpress{ 150, 24, 24 }, dpress2{ 112, 18, 18 };
  // Activity panel body (vertical gradient) and its bar track.
  Rgb act{ 40, 30, 30 }, act2{ 20, 17, 19 }, track{ 22, 16, 16 }, track2{ 48, 34, 32 };
  int radius = 28, act_radius = 40, rim_width = 1;
  bool shadow = true, glow = true, fish = true, highlight = true;
  // Activity panel body comes from the backdrop image (baked looks).
  bool activity_image = false;
  // Body text spaced by glyph ink (text_spacing = ink): for proportional faces.
  bool text_ink = false;
  bool big_dots = false;  // big type as LED dots instead of blocks
  // Ring activity and install ring: a continuous arc instead of beads; idle
  // shows the hub from home_sel_image.
  bool ring_arc = false;
  bool hazard = false;    // hazard stripe above the big word of a working poster slab
  int bar_segments = 0;   // Activity progress bar as N blocks (0 = solid, max 40)
  // Background animation layer (capability, off unless rain_font is set):
  // falling glyph streams from a 96-cell atlas, drawn only into cells of the
  // finished frame that are still bare background (theme_draw.inc DrawRain).
  std::string rain_font;
  int rain_fps = 12;    // simulation steps per second (1..30)
  int rain_peak = 45;   // tail brightness, % of the accent (head is brighter)
  // Rect in home_sel_image with 11 equal cells "0123456789%": big percent.
  Rect ring_digits;
  // Install ring colours: disc, inner disc, unlit bead.
  Rgb hero_disc{ 20, 15, 15 }, hero_inner{ 12, 10, 11 }, hero_off{ 60, 44, 40 };
  // Text drawn by the engine when the theme has no title sprite.
  std::string title_text = "Recovery", subtitle_text;
  std::string idle_prompt;  // slab Activity while idle: this prompt instead of the big state word
  // Optional assets, paths relative to dir.
  std::string home_image, home_sel_image, page_image, title_image, font, big_font, mid_font, name_font, body_font, tiles;
  // Layout parameters (0 = preset default).
  int cols = 0, top = 0, item_h = 0, gap = -1, margin = -1;
  Rect activity_rect, console_rect;
  std::vector<std::string> errors;
  bool is_default() const { return id == "default"; }
};

// Boot: the themes LoadTheme tries in order, the first that loads wins. The
// saved choice first; the default always ends the list, because only
// LoadTheme("default") loads the default's own display type (sub page
// headlines). Without it every default sub page showed the title sprite.
static inline std::vector<std::string> BootThemes(const std::string& choice) {
  if (choice == "default") return { "default" };
  std::vector<std::string> order;
  if (!choice.empty()) order.push_back(choice);
#ifdef K4_OWNER_BRUTALIST
  if (choice != "brutalist-type") order.emplace_back("brutalist-type");
#endif
  order.emplace_back("default");
  return order;
}

inline bool ParseInt(const std::string& s, int lo, int hi, int* out) {
  if (s.empty()) return false;
  char* end = nullptr;
  long v = strtol(s.c_str(), &end, 10);
  if (*end || v < lo || v > hi) return false;
  *out = static_cast<int>(v);
  return true;
}

inline bool ParseColor(const std::string& s, Rgb* out) {
  if (s.size() != 7 || s[0] != '#') return false;
  // Exactly six hex digits: strtol alone also takes a sign, spaces and 0x.
  for (size_t i = 1; i < 7; ++i)
    if (!isxdigit(static_cast<unsigned char>(s[i]))) return false;
  const long v = strtol(s.c_str() + 1, nullptr, 16);
  *out = { static_cast<int>(v >> 16 & 255), static_cast<int>(v >> 8 & 255), static_cast<int>(v & 255) };
  return true;
}

inline bool ParseRect(const std::string& s, Rect* out) {
  int v[4];
  const char* p = s.c_str();
  for (int i = 0; i < 4; ++i) {
    char* end = nullptr;
    long n = strtol(p, &end, 10);
    if (end == p || n < 0 || n > 2400) return false;
    v[i] = static_cast<int>(n);
    p = end;
    if (i < 3) {
      if (*p != ',') return false;
      ++p;
    }
  }
  if (*p) return false;
  *out = { v[0], v[1], v[2], v[3] };
  return out->x + out->w <= 1080 && out->y + out->h <= 2400 && !out->empty();
}

template <typename E, size_t N>
bool ParseEnum(const std::string& s, const Named (&names)[N], E* out) {
  for (const auto& n : names)
    if (s == n.name) { *out = static_cast<E>(n.value); return true; }
  return false;
}

inline std::string Trim(const std::string& s) {
  size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
  return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

inline Rgb Mix(Rgb a, Rgb b, int t, int n) {
  return { a.r + (b.r - a.r) * t / n, a.g + (b.g - a.g) * t / n, a.b + (b.b - a.b) * t / n };
}

inline bool SafeAsset(const std::string& v) {
  return !v.empty() && v.size() < 64 && v.find('/') == std::string::npos && v.find("..") == std::string::npos;
}

// Parse theme text. Keys under art.* belong to the host sprite generator and are
// ignored here. Returns false (with errors filled) when the theme is unusable.
inline bool Parse(const std::string& text, Theme* t) {
  std::map<std::string, std::string> kv;
  size_t pos = 0;
  int line_no = 0;
  while (pos < text.size()) {
    size_t nl = text.find('\n', pos);
    std::string line = text.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
    pos = nl == std::string::npos ? text.size() : nl + 1;
    ++line_no;
    line = Trim(line);
    if (line.empty() || line[0] == '#') continue;
    size_t eq = line.find('=');
    if (eq == std::string::npos) {
      t->errors.push_back("line " + std::to_string(line_no) + ": no '='");
      continue;
    }
    kv[Trim(line.substr(0, eq))] = Trim(line.substr(eq + 1));
  }
  auto bad = [t](const std::string& k, const std::string& v) { t->errors.push_back(k + ": bad value '" + v + "'"); };
  std::map<std::string, Rgb*> colors{
    { "bg", &t->bg }, { "bg2", &t->bg2 }, { "surface", &t->surface }, { "surface2", &t->surface2 },
    { "rim", &t->rim }, { "ink", &t->ink }, { "text", &t->text }, { "mute", &t->mute },
    { "accent", &t->accent }, { "accent2", &t->accent2 }, { "ok", &t->ok }, { "warn", &t->warn },
    { "danger", &t->danger }, { "idle", &t->idle }, { "sel", &t->sel }, { "sel2", &t->sel2 },
    { "press", &t->press }, { "press2", &t->press2 }, { "dsel", &t->dsel }, { "dsel2", &t->dsel2 },
    { "dpress", &t->dpress }, { "dpress2", &t->dpress2 }, { "act", &t->act }, { "act2", &t->act2 },
    { "track", &t->track }, { "track2", &t->track2 }, { "hero_disc", &t->hero_disc },
    { "hero_inner", &t->hero_inner }, { "hero_off", &t->hero_off } };
  std::map<std::string, int*> ints{ { "radius", &t->radius }, { "act_radius", &t->act_radius },
                                    { "rim_width", &t->rim_width }, { "cols", &t->cols },
                                    { "top", &t->top }, { "item_h", &t->item_h },
                                    { "gap", &t->gap }, { "margin", &t->margin },
                                    { "bar_segments", &t->bar_segments },
                                    { "rain_fps", &t->rain_fps }, { "rain_peak", &t->rain_peak } };
  std::map<std::string, bool*> bools{ { "shadow", &t->shadow }, { "glow", &t->glow },
                                      { "fish", &t->fish }, { "highlight", &t->highlight },
                                      { "activity_image", &t->activity_image },
                                      { "big_dots", &t->big_dots }, { "ring_arc", &t->ring_arc },
                                      { "hazard", &t->hazard } };
  std::map<std::string, std::string*> assets{ { "home_image", &t->home_image },
                                              { "home_sel_image", &t->home_sel_image },
                                              { "page_image", &t->page_image }, { "font", &t->font },
                                              { "big_font", &t->big_font }, { "mid_font", &t->mid_font }, { "name_font", &t->name_font }, { "body_font", &t->body_font },
                                              { "title_image", &t->title_image }, { "rain_font", &t->rain_font } };
  // Unset sub page card colours derive from the palette, not the default theme.
  // "surface" itself is validated with the other colours below.
  Rgb surface{};
  const bool has_surface = kv.count("surface") && ParseColor(kv["surface"], &surface);
  if (!kv.count("sel") && kv.count("surface")) {
    Rgb s = surface, a{}, ok{}, d{};
    if (!ParseColor(kv.count("accent") ? kv["accent"] : "#fc3a07", &a)) a = t->accent;
    if (!ParseColor(kv.count("ok") ? kv["ok"] : "#2ecc71", &ok)) ok = t->ok;
    if (!ParseColor(kv.count("danger") ? kv["danger"] : "#f03434", &d)) d = t->danger;
    t->sel = Mix(s, a, 1, 4), t->sel2 = Mix(s, a, 1, 6);
    t->press = Mix(s, ok, 1, 2), t->press2 = Mix(s, ok, 2, 5);
    t->dsel = Mix(s, d, 1, 4), t->dsel2 = Mix(s, d, 1, 6);
    t->dpress = Mix(s, d, 3, 5), t->dpress2 = Mix(s, d, 1, 2);
    t->surface2 = s;
  }
  if (kv.count("surface")) {
    Rgb s = surface, b{}, r{};
    if (!ParseColor(kv.count("bg") ? kv["bg"] : "#000000", &b)) b = t->bg;
    if (!ParseColor(kv.count("rim") ? kv["rim"] : "#303036", &r)) r = t->rim;
    t->hero_disc = s, t->hero_inner = Mix(s, b, 1, 2), t->hero_off = r;
  }
  if (kv.count("surface") && !kv.count("act")) {
    if (has_surface) t->act = surface;
    t->act2 = t->act;
    if (kv.count("surface2")) ParseColor(kv["surface2"], &t->act2);
  }
  if (kv.count("surface") && !kv.count("track")) {
    Rgb s = surface, b{};
    if (!ParseColor(kv.count("bg") ? kv["bg"] : "#000000", &b)) b = t->bg;
    t->track = t->track2 = Mix(s, b, 1, 2);
  }
  for (const auto& [k, v] : kv) {
    if (k.rfind("art.", 0) == 0) continue;
    if (auto c = colors.find(k); c != colors.end()) {
      if (!ParseColor(v, c->second)) bad(k, v);
    } else if (auto i = ints.find(k); i != ints.end()) {
      if (!ParseInt(v, k == "cols" || k == "top" || k == "item_h" ? 1 : 0,
                    k == "top" ? 2200 : k == "item_h" ? 800 : k == "cols" ? 4 : k == "bar_segments" ? 40 : k == "rain_fps" ? 30 : k == "rain_peak" ? 100 : 400, i->second))
        bad(k, v);
    } else if (auto b = bools.find(k); b != bools.end()) {
      if (v == "on" || v == "true" || v == "1") *b->second = true;
      else if (v == "off" || v == "false" || v == "0") *b->second = false;
      else bad(k, v);
    } else if (auto a = assets.find(k); a != assets.end()) {
      if (!SafeAsset(v)) bad(k, v);
      else *a->second = v;
    } else if (k == "id") {
      if (!SafeAsset(v)) bad(k, v);
      else t->id = v;
    } else if (k == "name") {
      t->name = v.substr(0, 40);
    } else if (k == "title_text") {
      t->title_text = v.substr(0, 40);
    } else if (k == "idle_prompt") {
      t->idle_prompt = v.substr(0, 20);
    } else if (k == "subtitle_text") {
      t->subtitle_text = v.substr(0, 60);
    } else if (k == "row_style") {
      if (!ParseEnum(v, kRowStyles, &t->row_style)) bad(k, v);
    } else if (k == "row_marker") {
      if (!ParseEnum(v, kRowMarkers, &t->row_marker)) bad(k, v);
    } else if (k == "page_title") {
      if (v == "name" || v == "theme") t->page_name = v == "name", t->page_name_set = true;
      else bad(k, v);
    } else if (k == "page_case" || k == "row_case") {
      if (v == "upper" || v == "as-is") (k == "page_case" ? t->page_upper : t->row_upper) = v == "upper";
      else bad(k, v);
    } else if (k == "text_spacing") {
      if (v == "ink" || v == "cell") t->text_ink = v == "ink";
      else bad(k, v);
    } else if (k == "row_font") {
      if (v == "display" || v == "body") t->row_display = v == "display";
      else bad(k, v);
    } else if (k == "layout") {
      if (!ParseEnum(v, kLayouts, &t->layout)) bad(k, v);
    } else if (k == "activity") {
      if (!ParseEnum(v, kActivities, &t->activity)) bad(k, v);
    } else if (k == "install") {
      if (!ParseEnum(v, kInstalls, &t->install)) bad(k, v);
    } else if (k == "backdrop") {
      if (!ParseEnum(v, kBackdrops, &t->backdrop)) bad(k, v);
    } else if (k == "select") {
      if (!ParseEnum(v, kSelects, &t->select)) bad(k, v);
    } else if (k == "activity_rect") {
      if (!ParseRect(v, &t->activity_rect)) bad(k, v);
    } else if (k == "ring_digits") {
      if (!ParseRect(v, &t->ring_digits)) bad(k, v);
    } else if (k == "console_rect") {
      if (!ParseRect(v, &t->console_rect)) bad(k, v);
    } else {
      t->errors.push_back("unknown key " + k);
    }
  }
  if (t->backdrop == Backdrop::Image && t->home_image.empty()) t->errors.push_back("backdrop=image needs home_image");
  if (t->select == Select::Sprite && t->home_sel_image.empty()) t->errors.push_back("select=sprite needs home_sel_image");
  return t->errors.empty();
}

// ---- Geometry. One table per layout serves drawing and touch alike.
// Index 0..7 are the home actions, activity is index 8, console opens the log.
struct Geometry {
  Rect item[8];
  Rect activity, console;
  Rect title{ 0, 146, 1080, 250 };
  bool console_inside = false;  // the Activity panel draws its own console button
};

// The status band (y < 146) stays clear for the clock, battery, fish and the
// camera hole at x 512..568, y 32..88.
constexpr Rect kCamera{ 506, 26, 68, 68 };
constexpr int kStatusBand = 146;

// ---- Safe area: the panel's rounded corners and the camera hole.
// The A52s overlay (framework rounded_corner_radius_top/_bottom) gives 28 dp at
// 450 dpi = 79 px; config_mainBuiltInDisplayCutout is a 9.9 dp circle centred
// 21.33 dp below the top edge = r 28 px at (540, 60). Text, icons and tap
// targets stay inside the rounded rectangle (corner radius plus kSafeMargin)
// and off the hole; backgrounds may still fill to the edge.
constexpr int kCornerRadius = 79, kSafeMargin = 8, kSafeR = kCornerRadius + kSafeMargin;
constexpr int kCutoutX = 540, kCutoutY = 60, kCutoutR = 28 + 4;
// Is the pixel (px, py) inside the safe rounded rectangle?
inline bool SafePoint(int px, int py) {
  const int cx = px < kSafeR ? kSafeR : px >= 1080 - kSafeR ? 1080 - kSafeR : -1;
  const int cy = py < kSafeR ? kSafeR : py >= 2400 - kSafeR ? 2400 - kSafeR : -1;
  if (px < 0 || py < 0 || px >= 1080 || py >= 2400) return false;
  if (cx < 0 || cy < 0) return true;
  // Pixel centre against the arc.
  const double dx = px + .5 - cx, dy = py + .5 - cy;
  return dx * dx + dy * dy <= double(kSafeR) * kSafeR;
}
// Horizontal room a row needs on each side at y so that nothing sits in a corner.
inline int SafeInset(int y) {
  const int d = y < kSafeR ? kSafeR - y : y >= 2400 - kSafeR ? y - (2400 - kSafeR) + 1 : 0;
  if (!d) return 0;
  if (d >= kSafeR) return kSafeR;
  return kSafeR - static_cast<int>(std::sqrt(double(kSafeR) * kSafeR - double(d) * d));
}
// A box (any drawn text, icon or target) is clear of both corners and the hole.
inline bool SafeBox(const Rect& r) {
  if (r.empty()) return true;
  const int l = r.x, t = r.y, rr = r.x + r.w - 1, b = r.y + r.h - 1;
  if (!SafePoint(l, t) || !SafePoint(rr, t) || !SafePoint(l, b) || !SafePoint(rr, b)) return false;
  const int nx = std::clamp(kCutoutX, l, rr), ny = std::clamp(kCutoutY, t, b);
  const long dx = nx - kCutoutX, dy = ny - kCutoutY;
  return dx * dx + dy * dy > long(kCutoutR) * kCutoutR;
}
// The status band keeps its items out of the corner squares altogether (as the
// stock status bar pads them by the corner radius), not only off the arcs.
inline bool StatusSafe(const Rect& r) { return r.x >= kSafeR && r.x + r.w <= 1080 - kSafeR; }
// Status bar slots: one table for drawing and for the safe-area test.
// Battery: percent text, then the 69 px battery body and its 6 px tip.
constexpr Rect kStatusClock{ kSafeR, 58, 200, 40 }, kStatusBattery{ 1080 - kSafeR - 216, 58, 216, 40 };

inline Geometry HomeGeometry(const Theme& t) {
  Geometry g;
  auto pick = [](int v, int d) { return v > 0 ? v : d; };
  auto pickz = [](int v, int d) { return v >= 0 ? v : d; };
  auto grid = [&](int cols, int top, int h, int gap, int margin) {
    cols = pick(t.cols, cols), top = pick(t.top, top), h = pick(t.item_h, h);
    gap = pickz(t.gap, gap), margin = pickz(t.margin, margin);
    const int w = (1080 - 2 * margin - (cols - 1) * gap) / cols;
    for (int i = 0; i < 8; ++i)
      g.item[i] = { margin + (w + gap) * (i % cols), top + (h + gap) * (i / cols), w, h };
  };
  auto rows = [&](int x, int top, int w, int h, int gap) {
    top = pick(t.top, top), h = pick(t.item_h, h), gap = pickz(t.gap, gap);
    x = pickz(t.margin, x);
    if (t.margin >= 0) w = 1080 - 2 * x;
    for (int i = 0; i < 8; ++i) g.item[i] = { x, top + i * (h + gap), w, h };
  };
  switch (t.layout) {
    case Layout::GridTiles:
      grid(2, 408, 360, 28, 52);
      g.activity = { 52, 1990, 976, 360 };
      break;
    case Layout::SingleList:
      rows(0, 400, 1080, 140, 10);
      g.activity = { 0, 1600, 1080, 560 };
      break;
    case Layout::CardStack:
      // A deck: every card shows a 130 px strip, the last one shows whole.
      for (int i = 0; i < 8; ++i) g.item[i] = { 60, 380 + i * 130, 960, i == 7 ? 300 : 130 };
      g.activity = { 60, 1660, 960, 300 };
      g.console = { 60, 2000, 960, 120 };
      break;
    case Layout::Radial: {
      static const int dx[8] = { 0, 304, 430, 304, 0, -304, -430, -304 };
      static const int dy[8] = { -430, -304, 0, 304, 430, 304, 0, -304 };
      for (int i = 0; i < 8; ++i) g.item[i] = { 540 + dx[i] - 100, 1060 + dy[i] - 100, 200, 200 };
      g.activity = { 345, 865, 390, 390 };
      g.console = { 300, 2160, 480, 120 };
      break;
    }
    case Layout::Timeline:
      // The rail and its nodes run in the column left of the rows (x 76..124),
      // outside every action, because the rail also shows a running job's progress.
      rows(150, 360, 870, 130, 30);
      g.activity = { 60, 1840, 960, 280 };
      g.console = { 60, 2160, 960, 120 };
      break;
    case Layout::Sheets:
      for (int i = 0; i < 8; ++i) g.item[i] = { 40, 380 + i * 130 + (i >= 4 ? 60 : 0), 1000, 130 };
      g.activity = { 40, 1520, 1000, 400 };
      g.console = { 40, 1960, 1000, 130 };
      break;
    case Layout::SplitConsole:
      grid(4, 260, 225, 20, 60);
      g.activity = { 0, 820, 1080, 1220 };
      g.console = { 40, 2080, 1000, 160 };
      g.title = { 0, 146, 1080, 110 };
      break;
    case Layout::Terminal:
      rows(40, 290, 1000, 100, 20);
      g.activity = { 40, 1290, 1000, 820 };
      g.console = { 40, 2160, 1000, 140 };
      break;
    case Layout::Hud:
      grid(2, 360, 170, 30, 40);
      g.activity = { 40, 1200, 1000, 700 };
      g.console = { 550, 1960, 490, 150 };
      break;
  }
  if (!t.activity_rect.empty()) g.activity = t.activity_rect;
  if (!t.console_rect.empty()) g.console = t.console_rect;
  // Activities that carry their own console button.
  if (g.console.empty()) {
    const Rect& a = g.activity;
    g.console = { a.x + a.w - 328, a.y + a.h - 112, 280, 64 };
    g.console_inside = true;
  }
  return g;
}

// Sub pages share one frame for every theme: content from kPageTop, the
// Activity panel below kActivityTop, the back arrow, the console button.
constexpr Rect kPageActivity{ 52, 1990, 976, 360 };
constexpr Rect kPageConsole{ 700, 2238, 280, 64 };
// Left edge of the menu scroll bar (DrawScrollBar: screen width - margin 40 - 8).
constexpr int kScrollBarLeft = 1080 - 40 - 8;

// A slab theme whose home console is a full-width bar outside the panel
// (Brutalist) keeps that look on sub pages: the Activity slab runs edge to
// edge and the console is the same bar as on home, also its touch target.
inline bool PageBar(const Theme& t) {
  if (t.activity != Activity::Slab) return false;
  const Geometry g = HomeGeometry(t);
  return !g.console_inside && g.console.w >= 1000 && g.console.y >= 2100;
}
inline Rect PageActivityOf(const Theme& t) {
  return PageBar(t) ? Rect{ 0, 1980, 1080, HomeGeometry(t).console.y - 1980 } : kPageActivity;
}
inline Rect PageConsoleOf(const Theme& t) { return PageBar(t) ? HomeGeometry(t).console : kPageConsole; }

// Headings use proportional type. The same advances must decide both word
// breaks and whether a short final line can borrow the preceding word.
template <typename Width>
inline std::vector<std::string> WrapHeading(const std::string& h, int px, Width width) {
  std::vector<std::string> out;
  for (size_t at = 0; at < h.size();) {
    size_t n = 0;
    int used = 0;
    while (at + n < h.size()) {
      used += width(h.substr(at + n, 1));
      if (n > 0 && used > px) break;
      ++n;
    }
    if (at + n < h.size()) {
      const size_t sp = h.rfind(' ', at + n);
      if (sp != std::string::npos && sp > at) n = sp - at;
    }
    out.push_back(h.substr(at, n));
    at += n;
    while (at < h.size() && h[at] == ' ') ++at;
  }
  if (out.size() >= 2 && out.back().find(' ') == std::string::npos) {
    std::string& prev = out[out.size() - 2];
    const size_t sp = prev.rfind(' ');
    if (sp != std::string::npos && prev.find(' ') != sp) {
      auto pair = prev.substr(sp + 1) + " " + out.back();
      if (width(pair) <= px) {
        out.back() = pair;
        prev.resize(sp);
      }
    }
  }
  return out;
}

// Footer lines from |parts| joined by "  |  " while they fit |px| (measured by
// |w|); a part that does not fit starts a new line, so nothing is cut.
template <typename W>
inline std::vector<std::string> FooterLines(const std::vector<std::string>& parts, int px, W w) {
  std::vector<std::string> out;
  for (const auto& p : parts) {
    if (!out.empty() && w(out.back() + "  |  " + p) <= px) out.back() += "  |  " + p;
    else out.push_back(p);
  }
  return out;
}

inline bool Overlap(const Rect& a, const Rect& b) {
  return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

// Every target on screen, below the status band, finger-sized, not
// overlapping, and hit by a tap at its centre. The phone refuses a theme that
// fails; tests/custom/themes.cpp runs the same check.
inline int Hit(const Geometry& g, int x, int y) {
  for (int i = 0; i < 8; ++i)
    if (g.item[i].in(x, y)) return i;
  if (g.console.in(x, y)) return 9;
  if (g.activity.in(x, y)) return 8;
  return -1;
}

inline bool Validate(const Geometry& g, std::string* why) {
  auto fail = [why](const std::string& m) { if (why) *why = m; return false; };
  for (int i = 0; i < 8; ++i) {
    const Rect& r = g.item[i];
    const std::string n = "action " + std::to_string(i + 1);
    if (r.x < 0 || r.y < kStatusBand || r.x + r.w > 1080 || r.y + r.h > 2400) return fail(n + " is off screen");
    if (r.w < 96 || r.h < 96) return fail(n + " is smaller than 96x96");
    for (int j = 0; j < i; ++j)
      if (Overlap(r, g.item[j])) return fail(n + " overlaps action " + std::to_string(j + 1));
    if (Overlap(r, g.activity) || Overlap(r, g.console)) return fail(n + " overlaps the Activity panel or console");
    if (Hit(g, r.x + r.w / 2, r.y + r.h / 2) != i) return fail(n + " is not hit at its centre");
  }
  if (g.activity.y < kStatusBand || g.activity.y + g.activity.h > 2400 || g.activity.x < 0 ||
      g.activity.x + g.activity.w > 1080)
    return fail("the Activity panel is off screen");
  if (g.console.w < 96 || g.console.h < 60 || g.console.y + g.console.h > 2400)
    return fail("the console button is too small or off screen");
  if (Hit(g, g.console.x + g.console.w / 2, g.console.y + g.console.h / 2) != 9)
    return fail("the console button is not hit at its centre");
  if (!g.console_inside && Overlap(g.console, g.activity)) return fail("the console button overlaps the Activity panel");
  for (int i = 0; i < 8; ++i)
    if (!SafeBox(g.item[i])) return fail("action " + std::to_string(i + 1) + " reaches into a rounded corner");
  if (!SafeBox(g.activity)) return fail("the Activity panel reaches into a rounded corner");
  if (!SafeBox(g.console)) return fail("the console button reaches into a rounded corner");
  bool act = false;
  for (int y = g.activity.y; y < g.activity.y + g.activity.h && !act; y += 8)
    for (int x = g.activity.x; x < g.activity.x + g.activity.w && !act; x += 8) act = Hit(g, x, y) == 8;
  if (!act) return fail("the Activity panel cannot be tapped");
  return true;
}

// Proportional spacing for a fixed-cell big font: where each glyph's ink
// starts in its cell and how far to advance after it (regular row only).
// body_font metrics (build.py): two lines, regular then bold, of 96
// "left advance" pairs. False when malformed.
inline bool ParseMetrics(const std::string& text, int cw, std::vector<int> left[2], std::vector<int> adv[2]) {
  const char* p = text.c_str();
  for (int row = 0; row < 2; ++row) {
    left[row].assign(96, 0);
    adv[row].assign(96, cw);
    for (int g = 0; g < 96; ++g) {
      char* end = nullptr;
      const long l = strtol(p, &end, 10);
      if (end == p) return false;
      p = end;
      const long a = strtol(p, &end, 10);
      if (end == p || l < 0 || l >= cw || a < 1 || a > cw) return false;
      p = end;
      left[row][g] = static_cast<int>(l), adv[row][g] = static_cast<int>(a);
    }
  }
  return true;
}

inline void InkSpans(const unsigned char* data, int stride, int cw, int ch, std::vector<int>* left,
                     std::vector<int>* adv, int gap = 0) {
  left->assign(96, 0);
  adv->assign(96, cw);
  if (gap <= 0) gap = std::max(2, ch / 32);
  for (int g = 0; g < 96; ++g) {
    int lo = cw, hi = -1;
    for (int y = 0; y < ch; ++y)
      for (int x = 0; x < cw; ++x)
        if (data[y * stride + g * cw + x] > 64) lo = std::min(lo, x), hi = std::max(hi, x);
    if (hi < 0) {
      (*adv)[g] = cw / 3;  // space
      continue;
    }
    (*left)[g] = lo;
    (*adv)[g] = hi - lo + 1 + gap;
  }
}
// ---- Background animation layer: digital rain. Pure and deterministic: the
// same tick gives the same drops on the phone and on the host, so a full frame
// and any frame drawn at that tick agree.
struct RainDrop { int x, y, glyph, level; };  // level 0..255, 255 = the head
inline uint32_t RainHash(uint32_t a, uint32_t b = 0, uint32_t c = 0) {
  uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u ^ (c + 0x165667B1u) * 0xC2B2AE3Du;
  h ^= h >> 15, h *= 0x2C1B3C6Du, h ^= h >> 12, h *= 0x297A2D39u, h ^= h >> 15;
  return h;
}
// Columns cw + 4 px apart below the status band, rows ch apart. Each column
// carries one stream: its own speed (1..3 rows per 2 ticks), length (8..27)
// and phase; glyphs re-roll slowly so the tail shimmers.
inline void RainDrops(int tick, int cw, int ch, int nglyph, std::vector<RainDrop>* out) {
  out->clear();
  if (cw <= 0 || ch <= 0 || nglyph <= 0 || tick < 0) return;
  const int pitch = cw + 4, cols = (1080 - 4) / pitch, rows = (2400 - kStatusBand) / ch;
  for (int c = 0; c < cols; ++c) {
    const uint32_t h = RainHash(c, 0x5eed);
    const int speed = 1 + h % 3, len = 8 + (h >> 4) % 20, gap = 6 + (h >> 10) % 40;
    const int period = rows + len + gap;
    const int head = static_cast<int>((h >> 16) % period + static_cast<long long>(tick) * speed / 2) % period;
    for (int k = 0; k < len; ++k) {
      const int r = head - k;
      if (r < 0 || r >= rows) continue;
      const int level = k == 0 ? 255 : 200 * (len - k) / len;
      const uint32_t g = RainHash(c, r, (tick + (h >> 8) % 7) / (5 + (h >> 20) % 6));
      out->push_back({ 2 + c * pitch, kStatusBand + r * ch, static_cast<int>(g % nglyph), level });
    }
  }
}

}  // namespace theme
