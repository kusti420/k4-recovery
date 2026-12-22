// Confirm dialogs must retain their question even without optional display
// fonts. Check the actual atlas advances and the system-font fallback.
#include "theme_host.h"
#include "recovery_ui/ui_strings.h"

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  Surface buf(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  ctx = cairo_create(buf.get());
  int checks = 0, hits = 0;
  // The final synthetic prompt fits PageNameOf but exceeds the bundled
  // default display atlas's room beside Back. It must still be legible.
  const ui_strings::Confirm prompts[] = {
    ui_strings::kFormatData, ui_strings::kWipeCache, ui_strings::kFormatSystem,
    ui_strings::kResetSettings, ui_strings::kRebootNoSystem,
    {"Flash this image?", "boot.img", "boot", "Flash", ""},
    {"Install this zip?", "update.zip", "1.4 GB", "Install", ""},
    {"Flash in this order?", "1. update.zip", "2. patch.zip", "Install", ""},
    {"WIPE AND FORMAT SYSTEM NOW?", "Test", "Test", "Format", ""},
  };
  for (int i = 1; i < argc; ++i) {
    ScreenRecoveryUI ui;
    const std::string id = argv[i];
    if (!LoadThemeHost(ui, "themes/" + id, id)) return 2;
    ui.home.dashboard = false;
    for (int mode = 0; mode < 3; ++mode) {
      // Only the built-in theme loads custom_display and custom_body optionally.
      if (mode && !ui.theme_.is_default()) break;
      if (mode == 1) ui.mid_font_.reset(), ui.mid_font_w_ = ui.mid_font_h_ = 0;
      if (mode == 2) ui.body_font_.reset(), ui.body_font_w_ = ui.body_font_h_ = 0;
      for (int h : {32, 40, 48}) {
        ui.char_height_ = h;
        ui.char_width_ = h == 32 ? 18 : h == 40 ? 20 : 27;
        for (const auto& c : prompts) {
          const auto headers = ui_strings::Headers(c);
          ui.page_name_ = ScreenRecoveryUI::PageNameOf(headers);
          ui.page_items_ = ui_strings::Items(c);
          ui.spans.clear();
          gr_color(0, 0, 0, 255);
          cairo_paint(ctx);
          ui.DrawBackdrop();
          ui.DrawPageHeader(true, false);
          if (const char* out = getenv("SW_LARGE_OUT"); out && h == 32 && ui.theme_.is_default()) {
            Surface crop(cairo_surface_create_for_rectangle(buf.get(), 0, 146, 1080, 250), cairo_surface_destroy);
            const auto path = std::string(out) + "/" + std::to_string(mode) + "-" + std::to_string(&c - prompts) + ".png";
            if (cairo_surface_write_to_png(crop.get(), path.c_str()) != CAIRO_STATUS_SUCCESS) return 2;
          }
          std::string title;
          bool fit = true;
          for (const auto& s : ui.spans) if (s.y >= 146 && s.y < 396) {
            title += (title.empty() ? "" : " ") + s.text;
            fit &= s.x >= kBackX + kBackSize && s.r <= 1040 && s.y + s.h <= 396;
          }
          ui.spans.clear();
          int y = kPageTop + ui.DrawPageHeadings(64, kPageTop, headers);
          for (const auto& s : ui.spans) fit &= s.x >= 64 && s.r <= 1016 && s.y + s.h <= y;
          y += 12;
          for (const auto& item : ui.page_items_) {
            ui.spans.clear();
            ui.DrawMenuRow(112, y, 856, 144, item, true);
            fit &= !ui.spans.empty();
            for (const auto& s : ui.spans) fit &= s.x >= 64 && s.r <= 1040 && s.y >= y && s.y + s.h <= y + 144;
            y += 152;
          }
          ++checks;
          if (!fit || Upper(title) != Upper(c.title) || y > kActivityTop) {
            ++hits;
            fprintf(stderr, "%s h=%d mode=%d [%s] got [%s] fit=%d end=%d\n", argv[i], h, mode, c.title, title.c_str(), fit, y);
          }
        }
      }
    }
  }
  cairo_destroy(ctx);
  printf("large: %d themes %d checks %d hits\n", argc - 1, checks, hits);
  return hits ? 1 : 0;
}
