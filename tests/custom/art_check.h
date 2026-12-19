#pragma once
// Art check: legibility and rhythm of every text span of a frame, read from
// the real pixels. The frame is drawn twice, once with the glyphs suppressed
// (mock no_text), so the pixels beneath each text box are what the reader
// sees behind the letters. Per span:
//  decor    the box sits over decoration (ring, gauge, glow, art, grid, an
//           edge): more than 4 % of its pixels differ from its median colour,
//           or, in a box 64 px or more, any 32 px tile is 15 % different;
//  contrast the text colour against the darkest/lightest decile beneath is
//           below 4.5:1 (3:1 for large or bold type);
//  clip     the span runs off the screen;
//  edge     its ink starts within 24 px of a side edge;
//  grid     text stacked in one column whose left edges disagree by 1..7 px;
//  baseline spans of the same size in one row disagree by 1..7 px.
// Hits are listed and counted; ART_STRICT=1 aborts on any. ART_OUT=dir keeps
// each frame with the hit boxes drawn over it.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <sys/stat.h>
#include <vector>
#include "mock_ui.h"

namespace art {
inline std::map<std::string, long> hits;  // kind -> count
inline long frames = 0;

inline double Lin(double c) {
  c /= 255;
  return c <= .04045 ? c / 12.92 : std::pow((c + .055) / 1.055, 2.4);
}
inline double Lum(int r, int g, int b) { return .2126 * Lin(r) + .7152 * Lin(g) + .0722 * Lin(b); }
inline double Ratio(double a, double b) { return (std::max(a, b) + .05) / (std::min(a, b) + .05); }

struct Hit { std::string kind, what; theme::Rect box; };

inline bool Blank(const std::string& s) { return s.find_first_not_of(' ') == std::string::npos; }

// The box a span's ink occupies: leading/trailing blanks are not text.
inline theme::Rect InkBox(const ScreenRecoveryUI::Span& s) {
  const int n = std::max<int>(1, s.text.size());
  const int cw = (s.r - s.x) / n;
  const size_t a = s.text.find_first_not_of(' '), b = s.text.find_last_not_of(' ');
  int l = s.x + int(a) * cw, r = s.x + int(b + 1) * cw;
  l = std::max(0, l), r = std::min(1080, r);
  const int t = std::max(0, s.y), bt = std::min(2400, s.y + s.h);
  return { l, t, std::max(0, r - l), std::max(0, bt - t) };
}

// `bare` is the frame without glyphs; spans/icons are the frame's records.
inline std::vector<Hit> Check(cairo_surface_t* bare, const std::vector<ScreenRecoveryUI::Span>& spans,
                              const std::vector<theme::Rect>& icons, cairo_surface_t* full = nullptr) {
  std::vector<Hit> out;
  cairo_surface_flush(bare);
  const unsigned char* d = cairo_image_surface_get_data(bare);
  const int stride = cairo_image_surface_get_stride(bare);
  for (const auto& s : spans) {
    if (Blank(s.text)) continue;
    theme::Rect b = InkBox(s);
    if (full && b.w > 0 && b.h > 0) {
      // Judge the ground the glyphs actually cover (+2 px), not the whole cell.
      cairo_surface_flush(full);
      const unsigned char* f = cairo_image_surface_get_data(full);
      int l = 1080, t = 2400, r = -1, bt = -1;
      for (int y = b.y; y < b.y + b.h; ++y)
        for (int x = b.x; x < b.x + b.w; ++x)
          if (memcmp(f + y * stride + x * 4, d + y * stride + x * 4, 3))
            l = std::min(l, x), r = std::max(r, x), t = std::min(t, y), bt = std::max(bt, y);
      if (r >= 0) {
        l = std::max(b.x, l - 2), t = std::max(b.y, t - 2);
        r = std::min(b.x + b.w - 1, r + 2), bt = std::min(b.y + b.h - 1, bt + 2);
        b = { l, t, r - l + 1, bt - t + 1 };
      }
    }
    if (s.cut) out.push_back({ "clip", s.text, b });
    // Side margin: no text closer than 24 px to either screen edge.
    if (b.w > 0 && (b.x < 24 || b.x + b.w > 1056)) out.push_back({ "edge", s.text, b });
    if (b.w <= 0 || b.h <= 0) continue;
    std::vector<int> ch[3];
    std::vector<double> lum;
    for (int y = b.y; y < b.y + b.h; ++y)
      for (int x = b.x; x < b.x + b.w; ++x) {
        const unsigned char* p = d + y * stride + x * 4;  // BGRx
        ch[0].push_back(p[2]), ch[1].push_back(p[1]), ch[2].push_back(p[0]);
        lum.push_back(Lum(p[2], p[1], p[0]));
      }
    const size_t n = lum.size();
    int med[3];
    for (int c = 0; c < 3; ++c) {
      auto v = ch[c];
      std::nth_element(v.begin(), v.begin() + n / 2, v.end());
      med[c] = v[n / 2];
    }
    size_t busy = 0;
    for (size_t i = 0; i < n; ++i)
      if (std::max({ std::abs(ch[0][i] - med[0]), std::abs(ch[1][i] - med[1]), std::abs(ch[2][i] - med[2]) }) > 24) ++busy;
    if (busy * 25 > n) out.push_back({ "decor", s.text, b });
    // Small baked type or art inside a big box stays under 4 % of it: also
    // judge 32 px tiles, any tile 15 % busy is something under the text.
    else if (b.w >= 64 && b.h >= 64) {
      bool hit = false;
      for (int ty = 0; ty + 32 <= b.h && !hit; ty += 16)
        for (int tx = 0; tx + 32 <= b.w && !hit; tx += 16) {
          int k = 0;
          for (int y = ty; y < ty + 32; ++y)
            for (int x = tx; x < tx + 32; ++x) {
              const size_t i = static_cast<size_t>(y) * b.w + x;
              if (std::max({ std::abs(ch[0][i] - med[0]), std::abs(ch[1][i] - med[1]), std::abs(ch[2][i] - med[2]) }) > 24) ++k;
            }
          hit = k * 100 > 32 * 32 * 15;
        }
      if (hit) out.push_back({ "decor", s.text + " (local)", b });
    }
    // Worst decile of the ground against the text colour.
    const double tl = Lum(s.rgb[0], s.rgb[1], s.rgb[2]);
    std::vector<double> r(n);
    for (size_t i = 0; i < n; ++i) r[i] = Ratio(tl, lum[i]);
    std::nth_element(r.begin(), r.begin() + n / 10, r.end());
    const bool large = s.h >= 64 || (s.bold && s.h >= 48);
    if (r[n / 10] < (large ? 3.0 : 4.5)) {
      char buf[32];
      snprintf(buf, sizeof buf, " (%.2f:1)", r[n / 10]);
      out.push_back({ "contrast", s.text + buf, b });
    }
  }
  (void)icons;
  for (size_t i = 0; i < spans.size(); ++i)
    for (size_t j = i + 1; j < spans.size(); ++j) {
      const auto &a = spans[i], &c = spans[j];
      // Proportional display type is drawn a glyph at a time: not a column.
      if (Blank(a.text) || Blank(c.text) || a.h != c.h || a.text.size() < 2 || c.text.size() < 2) continue;
      const int dy = std::abs(a.y - c.y);
      const bool apart = a.r <= c.x || c.r <= a.x;
      if (apart && dy > 0 && dy < 8) out.push_back({ "baseline", a.text + " / " + c.text, InkBox(c) });
      // Columns: text stacked in one column starts at the same x.
      const int dx = std::abs(a.x - c.x);
      // Right-aligned stacks (index markers, values) share their right edge.
      if (!apart && dx > 0 && dx < 8 && a.r != c.r && std::abs(a.y - c.y) < 4 * a.h)
        out.push_back({ "grid", "column " + a.text + " / " + c.text, InkBox(c) });
    }
  // A wrapped line may not start with punctuation alone (an orphan ")." row).
  for (const auto& s : spans) {
    const size_t a = s.text.find_first_not_of(' '), z = s.text.find_last_not_of(' ');
    if (a == std::string::npos || z - a > 2) continue;
    bool punct = true;
    for (size_t k = a; k <= z; ++k) punct = punct && strchr(").,;:]!?", s.text[k]);
    if (s.text.substr(a, z - a + 1) == "...") punct = false;  // a literal ellipsis line
    if (punct) out.push_back({ "orphan", s.text, InkBox(s) });
  }
  // Distinct text blocks never touch: the inked pixels of two spans (frame with
  // glyphs vs without) may not overlap; without the full frame, their cells.
  auto Ink = [&](const ScreenRecoveryUI::Span& sp) {
    theme::Rect b = InkBox(sp);
    if (!full || b.w <= 0 || b.h <= 0) return b;
    const unsigned char* f = cairo_image_surface_get_data(full);
    int l = 1080, t = 2400, r = -1, bt = -1;
    for (int y = b.y; y < b.y + b.h; ++y)
      for (int x = b.x; x < b.x + b.w; ++x)
        if (memcmp(f + y * stride + x * 4, d + y * stride + x * 4, 3))
          l = std::min(l, x), r = std::max(r, x), t = std::min(t, y), bt = std::max(bt, y);
    return r < 0 ? theme::Rect{ b.x, b.y, 0, 0 } : theme::Rect{ l, t, r - l + 1, bt - t + 1 };
  };
  // Distinct text blocks never touch.
  for (size_t i = 0; i < spans.size(); ++i)
    for (size_t j = i + 1; j < spans.size(); ++j) {
      const auto &a = spans[i], &c = spans[j];
      if (Blank(a.text) || Blank(c.text)) continue;
      const theme::Rect p = Ink(a), q = Ink(c);
      const bool cross = p.x < q.x + q.w && q.x < p.x + p.w && p.y < q.y + q.h && q.y < p.y + p.h;
      if (cross && p.h > 0 && q.h > 0) out.push_back({ "collide", a.text + " / " + c.text, q });
    }
  // Left column of the page: text that starts near the left edge shares one x
  // (within 2 px) with every other such line, whatever its font.
  for (size_t i = 0; i < spans.size(); ++i)
    for (size_t j = i + 1; j < spans.size(); ++j) {
      const auto &a = spans[i], &c = spans[j];
      if (Blank(a.text) || Blank(c.text) || a.x > 200 || c.x > 200 || a.y < 400 || c.y < 400 || a.y >= 1990 || c.y >= 1990) continue;  // page body only
      const int dx = std::abs(a.x - c.x);
      if (dx > 2 && dx < 16) out.push_back({ "align", "left edge " + a.text + " / " + c.text, InkBox(c) });
    }
  return out;
}

// Themes named in ART_STRICT_THEMES (space separated) fail the run on any hit.
inline long strict_hits = 0;
inline bool Strict(const std::string& id) {
  const char* e = getenv("ART_STRICT_THEMES");
  if (!e) return false;
  const std::string list = " " + std::string(e) + " ";
  return list.find(" " + id + " ") != std::string::npos;
}
inline void StrictExit() {
  if (!strict_hits) return;
  fprintf(stderr, "art: %ld hits in strict themes (%s)\n", strict_hits, getenv("ART_STRICT_THEMES"));
  abort();
}
inline void Report(cairo_surface_t* full, const std::vector<Hit>& h, const std::string& id, const std::string& page) {
  ++frames;
  if (Strict(id)) strict_hits += static_cast<long>(h.size());
  for (const auto& x : h) {
    ++hits[x.kind];
    fprintf(stderr, "art %s %s: %s \"%s\" at %d,%d %dx%d\n", id.c_str(), page.c_str(), x.kind.c_str(), x.what.c_str(),
            x.box.x, x.box.y, x.box.w, x.box.h);
  }
  const char* out = getenv("ART_OUT");
  if (!out || !*out || h.empty()) return;
  mkdir(out, 0755);
  const std::string dir = std::string(out) + "/" + id;
  mkdir(dir.c_str(), 0755);
  cairo_surface_flush(full);
  cairo_surface_t* copy = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400);
  cairo_t* c = cairo_create(copy);
  cairo_set_source_surface(c, full, 0, 0);
  cairo_paint(c);
  cairo_set_line_width(c, 3);
  for (const auto& x : h) {
    if (x.kind == "decor") cairo_set_source_rgb(c, 1, 0, 1);
    else if (x.kind == "contrast") cairo_set_source_rgb(c, 1, .5, 0);
    else cairo_set_source_rgb(c, 0, 1, 1);
    cairo_rectangle(c, x.box.x + 1.5, x.box.y + 1.5, x.box.w - 3, x.box.h - 3);
    cairo_stroke(c);
  }
  cairo_destroy(c);
  cairo_surface_write_to_png(copy, (dir + "/" + page + ".png").c_str());
  cairo_surface_destroy(copy);
}

inline long Total(const char* kind) { auto it = hits.find(kind); return it == hits.end() ? 0 : it->second; }

inline void Summary() {
  printf("art check: %ld frames; decor %ld, contrast %ld, clip %ld, edge %ld, grid %ld, baseline %ld, align %ld, orphan %ld, collide %ld, headline %ld, pill %ld, scrollbar %ld, rawid %ld\n", frames, Total("decor"),
         Total("contrast"), Total("clip"), Total("edge"), Total("grid"), Total("baseline"), Total("align"), Total("orphan"), Total("collide"), Total("headline"), Total("pill"), Total("scrollbar"), Total("rawid"));
}
}  // namespace art
