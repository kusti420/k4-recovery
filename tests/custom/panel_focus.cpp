// Home focus must be visible along the whole panel, including square corners.
// Any changed pixel (the old home test) cannot distinguish two rails from a rim.
#include <array>
#include "theme_host.h"

static theme::Rgb Pixel(unsigned p) {
  return {int(p >> 16 & 255), int(p >> 8 & 255), int(p & 255)};
}

int main(int argc, char** argv) {
  assert(argc == 19);
  Surface frame(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  ctx = cairo_create(frame.get());
  int failures = 0;
  for (int i = 1; i < argc; ++i) {
    std::string id = argv[i];
    ScreenRecoveryUI ui;
    assert(LoadThemeHost(ui, "themes/" + id, id));
    ui.home.dashboard = true;
    const auto r = theme::HomeGeometry(ui.theme_).activity;
    if (const char* out = getenv("FOCUS_ART"))
      std::ofstream(std::string(out) + "/" + id + ".rect") << r.x << " " << r.y << " " << r.w << " " << r.h;
    for (int state = 0; state < 4; ++state) {
      ui.op_ = {};
      if (state) {
        ui.op_.Begin(operation::Kind::kInstall, "rom.zip", now());
        ui.op_.Progress(42);
        if (state > 1) ui.op_.End(state == 2, state == 2 ? "Install complete" : "Install failed", now());
      }
      auto draw = [&](int selected) {
        ui.home.sel = selected;
        gr_color(0, 0, 0, 255);
        cairo_paint(ctx);
        ui.DrawDashboard();
        assert(ui.activity_.state == state);
        cairo_surface_flush(frame.get());
        auto pixels = reinterpret_cast<const unsigned*>(cairo_image_surface_get_data(frame.get()));
        return std::vector<unsigned>(pixels, pixels + 1080 * 2400);
      };
      auto normal = draw(0);
      auto focused = draw(8);
      if (const char* out = getenv("FOCUS_ART"))
        assert(!cairo_surface_write_to_png(frame.get(), (std::string(out) + "/" + id + std::to_string(state) + ".png").c_str()));
      if (ui.theme_.activity == theme::Activity::Ring) {
        // Follow every degree of the dial and repaint the live arc. Its
        // restore patches must never erase the focus indicator.
        ui.activity_.pulse = true;
        ui.DrawRingLive();
        cairo_surface_flush(frame.get());
        const auto* live = reinterpret_cast<const unsigned*>(cairo_image_surface_get_data(frame.get()));
        int gaps = 0;
        for (int j = 0; j < 360; ++j) {
          const double a = j * M_PI / 180;
          bool visible = false;
          for (int k = 0; k < 10; ++k) {
            const int radius = std::min(r.w, r.h) / 2 + k;
            const int x = r.x + r.w / 2 + std::floor(radius * std::cos(a));
            const int y = r.y + r.h / 2 + std::floor(radius * std::sin(a));
            const int pos = 1080 * y + x;
            if (theme::Contrast(Pixel(focused.at(pos)), Pixel(normal.at(pos))) >= 3 &&
                focused.at(pos) == live[pos]) visible = true;
          }
          if (!visible) ++gaps;
        }
        if (gaps) printf("%s state %d dial gaps %d\n", id.c_str(), state, gaps);
        failures += gaps != 0;
        continue;
      }
      bool failed = false;
      if (!ui.theme_.is_default() && ui.theme_.activity == theme::Activity::Card) {
        // A tile and a panel can have different radii. Verify all four
        // diagonal intersections with the panel's own curved border.
        for (int corner = 0; corner < 4; ++corner) {
          bool visible = false;
          const int radius = ui.theme_.act_radius;
          // Include the inner stroke boundary after projecting onto pixel cells.
          for (int k = 0; k <= 4; ++k) {
            const int d = std::floor(radius - (radius - k) / std::sqrt(2.0));
            const int x = r.x + (corner & 1 ? r.w - d - 1 : d);
            const int y = r.y + (corner & 2 ? r.h - d - 1 : d);
            const int pos = 1080 * y + x;
            if (theme::Contrast(Pixel(focused.at(pos)), Pixel(normal.at(pos))) >= 3) visible = true;
          }
          if (!visible) {
            printf("%s state %d corner %d missing\n", id.c_str(), state, corner);
            failed = true;
          }
        }
      }
      for (int edge = 0; edge < 4; ++edge) {
        const int length = edge < 2 ? r.w : r.h;
        int gaps = 0;
        for (int j = length / 4; j < 3 * length / 4; ++j) {
          bool visible = false;
          for (int k = 0; k < 4; ++k) {
            int x = r.x + (edge < 2 ? j : edge == 2 ? k : r.w - k - 1);
            int y = r.y + (edge >= 2 ? j : edge == 0 ? k : r.h - k - 1);
            const int pos = 1080 * y + x;
            if (theme::Contrast(Pixel(focused.at(pos)), Pixel(normal.at(pos))) >= 3) visible = true;
          }
          if (!visible) ++gaps;
        }
        if (gaps) {
          printf("%s state %d %s gaps %d\n", id.c_str(), state,
                 std::array{"top", "bottom", "left", "right"}[edge], gaps);
          failed = true;
        }
      }
      failures += failed;
    }
  }
  printf("Home panel focus: 18 themes x 4 states, %d failures\n", failures);
  cairo_destroy(ctx);
  return failures != 0;
}
