#pragma once
// Safe-area test: every drawn text span, icon blit, status bar slot and tap
// target of a frame must lie inside theme::SafeBox (rounded corners plus
// margin, off the camera hole). Hits are listed and counted, not aborted on,
// so a run shows the whole damage. CORNERS_OUT=dir keeps each frame with the
// corner arcs, the hole and the offending boxes drawn over it, in dir/<theme>/.
#include <cstdio>
#include <cstdlib>
#include <string>
#include <sys/stat.h>
#include <utility>
#include <vector>
#include "mock_ui.h"

namespace corners {
inline long hits = 0;
using Target = std::pair<std::string, theme::Rect>;

// The tap targets the home screen of the loaded theme answers to.
inline std::vector<Target> HomeTargets(const ScreenRecoveryUI& ui) {
  std::vector<Target> t;
  for (int i = 0; i < 8; ++i) t.push_back({ "action " + std::to_string(i + 1), ui.geo_.item[i] });
  t.push_back({ "Activity", ui.geo_.activity });
  t.push_back({ "console button", ui.geo_.console });
  return t;
}
inline std::vector<Target> PageTargets() {
  return { { "page Activity", theme::kPageActivity }, { "page console button", theme::kPageConsole } };
}

inline void Overlay(cairo_surface_t* buf, const std::vector<theme::Rect>& bad, const std::string& id,
                    const std::string& page) {
  const char* out = getenv("CORNERS_OUT");
  if (!out || !*out) return;
  // On a copy: the caller keeps comparing its own buffer.
  cairo_surface_flush(buf);
  cairo_surface_t* copy = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400);
  cairo_t* c = cairo_create(copy);
  cairo_set_source_surface(c, buf, 0, 0);
  cairo_paint(c);
  cairo_set_line_width(c, 2);
  cairo_set_source_rgba(c, 1, 0, 1, .9);
  const double r = theme::kCornerRadius, s = theme::kSafeR;
  // Panel corners (solid) and the safe line (dashed).
  for (double rad : { r, s }) {
    if (rad == s) { const double d[] = { 8, 6 }; cairo_set_dash(c, d, 2, 0); }
    cairo_new_path(c);
    cairo_arc(c, rad, rad, rad, M_PI, 1.5 * M_PI);
    cairo_new_sub_path(c);
    cairo_arc(c, 1080 - rad, rad, rad, 1.5 * M_PI, 2 * M_PI);
    cairo_new_sub_path(c);
    cairo_arc(c, 1080 - rad, 2400 - rad, rad, 0, .5 * M_PI);
    cairo_new_sub_path(c);
    cairo_arc(c, rad, 2400 - rad, rad, .5 * M_PI, M_PI);
    cairo_stroke(c);
  }
  cairo_set_dash(c, nullptr, 0, 0);
  cairo_new_path(c);
  cairo_arc(c, theme::kCutoutX, theme::kCutoutY, theme::kCutoutR, 0, 2 * M_PI);
  cairo_stroke(c);
  cairo_set_source_rgba(c, 1, 0, 0, 1);
  cairo_set_line_width(c, 4);
  for (auto& b : bad) { cairo_rectangle(c, b.x, b.y, b.w, b.h); cairo_stroke(c); }
  cairo_destroy(c);
  const std::string dir = std::string(out) + "/" + (id.empty() ? "default" : id);
  mkdir(out, 0755);
  mkdir(dir.c_str(), 0755);
  cairo_surface_flush(copy);
  if (cairo_surface_write_to_png(copy, (dir + "/" + page + ".png").c_str())) abort();
  cairo_surface_destroy(copy);
}

// Check the frame just drawn. Clears ui.spans and ui.icons for the next one.
inline long Check(ScreenRecoveryUI& ui, cairo_surface_t* buf, const std::string& id, const std::string& page,
                  std::vector<Target> targets, bool status_bar) {
  if (status_bar) {
    targets.push_back({ "status clock", theme::kStatusClock });
    targets.push_back({ "status battery", theme::kStatusBattery });
  }
  for (auto& s : ui.spans) {
    // Blank cells draw nothing.
    size_t a = s.text.find_first_not_of(' ');
    if (a == std::string::npos) continue;
    size_t z = s.text.find_last_not_of(' ');
    const int n = static_cast<int>(s.text.size());
    const int cw = n ? (s.r - s.x) / n : 0;
    targets.push_back({ "text \"" + s.text + "\"",
                        { s.x + int(a) * cw, s.y, int(z - a + 1) * cw, s.h > 0 ? s.h : 40 } });
  }
  for (auto& r : ui.icons) targets.push_back({ "icon", r });
  std::vector<theme::Rect> bad;
  long n = 0;
  for (auto& [what, r] : targets) {
    if (theme::SafeBox(r) && (r.y >= theme::kStatusBand || theme::StatusSafe(r))) continue;
    fprintf(stderr, "corner: %s %s: %s at %d,%d %dx%d\n", id.empty() ? "default" : id.c_str(), page.c_str(),
            what.c_str(), r.x, r.y, r.w, r.h);
    bad.push_back(r);
    ++n;
  }
  hits += n;
  Overlay(buf, bad, id, page);
  ui.spans.clear();
  ui.icons.clear();
  return n;
}
}  // namespace corners
