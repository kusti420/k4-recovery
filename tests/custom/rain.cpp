// Background animation layer (theme key rain_font): the rain moves from step
// to step, is the same for the same clock value, and stays off (no pixel
// drawn) for a theme without it.
#include <cstdio>
#include "theme_host.h"

static std::vector<unsigned char> Frame(ScreenRecoveryUI& ui, Surface& buf, int f) {
  frame = f;
  ui.spans.clear(), ui.icons.clear();
  gr_color(0, 0, 0, 255);
  cairo_paint(ctx);
  ui.DrawDashboard();
  cairo_surface_flush(buf.get());
  auto d = cairo_image_surface_get_data(buf.get());
  return std::vector<unsigned char>(d, d + cairo_image_surface_get_stride(buf.get()) * 2400);
}

int main() {
  // The simulation: heads advance with the tick, the same tick gives the same drops.
  std::vector<theme::RainDrop> a, b, c;
  theme::RainDrops(40, 26, 32, 94, &a);
  theme::RainDrops(40, 26, 32, 94, &b);
  theme::RainDrops(48, 26, 32, 94, &c);
  assert(!a.empty() && a.size() == b.size());
  for (size_t i = 0; i < a.size(); ++i)
    assert(a[i].x == b[i].x && a[i].y == b[i].y && a[i].glyph == b[i].glyph && a[i].level == b[i].level);
  auto heads = [](const std::vector<theme::RainDrop>& v) {
    std::map<int, int> h;
    for (const auto& d : v) if (d.level == 255) h[d.x] = d.y;
    return h;
  };
  const auto h0 = heads(a), h1 = heads(c);
  int moved = 0, back = 0;
  for (const auto& [x, y] : h0)
    if (auto it = h1.find(x); it != h1.end()) moved += it->second > y, back += it->second < y && y - it->second < 400;
  assert(moved >= 10 && back == 0);

  Surface buf(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  ctx = cairo_create(buf.get());
  ScreenRecoveryUI ui;
  assert(LoadThemeHost(ui, "themes/terminal-cli", "terminal-cli"));
  assert(ui.RainOn());
  // Same clock, same frame (rain included); the next step differs.
  const auto f1 = Frame(ui, buf, 240), f2 = Frame(ui, buf, 240), f3 = Frame(ui, buf, 244);
  assert(f1 == f2);
  long diff = 0;
  for (size_t i = 0; i < f1.size(); i += 4) diff += memcmp(&f1[i], &f3[i], 3) != 0;
  assert(diff > 2000);
  // Every rain step is a full frame on both buffers: no live frame on a new step.
  frame = 300, ui.anim_poll_at_ = 1e9;
  assert(!ui.DrawAnimationFrame(false) && !ui.DrawAnimationFrame(false));
  // A theme without rain_font: off, and its frames do not move.
  assert(LoadThemeHost(ui, "themes/brutalist-type", "brutalist-type"));
  assert(!ui.RainOn());
  {
    const auto before = Frame(ui, buf, 240);
    ui.DrawRain();  // a no-op without the capability
    cairo_surface_flush(buf.get());
    auto d = cairo_image_surface_get_data(buf.get());
    assert(before == std::vector<unsigned char>(d, d + before.size()));
  }
  cairo_destroy(ctx);
  printf("rain: %zu drops, %d heads advanced, %ld px changed between steps\n", a.size(), moved, diff);
}
