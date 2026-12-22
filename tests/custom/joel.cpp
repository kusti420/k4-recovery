// Joel off (joel=0): no fish on home or a sub page in three themes, and the
// animation frames between full redraws draw nothing while idle.
#include <cstdio>
#include "theme_host.h"

static Surface buffer;
static std::vector<uint32_t> FishArea() {
  cairo_surface_flush(buffer.get());
  const auto* d = reinterpret_cast<const uint32_t*>(cairo_image_surface_get_data(buffer.get()));
  const int stride = cairo_image_surface_get_stride(buffer.get()) / 4;
  std::vector<uint32_t> v;
  for (int y = 12; y < 140; ++y)
    for (int x = 222; x < 478; ++x) v.push_back(d[y * stride + x] & 0xffffff);
  return v;
}

int main() {
  buffer.reset(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  ctx = cairo_create(buffer.get());
  for (const std::string id : { "default", "retro-crt", "terminal-cli" }) {
    ScreenRecoveryUI ui;
    assert(LoadThemeHost(ui, "themes/" + id, id));
    FreezeRain(ui);  // rain steps are full frames; between them, live frames
    const bool theme_fish = ui.theme_.fish;
    for (bool home : { true, false }) {
      ui.home.dashboard = home;
      auto draw = [&] {
        gr_color(0, 0, 0, 255); cairo_paint(ctx);
        if (home) ui.DrawDashboard(); else { ui.DrawBackdrop(); ui.DrawPageHeader(true, false); }
      };
      // Reference: the same page with the fish switched off by the theme.
      custom_settings::Current().joel = true;
      ui.theme_.fish = false;
      frame = 0; draw();
      const auto empty = FishArea();
      ui.theme_.fish = theme_fish;
      frame = 3; draw();
      if (theme_fish) assert(FishArea() != empty);  // the test sees a fish when there is one
      custom_settings::Current().joel = false;
      for (frame = 0; frame < 29; ++frame) {
        draw();
        if (FishArea() != empty) { fprintf(stderr, "%s %s: fish drawn with Joel off\n", id.c_str(), home ? "home" : "page"); abort(); }
      }
      // Idle animation frames: no blit, nothing to flip.
      blit_px = fills = 0;
      ui.anim_poll_at_ = 1e9;
      for (frame = 0; frame < 29; ++frame) assert(ui.DrawAnimationFrame(false));
      if (blit_px || fills || ui.anim_drew_ || FishArea() != empty) {
        fprintf(stderr, "%s %s: in-between fish frames with Joel off\n", id.c_str(), home ? "home" : "page");
        abort();
      }
      custom_settings::Current().joel = true;
    }
  }
  cairo_destroy(ctx);
}
