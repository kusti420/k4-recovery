// Device and larger host cells must both leave space for the actual body atlas.
#include "theme_host.h"
int main(int argc, char** argv) {
  Surface buf(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  ctx = cairo_create(buf.get());
  int checks = 0, hits = 0;
  for (int i = 1; i < argc; ++i) {
    ScreenRecoveryUI ui;
    std::string id = argv[i];
    if (!LoadThemeHost(ui, "themes/" + id, id)) return 2;
    for (int h : {32, 40}) {
      ui.char_height_ = h;
      ui.char_width_ = h == 32 ? 18 : 20;
      auto check = [&](const char* name, size_t count) {
        ++checks;
        if (ui.spans.size() != count) return false;
        auto& a = ui.spans[count - 2];
        auto& b = ui.spans.back();
        if (a.y + a.h > b.y) {
          ++hits;
          fprintf(stderr, "%s %s height=%d overlap=%d\n", id.c_str(), name, h, a.y + a.h - b.y);
        }
        ui.spans.clear();
        return true;
      };
      ui.DrawPageHeadings(64, 420, {"First heading", "Second heading"});
      if (!check("heading", 2)) return 2;
      for (const char* name : {"Data", "SANDISK EXTREME PRO 256GB"}) {
        ui.DrawMenuRow(112, 980, 856, 144, std::string("[ON]  ") + name + " /mnt/media_rw/ABCD-1234-EF56-7890", false);
        if (!check(name, 3)) return 2;
      }
    }
  }
  printf("font grid: %d themes %d checks %d hits\n", argc - 1, checks, hits);
  cairo_destroy(ctx);
  return hits || !checks;
}
