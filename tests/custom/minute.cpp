// The clock can cross a minute while the first buffer is being painted.
// A live flip must never bring back the previous minute from that buffer.
#include "theme_host.h"

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  clock_fix::Known().time_ok = true;
  clock_fix::Known().posix = "UTC0";
  setenv("TZ", "UTC0", 1);
  tzset();
  int hits = 0;
  constexpr auto r = theme::kStatusClock;
  for (int i = 1; i < argc; ++i) {
    std::string id = argv[i];
    ScreenRecoveryUI ui;
    if (!LoadThemeHost(ui, "themes/" + id, id)) return 2;
    ui.home.dashboard = true;
    Surface buffers[2];
    for (auto& b : buffers) b.reset(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
    auto draw = [&](int n) {
      ctx = cairo_create(buffers[n].get());
      gr_color(0, 0, 0, 255);
      cairo_paint(ctx);  // draw_screen_locked clears before DrawDashboard
      ui.DrawDashboard();
      cairo_destroy(ctx);
    };
    frame = 49 * 24;
    on_clock_draw = [] { frame = 50 * 24; on_clock_draw = nullptr; };
    draw(0);
    if (on_clock_draw || ui.drawn_minute_ < 0) return 2;
    ui.full_pending_ = 1;
    ui.DrawOwedFrame([&] { draw(1); });
    if (ui.full_pending_) ui.DrawOwedFrame([&] { draw(0); });
    std::string ink[2];
    for (int n : {0, 1}) {
      auto* b = buffers[n].get();
      cairo_surface_flush(b);
      auto* data = cairo_image_surface_get_data(b);
      int stride = cairo_image_surface_get_stride(b);
      for (int y = r.y; y < r.y + r.h; ++y)
        ink[n].append(reinterpret_cast<char*>(data + y * stride + r.x * 4), r.w * 4);
      if (auto* dir = getenv("MINUTE_OUT")) {
        Surface crop(cairo_surface_create_for_rectangle(b, r.x, r.y, r.w, r.h), cairo_surface_destroy);
        auto path = std::string(dir) + "/" + id + "-" + std::to_string(n) + ".png";
        if (cairo_surface_write_to_png(crop.get(), path.c_str())) return 2;
      }
    }
    if (ui.full_pending_ || ink[0] != ink[1]) ++hits, printf("FAIL %s minute rollover\n", argv[i]);
  }
  printf("minute: %d themes, %d hits\n", argc - 1, hits);
  return hits != 0;
}
