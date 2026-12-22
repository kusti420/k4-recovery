// Device report K4-PHONE-1: the browser's package suffix was lost between
// Label(), the menu column limit and the final pixel fit.
#include "../../recovery_ui/menu_rows.h"
#include "recovery_ui/install_ux.h"
#include "theme_host.h"
#include "recovery_ui/lab_ui.h"
#include <clocale>
#include <cwchar>

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  Surface surface(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  ctx = cairo_create(surface.get());
  int checks = 0, hits = 0;
  auto check = [&](bool ok, const std::string& context) {
    ++checks;
    if (!ok) ++hits, fprintf(stderr, "%s\n", context.c_str());
  };
  if (!std::setlocale(LC_CTYPE, "C.UTF-8")) return 2;
  for (const std::string unit : {"ä", "水", "🐟"}) {
    std::string name;
    for (int j = 0; j < 48; ++j) name += unit;
    const auto row = install_ux::Label({name + ".zip", false});
    auto valid = [](const std::string& value) {
      return std::mbstowcs(nullptr, value.c_str(), 0) != static_cast<size_t>(-1);
    };
    check(valid(row), "invalid UTF-8 browser label");
    for (size_t cols = 8; cols <= 45; ++cols) {
      auto item = menu_rows::Limit(row, cols);
      auto plain = menu_rows::Limit(name, cols);
      check(valid(item) && valid(plain) && item.size() <= cols && plain.size() <= cols &&
                item.substr(item.size() - 4) == ".zip", "invalid UTF-8 row at " + std::to_string(cols));
    }
    check(lab_ui::Quote(unit) == "\"" + unit + "\"", "valid UTF-8 JSON changed");
  }
  for (const std::string bad : {"\xc3", "\x80", "\xc0\x80", "\xed\xa0\x80", "\xf4\x90\x80\x80"})
    check(lab_ui::Quote(bad + "x") == "\"" + std::string(bad.size(), '?') + "x\"", "malformed JSON label");
  using install_ux::Size;
  check(Size(7567653221LL) == "7.0 GiB", Size(7567653221LL));
  check(Size(1048576) == "1.0 MiB", Size(1048576));
  check(Size(1024) == "1 KiB", Size(1024));
  check(menu_rows::Limit("123456789", 8) == "12345678", "ordinary menu item");
  const std::string rom = "K4_UN1CA_9.3.230-4254a232_20261219_a52sxq-sign.zip";
  for (int i = 1; i < argc; ++i) {
    ScreenRecoveryUI ui;
    const std::string id = argv[i];
    if (!LoadThemeHost(ui, "themes/" + id, id)) return 2;
    ui.home.dashboard = false;
    ui.rows_scroll_ = true;
    for (const std::string& name :
         {rom, std::string(247, 'W') + "boot.img",
          std::string("data  backup ") + std::string(160, 'M') + "data.map", std::string("tiny.ZIP")}) {
      const auto label = install_ux::Label({name, false});
      for (size_t cols : {32, 38, 44}) {
        const auto item = menu_rows::Limit(label, cols);
        for (bool selected : {false, true}) {
          ui.spans.clear();
          ui.page_items_ = {item};
          gr_color(0, 0, 0, 255);
          cairo_paint(ctx);
          if (ui.theme_.is_default())
            ui.DrawCard(112, 600, 856, 144, selected);
          else
            ui.DrawRowThemed(112, 600, 856, 144, selected);
          ui.DrawMenuRow(112, 600, 856, 144, item, selected);
          std::string ink;
          for (const auto& s : ui.spans)
            if (s.text.rfind(item.substr(0, 6), 0) == 0) ink = s.text;
          const auto suffix = name.substr(name.size() - 8);
          check(ink.size() >= 8 && ink.compare(ink.size() - 8, 8, suffix) == 0,
                id + " " + suffix + " " + ink);
          if (cols == 38 && name == rom && selected && getenv("ROW_OUT")) {
            Surface crop(cairo_surface_create_for_rectangle(surface.get(), 0, 600, 1080, 144),
                         cairo_surface_destroy);
            auto path = std::string(getenv("ROW_OUT")) + "/" + id + ".png";
            if (cairo_surface_write_to_png(crop.get(), path.c_str()) != CAIRO_STATUS_SUCCESS) return 2;
          }
        }
      }
    }
  }
  cairo_destroy(ctx);
  printf("Package rows %d themes %d checks %d hits\n", argc - 1, checks, hits);
  return hits != 0;
}
