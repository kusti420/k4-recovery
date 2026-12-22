// Display-font headlines share their row with ADB or percent. A steady
// "Working" fixture misses sideload names, unmeasured results and errors.
#include "theme_host.h"

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  Surface buf(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  ctx = cairo_create(buf.get());
  int checks = 0, hits = 0;
  for (int i = 1; i < argc; ++i) {
    ScreenRecoveryUI ui;
    const std::string id = argv[i];
    if (!LoadThemeHost(ui, "themes/" + id, id)) return 2;
    const ScreenRecoveryUI::Activity states[] = {
      {"Waiting for adb sideload from PC", "On the PC run: adb sideload <file.zip>", 0, 1, false, true},
      {"Receiving OneUI9-TEST-VERSION-230-install.zip", "512 MiB from adb", 99, 1, true},
      {"Push stalled", "512 MiB via adb", 0, 3},
      {"Push failed", "512 MiB via adb", 0, 3},
      {"Install failed", "Error", 0, 3},
      {"Install complete", "rom.zip", 100, 2},
      {"Working", "Writing", 100, 1, true},
      {"Starting: touch...", "Waiting for the touch driver", 0, 1, false, true}
    };
    for (auto a : states) for (bool home : {false, true}) for (bool usb : {false, true}) {
      ui.home.dashboard = home;
      a.usb = usb;
      ui.activity_ = a;
      const char* out = getenv("SLOTS_OUT");
      if (out) ui.DrawBackdrop();
      ui.spans.clear();
      ui.DrawSampledActivity();
      if (out && ui.theme_.activity == theme::Activity::Slab) {
        const auto& r = ui.act_rect_;
        Surface crop(cairo_surface_create_for_rectangle(buf.get(), r.x, r.y, r.w, r.h), cairo_surface_destroy);
        const auto path = std::string(out) + "/" + id + "-" + std::to_string(checks % 32) + ".png";
        if (cairo_surface_write_to_png(crop.get(), path.c_str()) != CAIRO_STATUS_SUCCESS) return 2;
      }
      ++checks;
      bool bad = ui.spans.empty() || ui.HasDashboard() != home;
      if (ui.theme_.activity == theme::Activity::Slab && !ui.spans.empty()) {
        const auto& title = ui.spans.front();
        bad |= title.text.empty() || title.r > ui.act_rect_.x + ui.act_rect_.w - 40;
      }
      for (const auto& s : ui.spans) {
        if (s.text.empty()) continue;
        bad |= s.x < 0 || s.r > 1080;
        for (const auto& t : ui.spans) {
          if (&s == &t || t.text.empty()) continue;
          bad |= std::abs(s.y - t.y) < std::min(s.h, t.h) / 2 && s.x < t.r && t.x < s.r;
        }
      }
      if (bad) {
        ++hits;
        fprintf(stderr, "%s %s usb=%d %s:", argv[i], home ? "home" : "page", usb, a.label.c_str());
        for (const auto& s : ui.spans) fprintf(stderr, " [%s %d..%d y%d]", s.text.c_str(), s.x, s.r, s.y);
        fprintf(stderr, "\n");
      }
    }
  }
  cairo_destroy(ctx);
  printf("slots: %d themes, %d checks, %d hits\n", argc - 1, checks, hits);
  return hits ? 1 : 0;
}
