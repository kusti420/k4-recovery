// Background animation layer (theme key rain_font): the rain moves from step
// to step, is the same for the same clock value, and stays off (no pixel
// drawn) for a theme without it.
#include <cstdio>
#include <functional>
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
  // The phone's path: no span list, only the pixels (every pixel). On
  // every page no rain pixel lies within 4 px of anything the page drew.
  {
    ui.rain_spans_ = false;
    const std::vector<std::string> items{ "Reboot to bootloader", "Mount /system", "View recovery logs" };
    ui.console_log_ = "tests/custom/fakeroot/console.log";
    struct P { const char* n; std::function<void()> d; } pages[] = {
      { "home", [&] { ui.home.dashboard = true; ui.console_open_ = false; ui.DrawDashboard(); } },
      { "sub page", [&] { ui.home.dashboard = false; ui.console_open_ = false; ui.page_name_ = "Advanced"; ui.page_items_ = items;
          ui.DrawBackdrop(); ui.DrawPageHeader(true, false); int y = 420; y += ui.DrawPageHeadings(64, y, { "Advanced" });
          for (size_t i = 0; i < items.size(); ++i) { ui.DrawRowThemed(112, y, 856, 144, 0); ui.DrawMenuRow(112, y, 856, 144, items[i], i == 0); y += 152; }
          ui.DrawActivity(); } },
      { "install", [&] { ui.home.dashboard = false; ui.progressBarType = ScreenRecoveryUI::DETERMINATE; ui.op_.Begin(operation::Kind::kInstall, "rom.zip", 0); ui.progress = .42f; ui.op_.Progress(static_cast<int>((.42f) * 100));
          ui.last_step_ = "Installing system (2.1 / 6.0 GiB)"; ui.op_.Step("Installing system (2.1 / 6.0 GiB)"); ui.DrawBackdrop(); ui.page_name_ = "Install"; ui.DrawPageHeader(false, false);
          ui.DrawInstallHero(); ui.DrawActivity(); ui.progressBarType = ScreenRecoveryUI::EMPTY; ui.op_ = {}; } },
      { "unlock", [&] { ui.home.dashboard = false; ui.cred_open_ = true; ui.cred_title_ = "Unlock data";
          ui.cred_msg_ = "Enter the screen lock PIN"; ui.DrawCredential(); ui.cred_open_ = false; } },
      { "console", [&] { ui.home.dashboard = false; ui.console_open_ = true; ui.console_read_at_ = 0; ui.DrawBackdrop();
          ui.page_name_ = "Console"; ui.DrawPageHeader(true, false); ui.DrawConsole(); ui.DrawActivity(); ui.console_open_ = false; } },
    };
    const int stride = cairo_image_surface_get_stride(buf.get());
    for (auto& p : pages)
      for (int f : { 240, 262, 300 }) {
        frame = f;
        auto draw = [&] { ui.spans.clear(), ui.icons.clear(); gr_color(0, 0, 0, 255); cairo_paint(ctx); p.d(); cairo_surface_flush(buf.get());
                          auto d = cairo_image_surface_get_data(buf.get()); return std::vector<unsigned char>(d, d + stride * 2400); };
        const auto with = draw();
        Surface keep = ui.rain_font_;
        ui.rain_font_ = nullptr;
        const auto bare = draw();
        ui.rain_font_ = keep;
        long rain_px = 0, near = 0;
        for (int y = 0; y < 2400; ++y)
          for (int x = 0; x < 1080; ++x) {
            if (!memcmp(&with[y * stride + x * 4], &bare[y * stride + x * 4], 3)) continue;
            ++rain_px;
            bool hit = false;
            for (int yy = std::max(0, y - 4); yy <= std::min(2399, y + 4) && !hit; ++yy)
              for (int xx = std::max(0, x - 4); xx <= std::min(1079, x + 4) && !hit; ++xx) {
                const unsigned char* q = &bare[yy * stride + xx * 4];
                hit = q[0] > 12 || q[1] > 12 || q[2] > 12;
              }
            near += hit;
          }
        if (near || !rain_px) {
          fprintf(stderr, "rain %s frame %d: %ld rain px, %ld within 4 px of the page's own pixels\n", p.n, f, rain_px, near);
          return 1;
        }
      }
    ui.rain_spans_ = true;
  }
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
